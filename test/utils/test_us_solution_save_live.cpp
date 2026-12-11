//! \file test_us_solution_save_live.cpp
// The atomic solution save through the real US_DB2 builder, against a scratch database.
//
// It needs a MariaDB server with TLS and the us3_sql checkout that holds save_solution; it skips without them.
//   US3_TEST_DB_HOST           host:port
//   US3_TEST_DB_ROOT_PASSWORD  root password; root creates and drops a uniquely named scratch database
//   US3_TEST_SQL_DIR           the us3_sql directory (us3.sql, us3_procedures.sql, ...)
//   US3_TEST_MYSQL             the mysql client command (default: mysql)

#include <gtest/gtest.h>

#include "us_db2.h"
#include "us_settings.h"
#include "us_solution.h"
#include "us_solution_save.h"

#include <QCoreApplication>
#include <QDir>
#include <QProcess>
#include <QUuid>

namespace
{
#ifndef NO_DB
const QString kPersonGuid = "00000000-0000-4000-8000-000000000002";
const QString kPersonPw   = "analyst-pw";
const QString kBuffer     = "bbbbbbbb-1111-2222-3333-444444444444";
const QString kAnalyteA   = "cccccccc-1111-2222-3333-444444444444";
const QString kAnalyteB   = "dddddddd-1111-2222-3333-444444444444";

class UsSolutionSaveLive : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         host    = qEnvironmentVariable( "US3_TEST_DB_HOST" );
         rootPw  = qEnvironmentVariable( "US3_TEST_DB_ROOT_PASSWORD" );
         sqlDir  = qEnvironmentVariable( "US3_TEST_SQL_DIR" );
         mysql   = qEnvironmentVariable( "US3_TEST_MYSQL", "mysql" );
         if ( host.isEmpty() || rootPw.isEmpty() || sqlDir.isEmpty() )
         {
            GTEST_SKIP() << "US3_TEST_DB_HOST, US3_TEST_DB_ROOT_PASSWORD and US3_TEST_SQL_DIR not set";
         }

         dbName = "us3_s1b_" + QUuid::createUuid().toString( QUuid::Id128 ).left( 12 );
         ASSERT_TRUE( run( "", "CREATE DATABASE `" + dbName + "`" ) );
         created = true;
         ASSERT_TRUE( load( "us3.sql", "SET FOREIGN_KEY_CHECKS=0" ) );
         ASSERT_TRUE( load( "us3_procedures.sql" ) );
         ASSERT_TRUE( load( "us3_counter_reset.sql" ) );
         ASSERT_TRUE( load( "us3_row_version_triggers.sql" ) );

         ASSERT_TRUE( run( dbName,
            "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, userNamePAM ) "
            "VALUES ( 2, '" + kPersonGuid + "', 'a', 'b', 'a@example.org', MD5( '" + kPersonPw + "' ), 1, 2, 'NONE', 'a' );"
            "INSERT INTO buffer ( bufferID, bufferGUID, description, pH ) VALUES ( 1, '" + kBuffer + "', 'buf', 7.0 );"
            "INSERT INTO bufferPerson ( bufferID, personID, private ) VALUES ( 1, 2, 0 );"
            "INSERT INTO analyte ( analyteID, analyteGUID, description, vbar ) VALUES ( 1, '" + kAnalyteA + "', 'A', 0.73 ), ( 2, '" + kAnalyteB + "', 'B', 0.73 );"
            "INSERT INTO analytePerson ( analyteID, personID ) VALUES ( 1, 2 ), ( 2, 2 )" ) );

         QString error;
         ASSERT_TRUE( db.connectAuthenticated( host, dbName, "root", rootPw, kPersonGuid, kPersonPw, error ) ) << error.toStdString();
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
         QStringList args = mysql.split( ' ', Qt::SkipEmptyParts );
         const QString program = args.takeFirst();
         const QString hostName = host.section( ':', 0, 0 );
         args << "-h" << hostName << "-P" << host.section( ':', 1, 1 ) << "-uroot" << ( "-p" + rootPw ) << "--skip-ssl-verify-server-cert";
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
         QStringList args = mysql.split( ' ', Qt::SkipEmptyParts );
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

      //! One value of a query through the scratch connection.
      QString scalar( const QString& sql )
      {
         db.rawQuery( sql );
         return db.next() ? db.value( 0 ).toString() : QString( "<no row>" );
      }

      US_Solution make( const QString& guid, double amountA, double amountB )
      {
         US_Solution s;
         s.solutionGUID = guid;
         s.solutionDesc = "Lysozyme";
         s.commonVbar20 = 0.72;
         s.storageTemp  = 4.0;
         s.notes        = "first";
         s.buffer.GUID  = kBuffer;
         for ( const auto& a : { qMakePair( kAnalyteA, amountA ), qMakePair( kAnalyteB, amountB ) } )
         {
            US_Solution::AnalyteInfo info;
            info.analyte.analyteGUID = a.first;
            info.amount              = a.second;
            s.analyteInfo << info;
         }
         return s;
      }

      US_DB2  db;
      QString host, rootPw, sqlDir, mysql, dbName;
      bool    created = false;
};

TEST_F( UsSolutionSaveLive, CreateReadBackEditKeepsAnUntouchedStoredFloat )
{
   const QString guid = "11111111-aaaa-4bbb-8ccc-000000000001";
   US_Solution   s    = make( guid, 0.1, 2.5 );

   const US_Solution::SaveResult created1 = s.saveAtomic( &db, 2 );
   ASSERT_EQ( created1.outcome.toStdString(), "SAVED" ) << db.lastError().toStdString();
   EXPECT_EQ( created1.solutionGUID, guid );
   EXPECT_GT( created1.solutionID, 0 );
   EXPECT_GT( created1.revision, 0u );

   // The row as stored
   EXPECT_EQ( scalar( "SELECT description FROM solution WHERE solutionGUID = '" + guid + "'" ).toStdString(), "Lysozyme" );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM solutionAnalyte WHERE solutionID = " + QString::number( created1.solutionID ) ).toInt(), 2 );

   // Reopen from the database
   US_Solution reopened;
   ASSERT_EQ( reopened.readFromDB( created1.solutionID, &db ), (int) IUS_DB2::OK );
   EXPECT_EQ( reopened.solutionDesc.toStdString(), "Lysozyme" );
   ASSERT_EQ( reopened.analyteInfo.size(), 2 );

   // Give analyte A a stored FLOAT that decimal text would not reproduce, as an older save could have left it
   ASSERT_TRUE( run( dbName, "UPDATE solutionAnalyte SET amount = CAST( 1/3 AS FLOAT ) WHERE analyteID = 1 AND solutionID = "
                                + QString::number( created1.solutionID ) ) );
   ASSERT_TRUE( reopened.readFromDB( created1.solutionID, &db ) == IUS_DB2::OK );

   // Edit: change B only; A is untouched
   US_Solution edited = reopened;
   for ( auto& info : edited.analyteInfo )
   {
      if ( info.analyte.analyteGUID.compare( kAnalyteB, Qt::CaseInsensitive ) == 0 )
      {
         info.amount = 3.75;
      }
   }
   bool    changed = false;
   QString error;
   const QString payload = edited.buildSavePayload( 2, &reopened, changed, error );
   EXPECT_TRUE( payload.contains( "3.75" ) );
   EXPECT_FALSE( payload.contains( kAnalyteA ) );

   const US_Solution::SaveResult saved = edited.saveAtomic( &db, 2, &reopened, created1.revision );
   ASSERT_EQ( saved.outcome.toStdString(), "SAVED" ) << db.lastError().toStdString();
   EXPECT_GT( saved.revision, created1.revision );

   const QString id = QString::number( created1.solutionID );
   EXPECT_EQ( scalar( "SELECT amount = CAST( 1/3 AS FLOAT ) FROM solutionAnalyte WHERE analyteID = 1 AND solutionID = " + id ).toInt(), 1 );
   EXPECT_EQ( scalar( "SELECT amount FROM solutionAnalyte WHERE analyteID = 2 AND solutionID = " + id ).toDouble(), 3.75 );

   // A second edit on the old revision is stale, and an edit that changes nothing is not sent
   US_Solution again = edited;
   again.notes = "second";
   EXPECT_EQ( again.saveAtomic( &db, 2, &edited, created1.revision ).outcome.toStdString(), "STALE_REVISION" );
   EXPECT_EQ( edited.saveAtomic( &db, 2, &edited, saved.revision ).outcome.toStdString(), "UNCHANGED" );

   // The same create replayed under its request key returns the original result
   US_Solution twin = make( guid, 0.1, 2.5 );
   const QString key = "22222222-aaaa-4bbb-8ccc-000000000002";
   US_Solution fresh = make( "11111111-aaaa-4bbb-8ccc-000000000003", 0.1, 2.5 );
   const US_Solution::SaveResult first  = fresh.saveAtomic( &db, 2, nullptr, 0, key );
   const US_Solution::SaveResult replay = fresh.saveAtomic( &db, 2, nullptr, 0, key );
   EXPECT_EQ( first.outcome.toStdString(), "SAVED" );
   EXPECT_EQ( replay.outcome.toStdString(), "REPLAYED" );
   EXPECT_EQ( replay.solutionID, first.solutionID );
   EXPECT_EQ( twin.saveAtomic( &db, 2 ).outcome.toStdString(), "DUPLICATE_GUID" );
}

TEST_F( UsSolutionSaveLive, ACreateWithAZeroAmountKeepsIt )
{
   US_Solution s = make( "11111111-aaaa-4bbb-8ccc-000000000004", 0, 2.5 );
   const US_Solution::SaveResult r = s.saveAtomic( &db, 2 );
   ASSERT_EQ( r.outcome.toStdString(), "SAVED" ) << db.lastError().toStdString();
   const QString id = QString::number( r.solutionID );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM solutionAnalyte WHERE solutionID = " + id ).toInt(), 2 );
   EXPECT_EQ( scalar( "SELECT amount FROM solutionAnalyte WHERE analyteID = 1 AND solutionID = " + id ).toDouble(), 0.0 );
}

// What the desktop save stored before the atomic routine: one zero and one positive amount
TEST_F( UsSolutionSaveLive, IncumbentSaveToDbStoresAZeroAmountAnalyte )
{
   US_Settings::set_us_inv_ID( 2 );
   US_Solution s = make( "11111111-aaaa-4bbb-8ccc-000000000005", 0, 2.5 );
   ASSERT_EQ( s.saveToDB( 1, 1, &db ), (int) IUS_DB2::OK ) << db.lastError().toStdString();

   const QString id = scalar( "SELECT solutionID FROM solution WHERE solutionGUID = '11111111-aaaa-4bbb-8ccc-000000000005'" );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM solutionAnalyte WHERE solutionID = " + id ).toInt(), 2 );
   EXPECT_EQ( scalar( "SELECT amount FROM solutionAnalyte WHERE analyteID = 1 AND solutionID = " + id ).toDouble(), 0.0 );
   EXPECT_EQ( scalar( "SELECT amount FROM solutionAnalyte WHERE analyteID = 2 AND solutionID = " + id ).toDouble(), 2.5 );
}

TEST_F( UsSolutionSaveLive, TheDesktopSaveCreatesAndEditsThroughTheAtomicProcedure )
{
   US_Settings::set_us_inv_ID( 2 );
   ASSERT_EQ( US_SolutionSave::Atomic, US_SolutionSave::chooseMode( &db ) );

   const QString guid = "11111111-aaaa-4bbb-8ccc-000000000010";
   US_Solution   made = make( guid, 0.1, 2.5 );
   const auto    r    = US_SolutionSave::saveForDesktop( &db, made, nullptr, nullptr, US_SolutionSave::NewSolution, 1, 1 );
   ASSERT_TRUE( r.stored ) << r.text.toStdString();
   const int id = made.solutionID;
   ASSERT_GT( id, 0 );
   EXPECT_EQ( QString( "2" ), scalar( "SELECT personID FROM solutionPerson WHERE solutionID = " + QString::number( id ) ) );

   US_Solution original;
   ASSERT_EQ( original.readFromDB( id, &db ), (int) IUS_DB2::OK );
   US_SolutionSave::Base base = US_SolutionSave::readBase( &db, id );
   ASSERT_TRUE( base.valid );
   EXPECT_EQ( 2, base.ownerID );

   US_Solution edited = original;
   edited.notes       = "edited";
   const auto edit    = US_SolutionSave::saveForDesktop( &db, edited, &original, &base, US_SolutionSave::EditSolution, 1, 1 );
   ASSERT_TRUE( edit.stored ) << edit.text.toStdString();
   EXPECT_EQ( QString( "edited" ), scalar( "SELECT notes FROM solution WHERE solutionID = " + QString::number( id ) ) );

   // The base read before the edit is now old, as when someone else saved in between
   US_SolutionSave::Base old = base;
   old.revision              = base.revision - 1;
   US_Solution again         = original;
   again.notes               = "later";
   const auto stale          = US_SolutionSave::saveForDesktop( &db, again, &original, &old, US_SolutionSave::EditSolution, 1, 1 );
   EXPECT_FALSE( stale.stored );
   EXPECT_TRUE( stale.text.contains( "changed since" ) ) << stale.text.toStdString();
   EXPECT_EQ( QString( "edited" ), scalar( "SELECT notes FROM solution WHERE solutionID = " + QString::number( id ) ) );

   // The retry of a create under its key is recognised
   US_Solution   twin = make( "11111111-aaaa-4bbb-8ccc-000000000011", 0.1, 2.5 );
   const QString key  = "22222222-aaaa-4bbb-8ccc-000000000012";
   const auto    one  = US_SolutionSave::saveForDesktop( &db, twin, nullptr, nullptr, US_SolutionSave::NewSolution, 1, 1, key );
   const int     oneID = twin.solutionID;
   US_Solution   retry = make( "11111111-aaaa-4bbb-8ccc-000000000011", 0.1, 2.5 );
   const auto    two  = US_SolutionSave::saveForDesktop( &db, retry, nullptr, nullptr, US_SolutionSave::NewSolution, 1, 1, key );
   EXPECT_TRUE( one.stored );
   EXPECT_TRUE( two.stored ) << two.text.toStdString();
   EXPECT_EQ( oneID, retry.solutionID );

   // A GUID that is already stored is refused for a create
   US_Solution dup = make( guid, 0.1, 2.5 );
   const auto  dupResult = US_SolutionSave::saveForDesktop( &db, dup, nullptr, nullptr, US_SolutionSave::NewSolution, 1, 1 );
   EXPECT_FALSE( dupResult.stored );
   EXPECT_TRUE( dupResult.text.contains( "already exists" ) ) << dupResult.text.toStdString();
}

TEST_F( UsSolutionSaveLive, AnAdminEditsAnotherInvestigatorsSolutionAndItStaysTheirs )
{
   const QString adminGuid = "00000000-0000-4000-8000-000000000004";
   ASSERT_TRUE( run( dbName,
      "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, userNamePAM ) "
      "VALUES ( 4, '" + adminGuid + "', 'ad', 'min', 'ad@example.org', MD5( 'admin-pw' ), 1, 4, 'NONE', 'ad' )" ) );

   US_Settings::set_us_inv_ID( 2 );
   US_Solution made = make( "11111111-aaaa-4bbb-8ccc-000000000030", 0.1, 2.5 );
   ASSERT_TRUE( US_SolutionSave::saveForDesktop( &db, made, nullptr, nullptr, US_SolutionSave::NewSolution, 1, 1 ).stored );
   const QString id = QString::number( made.solutionID );

   US_DB2  admin;
   QString error;
   ASSERT_TRUE( admin.connectAuthenticated( host, dbName, "root", rootPw, adminGuid, "admin-pw", error ) ) << error.toStdString();
   US_Settings::set_us_inv_ID( 4 );

   US_Solution original;
   ASSERT_EQ( original.readFromDB( made.solutionID, &admin ), (int) IUS_DB2::OK );
   US_SolutionSave::Base base = US_SolutionSave::readBase( &admin, made.solutionID );
   ASSERT_TRUE( base.valid );
   EXPECT_EQ( 2, base.ownerID );

   US_Solution edited = original;
   edited.notes       = "by admin";
   const auto edit    = US_SolutionSave::saveForDesktop( &admin, edited, &original, &base, US_SolutionSave::EditSolution, 1, 1 );
   ASSERT_TRUE( edit.stored ) << edit.text.toStdString();
   EXPECT_EQ( QString( "by admin" ), scalar( "SELECT notes FROM solution WHERE solutionID = " + id ) );
   EXPECT_EQ( QString( "2" ), scalar( "SELECT personID FROM solutionPerson WHERE solutionID = " + id ) );

   // Without a base the owner is read from the server too
   US_Solution again = edited;
   again.notes       = "again";
   US_SolutionSave::Base none;
   ASSERT_TRUE( US_SolutionSave::saveForDesktop( &admin, again, &edited, &none, US_SolutionSave::EditSolution, 1, 1 ).stored );
   EXPECT_EQ( QString( "2" ), scalar( "SELECT personID FROM solutionPerson WHERE solutionID = " + id ) );
}

TEST_F( UsSolutionSaveLive, AnInvalidPayloadReportsTheServersReason )
{
   US_Solution s = make( "11111111-aaaa-4bbb-8ccc-000000000031", 0.1, 2.5 );
   s.analyteInfo[ 1 ].analyte.analyteGUID = kAnalyteA;
   const US_Solution::SaveResult r = s.saveAtomic( &db, 2 );
   EXPECT_EQ( r.outcome.toStdString(), "INVALID_PAYLOAD" );
   EXPECT_FALSE( r.detail.isEmpty() );
}

TEST_F( UsSolutionSaveLive, TheDesktopSaveFallsBackToTheLegacyProceduresWithoutTheCapabilityCheck )
{
   US_Settings::set_us_inv_ID( 2 );
   ASSERT_TRUE( run( dbName, "DROP PROCEDURE solution_save_capabilities" ) );
   EXPECT_EQ( US_SolutionSave::Legacy, US_SolutionSave::chooseMode( &db ) );

   const QString guid = "11111111-aaaa-4bbb-8ccc-000000000020";
   US_Solution   made = make( guid, 0.1, 2.5 );
   const auto    r    = US_SolutionSave::saveForDesktop( &db, made, nullptr, nullptr, US_SolutionSave::NewSolution, 1, 1 );
   ASSERT_TRUE( r.stored ) << r.text.toStdString();
   const int id = made.solutionID;
   ASSERT_GT( id, 0 );

   US_Solution original;
   ASSERT_EQ( original.readFromDB( id, &db ), (int) IUS_DB2::OK );
   EXPECT_FALSE( US_SolutionSave::readBase( &db, id ).valid );
   US_Solution edited = original;
   edited.notes       = "edited";
   US_SolutionSave::Base none;
   ASSERT_TRUE( US_SolutionSave::saveForDesktop( &db, edited, &original, &none, US_SolutionSave::EditSolution, 1, 1 ).stored );
   EXPECT_EQ( QString( "edited" ), scalar( "SELECT notes FROM solution WHERE solutionID = " + QString::number( id ) ) );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT COUNT(*) FROM solution" ) );
}
#endif
} // namespace
