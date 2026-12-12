//! \file test_us_run_protocol_save_live.cpp
// The atomic save and delete of a run protocol with its analysis profile against a scratch database.
// The environment is described in support/scratch_db_fixture.h.

#include <gtest/gtest.h>

#include "support/scratch_db_fixture.h"

#include "us_db2.h"
#include "us_record_delete.h"
#include "us_run_protocol_save.h"

#include <QUuid>

namespace
{
#ifndef NO_DB
const QString kOwnerGuid = "00000000-0000-4000-8000-000000000002";
const QString kOtherGuid = "00000000-0000-4000-8000-000000000003";
const QString kPw        = "analyst-pw";
const QString kProtGuid  = "11111111-2222-4333-8444-555555555551";
const QString kProfGuid  = kProtGuid; // The desktop gives the profile its protocol's GUID

using S = US_RunProtocolSave;

class UsRunProtocolSaveLive : public ScratchDbFixture
{
   protected:
      QString prefix() const override
      {
         return "us3_runp_";
      }

      void seed() override
      {
         ASSERT_TRUE( run( dbName,
                           "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, "
                           "gmpReviewerRole, userNamePAM ) "
                           "VALUES ( 2, '" +
                              kOwnerGuid + "', 'a', 'b', 'a@example.org', MD5( '" + kPw +
                              "' ), 1, 2, 'NONE', 'a' ),"
                              "( 3, '" +
                              kOtherGuid + "', 'c', 'd', 'c@example.org', MD5( '" + kPw + "' ), 1, 2, 'NONE', 'c' );" ) );
      }

      void connect() override
      {
         QString error;
         ASSERT_TRUE( db.connectAuthenticated( host, dbName, "root", rootPw, kOwnerGuid, kPw, error ) ) << error.toStdString();
         ASSERT_TRUE( other.connectAuthenticated( host, dbName, "root", rootPw, kOtherGuid, kPw, error ) ) << error.toStdString();
      }

      int count( const QString& sql )
      {
         return scalar( sql ).toInt();
      }

      static QString protocolXml( const QString& name = "run-1" )
      {
         return "<protocol description=\"" + name + "\" guid=\"" + kProtGuid +
                "\" optima_host=\"Optima1\" investigator=\"2: b, a\">"
                "<rotor rotid=\"3\"/><speed><speedstep rotorspeed=\"45000\" duration_minutes=\"60\" delay_seconds=\"120\"/></speed>"
                "<cells><cell/></cells><solutions><solution name=\"S1\"/></solutions><point lambda=\"280\"/></protocol>";
      }

      static S::Request request( const QString& name = "run-1" )
      {
         US_ReportGMP report;
         report.channel_name            = "1A";
         report.tot_conc                = 0.5;
         report.tot_conc_tol            = 10;
         report.rmsd_limit              = 0.01;
         report.av_intensity            = 1.2;
         report.wavelength              = 280;
         report.experiment_duration     = 3600;
         report.experiment_duration_tol = 5;
         US_ReportGMP::ReportItem item;
         item.type              = "s";
         item.method            = "2DSA-IT";
         item.range_low         = 1.5;
         item.range_high        = 3;
         item.integration_val   = 50;
         item.tolerance         = 5;
         item.total_percent     = 100;
         item.combined_plot     = 1;
         item.ind_combined_plot = 0;
         report.reportItems.clear();
         report.reportItems << item << item;

         S::Request q;
         q.protocol           = S::fieldsFromXml( protocolXml( name ) );
         q.profile.guid       = kProfGuid;
         q.profile.name       = "prof-" + name;
         q.profile.xml        = "<analysis_profile><channel_general chan=\"1A\" report_id=\"-1,-2\"/></analysis_profile>";
         q.profile.reportMask = "{}";
         q.reports << S::ReportEntry{ S::reportGuid( kProtGuid, 0 ), report }
                   << S::ReportEntry{ S::reportGuid( kProtGuid, 1 ), report };
         return q;
      }

      US_DB2 other;
};

TEST_F( UsRunProtocolSaveLive, TheServerOffersTheSaveAndTheTwoDeletes )
{
   EXPECT_EQ( S::Atomic, S::chooseMode( &db ) );
   EXPECT_EQ( US_RecordDelete::Atomic, US_RecordDelete::chooseMode( &db, US_RecordDelete::Protocol ) );
   EXPECT_EQ( US_RecordDelete::Atomic, US_RecordDelete::chooseMode( &db, US_RecordDelete::Aprofile ) );
}

TEST_F( UsRunProtocolSaveLive, SavesTheProtocolProfileReportsAndItemsTogether )
{
   const S::Result r = S::save( &db, request() );
   ASSERT_EQ( S::Saved, r.status ) << r.outcome.toStdString() << " " << r.error.toStdString();
   EXPECT_GT( r.protocolID, 0 );
   EXPECT_GT( r.aprofileID, 0 );
   ASSERT_EQ( 2, r.reportIDs.size() );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM protocol WHERE protocolGUID = '" + kProtGuid + "' AND description = 'run-1'" ) );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM protocolPerson WHERE personID = 2" ) );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM analysisprofile WHERE aprofileGUID = '" + kProfGuid + "'" ) );
   EXPECT_EQ( 2, count( "SELECT COUNT(*) FROM autoflowReport" ) );
   EXPECT_EQ( 4, count( "SELECT COUNT(*) FROM autoflowReportItem" ) );

   // The profile names the database's report IDs, not the placeholders
   const QString xml = scalar( "SELECT xml FROM analysisprofile WHERE aprofileID = " + QString::number( r.aprofileID ) );
   EXPECT_TRUE(
      xml.contains( "report_id=\"" + QString::number( r.reportIDs[0] ) + "," + QString::number( r.reportIDs[1] ) + "\"" ) )
      << xml.toStdString();
}

TEST_F( UsRunProtocolSaveLive, ARepeatedRequestIsReplayedWithTheSameIdsAndWritesNothingMore )
{
   S::Request q          = request();
   q.requestKey          = QUuid::createUuid().toString( QUuid::WithoutBraces );
   const S::Result first = S::save( &db, q );
   ASSERT_EQ( S::Saved, first.status ) << first.error.toStdString();
   const S::Result again = S::save( &db, q );
   EXPECT_EQ( S::Replayed, again.status );
   EXPECT_EQ( first.protocolID, again.protocolID );
   EXPECT_EQ( first.aprofileID, again.aprofileID );
   EXPECT_EQ( first.reportIDs, again.reportIDs );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM protocol" ) );
   EXPECT_EQ( 2, count( "SELECT COUNT(*) FROM autoflowReport" ) );

   // The same key for other contents is a conflict
   S::Request changed = request( "run-2" );
   changed.requestKey = q.requestKey;
   EXPECT_EQ( S::KeyConflict, S::save( &db, changed ).status );
}

TEST_F( UsRunProtocolSaveLive, ADuplicateNameOrGuidIsRefusedAndNothingIsLeftBehind )
{
   ASSERT_EQ( S::Saved, S::save( &db, request() ).status );

   S::Request sameGuid = request( "run-other" );
   EXPECT_EQ( S::DuplicateGuid, S::save( &db, sameGuid ).status );

   S::Request sameName    = request();
   sameName.protocol.guid = "11111111-2222-4333-8444-555555555559";
   sameName.profile.guid  = sameName.protocol.guid;
   EXPECT_EQ( S::DuplicateName, S::save( &db, sameName ).status );

   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM protocol" ) );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM analysisprofile" ) );
   EXPECT_EQ( 2, count( "SELECT COUNT(*) FROM autoflowReport" ) );
   EXPECT_EQ( 4, count( "SELECT COUNT(*) FROM autoflowReportItem" ) );
}

TEST_F( UsRunProtocolSaveLive, ANonAdministratorCannotSaveForAnotherOwner )
{
   const S::Result r = S::save( &other, request() );
   EXPECT_EQ( S::NotPermitted, r.status );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM protocol" ) );
}

TEST_F( UsRunProtocolSaveLive, DeletesAProtocolButNotOneThatARunUsesAndKeepsItsProfile )
{
   ASSERT_EQ( S::Saved, S::save( &db, request() ).status );

   // A run that names the protocol keeps it
   ASSERT_TRUE( run( dbName, "INSERT INTO autoflow ( protName ) VALUES ( 'run-1' )" ) );
   int  id   = scalar( "SELECT protocolID FROM protocol" ).toInt();
   auto base = US_RecordDelete::readBase( &db, US_RecordDelete::Protocol, id );
   ASSERT_TRUE( base.valid );
   auto report = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Protocol, id, &base );
   EXPECT_FALSE( report.deleted );
   EXPECT_TRUE( report.inUse );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM protocol" ) );

   ASSERT_TRUE( run( dbName, "DELETE FROM autoflow" ) );
   base   = US_RecordDelete::readBase( &db, US_RecordDelete::Protocol, id );
   report = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Protocol, id, &base );
   EXPECT_TRUE( report.deleted ) << report.text.toStdString();
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM protocol" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM protocolPerson" ) );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM analysisprofile" ) );
}

TEST_F( UsRunProtocolSaveLive, DeletesAProfileWithItsReportsAndItems )
{
   const S::Result saved = S::save( &db, request() );
   ASSERT_EQ( S::Saved, saved.status );
   auto base = US_RecordDelete::readBase( &db, US_RecordDelete::Aprofile, saved.aprofileID );
   ASSERT_TRUE( base.valid );
   const auto report = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Aprofile, saved.aprofileID, &base );
   EXPECT_TRUE( report.deleted ) << report.text.toStdString();
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM analysisprofile" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM autoflowReport" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM autoflowReportItem" ) );
}

TEST_F( UsRunProtocolSaveLive, AProfileNamedByAGmpRunTableIsRefusedAndKept )
{
   const S::Result saved = S::save( &db, request() );
   ASSERT_EQ( S::Saved, saved.status );
   const QStringList inserts = {
      "INSERT INTO autoflow ( protName, aprofileGUID ) VALUES ( 'x', '" + kProfGuid + "' )",
      "INSERT INTO autoflowHistory ( ID, protName, aprofileGUID ) VALUES ( 1, 'x', '" + kProfGuid + "' )",
      "INSERT INTO autoflowAnalysis ( tripleName, filename, aprofileGUID, invID, autoflowID ) VALUES ( '1A', 'f', '" + kProfGuid +
         "', 1, 1 )",
      "INSERT INTO autoflowAnalysisHistory ( requestID, tripleName, filename, aprofileGUID, invID, autoflowID ) VALUES ( 1, '1A', "
      "'f', '" +
         kProfGuid + "', 1, 1 )"
   };
   const QStringList tables = { "autoflow", "autoflowHistory", "autoflowAnalysis", "autoflowAnalysisHistory" };
   for ( int i = 0; i < inserts.size(); ++i )
   {
      ASSERT_TRUE( run( dbName, inserts[i] ) );
      auto base = US_RecordDelete::readBase( &db, US_RecordDelete::Aprofile, saved.aprofileID );
      ASSERT_TRUE( base.valid );
      const auto report = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Aprofile, saved.aprofileID, &base );
      EXPECT_FALSE( report.deleted ) << tables[i].toStdString();
      EXPECT_TRUE( report.inUse ) << tables[i].toStdString();
      EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM analysisprofile" ) );
      ASSERT_TRUE( run( dbName, "DELETE FROM " + tables[i] ) );
   }
}

TEST_F( UsRunProtocolSaveLive, AStaleRevisionIsRefusedAndTheProtocolStays )
{
   ASSERT_EQ( S::Saved, S::save( &db, request() ).status );
   const int id = scalar( "SELECT protocolID FROM protocol" ).toInt();
   auto      b  = US_RecordDelete::readBase( &db, US_RecordDelete::Protocol, id );
   ASSERT_TRUE( b.valid );
   ASSERT_TRUE( run( dbName, "UPDATE protocol SET xml = CONCAT( xml, ' ' ) WHERE protocolID = " + QString::number( id ) ) );
   const auto report = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Protocol, id, &b );
   EXPECT_FALSE( report.deleted );
   EXPECT_TRUE( report.text.contains( "changed since it was selected" ) ) << report.text.toStdString();
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM protocol" ) );
}
#endif
} // namespace
