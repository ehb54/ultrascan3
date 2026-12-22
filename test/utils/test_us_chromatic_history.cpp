//! \file test_us_chromatic_history.cpp
#include "mock/mock_us_db2.h"
#include "us_chromatic_history.h"
#include <gtest/gtest.h>

namespace
{
using testing::Return;
using testing::StrictMock;

const QString     start = "2026-03-15 09:00:00.123456";
const QStringList lookup{ "get_instrument_chromatic_profile", "101", start };

QString           storedProfile( double offset )
{
   QStringList rows;
   for ( int nm = 190; nm <= 800; ++nm )
   {
      rows << QString( "(%1,%2)" ).arg( nm ).arg( nm == 249 ? offset : 0 );
   }
   return rows.join( " " );
}

void expectLookup( US_DB2_Mock& db, const QString& reference, const QString& stored )
{
   EXPECT_CALL( db, isConnected() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, query( lookup ) );
   EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( start ) ) );
   EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( reference ) ) );
   EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( stored ) ) );
}
}

TEST( ChromaticHistory, UsesInstrumentAndExactUTCAndClearsPreviousProfileOnService )
{
   StrictMock<US_DB2_Mock> db;
   US_ChromaticHistory     history;
   QString                 error;
   expectLookup( db, "250", storedProfile( 0.002 ) );
   ASSERT_TRUE( history.lookup( &db, 101, start, error ) );
   ASSERT_EQ( history.effectiveUTC, start );
   EXPECT_EQ( history.referenceNm, 250 );
   US_DataIO::RawData raw{};
   raw.type[0] = 'R';
   raw.type[1] = 'I';
   raw.xvalues << 6.0 << 6.5;
   US_DataIO::Scan scan{};
   scan.wavelength = 249;
   raw.scanData << scan;
   for ( int i = 0; i < 2; ++i )
   {
      QVector<US_DataIO::RawData> output{ raw };
      ASSERT_TRUE( history.profile.apply( output, error ) );
      EXPECT_NEAR( output.first().xvalues.first(), 5.998, 1e-9 );
      EXPECT_DOUBLE_EQ( raw.xvalues.first(), 6.0 );
   }
   expectLookup( db, {}, {} );
   ASSERT_TRUE( history.lookup( &db, 101, start, error ) );
   EXPECT_TRUE( history.profile.isEmpty() );
   EXPECT_EQ( history.referenceNm, 0 );
   EXPECT_FALSE( history.notice.isEmpty() );
}

TEST( ChromaticHistory, MissingStartAndNoPriorRowAreUncorrectedButReadErrorsStopExport )
{
   StrictMock<US_DB2_Mock> db;
   US_ChromaticHistory     history;
   QString                 error;
   ASSERT_TRUE( history.lookup( nullptr, 101, {}, error ) );
   EXPECT_FALSE( history.notice.isEmpty() );
   EXPECT_CALL( db, isConnected() ).WillRepeatedly( Return( true ) );
   EXPECT_CALL( db, query( lookup ) ).Times( 2 );
   EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) ).WillOnce( Return( IUS_DB2::DBERROR ) );
   EXPECT_CALL( db, lastError() ).WillOnce( Return( "Read failed" ) );
   ASSERT_TRUE( history.lookup( &db, 101, start, error ) );
   EXPECT_FALSE( history.notice.isEmpty() );
   EXPECT_TRUE( history.profile.isEmpty() );
   EXPECT_FALSE( history.lookup( &db, 101, start, error ) );
   EXPECT_TRUE( error.contains( "Read failed" ) );
}

TEST( ChromaticHistory, AllZeroIsValidButPartialProfilesAreErrors )
{
   StrictMock<US_DB2_Mock> db;
   US_ChromaticHistory     history;
   QString                 error;
   expectLookup( db, "250", storedProfile( 0 ) );
   ASSERT_TRUE( history.lookup( &db, 101, start, error ) );
   EXPECT_FALSE( history.profile.isEmpty() );
   EXPECT_TRUE( history.notice.isEmpty() );
   expectLookup( db, "250", "(190,0)" );
   EXPECT_FALSE( history.lookup( &db, 101, start, error ) );
   EXPECT_FALSE( error.isEmpty() );
   expectLookup( db, "250", {} );
   EXPECT_FALSE( history.lookup( &db, 101, start, error ) );
}

TEST( ChromaticHistory, RecordsUTCWithReferenceAndReportsDuplicateServiceTime )
{
   StrictMock<US_DB2_Mock> db;
   const auto              when = QDateTime::fromString( "2026-03-15T05:00:00-04:00", Qt::ISODate );
   const QString           utc  = "2026-03-15 09:00:00.000";
   US_ChromaticAberration  profile;
   QString                 error, text;
   ASSERT_TRUE( profile.loadStored( storedProfile( 0.002 ), error ) );
   ASSERT_TRUE( profile.normalized( 250, text, error ) );
   const QStringList add{ "add_instrument_chromatic_profile", "101", utc, "250", text };
   const QStringList service{ "record_instrument_optical_service", "101", utc };
   EXPECT_CALL( db, isConnected() ).WillRepeatedly( Return( true ) );
   EXPECT_CALL( db, statusQuery( add ) ).WillOnce( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, statusQuery( service ) ).WillOnce( Return( IUS_DB2::INSERTDUP ) );
   EXPECT_TRUE( US_ChromaticHistory::record( &db, 101, when, &profile, 250, error ) );
   EXPECT_FALSE( US_ChromaticHistory::record( &db, 101, when, nullptr, 250, error ) );
   EXPECT_TRUE( error.contains( "already" ) );
}
