//! \file test_us_lamm_physics.cpp
// test_us_lamm_physics.cpp - Finite volume (ASTFVM) solutions checked against
//  analytic results of the Lamm equation.
#include "qt_test_base.h"
#include "us_constants.h"
#include "us_dataIO.h"
#include "us_lamm_astfvm.h"
#include "us_model.h"
#include "us_simparms.h"
#include <QVector>
#include <cmath>
#include <cstring>

namespace
{
const double RPM    = 50000.0;
const double SVAL   = 5.0e-13; // s (5 S)
const double DVAL   = 5.0e-7;  // cm^2/s
const double RADIUS = 6.85;    // cm, in the plateau for every scan below

// Constant speed from time zero (the finite volume solver has no acceleration zone)
double       omega2t( double seconds )
{
   const double ww = RPM * M_PI / 30.0;
   return ww * ww * seconds;
}

// Plateau of a concentration-dependent species, s = s0 / ( 1 + sigma C ), loaded at C0 = 1:
//  dC/dt = -2 s0 w^2 C / ( 1 + sigma C ) integrates to ln C + sigma ( C - 1 ) = -2 s0 w2t.
//  Solved here by Newton's method.
double plateauConcentration( double sigma, double w2t )
{
   const double rhs  = -2.0 * SVAL * w2t;
   double       conc = 1.0;
   for ( int it = 0; it < 50; it++ )
   {
      const double ff = log( conc ) + sigma * ( conc - 1.0 ) - rhs;
      conc -= ff / ( 1.0 / conc + sigma );
   }
   return conc;
}

void setup( const QVector<double>& times, US_SimulationParameters& sp, US_DataIO::RawData& rdata )
{
   sp                                          = US_SimulationParameters();
   sp.meniscus                                 = 5.8;
   sp.bottom                                   = 7.2;
   sp.bottom_position                          = 7.2;
   sp.temperature                              = NORMAL_TEMP;
   sp.sim                                      = true;
   US_SimulationParameters::SpeedProfile& step = sp.speed_step[0];
   step.rotorspeed                             = (int) RPM;
   step.set_speed                              = (int) RPM;
   step.avg_speed                              = RPM;
   step.scans                                  = times.size();

   rdata         = US_DataIO::RawData();
   rdata.type[0] = 'R';
   rdata.type[1] = 'A';
   memset( rdata.rawGUID, 0, sizeof( rdata.rawGUID ) );
   rdata.cell        = 1;
   rdata.channel     = 'S';
   rdata.description = "Synthetic";

   // Radii from the meniscus to the bottom, counted with an integer so the
   // number of points does not depend on rounding in a running sum.
   const double dr      = 0.01;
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
      scan.omega2t     = omega2t( seconds );
      scan.wavelength  = 280.0;
      scan.plateau     = 0.0;
      scan.delta_r     = 0.01;
      scan.nz_stddev   = false;
      scan.rvalues.fill( 0.0, rdata.xvalues.size() );
      rdata.scanData << scan;
   }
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
} // namespace

using TestUSLammAstfvmPhysics = QtTestBase;

// With sigma > 0 the sedimentation coefficient falls as concentration rises, so the plateau
//  dilutes more slowly than ideal radial dilution, exactly as the integrated plateau law says.
//  Scans give s0 w2t of about 0.033, 0.066 and 0.099.
TEST_F( TestUSLammAstfvmPhysics, ConcentrationDependentPlateauFollowsTheIntegratedLaw )
{
   const double            sigma = 0.2;
   const QVector<double>   times = { 2400.0, 4800.0, 7200.0 };
   US_SimulationParameters sp;
   US_DataIO::RawData      rdata;
   setup( times, sp, rdata );

   US_Model model;
   model.components.resize( 1 );
   US_Model::SimulationComponent& sc = model.components[0];
   sc.s                              = SVAL;
   sc.D                              = DVAL;
   sc.vbar20                         = TYPICAL_VBAR;
   sc.signal_concentration           = 1.0;
   sc.sigma                          = sigma;
   sc.delta                          = 0.0;

   US_LammAstfvm astfvm( model, sp );
   ASSERT_EQ( 0, astfvm.calculate( rdata ) );
   ASSERT_EQ( times.size(), rdata.scanCount() );

   const int irad = nearestIndex( rdata.xvalues, RADIUS );
   ASSERT_NEAR( RADIUS, rdata.xvalues[irad], 1.0e-6 );
   for ( int ss = 0; ss < times.size(); ss++ )
   {
      SCOPED_TRACE( times[ss] );
      const double w2t      = omega2t( times[ss] );
      const double expected = plateauConcentration( sigma, w2t );
      // Ideal dilution exp( -2 s0 w2t ) lies below the expected plateau by 0.010 (first scan)
      //  to 0.026 (last); the tolerance is under a third of the smallest of those gaps.
      ASSERT_GT( expected - exp( -2.0 * SVAL * w2t ), 0.009 );
      EXPECT_NEAR( expected, rdata.value( ss, irad ), 3.0e-3 );
   }
}
