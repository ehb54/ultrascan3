//! \file test_us_run_import_save.cpp
// The atomic run import against a scripted connection: what it calls, in which order, and how it ends the transaction.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "support/scripted_run_db.h"

#include "us_convertio.h"
#include "us_run_import_save.h"

using namespace scripted_run;
using Mode = US_RunImportSave::Mode;

TEST( UsRunImportSaveMode, UsesItsCapabilityProcedureAndOperation )
{
   const US_RunImportSave::Operation op( "replace_run_data_in_import", US_RunImportSave::contractVersion );
   EXPECT_EQ( US_RunImportSave::modeFromCapabilities( true, "OK", { op } ), Mode::Atomic );
   EXPECT_EQ( US_RunImportSave::modeFromCapabilities( false, "OK", { op } ), Mode::Legacy );
   EXPECT_EQ( US_RunImportSave::modeFromCapabilities( true, "OK", { { "other", 1 } } ), Mode::Legacy );

   ScriptedDb atomic;
   atomic.atomicServer();
   EXPECT_EQ( US_RunImportSave::chooseMode( &atomic ), Mode::Atomic );

   ScriptedDb missing;
   missing.atomicServer();
   missing.fail( "import_run_capabilities" );
   EXPECT_EQ( US_RunImportSave::chooseMode( &missing ), Mode::Legacy );
}

class RunImportSaveTest : public ::testing::Test
{
   protected:
      RunImportSaveTest()
      {
         db.atomicServer();
      }

      QString write()
      {
         US_Experiment experiment = sampleExperiment();
         return US_RunImportSave::writeRun( experiment, triples, "/runs/inject/", &db );
      }

      static QString status()
      {
         return QString::number( IUS_DB2::DBERROR );
      }

      static QString aucPath()
      {
         return "/runs/inject/inject-run.RA.1.A.280.auc";
      }

      ScriptedDb                    db;
      QList<US_Convert::TripleInfo> triples = sampleTriples();
};

TEST_F( RunImportSaveTest, ReplacesInsideOneTransactionAndCommitsOnce )
{
   const QString error = write();

   EXPECT_TRUE( error.isEmpty() ) << error.toStdString();
   EXPECT_EQ( db.txn, ( QStringList{ "begin", "commit" } ) );
   EXPECT_EQ( db.called,
              ( QStringList{ "replace_run_data_in_import",
                             "get_solutionID_from_GUID",
                             "new_rawData",
                             "all_cell_experiments",
                             "get_solutionIDs",
                             "new_cell_experiment",
                             "new_experiment_solution" } ) );
   EXPECT_EQ( db.argsFor["replace_run_data_in_import"].mid( 1, 2 ), ( QStringList{ "1", "11" } ) );
   EXPECT_TRUE( IUS_DB2::isNullArgument( db.argsFor["replace_run_data_in_import"].value( 3 ) ) ) << "no revision check";
   EXPECT_EQ( db.blobs, QStringList{ "upload_aucData" } );
}

TEST_F( RunImportSaveTest, NeverUsesTheDeleteAndRebuildProcedures )
{
   db.fail( "new_rawData" );
   write();

   for ( const QString& legacy : { "delete_rawData",
                                   "delete_experiment_solutions",
                                   "delete_cell_experiments",
                                   "delete_experiment",
                                   "get_edit_desc_by_runID" } )
   {
      EXPECT_FALSE( db.called.contains( legacy ) ) << legacy.toStdString();
   }
}

TEST_F( RunImportSaveTest, ARawRowFailureRollsBackAndKeepsThePreviousRun )
{
   db.fail( "new_rawData" );

   const QString error = write();

   EXPECT_TRUE( error.startsWith( QString( US_ConvertIO::aucFileFailedMessage ).arg( aucPath(), "scripted failure" ) ) )
      << error.toStdString();
   EXPECT_TRUE( error.endsWith( US_RunImportSave::previousKeptMessage ) ) << error.toStdString();
   EXPECT_EQ( db.txn, ( QStringList{ "begin", "rollback" } ) );
   EXPECT_TRUE( db.blobs.isEmpty() );
}

TEST_F( RunImportSaveTest, ABlobFailureRollsBack )
{
   db.blobStatus = IUS_DB2::DBERROR;

   const QString error = write();

   EXPECT_TRUE( error.startsWith( QString( US_ConvertIO::aucFileUnreadableMessage ).arg( aucPath(), "scripted failure" ) ) )
      << error.toStdString();
   EXPECT_EQ( db.txn, ( QStringList{ "begin", "rollback" } ) );
   EXPECT_FALSE( db.called.contains( "new_cell_experiment" ) );
}

TEST_F( RunImportSaveTest, ACellOrLinkFailureRollsBack )
{
   db.fail( "new_cell_experiment" );
   EXPECT_FALSE( write().isEmpty() );
   EXPECT_EQ( db.txn, ( QStringList{ "begin", "rollback" } ) );

   ScriptedDb link;
   link.atomicServer();
   link.fail( "new_experiment_solution" );
   US_Experiment experiment = sampleExperiment();
   auto          t          = sampleTriples();
   EXPECT_FALSE( US_RunImportSave::writeRun( experiment, t, "/runs/inject/", &link ).isEmpty() );
   EXPECT_EQ( link.txn, ( QStringList{ "begin", "rollback" } ) );
}

TEST_F( RunImportSaveTest, StopsAtTheFirstFailingTriple )
{
   triples << triples[0];
   db.fail( "new_rawData" );

   write();

   EXPECT_EQ( db.called.count( "new_rawData" ), 1 );
}

TEST_F( RunImportSaveTest, ARefusedReplaceWritesNothingAndSaysWhy )
{
   for ( const QString outcome : { "NOT_PERMITTED", "NOT_FOUND", "STALE_REVISION", "TRANSACTION_LOST", "WRITE_FAILED" } )
   {
      ScriptedDb refused;
      refused.atomicServer();
      refused.refuseReplace( outcome, "server reason" );
      US_Experiment experiment = sampleExperiment();
      auto          t          = sampleTriples();

      const QString error = US_RunImportSave::writeRun( experiment, t, "/runs/inject/", &refused );

      EXPECT_FALSE( error.isEmpty() ) << outcome.toStdString();
      EXPECT_FALSE( refused.called.contains( "new_rawData" ) ) << outcome.toStdString();
      EXPECT_EQ( refused.txn, ( QStringList{ "begin", "rollback" } ) ) << outcome.toStdString();
      if ( outcome == "WRITE_FAILED" )
      {
         EXPECT_TRUE( error.contains( "server reason" ) );
      }
   }
}

TEST_F( RunImportSaveTest, AFailedReplaceCallRollsBack )
{
   db.fail( "replace_run_data_in_import" );

   const QString error = write();

   EXPECT_FALSE( error.isEmpty() );
   EXPECT_EQ( db.txn, ( QStringList{ "begin", "rollback" } ) );
   EXPECT_FALSE( db.called.contains( "new_rawData" ) );
}

TEST_F( RunImportSaveTest, AFailedCommitIsReportedWithoutPromisingThePreviousData )
{
   db.commitOK = false;

   const QString error = write();

   EXPECT_TRUE( error.contains( "scripted commit failure" ) ) << error.toStdString();
   EXPECT_FALSE( error.contains( US_RunImportSave::previousKeptMessage ) );
   EXPECT_EQ( db.txn, ( QStringList{ "begin", "commit", "rollback" } ) );
}

TEST_F( RunImportSaveTest, AnUnconfirmedRollbackIsReported )
{
   db.fail( "new_rawData" );
   db.rollbackOK = false;

   const QString error = write();

   EXPECT_TRUE( error.contains( "scripted rollback failure" ) ) << error.toStdString();
   EXPECT_FALSE( error.contains( US_RunImportSave::previousKeptMessage ) );
}

TEST_F( RunImportSaveTest, ATransactionThatCannotStartWritesNothing )
{
   db.beginOK = false;

   const QString error = write();

   EXPECT_TRUE( error.contains( "scripted begin failure" ) ) << error.toStdString();
   EXPECT_TRUE( db.called.isEmpty() );
}

TEST_F( RunImportSaveTest, ACallersTransactionIsJoinedAndLeftToTheCaller )
{
   db.txnActive = true;

   EXPECT_TRUE( write().isEmpty() );
   EXPECT_TRUE( db.txn.isEmpty() ) << "no begin and no commit in a joined transaction";

   db.called.clear();
   db.fail( "new_rawData" );
   triples             = sampleTriples();
   const QString error = write();
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_FALSE( error.contains( US_RunImportSave::previousKeptMessage ) ) << "the owner rolls back and reports";
   EXPECT_TRUE( db.txn.isEmpty() );
   EXPECT_FALSE( db.called.contains( "delete_experiment" ) );
}

TEST_F( RunImportSaveTest, WriteRawDataToDBTakesTheAtomicPathOnAnAtomicServer )
{
   US_Experiment experiment = sampleExperiment();

   const QString error = US_ConvertIO::writeRawDataToDB( experiment, triples, "/runs/inject/", &db );

   EXPECT_TRUE( error.isEmpty() ) << error.toStdString();
   EXPECT_EQ( db.called.value( 0 ), QString( "import_run_capabilities" ) );
   EXPECT_TRUE( db.called.contains( "replace_run_data_in_import" ) );
   EXPECT_FALSE( db.called.contains( "delete_rawData" ) );
   EXPECT_EQ( db.txn, ( QStringList{ "begin", "commit" } ) );
}

TEST_F( RunImportSaveTest, WriteRawDataToDBKeepsTheOldPathOnALegacyServer )
{
   ScriptedDb    legacy;
   US_Experiment experiment = sampleExperiment();
   auto          t          = sampleTriples();

   EXPECT_TRUE( US_ConvertIO::writeRawDataToDB( experiment, t, "/runs/inject/", &legacy ).isEmpty() );
   EXPECT_TRUE( legacy.called.contains( "delete_rawData" ) );
   EXPECT_FALSE( legacy.called.contains( "replace_run_data_in_import" ) );
   EXPECT_TRUE( legacy.txn.isEmpty() );
}

TEST_F( RunImportSaveTest, ScopeOpensAndEndsTheTransactionOnAnAtomicServer )
{
   {
      US_RunImportSave::Scope scope( &db );
      QString                 error;
      ASSERT_TRUE( scope.begin( error ) ) << error.toStdString();
      EXPECT_TRUE( scope.atomic() );
      EXPECT_TRUE( scope.commit( error ) );
   }
   EXPECT_EQ( db.txn, ( QStringList{ "begin", "commit" } ) );

   db.txn.clear();
   {
      US_RunImportSave::Scope scope( &db );
      QString                 error;
      ASSERT_TRUE( scope.begin( error ) );
      EXPECT_TRUE( scope.rollback( error ) );
   }
   EXPECT_EQ( db.txn, ( QStringList{ "begin", "rollback" } ) );
}

TEST_F( RunImportSaveTest, ScopeLeftOpenRollsBack )
{
   {
      US_RunImportSave::Scope scope( &db );
      QString                 error;
      ASSERT_TRUE( scope.begin( error ) );
   }
   EXPECT_EQ( db.txn, ( QStringList{ "begin", "rollback" } ) );
}

TEST_F( RunImportSaveTest, ScopeDoesNothingOnALegacyServer )
{
   ScriptedDb legacy;
   {
      US_RunImportSave::Scope scope( &legacy );
      QString                 error;
      EXPECT_TRUE( scope.begin( error ) );
      EXPECT_FALSE( scope.atomic() );
      EXPECT_TRUE( scope.commit( error ) );
      EXPECT_TRUE( scope.rollback( error ) );
   }
   EXPECT_TRUE( legacy.txn.isEmpty() );
}

TEST_F( RunImportSaveTest, ScopeReportsATransactionThatCannotStart )
{
   db.beginOK = false;
   US_RunImportSave::Scope scope( &db );
   QString                 error;
   EXPECT_FALSE( scope.begin( error ) );
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_FALSE( scope.atomic() );
}

TEST_F( RunImportSaveTest, TheRunRevisionIsReadWithGetRunRevision )
{
   db.rowsFor["get_run_revision"] << ( QStringList() << "OK" << "42" );

   const auto base = US_RunImportSave::readRunBase( &db, 11 );

   EXPECT_TRUE( base.valid );
   EXPECT_EQ( base.experimentID, 11 );
   EXPECT_EQ( base.revision, 42u );
   EXPECT_EQ( db.argsFor["get_run_revision"], ( QStringList{ "get_run_revision", "11" } ) );
}

TEST_F( RunImportSaveTest, NoRunRevisionIsReadForARefusedMissingOrUnstoredRun )
{
   for ( const QString outcome : { "NOT_FOUND", "NOT_PERMITTED" } )
   {
      ScriptedDb refused;
      refused.atomicServer();
      refused.rowsFor["get_run_revision"] << ( QStringList() << outcome << QString() );
      EXPECT_FALSE( US_RunImportSave::readRunBase( &refused, 11 ).valid ) << outcome.toStdString();
   }

   ScriptedDb missing;
   missing.atomicServer();
   missing.fail( "get_run_revision" );
   EXPECT_FALSE( US_RunImportSave::readRunBase( &missing, 11 ).valid ) << "a server without the procedure keeps today's behavior";

   EXPECT_FALSE( US_RunImportSave::readRunBase( &db, 0 ).valid );
   EXPECT_FALSE( db.called.contains( "get_run_revision" ) ) << "a new run has no revision";

   ScriptedDb legacy;
   EXPECT_FALSE( US_RunImportSave::readRunBase( &legacy, 11 ).valid );
   EXPECT_FALSE( legacy.called.contains( "get_run_revision" ) );
}

TEST_F( RunImportSaveTest, ClaimingARunPassesItsRevisionToTheReplace )
{
   db.rowsFor["get_run_revision"] << ( QStringList() << "OK" << "42" );
   const auto              base = US_RunImportSave::readRunBase( &db, 11 );

   US_RunImportSave::Scope scope( &db );
   QString                 error;
   ASSERT_TRUE( scope.begin( error ) );
   db.called.clear();

   EXPECT_TRUE( scope.claimRun( base, 11, error ) ) << error.toStdString();

   EXPECT_EQ( db.called, QStringList{ "replace_run_data_in_import" } );
   EXPECT_EQ( db.argsFor["replace_run_data_in_import"].value( 3 ), QString( "42" ) );
}

TEST_F( RunImportSaveTest, AStaleClaimIsRefusedWithAClearMessageAndWritesNothing )
{
   db.refuseReplace( "STALE_REVISION", "the run changed since it was read" );
   US_RunImportSave::RunBase base;
   base.experimentID = 11;
   base.valid        = true;
   base.revision     = 41;

   US_RunImportSave::Scope scope( &db );
   QString                 error;
   ASSERT_TRUE( scope.begin( error ) );

   EXPECT_FALSE( scope.claimRun( base, 11, error ) );

   EXPECT_TRUE( error.contains( "changed since it was read" ) ) << error.toStdString();
   EXPECT_TRUE( error.contains( "import was undone" ) ) << error.toStdString();
   EXPECT_FALSE( db.called.contains( "new_rawData" ) );
   EXPECT_TRUE( scope.rollback( error ) );
   EXPECT_EQ( db.txn, ( QStringList{ "begin", "rollback" } ) );
}

TEST_F( RunImportSaveTest, ClaimingDoesNothingWithoutAnAtomicScopeAValidRevisionOrTheSameRun )
{
   US_RunImportSave::RunBase base;
   base.experimentID = 11;
   base.valid        = true;
   base.revision     = 41;
   QString                 error;

   ScriptedDb              legacy;
   US_RunImportSave::Scope legacyScope( &legacy );
   ASSERT_TRUE( legacyScope.begin( error ) );
   EXPECT_TRUE( legacyScope.claimRun( base, 11, error ) );
   EXPECT_TRUE( legacy.called.contains( "replace_run_data_in_import" ) == false );

   US_RunImportSave::Scope scope( &db );
   ASSERT_TRUE( scope.begin( error ) );
   db.called.clear();
   EXPECT_TRUE( scope.claimRun( US_RunImportSave::RunBase(), 11, error ) ) << "no revision was read";
   EXPECT_TRUE( scope.claimRun( base, 12, error ) ) << "the revision belongs to another run";
   EXPECT_TRUE( scope.claimRun( base, 0, error ) ) << "a new run";
   EXPECT_TRUE( db.called.isEmpty() );
}

TEST_F( RunImportSaveTest, AStaleRevisionMessageSaysTheRunChangedAndWhatToDo )
{
   US_RunImportSave::ReplaceResult result;
   result.outcome     = "STALE_REVISION";
   const QString text = US_RunImportSave::messageForResult( result );
   EXPECT_TRUE( text.contains( "changed since it was read" ) ) << text.toStdString();
   EXPECT_TRUE( text.contains( "Load the run again" ) ) << text.toStdString();
}

TEST_F( RunImportSaveTest, TheExperimentsProjectIsSavedThroughTheInImportEntryInTheImportsTransaction )
{
   db.txnActive = true;
   db.rowsFor["project_save_capabilities"] << ( QStringList() << "OK" << "save_project" << "1" )
                                           << ( QStringList() << "OK" << "save_project_in_import" << "1" );
   db.rowsFor["save_project_in_import"] << ( QStringList() << "SAVED" << "31" << "aaaaaaaa-1111-2222-3333-444444444444" << "4" );
   db.fail( "get_projectID_from_GUID", IUS_DB2::NOROWS );
   db.fail( "get_experiment_info_by_runID", IUS_DB2::NOROWS );

   US_Experiment experiment       = sampleExperiment();
   experiment.project.projectGUID = "aaaaaaaa-1111-2222-3333-444444444444";
   experiment.project.projectDesc = "Project";
   experiment.expID               = 0;
   QVector<SP_SPEEDPROFILE> steps;

   experiment.saveToDB_auto( false, &db, steps, 3 );

   EXPECT_TRUE( db.called.contains( "save_project_in_import" ) );
   EXPECT_FALSE( db.called.contains( "save_project" ) );
   EXPECT_FALSE( db.called.contains( "new_project2" ) );
   EXPECT_EQ( experiment.project.projectID, 31 );
}

TEST_F( RunImportSaveTest, TheExperimentsProjectKeepsTheLegacyWriterOutsideATransaction )
{
   db.rowsFor["project_save_capabilities"] << ( QStringList() << "OK" << "save_project" << "1" )
                                           << ( QStringList() << "OK" << "save_project_in_import" << "1" );
   db.fail( "get_projectID_from_GUID", IUS_DB2::NOROWS );
   db.fail( "get_experiment_info_by_runID", IUS_DB2::NOROWS );

   US_Experiment experiment       = sampleExperiment();
   experiment.project.projectGUID = "aaaaaaaa-1111-2222-3333-444444444444";
   experiment.expID               = 0;
   QVector<SP_SPEEDPROFILE> steps;

   experiment.saveToDB_auto( false, &db, steps, 3 );

   EXPECT_TRUE( db.called.contains( "new_project2" ) );
   EXPECT_FALSE( db.called.contains( "save_project_in_import" ) );
}
