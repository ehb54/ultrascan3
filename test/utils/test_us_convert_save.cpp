//! \file test_us_convert_save.cpp
// US_Convert::saveToDisk() writes one .auc file per included triple, and
// US_Convert::splitRAData() divides one triple into radius regions.  Saved
// files are read back with US_DataIO::readRawData().

#include "qt_test_base.h"
#include "us3_file_test_base.h"

#include "us_convert.h"
#include "us_dataIO.h"
#include "us_util.h"

#include <QDir>
#include <QFile>

#include <cstring>

namespace
{
const QString      kZeroGuid = "00000000-0000-0000-0000-000000000000";

// One triple: readings at 6.0, 6.1, ... 6.4 cm, scan s reading i = base + 10 s + i.
US_DataIO::RawData makeData( int cell, char channel, double wavelength, double base, int scans = 3 )
{
   US_DataIO::RawData data;
   memcpy( data.type, "RA", 2 );
   data.cell        = cell;
   data.channel     = channel;
   data.description = QString( "cell %1%2" ).arg( cell ).arg( channel );
   for ( int ii = 0; ii < 5; ii++ )
   {
      data.xvalues << 6.0 + 0.1 * ii;
   }

   for ( int ss = 0; ss < scans; ss++ )
   {
      US_DataIO::Scan scan;
      scan.temperature = 20.0;
      scan.rpm         = 40000.0;
      scan.seconds     = 600.0 * ( ss + 1 );
      scan.omega2t     = 1.0e10 * ( ss + 1 );
      scan.wavelength  = wavelength;
      scan.delta_r     = 0.1;
      for ( int ii = 0; ii < 5; ii++ )
      {
         scan.rvalues << base + 10.0 * ss + ii;
      }
      scan.interpolated = QByteArray( 1, '\0' );
      data.scanData << scan;
   }
   return data;
}

US_Convert::TripleInfo makeTriple( const QString& desc, int id )
{
   US_Convert::TripleInfo triple;
   triple.tripleDesc = desc;
   triple.tripleID   = id;
   return triple;
}

QString guidOf( const char* bytes )
{
   return US_Util::uuid_unparse( (unsigned char*) bytes );
}

QStringList aucFiles( const QString& dir )
{
   return QDir( dir ).entryList( QStringList( "*.auc" ), QDir::Files, QDir::Name );
}

// One scan of 16 readings at 6.0, 6.1, ... 7.5 cm.
US_DataIO::RawData sixteenReadings( const QByteArray& interpolated )
{
   US_DataIO::RawData data;
   memcpy( data.type, "RA", 2 );
   memset( data.rawGUID, 0, 16 );
   data.cell        = 1;
   data.channel     = 'A';
   data.description = "split";

   US_DataIO::Scan scan;
   scan.temperature = 20.0;
   scan.rpm         = 40000.0;
   scan.seconds     = 600.0;
   scan.omega2t     = 1.0e10;
   scan.wavelength  = 280.0;
   scan.plateau     = 0.0;
   scan.delta_r     = 0.1;
   for ( int ii = 0; ii < 16; ii++ )
   {
      data.xvalues << 6.0 + ii * 0.1;
      scan.rvalues << ii;
   }
   scan.interpolated = interpolated;
   data.scanData << scan;
   return data;
}
}

class UsConvertSaveTest : public Us3FileTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( Us3FileTestBase::SetUp() );
         dir = caseWorkRoot() + "/save-run/";
         ASSERT_TRUE( QDir().mkpath( dir ) );
      }

      void add( const US_DataIO::RawData& data, const QString& desc )
      {
         raw << data;
         triples << makeTriple( desc, triples.size() );
         excludes << US_Convert::Excludes();
      }

      int save( const QString& runType = "RA", bool saveGUIDs = false )
      {
         QVector<US_DataIO::RawData*> pointers;
         for ( int ii = 0; ii < raw.size(); ii++ )
         {
            pointers << &raw[ii];
         }
         return US_Convert::saveToDisk( pointers, triples, excludes, runType, "save-run", dir, saveGUIDs );
      }

      US_DataIO::RawData readBack( const QString& name )
      {
         US_DataIO::RawData data;
         EXPECT_EQ( US_DataIO::readRawData( dir + name, data ), US_DataIO::OK ) << name.toStdString();
         return data;
      }

      QString                       dir;
      QVector<US_DataIO::RawData>   raw;
      QList<US_Convert::TripleInfo> triples;
      QVector<US_Convert::Excludes> excludes;
};

// ---------------------------------------------------------------- saveToDisk

TEST_F( UsConvertSaveTest, WritesOneFileNamedAfterEachTriple )
{
   add( makeData( 1, 'A', 280.0, 0.0 ), "1 / A / 280" );
   add( makeData( 2, 'B', 260.0, 100.0 ), "2 / B / 260" );

   ASSERT_EQ( save(), US_Convert::OK );

   EXPECT_EQ( aucFiles( dir ), ( QStringList{ "save-run.RA.1.A.280.auc", "save-run.RA.2.B.260.auc" } ) );
   EXPECT_EQ( triples[0].tripleFilename, QString( "save-run.RA.1.A.280.auc" ) );
   EXPECT_EQ( triples[1].tripleFilename, QString( "save-run.RA.2.B.260.auc" ) );
}

TEST_F( UsConvertSaveTest, EachFileHoldsItsOwnTriplesData )
{
   add( makeData( 1, 'A', 280.0, 0.0 ), "1 / A / 280" );
   add( makeData( 2, 'B', 260.0, 100.0 ), "2 / B / 260" );
   ASSERT_EQ( save(), US_Convert::OK );

   const US_DataIO::RawData second = readBack( "save-run.RA.2.B.260.auc" );
   EXPECT_EQ( QString::fromLatin1( second.type, 2 ), QString( "RA" ) );
   EXPECT_EQ( second.cell, 2 );
   EXPECT_EQ( second.channel, 'B' );
   EXPECT_EQ( second.description, QString( "cell 2B" ) );
   ASSERT_EQ( second.xvalues.size(), 5 );
   EXPECT_NEAR( second.xvalues[0], 6.0, 1e-6 );
   EXPECT_NEAR( second.xvalues[4], 6.4, 1e-5 );
   ASSERT_EQ( second.scanData.size(), 3 );

   // Readings 100..124 are stored as 16-bit steps of 24 / 65535; half a step
   // is under 2e-4.
   const US_DataIO::Scan& last = second.scanData[2];
   EXPECT_DOUBLE_EQ( last.seconds, 1800.0 );
   EXPECT_DOUBLE_EQ( last.rpm, 40000.0 );
   EXPECT_DOUBLE_EQ( last.wavelength, 260.0 );
   EXPECT_NEAR( last.omega2t, 3.0e10, 3.0e10 * 1e-6 );
   ASSERT_EQ( last.rvalues.size(), 5 );
   EXPECT_NEAR( last.rvalues[0], 120.0, 2e-4 );
   EXPECT_NEAR( last.rvalues[4], 124.0, 2e-4 );
}

TEST_F( UsConvertSaveTest, LeavesOutExcludedScans )
{
   add( makeData( 1, 'A', 280.0, 0.0 ), "1 / A / 280" );
   excludes[0] << 1;

   ASSERT_EQ( save(), US_Convert::OK );

   const US_DataIO::RawData data = readBack( "save-run.RA.1.A.280.auc" );
   ASSERT_EQ( data.scanData.size(), 2 );
   EXPECT_DOUBLE_EQ( data.scanData[0].seconds, 600.0 );
   EXPECT_DOUBLE_EQ( data.scanData[1].seconds, 1800.0 );
   EXPECT_NEAR( data.scanData[1].rvalues[0], 20.0, 1e-3 );
   // The data in memory keeps every scan.
   EXPECT_EQ( raw[0].scanData.size(), 3 );
}

TEST_F( UsConvertSaveTest, LeavesOutExcludedTriples )
{
   add( makeData( 1, 'A', 280.0, 0.0 ), "1 / A / 280" );
   add( makeData( 2, 'A', 280.0, 100.0 ), "2 / A / 280" );
   add( makeData( 3, 'A', 280.0, 200.0 ), "3 / A / 280" );
   triples[1].excluded = true;

   ASSERT_EQ( save(), US_Convert::OK );

   EXPECT_EQ( aucFiles( dir ), ( QStringList{ "save-run.RA.1.A.280.auc", "save-run.RA.3.A.280.auc" } ) );
   const US_DataIO::RawData third = readBack( "save-run.RA.3.A.280.auc" );
   EXPECT_EQ( third.cell, 3 );
   ASSERT_FALSE( third.scanData.isEmpty() );
   EXPECT_NEAR( third.scanData[0].rvalues[0], 200.0, 1e-3 );
}

TEST_F( UsConvertSaveTest, ReplacesEveryEarlierDataFileButNothingElse )
{
   add( makeData( 1, 'A', 280.0, 0.0 ), "1 / A / 280" );
   for ( const QString& name : { QString( "save-run.RA.9.A.999.auc" ), QString( "save-run.xml" ) } )
   {
      QFile stale( dir + name );
      ASSERT_TRUE( stale.open( QIODevice::WriteOnly ) );
      stale.write( "old" );
   }

   ASSERT_EQ( save(), US_Convert::OK );

   EXPECT_EQ( aucFiles( dir ), QStringList( "save-run.RA.1.A.280.auc" ) );
   EXPECT_TRUE( QFile::exists( dir + "save-run.xml" ) );
}

TEST_F( UsConvertSaveTest, GivesEachNewTripleAFreshGuidInDataAndTriple )
{
   add( makeData( 1, 'A', 280.0, 0.0 ), "1 / A / 280" );
   add( makeData( 2, 'A', 280.0, 100.0 ), "2 / A / 280" );

   ASSERT_EQ( save(), US_Convert::OK );

   const QString first  = guidOf( raw[0].rawGUID );
   const QString second = guidOf( raw[1].rawGUID );
   EXPECT_NE( first, kZeroGuid );
   EXPECT_NE( second, kZeroGuid );
   EXPECT_NE( first, second );
   EXPECT_EQ( guidOf( triples[0].tripleGUID ), first );
   EXPECT_EQ( guidOf( triples[1].tripleGUID ), second );
   EXPECT_EQ( guidOf( readBack( "save-run.RA.2.A.280.auc" ).rawGUID ), second );
}

TEST_F( UsConvertSaveTest, KeepsAnEarlierGuidWhenAskedTo )
{
   add( makeData( 1, 'A', 280.0, 0.0 ), "1 / A / 280" );
   const QString kept = "0f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0";
   US_Util::uuid_parse( kept, (unsigned char*) raw[0].rawGUID );

   ASSERT_EQ( save( "RA", true ), US_Convert::OK );

   EXPECT_EQ( guidOf( raw[0].rawGUID ), kept );
   EXPECT_EQ( guidOf( triples[0].tripleGUID ), kept );
   EXPECT_EQ( guidOf( readBack( "save-run.RA.1.A.280.auc" ).rawGUID ), kept );
}

TEST_F( UsConvertSaveTest, ReplacesAnEarlierGuidUnlessAskedToKeepIt )
{
   add( makeData( 1, 'A', 280.0, 0.0 ), "1 / A / 280" );
   const QString earlier = "0f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0";
   US_Util::uuid_parse( earlier, (unsigned char*) raw[0].rawGUID );

   ASSERT_EQ( save( "RA", false ), US_Convert::OK );

   EXPECT_NE( guidOf( raw[0].rawGUID ), earlier );
   EXPECT_NE( guidOf( raw[0].rawGUID ), kZeroGuid );
   EXPECT_EQ( guidOf( triples[0].tripleGUID ), guidOf( raw[0].rawGUID ) );
}

TEST_F( UsConvertSaveTest, RoundsFractionalWavelengthsInFileNamesAndMarksARepeat )
{
   // 279.6 and 280.4 both round to 280; the second file gets a "b".
   add( makeData( 1, 'A', 279.6, 0.0 ), "1 / A / 279.6" );
   add( makeData( 1, 'A', 280.4, 100.0 ), "1 / A / 280.4" );

   ASSERT_EQ( save(), US_Convert::OK );

   EXPECT_EQ( triples[0].tripleFilename, QString( "save-run.RA.1.A.280.auc" ) );
   EXPECT_EQ( triples[1].tripleFilename, QString( "save-run.RA.1.A.280b.auc" ) );
   EXPECT_NEAR( readBack( "save-run.RA.1.A.280b.auc" ).scanData[0].rvalues[0], 100.0, 1e-3 );
}

TEST_F( UsConvertSaveTest, MarksARepeatOnlyWithinTheSameCellAndChannel )
{
   // 279.6 and 280.4 both round to 280, but in different channels.
   add( makeData( 1, 'A', 279.6, 0.0 ), "1 / A / 279.6" );
   add( makeData( 1, 'B', 280.4, 100.0 ), "1 / B / 280.4" );

   ASSERT_EQ( save(), US_Convert::OK );

   EXPECT_EQ( aucFiles( dir ), ( QStringList{ "save-run.RA.1.A.280.auc", "save-run.RA.1.B.280.auc" } ) );
   EXPECT_EQ( triples[1].tripleFilename, QString( "save-run.RA.1.B.280.auc" ) );
}

TEST_F( UsConvertSaveTest, MarksARepeatThatIsNotNextToItsTwin )
{
   // Cell 2 lies between two cell 1 channel A wavelengths that round to 280.
   add( makeData( 1, 'A', 279.6, 0.0 ), "1 / A / 279.6" );
   add( makeData( 2, 'A', 260.0, 50.0 ), "2 / A / 260" );
   add( makeData( 1, 'A', 280.4, 100.0 ), "1 / A / 280.4" );

   ASSERT_EQ( save(), US_Convert::OK );

   EXPECT_EQ( aucFiles( dir ),
              ( QStringList{ "save-run.RA.1.A.280.auc", "save-run.RA.1.A.280b.auc", "save-run.RA.2.A.260.auc" } ) );
   EXPECT_NEAR( readBack( "save-run.RA.1.A.280.auc" ).scanData[0].rvalues[0], 0.0, 1e-3 );
   EXPECT_NEAR( readBack( "save-run.RA.1.A.280b.auc" ).scanData[0].rvalues[0], 100.0, 1e-3 );
}

TEST_F( UsConvertSaveTest, MarksEachFurtherRepeatWithTheNextLetter )
{
   // 279.6, 280.4 and 280.0 all round to 280: the files are 280, 280b and 280c.
   add( makeData( 1, 'A', 279.6, 0.0 ), "1 / A / 279.6" );
   add( makeData( 1, 'A', 280.4, 100.0 ), "1 / A / 280.4" );
   add( makeData( 1, 'A', 280.0, 200.0 ), "1 / A / 280" );

   ASSERT_EQ( save(), US_Convert::OK );

   EXPECT_EQ( aucFiles( dir ),
              ( QStringList{ "save-run.RA.1.A.280.auc", "save-run.RA.1.A.280b.auc", "save-run.RA.1.A.280c.auc" } ) );
   EXPECT_EQ( triples[2].tripleFilename, QString( "save-run.RA.1.A.280c.auc" ) );
   EXPECT_NEAR( readBack( "save-run.RA.1.A.280b.auc" ).scanData[0].rvalues[0], 100.0, 1e-3 );
   EXPECT_NEAR( readBack( "save-run.RA.1.A.280c.auc" ).scanData[0].rvalues[0], 200.0, 1e-3 );
}

// After z the suffixes continue zb, zc, ...: 27 wavelengths that round to 280
// take 280, the 25 letters b to z, and zb.
TEST_F( UsConvertSaveTest, KeepsEveryRepeatAfterTheLettersRunOut )
{
   for ( int kk = 0; kk < 27; kk++ )
   {
      const double wavelength = 279.6 + 0.01 * kk;
      add( makeData( 1, 'A', wavelength, 100.0 * kk ), "1 / A / " + QString::number( wavelength ) );
   }

   ASSERT_EQ( save(), US_Convert::OK );

   EXPECT_EQ( aucFiles( dir ).size(), 27 );
   EXPECT_EQ( triples[1].tripleFilename, QString( "save-run.RA.1.A.280b.auc" ) );
   EXPECT_EQ( triples[25].tripleFilename, QString( "save-run.RA.1.A.280z.auc" ) );
   EXPECT_EQ( triples[26].tripleFilename, QString( "save-run.RA.1.A.280zb.auc" ) );
   EXPECT_NEAR( readBack( "save-run.RA.1.A.280zb.auc" ).scanData[0].rvalues[0], 2600.0, 1e-3 );
}

// readUS3Disk() takes the wavelength field of each file name as text, so the
// marked repeats come back as their own triples with their own data.
TEST_F( UsConvertSaveTest, MarkedRepeatsReadBackAsSeparateTriples )
{
   add( makeData( 1, 'A', 279.6, 0.0 ), "1 / A / 279.6" );
   add( makeData( 1, 'A', 280.4, 100.0 ), "1 / A / 280.4" );
   add( makeData( 1, 'A', 280.0, 200.0 ), "1 / A / 280" );
   ASSERT_EQ( save(), US_Convert::OK );

   QVector<US_DataIO::RawData>   readData;
   QList<US_Convert::TripleInfo> readTriples;
   QString                       runType;
   ASSERT_EQ( US_Convert::readUS3Disk( dir, readData, readTriples, runType ), US_Convert::OK );

   EXPECT_EQ( runType, QString( "RA" ) );
   ASSERT_EQ( readTriples.size(), 3 );
   EXPECT_EQ( readTriples[0].tripleDesc, QString( "1 / A / 280" ) );
   EXPECT_EQ( readTriples[1].tripleDesc, QString( "1 / A / 280b" ) );
   EXPECT_EQ( readTriples[2].tripleDesc, QString( "1 / A / 280c" ) );
   ASSERT_EQ( readData.size(), 3 );
   EXPECT_NEAR( readData[0].scanData[0].rvalues[0], 0.0, 1e-3 );
   EXPECT_NEAR( readData[1].scanData[0].rvalues[0], 100.0, 1e-3 );
   EXPECT_NEAR( readData[2].scanData[0].rvalues[0], 200.0, 1e-3 );
}

TEST_F( UsConvertSaveTest, NamesWavelengthScanFilesByRadiusInMicrons )
{
   add( makeData( 1, 'A', 6.5, 0.0 ), "1 / A / 6.5" );
   memcpy( raw[0].type, "WA", 2 );

   ASSERT_EQ( save( "WA" ), US_Convert::OK );

   EXPECT_EQ( aucFiles( dir ), QStringList( "save-run.WA.1.A.6500.auc" ) );
}

TEST_F( UsConvertSaveTest, ReportsNotWrittenWhenTheWriterRejectsATriple )
{
   // A radius grid that is not evenly spaced cannot be stored.
   add( makeData( 1, 'A', 280.0, 0.0 ), "1 / A / 280" );
   raw[0].xvalues[3] = 6.35;

   EXPECT_EQ( save(), US_Convert::NOT_WRITTEN );
   EXPECT_TRUE( aucFiles( dir ).isEmpty() );
}

// ---------------------------------------------------------------- splitRAData

TEST( UsConvertSplitRegions, GivesEachRegionTheNextOtherChannelLetter )
{
   QVector<US_DataIO::RawData>   data{ makeData( 2, 'A', 280.0, 0.0 ) };
   QList<US_Convert::TripleInfo> triples{ makeTriple( "2 / A / 280", 0 ) };
   QList<double>                 bounds{ 5.9, 6.15, 6.25, 6.5 };

   US_Convert::splitRAData( data, triples, 0, bounds );

   ASSERT_EQ( data.size(), 3 );
   ASSERT_EQ( triples.size(), 3 );
   EXPECT_EQ( triples[0].tripleDesc, QString( "2 / A / 280" ) );
   EXPECT_EQ( triples[1].tripleDesc, QString( "2 / C / 280" ) );
   EXPECT_EQ( triples[2].tripleDesc, QString( "2 / E / 280" ) );
   EXPECT_EQ( data[0].channel, 'A' );
   EXPECT_EQ( data[1].channel, 'C' );
   EXPECT_EQ( data[2].channel, 'E' );
   for ( int ii = 0; ii < 3; ii++ )
   {
      EXPECT_EQ( data[ii].cell, 2 ) << "region " << ii;
      EXPECT_EQ( QString::fromLatin1( data[ii].type, 2 ), QString( "RA" ) ) << "region " << ii;
      EXPECT_EQ( data[ii].description, QString( "cell 2A" ) ) << "region " << ii;
      EXPECT_EQ( triples[ii].tripleID, ii ) << "region " << ii;
   }
}

TEST( UsConvertSplitRegions, EachRegionKeepsOnlyItsRadiiAndReadings )
{
   QVector<US_DataIO::RawData>   data{ makeData( 1, 'A', 280.0, 0.0 ) };
   QList<US_Convert::TripleInfo> triples{ makeTriple( "1 / A / 280", 0 ) };
   // 6.0 and 6.1 | 6.2 | 6.3 and 6.4
   QList<double>                 bounds{ 5.9, 6.15, 6.25, 6.5 };

   US_Convert::splitRAData( data, triples, 0, bounds );

   ASSERT_EQ( data.size(), 3 );
   EXPECT_EQ( data[0].xvalues, ( QVector<double>{ 6.0, 6.0 + 0.1 } ) );
   EXPECT_EQ( data[1].xvalues, ( QVector<double>{ 6.0 + 0.1 * 2 } ) );
   EXPECT_EQ( data[2].xvalues, ( QVector<double>{ 6.0 + 0.1 * 3, 6.0 + 0.1 * 4 } ) );

   // Scan 2 reads 20..24.
   ASSERT_EQ( data[2].scanData.size(), 3 );
   EXPECT_EQ( data[0].scanData[2].rvalues, ( QVector<double>{ 20.0, 21.0 } ) );
   EXPECT_EQ( data[1].scanData[2].rvalues, ( QVector<double>{ 22.0 } ) );
   EXPECT_EQ( data[2].scanData[2].rvalues, ( QVector<double>{ 23.0, 24.0 } ) );
   const US_DataIO::Scan& scan = data[2].scanData[2];
   EXPECT_DOUBLE_EQ( scan.seconds, 1800.0 );
   EXPECT_DOUBLE_EQ( scan.omega2t, 3.0e10 );
   EXPECT_DOUBLE_EQ( scan.rpm, 40000.0 );
   EXPECT_DOUBLE_EQ( scan.temperature, 20.0 );
   EXPECT_DOUBLE_EQ( scan.wavelength, 280.0 );
   EXPECT_DOUBLE_EQ( scan.delta_r, 0.1 );
}

TEST( UsConvertSplitRegions, LeavesTheOtherTriplesInPlaceAndRenumbersThem )
{
   QVector<US_DataIO::RawData>   data{ makeData( 1, 'A', 280.0, 0.0 ),
                                     makeData( 2, 'A', 280.0, 100.0 ),
                                     makeData( 3, 'A', 280.0, 200.0 ) };
   QList<US_Convert::TripleInfo> triples{ makeTriple( "1 / A / 280", 0 ),
                                          makeTriple( "2 / A / 280", 1 ),
                                          makeTriple( "3 / A / 280", 2 ) };
   QList<double>                 bounds{ 5.9, 6.25, 6.5 };

   US_Convert::splitRAData( data, triples, 1, bounds );

   ASSERT_EQ( triples.size(), 4 );
   EXPECT_EQ( triples[0].tripleDesc, QString( "1 / A / 280" ) );
   EXPECT_EQ( triples[1].tripleDesc, QString( "2 / A / 280" ) );
   EXPECT_EQ( triples[2].tripleDesc, QString( "2 / C / 280" ) );
   EXPECT_EQ( triples[3].tripleDesc, QString( "3 / A / 280" ) );
   for ( int ii = 0; ii < 4; ii++ )
   {
      EXPECT_EQ( triples[ii].tripleID, ii ) << "triple " << ii;
   }

   ASSERT_EQ( data.size(), 4 );
   EXPECT_EQ( data[0].scanData[0].rvalues.size(), 5 );
   EXPECT_EQ( data[1].scanData[0].rvalues, ( QVector<double>{ 100.0, 101.0, 102.0 } ) );
   EXPECT_EQ( data[2].scanData[0].rvalues, ( QVector<double>{ 103.0, 104.0 } ) );
   EXPECT_EQ( data[3].cell, 3 );
   EXPECT_EQ( data[3].scanData[0].rvalues[0], 200.0 );
}

TEST( UsConvertSplitRegions, GivesRegionsOfASavedTripleNewGuidsAndClearsTheirFileNames )
{
   QVector<US_DataIO::RawData>   data{ makeData( 1, 'A', 280.0, 0.0 ) };
   QList<US_Convert::TripleInfo> triples{ makeTriple( "1 / A / 280", 0 ) };
   const QString                 saved = "0f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0";
   US_Util::uuid_parse( saved, (unsigned char*) triples[0].tripleGUID );
   US_Util::uuid_parse( saved, (unsigned char*) data[0].rawGUID );
   triples[0].tripleFilename = "run.RA.1.A.280.auc";
   QList<double> bounds{ 5.9, 6.25, 6.5 };

   US_Convert::splitRAData( data, triples, 0, bounds );

   ASSERT_EQ( triples.size(), 2 );
   const QString first  = guidOf( triples[0].tripleGUID );
   const QString second = guidOf( triples[1].tripleGUID );
   EXPECT_NE( first, saved );
   EXPECT_NE( second, saved );
   EXPECT_NE( first, second );
   EXPECT_NE( first, kZeroGuid );
   EXPECT_TRUE( triples[0].tripleFilename.isEmpty() );
   EXPECT_TRUE( triples[1].tripleFilename.isEmpty() );
   // The data GUIDs are cleared for saveToDisk() to assign.
   EXPECT_EQ( guidOf( data[0].rawGUID ), kZeroGuid );
   EXPECT_EQ( guidOf( data[1].rawGUID ), kZeroGuid );
}

TEST( UsConvertSplitRegions, LeavesAnUnsavedTripleGuidUnset )
{
   QVector<US_DataIO::RawData>   data{ makeData( 1, 'A', 280.0, 0.0 ) };
   QList<US_Convert::TripleInfo> triples{ makeTriple( "1 / A / 280", 0 ) };
   QList<double>                 bounds{ 5.9, 6.25, 6.5 };

   US_Convert::splitRAData( data, triples, 0, bounds );

   ASSERT_EQ( triples.size(), 2 );
   EXPECT_EQ( guidOf( triples[0].tripleGUID ), kZeroGuid );
   EXPECT_EQ( guidOf( triples[1].tripleGUID ), kZeroGuid );
}

TEST( UsConvertSplitRegions, EachRegionKeepsTheStandardDeviationsOfItsReadings )
{
   // 6.0, 6.1, 6.2 | 6.3, 6.4
   QVector<US_DataIO::RawData> data{ makeData( 1, 'A', 280.0, 0.0, 1 ) };
   data[0].scanData[0].stddevs   = { 0.1, 0.2, 0.3, 0.4, 0.5 };
   data[0].scanData[0].nz_stddev = true;
   QList<US_Convert::TripleInfo> triples{ makeTriple( "1 / A / 280", 0 ) };
   QList<double>                 bounds{ 5.9, 6.25, 6.5 };

   US_Convert::splitRAData( data, triples, 0, bounds );

   ASSERT_EQ( data.size(), 2 );
   EXPECT_TRUE( data[0].scanData[0].nz_stddev );
   EXPECT_EQ( data[0].scanData[0].stddevs, ( QVector<double>{ 0.1, 0.2, 0.3 } ) );
   EXPECT_TRUE( data[1].scanData[0].nz_stddev );
   EXPECT_EQ( data[1].scanData[0].stddevs, ( QVector<double>{ 0.4, 0.5 } ) );
}

TEST( UsConvertSplitRegions, ARegionWhoseStandardDeviationsAreAllZeroHasNone )
{
   QVector<US_DataIO::RawData> data{ makeData( 1, 'A', 280.0, 0.0, 1 ) };
   data[0].scanData[0].stddevs   = { 0.0, 0.0, 0.0, 0.4, 0.5 };
   data[0].scanData[0].nz_stddev = true;
   QList<US_Convert::TripleInfo> triples{ makeTriple( "1 / A / 280", 0 ) };
   QList<double>                 bounds{ 5.9, 6.25, 6.5 };

   US_Convert::splitRAData( data, triples, 0, bounds );

   ASSERT_EQ( data.size(), 2 );
   EXPECT_FALSE( data[0].scanData[0].nz_stddev );
   EXPECT_TRUE( data[0].scanData[0].stddevs.isEmpty() );
   EXPECT_EQ( data[1].scanData[0].stddevs, ( QVector<double>{ 0.4, 0.5 } ) );
}

TEST( UsConvertSplitRegions, EachRegionKeepsTheInterpolationFlagsOfItsReadings )
{
   // Readings 0, 3, 9 and 12 are interpolated.  The boundary 6.85 cm puts
   // readings 0-8 in the first region and 9-15 in the second.
   QByteArray flags;
   flags.append( char( 0x90 ) ).append( char( 0x48 ) );
   QVector<US_DataIO::RawData> data{ sixteenReadings( flags ) };
   US_Convert::TripleInfo      triple;
   triple.tripleDesc = "1 / A / 280";
   QList<US_Convert::TripleInfo> triples{ triple };
   QList<double>                 bounds{ 5.7, 6.85, 7.6 };

   US_Convert::splitRAData( data, triples, 0, bounds );

   ASSERT_EQ( data.size(), 2 );
   const US_DataIO::Scan& first  = data[0].scanData[0];
   const US_DataIO::Scan& second = data[1].scanData[0];
   ASSERT_EQ( first.rvalues.size(), 9 );
   ASSERT_EQ( second.rvalues.size(), 7 );
   EXPECT_EQ( first.rvalues[0], 0.0 );
   EXPECT_EQ( second.rvalues[0], 9.0 );

   // Readings 0 and 3 of the first region; 0 and 3 of the second.
   EXPECT_EQ( first.interpolated.toHex().toStdString(), "9000" );
   EXPECT_EQ( second.interpolated.toHex().toStdString(), "90" );
}

TEST_F( UsConvertSaveTest, SplitRegionsSaveTheirStandardDeviations )
{
   add( makeData( 1, 'A', 280.0, 0.0, 1 ), "1 / A / 280" );
   raw[0].scanData[0].stddevs   = { 0.1, 0.2, 0.3, 0.4, 0.5 };
   raw[0].scanData[0].nz_stddev = true;
   QList<double> bounds{ 5.9, 6.25, 6.5 };
   US_Convert::splitRAData( raw, triples, 0, bounds );
   excludes = QVector<US_Convert::Excludes>( raw.size() );

   ASSERT_EQ( save(), US_Convert::OK );

   const US_DataIO::RawData upper = readBack( "save-run.RA.1.C.280.auc" );
   ASSERT_EQ( upper.scanData.size(), 1 );
   EXPECT_TRUE( upper.scanData[0].nz_stddev );
   // Standard deviations are stored as 16-bit steps over 0.4 to 0.5: half a
   // step is 0.1 / 65535 / 2 < 1e-6.
   ASSERT_EQ( upper.scanData[0].stddevs.size(), 2 );
   EXPECT_NEAR( upper.scanData[0].stddevs[0], 0.4, 1e-6 );
   EXPECT_NEAR( upper.scanData[0].stddevs[1], 0.5, 1e-6 );
}

TEST_F( UsConvertSaveTest, ASplitRegionWithDeviationsInOnlyOneScanReadsBack )
{
   // The first scan has no deviation above 6.25 cm; the second has them everywhere.
   add( makeData( 1, 'A', 280.0, 0.0, 2 ), "1 / A / 280" );
   raw[0].scanData[0].stddevs   = { 0.1, 0.2, 0.3, 0.0, 0.0 };
   raw[0].scanData[0].nz_stddev = true;
   raw[0].scanData[1].stddevs   = { 0.1, 0.2, 0.3, 0.4, 0.5 };
   raw[0].scanData[1].nz_stddev = true;
   QList<double> bounds{ 5.9, 6.25, 6.5 };
   US_Convert::splitRAData( raw, triples, 0, bounds );
   excludes = QVector<US_Convert::Excludes>( raw.size() );
   ASSERT_FALSE( raw[1].scanData[0].nz_stddev );
   ASSERT_TRUE( raw[1].scanData[1].nz_stddev );

   ASSERT_EQ( save(), US_Convert::OK );

   const US_DataIO::RawData upper = readBack( "save-run.RA.1.C.280.auc" );
   ASSERT_EQ( upper.scanData.size(), 2 );
   EXPECT_EQ( upper.scanData[0].stddevs, ( QVector<double>{ 0.0, 0.0 } ) );
   EXPECT_NEAR( upper.scanData[0].rvalues[0], 3.0, 1e-3 );
   EXPECT_NEAR( upper.scanData[0].rvalues[1], 4.0, 1e-3 );
   // Standard deviations are stored as 16-bit steps over 0 to 0.5.
   ASSERT_EQ( upper.scanData[1].stddevs.size(), 2 );
   EXPECT_NEAR( upper.scanData[1].stddevs[0], 0.4, 1e-5 );
   EXPECT_NEAR( upper.scanData[1].stddevs[1], 0.5, 1e-5 );
   EXPECT_NEAR( upper.scanData[1].rvalues[0], 13.0, 1e-3 );
   EXPECT_NEAR( upper.scanData[1].rvalues[1], 14.0, 1e-3 );
}

TEST_F( UsConvertSaveTest, SplitRegionsSaveAsSeparateChannelFiles )
{
   add( makeData( 1, 'A', 280.0, 0.0 ), "1 / A / 280" );
   QList<double> bounds{ 5.9, 6.25, 6.5 };
   US_Convert::splitRAData( raw, triples, 0, bounds );
   excludes = QVector<US_Convert::Excludes>( raw.size() );

   ASSERT_EQ( save(), US_Convert::OK );

   EXPECT_EQ( aucFiles( dir ), ( QStringList{ "save-run.RA.1.A.280.auc", "save-run.RA.1.C.280.auc" } ) );
   const US_DataIO::RawData upper = readBack( "save-run.RA.1.C.280.auc" );
   EXPECT_EQ( upper.channel, 'C' );
   ASSERT_EQ( upper.xvalues.size(), 2 );
   EXPECT_NEAR( upper.xvalues[0], 6.3, 1e-5 );
   ASSERT_EQ( upper.scanData.size(), 3 );
   EXPECT_NEAR( upper.scanData[1].rvalues[0], 13.0, 1e-3 );
   EXPECT_NEAR( upper.scanData[1].rvalues[1], 14.0, 1e-3 );
}
