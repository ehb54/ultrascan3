#ifndef US_HYDRODYN_ZERO_SD_H
#define US_HYDRODYN_ZERO_SD_H

#include "us_extern.h"
#include <QString>
#include <QStringList>
#include <QWidget>
#include <vector>

using namespace std;

// Standard deviations at zero or less in loaded curves, for the loaders of the SAS Data Utility and of the SEC-SAXS,
// UV-Vis, MALS and MALS+SAXS modules. When every point of a curve has one, some at zero or less and at least one
// positive, the loader sets the curve's standard deviations aside and, once the load is done, asks once for all such
// curves whether to interpolate them, drop those points, or drop all of the curve's standard deviations. What a curve
// keeps is then all positive, or nothing.

class US_EXTERN US_Hydrodyn_Zero_SD
{
   public:
      enum choice { INTERPOLATE, DROP_POINTS, DROP_ALL };

      // some at zero or less, at least one positive
      static bool    some_zero( const vector < double > & e );

      // none positive (all zero or less), or empty
      static bool    none_positive( const vector < double > & e );

      // the ones at zero or less replaced by linear interpolation in x between the nearest positive ones on either
      // side; a run at the start or the end takes the nearest positive one. False (e unchanged) when none is positive
      // or the sizes differ.
      static bool    fill( const vector < double > & x, vector < double > & e );

      // a curve's line in the question ("<name>: 9 of 50 points, q 0.01 to 0.042562, longest run 4"; one point:
      // "at q 0.016528") and the start of its notice ("<name> has 9 of 50 standard deviations at zero or less (...)")
      static void    describe( const QString &           name,
                               const vector < double > & x,
                               const vector < double > & e,
                               QString &                 line,
                               QString &                 notice );

      // the question, once for a load; closing it (escape) is Drop all SDs
      static choice  ask( QWidget * parent, const QString & title, const QStringList & lines );

      // a choice applied to one curve: x_string, x and I have one value per point, e the standard deviations as read.
      // After it, keep_e says whether the curve keeps standard deviations (then e holds them, all positive) and the
      // points are those kept. Returns what was done, for the notice.
      static QString apply( choice               c,
                            vector < QString > & x_string,
                            vector < double >  & x,
                            vector < double >  & I,
                            vector < double >  & e,
                            bool               & keep_e );
};

#endif
