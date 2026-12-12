//! \file us_gmp_fitmen_fit.cpp
#include "us_gmp_fitmen_fit.h"
#include "us_matrix.h"

#include <QRegularExpression>
#include <QtMath>

#include <cmath>

namespace
{
double sq( double x )
{
   return x * x;
}
} // namespace

double US_GmpFitmenFit::round5( double value )
{
   return QString::number( value, 'f', 5 ).toDouble();
}

QStringList US_GmpFitmenFit::tableLines( const QVector<US_GmpFitmenRow>& rows, bool bottomOnlyFile )
{
   QStringList lines;
   for ( const US_GmpFitmenRow& r : rows )
   {
      const double rmsd = sqrt( r.variance );
      QString      line = QString::number( r.meniscus, 'f', 6 ) + " " + QString::number( rmsd, 'e', 6 );
      if ( r.bottom > 1.0 )
      {
         line = bottomOnlyFile ? QString::number( r.bottom, 'f', 6 ) + " " + QString::number( rmsd, 'e', 6 )
                               : QString::number( r.meniscus, 'f', 6 ) + " " + QString::number( r.bottom, 'f', 6 ) +
                                    " " + QString::number( rmsd, 'e', 6 );
      }
      lines << line;
   }
   lines.sort();
   return lines;
}

US_GmpFitmenTable US_GmpFitmenFit::parse( const QStringList& lines )
{
   US_GmpFitmenTable t;
   QString           contents = lines.join( "\n" );
   contents.replace( QRegularExpression( "[^0-9eE\\.\\n\\+\\-]+" ), " " );
   for ( const QString& line : contents.split( "\n", Qt::SkipEmptyParts ) )
   {
      QStringList values = line.split( ' ', Qt::SkipEmptyParts );
      int         n      = values.size();
      if ( n < 2 )
      {
         continue;
      }
      if ( n > 3 )
      {
         values.removeFirst();
         n--;
      }
      const double first  = values[ 0 ].toDouble();
      const double second = values[ 1 ].toDouble();
      if ( first < 5.0 || first > 8.0 )
      {
         continue;
      }
      if ( n == 3 )
      {
         t.meniscus << first;
         t.bottom << second;
         t.rmsd << values[ 2 ].toDouble();
      }
      else
      {
         t.meniscus << first;
         t.rmsd << second;
      }
   }
   return t;
}

US_GmpFitmenFit2D US_GmpFitmenFit::fit2d( const US_GmpFitmenTable& table, int order )
{
   US_GmpFitmenFit2D f;
   if ( order < minOrder || order > maxOrder )
   {
      f.error = "The fit order must be from 2 to 9";
      return f;
   }
   const int count = table.count();
   if ( count < 3 )
   {
      f.error = "The fit needs at least 3 points";
      return f;
   }

   QVector<double> xs = table.meniscus;
   QVector<double> ys = table.rmsd;
   double          minx = 1e20, maxx = 0.0, miny = 1e20, maxy = 0.0;
   for ( int ii = 0; ii < count; ii++ )
   {
      minx = qMin( minx, xs[ ii ] );
      maxx = qMax( maxx, xs[ ii ] );
      miny = qMin( miny, ys[ ii ] );
      maxy = qMax( maxy, ys[ ii ] );
   }
   const double overscan = ( maxx - minx ) * 0.10;
   const double dy       = fabs( maxy - miny ) / 10.0;
   f.plotMinX            = minx - overscan;
   f.plotMaxX            = maxx + overscan;
   f.plotMinY            = miny - dy;
   f.plotMaxY            = maxy + dy;

   double c[ 10 ];
   if ( !US_Matrix::lsfit( c, xs.data(), ys.data(), count, order + 1 ) )
   {
      f.error = "The data is inadequate for this fit order";
      return f;
   }

   f.coefficients = QVector<double>( c, c + order + 1 );

   const int fit_count = (int) ( ( maxx - minx + 2 * overscan ) / 0.001 );
   f.curveX.resize( fit_count );
   f.curveY.resize( fit_count );
   double x = minx - overscan;
   for ( int i = 0; i < fit_count; i++, x += 0.001 )
   {
      f.curveX[ i ] = x;
      f.curveY[ i ] = c[ 0 ];
      for ( int j = 1; j <= order; j++ )
      {
         f.curveY[ i ] += c[ j ] * pow( x, j );
      }
   }

   double rms_err = 0.0;
   for ( int i = 0; i < count; i++ )
   {
      double y_calc = c[ 0 ];
      for ( int j = 1; j <= order; j++ )
      {
         y_calc += c[ j ] * pow( xs[ i ], j );
      }
      rms_err += sq( fabs( y_calc - ys[ i ] ) );
   }
   f.rmsError = QString::number( sqrt( rms_err / count ), 'e', 5 ).toDouble();

   double fit_xvl;
   if ( order == 2 )
   {
      fit_xvl = -c[ 1 ] / ( 2.0 * c[ 2 ] );
   }
   else
   {
      double dxdy[ 9 ];
      double d2xdy2[ 8 ];
      for ( int i = 0; i < order; i++ )
      {
         dxdy[ i ] = c[ i + 1 ] * ( i + 1 );
      }
      for ( int i = 0; i < order - 1; i++ )
      {
         d2xdy2[ i ] = dxdy[ i + 1 ] * ( i + 1 );
      }
      double q[ 3 ];
      US_Matrix::lsfit( q, xs.data(), ys.data(), count, 3 );
      fit_xvl              = -q[ 1 ] / ( 2.0 * q[ 2 ] );
      const double epsilon = 1.0e-4;
      int          k       = 0;
      while ( true )
      {
         double fv = dxdy[ 0 ];
         for ( int i = 1; i < order; i++ )
         {
            fv += dxdy[ i ] * pow( fit_xvl, i );
         }
         double fp = d2xdy2[ 0 ];
         for ( int i = 1; i < order - 1; i++ )
         {
            fp += d2xdy2[ i ] * pow( fit_xvl, i );
         }
         if ( fabs( fv ) < epsilon )
         {
            break;
         }
         if ( k++ > 10 )
         {
            break;
         }
         fit_xvl -= fv / fp;
      }
   }

   if ( !std::isfinite( fit_xvl ) )
   {
      f.error = "The fit has no minimum";
      return f;
   }
   f.minimum     = fit_xvl;
   f.recommended = round5( fit_xvl );
   f.ok          = true;
   return f;
}

US_GmpFitmenFit3D US_GmpFitmenFit::fit3d( const US_GmpFitmenTable& table )
{
   US_GmpFitmenFit3D f;
   const int         count = table.count();
   if ( !table.threeColumn() || count < 1 )
   {
      f.error = "The fit needs meniscus, bottom and RMSD rows";
      return f;
   }

   double min_x = 1.0e+99, min_y = 1.0e+99, min_z = 1.0e+99;
   double max_x = -1.0e+99, max_y = -1.0e+99, max_z = -1.0e+99;
   int    min_ix = -1;
   for ( int ii = 0; ii < count; ii++ )
   {
      const double rmeni = table.meniscus[ ii ];
      const double rbott = table.bottom[ ii ];
      const double rrmsd = table.rmsd[ ii ];
      min_x              = qMin( min_x, rmeni );
      max_x              = qMax( max_x, rmeni );
      min_y              = qMin( min_y, rbott );
      max_y              = qMax( max_y, rbott );
      max_z              = qMax( max_z, rrmsd );
      if ( rrmsd < min_z )
      {
         min_z         = rrmsd;
         f.lowMeniscus = rmeni;
         f.lowBottom   = rbott;
         min_ix        = ii + 1;
      }
   }
   const double min_r = 1.0 / max_z;
   f.lowRow           = min_ix;
   f.minRmsd          = min_z;
   f.maxRmsd          = max_z;
   f.midMeniscus      = ( min_x + max_x ) * 0.5;
   f.midBottom        = ( min_y + max_y ) * 0.5;

   // The desktop names these the other way round; the indexing below is only
   // right when the two counts are equal and the rows fill the grid.
   const int nmeni = table.meniscus.count( table.meniscus[ 0 ] );
   const int nbott = table.bottom.count( table.bottom[ 0 ] );
   if ( nmeni != nbott || nmeni * nbott != count )
   {
      f.error = "The meniscus and bottom values do not form a square grid";
      return f;
   }

   const int  ix_best = min_ix - 1;
   const int  ix_men  = ix_best / nbott;
   const int  ix_bot  = ix_best % nbott;
   QList<int> ixs;
   for ( int jmx = ix_men - 1; jmx < ix_men + 2; jmx++ )
   {
      if ( jmx < 0 || jmx >= nmeni )
      {
         continue;
      }
      for ( int jbx = ix_bot - 1; jbx < ix_bot + 2; jbx++ )
      {
         if ( jbx < 0 || jbx >= nbott )
         {
            continue;
         }
         ixs << ( jmx * nbott + jbx );
      }
   }

   double f_meni = 0.0, f_bott = 0.0, w_rmsd = 0.0;
   for ( int jx : ixs )
   {
      const double f_rmsd = 1.0 / table.rmsd[ jx ] - min_r;
      f_meni += table.meniscus[ jx ] * f_rmsd;
      f_bott += table.bottom[ jx ] * f_rmsd;
      w_rmsd += f_rmsd;
   }
   if ( !( w_rmsd > 0.0 ) )
   {
      f.error = "The RMSD values around the best row do not differ";
      return f;
   }
   f.meniscus = round5( f_meni / w_rmsd );
   f.bottom   = round5( f_bott / w_rmsd );
   f.ok       = true;
   return f;
}

int US_GmpFitmenFit::nearestRow( const US_GmpFitmenTable& table, double meniscus, double bottom )
{
   int ix = 0;
   if ( table.threeColumn() )
   {
      double low = 1.0e+99;
      for ( int ii = 0; ii < table.count(); ii++ )
      {
         double d = sq( meniscus - table.meniscus[ ii ] ) + sq( bottom - table.bottom[ ii ] );
         d        = ( d == 0.0 ) ? 0.0 : sqrt( d );
         if ( d < low )
         {
            ix  = ii;
            low = d;
         }
      }
   }
   else
   {
      double low = 1.0e+99;
      for ( int ii = 0; ii < table.count(); ii++ )
      {
         const double d = qAbs( meniscus - table.meniscus[ ii ] );
         if ( d < low )
         {
            ix  = ii;
            low = d;
         }
      }
   }
   return ix;
}
