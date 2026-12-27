// The rotor calibration against the results of the dialog's own calculation, and its refusals.
#include <gtest/gtest.h>

#include "support/rotor_calibration_data.h"

#include <QFile>

#include <functional>

using C        = US_RotorCalibrationCalc;
namespace data = rotor_calibration_data;

namespace
{
QString full( double v )
{
   return QString::number( v, 'g', 17 );
}

//! A result as reference.txt has it.
QStringList dump( const data::Run& run )
{
   const C::Result r = run.calculate();
   QStringList     out{ "== " + run.name, "coef " + full( r.coef[0] ) + " " + full( r.coef[1] ) + " " + full( r.coef[2] ) };
   for ( int i = 0; i < r.x.size(); i++ )
   {
      out << "point " + full( r.x[i] ) + " " + full( r.y[i] ) + " " + full( r.sd1[i] ) + " " + full( r.sd2[i] );
   }
   for ( const QString& line : r.report.split( '\n' ) )
   {
      out << ( line.startsWith( "PERFORMED ON" ) ? QString( "PERFORMED ON: (date)" ) : line );
   }
   return out << "-- end";
}

//! Text equal but for the last digits that a platform's arithmetic changes.
bool sameLine( const QString& a, const QString& b )
{
   if ( a == b )
   {
      return true;
   }
   const bool        exact = a.startsWith( "point" ) || a.startsWith( "coef" );
   const QStringList x     = a.split( ' ' );
   const QStringList y     = b.split( ' ' );
   bool              same  = x.size() == y.size();
   for ( int i = 0; same && i < x.size(); i++ )
   {
      bool         okX = false;
      bool         okY = false;
      const double u   = x[i].toDouble( &okX );
      const double v   = y[i].toDouble( &okY );
      const double tol = ( exact ? 1.0e-9 : 1.1e-5 ) * qMax( std::fabs( u ), std::fabs( v ) ) + 1.0e-13;
      same             = x[i] == y[i] || ( okX && okY && std::fabs( u - v ) <= tol );
   }
   return same;
}

QString problem( const data::Run& run )
{
   return run.isMask ? C::maskProblem( run.data, run.mask, run.boundaries, run.minRpm ) : C::regionsProblem( run.data, run.limits );
}
} // namespace

TEST( RotorCalibrationCalc, GivesTheResultsAndReportsOfTheDialogsOwnCalculation )
{
   QFile file( QString( US3_SOURCE_DIR ) + "/test/utils/fixtures/rotor_calibration/reference.txt" );
   ASSERT_TRUE( file.open( QIODevice::ReadOnly ) );
   const QStringList want = QString::fromUtf8( file.readAll() ).trimmed().split( '\n' );
   QStringList       got;
   for ( const data::Run& run : data::referenceRuns() )
   {
      got << dump( run );
   }
   ASSERT_EQ( got.size(), want.size() );
   for ( int i = 0; i < want.size(); i++ )
   {
      EXPECT_TRUE( sameLine( got[i], want[i] ) ) << "line " << i + 1 << "\n"
                                                 << qPrintable( got[i] ) << "\n"
                                                 << qPrintable( want[i] );
   }
}

TEST( RotorCalibrationCalc, TheStretchTableHasTheStretchOfItsOwnSpeed )
{
   const C::Result r = data::usable().calculate();
   ASSERT_EQ( r.stretches.size(), 3 );
   EXPECT_EQ( r.stretches[0].rpm, 20000 );
   for ( int i = 1; i < 3; i++ )
   {
      const C::Stretch& s = r.stretches[i];
      EXPECT_NEAR( s.value - r.stretches[0].value, data::stretch( s.rpm ) - data::stretch( 20000 ), 6.0e-4 );
   }
}

// Pins the dialog's pairing of each stretch with the next lower speed.
TEST( RotorCalibrationCalc, TheRegionsFitPairsEachStretchWithTheNextLowerSpeed )
{
   const C::Result r = data::usable().calculate();
   EXPECT_EQ( r.x, ( QVector<double>{ 10000, 20000, 30000 } ) );
   EXPECT_GT( r.stretch( 40000 ), 1.25 * data::stretch( 40000 ) );
   EXPECT_GT( r.largestMisfit(), 0.003 );
}

TEST( RotorCalibrationCalc, TheMaskFitGivesTheStretchOfTheData )
{
   const data::Run run = data::mask( "clean", { 10000, 20000, 30000, 40000 }, 10000, 0 );
   const C::Result r   = run.calculate();
   EXPECT_NEAR( r.stretch( 40000 ), data::stretch( 40000 ), 6.0e-4 );
   EXPECT_LT( r.largestMisfit(), 3.0e-4 );
   EXPECT_EQ( r.edges.size(), 13 );
   EXPECT_EQ( r.edges[0].predicted, 5.93 );
   EXPECT_NEAR( r.edges[0].position, 5.93, 2.0e-3 );
}

TEST( RotorCalibrationCalc, AnEdgeBeyondTheKnownOnesHasNoPrediction )
{
   data::Run run = data::mask( "many", { 10000, 20000, 30000 }, 0, 0 );
   run.boundaries.insert( 0, 5.9 );
   const C::Result r = run.calculate();
   ASSERT_EQ( r.edges.size(), 14 );
   EXPECT_TRUE( r.report.contains( "N/D    N/D" ) );
   EXPECT_TRUE( run.boundaries.size() > C::kMaxEdges && problem( run ).contains( "2 to 13 edges" ) );
}

TEST( RotorCalibrationCalc, AMaskWithoutBoundariesGivesNoResult )
{
   data::Run run = data::mask( "none", { 10000, 20000, 30000 }, 0, 0 );
   run.boundaries.clear();
   const C::Result r = run.calculate();
   EXPECT_FALSE( r.fitted[0] );
   EXPECT_TRUE( r.report.isEmpty() );
}

TEST( RotorCalibrationCalc, UsableRunsHaveNoProblem )
{
   EXPECT_EQ( problem( data::usable() ), "" );
   EXPECT_EQ( problem( data::mask( "mask", { 10000, 20000, 30000 }, 10000, 0 ) ), "" );
}

TEST( RotorCalibrationCalc, RefusesRegionsThatWouldGiveAWrongResult )
{
   const auto refusal = []( const std::function<void( data::Run& )>& change )
   {
      data::Run run = data::usable();
      change( run );
      return problem( run );
   };
   EXPECT_TRUE( refusal( []( data::Run& r ) { r.data.clear(); } ).contains( "no data" ) );
   EXPECT_TRUE( refusal(
                   []( data::Run& r )
                   {
                      r.data[0].type[0] = 'I';
                      r.data[0].type[1] = 'P';
                   } )
                   .contains( "intensity data" ) );
   EXPECT_TRUE( refusal( []( data::Run& r ) { r.data[0].channel = 'S'; } ).contains( "A to H" ) );
   EXPECT_TRUE( refusal( []( data::Run& r ) { r.data[0].scanData.clear(); } ).contains( "no scans" ) );
   EXPECT_TRUE( refusal( []( data::Run& r ) { r.data[0].scanData[0].rvalues.removeLast(); } ).contains( "incomplete scan" ) );
   EXPECT_TRUE( refusal( []( data::Run& r ) { r.data[0].scanData[0].rpm = 0; } ).contains( "without a rotor speed" ) );
   EXPECT_TRUE( refusal( []( data::Run& r ) { r.data[0].scanData[0].rpm = 10001; } ).contains( "too close" ) );
   EXPECT_TRUE( refusal( []( data::Run& r ) { r.limits.removeLast(); } ).contains( "do not match" ) );
   EXPECT_TRUE( refusal( []( data::Run& r ) { r.limits.fill( C::Limit() ); } ).contains( "at least one edge" ) );
   EXPECT_TRUE(
      refusal( []( data::Run& r ) { r.limits[0].rect[0] = QRectF( 6.0, 200, 0.0, 100 ); } ).contains( "lower and a higher" ) );
   // The report counts cells by position
   EXPECT_TRUE( refusal(
                   []( data::Run& r )
                   {
                      r.data.remove( 2, 2 );
                      r.limits.remove( 2, 2 );
                   } )
                   .contains( "wrong cells" ) );
   // A region that loses the edge at the slowest speed would enter as a position of zero
   EXPECT_EQ( refusal(
                 []( data::Run& r )
                 {
                    r.limits[0].rect[0].setLeft( 5.813 );
                    r.limits[0].rect[0].setTop( 2000 );
                 } ),
              "" );
   EXPECT_EQ( refusal( []( data::Run& r ) { r.limits[0].rect[0] = data::box( 5.8245, 5.85, 200, 2950 ); } ),
              "The top region of cell 1, channel A holds no data point at 10000 rpm." );
   EXPECT_TRUE(
      problem( data::regions( "few", 1, 1, { 10000, 20000, 30000 }, 1, 0 ) ).contains( "4 or more speeds; this run has 3" ) );
   EXPECT_TRUE( problem( data::regions( "fast", 1, 1, { 10000, 20000, 30000, 50000 }, 1, 0 ) ).contains( "above 46340 rpm" ) );
}

TEST( RotorCalibrationCalc, RefusesAMaskThatWouldGiveAWrongResult )
{
   const auto refusal = []( const std::function<void( data::Run& )>& change )
   {
      data::Run run = data::mask( "mask", { 10000, 20000, 30000 }, 10000, 0 );
      change( run );
      return problem( run );
   };
   EXPECT_TRUE( refusal( []( data::Run& r ) { r.minRpm = 15000; } ).contains( "3 or more speeds; this run has 2" ) );
   EXPECT_TRUE( refusal(
                   []( data::Run& r )
                   {
                      r.data << r.data[0];
                      r.data[1].cell = 2;
                   } )
                   .contains( "one cell and channel" ) );
   EXPECT_TRUE( refusal( []( data::Run& r ) { r.boundaries.resize( 1 ); } ).contains( "2 to 13 edges" ) );
   EXPECT_TRUE( refusal( []( data::Run& r ) { std::swap( r.boundaries[0], r.boundaries[1] ); } ).contains( "must rise" ) );
   EXPECT_TRUE( refusal( []( data::Run& r ) { r.boundaries[0] = 5.881; } )
                   .contains( "Edge 1 of the mask holds no data point at 10000 rpm" ) );
}
