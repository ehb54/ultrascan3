//! \file test_us_db2_charset.cpp
// Text outside ASCII reaches the server and comes back unchanged.
//
// US_DB2 talks to the server in utf8mb4, so a name such as Müller is stored
// as Müller in a latin1 column and in a utf8mb4 one, and characters latin1
// lacks (Greek, emoji) are kept where the column can hold them.
//
// They need a MariaDB or MySQL server and skip without one.  Set
//   US3_TEST_DB_HOST      host or host:port
//   US3_TEST_DB_NAME      a scratch database; the test creates its own table
//                         and function
//   US3_TEST_DB_USER      needs CREATE and CREATE ROUTINE on that database
//   US3_TEST_DB_PASSWORD
// The login test also needs CREATE USER and skips without it.
//
// US_DB2 always connects over TLS, with etc/mysql/ca-cert.pem as its CA and
// no client certificate, so the server must have TLS on.
//
// The checks are one test case because they share a table and a function, and
// ctest runs test cases in parallel.

#include <gtest/gtest.h>

#include "us_db2.h"

#include <QString>
#include <QStringList>

namespace
{
#ifndef NO_DB
const char* const table        = "us3_test_charset";
const char* const echoFunction = "us3_test_charset_echo";

// Latin-1 letters, Greek and an emoji: what latin1 holds, and what it does not.
const QString     latin1Text = QString::fromUtf8( "J\xC3\xBCrgen M\xC3\xBCller, caf\xC3\xA9" );
const QString     wideText   = QString::fromUtf8( "M\xC3\xBCller \xCE\x94G \xF0\x9F\x98\x80" );

class US_DB2_LiveCharset : public ::testing::Test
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

         db.rawQuery( QString( "DROP TABLE IF EXISTS %1" ).arg( table ) );
         db.rawQuery( QString( "CREATE TABLE %1 ( id INT PRIMARY KEY, "
                               "l TEXT CHARACTER SET latin1, u TEXT CHARACTER SET utf8mb4 ) ENGINE=InnoDB" )
                         .arg( table ) );
         ASSERT_TRUE( db.lastError().isEmpty() ) << db.lastError().toStdString();
         db.rawQuery( QString( "DROP FUNCTION IF EXISTS %1" ).arg( echoFunction ) );
         db.rawQuery( QString( "CREATE FUNCTION %1( g TEXT CHARACTER SET utf8mb4, p TEXT CHARACTER SET utf8mb4, "
                               "v TEXT CHARACTER SET utf8mb4 ) RETURNS TEXT CHARACTER SET utf8mb4 "
                               "RETURN CONCAT_WS( '|', g, p, v )" )
                         .arg( echoFunction ) );
         ASSERT_TRUE( db.lastError().isEmpty() ) << db.lastError().toStdString();
      }

      void TearDown() override
      {
         if ( db.isConnected() )
         {
            db.rawQuery( QString( "DROP TABLE IF EXISTS %1" ).arg( table ) );
            db.rawQuery( QString( "DROP FUNCTION IF EXISTS %1" ).arg( echoFunction ) );
         }
      }

      QString scalar( const QString& sql )
      {
         db.rawQuery( sql );
         if ( !db.next() )
         {
            ADD_FAILURE() << sql.toStdString() << ": " << db.lastError().toStdString();
            return QString();
         }
         return db.value( 0 ).toString();
      }

      US_DB2 db;
};

TEST_F( US_DB2_LiveCharset, TextOutsideAsciiArrivesAndComesBackUnchanged )
{
   // The connection is utf8mb4
   EXPECT_EQ( scalar( "SELECT CONCAT_WS( ',', @@character_set_client, @@character_set_connection, "
                      "@@character_set_results )" ),
              "utf8mb4,utf8mb4,utf8mb4" );

   // Stored as the characters sent, in a latin1 and a utf8mb4 column
   db.rawQuery( QString( "INSERT INTO %1 VALUES ( 1, '%2', '%3' )" ).arg( table, latin1Text, wideText ) );
   ASSERT_TRUE( db.lastError().isEmpty() ) << db.lastError().toStdString();

   EXPECT_EQ( scalar( QString( "SELECT l FROM %1 WHERE id = 1" ).arg( table ) ), latin1Text );
   EXPECT_EQ( scalar( QString( "SELECT u FROM %1 WHERE id = 1" ).arg( table ) ), wideText );
   // The latin1 column holds latin1 bytes, not UTF-8 read as latin1
   EXPECT_EQ( scalar( QString( "SELECT HEX( l ) FROM %1 WHERE id = 1" ).arg( table ) ),
              QString( latin1Text.toLatin1().toHex().toUpper() ) );
   EXPECT_EQ( scalar( QString( "SELECT HEX( u ) FROM %1 WHERE id = 1" ).arg( table ) ),
              QString( wideText.toUtf8().toHex().toUpper() ) );

   // A composed call sends its guid, password and arguments unchanged
   const QString guid     = QString::fromUtf8( "g\xC3\xBC" );
   const QString password = QString::fromUtf8( "p\xC3\xA4ss \xCE\xA9" );
   db.rawQuery( US_DB2::composeQuery( "SELECT", QStringList() << echoFunction << wideText, guid, password ) );
   ASSERT_TRUE( db.next() ) << db.lastError().toStdString();
   EXPECT_EQ( db.value( 0 ).toString(), QStringList( { guid, password, wideText } ).join( "|" ) );
}
// A database account whose name and password are outside ASCII can log in.
TEST( US_DB2_LiveCharsetLogin, UserAndPasswordOutsideAsciiLogIn )
{
   const QString host     = qEnvironmentVariable( "US3_TEST_DB_HOST" );
   const QString name     = qEnvironmentVariable( "US3_TEST_DB_NAME" );
   const QString user     = qEnvironmentVariable( "US3_TEST_DB_USER" );
   const QString password = qEnvironmentVariable( "US3_TEST_DB_PASSWORD" );
   if ( host.isEmpty() || name.isEmpty() || user.isEmpty() )
   {
      GTEST_SKIP() << "US3_TEST_DB_HOST, US3_TEST_DB_NAME and US3_TEST_DB_USER not set";
   }

   const QString loginUser     = QString::fromUtf8( "us3_t\xC3\xA9st_login" );
   const QString loginPassword = QString::fromUtf8( "p\xC3\xA4ss \xCE\xA9" );
   const QString account       = QString( "'%1'@'%'" ).arg( loginUser );

   US_DB2        admin;
   QString       error;
   ASSERT_TRUE( admin.connect( host, name, user, password, error ) ) << error.toStdString();
   admin.rawQuery( "DROP USER IF EXISTS " + account );
   admin.rawQuery( QString( "CREATE USER %1 IDENTIFIED BY '%2'" ).arg( account, loginPassword ) );
   if ( admin.lastError().contains( "Access denied" ) )
   {
      GTEST_SKIP() << "US3_TEST_DB_USER cannot create users: " << admin.lastError().toStdString();
   }
   ASSERT_TRUE( admin.lastError().isEmpty() ) << admin.lastError().toStdString();

   US_DB2 probe;
   EXPECT_TRUE( probe.test_db_connection( host, "", loginUser, loginPassword, error ) ) << error.toStdString();

   // A refused password does not stop the same object logging in afterwards
   US_DB2 login;
   EXPECT_FALSE( login.connect( host, "", loginUser, "wrong", error ) );
   EXPECT_TRUE( login.connect( host, "", loginUser, loginPassword, error ) ) << error.toStdString();
   if ( login.isConnected() )
   {
      login.rawQuery( "SELECT CURRENT_USER()" );
      if ( login.next() )
      {
         EXPECT_EQ( login.value( 0 ).toString(), loginUser + "@%" );
      }
      else
      {
         ADD_FAILURE() << login.lastError().toStdString();
      }
   }

   admin.rawQuery( "DROP USER IF EXISTS " + account );
}
#endif
} // namespace
