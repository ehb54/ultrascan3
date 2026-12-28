//! \file test_us_db2_connect_authenticated.cpp
// US_DB2::connectAuthenticated() against a live server.
//
// The test installs a stand-in validate_user that accepts one password, so it
// needs a scratch database without the US3 procedures: when validate_user
// already exists the test skips rather than replace it.  Each test case
// installs and drops that procedure, so they must not run at the same time:
// ctest runs the database suite under one resource lock.
//
// It needs a MariaDB or MySQL server and skips without one.  Set
//   US3_TEST_DB_HOST      host or host:port
//   US3_TEST_DB_NAME      a scratch database
//   US3_TEST_DB_USER      needs CREATE ROUTINE on that database
//   US3_TEST_DB_PASSWORD
//
// US_DB2 always connects over TLS, with etc/mysql/ca-cert.pem as its CA and
// no client certificate, so the server must have TLS on.  Some client
// libraries also check that the server certificate chains to that CA.

#include <gtest/gtest.h>

#include "us_db2.h"

#include <QFile>
#include <QString>
#include <QTemporaryDir>

namespace
{
#ifndef NO_DB
// A password with characters latin1 lacks, which the stand-in also accepts.
const QString widePassword = QString::fromUtf8( "p\xC3\xA4ss \xCE\xA9 \xF0\x9F\x94\x91" );
class US_DB2_LiveConnectAuthenticated : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         host     = qEnvironmentVariable( "US3_TEST_DB_HOST" );
         name     = qEnvironmentVariable( "US3_TEST_DB_NAME" );
         user     = qEnvironmentVariable( "US3_TEST_DB_USER" );
         password = qEnvironmentVariable( "US3_TEST_DB_PASSWORD" );
         if ( host.isEmpty() || name.isEmpty() || user.isEmpty() )
         {
            GTEST_SKIP() << "US3_TEST_DB_HOST, US3_TEST_DB_NAME and US3_TEST_DB_USER not set";
         }

         QString error;
         ASSERT_TRUE( admin.connect( host, name, user, password, error ) ) << error.toStdString();

         admin.rawQuery( "SELECT COUNT(*) FROM information_schema.ROUTINES WHERE ROUTINE_SCHEMA = DATABASE() "
                         "AND ROUTINE_NAME = 'validate_user'" );
         ASSERT_TRUE( admin.next() );
         if ( admin.value( 0 ).toInt() != 0 )
         {
            GTEST_SKIP() << "validate_user already exists in " << name.toStdString();
         }

         // validate_user( guid, email, password ): a status row, then the
         // person's ID and email, as the US3 procedure returns them.
         admin.rawQuery( QString( "CREATE PROCEDURE validate_user( g TEXT, e TEXT, p TEXT CHARACTER SET utf8mb4 ) "
                                  "BEGIN "
                                  "  IF p = 'right' OR HEX( p ) = '%1' THEN "
                                  "    SET @US3_ID = 42; "
                                  "    SELECT 0 AS status; "
                                  "    SELECT 42 AS personID, 'tester@example.com' AS email; "
                                  "  ELSE "
                                  "    SET @US3_LAST_ERROR = 'stand-in refusal'; "
                                  "    SELECT 401 AS status; "
                                  "  END IF; "
                                  "END" )
                            .arg( QString( widePassword.toUtf8().toHex().toUpper() ) ) );
         ASSERT_TRUE( admin.lastError().isEmpty() ) << admin.lastError().toStdString();
         createdProcedure = true;

         // The US3 schema's function, created only where it is missing.
         admin.rawQuery( "SELECT COUNT(*) FROM information_schema.ROUTINES WHERE ROUTINE_SCHEMA = DATABASE() "
                         "AND ROUTINE_NAME = 'last_error'" );
         ASSERT_TRUE( admin.next() );
         createdLastError = admin.value( 0 ).toInt() == 0;
         if ( createdLastError )
         {
            admin.rawQuery( "CREATE FUNCTION last_error() RETURNS TEXT NO SQL RETURN @US3_LAST_ERROR" );
            ASSERT_TRUE( admin.lastError().isEmpty() ) << admin.lastError().toStdString();
         }
      }

      void TearDown() override
      {
         if ( createdProcedure )
         {
            admin.rawQuery( "DROP PROCEDURE IF EXISTS validate_user" );
            admin.rawQuery( "DROP PROCEDURE IF EXISTS us3_test_blob_password" );
         }
         if ( createdLastError )
         {
            admin.rawQuery( "DROP FUNCTION IF EXISTS last_error" );
         }
      }

      QString host;
      QString name;
      QString user;
      QString password;
      US_DB2  admin;
      bool    createdProcedure = false;
      bool    createdLastError = false;
};

TEST_F( US_DB2_LiveConnectAuthenticated, ConnectsOnlyWhenValidateUserAcceptsTheCredentials )
{
   US_DB2  accepted;
   QString error;
   ASSERT_TRUE( accepted.connectAuthenticated( host, name, user, password, "guid-1", "right", error ) ) << error.toStdString();

   accepted.rawQuery( "SELECT @US3_ID" );
   ASSERT_TRUE( accepted.next() );
   EXPECT_EQ( accepted.value( 0 ).toInt(), 42 );

   US_DB2 refused;
   error.clear();
   EXPECT_FALSE( refused.connectAuthenticated( host, name, user, password, "guid-1", "wrong", error ) );
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_FALSE( refused.isConnected() );

   // The refused object has no session left, so it can connect again
   error.clear();
   EXPECT_TRUE( refused.connectAuthenticated( host, name, user, password, "guid-1", "right", error ) ) << error.toStdString();
   EXPECT_TRUE( refused.isConnected() );

   // The settings check reports why the person was refused, and can be repeated
   US_DB2 check;
   error.clear();
   EXPECT_FALSE( check.test_secure_connection( host, name, user, password, "tester@example.com", "wrong", error ) );
   EXPECT_EQ( error, "stand-in refusal" );
   EXPECT_EQ( check.lastError(), "stand-in refusal" );
   error.clear();
   EXPECT_TRUE( check.test_secure_connection( host, name, user, password, "tester@example.com", "right", error ) )
      << error.toStdString();

   // The settings check sends a password outside latin1 unchanged too
   error.clear();
   EXPECT_TRUE( check.test_secure_connection( host, name, user, password, "tester@example.com", widePassword, error ) )
      << error.toStdString();

   // A check the server refused for its database password can be repeated
   US_DB2 retried;
   error.clear();
   EXPECT_FALSE( retried.test_secure_connection( host, name, user, password + "-wrong", "tester@example.com", "right", error ) );
   EXPECT_FALSE( error.isEmpty() );
   error.clear();
   EXPECT_TRUE( retried.test_secure_connection( host, name, user, password, "tester@example.com", "right", error ) )
      << error.toStdString();

   // A password outside latin1 is accepted, and a blob upload sends it unchanged
   US_DB2 wide;
   error.clear();
   ASSERT_TRUE( wide.connectAuthenticated( host, name, user, password, "guid-1", widePassword, error ) ) << error.toStdString();
   wide.rawQuery( "DROP PROCEDURE IF EXISTS us3_test_blob_password" );
   wide.rawQuery( "CREATE PROCEDURE us3_test_blob_password( g TEXT, p TEXT CHARACTER SET utf8mb4, i INT, d LONGBLOB, c TEXT ) "
                  "BEGIN SET @blob_password = HEX( p ), @blob_size = LENGTH( d ), @blob_sum = ( c = MD5( d ) ); "
                  "SELECT 0 AS status; END" );
   ASSERT_TRUE( wide.lastError().isEmpty() ) << wide.lastError().toStdString();
   QTemporaryDir dir;
   QFile         blob( dir.filePath( "blob" ) );
   ASSERT_TRUE( blob.open( QIODevice::WriteOnly ) );
   blob.write( QByteArray( "\x00\xFF'\\\xC3", 5 ) );
   blob.close();
   ASSERT_EQ( wide.writeBlobToDB( blob.fileName(), "us3_test_blob_password", 7 ), IUS_DB2::OK ) << wide.lastError().toStdString();
   wide.rawQuery( "SELECT CONCAT_WS( ',', @blob_password, @blob_size, @blob_sum )" );
   ASSERT_TRUE( wide.next() );
   EXPECT_EQ( wide.value( 0 ).toString(), QString( widePassword.toUtf8().toHex().toUpper() ) + ",5,1" );
}

TEST_F( US_DB2_LiveConnectAuthenticated, TheSettingsCheckLeavesNoSessionAndKeepsAnOpenOne )
{
   // The check can be repeated after a success, and the person's ID stays readable
   US_DB2  check;
   QString error;
   ASSERT_TRUE( check.test_secure_connection( host, name, user, password, "tester@example.com", "right", error ) )
      << error.toStdString();
   EXPECT_EQ( check.value( 0 ).toInt(), 42 );
   EXPECT_FALSE( check.isConnected() );
   error.clear();
   EXPECT_TRUE( check.test_secure_connection( host, name, user, password, "tester@example.com", "right", error ) )
      << error.toStdString();
   EXPECT_EQ( check.value( 0 ).toInt(), 42 );

   // The object can still open its own session after a check
   error.clear();
   EXPECT_TRUE( check.connect( host, name, user, password, error ) ) << error.toStdString();
   check.rawQuery( "SELECT 1" );
   EXPECT_TRUE( check.next() ) << check.lastError().toStdString();

   // An open session refuses the check and stays as it was, transaction included
   US_DB2 open;
   error.clear();
   ASSERT_TRUE( open.connect( host, name, user, password, error ) ) << error.toStdString();
   ASSERT_TRUE( open.beginTransaction( error ) ) << error.toStdString();
   open.rawQuery( "SET @us3_test_kept = CONNECTION_ID()" );
   error.clear();
   EXPECT_FALSE( open.test_secure_connection( host, name, user, password, "tester@example.com", "right", error ) );
   EXPECT_TRUE( error.contains( "already open" ) ) << error.toStdString();
   EXPECT_EQ( open.lastError().toStdString(), error.toStdString() );
   EXPECT_TRUE( open.isConnected() );
   open.rawQuery( "SELECT @us3_test_kept = CONNECTION_ID()" );
   ASSERT_TRUE( open.next() ) << open.lastError().toStdString();
   EXPECT_EQ( open.value( 0 ).toInt(), 1 );
   EXPECT_TRUE( open.commitTransaction( error ) ) << error.toStdString();
}

TEST_F( US_DB2_LiveConnectAuthenticated, AFailedSettingsCheckLeavesNoRowFromAnEarlierOne )
{
   US_DB2  check;
   QString error;
   ASSERT_TRUE( check.test_secure_connection( host, name, user, password, "tester@example.com", "right", error ) )
      << error.toStdString();
   EXPECT_EQ( check.value( 0 ).toInt(), 42 );
   EXPECT_EQ( check.lastErrno(), IUS_DB2::OK );

   // The server refuses the database password
   error.clear();
   EXPECT_FALSE( check.test_secure_connection( host, name, user, password + "-wrong", "tester@example.com", "right", error ) );
   EXPECT_FALSE( check.value( 0 ).isValid() );
   EXPECT_EQ( check.numRows(), -1 );
   EXPECT_EQ( check.lastErrno(), IUS_DB2::NOT_CONNECTED );

   // The server refuses the person
   error.clear();
   ASSERT_TRUE( check.test_secure_connection( host, name, user, password, "tester@example.com", "right", error ) )
      << error.toStdString();
   EXPECT_EQ( check.lastErrno(), IUS_DB2::OK );
   error.clear();
   EXPECT_FALSE( check.test_secure_connection( host, name, user, password, "tester@example.com", "wrong", error ) );
   EXPECT_FALSE( check.value( 0 ).isValid() );
   EXPECT_EQ( check.numRows(), -1 );
   EXPECT_EQ( check.lastErrno(), 401 );

   // A refused check on an open session keeps the status of its last statement
   US_DB2 open;
   error.clear();
   ASSERT_TRUE( open.connect( host, name, user, password, error ) ) << error.toStdString();
   EXPECT_EQ( open.statusQuery( "SELECT 301" ), 301 );
   EXPECT_FALSE( open.test_secure_connection( host, name, user, password, "tester@example.com", "right", error ) );
   EXPECT_EQ( open.lastErrno(), 301 );
}
#endif
} // namespace
