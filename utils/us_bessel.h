//! \file us_bessel.h
#ifndef US_BESSEL_H
#define US_BESSEL_H

#include "us_extern.h"

namespace US_Bessel
{
//! \brief Bessel function of the first kind of order 0, J0(x).
US_UTIL_EXTERN double j0( double x );

//! \brief Bessel function of the second kind of order 0, Y0(x).
US_UTIL_EXTERN double y0( double x );

//! \brief Bessel function of the first kind of order 1, J1(x).
US_UTIL_EXTERN double j1( double x );

//! \brief Bessel function of the second kind of order 1, Y1(x).
US_UTIL_EXTERN double y1( double x );

//! \brief Compute J0(x) and Y0(x) together, sharing phase/amplitude work for x >= 2.
US_UTIL_EXTERN void   j0y0( double x, double& j0_out, double& y0_out );

//! \brief Compute J1(x) and Y1(x) together, sharing phase/amplitude work for x >= 2.
US_UTIL_EXTERN void   j1y1( double x, double& j1_out, double& y1_out );
}

#endif
