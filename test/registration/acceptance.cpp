//! \file acceptance.cpp
#include "us_defines.h"
#include "us_gui_settings.h"
#include "us_license.h"
#include "us_license_t.h"
#include "us_notify.h"
#include "us_registration.h"
#include "us_registration_dialog.h"
#include "us_settings.h"
#include "us_theme.h"
#include <cstdio>

static void check( bool ok, const char* label )
{
   fprintf( stderr, "%s %s\n", ok ? "PASS" : "FAIL", label );
   if ( !ok )
   {
      std::exit( 1 );
   }
}
static QByteArray read( const QString& path )
{
   QFile file( path );
   if ( !file.open( QIODevice::ReadOnly ) )
   {
      std::exit( 2 );
   }
   return file.readAll().trimmed();
}
static QPushButton* action( QWidget* widget, const QString& name )
{
   for ( auto b : widget->findChildren<QPushButton*>() )
   {
      if ( b->text() == name )
      {
         return b;
      }
   }
   std::exit( 3 );
}
int main( int argc, char** argv )
{
   QTemporaryDir root;
   if ( argc != 2 || !root.isValid() )
   {
      return 2;
   }
   qputenv( "US3_SETTINGS_ROOT", root.path().toUtf8() );
   QApplication  app( argc, argv );
   const QString path     = QString::fromLocal8Bit( argv[1] ) + "/";
   auto          artifact = read( path + "registration" );
   auto          legacy   = QString::fromLatin1( read( path + "legacy" ) ).split( '-' );
   if ( legacy.size() != 3 )
   {
      return 2;
   }
   QString     error;
   QStringList saved = { "Example", "Synthetic", "Lab", "Example", "Test", "TX", "12345", "12345", "lab+reg@example.invalid",
                         PLATFORM,  OS,          "4.3" };
   US_Settings::set_license( saved );
   check( US_License_t::isValid( error ) == US_License_t::Pending, "pending old request" );
   US_Theme::apply();
   auto preferences = []
   {
      US_SettingsStore store;
      QVariantMap      result;
      for ( const auto& key : store.allKeys() )
      {
         result.insert( key, store.value( key ) );
      }
      return result;
   };
   const auto before  = preferences();
   const auto style   = app.style();
   const auto palette = app.palette();
   const auto font    = app.font();
   const auto sheet   = app.styleSheet();
   {
      US_License previous;
      previous.show();
      app.processEvents();
      previous.grab().save( path + "legacy.png" );
      struct Recorder : US_Notifier
      {
            bool warned = false;
            void notify( Kind kind, QWidget*, const QString&, const QString& text ) override
            {
               warned = kind == Kind::Warning && text.contains( "City" );
            }
      };
      auto recorder = QSharedPointer<Recorder>::create();
      US_Notify::setNotifierForTests( recorder );
      bool cleared = false;
      for ( auto edit : previous.findChildren<QLineEdit*>() )
      {
         if ( edit->accessibleName() == "City" )
         {
            edit->clear();
            cleared = edit->text().isEmpty();
         }
      }
      check( cleared, "legacy test leaves city blank before submit" );
      action( &previous, "Finish Registration" )->click();
      US_Notify::setNotifierForTests( {} );
      check( recorder->warned, "legacy validation uses shared warning" );
      previous.close();
      US_RegistrationDialog cancel( true );
      cancel.show();
      app.processEvents();
      int titleSize = 0, headingSize = 0, bodySize = 0;
      for ( auto label : cancel.findChildren<QLabel*>() )
      {
         if ( label->text() == "UltraScan registration" )
         {
            titleSize = label->font().pointSize();
         }
         if ( label->text() == "Register by email" )
         {
            headingSize = label->font().pointSize();
         }
         if ( label->text().startsWith( "Complete all fields" ) )
         {
            bodySize = label->font().pointSize();
         }
      }
      check( titleSize > headingSize && headingSize > bodySize && bodySize > 0,
             "title, heading and instructions have distinct type sizes" );

      auto email = cancel.findChild<QLineEdit*>();
      check( email && email->isVisible() && email->accessibleName() == "Email address", "email entry on desktop" );
      email->setText( "invalid" );
      auto submit = action( &cancel, "Register" );
      check( !submit->isEnabled(), "invalid profile cannot be submitted" );
      for ( auto edit : cancel.findChildren<QLineEdit*>() )
      {
         if ( !edit->isVisible() )
         {
            continue;
         }
         edit->setText( "Sample" );
      }
      auto options = cancel.findChildren<QRadioButton*>();
      check( options.size() == 2 && options.first()->text() == "Academic" && options.first()->isChecked() &&
                !options.last()->isChecked(),
             "academic by default" );
      options.last()->click();
      check( options.last()->isChecked() && !options.first()->isChecked(), "commercial selectable" );
      check( !submit->isEnabled(), "invalid email blocks submission" );
      email->setText( "sample@example.invalid" );
      check( submit->isEnabled(), "complete profile ready" );
      for ( auto edit : cancel.findChildren<QLineEdit*>() )
      {
         if ( !edit->isVisible() )
         {
            continue;
         }
         auto value = edit->text();
         edit->setText( "  " );
         check( !submit->isEnabled(), "each required field blocks blank submission" );
         edit->setText( value );
      }
      auto systems = cancel.findChildren<QCheckBox*>();
      for ( auto system : systems )
      {
         system->setChecked( false );
      }
      check( !submit->isEnabled(), "at least one platform required" );
      for ( auto system : systems )
      {
         system->setChecked( true );
      }
      check( submit->isEnabled(), "multiple platforms accepted" );
      action( &cancel, "Help" )->click();
      auto help = cancel.findChild<QMessageBox*>();
      check( help && help->isVisible() && help->isModal(), "help opens a window-modal action notice" );
      auto details = help->detailedText();
      action( help, "Copy support details" )->click();
      check( !details.isEmpty() && app.clipboard()->text() == details && !details.contains( saved[8] ),
             "copy support details excludes registration email" );
      action( &cancel, "Offline..." )->click();
      action( &cancel, "Back" )->click();
      action( &cancel, "Cancel" )->click();
   }
   check( preferences() == before, "open, restart and cancel preserve saved preferences" );
   check( app.style() == style && app.palette() == palette && app.font() == font && app.styleSheet() == sheet,
          "registration preserves application theme" );
   const auto signedResult = US_Registration::check( artifact );
   check( signedResult.status == US_Registration::Valid, "website artifact" );
   check( US_Registration::check( artifact, signedResult.expiry - 1 ).status == US_Registration::Valid, "before deadline" );
   check( US_Registration::check( artifact, signedResult.expiry ).status == US_Registration::Expired, "at deadline" );
   check( US_Registration::check( artifact, 1 ).status == US_Registration::Future, "future registration" );
   check( US_Registration::check( QByteArray( 4097, 'x' ) ).status == US_Registration::Invalid, "size limit" );
   check( US_Registration::check( "  " + artifact + "\r\n" ).status == US_Registration::Valid, "clipboard whitespace" );
   check( US_Registration::check( "not a file" ).status == US_Registration::Invalid, "bad paste" );
   auto fields = artifact.split( '.' );
   auto header = QByteArray::fromBase64( fields[0], QByteArray::Base64UrlEncoding );
   header.replace( "test", "unknown" );
   fields[0] = header.toBase64( QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals );
   check( US_Registration::check( fields.join( '.' ) ).status == US_Registration::Unsupported, "unknown issuer key" );
   auto changed = artifact;
   changed[100] = changed[100] == 'a' ? 'b' : 'a';
   check( US_Registration::check( changed ).status == US_Registration::Invalid, "altered registration refused" );
   QTimer::singleShot( 0,
                       [&]
                       {
                          auto panel = QApplication::activeModalWidget();
                          if ( !panel )
                          {
                             std::exit( 4 );
                          }
                          panel->grab().save( path + "start.png" );
                          bool instructionsFit = false;
                          for ( auto label : panel->findChildren<QLabel*>() )
                          {
                             if ( label->text().startsWith( "Complete all fields" ) )
                             {
                                instructionsFit =
                                   label->visibleRegion().boundingRect().height() >= label->heightForWidth( label->width() );
                             }
                          }
                          check( instructionsFit, "first-run instructions fit without clipping" );
                          check( action( panel, "Register" )->isDefault() && action( panel, "Offline..." )->isVisible(),
                                 "initial view prioritizes online registration" );
                          action( panel, "Offline..." )->click();
                          app.processEvents();
                          panel->grab().save( path + "offline.png" );
                          action( panel, "Copy" )->click();
                          check( app.clipboard()->text().endsWith( "/register/" ), "offline address copies" );
                          auto input = panel->findChild<QLineEdit*>( "registrationText" );
                          check( input && input->isVisible(), "offline text entry is visible" );
                          app.clipboard()->setText( "bad input" );
                          action( panel, "Paste" )->click();
                          app.processEvents();
                          check( input->text() == "bad input", "paste fills the text box before review" );
                          action( panel, "Review" )->click();
                          app.processEvents();
                          panel->grab().save( path + "invalid.png" );
                          check( action( panel, "Paste" )->isVisible(), "invalid paste keeps retry available" );
                          action( panel, "Back" )->click();
                          action( panel, "Offline..." )->click();
                          check( US_Settings::license() == saved, "restart preserves old settings" );
                          QApplication::clipboard()->setText( QString::fromLatin1( artifact ) );
                          input->paste();
                          check( input->text().toUtf8() == artifact, "native paste uses the text box" );
                          action( panel, "Review" )->click();
                          app.processEvents();
                          panel->grab().save( path + "ready.png" );
                          action( panel, "Finish Registration" )->click();
                       } );
   check( US_RegistrationDialog::allowStartup(), "paste and continue without restart" );
   check( US_Registration::current().status == US_Registration::Valid, "offline readback" );
   check( US_RegistrationDialog::allowStartup(), "next launch needs no prompt" );
   check( US_Registration::install( changed ).status == US_Registration::Invalid &&
             US_Registration::current().term == signedResult.term,
          "failed replacement preserves registration" );
   saved << legacy[1] << legacy[2];
   US_Settings::set_license( saved );
   check( US_License_t::isValid( error ) == US_License_t::OK, "old validator accepts legacy website reply" );
   check( US_Registration::install( artifact ).status == US_Registration::Valid && US_Settings::license() == saved,
          "both formats coexist" );
   US_RegistrationDialog panel;
   panel.show();
   app.processEvents();
   app.processEvents();
   check( action( &panel, "Close" )->isDefault() && action( &panel, "Update Profile" )->isVisible(),
          "active registration needs no approval" );
   panel.grab().save( path + "registered.png" );
   check( !panel.findChild<QScrollArea*>()->verticalScrollBar()->isVisible(), "registered view fits its initial size" );
   QMimeData files;
   files.setUrls( { QUrl::fromLocalFile( path + "registration" ) } );
   QDragEnterEvent enter( QPoint( 25, 25 ), Qt::CopyAction, &files, Qt::LeftButton, Qt::NoModifier );
   QApplication::sendEvent( &panel, &enter );
   QDropEvent drop( QPointF( 25, 25 ), Qt::CopyAction, &files, Qt::LeftButton, Qt::NoModifier );
   QApplication::sendEvent( &panel, &drop );
   check( drop.isAccepted() && !action( &panel, "Finish Registration" )->isHidden(), "file drop and review" );
   panel.reject();
   check( US_Settings::license() == saved, "cancel keeps original" );
   QFile file( US_Registration::directory() + "/current" );
   if ( !file.open( QIODevice::WriteOnly ) )
   {
      return 2;
   }
   file.write( "interrupted" );
   file.close();
   check( US_Registration::current().term == signedResult.term, "restore last valid registration" );
   const auto renewed = read( path + "renewed" );
   QLockFile  lock( US_Registration::directory() + "/import.lock" );
   check( lock.tryLock() && US_Registration::install( renewed ).status == US_Registration::WriteError &&
             US_Registration::current().term == signedResult.term,
          "concurrent import preserves usable backup" );
   lock.unlock();
   auto next = US_Registration::install( renewed );
   check( next.status == US_Registration::Valid && next.expiry > signedResult.expiry && next.term != signedResult.term,
          "website renewal applied" );
   check( US_Registration::install( artifact ).status == US_Registration::Older && US_Registration::current().term == next.term,
          "older replacement rejected" );
   US_GuiSettings::set_fontSize( 18 );
   US_Theme::apply();
   US_License            oldForm;
   US_RegistrationDialog newForm( true );
   for ( QWidget* form : QList<QWidget*>{ &oldForm, &newForm } )
   {
      form->show();
      app.processEvents();
      form->grab().save( path + ( form == &oldForm ? "legacy-18.png" : "start-18.png" ) );
      form->resize( 480, 320 );
      app.processEvents();
      form->grab().save( path + ( form == &oldForm ? "legacy-small.png" : "start-small.png" ) );
      auto area = form->findChild<QScrollArea*>();
      check( area && ( form == &oldForm ? area->verticalScrollBar()->maximum() > 0 : area->verticalScrollBar()->maximum() == 0 ) &&
                !area->horizontalScrollBar()->isVisible(),
             "large type fits without horizontal scrolling and only legacy needs vertical scrolling" );
      bool fits = true;
      for ( auto button : form->findChildren<QPushButton*>() )
      {
         if ( button->isVisible() && button->width() < button->fontMetrics().horizontalAdvance( button->text() ) )
         {
            fits = false;
         }
      }
      check( fits, "large type button captions fit" );
      if ( form == &newForm )
      {
         action( form, "Offline..." )->click();
         form->resize( 480, 320 );
         app.processEvents();
         form->grab().save( path + "offline-small.png" );
         check( form->width() <= 480 && !area->horizontalScrollBar()->isVisible() && !area->verticalScrollBar()->isVisible(),
                "offline actions fit small window" );
         app.clipboard()->setText( QString::fromUtf8( renewed ) );
         action( form, "Paste" )->click();
         action( form, "Review" )->click();
         form->resize( 480, 320 );
         app.processEvents();
         auto activate     = action( form, "Finish Registration" );
         auto restart      = action( form, "Back" );
         auto cancelButton = action( form, "Cancel" );
         check( activate->isVisible() && form->width() <= 480 &&
                   activate->width() >= activate->fontMetrics().horizontalAdvance( activate->text() ) &&
                   restart->y() == cancelButton->y() && qAbs( restart->width() - cancelButton->width() ) <= 1 &&
                   activate->geometry().bottom() < restart->y() && restart->geometry().right() < action( form, "Help" )->x() &&
                   action( form, "Help" )->geometry().right() < cancelButton->x() &&
                   cancelButton->geometry().bottom() < form->height(),
                "activation and shared footer fit at 480 pixels" );
         form->grab().save( path + "ready-small.png" );
         restart->click();
         check( cancelButton->text() == "Close" && cancelButton->isDefault() && action( form, "Update Profile" )->isVisible() &&
                   action( form, "Offline..." )->isVisible(),
                "start over returns to the main screen" );
      }
      form->close();
   }
   return 0;
}
