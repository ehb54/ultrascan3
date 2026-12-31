//! \file test_us_calc_fixtures.cpp
// The US_Calc reporting calculations against the calculation fixtures.
//
// fixtures/expected/reporting.json holds every fixture model as the
// calculations receive it and the expected results from calc_oracle.py,
// which are exact for those inputs.  The tolerances come from
// fixtures/expected/tolerances.json.

#include <gtest/gtest.h>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QVector>
#include <QtNumeric>

#include <algorithm>
#include <cmath>

#include "us_calc_composite.h"
#include "us_calc_integral.h"
#include "us_calc_matching.h"
#include "us_calc_range.h"
#include "us_calc_replicate.h"
#include "us_calc_replicate_group.h"
#include "us_calc_report_item.h"
#include "us_calc_smoothing.h"
#include "us_calc_test_print.h"
#include "us_calc_tolerance.h"
#include "us_calc_units.h"

using namespace US_Calc;
using namespace US_Calc::Gmp;

namespace
{
QJsonObject readJson( const QString& name )
{
   QFile file( QStringLiteral( CALC_FIXTURE_DIR ) + "/" + name );
   if ( !file.open( QIODevice::ReadOnly ) )
   {
      ADD_FAILURE() << "cannot read " << name;
      return QJsonObject();
   }
   return QJsonDocument::fromJson( file.readAll() ).object();
}

struct Tolerances
{
      double sums_rel;
      double fraction_abs;
      double means_rel;
      double sd_abs_of_mean;
};

Tolerances tolerances()
{
   const QJsonObject t = readJson( "expected/tolerances.json" );
   return { t["sums"].toObject()["relative"].toDouble(),
            t["fractions_percent"].toObject()["absolute_percentage_points"].toDouble(),
            t["weighted_means"].toObject()["relative"].toDouble(),
            t["standard_deviations"].toObject()["absolute_relative_to_mean"].toDouble() };
}

bool nearRel( double actual, double expected, double rel )
{
   return std::fabs( actual - expected ) <= rel * std::fabs( expected ) + 1e-300;
}

Model toModel( const QJsonObject& m )
{
   Model model;
   model.description = m["description"].toString();
   for ( const QJsonValue& v : m["components"].toArray() )
   {
      const QJsonArray a = v.toArray();
      Component        c;
      c.s                    = a[0].toDouble();
      c.D                    = a[1].toDouble();
      c.mw                   = a[2].toDouble();
      c.f                    = a[3].toDouble();
      c.f_f0                 = a[4].toDouble();
      c.vbar20               = a[5].toDouble();
      c.signal_concentration = a[6].toDouble();
      model.components.push_back( c );
   }
   return model;
}

// The report item a range result refers to.
QJsonObject itemFor( const QJsonObject& items, const QJsonObject& result )
{
   const QString sample = result["sample"].toString();
   const int     index  = result["item"].toInt();
   if ( sample == "edge" )
   {
      return items["edge"].toArray()[index].toObject();
   }
   return items["samples"].toObject()[sample].toObject()["items"].toArray()[index].toObject();
}

Range toRange( const QJsonObject& item )
{
   const QString type = item["type"].toString();
   Range         range;
   range.quantity = quantity_from_report_type( type ); // "vbar":  PartialSpecificVolume, not a range type
   range.low      = item["low"].toDouble();
   range.high     = item["high"].toDouble();
   return range;
}

bool hasIssue( const QVector<Diagnostic>& d, Issue issue )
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

class UsCalcFixtures : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         expected = readJson( "expected/reporting.json" );
         items    = readJson( "report_items.json" );
         tol      = tolerances();
         ASSERT_FALSE( expected.isEmpty() );
         ASSERT_FALSE( items.isEmpty() );
         const QJsonObject models = expected["models"].toObject();
         for ( auto it = models.begin(); it != models.end(); ++it )
         {
            inputs[it.key()] = toModel( it.value().toObject() );
         }
      }

      QJsonObject          expected;
      QJsonObject          items;
      Tolerances           tol{};
      QMap<QString, Model> inputs;

      // The input model of a fixture key; a missing key fails the test.
      Model                input( const QString& key ) const
      {
         EXPECT_TRUE( inputs.contains( key ) ) << "no fixture model " << key;
         return inputs.value( key );
      }
};
} // namespace

TEST_F( UsCalcFixtures, RangeSummariesMatchTheOracle )
{
   int checked = 0;
   for ( const QJsonValue& v : expected["ranges"].toArray() )
   {
      const QJsonObject e    = v.toObject();
      const QString     key  = e["model"].toString();
      const QJsonObject item = itemFor( items, e );
      SCOPED_TRACE( key + " item " + QString::number( e["item"].toInt() ) + " (" + e["sample"].toString() + ")" );
      const Model model = input( key );

      EXPECT_EQ( method_matches( item["method"].toString(), model.description ), e["matched"].toBool() );

      const RangeResult r = range_summary( model, toRange( item ) );
      if ( !e["supported"].toBool() )
      {
         EXPECT_TRUE( hasIssue( r.diagnostics, Issue::UnsupportedQuantity ) );
         EXPECT_TRUE( qIsNaN( r.fraction_percent ) );
         ++checked;
         continue;
      }

      EXPECT_EQ( static_cast<int>( r.selected_count ), e["selected"].toInt() );
      EXPECT_TRUE( nearRel( r.total_concentration, e["C"].toDouble(), tol.sums_rel ) );
      EXPECT_TRUE( nearRel( r.range_concentration, e["R"].toDouble(), tol.sums_rel ) );

      if ( e["fraction"].isNull() )
      {
         EXPECT_FALSE( std::isfinite( r.fraction_percent ) );
         EXPECT_TRUE( hasIssue( r.diagnostics, Issue::ZeroTotal ) || hasIssue( r.diagnostics, Issue::EmptyModel ) );
      }
      else
      {
         ASSERT_FALSE( qIsNaN( r.fraction_percent ) );
         EXPECT_LE( std::fabs( r.fraction_percent - e["fraction"].toDouble() ), tol.fraction_abs );
         // The legacy double arithmetic in the legacy order
         EXPECT_EQ( r.fraction_percent, e["fraction_double"].toDouble() );
         if ( e.contains( "pass_pp" ) && !e["pass_pp"].isNull() )
         {
            const ToleranceCheck check{ ToleranceRule::AbsolutePercentagePoints,
                                        item["target"].toDouble(),
                                        item["tolerance"].toDouble() };
            EXPECT_EQ( passes( r.fraction_percent, check ), e["pass_pp"].toBool() );
         }
      }

      if ( e["within_mean"].isNull() )
      {
         EXPECT_FALSE( std::isfinite( r.within_range_mean ) );
      }
      else
      {
         ASSERT_FALSE( qIsNaN( r.within_range_mean ) );
         EXPECT_TRUE( nearRel( r.within_range_mean, e["within_mean"].toDouble(), tol.means_rel ) );
      }
      ++checked;
   }
   EXPECT_EQ( checked, expected["ranges"].toArray().size() );
}

// Each report item on each fixture model, as the reporter's Integration
// Results row:  the fraction (0 for a type that is not a range type), the
// pass/fail in percentage points and whether the item applies to the model.
TEST_F( UsCalcFixtures, ReportItemsMatchTheOracle )
{
   int checked = 0;
   for ( const QJsonValue& v : expected["ranges"].toArray() )
   {
      const QJsonObject e    = v.toObject();
      const QString     key  = e["model"].toString();
      const QJsonObject item = itemFor( items, e );
      SCOPED_TRACE( key + " item " + QString::number( e["item"].toInt() ) + " (" + e["sample"].toString() + ")" );
      const Model            model = input( key );
      const ReportItemResult r     = evaluate_report_item( model,
                                                           { item["type"].toString(),
                                                             item["method"].toString(),
                                                             item["low"].toDouble(),
                                                             item["high"].toDouble(),
                                                             item["target"].toDouble(),
                                                             item["tolerance"].toDouble() } );
      EXPECT_EQ( r.range_type, e["supported"].toBool() );
      EXPECT_EQ( any_method_matches( { item["method"].toString() }, model.description ), e["matched"].toBool() );
      if ( e["fraction"].isNull() )
      {
         EXPECT_FALSE( std::isfinite( r.fraction_percent ) );
         EXPECT_FALSE( r.passed );
      }
      else
      {
         EXPECT_EQ( r.fraction_percent, e["fraction_double"].toDouble() );
      }
      if ( e.contains( "pass_pp" ) && !e["pass_pp"].isNull() )
      {
         EXPECT_EQ( r.passed, e["pass_pp"].toBool() );
      }

      // The same item in a VELOCITY-MWL table:  n/a for an unsupported
      // type, 0 when the total is not positive.
      const VelMwlItemResult w = evaluate_velmwl_item( model,
                                                       { item["type"].toString(),
                                                         item["method"].toString(),
                                                         item["low"].toDouble(),
                                                         item["high"].toDouble(),
                                                         item["target"].toDouble(),
                                                         item["tolerance"].toDouble() } );
      EXPECT_EQ( w.supported, e["supported"].toBool() || model.components.isEmpty() );
      if ( e.contains( "fraction_velmwl" ) )
      {
         EXPECT_LE( std::fabs( w.fraction_percent - e["fraction_velmwl"].toDouble() ), tol.fraction_abs );
      }
      ++checked;
   }
   EXPECT_EQ( checked, 552 );
}

TEST_F( UsCalcFixtures, WholeModelMeansMatchTheOracle )
{
   const QJsonObject models = expected["models"].toObject();
   for ( auto it = models.begin(); it != models.end(); ++it )
   {
      SCOPED_TRACE( it.key() );
      const QJsonObject e = it.value().toObject();
      const ModelMeans  m = model_means( input( it.key() ) );
      EXPECT_EQ( static_cast<int>( m.component_count ), e["ncomp"].toInt() );
      EXPECT_TRUE( nearRel( m.total_concentration, e["C"].toDouble(), tol.sums_rel ) );
      const std::pair<const char*, double> means[] = {
         { "mean_s", m.s }, { "mean_D", m.D }, { "mean_mw", m.mw }, { "mean_f_f0", m.f_f0 }, { "mean_vbar20", m.vbar20 }
      };
      for ( const auto& mean : means )
      {
         if ( e[mean.first].isNull() )
         {
            EXPECT_FALSE( std::isfinite( mean.second ) ) << mean.first;
         }
         else
         {
            ASSERT_FALSE( qIsNaN( mean.second ) ) << mean.first;
            EXPECT_TRUE( nearRel( mean.second, e[mean.first].toDouble(), tol.means_rel ) ) << mean.first;
         }
      }
   }
}

TEST_F( UsCalcFixtures, TotalConcentrationChecksMatchTheOracle )
{
   for ( const QJsonValue& v : expected["total_concentration"].toArray() )
   {
      const QJsonObject e = v.toObject();
      SCOPED_TRACE( e["model"].toString() );
      const double         c = model_means( input( e["model"].toString() ) ).total_concentration;
      const ToleranceCheck check{ ToleranceRule::RelativePercentOfTarget, e["target"].toDouble(), e["tolerance"].toDouble() };
      EXPECT_EQ( passes( c, check ), e["pass_relative"].toBool() );
   }
}

TEST_F( UsCalcFixtures, ReplicateGroupsMatchTheOracle )
{
   const QJsonArray groups = items["replicate_groups"].toArray();
   const QJsonArray exp    = expected["replicates"].toArray();
   ASSERT_EQ( groups.size(), exp.size() );
   const QJsonObject models = expected["models"].toObject();
   for ( int g = 0; g < groups.size(); ++g )
   {
      SCOPED_TRACE( "group " + QString::number( g ) );
      const QJsonObject group = groups[g].toObject();
      const QJsonObject e     = exp[g].toObject();
      const QJsonObject item  = group["item"].toObject();
      QStringList       cases;
      for ( const QJsonValue& c : group["cases"].toArray() )
      {
         cases << c.toString();
      }
      // The oracle uses the reporter's representation of each member, in
      // sorted key order.
      QVector<RangeResult> members;
      for ( auto it = models.begin(); it != models.end(); ++it )
      {
         if ( cases.contains( it.key().section( '/', 0, 0 ) ) && it.value().toObject()["reporter"].toBool() )
         {
            members.push_back( range_summary( inputs.value( it.key() ), toRange( item ) ) );
         }
      }
      const ReplicateResult r = replicate_summary( members );
      ASSERT_EQ( static_cast<int>( r.used_count ), e["n"].toInt() );
      ASSERT_FALSE( qIsNaN( r.mean_fraction_percent ) );
      EXPECT_TRUE( nearRel( r.mean_range_concentration, e["R_mean"].toDouble(), tol.sums_rel ) );
      EXPECT_LE( std::fabs( r.mean_fraction_percent - e["fraction_mean"].toDouble() ), tol.fraction_abs );
      EXPECT_LE( std::fabs( r.sd_range_concentration - e["R_sd"].toDouble() ),
                 tol.sd_abs_of_mean * std::fabs( e["R_mean"].toDouble() ) );
      EXPECT_LE( std::fabs( r.sd_fraction_percent - e["fraction_sd"].toDouble() ),
                 tol.sd_abs_of_mean * std::fabs( e["fraction_mean"].toDouble() ) );
      const ToleranceCheck check{ ToleranceRule::RelativePercentOfTarget, item["target"].toDouble(), item["tolerance"].toDouble() };
      EXPECT_EQ( passes( r.mean_fraction_percent, check ), e["pass_relative"].toBool() );

      // The reporter's path:  each member channel's item evaluated on its
      // model (distrib_info), then the subgroup (one channel per member).
      ReplicateItem reference;
      reference.type              = item["type"].toString();
      reference.method            = item["method"].toString();
      reference.low               = item["low"].toDouble();
      reference.high              = item["high"].toDouble();
      reference.integration_value = item["integration"].toDouble();
      reference.target_percent    = item["target"].toDouble();
      reference.tolerance         = item["tolerance"].toDouble();
      QVector<QVector<ReplicateItem>> channels;
      for ( auto it = models.begin(); it != models.end(); ++it )
      {
         if ( cases.contains( it.key().section( '/', 0, 0 ) ) && it.value().toObject()["reporter"].toBool() )
         {
            const ReportItemResult evaluated = evaluate_report_item(
               inputs.value( it.key() ),
               { reference.type, reference.method, reference.low, reference.high, reference.target_percent, reference.tolerance } );
            ReplicateItem member       = reference;
            member.range_concentration = evaluated.range_concentration;
            member.fraction_percent    = evaluated.fraction_percent;
            channels.push_back( { member } );
         }
      }
      const ReplicateGroupResult averaged = evaluate_replicate_group( reference, channels, channels.size() );
      EXPECT_EQ( averaged.summary.used_count, e["n"].toInt() );
      EXPECT_EQ( averaged.mean_fraction_percent, r.mean_fraction_percent );
      EXPECT_EQ( averaged.sd_fraction_percent, r.sd_fraction_percent );
      EXPECT_EQ( averaged.mean_range_concentration, r.mean_range_concentration );
      EXPECT_TRUE( averaged.show_sd );
      ASSERT_TRUE( e["pass_pp"].isBool() );
      EXPECT_EQ( averaged.passed, e["pass_pp"].toBool() );
   }
}

// US_Calc reproduces the smoothing captured from US_Math2
// (fixtures/expected/legacy_smoothing.json) within the legacy series
// tolerance.  The capture was made without contraction (us_calc_fp.h); the
// tolerance also covers a build of the legacy code that fuses multiply-adds,
// which differs from it by at most 3.6e-16 relative.
TEST( UsCalcLegacyCaptures, SmoothingMatchesTheCapture )
{
   const QJsonObject captured = readJson( "expected/legacy_smoothing.json" );
   ASSERT_FALSE( captured.isEmpty() );
   for ( auto it = captured.begin(); it != captured.end(); ++it )
   {
      SCOPED_TRACE( it.key() );
      // Keys are n<points>_smooth<width>; the series is (i*i % 7) + 0.25*i.
      const int       n      = it.key().section( '_', 0, 0 ).mid( 1 ).toInt();
      const int       smooth = it.key().section( '_', 1, 1 ).mid( 6 ).toInt();
      QVector<double> values;
      for ( int i = 0; i < n; ++i )
      {
         values.push_back( ( i * i % 7 ) + 0.25 * i );
      }
      EXPECT_TRUE( gaussian_smoothing( values, smooth ).empty() );
      const QJsonArray expected = it.value().toArray();
      ASSERT_EQ( static_cast<int>( values.size() ), expected.size() );
      for ( int i = 0; i < expected.size(); ++i )
      {
         EXPECT_NEAR( values[i], expected[i].toDouble(), 1e-12 * std::fabs( expected[i].toDouble() ) + 1e-300 ) << "index " << i;
      }
   }
}

// Each Monte Carlo fixture's composite equals the one US_Model::load built
// before US_Calc replaced it (checked by calc_oracle.py against legacy_models.json).
TEST_F( UsCalcFixtures, CompositesMatchTheFixtures )
{
   int composites = 0;
   for ( auto entry = inputs.cbegin(); entry != inputs.cend(); ++entry )
   {
      const QString& key = entry.key();
      if ( !key.endsWith( "#composite" ) )
      {
         continue;
      }
      SCOPED_TRACE( key );
      const QString  file = key.left( key.size() - 10 );
      QVector<Model> iterations;
      for ( int it = 1; inputs.contains( file + "#iter" + QString::number( it ) ); ++it )
      {
         iterations << inputs.value( file + "#iter" + QString::number( it ) );
      }
      ASSERT_GE( iterations.size(), 2 );
      const CompositeResult r        = mc_composite( iterations );
      const Model&          expected = entry.value();
      ASSERT_TRUE( r.diagnostics.empty() );
      EXPECT_EQ( r.model.description, expected.description );
      ASSERT_EQ( r.model.components.size(), expected.components.size() );
      for ( int i = 0; i < expected.components.size(); ++i )
      {
         const Component& a = r.model.components[i];
         const Component& e = expected.components[i];
         EXPECT_EQ( a.s, e.s ) << i;
         EXPECT_EQ( a.D, e.D ) << i;
         EXPECT_EQ( a.mw, e.mw ) << i;
         EXPECT_EQ( a.f, e.f ) << i;
         EXPECT_EQ( a.f_f0, e.f_f0 ) << i;
         EXPECT_EQ( a.vbar20, e.vbar20 ) << i;
         EXPECT_EQ( a.signal_concentration, e.signal_concentration ) << i;
      }
      ++composites;
   }
   EXPECT_EQ( composites, 3 );
}

TEST( UsCalcComposite, InvalidIterations )
{
   EXPECT_TRUE( has_error( mc_composite( {} ).diagnostics ) );
   Model one;
   one.components.push_back( Component{ 4.5e-13, 5e-7, 75000.0, 0.0, 1.6, 0.72, 0.5 } );
   Model empty;
   EXPECT_TRUE( has_error( mc_composite( { one, empty } ).diagnostics ) );
}

// f/f0 varies and vbar is constant:  the key's second field is f/f0, so
// solutes differing only in f/f0 stay apart and equal ones merge.
TEST( UsCalcComposite, MergesByKeyAndAverages )
{
   Model a, b;
   a.description           = "run.1A260.e1_a2611090000_2DSA-MC_000001_mc0001.model";
   a.components            = { Component{ 4.5e-13, 5e-7, 75000.0, 0.0, 1.6, 0.72, 0.4 },
                               Component{ 4.5e-13, 4e-7, 90000.0, 0.0, 1.9, 0.72, 0.2 } };
   b.description           = "run.1A260.e1_a2611090000_2DSA-MC_000001_mc0002.model";
   b.components            = { Component{ 4.5e-13, 5.1e-7, 75001.0, 0.0, 1.6, 0.72, 0.6 } };
   const CompositeResult r = mc_composite( { a, b } );
   ASSERT_TRUE( r.diagnostics.empty() );
   ASSERT_EQ( r.model.components.size(), 2 );
   EXPECT_DOUBLE_EQ( r.model.components[0].signal_concentration, ( 0.4 + 0.6 ) / 2 );
   EXPECT_EQ( r.model.components[0].D, 5.1e-7 ); // from the last match
   EXPECT_EQ( r.source_index[0], 2 );
   EXPECT_DOUBLE_EQ( r.model.components[1].signal_concentration, 0.2 / 2 );
   EXPECT_EQ( r.model.description, "run.1A260.e1_a2611090000_2DSA-MC_000001_mcN002.model" );
}

namespace
{
const std::pair<const char*, DistributionAxis> kAxes[] = { { "s", DistributionAxis::Sedimentation },
                                                           { "ff0", DistributionAxis::FrictionalRatio },
                                                           { "mw", DistributionAxis::MolecularWeight },
                                                           { "D", DistributionAxis::Diffusion },
                                                           { "vbar", DistributionAxis::PartialSpecificVolume },
                                                           { "Rh", DistributionAxis::HydrodynamicRadius } };

const QVector<double>&                         series( const IntegralDistribution& d, DistributionAxis axis )
{
   switch ( axis )
   {
      case DistributionAxis::Sedimentation:
         return d.s;
      case DistributionAxis::FrictionalRatio:
         return d.f_f0;
      case DistributionAxis::MolecularWeight:
         return d.mw;
      case DistributionAxis::Diffusion:
         return d.D;
      case DistributionAxis::PartialSpecificVolume:
         return d.vbar20;
      case DistributionAxis::HydrodynamicRadius:
         return d.rh;
   }
   return d.s;
}
} // namespace

// Without duplicate solutes the corrected distribution is the one US_Integral
// drew (fixtures/expected/legacy_integral.json), on every axis.
TEST_F( UsCalcFixtures, IntegralDistributionsMatchUsIntegral )
{
   const QJsonObject captured = readJson( "expected/legacy_integral.json" );
   const double      rel      = readJson( "expected/tolerances.json" )["legacy_series"].toObject()["relative"].toDouble();
   int               compared = 0;
   for ( auto it = captured.begin(); it != captured.end(); ++it )
   {
      // Single models only; "overlay/..." entries combine them.
      QString file = it.key();
      if ( file.startsWith( "overlay/" ) || file.contains( "duplicates" ) )
      {
         continue;
      }
      QString key = file.startsWith( "edge/" ) ? file : file.mid( 7 ); // drop "models/"
      key += inputs.contains( key + "#composite" ) ? "#composite" : "#model";
      SCOPED_TRACE( key );
      const Model model = input( key );
      for ( const auto& axis : kAxes )
      {
         const QJsonObject curve = it.value().toObject()[axis.first].toArray()[0].toObject();
         const QJsonArray  xs    = curve["x"].toArray();
         const QJsonArray  ys    = curve["y"].toArray();
         const auto        d     = integral_distribution( model, axis.second );
         ASSERT_TRUE( d.diagnostics.empty() || !has_error( d.diagnostics ) ) << axis.first;
         const QVector<double>& x = series( d, axis.second );
         ASSERT_EQ( static_cast<int>( x.size() ), xs.size() ) << axis.first;
         for ( int i = 0; i < xs.size(); ++i )
         {
            EXPECT_NEAR( x[i], xs[i].toDouble(), rel * std::fabs( xs[i].toDouble() ) + 1e-300 ) << axis.first << " " << i;
            EXPECT_NEAR( d.boundary_fractions[i], ys[i].toDouble(), 1e-15 ) << axis.first << " " << i;
         }
      }
      ++compared;
   }
   EXPECT_EQ( compared, 14 ); // 11 fitted and 3 edge models without duplicates
}

// With duplicates the result is corrected:  the three equal solutes
// at 4.5 S (0.2 + 0.2 + 0.1) and the different one (0.1) give 60 % at 4.5 S
// and the solute at 6.0 S the remaining 40 %, whatever the order.
TEST_F( UsCalcFixtures, IntegralDistributionMergesDuplicates )
{
   const Model model    = input( "edge/edge_duplicates_ties.model.xml#model" );
   Model       reversed = model;
   std::reverse( reversed.components.begin(), reversed.components.end() );
   for ( const Model* m : QVector<const Model*>{ &model, &reversed } )
   {
      const auto d = integral_distribution( *m, DistributionAxis::Sedimentation );
      ASSERT_FALSE( has_error( d.diagnostics ) );
      for ( int i = 0; i < d.s.size(); ++i )
      {
         // The level on the boundary itself (0.6) is decided by rounding.
         if ( std::fabs( d.boundary_fractions[i] - 0.6 ) < 1e-9 )
         {
            continue;
         }
         EXPECT_DOUBLE_EQ( d.s[i], d.boundary_fractions[i] < 0.6 ? 4.5 : 6.0 ) << i;
      }
   }
   const auto a = integral_distribution( model, DistributionAxis::Diffusion );
   const auto b = integral_distribution( reversed, DistributionAxis::Diffusion );
   EXPECT_EQ( a.D, b.D );
   // Every solute has vbar 0.72; averaging three of them would give
   // 0.7200000000000001.
   for ( const double v : a.vbar20 )
   {
      EXPECT_EQ( v, 0.72 );
   }
}

// Duplicates with different vbar get the average; a shared vbar or radius
// is kept exactly.  Completing the coefficients from vbar would make the
// first two components different solutes, so they give s alone, which has
// no pair to complete from and keeps the values as given.
TEST( UsCalcIntegral, DuplicatesAverageOnlyDifferingValues )
{
   Model model;
   model.components = { Component{ 4.5e-13, 0, 0, 0, 0, 0.70, 0.5 }, Component{ 4.5e-13, 0, 0, 0, 0, 0.74, 0.5 } };
   const auto d     = integral_distribution( model, DistributionAxis::Sedimentation );
   ASSERT_FALSE( has_error( d.diagnostics ) );
   ASSERT_FALSE( d.vbar20.isEmpty() );
   for ( int i = 0; i < d.vbar20.size(); ++i )
   {
      EXPECT_EQ( d.vbar20[i], ( 0.70 + 0.74 ) / 2 ) << i;
   }

   Model same;
   same.components = { Component{ 4.5e-13, 5e-7, 75000.0, 0, 1.6, 0.72, 0.4 },
                       Component{ 4.5e-13, 5e-7, 75000.0, 0, 1.6, 0.72, 0.3 },
                       Component{ 4.5e-13, 5e-7, 75000.0, 0, 1.6, 0.72, 0.3 } };
   Model one;
   one.components    = { Component{ 4.5e-13, 5e-7, 75000.0, 0, 1.6, 0.72, 1.0 } };
   const auto merged = integral_distribution( same, DistributionAxis::Sedimentation );
   const auto single = integral_distribution( one, DistributionAxis::Sedimentation );
   ASSERT_FALSE( has_error( merged.diagnostics ) );
   ASSERT_FALSE( has_error( single.diagnostics ) );
   EXPECT_EQ( merged.vbar20, single.vbar20 );
   EXPECT_EQ( merged.rh, single.rh );
   for ( const double v : merged.vbar20 )
   {
      EXPECT_EQ( v, 0.72 );
   }
}

TEST( UsCalcIntegral, InvalidInputs )
{
   EXPECT_TRUE( has_error( integral_distribution( Model(), DistributionAxis::Sedimentation ).diagnostics ) );
   Model zero;
   zero.components = { Component{ 4.5e-13, 0, 0, 0, 1.6, 0.72, 0.0 } };
   EXPECT_TRUE( has_error( integral_distribution( zero, DistributionAxis::Sedimentation ).diagnostics ) );
   Model one;
   one.components = { Component{ 4.5e-13, 0, 0, 0, 1.6, 0.72, 1.0 } };
   IntegralSettings narrow;
   narrow.divisions = 10;
   narrow.smoothing = 10; // 11 levels cannot take a width of 10
   const auto d     = integral_distribution( one, DistributionAxis::Sedimentation, narrow );
   EXPECT_TRUE( has_error( d.diagnostics ) );
   EXPECT_EQ( d.s.size(), 11 ); // unsmoothed series are still returned
}
