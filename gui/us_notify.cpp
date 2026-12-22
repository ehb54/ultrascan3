//! \file us_notify.cpp
#include "us_notify.h"

#include <QApplication>
#include <QMessageBox>
#include <QMutex>
#include <QMutexLocker>
#include <QPushButton>
#include <QTextStream>
#include <QVariant>

namespace
{
struct TestOverride
{
      QMutex                      mutex;
      QSharedPointer<US_Notifier> notifier;
};

TestOverride& testOverride()
{
   static TestOverride override;
   return override;
}

QSharedPointer<US_Notifier> notifierForTests()
{
   TestOverride& state = testOverride();
   QMutexLocker  locked( &state.mutex );
   return state.notifier;
}

bool noOneToAsk()
{
   QCoreApplication* app = QCoreApplication::instance();
   return qobject_cast<QApplication*>( app ) == nullptr || app->property( US_Notify::HeadlessProperty ).toBool();
}

void send( US_Notifier::Kind kind, QWidget* parent, const QString& title, const QString& text )
{
   const QSharedPointer<US_Notifier> notifier = notifierForTests();
   if ( notifier )
   {
      notifier->notify( kind, parent, title, text );
      return;
   }

   if ( noOneToAsk() )
   {
      const char* label =
         kind == US_Notifier::Kind::Information ? "Note" : ( kind == US_Notifier::Kind::Warning ? "Warning" : "Error" );
      QTextStream( stderr ) << label << ": " << title << ": " << text.simplified() << Qt::endl;
      return;
   }

   switch ( kind )
   {
      case US_Notifier::Kind::Information:
         QMessageBox::information( parent, title, text );
         break;
      case US_Notifier::Kind::Warning:
         QMessageBox::warning( parent, title, text );
         break;
      case US_Notifier::Kind::Critical:
         QMessageBox::critical( parent, title, text );
         break;
   }
}
} // namespace

void US_Notify::setNotifierForTests( QSharedPointer<US_Notifier> notifier )
{
   TestOverride& state = testOverride();
   QMutexLocker  locked( &state.mutex );
   state.notifier.swap( notifier );
}

void US_Notify::information( QWidget* parent, const QString& title, const QString& text )
{
   send( US_Notifier::Kind::Information, parent, title, text );
}

void US_Notify::warning( QWidget* parent, const QString& title, const QString& text )
{
   send( US_Notifier::Kind::Warning, parent, title, text );
}

void US_Notify::critical( QWidget* parent, const QString& title, const QString& text )
{
   send( US_Notifier::Kind::Critical, parent, title, text );
}

bool US_Notify::confirm( QWidget* parent, const QString& title, const QString& text, US_Notifier::Choices choices )
{
   const QSharedPointer<US_Notifier> notifier = notifierForTests();
   if ( notifier )
   {
      return notifier->confirm( parent, title, text, choices );
   }

   if ( noOneToAsk() )
   {
      QTextStream( stderr ) << "Question: " << title << ": " << text.simplified() << " (answered no)" << Qt::endl;
      return false;
   }

   if ( choices == US_Notifier::Choices::YesOrNo )
   {
      return QMessageBox::question( parent, title, text, QMessageBox::Yes | QMessageBox::No, QMessageBox::No ) == QMessageBox::Yes;
   }
   return QMessageBox::warning( parent, title, text, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel ) ==
          QMessageBox::Yes;
}

void US_Notify::offerActions( QWidget*                      parent,
                              const QString&                title,
                              const QString&                text,
                              std::initializer_list<Action> actions,
                              const Action&                 dismiss,
                              Qt::WindowModality            modality,
                              const QString&                details )
{
   if ( notifierForTests() || noOneToAsk() )
   {
      information( parent, title, text );
      return;
   }
   auto* box = new QMessageBox( QMessageBox::Information, title, text, QMessageBox::NoButton, parent );
   box->setAttribute( Qt::WA_DeleteOnClose );
   box->setTextFormat( Qt::PlainText );
   box->setWindowModality( modality );
   if ( !details.isEmpty() )
   {
      box->setDetailedText( details );
   }
   auto add = [box]( const Action& action, QMessageBox::ButtonRole role )
   {
      auto* button = box->addButton( action.caption, role );
      if ( action.run )
      {
         QObject::connect( button, &QPushButton::clicked, box, action.run );
      }
      return button;
   };
   for ( const auto& action : actions )
   {
      add( action, QMessageBox::ActionRole );
   }
   auto* close = add( dismiss, QMessageBox::RejectRole );
   box->setDefaultButton( close );
   box->setEscapeButton( close );
   box->show();
}
