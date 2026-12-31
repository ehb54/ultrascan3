// The autoflow record reads, run list and failed-run reset shared by the GMP run manager and
// protocol development.

#include "support/scripted_db.h"
#include "us_autoflow_records.h"

#include <QDateTime>
#include <QTimeZone>

namespace
{
using scripted_db::Rows;
using Records = US_AutoflowRecords;

// A get_autoflow_desc row: id, runname, runID, status, optima, started, invID, created, gmp, full name,
// operator, failedID, devRecord, dataSource, filenameProtDevDataDisk
QVariantList descRow( int id, const QString& runname, const QString& status, const QString& optima, bool started, int invID,
                      int operatorID, int failedID = 0, const QString& full = QString(), const QString& devRecord = "NO",
                      const QString& dataSource = "INSTRUMENT", const QString& diskFile = QString() )
{
   const QDateTime t( QDate( 2026, 12, 12 ), QTime( 14, 32 ), QTimeZone::utc() );
   QVariantList    r;
   r << id << "" << "" << "" << "" << runname << "" << "77" << status << "" << optima
     << ( started ? QVariant( t ) : QVariant( QDateTime() ) ) << invID << t << "YES" << full << operatorID << failedID << devRecord
     << dataSource << diskFile;
   return r;
}

QVariantList recordRow()
{
   QVariantList r;
   for ( int i = 0; i < 30; ++i )
      r << QString( "v%1" ).arg( i );
   return r;
}
} // namespace

TEST( US_AutoflowRecords, ReadRecordKeepsEachProgramsKeys )
{
   scripted_db::Script s;
   s.rows["read_autoflow_record"]         = { recordRow() };
   s.rows["read_autoflow_history_record"] = { recordRow() };

   Records::Details gmp;
   QString          error;
   ASSERT_TRUE( Records::readRecord( &s.db, 12, Records::Gmp, gmp, error ) );
   EXPECT_EQ( s.call( "read_autoflow_record" ), QStringList( { "read_autoflow_record", "12" } ) );
   EXPECT_EQ( gmp.value( "protocolName" ), "v0" );
   EXPECT_EQ( gmp.value( "dataPath" ), "v8" );
   EXPECT_EQ( gmp.value( "correctRadii" ), "v13" );
   EXPECT_EQ( gmp.value( "opticsFailedType" ), "v28" );
   EXPECT_FALSE( gmp.contains( "filenameProtDevDataDisk" ) );
   EXPECT_EQ( gmp.size(), 28 );

   Records::Details dev;
   ASSERT_TRUE( Records::readRecord( &s.db, 12, Records::Dev, dev, error ) );
   EXPECT_EQ( dev.value( "filenameProtDevDataDisk" ), "v29" );
   EXPECT_EQ( dev.size(), 29 );

   Records::Details history;
   ASSERT_TRUE( Records::readRecord( &s.db, 13, Records::History, history, error ) );
   EXPECT_EQ( s.call( "read_autoflow_history_record" ), QStringList( { "read_autoflow_history_record", "13" } ) );

   s.failing << "read_autoflow_record";
   Records::Details missing;
   EXPECT_FALSE( Records::readRecord( &s.db, 14, Records::Gmp, missing, error ) );
   EXPECT_EQ( error, "database said no" );
}

TEST( US_AutoflowRecords, ReadFailedRecord )
{
   scripted_db::Script s;
   s.rows["read_autoflow_failed_record"] = { { "LIVE_UPDATE", "lost", "2026-12-12" } };
   Records::Details failed;
   QString          error;
   ASSERT_TRUE( Records::readFailedRecord( &s.db, "4", failed, error ) );
   EXPECT_EQ( failed.value( "failedStage" ), "LIVE_UPDATE" );
   EXPECT_EQ( failed.value( "failedMsg" ), "lost" );
   EXPECT_EQ( failed.value( "failedTs" ), "2026-12-12" );
}

TEST( US_AutoflowRecords, CountUsesTheProgramsProcedure )
{
   scripted_db::Script s;
   s.functions["count_autoflow_records"]     = 3;
   s.functions["count_autoflow_dev_records"] = 7;
   EXPECT_EQ( Records::countRecords( &s.db, Records::Gmp ), 3 );
   EXPECT_EQ( Records::countRecords( &s.db, Records::Dev ), 7 );
}

TEST( US_AutoflowRecords, GmpListProbesLiveRunsAndChecksSigners )
{
   scripted_db::Script s;
   s.rows["get_personID_from_GUID"] = { { 5 } };
   s.rows["get_autoflow_desc"]      = { descRow( 1, "live", "LIVE_UPDATE", "Optima 1", true, 5, 9 ),
                                        descRow( 2, "notstarted", "LIVE_UPDATE", "Optima 1", false, 5, 9 ),
                                        descRow( 3, "disk", "EDITING", "Disk", false, 5, 9, 4 ),
                                        descRow( 4, "esign", "E-SIGNATURES", "Optima 1", true, 8, 9 ),
                                        descRow( 5, "other", "ANALYSIS", "Optima 1", true, 8, 5 ) };

   Records::ListOptions options;
   options.source    = Records::Gmp;
   options.userLevel = 2;
   options.userGuid  = "guid";
   QStringList probed;
   options.probe = [&probed]( const QString& optima, const QString& runID ) {
      probed << optima + "/" + runID;
      return 5;
   };
   QList<int> esigned;
   options.esign = [&esigned]( int user, const QString& id ) {
      esigned << id.toInt();
      return user == 5;
   };

   QList<QStringList> rows;
   EXPECT_EQ( Records::listRecords( &s.db, options, rows ), 4 );
   EXPECT_EQ( probed, QStringList( "Optima 1/77" ) );
   EXPECT_EQ( esigned, QList<int>( { 4 } ) );
   ASSERT_EQ( rows.size(), 4 );
   EXPECT_EQ( rows[0].mid( 4 ), QStringList( { "COMPLETED", "LIVE_UPDATE", "YES", "NO" } ) );
   EXPECT_EQ( rows[1][4], "NOT STARTED" );
   EXPECT_EQ( rows[2].mid( 4 ), QStringList( { "N/A", "LIMS_IMPORT", "YES", "YES" } ) );
   // A run at E-SIGNATURES has its Optima status column like any finished run
   EXPECT_EQ( rows[3].mid( 4 ), QStringList( { "COMPLETED", "E-SIGNATURES", "YES", "NO" } ) );
   // The run manager shows a level 2 person only their investigator runs
   EXPECT_EQ( rows[3][0], "4" );
}

TEST( US_AutoflowRecords, DevAndHistoryLists )
{
   scripted_db::Script s;
   s.rows["get_personID_from_GUID"]    = { { 5 } };
   const Rows dev                      = { descRow( 1, "live", "LIVE_UPDATE", "Optima 1", true, 8, 5 ),
                                           descRow( 2, "notmine", "EDITING", "Disk", false, 8, 9 ) };
   s.rows["get_autoflow_dev_desc"]     = dev;
   s.rows["get_autoflow_history_desc"] = { descRow( 1, "done", "REPORT", "Optima 1", true, 5, 5, 0, "x-run1" ),
                                           descRow( 2, "processed", "REPORT", "Optima 1", true, 5, 5, 0, "", "Processed" ),
                                           descRow( 3, "disk", "REPORT", "Disk", false, 5, 5, 0, "", "NO", "dataDiskAUC" ),
                                           descRow( 4, "both", "REPORT", "Optima 1", true, 5, 5, 0, "a-IP,a-RI" ) };

   Records::ListOptions options;
   options.source    = Records::Dev;
   options.userLevel = 2;
   options.userGuid  = "guid";
   options.probe     = []( const QString&, const QString& ) {
      ADD_FAILURE() << "development lists do not probe";
      return 0;
   };

   QList<QStringList> rows;
   EXPECT_EQ( Records::listRecords( &s.db, options, rows ), 1 );
   EXPECT_EQ( rows[0].mid( 4 ), QStringList( { "RUNNING", "LIVE_UPDATE", "YES", "NO" } ) );

   options.source = Records::History;
   EXPECT_EQ( Records::listRecords( &s.db, options, rows ), 2 );
   EXPECT_EQ( rows[0][1], "done" );
   EXPECT_EQ( rows[1][1], "both (combined RI+IP) " );
}

TEST( US_AutoflowRecords, IsOperRevReadsAllThreeLists )
{
   scripted_db::Script s;
   s.rows["get_gmp_review_info_by_autoflowID"] = {
      { 1, 2, "run", "[\"7. Op, A\"]", "[\"8. Rev, B\"]", "{}", "", "{}", "[\"9. App, C\"]" } };
   EXPECT_TRUE( Records::isOperRev( &s.db, 7, "1" ) );
   EXPECT_TRUE( Records::isOperRev( &s.db, 8, "1" ) );
   EXPECT_TRUE( Records::isOperRev( &s.db, 9, "1" ) );
   EXPECT_FALSE( Records::isOperRev( &s.db, 10, "1" ) );
}

TEST( US_AutoflowRecords, OptimaMachinesOfLabOne )
{
   scripted_db::Script s;
   s.rows["get_instrument_names"]    = { { "1" }, { "2" } };
   s.rows["get_instrument_info_new"] = {
      { "Optima 1", "SN", "", "", "", "host", "5432", "AUC_DATA_DB", "aucuser", "pw", "1", "UV", "IP", "", "280", "(280,0.01)", "8080" } };
   const QList<Records::Details> machines = Records::readOptimaMachines( &s.db );
   ASSERT_EQ( machines.size(), 2 );
   EXPECT_EQ( s.call( "get_instrument_names" ), QStringList( { "get_instrument_names", "1" } ) );
   EXPECT_EQ( machines[1].value( "ID" ), "2" );
   EXPECT_EQ( machines[0].value( "optimaHost" ), "host" );
   EXPECT_EQ( machines[0].value( "chromoab" ), "(280,0.01)" );
   EXPECT_EQ( machines[0].value( "msgPort" ), "8080" );
}

TEST( US_AutoflowRecords, ProfileReportsAreReadUpToThe2dsaSection )
{
   Records::Details reports;
   QXmlStreamReader xmli( "<p><channel_parms channel=\"2A:UV/vis\" load_volume=\"460\" report_id=\"11,12\"/>"
                          "<channel_parms channel=\"inner\" report_id=\"99\"/>"
                          "<p_2dsa/><channel_parms channel=\"4A\" load_volume=\"1\" report_id=\"13\"/></p>" );
   EXPECT_TRUE( Records::readAProfileReports( xmli, reports ) );
   EXPECT_EQ( reports, ( Records::Details{ { "2A:UV/vis", "11,12" } } ) );
}

TEST( US_AutoflowRecords, StatusRecordOfAResetRun )
{
   scripted_db::Script s;
   s.rows["get_user_info"]                            = { { 7, "Ann", "Lee", "", "a@x", 3 } };
   s.functions["new_autoflowStatusGMPCreate_record"] = 31;

   const Records::StatusOutcome done = Records::createStatusForFailedRun( &s.db, "12", "Resubmitting Failed GMP Run" );
   EXPECT_EQ( done.step, Records::StatusOutcome::Done );
   EXPECT_EQ( done.statusID, 31 );
   EXPECT_EQ( s.call( "new_autoflowStatusGMPCreate_record" ),
              QStringList( { "new_autoflowStatusGMPCreate_record", "12",
                             "{ \"Person\": [{\"ID\":\"7\",\"fname\":\"Ann\",\"lname\":\"Lee\",\"email\":\"a@x\",\"level\":\"3\"}],"
                             "\"Comment\": \"Resubmitting Failed GMP Run\"}" } ) );
   EXPECT_EQ( s.call( "update_autoflow_with_statusID" ), QStringList( { "update_autoflow_with_statusID", "12", "31" } ) );

   scripted_db::Script none;
   none.functions["new_autoflowStatusGMPCreate_record"] = 0;
   none.rows["get_user_info"]                           = { { 7, "Ann", "Lee", "", "a@x", 3 } };
   EXPECT_EQ( Records::createStatusForFailedRun( &none.db, "12", "c" ).step, Records::StatusOutcome::Create );
   EXPECT_FALSE( none.called( "update_autoflow_with_statusID" ) );

   scripted_db::Script nouser;
   EXPECT_EQ( Records::createStatusForFailedRun( &nouser.db, "12", "c" ).step, Records::StatusOutcome::ReadUser );
}

TEST( US_AutoflowRecords, ResetStopsWhenTheProfileCannotBeRead )
{
   scripted_db::Script s;
   s.failing << "get_aprofile_info";
   const Records::ResetOutcome outcome = Records::resetFailedRun( &s.db, { { "aprofileguid", "g" }, { "autoflowID", "3" } } );
   EXPECT_FALSE( outcome.profileRead );
   EXPECT_FALSE( outcome.stored() );
   EXPECT_EQ( s.names(), QStringList( "get_aprofile_info" ) );
}

TEST( US_AutoflowRecords, CleanupCoversBothRunsOfACombinedRun )
{
   scripted_db::Script s;
   s.rows["get_experiment_info_by_runID"]      = { { "", "44" } };
   s.functions["count_calibration_experiments"] = 0;
   s.statuses["clear_data_for_experiment"]      = IUS_DB2::DBERROR;

   int                          steps = 0;
   QStringList                  failures;
   Records::CleanupObserver     observer;
   observer.step        = [&steps]() { ++steps; };
   observer.clearFailed = [&failures]( int, const QString& expID ) { failures << expID; };

   EXPECT_EQ( Records::runNames( "a-IP,a-RI" ), QStringList( { "a-IP", "a-RI" } ) );
   EXPECT_EQ( Records::cleanupRunData( &s.db, "a-IP,a-RI", "5", observer ), Records::Cleaned );
   EXPECT_EQ( steps, 12 );
   EXPECT_EQ( s.names().mid( 0, 2 ), QStringList( { "check_run_data_clear", "check_run_data_clear" } ) );
   EXPECT_EQ( failures, QStringList( { "44", "44" } ) );
   EXPECT_EQ( s.call( "delete_run_pcsa_recs" ), QStringList( { "delete_run_pcsa_recs", "a-IP" } ) );

   scripted_db::Script cal;
   cal.rows["get_experiment_info_by_runID"]      = { { "", "44" } };
   cal.functions["count_calibration_experiments"] = 1;
   EXPECT_EQ( Records::cleanupRunData( &cal.db, "r", "5" ), Records::Calibration );
   EXPECT_FALSE( cal.called( "delete_experiment_solutions" ) );
}

TEST( US_AutoflowRecords, CleanupOfASignedRunDeletesNothing )
{
   scripted_db::Script s;
   s.rows["get_experiment_info_by_runID"]       = { { "", "44" } };
   s.functions["count_calibration_experiments"] = 0;
   s.statuses["check_run_data_clear"]           = 564;
   EXPECT_EQ( Records::cleanupRunData( &s.db, "a-IP,a-RI", "5" ), Records::Signed );
   EXPECT_EQ( s.sent, QList<QStringList>( { QStringList( { "check_run_data_clear", "a-IP" } ) } ) );
   EXPECT_EQ( Records::clearRefusal( &s.db, "a-IP,a-RI" ), QString( "database said no" ) );
}

namespace
{
class ServerCodeDb : public ::testing::NiceMock<US_DB2_Mock>
{
   public:
      int serverCode = 0;

      ServerCodeDb()
      {
         ON_CALL( *this, statusQuery( scripted_db::anyArgs() ) )
            .WillByDefault( ::testing::Return( static_cast<int>( IUS_DB2::DBERROR ) ) );
         ON_CALL( *this, lastErrno() ).WillByDefault( ::testing::Return( static_cast<int>( IUS_DB2::DBERROR ) ) );
      }

      Failure lastFailure() override
      {
         return Failure{ IUS_DB2::DBERROR, serverCode, QString() };
      }
};
} // namespace

TEST( US_AutoflowRecords, OnlyAServerWithoutTheCheckIsClearedUnasked )
{
   ServerCodeDb db;
   for ( const int code : { 1305, 1370 } )
   {
      db.serverCode = code;
      EXPECT_TRUE( Records::clearRefusal( &db, "a" ).isEmpty() ) << code;
   }
   db.serverCode = 2006; // The connection was lost
   EXPECT_FALSE( Records::clearRefusal( &db, "a" ).isEmpty() );
}
