//! \file test_us_person_verifier_live.cpp
// US_ProfilePersonVerifier against a server with the US3 procedures and PAM,
// with the saved profile and the session as a desktop program has them.
// It changes account flags, so it needs a disposable database;
// run_person_verifier_live.sh makes one. It skips without
// US3_VERIFY_DB_HOST.

#include "qt_test_base.h"
#include "us_crypto.h"
#include "us_db2.h"
#include "us_directory_provider.h"
#include "us_profile_person_verifier.h"
#include "us_session.h"
#include "us_settings.h"

#include <QSharedPointer>
#include <QStringList>
#include <QUuid>
#include <memory>

namespace
{
#ifndef NO_DB
using Status = US_PersonConfirmation::Status;
using Method = US_PersonConfirmation::Method;

const QString master     = "synthetic-master";
const QString alice_guid = "aaaaaaaa-0000-0000-0000-000000000001";
const QString bob_guid   = "bbbbbbbb-0000-0000-0000-000000000002";
const QString pat_guid   = "dddddddd-0000-0000-0000-000000000004";
const QString admin_guid = "cccccccc-0000-0000-0000-000000000003";

class PersonVerifierLive : public QtTestBase
{
   protected:
      void SetUp() override
      {
         host = qEnvironmentVariable( "US3_VERIFY_DB_HOST" );
         if ( host.isEmpty() )
         {
            GTEST_SKIP() << "US3_VERIFY_DB_HOST not set; see run_person_verifier_live.sh";
         }
         QString error;
         ASSERT_TRUE( admin.connectAuthenticated(
            host, database(), env( "ADMIN_USER" ), env( "ADMIN_PASSWORD" ), admin_guid, env( "ADMIN_PASSWORD" ), error ) )
            << error.toStdString();
         sql( "UPDATE people SET userlevel = 2, activated = 1, account_enabled = 1" );
         sql( QString( "UPDATE people SET userlevel = 4 WHERE personGUID = '%1'" ).arg( admin_guid ) );
         session.reset( new US_SessionOverride( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) ) );
         US_Session::instance().storeMasterPassword( master );
      }

      static QString env( const char* name )
      {
         return qEnvironmentVariable( QByteArray( "US3_VERIFY_" ).append( name ).constData() );
      }
      static QString database()
      {
         return env( "DB_NAME" );
      }
      void sql( const QString& statement )
      {
         admin.rawQuery( statement );
      }

      // Save a profile as us_config does.
      void useProfile( const QString& user, const QString& databasePassword, const QString& guid, const QString& personPassword )
      {
         const QStringList account = US_Crypto::encrypt( databasePassword, master );
         const QStringList person  = US_Crypto::encrypt( personPassword, master );
         US_Settings::set_defaultDB(
            { "Disposable", user, database(), host, account[0], account[1], "", person[0], person[1], guid } );
      }
      void useAlice()
      {
         useProfile( env( "SHARED_USER" ), env( "SHARED_PASSWORD" ), alice_guid, env( "ALICE_PASSWORD" ) );
      }
      void useBob()
      {
         useProfile( env( "SHARED_USER" ), env( "SHARED_PASSWORD" ), bob_guid, env( "BOB_PASSWORD" ) );
      }
      void usePat()
      {
         useProfile( env( "PAM_USER" ), env( "PAM_PASSWORD" ), pat_guid, "unused" );
      }
      static US_AuthenticationResult signIn()
      {
         auto db = US_Session::instance().openDatabase();
         EXPECT_EQ( US_DB2::OK, db->lastErrno() ) << db->lastError().toStdString();
         return US_Session::instance().resolveActor( *db );
      }

      static QString savedDatabasePassword()
      {
         QString value;
         QString error;
         US_Session::instance().securityProvider()->passwords()->read(
            IUS_PasswordStore::Secret::Database, US_Settings::defaultDB(), value, error );
         return value;
      }

      static US_PersonConfirmation confirm( const US_AuthenticationResult& actor, const QString& secret )
      {
         return US_ProfilePersonVerifier::forDefaultProfile( savedDatabasePassword() ).confirm( actor, secret );
      }

      // What the investigator window sends to change a person's record.
      static int updatePerson( IUS_DB2&       db,
                               int            personID,
                               const QString& first,
                               const QString& last,
                               const QString& email,
                               const QString& phone,
                               const QString& password )
      {
         QStringList query;
         query << "update_person" << QString::number( personID ) << first << last << "" << "" << "" << "" << phone << email << ""
               << password;
         return db.statusQuery( query );
      }
      // A person's stored password and phone, as the database holds them
      QStringList storedRow( const QString& guid )
      {
         admin.rawQuery( QString( "SELECT personID, password, phone FROM people WHERE personGUID = '%1'" ).arg( guid ) );
         return admin.next() ? QStringList{ admin.value( 0 ).toString(), admin.value( 1 ).toString(), admin.value( 2 ).toString() }
                             : QStringList();
      }

      US_DB2                              admin;
      std::unique_ptr<US_SessionOverride> session;
      QString                             host;
};

TEST_F( PersonVerifierLive, TwoPeopleSharingADatabaseLoginEachConfirmOnlyAsThemselves )
{
   useAlice();
   const auto alice = signIn();
   ASSERT_TRUE( alice.isAuthenticated() ) << alice.message().toStdString();
   EXPECT_EQ( Method::Password, confirm( alice, env( "ALICE_PASSWORD" ) ).method() );
   EXPECT_EQ( Status::Refused, confirm( alice, env( "BOB_PASSWORD" ) ).status() );
   EXPECT_EQ( Status::Refused, confirm( alice, env( "SHARED_PASSWORD" ) ).status() );
   EXPECT_EQ( Status::Refused, confirm( alice, master ).status() );
   EXPECT_EQ( Status::Refused, confirm( alice, "" ).status() );

   useBob();
   const auto bob = signIn();
   ASSERT_TRUE( bob.isAuthenticated() );
   EXPECT_TRUE( confirm( bob, env( "BOB_PASSWORD" ) ).isConfirmed() );
   EXPECT_EQ( Status::Refused, confirm( bob, env( "ALICE_PASSWORD" ) ).status() );
   // Alice's earlier sign-in with Bob's profile now saved is not Bob's.
   EXPECT_EQ( Status::Refused, confirm( alice, env( "BOB_PASSWORD" ) ).status() );
}

TEST_F( PersonVerifierLive, APamPersonConfirmsOnlyWithThePamPassword )
{
   usePat();
   const auto pat = signIn();
   ASSERT_TRUE( pat.isAuthenticated() ) << pat.message().toStdString();

   // Why the verifier probes: over the saved login the server takes any
   // person password for a PAM account.
   US_DB2  db;
   QString error;
   EXPECT_TRUE(
      db.connectAuthenticated( host, database(), env( "PAM_USER" ), env( "PAM_PASSWORD" ), pat_guid, "not-a-password", error ) )
      << error.toStdString();

   EXPECT_EQ( Method::Pam, confirm( pat, env( "PAM_PASSWORD" ) ).method() );
   EXPECT_EQ( Status::Refused, confirm( pat, "not-a-password" ).status() );
   EXPECT_EQ( Status::Refused, confirm( pat, env( "ALICE_PASSWORD" ) ).status() );
   EXPECT_EQ( Status::Refused, confirm( pat, master ).status() );
}

TEST_F( PersonVerifierLive, ADisabledInactiveOrLowLevelPersonCannotConfirm )
{
   useAlice();
   const auto alice = signIn();
   usePat();
   const auto pat = signIn();
   for ( const char* change : { "account_enabled = 0", "activated = 0", "userlevel = 1" } )
   {
      SCOPED_TRACE( change );
      sql( QString( "UPDATE people SET %1" ).arg( change ) );
      usePat();
      EXPECT_EQ( Status::Refused, confirm( pat, env( "PAM_PASSWORD" ) ).status() );
      useAlice();
      EXPECT_EQ( Status::Refused, confirm( alice, env( "ALICE_PASSWORD" ) ).status() );
      sql( "UPDATE people SET userlevel = 2, activated = 1, account_enabled = 1" );
      EXPECT_TRUE( confirm( alice, env( "ALICE_PASSWORD" ) ).isConfirmed() );
   }
}

TEST_F( PersonVerifierLive, ConfirmingChangesNoSettingsAndNoUnlock )
{
   useAlice();
   const auto        alice    = signIn();
   const QStringList profile  = US_Settings::defaultDB();
   const auto        profiles = US_Settings::databases();

   confirm( alice, env( "ALICE_PASSWORD" ) );
   confirm( alice, "not-a-password" );

   EXPECT_EQ( profile, US_Settings::defaultDB() );
   EXPECT_EQ( profiles, US_Settings::databases() );
   EXPECT_EQ( master, US_Session::instance().masterKey() );
}

// The whole path with no master password anywhere: the runner's secret command
// supplies the passwords, as a keychain or secrets manager wrapper would.
TEST_F( PersonVerifierLive, TheKeychainProviderNeedsNoMasterPassword )
{
   qputenv( "US_SECURITY_PROVIDER", "keychain" );
   qputenv( "US_SECRET_COMMAND", env( "SECRET_COMMAND" ).toLocal8Bit() );
   session.reset( new US_SessionOverride( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) ) );
   US_Settings::set_UltraScanPW( {} );
   const auto use = [this]( const QString& user, const QString& email, const QString& guid )
   { US_Settings::set_defaultDB( { "Disposable", user, database(), host, "", "", email, "", "", guid } ); };
   IUS_Prompt prompt;
   const auto signing = [] { return US_Session::instance().securityProvider(); };

   use( env( "SHARED_USER" ), "alice@example.invalid", alice_guid );
   ASSERT_TRUE( signIn().isAuthenticated() );
   EXPECT_EQ( "Your Password", signing()->signingLabel() );
   EXPECT_EQ( "password", signing()->reconfirm( "form", env( "ALICE_PASSWORD" ), prompt ).method() );
   EXPECT_FALSE( signing()->reconfirm( "form", env( "BOB_PASSWORD" ), prompt ).isConfirmed() );

   use( env( "PAM_USER" ), "pat@example.invalid", pat_guid );
   ASSERT_TRUE( signIn().isAuthenticated() );
   EXPECT_EQ( "pam", signing()->reconfirm( "form", env( "PAM_PASSWORD" ), prompt ).method() );
   EXPECT_FALSE( signing()->reconfirm( "form", "not-a-password", prompt ).isConfirmed() );

   // A profile the command knows nothing about does not connect.
   use( "nobody", "alice@example.invalid", alice_guid );
   auto db = US_Session::instance().openDatabase();
   EXPECT_NE( US_DB2::OK, db->lastErrno() );
   EXPECT_TRUE( db->lastError().contains( "secret command" ) ) << db->lastError().toStdString();

   EXPECT_TRUE( US_Session::instance().masterKey().isEmpty() );
   qunsetenv( "US_SECURITY_PROVIDER" );
   qunsetenv( "US_SECRET_COMMAND" );
}

// The runner stops the PAM backend before running only this test.
TEST_F( PersonVerifierLive, NeverConfirmsWhilePamIsDown )
{
   if ( env( "PAM_STOPPED" ) != "1" )
   {
      GTEST_SKIP() << "PAM is running";
   }
   // The actor signed in while PAM still worked.
   const auto        actor   = US_AuthenticationResult::authenticated( env( "PAM_INSTANCE" ), env( "PAM_PERSON_ID" ).toInt(), 2 );
   const QStringList account = US_Crypto::encrypt( env( "PAM_PASSWORD" ), master );
   US_Settings::set_defaultDB(
      { "Disposable", env( "PAM_USER" ), database(), host, account[0], account[1], "", "00", "00", pat_guid } );

   EXPECT_FALSE( confirm( actor, env( "PAM_PASSWORD" ) ).isConfirmed() );
   EXPECT_FALSE( confirm( actor, "not-a-password" ).isConfirmed() );
}

// Answers with the given passwords in turn, then cancels.
class Typed : public US_PasswordPrompt
{
   public:
      explicit Typed( const QStringList& answers = {} ) : answers( answers )
      {
      }
      bool password( const QString&, const QString&, const QString& problem, QString& value ) override
      {
         problems << problem;
         if ( asked >= answers.size() )
         {
            return false;
         }
         value = answers.at( asked++ );
         return true;
      }
      QStringList answers;
      QStringList problems;
      int         asked = 0;
};

class DirectoryLive : public PersonVerifierLive
{
   protected:
      void SetUp() override
      {
         PersonVerifierLive::SetUp();
         if ( IsSkipped() )
         {
            return;
         }
         // No master password anywhere, and a segment of this test's own.
         // Overrides nest, so the first goes before the next is made.
         session.reset();
         session.reset( new US_SessionOverride( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) ) );
         segment  = "us3test" + QUuid::createUuid().toString( QUuid::Id128 ).left( 12 );
         provider = program();
         US_Session::instance().setSecurityProvider( provider );
         profile = QStringList{ "Disposable", env( "PAM_USER" ), database(), host, "", "", "pat@example.invalid", "",
                                "",           pat_guid,          "directory" };
         US_Settings::set_defaultDB( profile );
      }
      // Another program's provider, sharing the segment
      QSharedPointer<US_DirectoryProvider> program( int lifetime = US_DirectoryProvider::Lifetime )
      {
         return QSharedPointer<US_DirectoryProvider>( new US_DirectoryProvider( segment, lifetime ) );
      }
      int statementsContaining( const QString& text )
      {
         admin.rawQuery( QString( "SELECT COUNT(*) FROM mysql.general_log WHERE LOCATE( UNHEX('%1'), argument ) > 0" )
                            .arg( QString::fromLatin1( text.toLatin1().toHex() ) ) );
         return admin.next() ? admin.value( 0 ).toInt() : -1;
      }

      QString                              segment;
      QStringList                          profile;
      QSharedPointer<US_DirectoryProvider> provider;
};

TEST_F( DirectoryLive, OneSignInServesEveryProgramAndNothingSecretIsSavedOrSent )
{
   Typed prompt( { env( "PAM_PASSWORD" ) } );
   EXPECT_NE( US_DB2::OK, US_Session::instance().openDatabase()->lastErrno() ) << "not signed in yet";
   ASSERT_TRUE( provider->signIn( prompt ) ) << prompt.problems.join( "/" ).toStdString();

   const auto pat = signIn();
   ASSERT_TRUE( pat.isAuthenticated() ) << pat.message().toStdString();
   EXPECT_EQ( env( "PAM_PERSON_ID" ).toInt(), pat.personID() );

   Typed never;
   auto  other = program();
   EXPECT_TRUE( other->signIn( never ) );
   EXPECT_EQ( 0, never.problems.size() ) << "asked only once";
   EXPECT_EQ( US_DB2::OK, other->connect( profile )->lastErrno() );

   EXPECT_EQ( profile, US_Settings::defaultDB() ) << "nothing was added to the profile";
   EXPECT_GT( statementsContaining( "get_user_info" ), 0 ) << "the log is recording";
   EXPECT_EQ( 0, statementsContaining( env( "PAM_PASSWORD" ) ) ) << "the password only logs in";
}

TEST_F( DirectoryLive, AWrongPasswordIsTriedThreeTimesAndNotHeld )
{
   Typed prompt( { "wrong-1", "", "wrong-3", env( "PAM_PASSWORD" ) } );
   EXPECT_FALSE( provider->signIn( prompt ) );
   EXPECT_EQ( 3, prompt.asked );
   EXPECT_TRUE( prompt.problems.value( 1 ).contains( "Access denied" ) );
   const auto db = US_Session::instance().openDatabase();
   EXPECT_NE( US_DB2::OK, db->lastErrno() );
}

TEST_F( DirectoryLive, ARejectedPasswordIsForgottenAtOnce )
{
   US_SharedSecret held( segment );
   const QString   owner = QStringList{ host, database(), env( "PAM_USER" ) }.join( "\n" );
   ASSERT_TRUE( held.save( owner, "changed-since", 600 ) );
   EXPECT_NE( US_DB2::OK, US_Session::instance().openDatabase()->lastErrno() );
   EXPECT_TRUE( held.load( owner ).isEmpty() );

   Typed prompt( { env( "PAM_PASSWORD" ) } );
   EXPECT_TRUE( provider->signIn( prompt ) );
   EXPECT_EQ( 1, prompt.asked );
}

TEST_F( DirectoryLive, ThePasswordExpiresAndSigningOutForgetsIt )
{
   Typed prompt( { env( "PAM_PASSWORD" ), env( "PAM_PASSWORD" ) } );
   auto  brief = program( 0 );
   EXPECT_TRUE( brief->signIn( prompt ) );
   EXPECT_NE( US_DB2::OK, brief->connect( profile )->lastErrno() ) << "already expired";

   ASSERT_TRUE( provider->signIn( prompt ) );
   EXPECT_EQ( 2, prompt.asked );
   provider->signOut();
   EXPECT_NE( US_DB2::OK, program()->connect( profile )->lastErrno() );
}

TEST_F( DirectoryLive, SigningTakesTheSignersOwnNetworkPassword )
{
   Typed prompt( { env( "PAM_PASSWORD" ) } );
   ASSERT_TRUE( provider->signIn( prompt ) );
   const auto confirmed = provider->reconfirm( "form", env( "PAM_PASSWORD" ), prompt );
   EXPECT_EQ( US_SigningResult::Status::Confirmed, confirmed.status() ) << confirmed.message().toStdString();
   EXPECT_EQ( "pam", confirmed.method() );
   EXPECT_EQ( US_SigningResult::Status::Refused, provider->reconfirm( "form", "wrong", prompt ).status() );
   EXPECT_EQ( US_SigningResult::Status::Refused, provider->reconfirm( "form", "-", prompt ).status() );
}
TEST_F( DirectoryLive, UpdatingAPamPersonKeepsTheirStoredPassword )
{
   // As the edit-users page creates a PAM person: a password nothing matches.
   sql( QString( "UPDATE people SET password = '__invalid__' WHERE personGUID = '%1'" ).arg( pat_guid ) );

   Typed prompt( { env( "PAM_PASSWORD" ) } );
   ASSERT_TRUE( provider->signIn( prompt ) );
   QString placeholder;
   QString error;
   ASSERT_TRUE( provider->read( IUS_PasswordStore::Secret::Person, profile, placeholder, error ) ) << error.toStdString();
   ASSERT_FALSE( placeholder.isEmpty() );

   const auto db = US_Session::instance().openDatabase();
   ASSERT_EQ( US_DB2::OK, db->lastErrno() ) << db->lastError().toStdString();
   const int status =
      updatePerson( *db, env( "PAM_PERSON_ID" ).toInt(), "Pat", "Pam", "pat@example.invalid", "555-0100", placeholder );
   EXPECT_EQ( US_DB2::OK, status ) << db->lastError().toStdString();

   const QStringList row = storedRow( pat_guid );
   ASSERT_EQ( 3, row.size() );
   EXPECT_EQ( "555-0100", row.at( 2 ) ) << "the update itself took effect";
   EXPECT_EQ( "__invalid__", row.at( 1 ) ) << "the password was not replaced by what the client sent";
}

TEST_F( PersonVerifierLive, UpdatingAPersonWithAPasswordStillSetsThePassword )
{
   useAlice();
   auto db = US_Session::instance().openDatabase();
   ASSERT_EQ( US_DB2::OK, db->lastErrno() ) << db->lastError().toStdString();
   const int personID = storedRow( alice_guid ).value( 0 ).toInt();
   ASSERT_GT( personID, 0 );

   const int changed = updatePerson( *db, personID, "Alice", "Shared", "alice@example.invalid", "555-0101", "a-new-password" );
   admin.rawQuery( QString( "SELECT password = MD5( 'a-new-password' ) FROM people WHERE personID = %1" ).arg( personID ) );
   const bool set = admin.next() && admin.value( 0 ).toInt() == 1;

   // Put it back before checking, so a failure does not break the other tests.
   sql( QString( "UPDATE people SET password = MD5( '%1' ), phone = '' WHERE personID = %2" )
           .arg( env( "ALICE_PASSWORD" ) )
           .arg( personID ) );
   EXPECT_EQ( US_DB2::OK, changed ) << db->lastError().toStdString();
   EXPECT_TRUE( set ) << "a normal account's password is still set by the update";
}

TEST_F( PersonVerifierLive, AnAdminEditingAnotherPersonKeepsThatPersonsPasswordAndLastLogin )
{
   const int personID = storedRow( alice_guid ).value( 0 ).toInt();
   ASSERT_GT( personID, 0 );
   sql( QString( "UPDATE people SET lastLogin = '2020-01-02 03:04:05' WHERE personID = %1" ).arg( personID ) );

   // The investigator window sends the signed-in user's own password with the update.
   const int changed =
      updatePerson( admin, personID, "Alice", "Shared", "alice@example.invalid", "555-0102", env( "ADMIN_PASSWORD" ) );
   admin.rawQuery(
      QString( "SELECT password = MD5( '%1' ), lastLogin = '2020-01-02 03:04:05', phone FROM people WHERE personID = %2" )
         .arg( env( "ALICE_PASSWORD" ) )
         .arg( personID ) );
   const bool    next      = admin.next();
   const bool    keptPw    = next && admin.value( 0 ).toInt() == 1;
   const bool    keptLogin = next && admin.value( 1 ).toInt() == 1;
   const QString phone     = next ? admin.value( 2 ).toString() : QString();

   sql( QString( "UPDATE people SET phone = '' WHERE personID = %1" ).arg( personID ) );
   EXPECT_EQ( US_DB2::OK, changed ) << admin.lastError().toStdString();
   EXPECT_EQ( "555-0102", phone ) << "the update itself took effect";
   EXPECT_TRUE( keptPw ) << "the person's password is not replaced by the admin's";
   EXPECT_TRUE( keptLogin ) << "an admin's edit is not a login by that person";
}
#endif
} // namespace
