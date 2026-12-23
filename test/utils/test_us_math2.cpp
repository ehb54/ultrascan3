// test_us_math2_unit.cpp - Unit tests for US_Math2 class
#include "qt_test_base.h"
#include "us_constants.h"
#include "us_dataIO.h"
#include "us_math2.h"
#include "us_solution.h"
#include <QRandomGenerator>
#include <QString>
#include <QTime>
#include <QVector>
#include <atomic>
#include <cmath>
#include <limits>
#include <random>
#include <set>

using namespace qt_matchers;

class TestUSMath2Unit : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         setupTestData();
      }


      void setupTestData()
      {
         // Set up test data arrays
         for ( int i = 0; i < 10; i++ )
         {
            testX.append( i * 1.0 );
            testY.append( i * 2.0 + 1.0 ); // y = 2x + 1
         }

         testXPtr = testX.data();
         testYPtr = testY.data();
      }

      QVector<double>         testX;
      QVector<double>         testY;
      double*                 testXPtr;
      double*                 testYPtr;

      static constexpr double TOLERANCE = 1e-6;
};

// ============================================================================
// RANDOM NUMBER GENERATION TESTS
// ============================================================================

// The generator and the cached Box-Muller deviate are process-wide, so every test that draws
// numbers seeds first; otherwise its samples would depend on which tests ran before it.

TEST_F( TestUSMath2Unit, RanfInRange )
{
   US_Math2::randomize( 20261114u );
   for ( int i = 0; i < 10000; i++ )
   {
      const double result = US_Math2::ranf();
      ASSERT_GE( result, 0.0 ) << "draw " << i;
      ASSERT_LT( result, 1.0 ) << "draw " << i;
   }
}

TEST_F( TestUSMath2Unit, RanfRepeatsItsSequenceForTheSameSeed )
{
   US_Math2::randomize( 20261114u );
   QVector<double> first;
   for ( int i = 0; i < 50; i++ )
   {
      first << US_Math2::ranf();
   }
   EXPECT_EQ( 50u, std::set<double>( first.begin(), first.end() ).size() );

   US_Math2::randomize( 20261114u );
   for ( int i = 0; i < 50; i++ )
   {
      EXPECT_DOUBLE_EQ( first[i], US_Math2::ranf() ) << "draw " << i;
   }
}

TEST_F( TestUSMath2Unit, BoxMullerMatchesTheRequestedMeanAndDeviation )
{
   for ( const auto& requested : { qMakePair( 0.0, 1.0 ), qMakePair( 5.0, 2.0 ) } )
   {
      SCOPED_TRACE( requested.first );
      US_Math2::randomize( 20261114u );
      const int count = 20000;
      double    sum   = 0.0;
      double    sumsq = 0.0;
      for ( int i = 0; i < count; i++ )
      {
         const double value = US_Math2::box_muller( requested.first, requested.second );
         sum += value;
         sumsq += value * value;
      }
      const double mean = sum / count;
      const double sd   = sqrt( sumsq / count - mean * mean );
      // About five standard errors for this sample size.
      EXPECT_NEAR( mean, requested.first, 5.0 * requested.second / sqrt( double( count ) ) );
      EXPECT_NEAR( sd, requested.second, 5.0 * requested.second / sqrt( 2.0 * count ) );
   }
}

TEST_F(TestUSMath2Unit, BoxMullerZeroStdDev) {
// Test box_muller with zero standard deviation
US_Math2::randomize( 20261114u );
double mean = 3.0;
double result = US_Math2::box_muller(mean, 0.0);
EXPECT_DOUBLE_EQ(result, mean) << "Box-Muller with std=0 should return mean";
}

TEST_F( TestUSMath2Unit, BoxMullerReseedDiscardsCachedDeviate )
{
   // After reseeding, the sequence must not depend on how many deviates
   //  were drawn before (an odd count leaves the second deviate of a pair)
   US_Math2::randomize( 4711u );
   QVector<double> fresh;
   for ( int i = 0; i < 4; i++ )
   {
      fresh << US_Math2::box_muller( 0.0, 1.0 );
   }

   for ( int drawn = 1; drawn <= 3; drawn++ )
   {
      US_Math2::randomize( 1234u );
      for ( int i = 0; i < drawn; i++ )
      {
         US_Math2::box_muller( 0.0, 1.0 );
      }

      US_Math2::randomize( 4711u );
      for ( int i = 0; i < 4; i++ )
      {
         EXPECT_DOUBLE_EQ( US_Math2::box_muller( 0.0, 1.0 ), fresh[i] )
            << "deviate " << i << " after " << drawn << " earlier draws";
      }
   }
}

// ============================================================================
// LINE FITTING TESTS
// ============================================================================

TEST_F(TestUSMath2Unit, LinefitPerfectLine) {
// Test linefit with perfect linear data y = 2x + 1
double slope, intercept, sigma, correlation;

double average = US_Math2::linefit(&testXPtr, &testYPtr, &slope, &intercept,
                                   &sigma, &correlation, 10);

EXPECT_NEAR(slope, 2.0, TOLERANCE) << "Should detect correct slope";
EXPECT_NEAR(intercept, 1.0, TOLERANCE) << "Should detect correct intercept";
EXPECT_NEAR(correlation, 1.0, TOLERANCE) << "Perfect line should have correlation = 1";
EXPECT_GT(average, 0.0) << "Average should be positive";
}

TEST_F(TestUSMath2Unit, LinefitSinglePoint) {
// Test linefit with single point
double x = 5.0, y = 10.0;
double* xPtr = &x;
double* yPtr = &y;
double slope, intercept, sigma, correlation;

double average = US_Math2::linefit(&xPtr, &yPtr, &slope, &intercept,
                                   &sigma, &correlation, 1);

EXPECT_DOUBLE_EQ(average, y) << "Average of single point should be the point value";
EXPECT_DOUBLE_EQ(sigma, 0.0) << "Single point should have zero sigma";
}

TEST_F(TestUSMath2Unit, LinefitTwoPoints) {
// Test linefit with exactly two points
QVector<double> x2 = {1.0, 3.0};
QVector<double> y2 = {2.0, 6.0}; // y = 2x
double* x2Ptr = x2.data();
double* y2Ptr = y2.data();
double slope, intercept, sigma, correlation;

double average = US_Math2::linefit(&x2Ptr, &y2Ptr, &slope, &intercept,
                                   &sigma, &correlation, 2);

EXPECT_NEAR(slope, 2.0, TOLERANCE) << "Two points should give correct slope";
EXPECT_NEAR(intercept, 0.0, TOLERANCE) << "Two points should give correct intercept";
EXPECT_DOUBLE_EQ(average, 4.0) << "Average should be (2+6)/2 = 4";
}

TEST_F( TestUSMath2Unit, LinefitWithNoPointsReturnsNaN )
{
   // Every statistic divides by the point count; no element is read.
   double slope = 0.0, intercept = 0.0, sigma = 0.0, correlation = 0.0;
   double average = US_Math2::linefit( &testXPtr, &testYPtr, &slope, &intercept, &sigma, &correlation, 0 );
   EXPECT_TRUE( std::isnan( average ) );
   EXPECT_TRUE( std::isnan( slope ) );
   EXPECT_TRUE( std::isnan( intercept ) );
   EXPECT_TRUE( std::isnan( sigma ) );
   EXPECT_TRUE( std::isnan( correlation ) );
}

TEST_F(TestUSMath2Unit, LinefitHorizontalLine) {
// Test linefit with horizontal line (zero slope)
QVector<double> xh = {1.0, 2.0, 3.0, 4.0, 5.0};
QVector<double> yh = {5.0, 5.0, 5.0, 5.0, 5.0}; // y = 5 (horizontal)
double* xhPtr = xh.data();
double* yhPtr = yh.data();
double slope, intercept, sigma, correlation;

double average = US_Math2::linefit(&xhPtr, &yhPtr, &slope, &intercept,
                                   &sigma, &correlation, 5);

EXPECT_NEAR(slope, 0.0, TOLERANCE) << "Horizontal line should have zero slope";
EXPECT_NEAR(intercept, 5.0, TOLERANCE) << "Horizontal line should have intercept = y value";
EXPECT_DOUBLE_EQ(average, 5.0) << "Average should be the constant y value";
EXPECT_DOUBLE_EQ(sigma, 0.0) << "Perfect horizontal line should have zero sigma";
}

TEST_F(TestUSMath2Unit, LinefitVerticalData) {
// Test linefit with identical x values (vertical line scenario)
QVector<double> xv = {2.0, 2.0, 2.0, 2.0};
QVector<double> yv = {1.0, 2.0, 3.0, 4.0};
double* xvPtr = xv.data();
double* yvPtr = yv.data();
double slope, intercept, sigma, correlation;

// A vertical line has no least-squares slope: the fit divides 0 by 0.
const double    average = US_Math2::linefit( &xvPtr, &yvPtr, &slope, &intercept, &sigma, &correlation, 4 );
EXPECT_DOUBLE_EQ( average, 2.5 );
EXPECT_TRUE( std::isnan( slope ) );
EXPECT_TRUE( std::isnan( intercept ) );
EXPECT_TRUE( std::isnan( correlation ) );
EXPECT_DOUBLE_EQ( sigma, std::sqrt( 5.0 ) / 4.0 );
}

// ============================================================================
// INTERSECTION TESTS
// ============================================================================

TEST_F(TestUSMath2Unit, IntersectNonParallelLines) {
// Test intersection of non-parallel lines
double slope1 = 1.0, intercept1 = 0.0; // y = x
double slope2 = -1.0, intercept2 = 2.0; // y = -x + 2
double xisec, yisec;

bool result = US_Math2::intersect(slope1, intercept1, slope2, intercept2,
                                  &xisec, &yisec);

EXPECT_TRUE(result) << "Non-parallel lines should intersect";
EXPECT_NEAR(xisec, 1.0, TOLERANCE) << "Intersection x should be 1.0";
EXPECT_NEAR(yisec, 1.0, TOLERANCE) << "Intersection y should be 1.0";
}

TEST_F(TestUSMath2Unit, IntersectParallelLines) {
// Test intersection of parallel lines
double slope1 = 2.0, intercept1 = 1.0; // y = 2x + 1
double slope2 = 2.0, intercept2 = 3.0; // y = 2x + 3
double xisec, yisec;

bool result = US_Math2::intersect(slope1, intercept1, slope2, intercept2,
                                  &xisec, &yisec);

EXPECT_FALSE(result) << "Parallel lines should not intersect";
}

TEST_F(TestUSMath2Unit, IntersectIdenticalLines) {
// Test intersection of identical lines
double slope1 = 1.0, intercept1 = 2.0; // y = x + 2
double slope2 = 1.0, intercept2 = 2.0; // y = x + 2
double xisec, yisec;

bool result = US_Math2::intersect(slope1, intercept1, slope2, intercept2,
                                  &xisec, &yisec);

EXPECT_FALSE(result) << "Identical lines should be treated as parallel";
}

TEST_F(TestUSMath2Unit, IntersectZeroSlopes) {
// Test intersection with zero slopes (horizontal lines)
double slope1 = 0.0, intercept1 = 3.0; // y = 3
double slope2 = 0.0, intercept2 = 5.0; // y = 5
double xisec, yisec;

bool result = US_Math2::intersect(slope1, intercept1, slope2, intercept2,
                                  &xisec, &yisec);

EXPECT_FALSE(result) << "Two horizontal lines should not intersect";
}

TEST_F(TestUSMath2Unit, IntersectCurveArrays) {
// Test intersection with curve arrays
QVector<double> x1 = {0.0, 1.0, 2.0}; // Points on y = x
QVector<double> y1 = {0.0, 1.0, 2.0};
QVector<double> x2 = {0.0, 1.0, 2.0}; // Points on y = -x + 2
QVector<double> y2 = {2.0, 1.0, 0.0};
double xisec, yisec;

bool result = US_Math2::intersect(x1.data(), y1.data(), 3,
                                  x2.data(), y2.data(), 3,
                                  &xisec, &yisec);

EXPECT_TRUE(result) << "Curve arrays should find intersection";
EXPECT_NEAR(xisec, 1.0, TOLERANCE) << "Array intersection x should be 1.0";
EXPECT_NEAR(yisec, 1.0, TOLERANCE) << "Array intersection y should be 1.0";
}

// ============================================================================
// NEAREST CURVE POINT TESTS
// ============================================================================

TEST_F(TestUSMath2Unit, NearestCurvePointExact) {
// Test nearest curve point with exact match
QVector<double> xs = {1.0, 2.0, 3.0, 4.0, 5.0};
QVector<double> ys = {1.0, 4.0, 9.0, 16.0, 25.0}; // y = x^2
double xgiven = 3.0, ygiven = 9.0;
double xnear, ynear;

int index = US_Math2::nearest_curve_point(xs.data(), ys.data(), 5, false,
                                          xgiven, ygiven, &xnear, &ynear,
                                          nullptr, nullptr);

EXPECT_EQ(index, 2) << "Should find exact point at index 2";
EXPECT_DOUBLE_EQ(xnear, 3.0) << "Nearest x should be 3.0";
EXPECT_DOUBLE_EQ(ynear, 9.0) << "Nearest y should be 9.0";
}

TEST_F(TestUSMath2Unit, NearestCurvePointApproximate) {
// Test nearest curve point with approximate match
QVector<double> xs = {1.0, 2.0, 3.0, 4.0, 5.0};
QVector<double> ys = {1.0, 4.0, 9.0, 16.0, 25.0}; // y = x^2
double xgiven = 2.5, ygiven = 6.0;
double xnear, ynear;

int index = US_Math2::nearest_curve_point(xs.data(), ys.data(), 5, false,
                                          xgiven, ygiven, &xnear, &ynear,
                                          nullptr, nullptr);

// Normalized by the curve's x and y ranges (4 and 24), (2,4) is nearer than (3,9).
EXPECT_EQ( index, 1 );
EXPECT_DOUBLE_EQ( xnear, 2.0 );
EXPECT_DOUBLE_EQ( ynear, 4.0 );
}

TEST_F(TestUSMath2Unit, NearestCurvePointInterpolated) {
// Test nearest curve point with interpolation
QVector<double> xs = {1.0, 2.0, 3.0, 4.0, 5.0};
QVector<double> ys = {1.0, 4.0, 9.0, 16.0, 25.0};
double xgiven = 2.5, ygiven = 6.0;
double xnear, ynear;

int index = US_Math2::nearest_curve_point(xs.data(), ys.data(), 5, true,
                                          xgiven, ygiven, &xnear, &ynear,
                                          nullptr, nullptr);

EXPECT_GE(index, 0) << "Should return valid index";
EXPECT_LT(index, 5) << "Index should be within array bounds";
// With interpolation, xnear and ynear may be between curve points
EXPECT_GE(xnear, 1.0) << "Interpolated x should be within curve range";
EXPECT_LE(xnear, 5.0) << "Interpolated x should be within curve range";
}

TEST_F(TestUSMath2Unit, NearestCurvePointSinglePoint) {
// Test nearest curve point with single point
double xs = 3.0, ys = 7.0;
double xgiven = 2.0, ygiven = 5.0;
double xnear, ynear;

int index = US_Math2::nearest_curve_point(&xs, &ys, 1, false,
                                          xgiven, ygiven, &xnear, &ynear,
                                          nullptr, nullptr);

EXPECT_EQ(index, 0) << "Single point should return index 0";
EXPECT_DOUBLE_EQ(xnear, 3.0) << "Should return the single point x";
EXPECT_DOUBLE_EQ(ynear, 7.0) << "Should return the single point y";
}

TEST_F(TestUSMath2Unit, NearestCurvePointWithZValues) {
// Test nearest curve point with additional z values
QVector<double> xs = {1.0, 2.0, 3.0};
QVector<double> ys = {1.0, 4.0, 9.0};
QVector<double> zs = {10.0, 20.0, 30.0};
double xgiven = 2.0, ygiven = 4.0;
double xnear, ynear, znear;

int index = US_Math2::nearest_curve_point(xs.data(), ys.data(), 3, false,
                                          xgiven, ygiven, &xnear, &ynear,
                                          zs.data(), &znear);

EXPECT_EQ(index, 1) << "Should find exact point at index 1";
EXPECT_DOUBLE_EQ(znear, 20.0) << "Should return corresponding z value";
}

// ============================================================================
// NORMAL DISTRIBUTION TESTS
// ============================================================================

TEST_F(TestUSMath2Unit, NormalDistributionAtMean) {
// Test normal distribution at mean (maximum point)
double result = US_Math2::normal_distribution(1.0, 0.0, 0.0);
double expected = 1.0 / sqrt(2.0 * M_PI); // 1/(sigma*sqrt(2*pi))

EXPECT_NEAR(result, expected, TOLERANCE) << "Normal distribution at mean should be maximum";
}

TEST_F(TestUSMath2Unit, NormalDistributionSymmetry) {
// Test normal distribution symmetry around mean
double sigma = 2.0, mean = 5.0;
double left = US_Math2::normal_distribution(sigma, mean, mean - 1.0);
double right = US_Math2::normal_distribution(sigma, mean, mean + 1.0);

EXPECT_NEAR(left, right, TOLERANCE) << "Normal distribution should be symmetric around mean";
}

TEST_F( TestUSMath2Unit, NormalDistributionWithZeroSigmaIsNaN )
{
   // The density divides by sigma, so a zero sigma gives NaN at and away from the mean.
   EXPECT_TRUE( std::isnan( US_Math2::normal_distribution( 0.0, 0.0, 0.0 ) ) );
   EXPECT_TRUE( std::isnan( US_Math2::normal_distribution( 0.0, 1.0, 2.0 ) ) );
}

TEST_F(TestUSMath2Unit, NormalDistributionLargeSigma) {
// Test normal distribution with large sigma
double result = US_Math2::normal_distribution(100.0, 0.0, 0.0);
double expected = 1.0 / (100.0 * sqrt(2.0 * M_PI));

EXPECT_NEAR(result, expected, TOLERANCE) << "Large sigma should give small peak value";
}

// ============================================================================
// RANDOMIZATION TESTS
// ============================================================================

// The clock-derived seed itself is unpredictable (and may be any value, including 0), but
// it must be the seed actually used: a generator seeded with it yields the same values.
void expectSeedReproducesSequence( uint seed )
{
   QRandomGenerator reference( seed );
   const double     first  = reference.generateDouble();
   const double     second = reference.generateDouble();
   EXPECT_EQ( first, US_Math2::ranf() );
   EXPECT_EQ( second, US_Math2::ranf() );
}

TEST_F(TestUSMath2Unit, RandomizeReturnsSeed) {
   expectSeedReproducesSequence( US_Math2::randomize() );
}

TEST_F(TestUSMath2Unit, RandomizeWithSeed) {
// Test randomize with specific seed
uint inputSeed = 12345;
uint returnedSeed = US_Math2::randomize(inputSeed);
EXPECT_EQ(returnedSeed, inputSeed) << "randomize(seed) should return the input seed";
}

TEST_F(TestUSMath2Unit, RandomizeWithZeroSeed) {
   // A zero seed asks for a clock-derived seed.
   expectSeedReproducesSequence( US_Math2::randomize( 0 ) );
}

TEST_F(TestUSMath2Unit, RandomizeConsistentSequence) {
// Test that same seed produces same initial random values
uint seed = 54321;

US_Math2::randomize(seed);
double first1 = US_Math2::ranf();
double second1 = US_Math2::ranf();

US_Math2::randomize(seed);
double first2 = US_Math2::ranf();
double second2 = US_Math2::ranf();

EXPECT_DOUBLE_EQ(first1, first2) << "Same seed should produce same sequence";
EXPECT_DOUBLE_EQ(second1, second2) << "Same seed should produce same sequence";
}

// ============================================================================
// GAUSSIAN SMOOTHING TESTS
// ============================================================================
TEST_F(TestUSMath2Unit, GaussianSmoothingMinimumWorkingSize) {
// Test with minimum size that should definitely work (5 points)
QVector<double> data = {1.0, 2.0, 3.0, 4.0, 5.0};
QVector<double> original = data;

US_Math2::gaussian_smoothing(data, 2);

EXPECT_EQ(data.size(), original.size()) << "Should preserve array size";

// Verify all values are finite
for (int i = 0; i < data.size(); i++) {
EXPECT_TRUE(std::isfinite(data[i])) << "Smoothed value should be finite at index " << i;
}
}

// ============================================================================
// NORM VALUE TESTS
// ============================================================================

TEST_F(TestUSMath2Unit, NormValueArray) {
// Test norm value calculation for array
double data[] = {3.0, 4.0, 0.0}; // Should give norm = 5.0
double result = US_Math2::norm_value(data, 3);

EXPECT_NEAR(result, 5.0, TOLERANCE) << "Norm of [3,4,0] should be 5";
}

TEST_F(TestUSMath2Unit, NormValueSingleElement) {
// Test norm value with single element
double data[] = {7.0};
double result = US_Math2::norm_value(data, 1);

EXPECT_DOUBLE_EQ(result, 7.0) << "Norm of single element should be absolute value";
}

TEST_F(TestUSMath2Unit, NormValueZeroArray) {
// Test norm value with zero array
double data[] = {0.0, 0.0, 0.0};
double result = US_Math2::norm_value(data, 3);

EXPECT_DOUBLE_EQ(result, 0.0) << "Norm of zero array should be 0";
}

TEST_F(TestUSMath2Unit, NormValueVector) {
// Test norm value with QVector
QVector<double> data = {1.0, 2.0, 2.0}; // Should give norm = 3.0
double result = US_Math2::norm_value(&data);

EXPECT_NEAR(result, 3.0, TOLERANCE) << "Norm of [1,2,2] should be 3";
}

TEST_F(TestUSMath2Unit, NormValueEmptyVector) {
// Test norm value with empty vector
QVector<double> data;
double result = US_Math2::norm_value(&data);

EXPECT_DOUBLE_EQ(result, 0.0) << "Norm of empty vector should be 0";
}

TEST_F(TestUSMath2Unit, NormValueNegativeValues) {
// Test norm value with negative values
double data[] = {-3.0, -4.0, 0.0}; // Should give norm = 5.0 (same as positive)
double result = US_Math2::norm_value(data, 3);

EXPECT_NEAR(result, 5.0, TOLERANCE) << "Norm should handle negative values correctly";
}

// ============================================================================
// BEST GRID REPS TESTS
// ============================================================================

TEST_F(TestUSMath2Unit, BestGridRepsValid) {
// Test best_grid_reps with valid input
int ngrid_s = 100;
int ngrid_k = 80;

int reps = US_Math2::best_grid_reps(ngrid_s, ngrid_k);

EXPECT_GT(reps, 0) << "Grid repetitions should be positive";
EXPECT_EQ(ngrid_s % reps, 0) << "Final s grid should be divisible by reps";
EXPECT_EQ(ngrid_k % reps, 0) << "Final k grid should be divisible by reps";
}

TEST_F(TestUSMath2Unit, BestGridRepsMinimumValues) {
// Test best_grid_reps with minimum values
int ngrid_s = 5;  // Below minimum
int ngrid_k = 5;  // Below minimum

int reps = US_Math2::best_grid_reps(ngrid_s, ngrid_k);

EXPECT_GE(ngrid_s, 10) << "Grid s should be adjusted to minimum";
EXPECT_GE(ngrid_k, 10) << "Grid k should be adjusted to minimum";
EXPECT_GT(reps, 0) << "Should return valid repetitions";
}

TEST_F(TestUSMath2Unit, BestGridRepsMaximumValues) {
// Test best_grid_reps with maximum values
int ngrid_s = 3000; // Above maximum
int ngrid_k = 3000; // Above maximum

int reps = US_Math2::best_grid_reps(ngrid_s, ngrid_k);

EXPECT_LE(ngrid_s, 2100) << "Grid s should be adjusted to maximum";
EXPECT_LE(ngrid_k, 2100) << "Grid k should be adjusted to maximum";
EXPECT_GT(reps, 0) << "Should return valid repetitions";
}

TEST_F(TestUSMath2Unit, BestGridRepsPrimeNumbers) {
// Test best_grid_reps with prime numbers (challenging for finding common factors)
int ngrid_s = 101; // Prime number
int ngrid_k = 103; // Prime number

int reps = US_Math2::best_grid_reps(ngrid_s, ngrid_k);

EXPECT_GT(reps, 0) << "Should handle prime numbers gracefully";
EXPECT_EQ(ngrid_s % reps, 0) << "Final s grid should be divisible by reps";
EXPECT_EQ(ngrid_k % reps, 0) << "Final k grid should be divisible by reps";
}

TEST_F(TestUSMath2Unit, BestGridRepsEqualValues) {
// Test best_grid_reps with equal input values
int ngrid_s = 120;
int ngrid_k = 120;

int reps = US_Math2::best_grid_reps(ngrid_s, ngrid_k);

EXPECT_GT(reps, 0) << "Should return valid repetitions for equal values";
EXPECT_EQ(ngrid_s % reps, 0) << "Final s grid should be divisible by reps";
EXPECT_EQ(ngrid_k % reps, 0) << "Final k grid should be divisible by reps";
}

// ============================================================================
// NNLS TESTS
// ============================================================================

TEST_F( TestUSMath2Unit, NnlsTiedCoefficientsReturnExactSolution )
{
   // Two passive coefficients reach zero in the same step (a tie), which
   // runs the round-off branch that moves more coefficients to set Z
   double amat[12] = { 1.0, 0.0, 0.0, 0.0, // Column-major 4 x 3
                       0.0, 1.0, 0.0, 0.0, 0.25, 0.25, 0.125, 0.0 };
   double bvec[4]  = { 1.0, 1.0, 1.0, 0.0 };
   double xvec[3]  = { -1.0, -1.0, -1.0 };
   double rnorm    = -1.0;

   int    ret = US_Math2::nnls( amat, 4, 4, 3, bvec, xvec, &rnorm );

   EXPECT_EQ( ret, 0 );
   EXPECT_NEAR( xvec[0], 0.0, 1e-12 );
   EXPECT_NEAR( xvec[1], 0.0, 1e-12 );
   EXPECT_NEAR( xvec[2], 40.0 / 9.0, 1e-12 );
   EXPECT_NEAR( rnorm, sqrt( 2.0 ) / 3.0, 1e-12 );
}

TEST_F( TestUSMath2Unit, NnlsSatisfiesKuhnTuckerConditions )
{
   // Random over- and underdetermined problems:  x >= 0, zero gradient
   // for positive x, non-positive dual A^T (b - A x) for zero x
   std::mt19937                           gen( 20260928 );
   std::uniform_real_distribution<double> uni( -1.0, 1.0 );

   for ( int trial = 0; trial < 300; trial++ )
   {
      int             mrows = 2 + trial % 11;
      int             ncols = 1 + ( trial / 11 ) % 10;
      QVector<double> amat( mrows * ncols );
      QVector<double> bvec( mrows );
      for ( double& val : amat )
      {
         val = uni( gen );
      }
      for ( double& val : bvec )
      {
         val = uni( gen );
      }
      QVector<double> awork = amat; // nnls overwrites A and b
      QVector<double> bwork = bvec;
      QVector<double> xvec( ncols, -1.0 );
      double          rnorm = -1.0;

      ASSERT_EQ( US_Math2::nnls( awork.data(), mrows, mrows, ncols, bwork.data(), xvec.data(), &rnorm ), 0 ) << "trial " << trial;

      QVector<double> resid = bvec; // b - A x
      for ( int jj = 0; jj < ncols; jj++ )
      {
         for ( int ii = 0; ii < mrows; ii++ )
         {
            resid[ii] -= amat[jj * mrows + ii] * xvec[jj];
         }
      }

      double rsumsq = 0.0;
      for ( const double val : resid )
      {
         rsumsq += val * val;
      }
      EXPECT_NEAR( rnorm, sqrt( rsumsq ), 1e-10 ) << "trial " << trial;

      for ( int jj = 0; jj < ncols; jj++ )
      {
         double dual = 0.0;
         for ( int ii = 0; ii < mrows; ii++ )
         {
            dual += amat[jj * mrows + ii] * resid[ii];
         }

         EXPECT_GE( xvec[jj], 0.0 ) << "trial " << trial << " col " << jj;
         if ( xvec[jj] > 0.0 )
         {
            EXPECT_NEAR( dual, 0.0, 1e-9 ) << "trial " << trial << " col " << jj;
         }
         else
         {
            EXPECT_LE( dual, 1e-9 ) << "trial " << trial << " col " << jj;
         }
      }
   }
}

TEST_F( TestUSMath2Unit, NnlsAbortFlagStopsWithFeasibleSolution )
{
   // A raised abort flag stops nnls at the next outer iteration (return 3)
   // with x >= 0 and the residual norm of that x
   double            amat[12] = { 1.0, 0.0, 0.0, 0.0, // Column-major 4 x 3
                                  0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0 };
   double            bvec[4]  = { 1.0, 2.0, 3.0, 4.0 };
   double            xvec[3]  = { -1.0, -1.0, -1.0 };
   double            rnorm    = -1.0;
   std::atomic<bool> abort_flag{ true };

   int               ret = US_Math2::nnls( amat, 4, 4, 3, bvec, xvec, &rnorm, NULL, NULL, NULL, 0, &abort_flag );

   EXPECT_EQ( ret, 3 );
   for ( int jj = 0; jj < 3; jj++ )
   {
      EXPECT_EQ( xvec[jj], 0.0 );
   }
   EXPECT_NEAR( rnorm, sqrt( 30.0 ), 1e-12 );

   // A lowered flag does not change the result
   double amat2[12] = { 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0 };
   double bvec2[4]  = { 1.0, 2.0, 3.0, 4.0 };
   abort_flag       = false;

   ret = US_Math2::nnls( amat2, 4, 4, 3, bvec2, xvec, &rnorm, NULL, NULL, NULL, 0, &abort_flag );

   EXPECT_EQ( ret, 0 );
   EXPECT_NEAR( xvec[0], 1.0, 1e-12 );
   EXPECT_NEAR( xvec[1], 2.0, 1e-12 );
   EXPECT_NEAR( xvec[2], 3.0, 1e-12 );
   EXPECT_NEAR( rnorm, 4.0, 1e-12 );
}

TEST_F( TestUSMath2Unit, NnlsIterationLimitReturnsLastFeasibleSolution )
{
   // Stopped by the iteration limit (return 1), nnls must return a
   // feasible x and the residual norm of that x
   std::mt19937                           gen( 20260930 );
   std::uniform_real_distribution<double> uni( -1.0, 1.0 );
   const int                              mrows  = 40;
   const int                              ncols  = 15;
   int                                    nlimit = 0;

   for ( int trial = 0; trial < 50; trial++ )
   {
      QVector<double> amat( mrows * ncols );
      QVector<double> bvec( mrows );
      for ( double& val : amat )
      {
         val = uni( gen );
      }
      for ( double& val : bvec )
      {
         val = uni( gen );
      }

      QVector<double> awork = amat; // nnls overwrites A and b
      QVector<double> bwork = bvec;
      QVector<double> xopt( ncols );
      double          ropt = 0.0;
      ASSERT_EQ( US_Math2::nnls( awork.data(), mrows, mrows, ncols, bwork.data(), xopt.data(), &ropt ), 0 );

      for ( int itmax = 1; itmax <= 3 * ncols; itmax++ )
      {
         awork = amat;
         bwork = bvec;
         QVector<double> xvec( ncols, -1.0 );
         double          rnorm = -1.0;
         int ret = US_Math2::nnls( awork.data(), mrows, mrows, ncols, bwork.data(), xvec.data(), &rnorm, NULL, NULL, NULL, itmax );
         ASSERT_TRUE( ret == 0 || ret == 1 ) << "trial " << trial;

         QVector<double> resid = bvec; // b - A x
         for ( int jj = 0; jj < ncols; jj++ )
         {
            EXPECT_GE( xvec[jj], 0.0 ) << "trial " << trial << " itmax " << itmax;
            for ( int ii = 0; ii < mrows; ii++ )
            {
               resid[ii] -= amat[jj * mrows + ii] * xvec[jj];
            }
         }

         double rsumsq = 0.0;
         for ( double val : resid )
         {
            rsumsq += val * val;
         }
         EXPECT_NEAR( rnorm, sqrt( rsumsq ), 1e-12 ) << "trial " << trial << " itmax " << itmax;

         if ( ret == 0 )
         { // Limit not reached:  the optimum
            EXPECT_NEAR( rnorm, ropt, 1e-12 ) << "trial " << trial;
            break;
         }

         EXPECT_GE( rnorm, ropt - 1e-12 ) << "trial " << trial << " itmax " << itmax;
         nlimit++;
      }
   }

   EXPECT_GT( nlimit, 0 );
}

// Residual b - A x (in double) of a float problem and its solution
static QVector<double> float_residual( const QVector<float>& amat, const QVector<float>& bvec, const QVector<float>& xvec )
{
   const int       mrows = bvec.size();
   QVector<double> resid( mrows );
   for ( int ii = 0; ii < mrows; ii++ )
   {
      resid[ii] = bvec[ii];
   }
   for ( int jj = 0; jj < xvec.size(); jj++ )
   {
      for ( int ii = 0; ii < mrows; ii++ )
      {
         resid[ii] -= (double) amat[jj * mrows + ii] * xvec[jj];
      }
   }
   return resid;
}

TEST_F( TestUSMath2Unit, NnlsFloatSatisfiesKuhnTuckerConditions )
{
   // The float NNLS on random problems:  x >= 0, a zero gradient for
   //  positive x and a non-positive dual for zero x (at float precision),
   //  and the optimum of the double NNLS on the same (float) values
   std::mt19937                           gen( 20261124 );
   std::uniform_real_distribution<double> uni( -1.0, 1.0 );

   for ( int trial = 0; trial < 300; trial++ )
   {
      int            mrows = 2 + trial % 11;
      int            ncols = 1 + ( trial / 11 ) % 10;
      QVector<float> amat( mrows * ncols );
      QVector<float> bvec( mrows );
      for ( float& val : amat )
      {
         val = (float) uni( gen );
      }
      for ( float& val : bvec )
      {
         val = (float) uni( gen );
      }
      QVector<float> awork = amat; // nnls overwrites A and b
      QVector<float> bwork = bvec;
      QVector<float> xvec( ncols, -1.0f );
      double         rnorm = -1.0;

      ASSERT_EQ( US_Math2::nnls( awork.data(), mrows, mrows, ncols, bwork.data(), xvec.data(), &rnorm ), 0 ) << "trial " << trial;

      const QVector<double> resid  = float_residual( amat, bvec, xvec );
      double                rsumsq = 0.0;
      for ( const double val : resid )
      {
         rsumsq += val * val;
      }
      EXPECT_NEAR( rnorm, sqrt( rsumsq ), 1e-5 ) << "trial " << trial;

      for ( int jj = 0; jj < ncols; jj++ )
      {
         double dual = 0.0;
         for ( int ii = 0; ii < mrows; ii++ )
         {
            dual += amat[jj * mrows + ii] * resid[ii];
         }

         EXPECT_GE( xvec[jj], 0.0f ) << "trial " << trial << " col " << jj;
         if ( xvec[jj] > 0.0f )
         {
            EXPECT_NEAR( dual, 0.0, 1e-4 ) << "trial " << trial << " col " << jj;
         }
         else
         {
            EXPECT_LE( dual, 1e-4 ) << "trial " << trial << " col " << jj;
         }
      }

      // The double NNLS of the same values:  the same optimum
      QVector<double> adbl( amat.size() ), bdbl( mrows ), xdbl( ncols );
      for ( int ii = 0; ii < amat.size(); ii++ )
      {
         adbl[ii] = amat[ii];
      }
      for ( int ii = 0; ii < mrows; ii++ )
      {
         bdbl[ii] = bvec[ii];
      }
      double rdbl = 0.0;
      ASSERT_EQ( US_Math2::nnls( adbl.data(), mrows, mrows, ncols, bdbl.data(), xdbl.data(), &rdbl ), 0 );
      EXPECT_NEAR( rnorm, rdbl, 1e-5 * ( 1.0 + rdbl ) ) << "trial " << trial;
   }
}

TEST_F( TestUSMath2Unit, NnlsFloatFitsNearlyCollinearColumns )
{
   // Columns as in a 2DSA:  sigmoid boundaries of finely spaced positions
   //  and widths, nearly collinear.  The float NNLS reaches the fit of the
   //  double NNLS (the solutions may differ in which near-equal columns
   //  they use) without hitting the iteration limit.
   const int                        mrows = 600;
   const int                        ncols = 60;
   std::mt19937                     gen( 20261125 );
   std::normal_distribution<double> noise( 0.0, 0.002 );
   QVector<double>                  amat( mrows * ncols );

   for ( int jj = 0; jj < ncols; jj++ )
   {
      const double center = 0.2 + 0.6 * ( jj % 20 ) / 19.0;
      const double width  = 0.01 + 0.004 * ( jj / 20 );
      for ( int ii = 0; ii < mrows; ii++ )
      {
         const double rr       = (double) ii / ( mrows - 1 );
         amat[jj * mrows + ii] = 0.5 * erfc( ( center - rr ) / width );
      }
   }

   QVector<double> bvec( mrows, 0.0 );
   const int       truth[3] = { 5, 27, 48 };
   const double    conc[3]  = { 0.3, 0.5, 0.2 };
   for ( int kk = 0; kk < 3; kk++ )
   {
      for ( int ii = 0; ii < mrows; ii++ )
      {
         bvec[ii] += conc[kk] * amat[truth[kk] * mrows + ii];
      }
   }
   for ( double& val : bvec )
   {
      val += noise( gen );
   }

   // Both solvers on the float values of A and b
   QVector<float>  afl( amat.size() ), bfl( mrows ), xfl( ncols );
   QVector<double> adbl( amat.size() ), bdbl( mrows ), xdbl( ncols );
   for ( int ii = 0; ii < amat.size(); ii++ )
   {
      afl[ii]  = (float) amat[ii];
      adbl[ii] = afl[ii];
   }
   for ( int ii = 0; ii < mrows; ii++ )
   {
      bfl[ii]  = (float) bvec[ii];
      bdbl[ii] = bfl[ii];
   }
   const QVector<float> asave = afl;
   const QVector<float> bsave = bfl;
   double               rfl   = 0.0;
   double               rdbl  = 0.0;

   ASSERT_EQ( US_Math2::nnls( afl.data(), mrows, mrows, ncols, bfl.data(), xfl.data(), &rfl ), 0 );
   ASSERT_EQ( US_Math2::nnls( adbl.data(), mrows, mrows, ncols, bdbl.data(), xdbl.data(), &rdbl ), 0 );

   const QVector<double> resid  = float_residual( asave, bsave, xfl );
   double                rsumsq = 0.0;
   double                total  = 0.0;
   for ( const double val : resid )
   {
      rsumsq += val * val;
   }
   for ( int jj = 0; jj < ncols; jj++ )
   {
      EXPECT_GE( xfl[jj], 0.0f ) << "col " << jj;
      total += xfl[jj];
   }

   EXPECT_NEAR( rfl, sqrt( rsumsq ), 1e-4 * rdbl );
   EXPECT_LE( sqrt( rsumsq ), rdbl * ( 1.0 + 1e-4 ) );
   EXPECT_NEAR( total, 1.0, 0.02 ); // The concentrations sum up as in the data
}

TEST_F( TestUSMath2Unit, NnlsFloatAbortFlagStopsWithFeasibleSolution )
{
   // As the double NNLS:  a raised abort flag returns 3 with x = 0
   float             amat[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
   float             bvec[4]  = { 1, 2, 3, 4 };
   float             xvec[3]  = { -1, -1, -1 };
   double            rnorm    = -1.0;
   std::atomic<bool> abort_flag{ true };

   EXPECT_EQ( US_Math2::nnls( amat, 4, 4, 3, bvec, xvec, &rnorm, NULL, NULL, NULL, 0, &abort_flag ), 3 );
   for ( int jj = 0; jj < 3; jj++ )
   {
      EXPECT_EQ( xvec[jj], 0.0f );
   }
   EXPECT_NEAR( rnorm, sqrt( 30.0 ), 1e-6 );
}

// ============================================================================
// WATER PROPERTIES TESTS
// ============================================================================

TEST_F( TestUSMath2Unit, WaterPropertiesMatchesDataCorrectionAcrossTemperatures )
{
   for ( const double temp : { 4.0, 20.0, 25.0, 37.0 } )
   {
      SCOPED_TRACE( temp );
      double density   = -1.0;
      double viscosity = -1.0;
      US_Math2::water_properties( temp, density, viscosity );

      US_Math2::SolutionData sol{};
      sol.density   = DENS_20W;
      sol.viscosity = VISC_20W;
      sol.vbar      = TYPICAL_VBAR;
      sol.vbar20    = TYPICAL_VBAR;
      sol.manual    = false;
      US_Math2::data_correction( temp, sol );

      EXPECT_DOUBLE_EQ( density, sol.density_wt );
      EXPECT_DOUBLE_EQ( viscosity, sol.viscosity_wt );
   }
}

TEST_F( TestUSMath2Unit, WaterPropertiesAt20CMatchesConstants )
{
   double density   = 0.0;
   double viscosity = 0.0;
   US_Math2::water_properties( 20.0, density, viscosity );

   EXPECT_NEAR( density, DENS_20W, 1e-4 );
   EXPECT_NEAR( viscosity, VISC_20W, 1e-4 );
}

#ifndef OLD_WATER_MODEL
TEST_F( TestUSMath2Unit, WaterPropertiesMatchesReferenceValues )
{
   struct ReferencePoint
   {
         double temp;
         double density;
         double viscosity;
   };
   const ReferencePoint refs[] = {
      { 4.0, 0.9999807618, 1.5673201388 },
      { 25.0, 0.9970529909, 0.8899967737 },
      { 37.0, 0.9933349999, 0.6913034204 },
   };

   for ( const ReferencePoint& ref : refs )
   {
      SCOPED_TRACE( ref.temp );
      double density   = 0.0;
      double viscosity = 0.0;
      US_Math2::water_properties( ref.temp, density, viscosity );

      EXPECT_NEAR( density, ref.density, 1e-9 );
      EXPECT_NEAR( viscosity, ref.viscosity, 1e-9 );
   }
}
#endif
