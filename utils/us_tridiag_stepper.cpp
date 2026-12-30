//! \file us_tridiag_stepper.cpp
#include "us_tridiag_stepper.h"
#include "us_astfem_math.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
// A pivot to divide by:  positive (so not NaN), and its inverse is finite
bool usable( const double pivot )
{
   return pivot >= std::numeric_limits<double>::min() && pivot <= std::numeric_limits<double>::max();
}

// Values at or below the floor (1e-30 of the loading) are dropped only if no
//  value can grow by more than this factor in the substitution outward
constexpr double MAX_GROWTH = 1.0e+10;
} // namespace

US_TridiagStepper::US_TridiagStepper( int rows, int offset ) :
    nrows( rows ),
    off( offset ),
    cvec( rows + 2 * PAD, 0.0 ),
    yvec( rows, 0.0 )
{
}

void US_TridiagStepper::set_conc( const double* values )
{
   std::copy( values, values + nrows, cvec.begin() + PAD );

   double cmax = 0.0;
   for ( int jj = 0; jj < nrows; jj++ )
   {
      cmax = std::max( cmax, std::abs( values[jj] ) );
   }

   cfloor = cmax * 1.0e-30;
   low    = 0;
   high   = nrows;
}

// Factor A from the first row down and from the last row up.  A step may
//  then join the two eliminations at any middle row m:  with the pivots
//  pdown[m] and pup[m], the equation left for C[m] has the coefficient
//  pdown[m] + pup[m] - b[m].
void US_TridiagStepper::set_constant( const double* const* ca, const double* const* cb )
{
   const double*       aa = ca[0];
   const double*       bb = ca[1];
   const double*       cc = ca[2];
   std::vector<double> pdown( nrows );
   std::vector<double> pup( nrows );

   down.resize( nrows );
   up.resize( nrows );
   down_gam.resize( nrows );
   up_gam.resize( nrows );
   middle.resize( nrows );

   const auto scaled = [&]( const int jj, const double pivot, const double link )
   { return Row{ -cb[0][jj] / pivot, -cb[1][jj] / pivot, -cb[2][jj] / pivot, link / pivot }; };

   for ( int jj = 0; jj < nrows; jj++ )
   {
      const double link = ( jj > 0 ) ? aa[jj] : 0.0;
      pdown[jj]         = ( jj > 0 ) ? bb[jj] - link * down_gam[jj - 1] : bb[jj];
      down_gam[jj]      = ( jj < nrows - 1 ) ? cc[jj] / pdown[jj] : 0.0;
      down[jj]          = scaled( jj, pdown[jj], link );
   }

   // Without pivoting, all pivots should be positive like the diagonal.  If
   //  not, use the elimination down only, as US_AstfemMath::tridiag does.
   two_ways = true;
   for ( int jj = nrows - 1; jj >= 0 && two_ways; jj-- )
   {
      const double link = ( jj < nrows - 1 ) ? cc[jj] : 0.0;
      pup[jj]           = ( jj < nrows - 1 ) ? bb[jj] - link * up_gam[jj + 1] : bb[jj];
      two_ways          = usable( pup[jj] ) && usable( pdown[jj] );
      if ( !two_ways )
      {
         break;
      }
      up_gam[jj] = ( jj > 0 ) ? aa[jj] / pup[jj] : 0.0;
      up[jj]     = scaled( jj, pup[jj], link );
   }

   double growth = 1.0; // Greatest growth from a row outward
   double most   = 1.0;
   for ( int jj = 0; jj < nrows && two_ways; jj++ )
   {
      const double pivot = pdown[jj] + pup[jj] - bb[jj];
      two_ways           = usable( pivot );
      middle[jj]         = two_ways ? pdown[jj] / pivot : 0.0;
      growth             = std::max( 1.0, growth * std::abs( down_gam[jj] ) );
      most               = std::max( most, growth );
   }
   growth = 1.0;
   for ( int jj = nrows - 1; jj >= 0 && two_ways; jj-- )
   {
      growth = std::max( 1.0, growth * std::abs( up_gam[jj] ) );
      most   = std::max( most, growth );
   }
   windowed          = two_ways && most <= MAX_GROWTH;
   middle[nrows - 1] = 1.0;
}

void US_TridiagStepper::step()
{
   double*   cn = cvec.data() + PAD;
   double*   yy = yvec.data();

   // Rows [first,last) have a nonzero right hand side (or are all rows)
   const int first = windowed ? std::max( 0, low - off - 2 ) : 0;
   const int last  = windowed ? std::min( nrows, high - off ) : nrows;
   if ( first >= last )
   {
      return;
   }
   const int     mid = two_ways ? ( first + last ) / 2 : nrows - 1;

   // Eliminate from both ends to the middle
   const double* cold  = cn + off;
   const Row*    rdown = down.data();
   const Row*    rup   = up.data();
   double        ydown = 0.0;
   double        yup   = 0.0;
   int           jd    = first;
   int           ju    = last - 1;

   const auto    eliminate = [cold]( const Row& row, const int jj, const double yprev )
   { return row.s0 * cold[jj] + row.s1 * cold[jj + 1] + row.s2 * cold[jj + 2] - row.link * yprev; };

   for ( ; jd < mid && ju > mid; jd++, ju-- )
   {
      ydown  = eliminate( rdown[jd], jd, ydown );
      yup    = eliminate( rup[ju], ju, yup );
      yy[jd] = ydown;
      yy[ju] = yup;
   }
   for ( ; jd < mid; jd++ )
   {
      ydown  = eliminate( rdown[jd], jd, ydown );
      yy[jd] = ydown;
   }
   for ( ; ju > mid; ju-- )
   {
      yup    = eliminate( rup[ju], ju, yup );
      yy[ju] = yup;
   }

   // Solve the middle row, then substitute outward
   const double* gdown = down_gam.data();
   const double* gup   = up_gam.data();
   const double  cmid  = ( eliminate( rdown[mid], mid, ydown ) - gdown[mid] * yup ) * middle[mid];
   double        cdown = cmid;
   double        cup   = cmid;
   cn[mid]             = cmid;
   jd                  = mid - 1;
   ju                  = mid + 1;

   for ( ; jd >= first && ju < last; jd--, ju++ )
   {
      cdown  = yy[jd] - gdown[jd] * cdown;
      cup    = yy[ju] - gup[ju] * cup;
      cn[jd] = cdown;
      cn[ju] = cup;
   }
   for ( ; jd >= first; jd-- )
   {
      cdown  = yy[jd] - gdown[jd] * cdown;
      cn[jd] = cdown;
   }
   for ( ; ju < last; ju++ )
   {
      cup    = yy[ju] - gup[ju] * cup;
      cn[ju] = cup;
   }

   if ( !windowed )
   { // All rows are solved
      low  = 0;
      high = nrows;
      return;
   }

   // Follow the tails outside of [first,last) down to the floor, then drop
   //  end values at or below the floor
   for ( jd = first - 1; jd >= 0 && std::abs( cdown ) > cfloor; jd-- )
   {
      cdown *= -gdown[jd];
      cn[jd] = cdown;
   }
   for ( ju = last; ju < nrows && std::abs( cup ) > cfloor; ju++ )
   {
      cup *= -gup[ju];
      cn[ju] = cup;
   }
   for ( low = jd + 1; low < ju && std::abs( cn[low] ) <= cfloor; low++ )
   {
      cn[low] = 0.0;
   }
   for ( high = ju; high > low && std::abs( cn[high - 1] ) <= cfloor; high-- )
   {
      cn[high - 1] = 0.0;
   }
}

void US_TridiagStepper::set_varying( const double* const* ca1,
                                     const double* const* cb1,
                                     const double* const* ca2,
                                     const double* const* cb2 )
{
   for ( int dd = 0; dd < 3; dd++ )
   {
      for ( Diagonals* set : { &va, &dva, &vb, &dvb, &work } )
      {
         set->diag[dd].assign( nrows + 1, 0.0 );
      }

      for ( int jj = 0; jj < nrows; jj++ )
      {
         va.diag[dd][jj]  = ca1[dd][jj];
         dva.diag[dd][jj] = ca2[dd][jj] - ca1[dd][jj];
         vb.diag[dd][jj]  = -cb1[dd][jj];
         dvb.diag[dd][jj] = cb1[dd][jj] - cb2[dd][jj];
      }
   }
   inverse.assign( nrows, 0.0 );
   rvec.assign( nrows, 0.0 );

   // No elements outside of the matrix
   va.diag[0][0]          = 0.0;
   dva.diag[0][0]         = 0.0;
   va.diag[2][nrows - 1]  = 0.0;
   dva.diag[2][nrows - 1] = 0.0;
}

void US_TridiagStepper::step( double ratio )
{
   double*       cn   = cvec.data() + PAD;
   const double* cold = cn + off;
   double*       aa   = work.diag[0].data();
   double*       bb   = work.diag[1].data();
   double*       cc   = work.diag[2].data();
   double*       rr   = rvec.data();
   double*       inv  = inverse.data();
   double*       yy   = yvec.data();

   // This step solves all rows
   low  = 0;
   high = nrows;

   // Matrix A and the right hand side of this step
   for ( int dd = 0; dd < 3; dd++ )
   {
      const double* v0  = va.diag[dd].data();
      const double* dv  = dva.diag[dd].data();
      double*       out = work.diag[dd].data();
      for ( int jj = 0; jj < nrows; jj++ )
      {
         out[jj] = v0[jj] + ratio * dv[jj];
      }
   }

   const double* p0 = vb.diag[0].data();
   const double* p1 = vb.diag[1].data();
   const double* p2 = vb.diag[2].data();
   const double* d0 = dvb.diag[0].data();
   const double* d1 = dvb.diag[1].data();
   const double* d2 = dvb.diag[2].data();
   for ( int jj = 0; jj < nrows; jj++ )
   {
      rr[jj] = ( p0[jj] + ratio * d0[jj] ) * cold[jj] + ( p1[jj] + ratio * d1[jj] ) * cold[jj + 1] +
               ( p2[jj] + ratio * d2[jj] ) * cold[jj + 2];
   }

   // Eliminate from both ends to the middle:  inv is the inverse pivot, yy the
   //  right hand side before it is divided by the pivot
   const int  mid   = nrows / 2;
   int        jd    = 0;
   int        ju    = nrows - 1;
   double     idown = 0.0;
   double     iup   = 0.0;
   double     ydown = 0.0;
   double     yup   = 0.0;
   bool       safe  = true; // All pivots are usable

   const auto eliminate_down = [&]()
   {
      const double link  = aa[jd] * idown;
      const double coup  = ( jd > 0 ) ? cc[jd - 1] : 0.0;
      ydown              = rr[jd] - link * ydown;
      const double pivot = bb[jd] - link * coup;
      safe               = safe && usable( pivot );
      idown              = 1.0 / pivot;
      yy[jd]             = ydown;
      inv[jd]            = idown;
      jd++;
   };
   const auto eliminate_up = [&]()
   {
      const double link  = cc[ju] * iup;
      const double coup  = aa[ju + 1];
      yup                = rr[ju] - link * yup;
      const double pivot = bb[ju] - link * coup;
      safe               = safe && usable( pivot );
      iup                = 1.0 / pivot;
      yy[ju]             = yup;
      inv[ju]            = iup;
      ju--;
   };

   while ( jd < mid && ju > mid )
   {
      eliminate_down();
      eliminate_up();
   }
   while ( jd < mid )
   {
      eliminate_down();
   }
   while ( ju > mid )
   {
      eliminate_up();
   }

   const double ldown = aa[mid] * idown;
   const double lup   = cc[mid] * iup;
   const double pivot = bb[mid] - ldown * cc[mid - 1] - lup * aa[mid + 1];

   if ( !safe || !usable( pivot ) )
   { // Not safe from both ends:  eliminate down only
      US_AstfemMath::tridiag( aa, bb, cc, rr, yy, nrows );
      std::copy( yy, yy + nrows, cn );
      return;
   }

   double cdown = ( rr[mid] - ldown * ydown - lup * yup ) / pivot;
   double cup   = cdown;
   cn[mid]      = cdown;
   jd           = mid - 1;
   ju           = mid + 1;

   for ( ; jd >= 0 && ju < nrows; jd--, ju++ )
   {
      cdown  = yy[jd] * inv[jd] - ( cc[jd] * inv[jd] ) * cdown;
      cup    = yy[ju] * inv[ju] - ( aa[ju] * inv[ju] ) * cup;
      cn[jd] = cdown;
      cn[ju] = cup;
   }
   for ( ; jd >= 0; jd-- )
   {
      cdown  = yy[jd] * inv[jd] - ( cc[jd] * inv[jd] ) * cdown;
      cn[jd] = cdown;
   }
   for ( ; ju < nrows; ju++ )
   {
      cup    = yy[ju] * inv[ju] - ( aa[ju] * inv[ju] ) * cup;
      cn[ju] = cup;
   }
}
