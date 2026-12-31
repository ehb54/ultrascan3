//! \file test_us_dataIO_edits.cpp
// Edit file round trips through US_DataIO::writeEdits and readEdits.

#include "qt_test_base.h"
#include "us_dataIO.h"

#include <QTemporaryDir>

namespace
{
US_DataIO::EditValues velocityEdits()
{
   US_DataIO::EditValues ev;
   ev.expType    = "Velocity";
   ev.runID      = "demo-run";
   ev.cell       = "2";
   ev.channel    = "B";
   ev.wavelength = "280";
   ev.editGUID   = "11111111-2222-4333-8444-555555555555";
   ev.dataGUID   = "66666666-7777-4888-8999-aaaaaaaaaaaa";
   ev.meniscus   = 5.912345;
   ev.bottom     = 7.18;
   ev.rangeLeft  = 6.0;
   ev.rangeRight = 7.05;
   ev.plateau    = 6.9;
   ev.baseline   = 7.1;
   ev.ODlimit    = 1.25;
   ev.excludes << 0 << 3 << 7;
   ev.noiseOrder         = 2;
   ev.removeSpikes       = true;
   ev.invert             = -1.0;
   ev.floatingData       = true;
   ev.bl_corr_slope      = 0.125;
   ev.bl_corr_yintercept = -0.5;

   US_DataIO::EditedPoint ep;
   ep.scan   = 4;
   ep.radius = 17;
   ep.value  = 0.4375;
   ev.editedPoints << ep;
   return ev;
}

US_DataIO::EditValues roundTrip( const US_DataIO::EditValues& in, int* status )
{
   QTemporaryDir dir;
   const QString path = dir.path() + "/run.e1.RI.2.B.280.xml";
   *status            = US_DataIO::writeEdits( path, in );

   US_DataIO::EditValues out;
   if ( *status == US_DataIO::OK )
   {
      *status = US_DataIO::readEdits( path, out );
   }
   return out;
}
}

TEST( EditFileRoundTrip, WavelengthRangeWithoutLambdasSurvives )
{
   US_DataIO::EditValues in = velocityEdits();
   in.wavelength            = "250-280";

   int                         status = -1;
   const US_DataIO::EditValues out    = roundTrip( in, &status );
   ASSERT_EQ( status, US_DataIO::OK );

   EXPECT_TRUE( out.lambdas.isEmpty() );
   EXPECT_EQ( out.wavelength, in.wavelength );
   EXPECT_DOUBLE_EQ( out.meniscus, in.meniscus );
   EXPECT_EQ( out.excludes, in.excludes );
   EXPECT_EQ( out.noiseOrder, in.noiseOrder );
}
