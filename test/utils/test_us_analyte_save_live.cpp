//! \file test_us_analyte_save_live.cpp
// The atomic analyte save through the real US_DB2 and the real procedures, against a scratch database.
//
// It needs a MariaDB server with TLS and the us3_sql checkout that holds save_analyte; it skips without them.
//   US3_TEST_DB_HOST           host:port
//   US3_TEST_DB_ROOT_PASSWORD  root password; root creates and drops a uniquely named scratch database
//   US3_TEST_SQL_DIR           the us3_sql directory (us3.sql, us3_procedures.sql, ...)
//   US3_TEST_MYSQL             the mysql client command (default: mysql)

#include <gtest/gtest.h>

#include "us_analyte.h"
#include "us_analyte_save.h"
#include "us_db2.h"
#include "us_eprofile.h"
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

class UsAnalyteSaveLive : public ::testing::Test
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

         dbName = "us3_anas_" + QUuid::createUuid().toString( QUuid::Id128 ).left( 12 );
         ASSERT_TRUE( run( "", "CREATE DATABASE `" + dbName + "`" ) );
         created = true;
         ASSERT_TRUE( load( "us3.sql", "SET FOREIGN_KEY_CHECKS=0" ) );
         ASSERT_TRUE( load( "us3_procedures.sql" ) );
         ASSERT_TRUE( load( "us3_counter_reset.sql" ) );
         ASSERT_TRUE( load( "us3_row_version_triggers.sql" ) );

         ASSERT_TRUE( run( dbName,
            "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, userNamePAM ) "
            "VALUES ( 2, '" + kOwnerGuid + "', 'a', 'b', 'a@example.org', MD5( '" + kPw + "' ), 1, 2, 'NONE', 'a' ),"
            "( 3, '" + kOtherGuid + "', 'c', 'd', 'c@example.org', MD5( '" + kPw + "' ), 1, 2, 'NONE', 'c' );" ) );

         QString error;
         ASSERT_TRUE( db.connectAuthenticated( host, dbName, "root", rootPw, kOwnerGuid, kPw, error ) ) << error.toStdString();
         ASSERT_TRUE( other.connectAuthenticated( host, dbName, "root", rootPw, kOtherGuid, kPw, error ) ) << error.toStdString();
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

      qulonglong revisionOf( const QString& guid )
      {
         return scalar( "SELECT rowVersion FROM analyte WHERE analyteGUID = '" + guid + "'" ).toULongLong();
      }

      static US_Analyte protein( const QString& guid )
      {
         US_Analyte a;
         a.analyteGUID = guid;
         a.type        = US_Analyte::PROTEIN;
         a.sequence    = "ACDEFGHIK";
         a.description = "Lysozyme";
         a.vbar20      = 0.7273;
         a.mw          = 14300.5;
         a.extinction[ 280.0 ] = 37970.0;
         return a;
      }

      static US_Analyte dna( const QString& guid )
      {
         US_Analyte a    = protein( guid );
         a.type          = US_Analyte::DNA;
         a.description   = "Oligo";
         a.doubleStranded = true;
         a._3prime       = true;
         a.sodium        = 0.5;
         a.magnesium     = 0.0625;
         a.extinction.clear();
         a.extinction[ 260.0 ] = 1.25e4;
         a.extinction[ 230.5 ] = 0.125;
         return a;
      }

      US_DB2  db, other;
      QString host, rootPw, sqlDir, mysql, dbName;
      bool    created = false;
};

TEST_F( UsAnalyteSaveLive, CreatesAProteinAndTheDesktopReadsItBack )
{
   const QString guid = "aaaaaaaa-1111-2222-3333-444444444441";
   const auto    r    = US_AnalyteSave::save( &db, protein( guid ), 2 );
   ASSERT_EQ( QString( "SAVED" ), r.outcome ) << r.detail.toStdString();
   EXPECT_EQ( guid, r.analyteGUID );
   EXPECT_GT( r.revision, 0u );

   US_Analyte read;
   ASSERT_EQ( IUS_DB2::OK, read.load( true, guid, &db ) ) << read.message.toStdString();
   EXPECT_EQ( QString::number( r.analyteID ), read.analyteID );
   EXPECT_EQ( US_Analyte::PROTEIN, read.type );
   EXPECT_EQ( QString( "ACDEFGHIK" ), read.sequence );
   EXPECT_EQ( QString( "Lysozyme" ), read.description );
   EXPECT_NEAR( 0.7273, read.vbar20, 1e-6 );
   EXPECT_NEAR( 14300.5, read.mw, 1e-3 );
   EXPECT_FALSE( read.grad_form );
   ASSERT_EQ( 1, read.extinction.size() );
   EXPECT_NEAR( 37970.0, read.extinction.value( 280.0 ), 1e-6 );
   EXPECT_EQ( QString( "2" ), scalar( "SELECT personID FROM analytePerson WHERE analyteID = " + QString::number( r.analyteID ) ) );
   EXPECT_EQ( QString( "280/37970" ), scalar( "SELECT spectrum FROM analyte WHERE analyteID = " + QString::number( r.analyteID ) ) );
}

TEST_F( UsAnalyteSaveLive, TheStoredProfileIsTheTextTheDesktopWrites )
{
   const QString guid = "aaaaaaaa-1111-2222-3333-444444444442";
   const US_Analyte a = dna( guid );
   const auto    r    = US_AnalyteSave::save( &db, a, 2 );
   ASSERT_EQ( QString( "SAVED" ), r.outcome ) << r.detail.toStdString();

   QString              compType = "Analyte";
   QString              valType  = "molarExtinction";
   QMap<double, double> values   = a.extinction;
   QString              expected;
   US_ExtProfile::xml_eprofile( r.analyteID, compType, valType, values, expected );
   EXPECT_EQ( expected.toStdString(), scalar( "SELECT xml FROM extinctionProfile WHERE componentID = " + QString::number( r.analyteID ) +
                                              " AND componentType = 'Analyte'" ).toStdString() );
}

TEST_F( UsAnalyteSaveLive, ANucleotideKeepsItsColumnsAndTheDesktopReadsThemBack )
{
   const QString guid = "aaaaaaaa-1111-2222-3333-444444444443";
   const auto    r    = US_AnalyteSave::save( &db, dna( guid ), 2 );
   ASSERT_EQ( QString( "SAVED" ), r.outcome ) << r.detail.toStdString();

   US_Analyte read;
   ASSERT_EQ( IUS_DB2::OK, read.load( true, guid, &db ) ) << read.message.toStdString();
   EXPECT_EQ( US_Analyte::DNA, read.type );
   EXPECT_TRUE( read.doubleStranded );
   EXPECT_FALSE( read.complement );
   EXPECT_TRUE( read._3prime );
   EXPECT_FALSE( read._5prime );
   EXPECT_DOUBLE_EQ( 0.5, read.sodium );
   EXPECT_DOUBLE_EQ( 0.0625, read.magnesium );
   ASSERT_EQ( 2, read.extinction.size() );
   EXPECT_NEAR( 0.125, read.extinction.value( 230.5 ), 1e-9 );
   EXPECT_NEAR( 12500.0, read.extinction.value( 260.0 ), 1e-6 );
}

TEST_F( UsAnalyteSaveLive, AnEditSendsOnlyTheDifferenceAndKeepsTheProfile )
{
   const QString guid = "aaaaaaaa-1111-2222-3333-444444444444";
   const auto    c    = US_AnalyteSave::save( &db, dna( guid ), 2 );
   ASSERT_EQ( QString( "SAVED" ), c.outcome ) << c.detail.toStdString();

   US_Analyte stored;
   ASSERT_EQ( IUS_DB2::OK, stored.load( true, guid, &db ) );
   const QString profileBefore = scalar( "SELECT xml FROM extinctionProfile WHERE componentID = " + QString::number( c.analyteID ) );
   const QString potassium     = scalar( "SELECT potassium FROM analyte WHERE analyteGUID = '" + guid + "'" );

   US_Analyte edited = stored;
   edited.description = "Oligo, renamed";
   edited.complement  = true;
   const auto e = US_AnalyteSave::save( &db, edited, 2, &stored, c.revision );
   ASSERT_EQ( QString( "SAVED" ), e.outcome ) << e.detail.toStdString();
   EXPECT_EQ( c.analyteID, e.analyteID );
   EXPECT_GT( e.revision, c.revision );
   EXPECT_EQ( QString( "Oligo, renamed" ), scalar( "SELECT description FROM analyte WHERE analyteGUID = '" + guid + "'" ) );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT complement FROM analyte WHERE analyteGUID = '" + guid + "'" ) );
   EXPECT_EQ( potassium, scalar( "SELECT potassium FROM analyte WHERE analyteGUID = '" + guid + "'" ) );
   EXPECT_EQ( profileBefore, scalar( "SELECT xml FROM extinctionProfile WHERE componentID = " + QString::number( c.analyteID ) ) );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT COUNT(*) FROM extinctionProfile WHERE componentID = " + QString::number( c.analyteID ) ) );
}

TEST_F( UsAnalyteSaveLive, AChangedSpectrumReplacesTheStoredProfile )
{
   const QString guid = "aaaaaaaa-1111-2222-3333-444444444445";
   const auto    c    = US_AnalyteSave::save( &db, protein( guid ), 2 );
   ASSERT_EQ( QString( "SAVED" ), c.outcome );
   US_Analyte stored;
   ASSERT_EQ( IUS_DB2::OK, stored.load( true, guid, &db ) );

   US_Analyte edited = stored;
   edited.extinction.clear();
   edited.extinction[ 260.0 ] = 5.5;
   edited.extinction[ 280.0 ] = 6.5;
   const auto e = US_AnalyteSave::save( &db, edited, 2, &stored, c.revision );
   ASSERT_EQ( QString( "SAVED" ), e.outcome ) << e.detail.toStdString();

   US_Analyte read;
   ASSERT_EQ( IUS_DB2::OK, read.load( true, guid, &db ) );
   EXPECT_EQ( 2, read.extinction.size() );
   EXPECT_NEAR( 6.5, read.extinction.value( 280.0 ), 1e-9 );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT COUNT(*) FROM extinctionProfile WHERE componentID = " + QString::number( c.analyteID ) ) );
}

TEST_F( UsAnalyteSaveLive, ARetryWithTheSameKeyIsReplayedAndAStaleEditIsRefused )
{
   const QString guid = "aaaaaaaa-1111-2222-3333-444444444446";
   const QString key  = "bbbbbbbb-1111-2222-3333-444444444446";
   const auto    one  = US_AnalyteSave::save( &db, protein( guid ), 2, nullptr, 0, key );
   ASSERT_EQ( QString( "SAVED" ), one.outcome );
   const auto two = US_AnalyteSave::save( &db, protein( guid ), 2, nullptr, 0, key );
   EXPECT_EQ( QString( "REPLAYED" ), two.outcome );
   EXPECT_EQ( one.analyteID, two.analyteID );
   EXPECT_EQ( one.revision, two.revision );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT COUNT(*) FROM analyte WHERE analyteGUID = '" + guid + "'" ) );

   US_Analyte stored;
   ASSERT_EQ( IUS_DB2::OK, stored.load( true, guid, &db ) );
   US_Analyte edited = stored;
   edited.description = "again";
   EXPECT_EQ( QString( "STALE_REVISION" ), US_AnalyteSave::save( &db, edited, 2, &stored, one.revision - 1 ).outcome );
   EXPECT_EQ( QString( "Lysozyme" ), scalar( "SELECT description FROM analyte WHERE analyteGUID = '" + guid + "'" ) );
}

TEST_F( UsAnalyteSaveLive, RefusesAnExistingGuidAndAnotherPersonsAnalyte )
{
   const QString guid = "aaaaaaaa-1111-2222-3333-444444444447";
   const auto    one  = US_AnalyteSave::save( &db, protein( guid ), 2 );
   ASSERT_EQ( QString( "SAVED" ), one.outcome );

   EXPECT_EQ( QString( "DUPLICATE_GUID" ), US_AnalyteSave::save( &db, protein( guid ), 2 ).outcome );
   // Any existing person may own a new analyte, as in the legacy save.
   EXPECT_EQ( QString( "SAVED" ),
              US_AnalyteSave::save( &db, protein( "aaaaaaaa-1111-2222-3333-444444444448" ), 3 ).outcome );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT COUNT(*) FROM analyte WHERE analyteGUID = 'aaaaaaaa-1111-2222-3333-444444444448'" ) );

   US_Analyte stored;
   ASSERT_EQ( IUS_DB2::OK, stored.load( true, guid, &db ) );
   US_Analyte edited = stored;
   edited.description = "hijack";
   EXPECT_EQ( QString( "NOT_PERMITTED" ), US_AnalyteSave::save( &other, edited, 2, &stored, one.revision ).outcome );
   EXPECT_EQ( QString( "Lysozyme" ), scalar( "SELECT description FROM analyte WHERE analyteGUID = '" + guid + "'" ) );
}

TEST_F( UsAnalyteSaveLive, AnEditThatChangesNothingIsNotSent )
{
   const QString guid = "aaaaaaaa-1111-2222-3333-444444444449";
   const auto    one  = US_AnalyteSave::save( &db, protein( guid ), 2 );
   ASSERT_EQ( QString( "SAVED" ), one.outcome );
   US_Analyte stored;
   ASSERT_EQ( IUS_DB2::OK, stored.load( true, guid, &db ) );
   EXPECT_EQ( QString( "UNCHANGED" ), US_AnalyteSave::save( &db, stored, 2, &stored, one.revision ).outcome );
   EXPECT_EQ( QString::number( one.revision ), QString::number( revisionOf( guid ) ) );
}

TEST_F( UsAnalyteSaveLive, TheDesktopLocalFileIsNotWritten )
{
   const QString guid = "aaaaaaaa-1111-2222-3333-44444444444a";
   ASSERT_EQ( QString( "SAVED" ), US_AnalyteSave::save( &db, protein( guid ), 2 ).outcome );
   QString path;
   US_Analyte::analyte_path( path );
   EXPECT_TRUE( US_Analyte::get_filename( path, guid ).isEmpty() || !QFile::exists( US_Analyte::get_filename( path, guid ) ) );
}

TEST_F( UsAnalyteSaveLive, TheDesktopSaveCreatesAndEditsThroughTheAtomicProcedure )
{
   US_Settings::set_us_inv_ID( 2 );
   ASSERT_EQ( US_AnalyteSave::Atomic, US_AnalyteSave::chooseMode( &db ) );

   const QString guid    = "aaaaaaaa-1111-2222-3333-44444444444b";
   US_Analyte    analyte = protein( guid );
   const auto    made    = US_AnalyteSave::saveForDesktop( &db, analyte, nullptr, nullptr );
   ASSERT_TRUE( made.stored ) << made.text.toStdString();
   const int id = analyte.analyteID.toInt();
   ASSERT_GT( id, 0 );
   EXPECT_EQ( QString( "2" ), scalar( "SELECT personID FROM analytePerson WHERE analyteID = " + QString::number( id ) ) );

   US_Analyte original;
   ASSERT_EQ( IUS_DB2::OK, original.load( true, guid, &db ) );
   US_AnalyteSave::Base base = US_AnalyteSave::readBase( &db, id );
   ASSERT_TRUE( base.valid );
   EXPECT_EQ( 2, base.ownerID );

   US_Analyte edited  = original;
   edited.description = "Edited";
   const auto edit    = US_AnalyteSave::saveForDesktop( &db, edited, &original, &base );
   ASSERT_TRUE( edit.stored ) << edit.text.toStdString();
   EXPECT_EQ( QString( "Edited" ), scalar( "SELECT description FROM analyte WHERE analyteGUID = '" + guid + "'" ) );

   // The base read before the edit is now old, as when someone else saved in between
   US_AnalyteSave::Base old = base;
   old.revision             = base.revision - 1;
   US_Analyte again         = original;
   again.description        = "Lost";
   const auto stale         = US_AnalyteSave::saveForDesktop( &db, again, &original, &old );
   EXPECT_FALSE( stale.stored );
   EXPECT_TRUE( stale.text.contains( "changed since" ) ) << stale.text.toStdString();
   EXPECT_EQ( QString( "Edited" ), scalar( "SELECT description FROM analyte WHERE analyteGUID = '" + guid + "'" ) );
}

TEST_F( UsAnalyteSaveLive, TheDesktopSaveFallsBackToTheLegacyProceduresWithoutTheCapabilityCheck )
{
   US_Settings::set_us_inv_ID( 2 );
   ASSERT_TRUE( run( dbName, "DROP PROCEDURE analyte_save_capabilities" ) );
   EXPECT_EQ( US_AnalyteSave::Legacy, US_AnalyteSave::chooseMode( &db ) );

   const QString guid    = "aaaaaaaa-1111-2222-3333-44444444444c";
   US_Analyte    analyte = protein( guid );
   const auto    made    = US_AnalyteSave::saveForDesktop( &db, analyte, nullptr, nullptr );
   ASSERT_TRUE( made.stored ) << made.text.toStdString();
   const int id = analyte.analyteID.toInt();
   ASSERT_GT( id, 0 );

   US_Analyte original;
   ASSERT_EQ( IUS_DB2::OK, original.load( true, guid, &db ) );
   EXPECT_FALSE( US_AnalyteSave::readBase( &db, id ).valid );
   US_Analyte edited  = original;
   edited.description = "Edited";
   US_AnalyteSave::Base none;
   ASSERT_TRUE( US_AnalyteSave::saveForDesktop( &db, edited, &original, &none ).stored );
   EXPECT_EQ( QString( "Edited" ), scalar( "SELECT description FROM analyte WHERE analyteGUID = '" + guid + "'" ) );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT COUNT(*) FROM analyte" ) );
}
#endif
} // namespace
