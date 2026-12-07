//! \file test_us_database_setup_live.cpp
// Database Setup on a machine with no master password, with a secret command
// configured: enter a database, test it, save it. It needs the disposable
// server of test/utils/run_person_verifier_live.sh and skips without it.

#include "us3_gui_test_main.h"

#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QTimer>

#include "us_database.h"
#include "us_session.h"
#include "us_settings.h"

class US_DatabaseSetupLiveTest : public QObject
{
      Q_OBJECT

      QStringList       messages;
      QPointer<QWidget> answered;
      QTimer            timer;

   private slots:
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

         // Close each message the window shows, and keep its text.
         connect( &timer,
                  &QTimer::timeout,
                  this,
                  [this]
                  {
                     auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() );
                     if ( box != nullptr && box != answered )
                     {
                        answered = box;
                        messages << box->text();
                        box->accept();
                     }
                  } );
         timer.start( 10 );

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
};

US3_GUI_TEST_MAIN( US_DatabaseSetupLiveTest )
#include "test_us_database_setup_live.moc"
