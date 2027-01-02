//! \file test_us_lamm_astfvm_damping.cpp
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

#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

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

US_Model makeSingleModel( double s, double D, double conc = 1.0, double sigma = 0.0, double delta = 0.0 )
{
   US_Model model;
   model.components.resize( 1 );
   US_Model::SimulationComponent& sc = model.components[0];
   sc.s                              = s;
   sc.D                              = D;
   sc.vbar20                         = TYPICAL_VBAR;
   sc.f_f0                           = 0.0;
   sc.mw                             = 0.0;
   sc.f                              = 0.0;
   sc.signal_concentration           = conc;
   sc.sigma                          = sigma;
   sc.delta                          = delta;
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
   rdata.description = "ASTFVM damping test";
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
                                               double dr       = 0.005 )
{
   US_SimulationParameters sp;
   sp.simpoints         = 200;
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

double maxConc( const US_DataIO::RawData& rdata )
{
   double max_val = rdata.scanData[0].rvalues[0];
   for ( int ii = 0; ii < rdata.scanData.size(); ii++ )
   {
      for ( int jj = 0; jj < rdata.scanData[ii].rvalues.size(); jj++ )
      {
         max_val = std::max( max_val, rdata.scanData[ii].rvalues[jj] );
      }
   }
   return max_val;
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

double sectorMassIntegral( const US_DataIO::RawData& rdata, int scan_idx )
{
   double                 integral = 0.0;
   const QVector<double>& r        = rdata.xvalues;
   const QVector<double>& c        = rdata.scanData[scan_idx].rvalues;
   for ( int jj = 1; jj < r.size(); jj++ )
   {
      const double dr = r[jj] - r[jj - 1];
      integral += 0.5 * ( r[jj - 1] * c[jj - 1] + r[jj] * c[jj] ) * dr;
   }
   return integral;
}

// Number of reversals in the direction of the profile over the whole radial
// grid of one scan; steps of 1e-5 or less are ignored.
int signFlipsInScan( const US_DataIO::RawData& rdata, int scan_idx )
{
   const QVector<double>& c         = rdata.scanData[scan_idx].rvalues;
   int                    flips     = 0;
   int                    prev_sign = 0;
   for ( int jj = 1; jj < c.size(); jj++ )
   {
      const double diff = c[jj] - c[jj - 1];
      if ( std::abs( diff ) <= 1.0e-5 )
      {
         continue;
      }
      const int sign = ( diff > 0.0 ) ? 1 : -1;
      if ( prev_sign != 0 && sign != prev_sign )
      {
         flips++;
      }
      prev_sign = sign;
   }
   return flips;
}

} // namespace

using US_LammAstfvmDampingTest = QtTestBase;

TEST_F( US_LammAstfvmDampingTest, ImplicitWeightDefaultsAndClamping )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 45000.0, 400, 30 );
   US_LammAstfvm           solver( model, sp );

   EXPECT_DOUBLE_EQ( solver.implicitWeight(), 0.55 );

   solver.setImplicitWeight( 0.1 );
   EXPECT_DOUBLE_EQ( solver.implicitWeight(), 0.5 );

   solver.setImplicitWeight( 2.0 );
   EXPECT_DOUBLE_EQ( solver.implicitWeight(), 1.0 );

   solver.setImplicitWeight( 0.72 );
   EXPECT_DOUBLE_EQ( solver.implicitWeight(), 0.72 );

   solver.setImplicitWeight( std::numeric_limits<double>::quiet_NaN() );
   EXPECT_DOUBLE_EQ( solver.implicitWeight(), 0.72 );

   solver.setImplicitWeight( std::numeric_limits<double>::infinity() );
   EXPECT_DOUBLE_EQ( solver.implicitWeight(), 0.72 );

   solver.setImplicitWeight( -std::numeric_limits<double>::infinity() );
   EXPECT_DOUBLE_EQ( solver.implicitWeight(), 0.72 );
}

TEST_F( US_LammAstfvmDampingTest, DefaultTheta055AgreesWithAstfemAndConservesMass )
{
   QTemporaryDir root;
   ASSERT_TRUE( root.isValid() );
   ScopedWorkBaseDir       work_dir_guard( root.path() );

   const double            rpm        = 45000.0;
   const double            meniscus   = 5.8;
   const double            bottom     = 7.2;
   const double            dr         = 0.005;
   const double            c0         = 1.0;
   const QVector<double>   scan_times = { 300.0, 600.0, 900.0, 1200.0, 1500.0 };
   US_Model                model      = makeSingleModel( 4.0e-13, 5.0e-7, c0 );

   US_SimulationParameters sp_055   = makeSingleSpeedParams( rpm, 400, 30, meniscus, bottom, dr );
   US_DataIO::RawData      data_055 = makeRawGrid( meniscus, bottom, dr, scan_times, rpm );
   ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_055, data_055 ), 0 );

   US_SimulationParameters sp_050   = makeSingleSpeedParams( rpm, 400, 30, meniscus, bottom, dr );
   US_DataIO::RawData      data_050 = makeRawGrid( meniscus, bottom, dr, scan_times, rpm );
   ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_050, data_050 ), 0 );

   US_SimulationParameters sp_astfem   = makeSingleSpeedParams( rpm, 400, 30, meniscus, bottom, dr );
   US_DataIO::RawData      data_astfem = makeRawGrid( meniscus, bottom, dr, scan_times, rpm );
   ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_astfem, data_astfem ), 0 );

   US_LammAstfvm solver_055( model, sp_055 );
   ASSERT_DOUBLE_EQ( solver_055.implicitWeight(), 0.55 );
   ASSERT_EQ( solver_055.calculate( data_055 ), 0 );

   US_LammAstfvm solver_050( model, sp_050 );
   solver_050.setImplicitWeight( 0.5 );
   ASSERT_DOUBLE_EQ( solver_050.implicitWeight(), 0.5 );
   ASSERT_EQ( solver_050.calculate( data_050 ), 0 );

   US_Astfem_RSA solver_astfem( model, sp_astfem );
   solver_astfem.set_debug_flag( 0 );
   ASSERT_EQ( solver_astfem.calculate( data_astfem ), 0 );

   expectAllFinite( data_055 );
   expectAllFinite( data_050 );
   expectAllFinite( data_astfem );

   EXPECT_LT( rmsDiff( data_055, data_astfem, 7.1 ), 0.01 );
   EXPECT_LT( rmsDiff( data_055, data_050, 7.1 ), 5.0e-3 );

   const double r_lo          = data_055.xvalues.first();
   const double r_hi          = data_055.xvalues.last();
   const double expected_mass = 0.5 * c0 * ( r_hi * r_hi - r_lo * r_lo );
   for ( int ii = 0; ii < data_055.scanCount(); ii++ )
   {
      const double mass = sectorMassIntegral( data_055, ii );
      EXPECT_NEAR( mass, expected_mass, 0.005 * expected_mass ) << "mass drift at scan " << ii;
   }

   delete sp_055.tsobj;
   delete sp_050.tsobj;
   delete sp_astfem.tsobj;
}

TEST_F( US_LammAstfvmDampingTest, DampingSuppressesStiffDiffusiveOscillations )
{
   QTemporaryDir root;
   ASSERT_TRUE( root.isValid() );
   ScopedWorkBaseDir work_dir_guard( root.path() );

   // Stiff-diffusion regime where Crank-Nicolson (theta = 0.50) oscillates while
   // theta = 0.55 damps the grid modes without losing accuracy or mass conservation.
   {
      const double    rpm      = 50000.0;
      const double    s        = 4.0e-13;
      const double    D        = 5.0e-6;
      const double    c0       = 1.0;
      const double    meniscus = 5.8;
      const double    bottom   = 7.2;
      const double    dr       = 0.001;
      const double    omega    = rpm * M_PI / 30.0;
      const double    dt       = std::log( bottom / meniscus ) / ( 100.0 * s * omega * omega );
      QVector<double> scan_times;
      for ( int ii = 1; ii <= 8; ii++ )
      {
         scan_times << ii * dt;
      }
      US_Model                model = makeSingleModel( s, D, c0 );

      US_SimulationParameters sp_050   = makeSingleSpeedParams( rpm, 400, 30, meniscus, bottom, dr );
      US_DataIO::RawData      data_050 = makeRawGrid( meniscus, bottom, dr, scan_times, rpm );
      ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_050, data_050 ), 0 );

      US_SimulationParameters sp_055   = makeSingleSpeedParams( rpm, 400, 30, meniscus, bottom, dr );
      US_DataIO::RawData      data_055 = makeRawGrid( meniscus, bottom, dr, scan_times, rpm );
      ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_055, data_055 ), 0 );

      US_SimulationParameters sp_100   = makeSingleSpeedParams( rpm, 400, 30, meniscus, bottom, dr );
      US_DataIO::RawData      data_100 = makeRawGrid( meniscus, bottom, dr, scan_times, rpm );
      ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_100, data_100 ), 0 );

      US_SimulationParameters sp_astfem   = makeSingleSpeedParams( rpm, 400, 30, meniscus, bottom, dr );
      US_DataIO::RawData      data_astfem = makeRawGrid( meniscus, bottom, dr, scan_times, rpm );
      ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_astfem, data_astfem ), 0 );

      US_LammAstfvm solver_050( model, sp_050 );
      solver_050.setImplicitWeight( 0.5 );
      ASSERT_EQ( solver_050.calculate( data_050 ), 0 );

      US_LammAstfvm solver_055( model, sp_055 );
      ASSERT_DOUBLE_EQ( solver_055.implicitWeight(), 0.55 );
      ASSERT_EQ( solver_055.calculate( data_055 ), 0 );

      US_LammAstfvm solver_100( model, sp_100 );
      solver_100.setImplicitWeight( 1.0 );
      ASSERT_EQ( solver_100.calculate( data_100 ), 0 );

      US_Astfem_RSA solver_astfem( model, sp_astfem );
      solver_astfem.set_debug_flag( 0 );
      ASSERT_EQ( solver_astfem.calculate( data_astfem ), 0 );

      expectAllFinite( data_050 );
      expectAllFinite( data_055 );
      expectAllFinite( data_100 );
      expectAllFinite( data_astfem );

      int max_flips_050 = 0;
      int max_flips_055 = 0;
      for ( int ii = 0; ii < data_050.scanCount(); ii++ )
      {
         max_flips_050 = std::max( max_flips_050, signFlipsInScan( data_050, ii ) );
         max_flips_055 = std::max( max_flips_055, signFlipsInScan( data_055, ii ) );
      }
      EXPECT_GT( max_flips_050, 2 );
      EXPECT_EQ( max_flips_055, 0 );

      const double r_lo             = data_055.xvalues.first();
      const double r_hi             = data_055.xvalues.last();
      const double expected_mass    = 0.5 * c0 * ( r_hi * r_hi - r_lo * r_lo );
      double       max_rel_mass_055 = 0.0;
      double       max_rel_mass_100 = 0.0;
      for ( int ii = 0; ii < data_055.scanCount(); ii++ )
      {
         max_rel_mass_055 =
            std::max( max_rel_mass_055, std::abs( sectorMassIntegral( data_055, ii ) - expected_mass ) / expected_mass );
         max_rel_mass_100 =
            std::max( max_rel_mass_100, std::abs( sectorMassIntegral( data_100, ii ) - expected_mass ) / expected_mass );
      }
      EXPECT_LT( max_rel_mass_055, 2.0e-5 );
      EXPECT_LT( max_rel_mass_100, 2.0e-5 );

      EXPECT_LT( rmsDiff( data_055, data_astfem, 7.1 ), 0.005 );
      EXPECT_LT( rmsDiff( data_100, data_astfem, 7.1 ), 0.012 );

      delete sp_050.tsobj;
      delete sp_055.tsobj;
      delete sp_100.tsobj;
      delete sp_astfem.tsobj;
   }

   // Boundedness check for a Case 1 self-sharpening boundary at high concentration
   // on a fine grid: theta = 0.55 and 1.0 stay finite, above the floor and free of
   // oscillations. The undamped theta = 0.5 passes too, so this does not need damping.
   {
      const double            rpm        = 50000.0;
      const double            meniscus   = 5.8;
      const double            bottom     = 7.2;
      const double            dr         = 0.002;
      const QVector<double>   scan_times = { 200.0, 400.0, 600.0 };
      US_Model                model      = makeSingleModel( 6.5e-13, 5.0e-7, 50.0, 0.05, 0.0 );

      US_SimulationParameters sp_055   = makeSingleSpeedParams( rpm, 400, 15, meniscus, bottom, dr );
      US_DataIO::RawData      data_055 = makeRawGrid( meniscus, bottom, dr, scan_times, rpm );
      ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_055, data_055 ), 0 );

      US_SimulationParameters sp_100   = makeSingleSpeedParams( rpm, 400, 15, meniscus, bottom, dr );
      US_DataIO::RawData      data_100 = makeRawGrid( meniscus, bottom, dr, scan_times, rpm );
      ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_100, data_100 ), 0 );

      US_LammAstfvm solver_055( model, sp_055 );
      ASSERT_EQ( solver_055.calculate( data_055 ), 0 );

      US_LammAstfvm solver_100( model, sp_100 );
      solver_100.setImplicitWeight( 1.0 );
      ASSERT_DOUBLE_EQ( solver_100.implicitWeight(), 1.0 );
      ASSERT_EQ( solver_100.calculate( data_100 ), 0 );

      expectAllFinite( data_055 );
      expectAllFinite( data_100 );

      EXPECT_GE( minConc( data_055 ), -0.05 );
      EXPECT_GE( minConc( data_100 ), -0.05 );

      for ( int ii = 0; ii < data_055.scanCount(); ii++ )
      {
         EXPECT_LE( signFlipsInScan( data_055, ii ), 2 ) << "oscillations in theta=0.55 scan " << ii;
         EXPECT_LE( signFlipsInScan( data_100, ii ), 2 ) << "oscillations in theta=1.0 scan " << ii;
      }

      delete sp_055.tsobj;
      delete sp_100.tsobj;
   }

   // Non-regression check for the high-D compressibility regime (Case 3, fixed
   // boundary-refined mesh): theta = 0.55 and 1.0 stay bounded, oscillation-free and
   // mass-conserving. The undamped theta = 0.5 passes too.
   {
      const double          rpm        = 50000.0;
      const double          meniscus   = 5.8;
      const double          bottom     = 7.2;
      const double          dr         = 0.005;
      const QVector<double> scan_times = { 100.0, 300.0, 600.0 };
      US_Model              model      = makeSingleModel( 1.0e-12, 2.0e-5, 1.0 );

      US_Buffer             buf;
      buf.density         = DENS_20W;
      buf.compressibility = 4.5e-10;

      US_SimulationParameters sp_055   = makeSingleSpeedParams( rpm, 400, 15, meniscus, bottom, dr );
      US_DataIO::RawData      data_055 = makeRawGrid( meniscus, bottom, dr, scan_times, rpm );
      ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_055, data_055 ), 0 );

      US_SimulationParameters sp_100   = makeSingleSpeedParams( rpm, 400, 15, meniscus, bottom, dr );
      US_DataIO::RawData      data_100 = makeRawGrid( meniscus, bottom, dr, scan_times, rpm );
      ASSERT_GT( US_AstfemMath::timestate_from_speedsteps( sp_100, data_100 ), 0 );

      US_LammAstfvm solver_055( model, sp_055 );
      solver_055.set_buffer( buf );
      ASSERT_EQ( solver_055.calculate( data_055 ), 0 );

      US_LammAstfvm solver_100( model, sp_100 );
      solver_100.set_buffer( buf );
      solver_100.setImplicitWeight( 1.0 );
      ASSERT_EQ( solver_100.calculate( data_100 ), 0 );

      expectAllFinite( data_055 );
      expectAllFinite( data_100 );

      EXPECT_GE( minConc( data_055 ), -0.02 );
      EXPECT_GE( minConc( data_100 ), -0.02 );
      EXPECT_LT( maxConc( data_055 ), 5.0 );
      EXPECT_LT( maxConc( data_100 ), 5.0 );

      for ( int ii = 0; ii < data_055.scanCount(); ii++ )
      {
         EXPECT_LE( signFlipsInScan( data_055, ii ), 2 ) << "oscillations in high-D theta=0.55 scan " << ii;
         EXPECT_LE( signFlipsInScan( data_100, ii ), 2 ) << "oscillations in high-D theta=1.0 scan " << ii;
      }

      const double r_lo             = data_055.xvalues.first();
      const double r_hi             = data_055.xvalues.last();
      const double expected_mass    = 0.5 * 1.0 * ( r_hi * r_hi - r_lo * r_lo );
      double       max_rel_mass_055 = 0.0;
      double       max_rel_mass_100 = 0.0;
      for ( int ii = 0; ii < data_055.scanCount(); ii++ )
      {
         max_rel_mass_055 =
            std::max( max_rel_mass_055, std::abs( sectorMassIntegral( data_055, ii ) - expected_mass ) / expected_mass );
         max_rel_mass_100 =
            std::max( max_rel_mass_100, std::abs( sectorMassIntegral( data_100, ii ) - expected_mass ) / expected_mass );
      }
      EXPECT_LT( max_rel_mass_055, 3.0e-5 );
      EXPECT_LT( max_rel_mass_100, 3.0e-5 );

      delete sp_055.tsobj;
      delete sp_100.tsobj;
   }
}
