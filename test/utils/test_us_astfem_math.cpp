// test_us_astfem_math.cpp
#include "qt_test_base.h"
#include "us_astfem_math.h"
#include "us_convert.h"
#include "us_math2.h"
#include "us_model.h"
#include "us_sim_schedule.h"
#include "us_simparms.h"
#include <QTemporaryDir>
#include <cmath>
#include <cstring>
#include <limits>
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

TEST_F( US_AstfemMathTest, FirstRampRejectsInvalidInputsBeforeRoundingOrDividing )
{
   double                                         rate = 42.0;
   QVector<US_DataIO::RawData>                    data;
   QVector<US_SimulationParameters::SpeedProfile> steps;
   EXPECT_FALSE( US_AstfemMath::low_acceleration( steps, 250.0, rate ) );
   EXPECT_EQ( 0.0, rate );
   EXPECT_EQ( 1, US_Convert::adjustSpeedstep( data, steps ) );
   steps      = linearRampStep( 30000, 250, 1800 );
   auto& step = steps.first();
   for ( double integral : { -1.0,
                             std::numeric_limits<double>::infinity(),
                             std::numeric_limits<double>::quiet_NaN(),
                             1800.0 * sq( 1000.0 * M_PI ),
                             1801.0 * sq( 1000.0 * M_PI ) } )
   {
      step.w2t_first = integral;
      EXPECT_EQ( 0, US_AstfemMath::first_acceleration( step, rate ) );
      EXPECT_EQ( 0.0, rate );
      EXPECT_EQ( 2, US_AstfemMath::check_acceleration( steps, {} ).size() );
      EXPECT_EQ( 1, US_Convert::adjustSpeedstep( data, steps ) );
      EXPECT_EQ( 1800, step.time_first );
   }
   step.w2t_first  = 1000;
   step.rotorspeed = 0;
   EXPECT_EQ( 0, US_AstfemMath::first_acceleration( step, rate ) );
   EXPECT_EQ( 2, US_AstfemMath::check_acceleration( steps, {} ).size() );
}

TEST_F( US_AstfemMathTest, ConversionUsesTheSameFirstRampAndLeavesTheThresholdAlone )
{
   QVector<US_DataIO::RawData> data( 1 );
   auto                        steps = linearRampStep( 30000, 250, 1800 );
   EXPECT_EQ( 1, US_Convert::adjustSpeedstep( data, steps ) );
   EXPECT_EQ( 1800, steps.first().time_first );
   steps = linearRampStep( 30000, 200, 1800 );
   US_DataIO::Scan scan{};
   scan.seconds = 1800;
   scan.omega2t = steps.first().w2t_first;
   data.first().scanData << scan;
   EXPECT_EQ( 0, US_Convert::adjustSpeedstep( data, steps ) );
   // 150 seconds at 200 rpm/s becomes 75 seconds at 400 rpm/s.
   EXPECT_EQ( 1725, steps.first().time_first );
   EXPECT_EQ( 1725, data.first().scanData.first().seconds );
   EXPECT_NEAR( 1675 * sq( 1000.0 * M_PI ), steps.first().w2t_first, 1e-4 );
   EXPECT_EQ( steps.first().w2t_first, data.first().scanData.first().omega2t );
   EXPECT_EQ( 400, steps.first().acceleration );
}

TEST_F( US_AstfemMathTest, ScanCheckKeepsFractionalSecondsAndUsesEarliestScan )
{
   // First scan at 1000 s with a 200.4 s ramp. The warning uses the full
   // duration (199.6 rpm/s), while time-state samples use whole seconds.
   const auto steps = linearRampStep( 40000, 40000.0 / 200.4, 1000 );
   double     rate  = 0.0;
   EXPECT_EQ( 200, US_AstfemMath::first_acceleration( steps.first(), rate ) );
   EXPECT_DOUBLE_EQ( 200.0, rate );
   US_DataIO::Scan first{};
   first.rpm             = 40000;
   first.seconds         = 1000;
   first.omega2t         = steps.first().w2t_first;
   US_DataIO::Scan later = first;
   later.seconds         = 1200;
   const auto warning    = US_AstfemMath::check_acceleration( {}, { later, first } );
   ASSERT_EQ( 2, warning.size() );
   EXPECT_TRUE( warning.last().contains( "199.6 rpm/s" ) );
}

TEST_F( US_AstfemMathTest, LowSpeedDelayCorrectionRequiresAPositiveDuration )
{
   // The four-second delay correction reduces the inferred ramp by six
   // seconds. A 45 s ramp can thus explain 10000 rpm at over 250 rpm/s.
   EXPECT_TRUE( US_AstfemMath::check_acceleration( linearRampStep( 10000, 10000.0 / 45, 90 ), {} ).isEmpty() );
   // A six-second ramp cannot be divided by the corrected duration of zero.
   EXPECT_EQ( 2, US_AstfemMath::check_acceleration( linearRampStep( 1200, 200, 90 ), {} ).size() );
}

TEST_F( US_AstfemMathTest, LegacyFirstScanMarginMustLeaveAPositiveDuration )
{
   auto   steps = linearRampStep( 30000, 250, 100 );
   double rate  = 0.0;
   // The existing writer reserves five seconds when the ramp extends beyond the scan.
   EXPECT_EQ( 95, US_AstfemMath::first_acceleration( steps.first(), rate ) );
   EXPECT_DOUBLE_EQ( 30000.0 / 95, rate );
   steps = linearRampStep( 1200, 200, 5 );
   EXPECT_EQ( 0, US_AstfemMath::first_acceleration( steps.first(), rate ) );
   EXPECT_EQ( 0.0, rate );
}

namespace
{
double omegaSquared( double rpm )
{
   return sq( rpm * M_PI / 30.0 );
}

US_SimulationParameters::SpeedProfile simStep( int rpm, int seconds, int accel, bool ramp )
{
   US_SimulationParameters::SpeedProfile step;
   step.duration_hours    = 0;
   step.duration_minutes  = seconds / 60.0;
   step.rotorspeed        = rpm;
   step.set_speed         = rpm;
   step.acceleration      = accel;
   step.acceleration_flag = ramp;
   return step;
}

US_DataIO::RawData oneScan( int seconds )
{
   US_DataIO::RawData data;
   US_DataIO::Scan    scan;
   scan.seconds     = seconds;
   scan.temperature = 20.0;
   data.scanData << scan;
   return data;
}

// Writes the time state of the steps and returns its records
QVector<US_SimSchedule::Row> writtenRows( const QVector<US_SimulationParameters::SpeedProfile>& steps, bool sim = true )
{
   QTemporaryDir           dir;
   US_SimulationParameters params;
   params.speed_step                 = steps;
   params.sim                        = sim;
   US_DataIO::RawData           data = oneScan( 600 );
   const QString                path = dir.filePath( "run.time_state.tmst" );
   QVector<US_SimSchedule::Row> rows;
   QStringList                  keys, formats;
   if ( US_AstfemMath::writetimestate( path, params, data ) > 0 )
   {
      US_SimSchedule::readRows( path, rows, keys, formats );
   }
   return rows;
}

// RawSpeed and Omega2T are stored as F4
void expectRow( const US_SimSchedule::Row& row, int time, double rpm, double omega2t )
{
   EXPECT_EQ( time, row.time );
   EXPECT_NEAR( rpm, row.raw_speed, 0.01 ) << "time " << time;
   EXPECT_NEAR( omega2t, row.omega2t, omega2t * 1.0e-6 ) << "time " << time;
}
} // namespace

TEST_F( US_AstfemMathTest, OmegaSquaredTWithoutARampRunsAtTheTargetSpeed )
{
   const double w1 = omegaSquared( 30000 );
   const double w2 = omegaSquared( 50000 );

   const double first = US_AstfemMath::calc_omega2t( 0.0, 0.0, 0.0, 30000, 400, 600, false );
   EXPECT_DOUBLE_EQ( w1 * 600, first );
   EXPECT_DOUBLE_EQ( first + w2 * 900, US_AstfemMath::calc_omega2t( first, 30000, 600, 50000, 400, 1500, false ) );
   // No rate is needed when nothing ramps
   EXPECT_DOUBLE_EQ( w1 * 600, US_AstfemMath::calc_omega2t( 0.0, 0.0, 0.0, 30000, 0.0, 600, false ) );
   EXPECT_DOUBLE_EQ( 5.0 + w1 * 10, US_AstfemMath::calc_omega2t( 5.0, 30000, 0.0, 30000, 0.0, 10 ) );
}

TEST_F( US_AstfemMathTest, OmegaSquaredTWithARampIntegratesAccelerationAndDeceleration )
{
   const double w1 = omegaSquared( 30000 );
   const double w2 = omegaSquared( 50000 );

   // From rest the ramp counts as a third of its duration
   const double first = US_AstfemMath::calc_omega2t( 0.0, 0.0, 0.0, 30000, 400, 600 );
   EXPECT_NEAR( w1 * ( 600 - 50 ), first, first * 1.0e-12 );

   // A 50 s ramp averages (a^2 + ab + b^2) / 3 in omega^2
   const double ramp = ( w1 + std::sqrt( w1 * w2 ) + w2 ) / 3.0 * 50;
   const double up   = US_AstfemMath::calc_omega2t( first, 30000, 600, 50000, 400, 1500 );
   EXPECT_NEAR( first + ramp + w2 * 850, up, up * 1.0e-12 );
   const double down = US_AstfemMath::calc_omega2t( first, 50000, 600, 30000, 400, 1500 );
   EXPECT_NEAR( first + ramp + w1 * 850, down, down * 1.0e-12 );
}

TEST_F( US_AstfemMathTest, OmegaSquaredTChecksTimeAndRate )
{
   for ( bool accelerate : { true, false } )
   {
      EXPECT_EQ( 7.0, US_AstfemMath::calc_omega2t( 7.0, 0.0, 10.0, 30000, 400, 10.0, accelerate ) );
      EXPECT_EQ( -1.0, US_AstfemMath::calc_omega2t( 7.0, 0.0, 10.0, 30000, 400, 9.0, accelerate ) );
   }
   EXPECT_EQ( -1.0, US_AstfemMath::calc_omega2t( 0.0, 0.0, 0.0, 30000, 0.0, 10.0 ) );
}

TEST_F( US_AstfemMathTest, TimeStateWithoutARampIsAtSpeedFromTimeZero )
{
   for ( int accel : { 400, 0 } )
   {
      SCOPED_TRACE( accel );
      const auto rows = writtenRows( { simStep( 30000, 600, accel, false ) } );
      ASSERT_EQ( 611, rows.size() );
      for ( int ii = 0; ii < rows.size(); ii++ )
      {
         expectRow( rows[ii], ii, 30000, omegaSquared( 30000 ) * ii );
         EXPECT_EQ( 30000, rows[ii].set_speed );
      }
      EXPECT_EQ( 0.0, rows[0].omega2t );
   }
}

TEST_F( US_AstfemMathTest, TimeStateWithARampStartsAtRest )
{
   const auto rows = writtenRows( { simStep( 30000, 600, 400, true ) } );
   ASSERT_EQ( 611, rows.size() );
   EXPECT_EQ( 0.0, rows[0].raw_speed );
   EXPECT_EQ( 0.0, rows[0].omega2t );
   EXPECT_NEAR( 400.0, rows[1].raw_speed, 0.01 );
   EXPECT_NEAR( 30000.0, rows[75].raw_speed, 0.01 );
   double sum = 0.0;
   for ( int ii = 1; ii <= 600; ii++ )
   {
      sum += omegaSquared( qMin( 400.0 * ii, 30000.0 ) );
   }
   EXPECT_NEAR( sum, rows[600].omega2t, sum * 1.0e-6 );
}

TEST_F( US_AstfemMathTest, TimeStateChangesSpeedAtOnceBetweenStepsWithoutARamp )
{
   const auto rows = writtenRows( { simStep( 30000, 600, 0, false ), simStep( 50000, 900, 0, false ) } );
   ASSERT_EQ( 1511, rows.size() );
   const double first = omegaSquared( 30000 ) * 600;
   expectRow( rows[600], 600, 30000, first );
   expectRow( rows[601], 601, 50000, first + omegaSquared( 50000 ) );
   expectRow( rows[1500], 1500, 50000, first + omegaSquared( 50000 ) * 900 );
}

TEST_F( US_AstfemMathTest, TimeStateMixesRampedAndInstantSteps )
{
   const auto ramp_first = writtenRows( { simStep( 30000, 600, 400, true ), simStep( 50000, 900, 400, false ) } );
   ASSERT_EQ( 1511, ramp_first.size() );
   EXPECT_EQ( 0.0, ramp_first[0].raw_speed );
   EXPECT_NEAR( 50000.0, ramp_first[601].raw_speed, 0.01 );

   const auto ramp_last = writtenRows( { simStep( 30000, 600, 400, false ), simStep( 50000, 900, 400, true ) } );
   ASSERT_EQ( 1511, ramp_last.size() );
   EXPECT_NEAR( 30000.0, ramp_last[0].raw_speed, 0.01 );
   EXPECT_NEAR( 30400.0, ramp_last[601].raw_speed, 0.01 );
   EXPECT_NEAR( 50000.0, ramp_last[650].raw_speed, 0.01 );
}

TEST_F( US_AstfemMathTest, TimeStateRejectsBadSimulatedStepsBeforeWriting )
{
   const auto                                                    good = simStep( 30000, 600, 400, true );
   const QVector<QVector<US_SimulationParameters::SpeedProfile>> bad  = { { simStep( 0, 600, 400, false ) },
                                                                          { simStep( 30000, 600, 0, true ) },
                                                                          { good, simStep( 0, 600, 400, false ) },
                                                                          { good, simStep( 50000, 600, 0, true ) } };
   for ( int ii = 0; ii < bad.size(); ii++ )
   {
      SCOPED_TRACE( ii );
      QTemporaryDir           dir;
      US_SimulationParameters params;
      params.speed_step       = bad[ii];
      params.sim              = true;
      US_DataIO::RawData data = oneScan( 600 );
      const QString      path = dir.filePath( "bad.time_state.tmst" );
      EXPECT_EQ( -1, US_AstfemMath::writetimestate( path, params, data ) );
      EXPECT_FALSE( QFile::exists( path ) );
   }
   // A rate is only needed to change speed
   EXPECT_EQ( 1511, writtenRows( { good, simStep( 30000, 900, 0, true ) } ).size() );
}

TEST_F( US_AstfemMathTest, MeasuredTimeStateIgnoresTheAccelerationFlag )
{
   auto step                  = simStep( 30000, 600, 400, true );
   step.time_first            = 600;
   step.w2t_first             = omegaSquared( 30000 ) * ( 600 - 50 );
   auto flagless              = step;
   flagless.acceleration_flag = false;

   const auto ramped = writtenRows( { step }, false );
   const auto rows   = writtenRows( { flagless }, false );
   ASSERT_EQ( 611, rows.size() );
   ASSERT_EQ( ramped.size(), rows.size() );
   // first_acceleration() finds the 75 s ramp from the first scan
   EXPECT_EQ( 0.0, rows[0].raw_speed );
   EXPECT_NEAR( 400.0, rows[1].raw_speed, 0.01 );
   for ( int ii = 0; ii < rows.size(); ii++ )
   {
      EXPECT_EQ( ramped[ii].raw_speed, rows[ii].raw_speed ) << ii;
      EXPECT_EQ( ramped[ii].omega2t, rows[ii].omega2t ) << ii;
   }
}
