//! \file us_rotor_calibration_calc.h
#ifndef US_ROTOR_CALIBRATION_CALC_H
#define US_ROTOR_CALIBRATION_CALC_H

#include "us_dataIO.h"
#include "us_extern.h"

#include <QDateTime>
#include <QRectF>
#include <QString>
#include <QVector>

//! The stretch of a rotor from the edges seen in a multi-speed intensity run, free of any window.
//! The Rotor Calibration dialog and us_rotor_calc both use it.
class US_UTIL_EXTERN US_RotorCalibrationCalc
{
   public:
      //! The two edge regions of one triple.  A region holds the data points with a radius between left() and
      //! right() and an intensity between top() and bottom(), limits excluded.
      struct Limit
      {
            QRectF rect[2];                 //!< top and bottom of the channel
            bool   used[2]{ false, false }; //!< whether each is assigned
      };

      //! What the report names.
      struct Source
      {
            QString   rotor;
            QString   runID;
            QString   wavelength; //!< named by the mask report only
            QDateTime performed;
      };

      //! The mean stretch at one speed, with the zeroth-order term of the first fit removed.
      struct Stretch
      {
            int    rpm    = 0;
            double value  = 0.0; //!< cm
            double stdDev = 0.0; //!< cm
      };

      //! The estimated position of one channel at rest.
      struct Channel
      {
            int    cell      = 0; //!< counted from 1 in the order the data lists the cells
            int    channel   = 0; //!< counted from 1
            bool   hasTop    = false;
            bool   hasBottom = false;
            double top       = 0.0; //!< cm
            double bottom    = 0.0; //!< cm
      };

      //! The position of one edge of the calibration mask at rest.
      struct Edge
      {
            double position  = 0.0; //!< cm
            double stdDev    = 0.0; //!< cm
            double predicted = 0.0; //!< cm; 0 when the mask has no such edge
      };

      struct Result
      {
            double           coef[3]{ 0.0, 0.0, 0.0 };  //!< stretch = coef[0] + coef[1] rpm + coef[2] rpm^2
            bool             fitted[2]{ false, false }; //!< whether the first fit and the refit succeeded
            QVector<double>  x;                         //!< the speeds the dialog plots and both fits use
            QVector<double>  y;                         //!< the stretch at each x
            QVector<double>  sd1;                       //!< y plus one standard deviation
            QVector<double>  sd2;                       //!< y minus one standard deviation
            QVector<Stretch> stretches;                 //!< the report's stretch table, without its zero line
            QVector<Channel> channels;                  //!< the report's table of positions; empty for a mask
            QVector<Edge>    edges;                     //!< the report's table of edges; empty without a mask
            QString          report;

            //! The stretch in cm that the coefficients give at \a rpm.
            double           stretch( double rpm ) const;
            //! The largest distance in cm between the stretch table and the fitted curve at the same speed.
            double           largestMisfit() const;
      };

      static const int kMaxEdges        = 13;    //!< the mask's edges with a known position, without the first
      static const int kMinRegionSpeeds = 4;     //!< a fit of three terms to the speeds above the slowest
      static const int kMinMaskSpeeds   = 3;     //!< a fit of three terms to every speed
      static const int kMinSpeedStep    = 100;   //!< rpm; nearer speeds are one speed with a varying reading
      static const int kMaxSpeed        = 46340; //!< rpm; the square of a faster one exceeds a 32-bit integer

      //! The stretch from the top and bottom regions of each triple.  \a limits has one entry per triple of
      //! \a data; \a maxCell and \a maxChannel are the largest cell and channel numbers.
      static Result    fromRegions( const QVector<US_DataIO::RawData>& data,
                                    const QVector<Limit>&              limits,
                                    int                                maxCell,
                                    int                                maxChannel,
                                    const Source&                      source );

      //! The stretch from a calibration mask in one cell and channel.  Edge k lies between boundaries k - 1 and k;
      //! the first starts at the left of \a mask and the last ends at its right.  Speeds below \a minRpm are ignored.
      static Result    fromMask( const QVector<US_DataIO::RawData>& data,
                                 const QRectF&                      mask,
                                 const QVector<double>&             boundaries,
                                 int                                minRpm,
                                 const Source&                      source );

      //! The mean radius of a scan's points in \a region, or 0 when it holds none.
      static double    averageRadius( const QRectF& region, const US_DataIO::RawData& data, int scan );

      //! Channel A to H as 1 to 8, or 0.
      static int       channelNumber( char channel );

      //! Why fromRegions() cannot give a usable result, or empty.
      static QString   regionsProblem( const QVector<US_DataIO::RawData>& data, const QVector<Limit>& limits );

      //! Why fromMask() cannot give a usable result, or empty.
      static QString   maskProblem( const QVector<US_DataIO::RawData>& data,
                                    const QRectF&                      mask,
                                    const QVector<double>&             boundaries,
                                    int                                minRpm );
};
#endif
