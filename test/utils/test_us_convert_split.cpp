//! \file test_us_convert_split.cpp
// US_Convert::splitRAData() divides one triple into radius regions, each with
// the interpolation flags of the readings it keeps.

#include <gtest/gtest.h>

#include "qt_test_base.h"
#include "us_convert.h"
#include "us_dataIO.h"

#include <cstring>

namespace
{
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

QList<US_Convert::TripleInfo> oneTriple()
{
   US_Convert::TripleInfo triple;
   triple.tripleDesc = "1 / A / 280";
   return { triple };
}
}

TEST( UsConvertSplit, EachRegionKeepsTheInterpolationFlagsOfItsReadings )
{
   // Readings 0, 3, 9 and 12 are interpolated.  The boundary 6.85 cm puts
   // readings 0-8 in the first region and 9-15 in the second.
   QByteArray flags;
   flags.append( char( 0x90 ) ).append( char( 0x48 ) );
   QVector<US_DataIO::RawData>   data{ sixteenReadings( flags ) };
   QList<US_Convert::TripleInfo> triples = oneTriple();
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
