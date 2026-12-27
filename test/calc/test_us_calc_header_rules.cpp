//! \file test_us_calc_header_rules.cpp
// The rules the us_calc headers document, header by header.  The inputs are
// uneven, at the bounds and of three or more items, so that a swapped field,
// argument or order gives another result.  Expected numbers were computed
// outside UltraScan from the documented equations.

#include <gtest/gtest.h>

#include <QMap>
#include <QStringList>
#include <QVector>
#include <QtMath>
#include <QtNumeric>

#include <algorithm>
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
using namespace US_Calc::Gmp;

namespace
{
const double         kNan = std::numeric_limits<double>::quiet_NaN();
const double         kInf = std::numeric_limits<double>::infinity();

using Field = double Component::*;

void                 expect_close( double actual, double expected )
{
   EXPECT_FALSE( qIsNaN( actual ) );
   EXPECT_NEAR( actual, expected, 1e-10 * std::fabs( expected ) );
}

int count( const QVector<Diagnostic>& d, Issue issue, Severity severity )
{
   int n = 0;
   for ( const Diagnostic& x : d )
   {
      n += ( x.issue == issue && x.severity == severity ) ? 1 : 0;
   }
   return n;
}

Component component( double s, double D, double mw, double f_f0, double vbar, double c )
{
   return Component{ s, D, mw, 0.0, f_f0, vbar, c };
}

Model model( const QVector<Component>& components )
{
   Model m;
   m.components = components;
   return m;
}

// C = 16.  Each quantity puts the components in another order.
Model four_solutes()
{
   return model( { component( 2.0e-13, 8.0e-7, 30000.0, 1.5, 0.70, 1.0 ),
                   component( 4.0e-13, 2.0e-7, 90000.0, 1.2, 0.76, 2.0 ),
                   component( 6.0e-13, 6.0e-7, 10000.0, 2.5, 0.72, 5.0 ),
                   component( 8.0e-13, 4.0e-7, 60000.0, 1.9, 0.74, 8.0 ) } );
}
} // namespace

// ---- us_calc_types.h, us_calc_units.h ----

TEST( UsCalcHeaderUnits, TypeNamesAreCaseSensitive )
{
   for ( const char* type : { "d", "mw", "Mw", "F/F0", "f/f0 ", "MW (kDa)" } )
   {
      bool ok = true;
      EXPECT_EQ( quantity_from_report_type( type, &ok ), Quantity::PartialSpecificVolume ) << type;
      EXPECT_FALSE( ok ) << type;
   }
}

// ---- us_calc_tolerance.h ----

TEST( UsCalcHeaderTolerance, EachRuleAtBothEdges )
{
   struct Case
   {
         ToleranceRule rule;
         double        target, tolerance, value;
         bool          passes;
   };
   const auto relative = ToleranceRule::RelativePercentOfTarget;
   const auto points   = ToleranceRule::AbsolutePercentagePoints;
   const auto units    = ToleranceRule::AbsoluteUnits;
   const auto limit    = ToleranceRule::UpperLimit;
   const auto minimum  = ToleranceRule::ExclusiveMinimum;
   const Case cases[]  = {
      { relative, 200.0, 25.0, 150.0, true }, // 150 to 250
      { relative, 200.0, 25.0, 250.0, true },  { relative, 200.0, 25.0, 149.9, false },
      { relative, 200.0, 25.0, 250.1, false }, { relative, 200.0, 0.0, 200.0, true },
      { points, 50.0, 8.0, 42.0, true }, // 42 to 58
      { points, 50.0, 8.0, 58.0, true },       { points, 50.0, 8.0, 41.9, false },
      { points, 50.0, 8.0, 58.1, false },      { points, 8.0, 50.0, -42.0, true },
      { points, 8.0, 50.0, -42.1, false },     { units, 10.0, 0.25, 9.75, true },
      { units, 10.0, 0.25, 10.25, true },      { units, 10.0, 0.25, 9.74, false },
      { units, 10.0, 0.25, 10.26, false },     { units, -4.0, 0.5, -4.5, true },
      { units, -4.0, 0.5, -3.4, false },       { limit, 3.0, 1.0, 3.0, true }, // the tolerance is not used
      { limit, 3.0, 1.0, 3.5, false },         { limit, 3.0, 1.0, -kInf, true },
      { minimum, 3.0, 1.0, 3.0, false },       { minimum, 3.0, 1.0, 2.5, false },
      { minimum, 3.0, 1.0, 3.1, true },
   };
   for ( const Case& c : cases )
   {
      EXPECT_EQ( passes( c.value, { c.rule, c.target, c.tolerance } ), c.passes )
         << tolerance_rule_name( c.rule ) << " " << c.target << " " << c.tolerance << " " << c.value;
   }
}

// ---- us_calc_range.h ----

TEST( UsCalcHeaderRange, EachQuantitySelectsByItsOwnValues )
{
   struct Case
   {
         Quantity quantity;
         double   low, high;
         int      selected;
         double   sum, fraction, mean;
   };
   const Case cases[] = {
      { Quantity::Sedimentation, 3.0, 7.0, 2, 7.0, 43.75, ( 4.0 * 2 + 6.0 * 5 ) / 7 * 1e-13 },
      { Quantity::Diffusion, 3.0, 7.0, 2, 13.0, 81.25, ( 6.0 * 5 + 4.0 * 8 ) / 13 * 1e-7 },
      { Quantity::MolecularWeight, 20.0, 70.0, 2, 9.0, 56.25, ( 30000.0 * 1 + 60000.0 * 8 ) / 9 },
      { Quantity::FrictionalRatio, 1.0, 2.0, 3, 11.0, 68.75, ( 1.5 * 1 + 1.2 * 2 + 1.9 * 8 ) / 11 },
   };
   for ( const Case& c : cases )
   {
      SCOPED_TRACE( quantity_name( c.quantity ).toStdString() );
      const RangeResult r = range_summary( four_solutes(), { c.quantity, c.low, c.high } );
      EXPECT_EQ( r.component_count, 4 );
      EXPECT_EQ( r.selected_count, c.selected );
      EXPECT_EQ( r.total_concentration, 16.0 );
      EXPECT_EQ( r.range_concentration, c.sum );
      EXPECT_EQ( r.fraction_percent, c.fraction );
      expect_close( r.within_range_mean, c.mean );
      EXPECT_TRUE( r.diagnostics.isEmpty() );
   }
}

TEST( UsCalcHeaderRange, BothBoundsAreIncluded )
{
   const Model m        = four_solutes();
   auto        selected = [&]( double low, double high )
   { return range_summary( m, { Quantity::FrictionalRatio, low, high } ).selected_count; };
   EXPECT_EQ( selected( 1.5, 1.9 ), 2 );
   EXPECT_EQ( selected( std::nextafter( 1.5, 2.0 ), 1.9 ), 1 );
   EXPECT_EQ( selected( 1.5, std::nextafter( 1.9, 1.0 ) ), 1 );
   EXPECT_EQ( selected( -kInf, 1.5 ), 2 );
   EXPECT_EQ( selected( 1.5, kInf ), 3 );
}

// Only the range's own quantity is diagnosed.
TEST( UsCalcHeaderRange, DiagnosesTheRangeQuantity )
{
   const Field    fields[]     = { &Component::s, &Component::D, &Component::mw, &Component::f_f0 };
   const Quantity quantities[] = {
      Quantity::Sedimentation, Quantity::Diffusion, Quantity::MolecularWeight, Quantity::FrictionalRatio
   };
   for ( int bad = 0; bad < 4; ++bad )
   {
      Model m                      = four_solutes();
      m.components[2].*fields[bad] = kNan;
      for ( int q = 0; q < 4; ++q )
      {
         const RangeResult r = range_summary( m, { quantities[q], 0.0, 1000.0 } );
         ASSERT_EQ( r.diagnostics.size(), q == bad ? 1 : 0 ) << bad << " " << q;
         EXPECT_EQ( r.selected_count, q == bad ? 3 : 4 );
         EXPECT_EQ( r.total_concentration, 16.0 );
         if ( q == bad )
         {
            EXPECT_EQ( r.diagnostics[0].severity, Severity::Warning );
            EXPECT_EQ( r.diagnostics[0].detail, "component 2 has a non-finite " + quantity_name( quantities[q] ) );
         }
      }
   }
}

// 1 is lost when it is added to 1e16, so the sum shows its order.
TEST( UsCalcHeaderRange, SumsRunInComponentOrder )
{
   auto with = []( double a, double b, double c )
   {
      return model( { component( 4e-13, 5e-7, 5e4, 1.5, 0.72, a ),
                      component( 4e-13, 5e-7, 5e4, 1.5, 0.72, b ),
                      component( 4e-13, 5e-7, 5e4, 1.5, 0.72, c ) } );
   };
   ReportItem item;
   item.type = "s";
   item.high = 9.0;
   for ( bool last : { true, false } )
   {
      const Model       m        = last ? with( 1e16, -1e16, 1.0 ) : with( 1.0, 1e16, -1e16 );
      const double      expected = last ? 1.0 : 0.0;
      const RangeResult r        = range_summary( m, { Quantity::Sedimentation, 0.0, 9.0 } );
      EXPECT_EQ( r.total_concentration, expected );
      EXPECT_EQ( r.range_concentration, expected );
      EXPECT_EQ( model_means( m ).total_concentration, expected );
      EXPECT_EQ( evaluate_report_item( m, item ).total_concentration, expected );
   }
}

TEST( UsCalcHeaderRange, UnsupportedQuantityGivesNoResult )
{
   const RangeResult r = range_summary( four_solutes(), { Quantity::PartialSpecificVolume, 0.0, 1.0 } );
   EXPECT_EQ( r.component_count, 4 );
   EXPECT_EQ( r.selected_count, 0 );
   EXPECT_EQ( r.range_concentration, 0.0 );
   EXPECT_TRUE( qIsNaN( r.fraction_percent ) );
   EXPECT_TRUE( qIsNaN( r.within_range_mean ) );
   ASSERT_EQ( r.diagnostics.size(), 1 );
   EXPECT_EQ( count( r.diagnostics, Issue::UnsupportedQuantity, Severity::Error ), 1 );
}

TEST( UsCalcHeaderRange, EmptySelectionAndZeroTotal )
{
   const RangeResult none = range_summary( four_solutes(), { Quantity::Sedimentation, 9.0, 20.0 } );
   EXPECT_EQ( none.fraction_percent, 0.0 );
   ASSERT_EQ( none.diagnostics.size(), 1 );
   EXPECT_EQ( count( none.diagnostics, Issue::EmptyRange, Severity::Warning ), 1 );

   const RangeResult empty = range_summary( Model(), { Quantity::Sedimentation, 0.0, 9.0 } );
   EXPECT_EQ( count( empty.diagnostics, Issue::EmptyModel, Severity::Error ), 1 );
   EXPECT_EQ( count( empty.diagnostics, Issue::ZeroTotal, Severity::Error ), 1 );
}

TEST( UsCalcHeaderRange, MeansOfUnevenSolutes )
{
   const ModelMeans m = model_means( four_solutes() );
   EXPECT_EQ( m.total_concentration, 16.0 );
   expect_close( m.s, 6.5e-13 );
   expect_close( m.D, 74.0 / 16 * 1e-7 );
   expect_close( m.mw, 740000.0 / 16 );
   expect_close( m.f_f0, 31.6 / 16 );
   expect_close( m.vbar20, 11.74 / 16 );
}

// Only a total of exactly zero is a zero total.
TEST( UsCalcHeaderRange, NegativeTotalHasMeans )
{
   Model m = four_solutes();
   for ( Component& c : m.components )
   {
      c.signal_concentration = -c.signal_concentration;
   }
   const ModelMeans means = model_means( m );
   EXPECT_EQ( means.total_concentration, -16.0 );
   expect_close( means.s, 6.5e-13 );
   ASSERT_EQ( means.diagnostics.size(), 1 );
   EXPECT_EQ( count( means.diagnostics, Issue::NegativeConcentration, Severity::Warning ), 1 );
}

// ---- us_calc_validation.h ----

TEST( UsCalcHeaderValidation, EveryFieldOfAModelMustBeFinite )
{
   for ( Field field : { &Component::s,
                         &Component::D,
                         &Component::mw,
                         &Component::f,
                         &Component::f_f0,
                         &Component::vbar20,
                         &Component::signal_concentration } )
   {
      for ( double bad : { kNan, kInf } )
      {
         Model m                = four_solutes();
         m.components[3].*field = bad;
         const auto d           = validate_model( m );
         ASSERT_EQ( d.size(), 1 );
         EXPECT_EQ( count( d, Issue::NonFiniteValue, Severity::Error ), 1 );
         EXPECT_TRUE( d[0].detail.contains( "component 3 " ) );
      }
   }
}

TEST( UsCalcHeaderValidation, ValuesOfEachQuantity )
{
   const QVector<Quantity> all      = { Quantity::Sedimentation,
                                        Quantity::Diffusion,
                                        Quantity::MolecularWeight,
                                        Quantity::FrictionalRatio,
                                        Quantity::PartialSpecificVolume };
   const Field             fields[] = { &Component::s, &Component::D, &Component::mw, &Component::f_f0, &Component::vbar20 };
   for ( int i = 0; i < 5; ++i )
   {
      for ( double bad : { kNan, kInf, -kInf } )
      {
         Model m                    = four_solutes();
         m.components[1].*fields[i] = bad;
         m.components[3].*fields[i] = bad;
         const auto d               = validate_values( m, all );
         ASSERT_EQ( d.size(), 1 );
         EXPECT_EQ( d[0].severity, Severity::Warning );
         EXPECT_EQ( d[0].detail, "component 1 has a non-finite " + quantity_name( all[i] ) );
         EXPECT_TRUE( validate_values( m, { all[( i + 1 ) % 5] } ).isEmpty() );
      }
   }
   Model m                              = four_solutes();
   m.components[2].signal_concentration = -kInf; // not finite and negative
   const auto d                         = validate_values( m, {} );
   ASSERT_EQ( d.size(), 2 );
   EXPECT_EQ( count( d, Issue::NonFiniteValue, Severity::Error ), 1 );
   EXPECT_EQ( count( d, Issue::NegativeConcentration, Severity::Warning ), 1 );
}

TEST( UsCalcHeaderValidation, EitherBoundOfARange )
{
   for ( double bad : { kNan, kInf, -kInf } )
   {
      for ( const Range& r : { Range{ Quantity::Sedimentation, bad, 5.0 }, Range{ Quantity::Sedimentation, 5.0, bad } } )
      {
         const auto d = validate_range( r );
         ASSERT_EQ( d.size(), 1 );
         EXPECT_EQ( count( d, Issue::InvalidRange, Severity::Warning ), 1 );
         EXPECT_EQ( d[0].detail, "a range bound is not finite" );
      }
   }
   EXPECT_EQ( validate_range( { Quantity::Sedimentation, 5.0, 4.0 } ).first().detail,
              "the range has low > high and selects nothing" );
   EXPECT_TRUE( validate_range( { Quantity::Sedimentation, -5.0, -4.0 } ).isEmpty() );
}

// ---- us_calc_coefficients.h ----

TEST( UsCalcHeaderCoefficients, RejectedComponentsKeepTheirValues )
{
   const Component wrong_sign{ -4e-13, 6e-7, 50000.0, 7e-8, 1.4, 0.72, 0.5 };
   const Component floating{ 4e-13, 6e-7, 50000.0, 7e-8, 1.4, 1.05, 0.5 };
   const Component neutral_s{ 4e-13, 6e-7, 0.0, 7e-8, 1.4, 1.0 / DENS_20W, 0.5 };
   const Component neutral_mw{ 0.0, 6e-7, 50000.0, 7e-8, 1.4, 1.0 / DENS_20W, 0.5 };
   const Component no_pair{ 0.0, 6e-7, 0.0, 0.0, 0.9, 0.72, 0.5 };
   for ( const Component& before : { wrong_sign, floating, neutral_s, neutral_mw, no_pair } )
   {
      Component after = before;
      EXPECT_FALSE( calc_coefficients( after ) );
      for ( Field field : { &Component::s,
                            &Component::D,
                            &Component::mw,
                            &Component::f,
                            &Component::f_f0,
                            &Component::vbar20,
                            &Component::signal_concentration } )
      {
         EXPECT_EQ( after.*field, before.*field );
      }
   }
}

// The first pair in the order f/f0, D, mw, f is used with s; the rest are
// recalculated from it.
TEST( UsCalcHeaderCoefficients, OrderOfThePairs )
{
   Component d;
   d.vbar20 = 0.72;
   d.s      = 4e-13;
   d.D      = 6e-7;
   d.mw     = 99000.0;
   ASSERT_TRUE( calc_coefficients( d ) );
   EXPECT_EQ( d.D, 6e-7 );
   expect_close( d.mw, 57767.58461996868 );
   expect_close( d.f, 6.745628408782115e-08 );
   expect_close( d.f_f0, 1.4037870960188348 );

   Component mw;
   mw.vbar20 = 0.72;
   mw.s      = 4e-13;
   mw.mw     = 60000.0;
   mw.f      = 2e-8;
   ASSERT_TRUE( calc_coefficients( mw ) );
   EXPECT_EQ( mw.mw, 60000.0 );
   expect_close( mw.D, 5.776758461996868e-07 );
   expect_close( mw.f, 7.006311709058718e-08 );
   expect_close( mw.f_f0, 1.439724096364124 );

   Component ratio; // f/f0 before D and mw
   ratio.vbar20 = 0.60;
   ratio.s      = 13.290767243563462e-13;
   ratio.f_f0   = 1.7;
   ratio.D      = 9e-7;
   ratio.mw     = 10000.0;
   ASSERT_TRUE( calc_coefficients( ratio ) );
   expect_close( ratio.mw, 250000.0 );
   expect_close( ratio.D, 3.2308147514205734e-07 );

   Component from_mw; // and before f with mw
   from_mw.vbar20 = 0.83;
   from_mw.mw     = 180000.0;
   from_mw.f_f0   = 2.2;
   from_mw.f      = 2e-8;
   ASSERT_TRUE( calc_coefficients( from_mw ) );
   EXPECT_EQ( from_mw.f_f0, 2.2 );
   expect_close( from_mw.s, 3.1658333819675057e-13 );
   expect_close( from_mw.D, 2.4998762940713477e-07 );
}

// ---- us_calc_smoothing.h ----

// Every point is the mean of the points within width - 1 of it, weighted by a
// Gaussian that reaches two standard deviations at the width.
TEST( UsCalcHeaderSmoothing, WeightedMeanOfTheVisiblePoints )
{
   const QVector<double> source = { 3, -1, 4, 1, -5, 9, 2, 6, -5, 3, 5, 8, -9, 7, 9 };
   for ( int width = 2; width <= 6; ++width )
   {
      for ( int points = 2 * width - 1; points <= source.size(); ++points )
      {
         QVector<double> v = source.mid( 0, points );
         ASSERT_TRUE( gaussian_smoothing( v, width ).isEmpty() );
         ASSERT_EQ( v.size(), points );
         for ( int j = 0; j < points; ++j )
         {
            double sum = 0.0, weights = 0.0;
            for ( int k = std::max( 0, j - width + 1 ); k <= std::min( points - 1, j + width - 1 ); ++k )
            {
               const double z = 2.0 * ( k - j ) / width;
               const double w = std::exp( -z * z / 2.0 );
               sum += w * source[k];
               weights += w;
            }
            EXPECT_NEAR( v[j], sum / weights, 1e-12 ) << width << " " << points << " " << j;
         }
      }
      QVector<double> tooshort = source.mid( 0, 2 * width - 2 );
      const auto      d        = gaussian_smoothing( tooshort, width );
      ASSERT_EQ( d.size(), 1 );
      EXPECT_EQ( count( d, Issue::SeriesTooShort, Severity::Error ), 1 );
      EXPECT_EQ( tooshort, source.mid( 0, 2 * width - 2 ) );
   }
}

TEST( UsCalcHeaderSmoothing, NormalDensity )
{
   expect_close( normal_distribution( 0.5, -1.0, -2.0 ), 0.10798193302637613 );
   expect_close( normal_distribution( 3.0, 2.0, 2.0 ), 0.1329807601338109 );
   EXPECT_FALSE( qIsFinite( normal_distribution( 0.0, 1.0, 1.0 ) ) );
   EXPECT_FALSE( qIsFinite( normal_distribution( 0.0, 1.0, 2.0 ) ) );
}

// ---- us_calc_statistics.h ----

// Unsorted values of both signs with unequal concentrations.
TEST( UsCalcHeaderStatistics, EveryOutputOfUnevenValues )
{
   const QVector<double> v = { 6.0, -4.0, 3.0, 1.5, -2.0, 5.9 };
   const QVector<double> c = { 0.5, 2.0, 1.5, 4.0, 1.0, 3.75 };
   for ( bool mc : { false, true } )
   {
      SCOPED_TRACE( mc ? "iterations" : "distribution" );
      const WeightedStatistics st = weighted_statistics(
         v, c, mc ? StatisticsConvention::MonteCarloIterations : StatisticsConvention::ConcentrationDistribution );
      EXPECT_EQ( st.count, 6 );
      EXPECT_EQ( st.minimum, -4.0 );
      EXPECT_EQ( st.maximum, 6.0 );
      EXPECT_EQ( st.midrange, 1.0 );
      EXPECT_FALSE( st.constant );
      expect_close( st.mean, 2.0098039215686274 );
      expect_close( st.correlation, 0.05215370616453728 );
      expect_close( st.area, 2.55 );
      // 5.9 and 6.0 together are the highest bin, the last
      expect_close( st.mode_low, 5.8 );
      expect_close( st.mode_high, 6.0 );
      expect_close( st.mode_center, 5.9 );
      expect_close( st.variance, mc ? 14.081991541714725 : 46.738650490196086 );
      expect_close( st.standard_deviation, mc ? 3.75259797230062 : 6.8365671568555575 );
      expect_close( st.standard_error, mc ? 1.531991706989887 : 2.791016854427674 );
      expect_close( st.skew, mc ? -0.4992380913244102 : -0.2305280518091359 );
      expect_close( st.kurtosis, mc ? -1.2799296527292117 : -2.4697318818081038 );
      if ( mc )
      {
         expect_close( st.median, 2.25 );
         expect_close( st.confidence95_low, 2.0098039215686274 - 1.960 * 3.75259797230062 );
         expect_close( st.confidence95_high, 2.0098039215686274 + 1.960 * 3.75259797230062 );
         expect_close( st.confidence99_low, 2.0098039215686274 - 2.576 * 3.75259797230062 );
         expect_close( st.confidence99_high, 2.0098039215686274 + 2.576 * 3.75259797230062 );
      }
      else
      {
         EXPECT_EQ( st.confidence95_low, -4.0 );
         EXPECT_EQ( st.confidence99_low, -4.0 );
         EXPECT_EQ( st.confidence95_high, 5.9 ); // 6.0 is where 97.5 % is exceeded
         EXPECT_EQ( st.confidence99_high, 5.9 );
      }
   }
}

// The lower limits are reached, the upper limits must be exceeded.
TEST( UsCalcHeaderStatistics, LimitsReachedExactly )
{
   auto statistics = []( const QVector<double>& c )
   { return weighted_statistics( { 5.0, 1.0, 4.0, 2.0, 3.0 }, c, StatisticsConvention::ConcentrationDistribution ); };
   // Ascending concentrations 5, 20, 950, 20, 5
   const WeightedStatistics exact = statistics( { 5.0, 5.0, 20.0, 20.0, 950.0 } );
   EXPECT_EQ( exact.confidence99_low, 1.0 );
   EXPECT_EQ( exact.confidence95_low, 2.0 );
   EXPECT_EQ( exact.confidence95_high, 3.0 );
   EXPECT_EQ( exact.confidence99_high, 4.0 );
   // Just short of the lower limits and just beyond the upper ones:
   // cumulative 4, 24, 976, 996, 1000
   const WeightedStatistics off = statistics( { 4.0, 4.0, 20.0, 20.0, 952.0 } );
   EXPECT_EQ( off.confidence99_low, 2.0 );
   EXPECT_EQ( off.confidence95_low, 3.0 );
   EXPECT_EQ( off.confidence95_high, 2.0 );
   EXPECT_EQ( off.confidence99_high, 3.0 );
}

// One value has lower limits but no value before the one that exceeds the
// upper limits.
TEST( UsCalcHeaderStatistics, OneValue )
{
   const WeightedStatistics st = weighted_statistics( { 2.0 }, { 3.0 }, StatisticsConvention::ConcentrationDistribution );
   EXPECT_EQ( st.confidence95_low, 2.0 );
   EXPECT_EQ( st.confidence99_low, 2.0 );
   EXPECT_TRUE( qIsNaN( st.confidence95_high ) );
   EXPECT_TRUE( qIsNaN( st.confidence99_high ) );
   EXPECT_TRUE( st.constant );
   ASSERT_FALSE( st.diagnostics.isEmpty() );
   EXPECT_EQ( st.diagnostics.last().detail,
              "not finite: median, variance, standard deviation, standard error, skew, kurtosis, correlation, 95% high, 99% high" );
}

TEST( UsCalcHeaderStatistics, ZeroTotalIsTheFirstDiagnostic )
{
   for ( auto convention : { StatisticsConvention::ConcentrationDistribution, StatisticsConvention::MonteCarloIterations } )
   {
      const WeightedStatistics st = weighted_statistics( { 1.0, 2.0, 4.0 }, { 1.0, -3.0, 2.0 }, convention );
      ASSERT_FALSE( st.diagnostics.isEmpty() );
      EXPECT_EQ( st.diagnostics.first().issue, Issue::ZeroTotal );
      EXPECT_EQ( st.diagnostics.first().severity, Severity::Error );
      EXPECT_EQ( count( st.diagnostics, Issue::ZeroTotal, Severity::Error ), 1 );
      EXPECT_FALSE( qIsFinite( st.mean ) );

      const WeightedStatistics none = weighted_statistics( {}, {}, convention );
      ASSERT_EQ( none.diagnostics.size(), 1 );
      EXPECT_EQ( none.diagnostics[0].detail, "there are no values" );
      EXPECT_EQ( none.count, 0 );
   }
}

// A value on a bin edge belongs to the bin above it.
TEST( UsCalcHeaderStatistics, ModeBins )
{
   auto mode = []( const QVector<double>& v, const QVector<double>& c )
   { return weighted_statistics( v, c, StatisticsConvention::ConcentrationDistribution ).mode_low; };
   EXPECT_EQ( mode( { 0.0, 50.0, 7.0 }, { 1.0, 2.0, 3.0 } ), 7.0 );
   EXPECT_EQ( mode( { 0.0, 50.0, 7.0 }, { 1.0, 3.0, 2.0 } ), 49.0 );
   EXPECT_EQ( mode( { 0.0, 50.0, 7.2, 20.0, 7.9 }, { 1.0, 1.0, 2.0, 3.0, 2.0 } ), 7.0 ); // two values in one bin
   EXPECT_EQ( mode( { 0.0, 50.0, 20.0, 7.0 }, { 1.0, 1.0, 3.0, 3.0 } ), 7.0 );           // the first of equal bins
}

TEST( UsCalcHeaderStatistics, FallingLineThroughUnevenPoints )
{
   const double  x[] = { -2.0, 0.5, 3.0, 7.0, 100.0 };
   const double  y[] = { 5.0, 4.5, -1.0, -3.0, 100.0 };
   const LineFit f   = linefit( x, y, 4 ); // the fifth point is not used
   expect_close( f.slope, -0.983026874115983 );
   expect_close( f.intercept, 3.463932107496464 );
   expect_close( f.sigma, 1.7264034146166416 );
   expect_close( f.correlation, -0.9462651128731853 );
   expect_close( f.average, 1.375 );

   const double same[] = { 2.0, 2.0, 2.0 };
   EXPECT_FALSE( qIsFinite( linefit( same, y, 3 ).slope ) );
   EXPECT_FALSE( qIsFinite( linefit( x, same, 3 ).correlation ) );
}

// ---- us_calc_integral.h ----

namespace
{
// s (S), D (1e-7), mw, f/f0, vbar20, hydrodynamic radius, concentration
const double kDistribution[4][7] = {
   { 13.290767243563462, 3.2308147514205734, 250000.0, 1.7, 0.60, 6.635385633945654, 0.125 },
   { 3.1658333819675057, 2.4998762940713477, 180000.0, 2.2, 0.83, 8.575505051332724, 0.5 },
   { 2.767540393456527, 8.146888241596034, 25000.0, 1.4, 0.67, 2.631397553492887, 0.25 },
   { 1.6517801443529996, 2.912407110393976, 55000.0, 2.9, 0.75, 7.360819066471715, 0.125 },
};

Component given_by( int i, double concentration )
{
   Component c;
   c.mw                   = kDistribution[i][2];
   c.f_f0                 = kDistribution[i][3];
   c.vbar20               = kDistribution[i][4];
   c.signal_concentration = concentration;
   return c;
}
} // namespace

// The four solutes come in a different order on each axis.
TEST( UsCalcHeaderIntegral, EverySeriesOnEveryAxis )
{
   struct Case
   {
         DistributionAxis axis;
         int              order[4];
   };
   const Case cases[] = {
      { DistributionAxis::Sedimentation, { 3, 2, 1, 0 } },         { DistributionAxis::FrictionalRatio, { 2, 0, 1, 3 } },
      { DistributionAxis::MolecularWeight, { 2, 3, 1, 0 } },       { DistributionAxis::Diffusion, { 1, 3, 0, 2 } },
      { DistributionAxis::PartialSpecificVolume, { 0, 2, 3, 1 } }, { DistributionAxis::HydrodynamicRadius, { 2, 0, 3, 1 } },
   };
   const QVector<double> IntegralDistribution::*const series[]     = { &IntegralDistribution::s,      &IntegralDistribution::D,
                                                                       &IntegralDistribution::mw,     &IntegralDistribution::f_f0,
                                                                       &IntegralDistribution::vbar20, &IntegralDistribution::rh };
   int                                                components[] = { 0, 1, 2, 3 };
   for ( const Case& c : cases )
   {
      do // the result does not depend on component order
      {
         Model m;
         for ( int i : components )
         {
            m.components.push_back( given_by( i, kDistribution[i][6] ) );
         }
         const auto d = integral_distribution( m, c.axis, { 16, 0.0, 100.0, 1 } );
         ASSERT_TRUE( d.diagnostics.isEmpty() );
         ASSERT_EQ( d.boundary_fractions.size(), 17 );
         for ( int level = 0; level <= 16; ++level )
         {
            EXPECT_EQ( d.boundary_fractions[level], level / 16.0 );
            int    k   = 0;
            double sum = kDistribution[c.order[0]][6];
            while ( sum < level / 16.0 )
            {
               sum += kDistribution[c.order[++k]][6];
            }
            for ( int q = 0; q < 6; ++q )
            {
               ASSERT_EQ( ( d.*series[q] ).size(), 17 );
               expect_close( ( d.*series[q] )[level], kDistribution[c.order[k]][q] );
            }
         }
      } while ( std::next_permutation( components, components + 4 ) );
   }
}

TEST( UsCalcHeaderIntegral, LevelsAreRepeatedAdditions )
{
   const QVector<double> levels = boundary_levels( { 7, 5.0, 60.0, 1 } );
   ASSERT_EQ( levels.size(), 8 );
   // 0.05 plus seven additions of 0.6 / 7 in doubles, calculated outside
   // UltraScan; 0.05 + k * 0.6 / 7 differs from the third level on.
   const double expected[] = { 0.05,
                               0.13571428571428573,
                               0.22142857142857145,
                               0.30714285714285716,
                               0.3928571428571429,
                               0.47857142857142865,
                               0.5642857142857144,
                               0.6500000000000001 };
   for ( int i = 0; i < 8; ++i )
   {
      EXPECT_EQ( levels[i], expected[i] ) << i;
   }
   EXPECT_TRUE( boundary_levels( { -1, 0.0, 100.0, 1 } ).isEmpty() );

   // Levels beyond the last solute stay on it.
   const auto d = integral_distribution( model( { given_by( 1, 0.5 ), given_by( 2, 0.25 ), given_by( 3, 0.25 ) } ),
                                         DistributionAxis::Sedimentation,
                                         { 4, 50.0, 100.0, 1 } );
   ASSERT_EQ( d.s.size(), 5 );
   expect_close( d.s[0], kDistribution[2][0] );
   for ( int i = 1; i < 5; ++i )
   {
      expect_close( d.s[i], kDistribution[1][0] );
   }
}

// A solute is identified by s, D, mw and f/f0 together.  A value alone is no
// valid pair, so it is kept as given.
TEST( UsCalcHeaderIntegral, SolutesThatDifferInOneValueAreNotMerged )
{
   const QVector<double> IntegralDistribution::*const series[] = {
      &IntegralDistribution::s, &IntegralDistribution::D, &IntegralDistribution::mw, &IntegralDistribution::f_f0
   };
   const Field  fields[] = { &Component::s, &Component::D, &Component::mw, &Component::f_f0 };
   const double low[]    = { 2e-13, 3e-7, 20000.0, 1.5 };
   const double scales[] = { 1e13, 1e7, 1.0, 1.0 };
   for ( int i = 0; i < 4; ++i )
   {
      SCOPED_TRACE( i );
      Component a;
      a.vbar20               = 0.72;
      a.signal_concentration = 1.0;
      Component b            = a;
      a.*fields[i]           = low[i];
      b.*fields[i]           = 2.0 * low[i];
      const auto d = integral_distribution( model( { b, a, b } ), DistributionAxis::PartialSpecificVolume, { 3, 0.0, 99.0, 1 } );
      ASSERT_EQ( ( d.*series[i] ).size(), 4 );
      expect_close( ( d.*series[i] )[1], low[i] * scales[i] );
      expect_close( ( d.*series[i] )[2], 2.0 * low[i] * scales[i] );
   }

   // Equal s and f/f0, but another vbar and so another mass
   Component light;
   light.s                    = 4e-13;
   light.f_f0                 = 1.5;
   light.vbar20               = 0.70;
   light.signal_concentration = 1.0;
   Component heavy            = light;
   heavy.vbar20               = 0.76;
   const auto d = integral_distribution( model( { heavy, light, heavy } ), DistributionAxis::MolecularWeight, { 3, 0.0, 99.0, 1 } );
   ASSERT_EQ( d.mw.size(), 4 );
   EXPECT_EQ( d.vbar20[1], 0.70 );
   EXPECT_EQ( d.vbar20[2], 0.76 );
   EXPECT_LT( d.mw[1], d.mw[2] );
}

// A differing vbar or radius counts wherever it is among the duplicates.
TEST( UsCalcHeaderIntegral, OneDifferingDuplicate )
{
   const double f = 7.0e-8; // stored values within 10 % of the calculated f
   Component    c;
   c.s                    = 4e-13;
   c.D                    = 6e-7; // f 6.7456e-8
   c.signal_concentration = 0.5;
   c.vbar20               = 0.72;
   for ( int odd = 0; odd < 3; ++odd )
   {
      Model m;
      for ( int i = 0; i < 3; ++i )
      {
         c.f = i == odd ? 1.03 * f : f;
         m.components.push_back( c );
      }
      const auto radii = integral_distribution( m, DistributionAxis::Sedimentation );
      ASSERT_FALSE( radii.rh.isEmpty() );
      expect_close( radii.rh.first(), 1.01 * f / ( 6e-9 * M_PI * VISC_20W ) );
      EXPECT_EQ( radii.rh.first(), radii.rh.last() );

      m.components.clear();
      for ( int i = 0; i < 3; ++i )
      {
         Component alone;
         alone.s                    = 4e-13;
         alone.vbar20               = i == odd ? 0.75 : 0.72;
         alone.signal_concentration = 0.5;
         m.components.push_back( alone );
      }
      const auto vbars = integral_distribution( m, DistributionAxis::Sedimentation );
      ASSERT_FALSE( vbars.vbar20.isEmpty() );
      expect_close( vbars.vbar20.first(), 0.73 );
   }
}

// A shared vbar and radius are not moved by averaging:  0.1 + 0.1 + 0.1 is not
// 3 * 0.1 in doubles.
TEST( UsCalcHeaderIntegral, SharedValuesAreKeptExactly )
{
   int rounded = 0;
   // vbar 0.10 to 0.85 in steps of 0.05, counted with an integer.
   for ( int i = 0; i < 16; ++i )
   {
      const double vbar = 0.1 + 0.05 * i;
      Component    c;
      c.s                    = 4e-13;
      c.f_f0                 = 1.5;
      c.vbar20               = vbar;
      c.signal_concentration = 0.25;
      const auto one         = integral_distribution( model( { c } ), DistributionAxis::Sedimentation );
      const auto three       = integral_distribution( model( { c, c, c } ), DistributionAxis::Sedimentation );
      EXPECT_EQ( one.vbar20, three.vbar20 );
      EXPECT_EQ( one.rh, three.rh );
      rounded += ( vbar + vbar + vbar ) / 3 != vbar ? 1 : 0;
   }
   EXPECT_GT( rounded, 0 );
}

TEST( UsCalcHeaderIntegral, MergedConcentrationsAdd )
{
   // Solute 2 appears three times, between and around the others:  5/8 of all
   const Model m = model( { given_by( 2, 1.0 ), given_by( 0, 2.0 ), given_by( 2, 3.0 ), given_by( 1, 1.0 ), given_by( 2, 1.0 ) } );
   const auto  d = integral_distribution( m, DistributionAxis::Sedimentation, { 8, 0.0, 100.0, 1 } );
   ASSERT_EQ( d.mw.size(), 9 );
   for ( int level = 0; level <= 8; ++level )
   {
      EXPECT_EQ( d.mw[level], level <= 5 ? 25000.0 : ( level == 6 ? 180000.0 : 250000.0 ) ) << level;
   }
}

TEST( UsCalcHeaderIntegral, ErrorsGiveEmptySeries )
{
   const auto empty = integral_distribution( Model(), DistributionAxis::Sedimentation );
   EXPECT_EQ( count( empty.diagnostics, Issue::EmptyModel, Severity::Error ), 1 );
   const auto zero = integral_distribution( model( { given_by( 0, 1.0 ), given_by( 1, -3.0 ), given_by( 2, 2.0 ) } ),
                                            DistributionAxis::Diffusion );
   ASSERT_EQ( zero.diagnostics.size(), 2 ); // and the negative concentration
   EXPECT_EQ( count( zero.diagnostics, Issue::ZeroTotal, Severity::Error ), 1 );
   for ( const auto& d : { empty, zero } )
   {
      EXPECT_TRUE( d.boundary_fractions.isEmpty() );
      EXPECT_TRUE( d.s.isEmpty() );
      EXPECT_TRUE( d.rh.isEmpty() );
   }

   // Too wide a smoothing leaves the series as they were.
   const Model m   = model( { given_by( 0, 1.0 ), given_by( 1, 3.0 ), given_by( 2, 2.0 ) } );
   const auto  raw = integral_distribution( m, DistributionAxis::Sedimentation, { 8, 0.0, 100.0, 1 } );
   const auto  bad = integral_distribution( m, DistributionAxis::Sedimentation, { 8, 0.0, 100.0, 6 } );
   EXPECT_EQ( count( bad.diagnostics, Issue::SeriesTooShort, Severity::Error ), 1 );
   EXPECT_EQ( bad.s, raw.s );
   EXPECT_EQ( bad.rh, raw.rh );
   EXPECT_TRUE( integral_distribution( m, DistributionAxis::Sedimentation, { 8, 0.0, 100.0, 5 } ).diagnostics.isEmpty() );
}

// ---- us_calc_composite.h ----

TEST( UsCalcHeaderComposite, LastMatchSuppliesTheOtherValues )
{
   auto iteration = []( double scale, const QString& name )
   {
      Model m           = model( { component( 6e-13, 5e-7 * scale, 60000.0 * scale, 1.6, 0.72, 3.0 * scale ),
                                   component( 4e-13, 7e-7 * scale, 40000.0 * scale, 1.4, 0.72, 1.0 * scale ) } );
      m.components[0].f = 6e-8 * scale;
      m.description     = name;
      return m;
   };
   QVector<Model> iterations = { iteration( 1.0, "first.1A260.e1_a1_2DSA-MC_000001_mc0001.model" ),
                                 iteration( 2.0, "second.2B280.e2_a2_GA-MC_000002_mc0002.txt" ),
                                 iteration( 5.0, "third.3A230.e3_a3_PCSA-MC_000003_mc0003.xml" ) };
   iterations[2].components.remove( 1 ); // the 4 S solute is in two of three
   const CompositeResult r = mc_composite( iterations );
   EXPECT_TRUE( r.diagnostics.isEmpty() );
   EXPECT_EQ( r.model.description, "first.1A260.e1_a1_2DSA-MC_000001_mcN003.model" );
   ASSERT_EQ( r.model.components.size(), 2 );
   EXPECT_EQ( r.source_index, ( QVector<int>{ 3, 4 } ) );
   const Component& low  = r.model.components[0];
   const Component& high = r.model.components[1];
   EXPECT_EQ( low.s, 4e-13 );
   EXPECT_EQ( low.D, 7e-7 * 2.0 );
   EXPECT_EQ( low.mw, 80000.0 );
   expect_close( low.signal_concentration, 1.0 ); // ( 1 + 2 ) / 3 iterations
   EXPECT_EQ( high.s, 6e-13 );
   EXPECT_EQ( high.mw, 300000.0 );
   EXPECT_EQ( high.f, 6e-8 * 5.0 );
   expect_close( high.signal_concentration, 8.0 ); // 3 * ( 1 + 2 + 5 ) / 3
}

// The keys are text, 4 decimals of s and 5 of the second value, and sort as
// text:  2 S, -1 S, 10 S.
TEST( UsCalcHeaderComposite, TextKeysMergeAndSort )
{
   auto                  at = []( double s, double f_f0, double c ) { return component( s, 5e-7, 5e4, f_f0, 0.72, c ); };
   const CompositeResult r = mc_composite( { model( { at( 10e-13, 1.5, 1.0 ), at( -1e-13, 1.5, 2.0 ), at( 2e-13, 1.5, 4.0 ) } ) } );
   EXPECT_EQ( r.source_index, ( QVector<int>{ 2, 1, 0 } ) );

   EXPECT_EQ(
      mc_composite( { model( { at( 4.50001e-13, 1.6, 1 ), at( 4.50004e-13, 1.6, 1 ), at( 4.50006e-13, 1.6, 1 ) } ) } ).source_index,
      ( QVector<int>{ 1, 2 } ) );
   EXPECT_EQ( mc_composite(
                 { model( { at( 4e-13, 1.60001, 1 ), at( 4e-13, 1.600014, 1 ), at( 4e-13, 1.600016, 1 ), at( 4e-13, 1.7, 1 ) } ) } )
                 .source_index,
              ( QVector<int>{ 1, 2, 3 } ) );
}

// The iterations vote:  f/f0 is the key when at least as many have a constant
// vbar as have a constant f/f0.
TEST( UsCalcHeaderComposite, IterationsChooseTheSecondKey )
{
   auto  at             = []( double f_f0, double vbar ) { return component( 4e-13, 5e-7, 5e4, f_f0, vbar, 1.0 ); };
   Model vbar_constant  = model( { at( 1.5, 0.72 ), at( 1.7, 0.72 ), at( 1.9, 0.72 ) } );
   Model ratio_constant = model( { at( 1.5, 0.70 ), at( 1.5, 0.72 ) } );
   auto  merged         = []( const QVector<Model>& iterations ) { return mc_composite( iterations ).model.components.size(); };
   EXPECT_EQ( merged( { vbar_constant, ratio_constant } ), 3 );                 // a tie:  by f/f0
   EXPECT_EQ( merged( { ratio_constant, vbar_constant, ratio_constant } ), 2 ); // two to one:  by vbar
   EXPECT_EQ( merged( { vbar_constant, ratio_constant, vbar_constant } ), 3 );
}

TEST( UsCalcHeaderComposite, IterationCountAndErrors )
{
   Model m       = model( { component( 4e-13, 5e-7, 5e4, 1.5, 0.72, 3.0 ) } );
   m.description = "a.b.c_d_mc0001.model";
   EXPECT_EQ( mc_composite( QVector<Model>( 12, m ) ).model.description, "a.b.c_d_mcN012.model" );
   const CompositeResult many = mc_composite( QVector<Model>( 1000, m ) );
   EXPECT_EQ( many.model.description, "a.b.c_d_mcN1000.model" );
   expect_close( many.model.components.first().signal_concentration, 3.0 );

   const CompositeResult none = mc_composite( {} );
   ASSERT_EQ( none.diagnostics.size(), 1 );
   EXPECT_EQ( count( none.diagnostics, Issue::EmptyModel, Severity::Error ), 1 );
   const CompositeResult hollow = mc_composite( { m, m, Model(), m, Model() } );
   ASSERT_EQ( hollow.diagnostics.size(), 1 );
   EXPECT_EQ( count( hollow.diagnostics, Issue::EmptyModel, Severity::Error ), 1 );
   EXPECT_EQ( hollow.diagnostics[0].detail, "iteration 3 has no components" );
}

// ---- us_calc_replicate.h, us_calc_replicate_group.h ----

namespace
{
RangeResult member( double concentration, double fraction )
{
   RangeResult r;
   r.range_concentration = concentration;
   r.fraction_percent    = fraction;
   return r;
}

ReplicateItem replicate( double concentration, double fraction )
{
   ReplicateItem r;
   r.type                = "s";
   r.method              = "2DSA-IT";
   r.low                 = 3.0;
   r.high                = 5.0;
   r.integration_value   = 0.5;
   r.target_percent      = 40.0;
   r.tolerance           = 5.0;
   r.range_concentration = concentration;
   r.fraction_percent    = fraction;
   return r;
}
} // namespace

// The sign of the in-range concentration decides, not that of the fraction.
TEST( UsCalcHeaderReplicate, MembersAreChosenByConcentration )
{
   const ReplicateResult r = replicate_summary(
      { member( 0.25, -10.0 ), member( -0.5, 50.0 ), member( 0.0, 0.0 ), member( 1.0, 40.0 ), member( 2.75, 90.0 ) } );
   EXPECT_EQ( r.member_count, 5 );
   EXPECT_EQ( r.used_count, 4 );
   EXPECT_EQ( r.mean_range_concentration, 1.0 );
   EXPECT_EQ( r.mean_fraction_percent, 30.0 );
   expect_close( r.sd_range_concentration, std::sqrt( ( 0.5625 + 1.0 + 0.0 + 3.0625 ) / 4 ) );
   expect_close( r.sd_fraction_percent, std::sqrt( ( 1600.0 + 900.0 + 100.0 + 3600.0 ) / 4 ) );
   ASSERT_EQ( r.diagnostics.size(), 1 );
   EXPECT_EQ( count( r.diagnostics, Issue::NegativeConcentration, Severity::Warning ), 1 );
   EXPECT_TRUE( r.diagnostics[0].detail.startsWith( "member 1 " ) );
}

// Items that were not evaluated are no members and give no warning.
TEST( UsCalcHeaderReplicateGroup, OnlyEvaluatedItemsAreMembers )
{
   ReplicateItem other = replicate( 9.0, 90.0 );
   other.high          = 6.0;
   const auto r        = evaluate_replicate_group( replicate( -1.0, -1.0 ),
                                                   { { replicate( -1.0, -1.0 ), replicate( 0.5, 30.0 ) },
                                                     {},
                                                     { other, replicate( 0.0, 0.0 ) },
                                                     { replicate( 2.5, 90.0 ), replicate( -0.25, 70.0 ) } },
                                            4 );
   EXPECT_EQ( r.summary.member_count, 3 );
   EXPECT_EQ( r.summary.used_count, 3 );
   EXPECT_TRUE( r.summary.diagnostics.isEmpty() );
   expect_close( r.mean_range_concentration, 1.0 );
   expect_close( r.mean_fraction_percent, 40.0 );
   expect_close( r.sd_range_concentration, std::sqrt( ( 0.25 + 1.0 + 2.25 ) / 3 ) );
   expect_close( r.sd_fraction_percent, std::sqrt( ( 100.0 + 1600.0 + 2500.0 ) / 3 ) );
   EXPECT_TRUE( r.passed );
}

// Target and tolerance are the reference's, whatever the members have.
TEST( UsCalcHeaderReplicateGroup, ReferenceSetsTheWindow )
{
   auto passed = []( double fraction )
   {
      ReplicateItem item  = replicate( 0.5, fraction );
      item.target_percent = 80.0;
      item.tolerance      = 60.0;
      return evaluate_replicate_group( replicate( -1.0, -1.0 ), { { item } }, 1 ).passed;
   };
   EXPECT_FALSE( passed( 34.9 ) );
   EXPECT_TRUE( passed( 35.0 ) );
   EXPECT_TRUE( passed( 45.0 ) );
   EXPECT_FALSE( passed( 45.1 ) );
   for ( int listed : { 0, 1, 2, 3 } )
   {
      EXPECT_EQ( evaluate_replicate_group( replicate( -1.0, -1.0 ), {}, listed ).show_sd, listed > 1 );
   }
}

// The wavelength is the whole field after the '.', also when it is no number.
TEST( UsCalcHeaderReplicateGroup, WavelengthField )
{
   const auto layout = replicate_layout( { "2A.Interference", "1A.260", "10B.Interference", "2A.1050", "3A.260" },
                                         { true, true, true, true, false } );
   EXPECT_EQ( layout.channels, QStringList( { "2A", "1A", "10B" } ) );
   ASSERT_EQ( layout.subgroups.size(), 3 );
   EXPECT_EQ( layout.subgroups[0].wavelength, "Interference" );
   EXPECT_EQ( layout.subgroups[0].channels, QStringList( { "2A", "10B" } ) );
   EXPECT_EQ( layout.subgroups[1].wavelength, "260" );
   EXPECT_EQ( layout.subgroups[1].channels, QStringList( { "1A" } ) );
   EXPECT_EQ( layout.subgroups[2].wavelength, "1050" );

   for ( const char* not_run : { "260:280:Interference", "280:260", "230:260:280" } )
   {
      EXPECT_FALSE( replicate_triple_included( "260", not_run, true ) ) << not_run;
   }
   EXPECT_TRUE( replicate_triple_included( "26", "260:280", true ) );
   EXPECT_FALSE( replicate_triple_included( "26", "260:280", false ) );
}

// ---- us_calc_matching.h ----

TEST( UsCalcHeaderMatching, EveryPartInTheSameCase )
{
   const QString it = "GA-run.1A260.ee1_a26_2DSA-CG-IT_000001_i01.model";
   EXPECT_TRUE( method_matches( "IT-2DSA", it ) ); // parts in any order
   EXPECT_TRUE( method_matches( "2DSA-CG-IT", it ) );
   EXPECT_FALSE( method_matches( "2DSA-CG-MC", it ) ); // the last part is missing
   EXPECT_FALSE( method_matches( "GA-CG-IT", it ) );   // the first; the run name does not count
   EXPECT_FALSE( method_matches( "2DSA-MC-IT", it ) ); // the middle
   EXPECT_FALSE( method_matches( "2dsa-it", it ) );
   EXPECT_FALSE( method_matches( "2DSA-it", it ) );

   const QString pc = "run.1A260.ee1_a26_PCSA-SL_000001_i01.model";
   EXPECT_TRUE( method_matches( "GA-PCSA-HL", pc ) ); // any method containing PCSA is PCSA
   EXPECT_FALSE( method_matches( "PCSA-SL", it ) );
   EXPECT_FALSE( method_matches( "pcsa", pc ) );
}

// ---- us_calc_report_item.h ----

// The windows of |fraction - target| <= tolerance are not symmetric in target
// and tolerance.
TEST( UsCalcHeaderReportItem, TargetAndToleranceAreNotInterchangeable )
{
   struct Case
   {
         double target, tolerance;
         bool   half, none; // whether 50 % and 0 % pass
   };
   const Case cases[] = {
      { 80.0, 10.0, false, false }, { 10.0, 80.0, true, true },   { 60.0, 10.0, true, false }, { 60.0, 9.9, false, false },
      { 40.0, 10.0, true, false },  { 39.9, 10.0, false, false }, { 5.0, 10.0, false, true },  { 10.0, 5.0, false, false },
   };
   for ( const Case& c : cases )
   {
      SCOPED_TRACE( QString( "%1 +/- %2" ).arg( c.target ).arg( c.tolerance ).toStdString() );
      const ReportItem half{ "s", "2DSA-IT", 7.0, 9.0, c.target, c.tolerance };
      const ReportItem none{ "s", "2DSA-IT", 10.0, 20.0, c.target, c.tolerance };
      const ReportItem other{ "vbar", "2DSA-IT", 7.0, 9.0, c.target, c.tolerance };
      EXPECT_EQ( evaluate_report_item( four_solutes(), half ).passed, c.half );
      EXPECT_EQ( evaluate_velmwl_item( four_solutes(), half ).passed, c.half );
      EXPECT_EQ( evaluate_report_item( four_solutes(), none ).passed, c.none );
      EXPECT_EQ( evaluate_velmwl_item( four_solutes(), none ).passed, c.none );
      EXPECT_EQ( evaluate_report_item( four_solutes(), other ).passed, c.none );
      EXPECT_EQ( evaluate_velmwl_item( Model(), half ).passed, c.none );
      EXPECT_FALSE( evaluate_velmwl_item( four_solutes(), other ).passed );
   }
}

TEST( UsCalcHeaderReportItem, EachTypeInItsReportUnits )
{
   struct Case
   {
         const char* type;
         double      low, high, sum, mean;
   };
   const Case cases[] = { { "s", 3.0, 7.0, 7.0, 38.0 / 7 * 1e-13 },
                          { "D", 3.0, 7.0, 13.0, 62.0 / 13 * 1e-7 },
                          { "MW", 20.0, 70.0, 9.0, 510000.0 / 9 },
                          { "f/f0", 1.0, 2.0, 11.0, 19.1 / 11 } };
   for ( const Case& c : cases )
   {
      SCOPED_TRACE( c.type );
      const ReportItem       item{ c.type, "2DSA-IT", c.low, c.high, 0.0, 0.0 };
      const ReportItemResult r = evaluate_report_item( four_solutes(), item );
      EXPECT_TRUE( r.range_type );
      EXPECT_EQ( r.total_concentration, 16.0 );
      EXPECT_EQ( r.range_concentration, c.sum );
      EXPECT_EQ( r.fraction_percent, c.sum / 16 * 100 );
      expect_close( r.within_range_mean, c.mean );
      const VelMwlItemResult v = evaluate_velmwl_item( four_solutes(), item );
      EXPECT_TRUE( v.supported );
      EXPECT_EQ( v.fraction_percent, c.sum / 16 * 100 );
      EXPECT_EQ( v.range.range_concentration, c.sum );
   }
}

// ---- us_calc_report_lookup.h ----

// "Integration" and "Intensity" start alike.
TEST( UsCalcHeaderReportLookup, EachKeywordShowsOnlyItsRow )
{
   const QString names[] = { "Total Concentration", "RMSD Limit",     "Experiment Duration",
                             "Minimum Intensity",   "Loading Volume", "Integration Results" };
   for ( int shown = 0; shown < 6; ++shown )
   {
      QMap<QString, QString> parts;
      for ( int i = 0; i < 6; ++i )
      {
         parts[names[i]] = i == shown ? "1" : "0";
      }
      const MaskRows rows     = mask_rows( parts );
      const bool     actual[] = { rows.total_concentration, rows.rmsd,           rows.experiment_duration,
                                  rows.minimum_intensity,   rows.loading_volume, rows.integration_results };
      for ( int i = 0; i < 6; ++i )
      {
         EXPECT_EQ( actual[i], i == shown ) << names[shown] << " " << names[i];
      }
      EXPECT_EQ( rows.comparison_section(), shown != 5 );
   }
   EXPECT_TRUE( mask_rows( { { "RMSD", "-1" } } ).rmsd );
   EXPECT_FALSE( mask_rows( { { "RMSD", "" } } ).rmsd );
}

TEST( UsCalcHeaderReportLookup, PartsByPosition )
{
   const auto p = parse_model_description( "run_x.3B2305.ee7_a99_PCSA-HL-CG_000004_i02.model" );
   EXPECT_TRUE( p.ok );
   EXPECT_EQ( p.triple, "3B2305" );
   EXPECT_EQ( p.cell, "3" );
   EXPECT_EQ( p.wavelength, "230" );
   EXPECT_EQ( p.analysis, "a99_PCSA-HL-CG_000004_i02" );
   EXPECT_EQ( p.model_name, "PCSA" );

   const auto none = parse_model_description( "run.3B230.ee7_a99.model" );
   EXPECT_FALSE( none.ok );
   for ( const QString& part : { none.triple, none.cell, none.wavelength, none.analysis, none.model_name } )
   {
      EXPECT_TRUE( part.isEmpty() );
   }
}

TEST( UsCalcHeaderReportLookup, ChannelNameIsBeforeTheFirstColon )
{
   const QStringList descriptions = { "1A:UV/vis.:2A", "2A:UV/vis.:1A", "1A:Interf.:x", "2B", "2A:Interf.:x" };
   EXPECT_EQ( report_channel_index( descriptions, "2A260", false, false ), 1 );
   EXPECT_EQ( report_channel_index( descriptions, "2B260", false, false ), 3 );
   EXPECT_EQ( report_channel_index( descriptions, "1A660", true, false ), 2 );
   EXPECT_EQ( report_channel_index( descriptions, "2A660", true, false ), 4 );
   EXPECT_EQ( report_channel_index( descriptions, "2S660", true, true ), 4 );
   EXPECT_EQ( report_channel_index( descriptions, "2A260", false, true ), -1 ); // named "2S" when simulated
   EXPECT_EQ( report_channel_index( descriptions, "2B260", false, true ), 3 );
}

TEST( UsCalcHeaderReportLookup, IntensityAndMaskNames )
{
   const QMap<QString, QString> three = { { "280", "2000" }, { "230", "500.5" }, { "2A", "7" } };
   EXPECT_EQ( triple_intensity( three, "1A230" ), 500.5 );
   EXPECT_EQ( triple_intensity( three, "1A280" ), 2000.0 );
   EXPECT_EQ( triple_intensity( three, "2A280" ), 2000.0 ); // "280" comes before "2A"
   EXPECT_EQ( triple_intensity( three, "2A260" ), 7.0 );
   EXPECT_EQ( mask_triple( "2A660", true ), "2AInterference" );
   EXPECT_EQ( mask_triple( "2A280", true ), "2A280" );
}

// ---- us_calc_run_checks.h ----

TEST( UsCalcHeaderRunChecks, ValueTargetAndToleranceOfEachCheck )
{
   struct Case
   {
         RunCheckResult result;
         ToleranceRule  rule;
         double         value, target, tolerance;
         bool           passed;
   };
   const auto relative = ToleranceRule::RelativePercentOfTarget;
   const auto units    = ToleranceRule::AbsoluteUnits;
   const Case cases[]  = {
      // 1/4 of the loading:  0.2 +/- 10 %; the tolerance is not scaled
      { check_total_concentration( 0.21, 0.8, 0.25, 10.0 ), relative, 0.21, 0.2, 10.0, true },
      { check_total_concentration( 0.23, 0.8, 0.25, 10.0 ), relative, 0.23, 0.2, 10.0, false },
      { check_total_concentration( 3.7, 0.8, 4.0, 10.0 ), relative, 3.7, 3.2, 10.0, false },
      { check_experiment_duration( 5000.0, 6000.0, 20.0 ), relative, 5000.0, 6000.0, 20.0, true },
      { check_experiment_duration( 4700.0, 6000.0, 20.0 ), relative, 4700.0, 6000.0, 20.0, false },
      { check_rmsd( 0.001, 0.003 ), ToleranceRule::UpperLimit, 0.001, 0.003, 0.0, true },
      { check_rmsd( 0.003, 0.001 ), ToleranceRule::UpperLimit, 0.003, 0.001, 0.0, false },
      { check_minimum_intensity( 900.0, 800.0 ), ToleranceRule::ExclusiveMinimum, 900.0, 800.0, 0.0, true },
      { check_minimum_intensity( 800.0, 900.0 ), ToleranceRule::ExclusiveMinimum, 800.0, 900.0, 0.0, false },
      { check_loading_volume( 400.0, 450.0, 15.0 ), relative, 400.0, 450.0, 15.0, true },
      { check_loading_volume( 380.0, 450.0, 15.0 ), relative, 380.0, 450.0, 15.0, false },
      { check_run_duration( 90.0, 6000.0, 12.0 ), relative, 5400.0, 6000.0, 12.0, true },
      { check_run_duration( 85.0, 6000.0, 12.0 ), relative, 5100.0, 6000.0, 12.0, false },
      { check_temperature( 4.25, 4.5 ), units, 4.25, 4.5, 0.5, true },
      { check_temperature( 5.25, 4.5 ), units, 5.25, 4.5, 0.5, false },
      { check_speed( 2997.0, 3000.0 ), units, 2997.0, 3000.0, 4.0, true },
      { check_speed( 3005.0, 3000.0 ), units, 3005.0, 3000.0, 4.0, false },
   };
   for ( const Case& c : cases )
   {
      SCOPED_TRACE( c.value );
      EXPECT_EQ( c.result.check.rule, c.rule );
      EXPECT_EQ( c.result.value, c.value );
      EXPECT_EQ( c.result.check.target, c.target );
      EXPECT_EQ( c.result.check.tolerance, c.tolerance );
      EXPECT_EQ( c.result.passed, c.passed );
   }
}

// The desktop names the sources without an intensity in full.
TEST( UsCalcHeaderRunChecks, IntensityRowBySourceName )
{
   EXPECT_FALSE( minimum_intensity_shown( "dataDiskAUC:Absorbance", false ) );
   EXPECT_FALSE( minimum_intensity_shown( "dataDiskAUC:PseudoAbsorbance", false ) );
   EXPECT_TRUE( minimum_intensity_shown( "INSTRUMENT Absorbance", false ) );
   EXPECT_TRUE( minimum_intensity_shown( "PseudoAbsorbance", false ) );
   EXPECT_TRUE( minimum_intensity_shown( "", false ) );
   EXPECT_FALSE( minimum_intensity_shown( "", true ) );
}

TEST( UsCalcHeaderRunChecks, RotorAndDuration )
{
   EXPECT_EQ( run_duration_target( 100.0, 3000.0, 400.0 ), 107.5 );
   EXPECT_EQ( rotor_stretch( 0.5, -0.25, 6.0 ), -6.0 );
   EXPECT_EQ( rotor_stretch( -0.25, 0.5, 6.0 ), 16.5 );
   // A 1 cm path and 360 degrees:  1000 pi ( b^2 - m^2 )
   expect_close( loading_volume( 6.5, 0.5, 6.0, 1.0, 360.0 ), 13000.0 * M_PI );
   expect_close( loading_volume( 6.5, 0.5, 6.0, 0.25, 90.0 ), 812.5 * M_PI );
}

// ---- us_calc_version.h ----

// Each result names the rule and the version that made it.
TEST( UsCalcHeaderVersion, ResultsCarryTheCurrentVersion )
{
   const Model                     m = four_solutes();
   const ReportItem                item{ "s", "2DSA-IT", 3.0, 7.0, 0.0, 0.0 };
   const QVector<AlgorithmVersion> made = {
      range_summary( m, { Quantity::Sedimentation, 3.0, 7.0 } ).algorithm,
      model_means( m ).algorithm,
      replicate_summary( {} ).algorithm,
      mc_composite( {} ).algorithm,
      integral_distribution( Model(), DistributionAxis::Sedimentation ).algorithm,
      weighted_statistics( {}, {}, StatisticsConvention::MonteCarloIterations ).algorithm,
      evaluate_report_item( m, item ).algorithm,
      evaluate_velmwl_item( m, item ).algorithm,
      evaluate_replicate_group( replicate( 1.0, 1.0 ), {}, 1 ).algorithm,
   };
   const QStringList names      = { "range_summary", "range_summary",         "replicate_summary",
                                    "mc_composite",  "integral_distribution", "weighted_statistics",
                                    "report_item",   "velmwl_report_item",    "report_replicate_group" };
   const int         versions[] = { 1, 1, 1, 1, 1, 1, 1, 1, 2 };
   ASSERT_EQ( made.size(), names.size() );
   for ( int i = 0; i < names.size(); ++i )
   {
      EXPECT_EQ( made[i].name, names[i] );
      EXPECT_EQ( made[i].version, versions[i] ) << names[i].toStdString();
      EXPECT_FALSE( made[i].description.isEmpty() );
   }
   const AlgorithmVersion unknown = algorithm( "Range_Summary" );
   EXPECT_TRUE( unknown.name.isEmpty() );
   EXPECT_EQ( unknown.version, 0 );
}
