//! \file test_us_gmp_run_save_live.cpp
// GMP run creation and the failed-run reset against a scratch database.
// The environment is described in support/scratch_db_fixture.h.

#include <gtest/gtest.h>

#include "support/scratch_db_fixture.h"

#include "us_db2.h"
#include "us_gmp_run_save.h"
#include "us_settings.h"

#include <QDir>
#include <QProcess>
#include <QUuid>

namespace
{
#ifndef NO_DB
const QString kPersonGuid = "00000000-0000-4000-8000-000000000002";
const QString kPersonPw   = "analyst-pw";
const QString kOtherGuid  = "00000000-0000-4000-8000-000000000003";

class UsGmpRunSaveLive : public ScratchDbFixture
{
   protected:
      QString prefix() const override
      {
         return "us3_gmpr_";
      }

      void seed() override
      {
         ASSERT_TRUE( run( dbName,
                           "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, "
                           "gmpReviewerRole, userNamePAM ) "
                           "VALUES ( 2, '" +
                              kPersonGuid + "', 'a', 'b', 'a@example.org', MD5( '" + kPersonPw +
                              "' ), 1, 3, 'NONE', 'a' );"
                              "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, "
                              "gmpReviewerRole, userNamePAM ) "
                              "VALUES ( 3, '" +
                              kOtherGuid + "', 'c', 'd', 'c@example.org', MD5( '" + kPersonPw +
                              "' ), 1, 2, 'REVIEWER', 'c' );"
                              "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, "
                              "gmpReviewerRole, userNamePAM ) "
                              "VALUES ( 4, '00000000-0000-4000-8000-000000000004', 'e', 'f', 'e@example.org', MD5( '" +
                              kPersonPw + "' ), 1, 2, 'APPROVER', 'e' )" ) );

         US_Settings::set_defaultDB( { "scratch", "user", dbName, host, "00", "00", "a@example.invalid", "00", "00", "guid" } );
      }

      void connect() override
      {
         QString error;
         ASSERT_TRUE( db.connectAuthenticated( host, dbName, "root", rootPw, kPersonGuid, kPersonPw, error ) )
            << error.toStdString();
      }

      void beforeDrop() override
      {
         US_Settings::set_defaultDB( QStringList() );
      }

      //! The rows of one run as text, without run-specific IDs and times.
      QString runText( int run )
      {
         const QString id = QString::number( run );
         QStringList   parts;
         parts << scalar(
            "SELECT CONCAT_WS( '|', protName, cellChNum, tripleNum, duration, runName, COALESCE( expID, '~' ), status, "
            "COALESCE( dataPath, '~' ), COALESCE( optimaName, '~' ), invID, corrRadii, expAborted, label, gmpRun, aprofileGUID, "
            "operatorID, devRecord, expType, dataSource, COALESCE( filenameProtDevDataDisk, '~' ), "
            "IF( gmpReviewID IS NULL, 'n', 'y' ), IF( statusID IS NULL, 'n', 'y' ) ) FROM autoflow WHERE ID = " +
            id );
         for ( const QString& t : { "autoflowStages",
                                    "autoflowGMPReportEsign",
                                    "autoflowStatus",
                                    "autoflowAnalysisABDE",
                                    "autoflowAnalysisABDEStages",
                                    "autoflowAnalysisVelMwl",
                                    "autoflowAnalysisVelMwlStages" } )
         {
            parts << scalar( "SELECT COUNT(*) FROM " + t + " WHERE autoflowID = " + id );
         }
         parts << scalar( "SELECT CONCAT_WS( '|', autoflowName, operatorListJson, reviewersListJson, approversListJson, "
                          "smeListJson, createUpdateLogJson ) "
                          "FROM autoflowGMPReportEsign WHERE autoflowID = " +
                          id );
         parts << scalar( "SELECT COALESCE( etype, '~' ) FROM autoflowAnalysisABDE WHERE autoflowID = " + id );
         return parts.join( ";" );
      }

      void exec( const QString& sql )
      {
         db.rawQuery( sql );
      }
};


US_GmpRunSave::CreateRequest makeRequest( US_GmpRunSave::Variant variant, const QString& expType, bool review, const QString& tag )
{
   US_GmpRunSave::CreateRequest r;
   r.variant   = variant;
   r.details   = { { "protocolName", "Prot " + tag },
                   { "CellChNumber", "2" },
                   { "TripleNumber", "1/A" },
                   { "duration", "3600" },
                   { "experimentName", "run-" + tag },
                   { "experimentId", "7" },
                   { "OptimaName", "Optima 1" },
                   { "invID_passed", "2" },
                   { "label", "Lbl" },
                   { "gmpRun", "YES" },
                   { "aprofileguid", "11111111-2222-4333-8444-555555555555" },
                   { "operatorID", "2" },
                   { "expType", expType },
                   { "dataPath", "/data/x" },
                   { "dataSource", "INSTRUMENT" },
                   { "status", "EDITING" },
                   { "filenameProtDevDataDisk", "f.auc" } };
   r.hasReview = review;
   if ( review )
   {
      r.review     = { "Prot " + tag,   "[\"2. b, a\"]", "[\"3. d, c\"]",
                       "[\"4. f, e\"]", "[\"4. f, e\"]", "{\"Created by\":[{\"Person\":\"x\"}]}" };
      r.statusJson = "{\"Person\":[{\"ID\":\"2\"}],\"Comment\":\"first\"}";
      r.abdeType   = expType == "ABDE" ? "MWL" : "";
   }
   r.historyID = variant == US_GmpRunSave::ProtDev ? 100 : 0;
   return r;
}

TEST_F( UsGmpRunSaveLive, TheServerOffersBothOperations )
{
   EXPECT_EQ( US_GmpRunSave::Atomic, US_GmpRunSave::chooseMode( &db, US_GmpRunSave::createOperation ) );
   EXPECT_EQ( US_GmpRunSave::Atomic, US_GmpRunSave::chooseMode( &db, US_GmpRunSave::resetOperation ) );
}

TEST_F( UsGmpRunSaveLive, ACreateLeavesTheRowsTheExistingSequenceLeaves )
{
   exec( "INSERT INTO autoflowHistory ( ID, protName, runName, status, gmpRun, expType, devRecord ) VALUES ( 100, 'parent', "
         "'parent', 'E-SIGNATURES', 'YES', 'VELOCITY', 'YES' )" );
   struct Shape
   {
         US_GmpRunSave::Variant variant;
         QString                expType;
         bool                   review;
   };
   const QList<Shape> shapes = { { US_GmpRunSave::Instrument, "VELOCITY", false },    { US_GmpRunSave::Instrument, "ABDE", true },
                                 { US_GmpRunSave::Instrument, "VELOCITY-MWL", true }, { US_GmpRunSave::DataDisk, "VELOCITY", true },
                                 { US_GmpRunSave::ProtDev, "VELOCITY", true },        { US_GmpRunSave::ProtDev, "ABDE", false } };
   int                n      = 0;
   for ( const Shape& s : shapes )
   {
      SCOPED_TRACE( s.expType.toStdString() + ( s.review ? " review" : " plain" ) + " variant " + std::to_string( s.variant ) );
      const QString               tag = QString::number( n++ );
      const US_GmpRunSave::Result old = US_GmpRunSave::createLegacy( &db, makeRequest( s.variant, s.expType, s.review, tag ) );
      ASSERT_TRUE( old.stored() ) << old.step.toStdString() << " " << old.detail.toStdString();
      exec( "UPDATE autoflowHistory SET devRecord = 'YES' WHERE ID = 100" );

      const US_GmpRunSave::Result now =
         US_GmpRunSave::createAtomic( &db, makeRequest( s.variant, s.expType, s.review, tag ), QString() );
      ASSERT_EQ( "SAVED", now.outcome.toStdString() ) << now.detail.toStdString();
      EXPECT_GT( now.autoflowID, old.autoflowID );
      EXPECT_EQ( runText( old.autoflowID ), runText( now.autoflowID ) );
      EXPECT_EQ( s.review, now.reviewID > 0 );
      EXPECT_EQ( s.review, now.statusID > 0 );
      if ( s.variant == US_GmpRunSave::ProtDev )
      {
         EXPECT_EQ( "Processed", scalar( "SELECT devRecord FROM autoflowHistory WHERE ID = 100" ).toStdString() );
      }
   }
}

TEST_F( UsGmpRunSaveLive, ARetryUnderTheSameKeyReplaysAndAnotherRequestIsRefused )
{
   const QString key = "33333333-aaaa-4bbb-8ccc-000000000001";
   const auto    one = US_GmpRunSave::createAtomic( &db, makeRequest( US_GmpRunSave::Instrument, "ABDE", true, "k" ), key );
   const auto    two = US_GmpRunSave::createAtomic( &db, makeRequest( US_GmpRunSave::Instrument, "ABDE", true, "k" ), key );
   EXPECT_EQ( "SAVED", one.outcome.toStdString() );
   EXPECT_EQ( "REPLAYED", two.outcome.toStdString() );
   EXPECT_EQ( one.autoflowID, two.autoflowID );
   EXPECT_EQ( "1", scalar( "SELECT COUNT(*) FROM autoflow WHERE runName = 'run-k'" ).toStdString() );

   const auto other = US_GmpRunSave::createAtomic( &db, makeRequest( US_GmpRunSave::Instrument, "ABDE", true, "other" ), key );
   EXPECT_EQ( "KEY_CONFLICT", other.outcome.toStdString() );
   EXPECT_TRUE( US_GmpRunSave::reportForResult( other, false ).text.contains( "already used" ) );
}

TEST_F( UsGmpRunSaveLive, AMissingParentRunIsReportedByBothPaths )
{
   // No history row 100: both paths report no record
   const auto legacy = US_GmpRunSave::createLegacy( &db, makeRequest( US_GmpRunSave::ProtDev, "VELOCITY", true, "p1" ) );
   EXPECT_EQ( "STEP_FAILED", legacy.outcome.toStdString() );
   EXPECT_EQ( "mark_autoflowHistoryDevRun_Processed", legacy.step.toStdString() );
   EXPECT_GT( legacy.autoflowID, 0 ) << "the run row it had already made is named";
   EXPECT_EQ( "0",
              scalar( "SELECT COUNT(*) FROM autoflowGMPReportEsign WHERE autoflowID = " + QString::number( legacy.autoflowID ) )
                 .toStdString() )
      << "nothing was done after the failed step";

   const auto atomic = US_GmpRunSave::createAtomic( &db, makeRequest( US_GmpRunSave::ProtDev, "VELOCITY", true, "p2" ), QString() );
   EXPECT_EQ( "NOT_FOUND", atomic.outcome.toStdString() );
   EXPECT_EQ( "0", scalar( "SELECT COUNT(*) FROM autoflow WHERE runName = 'run-p2'" ).toStdString() )
      << "the atomic call leaves nothing";
}

TEST_F( UsGmpRunSaveLive, AResetLeavesTheRowsTheExistingSequenceLeaves )
{
   struct Seed
   {
         int        run{ 0 }, intensity{ 0 }, status{ 0 }, failed{ 0 };
         QList<int> analyses, reports;
   };
   const auto seed = [this]( const QString& tag )
   {
      Seed s;
      exec( "INSERT INTO autoflow ( protName, runName, status, gmpRun, expType, dataPath, filename, label ) VALUES ( 'p', 'r-" +
            tag + "', 'REPORT', 'YES', 'VELOCITY', '/d', 'f.auc', 'l' )" );
      s.run            = scalar( "SELECT LAST_INSERT_ID()" ).toInt();
      const QString id = QString::number( s.run );
      exec( "INSERT INTO autoflowStages ( autoflowID, liveUpdate, import, editing ) VALUES ( " + id +
            ", 'STARTED', 'DONE', 'DONE' )" );
      exec( "INSERT INTO autoflowIntensity ( autoflowID, intensityRI, intensityIP ) VALUES ( " + id + ", '{}', '{}' )" );
      s.intensity = scalar( "SELECT LAST_INSERT_ID()" ).toInt();
      exec( "INSERT INTO autoflowStatus ( autoflowID, createdGMPrun ) VALUES ( " + id + ", '{}' )" );
      s.status = scalar( "SELECT LAST_INSERT_ID()" ).toInt();
      exec( "INSERT INTO autoflowFailed ( autoflowID, failedStage, failedMsg ) VALUES ( " + id + ", 'REPORT', '{}' )" );
      s.failed = scalar( "SELECT LAST_INSERT_ID()" ).toInt();
      for ( int i = 1; i <= 2; ++i )
      {
         exec( "INSERT INTO autoflowAnalysis ( tripleName, filename, aprofileGUID, invID, autoflowID, status ) VALUES ( 't" +
               QString::number( i ) + "', 'f', UUID(), 2, " + id + ", 'COMPLETE' )" );
         s.analyses << scalar( "SELECT LAST_INSERT_ID()" ).toInt();
         exec(
            "INSERT INTO autoflowAnalysisHistory ( requestID, tripleName, filename, aprofileGUID, invID, autoflowID ) VALUES ( " +
            QString::number( 1000 + s.analyses.last() ) + ", 't', 'f', UUID(), 2, " + id + " )" );
         exec( "INSERT INTO autoflowReport ( reportGUID, channelName, tripleDropped ) VALUES ( UUID(), 'c', 'dropped-" + tag +
               "' )" );
         s.reports << scalar( "SELECT LAST_INSERT_ID()" ).toInt();
      }
      exec( "INSERT INTO autoflowModelsLink ( autoflowAnalysisID, modelsDesc, autoflowID ) VALUES ( " +
            QString::number( s.analyses.first() ) + ", '{}', " + id + " )" );
      exec( "UPDATE autoflow SET intensityID = " + QString::number( s.intensity ) + ", statusID = " + QString::number( s.status ) +
            ", failedID = " + QString::number( s.failed ) + " WHERE ID = " + id );
      exec( "INSERT INTO autoflowHistory ( ID, protName, runName, status, gmpRun, expType ) VALUES ( " + id + ", 'p', 'r-" + tag +
            "', 'REPORT', 'YES', 'VELOCITY' )" );
      return s;
   };
   const auto state = [this]( const Seed& s )
   {
      const QString id = QString::number( s.run );
      QStringList   parts;
      parts << scalar(
         "SELECT CONCAT_WS( '|', status, COALESCE( dataPath, '~' ), COALESCE( filename, '~' ), COALESCE( intensityID, '~' ), "
         "COALESCE( statusID, '~' ), COALESCE( failedID, '~' ), COALESCE( analysisIDs, '~' ) ) FROM autoflow WHERE ID = " +
         id );
      parts << scalar( "SELECT CONCAT_WS( '|', liveUpdate, import, editing ) FROM autoflowStages WHERE autoflowID = " + id );
      for ( const QString& t :
            { "autoflowIntensity", "autoflowStatus", "autoflowFailed", "autoflowAnalysisHistory", "autoflowModelsLink" } )
      {
         parts << scalar( "SELECT COUNT(*) FROM " + t + " WHERE autoflowID = " + id );
      }
      parts << scalar( "SELECT COUNT(*) FROM autoflowHistory WHERE ID = " + id );
      parts << scalar( "SELECT GROUP_CONCAT( status ) FROM autoflowAnalysis WHERE autoflowID = " + id );
      parts << scalar( "SELECT GROUP_CONCAT( tripleDropped ) FROM autoflowReport WHERE reportID IN ( " +
                       QString::number( s.reports.first() ) + "," + QString::number( s.reports.last() ) + " )" );
      return parts.join( ";" );
   };
   const auto request = []( const Seed& s, const QString& expected )
   {
      US_GmpRunSave::ResetRequest r;
      r.autoflowID     = s.run;
      r.intensityID    = s.intensity;
      r.statusID       = s.status;
      r.failedID       = s.failed;
      r.analysisIDs    = s.analyses;
      r.reportIDs      = s.reports;
      r.expectedStatus = expected;
      return r;
   };

   const Seed a   = seed( "a" );
   const Seed b   = seed( "a" );
   const auto old = US_GmpRunSave::resetLegacy( &db, request( a, QString() ) );
   ASSERT_TRUE( old.stored() ) << old.step.toStdString() << " " << old.detail.toStdString();

   const auto stale = US_GmpRunSave::resetAtomic( &db, request( b, "ANALYSIS" ), QString() );
   EXPECT_EQ( "STATUS_CHANGED", stale.outcome.toStdString() );
   EXPECT_EQ( "REPORT", stale.currentStatus.toStdString() );

   const QString key = "44444444-aaaa-4bbb-8ccc-000000000001";
   const auto    now = US_GmpRunSave::resetAtomic( &db, request( b, "REPORT" ), key );
   ASSERT_EQ( "SAVED", now.outcome.toStdString() ) << now.detail.toStdString();
   EXPECT_EQ( state( a ), state( b ) );
   EXPECT_EQ( "REPLAYED", US_GmpRunSave::resetAtomic( &db, request( b, "REPORT" ), key ).outcome.toStdString() );

   const auto gone = US_GmpRunSave::resetAtomic( &db, request( Seed(), QString() ), QString() );
   EXPECT_EQ( "INVALID_PAYLOAD", gone.outcome.toStdString() ) << "run 0 is not a run";
}
#endif
} // namespace
