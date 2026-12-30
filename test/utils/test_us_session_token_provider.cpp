//! \file test_us_session_token_provider.cpp
// The session token provider against scripted connections, without a server:
// when a server is taken for one without sessions, and when it is not.
#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_memory_token_store.h"
#include "us_password_provider.h"
#include "us_session_token_provider.h"

#include <QDateTime>
#include <QSharedPointer>
#include <memory>

namespace
{
using ::testing::NiceMock;

// A password connection whose capability check fails with a server error, or
// whose create_session fails, recording the calls it gets.
class OneConnection : public NiceMock<US_DB2_Mock>
{
   public:
      OneConnection( QStringList* sent, int capabilityCode, const QString& capabilityText, bool createFails ) :
          sent( sent ),
          code( capabilityCode ),
          failure( capabilityText ),
          createFails( createFails )
      {
         // The capability check: one row, or the server's error.
         ON_CALL( *this, rawQuery( ::testing::_ ) )
            .WillByDefault(
               [this]( const QString& statement )
               {
                  *this->sent << statement;
                  rows   = 0;
                  failed = statement.contains( "server_capabilities" ) && code != 0;
                  if ( !failed && statement.contains( "server_capabilities" ) )
                  {
                     rows = 1;
                  }
               } );
         ON_CALL( *this, next() ).WillByDefault( [this]() { return rows-- > 0; } );
         ON_CALL( *this, value( ::testing::_ ) ).WillByDefault( []( unsigned ) { return QVariant( 1 ); } );
         ON_CALL( *this, statusQuery( ::testing::An<const QStringList&>() ) )
            .WillByDefault(
               [this]( const QStringList& arguments )
               {
                  *this->sent << arguments.value( 0 );
                  if ( this->createFails && arguments.value( 0 ) == "create_session" )
                  {
                     failed  = true;
                     code    = 0;
                     failure = QStringLiteral( "MySQL error: create_session failed" );
                     return static_cast<int>( IUS_DB2::DBERROR );
                  }
                  return static_cast<int>( IUS_DB2::OK );
               } );
         ON_CALL( *this, lastErrno() ).WillByDefault( [this]() { return failed ? IUS_DB2::DBERROR : IUS_DB2::OK; } );
         ON_CALL( *this, lastError() ).WillByDefault( [this]() { return failed ? failure : QString(); } );
      }

      Failure lastFailure() override
      {
         return Failure{ lastErrno(), failed ? code : 0, lastError() };
      }

   private:
      QStringList* sent;
      int          code;
      QString      failure;
      bool         createFails;
      bool         failed = false;
      int          rows   = 0;
};

class PasswordOnly : public US_PasswordProvider
{
   public:
      QStringList              sent;
      int                      connects       = 0;
      int                      capabilityCode = 1305;
      QString                  capabilityText = QStringLiteral( "MySQL error: PROCEDURE us3.server_capabilities does not exist" );
      bool                     createFails    = false;

      std::unique_ptr<IUS_DB2> connect( const QStringList& ) override
      {
         // Only the first connection's check fails, as on a server that has no procedure.
         const int code = connects++ == 0 ? capabilityCode : 0;
         return std::unique_ptr<IUS_DB2>( new OneConnection( &sent, code, capabilityText, createFails ) );
      }
      bool read( Secret, const QStringList&, QString&, QString& ) override
      {
         return false;
      }
};

const QStringList profile{ "d", "user", "db", "host", "a", "b", "e@example.invalid", "c", "d", "guid" };
const QString     owner = QStringLiteral( "host\ndb\nguid" ); // whose entry the profile's sign-in is

struct Fixture
{
      QSharedPointer<PasswordOnly>   password{ new PasswordOnly };
      QSharedPointer<IUS_TokenStore> store{ new US_MemoryTokenStore };
      US_SessionTokenProvider        provider{ password, store };
};
} // namespace

TEST( SessionTokenProvider, AServerWithoutTheSessionProceduresIsUsedWithThePassword )
{
   Fixture made;
   auto    db = made.provider.connect( profile );
   EXPECT_EQ( static_cast<int>( IUS_DB2::OK ), db->lastErrno() ) << db->lastError().toStdString();
   EXPECT_FALSE( made.password->sent.contains( "create_session" ) );
   EXPECT_TRUE( made.provider.currentToken().isEmpty() );

   made.provider.connect( profile );
   EXPECT_EQ( 3, made.password->connects ) << "the server is not asked again";
}

TEST( SessionTokenProvider, AReadOnlyReportConnectionStartsNoSession )
{
   Fixture made;
   made.password->capabilityCode = 0;
   qputenv( "US3_DB_SHARED_SNAPSHOT", "1" );
   auto db = made.provider.connect( profile );
   qunsetenv( "US3_DB_SHARED_SNAPSHOT" );
   EXPECT_EQ( static_cast<int>( IUS_DB2::OK ), db->lastErrno() ) << db->lastError().toStdString();
   EXPECT_EQ( 1, made.password->connects );
   EXPECT_TRUE( made.password->sent.isEmpty() ) << made.password->sent.join( "; " ).toStdString();
}

namespace
{
// A method that keeps a secret for the person's other programs, as the master
// password method does.
class KeepsASecret : public PasswordOnly
{
   public:
      QString                  held  = QStringLiteral( "the master password" );
      int                      asked = 0; // connections made without the secret, which would ask

      std::unique_ptr<IUS_DB2> connect( const QStringList& given ) override
      {
         if ( held.isEmpty() )
         {
            ++asked;
            held = QStringLiteral( "the master password" );
         }
         return PasswordOnly::connect( given );
      }
      QString sessionSecret( const QStringList& ) override
      {
         return held;
      }
      bool adoptSessionSecret( const QStringList&, const QString& secret ) override
      {
         held = secret;
         return true;
      }
      void forgetSessionSecret( const QStringList& ) override
      {
         held.clear();
      }
};

struct Sharing
{
      QSharedPointer<IUS_TokenStore> store{ new US_MemoryTokenStore };
      QSharedPointer<KeepsASecret>   first{ new KeepsASecret };
      QSharedPointer<KeepsASecret>   second{ new KeepsASecret };
      US_SessionTokenProvider        one{ first, store };
      US_SessionTokenProvider        two{ second, store };
};
} // namespace

TEST( SessionTokenProvider, AServerWithoutSessionsSharesTheSecretAloneWithTheOtherPrograms )
{
   Sharing made;
   ASSERT_EQ( static_cast<int>( IUS_DB2::OK ), made.one.connect( profile )->lastErrno() );
   IUS_TokenStore::Entry entry;
   QString               error;
   ASSERT_TRUE( made.store->load( owner, entry, error ) );
   EXPECT_TRUE( entry.token.isEmpty() ) << "no session, so no token";
   EXPECT_EQ( "the master password", entry.secret );
   EXPECT_GT( entry.expires, QDateTime::currentSecsSinceEpoch() );

   made.second->held.clear(); // another program, started without the master password
   ASSERT_EQ( static_cast<int>( IUS_DB2::OK ), made.two.connect( profile )->lastErrno() );
   EXPECT_EQ( "the master password", made.second->held ) << "taken from the shared entry";
   EXPECT_EQ( 0, made.second->asked ) << "the second program did not ask";
   EXPECT_TRUE( made.two.currentToken().isEmpty() ) << "there is still no session";
}

TEST( SessionTokenProvider, AServerWithoutSessionsEndsTheSharedSecretEverywhereAtSignOut )
{
   Sharing made;
   ASSERT_EQ( static_cast<int>( IUS_DB2::OK ), made.one.connect( profile )->lastErrno() );
   made.second->held.clear();
   ASSERT_EQ( static_cast<int>( IUS_DB2::OK ), made.two.connect( profile )->lastErrno() );

   EXPECT_TRUE( made.two.signOut() );
   auto refused = made.one.connect( profile );
   EXPECT_NE( static_cast<int>( IUS_DB2::OK ), refused->lastErrno() ) << "not reconnected unseen";
   EXPECT_TRUE( made.first->held.isEmpty() ) << "the first program forgot the secret";

   // Signing in again shares again.
   ASSERT_EQ( static_cast<int>( IUS_DB2::OK ), made.one.connect( profile )->lastErrno() );
   EXPECT_EQ( 1, made.first->asked );
   made.second->held.clear();
   ASSERT_EQ( static_cast<int>( IUS_DB2::OK ), made.two.connect( profile )->lastErrno() );
   EXPECT_EQ( 0, made.second->asked );
}

TEST( SessionTokenProvider, AMethodThatKeepsNothingSharesNothingWithoutSessions )
{
   Fixture made;
   ASSERT_EQ( static_cast<int>( IUS_DB2::OK ), made.provider.connect( profile )->lastErrno() );
   IUS_TokenStore::Entry entry;
   QString               error;
   ASSERT_TRUE( made.store->load( owner, entry, error ) );
   EXPECT_TRUE( entry.token.isEmpty() );
   EXPECT_TRUE( entry.secret.isEmpty() ) << "nothing kept, so nothing shared";
}

TEST( SessionTokenProvider, TheServerCodeNotTheMessageMarksAnOlderServer )
{
   Fixture made;
   made.password->capabilityText = QStringLiteral( "MySQL error: la procedura us3.server_capabilities non esiste" );
   EXPECT_EQ( static_cast<int>( IUS_DB2::OK ), made.provider.connect( profile )->lastErrno() );
}

TEST( SessionTokenProvider, AnotherFailedCheckIsNotTakenForAnOlderServer )
{
   Fixture made;
   made.password->capabilityCode = 1370; // execute command denied, as before a site's grants
   auto db                       = made.provider.connect( profile );
   EXPECT_NE( static_cast<int>( IUS_DB2::OK ), db->lastErrno() );
   EXPECT_TRUE( db->lastError().contains( "does not exist" ) );
   EXPECT_EQ( 1, made.password->connects ) << "no second connection using just a password";
}

TEST( SessionTokenProvider, AFailedSessionStartIsNotAPasswordSession )
{
   Fixture made;
   made.password->capabilityCode = 0;
   made.password->createFails    = true;
   auto db                       = made.provider.connect( profile );
   EXPECT_NE( static_cast<int>( IUS_DB2::OK ), db->lastErrno() );
   EXPECT_TRUE( db->lastError().contains( "create_session failed" ) );
   EXPECT_EQ( 1, made.password->connects );
   EXPECT_TRUE( made.provider.currentToken().isEmpty() );
}

namespace
{
// A server account provider on a computer without the site's desktop account.
class PersonWithoutDesktop : public PasswordOnly
{
   public:
      bool logsInAsPerson() const override
      {
         return true;
      }
      bool sessionLogin( const QStringList&, QString&, QString&, QString& error ) override
      {
         error = QStringLiteral( "no desktop account" );
         return false;
      }
};
} // namespace

TEST( SessionTokenProvider, AServerAccountSignInNeedsTheDesktopAccountBeforeUsingThePassword )
{
   QSharedPointer<PersonWithoutDesktop> person( new PersonWithoutDesktop );
   US_SessionTokenProvider              provider( person, QSharedPointer<IUS_TokenStore>( new US_MemoryTokenStore ) );
   auto                                 db = provider.connect( profile );
   EXPECT_NE( static_cast<int>( IUS_DB2::OK ), db->lastErrno() );
   EXPECT_TRUE( db->lastError().contains( "no desktop account" ) );
   EXPECT_EQ( 0, person->connects );
}
