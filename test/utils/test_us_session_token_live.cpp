//! \file test_us_session_token_live.cpp
// Session tokens against a real server with the session procedures of us3_sql.
// run_session_token_live.sh makes the disposable database; without
// US3_TOKEN_DB_HOST these tests skip.

#include "qt_test_base.h"
#include "us_crypto.h"
#include "us_db2.h"
#include "us_directory_provider.h"
#include "us_master_password_provider.h"
#include "us_profile_person_verifier.h"
#include "us_session.h"
#include "us_session_token_provider.h"
#include "us_settings.h"
#include "us_token_file.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QSharedPointer>
#include <QTemporaryDir>
#include <QUuid>
#include <memory>

namespace
{
#ifndef NO_DB
using Status = US_SigningResult::Status;

const QString master     = "synthetic-master";
const QString alice_guid = "aaaaaaaa-0000-0000-0000-000000000001";
const QString bob_guid   = "bbbbbbbb-0000-0000-0000-000000000002";
const QString pat_guid   = "dddddddd-0000-0000-0000-000000000004";
const QString admin_guid = "cccccccc-0000-0000-0000-000000000003";

class SessionTokenLive : public QtTestBase
{
   protected:
      void SetUp() override
      {
         host = qEnvironmentVariable( "US3_TOKEN_DB_HOST" );
         if ( host.isEmpty() )
         {
            GTEST_SKIP() << "US3_TOKEN_DB_HOST not set; see run_session_token_live.sh";
         }
         QString error;
         ASSERT_TRUE( admin.connectAuthenticated(
            host, database(), env( "ADMIN_USER" ), env( "ADMIN_PASSWORD" ), admin_guid, env( "ADMIN_PASSWORD" ), error ) )
            << error.toStdString();
         sql( "UPDATE people SET userlevel = 2, activated = 1, account_enabled = 1" );
         const QString test = ::testing::UnitTest::GetInstance()->current_test_info()->name();
         if ( !env( "OLD_SERVER" ).isEmpty() && !test.startsWith( "AServerWithoutSessions" ) &&
              !( test == "SecondProgram" && env( "ACTION" ).startsWith( "locked" ) ) )
         {
            GTEST_SKIP() << "a session test, and this server has no sessions";
         }
         // The second program shares the first one's session.
         if ( env( "ACTION" ).isEmpty() )
         {
            sql( "DELETE FROM authSession" );
         }

         session.reset( new US_SessionOverride( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) ) );
         ASSERT_TRUE( US_Session::instance().storeMasterPassword( master ) );
         // A token file of this test's own, never the user's. The second
         // program is told the first one's.
         tokens = env( "DIR" );
         if ( tokens.isEmpty() )
         {
            directory.reset( new QTemporaryDir ); // only this user can enter it
            ASSERT_TRUE( directory->isValid() );
            tokens = directory->path();
         }
         provider.reset( make( 3600 ) );
         US_Session::instance().setSecurityProvider( provider );

         const QStringList account = US_Crypto::encrypt( env( "SHARED_PASSWORD" ), master );
         const QStringList person  = US_Crypto::encrypt( env( "ALICE_PASSWORD" ), master );
         US_Settings::set_defaultDB( { "Disposable",
                                       env( "SHARED_USER" ),
                                       database(),
                                       host,
                                       account[0],
                                       account[1],
                                       "alice@example.invalid",
                                       person[0],
                                       person[1],
                                       alice_guid } );
      }

      US_SessionTokenProvider* make( int idle )
      {
         return new US_SessionTokenProvider( QSharedPointer<US_PasswordProvider>( new US_MasterPasswordProvider ),
                                             QSharedPointer<IUS_TokenStore>( new US_TokenFile( tokens ) ),
                                             idle );
      }
      static QString env( const char* name )
      {
         return qEnvironmentVariable( QByteArray( "US3_TOKEN_" ).append( name ).constData() );
      }
      static QString database()
      {
         return env( "DB_NAME" );
      }
      void sql( const QString& statement )
      {
         admin.rawQuery( statement );
      }
      QString one( const QString& query )
      {
         admin.rawQuery( query );
         return admin.next() ? admin.value( 0 ).toString() : QString( "(no row)" );
      }
      // How many statements the server has received that contain the text.
      int statementsContaining( const QString& text )
      {
         return one( QString( "SELECT COUNT(*) FROM mysql.general_log WHERE LOCATE( UNHEX('%1'), argument ) > 0" )
                        .arg( QString::fromLatin1( text.toLatin1().toHex() ) ) )
            .toInt();
      }
      // The shared database login, as some person with some secret
      bool login( const QString& guid, const QString& secret )
      {
         US_DB2  db;
         QString error;
         return db.connectAuthenticated( host, database(), env( "SHARED_USER" ), env( "SHARED_PASSWORD" ), guid, secret, error );
      }
      std::unique_ptr<IUS_DB2> open()
      {
         auto db = US_Session::instance().openDatabase();
         EXPECT_EQ( IUS_DB2::OK, db->lastErrno() ) << db->lastError().toStdString();
         return db;
      }
      // A call every window makes: does the server still accept this connection?
      static bool works( IUS_DB2& db )
      {
         db.query( QStringList( "get_user_info" ) );
         return db.lastErrno() == IUS_DB2::OK && db.next();
      }
      QString serviceToken( const QString& guid )
      {
         US_DB2  service;
         QString error;
         EXPECT_TRUE( service.connect( host, database(), "us3signin", env( "SERVICE_PASSWORD" ), error ) ) << error.toStdString();
         const QString token = QUuid::createUuid().toString( QUuid::Id128 ) + QUuid::createUuid().toString( QUuid::Id128 );
         service.rawQuery( QString( "CALL create_session_for('%1', '%2', 'oidc', 600)" ).arg( guid, token ) );
         const bool created = service.next() && service.value( 0 ).toInt() == IUS_DB2::OK;
         return created ? token : QString();
      }

      US_DB2                                  admin;
      std::unique_ptr<US_SessionOverride>     session;
      QSharedPointer<US_SessionTokenProvider> provider;
      IUS_Prompt                              prompt;
      QString                                 host;
      QString                                 tokens;
      std::unique_ptr<QTemporaryDir>          directory;

      // This test binary again, as another program using the same token file
      // but holding the wrong person password: only a shared session can sign
      // it in.
      void                                    runSecondProgram( const QString& action )
      {
         QProcess            child;
         QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
         environment.insert( "US3_TOKEN_DIR", tokens );
         environment.insert( "US3_TOKEN_ACTION", action );
         child.setProcessEnvironment( environment );
         child.setProcessChannelMode( QProcess::MergedChannels );
         child.start( QCoreApplication::applicationFilePath(), { "--gtest_filter=SessionTokenLive.SecondProgram" } );
         ASSERT_TRUE( child.waitForFinished( 60000 ) );
         const QString output = QString::fromUtf8( child.readAll() );
         EXPECT_EQ( 0, child.exitCode() ) << output.toStdString();
         EXPECT_TRUE( output.contains( "[  PASSED  ] 1 test." ) ) << output.toStdString();
      }
      int sessions()
      {
         return one( "SELECT COUNT(*) FROM authSession" ).toInt();
      }
      // The next program's profile: the right database password, a wrong person one
      void forgetThePersonPassword()
      {
         QStringList       profile = US_Settings::defaultDB();
         const QStringList wrong   = US_Crypto::encrypt( "not-the-password", master );
         profile.replace( 7, wrong[0] );
         profile.replace( 8, wrong[1] );
         US_Settings::set_defaultDB( profile );
      }
};

TEST_F( SessionTokenLive, ARefusedSecretAtConnectKeepsTheServersRefusalStatus )
{
   const QStringList profile{ "Disposable", env( "SHARED_USER" ), database(), host, "", "", "", "", "", alice_guid };
   US_DB2            db;
   QString           error;
   EXPECT_FALSE( db.connectProfile( profile, env( "SHARED_PASSWORD" ), QString( 64, 'a' ), error ) );
   EXPECT_NE( IUS_DB2::OK, db.lastErrno() );
   EXPECT_NE( IUS_DB2::NOT_CONNECTED, db.lastErrno() ) << "a refusal must not read as an outage";
}

TEST_F( SessionTokenLive, AfterSignInNoCallCarriesThePassword )
{
   auto          first = open();
   const QString token = provider->currentToken();
   ASSERT_EQ( 64, token.size() );
   const int password_before = statementsContaining( env( "ALICE_PASSWORD" ) );
   const int token_before    = statementsContaining( token );

   EXPECT_TRUE( works( *first ) );
   auto second = open();
   EXPECT_TRUE( works( *second ) );
   const auto actor = US_Session::instance().resolveActor( *second );
   EXPECT_TRUE( actor.isAuthenticated() ) << actor.message().toStdString();

   EXPECT_EQ( password_before, statementsContaining( env( "ALICE_PASSWORD" ) ) );
   EXPECT_GE( statementsContaining( token ), token_before + 4 ) << "the log is recording";
   EXPECT_EQ( token, provider->currentToken() ) << "one session serves later connections";
   EXPECT_EQ( "0", one( QString( "SELECT COUNT(*) FROM authSession WHERE tokenHash = '%1'" ).arg( token ) ) )
      << "only a hash is stored";
}

TEST_F( SessionTokenLive, AnExpiredTokenDoesNotSilentlyStartAPasswordSession )
{
   auto          db    = open();
   const QString first = provider->currentToken();
   sql( "UPDATE authSession SET expires = NOW() - INTERVAL 1 SECOND" );
   EXPECT_FALSE( works( *db ) ) << "an open connection stops working too";
   EXPECT_FALSE( login( alice_guid, first ) );

   auto refused = US_Session::instance().openDatabase();
   EXPECT_NE( IUS_DB2::OK, refused->lastErrno() );
   EXPECT_TRUE( refused->lastError().contains( "expired" ) ) << refused->lastError().toStdString();
   EXPECT_TRUE( provider->currentToken().isEmpty() ) << "the refused token is removed";
   EXPECT_FALSE( US_Session::instance().isUnlocked() ) << "the next sign-in asks";
   EXPECT_NE( IUS_DB2::OK, US_Session::instance().openDatabase()->lastErrno() ) << "no password session starts unseen";

   EXPECT_TRUE( US_Session::instance().storeMasterPassword( master ) ); // signing in again
   auto renewed = open();
   EXPECT_TRUE( works( *renewed ) );
   const QString second = provider->currentToken();
   EXPECT_NE( first, second );

   EXPECT_EQ( IUS_DB2::OK, renewed->statusQuery( QStringList( "end_session" ) ) );
   EXPECT_FALSE( login( alice_guid, second ) );
}

TEST_F( SessionTokenLive, AnUnavailableDatabaseLoginDoesNotDiscardTheSession )
{
   open();
   const QString token       = provider->currentToken();
   QStringList   unavailable = US_Settings::defaultDB();
   unavailable[1]            = "absent_disposable_login";
   auto failed               = provider->connect( unavailable );
   EXPECT_NE( IUS_DB2::OK, failed->lastErrno() );
   EXPECT_FALSE( failed->lastError().contains( "File > Sign out" ) );
   EXPECT_EQ( token, provider->currentToken() );
   EXPECT_TRUE( works( *open() ) );
   EXPECT_EQ( token, provider->currentToken() );
}

TEST_F( SessionTokenLive, ADisabledPersonsTokenIsRefused )
{
   for ( const char* change : { "account_enabled = 0", "activated = 0", "userlevel = 1" } )
   {
      SCOPED_TRACE( change );
      open();
      const QString token = provider->currentToken();
      ASSERT_TRUE( login( alice_guid, token ) );
      sql( QString( "UPDATE people SET %1" ).arg( change ) );
      EXPECT_FALSE( login( alice_guid, token ) );
      EXPECT_NE( IUS_DB2::OK, US_Session::instance().openDatabase()->lastErrno() );
      sql( "UPDATE people SET userlevel = 2, activated = 1, account_enabled = 1" );
      provider->signOut();
      EXPECT_TRUE( US_Session::instance().storeMasterPassword( master ) ); // signing in again
   }
}

TEST_F( SessionTokenLive, AChangedPasswordEndsThePersonsSessionsAndNoOneElses )
{
   open();
   const QString alice = provider->currentToken();
   const QString bob   = serviceToken( bob_guid );
   sql( "UPDATE people SET password = password" );
   EXPECT_TRUE( login( alice_guid, alice ) ) << "saving a person unchanged keeps the session";

   const QString hash = one( QString( "SELECT password FROM people WHERE personGUID = '%1'" ).arg( alice_guid ) );
   sql( QString( "UPDATE people SET password = MD5('changed') WHERE personGUID = '%1'" ).arg( alice_guid ) );
   EXPECT_FALSE( login( alice_guid, alice ) );
   EXPECT_TRUE( login( bob_guid, bob ) );
   sql( QString( "UPDATE people SET password = '%1' WHERE personGUID = '%2'" ).arg( hash, alice_guid ) );
}

TEST_F( SessionTokenLive, RenewingPutsOffTheIdleEndButNotTheHardOne )
{
   open();
   sql( "UPDATE authSession SET expires = NOW() + INTERVAL 5 SECOND" );
   provider->renew();
   EXPECT_GT( one( "SELECT TIMESTAMPDIFF( SECOND, NOW(), expires ) FROM authSession" ).toInt(), 3500 );

   sql( "UPDATE authSession SET hardExpires = NOW() + INTERVAL 20 SECOND" );
   provider->renew();
   EXPECT_LE( one( "SELECT TIMESTAMPDIFF( SECOND, NOW(), expires ) FROM authSession" ).toInt(), 20 );

   sql( "UPDATE authSession SET hardExpires = NOW() - INTERVAL 1 SECOND" );
   EXPECT_FALSE( login( alice_guid, provider->currentToken() ) );
}

TEST_F( SessionTokenLive, ARunningProgramKeepsItsOpenConnectionPastTheIdleTime )
{
   provider.reset( make( 3 ) );
   US_Session::instance().setSecurityProvider( provider );
   auto          db    = open();
   const QString token = provider->currentToken();

   QElapsedTimer waited;
   waited.start();
   while ( waited.elapsed() < 6000 )
   {
      QCoreApplication::processEvents( QEventLoop::AllEvents, 50 );
   }
   EXPECT_TRUE( works( *db ) );
   EXPECT_EQ( token, provider->currentToken() );
}

TEST_F( SessionTokenLive, SigningOutRemovesTheSession )
{
   auto          db    = open();
   const QString token = provider->currentToken();
   provider->signOut();
   EXPECT_TRUE( provider->currentToken().isEmpty() );
   EXPECT_FALSE( login( alice_guid, token ) );
   EXPECT_FALSE( works( *db ) );
}

TEST_F( SessionTokenLive, OnlyAWellFormedTokenStartsASession )
{
   US_DB2  db;
   QString error;
   ASSERT_TRUE( db.connectAuthenticated(
      host, database(), env( "SHARED_USER" ), env( "SHARED_PASSWORD" ), alice_guid, env( "ALICE_PASSWORD" ), error ) );
   for ( const QString& weak : { QString(), QString( "1234" ), QString( 64, 'A' ), QString( 63, 'a' ) } )
   {
      EXPECT_NE( IUS_DB2::OK, db.statusQuery( QStringList{ "create_session", weak, "600" } ) ) << weak.toStdString();
   }
   EXPECT_EQ( 0, sessions() );
}

TEST_F( SessionTokenLive, TheOrdinaryPasswordConfirmationAlsoRefusesAToken )
{
   auto          db       = open();
   const auto    actor    = US_Session::instance().resolveActor( *db );
   const QString token    = provider->currentToken();
   auto          verifier = US_ProfilePersonVerifier::forDefaultProfile( env( "SHARED_PASSWORD" ) );
   EXPECT_EQ( US_PersonConfirmation::Status::Confirmed, verifier.confirm( actor, env( "ALICE_PASSWORD" ) ).status() );
   EXPECT_EQ( US_PersonConfirmation::Status::Refused, verifier.confirm( actor, token ).status() );
}

TEST_F( SessionTokenLive, ATokenBelongsToOnePersonAndCannotMintAnother )
{
   open();
   const QString token = provider->currentToken();
   EXPECT_FALSE( login( bob_guid, token ) );

   US_DB2  db;
   QString error;
   ASSERT_TRUE(
      db.connectAuthenticated( host, database(), env( "SHARED_USER" ), env( "SHARED_PASSWORD" ), alice_guid, token, error ) );
   EXPECT_NE( IUS_DB2::OK, db.statusQuery( QStringList{ "create_session", QString( 64, 'b' ), "600" } ) );
}

TEST_F( SessionTokenLive, ATokenIsNotASignature )
{
   open();
   const QString token = provider->currentToken();
   EXPECT_EQ( "password", provider->reconfirm( "form", env( "ALICE_PASSWORD" ), prompt ).method() );
   EXPECT_EQ( Status::Refused, provider->reconfirm( "form", token, prompt ).status() );
   EXPECT_EQ( Status::Refused, provider->reconfirm( "form", env( "BOB_PASSWORD" ), prompt ).status() );
   EXPECT_EQ( Status::Refused, provider->reconfirm( "form", "", prompt ).status() );

   // Why signing needs its own procedure: the login check takes the token.
   EXPECT_TRUE( login( alice_guid, token ) );
}

TEST_F( SessionTokenLive, OnlyTheSignInServiceStartsASessionWithoutAPassword )
{
   US_DB2  shared;
   QString error;
   ASSERT_TRUE( shared.connect( host, database(), env( "SHARED_USER" ), env( "SHARED_PASSWORD" ), error ) );
   shared.rawQuery( QString( "CALL create_session_for('%1', '%2', 'oidc', 600)" ).arg( alice_guid, QString( 64, 'a' ) ) );
   ASSERT_TRUE( shared.next() );
   EXPECT_EQ( IUS_DB2::NOTPERMITTED, shared.value( 0 ).toInt() );
   // A refused raw query leaves a message; its error number stays OK.
   for ( const char* statement : { "SELECT * FROM authSession",
                                   "UPDATE authSession SET hardExpires = NOW() + INTERVAL 1 YEAR",
                                   "INSERT INTO authSessionIssuer VALUES ('us3php')" } )
   {
      SCOPED_TRACE( statement );
      shared.rawQuery( statement );
      EXPECT_TRUE( shared.lastError().contains( "command denied" ) ) << shared.lastError().toStdString();
   }
   EXPECT_FALSE( login( alice_guid, "x" ) );

   // What the service issues works with no password anywhere, which is the
   // route an OIDC sign-in would take, and for a PAM person too.
   for ( const QString& guid : { alice_guid, pat_guid } )
   {
      const QString token = serviceToken( guid );
      ASSERT_EQ( 64, token.size() );
      EXPECT_TRUE( login( guid, token ) );
   }
   EXPECT_TRUE( serviceToken( "00000000-0000-0000-0000-000000000000" ).isEmpty() );
}

TEST_F( SessionTokenLive, PasswordsStillWorkForDesktopsThatSendThem )
{
   EXPECT_TRUE( login( alice_guid, env( "ALICE_PASSWORD" ) ) );
   EXPECT_FALSE( login( alice_guid, env( "BOB_PASSWORD" ) ) );
   EXPECT_FALSE( login( pat_guid, "anything" ) ) << "a PAM person still cannot use the shared login";
}

// Run against a server without the session procedures:
// US3_TOKEN_OLD_SERVER=1 with a us3_sql ref from before them.
TEST_F( SessionTokenLive, AServerWithoutSessionsIsUsedWithThePasswordAsBefore )
{
   if ( env( "OLD_SERVER" ).isEmpty() )
   {
      GTEST_SKIP() << "needs a server without session procedures";
   }
   auto db = open();
   EXPECT_TRUE( works( *db ) );
   EXPECT_TRUE( provider->currentToken().isEmpty() ) << "no session, so no token";
   EXPECT_EQ( "Master Password", provider->signingLabel() ) << "signs as before";
}

TEST_F( SessionTokenLive, AServerWithoutSessionsStillSharesOneSignInBetweenPrograms )
{
   if ( env( "OLD_SERVER" ).isEmpty() )
   {
      GTEST_SKIP() << "needs a server without session procedures";
   }
   runSecondProgram( "locked-refused" ); // nothing to share before signing in
   auto db = open();
   EXPECT_TRUE( works( *db ) );
   const QFileInfo file( QDir( tokens ).filePath( "sessions" ) );
   ASSERT_TRUE( file.exists() ) << "the sign-in is shared through the private file";
   EXPECT_EQ( QFileDevice::ReadOwner | QFileDevice::WriteOwner,
              file.permissions() & ( QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup |
                                     QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther ) );
   EXPECT_TRUE( provider->currentToken().isEmpty() ) << "there is still no session";

   runSecondProgram( "locked-use" ); // signs in from the file without asking
}

TEST_F( SessionTokenLive, AServerWithoutSessionsEndsTheSharedSignInEverywhereAtSignOut )
{
   if ( env( "OLD_SERVER" ).isEmpty() )
   {
      GTEST_SKIP() << "needs a server without session procedures";
   }
   auto db = open();
   runSecondProgram( "locked-signout" );
   EXPECT_FALSE( QFileInfo::exists( QDir( tokens ).filePath( "sessions" ) ) );

   // This program does not reconnect unseen with the master password it still holds.
   auto refused = US_Session::instance().openDatabase();
   EXPECT_NE( IUS_DB2::OK, refused->lastErrno() );
   EXPECT_FALSE( US_Session::instance().isUnlocked() );

   EXPECT_TRUE( US_Session::instance().storeMasterPassword( master ) ); // signing in again shares again
   EXPECT_TRUE( works( *open() ) );
   runSecondProgram( "locked-use" );
}

// Run only as the child of the tests below.
TEST_F( SessionTokenLive, SecondProgram )
{
   const QString action = env( "ACTION" );
   if ( action.isEmpty() )
   {
      GTEST_SKIP() << "run by the two-program tests";
   }
   if ( action.startsWith( "locked" ) )
   {
      // A program started without the master password: only a shared sign-in opens the database.
      ASSERT_TRUE( US_Session::instance().lock() );
      auto db = US_Session::instance().openDatabase();
      if ( action == "locked-refused" )
      {
         EXPECT_NE( IUS_DB2::OK, db->lastErrno() );
         return;
      }
      EXPECT_TRUE( works( *db ) ) << db->lastError().toStdString();
      if ( action == "locked-signout" )
      {
         EXPECT_TRUE( provider->signOut() );
      }
      return;
   }
   forgetThePersonPassword();
   if ( action == "refused" )
   {
      EXPECT_NE( IUS_DB2::OK, US_Session::instance().openDatabase()->lastErrno() );
      return;
   }
   auto db = open();
   EXPECT_TRUE( works( *db ) );
   EXPECT_TRUE( US_Session::instance().resolveActor( *db ).isAuthenticated() );
   if ( action == "end" )
   {
      EXPECT_EQ( IUS_DB2::OK, db->statusQuery( QStringList( "end_session" ) ) );
   }
   if ( action == "signout" )
   {
      EXPECT_TRUE( provider->signOut() );
   }
}

TEST_F( SessionTokenLive, ASecondProgramUsesTheFirstOnesSessionWithoutThePassword )
{
   runSecondProgram( "refused" ); // with no session yet it cannot sign in

   auto          db             = open();
   const QString token          = provider->currentToken();
   const int     password_calls = statementsContaining( env( "ALICE_PASSWORD" ) );
   const int     wrong_calls    = statementsContaining( "not-the-password" );

   runSecondProgram( "use" );

   EXPECT_EQ( 1, sessions() );
   EXPECT_EQ( password_calls, statementsContaining( env( "ALICE_PASSWORD" ) ) );
   EXPECT_EQ( wrong_calls, statementsContaining( "not-the-password" ) );
   EXPECT_EQ( token, provider->currentToken() );
   EXPECT_TRUE( works( *db ) );
}

TEST_F( SessionTokenLive, SigningOutInOneProgramEndsItForTheOthers )
{
   auto          db    = open();
   const QString first = provider->currentToken();

   runSecondProgram( "signout" );
   EXPECT_FALSE( works( *db ) );
   EXPECT_TRUE( provider->currentToken().isEmpty() ) << "the entry went with the sign-out";

   // Still holding the master password, this program does not sign back in unseen.
   auto refused = US_Session::instance().openDatabase();
   EXPECT_NE( IUS_DB2::OK, refused->lastErrno() );
   EXPECT_TRUE( refused->lastError().contains( "expired" ) ) << refused->lastError().toStdString();
   EXPECT_EQ( 0, sessions() );

   EXPECT_TRUE( US_Session::instance().storeMasterPassword( master ) ); // signing in again
   auto again = open();
   EXPECT_TRUE( works( *again ) );
   EXPECT_NE( first, provider->currentToken() );
   runSecondProgram( "use" );
   EXPECT_EQ( 1, sessions() );
}

TEST_F( SessionTokenLive, AnEndedSessionGivesEveryProgramOneSignIn )
{
   auto db = open();
   runSecondProgram( "end" ); // ended on the server, still in the file
   EXPECT_FALSE( works( *db ) );
   runSecondProgram( "refused" ); // finds it refused and removes it
   EXPECT_TRUE( provider->currentToken().isEmpty() );
   EXPECT_NE( IUS_DB2::OK, US_Session::instance().openDatabase()->lastErrno() );
   EXPECT_FALSE( US_Session::instance().isUnlocked() );
}

TEST_F( SessionTokenLive, TheTokenFileIsPrivateAndGoesAtSignOut )
{
   open();
   const QFileInfo file( QDir( tokens ).filePath( "sessions" ) );
   ASSERT_TRUE( file.exists() );
   EXPECT_EQ( QFileDevice::ReadOwner | QFileDevice::WriteOwner,
              file.permissions() & ( QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup |
                                     QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther ) );
   provider->signOut();
   EXPECT_FALSE( QFileInfo::exists( file.filePath() ) );
}

// Server account (PAM) sign-in on a server cut over to procedure-only access:
// run_session_token_pam_live.sh makes it; without US3_TOKEN_PAM_USER these skip.
class Typed : public US_PasswordPrompt
{
   public:
      explicit Typed( QStringList answers ) : answers( std::move( answers ) )
      {
      }
      bool password( const QString&, const QString&, const QString&, QString& value ) override
      {
         if ( asked >= answers.size() )
         {
            return false;
         }
         value = answers.at( asked++ );
         return true;
      }
      QStringList answers;
      int         asked = 0;
};

class SessionTokenPamLive : public QtTestBase
{
   protected:
      void SetUp() override
      {
         host = qEnvironmentVariable( "US3_TOKEN_DB_HOST" );
         if ( host.isEmpty() || env( "PAM_USER" ).isEmpty() )
         {
            GTEST_SKIP() << "US3_TOKEN_PAM_USER not set; see run_session_token_pam_live.sh";
         }
         QString error;
         ASSERT_TRUE( admin.connectAuthenticated(
            host, database(), env( "ADMIN_USER" ), env( "ADMIN_PASSWORD" ), admin_guid, env( "ADMIN_PASSWORD" ), error ) )
            << error.toStdString();
         sql( "DELETE FROM authSession" );
         sql( "UPDATE authSetting SET value = '1' WHERE name = 'procedure_only'" );
         session.reset( new US_SessionOverride( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) ) );
         ASSERT_TRUE( directory.isValid() );
         profile = QStringList{ "Disposable", env( "PAM_USER" ), database(), host, "", "", "pat@example.invalid", "",
                                "",           pat_guid,          "directory" };
         US_Settings::set_defaultDB( profile );
         provider.reset( program() );
         US_Session::instance().setSecurityProvider( provider );
      }
      // Another program of the same person, sharing the token file
      US_SessionTokenProvider* program( bool desktop = true )
      {
         auto* pam = new US_DirectoryProvider;
         if ( desktop )
         {
            pam->setDesktopAccount( env( "SHARED_USER" ), env( "SHARED_PASSWORD" ) );
         }
         return new US_SessionTokenProvider( QSharedPointer<US_PasswordProvider>( pam ),
                                             QSharedPointer<IUS_TokenStore>( new US_TokenFile( directory.path() ) ) );
      }
      static QString env( const char* name )
      {
         return qEnvironmentVariable( QByteArray( "US3_TOKEN_" ).append( name ).constData() );
      }
      static QString database()
      {
         return env( "DB_NAME" );
      }
      void sql( const QString& statement )
      {
         admin.rawQuery( statement );
      }
      QString one( const QString& query )
      {
         admin.rawQuery( query );
         return admin.next() ? admin.value( 0 ).toString() : QString( "(no row)" );
      }
      int statementsContaining( const QString& text )
      {
         return one( QString( "SELECT COUNT(*) FROM mysql.general_log WHERE LOCATE( UNHEX('%1'), argument ) > 0" )
                        .arg( QString::fromLatin1( text.toLatin1().toHex() ) ) )
            .toInt();
      }
      static bool works( IUS_DB2& db )
      {
         db.query( QStringList( "get_user_info" ) );
         return db.lastErrno() == IUS_DB2::OK && db.next();
      }
      QString owner() const
      {
         return QStringList{ profile[3], profile[2], profile[9] }.join( "\n" );
      }

      US_DB2                                  admin;
      std::unique_ptr<US_SessionOverride>     session;
      QSharedPointer<US_SessionTokenProvider> provider;
      QTemporaryDir                           directory;
      QStringList                             profile;
      QString                                 host;
};

TEST_F( SessionTokenPamLive, OneSignInConnectsThroughTheDesktopAccountAndKeepsOnlyTheToken )
{
   Typed prompt( { env( "PAM_PASSWORD" ) } );
   ASSERT_TRUE( provider->signIn( prompt ) );
   auto db = provider->connect( profile );
   ASSERT_EQ( IUS_DB2::OK, db->lastErrno() ) << db->lastError().toStdString();
   EXPECT_TRUE( works( *db ) );
   const auto actor = US_Session::instance().resolveActor( *db );
   EXPECT_TRUE( actor.isAuthenticated() ) << actor.message().toStdString();

   IUS_TokenStore::Entry entry;
   QString               error;
   ASSERT_TRUE( US_TokenFile( directory.path() ).load( owner(), entry, error ) );
   EXPECT_FALSE( entry.token.isEmpty() );
   EXPECT_TRUE( entry.secret.isEmpty() ) << "no password goes in the file";
   EXPECT_EQ( 0, statementsContaining( env( "PAM_PASSWORD" ) ) ) << "the password only logs in";
   QString kept;
   EXPECT_FALSE( provider->read( IUS_PasswordStore::Secret::Database, profile, kept, error ) ) << "and is wiped";
   EXPECT_EQ( "1", one( "SELECT COUNT(*) FROM authSession WHERE method = 'pam'" ) );
}

TEST_F( SessionTokenPamLive, AnotherProgramSignsInWithoutAsking )
{
   Typed prompt( { env( "PAM_PASSWORD" ) } );
   ASSERT_TRUE( provider->signIn( prompt ) );
   ASSERT_EQ( IUS_DB2::OK, provider->connect( profile )->lastErrno() );

   std::unique_ptr<US_SessionTokenProvider> other( program() );
   Typed                                    never( {} );
   EXPECT_TRUE( other->signInTo( profile, never ) );
   EXPECT_EQ( 0, never.asked );
   auto db = other->connect( profile );
   ASSERT_EQ( IUS_DB2::OK, db->lastErrno() ) << db->lastError().toStdString();
   EXPECT_TRUE( works( *db ) );
   EXPECT_EQ( "1", one( "SELECT COUNT(*) FROM authSession" ) );
}

TEST_F( SessionTokenPamLive, AServerNotCutOverRefusesServerAccountSignIn )
{
   sql( "UPDATE authSetting SET value = '0' WHERE name = 'procedure_only'" );
   Typed prompt( { env( "PAM_PASSWORD" ) } );
   provider->signIn( prompt );
   auto db = provider->connect( profile );
   EXPECT_NE( IUS_DB2::OK, db->lastErrno() );
   EXPECT_TRUE( db->lastError().contains( "procedures" ) ) << db->lastError().toStdString();
   EXPECT_EQ( "0", one( "SELECT COUNT(*) FROM authSession" ) );
}

TEST_F( SessionTokenPamLive, WithoutTheDesktopAccountThePasswordIsNotUsed )
{
   provider.reset( program( false ) );
   Typed prompt( { env( "PAM_PASSWORD" ) } );
   provider->signIn( prompt );
   const int logins = statementsContaining( "create_session_pam" );
   auto      db     = provider->connect( profile );
   EXPECT_NE( IUS_DB2::OK, db->lastErrno() );
   EXPECT_TRUE( db->lastError().contains( "desktop account" ) ) << db->lastError().toStdString();
   EXPECT_EQ( logins, statementsContaining( "create_session_pam" ) );
}

TEST_F( SessionTokenPamLive, SigningTakesTheServerAccountPasswordAgain )
{
   Typed prompt( { env( "PAM_PASSWORD" ) } );
   ASSERT_TRUE( provider->signIn( prompt ) );
   ASSERT_EQ( IUS_DB2::OK, provider->connect( profile )->lastErrno() );
   Typed none( {} );
   EXPECT_EQ( Status::Refused, provider->reconfirm( "Synthetic review", "not-the-password", none ).status() );
   const auto signed_ = provider->reconfirm( "Synthetic review", env( "PAM_PASSWORD" ), none );
   EXPECT_EQ( Status::Confirmed, signed_.status() ) << signed_.message().toStdString();
   EXPECT_EQ( "1", one( "SELECT COUNT(*) FROM authSigningGrant WHERE used IS NULL" ) );
}
#endif
} // namespace
