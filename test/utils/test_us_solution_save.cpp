//! \file test_us_solution_save.cpp
// Typed NULL in the authenticated routine builder, and the atomic solution save payload.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_db2.h"
#include "us_solution.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using ::testing::_;
using ::testing::Eq;
using ::testing::Matcher;
using ::testing::Return;
using ::testing::StrictMock;

namespace
{
const QString kSolution = "aaaaaaaa-1111-2222-3333-444444444444";
const QString kBuffer   = "bbbbbbbb-1111-2222-3333-444444444444";
const QString kAnalyteA = "cccccccc-1111-2222-3333-444444444444";
const QString kAnalyteB = "dddddddd-1111-2222-3333-444444444444";
const QString kPerson   = "11111111-2222-3333-4444-555555555555";

QString       call( const QStringList& arguments )
{
   return US_DB2::composeQuery( "CALL", arguments, kPerson, "pw" );
}

US_Solution::AnalyteInfo analyte( const QString& guid, double amount )
{
   US_Solution::AnalyteInfo info;
   info.analyte.analyteGUID = guid;
   info.amount              = amount;
   return info;
}

US_Solution makeSolution()
{
   US_Solution s;
   s.solutionGUID = kSolution;
   s.solutionDesc = "Lysozyme";
   s.commonVbar20 = 0.72;
   s.storageTemp  = 4.0;
   s.notes        = "n";
   s.buffer.GUID  = kBuffer;
   s.analyteInfo << analyte( kAnalyteA, 0.5 ) << analyte( kAnalyteB, 2.25 );
   return s;
}

QJsonObject parse( const QString& json )
{
   return QJsonDocument::fromJson( json.toUtf8() ).object();
}

Matcher<const QStringList&> anyArgs()
{
   return Matcher<const QStringList&>( _ );
}
} // namespace

TEST( UsDb2TypedNull, StringArgumentsComposeByteForByte )
{
   EXPECT_EQ( call( QStringList() << "p" << "a" << "b" ).toStdString(),
              "CALL p('11111111-2222-3333-4444-555555555555', 'pw', 'a', 'b')" );
   EXPECT_EQ( call( QStringList() << "p" << "O'Brien" << "C:\\x" ).toStdString(),
              "CALL p('11111111-2222-3333-4444-555555555555', 'pw', 'O\\'Brien', 'C:\\\\x')" );
   EXPECT_EQ( US_DB2::composeQuery( "SELECT", QStringList() << "f", "g'", "p\\" ).toStdString(), "SELECT f('g\\'', 'p\\\\')" );
}

TEST( UsDb2TypedNull, AnEmptyStringStaysAQuotedEmptyString )
{
   EXPECT_EQ( call( QStringList() << "p" << QString( "" ) << QString() ).toStdString(),
              "CALL p('11111111-2222-3333-4444-555555555555', 'pw', '', '')" );
}

TEST( UsDb2TypedNull, TheWordNullStaysAQuotedString )
{
   EXPECT_EQ( call( QStringList() << "p" << "NULL" << "null" ).toStdString(),
              "CALL p('11111111-2222-3333-4444-555555555555', 'pw', 'NULL', 'null')" );
}

TEST( UsDb2TypedNull, TheMarkerEmitsUnquotedNull )
{
   EXPECT_EQ( call( QStringList() << "p" << "1" << IUS_DB2::nullArgument() << "x" ).toStdString(),
              "CALL p('11111111-2222-3333-4444-555555555555', 'pw', '1', NULL, 'x')" );
   EXPECT_EQ( US_DB2::composeQuery( "SELECT", QStringList() << "f" << IUS_DB2::nullArgument(), "g", "p" ).toStdString(),
              "SELECT f('g', 'p', NULL)" );
}

TEST( UsDb2TypedNull, OnlyTheWholeMarkerIsNull )
{
   EXPECT_TRUE( IUS_DB2::isNullArgument( IUS_DB2::nullArgument() ) );
   EXPECT_FALSE( IUS_DB2::isNullArgument( IUS_DB2::nullArgument() + "x" ) );
   EXPECT_FALSE( IUS_DB2::isNullArgument( QString() ) );
   EXPECT_FALSE( IUS_DB2::isNullArgument( QString( "" ) ) );
}

TEST( UsSolutionSavePayload, AmountsAreDecimalText )
{
   EXPECT_EQ( US_Solution::formatAmount( 0.1 ).toStdString(), "0.1" );
   EXPECT_EQ( US_Solution::formatAmount( 0 ).toStdString(), "0" );
   EXPECT_EQ( US_Solution::formatAmount( -0.0 ).toStdString(), "0" );
   EXPECT_EQ( US_Solution::formatAmount( 100 ).toStdString(), "100" );
   EXPECT_EQ( US_Solution::formatAmount( 1.5e-5 ).toStdString(), "0.000015" );
   EXPECT_EQ( US_Solution::formatAmount( 1e-300 ).toStdString(), "1e-300" );
   EXPECT_TRUE( US_Solution::formatAmount( -1 ).isEmpty() );
   EXPECT_TRUE( US_Solution::formatAmount( std::nan( "" ) ).isEmpty() );
}

TEST( UsSolutionSavePayload, ACreateCarriesEverything )
{
   US_Solution       s       = makeSolution();
   bool              changed = false;
   QString           error;
   const QJsonObject p = parse( s.buildSavePayload( 7, nullptr, changed, error ) );

   EXPECT_TRUE( changed );
   EXPECT_EQ( p["intent"].toString().toStdString(), "create" );
   EXPECT_EQ( p["owner_id"].toInt(), 7 );
   EXPECT_EQ( p["solution_guid"].toString(), kSolution );
   EXPECT_EQ( p["fields"].toObject().size(), 4 );
   EXPECT_EQ( p["constituents"].toObject()["buffer_guid"].toString(), kBuffer );
   const QJsonArray up = p["constituents"].toObject()["upsert"].toArray();
   ASSERT_EQ( up.size(), 2 );
   EXPECT_EQ( up[0].toObject()["amount"].toString().toStdString(), "0.5" );
   EXPECT_TRUE( up[0].toObject()["amount"].isString() );
}

TEST( UsSolutionSavePayload, AZeroAmountIsSent )
{
   US_Solution s            = makeSolution();
   s.analyteInfo[0].amount  = 0;
   bool             changed = false;
   QString          error;
   const QJsonArray up = parse( s.buildSavePayload( 7, nullptr, changed, error ) )["constituents"].toObject()["upsert"].toArray();
   EXPECT_EQ( up[0].toObject()["amount"].toString().toStdString(), "0" );
}

TEST( UsSolutionSavePayload, AnEditSendsOnlyChangedAmounts )
{
   const US_Solution stored  = makeSolution();
   US_Solution       s       = makeSolution();
   s.analyteInfo[1].amount   = 3.5;
   bool              changed = false;
   QString           error;
   const QJsonObject p = parse( s.buildSavePayload( 7, &stored, changed, error ) );

   EXPECT_TRUE( changed );
   EXPECT_EQ( p["intent"].toString().toStdString(), "edit" );
   EXPECT_TRUE( p["fields"].toObject().isEmpty() );
   const QJsonObject c = p["constituents"].toObject();
   EXPECT_FALSE( c.contains( "buffer_guid" ) );
   EXPECT_FALSE( c.contains( "remove" ) );
   const QJsonArray up = c["upsert"].toArray();
   ASSERT_EQ( up.size(), 1 );
   EXPECT_EQ( up[0].toObject()["analyte_guid"].toString(), kAnalyteB );
   EXPECT_EQ( up[0].toObject()["amount"].toString().toStdString(), "3.5" );
}

TEST( UsSolutionSavePayload, AStoredFloatReadBackIsUntouched )
{
   US_Solution stored           = makeSolution();
   stored.analyteInfo[0].amount = static_cast<double>( 0.1f ); // as a FLOAT column reads back
   US_Solution s                = makeSolution();
   s.analyteInfo[0].amount      = 0.1;
   s.analyteInfo[1].amount      = 9;
   bool             changed     = false;
   QString          error;
   const QJsonArray up = parse( s.buildSavePayload( 7, &stored, changed, error ) )["constituents"].toObject()["upsert"].toArray();
   ASSERT_EQ( up.size(), 1 );
   EXPECT_EQ( up[0].toObject()["analyte_guid"].toString(), kAnalyteB );
}

TEST( UsSolutionSavePayload, AnEditRemovesDroppedAnalytesAndSendsChangedFields )
{
   const US_Solution stored = makeSolution();
   US_Solution       s      = makeSolution();
   s.analyteInfo.removeLast();
   s.notes                   = "changed";
   bool              changed = false;
   QString           error;
   const QJsonObject p = parse( s.buildSavePayload( 7, &stored, changed, error ) );

   EXPECT_EQ( p["fields"].toObject().keys(), QStringList( "notes" ) );
   const QJsonObject c = p["constituents"].toObject();
   EXPECT_FALSE( c.contains( "upsert" ) );
   EXPECT_EQ( c["remove"].toArray()[0].toString(), kAnalyteB );
}

TEST( UsSolutionSavePayload, AnEditThatChangesNothingHasNoPayload )
{
   const US_Solution stored  = makeSolution();
   const US_Solution s       = makeSolution();
   bool              changed = true;
   QString           error;
   EXPECT_TRUE( s.buildSavePayload( 7, &stored, changed, error ).isEmpty() );
   EXPECT_FALSE( changed );
}

TEST( UsSolutionSavePayload, NonAsciiTextIsEscaped )
{
   US_Solution s         = makeSolution();
   s.notes               = QString::fromUtf8( "caf\xC3\xA9 \xF0\x9F\x98\x80" );
   bool          changed = false;
   QString       error;
   const QString json = s.buildSavePayload( 7, nullptr, changed, error );
   for ( const QChar c : json )
   {
      EXPECT_LT( c.unicode(), 0x80 );
   }
   EXPECT_EQ( parse( json )["fields"].toObject()["notes"].toString(), s.notes );
}

TEST( UsSolutionSaveAtomic, ACreateSendsSqlNullForTheRevisionAndReadsTheRow )
{
   StrictMock<US_DB2_Mock> db;
   US_Solution             s = makeSolution();

   QStringList             sent;
   EXPECT_CALL( db, resultQuery( anyArgs() ) ).WillOnce( [&]( const QStringList& a ) { sent = a; } );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "SAVED" ) ) );
   EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "12" ) ) );
   EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( kSolution ) ) );
   EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( "1" ) ) );

   const US_Solution::SaveResult r = s.saveAtomic( &db, 7 );

   ASSERT_EQ( sent.size(), 5 );
   EXPECT_EQ( sent[0].toStdString(), "save_solution" );
   EXPECT_EQ( sent[1].toStdString(), "1" );
   EXPECT_TRUE( IUS_DB2::isNullArgument( sent[3] ) );
   EXPECT_EQ( parse( sent[4] )["intent"].toString().toStdString(), "create" );
   EXPECT_EQ( r.outcome.toStdString(), "SAVED" );
   EXPECT_TRUE( r.stored() );
   EXPECT_EQ( r.solutionID, 12 );
   EXPECT_EQ( r.revision, 1u );
}

TEST( UsSolutionSaveAtomic, AnImportSendsTheInImportEntry )
{
   StrictMock<US_DB2_Mock> db;
   US_Solution             s = makeSolution();

   QStringList             sent;
   EXPECT_CALL( db, resultQuery( anyArgs() ) ).WillOnce( [&]( const QStringList& a ) { sent = a; } );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "SAVED" ) ) );
   EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "12" ) ) );
   EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( kSolution ) ) );
   EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( "1" ) ) );

   const US_Solution::SaveResult r = s.saveAtomic( &db, 7, nullptr, 0, QString(), true );

   ASSERT_EQ( sent.size(), 5 );
   EXPECT_EQ( sent[0].toStdString(), "save_solution_in_import" );
   EXPECT_TRUE( r.stored() );
}

TEST( UsSolutionSaveAtomic, AnEditSendsTheExpectedRevisionAndReportsStale )
{
   StrictMock<US_DB2_Mock> db;
   const US_Solution       stored = makeSolution();
   US_Solution             s      = makeSolution();
   s.analyteInfo[0].amount        = 1;

   QStringList sent;
   EXPECT_CALL( db, resultQuery( anyArgs() ) ).WillOnce( [&]( const QStringList& a ) { sent = a; } );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "STALE_REVISION" ) ) );
   EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant() ) );
   EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant() ) );
   EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant() ) );

   const US_Solution::SaveResult r = s.saveAtomic( &db, 7, &stored, 4 );

   EXPECT_EQ( sent[3].toStdString(), "4" );
   EXPECT_EQ( r.outcome.toStdString(), "STALE_REVISION" );
   EXPECT_FALSE( r.stored() );
   EXPECT_EQ( r.solutionID, 0 );
}

TEST( UsSolutionSaveAtomic, AnUnchangedEditIsNotSubmitted )
{
   StrictMock<US_DB2_Mock>       db;
   const US_Solution             stored = makeSolution();
   US_Solution                   s      = makeSolution();

   const US_Solution::SaveResult r = s.saveAtomic( &db, 7, &stored, 4 );

   EXPECT_EQ( r.outcome.toStdString(), "UNCHANGED" );
}

TEST( UsSolutionSaveAtomic, AnInvalidPayloadCarriesTheServersDetail )
{
   StrictMock<US_DB2_Mock> db;
   US_Solution             s = makeSolution();

   EXPECT_CALL( db, resultQuery( anyArgs() ) );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, rawQuery( QString( "SELECT last_error()" ) ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 0 ) )
      .WillOnce( Return( QVariant( "INVALID_PAYLOAD" ) ) )
      .WillOnce( Return( QVariant( "owner_id is not an existing person" ) ) );
   EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant() ) );
   EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant() ) );
   EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant() ) );

   const US_Solution::SaveResult r = s.saveAtomic( &db, 7 );

   EXPECT_EQ( r.outcome.toStdString(), "INVALID_PAYLOAD" );
   EXPECT_EQ( r.detail.toStdString(), "owner_id is not an existing person" );
}

TEST( UsSolutionSaveAtomic, AStatementFailureIsReportedWithoutReadingARow )
{
   StrictMock<US_DB2_Mock> db;
   US_Solution             s = makeSolution();

   EXPECT_CALL( db, resultQuery( anyArgs() ) );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::DBERROR ) );
   EXPECT_CALL( db, lastError() ).WillRepeatedly( Return( QString( "gone" ) ) );

   const US_Solution::SaveResult r = s.saveAtomic( &db, 7 );

   EXPECT_EQ( r.outcome.toStdString(), "DB_ERROR" );
   EXPECT_EQ( r.detail.toStdString(), "gone" );
}
