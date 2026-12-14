//! \file test_us_run_protocol_save.cpp
// The atomic save of a run protocol: the capability choice, the request fields and payload, the outcome mapping and the messages.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "support/scripted_db.h"
#include "us_run_protocol_save.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace
{
const QString kGuid  = "11111111-2222-3333-4444-555555555555";
const QString kAGuid = "aaaaaaaa-2222-3333-4444-555555555555";
const QString kKey   = "bbbbbbbb-2222-3333-4444-555555555555";

using S = US_RunProtocolSave;

struct Script : scripted_db::Script
{
      void atomicServer()
      {
         rows["protocol_write_capabilities"] = { { "OK", "save_run_protocol", 1 } };
      }
};

QString protocolXml()
{
   return "<protocol description=\"P1\" guid=\"" + kGuid +
          "\" optima_host=\"Optima1\" investigator=\"7: Doe, J\">"
          "<rotor rotid=\"3\"/><speed><speedstep rotorspeed=\"45000\" duration_minutes=\"60\" delay_seconds=\"120\"/>"
          "<speedstep rotorspeed=\"30000\" duration_minutes=\"30\" delay_seconds=\"0\"/></speed>"
          "<cells><cell/><cell/></cells><solutions><solution name=\"S1\"/><solution name=\"S2\"/><solution "
          "name=\"S3\"/></solutions>"
          "<point lambda=\"230\"/><point lambda=\"280\"/><point lambda=\"230\"/></protocol>";
}

US_ReportGMP::ReportItem item( const QString& type = "s", const QString& method = "2DSA-IT" )
{
   US_ReportGMP::ReportItem i;
   i.type              = type;
   i.method            = method;
   i.range_low         = 1.5;
   i.range_high        = 3;
   i.integration_val   = 50;
   i.tolerance         = 5;
   i.total_percent     = 100;
   i.combined_plot     = 1;
   i.ind_combined_plot = 0;
   return i;
}

US_ReportGMP report()
{
   US_ReportGMP r;
   r.channel_name            = "1A";
   r.tot_conc                = 0.5;
   r.tot_conc_tol            = 10;
   r.rmsd_limit              = 0.01;
   r.av_intensity            = 1.2;
   r.wavelength              = 280;
   r.experiment_duration     = 3600;
   r.experiment_duration_tol = 5;
   r.tot_conc_mask           = true;
   r.rmsd_limit_mask         = false;
   r.reportItems.clear();
   r.reportItems << item();
   r.av_intensity_mask        = false;
   r.experiment_duration_mask = false;
   r.integration_results_mask = false;
   r.plots_mask               = false;
   r.pseudo3d_mask            = false;
   return r;
}

S::Request request()
{
   S::Request q;
   q.protocol           = S::fieldsFromXml( protocolXml() );
   q.profile.guid       = kAGuid;
   q.profile.name       = "A1";
   q.profile.xml        = "<analysis_profile report_id=\"-1\"/>";
   q.profile.reportMask = "{}";
   q.reports << S::ReportEntry{ S::reportGuid( kGuid, 0 ), report() };
   return q;
}
} // namespace

TEST( RunProtocolSaveMode, NeedsTheSaveOperationAtThisContractVersion )
{
   Script atomic;
   atomic.atomicServer();
   EXPECT_EQ( S::Atomic, S::chooseMode( &atomic.db ) );
   EXPECT_TRUE( atomic.called( "protocol_write_capabilities" ) );

   Script none;
   EXPECT_EQ( S::Legacy, S::chooseMode( &none.db ) );

   EXPECT_EQ( S::Atomic, S::modeFromCapabilities( true, "OK", { { "save_run_protocol", 1 } } ) );
   EXPECT_EQ( S::Legacy, S::modeFromCapabilities( true, "OK", { { "save_run_protocol", 2 } } ) );
   EXPECT_EQ( S::Legacy, S::modeFromCapabilities( false, "OK", { { "save_run_protocol", 1 } } ) );
   EXPECT_EQ( S::Legacy, S::modeFromCapabilities( true, "NOT_PERMITTED", { { "save_run_protocol", 1 } } ) );
}

TEST( RunProtocolSaveFields, AreReadFromTheProtocolXml )
{
   bool                    valid = false;
   const S::ProtocolFields f     = S::fieldsFromXml( protocolXml(), &valid );
   EXPECT_TRUE( valid );
   EXPECT_EQ( 7, f.ownerID );
   EXPECT_EQ( kGuid, f.guid );
   EXPECT_EQ( "P1", f.description.toStdString() );
   EXPECT_EQ( "Optima1", f.optimaHost.toStdString() );
   EXPECT_EQ( 3, f.rotorID );
   EXPECT_EQ( 45000, f.speed1 );
   EXPECT_EQ( 2, f.usedCells );
   EXPECT_EQ( 2, f.wavelengths );
   EXPECT_EQ( "S1", f.solution1.toStdString() );
   EXPECT_EQ( "S2", f.solution2.toStdString() );
   EXPECT_DOUBLE_EQ( 92, f.duration );
   EXPECT_EQ( 540, f.estScans );

   S::fieldsFromXml( "<other/>", &valid );
   EXPECT_FALSE( valid );
}

TEST( RunProtocolSaveGuid, OfAReportIsStableForTheProtocolAndDiffersByIndex )
{
   EXPECT_EQ( S::reportGuid( kGuid, 0 ), S::reportGuid( kGuid, 0 ) );
   EXPECT_NE( S::reportGuid( kGuid, 0 ), S::reportGuid( kGuid, 1 ) );
   EXPECT_NE( S::reportGuid( kGuid, 0 ), S::reportGuid( kAGuid, 0 ) );
   EXPECT_EQ( -1, S::placeholderID( 0 ) );
   EXPECT_EQ( -3, S::placeholderID( 2 ) );
}

TEST( RunProtocolSaveMask, HoldsEveryFlagInTheOrderTheSeparateCallUsed )
{
   const QString mask = S::reportMaskJson( report() );
   EXPECT_TRUE( mask.startsWith( "{\"tot_conc\":\"1\",\"rmsd_lim\":\"0\",\"intensity\":\"0\"" ) ) << mask.toStdString();
   EXPECT_TRUE( mask.endsWith( "\"pseudo3d_mask\":\"0\"}" ) ) << mask.toStdString();
   EXPECT_FALSE( QJsonDocument::fromJson( mask.toUtf8() ).isNull() );
}

TEST( RunProtocolSaveValidate, RefusesWhatTheDatabaseWouldRefuse )
{
   EXPECT_TRUE( S::validate( request() ).isEmpty() );

   S::Request q       = request();
   q.protocol.ownerID = 0;
   EXPECT_FALSE( S::validate( q ).isEmpty() );

   q               = request();
   q.protocol.guid = "nope";
   EXPECT_FALSE( S::validate( q ).isEmpty() );

   q              = request();
   q.profile.guid = "nope";
   EXPECT_FALSE( S::validate( q ).isEmpty() );

   q                      = request();
   q.protocol.description = "  ";
   EXPECT_FALSE( S::validate( q ).isEmpty() );

   q            = request();
   q.requestKey = "nope";
   EXPECT_FALSE( S::validate( q ).isEmpty() );

   q                                       = request();
   q.reports[0].report.reportItems[0].type = "bogus";
   EXPECT_FALSE( S::validate( q ).isEmpty() );

   q                                         = request();
   q.reports[0].report.reportItems[0].method = "bogus";
   EXPECT_FALSE( S::validate( q ).isEmpty() );

   q                            = request();
   q.reports[0].report.tot_conc = std::nan( "" );
   EXPECT_FALSE( S::validate( q ).isEmpty() );
}

TEST( RunProtocolSavePayload, HoldsTheProtocolProfileReportsAndItemsWithDecimalsAsText )
{
   const QJsonObject o = QJsonDocument::fromJson( S::buildPayload( request() ).toUtf8() ).object();
   ASSERT_EQ( QStringList( { "profile", "protocol", "reports" } ), o.keys() );

   const QJsonObject p = o["protocol"].toObject();
   EXPECT_EQ( 7, p["owner_id"].toInt() );
   EXPECT_EQ( kGuid, p["guid"].toString() );
   EXPECT_EQ( "92", p["duration"].toString().toStdString() );

   const QJsonObject a = o["profile"].toObject();
   EXPECT_EQ( kAGuid, a["guid"].toString() );
   EXPECT_EQ( "{}", a["report_mask"].toString().toStdString() );
   EXPECT_TRUE( a["combined_plots"].isNull() );

   const QJsonArray reports = o["reports"].toArray();
   ASSERT_EQ( 1, reports.size() );
   const QJsonObject r = reports[0].toObject();
   EXPECT_EQ( "0.5", r["total_conc"].toString().toStdString() );
   EXPECT_EQ( 3600, r["exp_duration"].toInt() );
   EXPECT_EQ( 280, r["wavelength"].toInt() );
   const QJsonObject i = r["items"].toArray()[0].toObject();
   EXPECT_EQ( "1.5", i["range_low"].toString().toStdString() );
   EXPECT_EQ( "3", i["range_hi"].toString().toStdString() );
   EXPECT_EQ( 1, i["combined_plot"].toInt() );
}

TEST( RunProtocolSaveStatus, EveryOutcomeNameMapsAndAnUnknownOneIsAFailure )
{
   EXPECT_EQ( S::Saved, S::statusFromOutcome( "SAVED" ) );
   EXPECT_EQ( S::Replayed, S::statusFromOutcome( "REPLAYED" ) );
   EXPECT_EQ( S::NotPermitted, S::statusFromOutcome( "NOT_PERMITTED" ) );
   EXPECT_EQ( S::InvalidRequest, S::statusFromOutcome( "INVALID_PAYLOAD" ) );
   EXPECT_EQ( S::NotFound, S::statusFromOutcome( "NOT_FOUND" ) );
   EXPECT_EQ( S::DuplicateGuid, S::statusFromOutcome( "DUPLICATE_GUID" ) );
   EXPECT_EQ( S::DuplicateName, S::statusFromOutcome( "DUPLICATE_NAME" ) );
   EXPECT_EQ( S::KeyConflict, S::statusFromOutcome( "KEY_CONFLICT" ) );
   EXPECT_EQ( S::Unsupported, S::statusFromOutcome( "INCOMPATIBLE_CONTRACT" ) );
   EXPECT_EQ( S::TransactionLost, S::statusFromOutcome( "TRANSACTION_LOST" ) );
   EXPECT_EQ( S::DbFailed, S::statusFromOutcome( "WRITE_FAILED" ) );
   EXPECT_EQ( S::DbFailed, S::statusFromOutcome( "SOMETHING_NEW" ) );
}

TEST( RunProtocolSaveSend, SendsVersionKeyAndPayloadAndReadsTheIdsAndRevisions )
{
   Script s;
   s.rows["save_run_protocol"] = { { "SAVED", 10, 20, 31, 32, "[100]" } };
   S::Request q                = request();
   q.requestKey                = kKey;
   const S::Result r           = S::save( &s.db, q );
   EXPECT_EQ( S::Saved, r.status );
   EXPECT_TRUE( r.stored() );
   EXPECT_EQ( 10, r.protocolID );
   EXPECT_EQ( 20, r.aprofileID );
   EXPECT_EQ( 31u, r.protocolRevision );
   EXPECT_EQ( 32u, r.aprofileRevision );
   EXPECT_EQ( QList<int>( { 100 } ), r.reportIDs );
   const QStringList sent = s.call( "save_run_protocol" );
   EXPECT_EQ( QStringList( { "save_run_protocol", "1", kKey } ), sent.mid( 0, 3 ) );
   EXPECT_EQ( S::buildPayload( q ), sent.value( 3 ) );
}

TEST( RunProtocolSaveSend, AFreshKeyIsMadeWhenNoneIsGivenAndRefusalsAreMapped )
{
   Script s;
   s.rows["save_run_protocol"] = { { "DUPLICATE_NAME", QVariant(), QVariant(), QVariant(), QVariant(), QVariant() } };
   const S::Result r           = S::save( &s.db, request() );
   EXPECT_EQ( S::DuplicateName, r.status );
   EXPECT_FALSE( r.stored() );
   EXPECT_EQ( 0, r.protocolID );
   EXPECT_TRUE( s.call( "save_run_protocol" )
                   .value( 2 )
                   .contains( QRegularExpression( "^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$" ) ) );
}

TEST( RunProtocolSaveSend, ARequestThatFailsValidationIsNotSentAndFailuresAreReported )
{
   Script     s;
   S::Request q    = request();
   q.protocol.guid = "nope";
   EXPECT_EQ( S::InvalidRequest, S::save( &s.db, q ).status );
   EXPECT_TRUE( s.sent.isEmpty() );

   s.failing << "save_run_protocol";
   const S::Result failed = S::save( &s.db, request() );
   EXPECT_EQ( S::DbFailed, failed.status );
   EXPECT_EQ( "DB_ERROR", failed.outcome.toStdString() );

   Script empty;
   EXPECT_EQ( "NO_RESULT", S::save( &empty.db, request() ).outcome.toStdString() );

   Script wrong;
   wrong.rows["save_run_protocol"] = { { "SAVED", 1, 2, 3, 4, "[1,2]" } };
   const S::Result w               = S::save( &wrong.db, request() );
   EXPECT_EQ( S::DbFailed, w.status );
   EXPECT_FALSE( w.stored() );
}

TEST( RunProtocolSaveReport, EachRefusalHasAMessageAndASaveHasNone )
{
   S::Result r;
   r.status = S::Saved;
   EXPECT_TRUE( S::reportForResult( r ).stored );
   EXPECT_TRUE( S::reportForResult( r ).text.isEmpty() );
   r.status = S::Replayed;
   EXPECT_TRUE( S::reportForResult( r ).stored );

   for ( S::Status st : { S::NotPermitted,
                          S::InvalidRequest,
                          S::NotFound,
                          S::DuplicateGuid,
                          S::DuplicateName,
                          S::KeyConflict,
                          S::Unsupported,
                          S::TransactionLost,
                          S::DbFailed } )
   {
      r.status               = st;
      r.error                = "detail";
      const S::Report report = S::reportForResult( r );
      EXPECT_FALSE( report.stored );
      EXPECT_FALSE( report.title.isEmpty() );
      EXPECT_FALSE( report.text.isEmpty() ) << static_cast<int>( st );
   }
   r.status = S::DbFailed;
   EXPECT_TRUE( S::reportForResult( r ).text.contains( "detail" ) );
}

TEST( RunProtocolSaveKey, IsKeptForTheSameRequestAndChangesWithTheRequest )
{
   S::KeyMemory  memory;
   const QString k1 = memory.keyFor( "a" );
   EXPECT_EQ( k1, memory.keyFor( "a" ) );
   const QString k2 = memory.keyFor( "b" );
   EXPECT_NE( k1, k2 );
   EXPECT_EQ( k2, memory.keyFor( "b" ) );
}
