//! \file test_us_session_token_provider.cpp
// The session token provider against scripted connections, without a server.
#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_password_provider.h"
#include "us_session_token_provider.h"

#include <QSharedPointer>
#include <QUuid>
#include <memory>

namespace
{
using ::testing::NiceMock;

// A connection that answers create_session with the given error and records the calls
class OneConnection : public NiceMock<US_DB2_Mock>
{
   public:
      OneConnection( QStringList* sent, int errnoAfter, const QString& textAfter, bool fails ) :
          sent( sent ),
          errnoValue( errnoAfter ),
          text( textAfter ),
          failCreate( fails )
      {
         using ::testing::_;
         ON_CALL( *this, statusQuery( ::testing::An<const QStringList&>() ) )
            .WillByDefault(
               [this]( const QStringList& a )
               {
                  *this->sent << a.value( 0 );
                  if ( failCreate && a.value( 0 ) == "create_session" )
                  {
                     errnoValue = IUS_DB2::DBERROR;
                     text       = QStringLiteral( "MySQL error: PROCEDURE us3.create_session does not exist" );
                     return static_cast<int>( IUS_DB2::DBERROR );
                  }
                  return static_cast<int>( IUS_DB2::OK );
               } );
         ON_CALL( *this, lastErrno() ).WillByDefault( [this]() { return errnoValue; } );
         ON_CALL( *this, lastError() ).WillByDefault( [this]() { return text; } );
      }

   private:
      QStringList* sent;
      int          errnoValue;
      QString      text;
      bool         failCreate;
};

class PasswordOnly : public US_PasswordProvider
{
   public:
      QStringList              sent;
      int                      connects{ 0 };
      bool                     oldServer{ true };

      std::unique_ptr<IUS_DB2> connect( const QStringList& ) override
      {
         ++connects;
         return std::unique_ptr<IUS_DB2>( new OneConnection( &sent, IUS_DB2::OK, QString(), oldServer ) );
      }
      bool read( Secret, const QStringList&, QString&, QString& ) override
      {
         return false;
      }
};
} // namespace

TEST( SessionTokenProvider, AServerWithoutCreateSessionSignsInWithThePasswordLikeThePasswordProvider )
{
   QSharedPointer<PasswordOnly> password( new PasswordOnly );
   US_SessionTokenProvider      provider( password, 3600, "us3unit" + QUuid::createUuid().toString( QUuid::Id128 ).left( 10 ) );
   const QStringList            profile{ "d", "user", "db", "host", "a", "b", "e@example.invalid", "c", "d", "guid" };

   auto                         db = provider.connect( profile );

   ASSERT_TRUE( db != nullptr );
   EXPECT_EQ( static_cast<int>( IUS_DB2::OK ), db->lastErrno() ) << db->lastError().toStdString();
   EXPECT_TRUE( password->sent.contains( "create_session" ) );
   EXPECT_TRUE( provider.currentToken().isEmpty() );
}
