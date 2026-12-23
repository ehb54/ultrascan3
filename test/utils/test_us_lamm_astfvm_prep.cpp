//! \file test_us_lamm_astfvm_prep.cpp
#include "qt_test_base.h"
#include "us_astfem_math.h"
#include "us_astfem_rsa.h"
#include "us_buffer.h"
#include "us_constants.h"
#include "us_dataIO.h"
#include "us_lamm_astfvm.h"
#include "us_math2.h"
#include "us_model.h"
#include "us_settings.h"
#include "us_simparms.h"

#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <thread>
#include <vector>

namespace
{

class ScopedWorkBaseDir
{
   public:
      explicit ScopedWorkBaseDir( const QString& path ) : previous_( US_Settings::workBaseDir() )
      {
         US_Settings::set_workBaseDir( path );
      }

      ~ScopedWorkBaseDir()
      {
         US_Settings::set_workBaseDir( previous_ );
      }

      ScopedWorkBaseDir( const ScopedWorkBaseDir& )            = delete;
      ScopedWorkBaseDir& operator=( const ScopedWorkBaseDir& ) = delete;

   private:
      QString previous_;
};

class ScopedDebugLevel
{
   public:
      explicit ScopedDebugLevel( int level ) : previous_( US_Settings::us_debug() )
      {
         US_Settings::set_us_debug( level );
      }

      ~ScopedDebugLevel()
      {
         US_Settings::set_us_debug( previous_ );
      }

      ScopedDebugLevel( const ScopedDebugLevel& )            = delete;
      ScopedDebugLevel& operator=( const ScopedDebugLevel& ) = delete;

   private:
      int previous_;
};

class ScopedTmpDir
{
   public:
      explicit ScopedTmpDir( const QString& path ) : previous_( US_Settings::tmpDir() )
      {
         US_Settings::set_tmpDir( path );
      }

      ~ScopedTmpDir()
      {
         US_Settings::set_tmpDir( previous_ );
      }

      ScopedTmpDir( const ScopedTmpDir& )            = delete;
      ScopedTmpDir& operator=( const ScopedTmpDir& ) = delete;

   private:
      QString previous_;
};

US_Model makeSingleModel( double s, double D, double conc = 1.0, double vbar20 = TYPICAL_VBAR )
{
   US_Model model;
   model.components.resize( 1 );
   US_Model::SimulationComponent& sc = model.components[0];
   sc.s                              = s;
   sc.D                              = D;
   sc.vbar20                         = vbar20;
   sc.f_f0                           = 0.0;
   sc.mw                             = 0.0;
   sc.f                              = 0.0;
   sc.signal_concentration           = conc;
   return model;
}

US_DataIO::RawData makeRawGrid( double meniscus, double bottom, double dr, const QVector<double>& scan_times, double rpm )
{
   US_DataIO::RawData rdata;
   rdata.type[0] = 'R';
   rdata.type[1] = 'A';
   std::memset( rdata.rawGUID, 0, sizeof( rdata.rawGUID ) );
   rdata.cell        = 1;
   rdata.channel     = 'S';
   rdata.description = "ASTFVM prep test";
   const int points  = static_cast<int>( ( bottom - meniscus + 1.0e-9 ) / dr ) + 1;
   for ( int ii = 0; ii < points; ii++ )
   {
      rdata.xvalues << meniscus + ii * dr;
   }
   for ( double ts : scan_times )
   {
      US_DataIO::Scan scan;
      scan.temperature = NORMAL_TEMP;
      scan.rpm         = rpm;
      scan.seconds     = ts;
      scan.omega2t     = 0.0;
      scan.wavelength  = 280.0;
      scan.plateau     = 0.0;
      scan.delta_r     = dr;
      scan.nz_stddev   = false;
      scan.rvalues.fill( 0.0, rdata.xvalues.size() );
      rdata.scanData << scan;
   }
   return rdata;
}

US_SimulationParameters makeSingleSpeedParams( double rpm,
                                               int    accel,
                                               int    duration_minutes,
                                               double meniscus = 5.8,
                                               double bottom   = 7.2,
                                               double dr       = 0.01 )
{
   US_SimulationParameters sp;
   sp.simpoints         = 100;
   sp.meshType          = US_SimulationParameters::ASTFVM;
   sp.gridType          = US_SimulationParameters::MOVING;
   sp.radial_resolution = dr;
   sp.meniscus          = meniscus;
   sp.bottom            = bottom;
   sp.bottom_position   = bottom;
   sp.temperature       = NORMAL_TEMP;
   sp.sim               = true;

   US_SimulationParameters::SpeedProfile& step = sp.speed_step[0];
   step.duration_hours                         = duration_minutes / 60;
   step.duration_minutes                       = duration_minutes % 60;
   step.delay_hours                            = 0;
   step.delay_minutes                          = 0.0;
   step.time_first                             = 0.0;
   step.time_last                              = duration_minutes * 60.0;
   step.rotorspeed                             = static_cast<int>( rpm );
   step.set_speed                              = static_cast<int>( rpm );
   step.avg_speed                              = rpm;
   step.acceleration                           = accel;
   step.acceleration_flag                      = true;
   return sp;
}

void expectAllFinite( const US_DataIO::RawData& rdata )
{
   for ( int ii = 0; ii < rdata.scanData.size(); ii++ )
   {
      for ( int jj = 0; jj < rdata.scanData[ii].rvalues.size(); jj++ )
      {
         ASSERT_TRUE( std::isfinite( rdata.scanData[ii].rvalues[jj] ) ) << "non-finite at scan " << ii << " point " << jj;
      }
   }
}

double minConc( const US_DataIO::RawData& rdata )
{
   double min_val = rdata.scanData[0].rvalues[0];
   for ( int ii = 0; ii < rdata.scanData.size(); ii++ )
   {
      for ( int jj = 0; jj < rdata.scanData[ii].rvalues.size(); jj++ )
      {
         min_val = std::min( min_val, rdata.scanData[ii].rvalues[jj] );
      }
   }
   return min_val;
}

double rmsDiff( const US_DataIO::RawData& a, const US_DataIO::RawData& b, double max_radius = 1.0e9 )
{
   double sum_sq = 0.0;
   int    count  = 0;
   for ( int ii = 0; ii < a.scanData.size(); ii++ )
   {
      for ( int jj = 0; jj < a.scanData[ii].rvalues.size(); jj++ )
      {
         if ( jj < a.xvalues.size() && a.xvalues[jj] > max_radius )
         {
            continue;
         }
         const double d = a.scanData[ii].rvalues[jj] - b.scanData[ii].rvalues[jj];
         sum_sq += d * d;
         count++;
      }
   }
   return ( count > 0 ) ? std::sqrt( sum_sq / static_cast<double>( count ) ) : 0.0;
}

void expectNoGeneratedTimestate( const US_SimulationParameters& sp )
{
   EXPECT_EQ( sp.tsobj, nullptr );
   EXPECT_EQ( sp.sim_speed_prof.size(), 1 );
   if ( !sp.sim_speed_prof.isEmpty() )
   {
      EXPECT_TRUE( sp.sim_speed_prof[0].rpm_timestate.isEmpty() );
      EXPECT_TRUE( sp.sim_speed_prof[0].w2t_timestate.isEmpty() );
   }
}

} // namespace

using US_LammAstfvmPrepTest = QtTestBase;

TEST_F( US_LammAstfvmPrepTest, TimestatelessParityWithExplicitTimestate )
{
   QTemporaryDir root;
   ASSERT_TRUE( root.isValid() );
   ScopedWorkBaseDir       work_dir_guard( root.path() );

   const double            rpm        = 45000.0;
   const QVector<double>   scan_times = { 300.0, 600.0, 900.0, 1200.0, 1500.0 };
   US_Model                model      = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );

   US_SimulationParameters sp_notmst = makeSingleSpeedParams( rpm, 400, 30 );
   sp_notmst.sim_speed_prof.clear();
   ASSERT_EQ( sp_notmst.tsobj, nullptr );
   ASSERT_TRUE( sp_notmst.sim_speed_prof.isEmpty() );
   US_DataIO::RawData      data_notmst = makeRawGrid( 5.8, 7.2, 0.01, scan_times, rpm );

   US_SimulationParameters sp_explicit   = makeSingleSpeedParams( rpm, 400, 30 );
   US_DataIO::RawData      data_explicit = makeRawGrid( 5.8, 7.2, 0.01, scan_times, rpm );
   ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_explicit, data_explicit ), 0 );
   ASSERT_NE( sp_explicit.tsobj, nullptr );

   US_SimulationParameters sp_astfem   = makeSingleSpeedParams( rpm, 400, 30 );
   US_DataIO::RawData      data_astfem = makeRawGrid( 5.8, 7.2, 0.01, scan_times, rpm );
   ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_astfem, data_astfem ), 0 );

   US_LammAstfvm solver_notmst( model, sp_notmst );
   ASSERT_EQ( solver_notmst.calculate( data_notmst ), 0 );

   US_LammAstfvm solver_explicit( model, sp_explicit );
   ASSERT_EQ( solver_explicit.calculate( data_explicit ), 0 );

   US_Astfem_RSA solver_astfem( model, sp_astfem );
   solver_astfem.set_debug_flag( 0 );
   ASSERT_EQ( solver_astfem.calculate( data_astfem ), 0 );

   expectAllFinite( data_notmst );
   expectAllFinite( data_explicit );
   expectAllFinite( data_astfem );

   // Boundary formed: meniscus depletes while bottom enriches over time.
   EXPECT_LT( data_notmst.value( data_notmst.scanCount() - 1, 0 ), 0.5 );
   EXPECT_GT( data_notmst.value( data_notmst.scanCount() - 1, data_notmst.pointCount() - 1 ), 1.0 );

   for ( int ii = 0; ii < data_explicit.scanCount(); ii++ )
   {
      for ( int jj = 0; jj < data_explicit.pointCount(); jj++ )
      {
         EXPECT_DOUBLE_EQ( data_notmst.value( ii, jj ), data_explicit.value( ii, jj ) );
      }
   }

   // Reference check against US_Astfem_RSA on the same ideal simulation.
   EXPECT_LT( rmsDiff( data_notmst, data_astfem, 7.1 ), 0.01 );

   EXPECT_EQ( sp_notmst.tsobj, nullptr );
   EXPECT_TRUE( sp_notmst.sim_speed_prof.isEmpty() );
   delete sp_explicit.tsobj;
   delete sp_astfem.tsobj;
}

TEST_F( US_LammAstfvmPrepTest, MultiSpeedAccelerationW2IntegralAndMultiScanStep )
{
   QTemporaryDir root;
   ASSERT_TRUE( root.isValid() );
   ScopedWorkBaseDir       work_dir_guard( root.path() );

   // Slow solute gives a large dt so multiple scans and the acceleration ramp
   // fall inside single [t0, t1] steps, exercising w2_integral and multi-scan output.
   US_Model                model = makeSingleModel( 2.0e-14, 3.0e-7, 1.0 );

   US_SimulationParameters sp_auto  = makeSingleSpeedParams( 20000.0, 400, 5 );
   sp_auto.speed_step[0].time_first = 0.0;
   sp_auto.speed_step[0].time_last  = 300.0;
   US_SimulationParameters::SpeedProfile step2;
   step2.duration_hours    = 0;
   step2.duration_minutes  = 10.0;
   step2.time_first        = 300.0;
   step2.time_last         = 900.0;
   step2.rotorspeed        = 50000;
   step2.set_speed         = 50000;
   step2.avg_speed         = 50000.0;
   step2.acceleration      = 400;
   step2.acceleration_flag = true;
   sp_auto.speed_step << step2;

   // Scans packed closely around ramp and step transition.
   const QVector<double> scan_times = { 20.0, 35.0, 50.0, 200.0, 310.0, 340.0, 370.0, 600.0, 850.0 };
   US_DataIO::RawData    data_auto  = makeRawGrid( 5.8, 7.2, 0.01, scan_times, 20000.0 );
   for ( int ii = 4; ii < data_auto.scanCount(); ii++ )
   {
      data_auto.scanData[ii].rpm = 50000.0;
   }

   US_SimulationParameters sp_explicit   = sp_auto;
   US_DataIO::RawData      data_explicit = data_auto;
   ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_explicit, data_explicit ), 0 );

   US_SimulationParameters sp_astfem   = sp_auto;
   US_DataIO::RawData      data_astfem = data_auto;
   ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_astfem, data_astfem ), 0 );

   US_LammAstfvm solver_auto( model, sp_auto );
   ASSERT_EQ( solver_auto.calculate( data_auto ), 0 );

   US_LammAstfvm solver_explicit( model, sp_explicit );
   ASSERT_EQ( solver_explicit.calculate( data_explicit ), 0 );

   US_Astfem_RSA solver_astfem( model, sp_astfem );
   solver_astfem.set_debug_flag( 0 );
   ASSERT_EQ( solver_astfem.calculate( data_astfem ), 0 );

   expectAllFinite( data_auto );
   expectAllFinite( data_astfem );

   // Verify no scan was skipped (every scan has positive mid-cell concentration)
   // and that timestate-less matches explicit timestate identically.
   const int mid = data_auto.pointCount() / 2;
   for ( int ii = 0; ii < data_auto.scanCount(); ii++ )
   {
      EXPECT_GT( data_auto.value( ii, mid ), 0.5 ) << "scan " << ii << " was skipped or empty";
      for ( int jj = 0; jj < data_auto.pointCount(); jj++ )
      {
         EXPECT_DOUBLE_EQ( data_auto.value( ii, jj ), data_explicit.value( ii, jj ) );
      }
   }

   // Reference check against US_Astfem_RSA across the multi-speed acceleration profile.
   EXPECT_LT( rmsDiff( data_auto, data_astfem ), 0.02 );

   // Higher speed in step 2 produces more depletion near the meniscus than step 1.
   EXPECT_LT( data_auto.value( data_auto.scanCount() - 1, 0 ), data_auto.value( 2, 0 ) );

   expectNoGeneratedTimestate( sp_auto );
   delete sp_explicit.tsobj;
   delete sp_astfem.tsobj;
}

TEST_F( US_LammAstfvmPrepTest, Case3PreservesInitMeshBoundaryRefinementAndNonNegativity )
{
   QTemporaryDir root;
   ASSERT_TRUE( root.isValid() );
   ScopedWorkBaseDir work_dir_guard( root.path() );

   // solve_component() must preserve InitMesh()'s boundary refinement before entering
   // the time loop; calling RefineMesh() on the flat initial concentration profile
   // would wipe out boundary refinement and cause MeshRefineOpt == 0 (Case 3) solves
   // to remain coarse and oscillate violently.
   {
      const double          rpm        = 50000.0;
      const QVector<double> scan_times = { 50.0, 100.0, 150.0 };
      US_Model              model      = makeSingleModel( 8.0e-12, 5.0e-8, 1.0 );

      // Path 1: MeshRefineOpt == 1 (ideal)
      {
         US_SimulationParameters sp    = makeSingleSpeedParams( rpm, 400, 5 );
         US_DataIO::RawData      rdata = makeRawGrid( 5.8, 7.2, 0.01, scan_times, rpm );
         US_LammAstfvm           solver( model, sp );
         ASSERT_EQ( solver.calculate( rdata ), 0 );
         expectAllFinite( rdata );
         EXPECT_GE( minConc( rdata ), -0.25 );
         EXPECT_LT( rdata.value( rdata.scanCount() - 1, 0 ), 0.5 );
         expectNoGeneratedTimestate( sp );
      }

      // Path 2: MeshRefineOpt == 0 (compressibility Case 3, high s / low D)
      {
         US_SimulationParameters sp    = makeSingleSpeedParams( rpm, 400, 5 );
         US_DataIO::RawData      rdata = makeRawGrid( 5.8, 7.2, 0.01, scan_times, rpm );
         US_Buffer               buf;
         buf.density         = DENS_20W;
         buf.compressibility = 1.0e-10;
         US_LammAstfvm solver( model, sp );
         solver.set_buffer( buf );
         ASSERT_EQ( solver.calculate( rdata ), 0 );
         expectAllFinite( rdata );
         EXPECT_GE( minConc( rdata ), -0.25 );
         EXPECT_LT( rdata.value( rdata.scanCount() - 1, 0 ), 0.5 );
         expectNoGeneratedTimestate( sp );
      }
   }

   // Path 3: Compressibility 4.5e-10 Case 3 solve (s = 1e-12, D = 2e-7) up to 1500 s.
   // Losing InitMesh() boundary refinement before the time loop caused severe
   // negative oscillations (down to -9.0) here.
   {
      const double            rpm        = 50000.0;
      const QVector<double>   scan_times = { 300.0, 600.0, 900.0, 1200.0, 1500.0 };
      US_Model                model      = makeSingleModel( 1.0e-12, 2.0e-7, 1.0 );
      US_SimulationParameters sp         = makeSingleSpeedParams( rpm, 400, 30 );
      US_DataIO::RawData      rdata      = makeRawGrid( 5.8, 7.2, 0.01, scan_times, rpm );
      US_Buffer               buf;
      buf.density         = DENS_20W;
      buf.compressibility = 4.5e-10;
      US_LammAstfvm solver( model, sp );
      solver.set_buffer( buf );
      ASSERT_EQ( solver.calculate( rdata ), 0 );
      expectAllFinite( rdata );
      EXPECT_GE( minConc( rdata ), -0.05 );
      EXPECT_LT( rdata.value( rdata.scanCount() - 1, 0 ), 0.5 );
      EXPECT_GT( rdata.value( rdata.scanCount() - 1, rdata.pointCount() - 1 ), 1.0 );
      expectNoGeneratedTimestate( sp );
   }
}

TEST_F( US_LammAstfvmPrepTest, Case3SpeedInterpolationWeightsAndGuards )
{
   QTemporaryDir root;
   ASSERT_TRUE( root.isValid() );
   ScopedWorkBaseDir work_dir_guard( root.path() );

   auto              build_ramp_params = []( const QVector<double>& rpms )
   {
      US_SimulationParameters sp = makeSingleSpeedParams( 60000.0, 400, 1 );
      sp.sim_speed_prof.resize( 1 );
      sp.sim_speed_prof[0].time_b_accel  = 0;
      sp.sim_speed_prof[0].time_e_step   = rpms.size();
      sp.sim_speed_prof[0].duration      = rpms.size();
      sp.sim_speed_prof[0].rpm_timestate = rpms;
      sp.sim_speed_prof[0].w2t_timestate.fill( 0.0, rpms.size() );
      double w2t = 0.0;
      for ( int i = 0; i < rpms.size(); i++ )
      {
         w2t += sq( rpms[i] * M_PI / 30.0 );
         sp.sim_speed_prof[0].w2t_timestate[i] = w2t;
      }
      return sp;
   };

   // High s gives small dt/8 (< 0.1 s), probing t in (0, 0.3) where bt > at.
   // On a 0 -> 60000 ramp over [0, 1] s, rpm_prior*bt + rpm_after*at stays
   // small (0..18000 rpm), whereas swapped weights (at/bt) would jump to 42000..60000 rpm.
   US_Model                model = makeSingleModel( 1.0e-11, 2.0e-7, 1.0, TYPICAL_VBAR );
   const QVector<double>   times = { 0.3 };

   const QVector<double>   ramp_rpms  = { 0.0, 60000.0, 60000.0 };
   const QVector<double>   const_rpms = { 60000.0, 60000.0, 60000.0 };

   US_SimulationParameters sp_ramp_ideal  = build_ramp_params( ramp_rpms );
   US_SimulationParameters sp_ramp_compr  = build_ramp_params( ramp_rpms );
   US_SimulationParameters sp_const_ideal = build_ramp_params( const_rpms );
   US_SimulationParameters sp_const_compr = build_ramp_params( const_rpms );

   US_DataIO::RawData      d_ramp_ideal  = makeRawGrid( 5.8, 7.2, 0.02, times, 60000.0 );
   US_DataIO::RawData      d_ramp_compr  = makeRawGrid( 5.8, 7.2, 0.02, times, 60000.0 );
   US_DataIO::RawData      d_const_ideal = makeRawGrid( 5.8, 7.2, 0.02, times, 60000.0 );
   US_DataIO::RawData      d_const_compr = makeRawGrid( 5.8, 7.2, 0.02, times, 60000.0 );

   US_Buffer               buf_ideal;
   buf_ideal.density         = DENS_20W;
   buf_ideal.compressibility = 0.0;

   US_Buffer buf_compr;
   buf_compr.density         = DENS_20W;
   buf_compr.compressibility = 5.0e-9;

   US_LammAstfvm s_ri( model, sp_ramp_ideal );
   s_ri.set_buffer( buf_ideal );
   ASSERT_EQ( s_ri.calculate( d_ramp_ideal ), 0 );

   US_LammAstfvm s_rc( model, sp_ramp_compr );
   s_rc.set_buffer( buf_compr );
   ASSERT_EQ( s_rc.calculate( d_ramp_compr ), 0 );

   US_LammAstfvm s_ci( model, sp_const_ideal );
   s_ci.set_buffer( buf_ideal );
   ASSERT_EQ( s_ci.calculate( d_const_ideal ), 0 );

   US_LammAstfvm s_cc( model, sp_const_compr );
   s_cc.set_buffer( buf_compr );
   ASSERT_EQ( s_cc.calculate( d_const_compr ), 0 );

   double ramp_shift  = 0.0;
   double const_shift = 0.0;
   for ( int jj = 0; jj < d_ramp_ideal.pointCount(); jj++ )
   {
      ramp_shift += std::abs( d_ramp_ideal.value( 0, jj ) - d_ramp_compr.value( 0, jj ) );
      const_shift += std::abs( d_const_ideal.value( 0, jj ) - d_const_compr.value( 0, jj ) );
   }
   ASSERT_GT( const_shift, 1.0e-5 );
   EXPECT_LT( ramp_shift, 0.2 * const_shift );

   // Zero buoyancy (1 - vbar * dens_ref == 0) must stay finite.
   {
      US_Model                neut_model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0, 1.0 / DENS_20W );
      US_SimulationParameters sp         = build_ramp_params( const_rpms );
      US_DataIO::RawData      rdata      = makeRawGrid( 5.8, 7.2, 0.02, { 1.0 }, 60000.0 );
      US_LammAstfvm           solver( neut_model, sp );
      solver.set_buffer( buf_compr );
      ASSERT_EQ( solver.calculate( rdata ), 0 );
      expectAllFinite( rdata );
   }

   // Extreme compressibility causing denom <= 0 must stay finite.
   {
      US_SimulationParameters sp    = build_ramp_params( const_rpms );
      US_DataIO::RawData      rdata = makeRawGrid( 5.8, 7.2, 0.02, { 1.0 }, 60000.0 );
      US_Buffer               extreme_buf;
      extreme_buf.density         = DENS_20W;
      extreme_buf.compressibility = 1.0e-3;
      US_LammAstfvm solver( model, sp );
      solver.set_buffer( extreme_buf );
      ASSERT_EQ( solver.calculate( rdata ), 0 );
      expectAllFinite( rdata );
   }
}

TEST_F( US_LammAstfvmPrepTest, Case3KeepsSedimentationCoefficientInDenseBuffer )
{
   QTemporaryDir root;
   ASSERT_TRUE( root.isValid() );
   ScopedWorkBaseDir     work_dir_guard( root.path() );

   // A negligible compressibility leaves the buffer density at its reference
   // value, so s must remain the given (buffer-corrected) s. Normalising by the
   // buoyancy in water instead would rescale it by (1 - vbar*1.05)/(1 - vbar*rho_w).
   const double          rpm        = 50000.0;
   const QVector<double> scan_times = { 1500.0 };
   US_Model              model      = makeSingleModel( 3.0e-12, 5.0e-7, 1.0 );

   // Radius at which the last scan falls through half of its plateau value.
   auto                  boundary_radius = []( US_DataIO::RawData& rdata )
   {
      const int    last = rdata.scanCount() - 1;
      const int    np   = rdata.pointCount();
      const double half = 0.5 * rdata.value( last, np / 2 );
      for ( int jj = 1; jj < np; jj++ )
      {
         if ( rdata.value( last, jj ) >= half && rdata.value( last, jj - 1 ) < half )
         {
            const double f = ( half - rdata.value( last, jj - 1 ) ) / ( rdata.value( last, jj ) - rdata.value( last, jj - 1 ) );
            return rdata.radius( jj - 1 ) + f * ( rdata.radius( jj ) - rdata.radius( jj - 1 ) );
         }
      }
      return 0.0;
   };

   double front_ideal = 0.0;
   double front_compr = 0.0;
   for ( double compressibility : { 0.0, 1.0e-14 } )
   {
      US_SimulationParameters sp    = makeSingleSpeedParams( rpm, 400, 30 );
      US_DataIO::RawData      rdata = makeRawGrid( 5.8, 7.2, 0.01, scan_times, rpm );
      US_Buffer               buf;
      buf.density         = 1.05;
      buf.compressibility = compressibility;
      US_LammAstfvm solver( model, sp );
      solver.set_buffer( buf );
      ASSERT_EQ( solver.calculate( rdata ), 0 );
      expectAllFinite( rdata );
      ( compressibility == 0.0 ? front_ideal : front_compr ) = boundary_radius( rdata );
      expectNoGeneratedTimestate( sp );
   }

   ASSERT_GT( front_ideal, 6.2 );
   EXPECT_NEAR( front_compr, front_ideal, 0.02 );
}

TEST_F( US_LammAstfvmPrepTest, StopRequestedFromEventLoopEndsSolveBetweenWidelySpacedScans )
{
   QTemporaryDir root;
   ASSERT_TRUE( root.isValid() );
   ScopedWorkBaseDir       work_dir_guard( root.path() );

   // One scan at the very end and no movie: the only progress pump is after the
   // last scan, so a stop queued from the event loop is seen only if the time
   // loop itself keeps the event loop running. The full solve would take far
   // longer than the 100 ms after which the stop is requested.
   const double            rpm        = 50000.0;
   const QVector<double>   scan_times = { 40000.0 };
   US_Model                model      = makeSingleModel( 1.0e-10, 5.0e-7, 1.0 );
   US_SimulationParameters sp         = makeSingleSpeedParams( rpm, 1000, 60 );
   US_DataIO::RawData      rdata      = makeRawGrid( 5.8, 7.2, 0.01, scan_times, rpm );

   US_LammAstfvm           solver( model, sp );
   solver.setMovieFlag( false );
   QObject::connect( &solver,
                     &US_LammAstfvm::comp_progress,
                     &solver,
                     [&solver]( int ) { QTimer::singleShot( 100, &solver, [&solver]() { solver.setStopFlag( true ); } ); } );

   ASSERT_EQ( solver.calculate( rdata ), 0 );
   double last_scan_sum = 0.0;
   for ( int jj = 0; jj < rdata.pointCount(); jj++ )
   {
      last_scan_sum += std::abs( rdata.value( 0, jj ) );
   }
   EXPECT_EQ( last_scan_sum, 0.0 ) << "solve ran to its last scan despite the stop request";
   expectNoGeneratedTimestate( sp );
}

TEST_F( US_LammAstfvmPrepTest, AccelerationFlagFalseMatchesFlatTimestate )
{
   QTemporaryDir root;
   ASSERT_TRUE( root.isValid() );
   ScopedWorkBaseDir work_dir_guard( root.path() );

   auto              make_explicit_flat = []( const US_SimulationParameters& base, const QVector<double>& rpms )
   {
      US_SimulationParameters sp = base;
      sp.sim_speed_prof.resize( 1 );
      sp.sim_speed_prof[0].time_b_accel  = 0;
      sp.sim_speed_prof[0].time_e_step   = rpms.size();
      sp.sim_speed_prof[0].duration      = rpms.size();
      sp.sim_speed_prof[0].rpm_timestate = rpms;
      sp.sim_speed_prof[0].w2t_timestate.fill( 0.0, rpms.size() );
      double w2t = 0.0;
      for ( int i = 0; i < rpms.size(); i++ )
      {
         w2t += sq( rpms[i] * M_PI / 30.0 );
         sp.sim_speed_prof[0].w2t_timestate[i] = w2t;
      }
      return sp;
   };

   // 1. Single-speed with acceleration_flag == false (and non-zero acceleration)
   // matches an explicit flat timestate and leaves caller simparams untouched.
   {
      const double            rpm        = 45000.0;
      const QVector<double>   scan_times = { 50.0, 150.0, 300.0, 900.0 };
      US_Model                model      = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );

      US_SimulationParameters sp_flat         = makeSingleSpeedParams( rpm, 400, 20 );
      sp_flat.speed_step[0].acceleration_flag = false;
      US_DataIO::RawData      data_flat       = makeRawGrid( 5.8, 7.2, 0.01, scan_times, rpm );

      QVector<double>         rpms( 1201, rpm );
      US_SimulationParameters sp_explicit   = make_explicit_flat( sp_flat, rpms );
      US_DataIO::RawData      data_explicit = data_flat;

      US_LammAstfvm           solver_flat( model, sp_flat );
      ASSERT_EQ( solver_flat.calculate( data_flat ), 0 );

      US_LammAstfvm solver_explicit( model, sp_explicit );
      ASSERT_EQ( solver_explicit.calculate( data_explicit ), 0 );

      expectAllFinite( data_flat );
      expectNoGeneratedTimestate( sp_flat );

      for ( int ii = 0; ii < data_explicit.scanCount(); ii++ )
      {
         for ( int jj = 0; jj < data_explicit.pointCount(); jj++ )
         {
            EXPECT_DOUBLE_EQ( data_flat.value( ii, jj ), data_explicit.value( ii, jj ) );
         }
      }
   }

   // 2. Multi-speed with acceleration_flag == false on both steps jumps
   // immediately between speeds and matches an explicit piecewise-flat timestate.
   {
      const QVector<double>   scan_times = { 30.0, 200.0, 310.0, 450.0, 850.0 };
      US_Model                model      = makeSingleModel( 2.0e-14, 3.0e-7, 1.0 );

      US_SimulationParameters sp_flat         = makeSingleSpeedParams( 20000.0, 400, 5 );
      sp_flat.speed_step[0].acceleration_flag = false;
      sp_flat.speed_step[0].time_first        = 0.0;
      sp_flat.speed_step[0].time_last         = 300.0;
      US_SimulationParameters::SpeedProfile step2;
      step2.duration_hours    = 0;
      step2.duration_minutes  = 10.0;
      step2.time_first        = 300.0;
      step2.time_last         = 900.0;
      step2.rotorspeed        = 50000;
      step2.set_speed         = 50000;
      step2.avg_speed         = 50000.0;
      step2.acceleration      = 400;
      step2.acceleration_flag = false;
      sp_flat.speed_step << step2;

      US_DataIO::RawData data_flat = makeRawGrid( 5.8, 7.2, 0.01, scan_times, 20000.0 );
      for ( int ii = 2; ii < data_flat.scanCount(); ii++ )
      {
         data_flat.scanData[ii].rpm = 50000.0;
      }

      QVector<double> rpms( 901, 50000.0 );
      for ( int i = 0; i <= 300; i++ )
      {
         rpms[i] = 20000.0;
      }
      US_SimulationParameters sp_explicit   = make_explicit_flat( sp_flat, rpms );
      US_DataIO::RawData      data_explicit = data_flat;

      US_LammAstfvm           solver_flat( model, sp_flat );
      ASSERT_EQ( solver_flat.calculate( data_flat ), 0 );

      US_LammAstfvm solver_explicit( model, sp_explicit );
      ASSERT_EQ( solver_explicit.calculate( data_explicit ), 0 );

      expectAllFinite( data_flat );
      expectNoGeneratedTimestate( sp_flat );

      for ( int ii = 0; ii < data_explicit.scanCount(); ii++ )
      {
         for ( int jj = 0; jj < data_explicit.pointCount(); jj++ )
         {
            EXPECT_DOUBLE_EQ( data_flat.value( ii, jj ), data_explicit.value( ii, jj ) );
         }
      }
   }

   // 3. Mixed multi-speed (step 0 flat, step 1 ramped, both acceleration == 400)
   // matches an explicit flat-then-ramped timestate.
   {
      const QVector<double>   scan_times = { 30.0, 200.0, 320.0, 450.0, 850.0 };
      US_Model                model      = makeSingleModel( 2.0e-14, 3.0e-7, 1.0 );

      US_SimulationParameters sp_mixed         = makeSingleSpeedParams( 20000.0, 400, 5 );
      sp_mixed.speed_step[0].acceleration_flag = false;
      sp_mixed.speed_step[0].time_first        = 0.0;
      sp_mixed.speed_step[0].time_last         = 300.0;
      US_SimulationParameters::SpeedProfile step2;
      step2.duration_hours    = 0;
      step2.duration_minutes  = 10.0;
      step2.time_first        = 300.0;
      step2.time_last         = 900.0;
      step2.rotorspeed        = 50000;
      step2.set_speed         = 50000;
      step2.avg_speed         = 50000.0;
      step2.acceleration      = 400;
      step2.acceleration_flag = true;
      sp_mixed.speed_step << step2;

      US_DataIO::RawData data_mixed = makeRawGrid( 5.8, 7.2, 0.01, scan_times, 20000.0 );
      for ( int ii = 2; ii < data_mixed.scanCount(); ii++ )
      {
         data_mixed.scanData[ii].rpm = 50000.0;
      }

      QVector<double> rpms( 901, 50000.0 );
      for ( int i = 0; i <= 300; i++ )
      {
         rpms[i] = 20000.0;
      }
      const int    t_acc = static_cast<int>( qRound( ( 50000.0 - 20000.0 ) / 400.0 ) );
      const double rate  = ( 50000.0 - 20000.0 ) / static_cast<double>( t_acc );
      double       rpm   = 20000.0;
      for ( int i = 301; i < 301 + t_acc; i++ )
      {
         rpm += rate;
         rpms[i] = rpm;
      }
      US_SimulationParameters sp_explicit   = make_explicit_flat( sp_mixed, rpms );
      US_DataIO::RawData      data_explicit = data_mixed;

      US_LammAstfvm           solver_mixed( model, sp_mixed );
      ASSERT_EQ( solver_mixed.calculate( data_mixed ), 0 );

      US_LammAstfvm solver_explicit( model, sp_explicit );
      ASSERT_EQ( solver_explicit.calculate( data_explicit ), 0 );

      expectAllFinite( data_mixed );
      expectNoGeneratedTimestate( sp_mixed );

      for ( int ii = 0; ii < data_explicit.scanCount(); ii++ )
      {
         for ( int jj = 0; jj < data_explicit.pointCount(); jj++ )
         {
            EXPECT_DOUBLE_EQ( data_mixed.value( ii, jj ), data_explicit.value( ii, jj ) );
         }
      }
   }
}

// Speed steps without a duration give no timestate to read the speed from: the
// solve runs at the first step's speed, constant from time zero.
TEST_F( US_LammAstfvmPrepTest, StepsWithoutDurationRunAtConstantSpeed )
{
   QTemporaryDir root;
   ASSERT_TRUE( root.isValid() );
   ScopedWorkBaseDir       work_dir_guard( root.path() );

   const double            rpm        = 45000.0;
   const QVector<double>   scan_times = { 300.0, 900.0 };
   US_Model                model      = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );

   US_SimulationParameters sp_flat         = makeSingleSpeedParams( rpm, 400, 20 );
   sp_flat.speed_step[0].acceleration_flag = false;
   US_DataIO::RawData expected             = makeRawGrid( 5.8, 7.2, 0.01, scan_times, rpm );
   US_LammAstfvm      solver_flat( model, sp_flat );
   ASSERT_EQ( solver_flat.calculate( expected ), 0 );
   // The meniscus has cleared, so a run at rest or still ramping would differ
   ASSERT_LT( expected.value( 1, 0 ), 0.5 );

   auto expect_constant_speed = [&]( US_SimulationParameters sp )
   {
      US_DataIO::RawData rdata = makeRawGrid( 5.8, 7.2, 0.01, scan_times, rpm );
      US_LammAstfvm      solver( model, sp );
      ASSERT_EQ( solver.calculate( rdata ), 0 );
      EXPECT_EQ( sp.tsobj, nullptr );
      for ( int ii = 0; ii < expected.scanCount(); ii++ )
      {
         for ( int jj = 0; jj < expected.pointCount(); jj++ )
         {
            ASSERT_NEAR( rdata.value( ii, jj ), expected.value( ii, jj ), 1.0e-12 ) << "scan " << ii << " point " << jj;
         }
      }
   };

   // Total durations, in minutes, that hold no whole second
   const double nan = std::numeric_limits<double>::quiet_NaN();
   const double inf = std::numeric_limits<double>::infinity();
   for ( const double minutes : { 0.0, 0.5 / 60.0, -10.0, nan, inf } )
   {
      for ( const bool is_sim : { true, false } )
      {
         SCOPED_TRACE( QString( "minutes %1 sim %2" ).arg( minutes ).arg( is_sim ).toStdString() );
         US_SimulationParameters sp        = makeSingleSpeedParams( rpm, 400, 0 );
         sp.sim                            = is_sim;
         sp.speed_step[0].duration_minutes = minutes;
         expect_constant_speed( sp );
      }
   }

   // Two steps, neither with a duration, with the acceleration zone on the first only or on both
   for ( const bool second_accelerates : { true, false } )
   {
      SCOPED_TRACE( second_accelerates );
      US_SimulationParameters sp = makeSingleSpeedParams( rpm, 400, 0 );
      sp.speed_step << sp.speed_step[0];
      sp.speed_step[1].acceleration_flag = second_accelerates;
      expect_constant_speed( sp );
   }

   // Without scans there is nothing to solve
   US_SimulationParameters sp    = makeSingleSpeedParams( rpm, 400, 0 );
   US_DataIO::RawData      empty = makeRawGrid( 5.8, 7.2, 0.01, {}, rpm );
   US_LammAstfvm           solver( model, sp );
   EXPECT_NE( solver.calculate( empty ), 0 );
}

TEST_F( US_LammAstfvmPrepTest, CoSedimentingTimestatelessLeavesCallerTimestateNull )
{
   QTemporaryDir root;
   ASSERT_TRUE( root.isValid() );
   ScopedWorkBaseDir work_dir_guard( root.path() );

   US_Model          model;
   model.coSedSolute = 0;
   model.components.resize( 2 );

   US_Model::SimulationComponent& salt = model.components[0];
   salt.s                              = 1.0e-13;
   salt.D                              = 1.0e-5;
   salt.vbar20                         = 0.30;
   salt.molar_concentration            = 0.5;
   salt.signal_concentration           = 0.0;

   US_Model::SimulationComponent& analyte = model.components[1];
   analyte.s                              = 4.0e-13;
   analyte.D                              = 5.0e-7;
   analyte.vbar20                         = TYPICAL_VBAR;
   analyte.signal_concentration           = 1.0;

   US_SimulationParameters sp = makeSingleSpeedParams( 40000.0, 400, 10 );
   ASSERT_EQ( sp.tsobj, nullptr );
   US_DataIO::RawData rdata = makeRawGrid( 5.8, 7.2, 0.02, { 100.0, 300.0, 500.0 }, 40000.0 );

   US_LammAstfvm      solver( model, sp );
   ASSERT_EQ( solver.calculate( rdata ), 0 );
   expectAllFinite( rdata );
   EXPECT_EQ( sp.tsobj, nullptr );
   expectNoGeneratedTimestate( sp );
}

TEST_F( US_LammAstfvmPrepTest, GracefulHandlingOfEmptyInputsZeroSpeedZeroDAndDebugThreads )
{
   QTemporaryDir root;
   ASSERT_TRUE( root.isValid() );
   ScopedWorkBaseDir     work_dir_guard( root.path() );

   const double          rpm        = 40000.0;
   const QVector<double> scan_times = { 100.0, 200.0 };

   // 1. Empty model.components
   {
      US_Model                empty_model;
      US_SimulationParameters sp    = makeSingleSpeedParams( rpm, 400, 10 );
      US_DataIO::RawData      rdata = makeRawGrid( 5.8, 7.2, 0.02, scan_times, rpm );
      US_LammAstfvm           solver( empty_model, sp );
      EXPECT_NE( solver.calculate( rdata ), 0 );
   }

   // 2. Empty scanData
   {
      US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7 );
      US_SimulationParameters sp    = makeSingleSpeedParams( rpm, 400, 10 );
      US_DataIO::RawData      rdata = makeRawGrid( 5.8, 7.2, 0.02, {}, rpm );
      US_LammAstfvm           solver( model, sp );
      EXPECT_NE( solver.calculate( rdata ), 0 );
   }

   // 3. Empty xvalues
   {
      US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7 );
      US_SimulationParameters sp    = makeSingleSpeedParams( rpm, 400, 10 );
      US_DataIO::RawData      rdata = makeRawGrid( 5.8, 7.2, 0.02, scan_times, rpm );
      rdata.xvalues.clear();
      US_LammAstfvm solver( model, sp );
      EXPECT_NE( solver.calculate( rdata ), 0 );
   }

   // 4. Empty speed_step
   {
      US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7 );
      US_SimulationParameters sp    = makeSingleSpeedParams( rpm, 400, 10 );
      sp.speed_step.clear();
      US_DataIO::RawData rdata = makeRawGrid( 5.8, 7.2, 0.02, scan_times, rpm );
      US_LammAstfvm      solver( model, sp );
      EXPECT_NE( solver.calculate( rdata ), 0 );
   }

   // 5. Zero speed (rotorspeed == 0)
   for ( bool is_sim : { true, false } )
   {
      US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
      US_SimulationParameters sp    = makeSingleSpeedParams( 0.0, 400, 10 );
      sp.sim                        = is_sim;
      US_DataIO::RawData rdata      = makeRawGrid( 5.8, 7.2, 0.02, scan_times, 0.0 );
      US_LammAstfvm      solver( model, sp );
      ASSERT_EQ( solver.calculate( rdata ), 0 );
      expectAllFinite( rdata );
      EXPECT_NEAR( rdata.value( 0, rdata.pointCount() / 2 ), 1.0, 1.0e-2 );
   }

   // 6. Zero diffusion in InitMesh and solve
   {
      US_LammAstfvm::Mesh mesh( 5.8, 7.2, 50, 0 );
      mesh.InitMesh( 4.0e-13, 0.0, sq( rpm * M_PI / 30.0 ) );
      EXPECT_EQ( mesh.Ne, 50 );
      for ( int ii = 0; ii < mesh.Nv; ii++ )
      {
         EXPECT_TRUE( std::isfinite( mesh.x[ii] ) );
      }
   }

   // 7. Concurrent solves with dbg_level > 0 (unique PID-tagged tt0-ufvm files, no shared race)
   {
      ScopedDebugLevel        dbg_guard( 1 );

      US_Model                m1  = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
      US_Model                m2  = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
      US_SimulationParameters sp1 = makeSingleSpeedParams( rpm, 400, 10 );
      US_SimulationParameters sp2 = makeSingleSpeedParams( rpm, 400, 10 );
      US_DataIO::RawData      d1  = makeRawGrid( 5.8, 7.2, 0.02, scan_times, rpm );
      US_DataIO::RawData      d2  = makeRawGrid( 5.8, 7.2, 0.02, scan_times, rpm );
      ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp1, d1 ), 0 );
      ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp2, d2 ), 0 );

      int         rc1 = -1;
      int         rc2 = -1;
      std::thread t1(
         [&]()
         {
            US_LammAstfvm s1( m1, sp1 );
            rc1 = s1.calculate( d1 );
         } );
      std::thread t2(
         [&]()
         {
            US_LammAstfvm s2( m2, sp2 );
            rc2 = s2.calculate( d2 );
         } );
      t1.join();
      t2.join();

      EXPECT_EQ( rc1, 0 );
      EXPECT_EQ( rc2, 0 );
      expectAllFinite( d1 );
      expectAllFinite( d2 );

      const QString     pid_prefix = QString( "tt0-ufvm-%1-*" ).arg( QCoreApplication::applicationPid() );
      const QStringList dbg_files  = QDir( US_Settings::tmpDir() ).entryList( { pid_prefix }, QDir::Files );
      EXPECT_GE( dbg_files.size(), 2 );

      delete sp1.tsobj;
      delete sp2.tsobj;
   }

   // 8. dbg_level == 0 must not create tmpDir or tt0-ufvm files.
   {
      US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
      US_SimulationParameters sp    = makeSingleSpeedParams( rpm, 400, 10 );
      US_DataIO::RawData      rdata = makeRawGrid( 5.8, 7.2, 0.02, scan_times, rpm );
      ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp, rdata ), 0 );

      QTemporaryDir dbg_zero_root;
      ASSERT_TRUE( dbg_zero_root.isValid() );
      ScopedWorkBaseDir dbg_zero_work_dir( dbg_zero_root.path() );
      ScopedTmpDir      dbg_zero_tmp_dir( dbg_zero_root.path() + "/tmp" );
      ScopedDebugLevel  dbg_guard( 0 );

      const QString     tmp_dir_path = US_Settings::tmpDir();
      ASSERT_FALSE( QDir( tmp_dir_path ).exists() );

      US_LammAstfvm solver( model, sp );
      ASSERT_EQ( solver.calculate( rdata ), 0 );
      expectAllFinite( rdata );
      EXPECT_FALSE( QDir( tmp_dir_path ).exists() );
      delete sp.tsobj;
   }

   // 9. dbg_level > 0 with uncreatable tmpDir logs and skips debug file without failing the solve.
   {
      QTemporaryDir blocker_root;
      ASSERT_TRUE( blocker_root.isValid() );
      const QString blocker_file = blocker_root.path() + "/not_a_dir";
      {
         QFile f( blocker_file );
         ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
         f.write( "blocker" );
      }

      US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
      US_SimulationParameters sp    = makeSingleSpeedParams( rpm, 400, 10 );
      US_DataIO::RawData      rdata = makeRawGrid( 5.8, 7.2, 0.02, scan_times, rpm );
      ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp, rdata ), 0 );

      ScopedTmpDir     uncreatable_tmp_dir( blocker_file + "/subdir" );
      ScopedDebugLevel dbg_guard( 1 );

      US_LammAstfvm    solver( model, sp );
      ASSERT_EQ( solver.calculate( rdata ), 0 );
      expectAllFinite( rdata );
      delete sp.tsobj;
   }
}
