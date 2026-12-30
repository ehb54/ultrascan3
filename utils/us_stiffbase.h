//! \file us_stiffbase.h
#ifndef US_STIFFBASE_H
#define US_STIFFBASE_H

#include "us_extern.h"

//! \brief Stiff Base object:  quadrature tables, set at construction and
//!        only read afterwards, so one object may serve several threads
class US_UTIL_EXTERN US_StiffBase
{
   public:
      //! \brief Allocates memory structures for the integration
      US_StiffBase();

      //! \brief Cleans up memory allocation
      ~US_StiffBase();

      // Owns raw arrays; copying would double-delete them
      US_StiffBase( const US_StiffBase& )            = delete;
      US_StiffBase& operator=( const US_StiffBase& ) = delete;

      //! \brief Triplet class (x,y,w) for gaussians
      class Gauss2D
      {
         public:
         double x;      //!< X coordinate
         double y;      //!< Y coordinate
         double w;      //!< W coordinate
      };

      //! \brief  Numerical integration over a quadrilateral
      //! \param NK   Order of phi arrays: 3 or 4
      //! \param xd   XD 4 x 2 matrix
      //! \param D    Diffusion coefficient
      //! \param sw2  Omega-squared
      //! \param Stif Stif matrix
      void CompLocalStif( int, double[4][2], double, double, double** ) const;

      //! \brief  Integration over a rectangle [x0,x1] x [0,dt] (fixed mesh
      //!         element), equal to CompLocalStif( 4, ... ) with the same
      //!         Gauss rule, from reference moments precomputed at setup
      //! \param x0   Left radius of the element
      //! \param x1   Right radius of the element
      //! \param dt   Time step
      //! \param D    Diffusion coefficient
      //! \param sw2  Omega-squared
      //! \param Stif Stif matrix
      void CompLocalStifRect( double x0, double x1, double dt, double D, double sw2, double** Stif ) const;

      //! \brief  Integration over quadrilaterals with two edges at constant
      //!         time, summed over the test functions of each side (moving or
      //!         fixed mesh).  Element k has the vertices (x0[k],0), (x1[k],0),
      //!         (x2[k],dt), (x3[k],dt).  With Stif from CompLocalStif( 4, ... )
      //!         of element k:
      //!           left [j][k] = Stif[j][0] + Stif[j][3]
      //!           right[j][k] = Stif[j][1] + Stif[j][2]
      //! \param nelem Number of elements
      //! \param x0    Left radius of each element at time 0
      //! \param x1    Right radius of each element at time 0
      //! \param x2    Right radius of each element at time dt
      //! \param x3    Left radius of each element at time dt
      //! \param dt    Time step
      //! \param D     Diffusion coefficient
      //! \param sw2   s times omega-squared
      //! \param left  Sums over the test functions 0 and 3 (vertices on the left)
      //! \param right Sums over the test functions 1 and 2 (vertices on the right)
      void CompSideStif( int           nelem,
                         const double* x0,
                         const double* x1,
                         const double* x2,
                         const double* x3,
                         double        dt,
                         double        D,
                         double        sw2,
                         double* const left[4],
                         double* const right[4] ) const;

   private:
      // parameters for triangular elements
      int      n_gaussT; // number of Gauss pts for numerical quadrature
      int      n_basisT; // number of basis functions, =4 for linear quad elem
      Gauss2D* xgT;      // list of all Gauss pts and weights
      double** phiT;     // all basis functions at Gauss pts
      double** phiT1;    // xi -derivative of all basis functions at Gauss pts
      double** phiT2;    // eta-derivative of all basis functions at Gauss pts

      // parameters for quadrilateral elements
      int      n_gaussQ; // number of Gauss pts for numerical quadrature
      int      n_basisQ; // number of basis functions, =4 for linear quad elem
      Gauss2D* xgQ;      // list of all Gauss pts and weights
      double** phiQ;     // all basis functions at Gauss pts
      double** phiQ1;    // xi -derivative of all basis functions at Gauss pts
      double** phiQ2;    // eta-derivative of all basis functions at Gauss pts

      void LambdaG( uint, double, double, double, Gauss2D* );
      void SetGauss( void );

      // map a Gauss point (gauss_ind) in standard elem to real elem (*x)
      void     AffineMapping( int, double[4][2], int, double[2] ) const;

      // Jacobian d_xi/d_x of the mapping at the Gauss pts (gauss_ind)
      void     Jacobian( int, double[4][2], int, double[5] ) const;

      // compute all basis functions and their derivatives at Gauss pts
      void LinearBasis( void );

      // Moments over the reference quad of products of basis functions
      //  (phi) and derivatives (d/dxi = phi1, d/deta = phi2), weighted by
      //  1, xi or xi^2, for rectangle elements (CompLocalStifRect):
      //  A = phi2_j phi_i, B = phi1_j phi1_i, C = phi_j phi1_i
      double   momA[2][4][4];
      double   momB[2][4][4];
      double   momC[3][4][4];

      void     RectMoments();

      // One-dimensional Gauss rule (time) of the quadrilateral rule
      double   etaQ[5];
      double   wtQ[5];
}; 
#endif

