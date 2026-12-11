#ifndef US_BUFFER_CALC_H
#define US_BUFFER_CALC_H

#include "us_extern.h"
#include "us_buffer.h"

//! Range checks and property calculations for a buffer recipe, free of any window.
class US_UTIL_EXTERN US_BufferCalc
{
   public:
      //! Concentration limits of a component in its own unit; a range stated in M is scaled by 1000 for other units.
      static void concentrationLimits( const US_BufferComponent& comp, double& low, double& high );

      //! True when the concentration lies within the component's limits, inclusive.
      static bool concentrationInRange( const US_BufferComponent& comp, double concen );

      //! Density at 20 C of the recipe. Components and concentrations are paired by position.
      static double density( const QList< US_BufferComponent >& comps, const QList< double >& concs );

      //! Viscosity at 20 C of the recipe. Components and concentrations are paired by position.
      static double viscosity( const QList< US_BufferComponent >& comps, const QList< double >& concs );

      //! Density and viscosity at a temperature other than 20 C, from the values at 20 C.
      //! At 20 C the values pass through unchanged. Manual buffers are not corrected; callers skip them.
      static void atTemperature( double tempC, double density20, double viscosity20,
                                 double& densityT, double& viscosityT );
};
#endif
