//! \file test_us_database_setup_live.cpp
// Database Setup on a machine with no master password, with a secret command
// configured: enter a database, test it, save it. It needs the disposable
// server of test/utils/run_person_verifier_live.sh and skips without it.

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

      bool confirm( QWidget*, const QString&, const QString& text, Choices ) override
      {
         questions << text;
         return true;
      }

      QStringList questions;
};
} // namespace

class US_DatabaseSetupLiveTest : public QObject
{
      Q_OBJECT

      QStringList       messages;
      QPointer<QWidget> answered;
      QTimer            timer;
      QString           typed; //!< What to answer a password box with
      int               asked = 0;

   private slots:
      void initTestCase()
      {
         // Close each message the window shows, and keep its text.
         connect( &timer,
                  &QTimer::timeout,
                  this,
                  [this]
                  {
                     auto* ask = qobject_cast<QInputDialog*>( QApplication::activeModalWidget() );
                     if ( ask != nullptr && ask != answered )
                     {
                        answered = ask;
                        asked++;
                        ask->setTextValue( typed );
                        ask->accept();
                     }
                     auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() );
                     if ( box != nullptr && box != answered )
                     {
                        answered = box;
                        messages << box->text();
                        box->accept();
                     }
                  } );
         timer.start( 10 );
      }

      void setsUpADatabaseWithoutAMasterPassword()
      {
         const QString host = qEnvironmentVariable( "US3_VERIFY_DB_HOST" );
         if ( host.isEmpty() )
         {
            QSKIP( "US3_VERIFY_DB_HOST not set" );
         }
         qputenv( "US_SECURITY_PROVIDER", "keychain" );
         qputenv( "US_SECRET_COMMAND", qgetenv( "US3_VERIFY_SECRET_COMMAND" ) );
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );
         US_Settings::set_UltraScanPW( {} );
         US_Settings::set_databases( {} );
         US_Settings::set_defaultDB( {} );

         auto* window = new US_Database;
         window->show();
         QVERIFY2( window->isVisible(), qPrintable( messages.join( " / " ) ) );

         // In the order the window creates them
         const QList<QLineEdit*> fields = window->findChildren<QLineEdit*>();
         QCOMPARE( fields.size(), 7 );
         QVERIFY( !fields[2]->isEnabled() );
         QVERIFY( !fields[6]->isEnabled() );
         fields[0]->setText( "Disposable" );
         fields[1]->setText( qEnvironmentVariable( "US3_VERIFY_SHARED_USER" ) );
         fields[3]->setText( qEnvironmentVariable( "US3_VERIFY_DB_NAME" ) );
         fields[4]->setText( host );
         fields[5]->setText( "alice@example.invalid" );

         QVERIFY( QMetaObject::invokeMethod( window, "check_add" ) );
         QVERIFY2( messages.contains( "The connection was successful." ), qPrintable( messages.join( " / " ) ) );

         const QStringList saved = US_Settings::defaultDB();
         QCOMPARE( saved.size(), 10 );
         QCOMPARE( saved.at( 9 ), QString( "aaaaaaaa-0000-0000-0000-000000000001" ) );
         for ( int at : { 4, 5, 7, 8 } )
         {
            QVERIFY( saved.at( at ).isEmpty() );
         }
         QCOMPARE( US_Settings::us_inv_name(), QString( "Shared, Alice" ) );
         QVERIFY( US_Session::instance().masterKey().isEmpty() );
         delete window;
      }

      void setsUpADirectoryDatabaseAskingForThePasswordOnce()
      {
         const QString host = qEnvironmentVariable( "US3_VERIFY_DB_HOST" );
         if ( host.isEmpty() )
         {
            QSKIP( "US3_VERIFY_DB_HOST not set" );
         }
         // A new desktop: no master password, no profiles, nothing chosen.
         qunsetenv( "US_SECURITY_PROVIDER" );
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );
         US_Settings::set_UltraScanPW( {} );
         US_Settings::set_databases( {} );
         US_Settings::set_defaultDB( {} );
         messages.clear();
         typed = qEnvironmentVariable( "US3_VERIFY_PAM_PASSWORD" );

         auto* window = new US_Database;
         window->show();
         // A window that closed itself would be deleted by now.
         const QPointer<US_Database> alive( window );
         QTest::qWait( 50 );
         QVERIFY( !alive.isNull() && alive->isVisible() );
         const QList<QLineEdit*> fields  = window->findChildren<QLineEdit*>();
         auto*                   sign_in = window->findChild<QComboBox*>();
         QVERIFY( sign_in != nullptr );
         QCOMPARE( sign_in->currentText(), QString( "Use default" ) );
         QVERIFY( fields[2]->isEnabled() );
         sign_in->setCurrentIndex( sign_in->findData( "directory" ) );
         QVERIFY( !fields[2]->isEnabled() );
         QVERIFY( !fields[6]->isEnabled() );
         fields[0]->setText( "Directory" );
         fields[1]->setText( qEnvironmentVariable( "US3_VERIFY_PAM_USER" ) );
         fields[3]->setText( qEnvironmentVariable( "US3_VERIFY_DB_NAME" ) );
         fields[4]->setText( host );
         fields[5]->setText( "pat@example.invalid" );

         QVERIFY( QMetaObject::invokeMethod( window, "check_add" ) );
         QVERIFY2( messages.contains( "The connection was successful." ), qPrintable( messages.join( " / " ) ) );
         QCOMPARE( asked, 1 );

         const QStringList saved = US_Settings::defaultDB();
         QCOMPARE( saved.size(), 11 );
         QCOMPARE( saved.at( 10 ), QString( "directory" ) );
         QCOMPARE( saved.at( 9 ), QString( "dddddddd-0000-0000-0000-000000000004" ) );
         for ( int at : { 4, 5, 7, 8 } )
         {
            QVERIFY( saved.at( at ).isEmpty() );
         }
         QCOMPARE( US_Settings::us_inv_name(), QString( "Pam, Pat" ) );
         US_Session::instance().securityProvider()->signOut();
         delete window;
      }

      void signingInToAnotherDirectoryDatabaseAsksForThePasswordOnceAndNoQuestion()
      {
         const QString host = qEnvironmentVariable( "US3_VERIFY_DB_HOST" );
         if ( host.isEmpty() )
         {
            QSKIP( "US3_VERIFY_DB_HOST not set" );
         }
         qunsetenv( "US_SECURITY_PROVIDER" );
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );
         US_Settings::set_UltraScanPW( {} );
         US_Settings::set_databases( {} );
         // UltraScan is using another directory database now
         US_Settings::set_defaultDB( { "In use",
                                       "someone",
                                       "other_db",
                                       "other.example.invalid",
                                       "",
                                       "",
                                       "someone@example.invalid",
                                       "",
                                       "",
                                       "eeeeeeee-0000-0000-0000-000000000005",
                                       "directory" } );
         QSharedPointer<AskedNotifier> notifier( new AskedNotifier );
         US_Notify::setNotifierForTests( notifier );
         messages.clear();
         asked = 0;
         typed = qEnvironmentVariable( "US3_VERIFY_PAM_PASSWORD" );

         auto* window = new US_Database;
         window->show();
         const QList<QLineEdit*> fields = window->findChildren<QLineEdit*>();
         fields[0]->setText( "Directory" );
         fields[1]->setText( qEnvironmentVariable( "US3_VERIFY_PAM_USER" ) );
         fields[3]->setText( qEnvironmentVariable( "US3_VERIFY_DB_NAME" ) );
         fields[4]->setText( host );
         fields[5]->setText( "pat@example.invalid" );

         QVERIFY( QMetaObject::invokeMethod( window, "check_add" ) );
         US_Notify::setNotifierForTests( {} );
         QVERIFY2( messages.contains( "The connection was successful." ), qPrintable( messages.join( " / " ) ) );
         QCOMPARE( asked, 1 );
         QCOMPARE( notifier->questions.size(), 0 );
         US_Session::instance().securityProvider()->signOut();
         delete window;
      }
};

US3_GUI_TEST_MAIN( US_DatabaseSetupLiveTest )
#include "test_us_database_setup_live.moc"
