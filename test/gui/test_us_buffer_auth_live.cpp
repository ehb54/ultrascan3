//! \file test_us_buffer_auth_live.cpp
// The New Buffer panel's new-component action against a real server: the saved
// profile, US_DB2, the US3 stored procedures and the default authentication
// provider. Alice is the profile's person and Bob the selected investigator.
//
// It changes user levels and adds components, so it needs a disposable
// database; run_buffer_auth_live.sh makes one. It skips without
// US3_AUTH_LIVE_DB_HOST. With US3_AUTH_LIVE_MANUAL=1 it instead opens the
// panel for a person to try.

#include "us3_gui_test_main.h"

#include <QCheckBox>
#include <QDialog>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSharedPointer>
#include <QStringList>
#include <QVBoxLayout>
#include <memory>

#include "us_buffer.h"
#include "us_component_dialog_driver.h"
#include "us_crypto.h"
#include "us_db2.h"
#include "us_master_password_provider.h"
#include "us_notify.h"
#include "us_session.h"

#ifndef NO_DB
namespace
{
const QString master      = "synthetic-master";
const QString secret      = "synthetic-person-password";
const QString alice_guid  = "aaaaaaaa-0000-0000-0000-000000000001";
const QString bob_guid    = "bbbbbbbb-0000-0000-0000-000000000002";
const QString admin_guid  = "cccccccc-0000-0000-0000-000000000003";
const QString alice_email = "alice@example.invalid";

class RecordingNotifier : public US_Notifier
{
   public:
      void notify( Kind, QWidget*, const QString& title, const QString& text ) override
      {
         messages << title + ": " + text.simplified();
         qInfo().noquote() << "  shown:" << messages.last();
      }

      QStringList messages;
};

class ScriptedAuthentication : public US_MasterPasswordProvider
{
   public:
      explicit ScriptedAuthentication( const US_AuthenticationResult& answer ) : answer( answer )
      {
      }

      US_AuthenticationResult identify( IUS_DB2& ) override
      {
         return answer;
      }

      US_AuthenticationResult answer;
};

// Install a backend that gives whatever answer holds when it is asked.
void substituteAuthentication( const US_AuthenticationResult& answer )
{
   US_Session::instance().setSecurityProvider( QSharedPointer<ScriptedAuthentication>( new ScriptedAuthentication( answer ) ) );
}
} // namespace
#endif

class US_BufferAuthLiveTest : public QObject
{
      Q_OBJECT

#ifndef NO_DB
   private:
      US_DB2                              admin;
      std::unique_ptr<US_SessionOverride> session;
      QSharedPointer<RecordingNotifier>   notifier;
      QString                             host;
      int                                 alice = 0;
      int                                 bob   = 0;

      int                                 number( const QString& sql )
      {
         admin.rawQuery( sql );
         return admin.next() ? admin.value( 0 ).toInt() : -1;
      }
      void setLevel( const QString& guid, int level )
      {
         admin.rawQuery( QString( "UPDATE people SET userlevel = %1 WHERE personGUID = '%2'" ).arg( level ).arg( guid ) );
         QCOMPARE( number( QString( "SELECT userlevel FROM people WHERE personGUID = '%1'" ).arg( guid ) ), level );
      }
      int stored( const QString& name )
      {
         return number( QString( "SELECT COUNT(*) FROM bufferComponent WHERE description = '%1'" ).arg( name ) );
      }
      // Bob is picked in the investigator dialog; Alice stays signed in.
      void selectBob( int level )
      {
         setLevel( bob_guid, level );
         US_Settings::set_us_inv_ID( bob );
         US_Settings::set_us_inv_level( level );
         US_Settings::set_us_inv_name( "Selected, Bob" );
      }
      QString lastMessage() const
      {
         return notifier->messages.value( notifier->messages.size() - 1 );
      }

   private slots:
      void initTestCase()
      {
         host = qEnvironmentVariable( "US3_AUTH_LIVE_DB_HOST" );
         if ( host.isEmpty() )
         {
            QSKIP( "US3_AUTH_LIVE_DB_HOST not set; see run_buffer_auth_live.sh" );
         }
         // A save rewrites etc/bufferComponents.xml beside the application.
         QVERIFY2( !QFileInfo( US_Settings::appBaseDir() + "/etc" ).isSymLink(),
                   "etc/ links to the source tree here; use run_buffer_auth_live.sh" );
         const QString database = qEnvironmentVariable( "US3_AUTH_LIVE_DB_NAME" );
         const QString user     = qEnvironmentVariable( "US3_AUTH_LIVE_DB_USER" );
         const QString password = qEnvironmentVariable( "US3_AUTH_LIVE_DB_PASSWORD" );
         QString       error;
         QVERIFY2( admin.connectAuthenticated( host,
                                               database,
                                               qEnvironmentVariable( "US3_AUTH_LIVE_ADMIN_USER" ),
                                               qEnvironmentVariable( "US3_AUTH_LIVE_ADMIN_PASSWORD" ),
                                               admin_guid,
                                               secret,
                                               error ),
                   qPrintable( error ) );
         alice = number( QString( "SELECT personID FROM people WHERE personGUID = '%1'" ).arg( alice_guid ) );
         bob   = number( QString( "SELECT personID FROM people WHERE personGUID = '%1'" ).arg( bob_guid ) );
         QVERIFY( alice > 0 && bob > 0 && alice != bob );

         // The profile as us_config saves it, for Alice.
         const QStringList account = US_Crypto::encrypt( password, master );
         const QStringList person  = US_Crypto::encrypt( secret, master );
         const QStringList profile{ "Disposable", user,        database,  host,      account[0],
                                    account[1],   alice_email, person[0], person[1], alice_guid };
         US_Settings::set_databases( { profile } );
         US_Settings::set_defaultDB( profile );
      }

      void init()
      {
         session.reset( new US_SessionOverride( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) ) );
         QVERIFY( US_Session::instance().storeMasterPassword( master ) );
         notifier.reset( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         setLevel( alice_guid, 2 );
         selectBob( 0 );
      }

      void cleanup()
      {
         US_Notify::setNotifierForTests( {} );
         US_Session::instance().setProvider( {} );
         session.reset();
      }

      void theRealProviderIdentifiesAliceNotTheSelectedInvestigator()
      {
         auto db = US_Session::instance().openDatabase();
         QVERIFY2( db->lastErrno() == US_DB2::OK, qPrintable( db->lastError() ) );
         // The instance comes from the connection, so settings that change
         // after it opened do not relabel it. The provider is taken first:
         // asking the session again after the change would end this sign-in,
         // as moving to another database does.
         const auto        provider = US_Session::instance().securityProvider();
         const QStringList profile  = US_Settings::defaultDB();
         QStringList       other    = profile;
         other[2]                   = "another_database";
         US_Settings::set_defaultDB( other );
         const auto actor = provider->identify( *db );
         US_Settings::set_defaultDB( profile );

         qInfo() << "  actor: person" << actor.personID() << "level" << actor.userLevel() << "instance" << actor.instance()
                 << "| Alice" << alice << "Bob (selected)" << bob;
         QVERIFY2( actor.isAuthenticated(), qPrintable( actor.message() ) );
         QCOMPARE( actor.personID(), alice );
         QCOMPARE( actor.userLevel(), 2 );
         QCOMPARE( actor.instance(), host + "/" + qEnvironmentVariable( "US3_AUTH_LIVE_DB_NAME" ) );
      }

      void aliceAtLevelTwoSavesWhileBobAtLevelZeroIsSelected()
      {
         int             investigator = bob;
         int             from_db      = 1;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );

         QVERIFY( us3_test::createComponent( panel, "live-alice-allowed" ) );
         QCOMPARE( stored( "live-alice-allowed" ), 1 );
         // The saved component is read back into the panel's list.
         bool listed = false;
         for ( const QListWidget* list : panel.findChildren<QListWidget*>() )
         {
            listed = listed || !list->findItems( "live-alice-allowed", Qt::MatchStartsWith ).isEmpty();
         }
         QVERIFY( listed );
         QVERIFY2( notifier->messages.filter( "Not " ).isEmpty(), qPrintable( notifier->messages.join( " | " ) ) );
      }

      // The server refuses a person below level 2 at login, so the action
      // stops at the connection, before the panel's own level check.
      void aliceAtLevelZeroIsDeniedWhileBobTheAdminIsSelected()
      {
         setLevel( alice_guid, 0 );
         selectBob( 4 );
         int             investigator = bob;
         int             from_db      = 1;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );

         QVERIFY( !us3_test::createComponent( panel, "live-alice-denied" ) );
         QCOMPARE( stored( "live-alice-denied" ), 0 );
         QVERIFY2( lastMessage().contains( "Error making the DB connection" ), qPrintable( lastMessage() ) );

         // A session the server refuses signs the person out; signing in
         // again is refused at login.
         QVERIFY( US_Session::instance().storeMasterPassword( master ) );
         auto       db    = US_Session::instance().openDatabase();
         const auto actor = US_Session::instance().resolveActor( *db );
         qInfo() << "  provider says:" << actor.message();
         QVERIFY( actor.status() == US_AuthenticationResult::Status::Refused );
         QCOMPARE( actor.personID(), 0 );
      }

      // Alice signs in, then loses her level before her identity is read.
      void aFailedIdentityReadOnTheRealConnectionStopsTheSave()
      {
         class DemoteAfterLogin : public IUS_DBProvider
         {
            public:
               explicit DemoteAfterLogin( US_BufferAuthLiveTest* test ) : test( test )
               {
               }
               std::unique_ptr<IUS_DB2> open() override
               {
                  // Connects as master password sign-in does.
                  const QStringList profile = US_Settings::defaultDB();
                  auto*             conn    = new US_DB2;
                  QString           error;
                  conn->connectProfile( profile,
                                        US_Crypto::decrypt( profile.at( 4 ), master, profile.at( 5 ) ),
                                        US_Crypto::decrypt( profile.at( 7 ), master, profile.at( 8 ) ),
                                        error );
                  std::unique_ptr<IUS_DB2> db( conn );
                  test->setLevel( alice_guid, 1 );
                  return db;
               }
               US_BufferAuthLiveTest* test;
         };
         selectBob( 4 );
         US_Session::instance().setProvider( QSharedPointer<DemoteAfterLogin>( new DemoteAfterLogin( this ) ) );
         int             investigator = bob;
         int             from_db      = 1;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );

         QVERIFY( !us3_test::createComponent( panel, "live-identity-failed" ) );
         QCOMPARE( stored( "live-identity-failed" ), 0 );
         QVERIFY2( lastMessage().startsWith( "User Level Unknown" ), qPrintable( lastMessage() ) );
         QVERIFY2( lastMessage().contains( "Invalid user level" ), qPrintable( lastMessage() ) );
      }

      void aSubstituteProviderStopsASaveRightAfterASuccess()
      {
         int             investigator = bob;
         int             from_db      = 1;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         substituteAuthentication( US_AuthenticationResult::authenticated( "test/instance", alice, 2 ) );

         QVERIFY( us3_test::createComponent( panel, "live-substitute-first" ) );
         QCOMPARE( stored( "live-substitute-first" ), 1 );

         substituteAuthentication( US_AuthenticationResult::unavailable( "substitute: unavailable" ) );
         QVERIFY( !us3_test::createComponent( panel, "live-substitute-unavailable" ) );
         substituteAuthentication( US_AuthenticationResult::refused( "substitute: refused" ) );
         QVERIFY( !us3_test::createComponent( panel, "live-substitute-refused" ) );
         substituteAuthentication( US_AuthenticationResult::cancelled( "substitute: cancelled" ) );
         QVERIFY( !us3_test::createComponent( panel, "live-substitute-cancelled" ) );

         QCOMPARE( stored( "live-substitute-unavailable" ), 0 );
         QCOMPARE( stored( "live-substitute-refused" ), 0 );
         QCOMPARE( stored( "live-substitute-cancelled" ), 0 );
      }

      // Whatever a provider claims, the stored procedure still authorizes the
      // connection's own person.
      void theStoredProcedureStillDecidesTheSave()
      {
         class DemoteWhenAsked : public US_MasterPasswordProvider
         {
            public:
               US_BufferAuthLiveTest*  test = nullptr;
               US_AuthenticationResult identify( IUS_DB2& ) override
               {
                  test->setLevel( alice_guid, 1 );
                  return US_AuthenticationResult::authenticated( "test/instance", test->alice, 4 );
               }
         };
         QSharedPointer<DemoteWhenAsked> substitute( new DemoteWhenAsked );
         substitute->test = this;
         US_Session::instance().setSecurityProvider( substitute );
         int             investigator = bob;
         int             from_db      = 1;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );

         QVERIFY( us3_test::createComponent( panel, "live-server-denied" ) );
         QCOMPARE( stored( "live-server-denied" ), 0 );
         QVERIFY2( lastMessage().startsWith( "Buffer Component Not Saved" ), qPrintable( lastMessage() ) );
      }

      void tryItByHand()
      {
         if ( qEnvironmentVariableIntValue( "US3_AUTH_LIVE_MANUAL" ) != 1 )
         {
            QSKIP( "US3_AUTH_LIVE_MANUAL not set" );
         }
         US_Notify::setNotifierForTests( {} );
         const int level = qEnvironmentVariableIntValue( "US3_AUTH_LIVE_ALICE_LEVEL" );
         setLevel( alice_guid, level );

         int             investigator = bob;
         int             from_db      = 1;
         US_Buffer       buffer;
         QDialog         window;
         QVBoxLayout     layout( &window );
         QLabel          who( QString( "Signed in: Alice (level %1). Selected investigator: Bob (level 0).\n"
                                       "In the component dialog: fill every field (unit mM), press Accept, dismiss the\n"
                                       "\"Input error\" notice (an existing dialog bug), then close the dialog to save." )
                        .arg( level ) );
         QCheckBox       offline( "Substitute an authentication provider that is unavailable" );
         QPushButton     create( "Create new buffer component" );
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         layout.addWidget( &who );
         layout.addWidget( &offline );
         layout.addWidget( &create );
         layout.addWidget( &panel );
         connect( &offline,
                  &QCheckBox::toggled,
                  []( bool on )
                  {
                     if ( on )
                     {
                        substituteAuthentication( US_AuthenticationResult::unavailable( "substitute: unavailable" ) );
                     }
                     else
                     {
                        US_Session::instance().setSecurityProvider( {} );
                     }
                  } );
         connect( &create, &QPushButton::clicked, [&] { QMetaObject::invokeMethod( &panel, "create_new_buffer_component" ); } );
         panel.init_buffer();
         window.exec();
         layout.removeWidget( &panel );
         panel.setParent( nullptr );
      }
#endif
};

US3_GUI_TEST_MAIN( US_BufferAuthLiveTest )
#include "test_us_buffer_auth_live.moc"
