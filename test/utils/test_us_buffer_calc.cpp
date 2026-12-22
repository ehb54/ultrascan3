//! \file test_us_buffer_calc.cpp
#include "qt_test_base.h"
#include "us_buffer_calc.h"
#include <cmath>

namespace
{
US_BufferComponent make( const QString& id,
                         const QString& unit,
                         const QString& range,
                         const double ( &d )[6],
                         const double ( &v )[6] )
{
   US_BufferComponent c;
   c.componentID = id;
   c.name        = id;
   c.unit        = unit;
   c.range       = range;
   for ( int i = 0; i < 6; i++ )
   {
      c.dens_coeff[i] = d[i];
      c.visc_coeff[i] = v[i];
   }
   return c;
}

const double       kNaClD[6] = { 0.99823, 0.0, 4.14712, -1.23975, 1.15528, -5.21415 };
const double       kNaClV[6] = { 1.00193, -5.05987, 9.63862, 0.0, 31.6583, 0.0 };
const double       kTrisD[6] = { 0.99823, 0.0, 2.84717, 1.31068, -3.93586, 38.96285 };
const double       kTrisV[6] = { 0.99846, 0.0, 32.16556, 59.46483, 344.51401, 0.0 };

US_BufferComponent nacl( const QString& unit = "mM", const QString& range = "0-5.326 M" )
{
   return make( "70", unit, range, kNaClD, kNaClV );
}
US_BufferComponent tris()
{
   return make( "92", "mM", "0-3.657 M", kTrisD, kTrisV );
}
} // namespace

class US_BufferCalcTest : public QtTestBase
{
};

TEST_F( US_BufferCalcTest, EmptyRecipeIsWater )
{
   EXPECT_DOUBLE_EQ( 0.998213, US_BufferCalc::density( {}, {} ) );
   EXPECT_DOUBLE_EQ( 1.0016, US_BufferCalc::viscosity( {}, {} ) );
}

TEST_F( US_BufferCalcTest, SingleComponentMillimolar )
{
   EXPECT_NEAR( 1.0044231728923365, US_BufferCalc::density( { nacl() }, { 150.0 } ), 1e-12 );
   EXPECT_NEAR( 1.0160620377485756, US_BufferCalc::viscosity( { nacl() }, { 150.0 } ), 1e-12 );
}

TEST_F( US_BufferCalcTest, MolarUnitUsesTheConcentrationAsEntered )
{
   EXPECT_NEAR( 1.0044231728923365, US_BufferCalc::density( { nacl( "M" ) }, { 0.15 } ), 1e-12 );
   EXPECT_NEAR( 1.0160620377485756, US_BufferCalc::viscosity( { nacl( "M" ) }, { 0.15 } ), 1e-12 );
}

TEST_F( US_BufferCalcTest, TwoComponentsAndTopEdge )
{
   EXPECT_NEAR( 1.0050101280218824, US_BufferCalc::density( { tris(), nacl() }, { 20.0, 150.0 } ), 1e-12 );
   EXPECT_NEAR( 1.0209870787694528, US_BufferCalc::viscosity( { tris(), nacl() }, { 20.0, 150.0 } ), 1e-12 );
   EXPECT_NEAR( 1.197196807586433, US_BufferCalc::density( { nacl() }, { 5326.0 } ), 1e-12 );
   EXPECT_NEAR( 1.9850664540403788, US_BufferCalc::viscosity( { nacl() }, { 5326.0 } ), 1e-12 );
}

TEST_F( US_BufferCalcTest, NonPositiveConcentrationAddsNothing )
{
   EXPECT_DOUBLE_EQ( 0.998213, US_BufferCalc::density( { nacl() }, { 0.0 } ) );
   EXPECT_DOUBLE_EQ( 1.0016, US_BufferCalc::viscosity( { nacl() }, { -5.0 } ) );
}

TEST_F( US_BufferCalcTest, RangeInMolarIsScaledForMillimolarComponent )
{
   double low, high;
   US_BufferCalc::concentrationLimits( nacl(), low, high );
   EXPECT_DOUBLE_EQ( 0.0, low );
   EXPECT_DOUBLE_EQ( 5326.0, high );
   EXPECT_TRUE( US_BufferCalc::concentrationInRange( nacl(), 5326.0 ) );
   EXPECT_FALSE( US_BufferCalc::concentrationInRange( nacl(), 5326.001 ) );
   EXPECT_TRUE( US_BufferCalc::concentrationInRange( nacl(), 0.0 ) );
   EXPECT_FALSE( US_BufferCalc::concentrationInRange( nacl(), -0.001 ) );
}

TEST_F( US_BufferCalcTest, RangeInTheComponentsOwnUnitIsNotScaled )
{
   double low, high;
   US_BufferCalc::concentrationLimits( nacl( "mM", "0-721 mM" ), low, high );
   EXPECT_DOUBLE_EQ( 721.0, high );
   US_BufferCalc::concentrationLimits( nacl( "M", "0-5.326 M" ), low, high );
   EXPECT_DOUBLE_EQ( 5.326, high );
}

// A range in mM for a component whose unit is M is not converted, so a limit of
// 721 mM reads as 721 M. Recorded as found; not changed.
TEST_F( US_BufferCalcTest, MillimolarRangeWithMolarUnitIsNotConverted )
{
   double low, high;
   US_BufferCalc::concentrationLimits( nacl( "M", "0-721 mM" ), low, high );
   EXPECT_DOUBLE_EQ( 721.0, high );
   EXPECT_TRUE( US_BufferCalc::concentrationInRange( nacl( "M", "0-721 mM" ), 500.0 ) );
}

TEST_F( US_BufferCalcTest, TemperatureCorrection )
{
   double d, v;
   US_BufferCalc::atTemperature( 20, 1.0044, 1.016, d, v );
   EXPECT_EQ( 1.0044, d );
   EXPECT_EQ( 1.016, v );

   US_BufferCalc::atTemperature( 4, 1.0044231728923365, 1.0160620377485756, d, v );
   EXPECT_EQ( QString( "1.0062" ), QString::number( d ) );
   EXPECT_EQ( QString( "1.58995" ), QString::number( v ) );
}
