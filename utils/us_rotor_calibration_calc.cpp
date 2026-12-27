//! \file us_rotor_calibration_calc.cpp
#include "us_rotor_calibration_calc.h"
#include "us_math2.h"
#include "us_matrix.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace
{
//! One edge position per scan, or the mean of the scans at one speed.
struct Average
{
      double top     = 0.0;
      double bottom  = 0.0;
      int    cell    = 0;
      int    rpm     = 0;
      int    channel = 0;
};

//! The position of one mask edge in one scan, or its mean at one speed.
struct EdgeAverage
{
      double avg   = 0.0;
      int    rpm   = 0;
      int    index = 0;
};

//! The mask's edge positions in cm.  The first is mostly shaded by the screw ring and is not used.
const double kKnownEdges[] = { 5.700, 5.930, 6.020, 6.100, 6.230, 6.310, 6.410, 6.550, 6.650, 6.730, 6.860, 6.940, 7.070, 7.150 };

//! The square of a speed as a 32-bit integer, which wraps above US_RotorCalibrationCalc::kMaxSpeed.
double       wrappedSquare( int rpm )
{
   const uint32_t u = static_cast<uint32_t>( rpm );
   return static_cast<double>( static_cast<int32_t>( u * u ) );
}

QString exponent( double v )
{
   return QString( "%1" ).arg( v, 0, 'e', 5 );
}

QString stretchLine( int rpm, double value, double stdDev )
{
   return QString( "%1" ).arg( rpm, 5, 10 ) + "   " + exponent( value ) + "   " + exponent( stdDev ) + "\n";
}

QString equation( const double* coef )
{
   return "\n\nThe following equation was fitted to the measured stretch values for this rotor:\n\n"
          "Stretch = " +
          exponent( coef[0] ) + " + " + exponent( coef[1] ) + " rpm + " + exponent( coef[2] ) + " rpm^2\n\n";
}

QString heading( const US_RotorCalibrationCalc::Source& source )
{
   return "CALIBRATION REPORT FOR ROTOR: " + source.rotor + "\nPERFORMED ON: " + source.performed.toString() +
          "\n\nCalibration is based on data from run: " + source.runID;
}

const char* const kStretchTable = "Below is a listing of the stretching values as a function of speed:\n\n"
                                  "Speed: Stretch (cm): Standard Dev.:\n";

//! The distinct speeds of at least \a minRpm, slowest first.
QVector<int>      speedsOf( const QVector<US_DataIO::RawData>& data, int minRpm )
{
   QVector<int> speeds;
   for ( const US_DataIO::RawData& triple : data )
   {
      for ( const US_DataIO::Scan& scan : triple.scanData )
      {
         if ( !speeds.contains( static_cast<int>( scan.rpm ) ) && scan.rpm >= minRpm )
         {
            speeds << static_cast<int>( scan.rpm );
         }
      }
   }
   std::sort( speeds.begin(), speeds.end() );
   return speeds;
}

//! What both calculations need of the data and its speeds, or why it is not there.
QString dataProblem( const QVector<US_DataIO::RawData>& data, const QVector<int>& speeds, int minSpeeds )
{
   if ( data.isEmpty() )
   {
      return "The run has no data.";
   }
   for ( const US_DataIO::RawData& d : data )
   {
      if ( ( d.type[0] != 'R' && d.type[0] != 'F' ) || d.type[1] != 'I' )
      {
         return "Only absorbance or fluorescence intensity data gives a rotor calibration.";
      }
      if ( US_RotorCalibrationCalc::channelNumber( d.channel ) == 0 || d.cell < 1 )
      {
         return "The run has a triple without a cell number or a channel from A to H.";
      }
      if ( d.scanData.isEmpty() || d.xvalues.size() < 2 )
      {
         return QString( "Cell %1, channel %2 has no scans." ).arg( d.cell ).arg( QChar( d.channel ) );
      }
      for ( const US_DataIO::Scan& s : d.scanData )
      {
         if ( s.rvalues.size() != d.xvalues.size() )
         {
            return QString( "Cell %1, channel %2 has an incomplete scan." ).arg( d.cell ).arg( QChar( d.channel ) );
         }
         if ( !std::isfinite( s.rpm ) || s.rpm < 1.0 || s.rpm > 1.0e6 )
         {
            return QString( "Cell %1, channel %2 has a scan without a rotor speed." ).arg( d.cell ).arg( QChar( d.channel ) );
         }
      }
   }
   if ( speeds.size() < minSpeeds )
   {
      return QString( "The calibration needs scans at %1 or more speeds; this run has %2." ).arg( minSpeeds ).arg( speeds.size() );
   }
   for ( int i = 1; i < speeds.size(); i++ )
   {
      if ( speeds[i] - speeds[i - 1] < US_RotorCalibrationCalc::kMinSpeedStep )
      {
         return QString( "The speeds %1 and %2 rpm are too close to be separate calibration speeds." )
            .arg( speeds[i - 1] )
            .arg( speeds[i] );
      }
   }
   if ( speeds.last() > US_RotorCalibrationCalc::kMaxSpeed )
   {
      return QString( "The run has scans at %1 rpm; positions at rest are not calculated correctly above %2 rpm." )
         .arg( speeds.last() )
         .arg( US_RotorCalibrationCalc::kMaxSpeed );
   }
   return QString();
}

bool usable( const QRectF& r )
{
   return std::isfinite( r.left() ) && std::isfinite( r.right() ) && std::isfinite( r.top() ) && std::isfinite( r.bottom() ) &&
          r.left() < r.right() && r.top() < r.bottom();
}
} // namespace

double US_RotorCalibrationCalc::Result::stretch( double rpm ) const
{
   return coef[0] + coef[1] * rpm + coef[2] * sq( rpm );
}

double US_RotorCalibrationCalc::Result::largestMisfit() const
{
   double largest = 0.0;
   for ( const Stretch& s : stretches )
   {
      largest = qMax( largest, std::fabs( s.value - stretch( s.rpm ) ) );
   }
   return largest;
}

int US_RotorCalibrationCalc::channelNumber( char channel )
{
   return channel >= 'A' && channel <= 'H' ? channel - 'A' + 1 : 0;
}

double US_RotorCalibrationCalc::averageRadius( const QRectF& region, const US_DataIO::RawData& data, int scan )
{
   double                 average  = 0.0;
   int                    count    = 0;
   const QVector<double>& readings = data.scanData[scan].rvalues;
   // The last radius is never counted.
   for ( int j = 0; j < data.xvalues.size() - 1 && data.xvalues[j] < region.right(); j++ )
   {
      if ( data.xvalues[j] > region.left() && readings[j] < region.bottom() && readings[j] > region.top() )
      {
         average += data.xvalues[j];
         count++;
      }
   }
   return count == 0 ? 0.0 : average / static_cast<double>( count );
}

US_RotorCalibrationCalc::Result US_RotorCalibrationCalc::fromRegions( const QVector<US_DataIO::RawData>& data,
                                                                      const QVector<Limit>&              limits,
                                                                      int                                maxCell,
                                                                      int                                maxChannel,
                                                                      const Source&                      source )
{
   Result           result;

   // One top and one bottom position per scan; 0 for an unassigned region or one without points.
   QVector<Average> perScan;
   QVector<int>     cells;
   Average          entry;
   for ( int i = 0; i < data.size(); i++ )
   {
      for ( int j = 0; j < data[i].scanData.size(); j++ )
      {
         const int channel = channelNumber( data[i].channel );
         if ( channel > 0 )
         {
            entry.channel = channel - 1;
         }
         entry.cell   = data[i].cell;
         entry.rpm    = static_cast<int>( data[i].scanData[j].rpm );
         entry.top    = limits[i].used[0] ? averageRadius( limits[i].rect[0], data[i], j ) : 0.0;
         entry.bottom = limits[i].used[1] ? averageRadius( limits[i].rect[1], data[i], j ) : 0.0;
         perScan << entry;
         if ( !cells.contains( data[i].cell ) )
         {
            cells << data[i].cell;
         }
      }
   }
   const QVector<int> speeds = speedsOf( data, 0 );

   // The mean of the scans of each speed, cell and channel.  From here a cell is its index in cells.
   QVector<Average>   perSpeed;
   for ( int speed : speeds )
   {
      for ( int j = 0; j < cells.size(); j++ )
      {
         for ( int k = 0; k < maxChannel; k++ )
         {
            Average mean;
            mean.cell       = j;
            mean.channel    = k;
            mean.rpm        = speed;
            int topCount    = 0;
            int bottomCount = 0;
            for ( const Average& a : perScan )
            {
               if ( a.rpm == speed && a.cell == cells[j] && a.channel == k )
               {
                  if ( a.top != 0 )
                  {
                     mean.top += a.top;
                     topCount++;
                  }
                  if ( a.bottom != 0 )
                  {
                     mean.bottom += a.bottom;
                     bottomCount++;
                  }
               }
            }
            mean.top    = topCount == 0 ? 0.0 : mean.top / topCount;
            mean.bottom = bottomCount == 0 ? 0.0 : mean.bottom / bottomCount;
            perSpeed << mean;
         }
      }
   }

   // One row per cell, channel and end, one column per speed.
   QVector<QVector<double>> reading;
   for ( int i = 0; i < maxCell; i++ )
   {
      for ( int j = 0; j < maxChannel; j++ )
      {
         QVector<double> top;
         QVector<double> bottom;
         for ( int speed : speeds )
         {
            for ( const Average& a : perSpeed )
            {
               if ( a.rpm == speed && a.cell == i && a.channel == j )
               {
                  top << a.top;
                  bottom << a.bottom;
               }
            }
         }
         reading << top;
         reading << bottom;
      }
   }

   // The mean and standard deviation of each speed's distances from the slowest speed.
   QVector<double> stretches;
   QVector<double> deviations;
   for ( int i = 1; i < speeds.size(); i++ )
   {
      QVector<double> distances;
      double          sum1 = 0.0;
      for ( const QVector<double>& row : reading )
      {
         if ( i < row.size() && static_cast<int>( row[i] ) != 0 )
         {
            distances << row[i] - row[0];
            sum1 += row[i] - row[0];
         }
      }
      const int k = distances.size();
      stretches << sum1 / k;
      double sum2 = 0.0;
      for ( double d : distances )
      {
         sum2 += sq( d - sum1 / k );
      }
      deviations << std::sqrt( sum2 / k );
   }

   const int size = stretches.size();
   result.x.resize( size );
   result.y.resize( size );
   result.sd1.resize( size );
   result.sd2.resize( size );
   for ( int i = 0; i < size; i++ )
   {
      // stretches[i] belongs to speeds[i + 1]; the fit pairs it with speeds[i].
      result.x[i] = speeds[i];
      result.y[i] = stretches[i];
   }
   result.fitted[0] = US_Matrix::lsfit( result.coef, result.x.data(), result.y.data(), size, 3 );

   // The distances are from the slowest speed, not from rest: take the intercept off and fit again.
   for ( int i = 0; i < size; i++ )
   {
      result.y[i]   = stretches[i] - result.coef[0];
      result.sd1[i] = result.y[i] + deviations[i];
      result.sd2[i] = result.y[i] - deviations[i];
      result.stretches << Stretch{ speeds[i + 1], result.y[i], deviations[i] };
   }
   result.fitted[1] = US_Matrix::lsfit( result.coef, result.x.data(), result.y.data(), size, 3 );

   const double* coef = result.coef;
   QString&      text = result.report;
   text               = heading( source ) + equation( coef ) + kStretchTable + stretchLine( 0, 0.0, 0.0 );
   for ( const Stretch& s : result.stretches )
   {
      text += stretchLine( s.rpm, s.value, s.stdDev );
   }
   text += "\nBased on these stretching factors, the bottom of each cell and channel at rest is estimated to be as follows:\n\n"
           "Cell: Channel:     Top:       Bottom:     Length:       Center:\n\n";

   double     topSum      = 0.0;
   double     bottomSum   = 0.0;
   double     lengthSum   = 0.0;
   double     centerSum   = 0.0;
   int        topCount    = 0;
   int        bottomCount = 0;
   int        lengthCount = 0;
   const bool averaged    = cells.size() == 4 || cells.size() == 8;
   for ( int j = 0; j < cells.size(); j++ )
   {
      // The averages leave out the counterbalance, the last of 4 or 8 cells.
      const bool counted = averaged && j != cells.size() - 1;
      for ( int k = 0; k < maxChannel; k++ )
      {
         double sum1 = 0.0;
         double sum2 = 0.0;
         int    m    = 0;
         int    n    = 0;
         for ( int speed : speeds )
         {
            for ( const Average& a : perSpeed )
            {
               if ( a.rpm == speed && a.cell == j && a.channel == k )
               {
                  if ( static_cast<int>( a.top ) != 0 )
                  {
                     sum1 += a.top - ( coef[1] * speed + coef[2] * wrappedSquare( speed ) );
                     m++;
                  }
                  if ( static_cast<int>( a.bottom ) != 0 )
                  {
                     sum2 += a.bottom - ( coef[1] * speed + coef[2] * wrappedSquare( speed ) );
                     n++;
                  }
               }
            }
         }
         Channel row;
         row.cell      = j + 1;
         row.channel   = k + 1;
         row.hasTop    = m > 0;
         row.hasBottom = n > 0;
         text += QString( "%1" ).arg( row.cell, 2, 10 ) + "      " + QString( "%1" ).arg( row.channel, 2, 10 ) + "      ";
         if ( row.hasTop )
         {
            row.top = sum1 / m;
            text += exponent( row.top ) + " ";
            if ( counted )
            {
               topSum += row.top;
               topCount++;
            }
         }
         else
         {
            text += "    N/D     ";
         }
         if ( row.hasBottom )
         {
            row.bottom = sum2 / n;
            text += exponent( row.bottom ) + " ";
            if ( counted )
            {
               bottomSum += row.bottom;
               bottomCount++;
            }
         }
         else
         {
            text += "    N/D     ";
         }
         if ( row.hasTop && row.hasBottom )
         {
            const double length = row.bottom - row.top;
            const double center = row.top + ( row.bottom - row.top ) / 2.0;
            text += exponent( length ) + " " + exponent( center ) + "\n";
            if ( counted )
            {
               lengthSum += length;
               centerSum += center;
               lengthCount++;
            }
         }
         else
         {
            text += "    N/D           N/D     \n";
         }
         result.channels << row;
      }
   }
   text += "_______________________________________________________________\n";
   text += "Avgs. for CPs:  ";
   text += exponent( topSum / topCount ) + " ";
   text += exponent( bottomSum / bottomCount ) + " ";
   text += exponent( lengthSum / lengthCount ) + " ";
   text += exponent( centerSum / lengthCount ) + "\n\n";
   return result;
}

US_RotorCalibrationCalc::Result US_RotorCalibrationCalc::fromMask( const QVector<US_DataIO::RawData>& data,
                                                                   const QRectF&                      mask,
                                                                   const QVector<double>&             boundaries,
                                                                   int                                minRpm,
                                                                   const Source&                      source )
{
   Result    result;
   const int edges = boundaries.size();
   if ( edges == 0 )
   {
      return result;
   }

   QRectF rect;
   rect.setTop( mask.top() );
   rect.setBottom( mask.bottom() );
   rect.setLeft( mask.left() );
   QVector<EdgeAverage> perScan;
   for ( int k = 0; k < edges; k++ )
   {
      if ( k > 0 )
      {
         rect.setLeft( boundaries[k - 1] );
      }
      rect.setRight( k == edges - 1 ? mask.right() : boundaries[k] );
      for ( const US_DataIO::RawData& triple : data )
      {
         for ( int j = 0; j < triple.scanData.size(); j++ )
         {
            const double radius = averageRadius( rect, triple, j );
            if ( radius != 0 )
            {
               perScan << EdgeAverage{ radius, static_cast<int>( triple.scanData[j].rpm ), k };
            }
         }
      }
   }
   const QVector<int>       speeds    = speedsOf( data, minRpm );
   const int                numSpeeds = speeds.size();

   // The mean position of edge k at speed j.
   QVector<QVector<double>> position( numSpeeds, QVector<double>( edges ) );
   for ( int j = 0; j < numSpeeds; j++ )
   {
      for ( int k = 0; k < edges; k++ )
      {
         int    count = 0;
         double sum   = 0.0;
         for ( const EdgeAverage& a : perScan )
         {
            if ( a.rpm == speeds[j] && a.index == k )
            {
               count++;
               sum += a.avg;
            }
         }
         position[j][k] = sum / count;
      }
   }

   // The mean distance of all edges from the slowest speed, and its standard deviation over the edges.
   result.x.resize( numSpeeds );
   result.y.resize( numSpeeds );
   result.sd1.resize( numSpeeds );
   result.sd2.resize( numSpeeds );
   // The sum starts each speed after the first with the standard deviation of the speed before.
   double sum = 0.0;
   for ( int i = 0; i < numSpeeds; i++ )
   {
      for ( int k = 0; k < edges; k++ )
      {
         sum += position[i][k] - position[0][k];
      }
      const double mean = sum / edges;
      sum               = 0.0;
      for ( int k = 0; k < edges; k++ )
      {
         sum += sq( mean - ( position[i][k] - position[0][k] ) );
      }
      sum /= ( edges - 1 );
      sum           = std::pow( sum, 0.5 );
      result.sd1[i] = sum;
      result.sd2[i] = -sum;
      result.x[i]   = speeds[i];
      result.y[i]   = mean;
   }
   result.fitted[0] = US_Matrix::lsfit( result.coef, result.x.data(), result.y.data(), numSpeeds, 3 );

   // The distances are from the slowest speed, not from rest: take the intercept off and fit again.
   for ( int i = 0; i < numSpeeds; i++ )
   {
      result.y[i] = result.y[i] - result.coef[0];
      result.sd1[i] += result.y[i];
      result.sd2[i] += result.y[i];
      // The table lists half of the standard deviation.
      result.stretches << Stretch{ speeds[i], result.y[i], ( result.sd1[i] - result.y[i] ) / 2.0 };
   }
   result.fitted[1] = US_Matrix::lsfit( result.coef, result.x.data(), result.y.data(), numSpeeds, 3 );

   // Each edge at rest: its position at every speed less the stretch at that speed.
   const double* coef = result.coef;
   for ( int k = 0; k < edges; k++ )
   {
      QVector<double> atRest;
      double          total = 0.0;
      for ( int j = 0; j < numSpeeds; j++ )
      {
         atRest << position[j][k] - ( coef[0] + coef[1] * speeds[j] + coef[2] * wrappedSquare( speeds[j] ) );
         total += atRest.last();
      }
      Edge edge;
      edge.position   = total / numSpeeds;
      double variance = 0.0;
      for ( double r : atRest )
      {
         variance += sq( edge.position - r );
      }
      edge.stdDev    = std::pow( variance / numSpeeds, 0.5 );
      edge.predicted = k < kMaxEdges ? kKnownEdges[k + 1] : 0.0;
      result.edges << edge;
   }

   QString& text = result.report;
   text          = heading( source ) + " at " + source.wavelength + " nm" + equation( coef );
   text += "Below is a listing of the edge positions at rest for the 7 calibration channels (in cm):\n\n"
           "Edge: Position: Std. Dev.: Predicted: Difference:\n";
   for ( int i = 0; i < edges; i++ )
   {
      const Edge& e = result.edges[i];
      text += QString( "%1" ).arg( i + 1, 3 ) + "   " + QString( "%1" ).arg( e.position, 0, 'f', 5 ) + "   " +
              exponent( e.stdDev ) + "   " + ( i < kMaxEdges ? QString( "%1" ).arg( e.predicted, 0, 'f', 3 ) : QString( "N/D" ) ) +
              "    " + ( i < kMaxEdges ? exponent( e.predicted - e.position ) : QString( "N/D" ) ) + "\n";
   }
   text += QString( "\n\n" ) + kStretchTable + stretchLine( 0, 0.0, 0.0 );
   for ( const Stretch& s : result.stretches )
   {
      text += stretchLine( s.rpm, s.value, s.stdDev );
   }
   return result;
}

QString US_RotorCalibrationCalc::regionsProblem( const QVector<US_DataIO::RawData>& data, const QVector<Limit>& limits )
{
   const QVector<int> speeds  = speedsOf( data, 0 );
   const QString      problem = dataProblem( data, speeds, kMinRegionSpeeds );
   if ( !problem.isEmpty() )
   {
      return problem;
   }
   if ( limits.size() != data.size() )
   {
      return "The regions do not match the run's triples.";
   }
   // The report counts cells by position.
   QVector<int> cells;
   for ( const US_DataIO::RawData& d : data )
   {
      if ( !cells.contains( d.cell ) )
      {
         cells << d.cell;
      }
   }
   for ( int i = 0; i < cells.size(); i++ )
   {
      if ( cells[i] != i + 1 )
      {
         return "The report would name the wrong cells: the run's cells must be numbered from 1 without a gap, in order.";
      }
   }

   const char* const ends[] = { "top", "bottom" };
   bool              any    = false;
   for ( int i = 0; i < data.size(); i++ )
   {
      for ( int e = 0; e < 2; e++ )
      {
         if ( !limits[i].used[e] )
         {
            continue;
         }
         any = true;
         const QString name =
            QString( "The %1 region of cell %2, channel %3" ).arg( ends[e] ).arg( data[i].cell ).arg( QChar( data[i].channel ) );
         if ( !usable( limits[i].rect[e] ) )
         {
            return name + " needs a lower and a higher radius and intensity.";
         }
         // A region that misses a speed would enter the averages as a position of zero.
         for ( int speed : speeds )
         {
            bool found = false;
            for ( int t = 0; t < data.size() && !found; t++ )
            {
               if ( data[t].cell != data[i].cell || data[t].channel != data[i].channel || !limits[t].used[e] )
               {
                  continue;
               }
               for ( int s = 0; s < data[t].scanData.size() && !found; s++ )
               {
                  found =
                     static_cast<int>( data[t].scanData[s].rpm ) == speed && averageRadius( limits[t].rect[e], data[t], s ) >= 1.0;
               }
            }
            if ( !found )
            {
               return name + QString( " holds no data point at %1 rpm." ).arg( speed );
            }
         }
      }
   }
   return any ? QString() : QString( "Give the region of at least one edge." );
}

QString US_RotorCalibrationCalc::maskProblem( const QVector<US_DataIO::RawData>& data,
                                              const QRectF&                      mask,
                                              const QVector<double>&             boundaries,
                                              int                                minRpm )
{
   const QVector<int> speeds  = speedsOf( data, minRpm );
   const QString      problem = dataProblem( data, speeds, kMinMaskSpeeds );
   if ( !problem.isEmpty() )
   {
      return problem;
   }
   for ( const US_DataIO::RawData& d : data )
   {
      if ( d.cell != data[0].cell || d.channel != data[0].channel )
      {
         return "A calibration mask is calculated from one cell and channel; this run has more.";
      }
   }
   if ( !usable( mask ) )
   {
      return "The mask needs a lower and a higher radius and intensity.";
   }
   const int edges = boundaries.size();
   if ( edges < 2 || edges > kMaxEdges )
   {
      return QString( "The mask needs 2 to %1 edges." ).arg( kMaxEdges );
   }
   double left = mask.left();
   for ( int k = 0; k < edges; k++ )
   {
      const double right = k == edges - 1 ? mask.right() : boundaries[k];
      if ( !std::isfinite( right ) || right <= left || right > mask.right() )
      {
         return "The lines between the edges must rise from the left to the right of the mask.";
      }
      const QRectF rect( QPointF( left, mask.top() ), QPointF( right, mask.bottom() ) );
      for ( int speed : speeds )
      {
         bool found = false;
         for ( const US_DataIO::RawData& d : data )
         {
            for ( int s = 0; s < d.scanData.size() && !found; s++ )
            {
               found = static_cast<int>( d.scanData[s].rpm ) == speed && averageRadius( rect, d, s ) != 0;
            }
         }
         if ( !found )
         {
            return QString( "Edge %1 of the mask holds no data point at %2 rpm." ).arg( k + 1 ).arg( speed );
         }
      }
      left = right;
   }
   return QString();
}
