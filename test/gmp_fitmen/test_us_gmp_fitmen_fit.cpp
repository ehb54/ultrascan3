//! \file test_us_gmp_fitmen_fit.cpp
// The fit against US_FitMeniscus::plot_2d and plot_3d, whose arithmetic is
// copied below as it stands in us_fit_meniscus.cpp.
#include "us_gmp_fitmen_fit.h"
#include "us_matrix.h"

#include <gtest/gtest.h>

#include <cmath>
#include <random>

namespace
{
double sq( double x )
{
   return x * x;
}

// plot_2d: the minimum, as le_men_sel shows it, and the RMS error text.
bool oracle2d( QVector<double> v_meni, QVector<double> v_rmsd, int order, double& menSel, double& rmsErr )
{
   int     count         = v_meni.count();
   double* radius_values = v_meni.data();
   double* rmsd_values   = v_rmsd.data();
   if ( count < 3 )
   {
      return false;
   }
   double c[10];
   if ( !US_Matrix::lsfit( c, radius_values, rmsd_values, count, order + 1 ) )
   {
      return false;
   }
   double rms_err = 0.0;
   for ( int i = 0; i < count; i++ )
   {
      double x      = radius_values[i];
      double y      = rmsd_values[i];
      double y_calc = c[0];
      for ( int j = 1; j <= order; j++ )
      {
         y_calc += c[j] * pow( x, j );
      }
      rms_err += sq( fabs( y_calc - y ) );
   }
   rmsErr = QString::number( sqrt( rms_err / count ), 'e', 5 ).toDouble();
   double fit_xvl;
   if ( order == 2 )
   {
      fit_xvl = -c[1] / ( 2.0 * c[2] );
   }
   else
   {
      double dxdy[9];
      double d2xdy2[8];
      for ( int i = 0; i < order; i++ )
      {
         dxdy[i] = c[i + 1] * ( i + 1 );
      }
      for ( int i = 0; i < order - 1; i++ )
      {
         d2xdy2[i] = dxdy[i + 1] * ( i + 1 );
      }
      double q[3];
      US_Matrix::lsfit( q, radius_values, rmsd_values, count, 3 );
      fit_xvl              = -q[1] / ( 2.0 * q[2] );
      const double epsilon = 1.0e-4;
      int          k       = 0;
      double       f;
      double       f_prime;
      do
      {
         f = dxdy[0];
         for ( int i = 1; i < order; i++ )
         {
            f += dxdy[i] * pow( fit_xvl, i );
         }
         f_prime = d2xdy2[0];
         for ( int i = 1; i < order - 1; i++ )
         {
            f_prime += d2xdy2[i] * pow( fit_xvl, i );
         }
         if ( fabs( f ) < epsilon )
         {
            break;
         }
         if ( k++ > 10 )
         {
            break;
         }
         fit_xvl -= f / f_prime;
      } while ( true );
   }
   menSel = QString::number( fit_xvl, 'f', 5 ).toDouble();
   return true;
}

// plot_3d: the fitted meniscus and bottom, as le_men_fit and le_bot_fit show them.
void oracle3d( const QVector<double>& v_meni,
               const QVector<double>& v_bott,
               const QVector<double>& v_rmsd,
               double&                menFit,
               double&                botFit,
               int&                   lowIx )
{
   double min_z = 1.0e+99, max_z = -1.0e+99;
   int    min_ix = -1;
   for ( int ii = 0; ii < v_meni.size(); ii++ )
   {
      double rrmsd = v_rmsd[ii];
      max_z        = qMax( max_z, rrmsd );
      if ( rrmsd < min_z )
      {
         min_z  = rrmsd;
         min_ix = ii + 1;
      }
   }
   double     min_r   = 1.0 / max_z;
   int        nmeni   = v_meni.count( v_meni[0] );
   int        nbott   = v_bott.count( v_bott[0] );
   int        ix_best = min_ix - 1;
   int        ix_men  = ix_best / nbott;
   int        ix_bot  = ix_best % nbott;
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
   for ( int ii = 0; ii < ixs.count(); ii++ )
   {
      int    jx     = ixs[ii];
      double f_rmsd = 1.0 / v_rmsd[jx] - min_r;
      f_meni += ( v_meni[jx] * f_rmsd );
      f_bott += ( v_bott[jx] * f_rmsd );
      w_rmsd += f_rmsd;
   }
   f_meni /= w_rmsd;
   f_bott /= w_rmsd;
   menFit = QString::number( f_meni, 'f', 5 ).toDouble();
   botFit = QString::number( f_bott, 'f', 5 ).toDouble();
   lowIx  = min_ix;
}

QVector<US_GmpFitmenRow> meniscusSet( std::mt19937& rng, int n, double centre )
{
   std::uniform_real_distribution<double> noise( -0.02, 0.02 );
   QVector<US_GmpFitmenRow>               rows;
   for ( int ii = 0; ii < n; ii++ )
   {
      const double m    = 5.80 + 0.01 * ii;
      const double rmsd = 0.004 + 0.5 * sq( m - centre ) * ( 1.0 + noise( rng ) );
      rows << US_GmpFitmenRow{ m, 0.0, rmsd * rmsd };
   }
   return rows;
}

QVector<US_GmpFitmenRow> gridSet( std::mt19937& rng, int n, double mc, double bc )
{
   std::uniform_real_distribution<double> noise( -0.05, 0.05 );
   QVector<US_GmpFitmenRow>               rows;
   for ( int im = 0; im < n; im++ )
   {
      for ( int ib = 0; ib < n; ib++ )
      {
         const double m    = 5.90 + 0.005 * im;
         const double b    = 7.10 + 0.01 * ib;
         const double rmsd = 0.003 + ( sq( m - mc ) + 0.3 * sq( b - bc ) ) * ( 1.0 + noise( rng ) );
         rows << US_GmpFitmenRow{ m, b, rmsd * rmsd };
      }
   }
   return rows;
}
} // namespace

TEST( US_GmpFitmenFit, TableLinesAreFormattedAndSortedAsTheScanWritesThem )
{
   QVector<US_GmpFitmenRow> rows{ { 6.1, 0.0, 0.0004 }, { 5.95, 0.0, 0.0001 } };
   const QStringList        lines = US_GmpFitmenFit::tableLines( rows, false );
   ASSERT_EQ( lines.size(), 2 );
   EXPECT_EQ( lines[0], "5.950000 1.000000e-02" );
   EXPECT_EQ( lines[1], "6.100000 2.000000e-02" );

   QVector<US_GmpFitmenRow> three{ { 6.0, 7.2, 0.0001 } };
   EXPECT_EQ( US_GmpFitmenFit::tableLines( three, false )[0], "6.000000 7.200000 1.000000e-02" );
   EXPECT_EQ( US_GmpFitmenFit::tableLines( three, true )[0], "7.200000 1.000000e-02" );
}

TEST( US_GmpFitmenFit, ParseDropsRowsOutsideFiveToEight )
{
   const US_GmpFitmenTable t = US_GmpFitmenFit::parse( { "4.9 0.1", "6.0 0.2", "8.1 0.3", "6.1 7.1 0.4" } );
   ASSERT_EQ( t.count(), 2 );
   EXPECT_DOUBLE_EQ( t.meniscus[0], 6.0 );
   EXPECT_DOUBLE_EQ( t.rmsd[1], 0.4 );
   EXPECT_EQ( t.bottom.size(), 1 );
}

TEST( US_GmpFitmenFit, MeniscusFitMatchesTheDesktopAtEveryOrder )
{
   std::mt19937 rng( 20261212 );
   for ( int trial = 0; trial < 40; trial++ )
   {
      const auto              rows = meniscusSet( rng, 9 + trial % 13, 5.86 + 0.002 * trial );
      const US_GmpFitmenTable t    = US_GmpFitmenFit::parse( US_GmpFitmenFit::tableLines( rows, false ) );
      for ( int order = US_GmpFitmenFit::minOrder; order <= US_GmpFitmenFit::maxOrder; order++ )
      {
         double     menSel = 0.0, rmsErr = 0.0;
         const bool ok = oracle2d( t.meniscus, t.rmsd, order, menSel, rmsErr );
         const auto f  = US_GmpFitmenFit::fit2d( t, order );
         if ( !ok )
         {
            EXPECT_FALSE( f.ok ) << "trial " << trial << " order " << order;
            continue;
         }
         if ( !std::isfinite( menSel ) )
         {
            continue;
         }
         ASSERT_TRUE( f.ok ) << f.error.toStdString();
         EXPECT_EQ( f.recommended, menSel ) << "trial " << trial << " order " << order;
         EXPECT_EQ( f.rmsError, rmsErr );
      }
   }
}

TEST( US_GmpFitmenFit, MeniscusFitNeedsThreePoints )
{
   const US_GmpFitmenTable t = US_GmpFitmenFit::parse( { "6.0 0.1", "6.1 0.2" } );
   EXPECT_FALSE( US_GmpFitmenFit::fit2d( t, 2 ).ok );
   EXPECT_FALSE( US_GmpFitmenFit::fit2d( t, 10 ).ok );
}

TEST( US_GmpFitmenFit, CurveIsSampledEveryThousandthOverThePlottedRange )
{
   std::mt19937            rng( 7 );
   const US_GmpFitmenTable t = US_GmpFitmenFit::parse( US_GmpFitmenFit::tableLines( meniscusSet( rng, 11, 5.9 ), false ) );
   const auto              f = US_GmpFitmenFit::fit2d( t, 2 );
   ASSERT_TRUE( f.ok );
   EXPECT_EQ( f.curveX.size(), (int) ( ( 0.1 + 2 * 0.01 ) / 0.001 ) );
   EXPECT_NEAR( f.curveX[0], 5.79, 1e-12 );
}

TEST( US_GmpFitmenFit, CoefficientsGiveTheCurve )
{
   std::mt19937 rng( 11 );
   for ( int order = 2; order <= 3; order++ )
   {
      const US_GmpFitmenTable t = US_GmpFitmenFit::parse( US_GmpFitmenFit::tableLines( meniscusSet( rng, 11, 5.9 ), false ) );
      const auto              f = US_GmpFitmenFit::fit2d( t, order );
      ASSERT_TRUE( f.ok );
      ASSERT_EQ( f.coefficients.size(), order + 1 );
      for ( int i = 0; i < f.curveX.size(); i += 7 )
      {
         double y     = f.coefficients[0];
         double scale = fabs( y );
         for ( int j = 1; j <= order; j++ )
         {
            const double term = f.coefficients[j] * pow( f.curveX[i], j );
            y += term;
            scale += fabs( term );
         }
         // The terms cancel, so rounding (and fused multiply-add on arm64) scales with their size
         EXPECT_NEAR( y, f.curveY[i], 1e-13 * scale ) << "order " << order << " point " << i;
      }
   }
}

TEST( US_GmpFitmenFit, MeniscusBottomFitMatchesTheDesktopOnSquareGrids )
{
   std::mt19937 rng( 1212 );
   for ( int trial = 0; trial < 40; trial++ )
   {
      const int               n      = 3 + trial % 6;
      const auto              rows   = gridSet( rng, n, 5.90 + 0.001 * trial, 7.10 + 0.002 * trial );
      const US_GmpFitmenTable t      = US_GmpFitmenFit::parse( US_GmpFitmenFit::tableLines( rows, false ) );
      double                  menFit = 0.0, botFit = 0.0;
      int                     lowIx = 0;
      oracle3d( t.meniscus, t.bottom, t.rmsd, menFit, botFit, lowIx );
      const auto f = US_GmpFitmenFit::fit3d( t );
      ASSERT_TRUE( f.ok ) << f.error.toStdString();
      EXPECT_EQ( f.meniscus, menFit ) << "trial " << trial;
      EXPECT_EQ( f.bottom, botFit ) << "trial " << trial;
      EXPECT_EQ( f.lowRow, lowIx );
   }
}

TEST( US_GmpFitmenFit, MeniscusBottomFitRefusesANonSquareSet )
{
   std::mt19937 rng( 3 );
   auto         rows = gridSet( rng, 3, 5.905, 7.11 );
   rows.removeLast();
   const auto f = US_GmpFitmenFit::fit3d( US_GmpFitmenFit::parse( US_GmpFitmenFit::tableLines( rows, false ) ) );
   EXPECT_FALSE( f.ok );
   EXPECT_TRUE( f.error.contains( "grid" ) );
}

TEST( US_GmpFitmenFit, NearestRowIsTheDesktopsSetFitIndex )
{
   const US_GmpFitmenTable t = US_GmpFitmenFit::parse( { "5.9 0.3", "6.0 0.1", "6.1 0.2" } );
   EXPECT_EQ( US_GmpFitmenFit::nearestRow( t, 6.04, 0.0 ), 1 );
   EXPECT_EQ( US_GmpFitmenFit::nearestRow( t, 6.06, 0.0 ), 2 );
   const US_GmpFitmenTable g = US_GmpFitmenFit::parse( { "5.9 7.1 0.3", "5.9 7.2 0.1", "6.0 7.1 0.2", "6.0 7.2 0.4" } );
   EXPECT_EQ( US_GmpFitmenFit::nearestRow( g, 5.99, 7.19 ), 3 );
}
