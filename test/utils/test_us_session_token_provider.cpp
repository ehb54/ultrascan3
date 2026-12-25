//! \file test_us_session_token_provider.cpp
// The session token provider against scripted connections, without a server:
// when a server is taken for one without sessions, and when it is not.
#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_memory_token_store.h"
#include "us_password_provider.h"
#include "us_session_token_provider.h"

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
         ON_CALL( *this, statusQuery( ::testing::An<const QString&>() ) )
            .WillByDefault(
               [this]( const QString& statement )
               {
                  *this->sent << statement;
                  if ( statement.contains( "server_capabilities" ) && code != 0 )
                  {
                     failed = true;
                     return static_cast<int>( IUS_DB2::DBERROR );
                  }
                  return static_cast<int>( IUS_DB2::OK );
               } );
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
