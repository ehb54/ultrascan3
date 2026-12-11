//! \file test_us_project_save_live.cpp
// The atomic project save through the real US_DB2 builder, against a scratch database.
//
// It needs a MariaDB server with TLS and the us3_sql checkout that holds save_project; it skips without them.
//   US3_TEST_DB_HOST           host:port
//   US3_TEST_DB_ROOT_PASSWORD  root password; root creates and drops a uniquely named scratch database
//   US3_TEST_SQL_DIR           the us3_sql directory (us3.sql, us3_procedures.sql, ...)
//   US3_TEST_MYSQL             the mysql client command (default: mysql)

#include <gtest/gtest.h>

#include "us_db2.h"
#include "us_settings.h"
#include "us_project.h"
#include "us_project_save.h"

#include <QDir>
#include <QProcess>
#include <QUuid>

namespace
{
#ifndef NO_DB
const QString kPersonGuid = "00000000-0000-4000-8000-000000000002";
const QString kPersonPw   = "analyst-pw";
const QString kOtherGuid  = "00000000-0000-4000-8000-000000000003";

class UsProjectSaveLive : public ::testing::Test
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

         dbName = "us3_prjs_" + QUuid::createUuid().toString( QUuid::Id128 ).left( 12 );
         ASSERT_TRUE( run( "", "CREATE DATABASE `" + dbName + "`" ) );
         created = true;
         ASSERT_TRUE( load( "us3.sql", "SET FOREIGN_KEY_CHECKS=0" ) );
         ASSERT_TRUE( load( "us3_procedures.sql" ) );
         ASSERT_TRUE( load( "us3_counter_reset.sql" ) );
         ASSERT_TRUE( load( "us3_row_version_triggers.sql" ) );

         ASSERT_TRUE( run( dbName,
            "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, userNamePAM ) "
            "VALUES ( 2, '" + kPersonGuid + "', 'a', 'b', 'a@example.org', MD5( '" + kPersonPw + "' ), 1, 2, 'NONE', 'a' );"
            "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, userNamePAM ) "
            "VALUES ( 3, '" + kOtherGuid + "', 'c', 'd', 'c@example.org', MD5( '" + kPersonPw + "' ), 1, 2, 'NONE', 'c' )" ) );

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

      US_Project make( const QString& guid )
      {
         US_Project p;
         p.projectGUID      = guid;
         p.goals            = "goals";
         p.molecules        = "molecules";
         p.purity           = "95%";
         p.expense          = "expense";
         p.bufferComponents = "buffers";
         p.saltInformation  = "salt";
         p.AUC_questions    = "questions";
         p.expDesign        = "design";
         p.notes            = "notes";
         p.projectDesc      = "Lysozyme study";
         p.status           = "submitted";
         return p;
      }

      US_DB2  db;
      QString host, rootPw, sqlDir, mysql, dbName;
      bool    created = false;
};

TEST_F( UsProjectSaveLive, CreateReadBackEditAndReplay )
{
   const QString guid = "11111111-aaaa-4bbb-8ccc-000000000001";
   US_Project    p    = make( guid );

   const US_Project::SaveResult created1 = p.saveAtomic( &db, 2 );
   ASSERT_EQ( created1.outcome.toStdString(), "SAVED" ) << db.lastError().toStdString();
   EXPECT_EQ( created1.projectGUID, guid );
   EXPECT_GT( created1.projectID, 0 );
   EXPECT_GT( created1.revision, 0u );
   const QString id = QString::number( created1.projectID );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM projectPerson WHERE personID = 2 AND projectID = " + id ).toInt(), 1 );

   // Reopen from the database: what was sent is what the desktop reads
   US_Project reopened;
   ASSERT_EQ( reopened.readFromDB( created1.projectID, &db ), (int) IUS_DB2::OK );
   EXPECT_EQ( reopened.projectDesc.toStdString(), "Lysozyme study" );
   EXPECT_EQ( reopened.purity.toStdString(), "95%" );
   EXPECT_EQ( reopened.expDesign.toStdString(), "design" );

   // Edit one field; the others stay as stored
   US_Project edited = reopened;
   edited.notes = "second";
   bool    changed = false;
   QString error;
   const QString payload = edited.buildSavePayload( 2, &reopened, changed, error );
   EXPECT_TRUE( payload.contains( "second" ) );
   EXPECT_FALSE( payload.contains( "goals" ) );

   const US_Project::SaveResult saved = edited.saveAtomic( &db, 2, &reopened, created1.revision );
   ASSERT_EQ( saved.outcome.toStdString(), "SAVED" ) << db.lastError().toStdString();
   EXPECT_GT( saved.revision, created1.revision );
   EXPECT_EQ( scalar( "SELECT notes FROM project WHERE projectID = " + id ).toStdString(), "second" );
   EXPECT_EQ( scalar( "SELECT goals FROM project WHERE projectID = " + id ).toStdString(), "goals" );

   // A second edit on the old revision is stale, and an edit that changes nothing is not sent
   US_Project again = edited;
   again.notes = "third";
   EXPECT_EQ( again.saveAtomic( &db, 2, &edited, created1.revision ).outcome.toStdString(), "STALE_REVISION" );
   EXPECT_EQ( edited.saveAtomic( &db, 2, &edited, saved.revision ).outcome.toStdString(), "UNCHANGED" );

   // The same create replayed under its request key returns the original result; another GUID reuse is refused
   US_Project    fresh = make( "11111111-aaaa-4bbb-8ccc-000000000003" );
   const QString key   = "22222222-aaaa-4bbb-8ccc-000000000002";
   const US_Project::SaveResult first  = fresh.saveAtomic( &db, 2, nullptr, 0, key );
   const US_Project::SaveResult replay = fresh.saveAtomic( &db, 2, nullptr, 0, key );
   EXPECT_EQ( first.outcome.toStdString(), "SAVED" );
   EXPECT_EQ( replay.outcome.toStdString(), "REPLAYED" );
   EXPECT_EQ( replay.projectID, first.projectID );
   US_Project twin = make( guid );
   EXPECT_EQ( twin.saveAtomic( &db, 2 ).outcome.toStdString(), "DUPLICATE_GUID" );
}

TEST_F( UsProjectSaveLive, ARefusedSaveIsReportedAndChangesNothing )
{
   US_Project p = make( "11111111-aaaa-4bbb-8ccc-000000000004" );
   const US_Project::SaveResult created1 = p.saveAtomic( &db, 2 );
   ASSERT_EQ( created1.outcome.toStdString(), "SAVED" ) << db.lastError().toStdString();
   const QString id = QString::number( created1.projectID );

   // Another person may not edit it, nor create for the first person
   US_DB2  other;
   QString error;
   ASSERT_TRUE( other.connectAuthenticated( host, dbName, "root", rootPw, kOtherGuid, kPersonPw, error ) ) << error.toStdString();
   const US_Project stored = p;
   US_Project       edited = p;
   edited.notes = "hijack";
   EXPECT_EQ( edited.saveAtomic( &other, 3, &stored, created1.revision ).outcome.toStdString(), "NOT_PERMITTED" );
   US_Project theirs = make( "11111111-aaaa-4bbb-8ccc-000000000005" );
   EXPECT_EQ( theirs.saveAtomic( &other, 2 ).outcome.toStdString(), "NOT_PERMITTED" );
   EXPECT_EQ( scalar( "SELECT notes FROM project WHERE projectID = " + id ).toStdString(), "notes" );

   // A value the column cannot hold is an invalid request, not a database error
   US_Project longPurity = make( "11111111-aaaa-4bbb-8ccc-000000000006" );
   longPurity.purity = "12345678901";
   EXPECT_EQ( longPurity.saveAtomic( &db, 2 ).outcome.toStdString(), "INVALID_PAYLOAD" );

   // An edit of a project that does not exist
   US_Project missing = make( "11111111-aaaa-4bbb-8ccc-000000000007" );
   const US_Project none = make( "11111111-aaaa-4bbb-8ccc-000000000007" );
   missing.notes = "x";
   EXPECT_EQ( missing.saveAtomic( &db, 2, &none, 1 ).outcome.toStdString(), "NOT_FOUND" );
}

// What the desktop save stored before the atomic routine, for the same project
TEST_F( UsProjectSaveLive, IncumbentSaveToDbStoresTheSameColumns )
{
   US_Settings::set_us_inv_ID( 2 );
   US_Project old = make( "11111111-aaaa-4bbb-8ccc-000000000008" );
   ASSERT_EQ( old.saveToDB( &db ), (int) IUS_DB2::OK ) << db.lastError().toStdString();
   US_Project now = make( "11111111-aaaa-4bbb-8ccc-000000000009" );
   const US_Project::SaveResult r = now.saveAtomic( &db, 2 );
   ASSERT_EQ( r.outcome.toStdString(), "SAVED" ) << db.lastError().toStdString();

   const QString cols = "CONCAT_WS( '|', goals, molecules, purity, expense, bufferComponents, saltInformation, AUC_questions, expDesign, notes, description, status )";
   EXPECT_EQ( scalar( "SELECT " + cols + " FROM project WHERE projectGUID = '" + old.projectGUID + "'" ).toStdString(),
              scalar( "SELECT " + cols + " FROM project WHERE projectGUID = '" + now.projectGUID + "'" ).toStdString() );
}

TEST_F( UsProjectSaveLive, TheDesktopSaveCreatesAndEditsThroughTheAtomicProcedure )
{
   US_Settings::set_us_inv_ID( 2 );
   ASSERT_EQ( US_ProjectSave::Atomic, US_ProjectSave::chooseMode( &db ) );

   US_Project created = make( "11111111-aaaa-4bbb-8ccc-00000000000a" );
   const auto made    = US_ProjectSave::saveForDesktop( &db, created, nullptr, nullptr );
   ASSERT_TRUE( made.stored ) << made.text.toStdString();
   ASSERT_GT( created.projectID, 0 );
   const QString id = QString::number( created.projectID );
   EXPECT_EQ( QString( "2" ), scalar( "SELECT personID FROM projectPerson WHERE projectID = " + id ) );

   US_Project original;
   ASSERT_EQ( (int) IUS_DB2::OK, original.readFromDB( created.projectID, &db ) );
   US_ProjectSave::Base base = US_ProjectSave::readBase( &db, created.projectID );
   ASSERT_TRUE( base.valid );
   EXPECT_EQ( 2, base.ownerID );

   US_Project edited = original;
   edited.notes      = "edited";
   const auto edit   = US_ProjectSave::saveForDesktop( &db, edited, &original, &base );
   ASSERT_TRUE( edit.stored ) << edit.text.toStdString();
   EXPECT_EQ( QString( "edited" ), scalar( "SELECT notes FROM project WHERE projectID = " + id ) );
   EXPECT_EQ( QString( "goals" ), scalar( "SELECT goals FROM project WHERE projectID = " + id ) );

   // The base read before the edit is now old, as when someone else saved in between
   US_ProjectSave::Base old = base;
   old.revision             = base.revision - 1;
   US_Project again         = original;
   again.notes              = "late";
   const auto stale         = US_ProjectSave::saveForDesktop( &db, again, &original, &old );
   EXPECT_FALSE( stale.stored );
   EXPECT_TRUE( stale.text.contains( "changed since" ) ) << stale.text.toStdString();
   EXPECT_EQ( QString( "edited" ), scalar( "SELECT notes FROM project WHERE projectID = " + id ) );

   // A project not loaded from the database is edited from a fresh read of its GUID
   US_Project fromDisk = make( "11111111-aaaa-4bbb-8ccc-00000000000a" );
   fromDisk.notes      = "from disk";
   ASSERT_TRUE( US_ProjectSave::saveForDesktop( &db, fromDisk, nullptr, nullptr ).stored );
   EXPECT_EQ( QString( "from disk" ), scalar( "SELECT notes FROM project WHERE projectID = " + id ) );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT COUNT(*) FROM project" ) );
}

TEST_F( UsProjectSaveLive, TheDesktopSaveFallsBackToTheLegacyProceduresWithoutTheCapabilityCheck )
{
   US_Settings::set_us_inv_ID( 2 );
   ASSERT_TRUE( run( dbName, "DROP PROCEDURE project_save_capabilities" ) );
   EXPECT_EQ( US_ProjectSave::Legacy, US_ProjectSave::chooseMode( &db ) );

   US_Project created = make( "11111111-aaaa-4bbb-8ccc-00000000000b" );
   const auto made    = US_ProjectSave::saveForDesktop( &db, created, nullptr, nullptr );
   ASSERT_TRUE( made.stored ) << made.text.toStdString();
   ASSERT_GT( created.projectID, 0 );
   const QString id = QString::number( created.projectID );
   EXPECT_EQ( QString( "2" ), scalar( "SELECT personID FROM projectPerson WHERE projectID = " + id ) );

   US_Project original;
   ASSERT_EQ( (int) IUS_DB2::OK, original.readFromDB( created.projectID, &db ) );
   EXPECT_FALSE( US_ProjectSave::readBase( &db, created.projectID ).valid );
   US_Project edited = original;
   edited.notes      = "edited";
   US_ProjectSave::Base none;
   ASSERT_TRUE( US_ProjectSave::saveForDesktop( &db, edited, &original, &none ).stored );
   EXPECT_EQ( QString( "edited" ), scalar( "SELECT notes FROM project WHERE projectID = " + id ) );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT COUNT(*) FROM project" ) );
}
#endif
} // namespace
