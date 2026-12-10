//! \file test_us_shared_run.cpp
#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_shared_run.h"

using ::testing::AnyNumber;
using ::testing::Eq;
using ::testing::Matcher;
using ::testing::Return;
using ::testing::StrictMock;

namespace
{
Matcher<const QStringList&> args( const QStringList& expected )
{
   return Matcher<const QStringList&>( Eq( expected ) );
}

// A connector whose accept call also returns the first result row
class RowDb : public StrictMock<US_DB2_Mock>
{
   public:
      QStringList lastArgs;
      int         status = 0;
      QStringList row;
      int         statusQueryRow( const QStringList& arguments, QStringList& firstRow ) override
      {
         lastArgs = arguments;
         firstRow = row;
         return status;
      }
};

class SharedRun : public QtTestBase
{
   protected:
      StrictMock<US_DB2_Mock> db;
};
} // namespace

TEST_F( SharedRun, DigestIsSha256HexOfUtf8 )
{
   EXPECT_EQ( QString( "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" ), US_SharedRun::xmlDigest( "abc" ) );
   EXPECT_NE( US_SharedRun::xmlDigest( "abc" ), US_SharedRun::xmlDigest( "abc\n" ) );
   EXPECT_EQ( 64, US_SharedRun::xmlDigest( QString::fromUtf8( "\xc3\xa9" ) ).size() );
}

TEST_F( SharedRun, SubmissionIdsAreUnique )
{
   EXPECT_NE( US_SharedRun::newSubmissionId(), US_SharedRun::newSubmissionId() );
   EXPECT_LE( US_SharedRun::newSubmissionId().size(), 36 );
}

TEST_F( SharedRun, AcceptanceNeededOnlyForSharedOrOtherInvestigator )
{
   EXPECT_FALSE( US_SharedRun::needsAcceptance( false, 5, 5 ) );
   EXPECT_TRUE( US_SharedRun::needsAcceptance( true, 5, 5 ) );
   EXPECT_TRUE( US_SharedRun::needsAcceptance( false, 6, 5 ) );
}

TEST_F( SharedRun, ListsSharedProtocolsAsEntries )
{
   EXPECT_CALL( db, query( args( { "get_shared_protocol_desc" } ) ) );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) ).WillOnce( Return( false ) );
   EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( 12 ) ) );
   EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "Shared run" ) ) );
   EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( 0 ) ) );
   EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( 7 ) ) );

   QList<QStringList> entries;
   ASSERT_EQ( 1, US_SharedRun::listShared( entries, &db ) );
   EXPECT_EQ( QString( "Shared run" ), entries[0][0] );
   EXPECT_EQ( QString( "12" ), entries[0][2] );
   EXPECT_TRUE( entries[0][3].contains( "7" ) );
}

TEST_F( SharedRun, FailedListReportsServerError )
{
   EXPECT_CALL( db, query( args( { "get_shared_protocol_desc" } ) ) );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::BADPASS ) );
   EXPECT_CALL( db, lastError() ).WillRepeatedly( Return( QString( "bad password" ) ) );

   QList<QStringList> entries{ QStringList{ "stale" } };
   QString            err;
   EXPECT_EQ( -1, US_SharedRun::listShared( entries, &db, &err ) );
   EXPECT_TRUE( entries.isEmpty() );
   EXPECT_EQ( QString( "bad password" ), err );
}

TEST_F( SharedRun, ReadsProtocolXmlAndOwner )
{
   EXPECT_CALL( db, query( args( { "get_protocol_info", "12" } ) ) );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( "<protocol/>" ) ) );
   EXPECT_CALL( db, value( 14 ) ).WillOnce( Return( QVariant( 7 ) ) );

   QString xml, owner;
   ASSERT_TRUE( US_SharedRun::readShared( 12, &xml, &owner, &db ) );
   EXPECT_EQ( QString( "<protocol/>" ), xml );
   EXPECT_EQ( QString( "7" ), owner );
}

TEST_F( SharedRun, RefusedReadReturnsFalseWithError )
{
   EXPECT_CALL( db, query( args( { "get_protocol_info", "12" } ) ) );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::NOTPERMITTED ) );
   EXPECT_CALL( db, lastError() ).WillRepeatedly( Return( QString( "denied" ) ) );

   QString xml = "stale", err;
   EXPECT_FALSE( US_SharedRun::readShared( 12, &xml, nullptr, &db, &err ) );
   EXPECT_TRUE( xml.isEmpty() );
   EXPECT_EQ( QString( "denied" ), err );
}

TEST_F( SharedRun, AcceptSendsDigestAndReturnsAcceptId )
{
   RowDb rdb;
   rdb.row = QStringList{ "0", "41" };
   EXPECT_CALL( rdb, lastError() ).Times( AnyNumber() ).WillRepeatedly( Return( QString() ) );

   int     acceptID = 0;
   QString err;
   ASSERT_TRUE( US_SharedRun::accept( 12, 5, "sub-1", "abc", &acceptID, &rdb, &err ) );
   EXPECT_EQ( 41, acceptID );
   EXPECT_EQ( ( QStringList{ "access_run_accept", "12", "5", "sub-1", US_SharedRun::xmlDigest( "abc" ) } ), rdb.lastArgs );
}

TEST_F( SharedRun, RefusedAcceptReturnsFalseWithServerText )
{
   RowDb rdb;
   rdb.status = IUS_DB2::NOTPERMITTED;
   EXPECT_CALL( rdb, lastError() ).Times( AnyNumber() ).WillRepeatedly( Return( QString() ) );

   int     acceptID = 9;
   QString err;
   EXPECT_FALSE( US_SharedRun::accept( 12, 5, "sub-1", "abc", &acceptID, &rdb, &err ) );
   EXPECT_EQ( 0, acceptID );
   EXPECT_TRUE( err.contains( "permission" ) );
}

TEST_F( SharedRun, ChangedProtocolStatusSaysToReload )
{
   EXPECT_TRUE( US_SharedRun::statusText( 561 ).contains( "changed" ) );
}
