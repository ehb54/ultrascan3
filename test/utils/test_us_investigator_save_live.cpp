//! \file test_us_investigator_save_live.cpp
// The desktop investigator save through the real US_DB2 and the real procedures, against a scratch database.
//
// It needs a MariaDB server with TLS and the us3_sql checkout that holds save_investigator; it skips without them.
//   US3_TEST_DB_HOST           host:port
//   US3_TEST_DB_ROOT_PASSWORD  root password; root creates and drops a uniquely named scratch database
//   US3_TEST_SQL_DIR           the us3_sql directory (us3.sql, us3_procedures.sql, ...)
//   US3_TEST_MYSQL             the mysql client command (default: mysql)

#include <gtest/gtest.h>

#include "us_db2.h"
#include "us_investigator_save.h"

#include <QDir>
#include <QProcess>
#include <QUuid>
#include <memory>

namespace
{
#ifndef NO_DB
const QString kOwnerGuid = "00000000-0000-4000-8000-000000000002";
const QString kOtherGuid = "00000000-0000-4000-8000-000000000003";
const QString kAdminGuid = "00000000-0000-4000-8000-000000000004";
const QString kPw        = "analyst-pw";

class UsInvestigatorSaveLive : public ::testing::Test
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

         dbName = "us3_invs_" + QUuid::createUuid().toString( QUuid::Id128 ).left( 12 );
         ASSERT_TRUE( run( "", "CREATE DATABASE `" + dbName + "`" ) );
         created = true;
         ASSERT_TRUE( load( "us3.sql", "SET FOREIGN_KEY_CHECKS=0" ) );
         ASSERT_TRUE( load( "us3_procedures.sql" ) );
         ASSERT_TRUE( load( "us3_counter_reset.sql" ) );
         ASSERT_TRUE( load( "us3_row_version_triggers.sql" ) );

         ASSERT_TRUE( run( dbName,
            "INSERT INTO people ( personID, personGUID, fname, lname, address, city, state, zip, phone, email, organization, password, activated, userlevel, gmpReviewerRole, userNamePAM ) "
            "VALUES ( 2, '" + kOwnerGuid + "', 'Ann', 'Lee', '1 Main', 'Austin', 'TX', '78701', '555-0100', 'a@example.org', 'Org', MD5( '" + kPw + "' ), 1, 2, 'NONE', 'a' ),"
            "( 3, '" + kOtherGuid + "', 'Bob', 'Roe', '2 Main', 'Dallas', 'TX', '75001', '555-0101', 'c@example.org', 'Org', MD5( '" + kPw + "' ), 1, 2, 'NONE', 'c' ),"
            "( 4, '" + kAdminGuid + "', 'Cy', 'Ng', '3 Main', 'Waco', 'TX', '76701', '555-0102', 'd@example.org', 'Org', MD5( '" + kPw + "' ), 1, 3, 'NONE', 'd' );" ) );
         QString error;
         ASSERT_TRUE( db.connectAuthenticated( host, dbName, "root", rootPw, kOwnerGuid, kPw, error ) ) << error.toStdString();
         ASSERT_TRUE( other.connectAuthenticated( host, dbName, "root", rootPw, kOtherGuid, kPw, error ) ) << error.toStdString();
         ASSERT_TRUE( admin.connectAuthenticated( host, dbName, "root", rootPw, kAdminGuid, kPw, error ) ) << error.toStdString();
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

      QString column( const QString& name, int id = 2 )
      {
         return scalar( "SELECT " + name + " FROM people WHERE personID = " + QString::number( id ) );
      }

      US_InvestigatorSave::Fields everyField( IUS_DB2* conn, const QString& guid, const QString& personGuid )
      {
         US_InvestigatorSave::Person person;
         EXPECT_EQ( US_InvestigatorSave::Saved, US_InvestigatorSave::read( conn, guid, kPw, personGuid, person ) );
         return person.fields;
      }

      US_DB2  db, other, admin;
      QString host, rootPw, sqlDir, mysql, dbName;
      bool    created = false;
};

TEST_F( UsInvestigatorSaveLive, TheDesktopSaveStoresOnlyTheChangedFieldsAndNeverTouchesTheCredential )
{
   ASSERT_EQ( US_InvestigatorSave::Atomic, US_InvestigatorSave::chooseMode( &db ) );
   const QString passwordBefore = column( "password" );
   const QString levelBefore    = column( "userlevel" );

   US_InvestigatorSave::Base base = US_InvestigatorSave::readBase( &db, kOwnerGuid, kPw, kOwnerGuid );
   ASSERT_TRUE( base.valid );
   EXPECT_EQ( 2, base.personID );
   EXPECT_TRUE( base.editable );

   US_InvestigatorSave::Fields entered = base.fields;
   entered[ "phone" ]                  = "555-0199";
   entered[ "state" ]                  = "Northern Territory 2";
   ASSERT_EQ( 20, entered[ "state" ].size() );
   QString key;
   const auto report = US_InvestigatorSave::saveForDesktop( &db, kOwnerGuid, kPw, kOwnerGuid, entered, &base, key );
   ASSERT_TRUE( report.stored ) << report.text.toStdString();

   EXPECT_EQ( QString( "555-0199" ), column( "phone" ) );
   EXPECT_EQ( QString( "Northern Territory 2" ), column( "state" ) );
   EXPECT_EQ( QString( "Austin" ), column( "city" ) );
   EXPECT_EQ( passwordBefore, column( "password" ) );
   EXPECT_EQ( levelBefore, column( "userlevel" ) );
   EXPECT_GT( base.revision, 0u );

   // The next edit from the same panel uses the revision the save returned
   entered[ "city" ] = "Houston";
   ASSERT_TRUE( US_InvestigatorSave::saveForDesktop( &db, kOwnerGuid, kPw, kOwnerGuid, entered, &base, key ).stored );
   EXPECT_EQ( QString( "Houston" ), column( "city" ) );
}

TEST_F( UsInvestigatorSaveLive, AChangeBySomeoneElseAfterTheLoadIsRefusedAsStale )
{
   US_InvestigatorSave::Base base = US_InvestigatorSave::readBase( &db, kOwnerGuid, kPw, kOwnerGuid );
   ASSERT_TRUE( base.valid );

   US_InvestigatorSave::Base adminBase = US_InvestigatorSave::readBase( &admin, kAdminGuid, kPw, kOwnerGuid );
   ASSERT_TRUE( adminBase.valid );
   EXPECT_TRUE( adminBase.editable );
   US_InvestigatorSave::Fields byAdmin = adminBase.fields;
   byAdmin[ "organization" ]           = "Admin Org";
   QString adminKey;
   ASSERT_TRUE( US_InvestigatorSave::saveForDesktop( &admin, kAdminGuid, kPw, kOwnerGuid, byAdmin, &adminBase, adminKey ).stored );

   US_InvestigatorSave::Fields entered = base.fields;
   entered[ "phone" ]                  = "555-0111";
   QString    key;
   const auto report = US_InvestigatorSave::saveForDesktop( &db, kOwnerGuid, kPw, kOwnerGuid, entered, &base, key );
   EXPECT_FALSE( report.stored );
   EXPECT_TRUE( report.text.contains( "changed by someone else" ) ) << report.text.toStdString();
   EXPECT_EQ( QString( "555-0100" ), column( "phone" ) );
   EXPECT_EQ( QString( "Admin Org" ), column( "organization" ) );
}

TEST_F( UsInvestigatorSaveLive, AnotherPersonIsNotPermittedAndADuplicateEmailIsNamed )
{
   US_InvestigatorSave::Base base = US_InvestigatorSave::readBase( &other, kOtherGuid, kPw, kOwnerGuid );
   ASSERT_TRUE( base.valid );
   EXPECT_FALSE( base.editable );
   US_InvestigatorSave::Fields entered = base.fields;
   entered[ "phone" ]                  = "555-0122";
   QString    key;
   const auto refused = US_InvestigatorSave::saveForDesktop( &other, kOtherGuid, kPw, kOwnerGuid, entered, &base, key );
   EXPECT_FALSE( refused.stored );
   EXPECT_TRUE( refused.text.contains( "own record" ) ) << refused.text.toStdString();
   EXPECT_EQ( QString( "555-0100" ), column( "phone" ) );

   US_InvestigatorSave::Base mine = US_InvestigatorSave::readBase( &db, kOwnerGuid, kPw, kOwnerGuid );
   ASSERT_TRUE( mine.valid );
   entered            = mine.fields;
   entered[ "email" ] = "c@example.org";
   const auto dup     = US_InvestigatorSave::saveForDesktop( &db, kOwnerGuid, kPw, kOwnerGuid, entered, &mine, key );
   EXPECT_FALSE( dup.stored );
   EXPECT_TRUE( dup.text.contains( "email" ) ) << dup.text.toStdString();
   EXPECT_EQ( QString( "a@example.org" ), column( "email" ) );

   const QString missing = "00000000-0000-4000-8000-0000000000ff";
   EXPECT_EQ( US_InvestigatorSave::NotFound, US_InvestigatorSave::read( &db, kOwnerGuid, kPw, missing, *std::make_unique<US_InvestigatorSave::Person>() ) );
}

TEST_F( UsInvestigatorSaveLive, WithoutTheCapabilityCheckTheLegacyUpdateStillKeepsThePasswordAndTakesTwentyCharacters )
{
   ASSERT_TRUE( run( dbName, "DROP PROCEDURE investigator_save_capabilities" ) );
   EXPECT_EQ( US_InvestigatorSave::Legacy, US_InvestigatorSave::chooseMode( &db ) );
   EXPECT_FALSE( US_InvestigatorSave::readBase( &db, kOwnerGuid, kPw, kOwnerGuid ).valid );

   const QString passwordBefore = column( "password" );
   QStringList   query;
   query << "update_person" << "2" << "Ann" << "Lee" << "1 Main" << "Austin" << "Northern Territory 2" << "78701" << "555-0177"
         << "a@example.org" << "Org" << kPw;
   ASSERT_EQ( US_DB2::OK, db.statusQuery( query ) ) << db.lastError().toStdString();
   EXPECT_EQ( QString( "Northern Territory 2" ), column( "state" ) );
   EXPECT_EQ( QString( "555-0177" ), column( "phone" ) );
   EXPECT_EQ( passwordBefore, column( "password" ) );
}
#endif
} // namespace
