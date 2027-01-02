//! \file test_us_solve_sim.cpp
// test_us_solve_sim.cpp - Unit tests for US_SolveSim noise removal and NNLS
#include "qt_test_base.h"
#include "us3_test_io.h"
#include "us_astfem_math.h"
#include "us_constants.h"
#include "us_math2.h"
#include "us_settings.h"
#include "us_sim_cache.h"
#include "us_solve_sim.h"
#include <QFile>
#include <QLockFile>
#include <QPair>
#include <QTemporaryDir>
#include <QThread>
#include <QVector>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <random>
#include <thread>

namespace
{
// Moving, diffusing, radially diluting boundary (Faxen-like approximation)
double boundary( double sval, double dval, double radius, double time )
{
   const double omega2 = pow( 2.0 * M_PI * 50000.0 / 60.0, 2 );
   const double rbound = 5.9 * exp( sval * omega2 * time );

   return exp( -2.0 * sval * omega2 * time ) * 0.5 * erfc( ( rbound - radius ) / ( 2.0 * sqrt( dval * time ) ) );
}

// Reference projection:  remove per-scan (RI) and/or per-radius (TI) means
//  of scan-major values
void project( int noisflag, int nscans, int npoints, double* vals )
{
   QVector<double> smean( nscans, 0.0 );
   QVector<double> rmean( npoints, 0.0 );
   double          gmean = 0.0;

   for ( int ss = 0; ss < nscans; ss++ )
   {
      for ( int rr = 0; rr < npoints; rr++ )
      {
         double val = vals[ss * npoints + rr];
         smean[ss] += val / npoints;
         rmean[rr] += val / nscans;
         gmean += val / ( nscans * npoints );
      }
   }

   bool fit_ti = ( noisflag & 1 ) != 0;
   bool fit_ri = ( noisflag & 2 ) != 0;

   for ( int ss = 0; ss < nscans; ss++ )
   {
      for ( int rr = 0; rr < npoints; rr++ )
      {
         vals[ss * npoints + rr] -=
            ( fit_ti ? rmean[rr] : 0.0 ) + ( fit_ri ? smean[ss] : 0.0 ) - ( fit_ti && fit_ri ? gmean : 0.0 );
      }
   }
}
}

// ============================================================================
// NNLS WITH ALGEBRAIC NOISE REMOVAL (closed-form boundary columns)
// ============================================================================

class TestUSSolveSimNnlsNoise : public QtTestBase
{
   protected:
      enum
      {
         NSCANS  = 12,
         NPOINTS = 40,
         NTOTAL  = NSCANS * NPOINTS
      };

      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );

         // A columns:  6 s values x 3 D values, scan-major rows
         for ( int is = 0; is < 6; is++ )
         {
            for ( int id = 0; id < 3; id++ )
            {
               for ( int ss = 0; ss < NSCANS; ss++ )
               {
                  for ( int rr = 0; rr < NPOINTS; rr++ )
                  {
                     amat << boundary(
                        ( 2.0 + 1.5 * is ) * 1.0e-13, ( 3.0 + 2.0 * id ) * 1.0e-7, 6.0 + rr * 0.025, 1200.0 + ss * 500.0 );
                  }
               }
            }
         }

         nsolutes = amat.size() / NTOTAL;
         ctrue.fill( 0.0, nsolutes );
         ctrue[4]  = 0.3;
         ctrue[9]  = 0.5;
         ctrue[14] = 0.2;
      }

      // Model data plus TI noise, RI noise and random noise
      QVector<double> makeData( double tiamp, double riamp, double rndamp, unsigned seed )
      {
         std::mt19937                     gen( seed );
         std::normal_distribution<double> gauss( 0.0, 1.0 );
         QVector<double>                  tinoi( NPOINTS );
         QVector<double>                  rinoi( NSCANS );
         for ( double& val : tinoi )
         {
            val = tiamp * gauss( gen );
         }
         for ( double& val : rinoi )
         {
            val = riamp * gauss( gen );
         }

         QVector<double> data( NTOTAL, 0.0 );
         for ( int ss = 0; ss < NSCANS; ss++ )
         {
            for ( int rr = 0; rr < NPOINTS; rr++ )
            {
               int kk = ss * NPOINTS + rr;
               for ( int cc = 0; cc < nsolutes; cc++ )
               {
                  data[kk] += ctrue[cc] * amat[cc * NTOTAL + kk];
               }
               data[kk] += tinoi[rr] + rinoi[ss] + rndamp * gauss( gen );
            }
         }

         return data;
      }

      // Solve with nnls_noise on copies (A and b are overwritten); with
      //  alpha != 0, Tikhonov rows follow the data rows in each A column
      void solve( int                    noisflag,
                  const QVector<double>& data,
                  QVector<double>&       xvec,
                  QVector<double>&       tivec,
                  QVector<double>&       rivec,
                  double                 alpha = 0.0 )
      {
         int             narows = ( alpha != 0.0 ) ? ( NTOTAL + nsolutes ) : NTOTAL;
         QVector<double> awork( narows * nsolutes, 0.0 );
         QVector<double> bwork( narows, 0.0 );

         for ( int cc = 0; cc < nsolutes; cc++ )
         {
            for ( int kk = 0; kk < NTOTAL; kk++ )
            {
               awork[cc * narows + kk] = amat[cc * NTOTAL + kk];
            }
            if ( alpha != 0.0 )
            {
               awork[cc * narows + NTOTAL + cc] = alpha;
            }
         }

         for ( int kk = 0; kk < NTOTAL; kk++ )
         {
            bwork[kk] = data[kk];
         }

         xvec.fill( 0.0, nsolutes );
         tivec.fill( 0.0, NPOINTS );
         rivec.fill( 0.0, NSCANS );

         ASSERT_EQ( US_SolveSim::nnls_noise( noisflag,
                                             QVector<int>( 1, NSCANS ),
                                             QVector<int>( 1, NPOINTS ),
                                             nsolutes,
                                             narows,
                                             awork,
                                             bwork,
                                             xvec,
                                             tivec,
                                             rivec ),
                    0 );
      }

      QVector<double> amat;  // Column-major A, NTOTAL rows
      QVector<double> ctrue; // True concentrations
      int             nsolutes = 0;
};

TEST_F( TestUSSolveSimNnlsNoise, FittedNoiseDoesNotChangeConcentrations )
{
   // Noise of the fitted kind is removed exactly:  adding it to the data
   // changes only the returned noise vectors
   QVector<double>                  base = makeData( 0.0, 0.0, 0.002, 7 );
   std::mt19937                     gen( 11 );
   std::normal_distribution<double> gauss( 0.0, 1.0 );

   for ( int noisflag = 1; noisflag <= 3; noisflag++ )
   {
      SCOPED_TRACE( noisflag );
      QVector<double> tadd( NPOINTS, 0.0 );
      QVector<double> radd( NSCANS, 0.0 );
      if ( noisflag & 1 )
      {
         for ( double& val : tadd )
         {
            val = 0.05 * gauss( gen );
         }
      }
      if ( noisflag & 2 )
      {
         for ( double& val : radd )
         {
            val = 0.20 * gauss( gen );
         }
      }

      QVector<double> noisy = base;
      for ( int ss = 0; ss < NSCANS; ss++ )
      {
         for ( int rr = 0; rr < NPOINTS; rr++ )
         {
            noisy[ss * NPOINTS + rr] += tadd[rr] + radd[ss];
         }
      }

      QVector<double> x0, t0, r0, x1, t1, r1;
      solve( noisflag, base, x0, t0, r0 );
      solve( noisflag, noisy, x1, t1, r1 );

      double xdiff = 0.0;
      for ( int cc = 0; cc < nsolutes; cc++ )
      {
         xdiff = qMax( xdiff, fabs( x1[cc] - x0[cc] ) );
      }
      EXPECT_LT( xdiff, 1e-9 );

      // TI and RI noise share a constant; compare their sum at each point
      double ndiff = 0.0;
      for ( int ss = 0; ss < NSCANS; ss++ )
      {
         for ( int rr = 0; rr < NPOINTS; rr++ )
         {
            ndiff = qMax( ndiff, fabs( ( t1[rr] - t0[rr] ) + ( r1[ss] - r0[ss] ) - ( tadd[rr] + radd[ss] ) ) );
         }
      }
      EXPECT_LT( ndiff, 1e-9 );
   }
}

TEST_F( TestUSSolveSimNnlsNoise, SolutionIsOptimalForProjectedProblem )
{
   // x minimizes ||P (b - A x)|| subject to x >= 0, where P removes the
   // fitted noise; the residual b - A x - noise equals P (b - A x)
   QVector<double> data = makeData( 0.05, 0.20, 0.003, 5 );

   for ( int noisflag = 1; noisflag <= 3; noisflag++ )
   {
      SCOPED_TRACE( noisflag );
      QVector<double> xvec, tivec, rivec;
      solve( noisflag, data, xvec, tivec, rivec );

      QVector<double> resid = data;
      for ( int cc = 0; cc < nsolutes; cc++ )
      {
         for ( int kk = 0; kk < NTOTAL; kk++ )
         {
            resid[kk] -= xvec[cc] * amat[cc * NTOTAL + kk];
         }
      }

      QVector<double> presid = resid;
      project( noisflag, NSCANS, NPOINTS, presid.data() );

      double rdiff = 0.0;
      for ( int ss = 0; ss < NSCANS; ss++ )
      {
         for ( int rr = 0; rr < NPOINTS; rr++ )
         {
            int kk = ss * NPOINTS + rr;
            rdiff  = qMax( rdiff, fabs( resid[kk] - tivec[rr] - rivec[ss] - presid[kk] ) );
         }
      }
      EXPECT_LT( rdiff, 1e-12 );

      // Kuhn-Tucker conditions:  the dual A^T P r is zero on the positive
      // set and non-positive elsewhere (P is a symmetric projection)
      double dual_pos  = 0.0;
      double dual_zero = -1.0;
      for ( int cc = 0; cc < nsolutes; cc++ )
      {
         double dual = 0.0;
         for ( int kk = 0; kk < NTOTAL; kk++ )
         {
            dual += amat[cc * NTOTAL + kk] * presid[kk];
         }

         EXPECT_GE( xvec[cc], 0.0 );
         if ( xvec[cc] > 0.0 )
         {
            dual_pos = qMax( dual_pos, fabs( dual ) );
         }
         else
         {
            dual_zero = qMax( dual_zero, dual );
         }
      }
      EXPECT_LT( dual_pos, 1e-9 );
      EXPECT_LT( dual_zero, 1e-9 );
   }
}

TEST_F( TestUSSolveSimNnlsNoise, TikhonovRowsAreNotProjected )
{
   // Only the data rows are projected:  the result is the NNLS solution of
   // [ P A ; alpha I ] x = [ P b ; 0 ]
   const double    alpha  = 0.5;
   const int       narows = NTOTAL + nsolutes;
   QVector<double> data   = makeData( 0.05, 0.20, 0.003, 9 );
   QVector<double> xvec, tivec, rivec;
   solve( 3, data, xvec, tivec, rivec, alpha );

   QVector<double> aref( narows * nsolutes, 0.0 );
   QVector<double> bref( narows, 0.0 );
   QVector<double> xref( nsolutes, 0.0 );
   for ( int cc = 0; cc < nsolutes; cc++ )
   {
      for ( int kk = 0; kk < NTOTAL; kk++ )
      {
         aref[cc * narows + kk] = amat[cc * NTOTAL + kk];
      }
      project( 3, NSCANS, NPOINTS, aref.data() + cc * narows );
      aref[cc * narows + NTOTAL + cc] = alpha;
   }
   for ( int kk = 0; kk < NTOTAL; kk++ )
   {
      bref[kk] = data[kk];
   }
   project( 3, NSCANS, NPOINTS, bref.data() );

   ASSERT_EQ( US_Math2::nnls( aref.data(), narows, narows, nsolutes, bref.data(), xref.data() ), 0 );

   double xdiff = 0.0;
   for ( int cc = 0; cc < nsolutes; cc++ )
   {
      xdiff = qMax( xdiff, fabs( xvec[cc] - xref[cc] ) );
   }
   EXPECT_LT( xdiff, 1e-10 );
}

TEST_F( TestUSSolveSimNnlsNoise, EachDataSetHasItsOwnNoise )
{
   // Global fit of two data sets with shared concentrations:  the rows of
   // the second (fewer scans and points, other radii and times) follow
   // those of the first, and each data set has its own TI and RI noise
   const int       ns2    = 9;
   const int       np2    = 30;
   const int       narows = NTOTAL + ns2 * np2;
   QVector<double> atwo; // Column-major, narows rows
   for ( int is = 0; is < 6; is++ )
   {
      for ( int id = 0; id < 3; id++ )
      {
         int cc = is * 3 + id;
         for ( int kk = 0; kk < NTOTAL; kk++ )
         {
            atwo << amat[cc * NTOTAL + kk];
         }
         for ( int ss = 0; ss < ns2; ss++ )
         {
            for ( int rr = 0; rr < np2; rr++ )
            {
               atwo << boundary( ( 2.0 + 1.5 * is ) * 1.0e-13, ( 3.0 + 2.0 * id ) * 1.0e-7, 6.1 + rr * 0.03, 900.0 + ss * 650.0 );
            }
         }
      }
   }
   ASSERT_EQ( atwo.size(), narows * nsolutes );

   QVector<double> ti1( NPOINTS ), ri1( NSCANS ), ti2( np2 ), ri2( ns2 );
   for ( int rr = 0; rr < NPOINTS; rr++ )
   {
      ti1[rr] = 0.03 * sin( 0.4 * rr );
   }
   for ( int ss = 0; ss < NSCANS; ss++ )
   {
      ri1[ss] = 0.02 * ( ss % 4 ) - 0.01;
   }
   for ( int rr = 0; rr < np2; rr++ )
   {
      ti2[rr] = 0.05 - 0.002 * rr;
   }
   for ( int ss = 0; ss < ns2; ss++ )
   {
      ri2[ss] = 0.04 * cos( 1.3 * ss );
   }

   for ( int noisflag = 1; noisflag <= 3; noisflag++ )
   {
      SCOPED_TRACE( noisflag );
      bool            fit_ti = ( noisflag & 1 ) != 0;
      bool            fit_ri = ( noisflag & 2 ) != 0;

      // Model plus the fitted kind of noise of each data set
      QVector<double> data( narows, 0.0 );
      for ( int kk = 0; kk < narows; kk++ )
      {
         for ( int cc = 0; cc < nsolutes; cc++ )
         {
            data[kk] += ctrue[cc] * atwo[cc * narows + kk];
         }
         if ( kk < NTOTAL )
         {
            data[kk] += ( fit_ti ? ti1[kk % NPOINTS] : 0.0 ) + ( fit_ri ? ri1[kk / NPOINTS] : 0.0 );
         }
         else
         {
            data[kk] += ( fit_ti ? ti2[( kk - NTOTAL ) % np2] : 0.0 ) + ( fit_ri ? ri2[( kk - NTOTAL ) / np2] : 0.0 );
         }
      }

      QVector<double> awork = atwo;
      QVector<double> bwork = data;
      QVector<double> xvec( nsolutes, 0.0 );
      QVector<double> tivec( NPOINTS + np2, 0.0 );
      QVector<double> rivec( NSCANS + ns2, 0.0 );
      QVector<int>    dscans  = { NSCANS, ns2 };
      QVector<int>    dpoints = { NPOINTS, np2 };
      ASSERT_EQ( US_SolveSim::nnls_noise( noisflag, dscans, dpoints, nsolutes, narows, awork, bwork, xvec, tivec, rivec ), 0 );

      double xdiff = 0.0;
      for ( int cc = 0; cc < nsolutes; cc++ )
      {
         xdiff = qMax( xdiff, fabs( xvec[cc] - ctrue[cc] ) );
      }
      EXPECT_LT( xdiff, 1e-8 );

      // Fitted noise at each point of each data set (TI and RI noise of a
      //  data set share a constant)
      double ndiff = 0.0;
      for ( int kk = 0; kk < narows; kk++ )
      {
         int    ks   = ( kk < NTOTAL ) ? kk : kk - NTOTAL;
         int    npts = ( kk < NTOTAL ) ? NPOINTS : np2;
         int    toff = ( kk < NTOTAL ) ? 0 : NPOINTS;
         int    roff = ( kk < NTOTAL ) ? 0 : NSCANS;
         int    rr   = ks % npts;
         int    ss   = ks / npts;
         double fit  = ( fit_ti ? tivec[toff + rr] : 0.0 ) + ( fit_ri ? rivec[roff + ss] : 0.0 );
         double tru  = ( kk < NTOTAL ) ? ( fit_ti ? ti1[rr] : 0.0 ) + ( fit_ri ? ri1[ss] : 0.0 )
                                       : ( fit_ti ? ti2[rr] : 0.0 ) + ( fit_ri ? ri2[ss] : 0.0 );
         ndiff       = qMax( ndiff, fabs( fit - tru ) );
      }
      EXPECT_LT( ndiff, 1e-9 );
   }
}

// ============================================================================
// CALC_RESIDUALS ON SIMULATED DATA (ASTFEM)
// ============================================================================

// Held by each test that writes, or must not see, <appBaseDir>/etc/bandform.config: test
//  processes that run at the same time share that directory.
class BandformConfigLock
{
   public:
      BandformConfigLock()
      {
         lock_file.setStaleLockTime( 0 ); // stale only if its process is gone
      }

      bool lock()
      {
         return lock_file.tryLock( 50000 );
      }

   private:
      QLockFile lock_file{ US_Settings::appBaseDir() + "/bandform.config.lock" };
};

class TestUSSolveSimCalcResiduals : public QtTestBase
{
   protected:
      // Radii 6.0 to 7.0 cm by 0.02 cm
      enum
      {
         NSCANS  = 12,
         NPOINTS = 51,
         NTOTAL  = NSCANS * NPOINTS
      };

      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         ASSERT_TRUE( tmpdir.isValid() );
         buildDataSet();
         dsets << &dset;
      }

      // One speed step at 50000 rpm with scan times and omega2t as generated
      //  by us_astfem_sim, a time state file in a temporary directory, and
      //  zero-valued data
      void buildDataSet()
      {
         US_SimulationParameters&              simparams = dset.simparams;
         US_SimulationParameters::SpeedProfile step;
         step.rotorspeed           = 50000;
         step.avg_speed            = 50000.0;
         step.set_speed            = 50000;
         step.scans                = NSCANS;
         step.acceleration         = 400;
         step.acceleration_flag    = true;
         step.delay_hours          = 0;
         step.delay_minutes        = 20.0;
         step.duration_hours       = 2;
         step.duration_minutes     = 0.0;
         simparams.meniscus        = 5.9;
         simparams.bottom          = 7.2;
         simparams.bottom_position = 7.2;
         simparams.sim             = true;

         US_DataIO::RawData rdata;
         rdata.type[0] = 'R';
         rdata.type[1] = 'A';
         memset( rdata.rawGUID, 0, sizeof( rdata.rawGUID ) );
         rdata.cell        = 1;
         rdata.channel     = 'S';
         rdata.description = "Synthetic";
         for ( int rr = 0; rr < NPOINTS; rr++ )
         {
            rdata.xvalues << 6.0 + rr * 0.02;
         }

         double delay = step.delay_minutes * 60.0;
         double durat = step.duration_hours * 3600.0 + step.duration_minutes * 60.0;
         double tinc  = ( durat - delay ) / (double) ( NSCANS - 1 );

         for ( int ss = 0; ss < NSCANS; ss++ )
         {
            US_DataIO::Scan scan;
            scan.temperature = NORMAL_TEMP;
            scan.rpm         = step.rotorspeed;
            scan.seconds     = (double) qRound( delay + tinc * ss );
            scan.omega2t     = US_AstfemMath::calc_omega2t( 0.0, 0.0, 0.0, step.rotorspeed, step.acceleration, scan.seconds );
            scan.wavelength  = 280.0;
            scan.plateau     = 0.0;
            scan.delta_r     = 0.02;
            scan.nz_stddev   = false;
            scan.rvalues.fill( 0.0, NPOINTS );
            rdata.scanData << scan;
         }

         step.time_first = qRound( rdata.scanData.first().seconds );
         step.w2t_first  = rdata.scanData.first().omega2t;
         step.time_last  = qRound( rdata.scanData.last().seconds );
         step.w2t_last   = rdata.scanData.last().omega2t;
         simparams.speed_step.clear();
         simparams.speed_step << step;

         QString tmst = tmpdir.filePath( "synthetic.time_state.tmst" );
         ASSERT_GT( US_AstfemMath::writetimestate( tmst, simparams, rdata ), 0 );
         ASSERT_GT( simparams.simSpeedsFromTimeState( tmst ), 0 );

         US_DataIO::EditedData& edata = dset.run_data;
         edata.expType                = "velocity";
         edata.runID                  = "synthetic";
         edata.editID                 = "0";
         edata.dataType               = "RA";
         edata.cell                   = "1";
         edata.channel                = "S";
         edata.wavelength             = "280";
         edata.description            = "Synthetic";
         edata.meniscus               = 5.9;
         edata.bottom                 = 7.2;
         edata.plateau                = 7.0;
         edata.baseline               = 0.0;
         edata.ODlimit                = 1.0e+20;
         edata.floatingData           = false;
         edata.xvalues                = rdata.xvalues;
         edata.scanData               = rdata.scanData;
         edata.bl_corr_slope          = 0.0;
         edata.bl_corr_yintercept     = 0.0;

         dset.viscosity          = VISC_20W;
         dset.density            = DENS_20W;
         dset.compress           = 0.0;
         dset.temperature        = NORMAL_TEMP;
         dset.vbar20             = 0.72;
         dset.vbartb             = 0.72;
         dset.s20w_correction    = 1.0;
         dset.D20w_correction    = 1.0;
         dset.rotor_stretch[0]   = 0.0;
         dset.rotor_stretch[1]   = 0.0;
         dset.centerpiece_bottom = 7.2;
         for ( double& zcoeff : dset.zcoeffs )
         {
            zcoeff = 0.0;
         }
         dset.solute_type = 0;
         dset.manual      = false;
      }

      // The A matrix (unit-concentration simulations of the uncut, sorted
      //  solutes) that calc_residuals builds without noise or regularization
      QVector<double> basis( US_SolveSim::Simulation sim )
      {
         sim.noisflag = 0;
         sim.alpha    = 0.0;
         sim.maxrss   = 0;
         QVector<double> amatrix;
         QVector<double> bvector;
         US_SolveSim     solvesim( dsets, 1, false );
         solvesim.calc_residuals( 0, 1, sim, false, &amatrix, &bvector );
         return amatrix;
      }

      // Set data to sum( conc * A column ) + TI noise + RI noise
      void setData( const QVector<double>& amatrix,
                    const QVector<double>& conc,
                    const QVector<double>& tinoi,
                    const QVector<double>& rinoi )
      {
         for ( int ss = 0; ss < NSCANS; ss++ )
         {
            for ( int rr = 0; rr < NPOINTS; rr++ )
            {
               int    kk  = ss * NPOINTS + rr;
               double val = tinoi[rr] + rinoi[ss];
               for ( int cc = 0; cc < conc.size(); cc++ )
               {
                  val += conc[cc] * amatrix[cc * NTOTAL + kk];
               }
               dset.run_data.scanData[ss].rvalues[rr] = val;
            }
         }
      }

      // Fit with calc_residuals
      US_SolveSim::Simulation fit( const US_SolveSim::Simulation& input, int noisflag, double alpha )
      {
         US_SolveSim::Simulation sim = input;
         sim.noisflag                = noisflag;
         sim.alpha                   = alpha;
         sim.maxrss                  = 0;
         US_SolveSim solvesim( dsets, 1, false );
         solvesim.calc_residuals( 0, 1, sim );
         return sim;
      }

      // Maximum deviation of fitted TI + RI noise from the true noise at any
      //  point (TI and RI noise share a constant)
      double noiseDeviation( const US_SolveSim::Simulation& sim, const QVector<double>& tinoi, const QVector<double>& rinoi )
      {
         double ndiff = 0.0;
         for ( int ss = 0; ss < NSCANS; ss++ )
         {
            for ( int rr = 0; rr < NPOINTS; rr++ )
            {
               ndiff = qMax( ndiff, fabs( sim.ti_noise[rr] + sim.ri_noise[ss] - tinoi[rr] - rinoi[ss] ) );
            }
         }
         return ndiff;
      }

      // Fitted concentration of each grid solute (zero if not returned)
      static QVector<double> fittedConc( const QVector<US_Solute>& grid, const QVector<US_Solute>& fitted )
      {
         QVector<double> cvals( grid.size(), 0.0 );
         for ( const US_Solute& solute : fitted )
         {
            for ( int cc = 0; cc < grid.size(); cc++ )
            {
               if ( grid[cc].s == solute.s && grid[cc].k == solute.k )
               {
                  cvals[cc] = solute.c;
               }
            }
         }
         return cvals;
      }

      static QVector<double> fittedConc( const QVector<US_ZSolute>& grid, const QVector<US_ZSolute>& fitted )
      {
         QVector<double> cvals( grid.size(), 0.0 );
         for ( const US_ZSolute& zsol : fitted )
         {
            for ( int cc = 0; cc < grid.size(); cc++ )
            {
               if ( grid[cc].x == zsol.x && grid[cc].y == zsol.y && grid[cc].z == zsol.z )
               {
                  cvals[cc] = zsol.c;
               }
            }
         }
         return cvals;
      }

      static double maxDiff( const QVector<double>& aval, const QVector<double>& bval )
      {
         double diff = 0.0;
         for ( int ii = 0; ii < aval.size(); ii++ )
         {
            diff = qMax( diff, fabs( aval[ii] - bval[ii] ) );
         }
         return diff;
      }

      // Test TI and RI noise:  smooth radial profile and scan offsets
      void makeNoise( QVector<double>& tinoi, QVector<double>& rinoi )
      {
         tinoi.clear();
         rinoi.clear();
         for ( int rr = 0; rr < NPOINTS; rr++ )
         {
            tinoi << 0.02 * sin( 0.3 * rr ) + 0.01;
         }
         for ( int ss = 0; ss < NSCANS; ss++ )
         {
            rinoi << 0.05 * ( ( ss % 3 ) - 1 ) + 0.01 * ss;
         }
      }

      QTemporaryDir                tmpdir;
      US_SolveSim::DataSet         dset;
      QList<US_SolveSim::DataSet*> dsets;
};

TEST_F( TestUSSolveSimCalcResiduals, RemovesTiAndRiNoise )
{
   // Data are exact sums of the solute simulations plus TI and RI noise
   US_SolveSim::Simulation input;
   for ( double sval : { 2.0, 4.0, 6.0 } )
   {
      for ( double kval : { 1.2, 2.0 } )
      {
         input.solutes << US_Solute( sval * 1.0e-13, kval );
      }
   }
   std::sort( input.solutes.begin(), input.solutes.end() );

   QVector<double> amatrix = basis( input );
   ASSERT_EQ( amatrix.size(), input.solutes.size() * NTOTAL );

   QVector<double> conc = { 0.3, 0.0, 0.5, 0.0, 0.0, 0.2 };
   QVector<double> tinoi, rinoi;
   makeNoise( tinoi, rinoi );
   setData( amatrix, conc, tinoi, rinoi );

   US_SolveSim::Simulation sim = fit( input, 3, 0.0 );

   EXPECT_LT( sim.variance, 1e-20 );
   ASSERT_EQ( sim.ti_noise.size(), NPOINTS );
   ASSERT_EQ( sim.ri_noise.size(), NSCANS );
   EXPECT_LT( noiseDeviation( sim, tinoi, rinoi ), 1e-9 );

   EXPECT_LT( maxDiff( fittedConc( input.solutes, sim.solutes ), conc ), 1e-8 );
}

// A solve that fails (here:  no timestate loaded, and nowhere to build one)
//  is not taken for a fit:  the variance and the variance of each data set
//  are NaN, and the failure is reported
TEST_F( TestUSSolveSimCalcResiduals, FailedSolveGivesNaNVariances )
{
   // A directory cannot be made below a regular file
   const QString blocker = tmpdir.filePath( "not-a-dir" );
   {
      QFile file( blocker );
      ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
   }
   const QString                  unusable = blocker + "/tmp";

   const char* const              env_names[] = { "TMPDIR", "TMP", "TEMP" };
   Us3EnvironmentGuard            environment;
   // The fallback uses QDir::tempPath(). Point it at the existing file itself:
   //  a missing TMPDIR gives an empty temp path, which falls back to "/" and
   //  is writable when the tests run as root.
   for ( const char* name : env_names )
   {
      ASSERT_TRUE( environment.set( name, QFile::encodeName( blocker ) ) );
   }
   const QString saved_tmpdir = US_Settings::tmpDir();
   US_Settings::set_tmpDir( unusable );

   dset.simparams.tsobj = nullptr; // Unload the timestate
   dset.simparams.sim_speed_prof.clear();

   US_SolveSim::Simulation input;
   input.solutes << US_Solute( 3.0e-13, 1.5 ) << US_Solute( 5.0e-13, 2.0 );
   input.noisflag              = 0;
   input.alpha                 = 0.0;
   input.maxrss                = 0;
   US_SolveSim::Simulation sim = input;
   US_SolveSim             solvesim( dsets, 1, false );
   solvesim.calc_residuals( 0, 1, sim );

   US_Settings::set_tmpDir( saved_tmpdir );
   EXPECT_TRUE( environment.restore() );

   EXPECT_TRUE( solvesim.solve_failed() );
   EXPECT_TRUE( qIsNaN( sim.variance ) );
   ASSERT_EQ( sim.variances.size(), 1 );
   EXPECT_TRUE( qIsNaN( sim.variances[0] ) );
}

TEST_F( TestUSSolveSimCalcResiduals, GlobalFitRemovesNoiseOfEachDataSet )
{
   // Two data sets fitted together:  the second has scans 2-10 and every
   // other radius of the first.  Each has its own TI and RI noise, which
   // must be removed exactly and returned in data set order
   const int            ns2 = 9;
   const int            np2 = ( NPOINTS + 1 ) / 2;
   US_SolveSim::DataSet dset2;
   dset2                         = dset;
   US_DataIO::EditedData& edata2 = dset2.run_data;
   edata2.xvalues.clear();
   edata2.scanData.clear();
   for ( int rr = 0; rr < NPOINTS; rr += 2 )
   {
      edata2.xvalues << dset.run_data.xvalues[rr];
   }
   for ( int ss = 2; ss < 2 + ns2; ss++ )
   {
      US_DataIO::Scan scan = dset.run_data.scanData[ss];
      scan.delta_r         = 0.04;
      scan.rvalues.fill( 0.0, np2 );
      edata2.scanData << scan;
   }
   dsets << &dset2;

   US_SolveSim::Simulation input;
   for ( double sval : { 2.0, 4.0, 6.0 } )
   {
      for ( double kval : { 1.2, 2.0 } )
      {
         input.solutes << US_Solute( sval * 1.0e-13, kval );
      }
   }
   std::sort( input.solutes.begin(), input.solutes.end() );

   // A matrix of the global fit:  rows of data set 1, then of data set 2
   const int       narows = NTOTAL + ns2 * np2;
   QVector<double> amatrix;
   QVector<double> bvector;
   {
      US_SolveSim::Simulation sim = input;
      sim.noisflag                = 0;
      US_SolveSim solvesim( dsets, 1, false );
      solvesim.calc_residuals( 0, 2, sim, false, &amatrix, &bvector );
   }
   ASSERT_EQ( amatrix.size(), input.solutes.size() * narows );

   QVector<double> conc = { 0.3, 0.0, 0.5, 0.0, 0.0, 0.2 };
   QVector<double> tinoi, rinoi;
   makeNoise( tinoi, rinoi );
   QVector<double> ti2( np2 ), ri2( ns2 );
   for ( int rr = 0; rr < np2; rr++ )
   {
      ti2[rr] = 0.03 - 0.001 * rr;
   }
   for ( int ss = 0; ss < ns2; ss++ )
   {
      ri2[ss] = 0.04 * cos( 1.3 * ss );
   }

   for ( int kk = 0; kk < narows; kk++ )
   {
      double val = 0.0;
      for ( int cc = 0; cc < conc.size(); cc++ )
      {
         val += conc[cc] * amatrix[cc * narows + kk];
      }
      if ( kk < NTOTAL )
      {
         dset.run_data.scanData[kk / NPOINTS].rvalues[kk % NPOINTS] = val + tinoi[kk % NPOINTS] + rinoi[kk / NPOINTS];
      }
      else
      {
         int ks                                      = kk - NTOTAL;
         edata2.scanData[ks / np2].rvalues[ks % np2] = val + ti2[ks % np2] + ri2[ks / np2];
      }
   }

   US_SolveSim::Simulation sim = input;
   sim.noisflag                = 3;
   US_SolveSim solvesim( dsets, 1, false );
   solvesim.calc_residuals( 0, 2, sim );

   EXPECT_LT( sim.variance, 1e-20 );
   EXPECT_LT( maxDiff( fittedConc( input.solutes, sim.solutes ), conc ), 1e-8 );
   ASSERT_EQ( sim.ti_noise.size(), NPOINTS + np2 );
   ASSERT_EQ( sim.ri_noise.size(), NSCANS + ns2 );

   // TI and RI noise of a data set share a constant
   double ndiff = 0.0;
   for ( int ss = 0; ss < NSCANS; ss++ )
   {
      for ( int rr = 0; rr < NPOINTS; rr++ )
      {
         ndiff = qMax( ndiff, fabs( sim.ti_noise[rr] + sim.ri_noise[ss] - tinoi[rr] - rinoi[ss] ) );
      }
   }
   for ( int ss = 0; ss < ns2; ss++ )
   {
      for ( int rr = 0; rr < np2; rr++ )
      {
         ndiff = qMax( ndiff, fabs( sim.ti_noise[NPOINTS + rr] + sim.ri_noise[NSCANS + ss] - ti2[rr] - ri2[ss] ) );
      }
   }
   EXPECT_LT( ndiff, 1e-9 );
}

TEST_F( TestUSSolveSimCalcResiduals, ConstantOffsetIsAbsorbedByFittedNoise )
{
   // A constant baseline offset is TI noise and RI noise at once:  with TI,
   // RI or TI+RI noise fitted, it must not change the concentrations or the
   // residuals, only shift the fitted noise (for TI+RI, their sum) by itself
   US_SolveSim::Simulation input;
   for ( double sval : { 2.0, 4.0, 6.0 } )
   {
      for ( double kval : { 1.2, 2.0 } )
      {
         input.solutes << US_Solute( sval * 1.0e-13, kval );
      }
   }
   std::sort( input.solutes.begin(), input.solutes.end() );

   QVector<double> amatrix = basis( input );
   ASSERT_EQ( amatrix.size(), input.solutes.size() * NTOTAL );

   // Random noise on top of TI and RI noise, so that the fit is not exact
   QVector<double> conc = { 0.3, 0.0, 0.5, 0.0, 0.0, 0.2 };
   QVector<double> tinoi, rinoi;
   makeNoise( tinoi, rinoi );
   setData( amatrix, conc, tinoi, rinoi );
   std::mt19937                     gen( 17 );
   std::normal_distribution<double> gauss( 0.0, 0.003 );
   for ( int ss = 0; ss < NSCANS; ss++ )
   {
      for ( int rr = 0; rr < NPOINTS; rr++ )
      {
         dset.run_data.scanData[ss].rvalues[rr] += gauss( gen );
      }
   }
   const US_DataIO::EditedData base = dset.run_data;

   for ( int noisflag = 1; noisflag <= 3; noisflag++ )
   {
      SCOPED_TRACE( noisflag );
      dset.run_data                 = base;
      US_SolveSim::Simulation sim0  = fit( input, noisflag, 0.0 );
      QVector<double>         conc0 = fittedConc( input.solutes, sim0.solutes );

      for ( double offset : { 0.05, -0.05, 0.5 } )
      {
         SCOPED_TRACE( offset );
         dset.run_data = base;
         for ( int ss = 0; ss < NSCANS; ss++ )
         {
            for ( int rr = 0; rr < NPOINTS; rr++ )
            {
               dset.run_data.scanData[ss].rvalues[rr] += offset;
            }
         }

         US_SolveSim::Simulation sim = fit( input, noisflag, 0.0 );

         EXPECT_NEAR( sim.variance, sim0.variance, 1e-10 * sim0.variance );
         EXPECT_LT( maxDiff( fittedConc( input.solutes, sim.solutes ), conc0 ), 1e-10 );

         if ( noisflag & 1 )
         {
            ASSERT_EQ( sim.ti_noise.size(), NPOINTS );
         }
         if ( noisflag & 2 )
         {
            ASSERT_EQ( sim.ri_noise.size(), NSCANS );
         }
         double nshift = 0.0;
         for ( int ss = 0; ss < NSCANS; ss++ )
         {
            for ( int rr = 0; rr < NPOINTS; rr++ )
            {
               double dnoise = 0.0;
               if ( noisflag & 1 )
               {
                  dnoise += sim.ti_noise[rr] - sim0.ti_noise[rr];
               }
               if ( noisflag & 2 )
               {
                  dnoise += sim.ri_noise[ss] - sim0.ri_noise[ss];
               }
               nshift = qMax( nshift, fabs( dnoise - offset ) );
            }
         }
         EXPECT_LT( nshift, 1e-10 );
      }
   }
}

TEST_F( TestUSSolveSimCalcResiduals, FloatNnlsMatchesDoubleFit )
{
   // "SimFloatNNLS=on":  A, B and the NNLS in float precision.  The fit of
   //  noisy data (no noise fitted, TI+RI noise, and with regularization)
   //  matches the double fit to float precision:  the variance, the fitted
   //  concentrations and the noise
   US_SolveSim::Simulation input;
   for ( double sval : { 2.0, 4.0, 6.0 } )
   {
      for ( double kval : { 1.2, 2.0 } )
      {
         input.solutes << US_Solute( sval * 1.0e-13, kval );
      }
   }
   std::sort( input.solutes.begin(), input.solutes.end() );

   QVector<double> amatrix = basis( input );
   ASSERT_EQ( amatrix.size(), input.solutes.size() * NTOTAL );
   QVector<double> conc = { 0.3, 0.0, 0.5, 0.0, 0.0, 0.2 };
   QVector<double> tinoi, rinoi;
   makeNoise( tinoi, rinoi );
   setData( amatrix, conc, tinoi, rinoi );
   std::mt19937                     gen( 29 );
   std::normal_distribution<double> gauss( 0.0, 0.003 );
   for ( int ss = 0; ss < NSCANS; ss++ )
   {
      for ( int rr = 0; rr < NPOINTS; rr++ )
      {
         dset.run_data.scanData[ss].rvalues[rr] += gauss( gen );
      }
   }

   const QStringList saved = US_Settings::debug_text_user();
   for ( int noisflag : { 0, 3 } )
   {
      for ( double alpha : { 0.0, 0.1 } )
      {
         SCOPED_TRACE( QString( "noisflag %1 alpha %2" ).arg( noisflag ).arg( alpha ).toStdString() );
         US_Settings::set_debug_text( QStringList() );
         US_SolveSim::Simulation dsim = fit( input, noisflag, alpha );
         US_Settings::set_debug_text( QStringList() << "SimFloatNNLS=on" );
         US_SolveSim::Simulation fsim = fit( input, noisflag, alpha );
         US_Settings::set_debug_text( saved );

         EXPECT_NE( fsim.variance, dsim.variance ); // (The float NNLS ran)
         EXPECT_NEAR( fsim.variance, dsim.variance, 1e-5 * dsim.variance );
         EXPECT_LT( maxDiff( fittedConc( input.solutes, fsim.solutes ), fittedConc( input.solutes, dsim.solutes ) ), 1e-4 );
         EXPECT_LT( maxDiff( fsim.ti_noise, dsim.ti_noise ), 1e-5 );
         EXPECT_LT( maxDiff( fsim.ri_noise, dsim.ri_noise ), 1e-5 );
         ASSERT_EQ( fsim.residuals.scanData.size(), dsim.residuals.scanData.size() );
      }
   }
}

TEST_F( TestUSSolveSimCalcResiduals, TikhonovWithNoiseKeepsColumnsAligned )
{
   // Regularization rows lengthen each A column; the noise removal must
   // step over them (a small alpha barely changes the exact fit)
   US_SolveSim::Simulation input;
   for ( double sval : { 2.0, 4.0, 6.0 } )
   {
      for ( double kval : { 1.2, 2.0 } )
      {
         input.solutes << US_Solute( sval * 1.0e-13, kval );
      }
   }
   std::sort( input.solutes.begin(), input.solutes.end() );

   QVector<double> amatrix = basis( input );
   ASSERT_EQ( amatrix.size(), input.solutes.size() * NTOTAL );

   QVector<double> conc = { 0.3, 0.0, 0.5, 0.0, 0.0, 0.2 };
   QVector<double> tinoi, rinoi;
   makeNoise( tinoi, rinoi );

   for ( int noisflag = 1; noisflag <= 3; noisflag++ )
   {
      SCOPED_TRACE( noisflag );
      QVector<double> tfit = tinoi;
      QVector<double> rfit = rinoi;
      if ( ( noisflag & 1 ) == 0 )
      {
         tfit.fill( 0.0 );
      }
      if ( ( noisflag & 2 ) == 0 )
      {
         rfit.fill( 0.0 );
      }
      setData( amatrix, conc, tfit, rfit );

      US_SolveSim::Simulation sim = fit( input, noisflag, 1.0e-3 );

      EXPECT_LT( sim.variance, 1e-12 );
      EXPECT_LT( maxDiff( fittedConc( input.solutes, sim.solutes ), conc ), 1e-4 );
   }
}

TEST_F( TestUSSolveSimCalcResiduals, TikhonovAfterNormCutKeepsColumnsAligned )
{
   // Solutes sorted by x = f/f0 (y = s, z = vbar); the first one (100 S)
   // pellets before the first scan, so its column is cut by the norm test
   // and the regularized A matrix is rebuilt for the remaining columns
   dset.solute_type = ( 1 << 6 ) | ( 0 << 3 ) | 3;
   US_SolveSim::Simulation input;
   input.zsolutes << US_ZSolute( 1.2, 100.0e-13, 0.72, 0.0 ) << US_ZSolute( 1.5, 3.0e-13, 0.72, 0.0 )
                  << US_ZSolute( 2.0, 5.0e-13, 0.72, 0.0 ) << US_ZSolute( 2.5, 7.0e-13, 0.72, 0.0 );

   QVector<double> amatrix = basis( input );
   ASSERT_EQ( amatrix.size(), 3 * NTOTAL ); // Pelleted solute was cut

   QVector<double> conc  = { 0.4, 0.0, 0.3 }; // For the uncut solutes
   QVector<double> cgrid = { 0.0, 0.4, 0.0, 0.3 };
   QVector<double> tinoi, rinoi;
   makeNoise( tinoi, rinoi );

   for ( int noisflag : { 0, 3 } )
   {
      SCOPED_TRACE( noisflag );
      QVector<double> tfit = tinoi;
      QVector<double> rfit = rinoi;
      if ( noisflag == 0 )
      {
         tfit.fill( 0.0 );
         rfit.fill( 0.0 );
      }
      setData( amatrix, conc, tfit, rfit );

      US_SolveSim::Simulation sim = fit( input, noisflag, 1.0e-3 );

      EXPECT_LT( sim.variance, 1e-12 );
      EXPECT_LT( maxDiff( fittedConc( input.zsolutes, sim.zsolutes ), cgrid ), 1e-4 );
   }
}

// The s20w and D20w corrections take each solute from standard (20 C, water) to experimental space:
//  s_T = s20w / s20w_correction and D_T = D20w / D20w_correction.  At fixed vbar the friction of an
//  (s, f/f0) solute goes as (f/f0)^(3/2) s^(1/2), so D goes as (f/f0)^(-3/2) s^(-1/2).  With both
//  corrections equal to c, solute (s, k) at experimental conditions is therefore the same as solute
//  (s / c, k * c) with both corrections 1 (s_T = s / c, D_T = D / c).
TEST_F( TestUSSolveSimCalcResiduals, StandardSpaceCorrectionsConvertSolutesToExperimentalSpace )
{
   const double            corr = 1.25;
   US_SolveSim::Simulation input;
   US_SolveSim::Simulation experimental;
   for ( double sval : { 2.0, 4.0, 6.0 } )
   {
      input.solutes << US_Solute( sval * 1.0e-13, 1.6 );
      experimental.solutes << US_Solute( sval * 1.0e-13 / corr, 1.6 * corr );
   }

   // Data simulated at uncorrected conditions for the experimental-space solutes
   QVector<double> amatrix = basis( experimental );
   ASSERT_EQ( amatrix.size(), 3 * NTOTAL );
   const QVector<double> conc = { 0.3, 0.5, 0.2 };
   setData( amatrix, conc, QVector<double>( NPOINTS, 0.0 ), QVector<double>( NSCANS, 0.0 ) );

   // Fitting the standard-space solutes with the corrections applied finds the same concentrations
   dset.s20w_correction        = corr;
   dset.D20w_correction        = corr;
   US_SolveSim::Simulation sim = fit( input, 0, 0.0 );

   EXPECT_LT( sim.variance, 1e-12 );
   EXPECT_LT( maxDiff( fittedConc( input.solutes, sim.solutes ), conc ), 1e-6 );
}

// Readings at or above the data set's OD limit are not used:  the fit of otherwise exact data
//  still finds the true concentrations when some readings are replaced by values above the limit.
TEST_F( TestUSSolveSimCalcResiduals, ReadingsAtOrAboveTheOdLimitAreLeftOutOfTheFit )
{
   US_SolveSim::Simulation input;
   for ( double sval : { 2.0, 4.0, 6.0 } )
   {
      input.solutes << US_Solute( sval * 1.0e-13, 1.6 );
   }
   QVector<double> amatrix = basis( input );
   ASSERT_EQ( amatrix.size(), 3 * NTOTAL );
   // Total loading concentration 0.5:  no exact reading reaches the limit below
   const QVector<double> conc = { 0.15, 0.25, 0.1 };
   setData( amatrix, conc, QVector<double>( NPOINTS, 0.0 ), QVector<double>( NSCANS, 0.0 ) );

   const double odlimit  = 0.8;
   dset.run_data.ODlimit = odlimit;
   int nover             = 0;
   for ( int ss = 2; ss < NSCANS; ss += 3 )
   {
      for ( int rr = 5; rr < NPOINTS; rr += 7 )
      {
         ASSERT_LT( dset.run_data.scanData[ss].rvalues[rr], odlimit );
         // Saturated readings: one exactly at the limit, the rest 1.2 times it
         dset.run_data.scanData[ss].rvalues[rr] = ( nover == 0 ) ? odlimit : 1.2 * odlimit;
         nover++;
      }
   }

   US_SolveSim::Simulation sim = fit( input, 0, 0.0 );

   EXPECT_LT( maxDiff( fittedConc( input.solutes, sim.solutes ), conc ), 1e-8 );
}

// ============================================================================
// Simulation cache:  a fit gives the same result with and without a cache
// ============================================================================

namespace
{
// All outputs of a calc_residuals, appended to a vector of values
void appendResult( QVector<double>& out, const US_SolveSim::Simulation& sim )
{
   out << sim.variance << sim.xnormsq << (double) sim.solutes.size() << (double) sim.zsolutes.size();
   for ( const US_Solute& sol : sim.solutes )
   {
      out << sol.s << sol.k << sol.c << sol.v << sol.d;
   }
   for ( const US_ZSolute& zsol : sim.zsolutes )
   {
      out << zsol.x << zsol.y << zsol.z << zsol.c;
   }
   out << (double) sim.ti_noise.size() << sim.ti_noise << (double) sim.ri_noise.size() << sim.ri_noise;
   for ( const US_DataIO::Scan& scan : sim.sim_data.scanData )
   {
      out << scan.rvalues;
   }
   for ( const US_DataIO::Scan& scan : sim.residuals.scanData )
   {
      out << scan.rvalues;
   }
}

// Index of the first value that differs bitwise (-1 if none)
int firstDifference( const QVector<double>& aval, const QVector<double>& bval )
{
   const int nvals = qMin( aval.size(), bval.size() );
   for ( int ii = 0; ii < nvals; ii++ )
   {
      if ( memcmp( &aval[ii], &bval[ii], sizeof( double ) ) != 0 )
      {
         return ii;
      }
   }
   return ( aval.size() == bval.size() ) ? -1 : nvals;
}

// Solutes with positive concentration
QVector<US_Solute> survivors( const QVector<US_Solute>& solutes )
{
   QVector<US_Solute> sols;
   for ( const US_Solute& sol : solutes )
   {
      if ( sol.c > 0.0 )
      {
         sols << sol;
      }
   }
   return sols;
}
} // namespace

class TestUSSolveSimCache : public TestUSSolveSimCalcResiduals
{
   protected:
      enum
      {
         NSUBGRIDS = 4
      };

      // Data of three species with TI and RI noise and random noise;  a grid
      //  of 8 s by 5 f/f0 values in interleaved subgrids, as us_2dsa makes
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( TestUSSolveSimCalcResiduals::SetUp() );

         US_SolveSim::Simulation truth;
         truth.solutes << US_Solute( 2.5e-13, 1.25 ) << US_Solute( 4.5e-13, 1.6 ) << US_Solute( 6.5e-13, 2.1 );
         QVector<double> amatrix = basis( truth );
         ASSERT_EQ( amatrix.size(), 3 * NTOTAL );

         QVector<double> tinoi, rinoi;
         makeNoise( tinoi, rinoi );
         setData( amatrix, QVector<double>{ 0.3, 0.5, 0.2 }, tinoi, rinoi );
         addNoise( 23, 0.002 );
         base = dset.run_data;

         subgrids.resize( NSUBGRIDS );
         for ( int ss = 0; ss < 8; ss++ )
         {
            for ( int kk = 0; kk < 5; kk++ )
            {
               subgrids[( ss % 2 ) * 2 + ( kk % 2 )] << US_Solute( ( 1.0 + 0.9 * ss ) * 1.0e-13, 1.0 + 0.3 * kk );
            }
         }
      }

      // Add gaussian noise to the data
      void addNoise( unsigned seed, double sigma )
      {
         std::mt19937                     gen( seed );
         std::normal_distribution<double> gauss( 0.0, sigma );
         for ( int ss = 0; ss < NSCANS; ss++ )
         {
            for ( int rr = 0; rr < NPOINTS; rr++ )
            {
               dset.run_data.scanData[ss].rvalues[rr] += gauss( gen );
            }
         }
      }

      // One task, as a us_2dsa worker does it:  on its own copy of the data
      //  set, with its own US_SolveSim
      US_SolveSim::Simulation task( const QVector<US_Solute>& solutes, US_SimCache* cache )
      {
         US_SolveSim::DataSet         wkdset = dset;
         QList<US_SolveSim::DataSet*> wkdsets;
         wkdsets << &wkdset;
         US_SolveSim::Simulation sim;
         sim.solutes  = solutes;
         sim.noisflag = noisflag;
         sim.alpha    = alpha;
         US_SolveSim solvesim( wkdsets, 1, false );
         solvesim.set_sim_cache( cache );
         solvesim.calc_residuals( 0, 1, sim );
         return sim;
      }

      // A 2DSA-like fit:  the subgrids (in threads, if asked), a merge of
      //  their survivors, a refinement iteration with the merged survivors
      //  added to each subgrid and a merge, then a Monte Carlo iteration on
      //  perturbed data.  Returns all outputs of all tasks.
      QVector<double> fit2dsa( US_SimCache* cache, bool threads )
      {
         QVector<double>    out;
         QVector<US_Solute> added;
         dset.run_data = base;

         for ( int pass = 0; pass < 3; pass++ )
         {
            if ( pass == 2 )
            { // Monte Carlo iteration:  new data, the same grid
               addNoise( 7, 0.003 );
               added.clear();
            }

            // Each worker copies the shared data set in its own thread (as
            //  us_2dsa workers do);  the copies are implicitly shared
            std::vector<US_SolveSim::Simulation> results( NSUBGRIDS );
            std::vector<std::thread>             workers;
            for ( int tt = 0; tt < NSUBGRIDS; tt++ )
            {
               QVector<US_Solute> solutes = subgrids[tt] + added;
               if ( threads )
               {
                  workers.emplace_back( [this, tt, solutes, cache, &results]() { results[tt] = task( solutes, cache ); } );
               }
               else
               {
                  results[tt] = task( solutes, cache );
               }
            }
            for ( std::thread& worker : workers )
            {
               worker.join();
            }

            QVector<US_Solute> merged;
            for ( const US_SolveSim::Simulation& sim : results )
            {
               appendResult( out, sim );
               merged << survivors( sim.solutes );
            }
            std::sort( merged.begin(), merged.end() );
            merged.erase( std::unique( merged.begin(), merged.end() ), merged.end() );

            US_SolveSim::Simulation msim = task( merged, cache );
            appendResult( out, msim );
            added = survivors( msim.solutes );
         }

         dset.run_data = base;
         return out;
      }

      // Expect the outputs with a cache to equal those without, bitwise
      void expectSameFit( qint64 max_bytes, bool threads, bool floats = false )
      {
         const QVector<double> expected = fit2dsa( nullptr, false );
         ASSERT_GT( expected.size(), 0 );

         // On the heap, so the pointer each task's US_SolveSim keeps is
         //  plainly not to a local of this function
         const auto            cache  = std::make_unique<US_SimCache>( max_bytes, floats );
         const QVector<double> cached = fit2dsa( cache.get(), threads );
         const int             diffx  = firstDifference( cached, expected );
         EXPECT_EQ( diffx, -1 ) << "sizes " << cached.size() << " " << expected.size() << ";  "
                                << cache->stats_text().toStdString();

         lastStats = cache->stats();
         EXPECT_GT( lastStats.hits, 0 );
         EXPECT_GT( lastStats.survivors, 0 );
         EXPECT_LE( lastStats.bytes, lastStats.max_bytes );
      }

      // Approximate cache bytes of one simulation of the data set
      qint64 simBytes()
      {
         US_DataIO::RawData simdat;
         US_AstfemMath::initSimData( simdat, dset.run_data, 0.0 );
         return US_SimCache::sim_bytes( simdat );
      }

      // Simulate with ASTFVM, which takes the buffer from the solution, in water
      void useAstfvm()
      {
         dset.simparams.meshType            = US_SimulationParameters::ASTFVM;
         dset.solution_rec.buffer.density   = DENS_20W;
         dset.solution_rec.buffer.viscosity = VISC_20W;
      }

      // Whether a task fit any of its solutes to a non-zero concentration
      static bool hasFit( const US_SolveSim::Simulation& sim )
      {
         return std::any_of( sim.solutes.begin(), sim.solutes.end(), []( const US_Solute& sol ) { return sol.c > 0.0; } );
      }

      US_DataIO::EditedData       base;
      QVector<QVector<US_Solute>> subgrids;
      int                         noisflag = 0;
      double                      alpha    = 0.0;
      US_SimCache::Stats          lastStats{};
};

TEST_F( TestUSSolveSimCache, FitIsUnchangedByCache )
{
   for ( int nflag : { 0, 3 } )
   {
      for ( double alf : { 0.0, 0.5 } )
      {
         SCOPED_TRACE( QString( "noisflag %1 alpha %2" ).arg( nflag ).arg( alf ).toStdString() );
         noisflag = nflag;
         alpha    = alf;
         expectSameFit( 1024LL * 1024 * 1024, false );
         EXPECT_EQ( lastStats.evicted, 0 );
         EXPECT_EQ( lastStats.rejected, 0 );
      }
   }
}

TEST_F( TestUSSolveSimCache, FitIsUnchangedByCacheInThreads )
{
   noisflag = 3;
   expectSameFit( 1024LL * 1024 * 1024, true );
}

TEST_F( TestUSSolveSimCache, FloatFitIsUnchangedByFloatCache )
{
   // Simulations rounded to float precision ("SimFloat=on") and cached as
   //  floats:  the same fit as without a cache, and not the double fit
   const QStringList saved = US_Settings::debug_text_user();
   US_Settings::set_debug_text( QStringList() );
   const QVector<double> dblfit = fit2dsa( nullptr, false );
   US_Settings::set_debug_text( QStringList() << "SimFloat=on" );
   noisflag = 3;
   expectSameFit( 1024LL * 1024 * 1024, true, true );
   const bool floats            = lastStats.floats;
   noisflag                     = 0;
   const QVector<double> fltfit = fit2dsa( nullptr, false );
   US_Settings::set_debug_text( saved );

   EXPECT_TRUE( floats );
   EXPECT_NE( firstDifference( fltfit, dblfit ), -1 );
}

TEST_F( TestUSSolveSimCache, FloatFitIsUnchangedByDoubleCache )
{
   // "SimFloat=on" with a cache not in float mode (as the MPI caches):  the
   //  misses are float-form simulations, the hits double-form ones of the
   //  same (rounded) values;  the fit is bitwise the one without a cache
   const QStringList saved = US_Settings::debug_text_user();
   US_Settings::set_debug_text( QStringList() << "SimFloat=on" );
   noisflag = 3;
   expectSameFit( 1024LL * 1024 * 1024, true, false );
   const bool floats = lastStats.floats;
   US_Settings::set_debug_text( saved );

   EXPECT_FALSE( floats );
}

TEST_F( TestUSSolveSimCache, FloatNnlsFitIsUnchangedByCache )
{
   // "SimFloatNNLS=on", with double simulations and with float ones (and a
   //  float cache):  the same fit with and without a cache, bitwise
   const QStringList saved = US_Settings::debug_text_user();
   noisflag                = 3;
   US_Settings::set_debug_text( QStringList() << "SimFloatNNLS=on" );
   expectSameFit( 1024LL * 1024 * 1024, true, false );
   US_Settings::set_debug_text( QStringList() << "SimFloatNNLS=on" << "SimFloat=on" );
   expectSameFit( 1024LL * 1024 * 1024, true, true );
   US_Settings::set_debug_text( saved );
}

TEST_F( TestUSSolveSimCache, BandFormingFloatFitIsUnchangedByCache )
{
   // Band forming with thresholded simulations (etc/bandform.config present):
   //  US_SolveSim thresholds a copy of each simulation in double form and
   //  keeps the simulation as computed for the cache.  The fit is the same
   //  with and without a cache, in double and with both float switches, and
   //  the float fit stays close to the double one.  The config is written
   //  into the test layout for this test only.
   BandformConfigLock config_lock;
   ASSERT_TRUE( config_lock.lock() );
   const QString cfgpath = US_Settings::appBaseDir() + "/etc/bandform.config";
   if ( QFile::exists( cfgpath ) )
   {
      GTEST_SKIP() << "a bandform.config exists already: " << cfgpath.toStdString();
   }

   dset.simparams.band_forming = true;
   dset.simparams.band_volume  = 0.015;
   dset.simparams.cp_width     = 1.0; // Sim multiply factor (negative:  thresholds off)
   base                        = dset.run_data;
   noisflag                    = 0;

   // Without the config the simulations are not thresholded
   const QStringList saved = US_Settings::debug_text_user();
   US_Settings::set_debug_text( QStringList() );
   const QVector<double> plainfit = fit2dsa( nullptr, false );

   ASSERT_TRUE( QDir().mkpath( US_Settings::appBaseDir() + "/etc" ) );
   {
      QFile cfg( cfgpath );
      ASSERT_TRUE( cfg.open( QIODevice::WriteOnly | QIODevice::Text ) );
      cfg.write( "0.002  # zero threshold\n0.01  # linear threshold\n1.5  # maximum OD\n"
                 "0.005  # minimum non-zero\n1.0  # sim multiply factor\n1.0  # exp multiply factor\n" );
   }
   struct RemoveConfig
   {
         QString path;
         ~RemoveConfig()
         {
            QFile::remove( path );
         }
   } remove_config{ cfgpath };

   expectSameFit( 1024LL * 1024 * 1024, true, false );
   const QVector<double> dblfit = fit2dsa( nullptr, false );
   EXPECT_NE( firstDifference( dblfit, plainfit ), -1 ); // The thresholds were applied
   US_Settings::set_debug_text( QStringList() << "SimFloat=on" << "SimFloatNNLS=on" );
   expectSameFit( 1024LL * 1024 * 1024, true, true );
   const QVector<double> fltfit = fit2dsa( nullptr, false );
   US_Settings::set_debug_text( saved );

   ASSERT_EQ( fltfit.size(), dblfit.size() );
   double maxrel = 0.0;
   for ( int ii = 0; ii < dblfit.size(); ii++ )
   {
      // (Relative, or absolute to 1e-2 for small values:  residuals, noise)
      maxrel = qMax( maxrel, fabs( fltfit[ii] - dblfit[ii] ) / qMax( fabs( dblfit[ii] ), 1.0e-2 ) );
   }
   EXPECT_GT( maxrel, 0.0 );    // The float path ran
   EXPECT_LT( maxrel, 1.0e-3 ); // ... and stays close to double
}

TEST_F( TestUSSolveSimCache, FloatCacheRoundsWithoutDebugText )
{
   // A cache in float mode alone makes the solvers round their simulations,
   //  so the fit is the "SimFloat=on" fit without a cache
   const QStringList saved = US_Settings::debug_text_user();
   US_Settings::set_debug_text( QStringList() << "SimFloat=on" );
   const QVector<double> expected = fit2dsa( nullptr, false );
   US_Settings::set_debug_text( QStringList() );
   US_SimCache           cache( 1024LL * 1024 * 1024, true );
   const QVector<double> cached = fit2dsa( &cache, false );
   US_Settings::set_debug_text( saved );

   EXPECT_EQ( firstDifference( cached, expected ), -1 ) << cache.stats_text().toStdString();
   EXPECT_GT( cache.stats().hits, 0 );
}

// The same fit in threads without a cache:  solves in threads must not share
//  scratch storage
TEST_F( TestUSSolveSimCache, FitInThreadsWithoutCache )
{
   noisflag                       = 3;
   const QVector<double> expected = fit2dsa( nullptr, false );
   ASSERT_GT( expected.size(), 0 );
   const QVector<double> threaded = fit2dsa( nullptr, true );
   EXPECT_EQ( firstDifference( threaded, expected ), -1 ) << "sizes " << threaded.size() << " " << expected.size();
}

TEST_F( TestUSSolveSimCache, FitIsUnchangedBySmallCache )
{
   // Room for 12 of the 40 grid simulations:  non-survivors are refused or
   // evicted, survivors are kept
   noisflag = 3;
   expectSameFit( 12 * simBytes(), false );
   EXPECT_GT( lastStats.rejected + lastStats.evicted, 0 );
}

TEST_F( TestUSSolveSimCache, MeniscusChangeIsNotReused )
{
   // Simulations of another meniscus are not taken from the cache
   US_SimCache              cache( 1024LL * 1024 * 1024 );
   const QVector<US_Solute> solutes = subgrids[0];

   QVector<double>          first;
   appendResult( first, task( solutes, &cache ) );
   const qint64 hits       = cache.stats().hits;
   dset.simparams.meniscus = 5.85;
   dset.run_data.meniscus  = 5.85;
   QVector<double> cached;
   appendResult( cached, task( solutes, &cache ) );
   EXPECT_EQ( cache.stats().hits, hits );

   QVector<double> expected;
   appendResult( expected, task( solutes, nullptr ) );
   EXPECT_EQ( firstDifference( cached, expected ), -1 );
   EXPECT_NE( firstDifference( first, expected ), -1 );
}

TEST_F( TestUSSolveSimCache, GlobalFitIsUnchanged )
{
   // A global fit of two data sets of different meniscus:  each solute has a
   // simulation for each data set
   US_SolveSim::DataSet dset2 = dset;
   dset2.simparams.meniscus   = 5.95;
   dset2.run_data.meniscus    = 5.95;
   dsets << &dset2;

   US_SolveSim::Simulation input;
   input.solutes = subgrids[0] + subgrids[3];

   auto fitGlobal = [this, &input]( US_SimCache* cache )
   {
      US_SolveSim::Simulation sim = input;
      sim.noisflag                = 3;
      US_SolveSim solvesim( dsets, 1, false );
      solvesim.set_sim_cache( cache );
      solvesim.calc_residuals( 0, 2, sim );
      QVector<double> out;
      appendResult( out, sim );
      return out;
   };

   const QVector<double> expected = fitGlobal( nullptr );
   US_SimCache           cache( 1024LL * 1024 * 1024 );
   EXPECT_EQ( firstDifference( fitGlobal( &cache ), expected ), -1 );
   EXPECT_EQ( cache.stats().hits, 0 );
   EXPECT_EQ( cache.stats().entries, 2 * input.solutes.size() );
   EXPECT_EQ( firstDifference( fitGlobal( &cache ), expected ), -1 );
   EXPECT_EQ( cache.stats().hits, 2 * input.solutes.size() );
}

TEST_F( TestUSSolveSimCache, CustomGridFitIsUnchanged )
{
   // Z-solutes of a custom grid:  x = s, y = vbar, fixed z = f/f0
   dset.solute_type = ( 0 << 6 ) | ( 3 << 3 ) | 1;
   US_SolveSim::Simulation input;
   for ( double sval : { 2.0, 4.0, 6.0 } )
   {
      for ( double vbar : { 0.70, 0.74 } )
      {
         input.zsolutes << US_ZSolute( sval * 1.0e-13, vbar, 1.5, 0.0 );
      }
   }

   auto fitCustom = [this, &input]( US_SimCache* cache )
   {
      US_SolveSim::Simulation sim = input;
      sim.noisflag                = 3;
      US_SolveSim solvesim( dsets, 1, false );
      solvesim.set_sim_cache( cache );
      solvesim.calc_residuals( 0, 1, sim );
      QVector<double> out;
      appendResult( out, sim );
      return out;
   };

   const QVector<double> expected = fitCustom( nullptr );
   US_SimCache           cache( 1024LL * 1024 * 1024 );
   EXPECT_EQ( firstDifference( fitCustom( &cache ), expected ), -1 );
   EXPECT_EQ( firstDifference( fitCustom( &cache ), expected ), -1 );
   EXPECT_EQ( cache.stats().hits, input.zsolutes.size() );
}

TEST_F( TestUSSolveSimCache, AstfvmIterationsOfFitParameterAreUnchanged )
{
   // Each value of a fit parameter clears the cache, as us_2dsa does;  tasks
   // of a value get the simulations of no other value
   useAstfvm();
   const QVector<US_Solute> solutes = subgrids[0];
   US_SimCache              cache( 1024LL * 1024 * 1024 );
   QVector<double>          previous;

   for ( double meniscus : { 5.9, 5.85 } )
   {
      SCOPED_TRACE( meniscus );
      dset.simparams.meniscus = meniscus;
      dset.run_data.meniscus  = meniscus;
      cache.clear();

      const US_SolveSim::Simulation uncached = task( solutes, nullptr );
      ASSERT_TRUE( hasFit( uncached ) );
      QVector<double> expected;
      appendResult( expected, uncached );
      EXPECT_NE( firstDifference( expected, previous ), -1 );
      previous = expected;

      const qint64    hits = cache.stats().hits;
      QVector<double> first;
      appendResult( first, task( solutes, &cache ) );
      EXPECT_EQ( firstDifference( first, expected ), -1 );
      EXPECT_EQ( cache.stats().hits, hits );

      QVector<double> again;
      appendResult( again, task( solutes, &cache ) );
      EXPECT_EQ( firstDifference( again, expected ), -1 );
      EXPECT_EQ( cache.stats().hits, hits + solutes.size() );
   }
}

TEST_F( TestUSSolveSimCache, AstfvmInputsOutsideComponentAreNotReused )
{
   // ASTFVM applies buffer properties while it simulates, so no component value shows them
   useAstfvm();
   US_CosedComponent cosed;
   cosed.name          = QStringLiteral( "SucroseBase" );
   cosed.GUID          = QStringLiteral( "11111111-1111-1111-1111-111111111111" );
   cosed.d_coeff       = 5.0e-6;
   cosed.vbar          = 0.62;
   cosed.conc          = 0.4;
   cosed.dens_coeff[0] = DENS_20W;
   cosed.dens_coeff[1] = 0.10;
   cosed.visc_coeff[0] = VISC_20W;
   cosed.visc_coeff[1] = 0.15;
   dset.solution_rec.buffer.cosed_component << cosed;
   dset.solution_rec.buffer.manual = true;

   const QVector<US_Solute>           solutes = { US_Solute( 2.5e-13, 1.25 ), US_Solute( 4.5e-13, 1.6 ) };
   const US_SolveSim::DataSet         saved   = dset;

   const QList<std::function<void()>> changes = {
      [this]() { dset.solution_rec.buffer.density += 0.05; },
      [this]() { dset.solution_rec.buffer.viscosity += 0.2; },
      [this]() { dset.solution_rec.buffer.cosed_component[0].conc += 0.4; },
   };

   for ( int ii = 0; ii < changes.size(); ii++ )
   {
      SCOPED_TRACE( ii );
      dset = saved;
      US_SimCache                   cache( 1024LL * 1024 * 1024 );
      const US_SolveSim::Simulation unchanged = task( solutes, &cache );
      ASSERT_TRUE( hasFit( unchanged ) );
      QVector<double> first;
      appendResult( first, unchanged );
      const qint64 hits = cache.stats().hits;

      changes[ii]();
      QVector<double> cached;
      appendResult( cached, task( solutes, &cache ) );
      EXPECT_EQ( cache.stats().hits, hits );

      QVector<double> expected;
      appendResult( expected, task( solutes, nullptr ) );
      EXPECT_EQ( firstDifference( cached, expected ), -1 );
      EXPECT_NE( firstDifference( first, expected ), -1 );
   }

   // Compressibility on an ideal ASTFVM buffer also changes the key
   dset = saved;
   dset.solution_rec.buffer.cosed_component.clear();
   US_SimCache                   comp_cache( 1024LL * 1024 * 1024 );
   const US_SolveSim::Simulation uncomp = task( solutes, &comp_cache );
   ASSERT_TRUE( hasFit( uncomp ) );
   QVector<double> before_comp;
   appendResult( before_comp, uncomp );
   const qint64 comp_hits = comp_cache.stats().hits;

   dset.solution_rec.buffer.compressibility = 1.0e-9;
   QVector<double> cached_comp;
   appendResult( cached_comp, task( solutes, &comp_cache ) );
   EXPECT_EQ( comp_cache.stats().hits, comp_hits );

   QVector<double> expected_comp;
   appendResult( expected_comp, task( solutes, nullptr ) );
   EXPECT_EQ( firstDifference( cached_comp, expected_comp ), -1 );
   EXPECT_NE( firstDifference( before_comp, expected_comp ), -1 );
}

TEST_F( TestUSSolveSimCache, FailedAstfvmSimulationIsNotCached )
{
   // ASTFVM refuses co-sedimenting buffer components together with compressibility
   useAstfvm();
   US_CosedComponent cosed;
   cosed.name    = QStringLiteral( "SucroseRefused" );
   cosed.GUID    = QStringLiteral( "22222222-2222-2222-2222-222222222222" );
   cosed.d_coeff = 5.0e-6;
   cosed.vbar    = 0.62;
   cosed.conc    = 0.4;
   dset.solution_rec.buffer.cosed_component << cosed;
   dset.solution_rec.buffer.compressibility = 1.0e-6;

   const QVector<US_Solute> solutes = subgrids[0].mid( 0, 3 );
   US_SimCache              cache( 1024LL * 1024 * 1024 );
   task( solutes, &cache );

   EXPECT_EQ( cache.stats().entries, 0 );
   EXPECT_EQ( cache.stats().hits, 0 );

   // The same simulations are cached if they succeed
   dset.solution_rec.buffer.compressibility = 0.0;
   task( solutes, &cache );
   EXPECT_EQ( cache.stats().entries, solutes.size() );
}

TEST_F( TestUSSolveSimCalcResiduals, AstfvmForwardsGradientsAndSkipsDoubleCorrection )
{
   BandformConfigLock config_lock;
   ASSERT_TRUE( config_lock.lock() );

   dset.simparams.meshType            = US_SimulationParameters::ASTFVM;
   dset.simparams.band_forming        = true;
   dset.simparams.band_volume         = 0.015;
   dset.solution_rec.buffer.density   = 1.05;
   dset.solution_rec.buffer.viscosity = 1.02;
   dset.solution_rec.buffer.manual    = true;
   dset.s20w_correction               = 1.25;
   dset.D20w_correction               = 1.15;

   US_CosedComponent cosed;
   cosed.name          = QStringLiteral( "SucroseGrad" );
   cosed.GUID          = QStringLiteral( "33333333-3333-3333-3333-333333333333" );
   cosed.s_coeff       = 0.0;
   cosed.d_coeff       = 1.0e-5;
   cosed.vbar          = 0.62;
   cosed.conc          = 0.4;
   cosed.overlaying    = true;
   cosed.dens_coeff[0] = 1.05;
   cosed.dens_coeff[1] = 0.06;
   cosed.visc_coeff[0] = 1.02;
   cosed.visc_coeff[1] = 0.12;
   dset.solution_rec.buffer.cosed_component << cosed;

   // Ground-truth simulation at exact 20,W coefficients (must NOT be divided by s20w_correction before ASTFVM)
   US_Model comp_model;
   comp_model.components.resize( 1 );
   comp_model.components[0].vbar20 = dset.vbar20;
   comp_model.components[0].s      = 4.0e-13;
   comp_model.components[0].f_f0   = 1.4;
   comp_model.update_coefficients();

   US_DataIO::RawData grid;
   US_AstfemMath::initSimData( grid, dset.run_data, 0.0 );
   US_DataIO::RawData ref_sim = grid;
   {
      US_LammAstfvm solver( comp_model, dset.simparams );
      solver.set_buffer( dset.solution_rec.buffer );
      ASSERT_EQ( solver.calculate( ref_sim ), 0 );
   }
   for ( int ss = 0; ss < NSCANS; ss++ )
   {
      for ( int rr = 0; rr < NPOINTS; rr++ )
      {
         dset.run_data.scanData[ss].rvalues[rr] = ref_sim.value( ss, rr );
      }
   }

   // Solver-owned gradient path
   US_SolveSim::Simulation owned_sim;
   owned_sim.solutes << US_Solute( 4.0e-13, 1.4 );
   {
      US_SolveSim ss( dsets, 1, false );
      ss.calc_residuals( 0, 1, owned_sim );
   }
   ASSERT_EQ( owned_sim.solutes.size(), 1 );
   EXPECT_NEAR( owned_sim.solutes[0].c, 1.0, 1.0e-9 );
   EXPECT_LT( owned_sim.variance, 1.0e-18 );

   // Caller-owned shared Band_Forming_Gradient must survive calc_residuals and match solver-owned output
   auto bfg = std::make_unique<US_Math_BF::Band_Forming_Gradient>( dset.simparams.meniscus,
                                                                   dset.simparams.bottom,
                                                                   dset.simparams.band_volume,
                                                                   dset.solution_rec.buffer.cosed_component,
                                                                   dset.simparams.cp_pathlen,
                                                                   dset.simparams.cp_angle );
   ASSERT_TRUE( bfg->get_eigenvalues() );
   ASSERT_TRUE( bfg->calculate_gradient( dset.simparams, &grid ) );

   US_SolveSim::Simulation bfg_sim;
   bfg_sim.solutes << US_Solute( 4.0e-13, 1.4 );
   {
      US_SolveSim ss( dsets, 1, false );
      ss.calc_residuals( 0, 1, bfg_sim, false, nullptr, nullptr, nullptr, bfg.get(), nullptr );
   }
   EXPECT_FALSE( bfg->is_empty );
   ASSERT_EQ( bfg_sim.solutes.size(), 1 );
   EXPECT_NEAR( bfg_sim.solutes[0].c, owned_sim.solutes[0].c, 1.0e-12 );
   EXPECT_EQ( firstDifference( bfg_sim.sim_data.scanData[NSCANS / 2].rvalues, owned_sim.sim_data.scanData[NSCANS / 2].rvalues ),
              -1 );

   // Caller-owned shared CosedData for sedimenting buffer components must survive calc_residuals and match
   dset.simparams.band_forming = false;
   dset.solution_rec.buffer.cosed_component.clear();
   US_CosedComponent salt;
   salt.name                          = QStringLiteral( "CsCl" );
   salt.GUID                          = QStringLiteral( "44444444-4444-4444-4444-444444444444" );
   salt.s_coeff                       = 2.8e-13;
   salt.d_coeff                       = 1.0e-5;
   salt.vbar                          = 0.251;
   salt.conc                          = 1.5;
   salt.dens_coeff[0]                 = DENS_20W;
   salt.dens_coeff[2]                 = 0.10;
   salt.visc_coeff[0]                 = VISC_20W;
   salt.visc_coeff[2]                 = -0.02;
   dset.solution_rec.buffer.density   = DENS_20W;
   dset.solution_rec.buffer.viscosity = VISC_20W;
   dset.solution_rec.buffer.cosed_component << salt;

   US_Math2::SolutionData salt_corr;
   salt_corr.density   = DENS_20W;
   salt_corr.viscosity = VISC_20W;
   salt_corr.vbar20    = salt.vbar;
   salt_corr.vbar      = salt.vbar;
   salt_corr.manual    = false;
   US_Math2::data_correction( dset.simparams.temperature, salt_corr );

   US_Model salt_model;
   salt_model.components.resize( 1 );
   salt_model.components[0].name                 = salt.name;
   salt_model.components[0].analyteGUID          = salt.GUID;
   salt_model.components[0].s                    = salt.s_coeff / salt_corr.s20w_correction;
   salt_model.components[0].D                    = salt.d_coeff / salt_corr.D20w_correction;
   salt_model.components[0].vbar20               = salt.vbar;
   salt_model.components[0].f_f0                 = 0.0;
   salt_model.components[0].analyte_type         = 4;
   salt_model.components[0].molar_concentration  = salt.conc;
   salt_model.components[0].signal_concentration = salt.conc;
   salt_model.update_coefficients();

   auto csd = std::make_unique<US_LammAstfvm::CosedData>(
      salt_model, dset.simparams, &grid, &dset.solution_rec.buffer.cosed_component, DENS_20W, VISC_20W );
   ASSERT_FALSE( csd->is_empty );

   US_SolveSim::Simulation csd_owned;
   csd_owned.solutes << US_Solute( 4.0e-13, 1.4 );
   {
      US_SolveSim ss( dsets, 1, false );
      ss.calc_residuals( 0, 1, csd_owned );
   }

   US_SolveSim::Simulation csd_shared;
   csd_shared.solutes << US_Solute( 4.0e-13, 1.4 );
   {
      US_SolveSim ss( dsets, 1, false );
      ss.calc_residuals( 0, 1, csd_shared, false, nullptr, nullptr, nullptr, nullptr, csd.get() );
   }
   EXPECT_FALSE( csd->is_empty );
   EXPECT_EQ( firstDifference( csd_shared.sim_data.scanData[NSCANS / 2].rvalues, csd_owned.sim_data.scanData[NSCANS / 2].rvalues ),
              -1 );
}

// A data set's own gradient and co-sedimentation data replace the ones given
//  to calc_residuals().  The shared ones here are wrong for it, but pass the
//  solver's checks, so that ignoring the data set's own changes the result
TEST_F( TestUSSolveSimCalcResiduals, DataSetGradientAndCosedDataReplaceSharedOnes )
{
   BandformConfigLock config_lock;
   ASSERT_TRUE( config_lock.lock() );

   dset.simparams.meshType            = US_SimulationParameters::ASTFVM;
   dset.simparams.band_forming        = true;
   dset.simparams.band_volume         = 0.015;
   dset.solution_rec.buffer.density   = DENS_20W;
   dset.solution_rec.buffer.viscosity = VISC_20W;

   US_CosedComponent layer;
   layer.name          = QStringLiteral( "CsCl" );
   layer.GUID          = QStringLiteral( "44444444-4444-4444-4444-444444444444" );
   layer.s_coeff       = 0.0;
   layer.d_coeff       = 1.0e-5;
   layer.vbar          = 0.251;
   layer.conc          = 1.0;
   layer.overlaying    = false;
   layer.dens_coeff[0] = DENS_20W;
   layer.dens_coeff[2] = 0.12;
   layer.visc_coeff[0] = VISC_20W;
   layer.visc_coeff[2] = 0.05;
   dset.solution_rec.buffer.cosed_component << layer;

   const auto make_gradient = []( US_SolveSim::DataSet& ds )
   {
      auto               bfg = std::make_unique<US_Math_BF::Band_Forming_Gradient>( ds.simparams.meniscus,
                                                                      ds.simparams.bottom,
                                                                      ds.simparams.band_volume,
                                                                      ds.solution_rec.buffer.cosed_component,
                                                                      ds.simparams.cp_pathlen,
                                                                      ds.simparams.cp_angle );
      US_DataIO::RawData grid;
      US_AstfemMath::initSimData( grid, ds.run_data, 0.0 );
      EXPECT_TRUE( bfg->get_eigenvalues() );
      EXPECT_TRUE( bfg->calculate_gradient( ds.simparams, &grid ) );
      return bfg;
   };

   // Fit one solute to the data sets [0, count) with the given shared objects
   const auto fit =
      []( QList<US_SolveSim::DataSet*>& sets, int count, US_Math_BF::Band_Forming_Gradient* bfg, US_LammAstfvm::CosedData* csd )
   {
      US_SolveSim::Simulation sim;
      sim.solutes << US_Solute( 4.0e-13, 1.4 );
      US_SolveSim solvesim( sets, 1, false );
      solvesim.calc_residuals( 0, count, sim, false, nullptr, nullptr, nullptr, bfg, csd );
      return sim;
   };

   // A warming and a cooling run with the same mean temperature and times
   US_SolveSim::DataSet cooling = dset;
   for ( int ss = 0; ss < NSCANS; ss++ )
   {
      const double rise                         = 10.0 * ss / ( NSCANS - 1 ) - 5.0;
      dset.run_data.scanData[ss].temperature    = NORMAL_TEMP + rise;
      cooling.run_data.scanData[ss].temperature = NORMAL_TEMP - rise;
   }

   // The data of each run:  its individual simulation
   const auto make_data = [this]( US_SolveSim::DataSet& ds )
   {
      US_Model model;
      model.components.resize( 1 );
      model.components[0].vbar20 = ds.vbar20;
      model.components[0].s      = 4.0e-13;
      model.components[0].f_f0   = 1.4;
      model.update_coefficients();

      US_DataIO::RawData sim;
      US_AstfemMath::initSimData( sim, ds.run_data, 0.0 );
      US_LammAstfvm solver( model, ds.simparams );
      solver.set_buffer( ds.solution_rec.buffer );
      ASSERT_EQ( solver.calculate( sim ), 0 );
      for ( int ss = 0; ss < NSCANS; ss++ )
      {
         for ( int rr = 0; rr < NPOINTS; rr++ )
         {
            ds.run_data.scanData[ss].rvalues[rr] = sim.value( ss, rr );
         }
      }
   };
   make_data( dset );
   make_data( cooling );
   ASSERT_GT( dset.run_data.scanData[NSCANS / 2].rvalues[NPOINTS / 4], 1.0e-3 );

   QList<US_SolveSim::DataSet*>  both{ &dset, &cooling };
   const auto                    warm_bfg = make_gradient( dset );
   const auto                    cool_bfg = make_gradient( cooling );

   // Without pointers, the shared gradient serves both data sets
   const US_SolveSim::Simulation shared = fit( both, 2, warm_bfg.get(), nullptr );
   ASSERT_EQ( shared.variances.size(), 2 );
   EXPECT_GT( shared.variances[1], 1.0e-12 );

   dset.bfg                          = warm_bfg.get();
   cooling.bfg                       = cool_bfg.get();
   const US_SolveSim::Simulation own = fit( both, 2, warm_bfg.get(), nullptr );
   ASSERT_EQ( own.variances.size(), 2 );
   EXPECT_LT( own.variances[0], 1.0e-18 );
   EXPECT_LT( own.variances[1], 1.0e-18 );

   // Co-sedimentation data:  a second table with half the salt
   dset.bfg                                            = nullptr;
   dset.simparams.band_forming                         = false;
   dset.solution_rec.buffer.cosed_component[0].s_coeff = 2.8e-13;
   make_data( dset );

   const auto make_table = [this]()
   {
      US_Model unused;
      unused.components.resize( 1 );
      US_DataIO::RawData grid;
      US_AstfemMath::initSimData( grid, dset.run_data, 0.0 );
      return US_LammAstfvm::CosedData::create( unused, dset.simparams, &grid, dset.solution_rec.buffer );
   };
   const auto right = make_table();
   const auto wrong = make_table();
   ASSERT_TRUE( right && wrong );
   for ( US_DataIO::RawData& salt : wrong->cosed_comp_data )
   {
      for ( US_DataIO::Scan& scan : salt.scanData )
      {
         for ( double& value : scan.rvalues )
         {
            value *= 0.5;
         }
      }
   }

   QList<US_SolveSim::DataSet*>  alone{ &dset };
   const US_SolveSim::Simulation with_right = fit( alone, 1, nullptr, right.get() );
   const US_SolveSim::Simulation with_wrong = fit( alone, 1, nullptr, wrong.get() );
   EXPECT_NE( firstDifference( with_right.sim_data.scanData[NSCANS / 2].rvalues, with_wrong.sim_data.scanData[NSCANS / 2].rvalues ),
              -1 );

   dset.csD                          = right.get();
   const US_SolveSim::Simulation ptr = fit( alone, 1, nullptr, wrong.get() );
   EXPECT_EQ( firstDifference( ptr.sim_data.scanData[NSCANS / 2].rvalues, with_right.sim_data.scanData[NSCANS / 2].rvalues ), -1 );
}

TEST_F( TestUSSolveSimCalcResiduals, NonCosedAstfvmAppliesBufferCorrection )
{
   dset.solution_rec.buffer.density   = 1.03;
   dset.solution_rec.buffer.viscosity = 1.30;
   dset.solution_rec.buffer.manual    = true;
   dset.solution_rec.buffer.cosed_component.clear();
   dset.density   = 1.03;
   dset.viscosity = 1.30;
   dset.manual    = true;

   US_Math2::SolutionData sd;
   sd.density   = dset.density;
   sd.viscosity = dset.viscosity;
   sd.manual    = dset.manual;
   sd.vbar20    = dset.vbar20;
   sd.vbar      = US_Math2::adjust_vbar20( sd.vbar20, dset.temperature );
   US_Math2::data_correction( dset.temperature, sd );
   dset.vbartb          = sd.vbar;
   dset.s20w_correction = sd.s20w_correction;
   dset.D20w_correction = sd.D20w_correction;
   ASSERT_GT( dset.s20w_correction, 1.3 );
   ASSERT_GT( dset.D20w_correction, 1.2 );

   // Synthesize data from a known 20,W solute (s = 4.5e-13, D = 5.0e-7)
   US_Model truth_model;
   truth_model.components.resize( 1 );
   truth_model.components[0].vbar20 = dset.vbar20;
   truth_model.components[0].s      = 4.5e-13;
   truth_model.components[0].D      = 5.0e-7;
   truth_model.update_coefficients();
   const double true_s20w = truth_model.components[0].s;
   const double true_D20w = truth_model.components[0].D;
   const double true_k    = truth_model.components[0].f_f0;

   US_Model     exp_model = truth_model;
   exp_model.components[0].s /= dset.s20w_correction;
   exp_model.components[0].D /= dset.D20w_correction;

   US_DataIO::RawData ref_sim;
   US_AstfemMath::initSimData( ref_sim, dset.run_data, 0.0 );
   {
      US_Astfem_RSA astfem( exp_model, dset.simparams );
      ASSERT_EQ( astfem.calculate( ref_sim ), 0 );
   }
   for ( int ss = 0; ss < NSCANS; ss++ )
   {
      for ( int rr = 0; rr < NPOINTS; rr++ )
      {
         dset.run_data.scanData[ss].rvalues[rr] = ref_sim.value( ss, rr );
      }
   }

   // stype 0 (s, k): non-cosed ASTFVM recovers true s20,W and agrees with ASTFEM
   {
      dset.solute_type = 0;
      US_SolveSim::Simulation input;
      input.solutes << US_Solute( 3.0e-13, true_k ) << US_Solute( true_s20w, true_k ) << US_Solute( 6.0e-13, true_k );

      dset.simparams.meshType     = US_SimulationParameters::ASTFEM;
      US_SolveSim::Simulation fem = fit( input, 0, 0.0 );
      dset.simparams.meshType     = US_SimulationParameters::ASTFVM;
      US_SolveSim::Simulation fvm = fit( input, 0, 0.0 );

      const QVector<double>   fem_c = fittedConc( input.solutes, fem.solutes );
      const QVector<double>   fvm_c = fittedConc( input.solutes, fvm.solutes );
      EXPECT_NEAR( fem_c[1], 1.0, 1.0e-9 );
      EXPECT_LT( fem_c[0], 1.0e-9 );
      EXPECT_LT( fem_c[2], 1.0e-9 );
      EXPECT_LT( fem.variance, 1.0e-9 );
      EXPECT_NEAR( fvm_c[1], 1.0, 2.0e-2 );
      EXPECT_NEAR( fvm_c[1], fem_c[1], 2.0e-2 );
      EXPECT_LT( fvm_c[0], 2.0e-2 );
      EXPECT_LT( fvm_c[2], 2.0e-2 );
      EXPECT_LT( fvm.variance, 1.0e-5 );
   }

   // stype 1 (s, vbar with fixed f/f0): non-cosed ASTFVM recovers true s20,W
   {
      dset.solute_type = 1;
      US_SolveSim::Simulation input;
      input.solutes << US_Solute( 3.0e-13, true_k, 0.0, dset.vbar20 ) << US_Solute( true_s20w, true_k, 0.0, dset.vbar20 )
                    << US_Solute( 6.0e-13, true_k, 0.0, dset.vbar20 );

      dset.simparams.meshType     = US_SimulationParameters::ASTFVM;
      US_SolveSim::Simulation fvm = fit( input, 0, 0.0 );

      const QVector<double>   fvm_c = fittedConc( input.solutes, fvm.solutes );
      EXPECT_NEAR( fvm_c[1], 1.0, 2.0e-2 );
      EXPECT_LT( fvm_c[0], 2.0e-2 );
      EXPECT_LT( fvm_c[2], 2.0e-2 );
      EXPECT_LT( fvm.variance, 1.0e-5 );
   }

   // stype 2 (custom s, D grid): non-cosed ASTFVM recovers true s20,W and D20,W
   {
      dset.solute_type = 2;
      US_SolveSim::Simulation input;
      input.zsolutes << US_ZSolute( 3.0e-13, true_D20w, dset.vbar20, 0.0 ) << US_ZSolute( true_s20w, true_D20w, dset.vbar20, 0.0 )
                     << US_ZSolute( 6.0e-13, true_D20w, dset.vbar20, 0.0 );

      dset.simparams.meshType     = US_SimulationParameters::ASTFVM;
      US_SolveSim::Simulation fvm = fit( input, 0, 0.0 );

      const QVector<double>   fvm_c = fittedConc( input.zsolutes, fvm.zsolutes );
      EXPECT_NEAR( fvm_c[1], 1.0, 2.0e-2 );
      EXPECT_LT( fvm_c[0], 2.0e-2 );
      EXPECT_LT( fvm_c[2], 2.0e-2 );
      EXPECT_LT( fvm.variance, 1.0e-5 );
   }
}

TEST_F( TestUSSolveSimCalcResiduals, FailedAstfvmSolveFlagsFailureAndSkipsCache )
{
   dset.simparams.meshType                  = US_SimulationParameters::ASTFVM;
   dset.solution_rec.buffer.compressibility = 4.5e-5;

   US_CosedComponent cosed;
   cosed.name    = QStringLiteral( "SucroseCompressible" );
   cosed.GUID    = QStringLiteral( "66666666-6666-6666-6666-666666666666" );
   cosed.d_coeff = 5.0e-6;
   cosed.vbar    = 0.62;
   cosed.conc    = 0.4;
   dset.solution_rec.buffer.cosed_component << cosed;

   for ( int ss = 0; ss < NSCANS; ss++ )
   {
      dset.run_data.scanData[ss].rvalues.fill( 0.5 );
   }

   US_SimCache             cache( 1024LL * 1024 * 1024 );
   US_SolveSim::Simulation sim;
   sim.solutes << US_Solute( 3.0e-13, 1.5 ) << US_Solute( 5.0e-13, 2.0 );

   US_SolveSim solvesim( dsets, 1, false );
   solvesim.set_sim_cache( &cache );
   solvesim.calc_residuals( 0, 1, sim );

   EXPECT_TRUE( solvesim.solve_failed() );
   EXPECT_TRUE( qIsNaN( sim.variance ) );
   ASSERT_EQ( sim.variances.size(), 1 );
   EXPECT_TRUE( qIsNaN( sim.variances[0] ) );
   EXPECT_EQ( cache.stats().entries, 0 );
   EXPECT_EQ( cache.stats().hits, 0 );
}

// A stop reaches the ASTFVM solve in progress: the solve halts on the first progress
// step, the interrupted simulation is neither cached nor fitted, and it is no failed simulation.
TEST_F( TestUSSolveSimCalcResiduals, AbortStopsARunningAstfvmSolve )
{
#ifdef NO_DB
   GTEST_SKIP() << "calc_progress / astfvm_progress is disabled under NO_DB";
#endif
   dset.simparams.meshType            = US_SimulationParameters::ASTFVM;
   dset.solution_rec.buffer.density   = DENS_20W;
   dset.solution_rec.buffer.viscosity = VISC_20W;
   for ( int ss = 0; ss < NSCANS; ss++ )
   {
      dset.run_data.scanData[ss].rvalues.fill( 0.5 );
   }

   US_SolveSim::Simulation input;
   // A very fast sedimenting solute produces multiple progress emissions
   input.solutes << US_Solute( 6.0e-10, 1.0 );

   // Normal ASTFVM solve: count progress emissions
   std::atomic<int> full_progress_count{ 0 };
   {
      US_SolveSim::Simulation full = input;
      US_SolveSim             solvesim( dsets, 1, false );
      QObject::connect(
         &solvesim,
         &US_SolveSim::astfvm_progress,
         &solvesim,
         [&]( int ) { full_progress_count.fetch_add( 1 ); },
         Qt::DirectConnection );
      solvesim.calc_residuals( 0, 1, full );
      EXPECT_FALSE( solvesim.solve_failed() );
   }
   ASSERT_GE( full_progress_count.load(), 2 ) << "the run needs at least two progress steps to verify early abort";

   US_SimCache             cache( 1024LL * 1024 * 1024 );
   US_SolveSim::Simulation stopped = input;
   stopped.solutes[0].c            = 0.25;
   US_SolveSim solvesim( dsets, 1, false );
   solvesim.set_sim_cache( &cache );

   std::mutex              mu;
   std::condition_variable cv;
   bool                    reached_active_solve = false;
   bool                    abort_sent           = false;
   std::atomic<int>        stopped_progress_count{ 0 };

   QObject::connect(
      &solvesim,
      &US_SolveSim::astfvm_progress,
      &solvesim,
      [&]( int )
      {
         if ( stopped_progress_count.fetch_add( 1 ) == 0 )
         {
            std::unique_lock<std::mutex> lock( mu );
            reached_active_solve = true;
            cv.notify_all();
            cv.wait_for( lock, std::chrono::seconds( 5 ), [&] { return abort_sent; } );
         }
      },
      Qt::DirectConnection );

   std::thread worker( [&] { solvesim.calc_residuals( 0, 1, stopped ); } );

   bool        reached = false;
   {
      std::unique_lock<std::mutex> lock( mu );
      reached = cv.wait_for( lock, std::chrono::seconds( 10 ), [&] { return reached_active_solve; } );
   }

   if ( reached )
   {
      solvesim.abort_work();
   }
   {
      std::lock_guard<std::mutex> lock( mu );
      abort_sent = true;
   }
   cv.notify_all();
   worker.join();

   ASSERT_TRUE( reached ) << "the solve never emitted astfvm_progress";
   EXPECT_EQ( stopped_progress_count.load(), 1 );
   EXPECT_LT( stopped_progress_count.load(), full_progress_count.load() );
   EXPECT_FALSE( solvesim.solve_failed() );
   EXPECT_EQ( cache.stats().entries, 0 );
   EXPECT_TRUE( stopped.variances.isEmpty() );
   EXPECT_TRUE( stopped.sim_data.scanData.isEmpty() );
   EXPECT_DOUBLE_EQ( stopped.variance, 0.0 );
   ASSERT_EQ( stopped.solutes.size(), 1 );
   EXPECT_DOUBLE_EQ( stopped.solutes[0].c, 0.25 );
}

// --- Normal-equation fitness ---------------------------------------------------

class TestUSSolveSimNormal : public TestUSSolveSimCalcResiduals
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( TestUSSolveSimCalcResiduals::SetUp() );

         US_SolveSim::Simulation truth;
         truth.solutes << US_Solute( 2.5e-13, 1.25 ) << US_Solute( 4.5e-13, 1.6 ) << US_Solute( 6.5e-13, 2.1 );
         QVector<double> amatrix = basis( truth );
         ASSERT_EQ( amatrix.size(), 3 * NTOTAL );

         setData( amatrix, QVector<double>{ 0.3, 0.5, 0.2 }, QVector<double>( NPOINTS, 0.0 ), QVector<double>( NSCANS, 0.0 ) );
         for ( int ss = 0; ss < NSCANS; ss++ )
         {
            for ( int rr = 0; rr < NPOINTS; rr++ )
            { // Reproducible noise, sigma about 0.003
               dset.run_data.scanData[ss].rvalues[rr] += 0.004 * sin( 12.9898 * ss + 78.233 * rr );
            }
         }
      }

      // Plain case:  QR and normal equations must give the same solution
      void expectSameAsQr( const QVector<US_Solute>& solutes, int count = 1 )
      {
         US_SolveSim::Simulation qr;
         qr.solutes                 = solutes;
         US_SolveSim::Simulation ne = qr;
         US_SolveSim             solvesim( dsets, 1, false );
         solvesim.calc_residuals( 0, count, qr );
         US_SolveSim nesim( dsets, 1, false );
         ASSERT_TRUE( nesim.calc_variance_normal( 0, count, ne ) );

         EXPECT_NEAR( ne.variance / qr.variance, 1.0, 1.0e-8 );
         ASSERT_EQ( ne.variances.size(), qr.variances.size() );
         for ( int kd = 0; kd < qr.variances.size(); kd++ )
         {
            EXPECT_NEAR( ne.variances[kd] / qr.variances[kd], 1.0, 1.0e-8 ) << kd;
         }

         ASSERT_EQ( ne.solutes.size(), qr.solutes.size() );
         for ( int cc = 0; cc < qr.solutes.size(); cc++ )
         {
            EXPECT_EQ( ne.solutes[cc].s, qr.solutes[cc].s ) << cc;
            EXPECT_EQ( ne.solutes[cc].k, qr.solutes[cc].k ) << cc;
            EXPECT_NEAR( ne.solutes[cc].c / qr.solutes[cc].c, 1.0, 1.0e-6 ) << cc;
         }
      }
};

TEST_F( TestUSSolveSimNormal, MatchesQr )
{
   ASSERT_NE( dset.simparams.tsobj, nullptr );
   expectSameAsQr( { US_Solute( 2.4e-13, 1.3 ), US_Solute( 4.6e-13, 1.55 ), US_Solute( 6.4e-13, 2.0 ) } );
}

TEST_F( TestUSSolveSimNormal, MatchesQrWithInactiveSolutes )
{
   // Solutes that get no signal:  the NNLS bound constraints are active
   expectSameAsQr( { US_Solute( 1.0e-13, 3.5 ),
                     US_Solute( 2.5e-13, 1.25 ),
                     US_Solute( 4.5e-13, 1.6 ),
                     US_Solute( 6.5e-13, 2.1 ),
                     US_Solute( 12.0e-13, 1.1 ),
                     US_Solute( 15.0e-13, 3.0 ) } );
}

TEST_F( TestUSSolveSimNormal, MatchesQrForManySolutes )
{
   QVector<US_Solute> solutes;
   for ( int ii = 0; ii < 16; ii++ )
   {
      solutes << US_Solute( ( 1.5 + 0.6 * ii ) * 1.0e-13, 1.2 + 0.09 * ii );
   }
   expectSameAsQr( solutes );
}

TEST_F( TestUSSolveSimNormal, MatchesQrForAGlobalFit )
{
   US_SolveSim::DataSet second = dset;
   for ( int ss = 0; ss < NSCANS; ss++ )
   {
      for ( int rr = 0; rr < NPOINTS; rr++ )
      {
         second.run_data.scanData[ss].rvalues[rr] *= 0.6;
      }
   }
   dsets << &second;
   expectSameAsQr( { US_Solute( 2.4e-13, 1.3 ), US_Solute( 4.6e-13, 1.55 ), US_Solute( 6.4e-13, 2.0 ) }, 2 );
}

TEST_F( TestUSSolveSimNormal, ReusesTheCache )
{
   const QVector<US_Solute> solutes = { US_Solute( 2.4e-13, 1.3 ), US_Solute( 4.6e-13, 1.55 ) };
   US_SimCache              cache( 1024LL * 1024 * 1024 );
   US_SolveSim::Simulation  plain, first, second;
   plain.solutes = first.solutes = second.solutes = solutes;

   US_SolveSim nocache( dsets, 1, false );
   ASSERT_TRUE( nocache.calc_variance_normal( 0, 1, plain ) );
   US_SolveSim solvesim( dsets, 1, false );
   solvesim.set_sim_cache( &cache );
   ASSERT_TRUE( solvesim.calc_variance_normal( 0, 1, first ) );
   EXPECT_EQ( cache.stats().hits, 0 );
   ASSERT_TRUE( solvesim.calc_variance_normal( 0, 1, second ) );
   EXPECT_EQ( cache.stats().hits, 2 );

   EXPECT_EQ( first.variance, plain.variance );
   EXPECT_EQ( second.variance, plain.variance );
}

TEST_F( TestUSSolveSimNormal, ReusesAFloatCacheExactly )
{
   // A cache in float mode makes the solver round its simulations (with no
   //  "SimFloat=on" in the debug text):  a hit gives the variance of a miss
   const QStringList saved = US_Settings::debug_text_user();
   US_Settings::set_debug_text( QStringList() );
   const QVector<US_Solute> solutes = { US_Solute( 2.4e-13, 1.3 ), US_Solute( 4.6e-13, 1.55 ) };
   US_SimCache              cache( 1024LL * 1024 * 1024, true );
   US_SolveSim::Simulation  first, second;
   first.solutes = second.solutes = solutes;

   US_SolveSim solvesim( dsets, 1, false );
   solvesim.set_sim_cache( &cache );
   const bool firstok  = solvesim.calc_variance_normal( 0, 1, first );
   const bool secondok = solvesim.calc_variance_normal( 0, 1, second );
   US_Settings::set_debug_text( saved );

   ASSERT_TRUE( firstok );
   ASSERT_TRUE( secondok );
   EXPECT_EQ( cache.stats().hits, 2 );
   EXPECT_EQ( second.variance, first.variance );
}

TEST_F( TestUSSolveSimNormal, FloatAndDoubleFormsGiveTheSameVariance )
{
   // "SimFloat=on":  float-form simulations (a float cache, or misses) and
   //  double-form ones of the same rounded values (hits of a double cache)
   //  give bitwise the same variance and concentrations
   const QStringList saved = US_Settings::debug_text_user();
   US_Settings::set_debug_text( QStringList() << "SimFloat=on" );
   const QVector<US_Solute> solutes = { US_Solute( 2.4e-13, 1.3 ), US_Solute( 4.6e-13, 1.55 ) };
   US_SimCache              fcache( 1024LL * 1024 * 1024, true );
   US_SimCache              dcache( 1024LL * 1024 * 1024, false );
   US_SolveSim::Simulation  plain, floats, dmiss, dhit;
   plain.solutes = floats.solutes = dmiss.solutes = dhit.solutes = solutes;

   US_SolveSim nocache( dsets, 1, false );
   US_SolveSim fsolve( dsets, 1, false );
   fsolve.set_sim_cache( &fcache );
   US_SolveSim dsolve( dsets, 1, false );
   dsolve.set_sim_cache( &dcache );
   const bool ok = nocache.calc_variance_normal( 0, 1, plain ) && fsolve.calc_variance_normal( 0, 1, floats ) &&
                   dsolve.calc_variance_normal( 0, 1, dmiss ) && dsolve.calc_variance_normal( 0, 1, dhit );
   US_Settings::set_debug_text( saved );

   ASSERT_TRUE( ok );
   EXPECT_EQ( dcache.stats().hits, 2 );
   for ( const US_SolveSim::Simulation* sim : { &floats, &dmiss, &dhit } )
   {
      EXPECT_EQ( sim->variance, plain.variance );
      ASSERT_EQ( sim->solutes.size(), plain.solutes.size() );
      for ( int cc = 0; cc < plain.solutes.size(); cc++ )
      {
         EXPECT_EQ( sim->solutes[cc].c, plain.solutes[cc].c ) << cc;
      }
   }
}

TEST_F( TestUSSolveSimNormal, ZeroDataGiveNoSolutes )
{
   for ( US_DataIO::Scan& scan : dset.run_data.scanData )
   {
      scan.rvalues.fill( 0.0 );
   }
   US_SolveSim::Simulation sim;
   sim.solutes << US_Solute( 2.4e-13, 1.3 ) << US_Solute( 4.6e-13, 1.55 );
   US_SolveSim solvesim( dsets, 1, false );
   ASSERT_TRUE( solvesim.calc_variance_normal( 0, 1, sim ) );
   EXPECT_EQ( sim.solutes.size(), 0 );
   EXPECT_EQ( sim.variance, 0.0 );
}

TEST_F( TestUSSolveSimNormal, RefusesWhatItDoesNotHandle )
{
   const QVector<US_Solute> solutes = { US_Solute( 2.4e-13, 1.3 ), US_Solute( 4.6e-13, 1.55 ) };
   US_SolveSim              solvesim( dsets, 1, false );

   auto                     refused = [&]( US_SolveSim::Simulation sim )
   {
      const double variance = sim.variance;
      const int    nsols    = sim.solutes.size();
      EXPECT_FALSE( solvesim.calc_variance_normal( 0, 1, sim ) );
      EXPECT_EQ( sim.variance, variance );
      EXPECT_EQ( sim.solutes.size(), nsols );
   };

   US_SolveSim::Simulation plain;
   plain.solutes = solutes;

   { // TI and RI noise
      US_SolveSim::Simulation sim = plain;
      sim.noisflag                = 3;
      refused( sim );
   }
   { // Tikhonov regularization
      US_SolveSim::Simulation sim = plain;
      sim.alpha                   = 0.5;
      refused( sim );
   }
   { // No solutes
      refused( US_SolveSim::Simulation() );
   }
   { // Nearly dependent columns
      US_SolveSim::Simulation sim = plain;
      sim.solutes << solutes[0];
      refused( sim );
   }
   { // Data at or above the OD limit
      const double odlimit  = dset.run_data.ODlimit;
      dset.run_data.ODlimit = 0.1;
      refused( plain );
      dset.run_data.ODlimit = odlimit;
   }
   { // Non-standard solute type
      dset.solute_type = 1;
      refused( plain );
      dset.solute_type = 0;
   }
   { // Finite-volume mesh (buffer density/viscosity/gradients)
      dset.simparams.meshType = US_SimulationParameters::ASTFVM;
      refused( plain );
      dset.simparams.meshType = US_SimulationParameters::ASTFEM;
   }
}

// ============================================================================
// Scale-invariant raw RMS and noise-cancellable solute cutoffs
// ============================================================================

namespace
{
struct DebugTextGuard
{
      QStringList saved;
      DebugTextGuard() : saved( US_Settings::debug_text_user() )
      {
      }
      ~DebugTextGuard()
      {
         US_Settings::set_debug_text( saved );
      }
};
} // namespace

TEST( TestUSSolveSimCutoffsParse, ParsesDefaultsOverridesAndPrecedence )
{
   { // Built-in defaults
      const US_SolveSim::Cutoffs c = US_SolveSim::read_cutoffs( QStringList() );
      EXPECT_FALSE( c.use_legacy_norm );
      EXPECT_DOUBLE_EQ( c.rms_cut, US_SolveSim::DEFAULT_RMS_CUTOFF );
      EXPECT_DOUBLE_EQ( c.norm_cut, 1.0 );
      EXPECT_DOUBLE_EQ( c.noise_cancel_cut, US_SolveSim::DEFAULT_NOISE_CANCEL_CUTOFF );
   }

   { // rmsCutoff numeric and disable forms (case-insensitive)
      const US_SolveSim::Cutoffs c1 = US_SolveSim::read_cutoffs( QStringList{ "rmscutoff=0.012" } );
      EXPECT_FALSE( c1.use_legacy_norm );
      EXPECT_DOUBLE_EQ( c1.rms_cut, 0.012 );

      for ( const QString& off_val : { "0", "off", "OFF", "false", "no" } )
      {
         const US_SolveSim::Cutoffs c = US_SolveSim::read_cutoffs( QStringList{ "rmsCutoff=" + off_val } );
         EXPECT_FALSE( c.use_legacy_norm );
         EXPECT_DOUBLE_EQ( c.rms_cut, 0.0 );
      }
   }

   { // Legacy normCutoff and precedence with rmsCutoff
      const US_SolveSim::Cutoffs c_norm_first = US_SolveSim::read_cutoffs( QStringList{ "normCutoff=0.75", "rmsCutoff=0.01" } );
      EXPECT_TRUE( c_norm_first.use_legacy_norm );
      EXPECT_DOUBLE_EQ( c_norm_first.norm_cut, 0.75 );

      const US_SolveSim::Cutoffs c_rms_first = US_SolveSim::read_cutoffs( QStringList{ "rmsCutoff=0.01", "normCutoff=0.75" } );
      EXPECT_FALSE( c_rms_first.use_legacy_norm );
      EXPECT_DOUBLE_EQ( c_rms_first.rms_cut, 0.01 );

      // Removed entries ('-...') are skipped
      const US_SolveSim::Cutoffs c_removed = US_SolveSim::read_cutoffs( QStringList{ "-rmsCutoff", "normCutoff=0.4" } );
      EXPECT_TRUE( c_removed.use_legacy_norm );
      EXPECT_DOUBLE_EQ( c_removed.norm_cut, 0.4 );
   }

   { // noiseCancelCutoff numeric, disable forms, and invalid fallbacks
      const US_SolveSim::Cutoffs c1 = US_SolveSim::read_cutoffs( QStringList{ "noisecancelcutoff 99.5" } );
      EXPECT_DOUBLE_EQ( c1.noise_cancel_cut, 99.5 );

      for ( const QString& dis : { "100", "125", "off", "false", "no" } )
      {
         const US_SolveSim::Cutoffs c = US_SolveSim::read_cutoffs( QStringList{ "noiseCancelCutoff=" + dis } );
         EXPECT_DOUBLE_EQ( c.noise_cancel_cut, 100.0 );
      }

      // Invalid values are ignored and fall back to the next valid entry or default
      const US_SolveSim::Cutoffs c_inv = US_SolveSim::read_cutoffs( QStringList{ "rmsCutoff=-0.1",
                                                                                 "rmsCutoff=on",
                                                                                 "normCutoff=off",
                                                                                 "normCutoff=-2",
                                                                                 "noiseCancelCutoff=0",
                                                                                 "noiseCancelCutoff=-5",
                                                                                 "noiseCancelCutoff=abc",
                                                                                 "rmsCutoff=0.02",
                                                                                 "noiseCancelCutoff=98.0" } );
      EXPECT_FALSE( c_inv.use_legacy_norm );
      EXPECT_DOUBLE_EQ( c_inv.rms_cut, 0.02 );
      EXPECT_DOUBLE_EQ( c_inv.noise_cancel_cut, 98.0 );

      const US_SolveSim::Cutoffs c_inv_def = US_SolveSim::read_cutoffs(
         QStringList{ "rmsCutoff=nan", "normCutoff=inf", "noiseCancelCutoff=-1", "noiseCancelCutoff=0" } );
      EXPECT_FALSE( c_inv_def.use_legacy_norm );
      EXPECT_DOUBLE_EQ( c_inv_def.rms_cut, US_SolveSim::DEFAULT_RMS_CUTOFF );
      EXPECT_DOUBLE_EQ( c_inv_def.noise_cancel_cut, US_SolveSim::DEFAULT_NOISE_CANCEL_CUTOFF );
   }
}

TEST( TestUSSolveSimCutoffsParse, ColumnCancelPercentPrecisionAndMultiDataset )
{
   // Construct a column with 99.995% TI-cancellable energy (tiny boundary signal + large TI baseline)
   const int       ns = 10;
   const int       np = 20;
   QVector<double> col( ns * np );
   const double    eps = std::sqrt( 5.0e-5 ); // ||P_perp a||^2 / ||a||^2 ~ 5e-5 -> 99.995%
   for ( int ss = 0; ss < ns; ss++ )
   {
      const double sign = ( ss % 2 == 0 ) ? 1.0 : -1.0;
      for ( int rr = 0; rr < np; rr++ )
      {
         col[ss * np + rr] = 100.0 + sign * 100.0 * eps;
      }
   }

   const QVector<int> nscans  = { ns };
   const QVector<int> npoints = { np };
   EXPECT_DOUBLE_EQ( US_SolveSim::column_cancel_percent( col.constData(), nscans, npoints, 0 ), 0.0 );
   const double pct_ti = US_SolveSim::column_cancel_percent( col.constData(), nscans, npoints, 1 );
   EXPECT_NEAR( pct_ti, 99.995, 1.0e-3 );

   // Two datasets with different geometries: each projected independently
   QVector<double> col2 = col;
   const int       ns2  = 8;
   const int       np2  = 12;
   for ( int ss = 0; ss < ns2; ss++ )
   {
      for ( int rr = 0; rr < np2; rr++ )
      {
         col2 << ( 10.0 + 2.0 * ss ); // Pure RI signal on dataset 2
      }
   }
   EXPECT_NEAR( US_SolveSim::column_cancel_percent( col2.constData(), { ns, ns2 }, { np, np2 }, 2 ),
                US_SolveSim::column_cancel_percent( col2.constData(), { ns, ns2 }, { np, np2 }, 2 ),
                1.0e-12 );
   // Pure RI + pure TI across both datasets -> 100% when noisflag == 3
   QVector<double> pure_noise;
   for ( int ss = 0; ss < ns; ss++ )
   {
      for ( int rr = 0; rr < np; rr++ )
      {
         pure_noise << ( 0.3 * ss + 0.7 * rr );
      }
   }
   for ( int ss = 0; ss < ns2; ss++ )
   {
      for ( int rr = 0; rr < np2; rr++ )
      {
         pure_noise << ( 0.5 * ss - 0.2 * rr );
      }
   }
   EXPECT_NEAR( US_SolveSim::column_cancel_percent( pure_noise.constData(), { ns, ns2 }, { np, np2 }, 3 ), 100.0, 1.0e-12 );
}

TEST_F( TestUSSolveSimCalcResiduals, RawRmsCutoffIsScaleInvariantAcrossN )
{
   DebugTextGuard          guard;

   // A solute with moderate signal (20 S pellets fast enough that most scans are low,
   // or use rmsCutoff=0.05 vs normCutoff=1.0 on a standard solute). Here 15 S with
   // 2h delay=20m has small but non-zero RMS (~0.1-0.2); test both N=612 and N=2448.
   US_SolveSim::Simulation input;
   input.solutes << US_Solute( 2.5e-13, 1.4 ) << US_Solute( 15.0e-13, 1.2 );
   const QVector<double> amatrix = basis( input );
   ASSERT_EQ( amatrix.size(), 2 * NTOTAL );

   // Measure raw RMS of the 15 S column on N = 612
   double sum2 = 0.0;
   for ( int ii = 0; ii < NTOTAL; ii++ )
   {
      sum2 += amatrix[NTOTAL + ii] * amatrix[NTOTAL + ii];
   }
   const double rms_small = std::sqrt( sum2 / (double) NTOTAL );
   ASSERT_GT( rms_small, 0.01 );

   // Pick an RMS threshold just below rms_small (both grids keep it), and one just above (both drop it).
   // Also build a 4x larger grid (24 scans x 102 points, N = 2448) over the same radius/time span.
   US_SolveSim::DataSet dset_big = dset;
   const int            ns_big   = 24;
   const int            np_big   = 102;
   const int            nt_big   = ns_big * np_big;
   dset_big.run_data.xvalues.clear();
   for ( int rr = 0; rr < np_big; rr++ )
   {
      dset_big.run_data.xvalues << 6.0 + rr * ( 1.0 / ( np_big - 1 ) );
   }
   dset_big.run_data.scanData.clear();
   const double t0 = dset.run_data.scanData.first().seconds;
   const double t1 = dset.run_data.scanData.last().seconds;
   for ( int ss = 0; ss < ns_big; ss++ )
   {
      US_DataIO::Scan sc = dset.run_data.scanData.first();
      sc.seconds         = t0 + ( t1 - t0 ) * ss / (double) ( ns_big - 1 );
      sc.omega2t         = US_AstfemMath::calc_omega2t( 0.0, 0.0, 0.0, 50000, 400, sc.seconds );
      sc.delta_r         = 1.0 / ( np_big - 1 );
      sc.rvalues.fill( 0.0, np_big );
      dset_big.run_data.scanData << sc;
   }

   QList<US_SolveSim::DataSet*> big_dsets;
   big_dsets << &dset_big;
   US_SolveSim::Simulation big_in;
   big_in.solutes = input.solutes;
   QVector<double> big_a, big_b;
   {
      US_SolveSim ss_big( big_dsets, 1, false );
      US_Settings::set_debug_text( QStringList{ "rmsCutoff=off" } );
      ss_big.calc_residuals( 0, 1, big_in, false, &big_a, &big_b );
   }
   ASSERT_EQ( big_a.size(), 2 * nt_big );
   double sum2_big = 0.0;
   for ( int ii = 0; ii < nt_big; ii++ )
   {
      sum2_big += big_a[nt_big + ii] * big_a[nt_big + ii];
   }
   const double rms_big = std::sqrt( sum2_big / (double) nt_big );
   EXPECT_NEAR( rms_big, rms_small, 0.05 * rms_small );

   // Under rmsCutoff halfway between 0 and rms_small (or above rms_small), both N=612 and N=2448 agree!
   const double rms_mid_keep = 0.5 * qMin( rms_small, rms_big );
   const double rms_mid_drop = 1.5 * qMax( rms_small, rms_big );
   for ( int keep_flag : { 1, 0 } )
   {
      const double thresh = keep_flag ? rms_mid_keep : rms_mid_drop;
      US_Settings::set_debug_text( QStringList{ QString( "rmsCutoff=%1" ).arg( thresh, 0, 'g', 12 ) } );

      US_SolveSim::Simulation s1 = input;
      QVector<double>         a1, b1;
      US_SolveSim             ss1( dsets, 1, false );
      ss1.calc_residuals( 0, 1, s1, false, &a1, &b1 );
      EXPECT_EQ( a1.size() / NTOTAL, keep_flag ? 2 : 1 );

      US_SolveSim::Simulation s2 = input;
      QVector<double>         a2, b2;
      US_SolveSim             ss2( big_dsets, 1, false );
      ss2.calc_residuals( 0, 1, s2, false, &a2, &b2 );
      EXPECT_EQ( a2.size() / nt_big, keep_flag ? 2 : 1 );
   }

   // By contrast, legacy normCutoff placed between sqrt(sum2) and sqrt(sum2_big) depends on N
   const double l2_small = std::sqrt( sum2 );
   const double l2_big   = std::sqrt( sum2_big );
   ASSERT_LT( l2_small * 1.5, l2_big );
   const double l2_mid = 0.5 * ( l2_small + l2_big );
   US_Settings::set_debug_text( QStringList{ QString( "normCutoff=%1" ).arg( l2_mid, 0, 'g', 12 ) } );

   US_SolveSim::Simulation ln1 = input;
   QVector<double>         la1, lb1;
   US_SolveSim             lss1( dsets, 1, false );
   lss1.calc_residuals( 0, 1, ln1, false, &la1, &lb1 );
   EXPECT_EQ( la1.size() / NTOTAL, 1 ); // Small N dropped

   US_SolveSim::Simulation ln2 = input;
   QVector<double>         la2, lb2;
   US_SolveSim             lss2( big_dsets, 1, false );
   lss2.calc_residuals( 0, 1, ln2, false, &la2, &lb2 );
   EXPECT_EQ( la2.size() / nt_big, 2 ); // Large N kept
}

TEST_F( TestUSSolveSimCalcResiduals, NoiseCancelCutoffAndAllCutSafety )
{
   DebugTextGuard          guard;

   // A very slow solute (0.02 S) barely sediments over 2h -> > 99.99% of its signal is TI-cancellable,
   // while a normal solute (4.0 S) is well below 99.99% cancellation.
   const US_Solute         slow_sol( 0.02e-13, 1.0 );
   const US_Solute         norm_sol( 4.0e-13, 1.4 );
   US_SolveSim::Simulation input;
   input.solutes << slow_sol << norm_sol;

   US_Settings::set_debug_text( QStringList{ "noiseCancelCutoff=off" } );
   const QVector<double> amatrix = basis( input );
   ASSERT_EQ( amatrix.size(), 2 * NTOTAL );

   const double cancel_slow_ti   = US_SolveSim::column_cancel_percent( amatrix.constData(), { NSCANS }, { NPOINTS }, 1 );
   const double cancel_slow_tiri = US_SolveSim::column_cancel_percent( amatrix.constData(), { NSCANS }, { NPOINTS }, 3 );
   const double cancel_norm_tiri = US_SolveSim::column_cancel_percent( amatrix.constData() + NTOTAL, { NSCANS }, { NPOINTS }, 3 );
   ASSERT_GT( cancel_slow_ti, 99.99 );
   ASSERT_GT( cancel_slow_tiri, 99.99 );
   ASSERT_LT( cancel_norm_tiri, 99.0 );

   // Put data matching norm_sol + TI/RI noise
   QVector<double> tinoi, rinoi;
   makeNoise( tinoi, rinoi );
   setData( amatrix, QVector<double>{ 0.0, 0.6 }, tinoi, rinoi );

   // 1. noisflag == 0: slow_sol is NOT dropped by noiseCancelCutoff (unit simulation stays intact)
   US_Settings::set_debug_text( QStringList() );
   {
      US_SolveSim::Simulation s0 = input;
      QVector<double>         a0, b0;
      US_SolveSim             ss0( dsets, 1, false );
      ss0.calc_residuals( 0, 1, s0, false, &a0, &b0 );
      EXPECT_EQ( a0.size() / NTOTAL, 2 );
   }

   // 2. noisflag == 1 (TI) and 3 (TI+RI), default cutoffs: slow_sol is dropped, norm_sol kept!
   //    Check with double NNLS, SimFloatNNLS=on, and Tikhonov regularization (alpha > 0).
   for ( int nflag : { 1, 3 } )
   {
      for ( bool flt : { false, true } )
      {
         for ( double alpha : { 0.0, 0.01 } )
         {
            SCOPED_TRACE( QString( "nflag %1 flt %2 alpha %3" ).arg( nflag ).arg( flt ).arg( alpha ).toStdString() );
            US_Settings::set_debug_text( flt ? QStringList{ "SimFloatNNLS=on" } : QStringList() );

            US_SolveSim::Simulation sim_cut = fit( input, nflag, alpha );
            // Reference fit with only norm_sol
            US_SolveSim::Simulation only_norm;
            only_norm.solutes << norm_sol;
            US_SolveSim::Simulation sim_ref = fit( only_norm, nflag, alpha );

            ASSERT_EQ( sim_cut.solutes.size(), 1 );
            EXPECT_EQ( sim_cut.solutes[0].s, norm_sol.s );
            EXPECT_NEAR( sim_cut.solutes[0].c, sim_ref.solutes[0].c, 1.0e-7 );
            EXPECT_NEAR( sim_cut.variance, sim_ref.variance, 1.0e-14 );
         }
      }
   }

   // 3. Global multi-dataset fit (2 datasets): slow_sol is still dropped under noisflag=3
   {
      US_Settings::set_debug_text( QStringList() );
      US_SolveSim::DataSet dset2 = dset;
      dsets << &dset2;
      US_SolveSim::Simulation sim_g = input;
      sim_g.noisflag                = 3;
      US_SolveSim ss_g( dsets, 1, false );
      ss_g.calc_residuals( 0, 2, sim_g );
      dsets.removeLast();

      ASSERT_EQ( sim_g.solutes.size(), 1 );
      EXPECT_EQ( sim_g.solutes[0].s, norm_sol.s );
      EXPECT_NEAR( sim_g.solutes[0].c, 0.6, 1.0e-6 );
   }

   // 4. All-solutes-cut safety (nsolutes == 0): stale input concentrations must be cleared to 0,
   //    noise vectors still fitted from data, and ASave/BSave safe.
   {
      US_SolveSim::Simulation all_cut;
      all_cut.solutes << US_Solute( slow_sol.s, slow_sol.k, 0.42, 0.72 )
                      << US_Solute( 100.0e-13, 1.2, 0.33, 0.72 ); // slow cut by noise, 100 S pelleted

      for ( int nflag : { 0, 1, 3 } )
      {
         US_Settings::set_debug_text( nflag == 0 ? QStringList{ "rmsCutoff=10.0" } : QStringList{ "noiseCancelCutoff=50.0" } );
         US_SolveSim::Simulation s = all_cut;
         s.noisflag                = nflag;
         US_SolveSim     ss( dsets, 1, false );
         QVector<double> asv, bsv;
         ss.calc_residuals( 0, 1, s, true, ( nflag == 0 ) ? &asv : nullptr, ( nflag == 0 ) ? &bsv : nullptr );

         ASSERT_EQ( s.solutes.size(), 1 );
         EXPECT_DOUBLE_EQ( s.solutes[0].c, 0.0 );
         EXPECT_DOUBLE_EQ( s.xnormsq, 0.0 );
         EXPECT_TRUE( std::isfinite( s.variance ) );
         EXPECT_GT( s.variance, 0.0 );
         if ( nflag & 1 )
         {
            EXPECT_EQ( s.ti_noise.size(), NPOINTS );
         }
         if ( nflag & 2 )
         {
            EXPECT_EQ( s.ri_noise.size(), NSCANS );
         }
         if ( nflag == 0 )
         {
            EXPECT_TRUE( asv.isEmpty() );
            EXPECT_EQ( bsv.size(), NTOTAL );
         }
      }
   }
}

TEST_F( TestUSSolveSimNormal, CutoffsMatchQrUnderRmsAndLegacyNorm )
{
   DebugTextGuard          guard;

   const US_Solute         s1( 2.4e-13, 1.3 );
   const US_Solute         s2( 15.0e-13, 1.2 );
   US_SolveSim::Simulation probe;
   probe.solutes << s2;
   const QVector<double> col2 = basis( probe );
   ASSERT_EQ( col2.size(), NTOTAL );
   double sum2 = 0.0;
   for ( double v : col2 )
   {
      sum2 += v * v;
   }
   const double rms2 = std::sqrt( sum2 / (double) NTOTAL );
   const double l2   = std::sqrt( sum2 );

   for ( const QString& dbg : { QString( "rmsCutoff=%1" ).arg( rms2 * 1.1, 0, 'g', 12 ),
                                QString( "rmsCutoff=%1" ).arg( rms2 * 0.9, 0, 'g', 12 ),
                                QStringLiteral( "rmsCutoff=off" ),
                                QString( "normCutoff=%1" ).arg( l2 * 1.1, 0, 'g', 12 ),
                                QString( "normCutoff=%1" ).arg( l2 * 0.9, 0, 'g', 12 ) } )
   {
      SCOPED_TRACE( dbg.toStdString() );
      US_Settings::set_debug_text( QStringList{ dbg } );
      expectSameAsQr( { s1, s2 } );
   }
}
