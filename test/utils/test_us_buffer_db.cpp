//! \file test_us_buffer_db.cpp
#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_buffer.h"
#include "us_eprofile.h"
#include "us_settings.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <limits>

using ::testing::_;
using ::testing::AtLeast;
using ::testing::Eq;
using ::testing::InSequence;
using ::testing::Invoke;
using ::testing::Matcher;
using ::testing::Return;
using ::testing::StrictMock;

namespace
{
const QString               kGuid = "0b0f0e0d-1234-4321-a1b2-c3d4e5f60718";

Matcher<const QStringList&> args( const QStringList& expected )
{
   return Matcher<const QStringList&>( Eq( expected ) );
}

QMap<double, double> profileValues( const QString& xml )
{
   QString              copy = xml;
   QMap<double, double> values;
   EXPECT_TRUE( US_ExtProfile::parse_eprofile( copy, nullptr, nullptr, nullptr, values ) );
   return values;
}

QString profileXml( const QMap<double, double>& values )
{
   QString              compType = "Buffer";
   QString              valType  = "molarExtinction";
   QMap<double, double> copy     = values;
   QString              xml;
   US_ExtProfile::xml_eprofile( 41, compType, valType, copy, xml );
   return xml;
}

class BufferDb : public QtTestBase
{
   protected:
      StrictMock<US_DB2_Mock> db;
      US_Buffer               buffer;

      void                    SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         US_Settings::set_us_inv_ID( 23 );
         removeBlocker();
         ASSERT_TRUE( QDir().mkpath( bufferPath() ) );
         removeDiskCopy();
      }

      void TearDown() override
      {
         removeBlocker();
         removeDiskCopy();
         QtTestBase::TearDown();
      }

      // SaveReportsAFailedDiskCopy puts a file where the buffers directory goes;
      // remove it even when that test stops early so later tests can set up.
      static void removeBlocker()
      {
         if ( QFileInfo( bufferPath() ).isFile() )
         {
            QFile::remove( bufferPath() );
         }
      }

      static QString bufferPath()
      {
         return US_Settings::dataDir() + "/buffers";
      }

      // Name of the file holding kGuid, or an empty string when there is none.
      static QString diskCopy()
      {
         bool          newFile = true;
         const QString name    = US_Buffer::get_filename( bufferPath(), kGuid, newFile );
         return newFile ? QString() : name;
      }

      static void removeDiskCopy()
      {
         const QString name = diskCopy();
         if ( !name.isEmpty() )
         {
            QFile::remove( name );
         }
      }

      void prepareBuffer()
      {
         buffer.GUID            = kGuid;
         buffer.description     = "Phosphate & salt";
         buffer.compressibility = 4.6e-10;
         buffer.pH              = 7.4;
         buffer.density         = 1.00512;
         buffer.viscosity       = 1.0213;
         buffer.manual          = false;
         for ( const auto& entry : { qMakePair( QString( "5" ), 0.15 ), qMakePair( QString( "6" ), 0.025 ) } )
         {
            US_BufferComponent component;
            component.componentID = entry.first;
            buffer.component << component;
            buffer.componentIDs << entry.first;
            buffer.concentration << entry.second;
         }
      }

      // A loaded buffer that a failed readFromDB must leave as it was.
      void prepareLoadedBuffer()
      {
         prepareBuffer();
         buffer.bufferID   = "7";
         buffer.person     = "Previous, Owner";
         buffer.extinction = { { 300.0, 9.0 } };
      }

      void expectLoadedBufferUnchanged()
      {
         EXPECT_EQ( QString( "7" ), buffer.bufferID );
         EXPECT_EQ( kGuid, buffer.GUID );
         EXPECT_EQ( QString( "Phosphate & salt" ), buffer.description );
         EXPECT_DOUBLE_EQ( 7.4, buffer.pH );
         EXPECT_EQ( QString( "Previous, Owner" ), buffer.person );
         EXPECT_EQ( ( QStringList{ "5", "6" } ), buffer.componentIDs );
         EXPECT_EQ( ( QList<double>{ 0.15, 0.025 } ), buffer.concentration );
         EXPECT_EQ( 2, buffer.component.size() );
         EXPECT_EQ( ( QMap<double, double>{ { 300.0, 9.0 } } ), buffer.extinction );
      }

      void expectInfoRow( const QString& description )
      {
         EXPECT_CALL( db, query( args( { "get_buffer_info", "41" } ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
         EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( kGuid ) ) );
         EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( description ) ) );
         EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( "4.6e-10" ) ) );
         EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( "7.25" ) ) );
         EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( "1.0213" ) ) );
         EXPECT_CALL( db, value( 5 ) ).WillOnce( Return( QVariant( "1.00512" ) ) );
         EXPECT_CALL( db, value( 7 ) ).WillOnce( Return( QVariant( "Investigator, Test" ) ) );
      }

      void expectComponentRow( const QString& id, const QString& name )
      {
         EXPECT_CALL( db, query( args( { "get_buffer_component_info", id } ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
         EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "mM" ) ) );
         EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( name ) ) );
         EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( "1 2 3 4 5 6" ) ) );
         EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( "6 5 4 3 2 1" ) ) );
         EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( "0 to 1" ) ) );
         EXPECT_CALL( db, value( 5 ) ).WillOnce( Return( QVariant( "0" ) ) );
      }

      // A buffer without cosedimenting components
      void expectNoCosedComponents()
      {
         EXPECT_CALL( db, query( args( { "get_cosed_components", "41" } ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
         EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
      }

      void expectProfileRead( const QString& id, const QString& xml )
      {
         EXPECT_CALL( db, query( args( { "get_eprofile", id, "Buffer" } ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
         EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "9" ) ) );
         EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "molarExtinction" ) ) );
         EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( xml ) ) );
      }

      void expectLookup( bool found )
      {
         EXPECT_CALL( db, query( args( { "get_bufferID", kGuid } ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( found ? IUS_DB2::OK : IUS_DB2::NOROWS ) );
      }

      void expectOwnedBegin()
      {
         EXPECT_CALL( db, transactionActive() ).WillOnce( Return( false ) );
         EXPECT_CALL( db, beginTransaction( _ ) ).WillOnce( Return( true ) );
      }

      void expectStatus( const QStringList& query, int status = IUS_DB2::OK )
      {
         EXPECT_CALL( db, statusQuery( args( query ) ) ).WillOnce( Return( status ) );
         if ( status == IUS_DB2::OK )
         {
            EXPECT_CALL( db, lastErrno() ).WillOnce( Return( status ) );
         }
         else
         {
            // Failure branches read the status again for their log line.
            EXPECT_CALL( db, lastErrno() ).Times( AtLeast( 1 ) ).WillRepeatedly( Return( status ) );
         }
      }

      static QStringList newBufferArgs()
      {
         return { "new_buffer", kGuid, "Phosphate & salt", "4.6000e-10", "7.4000", "1.005120", "1.02130", "0", "1", "23" };
      }

      static QStringList updateArgs()
      {
         return { "update_buffer", "41", "Phosphate & salt", "4.6000e-10", "7.4000", "1.005120", "1.02130", "0", "1" };
      }
};

// Load

TEST_F( BufferDb, LoadMapsInfoColumnsComponentsAndProfile )
{
   const QMap<double, double> stored{ { 260.0, 0.5 }, { 280.0, 1.25 } };
   {
      InSequence sequence;
      expectInfoRow( "Phosphate & salt" );
      EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "1" ) ) );
      EXPECT_CALL( db, query( args( { "get_buffer_components", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "5" ) ) );
      EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( "0.15" ) ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "6" ) ) );
      EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( "0.025" ) ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
      expectComponentRow( "5", "Sodium chloride" );
      expectComponentRow( "6", "Glycerol" );
      expectNoCosedComponents();
      expectProfileRead( "41", profileXml( stored ) );
   }
   buffer.componentIDs << "stale";
   buffer.concentration << 9.0;

   ASSERT_TRUE( buffer.readFromDB( &db, "41" ) );

   EXPECT_EQ( QString( "41" ), buffer.bufferID );
   EXPECT_EQ( kGuid, buffer.GUID );
   EXPECT_EQ( QString( "Phosphate & salt" ), buffer.description );
   EXPECT_DOUBLE_EQ( 4.6e-10, buffer.compressibility );
   EXPECT_DOUBLE_EQ( 7.25, buffer.pH );
   EXPECT_DOUBLE_EQ( 1.0213, buffer.viscosity );
   EXPECT_DOUBLE_EQ( 1.00512, buffer.density );
   EXPECT_EQ( QString( "Investigator, Test" ), buffer.person );
   EXPECT_TRUE( buffer.manual );
   EXPECT_EQ( ( QStringList{ "5", "6" } ), buffer.componentIDs );
   EXPECT_EQ( ( QList<double>{ 0.15, 0.025 } ), buffer.concentration );
   ASSERT_EQ( 2, buffer.component.size() );
   EXPECT_EQ( QString( "5" ), buffer.component[0].componentID );
   EXPECT_EQ( QString( "Sodium chloride" ), buffer.component[0].name );
   EXPECT_EQ( QString( "6" ), buffer.component[1].componentID );
   EXPECT_EQ( QString( "Glycerol" ), buffer.component[1].name );
   EXPECT_DOUBLE_EQ( 6.0, buffer.component[1].visc_coeff[5] );
   EXPECT_EQ( stored, buffer.extinction );
}

TEST_F( BufferDb, LoadTakesTheManualFlagFromTheDescriptionMarker )
{
   {
      InSequence sequence;
      expectInfoRow( "Phosphate  [M]" );
      // The marker decides; the stored flag column is not read.
      EXPECT_CALL( db, query( args( { "get_buffer_components", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
      expectNoCosedComponents();
      expectProfileRead( "41", profileXml( { { 280.0, 1.0 } } ) );
   }
   EXPECT_CALL( db, value( 6 ) ).Times( 0 );

   ASSERT_TRUE( buffer.readFromDB( &db, "41" ) );

   EXPECT_TRUE( buffer.manual );
   EXPECT_EQ( QString( "Phosphate" ), buffer.description );
   EXPECT_TRUE( buffer.componentIDs.isEmpty() );
   EXPECT_TRUE( buffer.component.isEmpty() );
}

TEST_F( BufferDb, LoadStopsAtAFailedInfoQueryAndKeepsTheBuffer )
{
   prepareBuffer();
   buffer.bufferID = "7";
   {
      InSequence sequence;
      EXPECT_CALL( db, query( args( { "get_buffer_info", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::DBERROR ) );
   }

   EXPECT_FALSE( buffer.readFromDB( &db, "41" ) );

   EXPECT_EQ( QString( "7" ), buffer.bufferID );
   EXPECT_EQ( QString( "Phosphate & salt" ), buffer.description );
   EXPECT_EQ( ( QStringList{ "5", "6" } ), buffer.componentIDs );
}

TEST_F( BufferDb, LoadWithoutABufferRowFailsAndKeepsTheBuffer )
{
   prepareLoadedBuffer();
   {
      InSequence sequence;
      EXPECT_CALL( db, query( args( { "get_buffer_info", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
   }

   EXPECT_FALSE( buffer.readFromDB( &db, "41" ) );

   expectLoadedBufferUnchanged();
}

TEST_F( BufferDb, LoadWithoutAStoredProfileHasNoExtinction )
{
   prepareLoadedBuffer();
   {
      InSequence sequence;
      expectInfoRow( "Phosphate & salt" );
      EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "0" ) ) );
      EXPECT_CALL( db, query( args( { "get_buffer_components", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
      expectNoCosedComponents();
      EXPECT_CALL( db, query( args( { "get_eprofile", "41", "Buffer" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
   }

   ASSERT_TRUE( buffer.readFromDB( &db, "41" ) );

   EXPECT_EQ( QString( "41" ), buffer.bufferID );
   EXPECT_TRUE( buffer.componentIDs.isEmpty() );
   EXPECT_TRUE( buffer.extinction.isEmpty() );
}

TEST_F( BufferDb, LoadStopsAtAFailedComponentQuery )
{
   prepareLoadedBuffer();
   {
      InSequence sequence;
      expectInfoRow( "Phosphate & salt" );
      EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "0" ) ) );
      EXPECT_CALL( db, query( args( { "get_buffer_components", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::DBERROR ) );
   }

   EXPECT_FALSE( buffer.readFromDB( &db, "41" ) );

   expectLoadedBufferUnchanged();
}

TEST_F( BufferDb, LoadFailsWhenAComponentCannotBeRead )
{
   prepareLoadedBuffer();
   {
      InSequence sequence;
      expectInfoRow( "Phosphate & salt" );
      EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "0" ) ) );
      EXPECT_CALL( db, query( args( { "get_buffer_components", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "5" ) ) );
      EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( "0.15" ) ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "6" ) ) );
      EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( "0.025" ) ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
      EXPECT_CALL( db, query( args( { "get_buffer_component_info", "5" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
   }
   // Neither the second component nor the profile is read.

   EXPECT_FALSE( buffer.readFromDB( &db, "41" ) );

   expectLoadedBufferUnchanged();
}

// Save

TEST_F( BufferDb, SaveCreatesANewBufferWithComponentsProfileAndDiskCopy )
{
   prepareBuffer();
   buffer.extinction              = { { 260.0, 0.5 }, { 280.0, 1.25 } };
   buffer.new_or_changed_spectrum = true;
   QString sentProfile;
   {
      InSequence sequence;
      expectLookup( false );
      expectOwnedBegin();
      expectStatus( newBufferArgs() );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 88 ) );
      expectStatus( { "add_buffer_component", "88", "5", "0.15000" } );
      expectStatus( { "add_buffer_component", "88", "6", "0.02500" } );
      EXPECT_CALL( db, query( args( { "get_eprofile", "88", "Buffer" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) )
         .WillOnce( Invoke(
            [&sentProfile]( const QStringList& query )
            {
               EXPECT_EQ( ( QStringList{ "new_eprofile", "88", "Buffer", "molarExtinction" } ), query.mid( 0, 4 ) );
               sentProfile = query.value( 4 );
               return IUS_DB2::OK;
            } ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 9 ) );
      EXPECT_CALL( db, commitTransaction( _ ) )
         .WillOnce( Invoke(
            [&]()
            {
               EXPECT_TRUE( diskCopy().isEmpty() );
               return true;
            } ) );
   }

   EXPECT_EQ( 88, buffer.saveToDB( &db, "1" ) );

   EXPECT_EQ( QString( "88" ), buffer.bufferID );
   EXPECT_FALSE( buffer.new_or_changed_spectrum );
   EXPECT_EQ( buffer.extinction, profileValues( sentProfile ) );

   const QString file = diskCopy();
   ASSERT_FALSE( file.isEmpty() );
   US_Buffer disk;
   ASSERT_TRUE( disk.readFromDisk( file ) );
   EXPECT_EQ( kGuid, disk.GUID );
   EXPECT_EQ( QString( "Phosphate & salt" ), disk.description );
   EXPECT_DOUBLE_EQ( 7.4, disk.pH );
   EXPECT_EQ( ( QStringList{ "5", "6" } ), disk.componentIDs );
   EXPECT_EQ( ( QList<double>{ 0.15, 0.025 } ), disk.concentration );
   EXPECT_EQ( buffer.extinction, disk.extinction );
}

TEST_F( BufferDb, SaveReportsAFailedProfileWriteAndKeepsTheSpectrumPending )
{
   prepareBuffer();
   buffer.component.clear();
   buffer.componentIDs.clear();
   buffer.concentration.clear();
   buffer.extinction              = { { 280.0, 1.25 } };
   buffer.new_or_changed_spectrum = true;
   {
      InSequence sequence;
      expectLookup( false );
      expectOwnedBegin();
      expectStatus( newBufferArgs() );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 88 ) );
      EXPECT_CALL( db, query( args( { "get_eprofile", "88", "Buffer" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) ).WillOnce( Return( IUS_DB2::DBERROR ) );
      EXPECT_CALL( db, rollbackTransaction( _ ) ).WillOnce( Return( true ) );
   }

   EXPECT_EQ( -5, buffer.saveToDB( &db, "1" ) );
   EXPECT_TRUE( buffer.new_or_changed_spectrum );
   EXPECT_TRUE( diskCopy().isEmpty() );
}

TEST_F( BufferDb, SaveCreatesAMissingBuffersDirectory )
{
   prepareBuffer();
   buffer.component.clear();
   buffer.componentIDs.clear();
   buffer.concentration.clear();
   ASSERT_TRUE( QDir( bufferPath() ).removeRecursively() );
   {
      InSequence sequence;
      expectLookup( false );
      expectOwnedBegin();
      expectStatus( newBufferArgs() );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 88 ) );
      EXPECT_CALL( db, commitTransaction( _ ) )
         .WillOnce( Invoke(
            [&]()
            {
               EXPECT_TRUE( diskCopy().isEmpty() );
               return true;
            } ) );
   }

   QString error = "stale error";
   EXPECT_EQ( 88, buffer.saveToDB( &db, "1", &error ) );
   EXPECT_TRUE( error.isEmpty() );
   EXPECT_FALSE( diskCopy().isEmpty() );
}

TEST_F( BufferDb, SaveReportsAFailedDiskCopy )
{
   prepareBuffer();
   buffer.component.clear();
   buffer.componentIDs.clear();
   buffer.concentration.clear();
   // A file where the buffers directory should be makes the disk copy impossible.
   ASSERT_TRUE( QDir( bufferPath() ).removeRecursively() );
   {
      QFile blocker( bufferPath() );
      ASSERT_TRUE( blocker.open( QIODevice::WriteOnly ) );
   }
   {
      InSequence sequence;
      expectLookup( false );
      expectOwnedBegin();
      expectStatus( newBufferArgs() );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 88 ) );
      EXPECT_CALL( db, commitTransaction( _ ) )
         .WillOnce( Invoke(
            [&]()
            {
               EXPECT_TRUE( diskCopy().isEmpty() );
               return true;
            } ) );
   }

   QString error;
   EXPECT_EQ( -6, buffer.saveToDB( &db, "1", &error ) );
   EXPECT_TRUE( error.contains( bufferPath() ) );
   EXPECT_EQ( QString( "88" ), buffer.bufferID );
}

TEST_F( BufferDb, DiskCopyKeepsEachSpectrumAtItsOwnWavelengths )
{
   prepareBuffer();
   buffer.extinction   = { { 250.0, 0.75 }, { 280.0, 1.25 } };
   buffer.refraction   = { { 600.0, 1.333 } };
   buffer.fluorescence = { { 350.0, 0.5 }, { 450.0, 0.25 }, { 550.0, 0.125 } };
   const QString file  = bufferPath() + "/spectra.xml";
   ASSERT_TRUE( buffer.writeToDisk( file ) );

   US_Buffer disk;
   ASSERT_TRUE( disk.readFromDisk( file ) );
   EXPECT_EQ( buffer.extinction, disk.extinction );
   EXPECT_EQ( buffer.refraction, disk.refraction );
   EXPECT_EQ( buffer.fluorescence, disk.fluorescence );
   ASSERT_TRUE( QFile::remove( file ) );
}

TEST_F( BufferDb, SaveUpdatesAnExistingBufferAndReplacesItsComponents )
{
   prepareBuffer();
   buffer.description             = "Phosphate & salt  [M]";
   buffer.extinction              = { { 280.0, 1.25 } };
   buffer.new_or_changed_spectrum = false;
   {
      InSequence sequence;
      expectLookup( true );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "41" ) ) );
      // The manual marker is stripped from the stored description.
      expectOwnedBegin();
      expectStatus( updateArgs() );
      expectStatus( { "delete_buffer_components", "41" }, IUS_DB2::OK );
      expectStatus( { "delete_buffer_cosed_components", "41" } );
      expectStatus( { "add_buffer_component", "41", "5", "0.15000" } );
      expectStatus( { "add_buffer_component", "41", "6", "0.02500" } );
      EXPECT_CALL( db, commitTransaction( _ ) )
         .WillOnce( Invoke(
            [&]()
            {
               EXPECT_TRUE( diskCopy().isEmpty() );
               return true;
            } ) );
   }
   // An unchanged spectrum is not rewritten.
   EXPECT_CALL( db, lastInsertID() ).Times( 0 );

   EXPECT_EQ( 41, buffer.saveToDB( &db, "1" ) );

   EXPECT_EQ( QString( "41" ), buffer.bufferID );
   EXPECT_FALSE( diskCopy().isEmpty() );
}

TEST_F( BufferDb, SaveTreatsNoComponentsToDeleteAsSuccess )
{
   prepareBuffer();
   buffer.component.clear();
   buffer.componentIDs.clear();
   buffer.concentration.clear();
   {
      InSequence sequence;
      expectLookup( true );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "41" ) ) );
      expectOwnedBegin();
      expectStatus( updateArgs() );
      EXPECT_CALL( db, statusQuery( args( { "delete_buffer_components", "41" } ) ) ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      // An empty cosed list still clears the stored links.
      EXPECT_CALL( db, statusQuery( args( { "delete_buffer_cosed_components", "41" } ) ) ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, commitTransaction( _ ) )
         .WillOnce( Invoke(
            [&]()
            {
               EXPECT_TRUE( diskCopy().isEmpty() );
               return true;
            } ) );
   }

   ASSERT_TRUE( buffer.cosed_component.isEmpty() );
   EXPECT_EQ( 41, buffer.saveToDB( &db, "1" ) );
}

TEST_F( BufferDb, SaveReplacesTheStoredProfileWithTheNewValues )
{
   prepareBuffer();
   buffer.component.clear();
   buffer.componentIDs.clear();
   buffer.concentration.clear();
   const QMap<double, double> replacement{ { 250.0, 0.75 }, { 280.0, 2.5 } };
   buffer.extinction              = replacement;
   buffer.new_or_changed_spectrum = true;
   buffer.replace_spectrum        = true;
   QString sentProfile;
   {
      InSequence sequence;
      expectLookup( true );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "41" ) ) );
      expectOwnedBegin();
      expectStatus( updateArgs() );
      expectStatus( { "delete_buffer_components", "41" } );
      expectStatus( { "delete_buffer_cosed_components", "41" } );
      expectProfileRead( "41", profileXml( { { 300.0, 9.0 } } ) );
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) )
         .WillOnce( Invoke(
            [&sentProfile]( const QStringList& query )
            {
               EXPECT_EQ( ( QStringList{ "update_eprofile", "9", "41", "Buffer", "molarExtinction" } ), query.mid( 0, 5 ) );
               sentProfile = query.value( 5 );
               return IUS_DB2::OK;
            } ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, commitTransaction( _ ) )
         .WillOnce( Invoke(
            [&]()
            {
               EXPECT_TRUE( diskCopy().isEmpty() );
               return true;
            } ) );
   }

   EXPECT_EQ( 41, buffer.saveToDB( &db, "1" ) );

   EXPECT_EQ( replacement, profileValues( sentProfile ) );
   EXPECT_EQ( replacement, buffer.extinction );
   EXPECT_FALSE( buffer.replace_spectrum );
   EXPECT_FALSE( buffer.new_or_changed_spectrum );
}

TEST_F( BufferDb, SaveInsertsMissingProfilesButUpdatesMalformedStoredProfiles )
{
   const QMap<double, double> replacement{ { 250.0, 0.75 }, { 280.0, 2.5 } };
   // No stored row, or a row whose XML holds no profile: either way the profile is created.
   for ( const QString malformed : { QString(), QString( "corrupt" ), QString( "<extinctionProfile/><!--trailing--><extra/>" ) } )
   {
      removeDiskCopy();
      const bool unreadable = !malformed.isEmpty();
      SCOPED_TRACE( malformed.toStdString() );
      prepareBuffer();
      buffer.component.clear();
      buffer.componentIDs.clear();
      buffer.concentration.clear();
      buffer.extinction              = replacement;
      buffer.new_or_changed_spectrum = true;
      buffer.replace_spectrum        = true;
      QString sentProfile;
      {
         InSequence sequence;
         expectLookup( true );
         EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "41" ) ) );
         expectOwnedBegin();
         expectStatus( updateArgs() );
         expectStatus( { "delete_buffer_components", "41" } );
         expectStatus( { "delete_buffer_cosed_components", "41" } );
         EXPECT_CALL( db, query( args( { "get_eprofile", "41", "Buffer" } ) ) );
         if ( unreadable )
         {
            EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
            EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
            EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "9" ) ) );
            EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "molarExtinction" ) ) );
            EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( malformed ) ) );
            // The create path finds the stored row and updates it in place.
            EXPECT_CALL( db, query( args( { "get_eprofile", "41", "Buffer" } ) ) );
            EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
            EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
            EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "9" ) ) );
         }
         else
         {
            EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
            EXPECT_CALL( db, query( args( { "get_eprofile", "41", "Buffer" } ) ) );
            EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
         }
         EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) )
            .WillOnce( Invoke(
               [&sentProfile, unreadable]( const QStringList& query )
               {
                  const QStringList head = unreadable ? QStringList{ "update_eprofile", "9", "41", "Buffer", "molarExtinction" }
                                                      : QStringList{ "new_eprofile", "41", "Buffer", "molarExtinction" };
                  EXPECT_EQ( head, query.mid( 0, head.size() ) );
                  sentProfile = query.value( head.size() );
                  return IUS_DB2::OK;
               } ) );
         if ( !unreadable )
         {
            EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 9 ) );
         }
         EXPECT_CALL( db, commitTransaction( _ ) )
            .WillOnce( Invoke(
               [&]()
               {
                  EXPECT_TRUE( diskCopy().isEmpty() );
                  return true;
               } ) );
      }

      EXPECT_EQ( 41, buffer.saveToDB( &db, "1" ) );

      EXPECT_EQ( replacement, profileValues( sentProfile ) );
      EXPECT_EQ( replacement, buffer.extinction );
      EXPECT_FALSE( buffer.replace_spectrum );
      ::testing::Mock::VerifyAndClearExpectations( &db );
   }
}

TEST_F( BufferDb, FailedLookupStopsBeforeAnyWrite )
{
   prepareBuffer();
   buffer.bufferID = "7";
   {
      InSequence sequence;
      EXPECT_CALL( db, query( args( { "get_bufferID", kGuid } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::DBERROR ) );
   }

   EXPECT_EQ( -9, buffer.saveToDB( &db, "1" ) );

   EXPECT_EQ( QString( "7" ), buffer.bufferID );
   EXPECT_TRUE( diskCopy().isEmpty() );
}

TEST_F( BufferDb, FailedCreateKeepsTheIdAndWritesNothingElse )
{
   prepareBuffer();
   buffer.bufferID                = "7";
   buffer.extinction              = { { 280.0, 1.25 } };
   buffer.new_or_changed_spectrum = true;
   {
      InSequence sequence;
      expectLookup( false );
      expectOwnedBegin();
      expectStatus( newBufferArgs(), IUS_DB2::DBERROR );
      EXPECT_CALL( db, lastError() ).WillOnce( Return( QString( "insert permission denied" ) ) );
      EXPECT_CALL( db, rollbackTransaction( _ ) )
         .WillOnce( Invoke(
            []( QString& e )
            {
               e.clear();
               return true;
            } ) );
   }
   EXPECT_CALL( db, lastInsertID() ).Times( 0 );

   QString error;
   EXPECT_EQ( -1, buffer.saveToDB( &db, "1", &error ) );
   EXPECT_EQ( QString( "insert permission denied" ), error );

   EXPECT_EQ( QString( "7" ), buffer.bufferID );
   EXPECT_TRUE( buffer.new_or_changed_spectrum );
   EXPECT_TRUE( diskCopy().isEmpty() );
}

TEST_F( BufferDb, FailedUpdateStopsBeforeTheComponents )
{
   prepareBuffer();
   {
      InSequence sequence;
      expectLookup( true );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "41" ) ) );
      expectOwnedBegin();
      expectStatus( updateArgs(), IUS_DB2::DBERROR );
      EXPECT_CALL( db, rollbackTransaction( _ ) ).WillOnce( Return( true ) );
   }

   EXPECT_EQ( -2, buffer.saveToDB( &db, "1" ) );
   EXPECT_TRUE( diskCopy().isEmpty() );
}

TEST_F( BufferDb, FailedComponentDeleteStopsBeforeTheNewComponents )
{
   prepareBuffer();
   {
      InSequence sequence;
      expectLookup( true );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "41" ) ) );
      expectOwnedBegin();
      expectStatus( updateArgs() );
      expectStatus( { "delete_buffer_components", "41" }, IUS_DB2::DBERROR );
      EXPECT_CALL( db, rollbackTransaction( _ ) ).WillOnce( Return( true ) );
   }

   EXPECT_EQ( -3, buffer.saveToDB( &db, "1" ) );
   EXPECT_TRUE( diskCopy().isEmpty() );
}

TEST_F( BufferDb, FailedCosedComponentDeleteRollsBackAndKeepsTheIds )
{
   prepareBuffer();
   buffer.bufferID = "7";
   US_CosedComponent cc;
   cc.id          = 11;
   cc.componentID = "11";
   cc.GUID        = "c05ed000-0000-4000-8000-000000000001";
   cc.name        = "CsCl";
   buffer.cosed_component << cc;
   buffer.cosed_componentIDs << "11";
   {
      InSequence sequence;
      expectLookup( true );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "41" ) ) );
      expectOwnedBegin();
      expectStatus( updateArgs() );
      expectStatus( { "delete_buffer_components", "41" } );
      expectStatus( { "delete_buffer_cosed_components", "41" }, IUS_DB2::DBERROR );
      EXPECT_CALL( db, lastError() ).WillOnce( Return( QString( "cosed link delete failed" ) ) );
      EXPECT_CALL( db, rollbackTransaction( _ ) ).WillOnce( Return( true ) );
   }

   QString error = "stale";
   EXPECT_EQ( -3, buffer.saveToDB( &db, "1", &error ) );
   EXPECT_EQ( QString( "cosed link delete failed" ), error );
   EXPECT_EQ( QString( "7" ), buffer.bufferID );
   EXPECT_EQ( 11, buffer.cosed_component[0].id );
   EXPECT_EQ( QString( "11" ), buffer.cosed_component[0].componentID );
   EXPECT_EQ( QStringList{ "11" }, buffer.cosed_componentIDs );
   EXPECT_TRUE( diskCopy().isEmpty() );
}

TEST_F( BufferDb, FailedComponentStopsBeforeTheNextComponentAndTheProfile )
{
   prepareBuffer();
   buffer.extinction              = { { 280.0, 1.25 } };
   buffer.new_or_changed_spectrum = true;
   {
      InSequence sequence;
      expectLookup( false );
      expectOwnedBegin();
      expectStatus( newBufferArgs() );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 88 ) );
      expectStatus( { "add_buffer_component", "88", "5", "0.15000" }, IUS_DB2::DBERROR );
      EXPECT_CALL( db, rollbackTransaction( _ ) ).WillOnce( Return( true ) );
   }

   EXPECT_EQ( -4, buffer.saveToDB( &db, "1" ) );

   EXPECT_TRUE( buffer.new_or_changed_spectrum );
   EXPECT_TRUE( diskCopy().isEmpty() );
}

TEST_F( BufferDb, FailedBeginDoesNotWriteOrRollback )
{
   prepareBuffer();
   InSequence sequence;
   EXPECT_CALL( db, query( args( { "get_bufferID", kGuid } ) ) );
   EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
   EXPECT_CALL( db, transactionActive() ).WillOnce( Return( false ) );
   EXPECT_CALL( db, beginTransaction( _ ) )
      .WillOnce( Invoke(
         []( QString& e )
         {
            e = "cannot begin on disconnected database";
            return false;
         } ) );
   QString error = "stale error";
   EXPECT_EQ( -7, buffer.saveToDB( &db, "1", &error ) );
   EXPECT_EQ( QString( "cannot begin on disconnected database" ), error );
   EXPECT_TRUE( diskCopy().isEmpty() );
}

TEST_F( BufferDb, FailedSecondComponentRollsBackInsertAndUpdate )
{
   for ( bool existing : { false, true } )
   {
      SCOPED_TRACE( existing );
      buffer = US_Buffer();
      prepareBuffer();
      buffer.bufferID                = "7";
      buffer.new_or_changed_spectrum = true;
      buffer.replace_spectrum        = true;
      {
         InSequence sequence;
         expectLookup( existing );
         if ( existing )
         {
            EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
            EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "41" ) ) );
            expectOwnedBegin();
            expectStatus( updateArgs() );
            expectStatus( { "delete_buffer_components", "41" } );
            expectStatus( { "delete_buffer_cosed_components", "41" } );
         }
         else
         {
            expectOwnedBegin();
            expectStatus( newBufferArgs() );
            EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 41 ) );
         }
         expectStatus( { "add_buffer_component", "41", "5", "0.15000" } );
         expectStatus( { "add_buffer_component", "41", "6", "0.02500" }, IUS_DB2::DBERROR );
         EXPECT_CALL( db, rollbackTransaction( _ ) ).WillOnce( Return( true ) );
      }
      EXPECT_EQ( -4, buffer.saveToDB( &db, "1" ) );
      EXPECT_EQ( QString( "7" ), buffer.bufferID );
      EXPECT_TRUE( buffer.new_or_changed_spectrum );
      EXPECT_TRUE( buffer.replace_spectrum );
      EXPECT_TRUE( diskCopy().isEmpty() );
      ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );
   }
}

TEST_F( BufferDb, FailedCommitOrRollbackDoesNotPublishIdOrDiskCopy )
{
   for ( bool rollbackOK : { true, false } )
   {
      buffer = US_Buffer();
      prepareBuffer();
      buffer.bufferID = "7";
      buffer.component.clear();
      {
         InSequence sequence;
         expectLookup( false );
         expectOwnedBegin();
         expectStatus( newBufferArgs() );
         EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 88 ) );
         EXPECT_CALL( db, commitTransaction( _ ) )
            .WillOnce( Invoke(
               []( QString& e )
               {
                  e = "connection lost during commit";
                  return false;
               } ) );
         EXPECT_CALL( db, rollbackTransaction( _ ) )
            .WillOnce( Invoke(
               [&]( QString& e )
               {
                  e = rollbackOK ? QString() : QString( "rollback connection lost" );
                  return rollbackOK;
               } ) );
      }
      QString error;
      EXPECT_EQ( rollbackOK ? -8 : -10, buffer.saveToDB( &db, "1", &error ) );
      EXPECT_TRUE( error.contains( "connection lost during commit" ) );
      EXPECT_EQ( !rollbackOK, error.contains( "rollback connection lost" ) );
      EXPECT_EQ( QString( "7" ), buffer.bufferID );
      EXPECT_TRUE( diskCopy().isEmpty() );
      ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );
   }
}

TEST_F( BufferDb, FailedCommitKeepsWrittenSpectrumPendingAndPreservesDiskCopy )
{
   prepareBuffer();
   buffer.bufferID        = "7";
   const QString filename = bufferPath() + "/B0000001.xml";
   ASSERT_TRUE( buffer.writeToDisk( filename ) );
   QFile before( filename );
   ASSERT_TRUE( before.open( QIODevice::ReadOnly ) );
   const QByteArray previous = before.readAll();
   before.close();

   buffer.component.clear();
   buffer.extinction              = { { 280.0, 1.25 } };
   buffer.new_or_changed_spectrum = true;
   buffer.replace_spectrum        = false;
   {
      InSequence sequence;
      expectLookup( false );
      expectOwnedBegin();
      expectStatus( newBufferArgs() );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 88 ) );
      EXPECT_CALL( db, query( args( { "get_eprofile", "88", "Buffer" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) )
         .WillOnce( Invoke(
            []( const QStringList& query )
            {
               EXPECT_EQ( ( QStringList{ "new_eprofile", "88", "Buffer", "molarExtinction" } ), query.mid( 0, 4 ) );
               EXPECT_EQ( ( QMap<double, double>{ { 280.0, 1.25 } } ), profileValues( query.value( 4 ) ) );
               return IUS_DB2::OK;
            } ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 9 ) );
      EXPECT_CALL( db, commitTransaction( _ ) ).WillOnce( Return( false ) );
      EXPECT_CALL( db, rollbackTransaction( _ ) ).WillOnce( Return( true ) );
   }
   EXPECT_EQ( -8, buffer.saveToDB( &db, "1" ) );
   EXPECT_EQ( QString( "7" ), buffer.bufferID );
   EXPECT_TRUE( buffer.new_or_changed_spectrum );
   EXPECT_FALSE( buffer.replace_spectrum );
   QFile after( filename );
   ASSERT_TRUE( after.open( QIODevice::ReadOnly ) );
   EXPECT_EQ( previous, after.readAll() );
}

TEST_F( BufferDb, ParticipatesInCallerTransactionWithoutCommittingOrWritingDisk )
{
   prepareBuffer();
   buffer.component.clear();
   buffer.extinction              = { { 280.0, 1.25 } };
   buffer.new_or_changed_spectrum = true;
   buffer.replace_spectrum        = false;
   {
      InSequence sequence;
      expectLookup( false );
      EXPECT_CALL( db, transactionActive() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, statusQuery( args( newBufferArgs() ) ) ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 88 ) );
      EXPECT_CALL( db, query( args( { "get_eprofile", "88", "Buffer" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) )
         .WillOnce( Invoke(
            []( const QStringList& q )
            {
               EXPECT_EQ( ( QStringList{ "new_eprofile", "88", "Buffer", "molarExtinction" } ), q.mid( 0, 4 ) );
               return IUS_DB2::OK;
            } ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 9 ) );
   }
   EXPECT_EQ( 88, buffer.saveToDB( &db, "1" ) );
   EXPECT_EQ( QString( "88" ), buffer.bufferID );
   EXPECT_TRUE( buffer.new_or_changed_spectrum );
   EXPECT_TRUE( diskCopy().isEmpty() );
   // StrictMock rejects any begin, commit, or rollback by this participant.
}

TEST_F( BufferDb, ParticipatingFailureLeavesRollbackToCaller )
{
   prepareBuffer();
   buffer.bufferID = "7";
   {
      InSequence sequence;
      expectLookup( false );
      EXPECT_CALL( db, transactionActive() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, statusQuery( args( newBufferArgs() ) ) ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 88 ) );
      expectStatus( { "add_buffer_component", "88", "5", "0.15000" } );
      expectStatus( { "add_buffer_component", "88", "6", "0.02500" }, IUS_DB2::DBERROR );
   }
   EXPECT_EQ( -4, buffer.saveToDB( &db, "1" ) );
   EXPECT_EQ( QString( "7" ), buffer.bufferID );
   EXPECT_TRUE( diskCopy().isEmpty() );
}

TEST_F( BufferDb, LoadReadsCosedComponentsAndMapsAllFields )
{
   {
      InSequence sequence;
      expectInfoRow( "Phosphate & salt" );
      EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "0" ) ) );
      EXPECT_CALL( db, query( args( { "get_buffer_components", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
      EXPECT_CALL( db, query( args( { "get_cosed_components", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "12" ) ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
      EXPECT_CALL( db, query( args( { "get_cosed_component_info", "12" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "Sucrose" ) ) );
      EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "0.0005" ) ) );
      EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( "2.5" ) ) );
      EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( "5.2" ) ) );
      EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( "1.0 0.1 0.01 0.001 1e-4 1e-5" ) ) );
      EXPECT_CALL( db, value( 5 ) ).WillOnce( Return( QVariant( "1.002 0.2 0.02 0.002 2e-4 2e-5" ) ) );
      EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "1" ) ) );
      EXPECT_CALL( db, value( 7 ) ).WillOnce( Return( QVariant( "cosed-guid-12" ) ) );
      EXPECT_CALL( db, value( 8 ) ).WillOnce( Return( QVariant( "0.618" ) ) );
      EXPECT_CALL( db, query( args( { "get_eprofile", "41", "Buffer" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
   }

   ASSERT_TRUE( buffer.readFromDB( &db, "41" ) );
   EXPECT_EQ( QStringList{ "12" }, buffer.cosed_componentIDs );
   ASSERT_EQ( 1, buffer.cosed_component.size() );
   const US_CosedComponent& cc = buffer.cosed_component[0];
   EXPECT_EQ( 12, cc.id );
   EXPECT_EQ( QString( "12" ), cc.componentID );
   EXPECT_EQ( QString( "Sucrose" ), cc.name );
   EXPECT_EQ( QString( "cosed-guid-12" ), cc.GUID );
   EXPECT_DOUBLE_EQ( 0.0005, cc.conc );
   EXPECT_DOUBLE_EQ( 2.5e-13, cc.s_coeff );
   EXPECT_DOUBLE_EQ( 5.2e-6, cc.d_coeff );
   EXPECT_DOUBLE_EQ( 0.618, cc.vbar );
   EXPECT_TRUE( cc.overlaying );
   EXPECT_DOUBLE_EQ( 1e-5, cc.dens_coeff[5] );
   EXPECT_DOUBLE_EQ( 2e-5, cc.visc_coeff[5] );
}

TEST_F( BufferDb, LoadFailsWhenCosedComponentsProcedureIsMissing )
{
   prepareLoadedBuffer();
   US_CosedComponent existing;
   existing.id          = 12;
   existing.componentID = "12";
   existing.GUID        = "c05ed000-0000-4000-8000-00000000000f";
   existing.name        = "Sucrose";
   existing.conc        = 0.25;
   existing.overlaying  = true;
   buffer.cosed_component << existing;
   buffer.cosed_componentIDs << "12";

   {
      InSequence sequence;
      expectInfoRow( "Phosphate & salt" );
      EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "0" ) ) );
      EXPECT_CALL( db, query( args( { "get_buffer_components", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
      EXPECT_CALL( db, query( args( { "get_cosed_components", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::DBERROR ) );
      EXPECT_CALL( db, lastError() ).WillOnce( Return( QString( "PROCEDURE us3.get_cosed_components does not exist" ) ) );
   }

   EXPECT_FALSE( buffer.readFromDB( &db, "41" ) );
   expectLoadedBufferUnchanged();
   EXPECT_EQ( QStringList{ "12" }, buffer.cosed_componentIDs );
   ASSERT_EQ( 1, buffer.cosed_component.size() );
   EXPECT_EQ( existing, buffer.cosed_component[0] );

   // A subsequent save on the preserved buffer must still persist the stored component rather than erasing it.
   ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );
   buffer.component.clear();
   buffer.componentIDs.clear();
   buffer.concentration.clear();
   {
      InSequence sequence;
      expectLookup( true );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "41" ) ) );
      expectOwnedBegin();
      expectStatus( updateArgs() );
      expectStatus( { "delete_buffer_components", "41" } );
      expectStatus( { "delete_buffer_cosed_components", "41" } );
      EXPECT_CALL( db, query( args( { "get_cosed_componentID", "c05ed000-0000-4000-8000-00000000000f" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "12" ) ) );
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) )
         .WillOnce( Invoke(
            []( const QStringList& q )
            {
               EXPECT_EQ( QString( "update_cosed_component" ), q.value( 0 ) );
               EXPECT_EQ( QString( "12" ), q.value( 2 ) );
               return IUS_DB2::OK;
            } ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, commitTransaction( _ ) ).WillOnce( Return( true ) );
   }
   EXPECT_EQ( 41, buffer.saveToDB( &db, "1" ) );
   EXPECT_EQ( QStringList{ "12" }, buffer.cosed_componentIDs );
}

TEST_F( BufferDb, LoadFailsWhenCosedComponentQueryLosesConnection )
{
   prepareLoadedBuffer();
   {
      InSequence sequence;
      expectInfoRow( "Phosphate & salt" );
      EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "0" ) ) );
      EXPECT_CALL( db, query( args( { "get_buffer_components", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
      EXPECT_CALL( db, query( args( { "get_cosed_components", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::DBERROR ) );
      EXPECT_CALL( db, lastError() ).WillOnce( Return( QString( "Lost connection to MySQL server during query" ) ) );
   }

   QString error = "stale";
   EXPECT_FALSE( buffer.readFromDB( &db, "41", &error ) );
   EXPECT_EQ( QString( "Lost connection to MySQL server during query" ), error );
   expectLoadedBufferUnchanged();
}

TEST_F( BufferDb, LoadFailsWhenACosedComponentInfoCannotBeRead )
{
   prepareLoadedBuffer();
   {
      InSequence sequence;
      expectInfoRow( "Phosphate & salt" );
      EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "0" ) ) );
      EXPECT_CALL( db, query( args( { "get_buffer_components", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
      EXPECT_CALL( db, query( args( { "get_cosed_components", "41" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "12" ) ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
      EXPECT_CALL( db, query( args( { "get_cosed_component_info", "12" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "Sucrose" ) ) );
      EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "0.5" ) ) );
      EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( "2.5" ) ) );
      EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( "5.2" ) ) );
      EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( "1.0 0.1" ) ) );
      EXPECT_CALL( db, value( 5 ) ).WillOnce( Return( QVariant( "1 2 3 4 5 6" ) ) );
      EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "0" ) ) );
      EXPECT_CALL( db, value( 7 ) ).WillOnce( Return( QVariant( "cosed-guid-12" ) ) );
      EXPECT_CALL( db, value( 8 ) ).WillOnce( Return( QVariant( "0.618" ) ) );
   }

   QString error = "stale";
   EXPECT_FALSE( buffer.readFromDB( &db, "41", &error ) );
   EXPECT_TRUE( error.contains( "Sucrose" ) ) << error.toStdString();
   EXPECT_TRUE( error.contains( "1.0 0.1" ) ) << error.toStdString();
   expectLoadedBufferUnchanged();
}

TEST_F( BufferDb, SavePersistsCosedComponentsAndUpdatesIds )
{
   prepareBuffer();
   buffer.component.clear();
   buffer.componentIDs.clear();
   buffer.concentration.clear();

   US_CosedComponent cc;
   cc.GUID       = "c05ed000-0000-4000-8000-000000000002";
   cc.name       = "CsCl";
   cc.conc       = 0.0005123456789;
   cc.s_coeff    = 1.23456789012e-13;
   cc.d_coeff    = 9.87654321098e-6;
   cc.vbar       = 0.25123456789;
   cc.overlaying = true;
   for ( int i = 0; i < 6; ++i )
   {
      cc.dens_coeff[i] = 0.123456789012 * ( i + 1 );
      cc.visc_coeff[i] = 0.234567890123 * ( i + 1 );
   }
   buffer.cosed_component << cc;

   {
      InSequence sequence;
      expectLookup( false );
      expectOwnedBegin();
      expectStatus( newBufferArgs() );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 88 ) );
      EXPECT_CALL( db, query( args( { "get_cosed_componentID", "c05ed000-0000-4000-8000-000000000002" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      const QStringList expectedAdd{
         "add_cosed_component",
         "c05ed000-0000-4000-8000-000000000002",
         "88",
         "CsCl",
         "0.0005123456789",
         "1.23456789012",
         "9.87654321098",
         "1",
         "0.123456789012 0.246913578024 0.370370367036 0.493827156048 0.61728394506 0.740740734072",
         "0.234567890123 0.469135780246 0.703703670369 0.938271560492 1.17283945061 1.40740734074",
         "0.25123456789",
      };
      EXPECT_CALL( db, statusQuery( args( expectedAdd ) ) ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 305 ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, commitTransaction( _ ) ).WillOnce( Return( true ) );
   }

   EXPECT_EQ( 88, buffer.saveToDB( &db, "1" ) );
   EXPECT_EQ( 305, buffer.cosed_component[0].id );
   EXPECT_EQ( QString( "305" ), buffer.cosed_component[0].componentID );
   EXPECT_EQ( QStringList{ "305" }, buffer.cosed_componentIDs );
}

TEST_F( BufferDb, SaveRejectsDuplicateCosedGuidsAndSameLayerNamesBeforeTouchingDb )
{
   auto makeComp = []( const QString& guid, const QString& name, bool overlaying )
   {
      US_CosedComponent cc;
      cc.GUID       = guid;
      cc.name       = name;
      cc.overlaying = overlaying;
      return cc;
   };

   const struct
   {
         const char*              label;
         QList<US_CosedComponent> comps;
         const char*              expectedSubstr;
   } invalidCases[]{
      { "duplicate guid across layers",
        { makeComp( kGuid, "A", true ), makeComp( kGuid, "B", false ) },
        "Duplicate co-sedimenting component GUID" },
      { "duplicate guid differing only in case",
        { makeComp( kGuid, "A", true ), makeComp( kGuid.toUpper(), "B", false ) },
        "Duplicate co-sedimenting component GUID" },
      { "duplicate empty guid", { makeComp( "", "A", true ), makeComp( "", "B", false ) }, "empty GUID" },
      { "duplicate upper name",
        { makeComp( "c05ed000-0000-4000-8000-000000000011", "Sucrose", true ),
          makeComp( "c05ed000-0000-4000-8000-000000000012", "Sucrose", true ) },
        "upper" },
      { "duplicate lower name",
        { makeComp( "c05ed000-0000-4000-8000-000000000011", "Sucrose", false ),
          makeComp( "c05ed000-0000-4000-8000-000000000012", "Sucrose", false ) },
        "lower" },
   };

   // StrictMock ensures zero database queries are issued before validation rejects the save.
   for ( const auto& tc : invalidCases )
   {
      SCOPED_TRACE( tc.label );
      buffer = US_Buffer();
      prepareBuffer();
      buffer.bufferID        = "7";
      buffer.cosed_component = tc.comps;

      QString error = "stale";
      EXPECT_EQ( -4, buffer.saveToDB( &db, "1", &error ) );
      EXPECT_TRUE( error.contains( tc.expectedSubstr ) ) << error.toStdString();
      EXPECT_EQ( QString( "7" ), buffer.bufferID );
      EXPECT_TRUE( diskCopy().isEmpty() );
   }
}

TEST_F( BufferDb, SaveRejectsMalformedCosedGuidsBeforeTouchingDb )
{
   const QString good  = "aaaaaaaa-0000-4000-8000-000000000001";
   const QString other = "aaaaaaaa-0000-4000-8000-000000000002";
   const struct
   {
         const char* label;
         QString     first;
         QString     second;
         int         bad; // index of the malformed GUID
   } cases[]{
      { "trailing space on the second", good, good + " ", 1 },
      { "trailing space on the first", good + " ", good, 0 },
      { "trailing newline", good, other + "\n", 1 },
      { "trailing tab", good, other + "\t", 1 },
      { "leading space", good, " " + other, 1 },
      { "blank", good, " ", 1 },
      { "braces", good, "{" + other + "}", 1 },
      { "no hyphens", good, QString( other ).remove( '-' ), 1 },
      { "too short", good, other.left( 35 ), 1 },
      { "too long", good, other + "0", 1 },
      { "non-hex digit", good, other.left( 35 ) + "g", 1 },
      { "free text", good, "dup-guid", 1 },
   };

   // StrictMock ensures zero database calls are issued.
   for ( const auto& tc : cases )
   {
      SCOPED_TRACE( tc.label );
      buffer = US_Buffer();
      prepareBuffer();
      buffer.bufferID = "7";
      US_CosedComponent sucrose;
      sucrose.id          = 11;
      sucrose.componentID = "11";
      sucrose.GUID        = tc.first;
      sucrose.name        = "Sucrose";
      sucrose.conc        = 0.3;
      US_CosedComponent cscl;
      cscl.id          = 22;
      cscl.componentID = "22";
      cscl.GUID        = tc.second;
      cscl.name        = "CsCl";
      cscl.conc        = 0.7;
      buffer.cosed_component << sucrose << cscl;
      buffer.cosed_componentIDs = QStringList{ "11", "22" };

      QString error = "stale";
      EXPECT_EQ( -4, buffer.saveToDB( &db, "1", &error ) );
      EXPECT_TRUE( error.contains( buffer.cosed_component[tc.bad].name ) ) << error.toStdString();
      EXPECT_TRUE( error.contains( "\"" + ( tc.bad == 0 ? tc.first : tc.second ) + "\"" ) ) << error.toStdString();
      EXPECT_EQ( QString( "7" ), buffer.bufferID );
      EXPECT_EQ( 11, buffer.cosed_component[0].id );
      EXPECT_EQ( 22, buffer.cosed_component[1].id );
      EXPECT_EQ( tc.first, buffer.cosed_component[0].GUID );
      EXPECT_EQ( tc.second, buffer.cosed_component[1].GUID );
      EXPECT_EQ( ( QStringList{ "11", "22" } ), buffer.cosed_componentIDs );
      EXPECT_TRUE( diskCopy().isEmpty() );
   }
}

TEST_F( BufferDb, SaveAllowsSameNameInUpperAndLowerLayersWithDistinctGuids )
{
   prepareBuffer();
   buffer.component.clear();
   buffer.componentIDs.clear();
   buffer.concentration.clear();

   US_CosedComponent upper;
   upper.GUID       = "c05ed000-0000-4000-8000-000000000003";
   upper.name       = "Sucrose";
   upper.overlaying = true;
   US_CosedComponent lower;
   lower.GUID       = "C05ED000-0000-4000-8000-000000000004";
   lower.name       = "Sucrose";
   lower.overlaying = false;
   buffer.cosed_component << upper << lower;

   {
      InSequence sequence;
      expectLookup( false );
      expectOwnedBegin();
      expectStatus( newBufferArgs() );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 88 ) );

      EXPECT_CALL( db, query( args( { "get_cosed_componentID", "c05ed000-0000-4000-8000-000000000003" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 401 ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );

      EXPECT_CALL( db, query( args( { "get_cosed_componentID", "C05ED000-0000-4000-8000-000000000004" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 402 ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );

      EXPECT_CALL( db, commitTransaction( _ ) ).WillOnce( Return( true ) );
   }

   EXPECT_EQ( 88, buffer.saveToDB( &db, "1" ) );
   EXPECT_EQ( 401, buffer.cosed_component[0].id );
   EXPECT_EQ( 402, buffer.cosed_component[1].id );
   EXPECT_EQ( ( QStringList{ "401", "402" } ), buffer.cosed_componentIDs );
}

TEST_F( BufferDb, SaveRestoresCosedComponentIdsOnRollbackAndSyncsOnSuccess )
{
   prepareBuffer();
   buffer.bufferID = "7";
   buffer.component.clear();
   buffer.componentIDs.clear();
   buffer.concentration.clear();

   US_CosedComponent first;
   first.id          = 11;
   first.componentID = "11";
   first.GUID        = "c05ed000-0000-4000-8000-000000000005";
   first.name        = "CsCl";
   first.overlaying  = true;

   US_CosedComponent second;
   second.id          = 22;
   second.componentID = "22";
   second.GUID        = "c05ed000-0000-4000-8000-000000000006";
   second.name        = "Sucrose";
   second.overlaying  = false;

   buffer.cosed_component << first << second;
   buffer.cosed_componentIDs = QStringList{ "11", "22" };

   // First component succeeds, second fails -> rollback must restore both IDs and cosed_componentIDs.
   {
      InSequence sequence;
      expectLookup( true );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "41" ) ) );
      expectOwnedBegin();
      expectStatus( updateArgs() );
      expectStatus( { "delete_buffer_components", "41" } );
      expectStatus( { "delete_buffer_cosed_components", "41" } );

      EXPECT_CALL( db, query( args( { "get_cosed_componentID", "c05ed000-0000-4000-8000-000000000005" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 501 ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );

      EXPECT_CALL( db, query( args( { "get_cosed_componentID", "c05ed000-0000-4000-8000-000000000006" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) ).WillOnce( Return( IUS_DB2::DBERROR ) );
      EXPECT_CALL( db, lastErrno() ).Times( AtLeast( 1 ) ).WillRepeatedly( Return( IUS_DB2::DBERROR ) );
      EXPECT_CALL( db, lastError() ).WillOnce( Return( QString( "second failed" ) ) );
      EXPECT_CALL( db, rollbackTransaction( _ ) ).WillOnce( Return( true ) );
   }

   QString error;
   EXPECT_EQ( -4, buffer.saveToDB( &db, "1", &error ) );
   EXPECT_EQ( QString( "7" ), buffer.bufferID );
   EXPECT_EQ( 11, buffer.cosed_component[0].id );
   EXPECT_EQ( QString( "11" ), buffer.cosed_component[0].componentID );
   EXPECT_EQ( 22, buffer.cosed_component[1].id );
   EXPECT_EQ( QString( "22" ), buffer.cosed_component[1].componentID );
   EXPECT_EQ( ( QStringList{ "11", "22" } ), buffer.cosed_componentIDs );
   ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );

   // Subsequent successful save updates IDs and synchronizes cosed_componentIDs.
   {
      InSequence sequence;
      expectLookup( true );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "41" ) ) );
      expectOwnedBegin();
      expectStatus( updateArgs() );
      expectStatus( { "delete_buffer_components", "41" } );
      expectStatus( { "delete_buffer_cosed_components", "41" } );

      EXPECT_CALL( db, query( args( { "get_cosed_componentID", "c05ed000-0000-4000-8000-000000000005" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 601 ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );

      EXPECT_CALL( db, query( args( { "get_cosed_componentID", "c05ed000-0000-4000-8000-000000000006" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 602 ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );

      EXPECT_CALL( db, commitTransaction( _ ) ).WillOnce( Return( true ) );
   }

   EXPECT_EQ( 41, buffer.saveToDB( &db, "1" ) );
   EXPECT_EQ( 601, buffer.cosed_component[0].id );
   EXPECT_EQ( QString( "601" ), buffer.cosed_component[0].componentID );
   EXPECT_EQ( 602, buffer.cosed_component[1].id );
   EXPECT_EQ( QString( "602" ), buffer.cosed_component[1].componentID );
   EXPECT_EQ( ( QStringList{ "601", "602" } ), buffer.cosed_componentIDs );
}

TEST_F( BufferDb, SaveFailsClosedWhenACosedComponentFails )
{
   for ( const bool emptyLookupRow : { false, true } )
   {
      SCOPED_TRACE( emptyLookupRow );
      buffer = US_Buffer();
      prepareBuffer();
      buffer.bufferID = "7";
      buffer.component.clear();
      buffer.componentIDs.clear();
      buffer.concentration.clear();

      US_CosedComponent cc;
      cc.GUID        = "c05ed000-0000-4000-8000-000000000007";
      cc.name        = "Failing";
      cc.componentID = "99";
      buffer.cosed_component << cc;

      {
         InSequence sequence;
         expectLookup( true );
         EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "41" ) ) );
         expectOwnedBegin();
         expectStatus( updateArgs() );
         expectStatus( { "delete_buffer_components", "41" } );
         expectStatus( { "delete_buffer_cosed_components", "41" } );
         EXPECT_CALL( db, query( args( { "get_cosed_componentID", "c05ed000-0000-4000-8000-000000000007" } ) ) );
         if ( emptyLookupRow )
         {
            // get_cosed_componentID succeeds with OK but yields no row: saveToDB returns -9 even though lastErrno is OK.
            EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
            EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
         }
         else
         {
            EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
            EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) ).WillOnce( Return( IUS_DB2::DBERROR ) );
            EXPECT_CALL( db, lastErrno() ).Times( AtLeast( 1 ) ).WillRepeatedly( Return( IUS_DB2::DBERROR ) );
            EXPECT_CALL( db, lastError() ).WillOnce( Return( QString( "cosed save failed" ) ) );
         }
         EXPECT_CALL( db, rollbackTransaction( _ ) ).WillOnce( Return( true ) );
      }

      QString error;
      EXPECT_EQ( -4, buffer.saveToDB( &db, "1", &error ) );
      EXPECT_FALSE( error.isEmpty() );
      if ( emptyLookupRow )
      {
         EXPECT_TRUE( error.contains( "no row" ) );
      }
      else
      {
         EXPECT_EQ( QString( "cosed save failed" ), error );
      }
      EXPECT_EQ( QString( "7" ), buffer.bufferID );
      EXPECT_TRUE( diskCopy().isEmpty() );
      ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );
   }
}

class CosedComponentDb : public QtTestBase
{
   protected:
      StrictMock<US_DB2_Mock> db;
      US_CosedComponent       component;

      void                    prepareStale()
      {
         component.id                   = 99;
         component.componentID          = "17";
         component.GUID                 = "stale-guid";
         component.name                 = "Stale";
         component.conc                 = 1.25;
         component.s_coeff              = 3.5e-13;
         component.d_coeff              = 4.5e-6;
         component.vbar                 = 0.72;
         component.overlaying           = true;
         component.concentration_offset = 0.1;
         for ( int i = 0; i < 6; ++i )
         {
            component.dens_coeff[i] = -10.0 - i;
            component.visc_coeff[i] = -20.0 - i;
         }
      }

      void checkStale() const
      {
         EXPECT_EQ( 99, component.id );
         EXPECT_EQ( QString( "17" ), component.componentID );
         EXPECT_EQ( QString( "stale-guid" ), component.GUID );
         EXPECT_EQ( QString( "Stale" ), component.name );
         EXPECT_DOUBLE_EQ( 1.25, component.conc );
         EXPECT_DOUBLE_EQ( 3.5e-13, component.s_coeff );
         EXPECT_DOUBLE_EQ( 4.5e-6, component.d_coeff );
         EXPECT_DOUBLE_EQ( 0.72, component.vbar );
         EXPECT_TRUE( component.overlaying );
         EXPECT_DOUBLE_EQ( 0.1, component.concentration_offset );
         for ( int i = 0; i < 6; ++i )
         {
            EXPECT_DOUBLE_EQ( -10.0 - i, component.dens_coeff[i] );
            EXPECT_DOUBLE_EQ( -20.0 - i, component.visc_coeff[i] );
         }
      }
};

TEST_F( CosedComponentDb, GetInfoMapsValidRowAndResetsOffset )
{
   prepareStale();
   {
      InSequence sequence;
      EXPECT_CALL( db, query( args( { "get_cosed_component_info", "17" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "Ficoll" ) ) );
      EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "0.0005" ) ) );
      EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( "1.75" ) ) );
      EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( "3.25" ) ) );
      EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( "1 2 3 4 5 6" ) ) );
      EXPECT_CALL( db, value( 5 ) ).WillOnce( Return( QVariant( "6 5 4 3 2 1" ) ) );
      EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "0" ) ) );
      EXPECT_CALL( db, value( 7 ) ).WillOnce( Return( QVariant( "guid-17" ) ) );
      EXPECT_CALL( db, value( 8 ) ).WillOnce( Return( QVariant( "0.65" ) ) );
   }

   ASSERT_TRUE( component.getInfoFromDB( &db ) );
   EXPECT_EQ( 17, component.id );
   EXPECT_EQ( QString( "17" ), component.componentID );
   EXPECT_EQ( QString( "Ficoll" ), component.name );
   EXPECT_EQ( QString( "guid-17" ), component.GUID );
   EXPECT_DOUBLE_EQ( 0.0005, component.conc );
   EXPECT_DOUBLE_EQ( 1.75e-13, component.s_coeff );
   EXPECT_DOUBLE_EQ( 3.25e-6, component.d_coeff );
   EXPECT_DOUBLE_EQ( 0.65, component.vbar );
   EXPECT_FALSE( component.overlaying );
   EXPECT_DOUBLE_EQ( 0.0, component.concentration_offset );
   for ( int i = 0; i < 6; ++i )
   {
      EXPECT_DOUBLE_EQ( i + 1, component.dens_coeff[i] );
      EXPECT_DOUBLE_EQ( 6 - i, component.visc_coeff[i] );
   }
}

TEST_F( CosedComponentDb, GetInfoRejectsFailedOrEmptyQueryAndKeepsComponent )
{
   for ( int status : { IUS_DB2::DBERROR, IUS_DB2::NOROWS, IUS_DB2::OK } )
   {
      SCOPED_TRACE( status );
      prepareStale();
      {
         InSequence sequence;
         EXPECT_CALL( db, query( args( { "get_cosed_component_info", "17" } ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( status ) );
         if ( status == IUS_DB2::OK )
         {
            EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
         }
      }
      EXPECT_CALL( db, value( _ ) ).Times( 0 );
      EXPECT_FALSE( component.getInfoFromDB( &db ) );
      checkStale();
      ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );
   }
}

TEST_F( CosedComponentDb, GetInfoRejectsShortOrMalformedCoefficientsWithoutCrash )
{
   const struct
   {
         const char* label;
         QString     conc;
         QString     s;
         QString     d;
         QString     density;
         QString     viscosity;
         QString     vbar;
         const char* expectedValue;
   } cases[]{
      { "short density (5)", "0.5", "1.0", "2.0", "1 2 3 4 5", "1 2 3 4 5 6", "0.65", "1 2 3 4 5" },
      { "short viscosity (5)", "0.5", "1.0", "2.0", "1 2 3 4 5 6", "1 2 3 4 5", "0.65", "1 2 3 4 5" },
      { "oversized density (7)", "0.5", "1.0", "2.0", "1 2 3 4 5 6 7", "1 2 3 4 5 6", "0.65", "1 2 3 4 5 6 7" },
      { "oversized viscosity (7)", "0.5", "1.0", "2.0", "1 2 3 4 5 6", "1 2 3 4 5 6 7", "0.65", "1 2 3 4 5 6 7" },
      { "empty viscosity", "0.5", "1.0", "2.0", "1 2 3 4 5 6", "", "0.65", "viscosity coefficients" },
      { "non-numeric density", "0.5", "1.0", "2.0", "1 2 bad 4 5 6", "1 2 3 4 5 6", "0.65", "1 2 bad 4 5 6" },
      { "NaN density", "0.5", "1.0", "2.0", "1 2 NaN 4 5 6", "1 2 3 4 5 6", "0.65", "1 2 NaN 4 5 6" },
      { "inf viscosity", "0.5", "1.0", "2.0", "1 2 3 4 5 6", "1 2 3 inf 5 6", "0.65", "1 2 3 inf 5 6" },
      { "non-numeric concentration", "bad", "1.0", "2.0", "1 2 3 4 5 6", "1 2 3 4 5 6", "0.65", "bad" },
      { "NaN sedimentation", "0.5", "NaN", "2.0", "1 2 3 4 5 6", "1 2 3 4 5 6", "0.65", "NaN" },
      { "inf diffusion", "0.5", "1.0", "inf", "1 2 3 4 5 6", "1 2 3 4 5 6", "0.65", "inf" },
      { "NaN vbar", "0.5", "1.0", "2.0", "1 2 3 4 5 6", "1 2 3 4 5 6", "NaN", "NaN" },
   };

   for ( const auto& tc : cases )
   {
      SCOPED_TRACE( tc.label );
      prepareStale();
      {
         InSequence sequence;
         EXPECT_CALL( db, query( args( { "get_cosed_component_info", "17" } ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
         EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "Ficoll" ) ) );
         EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( tc.conc ) ) );
         EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( tc.s ) ) );
         EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( tc.d ) ) );
         EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( tc.density ) ) );
         EXPECT_CALL( db, value( 5 ) ).WillOnce( Return( QVariant( tc.viscosity ) ) );
         EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "0" ) ) );
         EXPECT_CALL( db, value( 7 ) ).WillOnce( Return( QVariant( "guid-17" ) ) );
         EXPECT_CALL( db, value( 8 ) ).WillOnce( Return( QVariant( tc.vbar ) ) );
      }
      QString error = "stale";
      EXPECT_FALSE( component.getInfoFromDB( &db, &error ) );
      EXPECT_TRUE( error.contains( "Ficoll" ) ) << error.toStdString();
      EXPECT_TRUE( error.contains( tc.expectedValue ) ) << error.toStdString();
      checkStale();
      ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );
   }
}

TEST_F( CosedComponentDb, SaveInsertsNewAndUpdatesExistingWithoutOverwritingId )
{
   component.GUID       = "c05ed000-0000-4000-8000-000000000008";
   component.name       = "Dextran";
   component.conc       = 0.000512345678901;
   component.s_coeff    = 3.45678901234e-13;
   component.d_coeff    = 7.65432109876e-6;
   component.vbar       = 0.654321098765;
   component.overlaying = true;
   for ( int i = 0; i < 6; ++i )
   {
      component.dens_coeff[i] = 1.0 + 1e-9 * ( i + 1 );
      component.visc_coeff[i] = 2.0 + 1e-9 * ( i + 1 );
   }

   const QString     expectedDensity   = "1.000000001 1.000000002 1.000000003 1.000000004 1.000000005 1.000000006";
   const QString     expectedViscosity = "2.000000001 2.000000002 2.000000003 2.000000004 2.000000005 2.000000006";
   const QStringList expectedAdd{
      "add_cosed_component",
      "c05ed000-0000-4000-8000-000000000008",
      "41",
      "Dextran",
      "0.000512345678901",
      "3.45678901234",
      "7.65432109876",
      "1",
      expectedDensity,
      expectedViscosity,
      "0.654321098765",
   };
   {
      InSequence sequence;
      EXPECT_CALL( db, query( args( { "get_cosed_componentID", "c05ed000-0000-4000-8000-000000000008" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, statusQuery( args( expectedAdd ) ) ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 211 ) );
   }
   ASSERT_EQ( 211, component.saveToDB( &db, 41 ) );
   EXPECT_EQ( 211, component.id );
   EXPECT_EQ( QString( "211" ), component.componentID );
   ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );

   // Existing GUID takes the update branch and preserves the looked-up cosed_compID without calling lastInsertID.
   component.id          = 0;
   component.componentID = "stale";
   const QStringList expectedUpdate{
      "update_cosed_component", "41", "211",           "Dextran",         "0.000512345678901", "3.45678901234",
      "7.65432109876",          "1",  expectedDensity, expectedViscosity, "0.654321098765",
   };
   EXPECT_CALL( db, lastInsertID() ).Times( 0 );
   {
      InSequence sequence;
      EXPECT_CALL( db, query( args( { "get_cosed_componentID", "c05ed000-0000-4000-8000-000000000008" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "211" ) ) );
      EXPECT_CALL( db, statusQuery( args( expectedUpdate ) ) ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
   }
   ASSERT_EQ( 211, component.saveToDB( &db, 41 ) );
   EXPECT_EQ( 211, component.id );
   EXPECT_EQ( QString( "211" ), component.componentID );
}

TEST_F( CosedComponentDb, SaveFailsWithErrorWhenLookupReturnsOkWithoutRow )
{
   component.GUID = "c05ed000-0000-4000-8000-000000000009";
   {
      InSequence sequence;
      EXPECT_CALL( db, query( args( { "get_cosed_componentID", "c05ed000-0000-4000-8000-000000000009" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
   }

   QString error;
   EXPECT_EQ( -9, component.saveToDB( &db, 41, &error ) );
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_TRUE( error.contains( "c05ed000-0000-4000-8000-000000000009" ) );
}

TEST_F( CosedComponentDb, SaveRejectsMalformedGuidWithoutTouchingDb )
{
   component.id          = 99;
   component.componentID = "17";
   component.name        = "CsCl";
   component.GUID        = kGuid + " ";

   QString error = "stale";
   EXPECT_EQ( -4, component.saveToDB( &db, 41, &error ) );
   EXPECT_TRUE( error.contains( "CsCl" ) ) << error.toStdString();
   EXPECT_TRUE( error.contains( "\"" + component.GUID + "\"" ) ) << error.toStdString();
   EXPECT_EQ( 99, component.id );
   EXPECT_EQ( QString( "17" ), component.componentID );
}

TEST_F( CosedComponentDb, GetInfoRejectsNegativeConcentrationAndDiffusionAndKeepsComponent )
{
   const struct
   {
         const char* label;
         QString     conc;
         QString     d;
         const char* expectedValue;
   } cases[]{
      { "negative concentration", "-0.01", "2.0", "-0.01" },
      { "negative diffusion", "0.5", "-2.0", "-2e-06" },
   };

   for ( const auto& tc : cases )
   {
      SCOPED_TRACE( tc.label );
      prepareStale();
      {
         InSequence sequence;
         EXPECT_CALL( db, query( args( { "get_cosed_component_info", "17" } ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
         EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "Ficoll" ) ) );
         EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( tc.conc ) ) );
         EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( "1.0" ) ) );
         EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( tc.d ) ) );
         EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( "1 2 3 4 5 6" ) ) );
         EXPECT_CALL( db, value( 5 ) ).WillOnce( Return( QVariant( "1 2 3 4 5 6" ) ) );
         EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "0" ) ) );
         EXPECT_CALL( db, value( 7 ) ).WillOnce( Return( QVariant( "guid-17" ) ) );
         EXPECT_CALL( db, value( 8 ) ).WillOnce( Return( QVariant( "0.65" ) ) );
      }
      QString error = "stale";
      EXPECT_FALSE( component.getInfoFromDB( &db, &error ) );
      EXPECT_TRUE( error.contains( "Ficoll" ) ) << error.toStdString();
      EXPECT_TRUE( error.contains( tc.expectedValue ) ) << error.toStdString();
      checkStale();
      ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );
   }
}

TEST_F( CosedComponentDb, GetInfoAcceptsZeroConcentrationDiffusionAndNegativeSedimentation )
{
   prepareStale();
   {
      InSequence sequence;
      EXPECT_CALL( db, query( args( { "get_cosed_component_info", "17" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "Lipid" ) ) );
      EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "0.0" ) ) );
      EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( "-2.5" ) ) );
      EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( "0.0" ) ) );
      EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( "1 2 3 4 5 6" ) ) );
      EXPECT_CALL( db, value( 5 ) ).WillOnce( Return( QVariant( "6 5 4 3 2 1" ) ) );
      EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "1" ) ) );
      EXPECT_CALL( db, value( 7 ) ).WillOnce( Return( QVariant( "guid-float" ) ) );
      EXPECT_CALL( db, value( 8 ) ).WillOnce( Return( QVariant( "0.98" ) ) );
   }

   ASSERT_TRUE( component.getInfoFromDB( &db ) );
   EXPECT_DOUBLE_EQ( 0.0, component.conc );
   EXPECT_DOUBLE_EQ( -2.5e-13, component.s_coeff );
   EXPECT_DOUBLE_EQ( 0.0, component.d_coeff );
}

TEST_F( CosedComponentDb, SaveRejectsInvalidConcentrationAndDiffusionWithoutTouchingDb )
{
   const double nan = std::numeric_limits<double>::quiet_NaN();
   const double inf = std::numeric_limits<double>::infinity();
   const struct
   {
         const char* label;
         QString     name;
         double      conc;
         double      d_coeff;
         QString     expectedName;
         QString     expectedValue;
   } cases[]{
      { "negative conc", "CsCl", -0.01, 5.0e-6, "CsCl", "-0.01" },
      { "negative d_coeff", "Sucrose", 0.1, -2.5e-6, "Sucrose", "-2.5e-06" },
      { "NaN conc unnamed", "", nan, 5.0e-6, "<unnamed>", "nan" },
      { "inf d_coeff", "Dextran", 0.1, inf, "Dextran", "inf" },
   };

   // StrictMock ensures zero database calls are issued.
   for ( const auto& tc : cases )
   {
      SCOPED_TRACE( tc.label );
      component             = US_CosedComponent();
      component.id          = 99;
      component.componentID = tc.name.isEmpty() ? QString() : QString( "17" );
      component.GUID        = "c05ed000-0000-4000-8000-00000000000e";
      component.name        = tc.name;
      component.conc        = tc.conc;
      component.d_coeff     = tc.d_coeff;

      const QString prevID = component.componentID;
      QString       error  = "stale";
      EXPECT_EQ( -4, component.saveToDB( &db, 41, &error ) );
      EXPECT_TRUE( error.contains( tc.expectedName ) ) << error.toStdString();
      EXPECT_TRUE( error.contains( tc.expectedValue ) ) << error.toStdString();
      EXPECT_EQ( 99, component.id );
      EXPECT_EQ( prevID, component.componentID );
   }
}

TEST_F( CosedComponentDb, SaveAcceptsZeroConcentrationDiffusionAndNegativeSedimentation )
{
   component.GUID       = "c05ed000-0000-4000-8000-00000000000a";
   component.name       = "Lipid";
   component.conc       = 0.0;
   component.s_coeff    = -2.5e-13;
   component.d_coeff    = 0.0;
   component.vbar       = 0.98;
   component.overlaying = true;

   const QStringList expectedAdd{
      "add_cosed_component",
      "c05ed000-0000-4000-8000-00000000000a",
      "41",
      "Lipid",
      "0",
      "-2.5",
      "0",
      "1",
      "0 0 0 0 0 0",
      "0 0 0 0 0 0",
      "0.98",
   };
   {
      InSequence sequence;
      EXPECT_CALL( db, query( args( { "get_cosed_componentID", "c05ed000-0000-4000-8000-00000000000a" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      EXPECT_CALL( db, statusQuery( args( expectedAdd ) ) ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 312 ) );
   }
   ASSERT_EQ( 312, component.saveToDB( &db, 41 ) );
   EXPECT_EQ( 312, component.id );
   EXPECT_EQ( QString( "312" ), component.componentID );
}

TEST_F( BufferDb, LoadFailsWhenCosedComponentHasNegativeConcentrationOrDiffusion )
{
   const struct
   {
         const char* label;
         QString     conc;
         QString     d;
         const char* expectedValue;
   } cases[]{
      { "negative conc", "-0.05", "5.2", "-0.05" },
      { "negative d", "0.5", "-5.2", "-5.2e-06" },
   };

   for ( const auto& tc : cases )
   {
      SCOPED_TRACE( tc.label );
      buffer = US_Buffer();
      prepareLoadedBuffer();
      {
         InSequence sequence;
         expectInfoRow( "Phosphate & salt" );
         EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "0" ) ) );
         EXPECT_CALL( db, query( args( { "get_buffer_components", "41" } ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
         EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
         EXPECT_CALL( db, query( args( { "get_cosed_components", "41" } ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
         EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "12" ) ) );
         EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
         EXPECT_CALL( db, query( args( { "get_cosed_component_info", "12" } ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
         EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "Sucrose" ) ) );
         EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( tc.conc ) ) );
         EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( "2.5" ) ) );
         EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( tc.d ) ) );
         EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( "1 2 3 4 5 6" ) ) );
         EXPECT_CALL( db, value( 5 ) ).WillOnce( Return( QVariant( "1 2 3 4 5 6" ) ) );
         EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "0" ) ) );
         EXPECT_CALL( db, value( 7 ) ).WillOnce( Return( QVariant( "cosed-guid-12" ) ) );
         EXPECT_CALL( db, value( 8 ) ).WillOnce( Return( QVariant( "0.618" ) ) );
      }
      QString error = "stale";
      EXPECT_FALSE( buffer.readFromDB( &db, "41", &error ) );
      EXPECT_TRUE( error.contains( "Sucrose" ) ) << error.toStdString();
      EXPECT_TRUE( error.contains( tc.expectedValue ) ) << error.toStdString();
      expectLoadedBufferUnchanged();
      ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );
   }
}

TEST_F( BufferDb, SaveRejectsNegativeCosedConcentrationAndDiffusionBeforeTouchingDb )
{
   const struct
   {
         const char* label;
         QString     name;
         QString     componentID;
         double      conc;
         double      d_coeff;
         QString     expectedName;
         QString     expectedValue;
   } cases[]{
      { "negative conc", "CsCl", "11", -0.02, 5.0e-6, "CsCl", "-0.02" },
      { "negative d_coeff by id", "", "42", 0.1, -3.0e-6, "42", "-3e-06" },
   };

   // StrictMock ensures zero database queries are issued before validation rejects the save.
   for ( const auto& tc : cases )
   {
      SCOPED_TRACE( tc.label );
      buffer = US_Buffer();
      prepareBuffer();
      buffer.bufferID = "7";
      US_CosedComponent cc;
      cc.id          = 11;
      cc.componentID = tc.componentID;
      cc.GUID        = "c05ed000-0000-4000-8000-00000000000c";
      cc.name        = tc.name;
      cc.conc        = tc.conc;
      cc.d_coeff     = tc.d_coeff;
      buffer.cosed_component << cc;

      QString error = "stale";
      EXPECT_EQ( -4, buffer.saveToDB( &db, "1", &error ) );
      EXPECT_TRUE( error.contains( tc.expectedName ) ) << error.toStdString();
      EXPECT_TRUE( error.contains( tc.expectedValue ) ) << error.toStdString();
      EXPECT_EQ( QString( "7" ), buffer.bufferID );
      EXPECT_EQ( 11, buffer.cosed_component[0].id );
      EXPECT_EQ( tc.componentID, buffer.cosed_component[0].componentID );
      EXPECT_TRUE( diskCopy().isEmpty() );
   }
}

TEST_F( BufferDb, SaveRejectsNonFiniteCosedConcentrationAndDiffusionBeforeTouchingDb )
{
   const double nan = std::numeric_limits<double>::quiet_NaN();
   const double inf = std::numeric_limits<double>::infinity();
   const struct
   {
         const char* label;
         QString     name;
         double      conc;
         double      d_coeff;
         QString     expectedValue;
   } cases[]{
      { "NaN conc", "CsCl", nan, 5.0e-6, "nan" },
      { "inf d_coeff", "Sucrose", 0.1, inf, "inf" },
   };

   // StrictMock ensures zero database queries are issued before validation rejects the save.
   for ( const auto& tc : cases )
   {
      SCOPED_TRACE( tc.label );
      buffer = US_Buffer();
      prepareBuffer();
      buffer.bufferID = "7";
      US_CosedComponent cc;
      cc.id          = 11;
      cc.componentID = "11";
      cc.GUID        = "c05ed000-0000-4000-8000-00000000000d";
      cc.name        = tc.name;
      cc.conc        = tc.conc;
      cc.d_coeff     = tc.d_coeff;
      buffer.cosed_component << cc;

      QString error = "stale";
      EXPECT_EQ( -4, buffer.saveToDB( &db, "1", &error ) );
      EXPECT_TRUE( error.contains( tc.name ) ) << error.toStdString();
      EXPECT_TRUE( error.contains( tc.expectedValue ) ) << error.toStdString();
      EXPECT_EQ( QString( "7" ), buffer.bufferID );
      EXPECT_EQ( 11, buffer.cosed_component[0].id );
      EXPECT_EQ( QString( "11" ), buffer.cosed_component[0].componentID );
      EXPECT_TRUE( diskCopy().isEmpty() );
   }
}

TEST_F( BufferDb, SaveAcceptsZeroCosedConcDiffAndNegativeSedimentation )
{
   prepareBuffer();
   buffer.component.clear();
   buffer.componentIDs.clear();
   buffer.concentration.clear();

   US_CosedComponent cc;
   cc.GUID       = "c05ed000-0000-4000-8000-00000000000b";
   cc.name       = "Lipid";
   cc.conc       = 0.0;
   cc.s_coeff    = -2.5e-13;
   cc.d_coeff    = 0.0;
   cc.vbar       = 0.98;
   cc.overlaying = true;
   buffer.cosed_component << cc;

   {
      InSequence sequence;
      expectLookup( false );
      expectOwnedBegin();
      expectStatus( newBufferArgs() );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 88 ) );
      EXPECT_CALL( db, query( args( { "get_cosed_componentID", "c05ed000-0000-4000-8000-00000000000b" } ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      const QStringList expectedAdd{
         "add_cosed_component",
         "c05ed000-0000-4000-8000-00000000000b",
         "88",
         "Lipid",
         "0",
         "-2.5",
         "0",
         "1",
         "0 0 0 0 0 0",
         "0 0 0 0 0 0",
         "0.98",
      };
      EXPECT_CALL( db, statusQuery( args( expectedAdd ) ) ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 320 ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, commitTransaction( _ ) ).WillOnce( Return( true ) );
   }

   EXPECT_EQ( 88, buffer.saveToDB( &db, "1" ) );
   EXPECT_EQ( 320, buffer.cosed_component[0].id );
   EXPECT_EQ( QString( "320" ), buffer.cosed_component[0].componentID );
}
}
