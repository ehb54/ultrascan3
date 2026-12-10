//! \file us_buffer_calc.cpp
#include "us_buffer_calc.h"
#include "us_constants.h"
#include "us_math2.h"
#include <cmath>

void US_BufferCalc::concentrationLimits( const US_BufferComponent& comp, double& low, double& high )
{
   QString prange = QString( comp.range ).section( " ", 0, 0 );
   QString runit  = QString( comp.range ).section( " ", 1, 1 ).simplified();
   low            = prange.section( "-", 0, 0 ).toDouble();
   high           = prange.section( "-", 1, 1 ).toDouble();

   if ( comp.unit != runit && runit == "M" )
   { // Range in M, concentration in mM
      low  *= 1000.0;
      high *= 1000.0;
   }
}

bool US_BufferCalc::concentrationInRange( const US_BufferComponent& comp, double concen )
{
   double low;
   double high;
   concentrationLimits( comp, low, high );
   return !( concen < low || concen > high );
}

double US_BufferCalc::density( const QList< US_BufferComponent >& comps, const QList< double >& concs )
{
   double dens = DENS_20W;
   int    n    = qMin( comps.size(), concs.size() );

   for ( int ii = 0; ii < n; ii++ )
   {
      const US_BufferComponent* bc = &comps[ ii ];

      double c1 = concs[ ii ];
      c1        = ( bc->unit == "mM" ) ? ( c1 / 1000.0 ) : c1;
      double c2 = c1 * c1;
      double c3 = c2 * c1;
      double c4 = c3 * c1;

      if ( c1 > 0.0 )
      {
         dens += ( bc->dens_coeff[ 0 ]
                 + bc->dens_coeff[ 1 ] * 1.0e-3 * sqrt( c1 )
                 + bc->dens_coeff[ 2 ] * 1.0e-2 * c1
                 + bc->dens_coeff[ 3 ] * 1.0e-3 * c2
                 + bc->dens_coeff[ 4 ] * 1.0e-4 * c3
                 + bc->dens_coeff[ 5 ] * 1.0e-6 * c4
                 - DENS_20W );
      }
   }

   return dens;
}

double US_BufferCalc::viscosity( const QList< US_BufferComponent >& comps, const QList< double >& concs )
{
   double visc = VISC_20W;
   int    n    = qMin( comps.size(), concs.size() );

   for ( int ii = 0; ii < n; ii++ )
   {
      const US_BufferComponent* bc = &comps[ ii ];

      double c1 = concs[ ii ];
      c1        = ( bc->unit == "mM" ) ? ( c1 / 1000.0 ) : c1;
      double c2 = c1 * c1;
      double c3 = c2 * c1;

      if ( c1 > 0.0 )
      {
         visc += ( bc->visc_coeff[ 0 ]
                 + bc->visc_coeff[ 1 ] * 1.0e-3 * sqrt( c1 )
                 + bc->visc_coeff[ 2 ] * 1.0e-2 * c1
                 + bc->visc_coeff[ 3 ] * 1.0e-3 * c2
                 + bc->visc_coeff[ 4 ] * 1.0e-4 * c3
                 - 1.0 ) * VISC_20W;
      }
   }

   return visc;
}

void US_BufferCalc::atTemperature( double tempC, double density20, double viscosity20,
                                   double& densityT, double& viscosityT )
{
   if ( tempC == 20 )
   {
      densityT   = density20;
      viscosityT = viscosity20;
      return;
   }

   US_Math2::SolutionData sol;
   sol.manual    = false;
   sol.viscosity = viscosity20;
   sol.density   = density20;
   sol.vbar20    = 0.5;
   sol.vbar      = 0.5;
   US_Math2::data_correction( tempC, sol );
   densityT   = sol.density_tb;
   viscosityT = sol.viscosity_tb;
}
