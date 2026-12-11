//! \file test_us_gmp_esign_save_live.cpp
// The e-signature writes through the real US_DB2 builder, against a scratch database.
//
// It needs a MariaDB server with TLS and the us3_sql checkout that holds sign_gmp_review_record; it skips without them.
//   US3_TEST_DB_HOST           host:port
//   US3_TEST_DB_ROOT_PASSWORD  root password; root creates and drops a uniquely named scratch database
//   US3_TEST_SQL_DIR           the us3_sql directory (us3.sql, us3_procedures.sql, ...)
//   US3_TEST_MYSQL             the mysql client command (default: mysql)

#include <gtest/gtest.h>

#include "us_db2.h"
#include "us_gmp_esign_save.h"

#include <QDir>
#include <QProcess>
#include <QUuid>

namespace
{
#ifndef NO_DB
const QString kPw          = "pw";
const QString kOwnerGuid   = "00000000-0000-4000-8000-000000000002";
const QString kFirstGuid   = "00000000-0000-4000-8000-000000000003";
const QString kSecondGuid  = "00000000-0000-4000-8000-000000000005";
const QString kOtherGuid   = "00000000-0000-4000-8000-000000000006";

QString personRow( int id, const QString& guid )
{
   return QString( "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, userNamePAM ) "
                   "VALUES ( %1, '%2', 'p%1', 'T', 'p%1@example.org', MD5( '%3' ), 1, 2, 'NONE', 'p%1' );" ).arg( id ).arg( guid ).arg( kPw );
}

class UsGmpEsignLive : public ::testing::Test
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

         dbName = "us3_gesg_" + QUuid::createUuid().toString( QUuid::Id128 ).left( 12 );
         ASSERT_TRUE( run( "", "CREATE DATABASE `" + dbName + "`" ) );
         created = true;
         ASSERT_TRUE( load( "us3.sql", "SET FOREIGN_KEY_CHECKS=0" ) );
         ASSERT_TRUE( load( "us3_procedures.sql" ) );
         ASSERT_TRUE( load( "us3_counter_reset.sql" ) );
         ASSERT_TRUE( load( "us3_row_version_triggers.sql" ) );

         ASSERT_TRUE( run( dbName, personRow( 2, kOwnerGuid ) + personRow( 3, kFirstGuid ) + personRow( 5, kSecondGuid ) + personRow( 6, kOtherGuid ) +
            "INSERT INTO autoflow ( ID, runName, invID ) VALUES ( 100, 'run100', 2 ), ( 101, 'run101', 2 );"
            "INSERT INTO autoflowGMPReportEsign ( ID, autoflowID, autoflowName, operatorListJson, reviewersListJson, approversListJson, eSignStatusJson, eSignStatusAll ) VALUES "
            "( 11, 100, 'run100', '[]', '[]', '[]', '{\"to_sign\":[\"3. T, first\",\"5. T, second\"],\"signed\":[]}', 'NO' ),"
            "( 12, 101, 'run101', '[]', '[]', '[]', '{\"to_sign\":[],\"signed\":[{\"3. T, first\":{\"Comment\":\"\",\"Decision\":\"Approve\",\"timeDate\":\"t\"}}]}', 'YES' )" ) );

         QString error;
         ASSERT_TRUE( db.connectAuthenticated( host, dbName, "root", rootPw, kFirstGuid, kPw, error ) ) << error.toStdString();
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

      //! Another person's connection.
      std::unique_ptr<US_DB2> as( const QString& guid )
      {
         auto    c = std::make_unique<US_DB2>();
         QString error;
         EXPECT_TRUE( c->connectAuthenticated( host, dbName, "root", rootPw, guid, kPw, error ) ) << error.toStdString();
         return c;
      }

      US_DB2  db;
      QString host, rootPw, sqlDir, mysql, dbName;
      bool    created = false;
};

TEST_F( UsGmpEsignLive, TheHeadOfToSignSignsAndTheRevisionMoves )
{
   ASSERT_EQ( US_GmpEsignSave::Atomic, US_GmpEsignSave::chooseMode( &db ) );
   const US_GmpEsignSave::Base base = US_GmpEsignSave::readBase( &db, 100 );
   ASSERT_TRUE( base.valid );
   EXPECT_EQ( 11, base.esignID );

   const auto r = US_GmpEsignSave::sign( &db, 11, 100, "fine", "Approve", "t1", base.revision );
   ASSERT_EQ( r.outcome.toStdString(), "SAVED" ) << db.lastError().toStdString();
   EXPECT_FALSE( r.complete );
   EXPECT_GT( r.revision, base.revision );
   EXPECT_EQ( scalar( "SELECT JSON_LENGTH( eSignStatusJson, '$.to_sign' ) FROM autoflowGMPReportEsign WHERE ID = 11" ).toStdString(), "1" );
   EXPECT_EQ( scalar( "SELECT JSON_VALUE( eSignStatusJson, '$.signed[0].\"3. T, first\".Decision' ) FROM autoflowGMPReportEsign WHERE ID = 11" ).toStdString(), "Approve" );

   // The next person signs and completes the record
   auto second = as( kSecondGuid );
   const auto done = US_GmpEsignSave::sign( second.get(), 11, 100, "", "Approve", "t2", r.revision );
   ASSERT_EQ( done.outcome.toStdString(), "SAVED" ) << second->lastError().toStdString();
   EXPECT_TRUE( done.complete );
   EXPECT_EQ( scalar( "SELECT eSignStatusAll FROM autoflowGMPReportEsign WHERE ID = 11" ).toStdString(), "YES" );
}

TEST_F( UsGmpEsignLive, AStaleCopyAndAWrongPersonAreRefusedAndChangeNothing )
{
   const auto base = US_GmpEsignSave::readBase( &db, 100 );
   ASSERT_TRUE( base.valid );
   ASSERT_TRUE( run( dbName, "UPDATE autoflowGMPReportEsign SET eSignStatusJson = JSON_SET( eSignStatusJson, '$.notified', JSON_ARRAY( 1 ) ) WHERE ID = 11" ) );

   const auto stale = US_GmpEsignSave::sign( &db, 11, 100, "", "Approve", "t", base.revision );
   EXPECT_EQ( stale.outcome.toStdString(), "STALE_REVISION" );
   EXPECT_FALSE( US_GmpEsignSave::reportForSign( stale ).done );

   const auto fresh = US_GmpEsignSave::readBase( &db, 100 );
   auto       second = as( kSecondGuid );
   auto       other  = as( kOtherGuid );
   EXPECT_EQ( US_GmpEsignSave::sign( second.get(), 11, 100, "", "Approve", "t", fresh.revision ).outcome.toStdString(), "NOT_PERMITTED" );
   EXPECT_EQ( US_GmpEsignSave::sign( other.get(), 11, 100, "", "Approve", "t", fresh.revision ).outcome.toStdString(), "NOT_PERMITTED" );
   EXPECT_EQ( scalar( "SELECT JSON_LENGTH( eSignStatusJson, '$.to_sign' ) FROM autoflowGMPReportEsign WHERE ID = 11" ).toStdString(), "2" );
   EXPECT_EQ( scalar( "SELECT JSON_EXTRACT( eSignStatusJson, '$.notified[0]' ) FROM autoflowGMPReportEsign WHERE ID = 11" ).toStdString(), "1" );
}

TEST_F( UsGmpEsignLive, AnArchiveMovesAFullySignedRecordAndRefusesTheRest )
{
   auto other = as( kOtherGuid );
   const auto b12 = US_GmpEsignSave::readBase( &db, 101 );
   ASSERT_TRUE( b12.valid );
   EXPECT_EQ( US_GmpEsignSave::archive( other.get(), 12, 101, b12.revision ).outcome.toStdString(), "NOT_PERMITTED" );
   const auto b11 = US_GmpEsignSave::readBase( &db, 100 );
   auto owner = as( kOwnerGuid );
   EXPECT_EQ( US_GmpEsignSave::archive( owner.get(), 11, 100, b11.revision ).outcome.toStdString(), "NOT_COMPLETE" );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM autoflowGMPReportEsign" ).toStdString(), "2" );

   const auto r = US_GmpEsignSave::archive( &db, 12, 101, b12.revision );
   ASSERT_EQ( r.outcome.toStdString(), "SAVED" ) << db.lastError().toStdString();
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM autoflowGMPReportEsign WHERE ID = 12" ).toStdString(), "0" );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM autoflowGMPReportEsignHistory WHERE ID = 12" ).toStdString(), "1" );
}

TEST_F( UsGmpEsignLive, AFailedHistoryCopyKeepsTheRecordOnBothPaths )
{
   ASSERT_TRUE( run( dbName,
      "CREATE TRIGGER gesg_fail BEFORE INSERT ON autoflowGMPReportEsignHistory FOR EACH ROW SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = 'injected'" ) );

   const auto base = US_GmpEsignSave::readBase( &db, 101 );
   const auto r    = US_GmpEsignSave::archive( &db, 12, 101, base.revision );
   EXPECT_EQ( r.outcome.toStdString(), "WRITE_FAILED" );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM autoflowGMPReportEsign WHERE ID = 12" ).toStdString(), "1" );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM operationRecord" ).toStdString(), "0" );

   // The legacy sequence the desktop falls back to stops at the failed copy and does not delete
   const auto legacy = US_GmpEsignSave::archiveLegacy( &db, 12 );
   EXPECT_FALSE( legacy.done );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM autoflowGMPReportEsign WHERE ID = 12" ).toStdString(), "1" );
}

TEST_F( UsGmpEsignLive, TheLegacyProceduresRefuseAnUnrelatedPerson )
{
   auto other = as( kOtherGuid );
   EXPECT_EQ( other->statusQuery( QStringList{ "delete_gmp_review_record_by_id", "12" } ), (int) IUS_DB2::NOTPERMITTED );
   EXPECT_EQ( other->statusQuery( QStringList{ "new_gmp_review_history_record", "12" } ), (int) IUS_DB2::NOTPERMITTED );
   EXPECT_EQ( other->statusQuery( QStringList{ "update_gmp_review_record_by_esigner", "11", "100", "{}", "YES" } ), (int) IUS_DB2::NOTPERMITTED );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM autoflowGMPReportEsign" ).toStdString(), "2" );
   EXPECT_EQ( scalar( "SELECT eSignStatusAll FROM autoflowGMPReportEsign WHERE ID = 11" ).toStdString(), "NO" );

   // A person who signed may move a fully signed record the old way
   const auto moved = US_GmpEsignSave::archiveLegacy( &db, 12 );
   EXPECT_TRUE( moved.done ) << moved.text.toStdString();
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM autoflowGMPReportEsignHistory WHERE ID = 12" ).toStdString(), "1" );
}

TEST_F( UsGmpEsignLive, WithoutTheCapabilityCheckTheDesktopStaysOnTheLegacyProcedures )
{
   ASSERT_TRUE( run( dbName, "DROP PROCEDURE gmp_review_capabilities" ) );
   EXPECT_EQ( US_GmpEsignSave::Legacy, US_GmpEsignSave::chooseMode( &db ) );
   EXPECT_FALSE( US_GmpEsignSave::readBase( &db, 100 ).valid );

   // The head of to_sign may still write the whole JSON through the old procedure
   const QString json = "{\"to_sign\":[\"5. T, second\"],\"signed\":[{\"3. T, first\":{\"Comment\":\"\",\"Decision\":\"Approve\",\"timeDate\":\"t\"}}]}";
   EXPECT_EQ( db.statusQuery( QStringList{ "update_gmp_review_record_by_esigner", "11", "100", json, "NO" } ), (int) IUS_DB2::OK );
   EXPECT_EQ( scalar( "SELECT JSON_LENGTH( eSignStatusJson, '$.signed' ) FROM autoflowGMPReportEsign WHERE ID = 11" ).toStdString(), "1" );
}
#endif
} // namespace
