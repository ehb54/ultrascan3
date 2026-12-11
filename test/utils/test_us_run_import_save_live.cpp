//! \file test_us_run_import_save_live.cpp
// The atomic run import through the real US_DB2 builder, against a scratch database.
//
// It needs a MariaDB server with TLS and the us3_sql checkout that holds replace_run_data_in_import; it skips without them.
//   US3_TEST_DB_HOST           host:port
//   US3_TEST_DB_ROOT_PASSWORD  root password; root creates and drops a uniquely named scratch database
//   US3_TEST_SQL_DIR           the us3_sql directory (us3.sql, us3_procedures.sql, ...)
//   US3_TEST_MYSQL             the mysql client command (default: mysql)

#include <gtest/gtest.h>

#include "us_convert.h"
#include "us_convertio.h"
#include "us_db2.h"
#include "us_experiment.h"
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

class UsRunImportSaveLive : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         host   = qEnvironmentVariable( "US3_TEST_DB_HOST" );
         rootPw = qEnvironmentVariable( "US3_TEST_DB_ROOT_PASSWORD" );
         sqlDir = qEnvironmentVariable( "US3_TEST_SQL_DIR" );
         mysql  = qEnvironmentVariable( "US3_TEST_MYSQL", "mysql" );
         if ( host.isEmpty() || rootPw.isEmpty() || sqlDir.isEmpty() )
         {
            GTEST_SKIP() << "US3_TEST_DB_HOST, US3_TEST_DB_ROOT_PASSWORD and US3_TEST_SQL_DIR not set";
         }

         dbName = "us3_ri_" + QUuid::createUuid().toString( QUuid::Id128 ).left( 12 );
         ASSERT_TRUE( run( "", "CREATE DATABASE `" + dbName + "`" ) );
         created = true;
         ASSERT_TRUE( load( "us3.sql", "SET FOREIGN_KEY_CHECKS=0" ) );
         ASSERT_TRUE( load( "us3_procedures.sql" ) );
         ASSERT_TRUE( load( "us3_counter_reset.sql" ) );
         ASSERT_TRUE( load( "us3_row_version_triggers.sql" ) );

         // Run 10 as an earlier import and analysis left it: two triples with edits, a model with noise,
         // modelrecs, a report, a cell and a solution link. Run 11 must never change.
         ASSERT_TRUE( run( dbName,
            "SET FOREIGN_KEY_CHECKS = 0;"
            "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, userNamePAM ) "
            "VALUES ( 2, '" + kPersonGuid + "', 'a', 'b', 'a@example.org', MD5( '" + kPersonPw + "' ), 1, 2, 'NONE', 'a' );"
            "INSERT INTO buffer ( bufferID, bufferGUID, description, pH ) VALUES ( 1, '" + kBuffer + "', 'buf', 7.0 );"
            "INSERT INTO bufferPerson ( bufferID, personID, private ) VALUES ( 1, 2, 0 );"
            "INSERT INTO analyte ( analyteID, analyteGUID, description, vbar ) VALUES ( 1, '" + kAnalyte + "', 'A', 0.73 );"
            "INSERT INTO analytePerson ( analyteID, personID ) VALUES ( 1, 2 );"
            "INSERT INTO channel ( channelID, channelGUID ) VALUES ( 1, '00000000-0000-4000-8000-000000110001' );"
            "INSERT INTO solution ( solutionID, solutionGUID, description ) VALUES ( 1, '" + kSolution + "', 's1' );"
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
            "INSERT INTO experimentSolutionChannel ( experimentID, solutionID, channelID ) VALUES ( 10, 1, 1 ), ( 11, 1, 1 );" ) );

         QString error;
         ASSERT_TRUE( db.connectAuthenticated( host, dbName, "root", rootPw, kPersonGuid, kPersonPw, error ) ) << error.toStdString();
         US_Settings::set_us_inv_ID( 2 );

         ASSERT_TRUE( dir.isValid() );
         for ( const QString& name : { "run-ten.RA.1.A.280.auc", "run-ten.RA.1.B.280.auc" } )
         {
            QFile file( dir.path() + "/" + name );
            ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
            file.write( ( "NEWDATA-" + name ).toUtf8() );
         }
      }

      void TearDown() override
      {
         if ( created )
         {
            run( "", "DROP DATABASE IF EXISTS `" + dbName + "`" );
         }
      }

      bool run( const QString& database, const QString& sql )
      {
         QStringList   args    = mysql.split( ' ', Qt::SkipEmptyParts );
         const QString program = args.takeFirst();
         args << "-h" << host.section( ':', 0, 0 ) << "-P" << host.section( ':', 1, 1 ) << "-uroot" << ( "-p" + rootPw )
              << "--skip-ssl-verify-server-cert";
         if ( !database.isEmpty() )
         {
            args << database;
         }
         args << "-e" << sql;
         QProcess p;
         p.start( program, args );
         p.waitForFinished( 120000 );
         if ( p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0 )
         {
            ADD_FAILURE() << p.readAllStandardError().toStdString();
            return false;
         }
         return true;
      }

      bool load( const QString& file, const QString& init = QString() )
      {
         QStringList   args    = mysql.split( ' ', Qt::SkipEmptyParts );
         const QString program = args.takeFirst();
         args << "-h" << host.section( ':', 0, 0 ) << "-P" << host.section( ':', 1, 1 ) << "-uroot" << ( "-p" + rootPw )
              << "--skip-ssl-verify-server-cert";
         if ( !init.isEmpty() )
         {
            args << ( "--init-command=" + init );
         }
         args << dbName;
         QProcess p;
         p.setWorkingDirectory( sqlDir );
         p.setStandardInputFile( sqlDir + "/" + file );
         p.start( program, args );
         p.waitForFinished( 300000 );
         if ( p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0 )
         {
            ADD_FAILURE() << file.toStdString() << ": " << p.readAllStandardError().toStdString();
            return false;
         }
         return true;
      }

      QString scalar( const QString& sql )
      {
         db.rawQuery( sql );
         return db.next() ? db.value( 0 ).toString() : QString( "<no row>" );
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
                                      "SELECT COALESCE( MD5( GROUP_CONCAT( MD5( data ) ORDER BY rawDataID ) ), '-' ) FROM rawData WHERE experimentID = " + e,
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

      QString dirPath() const
      {
         return dir.path() + "/";
      }

      US_DB2         db;
      QTemporaryDir  dir;
      QString        host, rootPw, sqlDir, mysql, dbName;
      bool           created = false;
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
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM editedData WHERE rawDataID IN ( SELECT rawDataID FROM rawData WHERE experimentID = 10 )" ),
              QString( "0" ) );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM model WHERE modelID = 301" ), QString( "0" ) );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM noise WHERE noiseID = 401" ), QString( "0" ) );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM pcsa_modelrecs WHERE mrecsID = 501" ), QString( "0" ) );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM report WHERE reportID = 601" ), QString( "0" ) );
   EXPECT_EQ( scalar( "SELECT data FROM rawData WHERE experimentID = 10 AND filename LIKE '%.A.280.auc'" ), QString( "NEWDATA-run-ten.RA.1.A.280.auc" ) );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM cell WHERE experimentID = 10" ), QString( "2" ) );
   EXPECT_EQ( runState( 11 ), otherRun );
}

TEST_F( UsRunImportSaveLive, AFailureMidwayKeepsThePreviousRunReadable )
{
   const QString before = runState();
   auto          exp    = experiment();
   // The second file does not exist, so the first triple is already written when the import fails
   auto t = triples( { "run-ten.RA.1.A.280.auc", "missing.auc" } );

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
   ASSERT_TRUE( run( dbName,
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
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM solution WHERE solutionGUID = '" + newSolution + "'" ), QString( "0" ) ) << "rolled back";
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
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM rawData WHERE experimentID = 10 AND solutionID = ( SELECT solutionID FROM solution WHERE solutionGUID = '" +
                      newSolution + "' )" ),
              QString( "2" ) );
}

TEST_F( UsRunImportSaveLive, TheScopeUndoesTheExperimentChangeWithAFailedImport )
{
   const QString before = runState();
   auto          exp    = experiment();
   auto          t      = triples( { "run-ten.RA.1.A.280.auc", "missing.auc" } );

   US_RunImportSave::Scope scope( &db );
   QString                 error;
   ASSERT_TRUE( scope.begin( error ) ) << error.toStdString();
   ASSERT_TRUE( scope.atomic() );
   db.rawQuery( "UPDATE experiment SET label = 'changed by the import' WHERE experimentID = 10" );   // stands for the experiment save
   const QString written = US_ConvertIO::writeRawDataToDB( exp, t, dirPath(), &db );
   EXPECT_FALSE( written.isEmpty() );
   EXPECT_TRUE( db.transactionActive() ) << "the scope owns the transaction";
   ASSERT_TRUE( scope.rollback( error ) ) << error.toStdString();

   EXPECT_EQ( runState(), before ) << "including the experiment label";
}

TEST_F( UsRunImportSaveLive, AServerWithoutTheProceduresKeepsTheOldBehavior )
{
   // The earlier, nonatomic import: a failure after the first triple leaves the run without its data
   // The old path leaves a modelrec the program cannot find, which its delete then trips over, so none is stored here
   ASSERT_TRUE( run( dbName, "DELETE FROM pcsa_modelrecs; DROP PROCEDURE import_run_capabilities; DROP PROCEDURE replace_run_data_in_import" ) );
   EXPECT_EQ( US_RunImportSave::chooseMode( &db ), US_RunImportSave::Legacy );

   auto exp = experiment();
   auto t   = triples( { "run-ten.RA.1.A.280.auc", "missing.auc" } );
   const QString error = US_ConvertIO::writeRawDataToDB( exp, t, dirPath(), &db );
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM experiment WHERE experimentID = 10" ), QString( "0" ) ) << "the old path deletes the run: " << error.toStdString();
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM model WHERE modelID = 301" ), QString( "0" ) );
}
#endif
} // namespace
