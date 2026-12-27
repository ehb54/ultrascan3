//! \file rotor_calibration_data.h
// Synthetic calibration runs whose edges move with a known stretch.  fixtures/rotor_calibration/reference.txt
// holds what US_RotorCalibration::calculate() gave for them before its calculation left the dialog.
#ifndef ROTOR_CALIBRATION_DATA_H
#define ROTOR_CALIBRATION_DATA_H

#include "us_rotor_calibration_calc.h"

#include <cmath>

namespace rotor_calibration_data
{
//! The stretch in cm that the data is made with.
inline double stretch( double rpm )
{
   return 1.18423e-07 * rpm + 5.76415e-12 * rpm * rpm;
}

//! One triple whose intensity steps up and down in turn at \a edges, each scan's edges off by up to \a wobble cm.
inline US_DataIO::RawData triple( int                    cell,
                                  char                   channel,
                                  const QVector<double>& edges,
                                  const QVector<int>&    speeds,
                                  int                    scansPerSpeed,
                                  double                 wobble )
{
   US_DataIO::RawData d;
   d.type[0] = 'R';
   d.type[1] = 'I';
   d.cell    = cell;
   d.channel = channel;
   for ( int k = 0; k < 1501; k++ )
   {
      d.xvalues << 5.7 + 0.001 * k;
   }
   for ( int s = 0; s < speeds.size(); s++ )
   {
      for ( int n = 0; n < scansPerSpeed; n++ )
      {
         US_DataIO::Scan scan;
         scan.rpm        = speeds[s];
         scan.wavelength = 260;
         for ( double radius : d.xvalues )
         {
            double v = 0.0;
            for ( int e = 0; e < edges.size(); e++ )
            {
               const double jitter = wobble * std::sin( 1.7 * cell + 2.3 * channel + 0.9 * s + 1.3 * n + 2.1 * e + 0.6 * e * s );
               const double edge   = edges[e] + stretch( speeds[s] ) + jitter;
               v += ( e % 2 ? -1.0 : 1.0 ) * 0.5 * ( 1.0 + std::tanh( ( radius - edge ) / 0.004 ) );
            }
            scan.rvalues << 150.0 + 2850.0 * v;
         }
         d.scanData << scan;
      }
   }
   return d;
}

inline QRectF box( double left, double right, double low, double high )
{
   return QRectF( QPointF( left, low ), QPointF( right, high ) );
}

struct Run
{
      QString                                 name;
      QVector<US_DataIO::RawData>             data;
      QVector<US_RotorCalibrationCalc::Limit> limits;
      int                                     maxCell    = 0;
      int                                     maxChannel = 0;
      bool                                    isMask     = false;
      QRectF                                  mask;
      QVector<double>                         boundaries;
      int                                     minRpm = 10000;

      US_RotorCalibrationCalc::Result         calculate() const
      {
         const US_RotorCalibrationCalc::Source source{
            "Default Rotor", "Cal-run", "260", QDateTime( QDate( 2026, 12, 1 ), QTime( 9, 30 ) )
         };
         return isMask ? US_RotorCalibrationCalc::fromMask( data, mask, boundaries, minRpm, source )
                       : US_RotorCalibrationCalc::fromRegions( data, limits, maxCell, maxChannel, source );
      }
};

//! Top and bottom regions in every triple, without the bottom of cell 2, channel B.
inline Run regions( const QString& name, int cells, int channels, const QVector<int>& speeds, int scansPerSpeed, double wobble )
{
   Run run;
   run.name       = name;
   run.maxCell    = cells;
   run.maxChannel = channels;
   for ( int c = 1; c <= cells; c++ )
   {
      for ( int h = 0; h < channels; h++ )
      {
         const double top    = 5.8 + 0.01 * c + 0.005 * h;
         const double bottom = 7.1 + 0.002 * c;
         run.data << triple( c, static_cast<char>( 'A' + h ), { top, bottom }, speeds, scansPerSpeed, wobble );
         US_RotorCalibrationCalc::Limit limit;
         limit.rect[0] = box( top - 0.03, top + 0.06, 200, 2950 );
         limit.rect[1] = box( bottom - 0.03, bottom + 0.06, 200, 2950 );
         limit.used[0] = true;
         limit.used[1] = !( c == 2 && h == 1 );
         run.limits << limit;
      }
   }
   return run;
}

inline Run mask( const QString& name, const QVector<int>& speeds, int minRpm, double wobble, int edges = 13 )
{
   const QVector<double> known{ 5.93, 6.02, 6.10, 6.23, 6.31, 6.41, 6.55, 6.65, 6.73, 6.86, 6.94, 7.07, 7.15 };
   const QVector<double> used = known.mid( 0, edges );
   Run                   run;
   run.name       = name;
   run.isMask     = true;
   run.minRpm     = minRpm;
   run.maxCell    = 1;
   run.maxChannel = 1;
   run.data << triple( 1, 'A', used, speeds, 2, wobble );
   run.mask = box( 5.88, used.last() + 0.06, 200, 2950 );
   for ( int i = 0; i + 1 < used.size(); i++ )
   {
      run.boundaries << ( used[i] + used[i + 1] ) / 2 + 0.01;
   }
   run.boundaries << used.last() + 0.05;
   return run;
}

//! The runs of reference.txt, in its order.
inline QVector<Run> referenceRuns()
{
   return { regions( "four-cells", 4, 2, { 10000, 20000, 30000, 40000, 50000 }, 3, 8e-4 ),
            regions( "uneven", 4, 1, { 50000, 3000, 42000, 15000, 6000, 30000 }, 1, 9e-4 ),
            regions( "two-cells", 2, 2, { 10000, 20000, 35000, 50000 }, 2, 7e-4 ),
            regions( "clean", 4, 1, { 10000, 20000, 30000, 40000, 50000, 60000 }, 1, 0 ),
            mask( "mask", { 3000, 10000, 20000, 30000, 40000, 50000, 60000 }, 10000, 9e-4 ),
            mask( "mask-min", { 3000, 10000, 20000, 30000, 40000, 50000, 60000 }, 20000, 1.2e-3 ),
            mask( "mask-few", { 10000, 20000, 30000, 40000 }, 10000, 8e-4, 4 ) };
}

//! A run that the headless program accepts.
inline Run usable()
{
   return regions( "usable", 4, 2, { 10000, 20000, 30000, 40000 }, 2, 0 );
}
} // namespace rotor_calibration_data
#endif
