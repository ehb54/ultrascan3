//! \file test_us_astfem_rsa_physics.cpp
// test_us_astfem_rsa_physics.cpp - ASTFEM solutions checked against analytic
//  results of the Lamm equation.
#include "qt_test_base.h"
#include "us3_test_io.h"
#include "us_astfem_rsa.h"
#include "us_constants.h"
#include "us_dataIO.h"
#include "us_model.h"
#include "us_simparms.h"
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
