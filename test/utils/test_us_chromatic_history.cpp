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

// A server with dated calibrations must never use this profile.
const QString undated = storedProfile( 0.009 );

// Answers get_lims_version and the dated lookup separately. Records every call.
class CalibrationDB : public testing::NiceMock<US_DB2_Mock>
{
   public:
      struct Answer
      {
            Failure            failure;
            QList<QStringList> rows;
      };
      Answer             version{ {}, { { "4.3.0-dev" } } };
      Answer             profile;
      Answer             entries{ {}, { { start, "NULL", "NULL", "past" } } }; // the instrument's whole history
      QList<QStringList> calls;

      using US_DB2_Mock::query;
      bool isConnected() override
      {
         return true;
      }
      void query( const QStringList& args ) override
      {
         calls << args;
         row = -1;
      }
      bool next() override
      {
         return ++row < current().rows.size();
      }
      QVariant value( unsigned i ) override
      {
         const QString text = current().rows.at( row ).at( i );
         return text == "NULL" ? QVariant() : QVariant( text );
      }
      int lastErrno() override
      {
         return current().failure.status;
      }
      QString lastError() override
      {
         return current().failure.text;
      }
      Failure lastFailure() override
      {
         return current().failure;
      }

   private:
      int           row = -1;
      const Answer& current() const
      {
         const QString procedure = calls.last().first();
         return procedure == "get_lims_version" ? version : procedure == lookup.first() ? profile : entries;
      }
};

const QList<QStringList> datedCalls{ { "get_lims_version" }, lookup };

// What a LIMS from before get_lims_version answers.
const IUS_DB2::Failure   olderLims{ IUS_DB2::DBERROR, 1305, "MySQL error: PROCEDURE uslims3_test.get_lims_version does not exist" };
}

TEST( ChromaticHistory, UsesInstrumentAndExactUTCAndClearsPreviousProfileOnService )
{
   CalibrationDB       db;
   US_ChromaticHistory history;
   QString             error;
   db.profile.rows = { { start, "250", storedProfile( 0.002 ) } };
   ASSERT_TRUE( history.lookup( &db, 101, start, undated, error ) );
   EXPECT_EQ( db.calls, datedCalls );
   EXPECT_TRUE( history.datedSupported );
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
   db.profile.rows = { { start, "NULL", "NULL" } };
   ASSERT_TRUE( history.lookup( &db, 101, start, undated, error ) );
   EXPECT_TRUE( history.profile.isEmpty() );
   EXPECT_EQ( history.referenceNm, 0 );
   EXPECT_FALSE( history.notice.isEmpty() );
}

TEST( ChromaticHistory, MissingStartAndNoPriorRowAreUncorrectedButReadErrorsStopExport )
{
   CalibrationDB       db;
   US_ChromaticHistory history;
   QString             error;
   ASSERT_TRUE( history.lookup( &db, 101, {}, undated, error ) );
   EXPECT_FALSE( history.notice.isEmpty() );
   EXPECT_TRUE( history.profile.isEmpty() );
   db.profile.failure.status = IUS_DB2::NOROWS;
   ASSERT_TRUE( history.lookup( &db, 101, start, undated, error ) );
   EXPECT_FALSE( history.notice.isEmpty() );
   EXPECT_TRUE( history.profile.isEmpty() );
   db.profile.failure = { IUS_DB2::DBERROR, 2013, "Read failed" };
   EXPECT_FALSE( history.lookup( &db, 101, start, undated, error ) );
   EXPECT_TRUE( error.contains( "Read failed" ) );
   EXPECT_FALSE( history.lookup( nullptr, 101, start, undated, error ) );
   EXPECT_FALSE( error.isEmpty() );
}

TEST( ChromaticHistory, LimsBefore43UsesTheUndatedProfile )
{
   CalibrationDB::Answer older{ olderLims, {} };
   CalibrationDB::Answer reported{ {}, { { "4.2" } } };
   for ( const auto& version : { older, reported } )
   {
      CalibrationDB       db;
      US_ChromaticHistory history;
      QString             error;
      db.version = version;
      for ( const QString runStart : { start, QString() } )
      {
         ASSERT_TRUE( history.lookup( &db, 101, runStart, undated, error ) );
         EXPECT_FALSE( history.datedSupported );
         EXPECT_TRUE( history.isUndated() );
         EXPECT_FALSE( history.notice.isEmpty() );
         ASSERT_FALSE( history.profile.isEmpty() );
         EXPECT_NEAR( history.profile.corrections().at( 249 - 190 ), 0.009, 1e-7 );
         EXPECT_EQ( history.profile.corrections().at( 250 - 190 ), 0.0 );
      }
      ASSERT_TRUE( history.lookup( &db, 101, start, {}, error ) );
      EXPECT_TRUE( history.profile.isEmpty() );
      EXPECT_FALSE( history.notice.isEmpty() );
      EXPECT_FALSE( history.lookup( &db, 101, start, "(190,0)", error ) );
      EXPECT_FALSE( error.isEmpty() );
      EXPECT_FALSE( db.calls.contains( lookup ) );
   }
}

TEST( ChromaticHistory, UndatedProfileIsUsedOnlyUntilTheFirstDatedEntry )
{
   CalibrationDB       db;
   US_ChromaticHistory history;
   QString             error;
   db.profile.failure.status = IUS_DB2::NOROWS;
   db.entries.rows.clear();
   for ( const QString runStart : { start, QString() } )
   {
      ASSERT_TRUE( history.lookup( &db, 101, runStart, undated, error ) );
      EXPECT_TRUE( history.datedSupported );
      EXPECT_TRUE( history.isUndated() );
      EXPECT_FALSE( history.notice.isEmpty() );
      EXPECT_NEAR( history.profile.corrections().at( 249 - 190 ), 0.009, 1e-7 );
   }
   ASSERT_TRUE( history.lookup( &db, 101, start, {}, error ) );
   EXPECT_TRUE( history.profile.isEmpty() );
   EXPECT_FALSE( history.isUndated() );

   for ( const QString period : { "past", "scheduled" } )
   {
      db.entries.rows = { { "2099-01-01 00:00:00.000000", "250", storedProfile( 0 ), period } };
      ASSERT_TRUE( history.lookup( &db, 101, start, undated, error ) );
      EXPECT_TRUE( history.profile.isEmpty() );
      EXPECT_FALSE( history.isUndated() );
   }

   db.entries = { { IUS_DB2::DBERROR, 2013, "Read failed" }, {} };
   EXPECT_FALSE( history.lookup( &db, 101, start, undated, error ) );
   EXPECT_TRUE( history.profile.isEmpty() );
   EXPECT_TRUE( error.contains( "Read failed" ) );
}

TEST( ChromaticHistory, OtherFailuresNeverUseTheUndatedProfile )
{
   const QList<IUS_DB2::Failure> failures{
      { IUS_DB2::DBERROR, 2013, "Lost connection to server during query" },
      { IUS_DB2::DBERROR, 1370, "execute command denied for routine 'uslims3_test.get_lims_version'" },
      { IUS_DB2::DBERROR, 1305, "FUNCTION uslims3_test.verify_user does not exist" },
      { IUS_DB2::BADPASS, 0, "Invalid password" }
   };
   for ( const auto& failure : failures )
   {
      CalibrationDB       db;
      US_ChromaticHistory history;
      QString             error;
      db.version = { failure, {} };
      EXPECT_FALSE( history.lookup( &db, 101, start, undated, error ) );
      EXPECT_TRUE( history.profile.isEmpty() );
      EXPECT_TRUE( error.contains( failure.text ) );
   }
   // A 4.3 LIMS always reports a version.
   {
      CalibrationDB       db;
      US_ChromaticHistory history;
      QString             error;
      db.version.rows.clear();
      EXPECT_FALSE( history.lookup( &db, 101, start, undated, error ) );
      EXPECT_FALSE( error.isEmpty() );
      EXPECT_TRUE( history.profile.isEmpty() );
   }
   // Missing on 4.3: a broken installation, not an older LIMS.
   CalibrationDB       db;
   US_ChromaticHistory history;
   QString             error;
   db.profile.failure = { IUS_DB2::DBERROR, 1305, "PROCEDURE uslims3_test.get_instrument_chromatic_profile does not exist" };
   EXPECT_FALSE( history.lookup( &db, 101, start, undated, error ) );
   EXPECT_TRUE( history.profile.isEmpty() );
}

TEST( ChromaticHistory, LimsOlderThanTheMinimumIsRefused )
{
   CalibrationDB  db;
   QVersionNumber release;
   QString        error;
   ASSERT_TRUE( US_LimsVersion::read( &db, release, error ) );
   EXPECT_EQ( release, QVersionNumber( 4, 3, 0 ) );
   EXPECT_TRUE( US_LimsVersion::read( &db, release, error, "4.3" ) );
   EXPECT_FALSE( US_LimsVersion::read( &db, release, error, "4.3.1" ) );
   EXPECT_FALSE( US_LimsVersion::read( &db, release, error, "4.10" ) );
   EXPECT_TRUE( error.contains( "4.3" ) && error.contains( "4.10" ) );

   db.version = { olderLims, {} };
   error.clear();
   ASSERT_TRUE( US_LimsVersion::read( &db, release, error ) );
   EXPECT_EQ( release, QVersionNumber( 4, 2 ) );
   EXPECT_FALSE( US_LimsVersion::read( &db, release, error, "4.3" ) );
   EXPECT_FALSE( error.isEmpty() );
}

TEST( ChromaticHistory, AllZeroIsValidButPartialProfilesAreErrors )
{
   CalibrationDB       db;
   US_ChromaticHistory history;
   QString             error;
   db.profile.rows = { { start, "250", storedProfile( 0 ) } };
   ASSERT_TRUE( history.lookup( &db, 101, start, undated, error ) );
   EXPECT_FALSE( history.profile.isEmpty() );
   EXPECT_TRUE( history.notice.isEmpty() );
   db.profile.rows = { { start, "250", "(190,0)" } };
   EXPECT_FALSE( history.lookup( &db, 101, start, undated, error ) );
   EXPECT_FALSE( error.isEmpty() );
   db.profile.rows = { { start, "250", "NULL" } };
   EXPECT_FALSE( history.lookup( &db, 101, start, undated, error ) );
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
