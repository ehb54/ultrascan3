//! \file test_us_db2_blob_read.cpp
// US_DB2::readBlobFromDB() against a live server.
//
// Stand-in download procedures answer the ways the US3 ones can: a status and
// the data, a refusal with only a status, and an OK status without data.
//
// It needs a MariaDB or MySQL server and skips without one.  Set
//   US3_TEST_DB_HOST      host or host:port
//   US3_TEST_DB_NAME      a scratch database; the test creates its own
//                         procedures, and last_error() where it is missing
//   US3_TEST_DB_USER      needs CREATE ROUTINE on that database
//   US3_TEST_DB_PASSWORD
//
// US_DB2 always connects over TLS, with etc/mysql/ca-cert.pem as its CA and
// no client certificate, so the server must have TLS on.
//
// The checks are one test case because they share the procedures, and ctest
// runs test cases in parallel.

#include <gtest/gtest.h>

#include "us_db2.h"

#include <QFile>
#include <QString>
#include <QTemporaryDir>

namespace
{
#ifndef NO_DB
const char* const dataProcedure     = "us3_test_blob_read_data";
const char* const refusedProcedure  = "us3_test_blob_read_refused";
const char* const noSetProcedure    = "us3_test_blob_read_no_set";
const char* const emptySetProcedure = "us3_test_blob_read_empty_set";
const char* const badSumProcedure   = "us3_test_blob_read_bad_sum";

// Bytes a text transfer would change: NUL, 0xFF, a quote and a backslash.
const QByteArray  blobBytes( "\x00\xFF'\\\xC3", 5 );

class US_DB2_LiveBlobRead : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         const QString host     = qEnvironmentVariable( "US3_TEST_DB_HOST" );
         const QString name     = qEnvironmentVariable( "US3_TEST_DB_NAME" );
         const QString user     = qEnvironmentVariable( "US3_TEST_DB_USER" );
         const QString password = qEnvironmentVariable( "US3_TEST_DB_PASSWORD" );
         if ( host.isEmpty() || name.isEmpty() || user.isEmpty() )
         {
            GTEST_SKIP() << "US3_TEST_DB_HOST, US3_TEST_DB_NAME and US3_TEST_DB_USER not set";
         }

         QString error;
         ASSERT_TRUE( db.connect( host, name, user, password, error ) ) << error.toStdString();
         connected = true;

         // Each takes (guid, password, id), as composeQuery() sends them.
         const QString hex    = QString( blobBytes.toHex() );
         const QString header = "CREATE PROCEDURE %1( g TEXT, p TEXT, i INT ) BEGIN ";
         create( dataProcedure,
                 header + QString( "SELECT 0 AS status; SELECT UNHEX( '%1' ), MD5( UNHEX( '%1' ) ); END" ).arg( hex ) );
         create( refusedProcedure, header + "SET @US3_LAST_ERROR = CONCAT( 'no record ', i ); SELECT 509 AS status; END" );
         create( noSetProcedure, header + "SELECT 0 AS status; END" );
         create( emptySetProcedure, header + "SELECT 0 AS status; SELECT 'd', 'c' FROM DUAL WHERE FALSE; END" );
         create( badSumProcedure, header + QString( "SELECT 0 AS status; SELECT UNHEX( '%1' ), 'not the sum'; END" ).arg( hex ) );

         // The US3 schema's function, created only where it is missing.
         db.rawQuery( "SELECT COUNT(*) FROM information_schema.ROUTINES WHERE ROUTINE_SCHEMA = DATABASE() "
                      "AND ROUTINE_NAME = 'last_error'" );
         ASSERT_TRUE( db.next() );
         createdLastError = db.value( 0 ).toInt() == 0;
         if ( createdLastError )
         {
            db.rawQuery( "CREATE FUNCTION last_error() RETURNS TEXT NO SQL RETURN @US3_LAST_ERROR" );
            ASSERT_TRUE( db.lastError().isEmpty() ) << db.lastError().toStdString();
         }
      }

      void TearDown() override
      {
         if ( !connected )
         {
            return;
         }
         for ( const char* const procedure :
               { dataProcedure, refusedProcedure, noSetProcedure, emptySetProcedure, badSumProcedure } )
         {
            db.rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( procedure ) );
         }
         if ( createdLastError )
         {
            db.rawQuery( "DROP FUNCTION IF EXISTS last_error" );
         }
      }

      void create( const char* procedure, const QString& statement )
      {
         db.rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( procedure ) );
         db.rawQuery( statement.arg( procedure ) );
         ASSERT_TRUE( db.lastError().isEmpty() ) << db.lastError().toStdString();
      }

      US_DB2 db;
      bool   connected        = false;
      bool   createdLastError = false;
};

TEST_F( US_DB2_LiveBlobRead, ReportsEveryAnswerOfADownloadProcedure )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );

   // A status and the data: the file holds every byte
   const QString stored = dir.filePath( "stored" );
   ASSERT_EQ( db.readBlobFromDB( stored, dataProcedure, 7 ), IUS_DB2::OK ) << db.lastError().toStdString();
   QFile file( stored );
   ASSERT_TRUE( file.open( QIODevice::ReadOnly ) );
   EXPECT_EQ( file.readAll(), blobBytes );
   file.close();

   // A refusal sends only a status: the procedure's reason is reported
   const QString refused = dir.filePath( "refused" );
   EXPECT_EQ( db.readBlobFromDB( refused, refusedProcedure, 7 ), IUS_DB2::NO_RAWDATA );
   EXPECT_EQ( db.lastErrno(), IUS_DB2::NO_RAWDATA );
   EXPECT_EQ( db.lastError(), "no record 7" );
   EXPECT_FALSE( QFile::exists( refused ) );

   // The reason of one refusal does not stay for the next read
   ASSERT_EQ( db.readBlobFromDB( stored, dataProcedure, 7 ), IUS_DB2::OK );
   EXPECT_TRUE( db.lastError().isEmpty() ) << db.lastError().toStdString();

   // An OK status without a data set is not a successful read
   const QString noSet = dir.filePath( "no_set" );
   EXPECT_EQ( db.readBlobFromDB( noSet, noSetProcedure, 7 ), IUS_DB2::NOROWS );
   EXPECT_TRUE( db.lastError().contains( "returned no data" ) ) << db.lastError().toStdString();
   EXPECT_FALSE( QFile::exists( noSet ) );

   // Neither is an OK status with an empty data set
   const QString emptySet = dir.filePath( "empty_set" );
   EXPECT_EQ( db.readBlobFromDB( emptySet, emptySetProcedure, 7 ), IUS_DB2::NOROWS );
   EXPECT_TRUE( db.lastError().contains( "returned no data" ) ) << db.lastError().toStdString();
   EXPECT_FALSE( QFile::exists( emptySet ) );

   // Data that does not match its checksum is not written
   const QString badSum = dir.filePath( "bad_sum" );
   EXPECT_EQ( db.readBlobFromDB( badSum, badSumProcedure, 7 ), IUS_DB2::BAD_CHECKSUM );
   EXPECT_FALSE( QFile::exists( badSum ) );

   // The connection still answers after each of them
   db.rawQuery( "SELECT 1" );
   ASSERT_TRUE( db.next() ) << db.lastError().toStdString();
   EXPECT_EQ( db.value( 0 ).toInt(), 1 );
}
#endif
} // namespace
