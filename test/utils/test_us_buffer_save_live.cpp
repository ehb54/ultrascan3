//! \file test_us_buffer_save_live.cpp
// The atomic buffer save through the real US_DB2 and the real procedures, against a scratch database.
//
// It needs a MariaDB server with TLS and the us3_sql checkout that holds save_buffer; it skips without them.
//   US3_TEST_DB_HOST           host:port
//   US3_TEST_DB_ROOT_PASSWORD  root password; root creates and drops a uniquely named scratch database
//   US3_TEST_SQL_DIR           the us3_sql directory (us3.sql, us3_procedures.sql, ...)
//   US3_TEST_MYSQL             the mysql client command (default: mysql)

#include <gtest/gtest.h>

#include "us_buffer.h"
#include "us_buffer_calc.h"
#include "us_buffer_create.h"
#include "us_buffer_save.h"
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

class UsBufferSaveLive : public ::testing::Test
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

         dbName = "us3_bufs_" + QUuid::createUuid().toString( QUuid::Id128 ).left( 12 );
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

      QString descriptionOf( const QString& guid )
      {
         return scalar( "SELECT description FROM buffer WHERE bufferGUID = '" + guid + "'" );
      }

      void addComponent( US_Buffer& b, const QString& id, double conc )
      {
         US_BufferComponent c;
         c.componentID = id;
         if ( !c.getInfoFromDB( &db ) )
         {
            c.unit  = "mM";
            c.range = "0-1000 mM";
         }
         b.component << c;
         b.componentIDs << id;
         b.concentration << conc;
      }

      US_Buffer recipe( const QString& guid )
      {
         US_Buffer b;
         b.GUID            = guid;
         b.description     = "Tris and salt";
         b.compressibility = 4.5e-6;
         b.pH              = 7.4;
         b.density         = 1.005;
         b.viscosity       = 1.02;
         addComponent( b, "1", 20.0 );
         addComponent( b, "2", 0.123456 );
         return b;
      }

      static US_BufferSave::Request create( const US_Buffer& b, int owner = 2, bool priv = true )
      {
         US_BufferSave::Request r;
         r.buffer    = b;
         r.ownerID   = owner;
         r.isPrivate = priv;
         return r;
      }

      // The buffer as the desktop reads it, and the revision the save should expect
      bool reread( IUS_DB2* conn, int id, US_Buffer& stored, qulonglong& revision )
      {
         return stored.readFromDB( conn, QString::number( id ) ) &&
                US_BufferSave::readRevision( conn, id, revision ) == US_BufferSave::Saved;
      }

      US_DB2  db, other;
      QString host, rootPw, sqlDir, mysql, dbName;
      bool    created = false;
};

TEST_F( UsBufferSaveLive, CreatesABufferAndTheDesktopReadsItBack )
{
   const QString guid = "bbbbbbbb-1111-2222-3333-444444444441";
   const auto    r    = US_BufferSave::save( &db, create( recipe( guid ) ) );
   ASSERT_EQ( US_BufferSave::Saved, r.status ) << r.error.toStdString();
   EXPECT_EQ( guid, r.bufferGUID );
   EXPECT_GT( r.revision, 0u );

   US_Buffer read;
   ASSERT_TRUE( read.readFromDB( &db, QString::number( r.bufferID ) ) );
   EXPECT_EQ( guid, read.GUID );
   EXPECT_EQ( QString( "Tris and salt" ), read.description );
   EXPECT_NEAR( 4.5e-6, read.compressibility, 1e-9 );
   EXPECT_NEAR( 7.4, read.pH, 1e-5 );
   const US_Buffer settled = recipe( guid );
   EXPECT_NEAR( US_BufferCalc::density( settled.component, settled.concentration ), read.density, 1e-6 );
   EXPECT_NEAR( US_BufferCalc::viscosity( settled.component, settled.concentration ), read.viscosity, 1e-5 );
   EXPECT_FALSE( read.manual );
   ASSERT_EQ( 2, read.component.size() );
   EXPECT_EQ( QStringList( { "1", "2" } ), read.componentIDs );
   EXPECT_NEAR( 20.0, read.concentration[ 0 ], 1e-5 );
   EXPECT_NEAR( 0.12346, read.concentration[ 1 ], 1e-6 );
   EXPECT_EQ( QString( "2" ), scalar( "SELECT personID FROM bufferPerson WHERE bufferID = " + QString::number( r.bufferID ) ) );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT private FROM bufferPerson WHERE bufferID = " + QString::number( r.bufferID ) ) );
}

// The columns and links a buffer was stored with
QString storedAs( US_DB2& conn, int id )
{
   const auto one = [&]( const QString& sql )
   {
      conn.rawQuery( sql );
      return conn.next() ? conn.value( 0 ).toString() : QString( "<no row>" );
   };
   return one( "SELECT CONCAT_WS( '|', description, compressibility, pH, density, viscosity, manual ) FROM buffer WHERE bufferID = " +
               QString::number( id ) ) +
          " # " +
          one( "SELECT GROUP_CONCAT( CONCAT( bufferComponentID, ':', concentration ) ORDER BY bufferComponentID ) FROM bufferLink WHERE bufferID = " +
               QString::number( id ) );
}

TEST_F( UsBufferSaveLive, StoresTheSameValuesAsTheLegacyCreate )
{
   US_BufferCreate::Request legacy;
   legacy.guid           = "bbbbbbbb-1111-2222-3333-444444444442";
   legacy.description    = "Tris and salt";
   legacy.compressibility = 4.5e-6;
   legacy.pH             = 7.4;
   legacy.componentIDs   = { "1", "2" };
   legacy.concentrations = { 20.0, 0.123456 };
   legacy.actorID        = 2;
   legacy.ownerID        = 2;
   const auto made = US_BufferCreate::create( &db, legacy );
   ASSERT_EQ( US_BufferCreate::Created, made.status ) << made.error.toStdString();

   // The density and viscosity the caller carries are not used for a recipe
   US_Buffer b = recipe( "bbbbbbbb-1111-2222-3333-444444444443" );
   b.density   = 5.0;
   b.viscosity = 6.0;
   const auto r = US_BufferSave::save( &db, create( b ) );
   ASSERT_EQ( US_BufferSave::Saved, r.status ) << r.error.toStdString();
   EXPECT_EQ( storedAs( db, made.bufferID ).toStdString(), storedAs( db, r.bufferID ).toStdString() );
   EXPECT_NE( QString( "1" ), scalar( "SELECT CAST( density AS CHAR ) FROM buffer WHERE bufferID = " + QString::number( r.bufferID ) ) );
}

TEST_F( UsBufferSaveLive, AnEditOfTheComponentsStoresTheDensityAndViscosityOfTheNewRecipe )
{
   const auto one = US_BufferSave::save( &db, create( recipe( "bbbbbbbb-1111-2222-3333-44444444444d" ) ) );
   ASSERT_EQ( US_BufferSave::Saved, one.status ) << one.error.toStdString();
   US_Buffer  stored;
   qulonglong revision = 0;
   ASSERT_TRUE( reread( &db, one.bufferID, stored, revision ) );
   const QString before = scalar( "SELECT CONCAT( density, '|', viscosity ) FROM buffer WHERE bufferID = " + QString::number( one.bufferID ) );

   US_Buffer edited = stored;
   edited.concentration[ 0 ] = 300.0;
   addComponent( edited, "3", 50.0 );
   US_BufferSave::Request req = create( edited );
   req.stored                 = &stored;
   req.expectedRevision       = revision;
   const auto e               = US_BufferSave::save( &db, req );
   ASSERT_EQ( US_BufferSave::Saved, e.status ) << e.error.toStdString();

   US_BufferCreate::Request legacy;
   legacy.guid            = "bbbbbbbb-1111-2222-3333-44444444444e";
   legacy.description     = stored.description;
   legacy.compressibility = stored.compressibility;
   legacy.pH              = stored.pH;
   legacy.componentIDs    = { "1", "2", "3" };
   legacy.concentrations  = { 300.0, 0.123456, 50.0 };
   legacy.actorID         = 2;
   legacy.ownerID         = 2;
   const auto made        = US_BufferCreate::create( &db, legacy );
   ASSERT_EQ( US_BufferCreate::Created, made.status ) << made.error.toStdString();
   EXPECT_EQ( storedAs( db, made.bufferID ).toStdString(), storedAs( db, e.bufferID ).toStdString() );
   EXPECT_NE( before.toStdString(),
              scalar( "SELECT CONCAT( density, '|', viscosity ) FROM buffer WHERE bufferID = " + QString::number( one.bufferID ) ).toStdString() );
}

TEST_F( UsBufferSaveLive, ARetryWithTheSameKeyIsReplayed )
{
   const QString guid = "bbbbbbbb-1111-2222-3333-444444444444";
   auto          req  = create( recipe( guid ) );
   req.requestKey     = "cccccccc-1111-2222-3333-444444444444";
   const auto one     = US_BufferSave::save( &db, req );
   ASSERT_EQ( US_BufferSave::Saved, one.status ) << one.error.toStdString();
   const auto two = US_BufferSave::save( &db, req );
   EXPECT_EQ( US_BufferSave::Replayed, two.status );
   EXPECT_EQ( one.bufferID, two.bufferID );
   EXPECT_EQ( one.revision, two.revision );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT COUNT(*) FROM buffer WHERE bufferGUID = '" + guid + "'" ) );

   // The same key for other contents is a conflict, not a second save
   auto changed             = req;
   changed.buffer.description = "different";
   EXPECT_EQ( US_BufferSave::KeyConflict, US_BufferSave::save( &db, changed ).status );
   EXPECT_EQ( QString( "Tris and salt" ), descriptionOf( guid ) );
}

TEST_F( UsBufferSaveLive, AnEditAtTheRereadRevisionSavesAndAStaleOneIsRefused )
{
   const QString guid = "bbbbbbbb-1111-2222-3333-444444444445";
   const auto    one  = US_BufferSave::save( &db, create( recipe( guid ) ) );
   ASSERT_EQ( US_BufferSave::Saved, one.status ) << one.error.toStdString();

   US_Buffer  stored;
   qulonglong revision = 0;
   ASSERT_TRUE( reread( &db, one.bufferID, stored, revision ) );
   EXPECT_EQ( one.revision, revision );

   US_Buffer edited = stored;
   edited.description = "Tris, salt and EDTA";
   edited.pH          = 8.0;
   edited.concentration[ 0 ] = 25.0;
   edited.component.removeAt( 1 );
   edited.componentIDs.removeAt( 1 );
   edited.concentration.removeAt( 1 );
   addComponent( edited, "3", 1.5 );

   US_BufferSave::Request req = create( edited, 2, false );
   req.stored                 = &stored;
   req.storedPrivate          = true;
   req.expectedRevision       = revision - 1;
   EXPECT_EQ( US_BufferSave::StaleRevision, US_BufferSave::save( &db, req ).status );
   EXPECT_EQ( QString( "Tris and salt" ), descriptionOf( guid ) );

   req.expectedRevision = revision;
   const auto e         = US_BufferSave::save( &db, req );
   ASSERT_EQ( US_BufferSave::Saved, e.status ) << e.error.toStdString();
   EXPECT_EQ( one.bufferID, e.bufferID );
   EXPECT_GT( e.revision, revision );

   US_Buffer read;
   ASSERT_TRUE( read.readFromDB( &db, QString::number( e.bufferID ) ) );
   EXPECT_EQ( QString( "Tris, salt and EDTA" ), read.description );
   EXPECT_NEAR( 8.0, read.pH, 1e-6 );
   EXPECT_EQ( QStringList( { "1", "3" } ), read.componentIDs );
   EXPECT_NEAR( 25.0, read.concentration[ 0 ], 1e-5 );
   EXPECT_NEAR( 1.5, read.concentration[ 1 ], 1e-5 );
   EXPECT_EQ( QString( "0" ), scalar( "SELECT private FROM bufferPerson WHERE bufferID = " + QString::number( e.bufferID ) ) );

   // The revision just stored is the one a second edit needs
   qulonglong again = 0;
   ASSERT_EQ( US_BufferSave::Saved, US_BufferSave::readRevision( &db, e.bufferID, again ) );
   EXPECT_EQ( e.revision, again );
}

TEST_F( UsBufferSaveLive, ABufferReadFromTheDatabaseSavedUnchangedIsNotSent )
{
   const auto one = US_BufferSave::save( &db, create( recipe( "bbbbbbbb-1111-2222-3333-444444444446" ) ) );
   ASSERT_EQ( US_BufferSave::Saved, one.status ) << one.error.toStdString();

   US_Buffer  stored;
   qulonglong revision = 0;
   ASSERT_TRUE( reread( &db, one.bufferID, stored, revision ) );
   US_BufferSave::Request req = create( stored );
   req.stored                 = &stored;
   req.expectedRevision       = revision;
   EXPECT_EQ( US_BufferSave::Unchanged, US_BufferSave::save( &db, req ).status );
   qulonglong after = 0;
   ASSERT_EQ( US_BufferSave::Saved, US_BufferSave::readRevision( &db, one.bufferID, after ) );
   EXPECT_EQ( revision, after );
}

TEST_F( UsBufferSaveLive, AManualBufferIsStoredWithItsFlagAndNoComponents )
{
   US_Buffer b;
   b.GUID        = "bbbbbbbb-1111-2222-3333-444444444447";
   b.description = "Hand made";
   b.density     = 1.234567;
   b.viscosity   = 0.98765;
   b.manual      = true;
   const auto r  = US_BufferSave::save( &db, create( b ) );
   ASSERT_EQ( US_BufferSave::Saved, r.status ) << r.error.toStdString();

   US_Buffer read;
   ASSERT_TRUE( read.readFromDB( &db, QString::number( r.bufferID ) ) );
   EXPECT_TRUE( read.manual );
   EXPECT_TRUE( read.component.isEmpty() );
   EXPECT_NEAR( 1.234567, read.density, 1e-5 );
   EXPECT_EQ( QString( "Hand made" ), read.description );
}

TEST_F( UsBufferSaveLive, AnotherPersonCannotEditOrReadTheRevisionOfAPrivateBuffer )
{
   const QString guid = "bbbbbbbb-1111-2222-3333-444444444448";
   const auto    one  = US_BufferSave::save( &db, create( recipe( guid ) ) );
   ASSERT_EQ( US_BufferSave::Saved, one.status );

   US_Buffer  stored;
   qulonglong revision = 0;
   ASSERT_TRUE( reread( &db, one.bufferID, stored, revision ) );
   US_Buffer edited   = stored;
   edited.description = "hijack";
   US_BufferSave::Request req = create( edited );
   req.stored                 = &stored;
   req.expectedRevision       = revision;
   EXPECT_EQ( US_BufferSave::NotPermitted, US_BufferSave::save( &other, req ).status );
   EXPECT_EQ( QString( "Tris and salt" ), descriptionOf( guid ) );

   qulonglong unread = 5;
   EXPECT_EQ( US_BufferSave::NotPermitted, US_BufferSave::readRevision( &other, one.bufferID, unread ) );
   EXPECT_EQ( 5u, unread );
   EXPECT_EQ( US_BufferSave::NotFound, US_BufferSave::readRevision( &db, 9999, unread ) );
}

TEST_F( UsBufferSaveLive, AMissingComponentLeavesNothingBehind )
{
   US_Buffer b = recipe( "bbbbbbbb-1111-2222-3333-444444444449" );
   addComponent( b, "99999", 1.0 );
   EXPECT_EQ( US_BufferSave::ComponentNotFound, US_BufferSave::save( &db, create( b ) ).status );
   EXPECT_EQ( QString( "0" ), scalar( "SELECT COUNT(*) FROM buffer" ) );
   EXPECT_EQ( QString( "0" ), scalar( "SELECT COUNT(*) FROM bufferLink" ) );
}

TEST_F( UsBufferSaveLive, RefusesAnExistingGuidAndAnEditOfAMissingBuffer )
{
   const QString guid = "bbbbbbbb-1111-2222-3333-44444444444a";
   const auto    one  = US_BufferSave::save( &db, create( recipe( guid ) ) );
   ASSERT_EQ( US_BufferSave::Saved, one.status );
   EXPECT_EQ( US_BufferSave::DuplicateGuid, US_BufferSave::save( &db, create( recipe( guid ) ) ).status );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT COUNT(*) FROM buffer" ) );

   US_Buffer  stored = recipe( "bbbbbbbb-1111-2222-3333-44444444444b" );
   US_Buffer  edited = stored;
   edited.description = "gone";
   US_BufferSave::Request req = create( edited );
   req.stored                 = &stored;
   req.expectedRevision       = 1;
   EXPECT_EQ( US_BufferSave::NotFound, US_BufferSave::save( &db, req ).status );
}

TEST_F( UsBufferSaveLive, TheDesktopLocalFileIsNotWritten )
{
   const QString guid = "bbbbbbbb-1111-2222-3333-44444444444c";
   ASSERT_EQ( US_BufferSave::Saved, US_BufferSave::save( &db, create( recipe( guid ) ) ).status );
   bool newFile = true;
   US_Buffer::get_filename( US_Settings::dataDir() + "/buffers", guid, newFile );
   EXPECT_TRUE( newFile );
}

TEST_F( UsBufferSaveLive, TheDesktopSaveCreatesAndEditsThroughTheAtomicProcedure )
{
   US_Settings::set_us_inv_ID( 2 );
   ASSERT_EQ( US_BufferSave::Atomic, US_BufferSave::chooseMode( &db ) );

   const QString guid   = "bbbbbbbb-1111-2222-3333-44444444444d";
   US_Buffer     buffer = recipe( guid );
   const auto    made   = US_BufferSave::saveForDesktop( &db, buffer, nullptr, nullptr );
   ASSERT_TRUE( made.stored ) << made.text.toStdString();
   const int id = buffer.bufferID.toInt();
   ASSERT_GT( id, 0 );
   EXPECT_EQ( QString( "2" ), scalar( "SELECT personID FROM bufferPerson WHERE bufferID = " + QString::number( id ) ) );

   US_Buffer original;
   ASSERT_TRUE( original.readFromDB( &db, QString::number( id ) ) );
   US_BufferSave::Base base = US_BufferSave::readBase( &db, id );
   ASSERT_TRUE( base.valid );
   EXPECT_EQ( 2, base.ownerID );

   US_Buffer edited = original;
   edited.pH        = 8.25;
   const auto edit  = US_BufferSave::saveForDesktop( &db, edited, &original, &base );
   ASSERT_TRUE( edit.stored ) << edit.text.toStdString();
   US_Buffer read;
   ASSERT_TRUE( read.readFromDB( &db, QString::number( id ) ) );
   EXPECT_NEAR( 8.25, read.pH, 1e-5 );

   // The base read before the edit is now old, as when someone else saved in between
   US_BufferSave::Base old = base;
   old.revision            = base.revision - 1;
   US_Buffer again         = original;
   again.pH                = 6.5;
   const auto stale        = US_BufferSave::saveForDesktop( &db, again, &original, &old );
   EXPECT_FALSE( stale.stored );
   EXPECT_TRUE( stale.text.contains( "changed since" ) ) << stale.text.toStdString();
   ASSERT_TRUE( read.readFromDB( &db, QString::number( id ) ) );
   EXPECT_NEAR( 8.25, read.pH, 1e-5 );
}

TEST_F( UsBufferSaveLive, TheDesktopSaveFallsBackToTheLegacyProceduresWithoutTheCapabilityCheck )
{
   US_Settings::set_us_inv_ID( 2 );
   ASSERT_TRUE( run( dbName, "DROP PROCEDURE buffer_save_capabilities" ) );
   EXPECT_EQ( US_BufferSave::Legacy, US_BufferSave::chooseMode( &db ) );

   const QString guid   = "bbbbbbbb-1111-2222-3333-44444444444e";
   US_Buffer     buffer = recipe( guid );
   const auto    made   = US_BufferSave::saveForDesktop( &db, buffer, nullptr, nullptr );
   ASSERT_TRUE( made.stored ) << made.text.toStdString();
   const int id = buffer.bufferID.toInt();
   ASSERT_GT( id, 0 );

   US_Buffer original;
   ASSERT_TRUE( original.readFromDB( &db, QString::number( id ) ) );
   EXPECT_FALSE( US_BufferSave::readBase( &db, id ).valid );
   US_Buffer edited = original;
   edited.pH        = 8.25;
   US_BufferSave::Base none;
   ASSERT_TRUE( US_BufferSave::saveForDesktop( &db, edited, &original, &none ).stored );
   US_Buffer read;
   ASSERT_TRUE( read.readFromDB( &db, QString::number( id ) ) );
   EXPECT_NEAR( 8.25, read.pH, 1e-5 );
   EXPECT_EQ( QString( "1" ), scalar( "SELECT COUNT(*) FROM buffer" ) );
}
#endif
} // namespace
