//! \file test_us_model_inspect.cpp
// US_ModelInspect on the calculation fixtures, without a database.
//
// Each fixture model is read from its file with US_Model::load, as the
// reporter and the desktop read a saved model, and summarized.  The results
// must equal the oracle's (fixtures/expected/reporting.json) and what
// US_Calc::range_summary and the reporter's report-item path give.

#include <gtest/gtest.h>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QtNumeric>

#include <cmath>

#include "us_calc_report_item.h"
#include "us_calc_units.h"
#include "us_model.h"
#include "us_model_inspect.h"

using namespace US_ModelInspect;

namespace
{
QJsonObject readJson( const QString& name )
{
   QFile file( QStringLiteral( CALC_FIXTURE_DIR ) + "/" + name );
   if ( !file.open( QIODevice::ReadOnly ) )
   {
      ADD_FAILURE() << "cannot read " << name.toStdString();
      return QJsonObject();
   }
   return QJsonDocument::fromJson( file.readAll() ).object();
}

// "A_2dsa_it/x.model.xml#model" -> the model file
QString modelPath( const QString& key )
{
   const QString file = key.section( '#', 0, 0 );
   return QStringLiteral( CALC_FIXTURE_DIR ) + ( file.startsWith( "edge/" ) ? "/" : "/models/" ) + file;
}

bool isIteration( const QString& key )
{
   return key.section( '#', 1 ).startsWith( "iter" );
}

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

US_Calc::Range toRange( const QJsonObject& item )
{
   US_Calc::Range range;
   range.quantity = US_Calc::quantity_from_report_type( item["type"].toString() );
   range.low      = item["low"].toDouble();
   range.high     = item["high"].toDouble();
   return range;
}

bool hasIssue( const QVector<US_Calc::Diagnostic>& d, US_Calc::Issue issue )
{
   for ( const US_Calc::Diagnostic& x : d )
   {
      if ( x.issue == issue )
      {
         return true;
      }
   }
   return false;
}

// Equal, or both undefined (NaN or infinite)
bool sameValue( double a, double b )
{
   if ( !std::isfinite( a ) || !std::isfinite( b ) )
   {
      return !std::isfinite( a ) && !std::isfinite( b );
   }
   return a == b;
}

bool nearRel( double actual, double expected, double rel )
{
   return std::fabs( actual - expected ) <= rel * std::fabs( expected ) + 1e-300;
}

US_Model loadFile( const QString& key )
{
   US_Model  model;
   const int status = model.load( modelPath( key ) );
   EXPECT_EQ( status, 0 ) << key.toStdString();
   return model;
}
} // namespace

TEST( ModelInspectUnits, NameTheReportAndModelUnitsOfEachQuantity )
{
   using US_Calc::Quantity;
   EXPECT_EQ( bounds_unit( Quantity::Sedimentation ), "S" );
   EXPECT_EQ( model_unit( Quantity::Sedimentation ), "s" );
   EXPECT_EQ( bounds_unit( Quantity::Diffusion ), "1e-7 cm^2/s" );
   EXPECT_EQ( model_unit( Quantity::Diffusion ), "cm^2/s" );
   EXPECT_EQ( bounds_unit( Quantity::MolecularWeight ), "kDa" );
   EXPECT_EQ( model_unit( Quantity::MolecularWeight ), "Da" );
   EXPECT_TRUE( bounds_unit( Quantity::FrictionalRatio ).isEmpty() );
   EXPECT_TRUE( model_unit( Quantity::FrictionalRatio ).isEmpty() );
}

TEST( ModelInspectRange, MatchesTheOracleAndTheReportItemPathOnEveryFixture )
{
   const QJsonObject expected = readJson( "expected/reporting.json" );
   const QJsonObject items    = readJson( "report_items.json" );
   ASSERT_FALSE( expected.isEmpty() );
   ASSERT_FALSE( items.isEmpty() );
   const QJsonObject tol     = readJson( "expected/tolerances.json" );
   const double      sumsRel = tol["sums"].toObject()["relative"].toDouble();
   const double      fracAbs = tol["fractions_percent"].toObject()["absolute_percentage_points"].toDouble();
   const double      meanRel = tol["weighted_means"].toObject()["relative"].toDouble();

   int               checked  = 0;
   int               openable = 0;
   for ( const QJsonValue& v : expected["ranges"].toArray() )
   {
      const QJsonObject e   = v.toObject();
      const QString     key = e["model"].toString();
      if ( isIteration( key ) )
      {
         continue; // one iteration is not a model a user can open
      }
      ++openable;
      const QJsonObject item = itemFor( items, e );
      SCOPED_TRACE( key.toStdString() + " item " + std::to_string( e["item"].toInt() ) );

      const US_Model        model = loadFile( key );
      const US_Calc::Range  range = toRange( item );
      const RangeInspection r     = summarize_range( model, range );

      if ( !e["supported"].toBool() )
      {
         EXPECT_TRUE( hasIssue( r.diagnostics, US_Calc::Issue::UnsupportedQuantity ) );
         EXPECT_FALSE( r.signal_fraction_defined );
         EXPECT_FALSE( r.within_range_mean_defined );
         ++checked;
         continue;
      }

      EXPECT_EQ( r.selected_count, e["selected"].toInt() );
      EXPECT_TRUE( nearRel( r.total_signal, e["C"].toDouble(), sumsRel ) );
      EXPECT_TRUE( nearRel( r.range_signal, e["R"].toDouble(), sumsRel ) );
      if ( e["fraction"].isNull() )
      {
         EXPECT_FALSE( r.signal_fraction_defined );
      }
      else
      {
         ASSERT_TRUE( r.signal_fraction_defined );
         EXPECT_LE( std::fabs( r.signal_fraction_percent - e["fraction"].toDouble() ), fracAbs );
      }
      if ( e["within_mean"].isNull() )
      {
         EXPECT_FALSE( r.within_range_mean_defined );
      }
      else
      {
         ASSERT_TRUE( r.within_range_mean_defined );
         EXPECT_TRUE( nearRel( r.within_range_mean, e["within_mean"].toDouble(), meanRel ) );
      }

      // The same numbers from the calculation and from the reporter's item path, bit for bit.
      const US_Calc::RangeResult direct = US_Calc::range_summary( model.calc_model(), range );
      EXPECT_TRUE( sameValue( r.signal_fraction_percent, direct.fraction_percent ) );
      EXPECT_TRUE( sameValue( r.within_range_mean, direct.within_range_mean ) );
      EXPECT_EQ( r.selected_count, direct.selected_count );

      const US_Calc::Gmp::ReportItemResult reporter = US_Calc::Gmp::evaluate_report_item( model.calc_model(),
                                                                                          { item["type"].toString(),
                                                                                            item["method"].toString(),
                                                                                            range.low,
                                                                                            range.high,
                                                                                            item["target"].toDouble(),
                                                                                            item["tolerance"].toDouble() } );
      EXPECT_TRUE( sameValue( r.signal_fraction_percent, reporter.fraction_percent ) );
      EXPECT_EQ( r.range_signal, reporter.range_concentration );
      EXPECT_TRUE( sameValue( r.within_range_mean, reporter.within_range_mean ) );
      ++checked;
   }
   EXPECT_EQ( checked, openable );
   EXPECT_EQ( checked, 342 );
}

TEST( ModelInspectRange, NamesQuantityAndUnitsAndLabelsASignalFraction )
{
   const US_Model        model = loadFile( "A_2dsa_it/fixA.2DSA-IT.1A260.i01.model.xml#model" );
   const RangeInspection r     = summarize_range( model, { US_Calc::Quantity::Sedimentation, 2.001, 3.001 } );
   EXPECT_EQ( r.quantity, "s" );
   EXPECT_EQ( r.bounds_unit, "S" );
   EXPECT_EQ( r.mean_unit, "s" );
   EXPECT_DOUBLE_EQ( r.low, 2.001 );
   EXPECT_DOUBLE_EQ( r.high, 3.001 );
   EXPECT_TRUE( r.signal_fraction_defined );
   // The weighted mean is in seconds, the bounds in S: 1e-13 apart
   EXPECT_GT( r.within_range_mean, 2.001e-13 );
   EXPECT_LT( r.within_range_mean, 3.001e-13 );
}

TEST( ModelInspectRange, MonteCarloModelsAreTheCompositeOfEveryIteration )
{
   const QJsonObject expected = readJson( "expected/reporting.json" );
   const QJsonObject models   = expected["models"].toObject();
   for ( const char* sample : { "A_2dsa_mc/fixA.2DSA-MC.1A260.mcN003.model.xml",
                                "B_2dsa_mc/fixB.2DSA-MC.1A260.mcN003.model.xml",
                                "C_2dsa_mc/fixC.2DSA-MC.1A260.mcN003.model.xml" } )
   {
      SCOPED_TRACE( sample );
      const US_Model        model = loadFile( QString( sample ) + "#composite" );
      const ModelInspection i     = summarize_model( model );
      EXPECT_TRUE( i.model.monte_carlo );
      EXPECT_EQ( i.model.iteration_count, 3 );
      // The composite, not the first iteration: the oracle's composite and its three iterations differ in size
      const QJsonObject composite = models[QString( sample ) + "#composite"].toObject();
      const QJsonObject iter1     = models[QString( sample ) + "#iter1"].toObject();
      EXPECT_EQ( i.model.component_count, composite["ncomp"].toInt() );
      EXPECT_TRUE( nearRel( i.means.total_signal, composite["C"].toDouble(), 1e-9 ) );
      EXPECT_FALSE( nearRel( i.means.total_signal, iter1["C"].toDouble(), 1e-12 ) &&
                    i.model.component_count == iter1["ncomp"].toInt() )
         << "the result is indistinguishable from one iteration";
   }
}

TEST( ModelInspectRange, EmptyZeroTotalAndInvalidInputsGiveDiagnosticsNotZeros )
{
   const US_Calc::Range s{ US_Calc::Quantity::Sedimentation, 4.0, 5.0 };

   const US_Model       empty = loadFile( "edge/edge_empty.model.xml#model" );
   RangeInspection      r     = summarize_range( empty, s );
   EXPECT_TRUE( hasIssue( r.diagnostics, US_Calc::Issue::EmptyModel ) );
   EXPECT_FALSE( r.signal_fraction_defined );
   EXPECT_FALSE( r.within_range_mean_defined );
   EXPECT_EQ( r.model.component_count, 0 );

   const US_Model zero = loadFile( "edge/edge_zero_total.model.xml#model" );
   r                   = summarize_range( zero, s );
   EXPECT_TRUE( hasIssue( r.diagnostics, US_Calc::Issue::ZeroTotal ) );
   EXPECT_FALSE( r.signal_fraction_defined );

   const US_Model neg = loadFile( "edge/edge_negative.model.xml#model" );
   r                  = summarize_range( neg, s );
   EXPECT_TRUE( hasIssue( r.diagnostics, US_Calc::Issue::NegativeConcentration ) );

   const US_Model one = loadFile( "edge/edge_single.model.xml#model" );
   r                  = summarize_range( one, { US_Calc::Quantity::Sedimentation, 7.0, 4.0 } );
   EXPECT_TRUE( hasIssue( r.diagnostics, US_Calc::Issue::InvalidRange ) );
   EXPECT_EQ( r.selected_count, 0 );

   r = summarize_range( one, { US_Calc::Quantity::PartialSpecificVolume, 0.7, 0.75 } );
   EXPECT_TRUE( hasIssue( r.diagnostics, US_Calc::Issue::UnsupportedQuantity ) );
   EXPECT_FALSE( r.signal_fraction_defined );

   const ModelInspection m = summarize_model( empty );
   EXPECT_FALSE( m.means.defined );
   EXPECT_TRUE( hasIssue( m.diagnostics, US_Calc::Issue::EmptyModel ) );
}

TEST( ModelInspectModel, SummaryHoldsIdentityAndMeansInModelUnits )
{
   const US_Model        model = loadFile( "A_2dsa_it/fixA.2DSA-IT.1A260.i01.model.xml#model" );
   const ModelInspection i     = summarize_model( model );
   EXPECT_FALSE( i.model.monte_carlo );
   EXPECT_EQ( i.model.iteration_count, 0 );
   EXPECT_EQ( i.model.model_guid, model.modelGUID );
   EXPECT_EQ( i.model.component_count, static_cast<int>( model.components.size() ) );
   EXPECT_TRUE( i.means.defined );
   EXPECT_GT( i.means.s, 1e-13 );
   EXPECT_LT( i.means.s, 1e-12 );
   EXPECT_GT( i.means.mw, 1e3 );
}

// The access rule alone: every account state against every ownership state.
TEST( ModelInspectAccess, RuleTableFollowsVerifyModelPermission )
{
   struct Case
   {
         const char* name;
         int         level;
         bool        activated;
         bool        enabled;
         bool        found;
   };
   const Case actors[] = {
      { "ordinary", 2, true, true, true },  { "admin", 3, true, true, true },           { "super", 4, true, true, true },
      { "level1", 1, true, true, true },    { "level0", 0, true, true, true },          { "unactivated", 2, false, true, true },
      { "disabled", 2, true, false, true }, { "admin disabled", 3, true, false, true }, { "unknown", 2, true, true, false },
   };
   for ( const Case& c : actors )
   {
      for ( const bool exists : { true, false } )
      {
         for ( const bool owns : { true, false } )
         {
            SCOPED_TRACE( std::string( c.name ) + ( exists ? " exists" : " missing" ) + ( owns ? " owns" : " not owner" ) );
            ActorFacts a;
            a.found      = c.found;
            a.user_level = c.level;
            a.activated  = c.activated;
            a.enabled    = c.enabled;
            ModelFacts m;
            m.exists         = exists;
            m.owned_by_actor = owns;

            const bool account = c.found && c.activated && c.enabled && c.level >= 2;
            const bool expect  = account && exists && ( c.level >= 3 || owns );
            EXPECT_EQ( model_access_allowed( a, m ), expect );
         }
      }
   }
}
