//! \file test_us_db2_roundtrip.cpp
// Values composed by US_DB2::composeQuery() reach the server unchanged.
//
// Each case sends a value, plus a guid and password that need escaping too,
// to a function that hands its three arguments straight back.  If the server
// returns what was sent, the escaping matches how it reads a literal.
//
// They need a MariaDB or MySQL server and skip without one.  Set
//   US3_TEST_DB_HOST      host or host:port
//   US3_TEST_DB_NAME      a scratch database; the test creates its own function
//   US3_TEST_DB_USER      needs CREATE ROUTINE on that database
//   US3_TEST_DB_PASSWORD
//
// US_DB2 always connects over TLS, with etc/mysql/ca-cert.pem as its CA and
// no client certificate, so the server must have TLS on.  Some client
// libraries also check that the server certificate chains to that CA.
// Without that the connect fails and the test fails rather than skip.

#include <gtest/gtest.h>

#include "us_db2.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

namespace
{
#ifndef NO_DB
const char* const echoFunction = "us3_test_echo";

class US_DB2_LiveRoundTrip : public ::testing::Test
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

         db.rawQuery( QString( "DROP FUNCTION IF EXISTS %1" ).arg( echoFunction ) );
         db.rawQuery( QString( "CREATE FUNCTION %1( g TEXT, p TEXT, v LONGTEXT ) RETURNS LONGTEXT "
                               "RETURN JSON_ARRAY( g, p, v )" )
                         .arg( echoFunction ) );
      }

      void TearDown() override
      {
         if ( db.isConnected() )
         {
            db.rawQuery( QString( "DROP FUNCTION IF EXISTS %1" ).arg( echoFunction ) );
         }
      }

      //! The guid, password and value as the server received them.
      QStringList echoed( const QString& guid, const QString& password, const QString& value )
      {
         db.rawQuery( US_DB2::composeQuery( "SELECT", QStringList() << echoFunction << value, guid, password ) );
         if ( !db.next() )
         {
            ADD_FAILURE() << db.lastError().toStdString();
            return QStringList();
         }

         QStringList received;
         for ( const QJsonValue& item : QJsonDocument::fromJson( db.value( 0 ).toString().toUtf8() ).array() )
         {
            received << item.toString();
         }
         return received;
      }

      US_DB2 db;
};

TEST_F( US_DB2_LiveRoundTrip, EscapedValuesArriveAsSent )
{
   const QString     guid     = "guid'\\";
   const QString     password = "pa\\ss'word\\";

   const QStringList values = {
      "O'Brien",
      "C:\\data\\new\\run1.auc",
      "a\\'b",
      "trailing\\",
      "line1\nline2\ttab\r",
      "100% _under_score",
      QString( "nul" ) + QChar( '\0' ) + "inside",
      "<model desc='x' path=\"C:\\runs\\demo\"><v n='-0.2'/></model>",
   };

   for ( const QString& value : values )
   {
      EXPECT_EQ( echoed( guid, password, value ), QStringList() << guid << password << value ) << "value: " << value.toStdString();
   }
}

// Text is sent as UTF-8 over a utf8mb4 connection, so characters outside
// latin1 reach a utf8mb4 parameter unchanged.
TEST_F( US_DB2_LiveRoundTrip, NonLatin1TextReachesUtf8mb4Unchanged )
{
   db.rawQuery( "SELECT @@character_set_connection" );
   ASSERT_TRUE( db.next() ) << db.lastError().toStdString();
   EXPECT_EQ( db.value( 0 ).toString(), QString( "utf8mb4" ) );

   db.rawQuery( "DROP FUNCTION IF EXISTS us3_test_echo_utf8mb4" );
   db.rawQuery( "CREATE FUNCTION us3_test_echo_utf8mb4( g TEXT, p TEXT, v LONGTEXT CHARACTER SET utf8mb4 ) "
                "RETURNS LONGTEXT CHARACTER SET utf8mb4 RETURN v" );

   const QString value = QString::fromUtf8( "\xc3\x9c"
                                            "berpr\xc3\xbc"
                                            "ft \xce\xbc \xe6\x97\xa5\xe6\x9c\xac \xf0\x9f\x98\x80" );
   db.rawQuery( US_DB2::composeQuery( "SELECT", QStringList() << "us3_test_echo_utf8mb4" << value, "g", "p" ) );
   ASSERT_TRUE( db.next() ) << db.lastError().toStdString();
   EXPECT_EQ( db.value( 0 ).toString(), value );

   db.rawQuery( "DROP FUNCTION IF EXISTS us3_test_echo_utf8mb4" );
}

// A latin1 parameter receives latin1 characters as themselves, and refuses
// the others rather than taking something else.
TEST_F( US_DB2_LiveRoundTrip, Latin1TargetKeepsLatin1AndRefusesTheRest )
{
   db.rawQuery( "SET SESSION sql_mode = 'STRICT_TRANS_TABLES'" );
   db.rawQuery( "DROP FUNCTION IF EXISTS us3_test_hex_latin1" );
   db.rawQuery( "CREATE FUNCTION us3_test_hex_latin1( g TEXT, p TEXT, v TEXT CHARACTER SET latin1 ) "
                "RETURNS TEXT RETURN HEX( v )" );

   const QString latin1 = QString::fromUtf8( "\xc3\x9c"
                                             "berpr\xc3\xbc"
                                             "ft \xc3\xa9 \xc2\xb5 \xc2\xb0" );
   db.rawQuery( US_DB2::composeQuery( "SELECT", QStringList() << "us3_test_hex_latin1" << latin1, "g", "p" ) );
   ASSERT_TRUE( db.next() ) << db.lastError().toStdString();
   EXPECT_EQ( db.value( 0 ).toString(), QString( latin1.toLatin1().toHex().toUpper() ) );

   db.rawQuery(
      US_DB2::composeQuery( "SELECT", QStringList() << "us3_test_hex_latin1" << QString::fromUtf8( "\xe6\x97\xa5" ), "g", "p" ) );
   EXPECT_FALSE( db.next() );
   EXPECT_TRUE( db.lastError().contains( "Incorrect string value" ) ) << db.lastError().toStdString();

   db.rawQuery( "DROP FUNCTION IF EXISTS us3_test_hex_latin1" );
}

// Blobs travel as bytes over the utf8mb4 connection, and a download whose
// record does not exist reports it instead of crashing.
class US_DB2_LiveBlob : public US_DB2_LiveRoundTrip
{
   protected:
      void SetUp() override
      {
         US_DB2_LiveRoundTrip::SetUp();
         if ( IsSkipped() || HasFatalFailure() )
         {
            return;
         }
         ASSERT_TRUE( work.isValid() );
         drop();
         db.rawQuery( "CREATE TABLE us3_test_blob ( id INT PRIMARY KEY, data LONGBLOB )" );
         db.rawQuery( "INSERT INTO us3_test_blob VALUES ( 1, NULL )" );
         db.rawQuery( "CREATE PROCEDURE us3_test_blob_up( g TEXT, p TEXT, i INT, d LONGBLOB, c CHAR(33) ) "
                      "BEGIN "
                      "  IF MD5( d ) <> c THEN SELECT 106 AS status; "
                      "  ELSE UPDATE us3_test_blob SET data = d WHERE id = i; SELECT 0 AS status; END IF; "
                      "END" );
         db.rawQuery( "CREATE PROCEDURE us3_test_blob_down( g TEXT, p TEXT, i INT ) "
                      "BEGIN "
                      "  IF ( SELECT COUNT(*) FROM us3_test_blob WHERE id = i ) <> 1 THEN SELECT 301 AS status; "
                      "  ELSE SELECT 0 AS status; SELECT data, MD5( data ) FROM us3_test_blob WHERE id = i; END IF; "
                      "END" );
         ASSERT_EQ( db.lastErrno(), 0 ) << db.lastError().toStdString();
      }

      void TearDown() override
      {
         if ( db.isConnected() )
         {
            drop();
         }
         US_DB2_LiveRoundTrip::TearDown();
      }

      void drop()
      {
         db.rawQuery( "DROP PROCEDURE IF EXISTS us3_test_blob_up" );
         db.rawQuery( "DROP PROCEDURE IF EXISTS us3_test_blob_down" );
         db.rawQuery( "DROP TABLE IF EXISTS us3_test_blob" );
      }

      QTemporaryDir work;
};

TEST_F( US_DB2_LiveBlob, EveryByteValueRoundTrips )
{
   QByteArray bytes;
   for ( int repeat = 0; repeat < 4; ++repeat )
   {
      for ( int b = 0; b < 256; ++b )
      {
         bytes.append( char( b ) );
      }
   }
   // Sequences that are valid UTF-8 and ones that are not.
   bytes += QByteArray::fromHex( "c3bc e697a5 f09f9880 c3 e6 97 ff fe 80 bf 5c27 00" );

   const QString up = work.filePath( "up.bin" );
   QFile         out( up );
   ASSERT_TRUE( out.open( QIODevice::WriteOnly ) );
   out.write( bytes );
   out.close();

   ASSERT_EQ( db.writeBlobToDB( up, "us3_test_blob_up", 1 ), 0 ) << db.lastError().toStdString();

   const QString down = work.filePath( "down.bin" );
   ASSERT_EQ( db.readBlobFromDB( down, "us3_test_blob_down", 1 ), 0 ) << db.lastError().toStdString();
   QFile in( down );
   ASSERT_TRUE( in.open( QIODevice::ReadOnly ) );
   EXPECT_EQ( in.readAll(), bytes );
}

TEST_F( US_DB2_LiveBlob, MissingRecordReportsNoRows )
{
   const QString down = work.filePath( "missing.bin" );
   EXPECT_EQ( db.readBlobFromDB( down, "us3_test_blob_down", 2 ), int( US_DB2::NOROWS ) );
   EXPECT_FALSE( QFile::exists( down ) );

   // The connection is still usable afterwards.
   db.rawQuery( "SELECT 1" );
   ASSERT_TRUE( db.next() ) << db.lastError().toStdString();
   EXPECT_EQ( db.value( 0 ).toInt(), 1 );
}

// The server's code for each statement, so a caller running its own SQL can
// tell a duplicate key, a lock wait timeout and a lost connection apart.
TEST_F( US_DB2_LiveBlob, ServerErrnoNamesEachStatementsError )
{
   db.rawQuery( "INSERT INTO us3_test_blob VALUES ( 1, NULL )" );
   EXPECT_EQ( db.lastServerErrno(), 1062 );
   db.rawQuery( "SELECT 1" );
   EXPECT_EQ( db.lastServerErrno(), 0 );
   db.rawQuery( "SELECT * FROM us3_test_no_such_table" );
   EXPECT_EQ( db.lastServerErrno(), 1146 );

   // A statement refused without being sent.
   QString error;
   EXPECT_FALSE( db.commitTransaction( error ) );
   EXPECT_EQ( db.lastServerErrno(), -1 );

   // A lock another connection holds.
   US_DB2 other;
   ASSERT_TRUE( other.connect( qEnvironmentVariable( "US3_TEST_DB_HOST" ),
                               qEnvironmentVariable( "US3_TEST_DB_NAME" ),
                               qEnvironmentVariable( "US3_TEST_DB_USER" ),
                               qEnvironmentVariable( "US3_TEST_DB_PASSWORD" ),
                               error ) )
      << error.toStdString();
   ASSERT_TRUE( other.beginTransaction( error ) ) << error.toStdString();
   other.rawQuery( "SELECT * FROM us3_test_blob WHERE id = 1 FOR UPDATE" );
   db.rawQuery( "SET SESSION innodb_lock_wait_timeout = 1" );
   ASSERT_TRUE( db.beginTransaction( error ) ) << error.toStdString();
   db.rawQuery( "SELECT * FROM us3_test_blob WHERE id = 1 FOR UPDATE" );
   EXPECT_EQ( db.lastServerErrno(), 1205 );
   EXPECT_TRUE( db.rollbackTransaction( error ) ) << error.toStdString();
   EXPECT_EQ( db.lastServerErrno(), 0 );
   EXPECT_TRUE( other.rollbackTransaction( error ) );

   // A connection the server killed.
   db.rawQuery( "SELECT CONNECTION_ID()" );
   ASSERT_TRUE( db.next() );
   other.rawQuery( "KILL CONNECTION " + db.value( 0 ).toString() );
   db.rawQuery( "SELECT 1" );
   // MariaDB Connector/C can report the killed TLS socket as CR_SSL_CONNECTION_ERROR.
   const int code = db.lastServerErrno();
   EXPECT_TRUE( code == 2013 || code == 2006 || code == 2026 ) << code;
   EXPECT_FALSE( db.lastError().isEmpty() );
   EXPECT_FALSE( db.next() );

}

TEST_F( US_DB2_LiveRoundTrip, TheServersOwnErrorNumberIsKeptForARefusedStatement )
{
   EXPECT_EQ( 0, db.lastFailure().serverCode );

   // An unknown procedure is error 1305, in whatever language the server writes its messages
   const int status = db.statusQuery( QStringList() << "us3_test_no_such_procedure" );
   EXPECT_NE( static_cast<int>( IUS_DB2::OK ), status );
   EXPECT_EQ( 1305, db.lastFailure().serverCode );

   // The next statement that runs clears it
   db.rawQuery( "SELECT 1" );
   EXPECT_EQ( 0, db.lastFailure().serverCode );
}
#endif
} // namespace
