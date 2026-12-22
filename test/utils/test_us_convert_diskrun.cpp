//! \file test_us_convert_diskrun.cpp
// US_Convert::readUS3Disk(), the raw-data step of US_ConvertIO::readDiskRun(),
// including where it is permissive.

#include <gtest/gtest.h>

#include "support/disk_run_fixture.h"
#include "us3_file_test_base.h"

#include "us_convert.h"
#include "us_dataIO.h"
#include "us_util.h"

#include <QDir>
#include <QFile>

using us3test::DatasetSpec;
using us3test::DiskRun;

namespace
{
QString guidOf( const US_DataIO::RawData& data )
{
   return US_Util::uuid_unparse( (unsigned char*) data.rawGUID );
}
}

class ReadUS3DiskTest : public Us3FileTestBase
{
   protected:
      QString parentDir() const
      {
         return caseWorkRoot();
      }

      // The reader concatenates its directory argument with a bare filename, so
      // every caller has to hand it a trailing separator.  See
      // TakesTheDirectoryArgumentLiterally for what happens when one does not.
      int read( const DiskRun& run )
      {
         return US_Convert::readUS3Disk( run.dir, allData, triples, runType );
      }

      QVector<US_DataIO::RawData>   allData;
      QList<US_Convert::TripleInfo> triples;
      QString                       runType;
};

TEST_F( ReadUS3DiskTest, ReadsASingleVelocityRun )
{
   const DiskRun run = us3test::writeDiskRun( parentDir(), "velocity-run", "RA", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );

   EXPECT_EQ( read( run ), US_Convert::OK );
   ASSERT_EQ( allData.size(), 1 );
   ASSERT_EQ( triples.size(), 1 );
   EXPECT_EQ( runType.toStdString(), "RA" );
   EXPECT_EQ( triples[0].tripleDesc.toStdString(), "1 / A / 280" );
}

TEST_F( ReadUS3DiskTest, DerivesTheRunTypeFromTheFirstFilename )
{
   for ( const char* type : { "RA", "RI", "IP", "FI", "WI" } )
   {
      const DiskRun run = us3test::writeDiskRun( parentDir(), QString( "run-" ) + type, type, { DatasetSpec{ 1, 'A', "280" } } );
      ASSERT_FALSE( run.dir.isEmpty() ) << type;

      ASSERT_EQ( read( run ), US_Convert::OK ) << type;
      EXPECT_EQ( runType.toStdString(), std::string( type ) );
   }
}

TEST_F( ReadUS3DiskTest, OrdersTriplesAndDataByFilename )
{
   // QDir::Name sorting, not the order the datasets were written.
   const DiskRun run =
      us3test::writeDiskRun( parentDir(),
                             "ordered-run",
                             "RA",
                             { DatasetSpec{ 2, 'B', "410" }, DatasetSpec{ 1, 'A', "280" }, DatasetSpec{ 1, 'A', "410" } } );
   ASSERT_FALSE( run.dir.isEmpty() );

   ASSERT_EQ( read( run ), US_Convert::OK );
   ASSERT_EQ( triples.size(), 3 );

   EXPECT_EQ( triples[0].tripleDesc.toStdString(), "1 / A / 280" );
   EXPECT_EQ( triples[1].tripleDesc.toStdString(), "1 / A / 410" );
   EXPECT_EQ( triples[2].tripleDesc.toStdString(), "2 / B / 410" );

   ASSERT_EQ( allData.size(), 3 );
   EXPECT_EQ( allData[0].cell, 1 );
   EXPECT_EQ( allData[0].channel, 'A' );
   EXPECT_EQ( allData[2].cell, 2 );
   EXPECT_EQ( allData[2].channel, 'B' );
}

TEST_F( ReadUS3DiskTest, PreservesEachDatasetsRawGuid )
{
   const DiskRun run =
      us3test::writeDiskRun( parentDir(), "mwl-run", "RA", { DatasetSpec{ 1, 'A', "280" }, DatasetSpec{ 1, 'A', "410" } } );
   ASSERT_FALSE( run.dir.isEmpty() );

   ASSERT_EQ( read( run ), US_Convert::OK );
   ASSERT_EQ( allData.size(), 2 );

   EXPECT_EQ( guidOf( allData[0] ).toStdString(), run.rawGUIDs[0].toStdString() );
   EXPECT_EQ( guidOf( allData[1] ).toStdString(), run.rawGUIDs[1].toStdString() );
   EXPECT_NE( guidOf( allData[0] ), guidOf( allData[1] ) );
}

TEST_F( ReadUS3DiskTest, ScalesTheWavelengthFieldForWavelengthScans )
{
   // A "WA" run's fifth filename field is a radius in microns, and the reader
   // reports it in centimetres.
   const DiskRun run = us3test::writeDiskRun( parentDir(), "wa-run", "WA", { DatasetSpec{ 1, 'A', "6200" } } );
   ASSERT_FALSE( run.dir.isEmpty() );

   ASSERT_EQ( read( run ), US_Convert::OK );
   ASSERT_EQ( triples.size(), 1 );
   EXPECT_EQ( triples[0].tripleDesc.toStdString(), "1 / A / 6.2" );
}

TEST_F( ReadUS3DiskTest, ClearsPriorResultsBeforeReading )
{
   const DiskRun first =
      us3test::writeDiskRun( parentDir(), "first-run", "RA", { DatasetSpec{ 1, 'A', "280" }, DatasetSpec{ 1, 'A', "410" } } );
   const DiskRun second = us3test::writeDiskRun( parentDir(), "second-run", "RA", { DatasetSpec{ 2, 'B', "280" } } );
   ASSERT_FALSE( first.dir.isEmpty() );
   ASSERT_FALSE( second.dir.isEmpty() );

   ASSERT_EQ( read( first ), US_Convert::OK );
   ASSERT_EQ( allData.size(), 2 );

   ASSERT_EQ( read( second ), US_Convert::OK );
   EXPECT_EQ( allData.size(), 1 );
   EXPECT_EQ( triples.size(), 1 );
}

TEST_F( ReadUS3DiskTest, ReportsNoDataForADirectoryWithoutAucFiles )
{
   const QString empty = parentDir() + "/empty-run/";
   ASSERT_TRUE( QDir().mkpath( empty ) );

   EXPECT_EQ( US_Convert::readUS3Disk( empty, allData, triples, runType ), US_Convert::NODATA );
   EXPECT_TRUE( allData.isEmpty() );
}

TEST_F( ReadUS3DiskTest, ReportsNoDataForADirectoryThatIsNotThere )
{
   EXPECT_EQ( US_Convert::readUS3Disk( parentDir() + "/absent-run/", allData, triples, runType ), US_Convert::NODATA );
}

TEST_F( ReadUS3DiskTest, TakesTheDirectoryArgumentLiterally )
{
   // QDir lists the directory either way, so a caller that omits the trailing
   // separator gets past the empty-directory check and then fails opening
   // "<dir><filename>" -- a NOAUC, which reads as a corrupt data file rather
   // than as the caller's path mistake that it is.
   // US_ConvertGui::loadUS3Disk() appends the separator before calling;
   // anything replacing this code has to keep doing so or take a real path.
   const DiskRun run = us3test::writeDiskRun( parentDir(), "slashless-run", "RA", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );

   QString noSlash = run.dir;
   noSlash.chop( 1 );

   EXPECT_EQ( US_Convert::readUS3Disk( noSlash, allData, triples, runType ), US_Convert::NOAUC );
}

TEST_F( ReadUS3DiskTest, ReportsNoAucWhenADataFileCannotBeRead )
{
   const DiskRun run = us3test::writeDiskRun( parentDir(), "corrupt-run", "RA", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );

   // One explicit corruption of this test's own copy: truncate the payload.
   QFile auc( run.dir + run.aucFiles[0] );
   ASSERT_TRUE( auc.open( QIODevice::ReadWrite ) );
   ASSERT_TRUE( auc.resize( 12 ) );
   auc.close();

   EXPECT_EQ( read( run ), US_Convert::NOAUC );
}

// readUS3Disk() accepts the inputs in the tests below; readDiskRun() is where
// they are reported.

TEST_F( ReadUS3DiskTest, AcceptsMixedRunTypesAndNamesTheRunAfterTheFirst )
{
   const DiskRun run = us3test::writeDiskRun( parentDir(), "mixed-type-run", "RA", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );

   const DiskRun other = us3test::writeDiskRun( parentDir(), "other-type-run", "IP", { DatasetSpec{ 2, 'B', "280" } } );
   ASSERT_FALSE( other.dir.isEmpty() );

   ASSERT_TRUE( QFile::copy( other.dir + other.aucFiles[0], run.dir + other.aucFiles[0] ) );

   ASSERT_EQ( read( run ), US_Convert::OK );
   EXPECT_EQ( allData.size(), 2 );

   // "mixed-type-run.RA..." sorts before "other-type-run.IP...".
   EXPECT_EQ( runType.toStdString(), "RA" );
}

TEST_F( ReadUS3DiskTest, AcceptsFilesWhoseRunIdDoesNotMatchTheDirectory )
{
   const DiskRun run   = us3test::writeDiskRun( parentDir(), "host-run", "RA", { DatasetSpec{ 1, 'A', "280" } } );
   const DiskRun guest = us3test::writeDiskRun( parentDir(), "guest-run", "RA", { DatasetSpec{ 3, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_FALSE( guest.dir.isEmpty() );

   ASSERT_TRUE( QFile::copy( guest.dir + guest.aucFiles[0], run.dir + guest.aucFiles[0] ) );

   ASSERT_EQ( read( run ), US_Convert::OK );
   EXPECT_EQ( allData.size(), 2 );
   EXPECT_EQ( triples.size(), 2 );
}

TEST_F( ReadUS3DiskTest, LeavesTripleGuidAndFilenameForTheExperimentToSupply )
{
   // readUS3Disk() names triples from filenames only.  Their GUIDs and
   // tripleFilename come from the experiment XML in the next step, so nothing
   // downstream may assume this call filled them in.
   const DiskRun run = us3test::writeDiskRun( parentDir(), "unfilled-run", "RA", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );

   ASSERT_EQ( read( run ), US_Convert::OK );
   ASSERT_EQ( triples.size(), 1 );

   EXPECT_TRUE( triples[0].tripleFilename.isEmpty() );
   EXPECT_EQ( triples[0].tripleID, 0 );
   EXPECT_FALSE( triples[0].excluded );
}

TEST_F( ReadUS3DiskTest, ConvertLegacyDataInterferenceGapUsesNextReadingAndMarksInterpolated )
{
   US_DataIO::RawData defaultRaw;
   EXPECT_EQ( defaultRaw.cell, 0 );
   EXPECT_EQ( defaultRaw.channel, '\0' );

   US_DataIO::BeckmanRawScan scan;
   scan.description = "IP 0.001 gap regression";
   scan.type        = 'P';
   scan.channel     = 'A';
   scan.cell        = 1;
   scan.temperature = 20.0;
   scan.rpm         = 45000.0;
   scan.seconds     = 100.0;
   scan.omega2t     = 1.0e8;
   scan.rpoint      = 660.0;
   scan.nz_stddev   = false;
   // Uniform 0.001 cm grid with a missing point at 6.002 cm
   scan.xvalues << 6.000 << 6.001 << 6.003 << 6.004;
   scan.rvalues << 1.0 << 2.0 << 4.0 << 5.0;
   scan.count = scan.xvalues.size();

   QList<US_DataIO::BeckmanRawScan> rawLegacyData;
   rawLegacyData << scan;
   QVector<US_DataIO::RawData>   converted;
   QList<US_Convert::TripleInfo> convertedTriples;

   US_Convert::convertLegacyData( rawLegacyData, converted, convertedTriples, "IP", 5.0 );

   ASSERT_EQ( converted.size(), 1 );
   ASSERT_EQ( converted[0].scanData.size(), 1 );
   const US_DataIO::Scan& outScan = converted[0].scanData[0];
   ASSERT_EQ( outScan.rvalues.size(), 5 );
   EXPECT_DOUBLE_EQ( outScan.rvalues[0], 1.0 );
   EXPECT_DOUBLE_EQ( outScan.rvalues[1], 2.0 );
   EXPECT_DOUBLE_EQ( outScan.rvalues[2], 4.0 );
   EXPECT_DOUBLE_EQ( outScan.rvalues[3], 4.0 );
   EXPECT_DOUBLE_EQ( outScan.rvalues[4], 5.0 );
   ASSERT_FALSE( outScan.interpolated.isEmpty() );
   // Only index 2 (6.002 cm) is interpolated: bit 2 of byte 0, counted from the MSB.
   EXPECT_EQ( static_cast<unsigned char>( outScan.interpolated[0] ), 0x20u );
}

TEST_F( ReadUS3DiskTest, SaveToDiskWithEveryTripleExcludedReportsNoDataAndKeepsExistingFiles )
{
   const DiskRun run = us3test::writeDiskRun( parentDir(), "all-excluded-run", "RA", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( read( run ), US_Convert::OK );
   ASSERT_EQ( triples.size(), 1 );

   triples[0].excluded = true;
   QVector<US_DataIO::RawData*>  rawData{ &allData[0] };
   QVector<US_Convert::Excludes> excludes( 1 );

   EXPECT_EQ( US_Convert::saveToDisk( rawData, triples, excludes, runType, "all-excluded-run", run.dir, false ),
              US_Convert::NODATA );
   EXPECT_TRUE( QFile::exists( run.dir + run.aucFiles[0] ) );
}

TEST_F( ReadUS3DiskTest, SaveToDiskWithNoOutputDataReportsNoDataAndKeepsExistingFiles )
{
   const DiskRun run = us3test::writeDiskRun( parentDir(), "no-output-run", "RA", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( read( run ), US_Convert::OK );

   const QString aucPath = run.dir + run.aucFiles[0];
   QFile         before( aucPath );
   ASSERT_TRUE( before.open( QIODevice::ReadOnly ) );
   const QByteArray bytesBefore = before.readAll();
   before.close();
   ASSERT_FALSE( bytesBefore.isEmpty() );

   QVector<US_DataIO::RawData*>  rawData;
   QVector<US_Convert::Excludes> excludes;

   EXPECT_EQ( US_Convert::saveToDisk( rawData, triples, excludes, runType, "no-output-run", run.dir, false ), US_Convert::NODATA );
   ASSERT_TRUE( QFile::exists( aucPath ) );

   QFile after( aucPath );
   ASSERT_TRUE( after.open( QIODevice::ReadOnly ) );
   EXPECT_EQ( after.readAll(), bytesBefore );
}
