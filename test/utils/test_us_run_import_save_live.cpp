//! \file test_us_run_import_save_live.cpp
// The atomic run import against a scratch database.
// The environment is described in support/scratch_db_fixture.h.

#include <gtest/gtest.h>

#include "support/scratch_db_fixture.h"

#include "us_analyte.h"
#include "us_buffer.h"
#include "us_convert.h"
#include "us_convertio.h"
#include "us_db2.h"
#include "us_experiment.h"
#include "us_project_save.h"
#include "us_run_import_save.h"
#include "us_settings.h"
#include "us_solution.h"
#include "us_util.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QProcess>
#include <QTemporaryDir>
#include <QUuid>

namespace
{
#ifndef NO_DB
const QString kPersonGuid = "00000000-0000-4000-8000-000000000002";
const QString kPersonPw   = "analyst-pw";
const QString kSolution   = "12121212-0000-4000-8000-000000000001";
const QString kBuffer     = "bbbbbbbb-1111-2222-3333-444444444444";
const QString kAnalyte    = "cccccccc-1111-2222-3333-444444444444";
const int     kRun        = 10;

// A project, buffer and analyte no stored record holds, for a solution an import adds.
const QString kNewProject = "56565656-0000-4000-8000-000000000001";
const QString kNewBuffer  = "56565656-0000-4000-8000-000000000002";
const QString kNewAnalyte = "56565656-0000-4000-8000-000000000003";
const QString kNewSol     = "56565656-0000-4000-8000-000000000004";

class UsRunImportSaveLive : public ScratchDbFixture
{
   protected:
      QString prefix() const override
      {
         return "us3_ri_";
      }

      void seed() override
      {
         // Run 10 as an earlier import and analysis left it: two triples with edits, a model with noise,
         // modelrecs, a report, a cell and a solution link. Run 11 must never change.
         ASSERT_TRUE( run(
            dbName,
            "SET FOREIGN_KEY_CHECKS = 0;"
            "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, "
            "userNamePAM ) "
            "VALUES ( 2, '" +
               kPersonGuid + "', 'a', 'b', 'a@example.org', MD5( '" + kPersonPw +
               "' ), 1, 2, 'NONE', 'a' );"
               "INSERT INTO buffer ( bufferID, bufferGUID, description, pH ) VALUES ( 1, '" +
               kBuffer +
               "', 'buf', 7.0 );"
               "INSERT INTO bufferPerson ( bufferID, personID, private ) VALUES ( 1, 2, 0 );"
               "INSERT INTO analyte ( analyteID, analyteGUID, description, vbar ) VALUES ( 1, '" +
               kAnalyte +
               "', 'A', 0.73 );"
               "INSERT INTO analytePerson ( analyteID, personID ) VALUES ( 1, 2 );"
               "INSERT INTO channel ( channelID, channelGUID ) VALUES ( 1, '00000000-0000-4000-8000-000000110001' );"
               "INSERT INTO solution ( solutionID, solutionGUID, description ) VALUES ( 1, '" +
               kSolution +
               "', 's1' );"
               "INSERT INTO solutionPerson ( solutionID, personID ) VALUES ( 1, 2 );"
               "INSERT INTO experiment ( experimentID, runID, instrumentID, dateBegin, label ) VALUES "
               "( 10, 'run-ten', 1, '2026-01-01', 'old label' ), ( 11, 'run-eleven', 1, '2026-01-02', 'other' );"
               "INSERT INTO experimentPerson ( experimentID, personID ) VALUES ( 10, 2 ), ( 11, 2 );"
               "INSERT INTO rawData ( rawDataID, rawDataGUID, label, filename, data, experimentID, solutionID, channelID ) VALUES "
               "( 101, '00000000-0000-4000-8000-0000000a0101', 'old', 'run-ten.RA.1.A.280.auc', 'AAAA', 10, 1, 1 ),"
               "( 102, '00000000-0000-4000-8000-0000000a0102', 'old', 'run-ten.RA.1.B.280.auc', 'BBBB', 10, 1, 1 ),"
               "( 111, '00000000-0000-4000-8000-0000000a0111', 'other', 'run-eleven.RA.1.A.280.auc', 'CCCC', 11, 1, 1 );"
               "INSERT INTO editedData ( editedDataID, rawDataID, editGUID, label, data, filename ) VALUES "
               "( 201, 101, '00000000-0000-4000-8000-0000000b0201', 'e', 'EEEE', 'e201.xml' ),"
               "( 202, 102, '00000000-0000-4000-8000-0000000b0202', 'e', 'FFFF', 'e202.xml' ),"
               "( 211, 111, '00000000-0000-4000-8000-0000000b0211', 'e', 'GGGG', 'e211.xml' );"
               "INSERT INTO model ( modelID, editedDataID, modelGUID, description, xml ) VALUES "
               "( 301, 201, '00000000-0000-4000-8000-0000000c0301', 'm', '<m/>' );"
               "INSERT INTO modelPerson ( modelID, personID ) VALUES ( 301, 2 );"
               "INSERT INTO noise ( noiseID, noiseGUID, editedDataID, modelID, xml ) VALUES "
               "( 401, '00000000-0000-4000-8000-0000000d0401', 201, 301, '<n/>' );"
               "INSERT INTO pcsa_modelrecs ( mrecsID, editedDataID, modelID, mrecsGUID, description ) VALUES "
               "( 501, 201, 301, '00000000-0000-4000-8000-0000000e0501', 'r' );"
               "INSERT INTO report ( reportID, reportGUID, experimentID, runID, title ) VALUES "
               "( 601, '00000000-0000-4000-8000-0000000f0601', 10, 'run-ten', 't' );"
               "INSERT INTO cell ( cellID, cellGUID, name, holeNumber, experimentID ) VALUES "
               "( 801, '00000000-0000-4000-8000-000000100801', '1', 0, 10 );"
               "INSERT INTO experimentSolutionChannel ( experimentID, solutionID, channelID ) VALUES ( 10, 1, 1 ), ( 11, 1, 1 "
               ");" ) );
      }

      void connect() override
      {
         QString error;
         ASSERT_TRUE( db.connectAuthenticated( host, dbName, "root", rootPw, kPersonGuid, kPersonPw, error ) )
            << error.toStdString();
         US_Settings::set_us_inv_ID( 2 );

         ASSERT_TRUE( dir.isValid() );
         for ( const QString& name : { "run-ten.RA.1.A.280.auc", "run-ten.RA.1.B.280.auc" } )
         {
            QFile file( dir.path() + "/" + name );
            ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
            file.write( ( "NEWDATA-" + name ).toUtf8() );
         }
      }

      //! Row counts under run 10 and a digest of its blobs and edits: equal before and after means nothing changed.
      QString runState( int exp = kRun )
      {
         const QString e    = QString::number( exp );
         const QString raw  = "SELECT rawDataID FROM rawData WHERE experimentID = " + e;
         const QString edit = "SELECT editedDataID FROM editedData WHERE rawDataID IN (" + raw + ")";
         QStringList   parts;
         for ( const QString& sql : { "SELECT COUNT(*) FROM experiment WHERE experimentID = " + e,
                                      "SELECT COUNT(*) FROM rawData WHERE experimentID = " + e,
                                      "SELECT COUNT(*) FROM editedData WHERE editedDataID IN (" + edit + ")",
                                      "SELECT COUNT(*) FROM model WHERE editedDataID IN (" + edit + ")",
                                      "SELECT COUNT(*) FROM noise WHERE editedDataID IN (" + edit + ")",
                                      "SELECT COUNT(*) FROM pcsa_modelrecs WHERE editedDataID IN (" + edit + ")",
                                      "SELECT COUNT(*) FROM report WHERE experimentID = " + e,
                                      "SELECT COUNT(*) FROM cell WHERE experimentID = " + e,
                                      "SELECT COUNT(*) FROM experimentSolutionChannel WHERE experimentID = " + e,
                                      "SELECT COALESCE( MD5( GROUP_CONCAT( MD5( data ) ORDER BY rawDataID ) ), '-' ) FROM rawData "
                                      "WHERE experimentID = " +
                                         e,
                                      "SELECT label FROM experiment WHERE experimentID = " + e } )
         {
            parts << scalar( sql );
         }
         return parts.join( "|" );
      }

      US_Experiment experiment()
      {
         US_Experiment e;
         e.clear();
         e.expID    = kRun;
         e.invID    = 2;
         e.runID    = "run-ten";
         e.label    = "new label";
         e.comments = "";
         return e;
      }

      QList<US_Convert::TripleInfo> triples( const QStringList& files, const QString& solutionGuid = kSolution )
      {
         QList<US_Convert::TripleInfo> list;
         int                           n = 0;
         for ( const QString& file : files )
         {
            US_Convert::TripleInfo t;
            t.clear();
            t.tripleID              = 0;
            t.tripleDesc            = "1 / " + QString( QChar( 'A' + n ) ) + " / 280";
            t.tripleFilename        = file;
            t.excluded              = false;
            t.centerpiece           = 1;
            t.solution.solutionGUID = solutionGuid;
            US_Util::uuid_parse( QString( "77777777-7777-4777-8777-77777777770%1" ).arg( n ).toLatin1().constData(),
                                 (unsigned char*) t.tripleGUID );
            list << t;
            ++n;
         }
         return list;
      }

      //! The experiment's project, and a solution with a buffer and an analyte the database does not hold.
      US_Project newProject()
      {
         US_Project p;
         p.projectGUID = kNewProject;
         p.projectDesc = "Imported project";
         p.status      = "submitted";
         return p;
      }

      QList<US_Convert::TripleInfo> triplesWithNewConstituents( const QStringList& files )
      {
         auto list = triples( files, kNewSol );
         for ( auto& triple : list )
         {
            triple.solution.solutionDesc       = "Imported";
            triple.solution.buffer.GUID        = kNewBuffer;
            triple.solution.buffer.description = "Imported buffer";
            triple.solution.buffer.pH          = 7.4;
            US_BufferComponent component;
            component.componentID = "1";
            component.name        = "Tris";
            component.unit        = "mM";
            component.range       = "0-1000 mM";
            triple.solution.buffer.component << component;
            triple.solution.buffer.componentIDs << "1";
            triple.solution.buffer.concentration << 20.0;
            US_Solution::AnalyteInfo info;
            info.analyte.analyteGUID = kNewAnalyte;
            info.analyte.description = "Imported analyte";
            info.analyte.type        = US_Analyte::PROTEIN;
            info.analyte.sequence    = "ACDEFGHIK";
            info.analyte.vbar20      = 0.72;
            info.analyte.mw          = 14300.5;
            info.amount              = 1.0;
            triple.solution.analyteInfo << info;
         }
         return list;
      }

      //! How many of the import's new project, buffer, analyte and solution the database holds.
      QString newRecordCounts()
      {
         return scalar( "SELECT CONCAT_WS( '|', "
                        "( SELECT COUNT(*) FROM project WHERE projectGUID = '" +
                        kNewProject +
                        "' ), "
                        "( SELECT COUNT(*) FROM buffer WHERE bufferGUID = '" +
                        kNewBuffer +
                        "' ), "
                        "( SELECT COUNT(*) FROM analyte WHERE analyteGUID = '" +
                        kNewAnalyte +
                        "' ), "
                        "( SELECT COUNT(*) FROM solution WHERE solutionGUID = '" +
                        kNewSol + "' ) )" );
      }

      //! The atomic saves the in-import entries recorded.
      QString atomicRecords()
      {
         return scalar( "SELECT COALESCE( GROUP_CONCAT( kind ORDER BY kind ), '-' ) FROM operationRecord "
                        "WHERE kind IN ( 'project.save', 'buffer.save', 'analyte.save', 'solution.save' )" );
      }

      QString dirPath() const
      {
         return dir.path() + "/";
      }

      QTemporaryDir dir;
};

TEST_F( UsRunImportSaveLive, TheServerOffersTheAtomicImport )
{
   EXPECT_EQ( US_RunImportSave::chooseMode( &db ), US_RunImportSave::Atomic );
}

TEST_F( UsRunImportSaveLive, AReImportReplacesTheRunAndKeepsItsIdentity )
{
   const QString otherRun = runState( 11 );
   auto          exp      = experiment();
   auto          t        = triples( { "run-ten.RA.1.A.280.auc", "run-ten.RA.1.B.280.auc" } );

   const QString error = US_ConvertIO::writeRawDataToDB( exp, t, dirPath(), &db );

   ASSERT_TRUE( error.isEmpty() ) << error.toStdString();
   EXPECT_FALSE( db.transactionActive() );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM experiment WHERE experimentID = 10 AND runID = 'run-ten'" ), QString( "1" ) );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM rawData WHERE experimentID = 10" ), QString( "2" ) );
   EXPECT_EQ(
      scalar( "SELECT COUNT(*) FROM editedData WHERE rawDataID IN ( SELECT rawDataID FROM rawData WHERE experimentID = 10 )" ),
      QString( "0" ) );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM model WHERE modelID = 301" ), QString( "0" ) );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM noise WHERE noiseID = 401" ), QString( "0" ) );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM pcsa_modelrecs WHERE mrecsID = 501" ), QString( "0" ) );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM report WHERE reportID = 601" ), QString( "0" ) );
   EXPECT_EQ( scalar( "SELECT data FROM rawData WHERE experimentID = 10 AND filename LIKE '%.A.280.auc'" ),
              QString( "NEWDATA-run-ten.RA.1.A.280.auc" ) );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM cell WHERE experimentID = 10" ), QString( "2" ) );
   EXPECT_EQ( runState( 11 ), otherRun );
}

TEST_F( UsRunImportSaveLive, AReplaceAfterReadingTheExperimentInTheTransactionSucceeds )
{
   const auto base = US_RunImportSave::readRunBase( &db, kRun );
   ASSERT_TRUE( base.valid );

   US_RunImportSave::Scope scope( &db );
   QString                 error;
   ASSERT_TRUE( scope.begin( error ) ) << error.toStdString();
   ASSERT_TRUE( scope.claimRun( base, kRun, error ) ) << error.toStdString();
   // get_experiment_info reads timestamp2UTC; the replace after it takes a savepoint
   QStringList q;
   q << "get_experiment_info" << QString::number( kRun );
   db.query( q );
   ASSERT_EQ( db.lastErrno(), int( IUS_DB2::OK ) );
   while ( db.next() )
   {
   }
   EXPECT_TRUE( US_RunImportSave::replaceRunData( &db, kRun ).replaced() );
   ASSERT_TRUE( scope.rollback( error ) ) << error.toStdString();
}

TEST_F( UsRunImportSaveLive, AFailureMidwayKeepsThePreviousRunReadable )
{
   const QString before = runState();
   auto          exp    = experiment();
   // The second file does not exist, so the first triple is already written when the import fails
   auto          t      = triples( { "run-ten.RA.1.A.280.auc", "missing.auc" } );

   const QString error = US_ConvertIO::writeRawDataToDB( exp, t, dirPath(), &db );

   EXPECT_FALSE( error.isEmpty() );
   EXPECT_TRUE( error.contains( "missing.auc" ) ) << error.toStdString();
   EXPECT_TRUE( error.contains( US_RunImportSave::previousKeptMessage ) ) << error.toStdString();
   EXPECT_FALSE( db.transactionActive() );
   EXPECT_EQ( runState(), before ) << "raw data, edits, models, noise, reports, cells and links are as before";

   // The run is still readable through the program's own procedures
   db.query( QStringList{ "get_rawData", "101" } );
   EXPECT_EQ( db.lastErrno(), (int) IUS_DB2::OK ) << db.lastError().toStdString();
   ASSERT_TRUE( db.next() );
   EXPECT_EQ( db.value( 0 ).toString(), QString( "00000000-0000-4000-8000-0000000a0101" ) );
   EXPECT_EQ( scalar( "SELECT data FROM rawData WHERE rawDataID = 101" ), QString( "AAAA" ) );
   EXPECT_EQ( scalar( "SELECT xml FROM model WHERE modelID = 301" ), QString( "<m/>" ) );
}

TEST_F( UsRunImportSaveLive, ADatabaseErrorInTheLastStepKeepsThePreviousRun )
{
   // The server fails the cell insert of the second triple, after both raw rows and blobs are stored
   ASSERT_TRUE(
      run( dbName,
           "CREATE TABLE ri_count ( n INT ) ENGINE = MyISAM;\n"
           "INSERT INTO ri_count VALUES ( 0 );\n"
           "DELIMITER $$\n"
           "CREATE TRIGGER ri_fail BEFORE INSERT ON cell FOR EACH ROW BEGIN "
           "UPDATE ri_count SET n = n + 1; "
           "IF ( SELECT n FROM ri_count ) >= 2 THEN SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = 'injected cell failure'; END IF; "
           "END$$\n"
           "DELIMITER ;\n" ) );
   const QString before = runState();
   auto          exp    = experiment();
   auto          t      = triples( { "run-ten.RA.1.A.280.auc", "run-ten.RA.1.B.280.auc" } );

   const QString error = US_ConvertIO::writeRawDataToDB( exp, t, dirPath(), &db );

   EXPECT_FALSE( error.isEmpty() );
   EXPECT_TRUE( error.contains( "injected cell failure" ) ) << error.toStdString();
   EXPECT_EQ( runState(), before );
}

TEST_F( UsRunImportSaveLive, ASolutionSavedForTheImportIsRolledBackWithIt )
{
   const QString newSolution = "34343434-0000-4000-8000-000000000009";
   const QString before      = runState();
   auto          exp         = experiment();
   auto          t           = triples( { "run-ten.RA.1.A.280.auc", "missing.auc" }, newSolution );
   for ( auto& triple : t )
   {
      triple.solution.solutionDesc = "Imported";
      triple.solution.buffer.GUID  = kBuffer;
      US_Solution::AnalyteInfo info;
      info.analyte.analyteGUID = kAnalyte;
      info.amount              = 1.0;
      triple.solution.analyteInfo << info;
   }

   EXPECT_FALSE( US_ConvertIO::writeRawDataToDB( exp, t, dirPath(), &db ).isEmpty() );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM solution WHERE solutionGUID = '" + newSolution + "'" ), QString( "0" ) )
      << "rolled back";
   EXPECT_EQ( runState(), before );

   // Without the failure the solution is stored in the same transaction as the run
   auto good = triples( { "run-ten.RA.1.A.280.auc", "run-ten.RA.1.B.280.auc" }, newSolution );
   for ( auto& triple : good )
   {
      triple.solution.solutionDesc = "Imported";
      triple.solution.buffer.GUID  = kBuffer;
      US_Solution::AnalyteInfo info;
      info.analyte.analyteGUID = kAnalyte;
      info.amount              = 1.0;
      triple.solution.analyteInfo << info;
   }
   const QString error = US_ConvertIO::writeRawDataToDB( exp, good, dirPath(), &db );
   ASSERT_TRUE( error.isEmpty() ) << error.toStdString();
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM solution WHERE solutionGUID = '" + newSolution + "'" ), QString( "1" ) );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM rawData WHERE experimentID = 10 AND solutionID = ( SELECT solutionID FROM solution "
                      "WHERE solutionGUID = '" +
                      newSolution + "' )" ),
              QString( "2" ) );
}

TEST_F( UsRunImportSaveLive, TheScopeUndoesTheExperimentChangeWithAFailedImport )
{
   const QString           before = runState();
   auto                    exp    = experiment();
   auto                    t      = triples( { "run-ten.RA.1.A.280.auc", "missing.auc" } );

   US_RunImportSave::Scope scope( &db );
   QString                 error;
   ASSERT_TRUE( scope.begin( error ) ) << error.toStdString();
   ASSERT_TRUE( scope.atomic() );
   db.rawQuery( "UPDATE experiment SET label = 'changed by the import' WHERE experimentID = 10" ); // stands for the experiment save
   const QString written = US_ConvertIO::writeRawDataToDB( exp, t, dirPath(), &db );
   EXPECT_FALSE( written.isEmpty() );
   EXPECT_TRUE( db.transactionActive() ) << "the scope owns the transaction";
   ASSERT_TRUE( scope.rollback( error ) ) << error.toStdString();

   EXPECT_EQ( runState(), before ) << "including the experiment label";
}

TEST_F( UsRunImportSaveLive, ANewProjectBufferAndAnalyteAreRolledBackWithAFailedImport )
{
   const QString           before = runState();
   const QString           none   = newRecordCounts();
   auto                    exp    = experiment();
   auto                    t      = triplesWithNewConstituents( { "run-ten.RA.1.A.280.auc", "missing.auc" } );

   US_RunImportSave::Scope scope( &db );
   QString                 error;
   ASSERT_TRUE( scope.begin( error ) ) << error.toStdString();
   US_Project project = newProject();
   ASSERT_EQ( US_ProjectSave::saveForImport( &db, project, 2, &error ), (int) IUS_DB2::OK ) << error.toStdString();
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM project WHERE projectGUID = '" + kNewProject + "'" ), QString( "1" ) )
      << "visible inside the transaction";

   const QString written = US_ConvertIO::writeRawDataToDB( exp, t, dirPath(), &db );
   EXPECT_FALSE( written.isEmpty() );
   EXPECT_TRUE( db.transactionActive() );
   EXPECT_EQ( newRecordCounts(), QString( "1|1|1|1" ) ) << "the new constituents were written before the failure";
   ASSERT_TRUE( scope.rollback( error ) ) << error.toStdString();

   EXPECT_EQ( newRecordCounts(), none );
   EXPECT_EQ( atomicRecords(), QString( "-" ) ) << "the operation records are undone with them";
   EXPECT_EQ( runState(), before );
}

TEST_F( UsRunImportSaveLive, ANewProjectBufferAndAnalyteAreStoredThroughTheInImportEntriesWithASuccessfulImport )
{
   auto                    exp = experiment();
   auto                    t   = triplesWithNewConstituents( { "run-ten.RA.1.A.280.auc", "run-ten.RA.1.B.280.auc" } );

   US_RunImportSave::Scope scope( &db );
   QString                 error;
   ASSERT_TRUE( scope.begin( error ) ) << error.toStdString();
   US_Project project = newProject();
   ASSERT_EQ( US_ProjectSave::saveForImport( &db, project, 2, &error ), (int) IUS_DB2::OK ) << error.toStdString();
   const QString written = US_ConvertIO::writeRawDataToDB( exp, t, dirPath(), &db );
   ASSERT_TRUE( written.isEmpty() ) << written.toStdString();
   ASSERT_TRUE( scope.commit( error ) ) << error.toStdString();

   EXPECT_FALSE( db.transactionActive() );
   EXPECT_EQ( newRecordCounts(), QString( "1|1|1|1" ) );
   EXPECT_EQ( atomicRecords(), QString( "analyte.save,buffer.save,project.save,solution.save" ) )
      << "each went through its in-import entry";
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM projectPerson WHERE personID = 2 AND projectID = ( SELECT projectID FROM project WHERE "
                      "projectGUID = '" +
                      kNewProject + "' )" ),
              QString( "1" ) );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM solutionBuffer WHERE bufferID = ( SELECT bufferID FROM buffer WHERE bufferGUID = '" +
                      kNewBuffer + "' )" ),
              QString( "1" ) );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM rawData WHERE experimentID = 10" ), QString( "2" ) );
}

TEST_F( UsRunImportSaveLive, AServerWithoutTheInImportEntriesStillSavesTheNewRecordsInTheImportsTransaction )
{
   ASSERT_TRUE(
      run( dbName,
           "DROP PROCEDURE save_project_in_import; DROP PROCEDURE save_buffer_in_import; DROP PROCEDURE save_analyte_in_import; "
           "DROP PROCEDURE project_save_capabilities; DROP PROCEDURE buffer_save_capabilities; DROP PROCEDURE "
           "analyte_save_capabilities" ) );
   const QString           before = runState();
   const QString           none   = newRecordCounts();
   auto                    exp    = experiment();
   auto                    t      = triplesWithNewConstituents( { "run-ten.RA.1.A.280.auc", "missing.auc" } );

   US_RunImportSave::Scope scope( &db );
   QString                 error;
   ASSERT_TRUE( scope.begin( error ) ) << error.toStdString();
   US_Project project = newProject();
   ASSERT_EQ( US_ProjectSave::saveForImport( &db, project, 2, &error ), (int) IUS_DB2::OK ) << error.toStdString();
   EXPECT_FALSE( US_ConvertIO::writeRawDataToDB( exp, t, dirPath(), &db ).isEmpty() );
   ASSERT_TRUE( scope.rollback( error ) ) << error.toStdString();

   EXPECT_EQ( newRecordCounts(), none ) << "the legacy writers joined the transaction";
   EXPECT_EQ( runState(), before );
}

TEST_F( UsRunImportSaveLive, AReImportWithTheCurrentRevisionSucceeds )
{
   const auto base = US_RunImportSave::readRunBase( &db, kRun );
   ASSERT_TRUE( base.valid );
   EXPECT_GT( base.revision, 0u );

   auto                    exp = experiment();
   auto                    t   = triples( { "run-ten.RA.1.A.280.auc", "run-ten.RA.1.B.280.auc" } );

   US_RunImportSave::Scope scope( &db );
   QString                 error;
   ASSERT_TRUE( scope.begin( error ) ) << error.toStdString();
   ASSERT_TRUE( scope.claimRun( base, kRun, error ) ) << error.toStdString();
   // The experiment save moves the revision, so the replace after it cannot compare the one that was read
   db.rawQuery( "UPDATE experiment SET label = 'changed by the import' WHERE experimentID = 10" );
   EXPECT_EQ( US_RunImportSave::replaceRunData( &db, kRun, qlonglong( base.revision ) ).outcome, QString( "STALE_REVISION" ) );
   const QString written = US_ConvertIO::writeRawDataToDB( exp, t, dirPath(), &db );
   ASSERT_TRUE( written.isEmpty() ) << written.toStdString();
   ASSERT_TRUE( scope.commit( error ) ) << error.toStdString();

   EXPECT_EQ( scalar( "SELECT label FROM experiment WHERE experimentID = 10" ), QString( "changed by the import" ) );
   EXPECT_EQ( scalar( "SELECT data FROM rawData WHERE experimentID = 10 AND filename LIKE '%.A.280.auc'" ),
              QString( "NEWDATA-run-ten.RA.1.A.280.auc" ) );
   EXPECT_GT( US_RunImportSave::readRunBase( &db, kRun ).revision, base.revision );
}

TEST_F( UsRunImportSaveLive, AReImportOfARunAnotherSessionChangedIsRefusedAndLeavesThePreviousRunIntact )
{
   const auto base = US_RunImportSave::readRunBase( &db, kRun );
   ASSERT_TRUE( base.valid );

   // A second session re-imports or edits the run after this one read it
   ASSERT_TRUE( run( dbName, "UPDATE experiment SET label = 'second session' WHERE experimentID = 10" ) );
   const QString           before = runState();
   auto                    exp    = experiment();
   auto                    t      = triplesWithNewConstituents( { "run-ten.RA.1.A.280.auc", "run-ten.RA.1.B.280.auc" } );
   const QString           none   = newRecordCounts();

   US_RunImportSave::Scope scope( &db );
   QString                 error;
   ASSERT_TRUE( scope.begin( error ) ) << error.toStdString();
   EXPECT_FALSE( scope.claimRun( base, kRun, error ) );
   EXPECT_TRUE( error.contains( "changed since it was read" ) ) << error.toStdString();
   EXPECT_TRUE( error.contains( US_RunImportSave::previousKeptMessage ) ) << error.toStdString();
   ASSERT_TRUE( scope.rollback( error ) ) << error.toStdString();

   EXPECT_EQ( runState(), before ) << "raw data, edits, models, noise, reports, cells and links are as before";
   EXPECT_EQ( scalar( "SELECT label FROM experiment WHERE experimentID = 10" ), QString( "second session" ) );
   EXPECT_EQ( newRecordCounts(), none );

   // Read again, the same import is accepted
   const auto fresh = US_RunImportSave::readRunBase( &db, kRun );
   ASSERT_TRUE( scope.begin( error ) ) << error.toStdString();
   EXPECT_TRUE( scope.claimRun( fresh, kRun, error ) ) << error.toStdString();
   ASSERT_TRUE( scope.rollback( error ) );
}

TEST_F( UsRunImportSaveLive, AServerWithoutGetRunRevisionImportsWithoutARevision )
{
   ASSERT_TRUE( run( dbName, "DROP PROCEDURE get_run_revision" ) );
   EXPECT_FALSE( US_RunImportSave::readRunBase( &db, kRun ).valid );

   auto exp = experiment();
   auto t   = triples( { "run-ten.RA.1.A.280.auc", "run-ten.RA.1.B.280.auc" } );
   EXPECT_TRUE( US_ConvertIO::writeRawDataToDB( exp, t, dirPath(), &db ).isEmpty() );
}

TEST_F( UsRunImportSaveLive, AServerWithoutTheProceduresKeepsTheOldBehavior )
{
   // A nonatomic import: a failure after the first triple leaves the run without its data
   // No modelrec is stored, as the program cannot find one
   ASSERT_TRUE( run(
      dbName, "DELETE FROM pcsa_modelrecs; DROP PROCEDURE import_run_capabilities; DROP PROCEDURE replace_run_data_in_import" ) );
   EXPECT_EQ( US_RunImportSave::chooseMode( &db ), US_RunImportSave::Legacy );

   auto          exp   = experiment();
   auto          t     = triples( { "run-ten.RA.1.A.280.auc", "missing.auc" } );
   const QString error = US_ConvertIO::writeRawDataToDB( exp, t, dirPath(), &db );
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM experiment WHERE experimentID = 10" ), QString( "0" ) )
      << "the old path deletes the run: " << error.toStdString();
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM model WHERE modelID = 301" ), QString( "0" ) );
}
#endif
} // namespace
