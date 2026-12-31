//! \file test_us_notify_gui.cpp
#include "us3_gui_test_main.h"
#include "us_notify.h"

#include <QAbstractButton>
#include <QMessageBox>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QTimer>

namespace
{
class RecordingNotifier : public US_Notifier
{
   public:
      void notify( Kind kind, QWidget* parent, const QString& title, const QString& text ) override
      {
         kinds << kind;
         parents << parent;
         messages << title + ": " + text;
      }

      bool confirm( QWidget*, const QString& title, const QString& text, Choices choices ) override
      {
         asked << choices;
         questions << title + ": " + text;
         return agree;
      }

      QList<Kind>     kinds;
      QList<QWidget*> parents;
      QStringList     messages;
      QStringList     questions;
      QList<Choices>  asked;
      bool            agree = false;
};

//! A notifier that only shows messages, as the ones in other tests do
class MessagesOnlyNotifier : public US_Notifier
{
   public:
      void notify( Kind, QWidget*, const QString& title, const QString& text ) override
      {
         messages << title + ": " + text;
      }

      QStringList messages;
};
} // namespace

class US_NotifyGuiTest : public QObject
{
      Q_OBJECT

   private slots:
      void cleanup()
      {
         US_Notify::setNotifierForTests( {} );
      }

      void namedActionsAreNonBlockingAndDismissIsDefault()
      {
         int managed = 0, later = 0;
         for ( bool chooseLater : { false, true } )
         {
            QWidget parent;
            US_Notify::offerActions( &parent,
                                     "Expiry",
                                     "Continue working",
                                     { { "Renew", [&] { ++managed; } } },
                                     { "Later", [&] { ++later; } },
                                     Qt::NonModal );
            auto box = parent.findChild<QMessageBox*>();
            QVERIFY( box && box->isVisible() && !box->isModal() );
            QCOMPARE( box->defaultButton()->text(), QString( "Later" ) );
            QCOMPARE( box->escapeButton()->text(), QString( "Later" ) );
            for ( auto button : box->buttons() )
            {
               if ( button->text() == ( chooseLater ? "Later" : "Renew" ) )
               {
                  button->click();
                  break;
               }
            }
            QCOMPARE( managed, 1 );
            QCOMPARE( later, chooseLater ? 1 : 0 );
         }
      }

      void unattendedNoticesDoNotRunActions()
      {
         auto recorder = QSharedPointer<MessagesOnlyNotifier>::create();
         US_Notify::setNotifierForTests( recorder );
         bool ran    = false;
         auto action = [&] { ran = true; };
         US_Notify::offerActions( nullptr, "Notice", "Choose", { { "Open", action } }, { "Close", action } );
         QCOMPARE( recorder->messages, QStringList{ "Notice: Choose" } );
         QVERIFY( !ran );
      }

      void testOverrideReceivesSeverityAndParent()
      {
         QWidget                           parent;
         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         US_Notify::warning( &parent, "Connection Problem", "Could not connect" );
         US_Notify::critical( nullptr, "Error", "Failed" );

         QCOMPARE( notifier->messages, QStringList( { "Connection Problem: Could not connect", "Error: Failed" } ) );
         QCOMPARE( notifier->kinds, QList<US_Notifier::Kind>( { US_Notifier::Kind::Warning, US_Notifier::Kind::Critical } ) );
         QCOMPARE( notifier->parents, QList<QWidget*>( { &parent, nullptr } ) );
      }

      void aTestNotifierAnswersTheQuestion()
      {
         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         notifier->agree = true;
         QVERIFY( US_Notify::confirm( nullptr, "Sign in", "Continue?" ) );
         notifier->agree = false;
         QVERIFY( !US_Notify::confirm( nullptr, "Sign in", "Continue?" ) );
         QCOMPARE( notifier->questions, QStringList( { "Sign in: Continue?", "Sign in: Continue?" } ) );

         US_Notify::confirm( nullptr, "Delete", "Delete it?", US_Notifier::Choices::YesOrNo );
         QCOMPARE( notifier->asked,
                   QList<US_Notifier::Choices>(
                      { US_Notifier::Choices::YesOrCancel, US_Notifier::Choices::YesOrCancel, US_Notifier::Choices::YesOrNo } ) );
      }

      void aNotifierThatCannotAskShowsTheTextAndAnswersNo()
      {
         QSharedPointer<MessagesOnlyNotifier> notifier( new MessagesOnlyNotifier );
         US_Notify::setNotifierForTests( notifier );
         QVERIFY( !US_Notify::confirm( nullptr, "Sign in", "Continue?" ) );
         QCOMPARE( notifier->messages, QStringList( { "Sign in: Continue?" } ) );
      }

      void desktopAsksYesOrCancelAndCancelIsTheDefault()
      {
         QString text;
         bool    hasYes    = false;
         bool    cancelled = false;
         QTimer  answer;
         connect( &answer,
                  &QTimer::timeout,
                  this,
                  [&]
                  {
                     if ( auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() ) )
                     {
                        text      = box->text();
                        hasYes    = box->button( QMessageBox::Yes ) != nullptr;
                        cancelled = box->defaultButton() == qobject_cast<QPushButton*>( box->button( QMessageBox::Cancel ) );
                        box->button( QMessageBox::Cancel )->click();
                     }
                  } );
         answer.start( 10 );

         QVERIFY( !US_Notify::confirm( nullptr, "Sign in", "Continue?" ) );
         QCOMPARE( text, QString( "Continue?" ) );
         QVERIFY( hasYes );
         QVERIFY( cancelled );

         QTimer agree;
         connect( &agree,
                  &QTimer::timeout,
                  this,
                  []
                  {
                     if ( auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() ) )
                     {
                        box->button( QMessageBox::Yes )->click();
                     }
                  } );
         answer.stop();
         agree.start( 10 );
         QVERIFY( US_Notify::confirm( nullptr, "Sign in", "Continue?" ) );
      }

      void desktopAsksYesOrNoWithNoAsTheDefault()
      {
         bool   hasCancel = true;
         bool   refuses   = false;
         auto   icon      = QMessageBox::NoIcon;
         QTimer answer;
         connect( &answer,
                  &QTimer::timeout,
                  this,
                  [&]
                  {
                     if ( auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() ) )
                     {
                        hasCancel = box->button( QMessageBox::Cancel ) != nullptr;
                        refuses   = box->defaultButton() == qobject_cast<QPushButton*>( box->button( QMessageBox::No ) );
                        icon      = box->icon();
                        box->button( QMessageBox::No )->click();
                     }
                  } );
         answer.start( 10 );

         QVERIFY( !US_Notify::confirm( nullptr, "Delete", "Delete it?", US_Notifier::Choices::YesOrNo ) );
         QVERIFY( !hasCancel );
         QVERIFY( refuses );
         QCOMPARE( icon, QMessageBox::Question );
      }

      void desktopShowsAMessageBox()
      {
         QString text;
         QTimer  answer;
         answer.setSingleShot( true );
         connect( &answer,
                  &QTimer::timeout,
                  this,
                  [&text]()
                  {
                     if ( auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() ) )
                     {
                        text = box->text();
                        box->accept();
                     }
                  } );
         answer.start( 0 );

         US_Notify::information( nullptr, "Saved", "The buffer was saved." );
         QCOMPARE( text, QString( "The buffer was saved." ) );
      }

      void headlessPropertyRoutesMessagesToStandardError()
      {
         const char* childKey = "US3_NOTIFY_TEST_CHILD";
         if ( qEnvironmentVariableIsSet( childKey ) )
         {
            qApp->setProperty( "us_headless", true );
            bool ran    = false;
            auto action = [&] { ran = true; };
            US_Notify::offerActions( nullptr,
                                     "Registration",
                                     "Expires soon",
                                     { { "Renew", action } },
                                     { "Later", action },
                                     Qt::NonModal,
                                     "Private details" );
            QVERIFY( !ran );
            US_Notify::information( nullptr, "Saved", "Saved the buffer" );
            US_Notify::warning( nullptr, "Connection Problem", "Could not\n  connect" );
            US_Notify::critical( nullptr, "Error", "Failed" );
            QVERIFY( !US_Notify::confirm( nullptr, "Sign in", "Continue to\n  another database?" ) );
            return;
         }

         QProcess            child;
         QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
         env.insert( childKey, "1" );
         child.setProcessEnvironment( env );
         child.start( QCoreApplication::applicationFilePath(), { "headlessPropertyRoutesMessagesToStandardError" } );

         QVERIFY2( child.waitForFinished( 5000 ), qPrintable( child.errorString() ) );
         QCOMPARE( child.exitStatus(), QProcess::NormalExit );
         QCOMPARE( child.exitCode(), 0 );
         const QByteArray output = child.readAllStandardError();
         QVERIFY( output.contains( "Note: Registration: Expires soon" ) );
         QVERIFY( !output.contains( "Private details" ) );
         QVERIFY2( output.contains( "Note: Saved: Saved the buffer" ), output.constData() );
         QVERIFY2( output.contains( "Warning: Connection Problem: Could not connect" ), output.constData() );
         QVERIFY2( output.contains( "Error: Error: Failed" ), output.constData() );
         QVERIFY2( output.contains( "Question: Sign in: Continue to another database? (answered no)" ), output.constData() );
      }
};

US3_GUI_TEST_MAIN( US_NotifyGuiTest )
#include "test_us_notify_gui.moc"
