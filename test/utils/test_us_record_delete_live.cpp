//! \file test_us_record_delete_live.cpp
// The atomic delete of a solution, buffer, analyte and project against a scratch database.
// The environment is described in support/scratch_db_fixture.h.

#include <gtest/gtest.h>

#include "support/scratch_db_fixture.h"

#include "us_db2.h"
#include "us_project.h"
#include "us_record_delete.h"
#include "us_solution.h"

#include <QDir>
#include <QProcess>
#include <QUuid>

namespace
{
#ifndef NO_DB
const QString kOwnerGuid = "00000000-0000-4000-8000-000000000002";
const QString kOtherGuid = "00000000-0000-4000-8000-000000000003";
const QString kPw        = "analyst-pw";

class UsRecordDeleteLive : public ScratchDbFixture
{
   protected:
      QString prefix() const override
      {
         return "us3_recd_";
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

      // The seed: buffers 1 (free) and 2 (used), analytes 1 (used) and 2 (free), solutions 1 (used by an experiment),
      // 2 (free, with a sample extinction profile) and 3 (Carol's); projects 1 (free, two owners), 2 (used by an experiment) and 3 (Carol's). Every component has a spectrum and an extinction profile.
      void seedRecords()
      {
         ASSERT_TRUE( run(
            dbName,
            "SET FOREIGN_KEY_CHECKS = 0;"
            "INSERT INTO buffer ( bufferID, bufferGUID, description, pH ) VALUES ( 1, 'bbbbbbbb-1111-2222-3333-444444444441', "
            "'B1', 7 ), ( 2, 'bbbbbbbb-1111-2222-3333-444444444442', 'B2', 7 );"
            "INSERT INTO bufferPerson ( bufferID, personID, private ) VALUES ( 1, 2, 0 ), ( 2, 2, 0 );"
            "INSERT INTO bufferLink ( bufferID, bufferComponentID, concentration ) VALUES ( 1, 1, 5 ), ( 2, 1, 5 );"
            "INSERT INTO analyte ( analyteID, analyteGUID, description, vbar ) VALUES ( 1, 'cccccccc-1111-2222-3333-444444444441', "
            "'A1', 0.7 ), ( 2, 'cccccccc-1111-2222-3333-444444444442', 'A2', 0.7 );"
            "INSERT INTO analytePerson ( analyteID, personID ) VALUES ( 1, 2 ), ( 2, 2 );"
            "INSERT INTO solution ( solutionID, solutionGUID, description ) VALUES ( 1, 'aaaaaaaa-1111-2222-3333-444444444441', "
            "'S-1' ), ( 2, 'aaaaaaaa-1111-2222-3333-444444444442', 'S-2' ), ( 3, 'aaaaaaaa-1111-2222-3333-444444444443', 'S-3' );"
            "INSERT INTO solutionPerson ( solutionID, personID ) VALUES ( 1, 2 ), ( 2, 2 ), ( 3, 3 );"
            "INSERT INTO solutionBuffer ( solutionID, bufferID ) VALUES ( 1, 2 ), ( 2, 2 ), ( 3, 2 );"
            "INSERT INTO solutionAnalyte ( solutionID, analyteID, amount ) VALUES ( 1, 1, 1 ), ( 2, 1, 1 ), ( 3, 1, 1 );"
            "INSERT INTO spectrum ( componentID, componentType, opticsType, lambda, molarCoefficient ) VALUES ( 1, 'Buffer', "
            "'Extinction', 280, 1 ), ( 2, 'Analyte', 'Extinction', 280, 1 );"
            "INSERT INTO extinctionProfile ( componentID, componentType, valueType, xml ) VALUES ( 1, 'Buffer', 'molarExtinction', "
            "'<p/>' ), ( 2, 'Analyte', 'molarExtinction', '<p/>' ), ( 2, 'Sample', 'molarExtinction', '<p/>' );"
            "INSERT INTO channel ( channelID, channelGUID ) VALUES ( 1, '00000000-0000-4000-8000-0000000005a1' );"
            "INSERT INTO project ( projectID, projectGUID, description ) VALUES ( 1, 'dddddddd-1111-2222-3333-444444444441', 'P1' "
            "), ( 2, 'dddddddd-1111-2222-3333-444444444442', 'P2' ), ( 3, 'dddddddd-1111-2222-3333-444444444443', 'P3' );"
            "INSERT INTO projectPerson ( projectID, personID ) VALUES ( 1, 2 ), ( 1, 3 ), ( 2, 2 ), ( 3, 3 );"
            "INSERT INTO experiment ( experimentID, projectID, runID, instrumentID, dateBegin ) VALUES ( 1, NULL, 'run-1', 1, "
            "'2026-01-01' ), ( 2, 2, 'run-2', 1, '2026-01-02' );"
            "INSERT INTO experimentSolutionChannel ( experimentID, solutionID, channelID ) VALUES ( 1, 1, 1 );"
            "SET FOREIGN_KEY_CHECKS = 1;" ) );
      }

      int count( const QString& sql )
      {
         return scalar( sql ).toInt();
      }

      US_RecordDelete::Base base( US_RecordDelete::Kind kind, int id, IUS_DB2* conn = nullptr )
      {
         return US_RecordDelete::readBase( conn != nullptr ? conn : &db, kind, id );
      }

      US_DB2 other;
};

TEST_F( UsRecordDeleteLive, TheServerOffersTheFourDeletes )
{
   for ( auto kind : { US_RecordDelete::Solution, US_RecordDelete::Buffer, US_RecordDelete::Analyte, US_RecordDelete::Project } )
   {
      EXPECT_EQ( US_RecordDelete::Atomic, US_RecordDelete::chooseMode( &db, kind ) );
   }
}

TEST_F( UsRecordDeleteLive, DeletesEachKindWithItsDependentRowsAndNothingElse )
{
   seedRecords();

   // A free buffer: its links, owner, extinction profile and spectrum go; the analyte spectrum with the same ID stays
   ASSERT_TRUE( run( dbName,
                     "INSERT INTO spectrum ( componentID, componentType, opticsType, lambda, molarCoefficient ) VALUES ( 1, "
                     "'Analyte', 'Extinction', 290, 1 )" ) );
   auto bufferBase = base( US_RecordDelete::Buffer, 1 );
   ASSERT_TRUE( bufferBase.valid );
   auto report = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Buffer, 1, &bufferBase );
   EXPECT_TRUE( report.deleted ) << report.text.toStdString();
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM buffer WHERE bufferID = 1" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM bufferLink WHERE bufferID = 1" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM bufferPerson WHERE bufferID = 1" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM extinctionProfile WHERE componentType = 'Buffer' AND componentID = 1" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM spectrum WHERE componentType = 'Buffer' AND componentID = 1" ) );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM spectrum WHERE componentType = 'Analyte' AND componentID = 1" ) );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM buffer WHERE bufferID = 2" ) );

   // A free analyte
   auto analyteBase = base( US_RecordDelete::Analyte, 2 );
   ASSERT_TRUE( analyteBase.valid );
   report = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Analyte, 2, &analyteBase );
   EXPECT_TRUE( report.deleted ) << report.text.toStdString();
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM analyte WHERE analyteID = 2" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM analytePerson WHERE analyteID = 2" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM extinctionProfile WHERE componentType = 'Analyte' AND componentID = 2" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM spectrum WHERE componentType = 'Analyte' AND componentID = 2" ) );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM analyte WHERE analyteID = 1" ) );

   // A free solution: its links and sample extinction profile go; its buffer and analyte stay
   auto solutionBase = base( US_RecordDelete::Solution, 2 );
   ASSERT_TRUE( solutionBase.valid );
   report = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Solution, 2, &solutionBase );
   EXPECT_TRUE( report.deleted ) << report.text.toStdString();
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM solution WHERE solutionID = 2" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM solutionBuffer WHERE solutionID = 2" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM solutionAnalyte WHERE solutionID = 2" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM solutionPerson WHERE solutionID = 2" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM extinctionProfile WHERE componentType = 'Sample' AND componentID = 2" ) );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM buffer WHERE bufferID = 2" ) );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM analyte WHERE analyteID = 1" ) );
   EXPECT_EQ( 2, count( "SELECT COUNT(*) FROM solution" ) );

   // A free project: its owner links go; the other projects, their links and the experiments stay
   auto projectBase = base( US_RecordDelete::Project, 1 );
   ASSERT_TRUE( projectBase.valid );
   report = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Project, 1, &projectBase );
   EXPECT_TRUE( report.deleted ) << report.text.toStdString();
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM project WHERE projectID = 1" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM projectPerson WHERE projectID = 1" ) );
   EXPECT_EQ( 2, count( "SELECT COUNT(*) FROM project" ) );
   EXPECT_EQ( 2, count( "SELECT COUNT(*) FROM projectPerson" ) );
   EXPECT_EQ( 2, count( "SELECT COUNT(*) FROM experiment" ) );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM operationRecord WHERE kind = 'project.delete'" ) );
}

TEST_F( UsRecordDeleteLive, AStaleRevisionIsRefusedWithItsMessageAndTheRecordStays )
{
   seedRecords();
   for ( auto kind : { US_RecordDelete::Buffer, US_RecordDelete::Analyte, US_RecordDelete::Solution, US_RecordDelete::Project } )
   {
      const int     id    = kind == US_RecordDelete::Buffer || kind == US_RecordDelete::Project ? 1 : 2;
      const QString table = kind == US_RecordDelete::Buffer    ? "buffer"
                            : kind == US_RecordDelete::Analyte ? "analyte"
                            : kind == US_RecordDelete::Project ? "project"
                                                               : "solution";
      auto          b     = base( kind, id );
      ASSERT_TRUE( b.valid );
      ASSERT_TRUE(
         run( dbName, "UPDATE " + table + " SET description = 'changed' WHERE " + table + "ID = " + QString::number( id ) ) );
      const auto report = US_RecordDelete::deleteForDesktop( &db, kind, id, &b );
      EXPECT_FALSE( report.deleted );
      EXPECT_TRUE( report.text.contains( "changed since it was selected" ) ) << report.text.toStdString();
      EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM " + table + " WHERE " + table + "ID = " + QString::number( id ) ) );

      auto fresh = base( kind, id );
      EXPECT_TRUE( US_RecordDelete::deleteForDesktop( &db, kind, id, &fresh ).deleted );
   }
}

TEST_F( UsRecordDeleteLive, ARecordInUseIsRefusedWithTheOldMessage )
{
   seedRecords();
   struct Case
   {
         US_RecordDelete::Kind kind;
         int                   id;
         QString               table;
         QString               title;
   };
   const QList<Case> cases = { { US_RecordDelete::Buffer, 2, "buffer", "Buffer Not Deleted" },
                               { US_RecordDelete::Analyte, 1, "analyte", "Analyte Not Deleted" },
                               { US_RecordDelete::Solution, 1, "solution", "Delete aborted" },
                               { US_RecordDelete::Project, 2, "project", "Project Not Deleted" } };
   for ( const Case& c : cases )
   {
      auto b = base( c.kind, c.id );
      ASSERT_TRUE( b.valid );
      const auto report = US_RecordDelete::deleteForDesktop( &db, c.kind, c.id, &b );
      EXPECT_FALSE( report.deleted );
      EXPECT_TRUE( report.inUse );
      EXPECT_EQ( c.title.toStdString(), report.title.toStdString() );
      EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM " + c.table + " WHERE " + c.table + "ID = " + QString::number( c.id ) ) );
   }
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM operationRecord" ) );
}

TEST_F( UsRecordDeleteLive, AModelNamedByAGmpAnalysisLinkIsRefusedAndAnotherIsDeleted )
{
   seedRecords();
   ASSERT_TRUE( run( dbName,
                     "SET FOREIGN_KEY_CHECKS = 0;"
                     "INSERT INTO model ( modelID, editedDataID, modelGUID, description, xml, variance, meniscus ) VALUES"
                     " ( 1, 1, 'dddddddd-1111-2222-3333-444444444441', 'M1', '<m/>', 0.5, 6.25 ), ( 2, 1, "
                     "'dddddddd-1111-2222-3333-444444444442', 'M2', '<m/>', 0.5, 6.25 );"
                     "INSERT INTO modelPerson ( modelID, personID ) VALUES ( 1, 2 ), ( 2, 2 );"
                     "INSERT INTO autoflowModelsLink ( autoflowAnalysisID, modelsDesc, autoflowID ) VALUES"
                     " ( 1, JSON_OBJECT( '2DSA_IT', JSON_ARRAY( JSON_OBJECT( 'modelID', '1' ) ) ), 1 );"
                     "SET FOREIGN_KEY_CHECKS = 1;" ) );

   auto used = base( US_RecordDelete::Model, 1 );
   ASSERT_TRUE( used.valid );
   const auto refused = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Model, 1, &used );
   EXPECT_FALSE( refused.deleted );
   EXPECT_TRUE( refused.inUse );
   EXPECT_TRUE( refused.text.contains( "GMP" ) ) << refused.text.toStdString();
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM model WHERE modelID = 1" ) );

   auto free = base( US_RecordDelete::Model, 2 );
   ASSERT_TRUE( free.valid );
   EXPECT_TRUE( US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Model, 2, &free ).deleted );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM model WHERE modelID = 2" ) );
}

TEST_F( UsRecordDeleteLive, AnotherPersonAndAMissingRecordAreNotPermittedForANonAdministrator )
{
   seedRecords();
   auto b = base( US_RecordDelete::Solution, 2 );
   ASSERT_TRUE( b.valid );
   const auto denied = US_RecordDelete::deleteForDesktop( &other, US_RecordDelete::Solution, 2, &b );
   EXPECT_FALSE( denied.deleted );
   EXPECT_TRUE( denied.text.contains( "not permitted" ) ) << denied.text.toStdString();
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM solution WHERE solutionID = 2" ) );

   US_RecordDelete::Request request;
   request.kind             = US_RecordDelete::Buffer;
   request.id               = 999;
   request.expectedRevision = 1;
   // Authority is checked before existence, so a non-administrator learns nothing about an ID.
   EXPECT_EQ( US_RecordDelete::NotPermitted, US_RecordDelete::remove( &db, request ).status );
   const auto report = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Buffer, 999 );
   EXPECT_FALSE( report.deleted );

   // The legacy delete_project gives the same split: another person is refused, an owner deletes
   EXPECT_FALSE( base( US_RecordDelete::Project, 3 ).valid );
   const auto projectDenied = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Project, 3 );
   EXPECT_FALSE( projectDenied.deleted );
   EXPECT_TRUE( projectDenied.text.contains( "not permitted" ) ) << projectDenied.text.toStdString();
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM project WHERE projectID = 3" ) );
   EXPECT_TRUE( US_RecordDelete::deleteForDesktop( &other, US_RecordDelete::Project, 3 ).deleted );
}

TEST_F( UsRecordDeleteLive, ARepeatedRequestIsReplayedAndAKeyForAnotherRecordConflicts )
{
   seedRecords();
   US_RecordDelete::Request request;
   request.kind        = US_RecordDelete::Buffer;
   request.id          = 1;
   request.requestKey  = QUuid::createUuid().toString( QUuid::WithoutBraces );
   qulonglong revision = 0;
   ASSERT_EQ( US_RecordDelete::Deleted, US_RecordDelete::readRevision( &db, US_RecordDelete::Buffer, 1, revision ) );
   request.expectedRevision = revision;
   const auto first         = US_RecordDelete::remove( &db, request );
   ASSERT_EQ( US_RecordDelete::Deleted, first.status ) << first.error.toStdString();
   const auto again = US_RecordDelete::remove( &db, request );
   EXPECT_EQ( US_RecordDelete::Replayed, again.status );
   EXPECT_EQ( first.id, again.id );
   EXPECT_EQ( first.revision, again.revision );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM operationRecord WHERE kind = 'buffer.delete'" ) );

   US_RecordDelete::Request changed = request;
   changed.kind                     = US_RecordDelete::Analyte;
   changed.id                       = 2;
   EXPECT_EQ( US_RecordDelete::KeyConflict, US_RecordDelete::remove( &db, changed ).status );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM analyte WHERE analyteID = 2" ) );
}

TEST_F( UsRecordDeleteLive, ALegacyServerFallsBackToTheOldProcedures )
{
   seedRecords();
   ASSERT_TRUE( run( dbName, "DROP PROCEDURE delete_atomic_capabilities" ) );
   for ( auto kind : { US_RecordDelete::Solution, US_RecordDelete::Buffer, US_RecordDelete::Analyte, US_RecordDelete::Project } )
   {
      EXPECT_EQ( US_RecordDelete::Legacy, US_RecordDelete::chooseMode( &db, kind ) );
      EXPECT_FALSE( base( kind, 2 ).valid );
   }
   EXPECT_TRUE( US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Solution, 2 ).deleted );
   EXPECT_TRUE( US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Buffer, 1 ).deleted );
   EXPECT_TRUE( US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Analyte, 2 ).deleted );
   EXPECT_TRUE( US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Project, 1 ).deleted );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM operationRecord" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM solution WHERE solutionID = 2" ) );

   const auto used = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Buffer, 2 );
   EXPECT_FALSE( used.deleted );
   EXPECT_TRUE( used.inUse );

   const auto projectUsed = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Project, 2 );
   EXPECT_FALSE( projectUsed.deleted );
   EXPECT_TRUE( projectUsed.inUse );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM project WHERE projectID = 2" ) );
}

TEST_F( UsRecordDeleteLive, TheSolutionDeleteFromTheSolutionClassUsesTheNewPath )
{
   seedRecords();
   US_Solution solution;
   solution.solutionID       = 2;
   solution.saveStatus       = US_Solution::BOTH;
   auto                    b = base( US_RecordDelete::Solution, 2 );
   US_RecordDelete::Report report;
   EXPECT_EQ( IUS_DB2::OK, solution.deleteFromDB( &db, &report, &b ) );
   EXPECT_TRUE( report.deleted );
   EXPECT_EQ( US_Solution::HD_ONLY, solution.saveStatus );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM operationRecord WHERE kind = 'solution.delete'" ) );

   US_Solution used;
   used.solutionID = 1;
   used.saveStatus = US_Solution::BOTH;
   EXPECT_EQ( static_cast<int>( IUS_DB2::SOLUT_IN_USE ), used.deleteFromDB( &db, &report, nullptr ) );
   EXPECT_TRUE( report.inUse );
   EXPECT_EQ( US_Solution::BOTH, used.saveStatus );
}

TEST_F( UsRecordDeleteLive, TheProjectDeleteFromTheProjectClassUsesTheNewPath )
{
   seedRecords();
   US_Project project;
   project.projectID         = 1;
   project.saveStatus        = US_Project::BOTH;
   auto                    b = base( US_RecordDelete::Project, 1 );
   US_RecordDelete::Report report;
   EXPECT_EQ( IUS_DB2::OK, project.deleteFromDB( &db, &report, &b ) );
   EXPECT_TRUE( report.deleted );
   EXPECT_EQ( US_Project::NOT_SAVED, project.saveStatus );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM operationRecord WHERE kind = 'project.delete'" ) );

   US_Project used;
   used.projectID  = 2;
   used.saveStatus = US_Project::BOTH;
   EXPECT_EQ( static_cast<int>( IUS_DB2::PROJECT_IN_USE ), used.deleteFromDB( &db, &report, nullptr ) );
   EXPECT_TRUE( report.inUse );
   EXPECT_EQ( US_Project::BOTH, used.saveStatus );
   EXPECT_EQ( 2, used.projectID );
}
#endif
} // namespace
