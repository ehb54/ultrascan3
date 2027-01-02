//! \file test_us_astfem_rsa_physics.cpp
// test_us_astfem_rsa_physics.cpp - ASTFEM solutions checked against analytic
//  results of the Lamm equation.
#include "qt_test_base.h"
#include "us3_test_io.h"
#include "us_astfem_math.h"
#include "us_astfem_rsa.h"
#include "us_constants.h"
#include "us_dataIO.h"
#include "us_model.h"
#include "us_simparms.h"
#include "us_time_state.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QVector>
#include <cmath>
#include <cstring>
#include <memory>

namespace
{
const double RPM    = 50000.0;
const double ACCEL  = 400.0;   // rpm/s, linear ramp from rest
const double SVAL   = 8.0e-13; // s (8 S)
const double DVAL   = 2.0e-7;  // cm^2/s
const double RADIUS = 6.95;    // cm, in the plateau for every scan below

// omega^2 t of a linear ramp from rest to RPM, then constant speed:
//  the ramp (duration ta) contributes w^2 ta / 3, so w2t = w^2 ( t - 2 ta / 3 ).
double       rampOmega2t( double seconds )
{
   const double ww = RPM * M_PI / 30.0;
   const double ta = RPM / ACCEL;
   return ww * ww * ( seconds - 2.0 * ta / 3.0 );
}

// One speed step at RPM, scans at the given times, meniscus 5.8 cm, bottom 7.2 cm
void setup( const QVector<double>& times, US_SimulationParameters& sp, US_DataIO::RawData& rdata )
{
   sp                   = US_SimulationParameters();
   sp.simpoints         = 200;
   sp.radial_resolution = 0.005;
   sp.meniscus          = 5.8;
   sp.bottom            = 7.2;
   sp.bottom_position   = 7.2;
   sp.temperature       = NORMAL_TEMP;
   sp.sim               = true;
   sp.gridType          = US_SimulationParameters::MOVING;

   US_SimulationParameters::SpeedProfile& step = sp.speed_step[0];
   step.duration_hours                         = (int) ( times.last() / 3600.0 );
   step.duration_minutes                       = ( times.last() - step.duration_hours * 3600.0 ) / 60.0;
   step.delay_hours                            = 0;
   step.delay_minutes                          = times.first() / 60.0;
   step.scans                                  = times.size();
   step.rotorspeed                             = (int) RPM;
   step.set_speed                              = (int) RPM;
   step.avg_speed                              = RPM;
   step.acceleration                           = (int) ACCEL;
   step.acceleration_flag                      = true;

   rdata         = US_DataIO::RawData();
   rdata.type[0] = 'R';
   rdata.type[1] = 'A';
   memset( rdata.rawGUID, 0, sizeof( rdata.rawGUID ) );
   rdata.cell        = 1;
   rdata.channel     = 'A';
   rdata.description = "Synthetic";

   // Radii from the meniscus to the bottom, counted with an integer so the
   // number of points does not depend on rounding in a running sum.
   const double dr      = sp.radial_resolution;
   const int    npoints = static_cast<int>( ( sp.bottom - sp.meniscus ) / dr + 1.0e-6 ) + 1;
   for ( int ii = 0; ii < npoints; ii++ )
   {
      rdata.xvalues << sp.meniscus + ii * dr;
   }

   for ( double seconds : times )
   {
      US_DataIO::Scan scan;
      scan.temperature = NORMAL_TEMP;
      scan.rpm         = RPM;
      scan.seconds     = seconds;
      scan.omega2t     = rampOmega2t( seconds );
      scan.wavelength  = 280.0;
      scan.plateau     = 0.0;
      scan.delta_r     = sp.radial_resolution;
      scan.nz_stddev   = false;
      scan.rvalues.fill( 0.0, rdata.xvalues.size() );
      rdata.scanData << scan;
   }
   US_SimulationParameters::computeSpeedSteps( &rdata.scanData, sp.speed_step );
}

US_Model oneSpecies()
{
   US_Model model;
   model.components.resize( 1 );
   US_Model::SimulationComponent& sc = model.components[0];
   sc.s                              = SVAL;
   sc.D                              = DVAL;
   sc.vbar20                         = TYPICAL_VBAR;
   sc.f_f0                           = 0.0;
   sc.mw                             = 0.0;
   sc.f                              = 0.0;
   sc.signal_concentration           = 1.0;
   return model;
}

int nearestIndex( const QVector<double>& xvalues, double radius )
{
   int best = 0;
   for ( int ii = 1; ii < xvalues.size(); ii++ )
   {
      if ( fabs( xvalues[ii] - radius ) < fabs( xvalues[best] - radius ) )
      {
         best = ii;
      }
   }
   return best;
}

const double SLOW_SVAL = 1.0e-12; // s
const double SLOW_DVAL = 1.0e-7;  // cm^2/s

// omega^2 t without any ramp: constant speed from the start of each step
double       omegaSquared( double rpm )
{
   const double omega = rpm * M_PI / 30.0;
   return omega * omega;
}

struct Step
{
      int    rpm;
      double seconds; // Step duration; its one scan is at the end
};

// A simulator run: meniscus 5.9 cm, bottom 7.2 cm, one scan per speed step
void setupRun( const QVector<Step>& steps, bool ramp, US_SimulationParameters& sp, US_DataIO::RawData& rdata )
{
   QVector<double> unused{ 1200.0 };
   setup( unused, sp, rdata );
   sp.meniscus   = 5.9;
   sp.simpoints  = 1000; // Time steps short enough for a slow first speed
   rdata.channel = 'S';
   rdata.xvalues.clear();
   for ( int ii = 0; ii <= 260; ii++ )
   {
      rdata.xvalues << sp.meniscus + ii * sp.radial_resolution;
   }

   const US_DataIO::Scan template_scan = rdata.scanData[0];
   rdata.scanData.clear();
   sp.speed_step.clear();
   double time  = 0.0;
   double w2t   = 0.0;
   double speed = 0.0;
   for ( const Step& step : steps )
   {
      const double    end  = time + step.seconds;
      US_DataIO::Scan scan = template_scan;
      scan.rpm             = step.rpm;
      scan.seconds         = end;
      scan.omega2t         = US_AstfemMath::calc_omega2t( w2t, speed, time, step.rpm, ACCEL, end, ramp );
      scan.rvalues.fill( 0.0, rdata.xvalues.size() );
      rdata.scanData << scan;

      US_SimulationParameters::SpeedProfile profile;
      profile.duration_hours    = 0;
      profile.duration_minutes  = step.seconds / 60.0;
      profile.delay_hours       = 0;
      profile.delay_minutes     = step.seconds / 60.0;
      profile.scans             = 1;
      profile.rotorspeed        = step.rpm;
      profile.set_speed         = step.rpm;
      profile.avg_speed         = step.rpm;
      profile.acceleration      = (int) ACCEL;
      profile.acceleration_flag = ramp;
      profile.time_first        = (int) end;
      profile.time_last         = (int) end;
      profile.w2t_first         = scan.omega2t;
      profile.w2t_last          = scan.omega2t;
      sp.speed_step << profile;

      time  = end;
      w2t   = scan.omega2t;
      speed = step.rpm;
   }
}

US_Model slowSpecies()
{
   US_Model model        = oneSpecies();
   model.components[0].s = SLOW_SVAL;
   model.components[0].D = SLOW_DVAL;
   return model;
}

// Radius where the concentration first reaches half of the plateau
double boundaryMidpoint( const US_DataIO::RawData& data, int scan, double plateau )
{
   for ( int ii = nearestIndex( data.xvalues, 5.95 ); ii + 1 < data.xvalues.size(); ii++ )
   {
      const double low  = data.value( scan, ii );
      const double high = data.value( scan, ii + 1 );
      if ( low < plateau / 2.0 && high >= plateau / 2.0 )
      {
         return data.xvalues[ii] + ( plateau / 2.0 - low ) / ( high - low ) * ( data.xvalues[ii + 1] - data.xvalues[ii] );
      }
   }
   return 0.0;
}

// As us_astfem_sim does before solving: read the run's time state and rebuild
//  the speed steps from it
void rebuildSteps( US_SimulationParameters& sp, US_DataIO::RawData& rdata, bool ramp )
{
   const int nsteps = sp.speed_step.size();
   ASSERT_EQ( nsteps, US_AstfemMath::timestate_from_speedsteps( sp, rdata ) );
   ASSERT_EQ( nsteps, sp.speedstepsFromSSprof() );
   for ( const auto& step : sp.speed_step )
   {
      EXPECT_EQ( ramp, step.acceleration_flag );
   }
}

void expectPlateau( const US_DataIO::RawData& data, int scan, double w2t )
{
   const double expected = exp( -2.0 * SLOW_SVAL * w2t );
   EXPECT_NEAR( expected, data.value( scan, nearestIndex( data.xvalues, 6.8 ) ), 5.0e-4 ) << "scan " << scan;
}

// Each test gets its own system temporary directory for timestate files
class TestUSAstfemRsaPhysics : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         tmpdir_ = std::make_unique<QTemporaryDir>( QDir::tempPath() + "/us3-astfem-phys-XXXXXX" );
         ASSERT_TRUE( tmpdir_->isValid() );
         for ( const char* name : { "TMPDIR", "TMP", "TEMP" } )
         {
            ASSERT_TRUE( environment_.set( name, QFile::encodeName( tmpdir_->path() ) ) );
         }
      }

      void TearDown() override
      {
         EXPECT_TRUE( environment_.restore() );
         tmpdir_.reset();
         QtTestBase::TearDown();
      }

   private:
      std::unique_ptr<QTemporaryDir> tmpdir_;
      Us3EnvironmentGuard            environment_;
};
} // namespace

// In the plateau, radial dilution is exact for any rotor speed history:
//  dC/dt = -2 s w(t)^2 C, so C = C0 exp( -2 s w2t ), independent of D.
//  Scan times give s w2t of about 0.08, 0.12 and 0.15.
TEST_F( TestUSAstfemRsaPhysics, PlateauFollowsRadialDilution )
{
   const QVector<double>   times = { 3700.0, 5500.0, 6900.0 };
   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setup( times, sp, rdata );
   US_Model      model = oneSpecies();

   US_Astfem_RSA astfem( model, sp );
   astfem.set_debug_flag( 0 );
   ASSERT_EQ( 0, astfem.calculate( rdata ) );
   ASSERT_EQ( times.size(), rdata.scanCount() );

   const int irad = nearestIndex( rdata.xvalues, RADIUS );
   ASSERT_NEAR( RADIUS, rdata.xvalues[irad], 1.0e-6 );
   for ( int ss = 0; ss < times.size(); ss++ )
   {
      SCOPED_TRACE( times[ss] );
      const double expected = exp( -2.0 * SVAL * rampOmega2t( times[ss] ) );
      // A relative error d in s changes the plateau by about 2 s w2t d: the 1e-3
      //  tolerance bounds the s actually used to within 0.6 % (first scan) to 0.33 % (last).
      EXPECT_NEAR( 1.0, rdata.value( ss, irad ) / expected, 1.0e-3 )
         << "plateau " << rdata.value( ss, irad ) << " expected " << expected;
   }
}

// s w2t shifts the boundary by exp( s w2t ): 6.0973 cm without a ramp, 6.0834 cm with one
TEST_F( TestUSAstfemRsaPhysics, UnrampedRunSedimentsFromTimeZero )
{
   const double w2 = omegaSquared( RPM );
   for ( bool ramp : { false, true } )
   {
      SCOPED_TRACE( ramp );
      US_SimulationParameters sp;
      US_DataIO::RawData      rdata;
      setupRun( { { 50000, 1200 } }, ramp, sp, rdata );
      ASSERT_NO_FATAL_FAILURE( rebuildSteps( sp, rdata, ramp ) );
      US_Model      model = slowSpecies();
      US_Astfem_RSA astfem( model, sp );
      astfem.set_debug_flag( 0 );
      ASSERT_EQ( 0, astfem.calculate( rdata ) );

      const double w2t = w2 * ( ramp ? 1200 - 2.0 * 125 / 3.0 : 1200.0 );
      expectPlateau( rdata, 0, w2t );
      EXPECT_NEAR( 5.9 * exp( SLOW_SVAL * w2t ), boundaryMidpoint( rdata, 0, exp( -2.0 * SLOW_SVAL * w2t ) ), 2.0e-3 );
   }
}

TEST_F( TestUSAstfemRsaPhysics, UnrampedSpeedStepsDiluteByTheirOwnSpeeds )
{
   const double w1 = omegaSquared( 30000 );
   const double w2 = omegaSquared( 50000 );
   for ( bool ramp : { false, true } )
   {
      SCOPED_TRACE( ramp );
      US_SimulationParameters sp;
      US_DataIO::RawData      rdata;
      setupRun( { { 30000, 600 }, { 50000, 900 } }, ramp, sp, rdata );
      ASSERT_NO_FATAL_FAILURE( rebuildSteps( sp, rdata, ramp ) );
      US_Model      model = slowSpecies();
      US_Astfem_RSA astfem( model, sp );
      astfem.set_debug_flag( 0 );
      ASSERT_EQ( 0, astfem.calculate( rdata ) );

      // Ramps of 75 s from rest and 50 s between the speeds
      const double first = ramp ? w1 * ( 600 - 50 ) : w1 * 600;
      const double step  = ramp ? ( w1 + sqrt( w1 * w2 ) + w2 ) / 3.0 * 50 + w2 * 850 : w2 * 900;
      expectPlateau( rdata, 0, first );
      expectPlateau( rdata, 1, first + step );
   }
}

// Parameters naming fewer speed steps than the time state are rebuilt from it
TEST_F( TestUSAstfemRsaPhysics, MissingSpeedStepsAreRebuiltWithoutARamp )
{
   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setupRun( { { 30000, 600 }, { 50000, 900 } }, false, sp, rdata );
   ASSERT_EQ( 2, US_AstfemMath::timestate_from_speedsteps( sp, rdata ) );
   sp.speed_step.resize( 1 );
   // Only single-speed data reaches the rebuild; keep the second step's scan
   rdata.scanData.removeFirst();

   US_Model      model = slowSpecies();
   US_Astfem_RSA astfem( model, sp );
   astfem.set_debug_flag( 0 );
   ASSERT_EQ( 0, astfem.calculate( rdata ) );

   ASSERT_EQ( 2, sp.speed_step.size() );
   EXPECT_FALSE( sp.speed_step[1].acceleration_flag );
   EXPECT_EQ( (int) ACCEL, sp.speed_step[1].acceleration );
   EXPECT_NEAR(
      omegaSquared( 30000 ) * 600 + omegaSquared( 50000 ) * 900, sp.speed_step[1].w2t_first, sp.speed_step[1].w2t_first * 1.0e-6 );
   expectPlateau( rdata, 0, omegaSquared( 30000 ) * 600 + omegaSquared( 50000 ) * 900 );
}

// A rebuilt decelerating step keeps a positive rate
TEST_F( TestUSAstfemRsaPhysics, MissingDeceleratingStepIsRebuiltWithAPositiveRate )
{
   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setupRun( { { 50000, 600 }, { 30000, 900 } }, true, sp, rdata );
   const double w2t = rdata.scanData[1].omega2t;
   ASSERT_EQ( 2, US_AstfemMath::timestate_from_speedsteps( sp, rdata ) );
   sp.speed_step.resize( 1 );
   // Only single-speed data reaches the rebuild; keep the second step's scan
   rdata.scanData.removeFirst();

   US_Model      model = slowSpecies();
   US_Astfem_RSA astfem( model, sp );
   astfem.set_debug_flag( 0 );
   ASSERT_EQ( 0, astfem.calculate( rdata ) );

   ASSERT_EQ( 2, sp.speed_step.size() );
   EXPECT_TRUE( sp.speed_step[1].acceleration_flag );
   EXPECT_EQ( (int) ACCEL, sp.speed_step[1].acceleration );
   expectPlateau( rdata, 0, w2t );
}

// A measured run at 45,050 rpm whose set speed is the rounded raw speed, as the
//  Optima export writes it, flickers between 45,000 and 45,100 in one step
TEST_F( TestUSAstfemRsaPhysics, MeasuredSetSpeedFlickerStaysOneStep )
{
   const double    rpm  = 45050.0;
   const int       last = 3600;
   QTemporaryDir   dir; // Under the fixture's temporary directory
   const QString   path = dir.filePath( "flicker.time_state.tmst" );
   QVector<double> w2t( last + 1 );
   {
      US_TimeState tstate;
      ASSERT_EQ( 0, tstate.open_write_data( path, 1.0, 0.0 ) );
      for ( const char* key : { "Time I4", "RawSpeed F4", "SetSpeed I4", "Omega2T F4", "Temperature F4", "Step I2", "Scan I2" } )
      {
         const QStringList parts = QString( key ).split( ' ' );
         tstate.set_key( parts[0], parts[1] );
      }
      double sum = 0.0;
      for ( int time = 0; time <= last; time++ )
      {
         double raw = qMin( time * ACCEL, rpm );
         if ( raw == rpm )
         { // Four seconds on each side of the rounding boundary
            raw += ( ( time / 4 ) % 2 == 0 ) ? 3.0 : -3.0;
         }
         if ( time > 0 )
         {
            sum += omegaSquared( raw );
         }
         w2t[time] = sum;
         tstate.set_value( "Time", time );
         tstate.set_value( "RawSpeed", raw );
         tstate.set_value( "SetSpeed", qRound( raw / 100.0 ) * 100 );
         tstate.set_value( "Omega2T", sum );
         tstate.set_value( "Temperature", NORMAL_TEMP );
         tstate.set_value( "Step", 1 );
         tstate.set_value( "Scan", ( time >= 300 && time % 60 == 0 ) ? time / 60 - 4 : 0 );
         tstate.flush_record();
      }
      tstate.close_write_data();
      ASSERT_EQ( 0, tstate.write_defs( 1.0 ) );
   }

   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setupRun( { { (int) rpm, last } }, true, sp, rdata );
   const US_DataIO::Scan template_scan = rdata.scanData[0];
   rdata.scanData.clear();
   for ( int time = 300; time <= last; time += 60 )
   {
      US_DataIO::Scan scan = template_scan;
      scan.seconds         = time;
      scan.omega2t         = w2t[time];
      rdata.scanData << scan;
   }
   sp.simpoints = 200;

   ASSERT_EQ( 1, sp.simSpeedsFromTimeState( path ) );
   EXPECT_NEAR( rpm, sp.sim_speed_prof[0].avg_speed, 1.0 );
   ASSERT_EQ( 1, sp.speedstepsFromSSprof() );

   US_Model      model = slowSpecies();
   US_Astfem_RSA astfem( model, sp );
   astfem.set_debug_flag( 0 );
   ASSERT_EQ( 0, astfem.calculate( rdata ) );
   for ( int ss = 0; ss < rdata.scanData.size(); ss++ )
   {
      expectPlateau( rdata, ss, w2t[(int) rdata.scanData[ss].seconds] );
   }
}

// A barely associating pair takes the reacting path and dilutes like one species
//  from time zero, also after a free species has been solved first.
TEST_F( TestUSAstfemRsaPhysics, UnrampedReactingSystemStartsAtTimeZero )
{
   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setupRun( { { 50000, 1200 } }, false, sp, rdata );

   ASSERT_NO_FATAL_FAILURE( rebuildSteps( sp, rdata, false ) );

   // The reacting pair comes first, as its initial concentrations are indexed from 0
   US_Model model = slowSpecies();
   model.components.resize( 3 );
   model.components[0].signal_concentration = 0.5;
   model.components[0].extinction           = 1.0;
   model.components[1]                      = model.components[0];
   model.components[2]                      = model.components[0];
   model.components[1].signal_concentration = 0.0;
   US_Model::Association association;
   association.k_d     = 1.0e6;
   association.k_off   = 1.0e-2;
   association.rcomps  = { 0, 1 };
   association.stoichs = { 2, -1 };
   model.associations << association;

   US_Astfem_RSA astfem( model, sp );
   astfem.set_debug_flag( 0 );
   ASSERT_EQ( 0, astfem.calculate( rdata ) );

   const double w2t = omegaSquared( 50000 ) * 1200;
   EXPECT_NEAR( exp( -2.0 * SLOW_SVAL * w2t ), rdata.value( 0, nearestIndex( rdata.xvalues, 6.8 ) ), 2.0e-3 );
   EXPECT_NEAR( 5.9 * exp( SLOW_SVAL * w2t ), boundaryMidpoint( rdata, 0, exp( -2.0 * SLOW_SVAL * w2t ) ), 3.0e-3 );
}

// Barely associating systems take the reacting path and dilute like one species
//  from time zero, also after a free species and other groups have been solved.
TEST_F( TestUSAstfemRsaPhysics, UnrampedReactingGroupsEachStartAtTimeZero )
{
   // Three groups, each starting from the initial concentrations of the first
   //  components; the free species is last
   US_Model                      model      = slowSpecies();
   US_Model::SimulationComponent sc         = model.components[0];
   sc.signal_concentration                  = 0.0;
   sc.extinction                            = 1.0;
   model.components                         = { sc, sc, sc, sc, sc, sc, sc, sc, sc, sc };
   model.components[0].signal_concentration = 0.5;
   model.components[9].signal_concentration = 0.5;
   // US_Astfem_RSA builds groups {3,5,2}, {7,8,0} and {1,6} from these. Most
   //  orders of independent reactions yield fewer groups than they describe,
   //  and a two-component group needs a first component numbered 0 or 1.
   const QVector<QVector<int>> reactions    = { { 3, 5 }, { 7, 8 }, { 2, 3 }, { 0, 7 }, { 0, 8 }, { 1, 6 } };
   for ( const QVector<int>& pair : reactions )
   {
      US_Model::Association association;
      association.k_d     = 1.0e6;
      association.k_off   = 1.0e-2;
      association.rcomps  = pair;
      association.stoichs = { 2, -1 };
      model.associations << association;
   }
   const double total = 2.0; // Three groups and the free species

   // Interpolation in omega^2 t also depends on where each group's integral starts
   for ( bool by_time : { true, false } )
   {
      SCOPED_TRACE( by_time );
      US_SimulationParameters sp;
      US_DataIO::RawData      rdata;
      setupRun( { { 50000, 1200 } }, false, sp, rdata );
      ASSERT_NO_FATAL_FAILURE( rebuildSteps( sp, rdata, false ) );

      US_Astfem_RSA astfem( model, sp );
      astfem.set_debug_flag( 0 );
      astfem.setTimeInterpolation( by_time );
      ASSERT_EQ( 0, astfem.calculate( rdata ) );

      const double w2t      = omegaSquared( 50000 ) * 1200;
      const double expected = total * exp( -2.0 * SLOW_SVAL * w2t );
      EXPECT_NEAR( expected, rdata.value( 0, nearestIndex( rdata.xvalues, 6.8 ) ), total * 2.0e-3 );
      EXPECT_NEAR( 5.9 * exp( SLOW_SVAL * w2t ), boundaryMidpoint( rdata, 0, expected ), 3.0e-3 );
   }
}
