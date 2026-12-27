//! \file test_us_convert_legacy.cpp
// The legacy Beckman import: US_DataIO::readLegacyFile() reads one text scan
// file, US_Convert::readLegacyData() reads a directory of them and
// US_Convert::convertLegacyData() turns the scans into one RawData per
// cell / channel / wavelength on a regular radius grid.
//
// A Beckman scan file is text:
//   line 1  description
//   line 2  type cell temperature rpm seconds omega2t wavelength count
//   then    radius reading [second column]
// Its name is an optional channel letter, 4-6 digits, '.', the run type and
// the cell number, e.g. "00001.RA1" or "B00002.IP3".

#include "qt_test_base.h"
#include "us3_file_test_base.h"

#include "us_convert.h"
#include "us_dataIO.h"

#include <QDir>
#include <QFile>
#include <QTextStream>

namespace
{
using Legacy = QList<US_DataIO::BeckmanRawScan>;

// Absorbance readings at 6.000, 6.002 and 6.004 cm with standard deviations.
const char* const kAbsorbanceRows = "6.000 0.100 0.010\n"
                                    "6.002 0.300 0.020\n"
                                    "6.004 0.500 0.030\n";

QString           scanText( const QString& description, const QString& header, const QString& rows )
{
   return description + "\n" + header + "\n" + rows;
}

bool interpolatedAt( const US_DataIO::Scan& scan, int index )
{
   const unsigned char byte = static_cast<unsigned char>( scan.interpolated.at( index / 8 ) );
   return ( byte & ( 1 << ( 7 - index % 8 ) ) ) != 0;
}
}

class UsConvertLegacyTest : public Us3FileTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( Us3FileTestBase::SetUp() );
         dir = caseWorkRoot() + "/legacy/";
         ASSERT_TRUE( QDir().mkpath( dir ) );
      }

      void write( const QString& name, const QString& text )
      {
         QFile file( dir + name );
         ASSERT_TRUE( file.open( QIODevice::WriteOnly | QIODevice::Text ) );
         QTextStream ts( &file );
         ts << text;
      }

      // Reads the directory and converts it with the 5 nm tolerance us_convert uses.
      void importAs( const QString& runType )
      {
         legacy.clear();
         US_Convert::readLegacyData( dir, runType, legacy );
         US_Convert::convertLegacyData( legacy, converted, triples, runType, 5.0 );
      }

      QString                       dir;
      Legacy                        legacy;
      QVector<US_DataIO::RawData>   converted;
      QList<US_Convert::TripleInfo> triples;
};

// ---------------------------------------------------------------- one file

TEST_F( UsConvertLegacyTest, ReadsEveryHeaderFieldOfAScanFile )
{
   write( "00001.RA1", scanText( "Cell 1 absorbance", "R 1 20.3 40000 1200 2.105E+10 280 1", kAbsorbanceRows ) );

   US_DataIO::BeckmanRawScan scan;
   ASSERT_TRUE( US_DataIO::readLegacyFile( dir + "00001.RA1", scan ) );

   EXPECT_EQ( scan.description, QString( "Cell 1 absorbance" ) );
   EXPECT_EQ( scan.type, 'R' );
   EXPECT_EQ( scan.cell, 1 );
   EXPECT_DOUBLE_EQ( scan.temperature, 20.3 );
   EXPECT_DOUBLE_EQ( scan.rpm, 40000.0 );
   EXPECT_DOUBLE_EQ( scan.seconds, 1200.0 );
   EXPECT_DOUBLE_EQ( scan.omega2t, 2.105e10 );
   EXPECT_DOUBLE_EQ( scan.rpoint, 280.0 );
   EXPECT_EQ( scan.count, 1 );
   EXPECT_EQ( scan.xvalues, ( QVector<double>{ 6.000, 6.002, 6.004 } ) );
   EXPECT_EQ( scan.rvalues, ( QVector<double>{ 0.100, 0.300, 0.500 } ) );
   EXPECT_EQ( scan.stddevs, ( QVector<double>{ 0.010, 0.020, 0.030 } ) );
   EXPECT_TRUE( scan.nz_stddev );
}

TEST_F( UsConvertLegacyTest, RoundsTheRotorSpeedToTheSpeedResolution )
{
   // The default speed resolution is 100 rpm: 40049 rounds down, 40050 up.
   write( "00001.RA1", scanText( "low", "R 1 20.0 40049 600 1.0E+10 280 1", kAbsorbanceRows ) );
   write( "00002.RA1", scanText( "high", "R 1 20.0 40050 600 1.0E+10 280 1", kAbsorbanceRows ) );

   US_DataIO::BeckmanRawScan low;
   US_DataIO::BeckmanRawScan high;
   ASSERT_TRUE( US_DataIO::readLegacyFile( dir + "00001.RA1", low ) );
   ASSERT_TRUE( US_DataIO::readLegacyFile( dir + "00002.RA1", high ) );

   EXPECT_DOUBLE_EQ( low.rpm, 40000.0 );
   EXPECT_DOUBLE_EQ( high.rpm, 40100.0 );
}

TEST_F( UsConvertLegacyTest, DropsAllZeroStandardDeviations )
{
   write( "00001.RA1", scanText( "zero sd", "R 1 20.0 40000 600 1.0E+10 280 1", "6.000 0.1 0.0\n6.001 0.2 0.0\n" ) );

   US_DataIO::BeckmanRawScan scan;
   ASSERT_TRUE( US_DataIO::readLegacyFile( dir + "00001.RA1", scan ) );

   EXPECT_FALSE( scan.nz_stddev );
   EXPECT_TRUE( scan.stddevs.isEmpty() );
   EXPECT_EQ( scan.rvalues, ( QVector<double>{ 0.1, 0.2 } ) );
}

TEST_F( UsConvertLegacyTest, IgnoresTheThirdColumnOfInterferenceData )
{
   write( "00001.IP1", scanText( "IP 0.002", "P 1 20.0 50000 600 1.0E+10 660 1", "5.900 1.5 9.9\n5.902 2.5 9.9\n" ) );

   US_DataIO::BeckmanRawScan scan;
   ASSERT_TRUE( US_DataIO::readLegacyFile( dir + "00001.IP1", scan ) );

   EXPECT_EQ( scan.type, 'P' );
   EXPECT_FALSE( scan.nz_stddev );
   EXPECT_TRUE( scan.stddevs.isEmpty() );
   EXPECT_EQ( scan.rvalues, ( QVector<double>{ 1.5, 2.5 } ) );
}

TEST_F( UsConvertLegacyTest, RejectsAFileWhoseScanHeaderIsShort )
{
   // Seven fields: the reading count is missing.
   write( "00001.RA1", scanText( "short header", "R 1 20.0 40000 600 1.0E+10 280", kAbsorbanceRows ) );

   US_DataIO::BeckmanRawScan scan;
   EXPECT_FALSE( US_DataIO::readLegacyFile( dir + "00001.RA1", scan ) );
}

TEST_F( UsConvertLegacyTest, RejectsAFileThatIsNotThere )
{
   US_DataIO::BeckmanRawScan scan;
   EXPECT_FALSE( US_DataIO::readLegacyFile( dir + "00009.RA1", scan ) );
}

TEST_F( UsConvertLegacyTest, StopsReadingAtTheFirstLineWithOneField )
{
   write( "00001.RA1", scanText( "trailer", "R 1 20.0 40000 600 1.0E+10 280 1", "6.000 0.1\n6.001 0.2\nEND\n6.002 0.3\n" ) );

   US_DataIO::BeckmanRawScan scan;
   ASSERT_TRUE( US_DataIO::readLegacyFile( dir + "00001.RA1", scan ) );

   EXPECT_EQ( scan.xvalues, ( QVector<double>{ 6.000, 6.001 } ) );
}

// ---------------------------------------------------------------- a directory

TEST_F( UsConvertLegacyTest, ListsTheRunTypesInADirectory )
{
   write( "00001.RA1", scanText( "a", "R 1 20.0 40000 600 1.0E+10 280 1", kAbsorbanceRows ) );
   write( "00001.IP2", scanText( "IP 0.002", "P 2 20.0 40000 600 1.0E+10 660 1", "5.900 1.0\n5.902 2.0\n" ) );
   write( "00001.RI3", scanText( "i", "I 3 20.0 40000 600 1.0E+10 280 1", "6.000 1000 900\n6.001 1000 900\n" ) );
   write( "notes.txt", "not a scan\n" );

   const QMap<QString, QString> types = US_Convert::exploreLegacyData( dir );

   EXPECT_EQ( types.keys(), ( QStringList{ "IP", "RA", "RI" } ) );
   EXPECT_EQ( types.value( "RA" ), QString( "Absorbance" ) );
   EXPECT_EQ( types.value( "IP" ), QString( "Interference" ) );
   EXPECT_EQ( types.value( "RI" ), QString( "Intensity" ) );
}

TEST_F( UsConvertLegacyTest, ReadsOnlyFilesOfTheRequestedRunType )
{
   write( "00001.RA1", scanText( "a", "R 1 20.0 40000 600 1.0E+10 280 1", kAbsorbanceRows ) );
   write( "00001.IP1", scanText( "IP 0.002", "P 1 20.0 40000 600 1.0E+10 660 1", "5.900 1.0\n5.902 2.0\n" ) );
   write( "0001.RA", scanText( "no cell", "R 1 20.0 40000 600 1.0E+10 280 1", kAbsorbanceRows ) );
   write( "scan.RA1", scanText( "no digits", "R 1 20.0 40000 600 1.0E+10 280 1", kAbsorbanceRows ) );

   US_Convert::readLegacyData( dir, "RA", legacy );

   ASSERT_EQ( legacy.size(), 1 );
   EXPECT_EQ( legacy[0].description, QString( "a" ) );
}

TEST_F( UsConvertLegacyTest, TakesTheChannelFromTheFileNameLetter )
{
   write( "00001.RA1", scanText( "plain", "R 1 20.0 40000 600 1.0E+10 280 1", kAbsorbanceRows ) );
   write( "B00001.RA1", scanText( "b", "R 1 20.0 40000 600 1.0E+10 280 1", kAbsorbanceRows ) );

   US_Convert::readLegacyData( dir, "RA", legacy );

   // QDir lists names in order, so the digit-led file comes first.
   ASSERT_EQ( legacy.size(), 2 );
   EXPECT_EQ( legacy[0].channel, 'A' );
   EXPECT_EQ( legacy[1].channel, 'B' );
}

TEST_F( UsConvertLegacyTest, SplitsIntensityFilesIntoTwoChannels )
{
   write( "00001.RI1", scanText( "i", "I 1 20.0 40000 600 1.0E+10 280 1", "6.000 1000 900\n6.001 1010 910\n" ) );

   US_Convert::readLegacyData( dir, "RI", legacy );

   ASSERT_EQ( legacy.size(), 2 );
   EXPECT_EQ( legacy[0].channel, 'A' );
   EXPECT_EQ( legacy[0].rvalues, ( QVector<double>{ 1000.0, 1010.0 } ) );
   EXPECT_EQ( legacy[1].channel, 'B' );
   EXPECT_EQ( legacy[1].rvalues, ( QVector<double>{ 900.0, 910.0 } ) );
   EXPECT_EQ( legacy[0].stddevs, ( QVector<double>{ 0.0, 0.0 } ) );
   EXPECT_EQ( legacy[1].stddevs, ( QVector<double>{ 0.0, 0.0 } ) );
}

TEST_F( UsConvertLegacyTest, LeavesOutAFileItCannotRead )
{
   // The second file's scan header has five fields instead of eight.
   write( "00001.RA1", scanText( "good", "R 1 20.0 40000 600 1.0E+10 280 1", kAbsorbanceRows ) );
   write( "00002.RA1", scanText( "short header", "R 1 20.0 40000 600", kAbsorbanceRows ) );

   US_Convert::readLegacyData( dir, "RA", legacy );

   ASSERT_EQ( legacy.size(), 1 );
   EXPECT_EQ( legacy[0].description, QString( "good" ) );
}

TEST_F( UsConvertLegacyTest, ConvertsTheReadableFilesOfADirectoryWithAnUnreadableOne )
{
   write( "00001.RA1", scanText( "good", "R 1 20.0 40000 600 1.0E+10 280 1", kAbsorbanceRows ) );
   write( "00002.RA1", scanText( "short header", "R 1 20.0 40000 600", kAbsorbanceRows ) );

   importAs( "RA" );

   ASSERT_EQ( triples.size(), 1 );
   EXPECT_EQ( triples[0].tripleDesc, QString( "1 / A / 280" ) );
   ASSERT_EQ( converted.size(), 1 );
   ASSERT_EQ( converted[0].scanData.size(), 1 );
   // Readings at 6.000, 6.002 and 6.004 cm on a 0.001 cm grid of 5 points.
   const QVector<double>& readings = converted[0].scanData[0].rvalues;
   ASSERT_EQ( readings.size(), 5 );
   EXPECT_EQ( readings[0], 0.1 );
   EXPECT_EQ( readings[2], 0.3 );
   EXPECT_EQ( readings[4], 0.5 );
}

// A scan header with no reading lines after it, as an interrupted copy leaves.
TEST_F( UsConvertLegacyTest, LeavesOutAFileWithoutReadings )
{
   write( "00001.RA1", scanText( "no readings", "R 1 20.0 40000 600 1.0E+10 280 1", "" ) );
   write( "00002.RA1", scanText( "good", "R 1 20.0 40000 900 1.0E+10 280 1", kAbsorbanceRows ) );

   importAs( "RA" );

   ASSERT_EQ( legacy.size(), 1 );
   EXPECT_EQ( legacy[0].description, QString( "good" ) );
   ASSERT_EQ( converted.size(), 1 );
   ASSERT_EQ( converted[0].scanData.size(), 1 );
   EXPECT_EQ( converted[0].scanData[0].seconds, 900.0 );
   ASSERT_EQ( converted[0].scanData[0].rvalues.size(), 5 );
   EXPECT_EQ( converted[0].scanData[0].rvalues[4], 0.5 );
}

TEST_F( UsConvertLegacyTest, ReadsNothingFromADirectoryWhoseFilesHaveNoReadings )
{
   write( "00001.RI1", scanText( "no readings", "I 1 20.0 40000 600 1.0E+10 280 1", "" ) );

   US_Convert::readLegacyData( dir, "RI", legacy );

   EXPECT_TRUE( legacy.isEmpty() );
}

TEST_F( UsConvertLegacyTest, MakesNoSecondIntensityChannelWhenItsReadingsAreAllZero )
{
   // Every third-column value is zero, so the file carries no second reading.
   write( "00001.RI1", scanText( "i", "I 1 20.0 40000 600 1.0E+10 280 1", "6.000 1000 0\n6.001 1010 0\n" ) );

   importAs( "RI" );

   ASSERT_EQ( legacy.size(), 1 );
   EXPECT_EQ( legacy[0].channel, 'A' );
   EXPECT_EQ( legacy[0].rvalues, ( QVector<double>{ 1000.0, 1010.0 } ) );
   ASSERT_EQ( triples.size(), 1 );
   EXPECT_EQ( triples[0].tripleDesc, QString( "1 / A / 280" ) );
   EXPECT_EQ( converted.size(), 1 );
}

TEST_F( UsConvertLegacyTest, MakesNoSecondIntensityChannelWhenTheColumnIsMissing )
{
   write( "00001.RI1", scanText( "i", "I 1 20.0 40000 600 1.0E+10 280 1", "6.000 1000\n6.001 1010\n" ) );

   importAs( "RI" );

   ASSERT_EQ( legacy.size(), 1 );
   EXPECT_EQ( legacy[0].channel, 'A' );
   EXPECT_EQ( legacy[0].rvalues, ( QVector<double>{ 1000.0, 1010.0 } ) );
   ASSERT_EQ( triples.size(), 1 );
   EXPECT_EQ( triples[0].tripleDesc, QString( "1 / A / 280" ) );
}

// ---------------------------------------------------------------- conversion

TEST_F( UsConvertLegacyTest, ConvertsAbsorbanceOntoAThousandthCentimetreGrid )
{
   write( "00001.RA1", scanText( "Cell 1 absorbance", "R 1 20.3 40000 1200 2.105E+10 280 1", kAbsorbanceRows ) );

   importAs( "RA" );

   ASSERT_EQ( triples.size(), 1 );
   EXPECT_EQ( triples[0].tripleDesc, QString( "1 / A / 280" ) );
   ASSERT_EQ( converted.size(), 1 );
   const US_DataIO::RawData& data = converted[0];
   EXPECT_EQ( QString::fromLatin1( data.type, 2 ), QString( "RA" ) );
   EXPECT_EQ( data.cell, 1 );
   EXPECT_EQ( data.channel, 'A' );
   EXPECT_EQ( data.description, QString( "Cell 1 absorbance" ) );

   // 6.000 to 6.004 cm in 0.001 cm steps; the grid is built by repeated
   // addition, so allow a few ulps of 6 cm.
   ASSERT_EQ( data.xvalues.size(), 5 );
   for ( int ii = 0; ii < 5; ii++ )
   {
      EXPECT_NEAR( data.xvalues[ii], 6.000 + 0.001 * ii, 1e-12 ) << "point " << ii;
   }

   ASSERT_EQ( data.scanData.size(), 1 );
   const US_DataIO::Scan& scan = data.scanData[0];
   EXPECT_DOUBLE_EQ( scan.temperature, 20.3 );
   EXPECT_DOUBLE_EQ( scan.rpm, 40000.0 );
   EXPECT_DOUBLE_EQ( scan.seconds, 1200.0 );
   EXPECT_DOUBLE_EQ( scan.omega2t, 2.105e10 );
   EXPECT_DOUBLE_EQ( scan.wavelength, 280.0 );
   EXPECT_DOUBLE_EQ( scan.delta_r, 0.001 );
}

TEST_F( UsConvertLegacyTest, KeepsMeasuredReadingsAndInterpolatesBetweenThem )
{
   write( "00001.RA1", scanText( "a", "R 1 20.0 40000 600 1.0E+10 280 1", kAbsorbanceRows ) );

   importAs( "RA" );

   ASSERT_EQ( converted.size(), 1 );
   ASSERT_EQ( converted[0].scanData.size(), 1 );
   const US_DataIO::Scan& scan = converted[0].scanData[0];
   ASSERT_EQ( scan.rvalues.size(), 5 );

   // Measured at 6.000, 6.002 and 6.004; 6.001 and 6.003 lie halfway between
   // two readings 0.2 apart.
   EXPECT_DOUBLE_EQ( scan.rvalues[0], 0.1 );
   EXPECT_NEAR( scan.rvalues[1], 0.2, 1e-9 );
   EXPECT_DOUBLE_EQ( scan.rvalues[2], 0.3 );
   EXPECT_NEAR( scan.rvalues[3], 0.4, 1e-9 );
   EXPECT_DOUBLE_EQ( scan.rvalues[4], 0.5 );

   // Interpolated points carry no standard deviation and a set flag.
   EXPECT_TRUE( scan.nz_stddev );
   EXPECT_EQ( scan.stddevs, ( QVector<double>{ 0.01, 0.0, 0.02, 0.0, 0.03 } ) );
   ASSERT_EQ( scan.interpolated.size(), 1 );
   EXPECT_EQ( static_cast<unsigned char>( scan.interpolated[0] ), 0x50u );
}

TEST_F( UsConvertLegacyTest, OrdersEachTriplesScansByTime )
{
   write( "00001.RA1", scanText( "late", "R 1 20.0 40000 1800 3.0E+10 280 1", kAbsorbanceRows ) );
   write( "00002.RA1", scanText( "early", "R 1 20.0 40000 600 1.0E+10 280 1", kAbsorbanceRows ) );
   write( "00003.RA1", scanText( "middle", "R 1 20.0 40000 1200 2.0E+10 280 1", kAbsorbanceRows ) );

   importAs( "RA" );

   ASSERT_EQ( converted.size(), 1 );
   ASSERT_EQ( converted[0].scanData.size(), 3 );
   EXPECT_DOUBLE_EQ( converted[0].scanData[0].seconds, 600.0 );
   EXPECT_DOUBLE_EQ( converted[0].scanData[1].seconds, 1200.0 );
   EXPECT_DOUBLE_EQ( converted[0].scanData[2].seconds, 1800.0 );
   EXPECT_DOUBLE_EQ( converted[0].scanData[0].omega2t, 1.0e10 );
   EXPECT_DOUBLE_EQ( converted[0].scanData[2].omega2t, 3.0e10 );
   EXPECT_EQ( converted[0].description, QString( "early" ) );
}

TEST_F( UsConvertLegacyTest, GivesEachCellAndWavelengthItsOwnTriple )
{
   write( "00001.RA1", scanText( "c1", "R 1 20.0 40000 600 1.0E+10 280 1", kAbsorbanceRows ) );
   write( "00002.RA2", scanText( "c2", "R 2 20.0 40000 600 1.0E+10 230 1", "6.000 0.700\n6.002 0.800\n6.004 0.900\n" ) );
   write( "00003.RA1", scanText( "c1b", "R 1 20.0 40000 900 1.5E+10 260 1", "6.000 0.400\n6.002 0.450\n6.004 0.600\n" ) );

   importAs( "RA" );

   ASSERT_EQ( triples.size(), 3 );
   EXPECT_EQ( triples[0].tripleDesc, QString( "1 / A / 280" ) );
   EXPECT_EQ( triples[1].tripleDesc, QString( "2 / A / 230" ) );
   EXPECT_EQ( triples[2].tripleDesc, QString( "1 / A / 260" ) );
   EXPECT_EQ( triples[2].tripleID, 2 );

   // Each triple holds only its own scan.
   ASSERT_EQ( converted.size(), 3 );
   const double firstReading[] = { 0.1, 0.7, 0.4 };
   const int    cell[]         = { 1, 2, 1 };
   for ( int ii = 0; ii < 3; ii++ )
   {
      ASSERT_EQ( converted[ii].scanData.size(), 1 ) << "triple " << ii;
      EXPECT_EQ( converted[ii].cell, cell[ii] ) << "triple " << ii;
      EXPECT_DOUBLE_EQ( converted[ii].scanData[0].rvalues[0], firstReading[ii] ) << "triple " << ii;
   }
   EXPECT_DOUBLE_EQ( converted[1].scanData[0].wavelength, 230.0 );
   EXPECT_NEAR( converted[2].scanData[0].rvalues[1], 0.425, 1e-9 );
}

TEST_F( UsConvertLegacyTest, MergesWavelengthsWithinTheToleranceIntoOneTriple )
{
   // 279 and 281 nm average to 280 nm; each scan keeps its own wavelength.
   write( "00001.RA1", scanText( "a", "R 1 20.0 40000 600 1.0E+10 279 1", kAbsorbanceRows ) );
   write( "00002.RA1", scanText( "b", "R 1 20.0 40000 1200 2.0E+10 281 1", kAbsorbanceRows ) );

   importAs( "RA" );

   ASSERT_EQ( triples.size(), 1 );
   EXPECT_EQ( triples[0].tripleDesc, QString( "1 / A / 280" ) );
   ASSERT_EQ( converted.size(), 1 );
   ASSERT_EQ( converted[0].scanData.size(), 2 );
   EXPECT_DOUBLE_EQ( converted[0].scanData[0].wavelength, 279.0 );
   EXPECT_DOUBLE_EQ( converted[0].scanData[1].wavelength, 281.0 );
}

TEST_F( UsConvertLegacyTest, KeepsChannelsOfOneCellApart )
{
   write( "A00001.RA1", scanText( "a", "R 1 20.0 40000 600 1.0E+10 280 1", kAbsorbanceRows ) );
   write( "B00001.RA1", scanText( "b", "R 1 20.0 40000 600 1.0E+10 280 1", "6.000 0.9\n6.002 0.8\n6.004 0.7\n" ) );

   importAs( "RA" );

   ASSERT_EQ( triples.size(), 2 );
   EXPECT_EQ( triples[0].tripleDesc, QString( "1 / A / 280" ) );
   EXPECT_EQ( triples[1].tripleDesc, QString( "1 / B / 280" ) );
   ASSERT_EQ( converted.size(), 2 );
   EXPECT_EQ( converted[0].channel, 'A' );
   EXPECT_EQ( converted[1].channel, 'B' );
   EXPECT_DOUBLE_EQ( converted[0].scanData[0].rvalues[0], 0.1 );
   EXPECT_DOUBLE_EQ( converted[1].scanData[0].rvalues[0], 0.9 );
}

TEST_F( UsConvertLegacyTest, PadsAScanOutsideItsReadingsWithTheNearestReading )
{
   // The grid spans every scan in the directory, 6.000 to 6.004 cm, so the
   // shorter scan is padded at both ends with its first and last readings.
   write( "00001.RA1", scanText( "wide", "R 1 20.0 40000 600 1.0E+10 280 1", kAbsorbanceRows ) );
   write( "00002.RA1", scanText( "narrow", "R 1 20.0 40000 1200 2.0E+10 280 1", "6.001 0.20\n6.002 0.25\n6.003 0.30\n" ) );

   importAs( "RA" );

   ASSERT_EQ( converted.size(), 1 );
   ASSERT_EQ( converted[0].scanData.size(), 2 );
   const US_DataIO::Scan& narrow = converted[0].scanData[1];
   ASSERT_EQ( narrow.rvalues.size(), 5 );
   EXPECT_DOUBLE_EQ( narrow.rvalues[0], 0.20 );
   EXPECT_DOUBLE_EQ( narrow.rvalues[1], 0.20 );
   EXPECT_DOUBLE_EQ( narrow.rvalues[2], 0.25 );
   EXPECT_DOUBLE_EQ( narrow.rvalues[3], 0.30 );
   EXPECT_DOUBLE_EQ( narrow.rvalues[4], 0.30 );
   EXPECT_TRUE( interpolatedAt( narrow, 0 ) );
   EXPECT_FALSE( interpolatedAt( narrow, 1 ) );
   EXPECT_FALSE( interpolatedAt( narrow, 3 ) );
   EXPECT_TRUE( interpolatedAt( narrow, 4 ) );
   // No standard deviations at all: the scan stores none.
   EXPECT_FALSE( narrow.nz_stddev );
   EXPECT_TRUE( narrow.stddevs.isEmpty() );
}

TEST_F( UsConvertLegacyTest, ConvertsInterferenceWithTheSpacingFromItsDescription )
{
   // The second word of an interference description is the radial spacing.
   write( "00001.IP1",
          scanText( "IP 0.002, interference",
                    "P 1 20.5 50000 3000 7.5E+10 660 1",
                    "5.900 1.5 9.9\n5.902 2.5 9.9\n5.904 3.25 9.9\n5.906 4.0 9.9\n" ) );

   importAs( "IP" );

   ASSERT_EQ( triples.size(), 1 );
   EXPECT_EQ( triples[0].tripleDesc, QString( "1 / A / 660" ) );
   ASSERT_EQ( converted.size(), 1 );
   const US_DataIO::RawData& data = converted[0];
   EXPECT_EQ( QString::fromLatin1( data.type, 2 ), QString( "IP" ) );
   ASSERT_EQ( data.xvalues.size(), 4 );
   for ( int ii = 0; ii < 4; ii++ )
   {
      EXPECT_NEAR( data.xvalues[ii], 5.900 + 0.002 * ii, 1e-12 ) << "point " << ii;
   }

   ASSERT_EQ( data.scanData.size(), 1 );
   const US_DataIO::Scan& scan = data.scanData[0];
   EXPECT_DOUBLE_EQ( scan.delta_r, 0.002 );
   EXPECT_DOUBLE_EQ( scan.temperature, 20.5 );
   EXPECT_DOUBLE_EQ( scan.rpm, 50000.0 );
   EXPECT_DOUBLE_EQ( scan.seconds, 3000.0 );
   EXPECT_DOUBLE_EQ( scan.omega2t, 7.5e10 );
   EXPECT_DOUBLE_EQ( scan.wavelength, 660.0 );
   EXPECT_EQ( scan.rvalues, ( QVector<double>{ 1.5, 2.5, 3.25, 4.0 } ) );
   EXPECT_FALSE( scan.nz_stddev );
   EXPECT_TRUE( scan.stddevs.isEmpty() );
   EXPECT_EQ( scan.interpolated.toHex().toStdString(), "00" );
}

TEST_F( UsConvertLegacyTest, DerivesTheInterferenceSpacingWhenTheDescriptionHasNone )
{
   // With no number in the description the spacing is the full range over
   // the number of intervals: 0.006 cm / 3 = 0.002 cm.
   write( "00001.IP1",
          scanText( "Interference data", "P 1 20.0 50000 3000 7.5E+10 660 1", "5.900 1.5\n5.902 2.5\n5.904 3.25\n5.906 4.0\n" ) );

   importAs( "IP" );

   ASSERT_EQ( converted.size(), 1 );
   ASSERT_EQ( converted[0].xvalues.size(), 4 );
   ASSERT_EQ( converted[0].scanData.size(), 1 );
   EXPECT_NEAR( converted[0].scanData[0].delta_r, 0.002, 1e-12 );
   EXPECT_NEAR( converted[0].xvalues[3], 5.906, 1e-12 );
   EXPECT_EQ( converted[0].scanData[0].rvalues, ( QVector<double>{ 1.5, 2.5, 3.25, 4.0 } ) );
}

TEST_F( UsConvertLegacyTest, DerivesTheInterferenceSpacingWhenTheDescriptionIsOneWord )
{
   // Readings 0.003 cm apart: the spacing is the range over the number of
   // intervals, 0.009 cm / 3 = 0.003 cm.
   write( "00001.IP1",
          scanText( "Interference", "P 1 20.0 50000 3000 7.5E+10 660 1", "5.900 1.5\n5.903 2.5\n5.906 3.25\n5.909 4.0\n" ) );

   importAs( "IP" );

   ASSERT_EQ( converted.size(), 1 );
   ASSERT_EQ( converted[0].scanData.size(), 1 );
   EXPECT_NEAR( converted[0].scanData[0].delta_r, 0.003, 1e-12 );
   ASSERT_EQ( converted[0].xvalues.size(), 4 );
   EXPECT_NEAR( converted[0].xvalues[3], 5.909, 1e-12 );
   EXPECT_EQ( converted[0].scanData[0].rvalues, ( QVector<double>{ 1.5, 2.5, 3.25, 4.0 } ) );
}

TEST_F( UsConvertLegacyTest, ConvertsIntensityIntoTwoChannelTriples )
{
   write( "00001.RI1",
          scanText( "intensity", "I 1 20.0 40000 600 1.0E+10 280 1", "6.000 1000 900\n6.001 1010 910\n6.002 1020 920\n" ) );

   importAs( "RI" );

   ASSERT_EQ( triples.size(), 2 );
   EXPECT_EQ( triples[0].tripleDesc, QString( "1 / A / 280" ) );
   EXPECT_EQ( triples[1].tripleDesc, QString( "1 / B / 280" ) );
   ASSERT_EQ( converted.size(), 2 );
   ASSERT_EQ( converted[0].scanData.size(), 1 );
   ASSERT_EQ( converted[1].scanData.size(), 1 );
   EXPECT_EQ( converted[0].scanData[0].rvalues, ( QVector<double>{ 1000.0, 1010.0, 1020.0 } ) );
   EXPECT_EQ( converted[1].scanData[0].rvalues, ( QVector<double>{ 900.0, 910.0, 920.0 } ) );
   EXPECT_TRUE( converted[0].scanData[0].stddevs.isEmpty() );
   EXPECT_TRUE( converted[1].scanData[0].stddevs.isEmpty() );
}

TEST_F( UsConvertLegacyTest, ImportedDataSurvivesASaveAndReadBack )
{
   write( "00001.RA1", scanText( "c1", "R 1 20.3 40000 1200 2.105E+10 280 1", kAbsorbanceRows ) );
   write( "00002.RA2", scanText( "c2", "R 2 20.3 40000 1200 2.105E+10 230 1", "6.000 0.700\n6.002 0.800\n6.004 0.900\n" ) );
   importAs( "RA" );
   ASSERT_EQ( converted.size(), 2 );

   const QString out = caseWorkRoot() + "/demo-run/";
   ASSERT_TRUE( QDir().mkpath( out ) );
   QVector<US_DataIO::RawData*>  pointers{ &converted[0], &converted[1] };
   QVector<US_Convert::Excludes> excludes( 2 );
   ASSERT_EQ( US_Convert::saveToDisk( pointers, triples, excludes, "RA", "demo-run", out, false ), US_Convert::OK );

   US_DataIO::RawData cell2;
   ASSERT_EQ( US_DataIO::readRawData( out + "demo-run.RA.2.A.230.auc", cell2 ), US_DataIO::OK );
   EXPECT_EQ( cell2.cell, 2 );
   EXPECT_EQ( cell2.channel, 'A' );
   ASSERT_EQ( cell2.xvalues.size(), 5 );
   EXPECT_NEAR( cell2.xvalues[4], 6.004, 1e-6 );
   ASSERT_EQ( cell2.scanData.size(), 1 );
   // Header values are stored as 32-bit floats.
   const US_DataIO::Scan& scan = cell2.scanData[0];
   EXPECT_NEAR( scan.temperature, 20.3, 1e-5 );
   EXPECT_DOUBLE_EQ( scan.rpm, 40000.0 );
   EXPECT_DOUBLE_EQ( scan.seconds, 1200.0 );
   EXPECT_NEAR( scan.omega2t, 2.105e10, 2.105e10 * 1e-6 );
   EXPECT_DOUBLE_EQ( scan.wavelength, 230.0 );
   // Readings are stored as 16-bit steps over 0.7 to 0.9: half a step is
   // 0.2 / 65535 / 2 = 1.5e-6.
   ASSERT_EQ( scan.rvalues.size(), 5 );
   EXPECT_NEAR( scan.rvalues[0], 0.70, 2e-6 );
   EXPECT_NEAR( scan.rvalues[1], 0.75, 2e-6 );
   EXPECT_NEAR( scan.rvalues[4], 0.90, 2e-6 );
}
