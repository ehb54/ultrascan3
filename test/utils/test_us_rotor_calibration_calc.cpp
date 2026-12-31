//! \file test_us_rotor_calibration_calc.cpp
// The rotor calibration against known stretches and stored results, and its refusals.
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

TEST( RotorCalibrationCalc, GivesTheStoredResultsAndReports )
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

TEST( RotorCalibrationCalc, TheRegionsFitGivesTheStretchOfTheData )
{
   const C::Result r = data::usable().calculate();
   EXPECT_EQ( r.x, ( QVector<double>{ 20000, 30000, 40000 } ) );
   EXPECT_LT( r.largestMisfit(), 1.0e-9 );
   for ( const data::Run& run :
         { data::usable(), data::regions( "fast", 4, 2, { 10000, 20000, 30000, 40000, 50000, 60000 }, 2, 0 ) } )
   {
      EXPECT_EQ( problem( run ), "" );
      const C::Result fit = run.calculate();
      EXPECT_NEAR( fit.stretch( 40000 ), data::stretch( 40000 ), 2.0e-3 ) << qPrintable( run.name );
      EXPECT_NEAR( fit.stretch( 40000 ) - fit.stretch( 20000 ), data::stretch( 40000 ) - data::stretch( 20000 ), 5.0e-4 );
   }
}

// Above 46340 rpm the square of the speed does not fit a 32-bit integer.
TEST( RotorCalibrationCalc, PositionsAtRestAreRightAtHighSpeeds )
{
   const data::Run run = data::regions( "fast", 4, 2, { 10000, 20000, 30000, 40000, 50000, 60000 }, 2, 0 );
   const C::Result r   = run.calculate();
   ASSERT_EQ( r.channels.size(), 8 );
   for ( const C::Channel& c : r.channels )
   {
      EXPECT_NEAR( c.top, 5.8 + 0.01 * c.cell + 0.005 * ( c.channel - 1 ), 2.0e-3 );
   }
   const C::Result mask = data::mask( "fast", { 10000, 20000, 30000, 40000, 50000, 60000 }, 10000, 0 ).calculate();
   for ( const C::Edge& e : mask.edges )
   {
      EXPECT_NEAR( e.position, e.predicted, 2.0e-3 );
      EXPECT_LT( e.stdDev, 1.0e-3 );
   }
}

TEST( RotorCalibrationCalc, TheReportNamesTheRunsOwnCellsAndLeavesOutTheCounterbalance )
{
   data::Run run = data::usable();
   run.data.remove( 2, 2 );
   run.limits.remove( 2, 2 );
   EXPECT_EQ( problem( run ), "" );
   C::Result r = run.calculate();
   ASSERT_EQ( r.channels.size(), 6 );
   EXPECT_EQ( r.channels[2].cell, 3 );
   EXPECT_EQ( r.channels[4].cell, 4 );
   const double top = ( r.channels[0].top + r.channels[1].top + r.channels[2].top + r.channels[3].top ) / 4;
   EXPECT_TRUE( r.report.contains( "Avgs. for CPs:  " + QString::number( top, 'e', 5 ) ) );
   // Without a cell 4 or 8 no cell is known to hold the counterbalance
   r = data::regions( "two", 2, 1, { 10000, 20000, 30000, 40000 }, 1, 0 ).calculate();
   EXPECT_FALSE( r.report.contains( "nan" ) );
   EXPECT_TRUE( r.report.contains( "Avgs. for CPs:      N/D" ) );
}

TEST( RotorCalibrationCalc, NearlyWholeSpeedsAreOneSpeed )
{
   data::Run run = data::usable();
   for ( US_DataIO::RawData& d : run.data )
   {
      d.scanData[0].rpm = 9999.8;
   }
   EXPECT_EQ( problem( run ), "" );
   EXPECT_EQ( run.calculate().stretches.size(), 3 );
}

// Every edge moves alike, so the mean of each speed is that of any edge and their deviation is small.
TEST( RotorCalibrationCalc, AMaskSpeedTakesNothingFromTheSpeedBefore )
{
   data::Run       run = data::mask( "wobble", { 10000, 20000, 30000, 40000 }, 10000, 1.2e-3 );
   const C::Result r   = run.calculate();
   for ( int i = 0; i < r.x.size(); i++ )
   {
      EXPECT_NEAR( r.stretches[i].stdDev, r.sd1[i] - r.y[i], 1.0e-12 );
      double mean = 0.0;
      double left = run.mask.left();
      for ( int k = 0; k < run.boundaries.size(); k++ )
      {
         const double right = k == run.boundaries.size() - 1 ? run.mask.right() : run.boundaries[k];
         const QRectF rect  = data::box( left, right, run.mask.top(), run.mask.bottom() );
         const auto   at    = [&]( int speed )
         {
            return ( C::averageRadius( rect, run.data[0], 2 * speed ) + C::averageRadius( rect, run.data[0], 2 * speed + 1 ) ) / 2;
         };
         mean += at( i ) - at( 0 );
         left = right;
      }
      EXPECT_NEAR( r.y[i] - r.y[0], mean / run.boundaries.size(), 1.0e-12 );
   }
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
