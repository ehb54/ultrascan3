//! \file us_passwd.cpp
#include "us_passwd.h"
#include "us_credential_source.h"
#include "us_db_provider.h"
#include "us_notify.h"
#include "us_session.h"
#include <QApplication>

// Window to anchor (and center) the password dialogs against: the owner's
// top-level window if it has a parent, otherwise the currently active window.
// US_Passwd objects are normally created parentless on the stack and never
// shown, so using 'this' as the parent makes Qt center the dialog over an
// unshown 0,0-positioned widget, i.e. in the top-left corner of the screen.
static QWidget* anchor_window( QWidget* self )
{
   QWidget* p = self->parentWidget();
   if ( p )
   {
      return p->window();
   }
   return QApplication::activeWindow(); // may be nullptr -> centered on screen
}

namespace
{
// Asks for the master password with a dialog until one matches or the
// person cancels.
class DialogSource : public US_CredentialSource
{
   public:
      explicit DialogSource( QWidget* anchor ) : anchor( anchor )
      {
      }

      bool available() const override
      {
         return true;
      }

      Outcome request( const QString&, int, QString& secret ) override
      {
         bool ok = false;
         secret  = QInputDialog::getText( anchor,
                                         US_Passwd::tr( "Master Password" ),
                                         US_Passwd::tr( "Please input your Master Password" ),
                                         QLineEdit::Password,
                                         QString(),
                                         &ok );
         return ok ? Outcome::Provided : Outcome::Cancelled;
      }

      void rejected() override
      {
         US_Notify::information( anchor, US_Passwd::tr( "Password Error" ), US_Passwd::tr( "The password is incorrect." ) );
      }

      int maxAttempts() const override
      {
         return 0;
      }

   private:
      QWidget* anchor;
};
} // namespace

namespace
{
// The result's description, with the failed step when the shared cache failed.
QString explain( const US_Session& session, US_Session::Result result )
{
   const QString text = US_Session::describe( result );
   return result == US_Session::Result::StorageFailed ? text + "\n\n" + session.storageError() : text;
}
} // namespace

QString US_Passwd::getPasswd( void )
{
   US_Session& session = US_Session::instance();

   // If the pw is in global memory, return it
   if ( session.isUnlocked() )
   {
      return session.masterKey();
   }

   // A command-line tool that set prompt sources unlocks without a dialog.
   if ( session.hasPromptSources() )
   {
      const US_Session::Result result = session.unlockWithPromptSources();
      if ( result != US_Session::Result::Ok )
      {
         US_Notify::critical( anchor_window( this ), tr( "Password Error" ), explain( session, result ) );
         return QString();
      }
      return session.masterKey();
   }

   // A headless run has no one to answer the password dialog.
   if ( qApp != nullptr && qApp->property( US_Notify::HeadlessProperty ).toBool() )
   {
      US_Notify::critical( anchor_window( this ),
                           tr( "Password Error" ),
                           tr( "The master password is not available to this headless run; "
                               "start UltraScan to unlock the database, or use --no-db" ) );
      return QString();
   }

   // See if the master pasword has been set
   if ( !US_Session::isPasswordSet() )
   {
      US_Notify::information( anchor_window( this ), tr( "Password Error" ), tr( "The Master Password has not been set." ) );

      return QString();
   }

   // Ask until the password matches or the user cancels; unlock caches it.
   DialogSource             dialog( anchor_window( this ) );
   const US_Session::Result result = session.unlock( dialog );
   if ( result != US_Session::Result::Ok )
   {
      if ( result == US_Session::Result::StorageFailed )
      {
         US_Notify::critical( anchor_window( this ), tr( "Password Error" ), explain( session, result ) );
      }
      else if ( result != US_Session::Result::Cancelled )
      {
         US_Notify::information( anchor_window( this ), tr( "Password Error" ), US_Session::describe( result ) );
      }
      return QString();
   }

   return session.masterKey();
}


QMap<QString, QString> US_Passwd::getPasswd_auditTrail( QString title, QString i_text, QString user_s )
{
   QMap<QString, QString> form_map;
   QString                pw;

   // What proves who is signing: the master password unless configured otherwise
   const QSharedPointer<IUS_SecurityProvider> security    = US_Session::instance().securityProvider();
   const QString                              unavailable = security->signingUnavailableReason();
   if ( !unavailable.isEmpty() )
   {
      US_Notify::information( anchor_window( this ), tr( "Password Error" ), unavailable );

      return form_map;
   }
   const QString   secret_label = security->signingLabel().isEmpty() ? QString() : security->signingLabel() + ":";
   US_DialogPrompt prompt( anchor_window( this ) );

   bool reject_chosen = false;

   int             failedAttempts = 0;
   while ( true )
   {
      QDialog dialog( anchor_window( this ) );
      dialog.setWindowTitle( title );
      QFont        font_d = dialog.property( "font" ).value<QFont>();
      QFontMetrics fm( font_d );
      int          pixelsWide = fm.horizontalAdvance( dialog.windowTitle() );
      dialog.setMinimumWidth( pixelsWide * 3 );
      QFormLayout form( &dialog );

      // Add some text above the fields
      form.addRow( new QLabel( i_text ) );

      // Add the lineEdits with their respective labels
      QList<QLineEdit*> fields;
      QStringList       form_labels = { "User:", "Comment:" };
      QLineEdit*        secret_edit = nullptr;
      if ( !secret_label.isEmpty() )
      {
         form_labels << secret_label;
      }
      for ( int i = 0; i < form_labels.size(); ++i )
      {
         QLineEdit* lineEdit = us_lineedit();

         QLabel*    label = us_label( form_labels[i] );

         lineEdit->setObjectName( form_labels[i] );
         lineEdit->setAccessibleName( form_labels[i].left( form_labels[i].length() - 1 ) );
         label->setBuddy( lineEdit );

         if ( form_labels[i] == secret_label )
         {
            lineEdit->setEchoMode( QLineEdit::Password );
            secret_edit = lineEdit;
         }


         if ( form_labels[i] == "User:" )
         {
            lineEdit->setText( user_s );
            us_setReadOnly( lineEdit, true );
         }

         form.addRow( label, lineEdit );

         fields << lineEdit;
      }
      //for e-Sigs, add RadioButtons Approve | Reject
      QList<QRadioButton*> fields_radio;
      QStringList          form_labels_radio = { "Approve", "Reject" };
      if ( title.contains( "GMP e-Signing Form" ) )
      {
         QHBoxLayout* hLayout = new QHBoxLayout();
         for ( int i = 0; i < form_labels_radio.size(); ++i )
         {
            QRadioButton* radioB = new QRadioButton( form_labels_radio[i] );
            radioB->setObjectName( form_labels_radio[i] );

            if ( form_labels_radio[i] == QString( "Approve" ) )
            {
               radioB->setChecked( true );
            }

            hLayout->addWidget( radioB );
            fields_radio << radioB;
         }
         form.addRow( "DECISION:", hLayout );
      }
      // Add some standard buttons (Cancel/Ok) at the bottom of the dialog
      QDialogButtonBox buttonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Horizontal, &dialog );
      form.addRow( &buttonBox );
      connect( &buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept );
      connect( &buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );

      // Show the dialog as modal
      if ( dialog.exec() == QDialog::Accepted )
      {
         // If the user didn't dismiss the dialog, do something with the fields
         foreach ( QLineEdit* lineEdit, fields )
         {
            // The password is checked here and never returned to the caller.
            if ( lineEdit == secret_edit )
            {
               pw = lineEdit->text();
               continue;
            }
            qDebug() << "Audit form field:" << lineEdit->objectName();

            form_map[lineEdit->objectName()] = lineEdit->text();
         }
         //for e-Sigs, capture Approve/Reject status to form_map
         foreach ( QRadioButton* radioB, fields_radio )
         {
            if ( radioB->isChecked() )
            {
               qDebug() << "RadioB checked-- " << radioB->objectName();
               form_map["Decision:"] = radioB->objectName();
            }
         }
      }
      else
      {
         form_map.clear();
         reject_chosen = true;
      }

      //break if Cancelled
      if ( reject_chosen )
      {
         break;
      }

      if ( form_map.value( "Comment:" ).trimmed().isEmpty() )
      {
         form_map.clear();
         US_Notify::critical( anchor_window( this ), tr( "Comment Required" ), tr( "Enter a comment before signing." ) );
         continue;
      }

      // Check the password; a sign-off never uses or updates the cached unlock.
      const US_SigningResult confirmation = security->reconfirm( title, pw, prompt );

      if ( confirmation.status() == US_SigningResult::Status::Unavailable )
      {
         US_Notify::critical( anchor_window( this ), tr( "Signing Unavailable" ), confirmation.message() );
         form_map.clear();
         break;
      }

      if ( confirmation.isConfirmed() )
      {
         form_map["ConfirmMethod"] = confirmation.method();
         break;
      }

      form_map.clear();
      US_Notify::critical( anchor_window( this ), tr( "Signature Refused" ), confirmation.message() );
      if ( ++failedAttempts >= 3 )
      {
         break;
      }
   }


   return form_map;
}
