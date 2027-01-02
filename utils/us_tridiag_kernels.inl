//! \file us_tridiag_kernels.inl
//! \brief Panel kernels of US_TridiagStepper, instantiated per backend.
//!
//! Included by us_tridiag_stepper.cpp once per backend, with
//! US_TRIDIAG_BACKEND_NS, US_TRIDIAG_BACKEND_ATTR, US_TRIDIAG_BACKEND_INLINE
//! and US_TRIDIAG_BACKEND_T defined.  Lane l of vector h belongs to panel
//! 4 h + l.  The order of the operations is part of the result:  all backends
//! run this one text.
//!
//! cold points to the old concentrations, shifted by the offset of B, and cn
//! to the new ones.  These overlap, so all of cold is read before cn is
//! written.
#if !defined( US_TRIDIAG_BACKEND_NS ) || !defined( US_TRIDIAG_BACKEND_ATTR ) || !defined( US_TRIDIAG_BACKEND_INLINE ) ||           \
   !defined( US_TRIDIAG_BACKEND_T )
#error "us_tridiag_kernels.inl is for us_tridiag_stepper.cpp"
#endif

namespace
{
namespace US_TRIDIAG_BACKEND_NS
{
using B   = US_TRIDIAG_BACKEND_T;
using vec = B::vec;

// Rows [row,row+4) of the panels:  out[h][i] holds row row+i
US_TRIDIAG_BACKEND_INLINE void load_rows( const double* cold, int length, int row, vec* out0, vec* out1 )
{
   const double* first  = cold + row;
   const size_t  stride = static_cast<size_t>( length ) + 1;
   for ( int ll = 0; ll < 4; ll++ )
   {
      out0[ll] = B::load( first + ll * stride );
      out1[ll] = B::load( first + ( ll + 4 ) * stride );
   }
   B::transpose( out0[0], out0[1], out0[2], out0[3] );
   B::transpose( out1[0], out1[1], out1[2], out1[3] );
}

// Separator values, then the remaining rows of the last panel, then the
//  panels from their last row to the first:  C[k] = y[k] - f[k] uL - g[k] C[k+1]
US_TRIDIAG_BACKEND_INLINE void substitute( int           length,
                                           int           rest,
                                           const double* yred,
                                           const double* gred,
                                           const double* ytail,
                                           const double* gtail,
                                           const double* ftail,
                                           const double* y,
                                           const double* g,
                                           const double* f,
                                           double*       cn )
{
   const size_t stride = static_cast<size_t>( length ) + 1;
   double       left[PANELS];  // Separator before each panel
   double       right[PANELS]; // Value after the last row of each panel

   double       value = yred[SEPARATORS - 1];
   for ( int pp = SEPARATORS - 1; pp >= 0; pp-- )
   {
      if ( pp < SEPARATORS - 1 )
      {
         value = yred[pp] - gred[pp] * value;
      }
      cn[pp * stride + length] = value;
      right[pp]                = value;
      left[pp + 1]             = value;
   }
   left[0] = 0.0;

   double below = 0.0;
   for ( int tt = rest - 1; tt >= 0; tt-- )
   {
      below                                 = ( ytail[tt] - ftail[tt] * left[SEPARATORS] ) - gtail[tt] * below;
      cn[SEPARATORS * stride + length + tt] = below;
   }
   right[SEPARATORS] = below;

   // Not loaded from the arrays:  a load right after the stores of single
   //  values stalls
   const vec left0 = B::set( left[0], left[1], left[2], left[3] );
   const vec left1 = B::set( left[4], left[5], left[6], left[7] );
   vec       x0    = B::set( right[0], right[1], right[2], right[3] );
   vec       x1    = B::set( right[4], right[5], right[6], right[7] );

   int       kk = length - 1;
   for ( ; kk >= ( length & ~3 ); kk-- )
   {
      const size_t at = static_cast<size_t>( kk ) * PANELS;
      x0              = B::sub( B::sub( B::load( y + at ), B::mul( B::load( f + at ), left0 ) ), B::mul( B::load( g + at ), x0 ) );
      x1 = B::sub( B::sub( B::load( y + at + 4 ), B::mul( B::load( f + at + 4 ), left1 ) ), B::mul( B::load( g + at + 4 ), x1 ) );
      double out[PANELS];
      B::store( out, x0 );
      B::store( out + 4, x1 );
      for ( int pp = 0; pp < PANELS; pp++ )
      {
         cn[pp * stride + kk] = out[pp];
      }
   }
   // Four rows at a time, turned back into consecutive values of each panel
   for ( int row = kk - 3; row >= 0; row -= 4 )
   {
      vec out0[4];
      vec out1[4];
      for ( int ii = 3; ii >= 0; ii-- )
      {
         const size_t at = static_cast<size_t>( row + ii ) * PANELS;
         x0 = B::sub( B::sub( B::load( y + at ), B::mul( B::load( f + at ), left0 ) ), B::mul( B::load( g + at ), x0 ) );
         x1 =
            B::sub( B::sub( B::load( y + at + 4 ), B::mul( B::load( f + at + 4 ), left1 ) ), B::mul( B::load( g + at + 4 ), x1 ) );
         out0[ii] = x0;
         out1[ii] = x1;
      }
      B::transpose( out0[0], out0[1], out0[2], out0[3] );
      B::transpose( out1[0], out1[1], out1[2], out1[3] );
      for ( int ll = 0; ll < 4; ll++ )
      {
         B::store( cn + ll * stride + row, out0[ll] );
         B::store( cn + ( ll + 4 ) * stride + row, out1[ll] );
      }
   }
}

// The elimination of a constant step:  its last y, and the sums of M y
struct Forward
{
      vec y0;
      vec y1;
      vec z0;
      vec z1;
};

// Rows [row,row+count) of the panels, at most 4;  c0 and c1 hold the old values
//  from row on, and are moved on to the next 4 rows
US_TRIDIAG_BACKEND_INLINE void forward_rows( Forward&      h,
                                             const double* fac,
                                             size_t        packed,
                                             int           row,
                                             int           count,
                                             vec*          c0,
                                             vec*          c1,
                                             double*       y )
{
   const double* s0   = fac;
   const double* s1   = s0 + packed;
   const double* s2   = s1 + packed;
   const double* link = s2 + packed;
   const double* mm   = link + packed;

   // The right hand sides do not depend on each other, the elimination does
   vec           r0[4];
   vec           r1[4];
   for ( int ii = 0; ii < count; ii++ )
   {
      const size_t at = static_cast<size_t>( row + ii ) * PANELS;
      r0[ii]          = B::add( B::add( B::mul( B::load( s0 + at ), c0[ii] ), B::mul( B::load( s1 + at ), c0[ii + 1] ) ),
                       B::mul( B::load( s2 + at ), c0[ii + 2] ) );
      r1[ii]          = B::add( B::add( B::mul( B::load( s0 + at + 4 ), c1[ii] ), B::mul( B::load( s1 + at + 4 ), c1[ii + 1] ) ),
                       B::mul( B::load( s2 + at + 4 ), c1[ii + 2] ) );
   }
   for ( int ii = 0; ii < count; ii++ )
   {
      const size_t at = static_cast<size_t>( row + ii ) * PANELS;
      h.y0            = B::sub( r0[ii], B::mul( B::load( link + at ), h.y0 ) );
      h.y1            = B::sub( r1[ii], B::mul( B::load( link + at + 4 ), h.y1 ) );
      B::store( y + at, h.y0 );
      B::store( y + at + 4, h.y1 );
      h.z0 = B::add( h.z0, B::mul( B::load( mm + at ), h.y0 ) );
      h.z1 = B::add( h.z1, B::mul( B::load( mm + at + 4 ), h.y1 ) );
   }
   for ( int ii = 0; ii < 4; ii++ )
   {
      c0[ii] = c0[ii + 4];
      c1[ii] = c1[ii + 4];
   }
}

// One step with constant matrices, factored by factor_panels()
US_TRIDIAG_BACKEND_ATTR void solve_constant( int           length,
                                             int           rest,
                                             const double* fac,
                                             const double* tail,
                                             const double* sep,
                                             double*       y,
                                             const double* cold,
                                             double*       cn )
{
   const size_t  packed = static_cast<size_t>( PANELS ) * length;
   const size_t  stride = static_cast<size_t>( length ) + 1;
   const double* mm     = fac + 4 * packed; // After s0, s1, s2 and link
   const double* gg     = mm + packed;
   const double* ff     = gg + packed;

   const vec     zero = B::set1( 0.0 );
   Forward       h    = { zero, zero, zero, zero };

   vec           c0[8]; // Old values of the rows [row,row+8)
   vec           c1[8];
   load_rows( cold, length, 0, c0, c1 );

   int row = 0;
   for ( ; row + 4 <= length; row += 4 )
   {
      load_rows( cold, length, row + 4, c0 + 4, c1 + 4 );
      forward_rows( h, fac, packed, row, 4, c0, c1, y );
   }
   if ( row < length )
   {
      load_rows( cold, length, row + 4, c0 + 4, c1 + 4 );
      forward_rows( h, fac, packed, row, length - row, c0, c1, y );
   }

   double ylast[PANELS];
   double zsum[PANELS];
   B::store( ylast, h.y0 );
   B::store( ylast + 4, h.y1 );
   B::store( zsum, h.z0 );
   B::store( zsum + 4, h.z1 );

   double ytail[SEPARATORS];
   double gtail[SEPARATORS];
   double ftail[SEPARATORS];
   for ( int tt = 0; tt < rest; tt++ )
   {
      const double* row   = tail + static_cast<size_t>( tt ) * 7;
      const size_t  jj    = SEPARATORS * stride + length + tt;
      const double  value = row[0] * cold[jj] + row[1] * cold[jj + 1] + row[2] * cold[jj + 2] - row[3] * ylast[SEPARATORS];
      ylast[SEPARATORS]   = value;
      ytail[tt]           = value;
      zsum[SEPARATORS] += row[4] * value;
      gtail[tt] = row[5];
      ftail[tt] = row[6];
   }

   double yred[SEPARATORS];
   double gred[SEPARATORS];
   double previous = 0.0;
   for ( int pp = 0; pp < SEPARATORS; pp++ )
   {
      const double* row = sep + static_cast<size_t>( pp ) * 8;
      const size_t  jj  = pp * stride + length;
      const double  rhs =
         row[2] * cold[jj] + row[3] * cold[jj + 1] + row[4] * cold[jj + 2] - row[0] * ylast[pp] - row[1] * zsum[pp + 1];
      previous = rhs * row[5] - row[6] * previous;
      yred[pp] = previous;
      gred[pp] = row[7];
   }

   substitute( length, rest, yred, gred, ytail, gtail, ftail, y, gg, ff, cn );
   B::zeroupper();
}

// The state of one half (four panels) of the elimination of a varying step
struct Half
{
      vec     g;     // c / pivot of the row before
      vec     f;     // Spike
      vec     y;     // Eliminated right hand side
      vec     m;     // M
      vec     z;     // Sum of M y
      vec     v;     // Sum of M f
      vec     ggrow; // Greatest growth of the g and a / pivot products
      vec     lgrow;
      B::mask ok;
};

US_TRIDIAG_BACKEND_INLINE void eliminate( Half& h, const double* pack, const vec& ratio, const vec* cc, bool check )
{
   const vec one   = B::set1( 1.0 );
   const vec most  = B::set1( MAX_SPIKE );
   const vec least = B::set1( NO_SPIKE );

   // Matrices of this step:  every diagonal is followed by its change, 8 apart
   const vec aa  = B::add( B::load( pack ), B::mul( ratio, B::load( pack + 8 ) ) );
   const vec bb  = B::add( B::load( pack + 16 ), B::mul( ratio, B::load( pack + 24 ) ) );
   const vec cup = B::add( B::load( pack + 32 ), B::mul( ratio, B::load( pack + 40 ) ) );
   const vec b0  = B::add( B::load( pack + 48 ), B::mul( ratio, B::load( pack + 56 ) ) );
   const vec b1  = B::add( B::load( pack + 64 ), B::mul( ratio, B::load( pack + 72 ) ) );
   const vec b2  = B::add( B::load( pack + 80 ), B::mul( ratio, B::load( pack + 88 ) ) );
   const vec rhs = B::add( B::add( B::mul( b0, cc[0] ), B::mul( b1, cc[1] ) ), B::mul( b2, cc[2] ) );

   const vec product = B::mul( aa, h.g );
   const vec pivot   = B::sub( bb, product );
   const vec inv   = B::div( one, pivot );
   const vec lnk   = B::mul( aa, inv );
   h.g             = B::mul( cup, inv );
   h.f             = B::from( least, B::mul( B::neg( lnk ), h.f ) );
   h.y             = B::mul( B::sub( rhs, B::mul( aa, h.y ) ), inv );

   // A usable pivot and little growth.  All comparisons are false for NaN.  The
   //  products M and f are runs of g and a / pivot, so they are bounded too.
   const vec gnext = B::mul( h.ggrow, B::abs( h.g ) );
   const vec lnext = B::mul( h.lgrow, B::abs( lnk ) );
   h.ok            = B::both( h.ok, B::le( B::set1( std::numeric_limits<double>::min() ), pivot ) );
   h.ok            = B::both( h.ok, B::le( pivot, B::set1( std::numeric_limits<double>::max() ) ) );
   h.ok            = B::both( h.ok, B::both( B::le( gnext, most ), B::le( lnext, most ) ) );
   if ( check )
   { // Little subtracted from the diagonal.  Only for matrices that need it.
      h.ok = B::both( h.ok, B::le( B::abs( product ), B::mul( B::set1( MAX_PIVOT_GROWTH ), B::abs( bb ) ) ) );
   }
   h.ggrow         = B::max( gnext, one );
   h.lgrow         = B::max( lnext, one );

   h.z = B::add( h.z, B::mul( h.m, h.y ) );
   h.v = B::add( h.v, B::mul( h.m, h.f ) );
   h.m = B::from( least, B::mul( B::neg( h.m ), h.g ) );
}

// eliminate() for rows [row,row+count) of the panels, at most 4, as forward_rows()
US_TRIDIAG_BACKEND_INLINE void eliminate_rows( Half&         h0,
                                               Half&         h1,
                                               const double* pack,
                                               const vec&    ratio,
                                               int           row,
                                               int           count,
                                               vec*          c0,
                                               vec*          c1,
                                               double*       y,
                                               double*       g,
                                               double*       f,
                                               bool          check )
{
   for ( int ii = 0; ii < count; ii++ )
   {
      const size_t  at   = static_cast<size_t>( row + ii ) * PANELS;
      const double* from = pack + static_cast<size_t>( row + ii ) * PACKED_ROW;
      eliminate( h0, from, ratio, c0 + ii, check );
      eliminate( h1, from + 4, ratio, c1 + ii, check );
      B::store( y + at, h0.y );
      B::store( y + at + 4, h1.y );
      B::store( g + at, h0.g );
      B::store( g + at + 4, h1.g );
      B::store( f + at, h0.f );
      B::store( f + at + 4, h1.f );
   }
   for ( int ii = 0; ii < 4; ii++ )
   {
      c0[ii] = c0[ii + 4];
      c1[ii] = c1[ii + 4];
   }
}

// Value of diagonal dd (0 to 2 for A, 3 to 5 for -B) of row jj in this step
US_TRIDIAG_BACKEND_INLINE double element( const double* const* coef, double ratio, int dd, size_t jj )
{
   return coef[2 * dd][jj] + ratio * coef[2 * dd + 1][jj];
}

US_TRIDIAG_BACKEND_INLINE double right_side( const double* const* coef, double ratio, const double* cold, size_t jj )
{
   return element( coef, ratio, 3, jj ) * cold[jj] + element( coef, ratio, 4, jj ) * cold[jj + 1] +
          element( coef, ratio, 5, jj ) * cold[jj + 2];
}

// One step with matrices that vary with a ratio.  As factor_panels(), but for
//  one step.  Returns false, with cn unchanged, if it is not safe.
US_TRIDIAG_BACKEND_ATTR bool solve_varying( int                  length,
                                            int                  rest,
                                            const double*        pack,
                                            const double* const* coef,
                                            double*              work,
                                            double               ratio,
                                            const double*        cold,
                                            double*              cn,
                                            bool                 check )
{
   const size_t packed = static_cast<size_t>( PANELS ) * length;
   const size_t stride = static_cast<size_t>( length ) + 1;
   double*      y      = work;
   double*      g      = y + packed;
   double*      f      = g + packed;
   const vec    rat    = B::set1( ratio );
   const vec    zero   = B::set1( 0.0 );
   const vec    one    = B::set1( 1.0 );

   Half         h0 = { zero, B::set1( -1.0 ), zero, one, zero, zero, one, one, B::le( zero, one ) };
   Half         h1 = h0;

   vec          c0[8];
   vec          c1[8];
   load_rows( cold, length, 0, c0, c1 );

   int row = 0;
   for ( ; row + 4 <= length; row += 4 )
   {
      load_rows( cold, length, row + 4, c0 + 4, c1 + 4 );
      eliminate_rows( h0, h1, pack, rat, row, 4, c0, c1, y, g, f, check );
   }
   if ( row < length )
   {
      load_rows( cold, length, row + 4, c0 + 4, c1 + 4 );
      eliminate_rows( h0, h1, pack, rat, row, length - row, c0, c1, y, g, f, check );
   }

   const bool usable_panels = B::all( B::both( h0.ok, h1.ok ) );
   double     ylast[PANELS], glast[PANELS], flast[PANELS], zsum[PANELS], vsum[PANELS], mlast[PANELS];
   double     ggrow[PANELS], lgrow[PANELS];
   B::store( ylast, h0.y );
   B::store( ylast + 4, h1.y );
   B::store( glast, h0.g );
   B::store( glast + 4, h1.g );
   B::store( flast, h0.f );
   B::store( flast + 4, h1.f );
   B::store( zsum, h0.z );
   B::store( zsum + 4, h1.z );
   B::store( vsum, h0.v );
   B::store( vsum + 4, h1.v );
   B::store( mlast, h0.m );
   B::store( mlast + 4, h1.m );
   B::store( ggrow, h0.ggrow );
   B::store( ggrow + 4, h1.ggrow );
   B::store( lgrow, h0.lgrow );
   B::store( lgrow + 4, h1.lgrow );
   B::zeroupper();
   if ( !usable_panels )
   {
      return false;
   }

   double ytail[SEPARATORS];
   double gtail[SEPARATORS];
   double ftail[SEPARATORS];
   for ( int tt = 0; tt < rest; tt++ )
   {
      const size_t jj    = SEPARATORS * stride + length + tt;
      const double aa    = element( coef, ratio, 0, jj );
      const double diag    = element( coef, ratio, 1, jj );
      const double product = aa * glast[SEPARATORS];
      const double pivot   = diag - product;
      if ( !usable( pivot ) || !subtracts_little( product, diag ) )
      {
         return false;
      }
      const double inv = 1.0 / pivot;
      const double lnk = aa * inv;
      const double gam = element( coef, ratio, 2, jj ) * inv;
      const double fv  = spike_or_zero( -lnk * flast[SEPARATORS] );
      const double yv  = ( right_side( coef, ratio, cold, jj ) - aa * ylast[SEPARATORS] ) * inv;
      if ( !grows_little( ggrow[SEPARATORS], gam ) || !grows_little( lgrow[SEPARATORS], lnk ) )
      {
         return false;
      }
      glast[SEPARATORS] = gtail[tt] = gam;
      flast[SEPARATORS] = ftail[tt] = fv;
      ylast[SEPARATORS] = ytail[tt] = yv;
      zsum[SEPARATORS] += mlast[SEPARATORS] * yv;
      vsum[SEPARATORS] += mlast[SEPARATORS] * fv;
      mlast[SEPARATORS] = spike_or_zero( -mlast[SEPARATORS] * gam );
   }

   double yred[SEPARATORS];
   double gred[SEPARATORS];
   double gam      = 0.0;
   double previous = 0.0;
   double grow0    = 1.0;
   double grow1    = 1.0;
   for ( int pp = 0; pp < SEPARATORS; pp++ )
   {
      const size_t jj    = pp * stride + length;
      const double aa    = element( coef, ratio, 0, jj );
      const double cup   = element( coef, ratio, 2, jj );
      const double lower = ( pp > 0 ) ? -aa * flast[pp] : 0.0;
      const double main        = element( coef, ratio, 1, jj );
      const double from_before = aa * glast[pp];
      const double from_after  = cup * vsum[pp + 1];
      const double from_sep    = lower * gam;
      const double diag        = main - from_before - from_after;
      const double upper       = ( pp < SEPARATORS - 1 ) ? cup * mlast[pp + 1] : 0.0;
      const double rhs         = right_side( coef, ratio, cold, jj ) - aa * ylast[pp] - cup * zsum[pp + 1];
      const double pivot       = diag - from_sep;
      const double subtracted  = std::abs( from_before ) + std::abs( from_after ) + std::abs( from_sep );
      if ( !usable( pivot ) || !subtracts_little( subtracted, main ) )
      {
         return false;
      }
      const double inv = 1.0 / pivot;
      gam              = upper * inv;
      if ( !grows_little( grow0, gam ) || !grows_little( grow1, lower * inv ) )
      {
         return false;
      }
      previous = ( rhs - lower * previous ) * inv;
      yred[pp] = previous;
      gred[pp] = gam;
   }

   substitute( length, rest, yred, gred, ytail, gtail, ftail, y, g, f, cn );
   B::zeroupper();
   return true;
}
} // namespace US_TRIDIAG_BACKEND_NS
} // namespace
