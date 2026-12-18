//! \file test_us_bessel.cpp
// test_us_bessel.cpp - Unit tests for the Bessel functions (US_Bessel)
#include "qt_test_base.h"
#include "us_bessel.h"
#include <cmath>
#include <limits>
#include <vector>

namespace
{
const double        PI  = 3.14159265358979323846;
const double        INF = std::numeric_limits<double>::infinity();

// Arguments covering every branch of the approximations, the limits between
//  them and the zeros of J0, J1, Y0 and Y1
std::vector<double> arguments()
{
   std::vector<double> xs;

   // Logarithmic sweep of [1e-6, 36000] and a linear sweep of the small arguments
   const int           nlog = 4000;
   for ( int ii = 0; ii <= nlog; ii++ )
   {
      xs.push_back( 1e-6 * std::pow( 36000.0 / 1e-6, static_cast<double>( ii ) / nlog ) );
   }
   for ( int ii = 1; ii <= 5000; ii++ )
   {
      xs.push_back( 0.01 * ii );
   }

   const std::vector<double> special = { // Limits between the approximations
                                         2.0,
                                         2.8571414947509766,
                                         4.545452117919922,
                                         4.0,
                                         8.0,
                                         // Zeros 1, 2, 3, 10 and 1000 of J0
                                         2.4048255576957727686,
                                         5.5200781102863106496,
                                         8.653727912911012217,
                                         30.634606468431975118,
                                         3140.8072952250786289,
                                         // of J1
                                         3.8317059702075123156,
                                         7.0155866698156187526,
                                         10.173468135062722077,
                                         32.189679910974403627,
                                         3142.3779324168182165,
                                         // of Y0
                                         0.89357696627916752158,
                                         3.9576784193148578684,
                                         7.0860510603017726976,
                                         29.064030252728398055,
                                         3139.2364989181980068,
                                         // of Y1
                                         2.1971413260310170352,
                                         5.4296810407941351328,
                                         8.5960058683311689264,
                                         30.618286491641114716,
                                         3140.8071360303402136
   };

   for ( const double x : special )
   {
      xs.push_back( std::nextafter( x, 0.0 ) );
      xs.push_back( x );
      xs.push_back( std::nextafter( x, INF ) );
   }
   return xs;
}

// Equal values, including infinities, or a relative difference below tol
void expectSame( double actual, double expected, double tol )
{
   if ( actual != expected )
   {
      EXPECT_NEAR( actual, expected, tol * std::fabs( expected ) );
   }
}
} // namespace

class TestUSBessel : public QtTestBase
{
};

// J1(x) Y0(x) - J0(x) Y1(x) = 2 / (pi x)
TEST_F( TestUSBessel, Wronskian )
{
   for ( const double x : arguments() )
   {
      const double wronskian = US_Bessel::j1( x ) * US_Bessel::y0( x ) - US_Bessel::j0( x ) * US_Bessel::y1( x );
      const double expected  = 2.0 / ( PI * x );
      ASSERT_NEAR( wronskian, expected, 5e-14 * expected ) << "x = " << x;
   }
}

// Reference values computed to 25 digits with the Wolfram Language
TEST_F( TestUSBessel, ReferenceValues )
{
   struct Reference
   {
         double x;
         double j0;
         double y0;
         double j1;
         double y1;
   };

   const std::vector<Reference> references = {
      { 0.5, 0.9384698072408129042284047, -0.4445187335067065571483985, 0.2422684576748738863839546, -1.471472392670243069188585 },
      { 1.0, 0.7651976865579665514497175, 0.08825696421567695798292677, 0.4400505857449335159596822, -0.7812128213002887165471500 },
      { 2.0, 0.2238907791412356680518275, 0.5103756726497451195966066, 0.5767248077568733872024482, -0.1070324315409375468883708 },
      { 4.0,
        -0.3971498098638473722865908,
        -0.01694073932506499190363513,
        -0.06604332802354913614318542,
        0.3979257105571000052539800 },
      { 10.0,
        -0.2459357644513483351977606,
        0.05567116728359939142445988,
        0.04347274616886143666974881,
        0.2490154242069538839232835 },
      { 100.0,
        0.01998585030422312242422839,
        -0.07724431336508315225422822,
        -0.07714535201411215803268549,
        -0.02037231200275979330470393 },
      { 1000.0,
        0.02478668615242017456133073,
        0.004715917977622813399773261,
        0.004728311907089523917576072,
        -0.02478433129235177891486236 },
      { 30000.0,
        -0.004557344927775197818820917,
        -0.0006717635635055992849202176,
        -0.0006718395193476749341675173,
        0.004557333732348773741052536 },
      { 1e40, -6.538288347442136914699e-22, 7.952011386537066326106e-21, 7.952011386537066326106e-21, 6.538288347442136914699e-22 },
      { 1e308,
        -2.470656412079007817528e-155,
        7.586687955241800870113e-155,
        7.586687955241800870113e-155,
        2.470656412079007817528e-155 }
   };

   const double tol = 1e-14;
   for ( const Reference& ref : references )
   {
      SCOPED_TRACE( ref.x );
      EXPECT_NEAR( US_Bessel::j0( ref.x ), ref.j0, tol * std::fabs( ref.j0 ) );
      EXPECT_NEAR( US_Bessel::y0( ref.x ), ref.y0, tol * std::fabs( ref.y0 ) );
      EXPECT_NEAR( US_Bessel::j1( ref.x ), ref.j1, tol * std::fabs( ref.j1 ) );
      EXPECT_NEAR( US_Bessel::y1( ref.x ), ref.y1, tol * std::fabs( ref.y1 ) );
   }

   EXPECT_EQ( US_Bessel::j0( 0.0 ), 1.0 );
   EXPECT_EQ( US_Bessel::j1( 0.0 ), 0.0 );
   EXPECT_TRUE( std::signbit( US_Bessel::j1( -0.0 ) ) );
}

// The values at the doubles closest to the first zeros are about -6e-17
TEST_F( TestUSBessel, KnownZeros )
{
   EXPECT_NEAR( US_Bessel::j0( 2.4048255576957728 ), 0.0, 5e-16 );
   EXPECT_NEAR( US_Bessel::j1( 3.8317059702075123 ), 0.0, 5e-16 );
}

TEST_F( TestUSBessel, Parity )
{
   std::vector<double> xs = arguments();
   xs.push_back( 0.0 );
   xs.push_back( 1e-40 );
   xs.push_back( 1e40 );

   for ( const double x : xs )
   {
      ASSERT_EQ( US_Bessel::j0( -x ), US_Bessel::j0( x ) ) << "x = " << x;
      ASSERT_EQ( US_Bessel::j1( -x ), -US_Bessel::j1( x ) ) << "x = " << x;
   }
}

TEST_F( TestUSBessel, PairedMatchesSingle )
{
   std::vector<double> xs = arguments();
   for ( const double x : { 0.0, 1e-310, 1e-40, 1e-20, 1e-10, 1e-5, 1e40, 1e308 } )
   {
      xs.push_back( x );
   }
   const size_t npos = xs.size();
   for ( size_t ii = 0; ii < npos; ii++ )
   {
      xs.push_back( -xs[ii] );
   }

   for ( const double x : xs )
   {
      SCOPED_TRACE( x );
      double j = 0.0;
      double y = 0.0;

      US_Bessel::j0y0( x, j, y );
      expectSame( j, US_Bessel::j0( x ), 1e-15 );
      if ( x >= 0.0 )
      {
         expectSame( y, US_Bessel::y0( x ), 1e-15 );
      }
      else
      {
         EXPECT_TRUE( std::isnan( y ) );
      }

      US_Bessel::j1y1( x, j, y );
      expectSame( j, US_Bessel::j1( x ), 1e-15 );
      if ( x >= 0.0 )
      {
         expectSame( y, US_Bessel::y1( x ), 1e-15 );
      }
      else
      {
         EXPECT_TRUE( std::isnan( y ) );
      }

      ASSERT_FALSE( HasFailure() );
   }
}

TEST_F( TestUSBessel, SecondKindDomain )
{
   EXPECT_EQ( US_Bessel::y0( 0.0 ), -INF );
   EXPECT_EQ( US_Bessel::y1( 0.0 ), -INF );
   EXPECT_EQ( US_Bessel::y0( -0.0 ), -INF );
   EXPECT_EQ( US_Bessel::y1( -0.0 ), -INF );

   for ( const double x : { -1e-300, -1.0, -2.0, -100.0, -INF } )
   {
      EXPECT_TRUE( std::isnan( US_Bessel::y0( x ) ) ) << "x = " << x;
      EXPECT_TRUE( std::isnan( US_Bessel::y1( x ) ) ) << "x = " << x;
   }

   double j = 0.0;
   double y = 0.0;
   US_Bessel::j0y0( 0.0, j, y );
   EXPECT_EQ( j, 1.0 );
   EXPECT_EQ( y, -INF );
   US_Bessel::j1y1( 0.0, j, y );
   EXPECT_EQ( j, 0.0 );
   EXPECT_EQ( y, -INF );
}

TEST_F( TestUSBessel, NonFiniteArguments )
{
   EXPECT_EQ( US_Bessel::j0( INF ), 0.0 );
   EXPECT_EQ( US_Bessel::y0( INF ), 0.0 );
   EXPECT_EQ( US_Bessel::j1( INF ), 0.0 );
   EXPECT_EQ( US_Bessel::y1( INF ), 0.0 );
   EXPECT_EQ( US_Bessel::j0( -INF ), 0.0 );
   EXPECT_EQ( US_Bessel::j1( -INF ), 0.0 );

   double j = 0.0;
   double y = 0.0;
   US_Bessel::j0y0( INF, j, y );
   EXPECT_EQ( j, 0.0 );
   EXPECT_EQ( y, 0.0 );
   US_Bessel::j1y1( INF, j, y );
   EXPECT_EQ( j, 0.0 );
   EXPECT_EQ( y, 0.0 );

   US_Bessel::j0y0( -INF, j, y );
   EXPECT_EQ( j, 0.0 );
   EXPECT_TRUE( std::isnan( y ) );
   US_Bessel::j1y1( -INF, j, y );
   EXPECT_EQ( j, 0.0 );
   EXPECT_TRUE( std::isnan( y ) );

   const double nan = std::numeric_limits<double>::quiet_NaN();
   EXPECT_TRUE( std::isnan( US_Bessel::j0( nan ) ) );
   EXPECT_TRUE( std::isnan( US_Bessel::y0( nan ) ) );
   EXPECT_TRUE( std::isnan( US_Bessel::j1( nan ) ) );
   EXPECT_TRUE( std::isnan( US_Bessel::y1( nan ) ) );

   US_Bessel::j0y0( nan, j, y );
   EXPECT_TRUE( std::isnan( j ) );
   EXPECT_TRUE( std::isnan( y ) );
   US_Bessel::j1y1( nan, j, y );
   EXPECT_TRUE( std::isnan( j ) );
   EXPECT_TRUE( std::isnan( y ) );
}

TEST_F( TestUSBessel, TinyArguments )
{
   // Arguments in both the < 2^-54 (~5.55e-17) and < 2^-127 (~5.88e-39) regimes
   const double euler_gamma = 0.57721566490153286061;
   for ( const double x : { 1e-18, 1e-25, 1e-40, 1e-100, 1e-300 } )
   {
      SCOPED_TRACE( x );
      EXPECT_EQ( US_Bessel::j0( x ), 1.0 );
      EXPECT_EQ( US_Bessel::j0( -x ), 1.0 );
      EXPECT_NEAR( US_Bessel::j1( x ), 0.5 * x, 1e-15 * ( 0.5 * x ) );
      EXPECT_NEAR( US_Bessel::j1( -x ), -0.5 * x, 1e-15 * ( 0.5 * x ) );

      const double y0_asymp = ( 2.0 / PI ) * ( std::log( 0.5 * x ) + euler_gamma );
      const double y1_asymp = -2.0 / ( PI * x );
      EXPECT_NEAR( US_Bessel::y0( x ), y0_asymp, 1e-15 * std::fabs( y0_asymp ) );
      EXPECT_NEAR( US_Bessel::y1( x ), y1_asymp, 1e-15 * std::fabs( y1_asymp ) );
      EXPECT_TRUE( std::isnan( US_Bessel::y0( -x ) ) );
      EXPECT_TRUE( std::isnan( US_Bessel::y1( -x ) ) );

      double j = 0.0;
      double y = 0.0;
      US_Bessel::j0y0( x, j, y );
      EXPECT_EQ( j, 1.0 );
      EXPECT_NEAR( y, y0_asymp, 1e-15 * std::fabs( y0_asymp ) );

      US_Bessel::j0y0( -x, j, y );
      EXPECT_EQ( j, 1.0 );
      EXPECT_TRUE( std::isnan( y ) );

      US_Bessel::j1y1( x, j, y );
      EXPECT_NEAR( j, 0.5 * x, 1e-15 * ( 0.5 * x ) );
      EXPECT_NEAR( y, y1_asymp, 1e-15 * std::fabs( y1_asymp ) );

      US_Bessel::j1y1( -x, j, y );
      EXPECT_NEAR( j, -0.5 * x, 1e-15 * ( 0.5 * x ) );
      EXPECT_TRUE( std::isnan( y ) );
   }
}
