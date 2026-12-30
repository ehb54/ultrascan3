//! \file us_stiffbase.cpp
#include <math.h>
#include "us_stiffbase.h"

US_StiffBase::US_StiffBase()
{  
      n_gaussT = 28;
      n_basisT = 3; 

      xgT   = new Gauss2D [ n_gaussT ];
      phiT  = new double* [ n_gaussT ];
      phiT1 = new double* [ n_gaussT ];
      phiT2 = new double* [ n_gaussT ];
      
      for ( int i = 0; i < n_gaussT; i++ ) 
      {
        phiT [ i ] = new double [ n_basisT ];
        phiT1[ i ] = new double [ n_basisT ];
        phiT2[ i ] = new double [ n_basisT ];
      }

      n_gaussQ = 25;
      n_basisQ = 4; 
      
      xgQ   = new Gauss2D [ n_gaussQ ];
      phiQ  = new double* [ n_gaussQ ];
      phiQ1 = new double* [ n_gaussQ ];
      phiQ2 = new double* [ n_gaussQ ];
      
      for ( int i = 0; i < n_gaussQ; i++ ) 
      {
        phiQ [ i ] = new double [ n_basisQ ];
        phiQ1[ i ] = new double [ n_basisQ ];
        phiQ2[ i ] = new double [ n_basisQ ];
      }

      SetGauss();
      LinearBasis();
      RectMoments();
}

US_StiffBase::~US_StiffBase()
{  
      delete [] xgT;

      for ( int i = 0; i < n_gaussT; i++ ) 
      {
        delete [] phiT [ i ];
        delete [] phiT1[ i ];
        delete [] phiT2[ i ];
      }

      delete [] phiT;
      delete [] phiT1;
      delete [] phiT2;


      delete [] xgQ;

      for ( int i = 0; i < n_gaussQ; i++ ) 
      {
        delete [] phiQ [ i ];
        delete [] phiQ1[ i ];
        delete [] phiQ2[ i ];
      }
      
      delete [] phiQ;
      delete [] phiQ1;
      delete [] phiQ2;
}

void US_StiffBase::CompLocalStif( int NK, double xd[4][2], double D, double sw2, double** Stif ) const
{
   double xg  [ 2 ];
   double jcbv[ 5 ];
   double phi [ 4 ];
   double phix[ 4 ];
   double phiy[ 4 ];

   int n_gauss = ( NK == 3 ) ? n_gaussT : n_gaussQ;

   for ( int i = 0; i < 4; i++ ) 
      for ( int j = 0; j < 4; j++ ) 
         Stif[ i ][ j ] = 0.0;

   for ( int k = 0; k < n_gauss; k++ ) 
   {
      AffineMapping( NK, xd, k, xg   );
      Jacobian     ( NK, xd, k, jcbv );
     
      double wt = ( NK == 3 ) ? xgT[ k ].w : xgQ[ k ].w;

      if ( NK == 3 ) 
      {
         for ( int i = 0; i < NK; i++ ) 
         {
            phi [ i ] = phiT [ k ][ i ];
            
            phix[ i ] = phiT1[ k ][ i ] * jcbv[ 1 ] + 
                        phiT2[ k ][ i ] * jcbv[ 3 ];
            
            phiy[ i ] = phiT1[ k ][ i ] * jcbv[ 2 ] + 
                        phiT2[ k ][ i ] * jcbv[ 4 ];
         }
      } 
      else 
      {
         for ( int i = 0; i < NK; i++ ) 
         {
            phi [ i ] = phiQ [ k ][ i ];
            
            phix[ i ] = phiQ1[ k ][ i ] * jcbv[ 1 ] + 
                        phiQ2[ k ][ i ] * jcbv[ 3 ];
            
            phiy[ i ] = phiQ1[ k ][ i ] * jcbv[ 2 ] + 
                        phiQ2[ k ][ i ] * jcbv[ 4 ];
         }
      }

      for ( int i = 0; i < NK; i++ ) 
      {
         for ( int j = 0; j < NK; j++ ) 
         {
            double tmp =   xg[ 0 ] * phiy[ j ] * phi[ i ] +
                   (   D * xg[ 0 ] * phix[ j ] - 
                     sw2 * xg[ 0 ] * xg[ 0 ] * phi[ j ] ) * phix[ i ];
        
            Stif[ j ][ i ] += tmp * jcbv[ 0 ] * wt;
         }
      }
   }
}

// On the rectangle [x0,x1] x [0,dt] the mapping is affine:  x = x0 + h*xi,
//  t = dt*eta, det(J) = h*dt, d/dx = (1/h) d/dxi, d/dt = (1/dt) d/deta.  The
//  integrand of CompLocalStif is then a polynomial in xi and eta, which the
//  Gauss rule integrates exactly, so
//  Stif[j][i] = h (x0 A0 + h A1) + (D dt/h) (x0 B0 + h B1)
//             - sw2 dt (x0^2 C0 + 2 x0 h C1 + h^2 C2)
//  with the reference moments A, B, C (RectMoments).
void US_StiffBase::CompLocalStifRect( const double x0,
                                      const double x1,
                                      const double dt,
                                      const double D,
                                      const double sw2,
                                      double**     Stif ) const
{
   const double h   = x1 - x0;
   const double fa0 = h * x0;
   const double fa1 = h * h;
   const double fb0 = D * dt / h * x0;
   const double fb1 = D * dt;
   const double fc0 = sw2 * dt * x0 * x0;
   const double fc1 = sw2 * dt * 2.0 * x0 * h;
   const double fc2 = sw2 * dt * h * h;

   for ( int j = 0; j < 4; j++ )
   {
      for ( int i = 0; i < 4; i++ )
      {
         Stif[j][i] = fa0 * momA[0][j][i] + fa1 * momA[1][j][i] + fb0 * momB[0][j][i] + fb1 * momB[1][j][i] - fc0 * momC[0][j][i] -
                      fc1 * momC[1][j][i] - fc2 * momC[2][j][i];
      }
   }
}

// With edges at t = 0 and t = dt, the mapping is t = dt*eta and
//  x = X(eta) + H(eta)*xi, where X and H are linear in eta.  So det(J) = H dt,
//  d/dx = (1/H) d/dxi and d/dt = (1/dt) ( d/deta - (G/H) d/dxi ) with
//  G(xi) = dx/deta.  The test functions of a side sum to 1-xi (left) or xi
//  (right), and their d/dxi to -1 or 1.  This leaves, for trial function j,
//    T = int int x ( H phi_eta - G phi_xi ) ( 1-xi or xi )
//    S = sw2 dt int int x^2 phi
//    F = D dt int int ( x/H ) phi_xi
//    left = T + S - F,  right = T - S + F
//  T and S are polynomials of at most degree 3 in xi and eta, for which the
//  2 x 2 Gauss rule is as exact as the 5 x 5 rule of CompLocalStif.  F is
//  linear in xi but rational in eta:  it uses the 5 points in eta of
//  CompLocalStif, and so has the same value.
void US_StiffBase::CompSideStif( const int     nelem,
                                 const double* x0,
                                 const double* x1,
                                 const double* x2,
                                 const double* x3,
                                 const double  dt,
                                 const double  D,
                                 const double  sw2,
                                 double* const left[4],
                                 double* const right[4] ) const
{
   const double ga  = 0.5 - 0.5 / sqrt( 3.0 ); // 2-point Gauss rule on [0,1], weights 1/2
   const double gb  = 1.0 - ga;
   const double wd  = D * dt;
   const double ws  = 0.25 * sw2 * dt;
   double*      lf0 = left[0];
   double*      lf1 = left[1];
   double*      lf2 = left[2];
   double*      lf3 = left[3];
   double*      rt0 = right[0];
   double*      rt1 = right[1];
   double*      rt2 = right[2];
   double*      rt3 = right[3];

   for ( int kk = 0; kk < nelem; kk++ )
   {
      const double h0 = x1[kk] - x0[kk]; // Width at time 0
      const double h1 = x2[kk] - x3[kk]; // Width at time dt
      const double g0 = x3[kk] - x0[kk]; // Shift of the left edge
      const double dh = h1 - h0;

      // Diffusion:  sums of ( X/H + 1/2 ) (1-eta) and ( X/H + 1/2 ) eta
      double       f0 = 0.0;
      double       f1 = 0.0;
      for ( int mm = 0; mm < 5; mm++ )
      {
         const double fq = wtQ[mm] * ( ( x0[kk] + etaQ[mm] * g0 ) / ( h0 + etaQ[mm] * dh ) + 0.5 );
         f0 += fq * ( 1.0 - etaQ[mm] );
         f1 += fq * etaQ[mm];
      }
      f0 *= wd;
      f1 *= wd;

      // Time derivative and sedimentation
      double tl[4] = { 0.0, 0.0, 0.0, 0.0 };
      double tr[4] = { 0.0, 0.0, 0.0, 0.0 };
      double ss[4] = { 0.0, 0.0, 0.0, 0.0 };
      for ( int pp = 0; pp < 4; pp++ )
      {
         const double xi  = ( pp & 1 ) ? gb : ga;
         const double eta = ( pp & 2 ) ? gb : ga;
         const double xm  = 1.0 - xi;
         const double em  = 1.0 - eta;
         const double hh  = h0 + eta * dh;
         const double gg  = g0 + xi * dh;
         const double xx  = x0[kk] + eta * g0 + xi * hh;
         const double t0  = xx * ( em * gg - xm * hh );
         const double t1  = -xx * ( em * gg + xi * hh );
         const double t2  = xx * ( xi * hh - eta * gg );
         const double t3  = xx * ( xm * hh + eta * gg );
         tl[0] += t0 * xm;
         tl[1] += t1 * xm;
         tl[2] += t2 * xm;
         tl[3] += t3 * xm;
         tr[0] += t0 * xi;
         tr[1] += t1 * xi;
         tr[2] += t2 * xi;
         tr[3] += t3 * xi;
         ss[0] += xx * xx * xm * em;
         ss[1] += xx * xx * xi * em;
         ss[2] += xx * xx * xi * eta;
         ss[3] += xx * xx * xm * eta;
      }

      lf0[kk] = 0.25 * tl[0] + ws * ss[0] + f0;
      lf1[kk] = 0.25 * tl[1] + ws * ss[1] - f0;
      lf2[kk] = 0.25 * tl[2] + ws * ss[2] - f1;
      lf3[kk] = 0.25 * tl[3] + ws * ss[3] + f1;
      rt0[kk] = 0.25 * tr[0] - ws * ss[0] - f0;
      rt1[kk] = 0.25 * tr[1] - ws * ss[1] + f0;
      rt2[kk] = 0.25 * tr[2] - ws * ss[2] + f1;
      rt3[kk] = 0.25 * tr[3] - ws * ss[3] - f1;
   }
}

// Reference moments for CompLocalStifRect, from the quadrilateral Gauss rule
void US_StiffBase::RectMoments()
{
   // The rule is a product rule:  points mm of the first group have the eta
   //  values, and the weights of eta value mm sum to its 1D weight
   for ( int mm = 0; mm < 5; mm++ )
   {
      etaQ[mm] = xgQ[mm].y;
      wtQ[mm]  = 0.0;
      for ( int ii = 0; ii < 5; ii++ )
      {
         wtQ[mm] += xgQ[mm + 5 * ii].w;
      }
   }

   for ( int j = 0; j < 4; j++ )
   {
      for ( int i = 0; i < 4; i++ )
      {
         double sa[2] = { 0.0, 0.0 };
         double sb[2] = { 0.0, 0.0 };
         double sc[3] = { 0.0, 0.0, 0.0 };

         for ( int k = 0; k < n_gaussQ; k++ )
         {
            const double wt = xgQ[k].w;
            const double xi = xgQ[k].x;
            const double fa = wt * phiQ2[k][j] * phiQ[k][i];
            const double fb = wt * phiQ1[k][j] * phiQ1[k][i];
            const double fc = wt * phiQ[k][j] * phiQ1[k][i];

            sa[0] += fa;
            sa[1] += fa * xi;
            sb[0] += fb;
            sb[1] += fb * xi;
            sc[0] += fc;
            sc[1] += fc * xi;
            sc[2] += fc * xi * xi;
         }

         momA[0][j][i] = sa[0];
         momA[1][j][i] = sa[1];
         momB[0][j][i] = sb[0];
         momB[1][j][i] = sb[1];
         momC[0][j][i] = sc[0];
         momC[1][j][i] = sc[1];
         momC[2][j][i] = sc[2];
      }
   }
}

void US_StiffBase::LambdaG( uint kk, double lam1, double lam2, double w, 
      Gauss2D* Lm )
{
   double lam3 = 1.0 - lam1 - lam2;

   switch ( kk )
   {
      case 1:  // one point
         Lm[ 0 ].x = lam1;
         Lm[ 0 ].y = lam1;
         Lm[ 0 ].w = w;
         break;
      
      case 3:  // 3 points
         Lm[ 0 ].x = lam1;
         Lm[ 0 ].y = lam2;
         Lm[ 0 ].w = w;

         Lm[ 1 ].x = lam3;
         Lm[ 1 ].y = lam1;
         Lm[ 1 ].w = w;

         Lm[ 2 ].x = lam2;
         Lm[ 2 ].y = lam3;
         Lm[ 2 ].w = w;
         break;

      case 6:  // 6 points
         Lm[ 0 ].x = lam1;
         Lm[ 0 ].y = lam2;
         Lm[ 0 ].w = w;

         Lm[ 1 ].x = lam1;
         Lm[ 1 ].y = lam3;
         Lm[ 1 ].w = w;

         Lm[ 2 ].x = lam2;
         Lm[ 2 ].y = lam1;
         Lm[ 2 ].w = w;

         Lm[ 3 ].x = lam2;
         Lm[ 3 ].y = lam3;
         Lm[ 3 ].w = w;

         Lm[ 4 ].x = lam3;
         Lm[ 4 ].y = lam1;
         Lm[ 4 ].w = w;

         Lm[ 5 ].x = lam3;
         Lm[ 5 ].y = lam2;
         Lm[ 5 ].w = w;
         break;
   }
}

void US_StiffBase::SetGauss( void ) 
{
   double Gs1D[ 5 ];
   double Gs1w[ 5 ];   // Gauss pts and weights in 1D
   
   // Set Gass Quadrature points on Quad elem [0,1]x[0,1]
   switch( n_gaussQ ) 
   {
     case 25:
       
       Gs1D[ 0 ] = -sqrt ( 5.0 + 2.0 * sqrt( 10.0 / 7.0 ) ) / 3.0; 
       Gs1w[ 0 ] = 0.3 * ( 0.7 + 5.0 * sqrt( 0.7 ) ) / 
                         ( 2.0 + 5.0 * sqrt( 0.7 ) );
       
       Gs1D[ 1 ] = -sqrt ( 5.0 - 2.0 * sqrt( 10.0 / 7.0 ) ) / 3.0; 
       Gs1w[ 1 ] = 0.3 * ( 0.7 - 5.0 * sqrt( 0.7 ) ) / 
                         ( 2.0 - 5.0 * sqrt( 0.7 ) );
       
       Gs1D[ 2 ] = 0.0;
       Gs1w[ 2 ] = 128.0 / 225.0;
       
       Gs1D[ 3 ] = -Gs1D[ 1 ];                
       Gs1w[ 3 ] =  Gs1w[ 1 ];
       
       Gs1D[ 4 ] = -Gs1D[ 0 ];                
       Gs1w[ 4 ] =  Gs1w[ 0 ];
       
       for ( int i = 0; i < 5; i++ ) 
       {
         for ( int j = 0; j < 5; j++ ) 
         {
           int ind = j + 5 * i;
           
           xgQ[ ind ].x = ( Gs1D[ i ] + 1.0 ) / 2.0;
           xgQ[ ind ].y = ( Gs1D[ j ] + 1.0 ) / 2.0;
           xgQ[ ind ].w =   Gs1w[ i ] * Gs1w[ j ] / 4.0;
         }
       }
       break;
    
     default:
       qDebug() << "Gauss Quadrature on Quad elem with "  
                << QString::number( n_gaussQ ) 
                << " points not implemented" ;
       return;
   }

   // Set Gauss Quadrature points on Triangular elem [0,1]x[0,1]
   switch ( n_gaussT ) 
   {
     double lam1;
     double lam2;
     double w;

     case 28:
        lam1 = 0.3333333333;
        lam2 = 0.3333333333;
        w    = 0.2178563571;
        LambdaG( 1, lam1, lam2, w / 4, xgT );
   
        lam1 = 0.1063354684;
        lam2 = 0.1063354684;
        w    = 0.1104193374;
        LambdaG( 3, lam1, lam2, w / 4, xgT + 1 );
   
        lam1 = 0.0000000000;
        lam2 = 0.5000000002;
        w    = 0.0358939762;
        LambdaG( 3, lam1, lam2, w / 4, xgT + 4 );
   
        lam1 = 0.0000000000;
        lam2 = 0.0000000000;
        w    = 0.0004021278;
        LambdaG( 3, lam1, lam2, w / 4, xgT + 7 );
   
        lam1 = 0.1171809171;
        lam2 = 0.3162697959;
        w    = 0.1771348660;
        LambdaG( 6, lam1, lam2, w / 4, xgT + 10 );
   
        lam1 = 0.0000000000;
        lam2 = 0.2655651402;
        w    =  0.0272344079;
        LambdaG( 6, lam1, lam2, w / 4, xgT + 16 );
   
        lam1 = 0.0000000000;
        lam2 = 0.0848854223;
        w    = 0.0192969460;
        LambdaG( 6, lam1, lam2, w / 4, xgT + 22 );
        break;
       
    default:
        qDebug() << "Gauss Quadrature on Triangular elem with "
                 << QString::number( n_gaussT )
                 << " not implemented";
   }
}


void US_StiffBase::AffineMapping( int NK, double xd[4][2], int gauss_ind, double x[2] ) const
{
   x[ 0 ] = 0.0;
   x[ 1 ] = 0.0;

   if ( NK == 3 ) 
   {
      //  triangular element
      for ( int i = 0; i < 3; i++ ) 
      {
         x[ 0 ] += xd[ i ][ 0 ] * phiT[ gauss_ind ][ i ];
         x[ 1 ] += xd[ i ][ 1 ] * phiT[ gauss_ind ][ i ];
      }
   } 
   else 
   {   // quadrilateral element
      for ( int i = 0; i < 4; i++ ) 
      {
         x[ 0 ] += xd[ i ][ 0 ] * phiQ[ gauss_ind ][ i ];
         x[ 1 ] += xd[ i ][ 1 ] * phiQ[ gauss_ind ][ i ];
      }
   }
}

void US_StiffBase::Jacobian( int NK, double xd[4][2], int gauss_ind, double jcbv[5] ) const
{
   double J11 = 0.0;
   double J12 = 0.0;
   double J21 = 0.0;
   double J22 = 0.0;    // jcb = d_x/d_xi
   
   if ( NK == 3 ) 
   {
     //  triangular element
     for ( int i = 0; i < 3; i++ ) 
     {   
       J11 += xd[ i ][ 0 ] * phiT1[ gauss_ind ][ i ];
       J12 += xd[ i ][ 0 ] * phiT2[ gauss_ind ][ i ];
       J21 += xd[ i ][ 1 ] * phiT1[ gauss_ind ][ i ];
       J22 += xd[ i ][ 1 ] * phiT2[ gauss_ind ][ i ];
     }
   } 
   else 
   { 
     // quadrilateral element
     for( int i = 0; i < 4; i++ ) 
     {
       J11 += xd[ i ][ 0 ] * phiQ1[ gauss_ind ][ i ];
       J12 += xd[ i ][ 0 ] * phiQ2[ gauss_ind ][ i ];
       J21 += xd[ i ][ 1 ] * phiQ1[ gauss_ind ][ i ];
       J22 += xd[ i ][ 1 ] * phiQ2[ gauss_ind ][ i ];
     }
   }

   jcbv[ 0 ] =  J11 * J22 - J12 * J21;   // = det(jcb)
   jcbv[ 1 ] =  J22 / jcbv[ 0 ];     // = d_xi / d_x
   jcbv[ 2 ] = -J12 / jcbv[ 0 ];     // = d_xi / d_y
   jcbv[ 3 ] = -J21 / jcbv[ 0 ];     // = d_et / d_x
   jcbv[ 4 ] =  J11 / jcbv[ 0 ];     // = d_et / d_y
}

void US_StiffBase::LinearBasis( void )
{
   // Linear basis for triangular element: (0,0), (1,0), (0,1)

   for ( int i = 0; i < n_gaussT; i++ ) 
   {
      double x = xgT[ i ].x;
      double y = xgT[ i ].y;
   
      phiT [ i ][ 0 ] =  1.0 - x - y;
      phiT1[ i ][ 0 ] = -1.0;
      phiT2[ i ][ 0 ] = -1.0;
      
      phiT [ i ][ 1 ] = x;
      phiT1[ i ][ 1 ] = 1.0;
      phiT2[ i ][ 1 ] = 0.0;
      
      phiT [ i ][ 2 ] = y;
      phiT1[ i ][ 2 ] = 0.0;
      phiT2[ i ][ 2 ] = 1.0;
   }

   // Linear basis for Quadrilateral element: (0,0), (1,0), (1,1), (0,1)
   
   for ( int i = 0; i < n_gaussQ; i++ ) 
   {
     double x = xgQ[ i ].x;
     double y = xgQ[ i ].y;

     phiQ [ i ][ 0 ] =  ( 1.0 - x ) * ( 1.0 - y );
     phiQ1[ i ][ 0 ] = -( 1.0 - y );
     phiQ2[ i ][ 0 ] = -( 1.0 - x );
    
     phiQ [ i ][ 1 ] =  ( 1.0 - y ) * x;
     phiQ1[ i ][ 1 ] =    1.0 - y;
     phiQ2[ i ][ 1 ] = -x;

     phiQ [ i ][ 2 ] = x * y;
     phiQ1[ i ][ 2 ] = y;
     phiQ2[ i ][ 2 ] = x;

     phiQ [ i ][ 3 ] = ( 1.0 - x ) * y;
     phiQ1[ i ][ 3 ] = -y;
     phiQ2[ i ][ 3 ] =   1.0 - x;
   }
}
