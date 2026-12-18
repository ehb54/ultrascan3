//! \file test_us_math_bf.cpp
// test_us_math_bf.cpp - Unit tests for the band-forming gradient (US_Math_BF)
#include "qt_test_base.h"
#include "us_buffer.h"
#include "us_constants.h"
#include "us_dataIO.h"
#include "us_math2.h"
#include "us_math_bf.h"
#include "us_simparms.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <thread>
#include <vector>

namespace
{
// H2O overlaid on a D2O buffer, as in Dobler et al. (2026): the overlay
//  component lowers density and viscosity by 1.93e-3 g/mL and 4.5e-3 cP per M
const double             BASE_DENS = 1.00599 + 1.93e-3 * 55.51;
const double             BASE_VISC = 1.01960 + 4.50e-3 * 55.51;

QList<US_CosedComponent> components()
{
   US_CosedComponent h2o;
   h2o.name          = "H2O";
   h2o.conc          = 55.51;
   h2o.overlaying    = true;
   h2o.s_coeff       = 0.0;
   h2o.d_coeff       = 1.8e-5;
   h2o.vbar          = 1.0;
   h2o.dens_coeff[0] = BASE_DENS;
   h2o.visc_coeff[0] = BASE_VISC;
   h2o.dens_coeff[2] = -1.93e-3;
   h2o.visc_coeff[2] = -4.50e-3;

   US_CosedComponent base;
   base.name          = "D2O buffer";
   base.conc          = 1.0;
   base.overlaying    = false;
   base.s_coeff       = 0.0;
   base.d_coeff       = 0.0;
   base.vbar          = 1.0;
   base.dens_coeff[0] = BASE_DENS;
   base.visc_coeff[0] = BASE_VISC;

   return QList<US_CosedComponent>() << h2o << base;
}

// Geometry of the simulated band-forming experiment of Dobler et al. (2026)
const double                      MENISCUS = 6.1;
const double                      BOTTOM   = 7.2;
const double                      VOLUME   = 0.015; // mL
const double                      PATHLEN  = 1.2;
const double                      ANGLE    = 2.5;

US_Math_BF::Band_Forming_Gradient makeGradient( double meniscus = MENISCUS )
{
   QList<US_CosedComponent>          comps = components();
   US_Math_BF::Band_Forming_Gradient bfg( meniscus, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   bfg.get_eigenvalues();
   return bfg;
}

// Three scans at 20 C and 50 krpm up to last_time
void makeRun( double meniscus, double last_time, US_SimulationParameters& sp, US_DataIO::RawData& raw )
{
   sp.meniscus          = meniscus;
   sp.bottom            = BOTTOM;
   sp.band_forming      = true;
   sp.band_volume       = VOLUME;
   sp.cp_pathlen        = PATHLEN;
   sp.cp_angle          = ANGLE;
   sp.meshType          = US_SimulationParameters::ASTFVM;
   sp.radial_resolution = 0.001;
   sp.temperature       = 20.0;
   for ( int ii = 0; ii < 11; ii++ )
   {
      raw.xvalues << meniscus + ii * ( BOTTOM - meniscus ) / 10.0;
   }
   for ( int ss = 0; ss < 3; ss++ )
   {
      US_DataIO::Scan scan;
      scan.seconds     = last_time * ( ss + 1 ) / 3.0;
      scan.temperature = 20.0;
      scan.rpm         = 50000.0;
      scan.omega2t     = scan.seconds * pow( 50000.0 * M_PI / 30.0, 2 );
      scan.rvalues.fill( 0.0, raw.xvalues.size() );
      raw.scanData << scan;
   }
}
} // namespace

class TestUSMathBF : public QtTestBase
{
};

// Two components with equal values are equal (the coefficient arrays were
//  compared by address, so no two distinct lists were ever equal)
TEST_F( TestUSMathBF, CosedComponentEqualityComparesCoefficients )
{
   QList<US_CosedComponent> aa = components();
   QList<US_CosedComponent> bb = components();
   EXPECT_TRUE( aa == bb );

   bb[0].dens_coeff[2] += 1.0e-6;
   EXPECT_FALSE( aa == bb );
}

// The expansion against values from an independent evaluation with SciPy's
//  Bessel functions and Brent roots of the eigenvalue condition
TEST_F( TestUSMathBF, ConcentrationMatchesReferenceExpansion )
{
   US_Math_BF::Band_Forming_Gradient bfg = makeGradient();
   EXPECT_EQ( bfg.eigenvalues.size(), 1750 );

   const double ref[][3] = { { 6.12, 60.0, 35.588366118956 },
                             { 6.15, 600.0, 12.951930274109 },
                             { 6.4, 3000.0, 3.998079677886 },
                             { 7.0, 20000.0, 1.981818901746 } };
   for ( const auto& rr : ref )
   {
      double dens, visc, conc;
      ASSERT_TRUE( bfg.calc_dens_visc( rr[0], rr[1], 293.15, dens, visc, conc ) );
      EXPECT_NEAR( conc, rr[2], 1.0e-8 ) << "x " << rr[0] << " t " << rr[1];
      EXPECT_NEAR( dens, BASE_DENS - 1.93e-3 * conc, 1.0e-12 );
      EXPECT_NEAR( visc, BASE_VISC - 4.50e-3 * conc, 1.0e-12 );
   }
}

// The scalar and the array interface share one cache: whichever runs first,
//  both give the same density and viscosity
TEST_F( TestUSMathBF, ScalarAndArrayInterfacesAgreeInAnyOrder )
{
   US_Math_BF::Band_Forming_Gradient bfg = makeGradient();
   const double                      tt  = 600.0;
   const double                      TT  = 293.15;

   const double                      x1 = 6.1234;
   double                            d1, v1, c1;
   bfg.calc_dens_visc( x1, tt, TT, d1, v1, c1 );
   double dd1[1] = { BASE_DENS };
   double vv1[1] = { BASE_VISC };
   bfg.calc_dens_visc( 1, &x1, tt, TT, dd1, vv1 );
   EXPECT_DOUBLE_EQ( dd1[0], d1 );
   EXPECT_DOUBLE_EQ( vv1[0], v1 );

   const double x2     = 6.1500;
   double       dd2[1] = { BASE_DENS };
   double       vv2[1] = { BASE_VISC };
   bfg.calc_dens_visc( 1, &x2, tt, TT, dd2, vv2 );
   double d2, v2, c2;
   bfg.calc_dens_visc( x2, tt, TT, d2, v2, c2 );
   EXPECT_DOUBLE_EQ( dd2[0], d2 );
   EXPECT_DOUBLE_EQ( vv2[0], v2 );
   // The overlay has reached x2 by now
   EXPECT_LT( d2, BASE_DENS - 1.0e-3 );
}

// Radii closer than the old cache keys' bins get their own values
TEST_F( TestUSMathBF, NearbyRadiiAreNotMerged )
{
   US_Math_BF::Band_Forming_Gradient bfg = makeGradient();
   double                            da, va, ca;
   double                            db, vb, cb;
   bfg.calc_dens_visc( 6.15000, 30.0, 293.15, da, va, ca );
   bfg.calc_dens_visc( 6.15005, 30.0, 293.15, db, vb, cb );
   EXPECT_NE( ca, cb );
}

// is_suitable() accepts the geometry the gradient was made for, as long as
//  its table reaches the time asked for, and nothing else
TEST_F( TestUSMathBF, IsSuitableChecksGeometryAndTime )
{
   US_Math_BF::Band_Forming_Gradient bfg   = makeGradient();
   QList<US_CosedComponent>          comps = components();
   EXPECT_FALSE( bfg.is_suitable( MENISCUS, BOTTOM, VOLUME, PATHLEN, ANGLE, comps, 1000 ) ) << "no table yet";

   US_SimulationParameters sp;
   US_DataIO::RawData      raw;
   makeRun( MENISCUS, 1500.0, sp, raw );
   bfg.calculate_gradient( sp, &raw );
   ASSERT_GT( bfg.dens_bfg_data.scanCount(), 0 );

   EXPECT_TRUE( bfg.is_suitable( MENISCUS, BOTTOM, VOLUME, PATHLEN, ANGLE, comps, 1500 ) );
   EXPECT_FALSE( bfg.is_suitable( MENISCUS, BOTTOM, VOLUME, PATHLEN, ANGLE, comps, 100000 ) ) << "table too short";
   EXPECT_FALSE( bfg.is_suitable( MENISCUS + 0.003, BOTTOM, VOLUME, PATHLEN, ANGLE, comps, 1500 ) )
      << "meniscus of another fit point";
   EXPECT_FALSE( bfg.is_suitable( MENISCUS, BOTTOM - 0.003, VOLUME, PATHLEN, ANGLE, comps, 1500 ) );
   EXPECT_FALSE( bfg.is_suitable( MENISCUS, BOTTOM, VOLUME + 0.001, PATHLEN, ANGLE, comps, 1500 ) );
   EXPECT_FALSE( bfg.is_suitable( MENISCUS, BOTTOM, VOLUME, PATHLEN, ANGLE + 0.05, comps, 1500 ) );

   QList<US_CosedComponent> other = components();
   other[0].d_coeff               = 2.0e-5;
   EXPECT_FALSE( bfg.is_suitable( MENISCUS, BOTTOM, VOLUME, PATHLEN, ANGLE, other, 1500 ) );
}

// The overlay's amount of H2O stays in the sector at all times
TEST_F( TestUSMathBF, OverlayMassIsConserved )
{
   US_Math_BF::Band_Forming_Gradient bfg   = makeGradient();
   const int                         nn    = 4001;
   const double                      dr    = ( BOTTOM - MENISCUS ) / ( nn - 1 );
   const double                      theta = ANGLE * M_PI / 180.0;
   for ( double tt : { 2.0, 100.0, 1000.0, 10000.0 } )
   {
      double mass = 0.0;
      for ( int ii = 0; ii < nn; ii++ )
      {
         const double rr = MENISCUS + ii * dr;
         double       dens, visc, conc;
         bfg.calc_dens_visc( rr, tt, 293.15, dens, visc, conc );
         mass += ( ii == 0 || ii == nn - 1 ? 0.5 : 1.0 ) * conc * rr * dr;
      }
      mass *= theta * PATHLEN; // mmol, with mL and mol/L
      EXPECT_NEAR( mass / ( 55.51 * VOLUME ), 1.0, 2.0e-4 ) << "t " << tt;
   }
}

// Every point of the gradient table equals the direct evaluation, also ahead
//  of the H2O front (an early stop there froze density and viscosity)
TEST_F( TestUSMathBF, TableEqualsDirectEvaluationEverywhere )
{
   US_Math_BF::Band_Forming_Gradient bfg = makeGradient();
   US_SimulationParameters           sp;
   US_DataIO::RawData                raw;
   makeRun( MENISCUS, 1500.0, sp, raw );
   bfg.calculate_gradient( sp, &raw );
   ASSERT_GT( bfg.dens_bfg_data.scanCount(), 10 );

   US_Math_BF::Band_Forming_Gradient direct    = makeGradient();
   double                            max_ddens = 0.0;
   double                            max_dvisc = 0.0;
   for ( int ss = 1; ss < bfg.dens_bfg_data.scanCount(); ss += 7 )
   {
      const US_DataIO::Scan& dscan = bfg.dens_bfg_data.scanData[ss];
      for ( int ii = 0; ii < bfg.dens_bfg_data.pointCount(); ii += 3 )
      {
         double dens, visc, conc;
         direct.calc_dens_visc( bfg.dens_bfg_data.xvalues[ii], dscan.seconds, dscan.temperature, dens, visc, conc );
         max_ddens = qMax( max_ddens, fabs( dscan.rvalues[ii] - dens ) );
         max_dvisc = qMax( max_dvisc, fabs( bfg.visc_bfg_data.scanData[ss].rvalues[ii] - visc ) );
      }
   }
   EXPECT_LT( max_ddens, 1.0e-12 );
   EXPECT_LT( max_dvisc, 1.0e-12 );
}

// One gradient, and a copy sharing its tables, used by several threads at
//  once: every thread gets exactly the single-thread values (the caches are
//  per thread, and the shared tables are only read)
TEST_F( TestUSMathBF, SharedGradientGivesTheSameValuesInThreads )
{
   US_Math_BF::Band_Forming_Gradient bfg = makeGradient();
   US_SimulationParameters           sp;
   US_DataIO::RawData                raw;
   makeRun( MENISCUS, 1500.0, sp, raw );
   bfg.calculate_gradient( sp, &raw );
   US_Math_BF::Band_Forming_Gradient      copy( bfg ); // shares the table arrays

   // Points and times off the table grid, and the table interpolation
   const int                              npts = 400;
   std::vector<double>                    xs( npts );
   std::vector<double>                    ts( npts );
   std::mt19937                           gen( 7 );
   std::uniform_real_distribution<double> ux( MENISCUS, BOTTOM );
   std::uniform_real_distribution<double> ut( 1.0, 1500.0 );
   for ( int ii = 0; ii < npts; ii++ )
   {
      xs[ii] = ux( gen );
      ts[ii] = ut( gen );
   }
   std::sort( xs.begin(), xs.end() );

   // Everything one thread computes, in one vector
   auto work = [&]( US_Math_BF::Band_Forming_Gradient* gg, int rounds )
   {
      std::vector<double> out;
      for ( int rr = 0; rr < rounds; rr++ )
      {
         for ( int ii = 0; ii < npts; ii += 4 )
         {
            double dens, visc, conc;
            gg->calc_dens_visc( xs[ii], ts[ii], 293.15, dens, visc, conc );
            out.push_back( dens );
            out.push_back( visc );
            double dd[1] = { BASE_DENS };
            double vv[1] = { BASE_VISC };
            gg->calc_dens_visc( 1, &xs[ii], ts[ii], 293.15, dd, vv );
            out.push_back( dd[0] );
         }
         std::vector<double> dens( npts, BASE_DENS );
         std::vector<double> visc( npts, BASE_VISC );
         std::vector<double> conc( npts, 0.0 );
         gg->interpolateCCodiff( npts, xs.data(), ts[rr % npts], 293.15, dens.data(), visc.data(), conc.data() );
         out.insert( out.end(), dens.begin(), dens.end() );
         out.insert( out.end(), visc.begin(), visc.end() );
      }
      return out;
   };

   const int                        rounds   = 3;
   const std::vector<double>        expected = work( &bfg, rounds );

   const int                        nthreads = 8;
   std::vector<std::vector<double>> results( nthreads );
   std::vector<std::thread>         threads;
   for ( int tt = 0; tt < nthreads; tt++ )
   {
      US_Math_BF::Band_Forming_Gradient* gg = ( tt % 2 == 0 ) ? &bfg : &copy;
      threads.emplace_back( [&, tt, gg]() { results[tt] = work( gg, rounds ); } );
   }
   for ( std::thread& thread : threads )
   {
      thread.join();
   }
   for ( int tt = 0; tt < nthreads; tt++ )
   {
      ASSERT_EQ( results[tt].size(), expected.size() ) << "thread " << tt;
      EXPECT_TRUE( results[tt] == expected ) << "thread " << tt;
   }
}

// Threads that each need the eigenvalues first find them computed once
TEST_F( TestUSMathBF, EigenvaluesAreSetUpOnceForConcurrentInterpolation )
{
   QList<US_CosedComponent>          comps = components();
   US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   // No eigenvalues yet, and no table: the ASTFEM mesh type evaluates directly
   bfg.simparms.meshType = US_SimulationParameters::ASTFEM;

   const double                     xx[3] = { 6.12, 6.2, 6.5 };
   std::vector<std::vector<double>> results( 6 );
   std::vector<std::thread>         threads;
   for ( int tt = 0; tt < 6; tt++ )
   {
      threads.emplace_back(
         [&, tt]()
         {
            std::vector<double> dens( 3, BASE_DENS );
            std::vector<double> visc( 3, BASE_VISC );
            std::vector<double> conc( 3, 0.0 );
            bfg.interpolateCCodiff( 3, xx, 300.0, 293.15, dens.data(), visc.data(), conc.data() );
            results[tt] = dens;
         } );
   }
   for ( std::thread& thread : threads )
   {
      thread.join();
   }
   EXPECT_EQ( bfg.eigenvalues.size(), 1750 );
   for ( int tt = 1; tt < 6; tt++ )
   {
      EXPECT_TRUE( results[tt] == results[0] ) << "thread " << tt;
   }
   EXPECT_LT( results[0][0], BASE_DENS - 1.0e-3 );
}

// D of the co-diffusing component scales with T / eta_water(T): the profile at
//  T over t is the one at 20 C over t * (T / 293.15) * eta_w(20) / eta_w(T)
TEST_F( TestUSMathBF, CodiffusionScalesWithWaterViscosity )
{
   US_Math_BF::Band_Forming_Gradient bfg = makeGradient();
   double                            dens_w20, visc_w20;
   US_Math2::water_properties( 20.0, dens_w20, visc_w20 );
   for ( double tc : { 4.0, 25.0, 37.0 } )
   {
      double dens_w, visc_w;
      US_Math2::water_properties( tc, dens_w, visc_w );
      const double scale = ( tc + K0 ) / K20 * visc_w20 / visc_w;
      for ( double xx : { 6.13, 6.25 } )
      {
         double dT, vT, cT, d20, v20, c20;
         bfg.calc_dens_visc( xx, 400.0, tc + K0, dT, vT, cT );
         bfg.calc_dens_visc( xx, 400.0 * scale, 20.0 + K0, d20, v20, c20 );
         EXPECT_NEAR( cT, c20, 1.0e-9 ) << "T " << tc << " x " << xx;
      }
   }
   // At 4 C water is 1.56 times as viscous as at 20 C: the H2O spreads slower
   double c4, c20, dd, vv;
   bfg.calc_dens_visc( 6.25, 400.0, 4.0 + K0, dd, vv, c4 );
   bfg.calc_dens_visc( 6.25, 400.0, 20.0 + K0, dd, vv, c20 );
   EXPECT_LT( c4, 0.9 * c20 );
}

// The table follows the run's recorded temperature
TEST_F( TestUSMathBF, TableFollowsTheRunTemperature )
{
   US_Math_BF::Band_Forming_Gradient bfg = makeGradient();
   US_SimulationParameters           sp;
   US_DataIO::RawData                raw;
   makeRun( MENISCUS, 1500.0, sp, raw );
   for ( US_DataIO::Scan& scan : raw.scanData )
   {
      scan.temperature = 25.0;
   }
   bfg.calculate_gradient( sp, &raw );

   US_Math_BF::Band_Forming_Gradient direct = makeGradient();
   double                            max_dc = 0.0;
   for ( int ss = 1; ss < bfg.conc_bfg_data.scanCount(); ss += 5 )
   {
      const US_DataIO::Scan& cscan = bfg.conc_bfg_data.scanData[ss];
      for ( int ii = 0; ii < bfg.conc_bfg_data.pointCount(); ii += 7 )
      {
         double dens, visc, conc;
         direct.calc_dens_visc( bfg.conc_bfg_data.xvalues[ii], cscan.seconds, 25.0 + K0, dens, visc, conc );
         max_dc = qMax( max_dc, fabs( cscan.rvalues[ii] - conc ) );
      }
   }
   EXPECT_LT( max_dc, 1.0e-9 );
}

// s and D in the gradient at T: the standard correction of a buffer with the
//  local 20 C density and viscosity (US_Math2::data_correction, not manual)
TEST_F( TestUSMathBF, AdjustSdIsTheStandardCorrectionOfTheLocalBuffer )
{
   US_Math_BF::Band_Forming_Gradient bfg  = makeGradient();
   const double                      vbar = 0.7468;
   const double                      s20w = 2.0e-13;
   const double                      D20w = 1.1e-6;
   for ( double tc : { 4.0, 20.0, 25.0 } )
   {
      const double xx = 6.16;
      const double tt = 900.0;
      double       dens, visc, conc;
      bfg.calc_dens_visc( xx, tt, tc + K0, dens, visc, conc );

      US_Math2::SolutionData sd{};
      sd.density   = dens;
      sd.viscosity = visc;
      sd.vbar20    = vbar;
      sd.vbar      = vbar;
      sd.manual    = false;
      US_Math2::data_correction( tc, sd );

      double ss = s20w;
      double dd = D20w;
      ASSERT_TRUE( bfg.adjust_sd( xx, tt, ss, dd, tc + K0, vbar ) );
      EXPECT_NEAR( ss / ( s20w / sd.s20w_correction ), 1.0, 1.0e-12 ) << "T " << tc;
      EXPECT_NEAR( dd / ( D20w / sd.D20w_correction ), 1.0, 1.0e-12 ) << "T " << tc;
   }
}

// A component in both layers: the order of the list does not matter, and
//  the overlay excess starts at the overlay's and lower solution's values
TEST_F( TestUSMathBF, ComponentOrderDoesNotMatter )
{
   US_CosedComponent base = components()[1];
   US_CosedComponent lo   = components()[0];
   lo.name                = "NaCl";
   lo.conc                = 0.1;
   lo.overlaying          = false;
   lo.d_coeff             = 1.5e-5;
   lo.dens_coeff[2]       = 0.04;
   lo.visc_coeff[2]       = 0.0;
   US_CosedComponent up   = lo;
   up.conc                = 0.5;
   up.overlaying          = true;

   const double h  = sqrt( MENISCUS * MENISCUS + VOLUME * 360.0 / ( ANGLE * PATHLEN * M_PI ) ) - MENISCUS;
   const double vt = M_PI * PATHLEN * ANGLE / 360.0 * ( BOTTOM * BOTTOM - MENISCUS * MENISCUS );
   for ( int order = 0; order < 2; order++ )
   {
      QList<US_CosedComponent> comps;
      comps << base;
      if ( order == 0 )
      {
         comps << up << lo;
      }
      else
      {
         comps << lo << up;
      }
      US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
      bfg.get_eigenvalues();
      double dens, visc, cin, cbelow, ceq;
      bfg.calc_dens_visc( MENISCUS + 0.5 * h, 0.5, 293.15, dens, visc, cin );
      bfg.calc_dens_visc( MENISCUS + 3.0 * h, 0.5, 293.15, dens, visc, cbelow );
      bfg.calc_dens_visc( 6.8, 1.0e7, 293.15, dens, visc, ceq );
      EXPECT_NEAR( cin, 0.5, 1.0e-12 ) << "order " << order;
      EXPECT_NEAR( cbelow, 0.1, 1.0e-12 ) << "order " << order;
      EXPECT_NEAR( ceq, 0.1 + 0.4 * VOLUME / vt, 1.0e-6 ) << "order " << order;
   }
}

// The table's last interval interpolates up to the last scan
TEST_F( TestUSMathBF, TableInterpolatesTheLastInterval )
{
   US_Math_BF::Band_Forming_Gradient bfg = makeGradient();
   US_SimulationParameters           sp;
   US_DataIO::RawData                raw;
   makeRun( MENISCUS, 6000.0, sp, raw );
   bfg.calculate_gradient( sp, &raw );
   const int ns = bfg.conc_bfg_data.scanCount();
   ASSERT_GT( ns, 2 );
   const double tlast   = bfg.conc_bfg_data.scanData[ns - 1].seconds;
   const double xx      = 6.6;
   double       dens[1] = { BASE_DENS }, visc[1] = { BASE_VISC }, conc[1] = { 0.0 };
   bfg.interpolateCCodiff( 1, &xx, tlast, 293.15, dens, visc, conc );
   double dd, vv, cc;
   bfg.calc_dens_visc( xx, tlast, 293.15, dd, vv, cc );
   EXPECT_NEAR( conc[0], cc, 1.0e-6 );
}

// An overlay component that does not diffuse still gives a table to use
TEST_F( TestUSMathBF, NonDiffusingOverlayComponentGivesAUsableTable )
{
   QList<US_CosedComponent> comps = components();
   comps[0].d_coeff               = 0.0;
   US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   bfg.get_eigenvalues();
   US_SimulationParameters sp;
   US_DataIO::RawData      raw;
   makeRun( MENISCUS, 600.0, sp, raw );
   bfg.calculate_gradient( sp, &raw );
   EXPECT_TRUE( std::isfinite( bfg.dt ) );
   EXPECT_GT( bfg.dens_bfg_data.scanCount(), 1 );
   const double xx      = 6.3;
   double       dens[1] = { BASE_DENS }, visc[1] = { BASE_VISC }, conc[1] = { 0.0 };
   bfg.interpolateCCodiff( 1, &xx, 300.0, 293.15, dens, visc, conc );
   // The H2O stays in the overlay directly without eigenfunction Gibbs ripple
   EXPECT_DOUBLE_EQ( conc[0], 0.0 );
}

namespace
{
// Both interpolateCCodiff overloads at time t: dens and visc of the 2-array
//  one, then dens, visc and conc of the 3-array one
std::vector<double> interpolateBoth( US_Math_BF::Band_Forming_Gradient& bfg, double t )
{
   const double        xx[3] = { 6.12, 6.2, 6.5 };
   std::vector<double> dens2( 3, BASE_DENS );
   std::vector<double> visc2( 3, BASE_VISC );
   std::vector<double> dens3( 3, BASE_DENS );
   std::vector<double> visc3( 3, BASE_VISC );
   std::vector<double> conc3( 3, 0.0 );
   bfg.interpolateCCodiff( 3, xx, t, 293.15, dens2.data(), visc2.data() );
   bfg.interpolateCCodiff( 3, xx, t, 293.15, dens3.data(), visc3.data(), conc3.data() );

   std::vector<double> out;
   for ( const std::vector<double>* values : { &dens2, &visc2, &dens3, &visc3, &conc3 } )
   {
      out.insert( out.end(), values->begin(), values->end() );
   }
   return out;
}

// A gradient that only has ref's table loaded: no eigenvalues
US_Math_BF::Band_Forming_Gradient makeLoadedGradient( const US_Math_BF::Band_Forming_Gradient& ref,
                                                      const US_SimulationParameters&           sp )
{
   QList<US_CosedComponent>          comps = components();
   US_Math_BF::Band_Forming_Gradient loaded( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   loaded.simparms = sp;
   loaded.load_data( &ref.dens_bfg_data, &ref.visc_bfg_data, &ref.conc_bfg_data );
   return loaded;
}
} // namespace

// A loaded table is all that interpolation needs: no eigenvalues are computed
TEST_F( TestUSMathBF, LoadedTableInterpolateDoesNotComputeEigenvalues )
{
   US_Math_BF::Band_Forming_Gradient ref = makeGradient();
   US_SimulationParameters           sp;
   US_DataIO::RawData                raw;
   makeRun( MENISCUS, 1500.0, sp, raw );
   sp.meshType = US_SimulationParameters::ASTFVM;
   ref.calculate_gradient( sp, &raw );
   ASSERT_GT( ref.dens_bfg_data.scanCount(), 1 );

   US_Math_BF::Band_Forming_Gradient loaded = makeLoadedGradient( ref, sp );
   ASSERT_TRUE( loaded.eigenvalues.isEmpty() );

   const std::vector<double> expected = interpolateBoth( ref, 300.0 );
   const std::vector<double> actual   = interpolateBoth( loaded, 300.0 );
   ASSERT_GT( expected[12], 1.0 ) << "the overlay's H2O is at the first radius";
   EXPECT_TRUE( loaded.eigenvalues.isEmpty() );
   ASSERT_EQ( actual.size(), expected.size() );
   for ( size_t ii = 0; ii < expected.size(); ii++ )
   {
      EXPECT_DOUBLE_EQ( actual[ii], expected[ii] ) << "value " << ii;
   }
}

// Threads sharing a loaded table get the reference values, without eigenvalues
TEST_F( TestUSMathBF, TableInterpolateMatchesAcrossConcurrentThreadsWithoutEigenvalues )
{
   US_Math_BF::Band_Forming_Gradient ref = makeGradient();
   US_SimulationParameters           sp;
   US_DataIO::RawData                raw;
   makeRun( MENISCUS, 1500.0, sp, raw );
   sp.meshType = US_SimulationParameters::ASTFVM;
   ref.calculate_gradient( sp, &raw );
   ASSERT_GT( ref.dens_bfg_data.scanCount(), 1 );

   US_Math_BF::Band_Forming_Gradient loaded = makeLoadedGradient( ref, sp );
   ASSERT_TRUE( loaded.eigenvalues.isEmpty() );

   auto work = []( US_Math_BF::Band_Forming_Gradient& bfg )
   {
      std::vector<double> out;
      for ( double t : { 60.0, 300.0, 900.0, 1500.0 } )
      {
         const std::vector<double> values = interpolateBoth( bfg, t );
         out.insert( out.end(), values.begin(), values.end() );
      }
      return out;
   };
   const std::vector<double>        expected = work( ref );

   const int                        nthreads = 6;
   std::vector<std::vector<double>> results( nthreads );
   std::vector<std::thread>         threads;
   for ( int tt = 0; tt < nthreads; tt++ )
   {
      threads.emplace_back( [&, tt]() { results[tt] = work( loaded ); } );
   }
   for ( std::thread& thread : threads )
   {
      thread.join();
   }
   for ( int tt = 0; tt < nthreads; tt++ )
   {
      EXPECT_TRUE( results[tt] == expected ) << "thread " << tt;
   }
   EXPECT_TRUE( loaded.eigenvalues.isEmpty() );
}

// Two gradients of different geometry set up their eigenvalues lazily while
//  threads use both: each gets its own values
TEST_F( TestUSMathBF, MultipleGradientsConcurrentLazyEigenvalues )
{
   QList<US_CosedComponent>          comps = components();
   US_Math_BF::Band_Forming_Gradient bfg_a( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   US_Math_BF::Band_Forming_Gradient bfg_b( MENISCUS - 0.1, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   // No eigenvalues yet, and no table: the ASTFEM mesh type evaluates directly
   bfg_a.simparms.meshType = US_SimulationParameters::ASTFEM;
   bfg_b.simparms.meshType = US_SimulationParameters::ASTFEM;
   ASSERT_TRUE( bfg_a.eigenvalues.isEmpty() );
   ASSERT_TRUE( bfg_b.eigenvalues.isEmpty() );

   US_Math_BF::Band_Forming_Gradient ref_a = makeGradient();
   US_Math_BF::Band_Forming_Gradient ref_b = makeGradient( MENISCUS - 0.1 );
   ref_a.simparms.meshType                 = US_SimulationParameters::ASTFEM;
   ref_b.simparms.meshType                 = US_SimulationParameters::ASTFEM;
   const std::vector<double> expected_a    = interpolateBoth( ref_a, 300.0 );
   const std::vector<double> expected_b    = interpolateBoth( ref_b, 300.0 );
   ASSERT_FALSE( expected_a == expected_b );

   const int                        nthreads = 6;
   std::vector<std::vector<double>> results( nthreads );
   std::vector<std::thread>         threads;
   for ( int tt = 0; tt < nthreads; tt++ )
   {
      US_Math_BF::Band_Forming_Gradient* gg = ( tt % 2 == 0 ) ? &bfg_a : &bfg_b;
      threads.emplace_back( [&, tt, gg]() { results[tt] = interpolateBoth( *gg, 300.0 ); } );
   }
   for ( std::thread& thread : threads )
   {
      thread.join();
   }
   for ( int tt = 0; tt < nthreads; tt++ )
   {
      EXPECT_TRUE( results[tt] == ( ( tt % 2 == 0 ) ? expected_a : expected_b ) ) << "thread " << tt;
   }
   EXPECT_FALSE( bfg_a.eigenvalues.isEmpty() );
   EXPECT_FALSE( bfg_b.eigenvalues.isEmpty() );
}

// Leaving out the modes that have decayed by exp(-50) changes nothing
TEST_F( TestUSMathBF, ModeCutoffMatchesFullExpansion )
{
   US_Math_BF::Band_Forming_Gradient cut  = makeGradient();
   US_Math_BF::Band_Forming_Gradient full = makeGradient();
   EXPECT_DOUBLE_EQ( cut.get_mode_cutoff(), 50.0 );
   full.set_mode_cutoff( std::numeric_limits<double>::infinity() );
   EXPECT_TRUE( std::isinf( full.get_mode_cutoff() ) );
   EXPECT_EQ( full.active_modes( 900.0, 293.15 ), full.eigenvalues.size() );
   EXPECT_LT( cut.active_modes( 900.0, 293.15 ), cut.eigenvalues.size() / 10 );

   for ( double tt : { 1.0, 5.0, 60.0, 900.0, 40000.0 } )
   {
      for ( double tc : { 4.0, 20.0, 37.0 } )
      {
         for ( double xx : { MENISCUS, 6.12, 6.15, 6.4, 7.0, BOTTOM } )
         {
            double dc, vc, cc, df, vf, cf;
            ASSERT_TRUE( cut.calc_dens_visc( xx, tt, tc + K0, dc, vc, cc ) );
            ASSERT_TRUE( full.calc_dens_visc( xx, tt, tc + K0, df, vf, cf ) );
            EXPECT_NEAR( dc, df, 1.0e-12 ) << "t " << tt << " T " << tc << " x " << xx;
            EXPECT_NEAR( vc, vf, 1.0e-12 ) << "t " << tt << " T " << tc << " x " << xx;
            EXPECT_NEAR( cc, cf, 1.0e-12 ) << "t " << tt << " T " << tc << " x " << xx;
         }
      }
   }

   US_SimulationParameters sp;
   US_DataIO::RawData      raw;
   makeRun( MENISCUS, 1500.0, sp, raw );
   cut.calculate_gradient( sp, &raw );
   full.calculate_gradient( sp, &raw );
   ASSERT_GT( cut.conc_bfg_data.scanCount(), 10 );
   ASSERT_EQ( cut.conc_bfg_data.scanCount(), full.conc_bfg_data.scanCount() );

   double max_ddens = 0.0;
   double max_dvisc = 0.0;
   double max_dconc = 0.0;
   for ( int ss = 0; ss < cut.conc_bfg_data.scanCount(); ss++ )
   {
      for ( int ii = 0; ii < cut.conc_bfg_data.pointCount(); ii++ )
      {
         const double ddens = cut.dens_bfg_data.scanData[ss].rvalues[ii] - full.dens_bfg_data.scanData[ss].rvalues[ii];
         const double dvisc = cut.visc_bfg_data.scanData[ss].rvalues[ii] - full.visc_bfg_data.scanData[ss].rvalues[ii];
         const double dconc = cut.conc_bfg_data.scanData[ss].rvalues[ii] - full.conc_bfg_data.scanData[ss].rvalues[ii];
         max_ddens          = qMax( max_ddens, fabs( ddens ) );
         max_dvisc          = qMax( max_dvisc, fabs( dvisc ) );
         max_dconc          = qMax( max_dconc, fabs( dconc ) );
      }
   }
   EXPECT_LT( max_ddens, 1.0e-12 );
   EXPECT_LT( max_dvisc, 1.0e-12 );
   EXPECT_LT( max_dconc, 1.0e-12 );
}

// A component with the same concentration in both layers is everywhere: it adds
//  its full increment, and is not averaged over the buffer's base components
TEST_F( TestUSMathBF, EqualConcentrationComponentContributesWithMultipleBaseComponents )
{
   const US_CosedComponent h2o = components()[0];
   const US_CosedComponent d2o = components()[1];

   US_CosedComponent       tris;
   tris.name          = "Tris";
   tris.conc          = 0.02;
   tris.overlaying    = false;
   tris.s_coeff       = 0.0;
   tris.d_coeff       = 0.0;
   tris.vbar          = 1.0;
   tris.dens_coeff[0] = BASE_DENS;
   tris.visc_coeff[0] = BASE_VISC;

   US_CosedComponent nacl_lo;
   nacl_lo.name              = "NaCl";
   nacl_lo.conc              = 0.15;
   nacl_lo.overlaying        = false;
   nacl_lo.s_coeff           = 0.0;
   nacl_lo.d_coeff           = 1.5e-5;
   nacl_lo.vbar              = 1.0;
   nacl_lo.dens_coeff[0]     = BASE_DENS;
   nacl_lo.visc_coeff[0]     = BASE_VISC;
   nacl_lo.dens_coeff[2]     = 0.04;
   nacl_lo.visc_coeff[2]     = 0.01;
   US_CosedComponent nacl_up = nacl_lo;
   nacl_up.overlaying        = true;

   QList<US_CosedComponent>          comps     = QList<US_CosedComponent>() << d2o << tris << nacl_lo << nacl_up << h2o;
   QList<US_CosedComponent>          ref_comps = QList<US_CosedComponent>() << h2o << d2o;
   US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   US_Math_BF::Band_Forming_Gradient ref_bfg( MENISCUS, BOTTOM, VOLUME, ref_comps, PATHLEN, ANGLE );
   bfg.get_eigenvalues();
   ref_bfg.get_eigenvalues();

   const double nacl_ddens = 0.04 * 0.15;
   const double nacl_dvisc = 0.01 * 0.15;

   EXPECT_NEAR( bfg.base_density, BASE_DENS, 1.0e-12 );
   EXPECT_NEAR( bfg.base_viscosity, BASE_VISC, 1.0e-12 );

   // Direct evaluation
   for ( double xx : { 6.12, 6.25, 6.8 } )
   {
      double dens, visc, conc, ref_dens, ref_visc, ref_conc;
      EXPECT_TRUE( bfg.calc_dens_visc( xx, 600.0, 293.15, dens, visc, conc ) );
      EXPECT_TRUE( ref_bfg.calc_dens_visc( xx, 600.0, 293.15, ref_dens, ref_visc, ref_conc ) );
      EXPECT_NEAR( dens, ref_dens + nacl_ddens, 1.0e-12 ) << "x " << xx;
      EXPECT_NEAR( visc, ref_visc + nacl_dvisc, 1.0e-12 ) << "x " << xx;
   }

   // s and D of the local buffer
   const double vbar = 0.7468;
   const double s20w = 2.0e-13;
   const double D20w = 1.1e-6;
   for ( double tc : { 4.0, 20.0, 25.0 } )
   {
      double ref_dens, ref_visc, ref_conc;
      EXPECT_TRUE( ref_bfg.calc_dens_visc( 6.16, 900.0, tc + K0, ref_dens, ref_visc, ref_conc ) );

      US_Math2::SolutionData sd{};
      sd.density   = ref_dens + nacl_ddens;
      sd.viscosity = ref_visc + nacl_dvisc;
      sd.vbar20    = vbar;
      sd.vbar      = vbar;
      sd.manual    = false;
      US_Math2::data_correction( tc, sd );

      double ss = s20w;
      double dd = D20w;
      EXPECT_TRUE( bfg.adjust_sd( 6.16, 900.0, ss, dd, tc + K0, vbar ) );
      EXPECT_NEAR( ss / ( s20w / sd.s20w_correction ), 1.0, 1.0e-12 ) << "T " << tc;
      EXPECT_NEAR( dd / ( D20w / sd.D20w_correction ), 1.0, 1.0e-12 ) << "T " << tc;
   }

   // The table and its interpolation
   US_SimulationParameters sp;
   US_DataIO::RawData      raw;
   makeRun( MENISCUS, 1500.0, sp, raw );
   bfg.calculate_gradient( sp, &raw );
   ref_bfg.calculate_gradient( sp, &raw );

   const double xs[3]       = { 6.12, 6.25, 6.8 };
   double       dens[3]     = { BASE_DENS, BASE_DENS, BASE_DENS };
   double       visc[3]     = { BASE_VISC, BASE_VISC, BASE_VISC };
   double       ref_dens[3] = { BASE_DENS, BASE_DENS, BASE_DENS };
   double       ref_visc[3] = { BASE_VISC, BASE_VISC, BASE_VISC };
   bfg.interpolateCCodiff( 3, xs, 600.0, 293.15, dens, visc );
   ref_bfg.interpolateCCodiff( 3, xs, 600.0, 293.15, ref_dens, ref_visc );
   for ( int ii = 0; ii < 3; ii++ )
   {
      EXPECT_NEAR( dens[ii], ref_dens[ii] + nacl_ddens, 1.0e-10 ) << "x " << xs[ii];
      EXPECT_NEAR( visc[ii], ref_visc[ii] + nacl_dvisc, 1.0e-10 ) << "x " << xs[ii];
   }

   // Continuity: a slightly larger overlay concentration, just above the
   //  threshold for an excess, changes the density only slightly
   US_CosedComponent eps_up                    = nacl_up;
   eps_up.conc                                 = 0.151;
   QList<US_CosedComponent>          eps_comps = QList<US_CosedComponent>() << d2o << tris << nacl_lo << eps_up << h2o;
   US_Math_BF::Band_Forming_Gradient eps_bfg( MENISCUS, BOTTOM, VOLUME, eps_comps, PATHLEN, ANGLE );
   eps_bfg.get_eigenvalues();
   double eq_dens, eq_visc, eq_conc, ep_dens, ep_visc, ep_conc;
   EXPECT_TRUE( bfg.calc_dens_visc( 6.5, 600.0, 293.15, eq_dens, eq_visc, eq_conc ) );
   EXPECT_TRUE( eps_bfg.calc_dens_visc( 6.5, 600.0, 293.15, ep_dens, ep_visc, ep_conc ) );
   EXPECT_LE( fabs( ep_dens - eq_dens ), 5.0e-5 );
}

// A component with more in the lower solution than in the overlay is an
//  inverted step: it diffuses up into the overlay
TEST_F( TestUSMathBF, LowerDiffusingComponentModelsInvertedStepAndComplementarity )
{
   const US_CosedComponent d2o = components()[1];

   US_CosedComponent       up_suc;
   up_suc.name              = "Sucrose";
   up_suc.conc              = 0.5;
   up_suc.overlaying        = true;
   up_suc.s_coeff           = 0.0;
   up_suc.d_coeff           = 4.5e-6;
   up_suc.vbar              = 0.61;
   up_suc.dens_coeff[0]     = BASE_DENS;
   up_suc.visc_coeff[0]     = BASE_VISC;
   up_suc.dens_coeff[2]     = 0.13;
   up_suc.visc_coeff[2]     = 0.25;
   US_CosedComponent lo_suc = up_suc;
   lo_suc.overlaying        = false;

   QList<US_CosedComponent>          comps_up = QList<US_CosedComponent>() << d2o << up_suc;
   QList<US_CosedComponent>          comps_lo = QList<US_CosedComponent>() << d2o << lo_suc;
   US_Math_BF::Band_Forming_Gradient bfg_up( MENISCUS, BOTTOM, VOLUME, comps_up, PATHLEN, ANGLE );
   US_Math_BF::Band_Forming_Gradient bfg_lo( MENISCUS, BOTTOM, VOLUME, comps_lo, PATHLEN, ANGLE );
   bfg_up.get_eigenvalues();
   bfg_lo.get_eigenvalues();

   const double h   = sqrt( MENISCUS * MENISCUS + VOLUME * 360.0 / ( ANGLE * PATHLEN * M_PI ) ) - MENISCUS;
   const double vt  = M_PI * PATHLEN * ANGLE / 360.0 * ( BOTTOM * BOTTOM - MENISCUS * MENISCUS );
   const double vlo = M_PI * PATHLEN * ANGLE / 360.0 * ( BOTTOM * BOTTOM - sq( MENISCUS + h ) );

   // The initial step
   double       dens, visc, conc;
   EXPECT_TRUE( bfg_lo.calc_dens_visc( MENISCUS + 0.5 * h, 0.5, 293.15, dens, visc, conc ) );
   EXPECT_NEAR( conc, 0.0, 1.0e-12 );
   EXPECT_NEAR( dens, BASE_DENS, 1.0e-12 );
   EXPECT_TRUE( bfg_lo.calc_dens_visc( MENISCUS + 3.0 * h, 0.5, 293.15, dens, visc, conc ) );
   EXPECT_NEAR( conc, 0.5, 1.0e-12 );
   EXPECT_NEAR( dens, BASE_DENS + 0.13 * 0.5, 1.0e-12 );

   // The same component above and below add up to a uniform solution.  Far
   //  below the front c_lo is 0.5 to rounding, hence the margin at the top
   for ( double tt : { 60.0, 600.0, 3000.0, 20000.0 } )
   {
      for ( double xx : { 6.12, 6.2, 6.5, 7.0 } )
      {
         double dens_up, visc_up, c_up, dens_lo, visc_lo, c_lo;
         EXPECT_TRUE( bfg_up.calc_dens_visc( xx, tt, 293.15, dens_up, visc_up, c_up ) );
         EXPECT_TRUE( bfg_lo.calc_dens_visc( xx, tt, 293.15, dens_lo, visc_lo, c_lo ) );
         EXPECT_NEAR( c_up + c_lo, 0.5, 1.0e-6 ) << "t " << tt << " x " << xx;
         EXPECT_GT( c_lo, 0.0 ) << "t " << tt << " x " << xx;
         EXPECT_LT( c_lo, 0.5 + 1.0e-9 ) << "t " << tt << " x " << xx;
      }
   }

   // The lower solution's amount of sucrose stays in the sector
   const int    nn    = 4001;
   const double dr    = ( BOTTOM - MENISCUS ) / ( nn - 1 );
   const double theta = ANGLE * M_PI / 180.0;
   double       mass  = 0.0;
   for ( int ii = 0; ii < nn; ii++ )
   {
      const double rr = MENISCUS + ii * dr;
      EXPECT_TRUE( bfg_lo.calc_dens_visc( rr, 600.0, 293.15, dens, visc, conc ) );
      mass += ( ii == 0 || ii == nn - 1 ? 0.5 : 1.0 ) * conc * rr * dr;
   }
   mass *= theta * PATHLEN;
   EXPECT_NEAR( mass / ( 0.5 * vlo ), 1.0, 2.0e-4 );

   // The table equals the direct evaluation, and interpolation adds the gradient
   US_SimulationParameters sp;
   US_DataIO::RawData      raw;
   makeRun( MENISCUS, 1500.0, sp, raw );
   bfg_lo.calculate_gradient( sp, &raw );
   ASSERT_GT( bfg_lo.dens_bfg_data.scanCount(), 10 );
   double max_ddens = 0.0;
   double max_dvisc = 0.0;
   for ( int ss = 1; ss < bfg_lo.dens_bfg_data.scanCount(); ss += 7 )
   {
      const US_DataIO::Scan& dscan = bfg_lo.dens_bfg_data.scanData[ss];
      for ( int ii = 0; ii < bfg_lo.dens_bfg_data.pointCount(); ii += 3 )
      {
         EXPECT_TRUE(
            bfg_lo.calc_dens_visc( bfg_lo.dens_bfg_data.xvalues[ii], dscan.seconds, dscan.temperature, dens, visc, conc ) );
         max_ddens = qMax( max_ddens, fabs( dscan.rvalues[ii] - dens ) );
         max_dvisc = qMax( max_dvisc, fabs( bfg_lo.visc_bfg_data.scanData[ss].rvalues[ii] - visc ) );
      }
   }
   EXPECT_LT( max_ddens, 1.0e-12 );
   EXPECT_LT( max_dvisc, 1.0e-12 );

   const double xs[3]       = { 6.12, 6.2, 6.5 };
   double       itp_dens[3] = { BASE_DENS, BASE_DENS, BASE_DENS };
   double       itp_visc[3] = { BASE_VISC, BASE_VISC, BASE_VISC };
   bfg_lo.interpolateCCodiff( 3, xs, 600.0, 293.15, itp_dens, itp_visc );
   for ( int ii = 0; ii < 3; ii++ )
   {
      EXPECT_TRUE( bfg_lo.calc_dens_visc( xs[ii], 600.0, 293.15, dens, visc, conc ) );
      EXPECT_NEAR( itp_dens[ii], dens, 1.0e-4 ) << "x " << xs[ii];
      EXPECT_NEAR( itp_visc[ii], visc, 1.0e-4 ) << "x " << xs[ii];
   }
   // 4.8 diffusion lengths below the front the sucrose is all there
   EXPECT_GT( itp_dens[2] - BASE_DENS, 0.06 );
   EXPECT_GT( itp_visc[2] - BASE_VISC, 0.12 );

   // 0.5 M below, 0.1 M above, in either list order
   US_CosedComponent up_part                 = up_suc;
   up_part.conc                              = 0.1;
   QList<US_CosedComponent>          comps_a = QList<US_CosedComponent>() << d2o << lo_suc << up_part;
   QList<US_CosedComponent>          comps_b = QList<US_CosedComponent>() << d2o << up_part << lo_suc;
   US_Math_BF::Band_Forming_Gradient bfg_a( MENISCUS, BOTTOM, VOLUME, comps_a, PATHLEN, ANGLE );
   US_Math_BF::Band_Forming_Gradient bfg_b( MENISCUS, BOTTOM, VOLUME, comps_b, PATHLEN, ANGLE );
   bfg_a.get_eigenvalues();
   bfg_b.get_eigenvalues();

   const double probe_x[3]  = { MENISCUS + 0.5 * h, MENISCUS + 3.0 * h, 6.8 };
   const double probe_t[3]  = { 0.5, 0.5, 1.0e7 };
   const double expected[3] = { 0.1, 0.5, 0.1 + 0.4 * vlo / vt };
   const double tol[3]      = { 1.0e-12, 1.0e-12, 1.0e-5 };
   for ( int ii = 0; ii < 3; ii++ )
   {
      double dens_a, visc_a, conc_a, dens_b, visc_b, conc_b;
      EXPECT_TRUE( bfg_a.calc_dens_visc( probe_x[ii], probe_t[ii], 293.15, dens_a, visc_a, conc_a ) );
      EXPECT_TRUE( bfg_b.calc_dens_visc( probe_x[ii], probe_t[ii], 293.15, dens_b, visc_b, conc_b ) );
      EXPECT_NEAR( conc_a, expected[ii], tol[ii] ) << "probe " << ii;
      EXPECT_NEAR( conc_b, expected[ii], tol[ii] ) << "probe " << ii;
      EXPECT_NEAR( conc_a, conc_b, 1.0e-12 ) << "probe " << ii;
      EXPECT_NEAR( dens_a, dens_b, 1.0e-12 ) << "probe " << ii;
      EXPECT_NEAR( visc_a, visc_b, 1.0e-12 ) << "probe " << ii;
   }
}

// An overlay without any lower-solution component has no base to average over
TEST_F( TestUSMathBF, EmptyBaseComponentsDoesNotProduceNaN )
{
   QList<US_CosedComponent>          comps = QList<US_CosedComponent>() << components()[0];
   US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   EXPECT_TRUE( std::isfinite( bfg.base_density ) );
   EXPECT_TRUE( std::isfinite( bfg.base_viscosity ) );

   EXPECT_TRUE( bfg.get_eigenvalues() );
   double dens = 0.0;
   double visc = 0.0;
   double conc = 0.0;
   EXPECT_TRUE( bfg.calc_dens_visc( 6.15, 600.0, 293.15, dens, visc, conc ) );
   EXPECT_TRUE( std::isfinite( dens ) );
   EXPECT_TRUE( std::isfinite( visc ) );
   EXPECT_TRUE( std::isfinite( conc ) );
}

// The table's time steps stay bounded in runs beyond 10 hours, and
//  interpolating between its scans gives the direct evaluation (after 5000 s
//  the step grew by 5 % per scan, to more than 2000 s)
TEST_F( TestUSMathBF, LongRunTimeStepBoundedBeyondTenHours )
{
   US_CosedComponent sucrose;
   sucrose.name          = "Sucrose";
   sucrose.conc          = 0.5;
   sucrose.overlaying    = false;
   sucrose.s_coeff       = 0.0;
   sucrose.d_coeff       = 4.5e-6;
   sucrose.vbar          = 0.61;
   sucrose.dens_coeff[0] = BASE_DENS;
   sucrose.visc_coeff[0] = BASE_VISC;
   sucrose.dens_coeff[2] = 0.13;
   sucrose.visc_coeff[2] = 0.25;

   struct LongRun
   {
         const char*              label;
         QList<US_CosedComponent> comps;
         double                   max_dt; // s
         double                   conc;   // M, of the gradient component
   };
   const LongRun runs[]   = { { "H2O on D2O", components(), 200.0, 55.51 },
                              { "lower sucrose", QList<US_CosedComponent>() << components()[1] << sucrose, 650.0, 0.5 } };
   const double  radii[3] = { 6.12, 6.25, 6.6 };

   for ( const LongRun& run : runs )
   {
      SCOPED_TRACE( run.label );
      QList<US_CosedComponent>          comps = run.comps;
      US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
      bfg.get_eigenvalues();

      US_SimulationParameters sp;
      US_DataIO::RawData      raw;
      makeRun( MENISCUS, 54000.0, sp, raw );
      bfg.calculate_gradient( sp, &raw );
      ASSERT_GT( bfg.dens_bfg_data.scanCount(), 50 );

      // The largest step, and the interval midpoints of the last 5 hours
      double              max_dt = 0.0;
      std::vector<double> midpoints;
      for ( int ss = 1; ss < bfg.dens_bfg_data.scanCount(); ss++ )
      {
         const double t0  = bfg.dens_bfg_data.scanData[ss - 1].seconds;
         const double t1  = bfg.dens_bfg_data.scanData[ss].seconds;
         const double mid = 0.5 * ( t0 + t1 );
         max_dt           = qMax( max_dt, t1 - t0 );
         if ( mid >= 36000.0 && mid <= 54000.0 )
         {
            midpoints.push_back( mid );
         }
      }
      EXPECT_LE( max_dt, run.max_dt );
      ASSERT_FALSE( midpoints.empty() );

      for ( size_t kk = 0; kk < 6; kk++ )
      {
         const double tt      = midpoints[kk * ( midpoints.size() - 1 ) / 5];
         double       dens[3] = { bfg.base_density, bfg.base_density, bfg.base_density };
         double       visc[3] = { bfg.base_viscosity, bfg.base_viscosity, bfg.base_viscosity };
         double       conc[3] = { 0.0, 0.0, 0.0 };
         bfg.interpolateCCodiff( 3, radii, tt, 293.15, dens, visc, conc );
         for ( int ii = 0; ii < 3; ii++ )
         {
            double direct_dens, direct_visc, direct_conc;
            EXPECT_TRUE( bfg.calc_dens_visc( radii[ii], tt, 293.15, direct_dens, direct_visc, direct_conc ) );
            EXPECT_NEAR( conc[ii], direct_conc, 5.0e-4 * run.conc ) << "t " << tt << " x " << radii[ii];
            EXPECT_NEAR( dens[ii], direct_dens, 1.0e-5 ) << "t " << tt << " x " << radii[ii];
         }
      }
   }
}

// calc_comp_conc() of a component as listed in the buffer, not as split into
//  layer excesses, gives the component's total concentration
TEST_F( TestUSMathBF, CalcCompConcMatchesLowerAndSplitComponents )
{
   const US_CosedComponent d2o = components()[1];

   US_CosedComponent       lo;
   lo.name              = "NaCl";
   lo.conc              = 0.1;
   lo.overlaying        = false;
   lo.s_coeff           = 0.0;
   lo.d_coeff           = 1.5e-5;
   lo.vbar              = 1.0;
   lo.dens_coeff[0]     = BASE_DENS;
   lo.visc_coeff[0]     = BASE_VISC;
   lo.dens_coeff[2]     = 0.04;
   US_CosedComponent up = lo;
   up.conc              = 0.5;
   up.overlaying        = true;

   // 0.5 M in the overlay on 0.1 M in the lower solution
   QList<US_CosedComponent>          split_comps = QList<US_CosedComponent>() << d2o << up << lo;
   US_Math_BF::Band_Forming_Gradient split_bfg( MENISCUS, BOTTOM, VOLUME, split_comps, PATHLEN, ANGLE );
   split_bfg.get_eigenvalues();

   const double points[2][2] = { { 6.15, 0.5 }, { 6.25, 600.0 } };
   for ( const auto& pp : points )
   {
      double dens, visc, true_conc;
      ASSERT_TRUE( split_bfg.calc_dens_visc( pp[0], pp[1], 293.15, dens, visc, true_conc ) );
      EXPECT_NEAR( split_bfg.calc_comp_conc( pp[0], pp[1], 293.15, up ), true_conc, 1.0e-12 )
         << "overlay entry, x " << pp[0] << " t " << pp[1];
      EXPECT_NEAR( split_bfg.calc_comp_conc( pp[0], pp[1], 293.15, lo ), true_conc, 1.0e-12 )
         << "lower entry, x " << pp[0] << " t " << pp[1];
   }

   // The same concentration in both layers is that concentration everywhere,
   //  with and without a density increment
   US_CosedComponent nacl_lo = lo;
   nacl_lo.conc              = 0.15;
   US_CosedComponent nacl_up = nacl_lo;
   nacl_up.overlaying        = true;

   US_CosedComponent nop_lo = lo;
   nop_lo.name              = "KCl";
   nop_lo.conc              = 0.2;
   nop_lo.dens_coeff[2]     = 0.0;
   US_CosedComponent nop_up = nop_lo;
   nop_up.overlaying        = true;

   QList<US_CosedComponent>          eq_comps = QList<US_CosedComponent>() << d2o << nacl_up << nacl_lo << nop_up << nop_lo;
   US_Math_BF::Band_Forming_Gradient eq_bfg( MENISCUS, BOTTOM, VOLUME, eq_comps, PATHLEN, ANGLE );
   eq_bfg.get_eigenvalues();

   EXPECT_NEAR( eq_bfg.calc_comp_conc( 6.15, 600.0, 293.15, nacl_up ), 0.15, 1.0e-12 );
   EXPECT_NEAR( eq_bfg.calc_comp_conc( 6.15, 600.0, 293.15, nacl_lo ), 0.15, 1.0e-12 );
   EXPECT_NEAR( eq_bfg.calc_comp_conc( 6.15, 600.0, 293.15, nop_up ), 0.2, 1.0e-12 );
   EXPECT_NEAR( eq_bfg.calc_comp_conc( 6.15, 600.0, 293.15, nop_lo ), 0.2, 1.0e-12 );
}

// Gradients whose tables end at different times differ, whichever side of ==
//  each is on
TEST_F( TestUSMathBF, OperatorEqualsIsSymmetricAcrossTableDurations )
{
   US_Math_BF::Band_Forming_Gradient g600  = makeGradient();
   US_Math_BF::Band_Forming_Gradient g1500 = makeGradient();

   US_SimulationParameters           sp600;
   US_DataIO::RawData                raw600;
   makeRun( MENISCUS, 600.0, sp600, raw600 );
   EXPECT_TRUE( g600.calculate_gradient( sp600, &raw600 ) );

   US_SimulationParameters sp1500;
   US_DataIO::RawData      raw1500;
   makeRun( MENISCUS, 1500.0, sp1500, raw1500 );
   EXPECT_TRUE( g1500.calculate_gradient( sp1500, &raw1500 ) );

   // operator== reads the last scan of each table
   ASSERT_GT( g600.dens_bfg_data.scanCount(), 0 );
   ASSERT_GT( g1500.dens_bfg_data.scanCount(), 0 );

   EXPECT_TRUE( g600 == g600 );
   EXPECT_FALSE( g600 == g1500 );
   EXPECT_FALSE( g1500 == g600 );
   EXPECT_EQ( g600 == g1500, g1500 == g600 );

   US_Math_BF::Band_Forming_Gradient empty_a;
   US_Math_BF::Band_Forming_Gradient empty_b;
   EXPECT_TRUE( empty_a == empty_b );
   EXPECT_FALSE( empty_a == g600 );
   EXPECT_FALSE( g600 == empty_a );

   US_Math_BF::Band_Forming_Gradient no_table_a = makeGradient();
   US_Math_BF::Band_Forming_Gradient no_table_b = makeGradient();
   EXPECT_TRUE( no_table_a == no_table_b );
   EXPECT_FALSE( no_table_a == g600 );
   EXPECT_FALSE( g600 == no_table_a );
}

TEST_F( TestUSMathBF, PartitionCosedComponentsIncludesEqualSedimentingAndFlags )
{
   const US_CosedComponent d2o = components()[1];

   US_CosedComponent       eq_salt;
   eq_salt.name                 = "CsCl";
   eq_salt.conc                 = 1.0;
   eq_salt.overlaying           = false;
   eq_salt.s_coeff              = 1.5e-13;
   eq_salt.d_coeff              = 1.2e-5;
   eq_salt.vbar                 = 0.3;
   eq_salt.dens_coeff[0]        = BASE_DENS;
   eq_salt.visc_coeff[0]        = BASE_VISC;
   eq_salt.dens_coeff[2]        = 0.1;
   US_CosedComponent eq_salt_up = eq_salt;
   eq_salt_up.overlaying        = true;

   US_CosedComponent eq_nacl;
   eq_nacl.name                 = "NaCl";
   eq_nacl.conc                 = 0.15;
   eq_nacl.overlaying           = false;
   eq_nacl.s_coeff              = 0.0;
   eq_nacl.d_coeff              = 1.5e-5;
   eq_nacl.dens_coeff[0]        = BASE_DENS;
   eq_nacl.visc_coeff[0]        = BASE_VISC;
   eq_nacl.dens_coeff[2]        = 0.04;
   US_CosedComponent eq_nacl_up = eq_nacl;
   eq_nacl_up.overlaying        = true;

   // Base only: neither codiff nor eigenvalues needed
   const US_Math_BF::CosedPartition base_only = US_Math_BF::partition_cosed_components( QList<US_CosedComponent>() << d2o );
   EXPECT_FALSE( base_only.needs_codiff() );
   EXPECT_FALSE( base_only.needs_eigenvalues() );

   // Equal non-sedimenting with increment: needs_codiff, no eigenvalues; equal sedimenting goes to sed_comps
   const QList<US_CosedComponent>   eq_list = QList<US_CosedComponent>() << d2o << eq_salt << eq_salt_up << eq_nacl << eq_nacl_up;
   const US_Math_BF::CosedPartition eq_part = US_Math_BF::partition_cosed_components( eq_list );
   EXPECT_TRUE( eq_part.needs_codiff() );
   EXPECT_FALSE( eq_part.needs_eigenvalues() );
   ASSERT_EQ( eq_part.sed_comps.size(), 1 );
   EXPECT_EQ( eq_part.sed_comps[0].name, "CsCl" );
   EXPECT_DOUBLE_EQ( eq_part.sed_comps[0].s_coeff, 1.5e-13 );
   ASSERT_EQ( eq_part.equal_comps.size(), 1 );
   EXPECT_EQ( eq_part.equal_comps[0].name, "NaCl" );

   // Stepped component: needs both codiff and eigenvalues
   const US_Math_BF::CosedPartition stepped_part = US_Math_BF::partition_cosed_components( components() );
   EXPECT_TRUE( stepped_part.needs_codiff() );
   EXPECT_TRUE( stepped_part.needs_eigenvalues() );
}

TEST_F( TestUSMathBF, CalculateGradientRejectsInvalidInputsAndHandlesDuplicateTimestamps )
{
   US_Math_BF::Band_Forming_Gradient bfg = makeGradient();
   US_SimulationParameters           sp;
   US_DataIO::RawData                raw;
   makeRun( MENISCUS, 600.0, sp, raw );

   EXPECT_FALSE( bfg.calculate_gradient( sp, nullptr ) );

   US_DataIO::RawData empty_raw = raw;
   empty_raw.scanData.clear();
   EXPECT_FALSE( bfg.calculate_gradient( sp, &empty_raw ) );

   US_DataIO::RawData single_scan_raw = raw;
   single_scan_raw.scanData.resize( 1 );
   EXPECT_FALSE( bfg.calculate_gradient( sp, &single_scan_raw ) );

   QList<US_CosedComponent>          comps = components();
   US_Math_BF::Band_Forming_Gradient bad_geom( BOTTOM, MENISCUS, VOLUME, comps, PATHLEN, ANGLE );
   EXPECT_TRUE( bad_geom.is_empty );
   EXPECT_FALSE( bad_geom.calculate_gradient( sp, &raw ) );

   // Duplicate timestamps (dt_scan == 0) must not produce NaN/Inf
   US_DataIO::RawData dup_raw  = raw;
   dup_raw.scanData[1].seconds = dup_raw.scanData[0].seconds;
   EXPECT_TRUE( bfg.calculate_gradient( sp, &dup_raw ) );
   ASSERT_GT( bfg.dens_bfg_data.scanCount(), 1 );
   for ( const US_DataIO::Scan& sc : bfg.dens_bfg_data.scanData )
   {
      EXPECT_TRUE( std::isfinite( sc.temperature ) );
      EXPECT_TRUE( std::isfinite( sc.rpm ) );
      EXPECT_TRUE( std::isfinite( sc.omega2t ) );
      for ( const double val : sc.rvalues )
      {
         EXPECT_TRUE( std::isfinite( val ) );
      }
   }
}

TEST_F( TestUSMathBF, AdjustSdGuardsZeroBuoyancyAndComputesEigenvaluesLazily )
{
   // Lazy ensure_eigenvalues() in adjust_sd() before interpolateCCodiff() or get_eigenvalues()
   QList<US_CosedComponent>          comps = components();
   US_Math_BF::Band_Forming_Gradient lazy_bfg( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   US_Math_BF::Band_Forming_Gradient ref_bfg = makeGradient();
   ASSERT_TRUE( lazy_bfg.eigenvalues.isEmpty() );

   const double vbar   = 0.7468;
   double       s_lazy = 2.0e-13;
   double       d_lazy = 1.1e-6;
   double       s_ref  = 2.0e-13;
   double       d_ref  = 1.1e-6;
   ASSERT_TRUE( lazy_bfg.adjust_sd( 6.16, 900.0, s_lazy, d_lazy, 293.15, vbar ) );
   ASSERT_TRUE( ref_bfg.adjust_sd( 6.16, 900.0, s_ref, d_ref, 293.15, vbar ) );
   EXPECT_EQ( lazy_bfg.eigenvalues.size(), 1750 );
   EXPECT_DOUBLE_EQ( s_lazy, s_ref );
   EXPECT_DOUBLE_EQ( d_lazy, d_ref );

   // Zero-buoyancy guard (1.0 - vbar * DENS_20W == 0)
   const double zero_buoyancy_vbar = 1.0 / DENS_20W;
   double       s_unchanged        = 2.0e-13;
   double       d_unchanged        = 1.1e-6;
   EXPECT_FALSE( ref_bfg.adjust_sd( 6.16, 900.0, s_unchanged, d_unchanged, 293.15, zero_buoyancy_vbar ) );
   EXPECT_DOUBLE_EQ( s_unchanged, 2.0e-13 );
   EXPECT_DOUBLE_EQ( d_unchanged, 1.1e-6 );

   // Non-positive local viscosity guard
   QList<US_CosedComponent> neg_visc_comps = components();
   neg_visc_comps[1].visc_coeff[0]         = -1.0;
   neg_visc_comps[0].visc_coeff[0]         = -1.0;
   neg_visc_comps[0].visc_coeff[2]         = 0.0;
   US_Math_BF::Band_Forming_Gradient neg_visc_bfg( MENISCUS, BOTTOM, VOLUME, neg_visc_comps, PATHLEN, ANGLE );
   neg_visc_bfg.get_eigenvalues();
   EXPECT_FALSE( neg_visc_bfg.adjust_sd( 6.16, 900.0, s_unchanged, d_unchanged, 293.15, vbar ) );
}

TEST_F( TestUSMathBF, DiffusionScaleAtMinusOneCelsiusMatchesWaterProperties )
{
   US_Math_BF::Band_Forming_Gradient bfg = makeGradient();

   double                            dens_w20, visc_w20, dens_wm1, visc_wm1;
   US_Math2::water_properties( 20.0, dens_w20, visc_w20 );
   US_Math2::water_properties( -1.0, dens_wm1, visc_wm1 );
   const double expected_scale = ( -1.0 + K0 ) / K20 * visc_w20 / visc_wm1;

   double       conc_m1 = 0.0;
   // Use a fresh thread so the thread-local last_T starts at its NaN sentinel
   std::thread  th(
      [&]()
      {
         double dens = 0.0;
         double visc = 0.0;
         ASSERT_TRUE( bfg.calc_dens_visc( 6.13, 400.0, -1.0, dens, visc, conc_m1 ) );
      } );
   th.join();

   double d20, v20, conc_scaled, conc_unscaled;
   ASSERT_TRUE( bfg.calc_dens_visc( 6.13, 400.0 * expected_scale, 20.0 + K0, d20, v20, conc_scaled ) );
   ASSERT_TRUE( bfg.calc_dens_visc( 6.13, 400.0, 20.0 + K0, d20, v20, conc_unscaled ) );
   EXPECT_NEAR( conc_m1, conc_scaled, 1.0e-9 );
   EXPECT_GT( std::fabs( conc_m1 - conc_unscaled ), 0.5 );
}

TEST_F( TestUSMathBF, OperatorEqualsOverlayVolumeToleranceMatchesIsSuitable )
{
   QList<US_CosedComponent>          comps = components();
   US_Math_BF::Band_Forming_Gradient g10_00( MENISCUS, BOTTOM, 0.01000, comps, PATHLEN, ANGLE );
   US_Math_BF::Band_Forming_Gradient g10_04( MENISCUS, BOTTOM, 0.01004, comps, PATHLEN, ANGLE );
   US_Math_BF::Band_Forming_Gradient g10_00_eps( MENISCUS, BOTTOM, 0.01000 + 1.0e-8, comps, PATHLEN, ANGLE );

   EXPECT_FALSE( g10_00 == g10_04 );
   EXPECT_TRUE( g10_00 != g10_04 );
   EXPECT_TRUE( g10_00 == g10_00_eps );
}

TEST_F( TestUSMathBF, InvalidGeometryProducesCleanEmptyStateAndNoBogusRoots )
{
   QList<US_CosedComponent> comps      = components();
   const double             tot_vol    = M_PI * PATHLEN * ANGLE / 360.0 * ( BOTTOM * BOTTOM - MENISCUS * MENISCUS );
   const double             cases[][5] = {
      { MENISCUS, BOTTOM, VOLUME, PATHLEN, -1.0 },  { MENISCUS, BOTTOM, VOLUME, 0.0, ANGLE },
      { 0.0, BOTTOM, VOLUME, PATHLEN, ANGLE },      { BOTTOM, MENISCUS, VOLUME, PATHLEN, ANGLE },
      { MENISCUS, BOTTOM, -0.001, PATHLEN, ANGLE }, { MENISCUS, BOTTOM, tot_vol, PATHLEN, ANGLE },
   };
   for ( const auto& cc : cases )
   {
      US_Math_BF::Band_Forming_Gradient bad( cc[0], cc[1], cc[2], comps, cc[3], cc[4] );
      EXPECT_TRUE( bad.is_empty );
      EXPECT_TRUE( std::isfinite( bad.overlay_thickness ) );
      EXPECT_FALSE( bad.get_eigenvalues() );
      EXPECT_TRUE( bad.eigenvalues.isEmpty() );
   }

   US_Math_BF::Band_Forming_Gradient empty_bfg;
   EXPECT_FALSE( empty_bfg.get_eigenvalues() );
   EXPECT_TRUE( empty_bfg.eigenvalues.isEmpty() );
   double dens = 0.0, visc = 0.0, conc = 0.0;
   EXPECT_FALSE( empty_bfg.calc_dens_visc( 6.2, 600.0, 293.15, dens, visc, conc ) );
   EXPECT_DOUBLE_EQ( empty_bfg.calc_comp_conc( 6.2, 600.0, 293.15, comps[0] ), 0.0 );
}

// A layer that lists a component twice has no partition, and no gradient
TEST_F( TestUSMathBF, DuplicateComponentNamesInALayerInvalidatePartitionAndGradient )
{
   for ( const bool overlaying : { true, false } )
   {
      QList<US_CosedComponent> comps = components();
      US_CosedComponent        dup   = comps[overlaying ? 0 : 1];
      dup.conc *= 0.5;
      comps << dup;

      const US_Math_BF::CosedPartition part = US_Math_BF::partition_cosed_components( comps );
      EXPECT_FALSE( part.is_valid ) << "overlaying " << overlaying;
      EXPECT_TRUE( part.base_comps.isEmpty() );
      EXPECT_TRUE( part.upper_comps.isEmpty() );
      EXPECT_TRUE( part.lower_comps.isEmpty() );
      EXPECT_TRUE( part.sed_comps.isEmpty() );
      EXPECT_DOUBLE_EQ( part.base_density, 0.0 );
      EXPECT_DOUBLE_EQ( part.base_viscosity, 0.0 );

      US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
      EXPECT_TRUE( bfg.is_empty ) << "overlaying " << overlaying;
      double dens = 0.0, visc = 0.0, conc = 0.0;
      EXPECT_FALSE( bfg.calc_dens_visc( 6.2, 600.0, 293.15, dens, visc, conc ) );
   }
   EXPECT_TRUE( US_Math_BF::partition_cosed_components( components() ).is_valid );
}

// An angle of 0 means the solvers' default sector of 2.5 degrees
TEST_F( TestUSMathBF, ZeroCenterpieceAngleMeansTheDefaultAngle )
{
   QList<US_CosedComponent>          comps = components();
   US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, 0.0 );
   ASSERT_FALSE( bfg.is_empty );
   EXPECT_DOUBLE_EQ( bfg.cp_angle, 2.5 );

   US_SimulationParameters sp;
   US_DataIO::RawData      raw;
   makeRun( MENISCUS, 1500.0, sp, raw );
   ASSERT_TRUE( bfg.calculate_gradient( sp, &raw ) );
   EXPECT_TRUE( bfg.is_suitable( MENISCUS, BOTTOM, VOLUME, PATHLEN, 0.0, comps, 1500 ) );
   EXPECT_TRUE( bfg.is_suitable( MENISCUS, BOTTOM, VOLUME, PATHLEN, 2.5, comps, 1500 ) );
   EXPECT_FALSE( bfg.is_suitable( MENISCUS, BOTTOM, VOLUME, PATHLEN, 5.0, comps, 1500 ) );

   US_Math_BF::Band_Forming_Gradient neg( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, -2.5 );
   EXPECT_TRUE( neg.is_empty );
   US_Math_BF::Band_Forming_Gradient nan( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, std::nan( "" ) );
   EXPECT_TRUE( nan.is_empty );
}

// A last scan time that is negative or not finite leaves the gradient as it was
TEST_F( TestUSMathBF, CalculateGradientRejectsNonFiniteOrNegativeDuration )
{
   US_Math_BF::Band_Forming_Gradient bfg = makeGradient();
   US_SimulationParameters           sp;
   US_DataIO::RawData                raw;
   makeRun( MENISCUS, 600.0, sp, raw );
   ASSERT_TRUE( bfg.calculate_gradient( sp, &raw ) );
   const US_Math_BF::Band_Forming_Gradient before = bfg;
   const int                               scans  = bfg.dens_bfg_data.scanCount();

   for ( const double last : { -10.0, std::nan( "" ), std::numeric_limits<double>::infinity() } )
   {
      US_DataIO::RawData bad      = raw;
      bad.scanData.last().seconds = last;
      US_SimulationParameters sp2 = sp;
      sp2.temperature             = 25.0;
      EXPECT_FALSE( bfg.calculate_gradient( sp2, &bad ) ) << "last " << last;
      EXPECT_EQ( bfg.dens_bfg_data.scanCount(), scans );
      EXPECT_TRUE( bfg == before );
      EXPECT_DOUBLE_EQ( bfg.simparms.temperature, sp.temperature );
   }
}

// Tables without scans or points, or a gradient of invalid geometry, load as empty
TEST_F( TestUSMathBF, LoadDataRejectsEmptyTablesAndInvalidGeometry )
{
   US_Math_BF::Band_Forming_Gradient ref = makeGradient();
   US_SimulationParameters           sp;
   US_DataIO::RawData                raw;
   makeRun( MENISCUS, 600.0, sp, raw );
   ASSERT_TRUE( ref.calculate_gradient( sp, &raw ) );

   QList<US_CosedComponent>          comps = components();
   US_Math_BF::Band_Forming_Gradient loaded( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   loaded.load_data( &ref.dens_bfg_data, &ref.visc_bfg_data, &ref.conc_bfg_data );
   EXPECT_FALSE( loaded.is_empty );

   US_DataIO::RawData no_scans[3] = { ref.dens_bfg_data, ref.visc_bfg_data, ref.conc_bfg_data };
   for ( US_DataIO::RawData& rd : no_scans )
   {
      rd.scanData.clear();
   }
   loaded.load_data( &no_scans[0], &no_scans[1], &no_scans[2] );
   EXPECT_TRUE( loaded.is_empty );

   loaded                       = US_Math_BF::Band_Forming_Gradient( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   US_DataIO::RawData no_pts[3] = { ref.dens_bfg_data, ref.visc_bfg_data, ref.conc_bfg_data };
   for ( US_DataIO::RawData& rd : no_pts )
   {
      rd.xvalues.clear();
      for ( US_DataIO::Scan& sc : rd.scanData )
      {
         sc.rvalues.clear();
      }
   }
   loaded.load_data( &no_pts[0], &no_pts[1], &no_pts[2] );
   EXPECT_TRUE( loaded.is_empty );

   US_Math_BF::Band_Forming_Gradient bad( BOTTOM, MENISCUS, VOLUME, comps, PATHLEN, ANGLE );
   ASSERT_TRUE( bad.is_empty );
   bad.load_data( &ref.dens_bfg_data, &ref.visc_bfg_data, &ref.conc_bfg_data );
   EXPECT_TRUE( bad.is_empty );
}

TEST_F( TestUSMathBF, LoadDataAndInterpolateGuardInvalidInputsAndAxes )
{
   US_Math_BF::Band_Forming_Gradient ref = makeGradient();
   US_SimulationParameters           sp;
   US_DataIO::RawData                raw;
   makeRun( MENISCUS, 600.0, sp, raw );
   ASSERT_TRUE( ref.calculate_gradient( sp, &raw ) );

   // load_data rejects null pointers and mismatched sizes
   QList<US_CosedComponent>          comps = components();
   US_Math_BF::Band_Forming_Gradient loaded( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   loaded.load_data( nullptr, &ref.visc_bfg_data, &ref.conc_bfg_data );
   EXPECT_TRUE( loaded.is_empty );

   US_DataIO::RawData bad_visc = ref.visc_bfg_data;
   bad_visc.scanData.pop_back();
   loaded = US_Math_BF::Band_Forming_Gradient( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   loaded.load_data( &ref.dens_bfg_data, &bad_visc, &ref.conc_bfg_data );
   EXPECT_TRUE( loaded.is_empty );

   // interpolateCCodiff guards N == 0 and duplicate/unsorted axes without corrupting outputs
   double       dens[2] = { BASE_DENS, BASE_DENS };
   double       visc[2] = { BASE_VISC, BASE_VISC };
   const double xs[2]   = { 6.2, 6.4 };
   ref.interpolateCCodiff( 0, xs, 300.0, 293.15, dens, visc );
   EXPECT_DOUBLE_EQ( dens[0], BASE_DENS );
   EXPECT_DOUBLE_EQ( visc[0], BASE_VISC );

   // Duplicate radial grid point (xs_diff == 0.0)
   US_Math_BF::Band_Forming_Gradient dup_x = ref;
   dup_x.dens_bfg_data.xvalues[1]          = dup_x.dens_bfg_data.xvalues[0];
   dup_x.interpolateCCodiff( 2, xs, 300.0, 293.15, dens, visc );
   EXPECT_DOUBLE_EQ( dens[0], BASE_DENS );
   EXPECT_DOUBLE_EQ( visc[0], BASE_VISC );

   // Duplicate scan time (t_diff == 0.0)
   US_Math_BF::Band_Forming_Gradient dup_t = ref;
   dup_t.dens_bfg_data.scanData[1].seconds = dup_t.dens_bfg_data.scanData[0].seconds;
   dup_t.interpolateCCodiff( 2, xs, 300.0, 293.15, dens, visc );
   EXPECT_DOUBLE_EQ( dens[0], BASE_DENS );
   EXPECT_DOUBLE_EQ( visc[0], BASE_VISC );

   // Unsorted radial axis
   US_Math_BF::Band_Forming_Gradient unsorted_x = ref;
   std::swap( unsorted_x.dens_bfg_data.xvalues[5], unsorted_x.dens_bfg_data.xvalues[6] );
   unsorted_x.interpolateCCodiff( 2, xs, 300.0, 293.15, dens, visc );
   EXPECT_DOUBLE_EQ( dens[0], BASE_DENS );
   EXPECT_DOUBLE_EQ( visc[0], BASE_VISC );
}

TEST_F( TestUSMathBF, CalcDensViscAndCalcCompConcLazilyComputeEigenvalues )
{
   QList<US_CosedComponent>          comps = components();
   US_Math_BF::Band_Forming_Gradient lazy_a( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   US_Math_BF::Band_Forming_Gradient lazy_b( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   US_Math_BF::Band_Forming_Gradient lazy_c( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   US_Math_BF::Band_Forming_Gradient ref = makeGradient();

   double                            da, va, ca, dr, vr, cr;
   ASSERT_TRUE( lazy_a.calc_dens_visc( 6.15, 600.0, 293.15, da, va, ca ) );
   ASSERT_TRUE( ref.calc_dens_visc( 6.15, 600.0, 293.15, dr, vr, cr ) );
   EXPECT_DOUBLE_EQ( ca, cr );
   EXPECT_EQ( lazy_a.eigenvalues.size(), 1750 );

   const double x1 = 6.15;
   double       db = BASE_DENS, vb = BASE_VISC;
   ASSERT_TRUE( lazy_b.calc_dens_visc( 1, &x1, 600.0, 293.15, &db, &vb ) );
   EXPECT_DOUBLE_EQ( db, dr );
   EXPECT_DOUBLE_EQ( vb, vr );
   EXPECT_EQ( lazy_b.eigenvalues.size(), 1750 );

   EXPECT_NEAR( lazy_c.calc_comp_conc( 6.15, 600.0, 293.15, comps[0] ), cr, 1.0e-12 );
   EXPECT_EQ( lazy_c.eigenvalues.size(), 1750 );
}

TEST_F( TestUSMathBF, CalculateGradientComputesEigenvaluesWhenNotPrecomputed )
{
   QList<US_CosedComponent>          comps = components();
   US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   ASSERT_TRUE( bfg.eigenvalues.isEmpty() );

   US_SimulationParameters sp;
   US_DataIO::RawData      raw;
   makeRun( MENISCUS, 1500.0, sp, raw );
   ASSERT_TRUE( bfg.calculate_gradient( sp, &raw ) );
   EXPECT_EQ( bfg.eigenvalues.size(), 1750 );
   ASSERT_GT( bfg.conc_bfg_data.scanCount(), 1 );

   // At 300 s the gradient must be non-equilibrium: much higher near the overlay than in the lower layer
   const double eq_conc        = bfg.calc_eq_comp_conc( comps[0] );
   const double x_overlay_near = 6.12;
   const double x_lower        = 6.60;
   double       dens_up[1]     = { BASE_DENS };
   double       visc_up[1]     = { BASE_VISC };
   double       conc_up[1]     = { 0.0 };
   double       dens_lo[1]     = { BASE_DENS };
   double       visc_lo[1]     = { BASE_VISC };
   double       conc_lo[1]     = { 0.0 };
   bfg.interpolateCCodiff( 1, &x_overlay_near, 300.0, 293.15, dens_up, visc_up, conc_up );
   bfg.interpolateCCodiff( 1, &x_lower, 300.0, 293.15, dens_lo, visc_lo, conc_lo );
   EXPECT_GT( conc_up[0], 5.0 * eq_conc );
   EXPECT_LT( conc_lo[0], 0.1 * eq_conc );

   // Must match a gradient whose eigenvalues were computed beforehand
   US_Math_BF::Band_Forming_Gradient ref = makeGradient();
   ASSERT_TRUE( ref.calculate_gradient( sp, &raw ) );
   double ref_dens[1] = { BASE_DENS }, ref_visc[1] = { BASE_VISC }, ref_conc[1] = { 0.0 };
   ref.interpolateCCodiff( 1, &x_overlay_near, 300.0, 293.15, ref_dens, ref_visc, ref_conc );
   EXPECT_NEAR( conc_up[0], ref_conc[0], 1.0e-12 );
}

TEST_F( TestUSMathBF, NonDiffusingStepHasNoGibbsRingingNearInterface )
{
   QList<US_CosedComponent> comps = components();
   comps[0].d_coeff               = 0.0;
   US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   const double                      rd    = bfg.meniscus + bfg.overlay_thickness;
   const double                      delta = 6.0e-4; // 6 um on either side of the interface

   // Direct path: calc_comp_conc and calc_dens_visc
   EXPECT_DOUBLE_EQ( bfg.calc_comp_conc( rd - delta, 300.0, 293.15, comps[0] ), 55.51 );
   EXPECT_DOUBLE_EQ( bfg.calc_comp_conc( rd + delta, 300.0, 293.15, comps[0] ), 0.0 );

   double d_up = 0.0, v_up = 0.0, c_up = 0.0;
   double d_lo = 0.0, v_lo = 0.0, c_lo = 0.0;
   ASSERT_TRUE( bfg.calc_dens_visc( rd - delta, 300.0, 293.15, d_up, v_up, c_up ) );
   ASSERT_TRUE( bfg.calc_dens_visc( rd + delta, 300.0, 293.15, d_lo, v_lo, c_lo ) );
   EXPECT_DOUBLE_EQ( c_up, 55.51 );
   EXPECT_DOUBLE_EQ( c_lo, 0.0 );
   EXPECT_NEAR( d_up, BASE_DENS - 1.93e-3 * 55.51, 1.0e-12 );
   EXPECT_DOUBLE_EQ( d_lo, BASE_DENS );

   // ASTFEM direct interpolation path
   bfg.simparms.meshType = US_SimulationParameters::ASTFEM;
   const double xs[2]    = { rd - delta, rd + delta };
   double       itp_d[2] = { BASE_DENS, BASE_DENS };
   double       itp_v[2] = { BASE_VISC, BASE_VISC };
   double       itp_c[2] = { 0.0, 0.0 };
   bfg.interpolateCCodiff( 2, xs, 300.0, 293.15, itp_d, itp_v, itp_c );
   EXPECT_DOUBLE_EQ( itp_c[0], 55.51 );
   EXPECT_DOUBLE_EQ( itp_c[1], 0.0 );

   // Table path: calculate_gradient() grid points immediately flanking the interface
   US_SimulationParameters sp;
   US_DataIO::RawData      raw;
   makeRun( MENISCUS, 600.0, sp, raw );
   ASSERT_TRUE( bfg.calculate_gradient( sp, &raw ) );
   ASSERT_GT( bfg.conc_bfg_data.scanCount(), 2 );

   int idx_above = -1;
   for ( int ii = 0; ii < bfg.conc_bfg_data.pointCount(); ii++ )
   {
      if ( bfg.conc_bfg_data.xvalues[ii] > rd )
      {
         idx_above = ii;
         break;
      }
   }
   ASSERT_GT( idx_above, 0 );
   const int idx_below = idx_above - 1;
   EXPECT_LE( rd - bfg.conc_bfg_data.xvalues[idx_below], 0.0011 );
   EXPECT_LE( bfg.conc_bfg_data.xvalues[idx_above] - rd, 0.0011 );

   for ( int ss = 0; ss < bfg.conc_bfg_data.scanCount(); ss++ )
   {
      EXPECT_DOUBLE_EQ( bfg.conc_bfg_data.scanData[ss].rvalues[idx_below], 55.51 ) << "scan " << ss;
      EXPECT_DOUBLE_EQ( bfg.conc_bfg_data.scanData[ss].rvalues[idx_above], 0.0 ) << "scan " << ss;
   }
}

TEST_F( TestUSMathBF, RejectsInvalidDiffusionCoefficientsAcrossBothPaths )
{
   const double            bad_d[] = { -1.0e-5,
                                       std::numeric_limits<double>::quiet_NaN(),
                                       std::numeric_limits<double>::infinity(),
                                       -std::numeric_limits<double>::infinity() };

   US_SimulationParameters sp;
   US_DataIO::RawData      raw;
   makeRun( MENISCUS, 600.0, sp, raw );

   for ( const double d_val : bad_d )
   {
      SCOPED_TRACE( d_val );
      // Invalid coefficient on upper-layer component
      QList<US_CosedComponent> comps = components();
      comps[0].d_coeff               = d_val;
      US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
      EXPECT_TRUE( bfg.is_empty );
      EXPECT_FALSE( bfg.get_eigenvalues() );
      EXPECT_TRUE( bfg.eigenvalues.isEmpty() );

      double dens = 0.0, visc = 0.0, conc = 0.0;
      EXPECT_FALSE( bfg.calc_dens_visc( 6.15, 600.0, 293.15, dens, visc, conc ) );
      const double x1 = 6.15;
      double       da = BASE_DENS, va = BASE_VISC;
      EXPECT_FALSE( bfg.calc_dens_visc( 1, &x1, 600.0, 293.15, &da, &va ) );
      double s = 2.0e-13, d = 1.1e-6;
      EXPECT_FALSE( bfg.adjust_sd( 6.15, 600.0, s, d, 293.15, 0.74 ) );
      EXPECT_DOUBLE_EQ( bfg.calc_comp_conc( 6.15, 600.0, 293.15, comps[0] ), 0.0 );
      EXPECT_FALSE( bfg.calculate_gradient( sp, &raw ) );
      EXPECT_TRUE( bfg.dens_bfg_data.scanData.isEmpty() );

      // Invalid coefficient on lower-layer component
      QList<US_CosedComponent> lo_bad = components();
      lo_bad[1].d_coeff               = d_val;
      US_Math_BF::Band_Forming_Gradient bfg_lo( MENISCUS, BOTTOM, VOLUME, lo_bad, PATHLEN, ANGLE );
      EXPECT_TRUE( bfg_lo.is_empty );
      EXPECT_FALSE( bfg_lo.calculate_gradient( sp, &raw ) );

      // Mutating a previously valid gradient with precomputed eigenvalues and table
      US_Math_BF::Band_Forming_Gradient mutated = makeGradient();
      ASSERT_TRUE( mutated.calculate_gradient( sp, &raw ) );
      mutated.upper_comps[0].d_coeff = d_val;
      EXPECT_FALSE( mutated.get_eigenvalues() );
      EXPECT_FALSE( mutated.calc_dens_visc( 6.15, 300.0, 293.15, dens, visc, conc ) );
      EXPECT_FALSE( mutated.calc_dens_visc( 1, &x1, 300.0, 293.15, &da, &va ) );
      EXPECT_FALSE( mutated.adjust_sd( 6.15, 300.0, s, d, 293.15, 0.74 ) );
      EXPECT_DOUBLE_EQ( mutated.calc_comp_conc( 6.15, 300.0, 293.15, comps[0] ), 0.0 );
      EXPECT_FALSE( mutated.calculate_gradient( sp, &raw ) );
      EXPECT_EQ( mutated.active_modes( 300.0, 293.15 ), 0 );

      double itd[1] = { BASE_DENS }, itv[1] = { BASE_VISC }, itc[1] = { 0.0 };
      mutated.interpolateCCodiff( 1, &x1, 300.0, 293.15, itd, itv, itc );
      EXPECT_DOUBLE_EQ( itd[0], BASE_DENS );
      EXPECT_DOUBLE_EQ( itv[0], BASE_VISC );
      EXPECT_DOUBLE_EQ( itc[0], 0.0 );

      // External component with invalid d_coeff passed to calc_comp_conc on a valid gradient
      US_Math_BF::Band_Forming_Gradient valid = makeGradient();
      EXPECT_DOUBLE_EQ( valid.calc_comp_conc( 6.15, 300.0, 293.15, comps[0] ), 0.0 );
   }

   // Valid zero and positive diffusion coefficients remain fully supported
   for ( const double good_d : { 0.0, 1.8e-5 } )
   {
      QList<US_CosedComponent> comps = components();
      comps[0].d_coeff               = good_d;
      US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
      EXPECT_FALSE( bfg.is_empty );
      double dens = 0.0, visc = 0.0, conc = 0.0;
      EXPECT_TRUE( bfg.calc_dens_visc( 6.12, 300.0, 293.15, dens, visc, conc ) );
      EXPECT_TRUE( std::isfinite( dens ) && std::isfinite( visc ) && std::isfinite( conc ) );
      EXPECT_TRUE( bfg.calculate_gradient( sp, &raw ) );
      EXPECT_GT( bfg.dens_bfg_data.scanCount(), 1 );
   }
}

TEST_F( TestUSMathBF, ZeroVolumeOverlayContributesNothingAcrossBothPaths )
{
   US_SimulationParameters sp;
   US_DataIO::RawData      raw;
   makeRun( MENISCUS, 600.0, sp, raw );
   sp.band_volume = 0.0;

   // Upper-layer diffusing (55.51 M H2O) and stationary cases
   for ( const double d_val : { 1.8e-5, 0.0 } )
   {
      SCOPED_TRACE( d_val );
      QList<US_CosedComponent> comps = components();
      comps[0].d_coeff               = d_val;
      US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, 0.0, comps, PATHLEN, ANGLE );
      ASSERT_FALSE( bfg.is_empty );
      EXPECT_DOUBLE_EQ( bfg.overlay_thickness, 0.0 );
      EXPECT_FALSE( bfg.needs_eigenvalues() );

      for ( const double tt : { 0.0, 2.0, 300.0 } )
      {
         for ( const double xx : { MENISCUS, MENISCUS + 1.0e-4, 6.5, BOTTOM } )
         {
            double dens = 0.0, visc = 0.0, conc = 0.0;
            ASSERT_TRUE( bfg.calc_dens_visc( xx, tt, 293.15, dens, visc, conc ) );
            EXPECT_DOUBLE_EQ( conc, 0.0 ) << "t " << tt << " x " << xx;
            EXPECT_DOUBLE_EQ( dens, BASE_DENS ) << "t " << tt << " x " << xx;
            EXPECT_DOUBLE_EQ( visc, BASE_VISC ) << "t " << tt << " x " << xx;
            EXPECT_DOUBLE_EQ( bfg.calc_comp_conc( xx, tt, 293.15, comps[0] ), 0.0 );
            EXPECT_DOUBLE_EQ( bfg.calc_comp_conc( xx, tt, 293.15, comps[1] ), 1.0 );
         }
      }

      ASSERT_TRUE( bfg.calculate_gradient( sp, &raw ) );
      ASSERT_GT( bfg.conc_bfg_data.scanCount(), 1 );
      EXPECT_DOUBLE_EQ( bfg.conc_bfg_data.scanData[0].rvalues[0], 0.0 );

      const double xs[3] = { MENISCUS, MENISCUS + 1.0e-4, 6.5 };
      for ( const double tt : { 0.0, 2.0, 300.0 } )
      {
         double itd[3] = { BASE_DENS, BASE_DENS, BASE_DENS };
         double itv[3] = { BASE_VISC, BASE_VISC, BASE_VISC };
         double itc[3] = { 0.0, 0.0, 0.0 };
         bfg.interpolateCCodiff( 3, xs, tt, 293.15, itd, itv, itc );
         for ( int ii = 0; ii < 3; ii++ )
         {
            EXPECT_DOUBLE_EQ( itc[ii], 0.0 ) << "t " << tt << " x " << xs[ii];
            EXPECT_DOUBLE_EQ( itd[ii], BASE_DENS ) << "t " << tt << " x " << xs[ii];
            EXPECT_DOUBLE_EQ( itv[ii], BASE_VISC ) << "t " << tt << " x " << xs[ii];
         }
      }
   }

   // Absent overlay preserves lower-only, uniform, and lower part of split components
   US_CosedComponent h2o = components()[0];
   US_CosedComponent d2o = components()[1];

   US_CosedComponent sucrose;
   sucrose.name          = "Sucrose";
   sucrose.conc          = 0.5;
   sucrose.overlaying    = false;
   sucrose.s_coeff       = 0.0;
   sucrose.d_coeff       = 4.5e-6;
   sucrose.dens_coeff[0] = BASE_DENS;
   sucrose.visc_coeff[0] = BASE_VISC;
   sucrose.dens_coeff[2] = 0.13;
   sucrose.visc_coeff[2] = 0.25;

   US_CosedComponent nacl_lo;
   nacl_lo.name              = "NaCl";
   nacl_lo.conc              = 0.15;
   nacl_lo.overlaying        = false;
   nacl_lo.s_coeff           = 0.0;
   nacl_lo.d_coeff           = 1.5e-5;
   nacl_lo.dens_coeff[0]     = BASE_DENS;
   nacl_lo.visc_coeff[0]     = BASE_VISC;
   nacl_lo.dens_coeff[2]     = 0.04;
   nacl_lo.visc_coeff[2]     = 0.01;
   US_CosedComponent nacl_up = nacl_lo;
   nacl_up.overlaying        = true;

   US_CosedComponent kcl_lo;
   kcl_lo.name              = "KCl";
   kcl_lo.conc              = 0.1;
   kcl_lo.overlaying        = false;
   kcl_lo.s_coeff           = 0.0;
   kcl_lo.d_coeff           = 1.9e-5;
   kcl_lo.dens_coeff[0]     = BASE_DENS;
   kcl_lo.visc_coeff[0]     = BASE_VISC;
   kcl_lo.dens_coeff[2]     = 0.03;
   kcl_lo.visc_coeff[2]     = 0.005;
   US_CosedComponent kcl_up = kcl_lo;
   kcl_up.conc              = 0.4;
   kcl_up.overlaying        = true;

   const double             expected_conc = 0.5 + 0.15 + 0.1;
   const double             expected_dens = BASE_DENS + 0.13 * 0.5 + 0.04 * 0.15 + 0.03 * 0.1;
   const double             expected_visc = BASE_VISC + 0.25 * 0.5 + 0.01 * 0.15 + 0.005 * 0.1;

   QList<US_CosedComponent> mixed = QList<US_CosedComponent>() << h2o << d2o << sucrose << nacl_lo << nacl_up << kcl_lo << kcl_up;
   US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, 0.0, mixed, PATHLEN, ANGLE );
   ASSERT_FALSE( bfg.is_empty );
   ASSERT_TRUE( bfg.calculate_gradient( sp, &raw ) );

   const double xs[2] = { MENISCUS, 6.5 };
   for ( const double tt : { 0.0, 2.0, 300.0 } )
   {
      double itd[2] = { BASE_DENS, BASE_DENS };
      double itv[2] = { BASE_VISC, BASE_VISC };
      double itc[2] = { 0.0, 0.0 };
      bfg.interpolateCCodiff( 2, xs, tt, 293.15, itd, itv, itc );
      for ( int ii = 0; ii < 2; ii++ )
      {
         double dd = 0.0, vv = 0.0, cc = 0.0;
         ASSERT_TRUE( bfg.calc_dens_visc( xs[ii], tt, 293.15, dd, vv, cc ) );
         EXPECT_NEAR( cc, expected_conc, 1.0e-12 );
         EXPECT_NEAR( dd, expected_dens, 1.0e-12 );
         EXPECT_NEAR( vv, expected_visc, 1.0e-12 );
         EXPECT_NEAR( itc[ii], expected_conc, 1.0e-12 );
         EXPECT_NEAR( itd[ii], expected_dens, 1.0e-12 );
         EXPECT_NEAR( itv[ii], expected_visc, 1.0e-12 );
      }
   }
}

TEST_F( TestUSMathBF, PreservesStationaryLayerBoundaryAcrossOffGridInterface )
{
   US_SimulationParameters sp;
   US_DataIO::RawData      raw;
   makeRun( MENISCUS, 600.0, sp, raw );
   sp.meshType = US_SimulationParameters::ASTFVM;

   // Stationary-only H2O with nonlinear polynomial coefficients
   QList<US_CosedComponent> stat_comps = components();
   stat_comps[0].d_coeff               = 0.0;
   stat_comps[0].dens_coeff[1]         = -2.0e-4;
   stat_comps[0].dens_coeff[3]         = 1.0e-5;
   stat_comps[0].visc_coeff[1]         = -5.0e-4;
   stat_comps[0].visc_coeff[3]         = 2.0e-5;

   US_Math_BF::Band_Forming_Gradient stat_bfg( MENISCUS, BOTTOM, VOLUME, stat_comps, PATHLEN, ANGLE );
   ASSERT_TRUE( stat_bfg.calculate_gradient( sp, &raw ) );

   const double rd    = stat_bfg.meniscus + stat_bfg.overlay_thickness;
   int          idx_k = -1;
   for ( int ii = 0; ii < stat_bfg.dens_bfg_data.pointCount(); ii++ )
   {
      if ( stat_bfg.dens_bfg_data.xvalues[ii] > rd )
      {
         idx_k = ii;
         break;
      }
   }
   ASSERT_GT( idx_k, 0 );
   const double xm = stat_bfg.dens_bfg_data.xvalues[idx_k - 1];
   const double xk = stat_bfg.dens_bfg_data.xvalues[idx_k];
   ASSERT_LT( xm, rd );
   ASSERT_LT( rd, xk );

   // Query points strictly inside the straddling interval [xm, xk] on both sides of rd
   const double x_left    = 0.5 * ( xm + rd );
   const double x_right   = 0.5 * ( rd + xk );
   const double probes[3] = { x_left, rd, x_right };

   // Verify stationary-only exact match (including at 6.1465 cm when inside the overlay)
   double       itd[3] = { BASE_DENS, BASE_DENS, BASE_DENS };
   double       itv[3] = { BASE_VISC, BASE_VISC, BASE_VISC };
   double       itc[3] = { 0.0, 0.0, 0.0 };
   stat_bfg.interpolateCCodiff( 3, probes, 300.0, 293.15, itd, itv, itc );
   double itd2[3] = { BASE_DENS, BASE_DENS, BASE_DENS };
   double itv2[3] = { BASE_VISC, BASE_VISC, BASE_VISC };
   stat_bfg.interpolateCCodiff( 3, probes, 300.0, 293.15, itd2, itv2 );

   for ( int ii = 0; ii < 3; ii++ )
   {
      double dd = 0.0, vv = 0.0, cc = 0.0;
      ASSERT_TRUE( stat_bfg.calc_dens_visc( probes[ii], 300.0, 293.15, dd, vv, cc ) );
      EXPECT_NEAR( itc[ii], cc, 1.0e-12 ) << "probe " << ii;
      EXPECT_NEAR( itd[ii], dd, 1.0e-12 ) << "probe " << ii;
      EXPECT_NEAR( itv[ii], vv, 1.0e-12 ) << "probe " << ii;
      EXPECT_DOUBLE_EQ( itd2[ii], itd[ii] );
      EXPECT_DOUBLE_EQ( itv2[ii], itv[ii] );
   }
   EXPECT_NEAR( itc[0], 55.51, 1.0e-12 );
   EXPECT_NEAR( itc[1], 55.51, 1.0e-12 );
   EXPECT_NEAR( itc[2], 0.0, 1.0e-12 );

   // Explicitly check 6.1465 cm if it sits inside the straddling overlay half
   if ( xm < 6.1465 && 6.1465 <= rd )
   {
      const double x_ref  = 6.1465;
      double       rd1[1] = { BASE_DENS }, rv1[1] = { BASE_VISC }, rc1[1] = { 0.0 };
      stat_bfg.interpolateCCodiff( 1, &x_ref, 300.0, 293.15, rd1, rv1, rc1 );
      EXPECT_NEAR( rc1[0], 55.51, 1.0e-12 );
   }

   // Externally loaded stationary table via load_data() (no eigenvalues)
   US_Math_BF::Band_Forming_Gradient stat_loaded( MENISCUS, BOTTOM, VOLUME, stat_comps, PATHLEN, ANGLE );
   stat_loaded.simparms = sp;
   stat_loaded.load_data( &stat_bfg.dens_bfg_data, &stat_bfg.visc_bfg_data, &stat_bfg.conc_bfg_data );
   ASSERT_FALSE( stat_loaded.is_empty );
   ASSERT_TRUE( stat_loaded.eigenvalues.isEmpty() );
   double ldd[3] = { BASE_DENS, BASE_DENS, BASE_DENS };
   double lvv[3] = { BASE_VISC, BASE_VISC, BASE_VISC };
   double lcc[3] = { 0.0, 0.0, 0.0 };
   stat_loaded.interpolateCCodiff( 3, probes, 300.0, 293.15, ldd, lvv, lcc );
   for ( int ii = 0; ii < 3; ii++ )
   {
      EXPECT_DOUBLE_EQ( ldd[ii], itd[ii] );
      EXPECT_DOUBLE_EQ( lvv[ii], itv[ii] );
      EXPECT_DOUBLE_EQ( lcc[ii], itc[ii] );
   }

   // Mixed stationary + diffusing components with nonlinear polynomials (sqrt(c), c, c^2, c^3, c^4)
   US_CosedComponent sucrose;
   sucrose.name          = "Sucrose";
   sucrose.conc          = 0.5;
   sucrose.overlaying    = false;
   sucrose.s_coeff       = 0.0;
   sucrose.d_coeff       = 4.5e-6;
   sucrose.dens_coeff[0] = BASE_DENS;
   sucrose.visc_coeff[0] = BASE_VISC;
   sucrose.dens_coeff[1] = 0.004;
   sucrose.dens_coeff[2] = 0.13;
   sucrose.dens_coeff[3] = 0.01;
   sucrose.dens_coeff[4] = 0.002;
   sucrose.visc_coeff[1] = 0.006;
   sucrose.visc_coeff[2] = 0.25;
   sucrose.visc_coeff[3] = 0.03;
   sucrose.visc_coeff[4] = 0.005;

   US_CosedComponent d2o = stat_comps[1];
   US_CosedComponent nacl_lo;
   nacl_lo.name              = "NaCl";
   nacl_lo.conc              = 0.15;
   nacl_lo.overlaying        = false;
   nacl_lo.s_coeff           = 0.0;
   nacl_lo.d_coeff           = 1.5e-5;
   nacl_lo.dens_coeff[0]     = BASE_DENS;
   nacl_lo.visc_coeff[0]     = BASE_VISC;
   nacl_lo.dens_coeff[2]     = 0.04;
   nacl_lo.visc_coeff[2]     = 0.01;
   US_CosedComponent nacl_up = nacl_lo;
   nacl_up.overlaying        = true;

   QList<US_CosedComponent> diff_only_comps = QList<US_CosedComponent>() << d2o << sucrose << nacl_lo << nacl_up;
   QList<US_CosedComponent> mixed_comps     = QList<US_CosedComponent>() << stat_comps[0] << d2o << sucrose << nacl_lo << nacl_up;
   US_Math_BF::Band_Forming_Gradient diff_bfg( MENISCUS, BOTTOM, VOLUME, diff_only_comps, PATHLEN, ANGLE );
   US_Math_BF::Band_Forming_Gradient mixed_bfg( MENISCUS, BOTTOM, VOLUME, mixed_comps, PATHLEN, ANGLE );
   ASSERT_TRUE( diff_bfg.calculate_gradient( sp, &raw ) );
   ASSERT_TRUE( mixed_bfg.calculate_gradient( sp, &raw ) );

   double dd_diff[3] = { BASE_DENS, BASE_DENS, BASE_DENS };
   double vv_diff[3] = { BASE_VISC, BASE_VISC, BASE_VISC };
   double cc_diff[3] = { 0.0, 0.0, 0.0 };
   diff_bfg.interpolateCCodiff( 3, probes, 300.0, 293.15, dd_diff, vv_diff, cc_diff );

   double dd_mix[3] = { BASE_DENS, BASE_DENS, BASE_DENS };
   double vv_mix[3] = { BASE_VISC, BASE_VISC, BASE_VISC };
   double cc_mix[3] = { 0.0, 0.0, 0.0 };
   mixed_bfg.interpolateCCodiff( 3, probes, 300.0, 293.15, dd_mix, vv_mix, cc_mix );

   // Polynomial composition: mixed - diffusing_only equals exact stationary increment on each side
   for ( int ii = 0; ii < 3; ii++ )
   {
      EXPECT_NEAR( dd_mix[ii] - dd_diff[ii], itd[ii] - BASE_DENS, 1.0e-12 ) << "probe " << ii;
      EXPECT_NEAR( vv_mix[ii] - vv_diff[ii], itv[ii] - BASE_VISC, 1.0e-12 ) << "probe " << ii;
      EXPECT_NEAR( cc_mix[ii] - cc_diff[ii], itc[ii], 1.0e-12 ) << "probe " << ii;

      // Agreement with direct analytical evaluation (smooth diffusing part interpolated over 0.001 cm grid)
      double ref_d = 0.0, ref_v = 0.0, ref_c = 0.0;
      ASSERT_TRUE( mixed_bfg.calc_dens_visc( probes[ii], 300.0, 293.15, ref_d, ref_v, ref_c ) );
      EXPECT_NEAR( dd_mix[ii], ref_d, 1.0e-4 ) << "probe " << ii;
      EXPECT_NEAR( vv_mix[ii], ref_v, 1.0e-4 ) << "probe " << ii;
      EXPECT_NEAR( cc_mix[ii], ref_c, 1.0e-4 ) << "probe " << ii;
   }

   // Externally loaded mixed table via load_data() matches identically
   US_Math_BF::Band_Forming_Gradient mixed_loaded( MENISCUS, BOTTOM, VOLUME, mixed_comps, PATHLEN, ANGLE );
   mixed_loaded.simparms = sp;
   mixed_loaded.load_data( &mixed_bfg.dens_bfg_data, &mixed_bfg.visc_bfg_data, &mixed_bfg.conc_bfg_data );
   ASSERT_FALSE( mixed_loaded.is_empty );
   double lm_d[3] = { BASE_DENS, BASE_DENS, BASE_DENS };
   double lm_v[3] = { BASE_VISC, BASE_VISC, BASE_VISC };
   double lm_c[3] = { 0.0, 0.0, 0.0 };
   mixed_loaded.interpolateCCodiff( 3, probes, 300.0, 293.15, lm_d, lm_v, lm_c );
   for ( int ii = 0; ii < 3; ii++ )
   {
      EXPECT_DOUBLE_EQ( lm_d[ii], dd_mix[ii] );
      EXPECT_DOUBLE_EQ( lm_v[ii], vv_mix[ii] );
      EXPECT_DOUBLE_EQ( lm_c[ii], cc_mix[ii] );
   }

   // Stationary lower-dominant split component (0.5 M lower, 0.1 M overlay -> lower_comps with offset = 0.1, conc = 0.4)
   US_CosedComponent offset_lo;
   offset_lo.name                              = "OffsetSalt";
   offset_lo.conc                              = 0.5;
   offset_lo.overlaying                        = false;
   offset_lo.s_coeff                           = 0.0;
   offset_lo.d_coeff                           = 0.0;
   offset_lo.dens_coeff[0]                     = BASE_DENS;
   offset_lo.visc_coeff[0]                     = BASE_VISC;
   offset_lo.dens_coeff[2]                     = 0.05;
   offset_lo.visc_coeff[2]                     = 0.02;
   US_CosedComponent offset_up                 = offset_lo;
   offset_up.conc                              = 0.1;
   offset_up.overlaying                        = true;
   QList<US_CosedComponent>          off_comps = QList<US_CosedComponent>() << d2o << offset_lo << offset_up;
   US_Math_BF::Band_Forming_Gradient off_bfg( MENISCUS, BOTTOM, VOLUME, off_comps, PATHLEN, ANGLE );
   ASSERT_EQ( off_bfg.lower_comps.size(), 1 );
   ASSERT_TRUE( off_bfg.calculate_gradient( sp, &raw ) );
   double od[3] = { BASE_DENS, BASE_DENS, BASE_DENS };
   double ov[3] = { BASE_VISC, BASE_VISC, BASE_VISC };
   double oc[3] = { 0.0, 0.0, 0.0 };
   off_bfg.interpolateCCodiff( 3, probes, 300.0, 293.15, od, ov, oc );
   EXPECT_NEAR( oc[0], 0.1, 1.0e-12 );
   EXPECT_NEAR( oc[1], 0.1, 1.0e-12 );
   EXPECT_NEAR( oc[2], 0.5, 1.0e-12 );
   EXPECT_NEAR( od[0], BASE_DENS + 0.05 * 0.1, 1.0e-12 );
   EXPECT_NEAR( od[2], BASE_DENS + 0.05 * 0.5, 1.0e-12 );
   EXPECT_NEAR( ov[0], BASE_VISC + 0.02 * 0.1, 1.0e-12 );
   EXPECT_NEAR( ov[2], BASE_VISC + 0.02 * 0.5, 1.0e-12 );
}

TEST_F( TestUSMathBF, LoadDataValidatesCoordinatesAcrossAllThreeTables )
{
   US_Math_BF::Band_Forming_Gradient ref = makeGradient();
   US_SimulationParameters           sp;
   US_DataIO::RawData                raw;
   makeRun( MENISCUS, 600.0, sp, raw );
   ASSERT_TRUE( ref.calculate_gradient( sp, &raw ) );
   ASSERT_GT( ref.dens_bfg_data.scanCount(), 2 );
   ASSERT_GT( ref.dens_bfg_data.pointCount(), 5 );

   QList<US_CosedComponent>          comps = components();

   // Matching tables are accepted
   US_Math_BF::Band_Forming_Gradient ok( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   ok.simparms = sp;
   ok.load_data( &ref.dens_bfg_data, &ref.visc_bfg_data, &ref.conc_bfg_data );
   EXPECT_FALSE( ok.is_empty );
   EXPECT_EQ( ok.dens_bfg_data.pointCount(), ref.dens_bfg_data.pointCount() );

   const double xs[2]    = { 6.15, 6.4 };
   double       d_ref[2] = { BASE_DENS, BASE_DENS }, v_ref[2] = { BASE_VISC, BASE_VISC }, c_ref[2] = { 0.0, 0.0 };
   double       d_ok[2] = { BASE_DENS, BASE_DENS }, v_ok[2] = { BASE_VISC, BASE_VISC }, c_ok[2] = { 0.0, 0.0 };
   ref.interpolateCCodiff( 2, xs, 300.0, 293.15, d_ref, v_ref, c_ref );
   ok.interpolateCCodiff( 2, xs, 300.0, 293.15, d_ok, v_ok, c_ok );
   for ( int ii = 0; ii < 2; ii++ )
   {
      EXPECT_DOUBLE_EQ( d_ok[ii], d_ref[ii] );
      EXPECT_DOUBLE_EQ( v_ok[ii], v_ref[ii] );
      EXPECT_DOUBLE_EQ( c_ok[ii], c_ref[ii] );
   }

   // Isolated radial coordinate mismatch (shifted or non-finite)
   for ( const double bad_shift : { 0.01, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity() } )
   {
      US_DataIO::RawData bad_visc              = ref.visc_bfg_data;
      bad_visc.xvalues[3]                      = std::isfinite( bad_shift ) ? bad_visc.xvalues[3] + bad_shift : bad_shift;
      US_Math_BF::Band_Forming_Gradient loaded = ok;
      loaded.load_data( &ref.dens_bfg_data, &bad_visc, &ref.conc_bfg_data );
      EXPECT_TRUE( loaded.is_empty );
      EXPECT_TRUE( loaded.dens_bfg_data.scanData.isEmpty() );
      EXPECT_TRUE( loaded.visc_bfg_data.scanData.isEmpty() );
      EXPECT_TRUE( loaded.conc_bfg_data.scanData.isEmpty() );

      US_DataIO::RawData bad_conc = ref.conc_bfg_data;
      bad_conc.xvalues[3]         = std::isfinite( bad_shift ) ? bad_conc.xvalues[3] + bad_shift : bad_shift;
      loaded                      = ok;
      loaded.load_data( &ref.dens_bfg_data, &ref.visc_bfg_data, &bad_conc );
      EXPECT_TRUE( loaded.is_empty );
      EXPECT_TRUE( loaded.dens_bfg_data.scanData.isEmpty() );
   }

   // Isolated scan time mismatch (shifted or non-finite)
   for ( const double bad_shift : { 1.0, std::numeric_limits<double>::quiet_NaN(), -std::numeric_limits<double>::infinity() } )
   {
      US_DataIO::RawData bad_visc              = ref.visc_bfg_data;
      bad_visc.scanData[1].seconds             = std::isfinite( bad_shift ) ? bad_visc.scanData[1].seconds + bad_shift : bad_shift;
      US_Math_BF::Band_Forming_Gradient loaded = ok;
      loaded.load_data( &ref.dens_bfg_data, &bad_visc, &ref.conc_bfg_data );
      EXPECT_TRUE( loaded.is_empty );
      EXPECT_TRUE( loaded.dens_bfg_data.scanData.isEmpty() );
      EXPECT_TRUE( loaded.visc_bfg_data.scanData.isEmpty() );
      EXPECT_TRUE( loaded.conc_bfg_data.scanData.isEmpty() );

      US_DataIO::RawData bad_conc  = ref.conc_bfg_data;
      bad_conc.scanData[1].seconds = std::isfinite( bad_shift ) ? bad_conc.scanData[1].seconds + bad_shift : bad_shift;
      loaded                       = ok;
      loaded.load_data( &ref.dens_bfg_data, &ref.visc_bfg_data, &bad_conc );
      EXPECT_TRUE( loaded.is_empty );
      EXPECT_TRUE( loaded.dens_bfg_data.scanData.isEmpty() );
   }
}

TEST_F( TestUSMathBF, TableInsertsOneSecondScanWithoutChangingDt )
{
   for ( const double vol : { VOLUME, 0.001 } )
   {
      SCOPED_TRACE( vol );
      QList<US_CosedComponent>          comps = components();
      US_Math_BF::Band_Forming_Gradient bfg( MENISCUS, BOTTOM, vol, comps, PATHLEN, ANGLE );
      bfg.get_eigenvalues();

      // Exact multiple of dt (10.0 s) still reaches duration after inserting the 1.0 s scan
      {
         US_SimulationParameters sp;
         US_DataIO::RawData      raw;
         makeRun( MENISCUS, 10.0, sp, raw );
         sp.band_volume = vol;
         ASSERT_TRUE( bfg.calculate_gradient( sp, &raw ) );
         EXPECT_DOUBLE_EQ( bfg.dt, 5.0 );
         ASSERT_GE( bfg.dens_bfg_data.scanCount(), 4 );
         EXPECT_LT( bfg.dens_bfg_data.scanData[0].seconds, 1.0 );
         EXPECT_DOUBLE_EQ( bfg.dens_bfg_data.scanData[1].seconds, 1.0 );
         EXPECT_NEAR( bfg.dens_bfg_data.scanData[2].seconds, bfg.dens_bfg_data.scanData[0].seconds + bfg.dt, 1.0e-12 );
         EXPECT_GE( bfg.dens_bfg_data.scanData.last().seconds, 10.0 );
         for ( int ss = 1; ss < bfg.dens_bfg_data.scanCount(); ss++ )
         {
            EXPECT_GT( bfg.dens_bfg_data.scanData[ss].seconds, bfg.dens_bfg_data.scanData[ss - 1].seconds );
         }
         // The 1.0 s scan is evaluated with the eigenfunction series, not the initial step
         double max_step_diff = 0.0;
         for ( int jj = 0; jj < bfg.conc_bfg_data.pointCount(); jj++ )
         {
            max_step_diff =
               qMax( max_step_diff, fabs( bfg.conc_bfg_data.scanData[1].rvalues[jj] - bfg.conc_bfg_data.scanData[0].rvalues[jj] ) );
         }
         EXPECT_GT( max_step_diff, 1.0 );

         // Early-time interpolation at t = 2.0 s, including off-grid radii spanning the interface
         std::vector<double> probes;
         const int           n_probe = 121;
         for ( int ii = 0; ii < n_probe; ii++ )
         {
            probes.push_back( MENISCUS + ( ii + 0.37 ) * 0.0005 );
         }
         std::vector<double> d2( n_probe, BASE_DENS ), v2( n_probe, BASE_VISC );
         std::vector<double> d3( n_probe, BASE_DENS ), v3( n_probe, BASE_VISC ), c3( n_probe, 0.0 );
         bfg.interpolateCCodiff( n_probe, probes.data(), 2.0, 293.15, d2.data(), v2.data() );
         bfg.interpolateCCodiff( n_probe, probes.data(), 2.0, 293.15, d3.data(), v3.data(), c3.data() );

         // Compare against direct eigenfunction evaluation
         double max_err_c_new = 0.0;
         for ( int ii = 0; ii < n_probe; ii++ )
         {
            EXPECT_DOUBLE_EQ( d2[ii], d3[ii] );
            EXPECT_DOUBLE_EQ( v2[ii], v3[ii] );

            double ref_d = 0.0, ref_v = 0.0, ref_c = 0.0;
            ASSERT_TRUE( bfg.calc_dens_visc( probes[ii], 2.0, 293.15, ref_d, ref_v, ref_c ) );
            max_err_c_new = qMax( max_err_c_new, fabs( c3[ii] - ref_c ) );
         }
         const double max_allowed_err_c = ( vol == VOLUME ) ? 2.5 : 3.5;
         EXPECT_LT( max_err_c_new, max_allowed_err_c );

         // Independent { x, c } at t = 2.0 s and 293.15 K around the interface: finite-volume solution
         //  of the radial diffusion equation with no flux at both ends (NumPy, exact in time,
         //  Richardson-extrapolated in the radial spacing; no Bessel functions), good to 1e-7
         const double ref_wide[4][2] = {
            { 6.13525, 50.67343697 }, { 6.14415, 34.50680179 }, { 6.14735, 26.26457189 }, { 6.15565, 8.20948635 }
         };
         const double ref_narrow[4][2] = {
            { 6.10045, 15.94354336 }, { 6.10255, 15.29031861 }, { 6.10455, 13.91450607 }, { 6.11035, 7.83840084 }
         };
         for ( const auto& rr : ( vol == VOLUME ) ? ref_wide : ref_narrow )
         {
            double dens = 0.0, visc = 0.0, conc = 0.0;
            ASSERT_TRUE( bfg.calc_dens_visc( rr[0], 2.0, 293.15, dens, visc, conc ) );
            EXPECT_NEAR( conc, rr[1], 1.0e-6 ) << "x " << rr[0];

            double di = BASE_DENS, vi = BASE_VISC, ci = 0.0;
            bfg.interpolateCCodiff( 1, &rr[0], 2.0, 293.15, &di, &vi, &ci );
            EXPECT_NEAR( ci, rr[1], max_allowed_err_c ) << "x " << rr[0];
         }
      }

      // Short run with duration < 1.0 s emits no duplicate or 1.0 s scan
      {
         US_SimulationParameters sp;
         US_DataIO::RawData      raw;
         makeRun( MENISCUS, 0.5, sp, raw );
         sp.band_volume = vol;
         ASSERT_TRUE( bfg.calculate_gradient( sp, &raw ) );
         ASSERT_EQ( bfg.dens_bfg_data.scanCount(), 2 );
         EXPECT_LT( bfg.dens_bfg_data.scanData[0].seconds, 1.0 );
         EXPECT_NEAR( bfg.dens_bfg_data.scanData[1].seconds, bfg.dens_bfg_data.scanData[0].seconds + bfg.dt, 1.0e-12 );
         EXPECT_GE( bfg.dens_bfg_data.scanData.last().seconds, 0.5 );
      }
   }

   // Ramping temperature across [0, 10] s interpolates properly at the inserted 1.0 s scan
   {
      US_Math_BF::Band_Forming_Gradient bfg = makeGradient();
      US_SimulationParameters           sp;
      US_DataIO::RawData                raw;
      makeRun( MENISCUS, 10.0, sp, raw );
      raw.scanData[0].seconds     = 0.0;
      raw.scanData[0].temperature = 15.0;
      raw.scanData[1].seconds     = 10.0;
      raw.scanData[1].temperature = 25.0;
      raw.scanData.removeLast();
      ASSERT_TRUE( bfg.calculate_gradient( sp, &raw ) );
      ASSERT_GE( bfg.dens_bfg_data.scanCount(), 4 );
      EXPECT_DOUBLE_EQ( bfg.dens_bfg_data.scanData[1].seconds, 1.0 );
      EXPECT_NEAR( bfg.dens_bfg_data.scanData[1].temperature, 16.0, 1.0e-12 );
      for ( int ss = 1; ss < bfg.dens_bfg_data.scanCount(); ss++ )
      {
         EXPECT_GT( bfg.dens_bfg_data.scanData[ss].seconds, bfg.dens_bfg_data.scanData[ss - 1].seconds );
      }
   }
}

TEST_F( TestUSMathBF, CalculateGradientRejectsNonFiniteScanTemperatures )
{
   US_SimulationParameters sp;
   US_DataIO::RawData      raw;
   makeRun( MENISCUS, 600.0, sp, raw );

   const double bad_temps[] = { std::numeric_limits<double>::quiet_NaN(),
                                std::numeric_limits<double>::infinity(),
                                -std::numeric_limits<double>::infinity(),
                                -300.0 };

   // Fresh gradient stays empty and rejects every bad temperature without poisoning subsequent valid calls
   for ( const double bad_t : bad_temps )
   {
      US_Math_BF::Band_Forming_Gradient bfg = makeGradient();
      US_DataIO::RawData                bad = raw;
      bad.scanData[1].temperature           = bad_t;
      EXPECT_FALSE( bfg.calculate_gradient( sp, &bad ) ) << "temp " << bad_t;
      EXPECT_TRUE( bfg.dens_bfg_data.scanData.isEmpty() );
      EXPECT_TRUE( bfg.visc_bfg_data.scanData.isEmpty() );
      EXPECT_TRUE( bfg.conc_bfg_data.scanData.isEmpty() );
      EXPECT_FALSE( bfg.is_suitable( MENISCUS, BOTTOM, VOLUME, PATHLEN, ANGLE, components(), 600 ) );
   }

   // Existing valid gradient is left untouched when a later call has an invalid scan temperature
   US_Math_BF::Band_Forming_Gradient valid = makeGradient();
   ASSERT_TRUE( valid.calculate_gradient( sp, &raw ) );
   const US_Math_BF::Band_Forming_Gradient before = valid;
   const int                               scans  = valid.dens_bfg_data.scanCount();
   for ( const double bad_t : bad_temps )
   {
      US_DataIO::RawData bad      = raw;
      bad.scanData[1].temperature = bad_t;
      US_SimulationParameters sp2 = sp;
      sp2.temperature             = 25.0;
      EXPECT_FALSE( valid.calculate_gradient( sp2, &bad ) ) << "temp " << bad_t;
      EXPECT_EQ( valid.dens_bfg_data.scanCount(), scans );
      EXPECT_TRUE( valid == before );
      EXPECT_DOUBLE_EQ( valid.simparms.temperature, sp.temperature );
   }

   // A valid gradient computed right after rejected temperatures still matches a clean run
   US_Math_BF::Band_Forming_Gradient after = makeGradient();
   ASSERT_TRUE( after.calculate_gradient( sp, &raw ) );
   EXPECT_TRUE( after == before );
   EXPECT_DOUBLE_EQ( after.conc_bfg_data.scanData[1].rvalues[5], before.conc_bfg_data.scanData[1].rvalues[5] );
}

TEST_F( TestUSMathBF, LoadDataRejectsSingleRadiusTable )
{
   US_Math_BF::Band_Forming_Gradient ref = makeGradient();
   US_SimulationParameters           sp;
   US_DataIO::RawData                raw;
   makeRun( MENISCUS, 600.0, sp, raw );
   ASSERT_TRUE( ref.calculate_gradient( sp, &raw ) );

   auto shrink_to_one_radius = []( US_DataIO::RawData rd )
   {
      rd.xvalues.resize( 1 );
      for ( US_DataIO::Scan& sc : rd.scanData )
      {
         sc.rvalues.resize( 1 );
      }
      return rd;
   };

   const US_DataIO::RawData          d1    = shrink_to_one_radius( ref.dens_bfg_data );
   const US_DataIO::RawData          v1    = shrink_to_one_radius( ref.visc_bfg_data );
   const US_DataIO::RawData          c1    = shrink_to_one_radius( ref.conc_bfg_data );
   QList<US_CosedComponent>          comps = components();
   US_Math_BF::Band_Forming_Gradient loaded( MENISCUS, BOTTOM, VOLUME, comps, PATHLEN, ANGLE );
   loaded.load_data( &d1, &v1, &c1 );
   EXPECT_TRUE( loaded.is_empty );
   EXPECT_TRUE( loaded.dens_bfg_data.scanData.isEmpty() );
   EXPECT_TRUE( loaded.visc_bfg_data.scanData.isEmpty() );
   EXPECT_TRUE( loaded.conc_bfg_data.scanData.isEmpty() );
}

// Both calc_dens_visc() overloads reject a non-finite radius, time or
//  temperature and leave every output as it was
TEST_F( TestUSMathBF, CalcDensViscRejectsNonFiniteInputs )
{
   US_Math_BF::Band_Forming_Gradient bfg   = makeGradient();
   const double                      xx    = 6.12;
   const double                      tt    = 60.0;
   const double                      TT    = 293.15;
   const double                      conc0 = 1.25;

   const double                      bad_values[] = { std::numeric_limits<double>::quiet_NaN(),
                                                      std::numeric_limits<double>::infinity(),
                                                      -std::numeric_limits<double>::infinity() };

   for ( const double bad : bad_values )
   {
      SCOPED_TRACE( bad );

      // Scalar overload: one non-finite argument at a time
      const double args[][3] = { { bad, tt, TT }, { xx, bad, TT }, { xx, tt, bad } };
      for ( const auto& aa : args )
      {
         double dens = BASE_DENS, visc = BASE_VISC, conc = conc0;
         EXPECT_FALSE( bfg.calc_dens_visc( aa[0], aa[1], aa[2], dens, visc, conc ) );
         EXPECT_DOUBLE_EQ( dens, BASE_DENS );
         EXPECT_DOUBLE_EQ( visc, BASE_VISC );
         EXPECT_DOUBLE_EQ( conc, conc0 );

         // Array overload with one element
         double dd[1] = { BASE_DENS };
         double vv[1] = { BASE_VISC };
         EXPECT_FALSE( bfg.calc_dens_visc( 1, &aa[0], aa[1], aa[2], dd, vv ) );
         EXPECT_DOUBLE_EQ( dd[0], BASE_DENS );
         EXPECT_DOUBLE_EQ( vv[0], BASE_VISC );
      }

      // A bad radius after a good one: the good one's outputs stay as they were
      const double xs[3] = { xx, bad, 6.20 };
      double       dd[3] = { BASE_DENS, BASE_DENS, BASE_DENS };
      double       vv[3] = { BASE_VISC, BASE_VISC, BASE_VISC };
      EXPECT_FALSE( bfg.calc_dens_visc( 3, xs, tt, TT, dd, vv ) );
      for ( int ii = 0; ii < 3; ii++ )
      {
         EXPECT_DOUBLE_EQ( dd[ii], BASE_DENS ) << "element " << ii;
         EXPECT_DOUBLE_EQ( vv[ii], BASE_VISC ) << "element " << ii;
      }

      // Time and temperature are checked also without any radius
      EXPECT_FALSE( bfg.calc_dens_visc( 0, nullptr, bad, TT, nullptr, nullptr ) );
      EXPECT_FALSE( bfg.calc_dens_visc( 0, nullptr, tt, bad, nullptr, nullptr ) );
   }

   // The rejected calls poisoned no cache
   double dens = 0.0, visc = 0.0, conc = 0.0;
   EXPECT_TRUE( bfg.calc_dens_visc( xx, tt, TT, dens, visc, conc ) );
   EXPECT_TRUE( std::isfinite( dens ) && std::isfinite( visc ) && std::isfinite( conc ) );
   EXPECT_NEAR( conc, 35.588366118956, 1.0e-8 );
   double dd[1] = { BASE_DENS };
   double vv[1] = { BASE_VISC };
   EXPECT_TRUE( bfg.calc_dens_visc( 1, &xx, tt, TT, dd, vv ) );
   EXPECT_DOUBLE_EQ( dd[0], dens );
   EXPECT_DOUBLE_EQ( vv[0], visc );
}
