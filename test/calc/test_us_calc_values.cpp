//! \file test_us_calc_values.cpp
// Outputs of the US_Calc calculations against reference values that were
// computed outside UltraScan from the defining equations:  coefficients,
// ranges, replicates, composites, integral distributions, smoothing,
// statistics, tolerances, validation and the report items.  The unit
// conversions, the run checks and the other reporter rules are checked in the
// other test_us_calc_* files.

#include <gtest/gtest.h>

#include <QMap>
#include <QVector>
#include <QtMath>
#include <QtNumeric>

#include <cmath>
#include <limits>

#include "us_calc_coefficients.h"
#include "us_calc_composite.h"
#include "us_calc_integral.h"
#include "us_calc_matching.h"
#include "us_calc_range.h"
#include "us_calc_replicate.h"
#include "us_calc_replicate_group.h"
#include "us_calc_report_item.h"
#include "us_calc_report_lookup.h"
#include "us_calc_run_checks.h"
#include "us_calc_smoothing.h"
#include "us_calc_statistics.h"
#include "us_calc_test_print.h"
#include "us_calc_tolerance.h"
#include "us_calc_units.h"
#include "us_calc_validation.h"
#include "us_calc_version.h"
#include "us_constants.h"

using namespace US_Calc;

namespace
{
// NaN fails, unlike EXPECT_NEAR in some floating-point modes.
#define EXPECT_CLOSE( actual, expected )                                                                                           \
   do                                                                                                                              \
   {                                                                                                                               \
      EXPECT_FALSE( qIsNaN( actual ) );                                                                                            \
      EXPECT_NEAR( actual, expected, 1e-10 * std::fabs( expected ) );                                                              \
   } while ( false )

// f/f0 = k, f0 = 0.06 pi eta r, r the radius of a sphere of volume vbar mw / N,
// s = mw ( 1 - vbar rho ) / ( N f ), D = R T / ( N f )
const Component kSolutes[] = {
   { 3.642702733952448e-13, 6.312904152869677e-07, 50000.0, 6.411275931426013e-08, 1.4, 0.72, 0.5 },
   { 5.099783827533426e-13, 8.838065814017547e-07, 50000.0, 4.579482808161438e-08, 1.0, 0.72, 0.5 },
   { 5.911189469635175e-13, 3.737852619608852e-07, 120000.0, 1.0828080871986885e-07, 1.8, 0.68, 0.5 },
};

bool has( const QVector<Diagnostic>& d, Issue issue )
{
   for ( const Diagnostic& x : d )
   {
      if ( x.issue == issue )
      {
         return true;
      }
   }
   return false;
}

Component solute( double s, double f_f0, double vbar, double c )
{
   return Component{ s, 5e-7, 75000.0, 0.0, f_f0, vbar, c };
}
} // namespace

TEST( UsCalcCoefficientValues, EveryPairGivesEveryCoefficient )
{
   using Field                     = double Component::*;
   const Field          pairs[][2] = { { &Component::s, &Component::f_f0 }, { &Component::s, &Component::D },
                                       { &Component::s, &Component::mw },   { &Component::s, &Component::f },
                                       { &Component::mw, &Component::D },   { &Component::mw, &Component::f_f0 },
                                       { &Component::mw, &Component::f },   { &Component::D, &Component::f_f0 },
                                       { &Component::f, &Component::f_f0 } };
   for ( const Component& ref : kSolutes )
   {
      for ( int i = 0; i < 9; ++i )
      {
         SCOPED_TRACE( QString( "pair %1, f/f0 %2" ).arg( i ).arg( ref.f_f0 ).toStdString() );
         Component c;
         c.vbar20               = ref.vbar20;
         c.signal_concentration = ref.signal_concentration;
         c.*pairs[i][0]         = ref.*pairs[i][0];
         c.*pairs[i][1]         = ref.*pairs[i][1];
         ASSERT_TRUE( calc_coefficients( c ) );
         EXPECT_CLOSE( c.s, ref.s );
         EXPECT_CLOSE( c.D, ref.D );
         EXPECT_CLOSE( c.mw, ref.mw );
         EXPECT_CLOSE( c.f, ref.f );
         EXPECT_CLOSE( c.f_f0, ref.f_f0 );
         EXPECT_EQ( c.vbar20, ref.vbar20 );
         EXPECT_EQ( c.signal_concentration, ref.signal_concentration );
      }
   }
}

TEST( UsCalcCoefficientValues, MissingVbarBecomesTypical )
{
   for ( double vbar : { 0.0, -1.0 } )
   {
      Component c;
      c.mw     = 50000.0;
      c.f_f0   = 1.4;
      c.vbar20 = vbar;
      ASSERT_TRUE( calc_coefficients( c ) );
      EXPECT_EQ( c.vbar20, TYPICAL_VBAR );
      EXPECT_CLOSE( c.s, kSolutes[0].s );

      Component rejected; // the vbar is filled in even without a valid pair
      rejected.s      = -5e-13;
      rejected.f_f0   = 1.5;
      rejected.vbar20 = vbar;
      EXPECT_FALSE( calc_coefficients( rejected ) );
      EXPECT_EQ( rejected.vbar20, TYPICAL_VBAR );
   }
}

TEST( UsCalcCoefficientValues, OneCoefficientIsNotAPair )
{
   for ( double Component::*only : { &Component::s, &Component::D, &Component::mw, &Component::f, &Component::f_f0 } )
   {
      Component c;
      c.vbar20 = 0.72;
      c.*only  = kSolutes[0].*only;
      EXPECT_FALSE( calc_coefficients( c ) );
   }
   // No shape is more compact than a sphere.
   for ( double Component::*first : { &Component::D, &Component::f } )
   {
      Component c;
      c.vbar20 = 0.72;
      c.*first = kSolutes[0].*first;
      c.f_f0   = 0.995;
      EXPECT_FALSE( calc_coefficients( c ) );
   }
}

// A stored f more than 10 % from the calculated one is replaced; with no
// concentration given, the old value was the concentration.
TEST( UsCalcCoefficientValues, InconsistentFIsReplaced )
{
   auto with_f = []( double factor, double concentration )
   {
      Component c;
      c.s                    = kSolutes[0].s;
      c.f_f0                 = kSolutes[0].f_f0;
      c.vbar20               = 0.72;
      c.f                    = kSolutes[0].f * factor;
      c.signal_concentration = concentration;
      EXPECT_TRUE( calc_coefficients( c ) );
      return c;
   };
   for ( double kept : { 0.9005, 1.0995 } )
   {
      EXPECT_EQ( with_f( kept, 0.0 ).f, kSolutes[0].f * kept );
      EXPECT_EQ( with_f( kept, 0.0 ).signal_concentration, 0.0 );
   }
   for ( double replaced : { 0.8995, 1.1005 } )
   {
      EXPECT_CLOSE( with_f( replaced, 0.0 ).f, kSolutes[0].f );
      EXPECT_EQ( with_f( replaced, 0.0 ).signal_concentration, kSolutes[0].f * replaced );
      EXPECT_EQ( with_f( replaced, 0.3 ).signal_concentration, 0.3 );
   }
}

// A solute lighter than water floats:  s and the buoyancy are both negative.
TEST( UsCalcCoefficientValues, FloatingSolute )
{
   const Component ref{ -5.495589076640345e-14, 5.566859512146802e-07, 50000.0, 7.270485336369552e-08, 1.4, 1.05, 0.5 };
   for ( double Component::*second : { &Component::f_f0, &Component::D, &Component::mw, &Component::f } )
   {
      Component c;
      c.vbar20  = ref.vbar20;
      c.s       = ref.s;
      c.*second = ref.*second;
      ASSERT_TRUE( calc_coefficients( c ) );
      EXPECT_CLOSE( c.s, ref.s );
      EXPECT_CLOSE( c.D, ref.D );
      EXPECT_CLOSE( c.mw, ref.mw );
      EXPECT_CLOSE( c.f, ref.f );
      EXPECT_CLOSE( c.f_f0, ref.f_f0 );
   }
   Component sinking;
   sinking.vbar20 = ref.vbar20;
   sinking.s      = -ref.s;
   sinking.f_f0   = ref.f_f0;
   EXPECT_FALSE( calc_coefficients( sinking ) );
}

// As the desktop calculation:  f/f0 below 1 is used with s and reported from
// mw and f, though D or f with such an f/f0 is refused.
TEST( UsCalcCoefficientValues, FrictionalRatioBelowOne )
{
   const Component ref{ 5.66642647503714e-13, 9.820073126686164e-07, 50000.0, 4.121534527345294e-08, 0.9, 0.72, 0.5 };
   for ( bool from_s : { true, false } )
   {
      Component c;
      c.vbar20 = ref.vbar20;
      if ( from_s )
      {
         c.s    = ref.s;
         c.f_f0 = ref.f_f0;
      }
      else
      {
         c.mw = ref.mw;
         c.f  = ref.f;
      }
      ASSERT_TRUE( calc_coefficients( c ) );
      EXPECT_CLOSE( c.s, ref.s );
      EXPECT_CLOSE( c.D, ref.D );
      EXPECT_CLOSE( c.mw, ref.mw );
      EXPECT_CLOSE( c.f_f0, ref.f_f0 );
   }
}

// With mw, D and f/f0 all given, D is kept and f/f0 is recalculated.
TEST( UsCalcCoefficientValues, DiffusionWinsOverFrictionalRatio )
{
   Component c;
   c.vbar20 = 0.72;
   c.mw     = 50000.0;
   c.D      = 6.0e-7;
   c.f_f0   = 1.8;
   ASSERT_TRUE( calc_coefficients( c ) );
   EXPECT_EQ( c.D, 6.0e-7 );
   EXPECT_CLOSE( c.s, 3.4621492540448967e-13 );
   EXPECT_CLOSE( c.f, 6.745628408782115e-08 );
   EXPECT_CLOSE( c.f_f0, 1.4730109690029247 );
}

TEST( UsCalcCoefficientValues, FloatingSoluteFromFriction )
{
   Component c;
   c.vbar20 = 1.05;
   c.f      = 7.270485336369552e-08;
   c.f_f0   = 1.4;
   ASSERT_TRUE( calc_coefficients( c ) );
   EXPECT_CLOSE( c.s, -5.495589076640345e-14 );
   EXPECT_CLOSE( c.mw, 50000.0 );
}

TEST( UsCalcStatisticsValues, EveryOutput )
{
   const QVector<double> v = { 1.0, 2.0, 4.0, 8.0, 3.0 };
   const QVector<double> c = { 1.0, 3.0, 2.0, 1.0, 3.0 };
   for ( auto convention : { StatisticsConvention::ConcentrationDistribution, StatisticsConvention::MonteCarloIterations } )
   {
      const bool               mc = convention == StatisticsConvention::MonteCarloIterations;
      const WeightedStatistics st = weighted_statistics( v, c, convention );
      SCOPED_TRACE( mc ? "iterations" : "distribution" );
      ASSERT_EQ( st.diagnostics.size(), mc ? 0 : 1 );
      if ( !mc )
      {
         EXPECT_EQ( st.diagnostics[0].detail, "not finite: median" ); // defined for iterations only
      }
      EXPECT_EQ( st.convention, convention );
      EXPECT_EQ( st.algorithm.name, "weighted_statistics" );
      EXPECT_EQ( st.count, 5 );
      EXPECT_EQ( st.bins, 50 );
      EXPECT_FALSE( st.constant );
      EXPECT_EQ( st.minimum, 1.0 );
      EXPECT_EQ( st.maximum, 8.0 );
      EXPECT_CLOSE( st.mean, 3.2 );
      EXPECT_CLOSE( st.midrange, 4.5 );
      EXPECT_CLOSE( st.correlation, 0.5852057359806527 );
      EXPECT_CLOSE( st.area, 1.4 );
      EXPECT_CLOSE( st.mode_low, 1.98 ); // the first of two equal bins
      EXPECT_CLOSE( st.mode_high, 2.12 );
      EXPECT_CLOSE( st.mode_center, 2.05 );
      EXPECT_CLOSE( st.variance, mc ? 6.0 : 10.610526315789473 );
      EXPECT_CLOSE( st.standard_deviation, mc ? 2.449489742783178 : 3.2573802841838213 );
      EXPECT_CLOSE( st.standard_error, mc ? 1.0954451150103321 : 1.4567447488005214 );
      EXPECT_CLOSE( st.skew, mc ? 1.3434090411530852 : 0.874936222165446 );
      EXPECT_CLOSE( st.kurtosis, mc ? 0.09306666666666663 : -1.4255527210884351 );
      if ( mc )
      {
         EXPECT_EQ( st.median, 3.0 );
         EXPECT_CLOSE( st.confidence95_low, 3.2 - 1.960 * 2.449489742783178 );
         EXPECT_CLOSE( st.confidence95_high, 3.2 + 1.960 * 2.449489742783178 );
         EXPECT_CLOSE( st.confidence99_low, 3.2 - 2.576 * 2.449489742783178 );
         EXPECT_CLOSE( st.confidence99_high, 3.2 + 2.576 * 2.449489742783178 );
      }
   }
   const WeightedStatistics even =
      weighted_statistics( { 1.0, 9.0, 3.0, 4.0 }, { 1, 1, 1, 1 }, StatisticsConvention::MonteCarloIterations );
   EXPECT_EQ( even.median, 3.5 );
}

// 10000 equal concentrations:  the limits are the values at 0.5, 2.5, 97.5
// and 99.5 % exactly.
TEST( UsCalcStatisticsValues, WeightedQuantiles )
{
   QVector<double> v, c( 10000, 1.0 );
   for ( int i = 10000; i > 0; --i )
   {
      v.push_back( i );
   }
   const WeightedStatistics st = weighted_statistics( v, c, StatisticsConvention::ConcentrationDistribution );
   EXPECT_EQ( st.confidence99_low, 50.0 );
   EXPECT_EQ( st.confidence95_low, 250.0 );
   EXPECT_EQ( st.confidence95_high, 9750.0 );
   EXPECT_EQ( st.confidence99_high, 9950.0 );
}

// Fine enough to separate each limit from one 1 % away.
TEST( UsCalcStatisticsValues, WeightedQuantilesOfManyValues )
{
   QVector<double> v;
   for ( int i = 1; i <= 100000; ++i )
   {
      v.push_back( i );
   }
   const WeightedStatistics st =
      weighted_statistics( v, QVector<double>( 100000, 1.0 ), StatisticsConvention::ConcentrationDistribution );
   EXPECT_EQ( st.confidence99_low, 500.0 );
   EXPECT_EQ( st.confidence95_low, 2500.0 );
   EXPECT_EQ( st.confidence95_high, 97500.0 );
   EXPECT_EQ( st.confidence99_high, 99500.0 );
}

// Constant means |(maximum - minimum) / minimum| < 1e-4.
TEST( UsCalcStatisticsValues, ConstantDistributionLimit )
{
   auto constant = []( double a, double b )
   { return weighted_statistics( { a, b }, { 1.0, 1.0 }, StatisticsConvention::ConcentrationDistribution ).constant; };
   EXPECT_TRUE( constant( 1.0, 1.0000995 ) );
   EXPECT_FALSE( constant( 1.0, 1.0001005 ) );
   EXPECT_FALSE( constant( -2.0, -1.0 ) );
   EXPECT_TRUE( constant( -1.0, -0.99995 ) );
}

TEST( UsCalcStatisticsValues, ValuesAndConcentrationsMustPair )
{
   for ( auto convention : { StatisticsConvention::ConcentrationDistribution, StatisticsConvention::MonteCarloIterations } )
   {
      for ( const QVector<double>& c : { QVector<double>{ 1.0 }, QVector<double>{ 1.0, 1.0, 1.0 }, QVector<double>{} } )
      {
         const WeightedStatistics st = weighted_statistics( { 1.0, 2.0 }, c, convention );
         ASSERT_EQ( st.diagnostics.size(), 1 );
         EXPECT_EQ( st.diagnostics[0].severity, Severity::Error );
         EXPECT_TRUE( st.diagnostics[0].detail.contains( "differ in length" ) );
         EXPECT_TRUE( qIsNaN( st.mean ) );
      }
   }
}

TEST( UsCalcStatisticsValues, ConstantIterationsHaveZeroMoments )
{
   const WeightedStatistics st = weighted_statistics( { 2.0, 2.0 }, { 1.0, 3.0 }, StatisticsConvention::MonteCarloIterations );
   for ( double zero : { st.skew,
                         st.kurtosis,
                         st.variance,
                         st.standard_deviation,
                         st.standard_error,
                         st.correlation,
                         st.area,
                         st.mode_low,
                         st.mode_high } )
   {
      EXPECT_EQ( zero, 0.0 );
      EXPECT_FALSE( qIsNaN( zero ) );
   }
   for ( double mean :
         { st.median, st.mode_center, st.confidence95_low, st.confidence95_high, st.confidence99_low, st.confidence99_high } )
   {
      EXPECT_EQ( mean, 2.0 );
      EXPECT_FALSE( qIsNaN( mean ) );
   }
}

// The concentrations are summed in value order.  A lower limit is the first
// value whose sum reaches its level; an upper limit is the value before the
// first one, after the first value, whose sum is above its level.  A limit
// whose level is never met is undefined.
TEST( UsCalcStatisticsValues, AnUndefinedLimitIsAlwaysDiagnosed )
{
   const auto limits = []( const QVector<double>& v, const QVector<double>& c )
   { return weighted_statistics( v, c, StatisticsConvention::ConcentrationDistribution ); };

   // Sums 0.1, 0.5, 0.9, 1:  the lower levels are reached at 1, the upper
   // ones are passed at 4.
   const WeightedStatistics defined = limits( { 1.0, 2.0, 3.0, 4.0 }, { 0.1, 0.4, 0.4, 0.1 } );
   EXPECT_EQ( defined.confidence95_low, 1.0 );
   EXPECT_EQ( defined.confidence99_low, 1.0 );
   EXPECT_EQ( defined.confidence95_high, 3.0 );
   EXPECT_EQ( defined.confidence99_high, 3.0 );
   EXPECT_FALSE( has( defined.diagnostics, Issue::EmptyRange ) );

   // Sums -1, 0, 1 of a total of 1:  every level is met at 3.
   const WeightedStatistics negative_first = limits( { 1.0, 2.0, 3.0 }, { -1.0, 1.0, 1.0 } );
   EXPECT_EQ( negative_first.confidence95_low, 3.0 );
   EXPECT_EQ( negative_first.confidence99_low, 3.0 );
   EXPECT_EQ( negative_first.confidence95_high, 2.0 );
   EXPECT_EQ( negative_first.confidence99_high, 2.0 );
   EXPECT_FALSE( has( negative_first.diagnostics, Issue::EmptyRange ) );

   // Sums 0.999, 1:  the upper levels are passed at both values.
   const WeightedStatistics first_value = limits( { 1.0, 2.0 }, { 0.999, 0.001 } );
   EXPECT_EQ( first_value.confidence95_low, 1.0 );
   EXPECT_EQ( first_value.confidence99_low, 1.0 );
   EXPECT_EQ( first_value.confidence95_high, 1.0 );
   EXPECT_EQ( first_value.confidence99_high, 1.0 );
   EXPECT_FALSE( has( first_value.diagnostics, Issue::EmptyRange ) );

   // A total of -1 with sums -0.01, -0.02, -1:  only the lower 99 % level
   // (-0.005) is never reached.
   const WeightedStatistics one_limit = limits( { 1.0, 2.0, 3.0 }, { -0.01, -0.01, -0.98 } );
   EXPECT_EQ( one_limit.confidence95_low, 1.0 );
   EXPECT_TRUE( qIsNaN( one_limit.confidence99_low ) );
   EXPECT_EQ( one_limit.confidence95_high, 1.0 );
   EXPECT_EQ( one_limit.confidence99_high, 1.0 );
   EXPECT_TRUE( has( one_limit.diagnostics, Issue::EmptyRange ) );

   // A total of -3 with sums -1, -2, -3:  the lower levels (-0.015 and
   // -0.075) are never reached.
   const WeightedStatistics lower = limits( { 1.0, 2.0, 3.0 }, { -1.0, -1.0, -1.0 } );
   EXPECT_TRUE( qIsNaN( lower.confidence95_low ) );
   EXPECT_TRUE( qIsNaN( lower.confidence99_low ) );
   EXPECT_EQ( lower.confidence95_high, 1.0 );
   EXPECT_EQ( lower.confidence99_high, 1.0 );
   EXPECT_TRUE( has( lower.diagnostics, Issue::EmptyRange ) );

   // A total of -2 with sums -3, -2:  no level (-0.01 to -1.99) is met.
   const WeightedStatistics none = limits( { 1.0, 2.0 }, { -3.0, 1.0 } );
   EXPECT_TRUE( qIsNaN( none.confidence95_low ) );
   EXPECT_TRUE( qIsNaN( none.confidence99_low ) );
   EXPECT_TRUE( qIsNaN( none.confidence95_high ) );
   EXPECT_TRUE( qIsNaN( none.confidence99_high ) );
   EXPECT_TRUE( has( none.diagnostics, Issue::EmptyRange ) );
}

// The variance and upper limits of one value are undefined, not an error.
TEST( UsCalcStatisticsValues, OneValueIsNotAnError )
{
   const WeightedStatistics st = weighted_statistics( { 2.0 }, { 1.0 }, StatisticsConvention::ConcentrationDistribution );
   EXPECT_EQ( st.mean, 2.0 );
   EXPECT_TRUE( has( st.diagnostics, Issue::EmptyRange ) );
   EXPECT_FALSE( has_error( st.diagnostics ) );
}

TEST( UsCalcStatisticsValues, LineFitOfScatteredPoints )
{
   const double  x[] = { 0, 1, 2, 3 };
   const double  y[] = { 1, 4, 3, 9 };
   const LineFit f   = linefit( x, y, 4 );
   EXPECT_CLOSE( f.slope, 2.3 );
   EXPECT_CLOSE( f.intercept, 0.8 );
   EXPECT_CLOSE( f.average, 4.25 );
   EXPECT_CLOSE( f.sigma, 1.4737282653189494 );
   EXPECT_CLOSE( f.correlation, 0.8724397280825138 );
}

TEST( UsCalcSmoothingValues, KernelAndBorders )
{
   EXPECT_CLOSE( normal_distribution( 2.0, 1.0, 4.0 ), 0.06475879783294587 );

   QVector<double>       three    = { 1, 4, 2, 8, 5, 7, 3, 6 };
   const QVector<double> expected = { 2.271932947171704, 3.2168731468640672, 4.11120282116923,  5.29468126951578,
                                      5.569011861710684, 5.596715460487898,  5.133510566130674, 5.09980324424262 };
   ASSERT_TRUE( gaussian_smoothing( three, 3 ).isEmpty() );
   for ( int i = 0; i < expected.size(); ++i )
   {
      EXPECT_CLOSE( three[i], expected[i] );
   }
   QVector<double>       two    = { 1, 4, 2, 8, 5 };
   const QVector<double> narrow = {
      2.1326220063944366, 2.6296569046940155, 4.192548952489576, 5.533382428449228, 6.1326220063944366
   };
   ASSERT_TRUE( gaussian_smoothing( two, 2 ).isEmpty() );
   for ( int i = 0; i < narrow.size(); ++i )
   {
      EXPECT_CLOSE( two[i], narrow[i] );
   }
}

TEST( UsCalcSmoothingValues, ShortSeriesMessageNamesTheSizes )
{
   QVector<double> v( 3, 1.0 );
   const auto      d = gaussian_smoothing( v, 4 );
   ASSERT_EQ( d.size(), 1 );
   EXPECT_EQ( d[0].detail, "a smoothing width of 4 needs at least 7 points; the series has 3" );
}

TEST( UsCalcCompositeValues, SoluteKeyText )
{
   EXPECT_EQ( mc_solute_key( 4.5e-13, 1.6 ), "    4.5000  1.60000" );
   EXPECT_EQ( mc_solute_key( 12.34567e-13, 0.72 ), "   12.3457  0.72000" );
}

// The merged concentrations show which second value is in the key.
TEST( UsCalcCompositeValues, KeyUsesTheValueThatVaries )
{
   auto concentrations = []( const QVector<Component>& components )
   {
      Model m;
      m.components = components;
      QVector<double> out;
      for ( const Component& c : mc_composite( { m } ).model.components )
      {
         out.push_back( c.signal_concentration );
      }
      return out;
   };
   const double          s       = 4.5e-13;
   const QVector<double> by_vbar = { 1.0, 6.0 }, by_ff0 = { 5.0, 2.0 };
   // f/f0 constant, vbar varying, in either order and in the middle
   EXPECT_EQ( concentrations( { solute( s, 1.5, 0.70, 1 ), solute( s, 1.5, 0.74, 2 ), solute( s, 1.5, 0.74, 4 ) } ), by_vbar );
   EXPECT_EQ( concentrations( { solute( s, 1.5, 0.74, 2 ), solute( s, 1.5, 0.70, 1 ), solute( s, 1.5, 0.74, 4 ) } ), by_vbar );
   EXPECT_EQ( concentrations( { solute( s, 1.5, 0.70, 1 ), solute( s, 1.5, 0.74, 6 ) } ), by_vbar );
   // vbar constant (within 1e-4), or both constant or both varying:  f/f0
   EXPECT_EQ( concentrations( { solute( s, 1.5, 0.72, 1 ), solute( s, 1.6, 0.72, 2 ), solute( s, 1.5, 0.72, 4 ) } ), by_ff0 );
   EXPECT_EQ( concentrations( { solute( s, 1.5, 0.72, 1 ), solute( s, 1.5, 0.7200995, 4 ) } ), QVector<double>{ 5.0 } );
   EXPECT_EQ( concentrations( { solute( s, 1.5, 0.70, 1 ), solute( s, 1.501005, 0.74, 2 ), solute( s, 1.5, 0.74, 4 ) } ), by_ff0 );
   // just outside the vbar limit, just inside the f/f0 limit
   EXPECT_EQ( concentrations( { solute( s, 1.5, 0.72, 1 ), solute( s, 1.5, 0.7201005, 6 ) } ), by_vbar );
   EXPECT_EQ( concentrations( { solute( s, 1.5, 0.70, 1 ), solute( s, 1.500995, 0.74, 2 ), solute( s, 1.5, 0.74, 4 ) } ), by_vbar );
}

TEST( UsCalcCompositeValues, ModelFlagAndEmptyIteration )
{
   Model one;
   one.components          = { solute( 4.5e-13, 1.6, 0.72, 0.5 ) };
   const CompositeResult r = mc_composite( { one } );
   EXPECT_TRUE( r.model.monte_carlo );
   EXPECT_EQ( r.algorithm.name, "mc_composite" );
   const CompositeResult bad = mc_composite( { one, Model() } );
   ASSERT_EQ( bad.diagnostics.size(), 1 );
   EXPECT_TRUE( bad.diagnostics[0].detail.contains( "iteration 2 " ) );
   EXPECT_TRUE( bad.model.components.isEmpty() );
   EXPECT_TRUE( bad.source_index.isEmpty() );
}

// The run name can contain dots and the label several underscores.
TEST( UsCalcCompositeValues, DescriptionOfALongRunName )
{
   Model m;
   m.components  = { solute( 4.5e-13, 1.6, 0.72, 0.5 ) };
   m.description = "run.part.two.1A260.e1_a26_2DSA-MC_000001_mc0001.model";
   EXPECT_EQ( mc_composite( { m, m, m } ).model.description, "run.part.two.1A260.e1_a26_2DSA-MC_000001_mcN003.model" );
}

TEST( UsCalcIntegralValues, LevelsStartAndExtent )
{
   const QVector<double> levels = boundary_levels( { 5, 10.0, 50.0, 1 } );
   ASSERT_EQ( levels.size(), 6 );
   for ( int i = 0; i < 6; ++i )
   {
      EXPECT_CLOSE( levels[i], 0.1 * ( i + 1 ) );
   }
   EXPECT_EQ( boundary_levels( { 1, 0.0, 100.0, 1 } ), ( QVector<double>{ 0.0, 1.0 } ) );
   EXPECT_TRUE( boundary_levels( { 0, 0.0, 100.0, 1 } ).isEmpty() );
}

TEST( UsCalcIntegralValues, DivisionsAndCompleteness )
{
   Model m;
   m.components = { kSolutes[0] };
   const auto d = integral_distribution( m, DistributionAxis::Sedimentation, { 1, 0.0, 100.0, 1 } );
   EXPECT_TRUE( d.diagnostics.isEmpty() );
   EXPECT_EQ( d.s.size(), 2 );
   EXPECT_EQ( d.algorithm.name, "integral_distribution" );
   const auto none = integral_distribution( m, DistributionAxis::Sedimentation, { 0, 0.0, 100.0, 1 } );
   EXPECT_TRUE( has( none.diagnostics, Issue::InvalidRange ) );
   EXPECT_TRUE( none.s.isEmpty() );

   for ( bool last : { true, false } ) // an incomplete component is reported wherever it is
   {
      Component alone;
      alone.s                    = 6e-13;
      alone.vbar20               = 0.72;
      alone.signal_concentration = 0.5;
      m.components               = last ? QVector<Component>{ kSolutes[0], alone } : QVector<Component>{ alone, kSolutes[0] };
      const auto partial         = integral_distribution( m, DistributionAxis::Sedimentation );
      EXPECT_TRUE( has( partial.diagnostics, Issue::NonFiniteValue ) );
      EXPECT_FALSE( has_error( partial.diagnostics ) );
   }
}

// Equal s and f/f0 with stored f values that differ by less than 10 %.
TEST( UsCalcIntegralValues, DuplicatesAverageDifferingRadii )
{
   Model     m;
   Component c;
   c.s                    = kSolutes[0].s;
   c.f_f0                 = kSolutes[0].f_f0;
   c.vbar20               = 0.72;
   c.signal_concentration = 0.5;
   for ( double factor : { 1.02, 1.03, 1.07 } )
   {
      c.f = kSolutes[0].f * factor;
      m.components.push_back( c );
   }
   const auto d = integral_distribution( m, DistributionAxis::Sedimentation );
   ASSERT_FALSE( d.rh.isEmpty() );
   for ( double rh : d.rh )
   {
      EXPECT_CLOSE( rh, kSolutes[0].f * 1.04 / ( 6e-9 * M_PI * 1.0016 ) );
   }
}

TEST( UsCalcIntegralValues, SmoothingWidthTwoIsApplied )
{
   Model m;
   m.components      = { kSolutes[0], kSolutes[1], kSolutes[2] };
   const auto raw    = integral_distribution( m, DistributionAxis::Sedimentation, { 10, 0.0, 100.0, 1 } );
   const auto smooth = integral_distribution( m, DistributionAxis::Sedimentation, { 10, 0.0, 100.0, 2 } );
   auto       series = raw.s;
   ASSERT_TRUE( gaussian_smoothing( series, 2 ).isEmpty() );
   EXPECT_NE( raw.s, smooth.s );
   EXPECT_EQ( smooth.s, series );
   using Series = QVector<double> IntegralDistribution::*;
   for ( Series each : { &IntegralDistribution::D,
                         &IntegralDistribution::mw,
                         &IntegralDistribution::f_f0,
                         &IntegralDistribution::vbar20,
                         &IntegralDistribution::rh } )
   {
      series = raw.*each;
      ASSERT_TRUE( gaussian_smoothing( series, 2 ).isEmpty() );
      EXPECT_NE( raw.*each, smooth.*each );
      EXPECT_EQ( smooth.*each, series );
   }
}

// Two equal halves reach the level 0.5 at the first solute.
TEST( UsCalcIntegralValues, LevelReachedExactly )
{
   Model m;
   m.components = { kSolutes[0], kSolutes[1] };
   const auto d = integral_distribution( m, DistributionAxis::Sedimentation, { 2, 0.0, 100.0, 1 } );
   ASSERT_EQ( d.s.size(), 3 );
   EXPECT_CLOSE( d.s[0], kSolutes[0].s * 1e13 );
   EXPECT_CLOSE( d.s[1], kSolutes[0].s * 1e13 );
   EXPECT_CLOSE( d.s[2], kSolutes[1].s * 1e13 );
}

TEST( UsCalcIntegralValues, TooWideSmoothingIsReportedOnce )
{
   Model m;
   m.components = { kSolutes[0] };
   const auto d = integral_distribution( m, DistributionAxis::Sedimentation, { 10, 0.0, 100.0, 10 } );
   ASSERT_EQ( d.diagnostics.size(), 1 );
   EXPECT_EQ( d.diagnostics[0].issue, Issue::SeriesTooShort );
}

TEST( UsCalcIntegralValues, NonFiniteCoefficientIsAnError )
{
   for ( double Component::*field : { &Component::D, &Component::mw, &Component::f, &Component::f_f0, &Component::vbar20 } )
   {
      Model m;
      m.components           = { kSolutes[0], kSolutes[1] };
      m.components[1].*field = std::numeric_limits<double>::quiet_NaN();
      const auto d           = integral_distribution( m, DistributionAxis::Sedimentation );
      EXPECT_TRUE( has_error( d.diagnostics ) );
      EXPECT_TRUE( d.s.isEmpty() );
   }
}

// A component that cannot be completed does not stop the later ones.
TEST( UsCalcIntegralValues, LaterComponentsAreStillCompleted )
{
   Component alone;
   alone.s                    = 1e-13;
   alone.vbar20               = 0.72;
   alone.signal_concentration = 0.5;
   Component pair             = alone;
   pair.s                     = kSolutes[0].s;
   pair.f_f0                  = kSolutes[0].f_f0;
   Model m;
   m.components = { alone, pair };
   const auto d = integral_distribution( m, DistributionAxis::Sedimentation );
   ASSERT_FALSE( d.mw.isEmpty() );
   EXPECT_EQ( d.mw.first(), 0.0 );
   EXPECT_CLOSE( d.mw.last(), kSolutes[0].mw );
   EXPECT_CLOSE( d.D.last(), kSolutes[0].D * 1e7 );
}

// The first and last of three duplicates share a vbar that the second lacks.
TEST( UsCalcIntegralValues, EveryDuplicateCountsInTheAverage )
{
   Model m;
   for ( double vbar : { 0.70, 0.76, 0.70 } )
   {
      Component c; // s alone is kept as given
      c.s                    = 4.5e-13;
      c.vbar20               = vbar;
      c.signal_concentration = 0.5;
      m.components.push_back( c );
   }
   const auto d = integral_distribution( m, DistributionAxis::Sedimentation );
   ASSERT_FALSE( d.vbar20.isEmpty() );
   EXPECT_CLOSE( d.vbar20.first(), 0.72 );
   EXPECT_CLOSE( d.vbar20.last(), 0.72 );
}

// Equal s:  ordered by D, whichever component comes first.
TEST( UsCalcIntegralValues, TiesDoNotDependOnComponentOrder )
{
   Component compact;
   compact.s                    = kSolutes[0].s;
   compact.f_f0                 = 1.4;
   compact.vbar20               = 0.72;
   compact.signal_concentration = 0.5;
   Component extended           = compact;
   extended.f_f0                = 1.8;
   Model a, b;
   a.components  = { compact, extended };
   b.components  = { extended, compact };
   const auto da = integral_distribution( a, DistributionAxis::Sedimentation );
   const auto db = integral_distribution( b, DistributionAxis::Sedimentation );
   ASSERT_FALSE( da.f_f0.isEmpty() );
   EXPECT_CLOSE( da.f_f0.first(), 1.8 ); // the smaller D
   EXPECT_CLOSE( da.f_f0.last(), 1.4 );
   EXPECT_EQ( da.f_f0, db.f_f0 );
   EXPECT_EQ( da.mw, db.mw );
}

// Only a zero total is refused.
TEST( UsCalcIntegralValues, NegativeTotalIsCalculated )
{
   Model m;
   m.components                         = { kSolutes[0] };
   m.components[0].signal_concentration = -0.5;
   const auto d                         = integral_distribution( m, DistributionAxis::Sedimentation );
   EXPECT_FALSE( has_error( d.diagnostics ) );
   ASSERT_FALSE( d.s.isEmpty() );
   EXPECT_CLOSE( d.s.last(), kSolutes[0].s * 1e13 );
}

TEST( UsCalcRangeValues, CountsAlgorithmsAndZeroTotal )
{
   Model m;
   m.components        = { solute( 4.5e-13, 1.6, 0.72, 1.0 ), solute( 9.0e-13, 1.6, 0.72, 3.0 ) };
   const RangeResult r = range_summary( m, { Quantity::Sedimentation, 4.0, 5.0 } );
   EXPECT_EQ( r.component_count, 2 );
   EXPECT_EQ( r.range.quantity, Quantity::Sedimentation );
   EXPECT_EQ( r.range.low, 4.0 );
   EXPECT_EQ( r.range.high, 5.0 );
   EXPECT_EQ( r.algorithm.name, "range_summary" );
   EXPECT_TRUE( r.diagnostics.isEmpty() );
   const ModelMeans means = model_means( m );
   EXPECT_EQ( means.component_count, 2 );
   EXPECT_EQ( means.algorithm.name, "range_summary" );
   EXPECT_TRUE( means.diagnostics.isEmpty() );
   m.components[1].signal_concentration = -1.0;
   EXPECT_TRUE( has( model_means( m ).diagnostics, Issue::ZeroTotal ) );
   EXPECT_EQ( replicate_summary( { r } ).algorithm.name, "replicate_summary" );
}

TEST( UsCalcRangeValues, NegativeTotalIsNotAZeroTotal )
{
   Model m;
   m.components        = { solute( 4.5e-13, 1.6, 0.72, -1.0 ), solute( 9.0e-13, 1.6, 0.72, -3.0 ) };
   const RangeResult r = range_summary( m, { Quantity::Sedimentation, 4.0, 5.0 } );
   EXPECT_CLOSE( r.fraction_percent, 25.0 );
   EXPECT_FALSE( has_error( r.diagnostics ) );
}

TEST( UsCalcRangeValues, SelectedSolutesWithoutConcentration )
{
   Model m;
   m.components        = { solute( 4.5e-13, 1.6, 0.72, 0.0 ), solute( 9.0e-13, 1.6, 0.72, 1.0 ) };
   const RangeResult r = range_summary( m, { Quantity::Sedimentation, 4.0, 5.0 } );
   EXPECT_EQ( r.selected_count, 1 );
   EXPECT_TRUE( qIsNaN( r.within_range_mean ) );
   EXPECT_TRUE( has( r.diagnostics, Issue::EmptyRange ) );
}

TEST( UsCalcRangeValues, EveryNonFiniteMeanIsDiagnosed )
{
   for ( double Component::*field : { &Component::s, &Component::D, &Component::mw, &Component::f_f0, &Component::vbar20 } )
   {
      Model m;
      m.components           = { kSolutes[0], kSolutes[1] };
      m.components[1].*field = std::numeric_limits<double>::quiet_NaN();
      EXPECT_TRUE( has( model_means( m ).diagnostics, Issue::NonFiniteValue ) );
   }
}

// An infinite fraction is a value; only NaN is undefined.
TEST( UsCalcReplicateValues, InfiniteFractionIsNotUndefined )
{
   RangeResult member;
   member.range_concentration = 0.2;
   member.fraction_percent    = std::numeric_limits<double>::infinity();
   EXPECT_FALSE( has( replicate_summary( { member } ).diagnostics, Issue::ZeroTotal ) );
   member.fraction_percent = qQNaN();
   EXPECT_TRUE( has( replicate_summary( { member } ).diagnostics, Issue::ZeroTotal ) );
}

TEST( UsCalcMatchingValues, LabelsOfLongAndShortDescriptions )
{
   EXPECT_EQ( Gmp::analysis_label( "run.part.1A260.ee1_a26_2DSA_i01.model" ), "a26_2DSA_i01" );
   EXPECT_EQ( Gmp::analysis_label( "run_7.ee1_a26_2DSA_i01.model" ), "a26_2DSA_i01" );
   EXPECT_EQ( Gmp::analysis_label( "run.part.1A260.edit.model" ), "run.part.1A260.edit" );
   const auto two = Gmp::parse_model_description( "run_a26_2DSA.1A260" );
   EXPECT_TRUE( two.ok );
   EXPECT_EQ( two.model_name, "2DSA" );
   EXPECT_FALSE( Gmp::parse_model_description( "run.1A260.ee1_a26.model" ).ok );
   EXPECT_FALSE( Gmp::parse_model_description( "run_a26_2DSA" ).ok ); // no triple
   EXPECT_EQ( Gmp::parse_model_description( "run.1A2805.ee1_a26_2DSA.model" ).wavelength, "280" );
}

TEST( UsCalcReportValues, ReplicateGroupOutputs )
{
   Gmp::ReplicateItem a;
   a.type                = "s";
   a.method              = "2DSA-IT";
   a.low                 = 4.0;
   a.high                = 5.0;
   a.target_percent      = 30.0;
   a.tolerance           = 1.0;
   a.range_concentration = 0.2;
   a.fraction_percent    = 20.0;
   auto b                = a;
   b.range_concentration = 0.6;
   b.fraction_percent    = 40.0;
   const auto r          = Gmp::evaluate_replicate_group( a, { { a }, { b } }, 2 );
   EXPECT_EQ( r.algorithm.name, "report_replicate_group" );
   EXPECT_CLOSE( r.mean_range_concentration, 0.4 );
   EXPECT_CLOSE( r.sd_range_concentration, 0.2 );
   EXPECT_CLOSE( r.mean_fraction_percent, 30.0 );
   EXPECT_CLOSE( r.sd_fraction_percent, 10.0 );
   EXPECT_TRUE( r.show_sd );
   EXPECT_TRUE( r.passed );
}

// A triple without an included flag takes no part.
TEST( UsCalcReportValues, ReplicateLayoutWithFewerFlags )
{
   const auto layout = Gmp::replicate_layout( { "1A.260", "2A.260", "3A.280" }, { true } );
   EXPECT_EQ( layout.channels, QStringList( { "1A" } ) );
   ASSERT_EQ( layout.subgroups.size(), 1 );
   EXPECT_EQ( layout.subgroups[0].wavelength, "260" );
   EXPECT_EQ( layout.subgroups[0].channels, QStringList( { "1A" } ) );
}

TEST( UsCalcReportValues, SubgroupsKeepTheOrderOfTheTriples )
{
   const auto layout = Gmp::replicate_layout( { "1A.280", "1A.260", "2A.280" }, { true, true, true } );
   ASSERT_EQ( layout.subgroups.size(), 2 );
   EXPECT_EQ( layout.subgroups[0].wavelength, "280" );
   EXPECT_EQ( layout.subgroups[0].channels, QStringList( { "1A", "2A" } ) );
   EXPECT_EQ( layout.subgroups[1].wavelength, "260" );
}

TEST( UsCalcReportValues, TotalOfAnItemThatIsNotARange )
{
   Model m;
   m.components = { solute( 4.5e-13, 1.6, 0.72, 1.0 ), solute( 9.0e-13, 1.6, 0.72, 3.0 ) };
   Gmp::ReportItem item;
   item.type    = "Radius";
   const auto r = Gmp::evaluate_report_item( m, item );
   EXPECT_FALSE( r.range_type );
   EXPECT_EQ( r.total_concentration, 4.0 );
   EXPECT_EQ( r.fraction_percent, 0.0 );
}

TEST( UsCalcReportValues, LookupByTriple )
{
   // Any channel serves a triple that is not an interference triple.
   EXPECT_EQ( Gmp::report_channel_index( { "1A:Interference" }, "1A660", false, false ), 0 );
   EXPECT_EQ( Gmp::intensity_triple( "2B260", true ), "2B260" ); // only "S" is replaced
   EXPECT_EQ( Gmp::triple_intensity( { { "260", "1000.5" } }, "2A260" ), 1000.5 );
   EXPECT_EQ( Gmp::triple_intensity( { { "260", "1000.5" }, { "280", "2000.25" } }, "2A280" ), 2000.25 );
}

// Each row stays shown whatever entries follow it.
TEST( UsCalcReportValues, MaskRowsAccumulate )
{
   const auto rows = Gmp::mask_rows( { { "A Concentration", "1" },
                                       { "B Duration", "1" },
                                       { "C Integration", "1" },
                                       { "D Intensity", "1" },
                                       { "E Loading", "1" },
                                       { "F RMSD", "1" },
                                       { "G other", "1" } } );
   EXPECT_TRUE( rows.total_concentration );
   EXPECT_TRUE( rows.experiment_duration );
   EXPECT_TRUE( rows.integration_results );
   EXPECT_TRUE( rows.minimum_intensity );
   EXPECT_TRUE( rows.loading_volume );
   EXPECT_TRUE( rows.rmsd );
}

TEST( UsCalcReportValues, ReportItemsNameTheirAlgorithm )
{
   Model m;
   m.components = { solute( 4.5e-13, 1.6, 0.72, 1.0 ) };
   Gmp::ReportItem item;
   item.type = "s";
   item.low  = 4.0;
   item.high = 5.0;
   EXPECT_EQ( Gmp::evaluate_report_item( m, item ).algorithm.name, "report_item" );
   EXPECT_EQ( Gmp::evaluate_velmwl_item( m, item ).algorithm.name, "velmwl_report_item" );
   EXPECT_EQ( Gmp::evaluate_velmwl_item( Model(), item ).algorithm.name, "velmwl_report_item" );
}

TEST( UsCalcRunCheckValues, LimitsHaveNoTolerance )
{
   EXPECT_EQ( Gmp::check_rmsd( 0.01, 0.01 ).check.tolerance, 0.0 );
   EXPECT_EQ( Gmp::check_minimum_intensity( 2.0, 1.0 ).check.tolerance, 0.0 );
}

// 90.7 - 90.0 is just above 0.7 in doubles, and 90.0 + 0.7 is not below 90.7.
TEST( UsCalcToleranceValues, RulesDifferByOneRoundingStep )
{
   EXPECT_FALSE( passes( 90.7, { ToleranceRule::AbsolutePercentagePoints, 90.0, 0.7 } ) );
   EXPECT_TRUE( passes( 90.7, { ToleranceRule::AbsoluteUnits, 90.0, 0.7 } ) );
}

TEST( UsCalcToleranceValues, RuleNames )
{
   EXPECT_EQ( tolerance_rule_name( ToleranceRule::RelativePercentOfTarget ), "relative_percent_of_target" );
   EXPECT_EQ( tolerance_rule_name( ToleranceRule::AbsolutePercentagePoints ), "absolute_percentage_points" );
   EXPECT_EQ( tolerance_rule_name( ToleranceRule::AbsoluteUnits ), "absolute_units" );
   EXPECT_EQ( tolerance_rule_name( ToleranceRule::UpperLimit ), "upper_limit" );
   EXPECT_EQ( tolerance_rule_name( ToleranceRule::ExclusiveMinimum ), "exclusive_minimum" );
}

TEST( UsCalcValidationValues, EachQuantityIsNamed )
{
   Model m;
   m.components      = { kSolutes[0], kSolutes[1] };
   m.components[0].D = qQNaN();
   m.components[1].s = qQNaN();
   const auto d      = validate_values( m, { Quantity::Sedimentation, Quantity::Diffusion } );
   ASSERT_EQ( d.size(), 2 );
   EXPECT_EQ( d[0].detail, "component 0 has a non-finite D" );
   EXPECT_EQ( d[1].detail, "component 1 has a non-finite s" );
}

TEST( UsCalcValidationValues, OneWarningPerRange )
{
   const double inf = std::numeric_limits<double>::infinity();
   EXPECT_EQ( validate_range( { Quantity::Sedimentation, inf, 5.0 } ).size(), 1 );
   EXPECT_EQ( validate_range( { Quantity::Sedimentation, 7.0, 5.0 } ).size(), 1 );
}

TEST( UsCalcValidationValues, EachProblemIsReportedOnceWithItsComponent )
{
   const double nan = std::numeric_limits<double>::quiet_NaN();
   Model        m;
   m.components      = { solute( 4.5e-13, 1.6, 0.72, 1.0 ), solute( nan, nan, 0.72, 1.0 ) };
   const auto finite = validate_model( m );
   ASSERT_EQ( finite.size(), 1 );
   EXPECT_TRUE( finite[0].detail.contains( "component 1 " ) );

   m.components = { solute( 4.5e-13, 1.6, 0.72, 0.0 ), solute( 6e-13, 1.6, 0.72, -1.0 ), solute( 7e-13, 1.6, 0.72, -1.0 ) };
   for ( const auto& negative : { validate_model( m ), validate_values( m, { Quantity::Sedimentation } ) } )
   {
      ASSERT_EQ( negative.size(), 1 );
      EXPECT_EQ( negative[0].issue, Issue::NegativeConcentration );
      EXPECT_TRUE( negative[0].detail.contains( "component 1 " ) );
   }
   m.components      = { solute( nan, 1.6, 0.72, nan ), solute( nan, 1.6, 0.72, nan ) };
   const auto values = validate_values( m, { Quantity::Sedimentation } );
   ASSERT_EQ( values.size(), 2 ); // the concentration and s
   EXPECT_EQ( values[0].severity, Severity::Error );
   EXPECT_EQ( values[1].severity, Severity::Warning );
}

// Stored results name these versions; a changed rule needs a new one here.
TEST( UsCalcVersionValues, AlgorithmVersions )
{
   const QMap<QString, int> expected = { { "range_summary", 1 },       { "replicate_summary", 1 },      { "tolerance", 1 },
                                         { "mc_composite", 1 },        { "integral_distribution", 1 },  { "gaussian_smoothing", 1 },
                                         { "weighted_statistics", 1 }, { "report_item_matching", 1 },   { "report_item", 1 },
                                         { "velmwl_report_item", 1 },  { "report_replicate_group", 2 }, { "report_run_checks", 1 },
                                         { "report_lookup", 1 } };
   QMap<QString, int>       actual;
   for ( const AlgorithmVersion& a : algorithms() )
   {
      actual[a.name] = a.version;
   }
   EXPECT_EQ( actual, expected );
}
