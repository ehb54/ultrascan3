#include "modal_driver.h"

#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QDebug>
#include <QDialog>
#include <QJsonDocument>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QTableWidget>
#include <QTextEdit>
#include <QTreeWidget>

namespace
{
QString plain( QString s )
{
   s.remove( '&' );
   return s.simplified();
}

QString rowText( const QStringList& cells )
{
   return cells.join( " | " );
}
}

QString DialogInfo::key() const
{
   return cls + " | " + title + " | " + text + " | " + labels.join( " / " );
}

QJsonObject DialogInfo::toJson() const
{
   QJsonObject o;
   o["class"]   = cls;
   o["title"]   = title;
   o["text"]    = text;
   o["labels"]  = QJsonArray::fromStringList( labels );
   o["buttons"] = QJsonArray::fromStringList( buttons );
   o["fields"]  = fields;
   if ( !items.isEmpty() )
      o["items"] = items;
   return o;
}

ModalDriver::ModalDriver( QObject* parent ) : QObject( parent )
{
   timer.setInterval( 100 );
   connect( &timer, &QTimer::timeout, this, &ModalDriver::tick );
   clock.start();
}

void ModalDriver::addRule( const QString& name, const QString& pattern,
                           Handler handler, int maxUses )
{
   removeRule( name );
   rules << Rule{ name, QRegularExpression( pattern,
                  QRegularExpression::CaseInsensitiveOption |
                  QRegularExpression::DotMatchesEverythingOption ),
                  handler, maxUses, 0 };
}

void ModalDriver::removeRule( const QString& name )
{
   for ( int i = rules.size() - 1; i >= 0; --i )
      if ( rules[ i ].name == name )
         rules.removeAt( i );
}

void ModalDriver::start() { timer.start(); }
void ModalDriver::stop()  { timer.stop(); }

void ModalDriver::note( const QString& step, const QJsonObject& detail )
{
   QJsonObject e;
   e["t_ms"]  = clock.elapsed();
   e["wall"]  = QDateTime::currentDateTimeUtc().toString( Qt::ISODateWithMs );
   e["step"]  = step;
   if ( !detail.isEmpty() )
      e["detail"] = detail;
   log.append( e );
   qInfo().noquote() << "[baseline]" << step
                     << QJsonDocument( detail ).toJson( QJsonDocument::Compact );
}

DialogInfo ModalDriver::describe( QWidget* w )
{
   DialogInfo d;
   d.cls   = w->metaObject()->className();
   d.title = w->windowTitle();

   if ( auto* mb = qobject_cast<QMessageBox*>( w ) )
   {
      d.text = mb->text();
      if ( !mb->informativeText().isEmpty() )
         d.labels << mb->informativeText();
      for ( QAbstractButton* b : mb->buttons() )
         d.buttons << plain( b->text() );
      return d;
   }
   if ( auto* in = qobject_cast<QInputDialog*>( w ) )
   {
      d.text = in->labelText();
      d.fields["value"] = in->textEchoMode() == QLineEdit::Normal
                          ? in->textValue() : QString( "<hidden>" );
   }

   for ( QLabel* l : w->findChildren<QLabel*>() )
      if ( l->isVisibleTo( w ) && !l->text().trimmed().isEmpty() && d.labels.size() < 30 )
         d.labels << l->text().simplified();

   for ( QAbstractButton* b : w->findChildren<QAbstractButton*>() )
      if ( b->isVisibleTo( w ) && !b->text().isEmpty() )
         d.buttons << plain( b->text() ) + ( b->isEnabled() ? "" : " (disabled)" );

   for ( QLineEdit* e : w->findChildren<QLineEdit*>() )
   {
      if ( !e->isVisibleTo( w ) )
         continue;
      QString name = !e->objectName().isEmpty() ? e->objectName()
                     : !e->accessibleName().isEmpty() ? e->accessibleName()
                     : QString( "lineedit%1" ).arg( d.fields.size() );
      d.fields[ name ] = e->echoMode() == QLineEdit::Normal ? e->text()
                         : QString( "<hidden>" );
   }
   for ( QComboBox* c : w->findChildren<QComboBox*>() )
      if ( c->isVisibleTo( w ) )
         d.fields[ c->objectName().isEmpty() ? QString( "combo%1" ).arg( d.fields.size() )
                                             : c->objectName() ] = c->currentText();

   if ( auto* tw = w->findChild<QTreeWidget*>() )
   {
      for ( int i = 0; i < tw->topLevelItemCount() && i < 100; ++i )
      {
         QStringList cells;
         for ( int c = 0; c < tw->columnCount(); ++c )
            cells << tw->topLevelItem( i )->text( c );
         d.items.append( rowText( cells ) );
      }
   }
   else if ( auto* tb = w->findChild<QTableWidget*>() )
   {
      for ( int r = 0; r < tb->rowCount() && r < 100; ++r )
      {
         QStringList cells;
         for ( int c = 0; c < tb->columnCount(); ++c )
            cells << ( tb->item( r, c ) ? tb->item( r, c )->text() : QString() );
         d.items.append( rowText( cells ) );
      }
   }
   else if ( auto* lw = w->findChild<QListWidget*>() )
   {
      for ( int i = 0; i < lw->count() && i < 100; ++i )
         d.items.append( lw->item( i )->text() );
   }
   return d;
}

bool ModalDriver::click( QWidget* w, const QString& buttonText )
{
   const QString want = plain( buttonText ).toLower();
   if ( auto* mb = qobject_cast<QMessageBox*>( w ) )
   {
      for ( QAbstractButton* b : mb->buttons() )
         if ( plain( b->text() ).toLower() == want )
         {
            b->click();
            return true;
         }
   }
   for ( QAbstractButton* b : w->findChildren<QAbstractButton*>() )
      if ( b->isVisibleTo( w ) && b->isEnabled() && plain( b->text() ).toLower() == want )
      {
         b->click();
         return true;
      }
   return false;
}

bool ModalDriver::setField( QWidget* w, const QString& nameOrLabel, const QString& value )
{
   if ( auto* in = qobject_cast<QInputDialog*>( w ) )
   {
      in->setTextValue( value );
      return true;
   }
   for ( QLineEdit* e : w->findChildren<QLineEdit*>() )
      if ( e->objectName() == nameOrLabel || e->accessibleName() == nameOrLabel )
      {
         e->setText( value );
         emit e->textEdited( value );
         emit e->editingFinished();
         return true;
      }
   for ( QLabel* l : w->findChildren<QLabel*>() )
      if ( plain( l->text() ) == plain( nameOrLabel ) )
         if ( auto* e = qobject_cast<QLineEdit*>( l->buddy() ) )
         {
            e->setText( value );
            emit e->editingFinished();
            return true;
         }
   return false;
}

bool ModalDriver::selectRow( QWidget* w, const QRegularExpression& re )
{
   if ( auto* tw = w->findChild<QTreeWidget*>() )
   {
      for ( int i = 0; i < tw->topLevelItemCount(); ++i )
      {
         QTreeWidgetItem* it = tw->topLevelItem( i );
         QStringList cells;
         for ( int c = 0; c < tw->columnCount(); ++c )
            cells << it->text( c );
         if ( re.match( rowText( cells ) ).hasMatch() )
         {
            tw->clearSelection();
            tw->setCurrentItem( it );
            it->setSelected( true );
            emit tw->itemClicked( it, 0 );
            return true;
         }
      }
   }
   if ( auto* tb = w->findChild<QTableWidget*>() )
   {
      for ( int r = 0; r < tb->rowCount(); ++r )
      {
         QStringList cells;
         for ( int c = 0; c < tb->columnCount(); ++c )
            cells << ( tb->item( r, c ) ? tb->item( r, c )->text() : QString() );
         if ( re.match( rowText( cells ) ).hasMatch() )
         {
            tb->clearSelection();
            tb->selectRow( r );
            tb->setCurrentCell( r, 0 );
            return true;
         }
      }
   }
   if ( auto* lw = w->findChild<QListWidget*>() )
   {
      for ( int i = 0; i < lw->count(); ++i )
         if ( re.match( lw->item( i )->text() ).hasMatch() )
         {
            lw->clearSelection();
            lw->setCurrentRow( i );
            lw->item( i )->setSelected( true );
            emit lw->itemClicked( lw->item( i ) );
            return true;
         }
   }
   return false;
}

void ModalDriver::tick()
{
   QWidget* w = QApplication::activeModalWidget();
   if ( !w )
   {
      // Some desktop dialogs are reparented as embedded child widgets and run
      // exec() there; Qt does not list those as modal windows.
      const auto all = QApplication::allWidgets();
      for ( QWidget* c : all )
      {
         auto* d = qobject_cast<QDialog*>( c );
         if ( d && d->isVisible() && !d->isWindow() && d->testAttribute( Qt::WA_ShowModal ) )
            w = d;
      }
   }
   if ( !w )
   {
      // A modal dialog shown while no window of the program is active is not reported as the active modal widget
      for ( QWidget* t : QApplication::topLevelWidgets() )
         if ( qobject_cast<QDialog*>( t ) && t->isVisible() && t->windowModality() != Qt::NonModal )
            w = t;
   }
   leftOpen.removeAll( QPointer<QWidget>() );
   if ( !w || w == busy || leftOpen.contains( w ) )
      return;

   const DialogInfo info = describe( w );
   const QString key     = info.key();

   for ( Rule& r : rules )
   {
      if ( r.maxUses >= 0 && r.uses >= r.maxUses )
         continue;
      if ( !r.pattern.match( key ).hasMatch() )
         continue;

      r.uses++;
      busy = w;
      QPointer<QWidget> target( w );
      Handler handler = r.handler;
      const QString name = r.name;
      // Act from the event loop so this tick returns before the dialog closes.
      QTimer::singleShot( 0, this, [this, target, handler, name, info]()
      {
         QJsonObject e;
         e["t_ms"]   = clock.elapsed();
         e["wall"]   = QDateTime::currentDateTimeUtc().toString( Qt::ISODateWithMs );
         e["dialog"] = info.toJson();
         e["rule"]   = name;
         log.append( e );
         const int index = log.size() - 1;
         qInfo().noquote() << "[dialog]" << name << "|" << info.title << "|"
                           << info.text.left( 160 );
         QString action = target ? handler( target, info ) : QString( "gone" );
         QJsonObject done = log[ index ].toObject();
         done["action"] = action;
         if ( target && action.startsWith( "leave" ) )
            leftOpen.append( target );
         log[ index ]   = done;
         QTimer::singleShot( 300, this, [this, target]()
         {  // Let a dialog that stayed open (validation loop) be matched again.
            if ( busy == target )
               busy = nullptr;
         } );
      } );
      return;
   }

   // No rule: record everything about it, fail, and close it so the run can end.
   QJsonObject e;
   e["t_ms"]       = clock.elapsed();
   e["wall"]       = QDateTime::currentDateTimeUtc().toString( Qt::ISODateWithMs );
   e["dialog"]     = info.toJson();
   e["unexpected"] = true;
   log.append( e );
   qWarning().noquote() << "[dialog] UNEXPECTED" << key;
   if ( failure.isEmpty() )
      failure = "Unexpected dialog: " + key;
   busy = w;
   QPointer<QWidget> target( w );
   QTimer::singleShot( 0, this, [this, target]()
   {
      if ( auto* mb = qobject_cast<QMessageBox*>( target.data() ) )
      {
         if ( mb->escapeButton() )
            mb->escapeButton()->click();
         else if ( !mb->buttons().isEmpty() )
            mb->buttons().last()->click();
      }
      else if ( auto* d = qobject_cast<QDialog*>( target.data() ) )
         d->reject();
      else if ( target )
         target->close();
      busy = nullptr;
   } );
}
