//! \file test_us_lamm_astfvm_cosed.cpp
#include "qt_test_base.h"
#include "us_astfem_math.h"
#include "us_astfem_rsa.h"
#include "us_buffer.h"
#include "us_constants.h"
#include "us_dataIO.h"
#include "us_lamm_astfvm.h"
#include "us_math2.h"
#include "us_math_bf.h"
#include "us_model.h"
#include "us_settings.h"
#include "us_simparms.h"

#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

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

US_Model makeSingleModel( double s, double D, double sig_conc = 1.0, double mol_conc = 0.0, double vbar20 = TYPICAL_VBAR )
{
   US_Model model;
   model.components.resize( 1 );
   US_Model::SimulationComponent& sc = model.components[0];
   sc.name                           = QStringLiteral( "Analyte1" );
   sc.analyteGUID                    = QStringLiteral( "00000000-0000-0000-0000-000000000001" );
   sc.s                              = s;
   sc.D                              = D;
   sc.vbar20                         = vbar20;
   sc.f_f0                           = 0.0;
   sc.mw                             = 0.0;
   sc.f                              = 0.0;
   sc.signal_concentration           = sig_conc;
   sc.molar_concentration            = mol_conc;
   return model;
}

US_DataIO::RawData makeRawGrid( double                 meniscus,
                                double                 bottom,
                                double                 dr,
                                const QVector<double>& scan_times,
                                double                 rpm,
                                double                 temperature = NORMAL_TEMP )
{
   US_DataIO::RawData rdata;
   rdata.type[0] = 'R';
   rdata.type[1] = 'A';
   std::memset( rdata.rawGUID, 0, sizeof( rdata.rawGUID ) );
   rdata.cell        = 1;
   rdata.channel     = 'S';
   rdata.description = QStringLiteral( "ASTFVM cosed test" );
   const int points  = static_cast<int>( ( bottom - meniscus + 1.0e-9 ) / dr ) + 1;
   for ( int ii = 0; ii < points; ii++ )
   {
      rdata.xvalues << meniscus + ii * dr;
   }
   const double omega = rpm * M_PI / 30.0;
   const double t_acc = rpm / 400.0;
   for ( double ts : scan_times )
   {
      US_DataIO::Scan scan;
      scan.temperature = temperature;
      scan.rpm         = rpm;
      scan.seconds     = ts;
      if ( ts <= 0.0 || rpm <= 0.0 )
      {
         scan.omega2t = 0.0;
      }
      else if ( ts < t_acc )
      {
         const double omega_t = ( 400.0 * ts ) * M_PI / 30.0;
         scan.omega2t         = ( omega_t * omega_t * ts ) / 3.0;
      }
      else
      {
         scan.omega2t = ( omega * omega ) * ( ( t_acc / 3.0 ) + ( ts - t_acc ) );
      }
      scan.wavelength = 280.0;
      scan.plateau    = 0.0;
      scan.delta_r    = dr;
      scan.nz_stddev  = false;
      scan.rvalues.fill( 0.0, rdata.xvalues.size() );
      rdata.scanData << scan;
   }
   return rdata;
}

US_SimulationParameters makeSingleSpeedParams( double rpm,
                                               int    duration_minutes,
                                               double meniscus    = 5.8,
                                               double bottom      = 7.2,
                                               double dr          = 0.005,
                                               double temperature = NORMAL_TEMP )
{
   US_SimulationParameters sp;
   sp.simpoints         = 120;
   sp.meshType          = US_SimulationParameters::ASTFVM;
   sp.gridType          = US_SimulationParameters::MOVING;
   sp.radial_resolution = dr;
   sp.meniscus          = meniscus;
   sp.bottom            = bottom;
   sp.bottom_position   = bottom;
   sp.temperature       = temperature;
   sp.sim               = true;
   sp.cp_angle          = 2.5;
   sp.cp_pathlen        = 1.2;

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
   step.acceleration                           = 400;
   step.acceleration_flag                      = true;
   return sp;
}

US_CosedComponent makeDiffusingComponent( const QString& name, const QString& guid, double conc, bool overlaying )
{
   US_CosedComponent cc;
   cc.name          = name;
   cc.GUID          = guid;
   cc.s_coeff       = 0.0;
   cc.d_coeff       = 1.2e-5;
   cc.vbar          = 0.30;
   cc.conc          = conc;
   cc.overlaying    = overlaying;
   cc.dens_coeff[0] = DENS_20W;
   cc.dens_coeff[2] = 0.04;
   cc.visc_coeff[0] = VISC_20W;
   cc.visc_coeff[2] = 0.08;
   return cc;
}

US_CosedComponent makeSedimentingSalt( const QString& name,
                                       const QString& guid,
                                       double         conc,
                                       double         s_coeff = 3.0e-13,
                                       double         d_coeff = 1.0e-5 )
{
   US_CosedComponent cc;
   cc.name          = name;
   cc.GUID          = guid;
   cc.s_coeff       = s_coeff;
   cc.d_coeff       = d_coeff;
   cc.vbar          = 0.251;
   cc.conc          = conc;
   cc.overlaying    = false;
   cc.dens_coeff[0] = DENS_20W;
   cc.dens_coeff[2] = 0.12;
   cc.visc_coeff[0] = VISC_20W;
   cc.visc_coeff[2] = -0.02;
   return cc;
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

double rmsDiff( const US_DataIO::RawData& a, const US_DataIO::RawData& b )
{
   double sum_sq = 0.0;
   int    count  = 0;
   for ( int ii = 0; ii < a.scanData.size() && ii < b.scanData.size(); ii++ )
   {
      for ( int jj = 0; jj < a.scanData[ii].rvalues.size() && jj < b.scanData[ii].rvalues.size(); jj++ )
      {
         const double d = a.scanData[ii].rvalues[jj] - b.scanData[ii].rvalues[jj];
         sum_sq += d * d;
         count++;
      }
   }
   return ( count > 0 ) ? std::sqrt( sum_sq / static_cast<double>( count ) ) : 0.0;
}

} // namespace

class TestUSLammAstfvmCosed : public QtTestBase
{
   protected:
      void SetUp() override
      {
         QtTestBase::SetUp();
         ASSERT_TRUE( work_dir_.isValid() );
         scoped_work_ = std::make_unique<ScopedWorkBaseDir>( work_dir_.path() );
      }

      void TearDown() override
      {
         scoped_work_.reset();
         QtTestBase::TearDown();
      }

      QTemporaryDir                      work_dir_;
      std::unique_ptr<ScopedWorkBaseDir> scoped_work_;
};

TEST_F( TestUSLammAstfvmCosed, DiffusingOnlyBandFormingOwnedAndCallerSharedBfg )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 40000.0, 60 );
   sp.band_forming               = true;
   sp.band_volume                = 0.015;

   const QVector<double> times = { 300.0, 1200.0, 2400.0, 3600.0 };
   US_DataIO::RawData    grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   US_Buffer buf;
   buf.density   = DENS_20W;
   buf.viscosity = VISC_20W;
   buf.manual    = true;
   buf.cosed_component << makeDiffusingComponent(
      QStringLiteral( "SucroseBand" ), QStringLiteral( "11111111-1111-1111-1111-111111111111" ), 0.5, true );

   // Solver-owned gradient path
   US_DataIO::RawData owned_out = grid;
   {
      US_LammAstfvm solver_owned( model, sp );
      solver_owned.set_buffer( buf );
      ASSERT_EQ( solver_owned.calculate( owned_out ), 0 );
      ASSERT_NE( solver_owned.bandFormingGradient, nullptr );
      EXPECT_FALSE( solver_owned.bandFormingGradient->is_empty );
      EXPECT_EQ( solver_owned.saltdata, nullptr );
   }
   expectAllFinite( owned_out );

   // Ideal baseline with same band_forming params must differ due to viscosity/density gradient
   US_DataIO::RawData ideal_out = grid;
   {
      US_Buffer ideal_buf;
      ideal_buf.density   = DENS_20W;
      ideal_buf.viscosity = VISC_20W;
      ideal_buf.manual    = true;
      US_LammAstfvm ideal_solver( model, sp );
      ideal_solver.set_buffer( ideal_buf );
      ASSERT_EQ( ideal_solver.calculate( ideal_out ), 0 );
   }
   expectAllFinite( ideal_out );
   EXPECT_GT( rmsDiff( owned_out, ideal_out ), 1.0e-4 );

   // Caller-owned shared Band_Forming_Gradient must survive solver destruction and match
   QList<US_CosedComponent> comps_copy = buf.cosed_component;
   auto                     shared_bfg = std::make_unique<US_Math_BF::Band_Forming_Gradient>(
      sp.meniscus, sp.bottom, sp.band_volume, comps_copy, sp.cp_pathlen, sp.cp_angle );
   ASSERT_TRUE( shared_bfg->get_eigenvalues() );
   ASSERT_TRUE( shared_bfg->calculate_gradient( sp, &grid ) );

   US_DataIO::RawData shared_out = grid;
   {
      US_LammAstfvm solver_shared( model, sp );
      solver_shared.set_buffer( buf, shared_bfg.get(), nullptr );
      EXPECT_EQ( solver_shared.bandFormingGradient, shared_bfg.get() );
      ASSERT_EQ( solver_shared.calculate( shared_out ), 0 );
      EXPECT_EQ( solver_shared.bandFormingGradient, shared_bfg.get() );
   }
   // Must remain valid after solver_shared is destroyed
   EXPECT_FALSE( shared_bfg->is_empty );
   EXPECT_GT( shared_bfg->eigenvalues.size(), 0 );
   EXPECT_LT( rmsDiff( owned_out, shared_out ), 1.0e-12 );
}

TEST_F( TestUSLammAstfvmCosed, SedimentingOnlyBufferWithPrebuiltBfgAndSharedCosedData )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 45000.0, 60 );

   const QVector<double>   times = { 300.0, 1200.0, 2400.0, 3600.0 };
   US_DataIO::RawData      grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 45000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   // Non-diffusing, non-sedimenting base component sets a lower base density than buf.density
   US_CosedComponent base_comp;
   base_comp.name          = QStringLiteral( "TrisBase" );
   base_comp.GUID          = QStringLiteral( "22222222-2222-2222-2222-222222222221" );
   base_comp.s_coeff       = 0.0;
   base_comp.d_coeff       = 0.0;
   base_comp.vbar          = 0.72;
   base_comp.conc          = 0.05;
   base_comp.overlaying    = false;
   base_comp.dens_coeff[0] = 1.005;
   base_comp.visc_coeff[0] = 1.011;

   US_CosedComponent salt =
      makeSedimentingSalt( QStringLiteral( "CsCl" ), QStringLiteral( "22222222-2222-2222-2222-222222222222" ), 2.0 );

   US_Buffer buf;
   buf.density   = 1.15;
   buf.viscosity = 1.05;
   buf.manual    = true;
   buf.cosed_component << base_comp << salt;

   // Prebuild an empty/unrelated bfg and csD = nullptr; codiff_needed is false
   US_Math_BF::Band_Forming_Gradient prebuilt_bfg;
   US_DataIO::RawData                cosed_out = grid;
   {
      US_LammAstfvm solver( model, sp );
      solver.set_buffer( buf, &prebuilt_bfg, nullptr );
      // Direct validate_csd() call when auc_data == nullptr must not crash
      solver.validate_csd();
      ASSERT_EQ( solver.calculate( cosed_out ), 0 );
      ASSERT_NE( solver.saltdata, nullptr );
      EXPECT_FALSE( solver.saltdata->is_empty );
      EXPECT_EQ( solver.cosed_comp_data.size(), 1 );
   }
   expectAllFinite( cosed_out );

   // Now reuse a caller-owned CosedData via csD (converted to run conditions in base buffer)
   US_Math2::SolutionData salt_corr;
   salt_corr.density   = base_comp.dens_coeff[0];
   salt_corr.viscosity = base_comp.visc_coeff[0];
   salt_corr.vbar20    = salt.vbar;
   salt_corr.vbar      = salt.vbar;
   salt_corr.manual    = false;
   US_Math2::data_correction( sp.temperature, salt_corr );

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

   auto shared_csd = std::make_unique<US_LammAstfvm::CosedData>(
      salt_model, sp, &grid, &buf.cosed_component, base_comp.dens_coeff[0], base_comp.visc_coeff[0] );
   ASSERT_FALSE( shared_csd->is_empty );
   ASSERT_GE( shared_csd->sa_data.scanCount(), 2 );
   ASSERT_GE( shared_csd->sa_data.pointCount(), 2 );
   const int last_salt_scan = shared_csd->sa_data.scanCount() - 1;
   const int last_salt_pt   = shared_csd->sa_data.pointCount() - 1;
   EXPECT_GT( std::abs( shared_csd->sa_data.value( last_salt_scan, last_salt_pt ) - shared_csd->sa_data.value( 0, last_salt_pt ) ),
              1.0e-2 );

   US_DataIO::RawData shared_out = grid;
   {
      US_LammAstfvm solver2( model, sp );
      solver2.set_buffer( buf, nullptr, shared_csd.get() );
      EXPECT_EQ( solver2.saltdata, shared_csd.get() );
      ASSERT_EQ( solver2.calculate( shared_out ), 0 );
      EXPECT_EQ( solver2.saltdata, shared_csd.get() );
   }
   // Must remain valid after solver2 destruction
   EXPECT_FALSE( shared_csd->is_empty );
   expectAllFinite( shared_out );
   EXPECT_LT( rmsDiff( cosed_out, shared_out ), 1.0e-10 );
}

TEST_F( TestUSLammAstfvmCosed, CombinedBufferWithTwoEmptyGuidsNoCollision )
{
   US_Model                model = makeSingleModel( 5.0e-13, 4.5e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 42000.0, 45 );
   sp.band_forming               = true;
   sp.band_volume                = 0.015;

   const QVector<double> times = { 300.0, 1200.0, 2700.0 };
   US_DataIO::RawData    grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 42000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   // Two sedimenting components with EMPTY GUIDs + one diffusing component with EMPTY GUID
   US_CosedComponent salt_a = makeSedimentingSalt( QStringLiteral( "SaltA" ), QString(), 0.5, 2.5e-13, 1.1e-5 );
   US_CosedComponent salt_b = makeSedimentingSalt( QStringLiteral( "SaltB" ), QString(), 1.5, 4.0e-13, 9.0e-6 );
   US_CosedComponent diff_c = makeDiffusingComponent( QStringLiteral( "DiffC" ), QString(), 0.3, true );

   US_Buffer         buf_zero_b;
   buf_zero_b.density            = DENS_20W;
   buf_zero_b.viscosity          = VISC_20W;
   buf_zero_b.manual             = true;
   US_CosedComponent salt_b_zero = salt_b;
   salt_b_zero.dens_coeff[2]     = 0.0;
   salt_b_zero.visc_coeff[2]     = 0.0;
   buf_zero_b.cosed_component << salt_a << salt_b_zero << diff_c;

   US_Buffer buf_active_b;
   buf_active_b.density   = DENS_20W;
   buf_active_b.viscosity = VISC_20W;
   buf_active_b.manual    = true;
   buf_active_b.cosed_component << salt_a << salt_b << diff_c;

   US_DataIO::RawData out_zero_b = grid;
   {
      US_LammAstfvm solver( model, sp );
      solver.set_buffer( buf_zero_b );
      ASSERT_EQ( solver.calculate( out_zero_b ), 0 );
      EXPECT_EQ( solver.cosed_comp_data.size(), 2 );
      EXPECT_TRUE( solver.cosed_comp_data.contains( QStringLiteral( "N:SaltA" ) ) );
      EXPECT_TRUE( solver.cosed_comp_data.contains( QStringLiteral( "N:SaltB" ) ) );
   }
   expectAllFinite( out_zero_b );

   US_DataIO::RawData out_active_b = grid;
   {
      US_LammAstfvm solver( model, sp );
      solver.set_buffer( buf_active_b );
      ASSERT_EQ( solver.calculate( out_active_b ), 0 );
      EXPECT_EQ( solver.cosed_comp_data.size(), 2 );
   }
   expectAllFinite( out_active_b );

   // If SaltB collided with SaltA on empty GUID, changing SaltB's coeffs could not diverge cleanly or keys would collide
   EXPECT_GT( rmsDiff( out_zero_b, out_active_b ), 1.0e-4 );
}

TEST_F( TestUSLammAstfvmCosed, SetBufferReuseClearsStaleCosedState )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 40000.0, 40 );

   const QVector<double>   times = { 400.0, 1200.0, 2400.0 };
   US_DataIO::RawData      grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   US_Buffer cosed_buf;
   cosed_buf.density   = DENS_20W;
   cosed_buf.viscosity = VISC_20W;
   cosed_buf.manual    = true;
   cosed_buf.cosed_component << makeSedimentingSalt(
                                   QStringLiteral( "CsCl" ), QStringLiteral( "33333333-3333-3333-3333-333333333333" ), 2.0 )
                             << makeDiffusingComponent( QStringLiteral( "Sucrose" ),
                                                        QStringLiteral( "33333333-3333-3333-3333-333333333334" ),
                                                        0.4,
                                                        false );

   US_Buffer ideal_buf;
   ideal_buf.density   = DENS_20W;
   ideal_buf.viscosity = VISC_20W;
   ideal_buf.manual    = true;

   US_DataIO::RawData cosed_out  = grid;
   US_DataIO::RawData reused_out = grid;
   US_LammAstfvm      reused_solver( model, sp );
   reused_solver.set_buffer( cosed_buf );
   ASSERT_EQ( reused_solver.calculate( cosed_out ), 0 );
   ASSERT_NE( reused_solver.saltdata, nullptr );
   ASSERT_NE( reused_solver.bandFormingGradient, nullptr );

   // Switch the same solver back to a plain ideal buffer
   reused_solver.set_buffer( ideal_buf );
   EXPECT_EQ( reused_solver.saltdata, nullptr );
   EXPECT_EQ( reused_solver.bandFormingGradient, nullptr );
   EXPECT_TRUE( reused_solver.cosed_comp_data.isEmpty() );
   ASSERT_EQ( reused_solver.calculate( reused_out ), 0 );

   US_DataIO::RawData fresh_out = grid;
   US_LammAstfvm      fresh_solver( model, sp );
   fresh_solver.set_buffer( ideal_buf );
   ASSERT_EQ( fresh_solver.calculate( fresh_out ), 0 );

   for ( int ii = 0; ii < fresh_out.scanData.size(); ii++ )
   {
      for ( int jj = 0; jj < fresh_out.scanData[ii].rvalues.size(); jj++ )
      {
         EXPECT_DOUBLE_EQ( reused_out.scanData[ii].rvalues[jj], fresh_out.scanData[ii].rvalues[jj] );
      }
   }
}

TEST_F( TestUSLammAstfvmCosed, TemperatureAndManualBufferScalingExactReduction )
{
   const double            temp_c = 25.0;
   US_SimulationParameters sp     = makeSingleSpeedParams( 50000.0, 20, 5.8, 7.2, 0.005, temp_c );

   const QVector<double>   times = { 200.0, 600.0, 1200.0 };
   US_DataIO::RawData      grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 50000.0, temp_c );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   // Choose s20w high enough that natural dt < 200 s so Case 0 and Case 2 take identical time steps
   const double      s20w      = 2.0e-12;
   const double      D20w      = 5.5e-7;
   US_Model          model_20w = makeSingleModel( s20w, D20w, 1.0 );

   // Non-diffusing/non-sedimenting placeholder cosed component so Case 2 runs with zero gradient increments
   US_CosedComponent zero_inc_comp;
   zero_inc_comp.name          = QStringLiteral( "ZeroInc" );
   zero_inc_comp.GUID          = QStringLiteral( "44444444-4444-4444-4444-444444444441" );
   zero_inc_comp.conc          = 0.1;
   zero_inc_comp.vbar          = TYPICAL_VBAR;
   zero_inc_comp.dens_coeff[0] = 1.05;
   zero_inc_comp.visc_coeff[0] = 1.015;

   for ( const bool is_manual : { true, false } )
   {
      US_Buffer cosed_buf;
      cosed_buf.density   = 1.05;
      cosed_buf.viscosity = 1.015;
      cosed_buf.manual    = is_manual;
      cosed_buf.cosed_component << zero_inc_comp;

      US_DataIO::RawData cosed_out = grid;
      {
         US_LammAstfvm solver_cosed( model_20w, sp );
         solver_cosed.set_buffer( cosed_buf );
         ASSERT_EQ( solver_cosed.calculate( cosed_out ), 0 );
      }
      expectAllFinite( cosed_out );

      US_Math2::SolutionData sol_data;
      sol_data.density   = cosed_buf.density;
      sol_data.viscosity = cosed_buf.viscosity;
      sol_data.vbar20    = TYPICAL_VBAR;
      sol_data.vbar      = TYPICAL_VBAR;
      sol_data.manual    = is_manual;
      US_Math2::data_correction( temp_c, sol_data );

      US_Model           model_run = makeSingleModel( s20w / sol_data.s20w_correction, D20w / sol_data.D20w_correction, 1.0 );
      US_DataIO::RawData ideal_out = grid;
      {
         US_Buffer ideal_buf;
         ideal_buf.density   = cosed_buf.density;
         ideal_buf.viscosity = cosed_buf.viscosity;
         ideal_buf.manual    = is_manual;
         US_LammAstfvm solver_ideal( model_run, sp );
         solver_ideal.set_buffer( ideal_buf );
         ASSERT_EQ( solver_ideal.calculate( ideal_out ), 0 );
      }
      expectAllFinite( ideal_out );

      // Exact algebraic agreement between Case 2 zero-increment reduction and ideal Case 0 at (s_run, D_run)
      EXPECT_LT( rmsDiff( cosed_out, ideal_out ), 1.0e-9 ) << "manual=" << is_manual;
   }
}

TEST_F( TestUSLammAstfvmCosed, AstfemRsaCosedNonMutationUniformVsBandAndSizeGuard )
{
   US_SimulationParameters sp = makeSingleSpeedParams( 40000.0, 40 );
   sp.meshType                = US_SimulationParameters::ASTFEM;
   sp.gridType                = US_SimulationParameters::MOVING;
   sp.band_forming            = false;
   sp.band_volume             = 0.015;

   const QVector<double> times = { 120.0, 600.0, 1800.0 };
   US_DataIO::RawData    grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   const double             expected_molar = 1.75;
   US_Model                 model          = makeSingleModel( 2.0e-13, 1.0e-5, 0.5, expected_molar, 0.251 );

   QList<US_CosedComponent> comps;
   US_CosedComponent        cc = makeSedimentingSalt( model.components[0].name, model.components[0].analyteGUID, expected_molar );
   cc.overlaying               = true;
   comps << cc;

   // Case A: !simparams.band_forming must NOT mutate model and must fill uniformly even if overlaying == true
   US_DataIO::RawData out_non_bf_overlay = grid;
   {
      US_Astfem_RSA rsa( model, sp );
      rsa.setTimeInterpolation( false );
      rsa.set_simout_flag( false );
      ASSERT_EQ( rsa.calculate( out_non_bf_overlay, comps ), 0 );
   }
   EXPECT_DOUBLE_EQ( model.components[0].molar_concentration, expected_molar );
   EXPECT_DOUBLE_EQ( model.components[0].signal_concentration, 0.5 );
   expectAllFinite( out_non_bf_overlay );

   comps[0].overlaying                 = false;
   US_DataIO::RawData out_non_bf_lower = grid;
   {
      US_Astfem_RSA rsa( model, sp );
      rsa.setTimeInterpolation( false );
      rsa.set_simout_flag( false );
      ASSERT_EQ( rsa.calculate( out_non_bf_lower, comps ), 0 );
   }
   EXPECT_LT( rmsDiff( out_non_bf_overlay, out_non_bf_lower ), 1.0e-12 );

   // Early scan plateau near cell center should match ~expected_molar, not zero!
   const int mid_idx = static_cast<int>( grid.xvalues.size() / 2 );
   EXPECT_GT( out_non_bf_overlay.value( 0, mid_idx ), 1.0 );

   // Case B: simparams.band_forming == true separates overlaying (lamella) vs lower fill
   sp.band_forming                 = true;
   comps[0].overlaying             = true;
   US_DataIO::RawData out_bf_upper = grid;
   {
      US_Astfem_RSA rsa( model, sp );
      rsa.setTimeInterpolation( false );
      rsa.set_simout_flag( false );
      ASSERT_EQ( rsa.calculate( out_bf_upper, comps ), 0 );
   }
   expectAllFinite( out_bf_upper );

   comps[0].overlaying             = false;
   US_DataIO::RawData out_bf_lower = grid;
   {
      US_Astfem_RSA rsa( model, sp );
      rsa.setTimeInterpolation( false );
      rsa.set_simout_flag( false );
      ASSERT_EQ( rsa.calculate( out_bf_lower, comps ), 0 );
   }
   expectAllFinite( out_bf_lower );
   EXPECT_GT( rmsDiff( out_bf_upper, out_bf_lower ), 1.0e-2 );

   // Case C: mismatched cosed_comps sizes (empty or extra) must run safely without out-of-bounds access
   QList<US_CosedComponent> empty_comps;
   US_DataIO::RawData       out_empty = grid;
   {
      US_Astfem_RSA rsa( model, sp );
      rsa.setTimeInterpolation( false );
      ASSERT_EQ( rsa.calculate( out_empty, empty_comps ), 0 );
   }
   expectAllFinite( out_empty );

   QList<US_CosedComponent> extra_comps = comps;
   extra_comps << makeSedimentingSalt( QStringLiteral( "ExtraSalt" ), QStringLiteral( "999" ), 1.0 );
   US_DataIO::RawData out_extra = grid;
   {
      US_Astfem_RSA rsa( model, sp );
      rsa.setTimeInterpolation( false );
      ASSERT_EQ( rsa.calculate( out_extra, extra_comps ), 0 );
   }
   expectAllFinite( out_extra );
}

TEST_F( TestUSLammAstfvmCosed, CosedDataInterpolationGuardsAndAdjustSdEdgeCases )
{
   // 1. Edge guards on CosedData::InterpolateCCosed
   US_LammAstfvm::CosedData empty_csd;
   double                   dens[4] = { 1.0, 1.0, 1.0, 1.0 };
   double                   visc[4] = { 0.01, 0.01, 0.01, 0.01 };
   const double             xs[4]   = { 5.8, 6.2, 6.7, 7.2 };

   // N <= 0, null pointers, empty container
   empty_csd.InterpolateCCosed( 0, xs, 100.0, dens, visc );
   empty_csd.InterpolateCCosed( -2, xs, 100.0, dens, visc );
   empty_csd.InterpolateCCosed( 4, nullptr, 100.0, dens, visc );
   empty_csd.InterpolateCCosed( 4, xs, 100.0, nullptr, visc );
   empty_csd.InterpolateCCosed( 4, xs, 100.0, dens, nullptr );
   empty_csd.InterpolateCCosed( 4, xs, 100.0, dens, visc );
   EXPECT_DOUBLE_EQ( dens[0], 1.0 );
   EXPECT_DOUBLE_EQ( visc[0], 0.01 );

   // Degenerate t1 == t0, dx == 0, negative concentration, and out-of-range x/t
   US_CosedComponent cc = makeSedimentingSalt( QStringLiteral( "SaltEdge" ), QString(), 1.0 );
   empty_csd.cosed_components << cc;
   US_Model::SimulationComponent mc;
   mc.name = cc.name;
   empty_csd.model.components << mc;

   US_DataIO::RawData degen;
   degen.xvalues = { 6.0, 6.0, 7.0 }; // duplicate x -> dx == 0.0 in first interval
   US_DataIO::Scan s0;
   s0.seconds = 100.0;
   s0.rvalues = { -0.5, 1.0, 2.0 };
   US_DataIO::Scan s1;
   s1.seconds = 100.0; // t1 == t0
   s1.rvalues = { -1.0, 1.0, 2.0 };
   degen.scanData << s0 << s1;
   empty_csd.cosed_comp_data[QStringLiteral( "N:SaltEdge" )] = degen;

   double dens_zero[4] = { 0.0, 0.0, 0.0, 0.0 };
   double visc_zero[4] = { 0.0, 0.0, 0.0, 0.0 };
   empty_csd.InterpolateCCosed( 4, xs, 50.0, dens_zero, visc_zero );  // t < t0, x[0] < xs[0], x[3] > xs[2]
   empty_csd.InterpolateCCosed( 4, xs, 500.0, dens_zero, visc_zero ); // t > t1
   for ( int jj = 0; jj < 4; jj++ )
   {
      EXPECT_TRUE( std::isfinite( dens_zero[jj] ) );
      EXPECT_TRUE( std::isfinite( visc_zero[jj] ) );
   }
   // At x = 5.8 (< 6.0), clamped Cm was negative (-0.5/-1.0 -> 0.0), so increment must be 0
   EXPECT_DOUBLE_EQ( dens_zero[0], 0.0 );
   EXPECT_DOUBLE_EQ( visc_zero[0], 0.0 );

   // 2. Zero-buoyancy (vbar * DENS_20W == 1.0) guard in full solve
   US_SimulationParameters sp    = makeSingleSpeedParams( 40000.0, 30 );
   const QVector<double>   times = { 300.0, 900.0, 1800.0 };
   US_DataIO::RawData      grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   US_Model  zero_buoy_model = makeSingleModel( 3.0e-13, 5.0e-7, 1.0, 0.0, 1.0 / DENS_20W );
   US_Buffer zero_buoy_buf;
   zero_buoy_buf.density   = DENS_20W;
   zero_buoy_buf.viscosity = VISC_20W;
   zero_buoy_buf.manual    = true;
   zero_buoy_buf.cosed_component << makeDiffusingComponent( QStringLiteral( "ZeroBuoy" ), QString(), 1.0, false );

   US_DataIO::RawData zero_buoy_out = grid;
   US_LammAstfvm      zero_buoy_solver( zero_buoy_model, sp );
   zero_buoy_solver.set_buffer( zero_buoy_buf );
   ASSERT_EQ( zero_buoy_solver.calculate( zero_buoy_out ), 0 );
   expectAllFinite( zero_buoy_out );

   // 3. Non-positive viscosity guard in full solve: normal buoyant solute with local Cm == 1.0
   // and visc_coeff[2] = -1.5 so curVisc = VISC_20W - 1.5 <= -0.4984 <= 0 across the cell.
   US_Model  buoyant_model = makeSingleModel( 3.0e-13, 5.0e-7, 1.0, 0.0, TYPICAL_VBAR );
   US_Buffer neg_visc_buf;
   neg_visc_buf.density      = DENS_20W;
   neg_visc_buf.viscosity    = VISC_20W;
   neg_visc_buf.manual       = true;
   US_CosedComponent extreme = makeDiffusingComponent( QStringLiteral( "NegVisc" ), QString(), 1.0, false );
   extreme.visc_coeff[2]     = -1.5; // drives curVisc <= -0.4984 <= 0 where Cm == 1.0
   neg_visc_buf.cosed_component << extreme;

   US_DataIO::RawData guarded_out = grid;
   US_LammAstfvm      guarded_solver( buoyant_model, sp );
   guarded_solver.set_buffer( neg_visc_buf );
   ASSERT_EQ( guarded_solver.calculate( guarded_out ), 0 );
   expectAllFinite( guarded_out );

   // Verify the guard actually triggered: with s_adj = 0 and D_adj = 0 across the cell,
   // the concentration remains unshifted at the initial loading (1.0), unlike a normal solve.
   for ( int ii = 0; ii < guarded_out.scanData.size(); ii++ )
   {
      for ( int jj = 0; jj < guarded_out.xvalues.size(); jj++ )
      {
         EXPECT_NEAR( guarded_out.scanData[ii].rvalues[jj], 1.0, 1.0e-6 ) << "shifted at scan " << ii << " point " << jj;
      }
   }

   // Sanity check: the same buoyant solute with positive viscosity DOES sediment
   US_Buffer pos_visc_buf;
   pos_visc_buf.density   = DENS_20W;
   pos_visc_buf.viscosity = VISC_20W;
   pos_visc_buf.manual    = true;
   pos_visc_buf.cosed_component << makeDiffusingComponent( QStringLiteral( "PosVisc" ), QString(), 1.0, false );
   US_DataIO::RawData control_out = grid;
   US_LammAstfvm      control_solver( buoyant_model, sp );
   control_solver.set_buffer( pos_visc_buf );
   ASSERT_EQ( control_solver.calculate( control_out ), 0 );
   EXPECT_GT( rmsDiff( control_out, guarded_out ), 1.0e-2 );
}

TEST_F( TestUSLammAstfvmCosed, SparseScansAndTrimmedRadiiMatchDenseReference )
{
   US_Model                model = makeSingleModel( 4.5e-13, 4.8e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 45000.0, 120 );

   QVector<double>         dense_times;
   dense_times.reserve( 240 );
   for ( int ii = 1; ii <= 240; ii++ )
   {
      dense_times << static_cast<double>( ii ) * 30.0;
   }
   US_DataIO::RawData ref_data = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, dense_times, 45000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, ref_data );

   US_Buffer buf;
   buf.density   = DENS_20W;
   buf.viscosity = VISC_20W;
   buf.manual    = false;
   buf.cosed_component << makeSedimentingSalt(
      QStringLiteral( "CsCl" ), QStringLiteral( "55555555-5555-5555-5555-555555555551" ), 2.0 );

   {
      US_LammAstfvm ref_solver( model, sp );
      ref_solver.set_buffer( buf );
      ASSERT_EQ( ref_solver.calculate( ref_data ), 0 );
   }
   expectAllFinite( ref_data );

   auto extractExpectedSlice = [&]( const US_DataIO::RawData& subset )
   {
      US_DataIO::RawData expected = subset;
      for ( int si = 0; si < subset.scanData.size(); si++ )
      {
         int ref_si = -1;
         for ( int r = 0; r < ref_data.scanData.size(); r++ )
         {
            if ( qFuzzyCompare( ref_data.scanData[r].seconds, subset.scanData[si].seconds ) )
            {
               ref_si = r;
               break;
            }
         }
         EXPECT_GE( ref_si, 0 ) << "missing time " << subset.scanData[si].seconds;
         for ( int pi = 0; pi < subset.xvalues.size(); pi++ )
         {
            int ref_pi = -1;
            for ( int rp = 0; rp < ref_data.xvalues.size(); rp++ )
            {
               if ( qFuzzyCompare( ref_data.xvalues[rp], subset.xvalues[pi] ) )
               {
                  ref_pi = rp;
                  break;
               }
            }
            EXPECT_GE( ref_pi, 0 ) << "missing radius " << subset.xvalues[pi];
            if ( ref_si >= 0 && ref_pi >= 0 )
            {
               expected.setValue( si, pi, ref_data.value( ref_si, ref_pi ) );
            }
         }
      }
      return expected;
   };

   // 1-scan, 2-scan, 4-scan full radius, and trimmed-radius [6.0, 6.8] datasets must match the 240-scan reference
   const QList<QPair<QVector<double>, QPair<double, double>>> cases = {
      { { 60.0 }, { sp.meniscus, sp.bottom } },
      { { 60.0, 3600.0 }, { sp.meniscus, sp.bottom } },
      { { 300.0, 1800.0, 3600.0, 7200.0 }, { sp.meniscus, sp.bottom } },
      { { 300.0, 1800.0, 3600.0, 7200.0 }, { 6.0, 6.8 } },
   };

   for ( const auto& tc : cases )
   {
      US_DataIO::RawData       out      = makeRawGrid( tc.second.first, tc.second.second, sp.radial_resolution, tc.first, 45000.0 );
      const US_DataIO::RawData expected = extractExpectedSlice( out );

      US_LammAstfvm            solver( model, sp );
      solver.set_buffer( buf );
      ASSERT_EQ( solver.calculate( out ), 0 );
      EXPECT_LE( rmsDiff( out, expected ), 1.0e-10 ) << "scans=" << tc.first.size() << " r0=" << tc.second.first;
   }
}

TEST_F( TestUSLammAstfvmCosed, BandFormingDualLayerSedimentingSalt )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 40000.0, 45 );
   sp.band_forming               = true;
   sp.band_volume                = 0.015;

   const QVector<double> times = { 60.0, 900.0, 2700.0 };
   US_DataIO::RawData    grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   auto makeLayerSalt = []( double conc, bool overlaying )
   {
      US_CosedComponent cc = makeSedimentingSalt(
         QStringLiteral( "CsCl" ), QStringLiteral( "66666666-6666-6666-6666-666666666661" ), conc, 2.5e-13, 1.0e-5 );
      cc.overlaying = overlaying;
      return cc;
   };

   auto runPair = [&]( double c_up, double c_lo, bool up_first )
   {
      US_Buffer buf;
      buf.density   = DENS_20W;
      buf.viscosity = VISC_20W;
      buf.manual    = true;
      if ( up_first )
      {
         buf.cosed_component << makeLayerSalt( c_up, true ) << makeLayerSalt( c_lo, false );
      }
      else
      {
         buf.cosed_component << makeLayerSalt( c_lo, false ) << makeLayerSalt( c_up, true );
      }
      US_DataIO::RawData out = grid;
      US_LammAstfvm      solver( model, sp );
      solver.set_buffer( buf );
      EXPECT_EQ( solver.calculate( out ), 0 );
      if ( solver.saltdata != nullptr )
      {
         const auto& sa = solver.saltdata->sa_data;
         EXPECT_GE( sa.scanData.size(), 2 );
         EXPECT_GE( sa.xvalues.size(), 10 );
      }
      return out;
   };

   // Equal 0.5/0.5 in both input orders must match uniformly and match a uniform 0.5 M baseline
   const US_DataIO::RawData eq_ab = runPair( 0.5, 0.5, true );
   const US_DataIO::RawData eq_ba = runPair( 0.5, 0.5, false );
   EXPECT_LT( rmsDiff( eq_ab, eq_ba ), 1.0e-12 );

   // Upper-heavy 0.8/0.2 in both input orders
   const US_DataIO::RawData up_ab = runPair( 0.8, 0.2, true );
   const US_DataIO::RawData up_ba = runPair( 0.8, 0.2, false );
   EXPECT_LT( rmsDiff( up_ab, up_ba ), 1.0e-12 );

   // Lower-heavy 0.2/0.8 in both input orders
   const US_DataIO::RawData lo_ab = runPair( 0.2, 0.8, true );
   const US_DataIO::RawData lo_ba = runPair( 0.2, 0.8, false );
   EXPECT_LT( rmsDiff( lo_ab, lo_ba ), 1.0e-12 );

   // Verify distinct physical solutions for uniform, upper-heavy, and lower-heavy profiles
   EXPECT_GT( rmsDiff( up_ab, eq_ab ), 1.0e-4 );
   EXPECT_GT( rmsDiff( lo_ab, eq_ab ), 1.0e-4 );
   EXPECT_GT( rmsDiff( up_ab, lo_ab ), 1.0e-4 );

   // Directly verify US_Astfem_RSA produces uniform 0.5 M (no boundary zeroing) for equal 0.5/0.5
   QList<US_CosedComponent> eq_norm;
   US_CosedComponent        eq_cc = makeLayerSalt( 0.0, false );
   eq_cc.concentration_offset     = 0.5;
   eq_norm << eq_cc;

   US_Model rsa_model                  = makeSingleModel( 2.5e-13, 1.0e-5, 0.5, 0.5, 0.251 );
   rsa_model.components[0].name        = eq_cc.name;
   rsa_model.components[0].analyteGUID = eq_cc.GUID;
   sp.sim_speed_prof.clear();
   US_DataIO::RawData rsa_eq_out = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, { 120.0, 600.0 }, 40000.0 );
   {
      US_Astfem_RSA rsa( rsa_model, sp );
      rsa.setTimeInterpolation( false );
      rsa.set_simout_flag( true );
      ASSERT_EQ( rsa.calculate( rsa_eq_out, eq_norm ), 0 );
   }
   ASSERT_GT( rsa_eq_out.scanCount(), 0 );
   for ( int pj = 0; pj < rsa_eq_out.pointCount() / 2; pj++ )
   {
      EXPECT_GT( rsa_eq_out.value( 0, pj ), 0.4 ) << "unexpected depletion at radius idx " << pj;
   }
}

TEST_F( TestUSLammAstfvmCosed, StaleCosedDataRejectedOnReuseAndSharedMismatch )
{
   US_Model                model    = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp_short = makeSingleSpeedParams( 45000.0, 10 );
   US_SimulationParameters sp_long  = makeSingleSpeedParams( 45000.0, 120 );

   const QVector<double>   short_times = { 120.0, 300.0, 600.0 };
   const QVector<double>   long_times  = { 600.0, 3600.0, 7200.0 };
   US_DataIO::RawData      grid_short =
      makeRawGrid( sp_short.meniscus, sp_short.bottom, sp_short.radial_resolution, short_times, 45000.0 );
   US_DataIO::RawData grid_long = makeRawGrid( sp_long.meniscus, sp_long.bottom, sp_long.radial_resolution, long_times, 45000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp_short, grid_short );
   US_AstfemMath::timestate_from_speedsteps( sp_long, grid_long );

   US_Buffer buf_2m;
   buf_2m.density   = DENS_20W;
   buf_2m.viscosity = VISC_20W;
   buf_2m.manual    = true;
   buf_2m.cosed_component << makeSedimentingSalt(
      QStringLiteral( "CsCl" ), QStringLiteral( "77777777-7777-7777-7777-777777777771" ), 2.0 );

   // 1. Solver reused from 600 s dataset to 7200 s dataset must invalidate and rebuild saltdata
   US_SimulationParameters sp_mut    = sp_short;
   US_DataIO::RawData      out_short = grid_short;
   US_DataIO::RawData      out_long  = grid_long;
   US_LammAstfvm           reused_solver( model, sp_mut );
   reused_solver.set_buffer( buf_2m );
   ASSERT_EQ( reused_solver.calculate( out_short ), 0 );
   ASSERT_NE( reused_solver.saltdata, nullptr );

   sp_mut = sp_long;
   ASSERT_EQ( reused_solver.calculate( out_long ), 0 );

   US_DataIO::RawData fresh_long = grid_long;
   US_LammAstfvm      fresh_solver( model, sp_long );
   fresh_solver.set_buffer( buf_2m );
   ASSERT_EQ( fresh_solver.calculate( fresh_long ), 0 );
   EXPECT_LT( rmsDiff( out_long, fresh_long ), 1.0e-12 );

   // 2. Caller-owned CosedData built for 0.1 M passed into a 2.0 M buffer must be ignored without deleting it
   US_CosedComponent salt_01m =
      makeSedimentingSalt( QStringLiteral( "CsCl" ), QStringLiteral( "77777777-7777-7777-7777-777777777771" ), 0.1 );
   US_Model salt_01m_model                  = makeSingleModel( salt_01m.s_coeff, salt_01m.d_coeff, 0.1, 0.1, salt_01m.vbar );
   salt_01m_model.components[0].name        = salt_01m.name;
   salt_01m_model.components[0].analyteGUID = salt_01m.GUID;
   QList<US_CosedComponent> list_01m;
   list_01m << salt_01m;
   auto stale_shared =
      std::make_unique<US_LammAstfvm::CosedData>( salt_01m_model, sp_long, &grid_long, &list_01m, DENS_20W, VISC_20W );
   ASSERT_FALSE( stale_shared->is_empty );

   US_DataIO::RawData out_rebuilt = grid_long;
   {
      US_LammAstfvm solver_mismatch( model, sp_long );
      solver_mismatch.set_buffer( buf_2m, nullptr, stale_shared.get() );
      ASSERT_EQ( solver_mismatch.calculate( out_rebuilt ), 0 );
      EXPECT_NE( solver_mismatch.saltdata, stale_shared.get() );
   }
   EXPECT_FALSE( stale_shared->is_empty );
   EXPECT_DOUBLE_EQ( stale_shared->cosed_components[0].conc, 0.1 );
   EXPECT_LT( rmsDiff( out_rebuilt, fresh_long ), 1.0e-12 );
}

TEST_F( TestUSLammAstfvmCosed, NonBandFormingIgnoresResidualBandVolumeForDiffusingBuffer )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp_nz = makeSingleSpeedParams( 40000.0, 40 );
   sp_nz.band_forming            = false;
   sp_nz.band_volume             = 0.015;

   US_SimulationParameters sp_z = sp_nz;
   sp_z.band_volume             = 0.0;

   const QVector<double> times = { 200.0, 1000.0, 2400.0 };
   US_DataIO::RawData    grid  = makeRawGrid( sp_nz.meniscus, sp_nz.bottom, sp_nz.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp_nz, grid );
   US_AstfemMath::timestate_from_speedsteps( sp_z, grid );

   US_Buffer buf;
   buf.density   = DENS_20W;
   buf.viscosity = VISC_20W;
   buf.manual    = true;
   buf.cosed_component << makeDiffusingComponent(
      QStringLiteral( "Sucrose" ), QStringLiteral( "88888888-8888-8888-8888-888888888881" ), 0.5, true );

   US_DataIO::RawData out_nz = grid;
   {
      US_LammAstfvm solver_nz( model, sp_nz );
      solver_nz.set_buffer( buf );
      ASSERT_EQ( solver_nz.calculate( out_nz ), 0 );
   }

   US_DataIO::RawData out_z = grid;
   {
      US_LammAstfvm solver_z( model, sp_z );
      solver_z.set_buffer( buf );
      ASSERT_EQ( solver_z.calculate( out_z ), 0 );
   }

   EXPECT_LT( rmsDiff( out_nz, out_z ), 1.0e-12 );
}

TEST_F( TestUSLammAstfvmCosed, FailedSaltSolveReturnsError )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 40000.0, 30 );

   // Composite scan times with a scan outside the single speed step cause US_Astfem_RSA::calculate to fail
   US_DataIO::RawData      bad_grid = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, { 300.0, 2500.0 }, 40000.0 );
   bad_grid.scanData[0].rpm         = 20000.0;
   bad_grid.scanData[1].rpm         = 40000.0;

   US_Buffer buf;
   buf.density   = DENS_20W;
   buf.viscosity = VISC_20W;
   buf.manual    = true;
   buf.cosed_component << makeSedimentingSalt(
      QStringLiteral( "CsCl" ), QStringLiteral( "99999999-9999-9999-9999-999999999991" ), 2.0 );

   US_Model                 salt_model = makeSingleModel( 3.0e-13, 1.0e-5, 2.0, 2.0, 0.251 );
   US_LammAstfvm::CosedData direct_csd( salt_model, sp, &bad_grid, &buf.cosed_component, DENS_20W, VISC_20W );
   EXPECT_TRUE( direct_csd.is_empty );

   US_LammAstfvm solver( model, sp );
   solver.set_buffer( buf );
   EXPECT_NE( solver.calculate( bad_grid ), 0 );
}

TEST_F( TestUSLammAstfvmCosed, ManualBufferZeroFallbackNoDoubleTempScaling )
{
   const double            temp_c = 37.0;
   US_SimulationParameters sp     = makeSingleSpeedParams( 45000.0, 30, 5.8, 7.2, 0.005, temp_c );
   const QVector<double>   times  = { 300.0, 900.0, 1800.0 };
   US_DataIO::RawData      grid   = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 45000.0, temp_c );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   US_Model model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );

   double   dens_wt = DENS_20W;
   double   visc_wt = VISC_20W;
   US_Math2::water_properties( temp_c, dens_wt, visc_wt );

   const double      run_dens = 1.02;
   const double      run_visc = 0.75;

   // Manual buffer where cosed_component leaves dens_coeff[0] / visc_coeff[0] as 0.0
   US_CosedComponent salt_zero_base = makeSedimentingSalt(
      QStringLiteral( "CsCl" ), QStringLiteral( "aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaa1" ), 1.0, 3.0e-13, 1.0e-5 );
   salt_zero_base.dens_coeff[0] = 0.0;
   salt_zero_base.visc_coeff[0] = 0.0;

   US_Buffer buf_fallback;
   buf_fallback.density   = run_dens;
   buf_fallback.viscosity = run_visc;
   buf_fallback.manual    = true;
   buf_fallback.cosed_component << salt_zero_base;

   // Reference with explicit 20 C-referenced base coefficients matching (run_dens, run_visc) at 37 C
   US_CosedComponent salt_explicit_base = salt_zero_base;
   salt_explicit_base.dens_coeff[0]     = run_dens * DENS_20W / dens_wt;
   salt_explicit_base.visc_coeff[0]     = run_visc * VISC_20W / visc_wt;

   US_Buffer buf_ref = buf_fallback;
   buf_ref.cosed_component.clear();
   buf_ref.cosed_component << salt_explicit_base;

   US_DataIO::RawData out_fallback = grid;
   {
      US_LammAstfvm solver( model, sp );
      solver.set_buffer( buf_fallback );
      ASSERT_EQ( solver.calculate( out_fallback ), 0 );
   }

   US_DataIO::RawData out_ref = grid;
   {
      US_LammAstfvm solver( model, sp );
      solver.set_buffer( buf_ref );
      ASSERT_EQ( solver.calculate( out_ref ), 0 );
   }

   expectAllFinite( out_fallback );
   expectAllFinite( out_ref );
   EXPECT_LT( rmsDiff( out_fallback, out_ref ), 1.0e-10 );
}

TEST_F( TestUSLammAstfvmCosed, StretchedRotorMeniscusAndBottomMatchAstfem )
{
   const double            rpm        = 45000.0;
   const double            rotor_c0   = 0.0;
   const double            rotor_c1   = 8.4e-12;
   const double            stretch    = rotor_c0 * rpm + rotor_c1 * rpm * rpm;
   const double            bottom_pos = 7.20;
   const double            meniscus   = 5.80 + stretch;
   const double            bottom     = bottom_pos + stretch;
   const double            dr         = 0.001;

   US_SimulationParameters sp = makeSingleSpeedParams( rpm, 60, meniscus, bottom, dr );
   sp.bottom_position         = bottom_pos;
   sp.rotorcoeffs[0]          = rotor_c0;
   sp.rotorcoeffs[1]          = rotor_c1;

   const QVector<double> times = { 600.0, 1800.0, 3600.0 };
   US_DataIO::RawData    grid  = makeRawGrid( sp.meniscus, sp.bottom, dr, times, rpm );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   US_Model  model = makeSingleModel( 6.0e-13, 4.5e-7, 1.0 );

   US_Buffer ideal_buf;
   ideal_buf.density   = DENS_20W;
   ideal_buf.viscosity = VISC_20W;
   ideal_buf.manual    = true;

   // Reference US_Astfem_RSA solution on the stretched geometry
   US_SimulationParameters sp_rsa = sp;
   sp_rsa.meshType                = US_SimulationParameters::ASTFEM;
   US_DataIO::RawData rsa_out     = grid;
   {
      US_Astfem_RSA rsa( model, sp_rsa );
      rsa.set_buffer( ideal_buf );
      ASSERT_EQ( rsa.calculate( rsa_out ), 0 );
   }
   expectAllFinite( rsa_out );

   // Ideal non-cosed US_LammAstfvm solution
   US_DataIO::RawData astfvm_ideal_out = grid;
   {
      US_LammAstfvm solver( model, sp );
      solver.set_buffer( ideal_buf );
      ASSERT_EQ( solver.calculate( astfvm_ideal_out ), 0 );
   }
   expectAllFinite( astfvm_ideal_out );

   // Zero-increment co-sedimenting + diffusing buffer so Band_Forming_Gradient and CosedData geometry alignment are tested
   US_CosedComponent zero_diff =
      makeDiffusingComponent( QStringLiteral( "ZeroDiff" ), QStringLiteral( "bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbb1" ), 0.5, true );
   zero_diff.dens_coeff[2] = 0.0;
   zero_diff.visc_coeff[2] = 0.0;

   US_CosedComponent zero_salt =
      makeSedimentingSalt( QStringLiteral( "ZeroSalt" ), QStringLiteral( "bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbb2" ), 1.0 );
   zero_salt.dens_coeff[2] = 0.0;
   zero_salt.visc_coeff[2] = 0.0;

   US_Buffer zero_cosed_buf = ideal_buf;
   zero_cosed_buf.cosed_component << zero_diff << zero_salt;

   US_DataIO::RawData astfvm_cosed_out = grid;
   {
      US_LammAstfvm solver( model, sp );
      solver.set_buffer( zero_cosed_buf );
      ASSERT_EQ( solver.calculate( astfvm_cosed_out ), 0 );
      ASSERT_NE( solver.bandFormingGradient, nullptr );
      EXPECT_FALSE( solver.bandFormingGradient->is_empty );
      EXPECT_DOUBLE_EQ( solver.bandFormingGradient->meniscus, sp.meniscus );
      EXPECT_DOUBLE_EQ( solver.bandFormingGradient->bottom, sp.bottom );
      ASSERT_NE( solver.saltdata, nullptr );
      EXPECT_FALSE( solver.saltdata->is_empty );
      ASSERT_GE( solver.saltdata->sa_data.xvalues.size(), 2 );
      EXPECT_NEAR( solver.saltdata->sa_data.xvalues.first(), sp.meniscus, 1.0e-9 );
      EXPECT_NEAR( solver.saltdata->sa_data.xvalues.last(), sp.bottom, dr );
      EXPECT_TRUE( solver.saltdata->is_suitable(
         sp, solver.saltdata->cosed_components, DENS_20W, VISC_20W, times.constLast(), sp.temperature ) );
   }
   expectAllFinite( astfvm_cosed_out );

   auto boundaryRms = [&]( const US_DataIO::RawData& a, const US_DataIO::RawData& b )
   {
      double sum_sq = 0.0;
      int    count  = 0;
      for ( int ii = 0; ii < a.scanData.size() && ii < b.scanData.size(); ii++ )
      {
         for ( int jj = 0; jj < a.xvalues.size() && jj < b.xvalues.size(); jj++ )
         {
            if ( a.xvalues[jj] <= sp.bottom - 0.1 )
            {
               const double d = a.scanData[ii].rvalues[jj] - b.scanData[ii].rvalues[jj];
               sum_sq += d * d;
               count++;
            }
         }
      }
      return ( count > 0 ) ? std::sqrt( sum_sq / static_cast<double>( count ) ) : 0.0;
   };

   auto boundaryMidpoint = [&]( const US_DataIO::RawData& d, int scan_idx )
   {
      const int n_pts = static_cast<int>( d.xvalues.size() );
      for ( int jj = 1; jj < n_pts; jj++ )
      {
         if ( d.xvalues[jj] > sp.bottom - 0.1 )
         {
            break;
         }
         const double c0 = d.scanData[scan_idx].rvalues[jj - 1];
         const double c1 = d.scanData[scan_idx].rvalues[jj];
         if ( c0 <= 0.5 && c1 >= 0.5 )
         {
            const double frac = ( c1 > c0 ) ? ( 0.5 - c0 ) / ( c1 - c0 ) : 0.0;
            return d.xvalues[jj - 1] + frac * ( d.xvalues[jj] - d.xvalues[jj - 1] );
         }
      }
      return 0.0;
   };

   EXPECT_LT( boundaryRms( astfvm_ideal_out, rsa_out ), 0.005 );
   EXPECT_LT( boundaryRms( astfvm_cosed_out, rsa_out ), 0.005 );
   EXPECT_LT( boundaryRms( astfvm_ideal_out, astfvm_cosed_out ), 0.005 );

   for ( int si = 0; si < times.size(); si++ )
   {
      const double mid_rsa   = boundaryMidpoint( rsa_out, si );
      const double mid_ideal = boundaryMidpoint( astfvm_ideal_out, si );
      const double mid_cosed = boundaryMidpoint( astfvm_cosed_out, si );
      ASSERT_GT( mid_rsa, sp.meniscus );
      EXPECT_LT( std::abs( mid_ideal - mid_rsa ), 0.002 ) << "scan " << si;
      EXPECT_LT( std::abs( mid_cosed - mid_rsa ), 0.002 ) << "scan " << si;
   }
}

TEST_F( TestUSLammAstfvmCosed, LegacyCoSedSoluteSucceedsForIndex0And1 )
{
   const double            rpm   = 40000.0;
   US_SimulationParameters sp    = makeSingleSpeedParams( rpm, 60 );
   const QVector<double>   times = { 300.0, 1200.0, 3600.0 };
   US_DataIO::RawData      grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, rpm );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   US_Model::SimulationComponent salt;
   salt.name                 = QStringLiteral( "CsCl" );
   salt.analyteGUID          = QStringLiteral( "cccccccc-cccc-cccc-cccc-ccccccccccc1" );
   salt.s                    = 2.5e-13;
   salt.D                    = 1.0e-5;
   salt.vbar20               = 0.251;
   salt.signal_concentration = 2.0;
   salt.molar_concentration  = 2.0;

   US_Model::SimulationComponent protein;
   protein.name                 = QStringLiteral( "Protein" );
   protein.analyteGUID          = QStringLiteral( "cccccccc-cccc-cccc-cccc-ccccccccccc2" );
   protein.s                    = 4.0e-13;
   protein.D                    = 5.0e-7;
   protein.vbar20               = TYPICAL_VBAR;
   protein.signal_concentration = 1.0;
   protein.molar_concentration  = 0.0;

   // Empty buffer.cosed_component (legacy model.coSedSolute path)
   US_Buffer buf;
   buf.density   = DENS_20W;
   buf.viscosity = VISC_20W;
   buf.manual    = true;
   ASSERT_TRUE( buf.cosed_component.isEmpty() );

   auto runLegacy = [&]( bool salt_first )
   {
      US_Model model;
      if ( salt_first )
      {
         model.components << salt << protein;
         model.coSedSolute = 0;
      }
      else
      {
         model.components << protein << salt;
         model.coSedSolute = 1;
      }

      US_DataIO::RawData out = grid;
      US_LammAstfvm      solver( model, sp );
      solver.set_buffer( buf );
      const int rc = solver.calculate( out );
      EXPECT_EQ( rc, 0 );
      EXPECT_NE( solver.saltdata, nullptr );
      if ( solver.saltdata != nullptr )
      {
         EXPECT_FALSE( solver.saltdata->is_empty );
      }
      return out;
   };

   const US_DataIO::RawData out_idx0 = runLegacy( true );
   const US_DataIO::RawData out_idx1 = runLegacy( false );

   expectAllFinite( out_idx0 );
   expectAllFinite( out_idx1 );
   ASSERT_EQ( out_idx0.scanData.size(), times.size() );
   ASSERT_EQ( out_idx1.scanData.size(), times.size() );

   // Verify realistic non-zero protein sedimentation profile (meniscus depletion and plateau > 0.5)
   for ( const US_DataIO::RawData* out : { &out_idx0, &out_idx1 } )
   {
      const auto&  last_scan = out->scanData.constLast().rvalues;
      const double c_men     = last_scan.first();
      const double c_mid     = last_scan[last_scan.size() / 2];
      const double c_max     = *std::max_element( last_scan.cbegin(), last_scan.cend() );
      EXPECT_LT( c_men, 0.25 );
      EXPECT_GT( c_mid, 0.5 );
      EXPECT_GT( c_max, 0.9 );
   }

   EXPECT_LT( rmsDiff( out_idx0, out_idx1 ), 1.0e-12 );
}

namespace
{

US_Buffer makeBandFormingBuffer( double d_coeff = 1.2e-5 )
{
   US_Buffer buf;
   buf.density          = DENS_20W;
   buf.viscosity        = VISC_20W;
   buf.manual           = true;
   US_CosedComponent cc = makeDiffusingComponent(
      QStringLiteral( "SucroseBand" ), QStringLiteral( "11111111-1111-1111-1111-111111111111" ), 0.5, true );
   cc.d_coeff = d_coeff;
   buf.cosed_component << cc;
   return buf;
}

US_Buffer makeSaltBuffer( const QList<US_CosedComponent>& salts )
{
   US_Buffer buf;
   buf.density   = DENS_20W;
   buf.viscosity = VISC_20W;
   buf.manual    = true;
   buf.cosed_component << salts;
   return buf;
}

} // namespace

TEST_F( TestUSLammAstfvmCosed, UnusableBandFormingGradientFailsClosed )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 40000.0, 60 );
   sp.band_forming               = true;
   sp.band_volume                = 0.015;

   const QVector<double> times = { 300.0, 1200.0, 2400.0, 3600.0 };
   US_DataIO::RawData    grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   // Overlay at least as large as the cell: the gradient is empty
   {
      US_SimulationParameters sp_big = sp;
      sp_big.band_volume             = 1.0;
      US_DataIO::RawData out         = grid;
      US_LammAstfvm      solver( model, sp_big );
      solver.set_buffer( makeBandFormingBuffer() );
      EXPECT_NE( solver.calculate( out ), 0 );
   }

   // Negative diffusion coefficient
   {
      US_DataIO::RawData out = grid;
      US_LammAstfvm      solver( model, sp );
      solver.set_buffer( makeBandFormingBuffer( -1.0e-5 ) );
      EXPECT_NE( solver.calculate( out ), 0 );
   }

   // The valid buffer still solves
   US_DataIO::RawData ref_out = grid;
   {
      US_LammAstfvm solver( model, sp );
      solver.set_buffer( makeBandFormingBuffer() );
      EXPECT_EQ( solver.calculate( ref_out ), 0 );
   }

   // A single scan has no gradient table, the gradient is evaluated directly
   {
      US_DataIO::RawData one_scan = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, { 3600.0 }, 40000.0 );
      US_AstfemMath::timestate_from_speedsteps( sp, one_scan );
      US_DataIO::RawData ideal_scan = one_scan;
      {
         US_Buffer ideal_buf;
         ideal_buf.density   = DENS_20W;
         ideal_buf.viscosity = VISC_20W;
         ideal_buf.manual    = true;
         US_LammAstfvm ideal( model, sp );
         ideal.set_buffer( ideal_buf );
         ASSERT_EQ( ideal.calculate( ideal_scan ), 0 );
      }
      US_LammAstfvm solver( model, sp );
      solver.set_buffer( makeBandFormingBuffer() );
      EXPECT_EQ( solver.calculate( one_scan ), 0 );
      expectAllFinite( one_scan );
      EXPECT_GT( rmsDiff( one_scan, ideal_scan ), 1.0e-4 );
   }

   // A centerpiece angle of 0 stands for 2.5 degrees
   {
      US_SimulationParameters sp_zero = sp;
      sp_zero.cp_angle                = 0.0;
      US_DataIO::RawData out          = grid;
      US_LammAstfvm      solver( model, sp_zero );
      solver.set_buffer( makeBandFormingBuffer() );
      EXPECT_EQ( solver.calculate( out ), 0 );
      EXPECT_LT( rmsDiff( out, ref_out ), 1.0e-12 );
   }
}

TEST_F( TestUSLammAstfvmCosed, InvalidCosedPartitionFailsClosed )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 40000.0, 30 );

   const QVector<double>   times = { 300.0, 900.0, 1800.0 };
   US_DataIO::RawData      grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   // The same component name twice in one layer
   const US_CosedComponent salt =
      makeSedimentingSalt( QStringLiteral( "CsCl" ), QStringLiteral( "99999999-9999-9999-9999-999999999991" ), 2.0 );
   QList<US_CosedComponent> salts;
   salts << salt << salt;

   US_DataIO::RawData out = grid;
   US_LammAstfvm      solver( model, sp );
   solver.set_buffer( makeSaltBuffer( salts ) );
   EXPECT_NE( solver.calculate( out ), 0 );
}

TEST_F( TestUSLammAstfvmCosed, DuplicateGuidUnderTwoNamesFailsClosed )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 40000.0, 30 );

   const QVector<double>   times = { 300.0, 900.0, 1800.0 };
   US_DataIO::RawData      grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   const QString            guid = QStringLiteral( "99999999-9999-9999-9999-999999999991" );
   QList<US_CosedComponent> salts;
   salts << makeSedimentingSalt( QStringLiteral( "CsCl" ), guid, 2.0 )
         << makeSedimentingSalt( QStringLiteral( "CsCl-b" ), guid, 1.0 );
   const US_Buffer    buf = makeSaltBuffer( salts );

   US_DataIO::RawData out = grid;
   US_LammAstfvm      solver( model, sp );
   solver.set_buffer( buf );
   EXPECT_NE( solver.calculate( out ), 0 );

   QString error;
   auto    csd = US_LammAstfvm::CosedData::create( model, sp, &grid, buf, &error );
   EXPECT_EQ( csd, nullptr );
   EXPECT_FALSE( error.isEmpty() );
}

TEST_F( TestUSLammAstfvmCosed, CosedDataFactoryAndSuitability )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 40000.0, 30 );

   const QVector<double>   times = { 300.0, 900.0, 1800.0 };
   US_DataIO::RawData      grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   QList<US_CosedComponent> salts;
   salts << makeSedimentingSalt( QStringLiteral( "CsCl" ), QStringLiteral( "99999999-9999-9999-9999-999999999991" ), 2.0 );
   const US_Buffer buf = makeSaltBuffer( salts );

   QString         error;
   auto            csd = US_LammAstfvm::CosedData::create( model, sp, &grid, buf, &error );
   ASSERT_NE( csd, nullptr ) << error.toStdString();
   EXPECT_TRUE( error.isEmpty() );
   EXPECT_FALSE( csd->is_empty );
   EXPECT_EQ( csd->cosed_comp_data.size(), 1 );
   EXPECT_TRUE( csd->is_suitable( sp, buf, times.constLast() ) );
   EXPECT_FALSE( csd->is_suitable( sp, buf, times.constLast() + 3600.0 ) );

   US_SimulationParameters sp_temp = sp;
   sp_temp.temperature += 5.0;
   EXPECT_FALSE( csd->is_suitable( sp_temp, buf, times.constLast() ) );

   US_Buffer other               = buf;
   other.cosed_component[0].conc = 3.0;
   EXPECT_FALSE( csd->is_suitable( sp, other, times.constLast() ) );

   // The solver's own table is the one the factory builds
   US_DataIO::RawData out = grid;
   US_LammAstfvm      solver( model, sp );
   solver.set_buffer( buf );
   ASSERT_EQ( solver.calculate( out ), 0 );
   ASSERT_NE( solver.saltdata, nullptr );
   EXPECT_TRUE( solver.saltdata->is_suitable( sp, buf, times.constLast() ) );
   ASSERT_EQ( solver.saltdata->cosed_comp_data.size(), 1 );
   EXPECT_LT( rmsDiff( solver.saltdata->sa_data, csd->sa_data ), 1.0e-12 );

   // A buffer without a sedimenting component gives no table and no error
   QString         none_error = QStringLiteral( "unset" );
   const US_Buffer plain      = makeBandFormingBuffer();
   EXPECT_EQ( US_LammAstfvm::CosedData::create( model, sp, &grid, plain, &none_error ), nullptr );
   EXPECT_TRUE( none_error.isEmpty() );

   // proceed() sees each component and may stop the build
   QStringList seen;
   auto        stopped = US_LammAstfvm::CosedData::create( model,
                                                    sp,
                                                    &grid,
                                                    buf,
                                                    &error,
                                                    [&seen]( const QString& name )
                                                    {
                                                       seen << name;
                                                       return false;
                                                    } );
   EXPECT_EQ( stopped, nullptr );
   ASSERT_EQ( seen.size(), 1 );
   EXPECT_EQ( seen.first(), QStringLiteral( "CsCl" ) );

   // A failed component simulation gives an error text
   US_DataIO::RawData bad_grid = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, { 300.0, 2500.0 }, 40000.0 );
   bad_grid.scanData[0].rpm    = 20000.0;
   bad_grid.scanData[1].rpm    = 40000.0;
   QString bad_error;
   EXPECT_EQ( US_LammAstfvm::CosedData::create( model, sp, &bad_grid, buf, &bad_error ), nullptr );
   EXPECT_FALSE( bad_error.isEmpty() );
}

TEST_F( TestUSLammAstfvmCosed, MultiSpeedCoSedimentingIsRejected )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 40000.0, 30 );
   const QVector<double>   times = { 300.0, 900.0, 1800.0 };
   US_DataIO::RawData      grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   QList<US_CosedComponent> salts;
   salts << makeSedimentingSalt( QStringLiteral( "CsCl" ), QStringLiteral( "aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa" ), 2.0 );
   const US_Buffer    buf = makeSaltBuffer( salts );

   // Single-speed co-sedimenting still succeeds
   US_DataIO::RawData single_out = grid;
   {
      US_LammAstfvm single_solver( model, sp );
      single_solver.set_buffer( buf );
      ASSERT_EQ( single_solver.calculate( single_out ), 0 );
      expectAllFinite( single_out );
   }

   // Two-speed (40k -> 50k rpm) co-sedimenting run is rejected
   US_SimulationParameters sp_multi = sp;
   sp_multi.sim_speed_prof.clear();
   US_SimulationParameters::SpeedProfile step2;
   step2.duration_hours    = 0;
   step2.duration_minutes  = 30;
   step2.delay_hours       = 0;
   step2.delay_minutes     = 0.0;
   step2.time_first        = 1800.0;
   step2.time_last         = 3600.0;
   step2.rotorspeed        = 50000;
   step2.set_speed         = 50000;
   step2.avg_speed         = 50000.0;
   step2.acceleration      = 400;
   step2.acceleration_flag = true;
   sp_multi.speed_step << step2;

   US_DataIO::RawData multi_grid = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp_multi, multi_grid );

   QString multi_error;
   EXPECT_EQ( US_LammAstfvm::CosedData::create( model, sp_multi, &multi_grid, buf, &multi_error ), nullptr );
   EXPECT_FALSE( multi_error.isEmpty() );

   US_LammAstfvm::CosedData direct_csd( model, sp_multi, &multi_grid, &salts, DENS_20W, VISC_20W );
   EXPECT_TRUE( direct_csd.is_empty );

   US_DataIO::RawData multi_out = multi_grid;
   US_LammAstfvm      multi_solver( model, sp_multi );
   multi_solver.set_buffer( buf );
   EXPECT_NE( multi_solver.calculate( multi_out ), 0 );
}

TEST_F( TestUSLammAstfvmCosed, ModelAssociationsAreRejected )
{
   US_Model model = makeSingleModel( 4.0e-13, 5.0e-7, 0.5 );
   model.components.resize( 2 );
   model.components[1]                      = model.components[0];
   model.components[1].name                 = QStringLiteral( "Analyte2" );
   model.components[1].analyteGUID          = QStringLiteral( "00000000-0000-0000-0000-000000000002" );
   model.components[1].s                    = 8.0e-13;
   model.components[1].D                    = 3.5e-7;
   model.components[1].signal_concentration = 0.5;
   US_Model::Association assoc;
   assoc.k_d     = 1.0e-6;
   assoc.k_off   = 1.0e-3;
   assoc.rcomps  = { 0, 1 };
   assoc.stoichs = { 2, -1 };
   model.associations << assoc;

   US_SimulationParameters sp    = makeSingleSpeedParams( 40000.0, 30 );
   const QVector<double>   times = { 300.0, 900.0, 1800.0 };
   US_DataIO::RawData      grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   // Ideal buffer with interacting model
   US_DataIO::RawData ideal_out = grid;
   US_LammAstfvm      ideal_solver( model, sp );
   EXPECT_NE( ideal_solver.calculate( ideal_out ), 0 );

   // Co-sedimenting buffer with interacting model
   QList<US_CosedComponent> salts;
   salts << makeSedimentingSalt( QStringLiteral( "CsCl" ), QStringLiteral( "bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb" ), 2.0 );
   US_DataIO::RawData cosed_out = grid;
   US_LammAstfvm      cosed_solver( model, sp );
   cosed_solver.set_buffer( makeSaltBuffer( salts ) );
   EXPECT_NE( cosed_solver.calculate( cosed_out ), 0 );
}

TEST_F( TestUSLammAstfvmCosed, CosedDataSuitabilityTracksSimpointsAndSpeedProf )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 40000.0, 30 );
   const QVector<double>   times = { 300.0, 900.0, 1800.0 };
   US_DataIO::RawData      grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );

   QList<US_CosedComponent> salts;
   salts << makeSedimentingSalt( QStringLiteral( "CsCl" ), QStringLiteral( "cccccccc-cccc-cccc-cccc-cccccccccccc" ), 2.0 );
   const US_Buffer buf = makeSaltBuffer( salts );

   QString         error;
   auto            csd = US_LammAstfvm::CosedData::create( model, sp, &grid, buf, &error );
   ASSERT_NE( csd, nullptr ) << error.toStdString();
   EXPECT_EQ( csd->simparms.simpoints, sp.simpoints );
   ASSERT_TRUE( csd->is_suitable( sp, buf, times.constLast() ) );

   // Changing simpoints alone invalidates the cached table
   US_SimulationParameters sp_pts = sp;
   sp_pts.simpoints               = sp.simpoints + 50;
   EXPECT_FALSE( csd->is_suitable( sp_pts, buf, times.constLast() ) );

   // Changing sim_speed_prof fields invalidates the cached table
   US_SimulationParameters sp_acc = sp;
   ASSERT_FALSE( sp_acc.sim_speed_prof.isEmpty() );
   sp_acc.sim_speed_prof[0].acceleration += 100.0;
   EXPECT_FALSE( csd->is_suitable( sp_acc, buf, times.constLast() ) );

   US_SimulationParameters sp_rpm = sp;
   ASSERT_FALSE( sp_rpm.sim_speed_prof[0].rpm_timestate.isEmpty() );
   sp_rpm.sim_speed_prof[0].rpm_timestate[0] += 50.0;
   EXPECT_FALSE( csd->is_suitable( sp_rpm, buf, times.constLast() ) );

   US_SimulationParameters sp_w2t = sp;
   ASSERT_FALSE( sp_w2t.sim_speed_prof[0].w2t_timestate.isEmpty() );
   sp_w2t.sim_speed_prof[0].w2t_timestate[0] += 1.0e5;
   EXPECT_FALSE( csd->is_suitable( sp_w2t, buf, times.constLast() ) );

   // Passing a mismatched shared table triggers recalculation inside the solver
   auto*              stale = new US_LammAstfvm::CosedData( *csd );
   US_DataIO::RawData out   = grid;
   US_LammAstfvm      solver( model, sp_pts );
   solver.set_buffer( buf, nullptr, stale );
   ASSERT_EQ( solver.calculate( out ), 0 );
   EXPECT_NE( solver.saltdata, stale );
   ASSERT_NE( solver.saltdata, nullptr );
   EXPECT_TRUE( solver.saltdata->is_suitable( sp_pts, buf, times.constLast() ) );
   delete stale;

   // Default-constructed placeholder sim_speed_prof and cleared sim_speed_prof match identically
   US_SimulationParameters sp_placeholder = makeSingleSpeedParams( 40000.0, 30 );
   ASSERT_EQ( sp_placeholder.sim_speed_prof.size(), 1 );
   US_SimulationParameters sp_cleared = sp_placeholder;
   sp_cleared.sim_speed_prof.clear();

   auto csd_placeholder = US_LammAstfvm::CosedData::create( model, sp_placeholder, &grid, buf, &error );
   ASSERT_NE( csd_placeholder, nullptr ) << error.toStdString();
   EXPECT_TRUE( csd_placeholder->simparms.sim_speed_prof.size() == 1 );
   EXPECT_TRUE( csd_placeholder->simparms.sim_speed_prof[0].rpm_timestate.isEmpty() );
   EXPECT_TRUE( csd_placeholder->is_suitable( sp_placeholder, buf, times.constLast() ) );
   EXPECT_TRUE( csd_placeholder->is_suitable( sp_cleared, buf, times.constLast() ) );

   auto csd_cleared = US_LammAstfvm::CosedData::create( model, sp_cleared, &grid, buf, &error );
   ASSERT_NE( csd_cleared, nullptr ) << error.toStdString();
   EXPECT_TRUE( csd_cleared->simparms.sim_speed_prof.isEmpty() );
   EXPECT_TRUE( csd_cleared->is_suitable( sp_cleared, buf, times.constLast() ) );
   EXPECT_TRUE( csd_cleared->is_suitable( sp_placeholder, buf, times.constLast() ) );
}

TEST_F( TestUSLammAstfvmCosed, CosedDataHonorsCallerTimeStateWithoutFreeing )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 40000.0, 30 );
   const QVector<double>   times = { 300.0, 900.0, 1800.0 };
   US_DataIO::RawData      grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );
   std::unique_ptr<US_TimeState> ts_sp( sp.tsobj );
   ASSERT_NE( ts_sp, nullptr );

   US_SimulationParameters sp_fast   = makeSingleSpeedParams( 55000.0, 30 );
   US_DataIO::RawData      grid_fast = makeRawGrid( sp_fast.meniscus, sp_fast.bottom, sp_fast.radial_resolution, times, 55000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp_fast, grid_fast );
   std::unique_ptr<US_TimeState> ts_fast( sp_fast.tsobj );
   ASSERT_NE( ts_fast, nullptr );

   QList<US_CosedComponent> salts;
   salts << makeSedimentingSalt( QStringLiteral( "CsCl" ), QStringLiteral( "dddddddd-dddd-dddd-dddd-dddddddddddd" ), 2.0 );
   const US_Buffer buf = makeSaltBuffer( salts );

   QString         error;
   auto            csd_nominal = US_LammAstfvm::CosedData::create( model, sp, &grid, buf, &error );
   ASSERT_NE( csd_nominal, nullptr ) << error.toStdString();
   EXPECT_FALSE( csd_nominal->is_empty );

   // Modify sim_speed_prof[0] while leaving speed_step unchanged (40000 rpm)
   US_SimulationParameters sp_mod = sp;
   ASSERT_EQ( sp_mod.sim_speed_prof.size(), 1 );
   ASSERT_EQ( sp_fast.sim_speed_prof.size(), 1 );
   sp_mod.sim_speed_prof[0].avg_speed     = sp_fast.sim_speed_prof[0].avg_speed;
   sp_mod.sim_speed_prof[0].rotorspeed    = sp_fast.sim_speed_prof[0].rotorspeed;
   sp_mod.sim_speed_prof[0].rpm_timestate = sp_fast.sim_speed_prof[0].rpm_timestate;
   sp_mod.sim_speed_prof[0].w2t_timestate = sp_fast.sim_speed_prof[0].w2t_timestate;

   US_TimeState* const orig_tsobj      = sp_mod.tsobj;
   const int           orig_time_count = orig_tsobj->time_count();
   ASSERT_GT( orig_time_count, 0 );

   auto csd_mod = US_LammAstfvm::CosedData::create( model, sp_mod, &grid, buf, &error );
   ASSERT_NE( csd_mod, nullptr ) << error.toStdString();
   EXPECT_FALSE( csd_mod->is_empty );
   EXPECT_GT( rmsDiff( csd_mod->sa_data, csd_nominal->sa_data ), 1.0e-3 );

   // Caller's tsobj must remain untouched and still usable
   EXPECT_EQ( sp_mod.tsobj, orig_tsobj );
   EXPECT_EQ( sp_mod.tsobj->time_count(), orig_time_count );
   EXPECT_EQ( sp.tsobj, ts_sp.get() );
}

TEST_F( TestUSLammAstfvmCosed, MultiSpeedSimSpeedProfBypassIsRejected )
{
   US_Model                model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 40000.0, 30 );
   const QVector<double>   times = { 300.0, 900.0, 1800.0 };
   US_DataIO::RawData      grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );
   std::unique_ptr<US_TimeState> ts_sp( sp.tsobj );

   // Single speed_step with two sim_speed_prof entries
   US_SimulationParameters       sp_two_prof = sp;
   ASSERT_EQ( sp_two_prof.speed_step.size(), 1 );
   ASSERT_EQ( sp_two_prof.sim_speed_prof.size(), 1 );
   US_SimulationParameters::SimSpeedProf prof2 = sp_two_prof.sim_speed_prof[0];
   prof2.rotorspeed                            = 50000;
   prof2.avg_speed                             = 50000.0;
   sp_two_prof.sim_speed_prof << prof2;
   ASSERT_EQ( sp_two_prof.speed_step.size(), 1 );
   ASSERT_EQ( sp_two_prof.sim_speed_prof.size(), 2 );

   QList<US_CosedComponent> salts;
   salts << makeSedimentingSalt( QStringLiteral( "CsCl" ), QStringLiteral( "eeeeeeee-eeee-eeee-eeee-eeeeeeeeeeee" ), 2.0 );
   const US_Buffer buf = makeSaltBuffer( salts );

   QString         error;
   EXPECT_EQ( US_LammAstfvm::CosedData::create( model, sp_two_prof, &grid, buf, &error ), nullptr );
   EXPECT_FALSE( error.isEmpty() );

   US_LammAstfvm::CosedData direct_csd( model, sp_two_prof, &grid, &salts, DENS_20W, VISC_20W );
   EXPECT_TRUE( direct_csd.is_empty );

   US_DataIO::RawData out = grid;
   US_LammAstfvm      solver( model, sp_two_prof );
   solver.set_buffer( buf );
   EXPECT_NE( solver.calculate( out ), 0 );
}

TEST_F( TestUSLammAstfvmCosed, PureCoDiffusingMultiSpeedSucceeds )
{
   US_Model                              model = makeSingleModel( 4.0e-13, 5.0e-7, 1.0 );
   US_SimulationParameters               sp    = makeSingleSpeedParams( 40000.0, 30 );
   US_SimulationParameters::SpeedProfile step2;
   step2.duration_hours    = 0;
   step2.duration_minutes  = 30;
   step2.delay_hours       = 0;
   step2.delay_minutes     = 0.0;
   step2.time_first        = 1800.0;
   step2.time_last         = 3600.0;
   step2.rotorspeed        = 50000;
   step2.set_speed         = 50000;
   step2.avg_speed         = 50000.0;
   step2.acceleration      = 400;
   step2.acceleration_flag = true;
   sp.speed_step << step2;
   ASSERT_EQ( sp.speed_step.size(), 2 );

   const QVector<double> times = { 300.0, 900.0, 1800.0, 2700.0, 3600.0 };
   US_DataIO::RawData    grid  = makeRawGrid( sp.meniscus, sp.bottom, sp.radial_resolution, times, 40000.0 );
   US_AstfemMath::timestate_from_speedsteps( sp, grid );
   std::unique_ptr<US_TimeState> ts_sp( sp.tsobj );

   US_Buffer                     buf;
   buf.density   = DENS_20W;
   buf.viscosity = VISC_20W;
   buf.manual    = true;
   buf.cosed_component << makeDiffusingComponent(
      QStringLiteral( "Sucrose" ), QStringLiteral( "ffffffff-ffff-ffff-ffff-ffffffffffff" ), 0.5, false );
   ASSERT_DOUBLE_EQ( buf.cosed_component[0].s_coeff, 0.0 );
   ASSERT_GT( buf.cosed_component[0].d_coeff, 0.0 );

   US_DataIO::RawData out = grid;
   US_LammAstfvm      solver( model, sp );
   solver.set_buffer( buf );
   ASSERT_EQ( solver.calculate( out ), 0 );
   expectAllFinite( out );
}

namespace
{

// Salt references below come from an independent pure-NumPy finite-volume Lamm solver
// for the 1.4 cm sector cell (Crank-Nicolson, Thomas algorithm, dr = 0.0005 cm,
// dt = 0.5 s;  it agrees with dr = 0.001 cm, dt = 1 s to 5e-5):  band-forming with a
// 0.015 mL lamella, 1 M lower layer, s = 0.25 S, D = 1e-5 cm^2/s, 30000 rpm.
const double          slow_salt_s       = 2.5e-14;
const double          slow_salt_D       = 1.0e-5;
const double          slow_salt_radii[] = { 5.80, 5.82, 5.85, 5.88, 5.92, 5.96, 6.00, 6.05, 6.10, 6.20, 6.30, 6.45, 6.70, 7.00 };

// Rotor ramping at 400 rpm/s, t = 600 s and 3600 s
const QVector<double> slow_salt_ref_600  = { 0.647521, 0.654521, 0.683166, 0.728671, 0.801845, 0.872114, 0.927080,
                                             0.969608, 0.989471, 0.999072, 0.999710, 0.999729, 0.999729, 1.000135 };
const QVector<double> slow_salt_ref_3600 = { 0.830270, 0.832934, 0.838150, 0.844714, 0.855344, 0.867732, 0.881351,
                                             0.899225, 0.917007, 0.948669, 0.971761, 0.990276, 0.998811, 1.010848 };

// t = 305 s
const QVector<double> slow_salt_ref_305 = { 0.526192, 0.540767, 0.605957, 0.702695, 0.833157, 0.925859, 0.973953,
                                            0.994896, 0.999221, 0.999871, 0.999874, 0.999874, 0.999874, 0.999894 };

// Largest deviation from a reference profile, linear in radius and between scans
double                slowSaltError( US_DataIO::RawData& table, double seconds, const QVector<double>& reference )
{
   int i = 1;
   while ( i < table.scanCount() - 1 && table.scanData[i].seconds < seconds )
   {
      i++;
   }
   const double t0    = table.scanData[i - 1].seconds;
   const double wt    = qBound( 0.0, ( seconds - t0 ) / ( table.scanData[i].seconds - t0 ), 1.0 );
   double       error = 0.0;
   int          j     = 1;
   for ( int k = 0; k < reference.size(); k++ )
   {
      const double radius = slow_salt_radii[k];
      while ( j < table.pointCount() - 1 && table.xvalues[j] < radius )
      {
         j++;
      }
      const double wr = qBound( 0.0, ( radius - table.xvalues[j - 1] ) / ( table.xvalues[j] - table.xvalues[j - 1] ), 1.0 );
      const double v0 = ( 1.0 - wr ) * table.value( i - 1, j - 1 ) + wr * table.value( i - 1, j );
      const double v1 = ( 1.0 - wr ) * table.value( i, j - 1 ) + wr * table.value( i, j );
      error           = qMax( error, std::abs( ( 1.0 - wt ) * v0 + wt * v1 - reference[k] ) );
   }
   return error;
}

struct SlowSaltRun
{
      US_SimulationParameters  sp;
      US_DataIO::RawData       grid;
      US_Model                 model;
      QList<US_CosedComponent> comps;
};

SlowSaltRun makeSlowSaltRun( double seconds, bool acceleration )
{
   SlowSaltRun run;
   run.sp                                 = makeSingleSpeedParams( 30000.0, 60 );
   run.sp.simpoints                       = 200;
   run.sp.meshType                        = US_SimulationParameters::ASTFEM;
   run.sp.band_forming                    = true;
   run.sp.band_volume                     = 0.015;
   run.sp.speed_step[0].duration_hours    = 0;
   run.sp.speed_step[0].duration_minutes  = seconds / 60.0;
   run.sp.speed_step[0].time_last         = static_cast<int>( seconds );
   run.sp.speed_step[0].acceleration_flag = acceleration;
   run.grid = makeRawGrid( run.sp.meniscus, run.sp.bottom, 0.001, { seconds / 2.0, seconds }, 30000.0 );
   US_AstfemMath::timestate_from_speedsteps( run.sp, run.grid );

   const US_CosedComponent salt = makeSedimentingSalt(
      QStringLiteral( "Analyte1" ), QStringLiteral( "00000000-0000-0000-0000-000000000001" ), 1.0, slow_salt_s, slow_salt_D );
   run.comps << salt;
   run.model = makeSingleModel( slow_salt_s, slow_salt_D, 1.0, 1.0, salt.vbar );
   return run;
}

US_DataIO::RawData solveSlowSalt( double seconds, bool acceleration, double max_dt )
{
   SlowSaltRun   run = makeSlowSaltRun( seconds, acceleration );
   US_Astfem_RSA rsa( run.model, run.sp );
   rsa.setTimeInterpolation( false );
   rsa.set_simout_flag( true );
   rsa.set_clamp_final_step( true );
   rsa.set_max_dt( max_dt );
   EXPECT_EQ( rsa.calculate( run.grid, run.comps ), 0 );
   return run.grid;
}

void expectStrictlyIncreasingTimes( US_DataIO::RawData& table )
{
   for ( int ii = 1; ii < table.scanCount(); ii++ )
   {
      ASSERT_GT( table.scanData[ii].seconds, table.scanData[ii - 1].seconds ) << "scan " << ii;
   }
}

} // namespace

TEST_F( TestUSLammAstfvmCosed, BandFormingSedimentingSaltKeepsAnalyteTimeStep )
{
   const US_Model          model = makeSingleModel( 4.0e-13, 6.0e-7, 1.0 );
   US_SimulationParameters sp    = makeSingleSpeedParams( 30000.0, 5 );
   sp.simpoints                  = 200;
   sp.band_forming               = true;
   sp.band_volume                = 0.015;
   const US_DataIO::RawData grid = makeRawGrid( sp.meniscus, sp.bottom, 0.001, { 150.0, 300.0 }, 30000.0 );

   // s = 0 forms the analytical band-forming gradient, a tiny s the simulated salt table
   auto                     solve = [&]( double salt_s, bool expect_gradient )
   {
      US_Model                run_model = model;
      US_SimulationParameters run_sp    = sp;
      US_DataIO::RawData      out       = grid;
      US_AstfemMath::timestate_from_speedsteps( run_sp, out );
      US_LammAstfvm solver( run_model, run_sp );
      solver.set_buffer( makeSaltBuffer( { makeSedimentingSalt(
         QStringLiteral( "CsCl" ), QStringLiteral( "77777777-7777-7777-7777-777777777771" ), 1.0, salt_s ) } ) );
      EXPECT_EQ( solver.calculate( out ), 0 );
      EXPECT_EQ( solver.bandFormingGradient != nullptr, expect_gradient );
      EXPECT_EQ( solver.saltdata != nullptr, !expect_gradient );
      return out;
   };

   US_DataIO::RawData diffusing   = solve( 0.0, true );
   US_DataIO::RawData sedimenting = solve( 1.0e-16, false );
   ASSERT_EQ( diffusing.scanCount(), sedimenting.scanCount() );
   ASSERT_EQ( diffusing.pointCount(), sedimenting.pointCount() );

   const int last     = diffusing.scanCount() - 1;
   double    max_diff = 0.0;
   double    max_conc = 0.0;
   for ( int jj = 0; jj < diffusing.pointCount(); jj++ )
   {
      max_diff = qMax( max_diff, std::abs( diffusing.value( last, jj ) - sedimenting.value( last, jj ) ) );
      max_conc = qMax( max_conc, diffusing.value( last, jj ) );
   }
   RecordProperty( "max_diff", std::to_string( max_diff ) );
   printf( "max analyte difference %.5f (peak %.5f)\n", max_diff, max_conc );
   EXPECT_GT( max_conc, 0.1 );
   EXPECT_LT( max_diff, 0.04 );
}

TEST_F( TestUSLammAstfvmCosed, SlowBandFormingSaltTableResolvesTime )
{
   SlowSaltRun              run = makeSlowSaltRun( 3600.0, true );
   US_LammAstfvm::CosedData csd( run.model, run.sp, &run.grid, &run.comps, DENS_20W, VISC_20W );
   ASSERT_FALSE( csd.is_empty );
   US_DataIO::RawData& table = csd.sa_data;
   ASSERT_GT( table.scanCount(), 2 );
   expectStrictlyIncreasingTimes( table );
   EXPECT_EQ( table.scanData.constLast().seconds, 3600.0 );

   const double error_600  = slowSaltError( table, 600.0, slow_salt_ref_600 );
   const double error_3600 = slowSaltError( table, 3600.0, slow_salt_ref_3600 );
   printf( "scans %d, error at 600 s %.5f, at 3600 s %.5f\n", table.scanCount(), error_600, error_3600 );
   EXPECT_LT( error_600, 0.005 );
   EXPECT_LT( error_3600, 0.005 );

   // A uniform salt needs no short steps:  its table keeps to 200 s steps
   run.sp.band_forming = false;
   US_LammAstfvm::CosedData uniform( run.model, run.sp, &run.grid, &run.comps, DENS_20W, VISC_20W );
   ASSERT_FALSE( uniform.is_empty );
   ASSERT_GT( uniform.sa_data.scanCount(), 2 );
   EXPECT_EQ( uniform.sa_data.scanData[1].seconds - uniform.sa_data.scanData[0].seconds, 200.0 );
   EXPECT_EQ( uniform.sa_data.scanData.constLast().seconds, 3600.0 );
}

TEST_F( TestUSLammAstfvmCosed, SlowSaltErrorShrinksWithTimeStepCap )
{
   QVector<double> errors;
   for ( const double max_dt : { 600.0, 300.0, 150.0 } )
   {
      US_DataIO::RawData table = solveSlowSalt( 3600.0, true, max_dt );
      ASSERT_GT( table.scanCount(), 2 );
      expectStrictlyIncreasingTimes( table );
      EXPECT_EQ( table.scanData.constLast().seconds, 3600.0 );
      const double error_600  = slowSaltError( table, 600.0, slow_salt_ref_600 );
      const double error_3600 = slowSaltError( table, 3600.0, slow_salt_ref_3600 );
      printf( "max_dt %g: error at 600 s %.5f, at 3600 s %.5f\n", max_dt, error_600, error_3600 );
      errors << error_600 << error_3600;
   }

   EXPECT_LT( errors[2], errors[0] );
   EXPECT_LT( errors[4], errors[2] );
   EXPECT_LT( errors[3], errors[1] );
   EXPECT_LT( errors[5], errors[3] );
   EXPECT_LT( errors[5], 0.002 );
}

TEST_F( TestUSLammAstfvmCosed, ClampedFinalStepIsSolvedWithItsOwnLength )
{
   // 75 s of acceleration, then steps of at most 100 s:  100, 100 and 30 s
   US_DataIO::RawData table = solveSlowSalt( 305.0, true, 100.0 );
   ASSERT_EQ( table.scanCount(), 4 );
   expectStrictlyIncreasingTimes( table );
   EXPECT_EQ( table.scanData[0].seconds, 75.0 );
   EXPECT_EQ( table.scanData[2].seconds, 275.0 );
   EXPECT_EQ( table.scanData[3].seconds, 305.0 );

   // Matrices of a 100 s step would give the profile of 375 s, which differs by 0.040
   US_DataIO::RawData fine = solveSlowSalt( 305.0, true, 1.0 );
   EXPECT_EQ( fine.scanData.constLast().seconds, 305.0 );
   const double error      = slowSaltError( table, 305.0, slow_salt_ref_305 );
   const double fine_error = slowSaltError( fine, 305.0, slow_salt_ref_305 );
   printf( "final row error %.5f, with 1 s steps %.5f\n", error, fine_error );
   EXPECT_LT( fine_error, 0.005 );
   EXPECT_LT( error, 0.015 );
}
