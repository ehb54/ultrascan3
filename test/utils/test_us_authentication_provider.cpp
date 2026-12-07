//! \file test_us_authentication_provider.cpp
// The authentication result's contract, the saved-profile provider on a
// given connection, and how the session picks a provider. test/gui/test_us_buffer_auth_live.cpp runs the provider
// against a real server.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_profile_authentication_provider.h"
#include "us_session.h"

using ::testing::Eq;
using ::testing::InSequence;
using ::testing::Matcher;
using ::testing::Return;
using ::testing::StrictMock;

namespace
{
using Status = US_AuthenticationResult::Status;

void expectNoActor( const US_AuthenticationResult& result, Status status )
{
   EXPECT_EQ( status, result.status() );
   EXPECT_FALSE( result.isAuthenticated() );
   EXPECT_TRUE( result.instance().isEmpty() );
   EXPECT_EQ( 0, result.personID() );
   EXPECT_EQ( 0, result.userLevel() );
}

TEST( AuthenticationResult, OnlyAnIdentifiedPersonIsAuthenticated )
{
   const auto result = US_AuthenticationResult::authenticated( "lims.example/uslims3_a", 7, 2 );
   ASSERT_TRUE( result.isAuthenticated() );
   EXPECT_EQ( QString( "lims.example/uslims3_a" ), result.instance() );
   EXPECT_EQ( 7, result.personID() );
   EXPECT_EQ( 2, result.userLevel() );
   EXPECT_TRUE( result.message().isEmpty() );

   expectNoActor( US_AuthenticationResult::authenticated( "", 7, 4 ), Status::Unavailable );
   expectNoActor( US_AuthenticationResult::authenticated( "lims.example/uslims3_a", 0, 4 ), Status::Unavailable );
   expectNoActor( US_AuthenticationResult::authenticated( "lims.example/uslims3_a", -1, 4 ), Status::Unavailable );
   expectNoActor( US_AuthenticationResult::cancelled( "no" ), Status::Cancelled );
   expectNoActor( US_AuthenticationResult::refused( "no" ), Status::Refused );
   expectNoActor( US_AuthenticationResult::unavailable( "no" ), Status::Unavailable );
}

class ProfileAuthentication : public QtTestBase
{
   protected:
      StrictMock<US_DB2_Mock> db;

      void                    SetUp() override
      {
         EXPECT_CALL( db, instance() ).WillRepeatedly( Return( QString( "lims.example/uslims3_a" ) ) );
      }

      void expectQuery( int status )
      {
         EXPECT_CALL( db, query( Matcher<const QStringList&>( Eq( QStringList{ "get_user_info" } ) ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( status ) );
      }
      void expectPerson( int id, int level )
      {
         expectQuery( IUS_DB2::OK );
         EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( id ) ) );
         EXPECT_CALL( db, value( 5 ) ).WillOnce( Return( QVariant( level ) ) );
      }
};

TEST_F( ProfileAuthentication, ReadsThePersonAndLevelFromTheGivenConnection )
{
   InSequence sequence;
   expectPerson( 12, 3 );

   US_ProfileAuthenticationProvider provider( db );
   const auto                       result = provider.resolveSession();
   ASSERT_TRUE( result.isAuthenticated() );
   EXPECT_EQ( QString( "lims.example/uslims3_a" ), result.instance() );
   EXPECT_EQ( 12, result.personID() );
   EXPECT_EQ( 3, result.userLevel() );
}

TEST_F( ProfileAuthentication, DistinguishesARefusalFromAnUnavailableAnswer )
{
   const QList<QPair<int, Status>> cases{
      { IUS_DB2::NO_ACCT, Status::Refused },           { IUS_DB2::INACTIVE, Status::Refused },
      { IUS_DB2::BADPASS, Status::Refused },           { IUS_DB2::NOTPERMITTED, Status::Refused },
      { IUS_DB2::NOT_CONNECTED, Status::Unavailable }, { IUS_DB2::DBERROR, Status::Unavailable }
   };
   US_ProfileAuthenticationProvider provider( db );
   for ( const auto& item : cases )
   {
      SCOPED_TRACE( item.first );
      InSequence sequence;
      expectQuery( item.first );
      EXPECT_CALL( db, lastError() ).WillOnce( Return( QString( "the server's reason" ) ) );

      const auto result = provider.resolveSession();
      expectNoActor( result, item.second );
      EXPECT_EQ( QString( "the server's reason" ), result.message() );
   }
}

TEST_F( ProfileAuthentication, AnAnswerWithoutAPersonIsUnavailable )
{
   InSequence sequence;
   expectQuery( IUS_DB2::OK );
   EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
   EXPECT_CALL( db, lastError() ).WillOnce( Return( QString() ) );

   US_ProfileAuthenticationProvider provider( db );
   expectNoActor( provider.resolveSession(), Status::Unavailable );
}

TEST_F( ProfileAuthentication, KeepsNoActorFromAnEarlierAnswer )
{
   InSequence sequence;
   expectPerson( 12, 4 );
   expectQuery( IUS_DB2::NOT_CONNECTED );
   EXPECT_CALL( db, lastError() ).WillOnce( Return( QString( "gone" ) ) );

   US_ProfileAuthenticationProvider provider( db );
   ASSERT_TRUE( provider.resolveSession().isAuthenticated() );
   expectNoActor( provider.resolveSession(), Status::Unavailable );
}

TEST_F( ProfileAuthentication, AConnectionThatCannotSayWhereItIsHasNoActor )
{
   EXPECT_CALL( db, instance() ).WillOnce( Return( QString() ) );
   InSequence sequence;
   expectPerson( 12, 4 );

   US_ProfileAuthenticationProvider provider( db );
   expectNoActor( provider.resolveSession(), Status::Unavailable );
}

class FixedAuthentication : public IUS_AuthenticationProvider
{
   public:
      US_AuthenticationResult resolveSession() override
      {
         return US_AuthenticationResult::authenticated( "other/backend", 31, 2 );
      }
};

class SessionActor : public ProfileAuthentication
{
   protected:
      US_SessionOverride override_session{ QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) };
      US_Session&        session = override_session.session();
};

TEST_F( SessionActor, IsTheProfilePersonByDefault )
{
   InSequence sequence;
   expectPerson( 12, 3 );

   const auto actor = session.resolveActor( db );
   ASSERT_TRUE( actor.isAuthenticated() );
   EXPECT_EQ( 12, actor.personID() );
   EXPECT_EQ( QString( "lims.example/uslims3_a" ), actor.instance() );
}

TEST_F( SessionActor, ComesFromAProviderMadeForTheOperationsConnectionEveryTime )
{
   QList<IUS_DB2*> made_for;
   session.setAuthenticationFactory(
      [&made_for]( IUS_DB2& connection )
      {
         made_for << &connection;
         return std::unique_ptr<IUS_AuthenticationProvider>( new FixedAuthentication );
      } );

   // The strict mock fails if the connection is asked who it is.
   EXPECT_EQ( 31, session.resolveActor( db ).personID() );
   EXPECT_EQ( 31, session.resolveActor( db ).personID() );
   EXPECT_EQ( QList<IUS_DB2*>( { &db, &db } ), made_for );
}

TEST_F( SessionActor, IsUnavailableWhenTheInstalledFactoryMakesNoProvider )
{
   session.setAuthenticationFactory( []( IUS_DB2& ) { return std::unique_ptr<IUS_AuthenticationProvider>(); } );

   // No fallback to the profile: the strict mock would see the query.
   expectNoActor( session.resolveActor( db ), Status::Unavailable );
}

TEST_F( SessionActor, ReturnsToTheProfilePersonWhenTheFactoryIsRemoved )
{
   session.setAuthenticationFactory( []( IUS_DB2& ) { return std::unique_ptr<IUS_AuthenticationProvider>(); } );
   session.setAuthenticationFactory( {} );
   InSequence sequence;
   expectPerson( 12, 3 );

   EXPECT_EQ( 12, session.resolveActor( db ).personID() );
}
} // namespace
