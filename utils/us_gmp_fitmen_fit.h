//! \file us_gmp_fitmen_fit.h
//! The fit-meniscus arithmetic of the GMP FITMEN review, without widgets:
//! the fit table text, its parsing, the meniscus polynomial fit and the
//! meniscus+bottom weighted average, as US_FitMeniscus computes them.
#ifndef US_GMP_FITMEN_FIT_H
#define US_GMP_FITMEN_FIT_H

#include "us_extern.h"
#include <QString>
#include <QStringList>
#include <QVector>

//! One fit-meniscus model as a fit table row: radii and the model's variance.
struct US_GmpFitmenRow
{
      double meniscus = 0.0;
      double bottom   = 0.0; //!< 0 when the model has no bottom
      double variance = 0.0;
};

//! A parsed fit table: rows with a first value in [5, 8], in table order.
struct US_GmpFitmenTable
{
      QVector<double> meniscus;
      QVector<double> bottom; //!< empty for a two-column table
      QVector<double> rmsd;

      bool            threeColumn() const
      {
         return !bottom.isEmpty();
      }
      int count() const
      {
         return meniscus.size();
      }
};

//! The meniscus fit: a polynomial of the chosen order through (radius, rmsd).
struct US_GmpFitmenFit2D
{
      bool            ok = false;
      QString         error;             //!< why there is no fit
      double          recommended = 0.0; //!< the minimum, rounded to 5 decimals
      double          minimum     = 0.0; //!< the minimum before rounding
      double          rmsError    = 0.0; //!< RMS error of the curve to the points
      QVector<double> coefficients;      //!< the polynomial, constant term first
      QVector<double> curveX;            //!< the curve, every 0.001 cm over the plotted range
      QVector<double> curveY;
      double          plotMinX = 0.0, plotMaxX = 0.0, plotMinY = 0.0, plotMaxY = 0.0;
};

//! The meniscus+bottom fit: the weighted average around the lowest-RMSD row.
struct US_GmpFitmenFit3D
{
      bool    ok = false;
      QString error;
      double  meniscus    = 0.0; //!< recommended meniscus, rounded to 5 decimals
      double  bottom      = 0.0; //!< recommended bottom, rounded to 5 decimals
      double  lowMeniscus = 0.0; //!< the lowest-RMSD row
      double  lowBottom   = 0.0;
      int     lowRow      = 0;   //!< 1-based, as the desktop reports it
      double  midMeniscus = 0.0; //!< mid-points of the ranges
      double  midBottom   = 0.0;
      double  minRmsd     = 0.0;
      double  maxRmsd     = 0.0;
};

namespace US_GmpFitmenFit
{
//! Fit orders the desktop offers.
const int                        minOrder     = 2;
const int                        maxOrder     = 9;
const int                        defaultOrder = 2;

//! \a value as the desktop shows and stores it: printed with 5 decimals.
US_UTIL_EXTERN double            round5( double value );

//! The lines of the fit table US_FitMeniscus::scan_dbase_auto writes for one
//! analysis set: "meniscus rmsd", "bottom rmsd" (a bottom-only file) or
//! "meniscus bottom rmsd", rmsd = sqrt(variance), sorted as text.
US_UTIL_EXTERN QStringList       tableLines( const QVector<US_GmpFitmenRow>& rows, bool bottomOnlyFile );

//! The table US_FitMeniscus::load_data reads from \a lines: rows whose
//! first value is outside [5, 8] are dropped.
US_UTIL_EXTERN US_GmpFitmenTable parse( const QStringList& lines );

//! US_FitMeniscus::plot_2d's fit of \a order (2 to 9).
US_UTIL_EXTERN US_GmpFitmenFit2D fit2d( const US_GmpFitmenTable& table, int order );

//! US_FitMeniscus::plot_3d's fit.  A set that is not a square grid in
//! meniscus-major order is refused: the desktop's neighbour indexing is
//! only right for one.
US_UTIL_EXTERN US_GmpFitmenFit3D fit3d( const US_GmpFitmenTable& table );

//! The row nearest a selection, as US_FitMeniscus::index_model_setfit finds it.
US_UTIL_EXTERN int               nearestRow( const US_GmpFitmenTable& table, double meniscus, double bottom );
} // namespace US_GmpFitmenFit

#endif
