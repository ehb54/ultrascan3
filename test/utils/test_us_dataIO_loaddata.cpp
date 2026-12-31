//! \file test_us_dataIO_loaddata.cpp
// Readings US_DataIO::loadData returns after applying an edit's scan
// exclusions and inversion to a raw file.
//
// The raw file stores each reading as a 16-bit step between the data minimum
// and maximum, which are stored as floats.  The fixture's readings are
// code / 32768 with integer codes 0 .. 65535 = 1285 * 51, minimum 0 and
// maximum 65535 / 32768, all exact as floats, so the step is exactly 1 / 32768
// and every reading comes back bit for bit.  That lets the readings be
// compared exactly.

#include "qt_test_base.h"
#include "us_dataIO.h"
#include "us_util.h"

#include <QTemporaryDir>

namespace
{
const QString kRawName  = "loaddata.RA.1.A.280.auc";
const QString kEditName = "loaddata.2401010000.RA.1.A.280.xml";

const int     kScans  = 4;
const int     kPoints = 13;

// Reading at raw scan s, point p: code 1285 * ( 13 s + p ) over 32768, so the
// first is 0 and the last is 65535 / 32768.
double        reading( int scan, int point )
{
   return 1285.0 * ( kPoints * scan + point ) / 32768.0;
}

US_DataIO::RawData rawData()
{
   US_DataIO::RawData raw;
   memcpy( raw.type, "RA", 2 );
   memcpy( raw.rawGUID, "fedcba9876543210", 16 );
   raw.cell        = 1;
   raw.channel     = 'A';
   raw.description = "loadData fixture";

   for ( int point = 0; point < kPoints; point++ )
   {
      raw.xvalues << 6.0 + 0.05 * point;
   }

   for ( int scan = 0; scan < kScans; scan++ )
   {
      US_DataIO::Scan sc{};
      sc.temperature = 20.0;
      sc.rpm         = 50000.0;
      sc.seconds     = 300 + 60 * scan;
      sc.omega2t     = 2.0e10 * ( scan + 1 );
      sc.wavelength  = 280.0;
      sc.delta_r     = 0.05;
      for ( int point = 0; point < kPoints; point++ )
      {
         sc.rvalues << reading( scan, point );
      }
      sc.interpolated = QByteArray( 2, '\0' );
      raw.scanData << sc;
   }

   return raw;
}

// An edit that keeps every radius: the range runs past both ends.
US_DataIO::EditValues wholeRangeEdit( const US_DataIO::RawData& raw )
{
   US_DataIO::EditValues ev;
   ev.expType    = "Velocity";
   ev.runID      = "loaddata";
   ev.cell       = "1";
   ev.channel    = "A";
   ev.wavelength = "280";
   ev.editGUID   = "11111111-2222-3333-4444-555555555555";
   ev.dataGUID   = US_Util::uuid_unparse( (uchar*) const_cast<char*>( raw.rawGUID ) );
   ev.meniscus   = 5.9;
   ev.bottom     = 7.2;
   ev.rangeLeft  = 5.0;
   ev.rangeRight = 8.0;
   ev.plateau    = 6.3;
   ev.baseline   = 6.0;
   ev.ODlimit    = 1.5;
   return ev;
}
} // namespace

class US_DataIOLoadDataTest : public QtTestBase
{
   protected:
      // Write the raw file and the edit, then load them.
      void load( const US_DataIO::EditValues& ev )
      {
         ASSERT_TRUE( dir.isValid() );
         ASSERT_EQ( US_DataIO::writeRawData( dir.filePath( kRawName ), raw ), US_DataIO::OK );
         ASSERT_EQ( US_DataIO::writeEdits( dir.filePath( kEditName ), ev ), US_DataIO::OK );
         ASSERT_EQ( US_DataIO::loadData( dir.path(), kEditName, edited, raws ), US_DataIO::OK );
         ASSERT_EQ( edited.size(), 1 );
      }

      QTemporaryDir                  dir;
      US_DataIO::RawData             raw = rawData();
      QVector<US_DataIO::EditedData> edited;
      QVector<US_DataIO::RawData>    raws;
};

// Scan numbers in an edit's excludes are zero-based raw scan indexes: excluding
// scan 1 leaves raw scans 0, 2 and 3, each with its own readings.
TEST_F( US_DataIOLoadDataTest, ExcludingAScanDropsThatScanAndKeepsTheOthers )
{
   US_DataIO::EditValues ev = wholeRangeEdit( raw );
   ev.excludes << 1;
   ASSERT_NO_FATAL_FAILURE( load( ev ) );

   const US_DataIO::EditedData& ed = edited[0];
   ASSERT_EQ( ed.xvalues.size(), kPoints );
   ASSERT_EQ( ed.scanData.size(), 3 );

   const int kept[] = { 0, 2, 3 };
   for ( int ii = 0; ii < 3; ii++ )
   {
      SCOPED_TRACE( ii );
      const US_DataIO::Scan& sc = ed.scanData[ii];
      EXPECT_EQ( sc.seconds, 300.0 + 60.0 * kept[ii] );
      ASSERT_EQ( sc.rvalues.size(), kPoints );
      for ( int point = 0; point < kPoints; point++ )
      {
         EXPECT_EQ( sc.rvalues[point], reading( kept[ii], point ) ) << "point " << point;
      }
   }
}

// An invert of -1 negates every reading and changes nothing else.
TEST_F( US_DataIOLoadDataTest, InvertingNegatesEveryReading )
{
   US_DataIO::EditValues ev = wholeRangeEdit( raw );
   ev.invert                = -1.0;
   ASSERT_NO_FATAL_FAILURE( load( ev ) );

   const US_DataIO::EditedData& ed = edited[0];
   ASSERT_EQ( ed.scanData.size(), kScans );

   for ( int scan = 0; scan < kScans; scan++ )
   {
      SCOPED_TRACE( scan );
      const US_DataIO::Scan& sc = ed.scanData[scan];
      ASSERT_EQ( sc.rvalues.size(), kPoints );
      for ( int point = 0; point < kPoints; point++ )
      {
         EXPECT_EQ( sc.rvalues[point], -reading( scan, point ) ) << "point " << point;
      }
   }
}
