// test_us_astfem_math.cpp
#include "qt_test_base.h"
#include "us_astfem_math.h"
#include "us_model.h"
#include "us_simparms.h"
#include <cmath>
#include <cstring>
#include <vector>

using ::testing::DoubleEq;
using ::testing::DoubleNear;
using ::testing::Eq;

#if defined( _MSC_VER )
#define TEST_NOINLINE __declspec( noinline )
#else
#define TEST_NOINLINE __attribute__( ( noinline ) )
#endif

// Leaves a byte pattern on the stack where the next call's locals will be, so a
// scalar that call forgets to set reads as the pattern rather than 0 by luck.
TEST_NOINLINE static void dirtyStack()
{
   volatile unsigned char junk[65536];
   for ( size_t ii = 0; ii < sizeof( junk ); ii++ )
   {
      junk[ii] = 0xAA;
   }
}

using US_AstfemMathTest = QtTestBase;

// Test basic utility functions
TEST_F(US_AstfemMathTest, MaxvalBasic) {
QVector<double> values;
values << 1.0 << 3.0 << 2.0;
EXPECT_THAT(US_AstfemMath::maxval(values), DoubleEq(3.0));
}

TEST_F(US_AstfemMathTest, MinvalBasic) {
QVector<double> values;
values << 1.0 << 3.0 << 2.0;
EXPECT_THAT(US_AstfemMath::minval(values), DoubleEq(1.0));
}

// Powers of two keep every term exact: 7 + 2^-20 * 2^15 + 2^-40 * 2^30 = 7 + 2^-5 + 2^-10
// = 7.0322265625.
TEST_F( US_AstfemMathTest, CalcBottomAddsTheRotorStretch )
{
   double rotorcoefs[2] = { std::ldexp( 1.0, -20 ), std::ldexp( 1.0, -40 ) };

   EXPECT_EQ( US_AstfemMath::calc_bottom( 32768.0, 7.0, rotorcoefs ), 7.0322265625 );
}

// Test matrix operations
TEST_F(US_AstfemMathTest, Matrix2DBasic) {
double** matrix = nullptr;

US_AstfemMath::initialize_2d(2, 2, &matrix);

ASSERT_NE(matrix, nullptr);
matrix[0][0] = 5.0;
EXPECT_THAT(matrix[0][0], DoubleEq(5.0));

US_AstfemMath::clear_2d(2, matrix);
}

// The non-symmetric system
//   4 u0 + 1 u1        = 6
//   1 u0 + 4 u1 + 2 u2 = 15
//          1 u1 + 4 u2 = 14
// has the solution u = ( 1, 2, 3 ). a[0] and c[2] lie outside the matrix and are not used.
TEST_F( US_AstfemMathTest, TridiagSolvesANonSymmetricSystem )
{
   std::vector<double> a_vec{ 99.0, 1.0, 1.0 }; // sub-diagonal
   std::vector<double> b_vec{ 4.0, 4.0, 4.0 };  // main diagonal
   std::vector<double> c_vec{ 1.0, 2.0, 99.0 }; // super-diagonal
   std::vector<double> r_vec{ 6.0, 15.0, 14.0 };
   std::vector<double> u_vec( 3, -1.0 );

   US_AstfemMath::tridiag( a_vec.data(), b_vec.data(), c_vec.data(), r_vec.data(), u_vec.data(), 3 );

   // A few roundings on values near 1 to 15.
   EXPECT_NEAR( u_vec[0], 1.0, 1e-14 );
   EXPECT_NEAR( u_vec[1], 2.0, 1e-14 );
   EXPECT_NEAR( u_vec[2], 3.0, 1e-14 );
}

// The system
//   1 x + 2 y + 1 z = 1
//   4 x + 1 y + 2 z = 7
//   2 x + 3 y + 5 z = 9
// (determinant -23) has the solution ( 1, -1, 2 ); the first column needs a row swap to pivot.
TEST_F( US_AstfemMathTest, GaussElimSolvesASystemThatNeedsPivoting )
{
   const int n = 3;
   double**  A = nullptr;
   US_AstfemMath::initialize_2d( n, n, &A );
   std::vector<double> b_vec{ 1.0, 7.0, 9.0 };
   A[0][0] = 1.0;
   A[0][1] = 2.0;
   A[0][2] = 1.0;
   A[1][0] = 4.0;
   A[1][1] = 1.0;
   A[1][2] = 2.0;
   A[2][0] = 2.0;
   A[2][1] = 3.0;
   A[2][2] = 5.0;

   EXPECT_EQ( US_AstfemMath::GaussElim( n, A, b_vec.data() ), 1 );

   // A few roundings on values of order 1 to 10.
   EXPECT_NEAR( b_vec[0], 1.0, 1e-13 );
   EXPECT_NEAR( b_vec[1], -1.0, 1e-13 );
   EXPECT_NEAR( b_vec[2], 2.0, 1e-13 );

   US_AstfemMath::clear_2d( n, A );
}

// (x - 2)(x^2 + 4x + 10) = x^3 + 2x^2 + 2x - 20; the quadratic has no real roots, so 2 is the
// only real root.
TEST_F( US_AstfemMathTest, CubeRootFindsTheSingleRealRoot )
{
   EXPECT_NEAR( US_AstfemMath::cube_root( -20.0, 2.0, 2.0 ), 2.0, 1e-12 );
}

// Test interpolation
TEST_F(US_AstfemMathTest, InterpolateSimple) {
US_AstfemMath::MfemInitial C0, C1;

C0.radius << 6.0 << 8.0;
C0.concentration << 1.0 << 0.0;

C1.radius << 7.0;  // midpoint
C1.concentration.resize(1);

US_AstfemMath::interpolate_C0(C0, C1);
EXPECT_THAT(C1.concentration[0], DoubleNear(0.5, 1e-10));
}

// 30000 rpm (w = 1000 pi rad/s) reached by a linear ramp in t1 = 120 s, first scan at t2 = 1800 s:
// the omega^2 t integral is w^2 ( t2 - 2 t1 / 3 ) = 1720 w^2, so the rate is 30000 / 120 = 250 rpm/s.
// A rate equal to the limit is not low.
TEST_F( US_AstfemMathTest, LowAccelerationAtTheLimitIsNotLow )
{
   QVector<US_SimulationParameters::SpeedProfile> speedsteps( 1 );
   speedsteps[0].rotorspeed = 30000;
   speedsteps[0].time_first = 1800.0;
   speedsteps[0].w2t_first  = 1720.0 * 1.0e6 * M_PI * M_PI;

   double rate = 0.0;
   EXPECT_FALSE( US_AstfemMath::low_acceleration( speedsteps, 250.0, rate ) );
   EXPECT_EQ( rate, 250.0 );
}
// A simulated scan has no standard deviations, so its nz_stddev must be
// false, even when the experimental scans have them.
TEST_F( US_AstfemMathTest, InitSimDataScansHaveNoStdDevs )
{
   US_DataIO::EditedData edata{};
   edata.cell    = "1";
   edata.channel = "A";
   edata.xvalues = { 5.8, 5.9, 6.0 };
   for ( int ii = 0; ii < 3; ii++ )
   {
      US_DataIO::Scan scan{};
      scan.rvalues   = { 0.1, 0.2, 0.3 };
      scan.stddevs   = { 0.01, 0.01, 0.01 };
      scan.nz_stddev = true;
      edata.scanData << scan;
   }

   for ( int round = 0; round < 3; round++ )
   {
      dirtyStack();
      US_DataIO::RawData sdata{};
      US_AstfemMath::initSimData( sdata, edata, 0.5 );
      ASSERT_EQ( sdata.scanData.size(), 3 );
      for ( const US_DataIO::Scan& scan : sdata.scanData )
      {
         unsigned char flag; // the raw byte: an unset bool may hold any value
         std::memcpy( &flag, &scan.nz_stddev, 1 );
         EXPECT_EQ( flag, 0 );
         EXPECT_TRUE( scan.stddevs.isEmpty() );
      }
   }
}

// (x - 1)(x + 2)(x + 3) = x^3 + 4x^2 + x - 6 has three real roots; the one positive root is 1.
TEST_F( US_AstfemMathTest, CubeRootPicksThePositiveRootWhenAllThreeRootsAreReal )
{
   EXPECT_NEAR( 1.0, US_AstfemMath::cube_root( -6.0, 1.0, 4.0 ), 1e-10 );
}

namespace
{
// One speed step reached by a linear ramp from rest: the ramp lasts t1 = rpm / rate seconds, so the
// omega^2 t integral at the first scan time t2 is w^2 t1 / 3 + w^2 ( t2 - t1 ).
QVector<US_SimulationParameters::SpeedProfile> linearRampStep( double rpm, double rpm_per_s, double t2 )
{
   QVector<US_SimulationParameters::SpeedProfile> steps( 1 );
   const double                                   w  = rpm * M_PI / 30.0;
   const double                                   w2 = w * w;
   const double                                   t1 = rpm / rpm_per_s;
   steps[0].rotorspeed                               = rpm;
   steps[0].time_first                               = t2;
   steps[0].w2t_first                                = w2 * t1 / 3.0 + w2 * ( t2 - t1 );
   return steps;
}
} // namespace

TEST_F( US_AstfemMathTest, CheckAccelerationRecoversTheRateOfALinearRamp )
{
   // 40000 rpm reached at 200 rpm/s (t1 = 200 s), first scan at 1000 s: the implied rate is
   // 200 rpm/s, below the 250 rpm/s default limit, and is reported to one decimal.
   const QStringList low = US_AstfemMath::check_acceleration( linearRampStep( 40000.0, 200.0, 1000.0 ), {} );
   ASSERT_EQ( 2, low.size() );
   EXPECT_EQ( QString( "Bad TimeState Implied - Low Acceleration Rate" ), low[0] );
   EXPECT_TRUE( low[1].contains( "is 200.0 rpm/s" ) ) << qPrintable( low[1] );

   // The same ramp at 300 rpm/s implies 300 rpm/s, above the limit, and ends well before the first scan.
   EXPECT_TRUE( US_AstfemMath::check_acceleration( linearRampStep( 40000.0, 300.0, 1000.0 ), {} ).isEmpty() );
}

TEST_F( US_AstfemMathTest, LowAccelerationRecoversTheRateOfALinearRamp )
{
   // 40000 rpm at 200 rpm/s: ramp ends at 200 s, so the rate is 40000 / 200 = 200 rpm/s.
   double rate = 0.0;
   EXPECT_TRUE( US_AstfemMath::low_acceleration( linearRampStep( 40000.0, 200.0, 1000.0 ), 250.0, rate ) );
   EXPECT_DOUBLE_EQ( 200.0, rate );
}
