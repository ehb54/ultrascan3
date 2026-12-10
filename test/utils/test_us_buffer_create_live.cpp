//! \file test_us_buffer_create_live.cpp
// US_BufferCreate through the real US_DB2 and the real procedures, against a scratch database.
//
// It needs a MariaDB server with TLS and a us3_sql checkout; it skips without them.
//   US3_TEST_DB_HOST           host:port
//   US3_TEST_DB_ROOT_PASSWORD  root password; root creates and drops a uniquely named scratch database
//   US3_TEST_SQL_DIR           the us3_sql directory (us3.sql, us3_procedures.sql, ...)
//   US3_TEST_MYSQL             the mysql client command (default: mysql)

#include <gtest/gtest.h>

#include "us_buffer.h"
#include "us_buffer_create.h"
#include "us_db2.h"
#include "us_settings.h"

#include <QDir>
#include <QProcess>
#include <QUuid>

namespace
{
#ifndef NO_DB
const QString kOwnerGuid = "00000000-0000-4000-8000-000000000002";
const QString kOtherGuid = "00000000-0000-4000-8000-000000000003";
const QString kPw        = "analyst-pw";

class UsBufferCreateLive : public ::testing::Test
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

         dbName = "us3_bufc_" + QUuid::createUuid().toString( QUuid::Id128 ).left( 12 );
         ASSERT_TRUE( run( "", "CREATE DATABASE `" + dbName + "`" ) );
         created = true;
         ASSERT_TRUE( load( "us3.sql", "SET FOREIGN_KEY_CHECKS=0" ) );
         ASSERT_TRUE( load( "us3_procedures.sql" ) );
         ASSERT_TRUE( load( "us3_counter_reset.sql" ) );

         ASSERT_TRUE( run( dbName,
            "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, userNamePAM ) "
            "VALUES ( 2, '" + kOwnerGuid + "', 'a', 'b', 'a@example.org', MD5( '" + kPw + "' ), 1, 2, 'NONE', 'a' ),"
            "( 3, '" + kOtherGuid + "', 'c', 'd', 'c@example.org', MD5( '" + kPw + "' ), 1, 2, 'NONE', 'c' );" ) );

         QString error;
         ASSERT_TRUE( db.connectAuthenticated( host, dbName, "root", rootPw, kOwnerGuid, kPw, error ) ) << error.toStdString();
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

      static US_BufferCreate::Request request( const QString& guid )
      {
         US_BufferCreate::Request r;
         r.guid           = guid;
         r.description    = "Salt";
         r.componentIDs   = { "70" };
         r.concentrations = { 150.0 };
         r.actorID        = 2;
         r.ownerID        = 2;
         return r;
      }

      US_DB2  db;
      QString host, rootPw, sqlDir, mysql, dbName;
      bool    created = false;
};

TEST_F( UsBufferCreateLive, CreatesAndReadsBackUsingOnlyUtils )
{
   const QString guid   = "bbbbbbbb-1111-2222-3333-444444444444";
   auto          result = US_BufferCreate::create( &db, request( guid ) );
   ASSERT_EQ( US_BufferCreate::Created, result.status ) << result.error.toStdString();

   US_Buffer read;
   ASSERT_TRUE( read.readFromDB( &db, QString::number( result.bufferID ) ) );
   EXPECT_EQ( guid, read.GUID );
   EXPECT_EQ( QString( "Salt" ), read.description );
   EXPECT_NEAR( result.density, read.density, 1e-5 );
   EXPECT_NEAR( result.viscosity, read.viscosity, 1e-4 );
   EXPECT_EQ( 1, read.component.size() );
   EXPECT_NEAR( 150.0, read.concentration.first(), 1e-4 );
   EXPECT_EQ( QString( "2" ), scalar( "SELECT personID FROM bufferPerson WHERE bufferID = " + QString::number( result.bufferID ) ) );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT private FROM bufferPerson WHERE bufferID = " + QString::number( result.bufferID ) ) );
}

TEST_F( UsBufferCreateLive, RefusesAnExistingGuidAndLeavesTheFirstUntouched )
{
   const QString guid  = "bbbbbbbb-1111-2222-3333-444444444445";
   auto          first = US_BufferCreate::create( &db, request( guid ) );
   ASSERT_EQ( US_BufferCreate::Created, first.status ) << first.error.toStdString();

   auto second = request( guid );
   second.description = "Changed";
   EXPECT_EQ( US_BufferCreate::DuplicateGuid, US_BufferCreate::create( &db, second ).status );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT COUNT(*) FROM buffer WHERE bufferGUID = '" + guid + "'" ) );
   EXPECT_EQ( QString( "Salt" ), scalar( "SELECT description FROM buffer WHERE bufferGUID = '" + guid + "'" ) );
}

TEST_F( UsBufferCreateLive, AMissingComponentLeavesNothingBehind )
{
   auto r         = request( "bbbbbbbb-1111-2222-3333-444444444446" );
   r.componentIDs = { "70", "999" };
   r.concentrations = { 150.0, 1.0 };
   EXPECT_EQ( US_BufferCreate::ComponentNotFound, US_BufferCreate::create( &db, r ).status );
   EXPECT_EQ( QString( "0" ), scalar( "SELECT COUNT(*) FROM buffer" ) );
}

TEST_F( UsBufferCreateLive, CreatingForAnotherOwnerIsRefusedBeforeAnyWrite )
{
   auto r    = request( "bbbbbbbb-1111-2222-3333-444444444447" );
   r.ownerID = 3;
   EXPECT_EQ( US_BufferCreate::NotPermitted, US_BufferCreate::create( &db, r ).status );
   EXPECT_EQ( QString( "0" ), scalar( "SELECT COUNT(*) FROM buffer" ) );
}

// What the procedure itself allows, for the access table: a verified non-admin can
// insert a buffer owned by someone else, but then cannot add its components, so the
// whole create rolls back.
TEST_F( UsBufferCreateLive, ProceduresRefuseAnotherOwnersComponentsAndTheCreateRollsBack )
{
   US_Buffer buffer;
   buffer.GUID        = "bbbbbbbb-1111-2222-3333-444444444448";
   buffer.description = "Salt";
   buffer.component << US_BufferComponent();
   buffer.component[ 0 ].componentID = "70";
   buffer.concentration << 150.0;
   int     id = 0;
   QString error;
   EXPECT_EQ( US_BufferCreate::DbFailed, US_BufferCreate::insertBuffer( &db, buffer, 3, true, id, &error ) );
   EXPECT_EQ( QString( "0" ), scalar( "SELECT COUNT(*) FROM buffer" ) );
}

TEST_F( UsBufferCreateLive, TheDesktopLocalFileIsNotWritten )
{
   const QString guid = "bbbbbbbb-1111-2222-3333-444444444449";
   ASSERT_EQ( US_BufferCreate::Created, US_BufferCreate::create( &db, request( guid ) ).status );
   bool newFile = true;
   US_Buffer::get_filename( US_Settings::dataDir() + "/buffers", guid, newFile );
   EXPECT_TRUE( newFile );
}
#endif
} // namespace
