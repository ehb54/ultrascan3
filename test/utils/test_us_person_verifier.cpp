//! \file test_us_person_verifier.cpp
// How US_ProfilePersonVerifier decides, over scripted logins. The test in
// test_us_person_verifier_live.cpp runs it against a server with PAM.

#include <gtest/gtest.h>

#include <QList>
#include <QPair>

#include "us_profile_person_verifier.h"

namespace
{
using Status = US_PersonConfirmation::Status;
using Method = US_PersonConfirmation::Method;
using Login  = US_ProfilePersonVerifier::Login;

const QString saved    = "saved-database-password";
const QString instance = "lims.example/uslims3_a";

Login         answer( int status, int personID = 0, bool connected = true )
{
   return { connected,
            status,
            instance,
            personID,
            status == IUS_DB2::OK ? QString()
                                  : QString( status == IUS_DB2::BADPASS ? "MySQL: Invalid password" : "server reason" ) };
}

// A server holding one account, recording what it was sent.
struct Server
{
      bool                           pam    = false;
      int                            person = 7;
      QString                        secret = "own-password";
      QList<QPair<QString, QString>> logins;

      US_ProfilePersonVerifier       verifier()
      {
         return US_ProfilePersonVerifier(
            [this]( const QString& database, const QString& personal )
            {
               logins << qMakePair( database, personal );
               if ( pam )
               { // The database login is the check; the person password is ignored
                  return database == secret ? answer( IUS_DB2::OK, person ) : answer( IUS_DB2::NOT_CONNECTED, 0, false );
               }
               return personal == secret ? answer( IUS_DB2::OK, person ) : answer( IUS_DB2::BADPASS );
            },
            pam ? secret : saved );
      }
};

US_AuthenticationResult signedIn( int person = 7 )
{
   return US_AuthenticationResult::authenticated( instance, person, 4 );
}

TEST( PersonVerifier, ConfirmsAPasswordAccountByItsOwnPassword )
{
   Server     server;
   const auto result = server.verifier().confirm( signedIn(), "own-password" );

   EXPECT_TRUE( result.isConfirmed() );
   EXPECT_EQ( Method::Password, result.method() );
   // The secret is only ever the person password.
   for ( const auto& login : server.logins )
   {
      EXPECT_EQ( saved, login.first );
   }
}

TEST( PersonVerifier, ConfirmsAPamAccountByTheDatabaseLogin )
{
   Server server;
   server.pam        = true;
   const auto result = server.verifier().confirm( signedIn(), "own-password" );

   EXPECT_TRUE( result.isConfirmed() );
   EXPECT_EQ( Method::Pam, result.method() );
   // The secret is only ever the database password.
   for ( const auto& login : server.logins )
   {
      EXPECT_NE( QString( "own-password" ), login.second );
   }
}

TEST( PersonVerifier, RefusesAWrongSecretForEitherKindOfAccount )
{
   for ( const bool pam : { false, true } )
   {
      SCOPED_TRACE( pam );
      Server server;
      server.pam        = pam;
      const auto result = server.verifier().confirm( signedIn(), "another-password" );
      EXPECT_EQ( Status::Refused, result.status() );
      EXPECT_EQ( Method::None, result.method() );
   }
}

TEST( PersonVerifier, RefusesAPersonOrInstallationOtherThanTheSignedInOne )
{
   Server server;
   EXPECT_EQ( Status::Refused, server.verifier().confirm( signedIn( 8 ), "own-password" ).status() );
   const auto elsewhere = US_AuthenticationResult::authenticated( "other.example/uslims3_a", 7, 4 );
   EXPECT_EQ( Status::Refused, server.verifier().confirm( elsewhere, "own-password" ).status() );
}

// A probe that fails for any reason but the password must not be read as "this
// account checks person passwords": a PAM account would then accept anything.
TEST( PersonVerifier, SendsTheSecretNowhereWhenTheProbeDecidesNothing )
{
   const QList<QPair<Login, Status>> cases{ { answer( IUS_DB2::NOT_CONNECTED, 0, false ), Status::Unavailable },
                                            { answer( IUS_DB2::DBERROR ), Status::Unavailable },
                                            { answer( IUS_DB2::UNKNOWN_ERR ), Status::Unavailable },
                                            { answer( IUS_DB2::INACTIVE ), Status::Refused },
                                            { answer( IUS_DB2::NO_ACCT ), Status::Refused },
                                            { answer( IUS_DB2::NOTPERMITTED ), Status::Refused } };
   for ( const auto& item : cases )
   {
      SCOPED_TRACE( item.first.status );
      int                      logins = 0;
      US_ProfilePersonVerifier verifier(
         [&]( const QString& database, const QString& personal )
         {
            ++logins;
            EXPECT_NE( QString( "own-password" ), database );
            EXPECT_NE( QString( "own-password" ), personal );
            return item.first;
         },
         saved );
      EXPECT_EQ( item.second, verifier.confirm( signedIn(), "own-password" ).status() );
      EXPECT_EQ( 1, logins );
   }
}

// A low user level is BADPASS too, and a PAM account can have one: the secret,
// a network password there, must not go out as a procedure argument.
TEST( PersonVerifier, SendsTheSecretNowhereForABadpassThatIsNotAboutThePassword )
{
   QStringList              sent;
   US_ProfilePersonVerifier verifier(
      [&sent]( const QString& database, const QString& personal )
      {
         sent << database << personal;
         US_ProfilePersonVerifier::Login login = answer( IUS_DB2::BADPASS );
         login.error                           = "MySQL: Invalid user level";
         return login;
      },
      saved );

   EXPECT_EQ( Status::Refused, verifier.confirm( signedIn(), "network-password" ).status() );
   EXPECT_EQ( 2, sent.size() ) << "the probe only";
   EXPECT_FALSE( sent.contains( "network-password" ) );
}

TEST( PersonVerifier, DoesNotLogInWithoutAnActorASecretOrASavedPassword )
{
   int        logins  = 0;
   const auto connect = [&]( const QString&, const QString& )
   {
      ++logins;
      return answer( IUS_DB2::OK, 7 );
   };
   US_ProfilePersonVerifier verifier( connect, saved );

   const auto               nobody = US_AuthenticationResult::unavailable( "offline" );
   EXPECT_EQ( Status::Unavailable, verifier.confirm( nobody, "own-password" ).status() );
   EXPECT_EQ( Status::Refused, verifier.confirm( signedIn(), "" ).status() );
   US_ProfilePersonVerifier locked( connect, "" );
   EXPECT_EQ( Status::Unavailable, locked.confirm( signedIn(), "own-password" ).status() );
   EXPECT_EQ( 0, logins );
}
} // namespace
