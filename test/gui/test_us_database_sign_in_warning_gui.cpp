//! \file test_us_database_sign_in_warning_gui.cpp
// Database Setup signs in to a server account profile without a question about
// the database in use, since a setup sign-in starts and ends no session, and says why a
// sign-in failed. It needs no server: the password box is closed, or the
// connection is refused at a closed port.

#include "us3_gui_test_main.h"

#include <QComboBox>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QTimer>

#include "us_database.h"
#include "us_notify.h"
#include "us_session.h"
#include "us_settings.h"

namespace
{
class AskedNotifier : public US_Notifier
{
   public:
      void notify( Kind, QWidget*, const QString&, const QString& ) override
      {
      }

      bool confirm( QWidget*, const QString& title, const QString& text, Choices ) override
      {
         questions << title + ": " + text;
         return agree;
      }

      QStringList questions;
      bool        agree = false;
};
} // namespace

class US_DatabaseSignInWarningTest : public QObject
{
      Q_OBJECT

      QPointer<QWidget>             answered;
      QTimer                        timer;
      QSharedPointer<AskedNotifier> notifier;
      int                           asked = 0; //!< Password boxes shown
      QString                       typed;     //!< What to answer a password box with; empty closes it
      QStringList                   shown;     //!< Text of each message box

      static constexpr const char*  current_name = "Current database";

      //! The window as a person left it: a network sign-in to the current database
      //! \param current_host The server of the database UltraScan is using now
      US_Database*                  open( const QString& host, const QString& current_host = "current.example.invalid" )
      {
         US_Settings::set_UltraScanPW( {} );
         US_Settings::set_databases( {} );
         US_Settings::set_defaultDB( { current_name,
                                       "alice",
                                       "current_db",
                                       current_host,
                                       "",
                                       "",
                                       "alice@example.invalid",
                                       "",
                                       "",
                                       "aaaaaaaa-0000-0000-0000-000000000001",
                                       "directory" } );
         notifier.reset( new AskedNotifier );
         US_Notify::setNotifierForTests( notifier );
         asked = 0;
         typed.clear();
         shown.clear();

         auto* window = new US_Database;
         window->show();
         // Fields in the order the window creates them: description, user, (password),
         // database, host, email
         const QList<QLineEdit*> fields = window->findChildren<QLineEdit*>();
         fields[0]->setText( current_name );
         fields[1]->setText( "alice" );
         fields[3]->setText( "current_db" );
         fields[4]->setText( host );
         fields[5]->setText( "alice@example.invalid" );
         return window;
      }

   private slots:
      void initTestCase()
      {
         // Close the password box and any other message the window shows.
         connect( &timer,
                  &QTimer::timeout,
                  this,
                  [this]
                  {
                     QWidget* modal = QApplication::activeModalWidget();
                     if ( modal == nullptr || modal == answered )
                     {
                        return;
                     }
                     answered = modal;
                     if ( auto* ask = qobject_cast<QInputDialog*>( modal ) )
                     {
                        asked++;
                        if ( typed.isEmpty() )
                        {
                           ask->reject();
                           return;
                        }
                        ask->setTextValue( typed );
                        ask->accept();
                     }
                     else if ( auto* box = qobject_cast<QMessageBox*>( modal ) )
                     {
                        // macOS shows no title, so only the text is kept.
                        shown << box->text();
                        box->accept();
                     }
                  } );
         timer.start( 10 );
      }

      void cleanup()
      {
         US_Notify::setNotifierForTests( {} );
      }

      void explicitMasterPasswordDoesNotInheritDirectory()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );
         auto*              window  = open( "current.example.invalid" );
         auto*              methods = window->findChild<QComboBox*>();
         QVERIFY( methods );
         US_Settings::set_securityProvider( "directory" );
         methods->setCurrentIndex( methods->findData( QString() ) );
         auto*      password  = window->findChildren<QLineEdit*>().at( 2 );
         const bool inherited = !password->isEnabled();
         methods->setCurrentIndex( methods->findData( "master-password" ) );
         US_Settings::set_securityProvider( {} );
         QVERIFY( inherited );
         QVERIFY( password->isEnabled() );
         QCOMPARE( methods->currentData().toString(), QString( "master-password" ) );
         delete window;
      }

      void changingMethodPreservesTypedPasswordsAndActiveProvider()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );
         auto*              window  = open( "current.example.invalid" );
         const auto         active  = US_Session::instance().securityProvider();
         auto*              methods = window->findChild<QComboBox*>();
         const auto         fields  = window->findChildren<QLineEdit*>();
         QVERIFY( methods );
         QCOMPARE( fields.size(), 7 );
         methods->setCurrentIndex( methods->findData( QString() ) );
         QCOMPARE( US_Session::instance().securityProvider(), active );
         fields[2]->setText( "database draft" );
         fields[6]->setText( "investigator draft" );
         methods->setCurrentIndex( methods->findData( "directory" ) );
         QVERIFY( !fields[2]->isEnabled() );
         methods->setCurrentIndex( methods->findData( QString() ) );
         QCOMPARE( fields[2]->text(), QString( "database draft" ) );
         QCOMPARE( fields[6]->text(), QString( "investigator draft" ) );
         delete window;
      }

      void signingInToAnotherDatabaseAsksNoQuestionBeforeThePassword()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );

         auto*              window = open( "another.example.invalid" );
         QVERIFY( QMetaObject::invokeMethod( window, "check_add" ) );

         QCOMPARE( notifier->questions.size(), 0 );
         QCOMPARE( asked, 1 );
         QCOMPARE( US_Settings::defaultDB().value( 2 ), QString( "current_db" ) );
         delete window;
      }

      void theCurrentDatabaseAsksNoQuestionBeforeThePassword()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );

         auto*              window = open( "current.example.invalid" );
         QVERIFY( QMetaObject::invokeMethod( window, "check_add" ) );

         QCOMPARE( notifier->questions.size(), 0 );
         QCOMPARE( asked, 1 );
         delete window;
      }

      void aClosedPasswordBoxIsNotReportedAsAFailure()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );

         auto*              window = open( "127.0.0.1:1", "127.0.0.1:1" );
         bool               ok     = true;
         QVERIFY( QMetaObject::invokeMethod( window, "test_connect", Q_RETURN_ARG( bool, ok ) ) );

         QVERIFY( !ok );
         QCOMPARE( asked, 1 );
         QVERIFY2( shown.isEmpty(), qPrintable( shown.join( " / " ) ) );
         delete window;
      }

      void aFailedTestSaysWhyTheSignInFailed()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );

         // Nothing listens on port 1, so the password is never checked.
         auto*              window = open( "127.0.0.1:1", "127.0.0.1:1" );
         typed                     = "synthetic";
         bool ok                   = true;
         QVERIFY( QMetaObject::invokeMethod( window, "test_connect", Q_RETURN_ARG( bool, ok ) ) );

         QVERIFY( !ok );
         QCOMPARE( asked, 1 );
         QCOMPARE( shown.size(), 1 );
         QVERIFY2( shown.first().contains( "127.0.0.1" ), qPrintable( shown.first() ) );
         delete window;
      }

      void aFailedSaveSaysWhyBeforeTheSaveMessage()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );

         auto*              window = open( "127.0.0.1:1", "127.0.0.1:1" );
         typed                     = "synthetic";
         QVERIFY( QMetaObject::invokeMethod( window, "check_add" ) );

         QCOMPARE( asked, 1 );
         QCOMPARE( shown.size(), 2 );
         QVERIFY2( shown.first().contains( "127.0.0.1" ), qPrintable( shown.first() ) );
         QVERIFY2( shown.last().contains( "cannot be saved" ), qPrintable( shown.last() ) );
         delete window;
      }
};

US3_GUI_TEST_MAIN( US_DatabaseSignInWarningTest )
#include "test_us_database_sign_in_warning_gui.moc"
