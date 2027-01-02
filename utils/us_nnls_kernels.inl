//! \file us_nnls_kernels.inl
//! \brief Unified SIMD kernels for US_Nnls, instantiated per backend.
//!
//! Included multiple times by us_nnls.cpp with US_NNLS_BACKEND_NS,
//! US_NNLS_BACKEND_ATTR, and US_NNLS_BACKEND_T defined.  Each function carries
//! US_NNLS_BACKEND_ATTR directly so single-entry ISA isolation and a single
//! B::zeroupper() on exit are preserved.
#if !defined( US_NNLS_BACKEND_NS ) || !defined( US_NNLS_BACKEND_ATTR ) || !defined( US_NNLS_BACKEND_T )
#error                                                                                                                             \
   "us_nnls_kernels.inl must be included by us_nnls.cpp with US_NNLS_BACKEND_NS, US_NNLS_BACKEND_ATTR, and US_NNLS_BACKEND_T defined"
#endif

namespace US_NNLS_BACKEND_NS
{
using B                       = US_NNLS_BACKEND_T;
static constexpr int        L = B::lanes;

US_NNLS_BACKEND_ATTR double max_abs_dd( const double* US_NNLS_RESTRICT v, int m )
{
   const int             whole = m - ( m % L );
   typename B::vec       mxv   = B::zero();
   typename B::nan_state nan_s = B::nan_init();

   for ( int kk = 0; kk < whole; kk += L )
   {
      mxv = B::abs_nan_max( B::load( v + kk ), mxv, nan_s );
   }

   bool   is_nan = B::has_nan( nan_s );
   double mx     = B::hmax( mxv );
   B::zeroupper();

   for ( int kk = whole; kk < m; kk++ )
   {
      const double a = std::fabs( v[kk] );
      if ( std::isnan( a ) )
      {
         is_nan = true;
      }
      else if ( a > mx )
      {
         mx = a;
      }
   }
   return is_nan ? std::numeric_limits<double>::quiet_NaN() : mx;
}

US_NNLS_BACKEND_ATTR double sumsq_dd( const double* US_NNLS_RESTRICT v, int m )
{
   const int block     = nnls_block_of<double>();
   double    total_sum = 0.0;

   for ( int row = 0; row < m; row += block )
   {
      const int       len   = std::min( block, m - row );
      const int       whole = len - ( len % L );
      const double*   vp    = v + row;
      typename B::vec s0    = B::zero();

      for ( int kk = 0; kk < whole; kk += L )
      {
         const typename B::vec vv = B::load( vp + kk );
         s0                       = B::fmadd( vv, vv, s0 );
      }

      double blk_sum = B::hsum( s0 );

      for ( int kk = whole; kk < len; kk++ )
      {
         blk_sum = blk_sum + vp[kk] * vp[kk];
      }
      total_sum = total_sum + blk_sum;
   }
   B::zeroupper();
   return total_sum;
}

US_NNLS_BACKEND_ATTR void copy_fd( const float* US_NNLS_RESTRICT src, double* US_NNLS_RESTRICT dst, int m )
{
   const int whole = m - ( m % L );
   for ( int kk = 0; kk < whole; kk += L )
   {
      B::store( dst + kk, B::load( src + kk ) );
   }
   B::zeroupper();
   for ( int kk = whole; kk < m; kk++ )
   {
      dst[kk] = static_cast<double>( src[kk] );
   }
}

US_NNLS_BACKEND_ATTR void scale_mul_dd( double* US_NNLS_RESTRICT v, int m, double inv )
{
   const int             whole = m - ( m % L );
   const typename B::vec iv    = B::set1( inv );

   for ( int kk = 0; kk < whole; kk += L )
   {
      B::store( v + kk, B::mul( B::load( v + kk ), iv ) );
   }
   B::zeroupper();

   for ( int kk = whole; kk < m; kk++ )
   {
      v[kk] = v[kk] * inv;
   }
}

US_NNLS_BACKEND_ATTR double dot_dd( const double* US_NNLS_RESTRICT a, const double* US_NNLS_RESTRICT b, int m )
{
   const int       whole = m - ( m % L );
   typename B::vec s0    = B::zero();

   for ( int kk = 0; kk < whole; kk += L )
   {
      s0 = B::fmadd( B::load( a + kk ), B::load( b + kk ), s0 );
   }

   double sum = B::hsum( s0 );
   B::zeroupper();

   for ( int kk = whole; kk < m; kk++ )
   {
      sum += a[kk] * b[kk];
   }
   return sum;
}

US_NNLS_BACKEND_ATTR void dot4_dd( const double* US_NNLS_RESTRICT q0,
                                   const double* US_NNLS_RESTRICT q1,
                                   const double* US_NNLS_RESTRICT q2,
                                   const double* US_NNLS_RESTRICT q3,
                                   const double* US_NNLS_RESTRICT v,
                                   int                            m,
                                   double* US_NNLS_RESTRICT       out )
{
   const int       whole = m - ( m % L );
   typename B::vec s0    = B::zero();
   typename B::vec s1    = B::zero();
   typename B::vec s2    = B::zero();
   typename B::vec s3    = B::zero();

   for ( int kk = 0; kk < whole; kk += L )
   {
      const typename B::vec vv = B::load( v + kk );
      s0                       = B::fmadd( B::load( q0 + kk ), vv, s0 );
      s1                       = B::fmadd( B::load( q1 + kk ), vv, s1 );
      s2                       = B::fmadd( B::load( q2 + kk ), vv, s2 );
      s3                       = B::fmadd( B::load( q3 + kk ), vv, s3 );
   }

   const double d0 = B::hsum( s0 );
   const double d1 = B::hsum( s1 );
   const double d2 = B::hsum( s2 );
   const double d3 = B::hsum( s3 );
   B::zeroupper();

   out[0] = d0;
   out[1] = d1;
   out[2] = d2;
   out[3] = d3;

   for ( int kk = whole; kk < m; kk++ )
   {
      const double vv = v[kk];
      out[0] += q0[kk] * vv;
      out[1] += q1[kk] * vv;
      out[2] += q2[kk] * vv;
      out[3] += q3[kk] * vv;
   }
}

US_NNLS_BACKEND_ATTR void axpy_dd( double* US_NNLS_RESTRICT y, double alpha, const double* US_NNLS_RESTRICT x, int m )
{
   const int             whole = m - ( m % L );
   const typename B::vec av    = B::set1( alpha );

   for ( int kk = 0; kk < whole; kk += L )
   {
      B::store( y + kk, B::fmadd( av, B::load( x + kk ), B::load( y + kk ) ) );
   }
   B::zeroupper();

   for ( int kk = whole; kk < m; kk++ )
   {
      y[kk] = y[kk] + alpha * x[kk];
   }
}

US_NNLS_BACKEND_ATTR void axpy4_dd( double* US_NNLS_RESTRICT       y,
                                    double                         a0,
                                    const double* US_NNLS_RESTRICT x0,
                                    double                         a1,
                                    const double* US_NNLS_RESTRICT x1,
                                    double                         a2,
                                    const double* US_NNLS_RESTRICT x2,
                                    double                         a3,
                                    const double* US_NNLS_RESTRICT x3,
                                    int                            m )
{
   const int             whole = m - ( m % L );
   const typename B::vec s0    = B::set1( a0 );
   const typename B::vec s1    = B::set1( a1 );
   const typename B::vec s2    = B::set1( a2 );
   const typename B::vec s3    = B::set1( a3 );

   for ( int kk = 0; kk < whole; kk += L )
   {
      typename B::vec yv = B::load( y + kk );
      yv                 = B::fmadd( s0, B::load( x0 + kk ), yv );
      yv                 = B::fmadd( s1, B::load( x1 + kk ), yv );
      yv                 = B::fmadd( s2, B::load( x2 + kk ), yv );
      yv                 = B::fmadd( s3, B::load( x3 + kk ), yv );
      B::store( y + kk, yv );
   }
   B::zeroupper();

   for ( int kk = whole; kk < m; kk++ )
   {
      double yv = y[kk];
      yv        = yv + a0 * x0[kk];
      yv        = yv + a1 * x1[kk];
      yv        = yv + a2 * x2[kk];
      yv        = yv + a3 * x3[kk];
      y[kk]     = yv;
   }
}

US_NNLS_BACKEND_ATTR void rot_cols_dd( double* US_NNLS_RESTRICT q0, double* US_NNLS_RESTRICT q1, int m, double cc, double ss )
{
   const int             whole = m - ( m % L );
   const typename B::vec ccv   = B::set1( cc );
   const typename B::vec ssv   = B::set1( ss );
   const typename B::vec nssv  = B::set1( -ss );

   for ( int kk = 0; kk < whole; kk += L )
   {
      const typename B::vec x0 = B::load( q0 + kk );
      const typename B::vec x1 = B::load( q1 + kk );
      B::store( q0 + kk, B::fmadd( ssv, x1, B::mul( ccv, x0 ) ) );
      B::store( q1 + kk, B::fmadd( ccv, x1, B::mul( nssv, x0 ) ) );
   }
   B::zeroupper();

   for ( int kk = whole; kk < m; kk++ )
   {
      const double x0 = q0[kk];
      const double x1 = q1[kk];
      q0[kk]          = cc * x0 + ss * x1;
      q1[kk]          = ( -ss ) * x0 + cc * x1;
   }
}

template <typename ScalarT, typename ColSource>
US_NNLS_BACKEND_ATTR void compute_dual( const ColSource&         a,
                                        int                      m_data,
                                        const int*               index,
                                        int                      iz1,
                                        int                      iz2,
                                        const double*            r,
                                        double*                  w,
                                        const std::atomic<bool>* abort_flag )
{
   const int block     = nnls_block_of<ScalarT>();
   const int slab_rows = nnls_dual_slab_rows();

   for ( int slab = 0; slab < m_data; slab += slab_rows )
   {
      if ( abort_flag != nullptr && abort_flag->load( std::memory_order_relaxed ) )
      {
         B::zeroupper();
         return;
      }
      const int slab_end = std::min( m_data, slab + slab_rows );
      for ( int g = iz1; g <= iz2; g += nnls_dual_col_group )
      {
         const int g_end = std::min( iz2, g + nnls_dual_col_group - 1 );
         for ( int row = slab; row < slab_end; row += block )
         {
            const int     len   = std::min( block, m_data - row );
            const int     whole = len - ( len % L );
            const double* rp    = r + row;
            int           iz    = g;

            for ( ; iz + 3 <= g_end; iz += 4 )
            {
               const int      j0 = index[iz];
               const int      j1 = index[iz + 1];
               const int      j2 = index[iz + 2];
               const int      j3 = index[iz + 3];

               const ScalarT* a0 = a.data_ptr( j0 ) + row;
               const ScalarT* a1 = a.data_ptr( j1 ) + row;
               const ScalarT* a2 = a.data_ptr( j2 ) + row;
               const ScalarT* a3 = a.data_ptr( j3 ) + row;

               if ( iz + 7 <= g_end )
               {
                  B::prefetch( a.data_ptr( index[iz + 4] ) + row );
                  B::prefetch( a.data_ptr( index[iz + 5] ) + row );
                  B::prefetch( a.data_ptr( index[iz + 6] ) + row );
                  B::prefetch( a.data_ptr( index[iz + 7] ) + row );
               }

               typename B::vec s0 = B::zero();
               typename B::vec s1 = B::zero();
               typename B::vec s2 = B::zero();
               typename B::vec s3 = B::zero();

               for ( int kk = 0; kk < whole; kk += L )
               {
                  const typename B::vec rv = B::load( rp + kk );
                  s0                       = B::fmadd( B::load( a0 + kk ), rv, s0 );
                  s1                       = B::fmadd( B::load( a1 + kk ), rv, s1 );
                  s2                       = B::fmadd( B::load( a2 + kk ), rv, s2 );
                  s3                       = B::fmadd( B::load( a3 + kk ), rv, s3 );
               }

               double t0 = B::hsum( s0 );
               double t1 = B::hsum( s1 );
               double t2 = B::hsum( s2 );
               double t3 = B::hsum( s3 );

               for ( int kk = whole; kk < len; kk++ )
               {
                  const double rv = rp[kk];
                  t0 += static_cast<double>( a0[kk] ) * rv;
                  t1 += static_cast<double>( a1[kk] ) * rv;
                  t2 += static_cast<double>( a2[kk] ) * rv;
                  t3 += static_cast<double>( a3[kk] ) * rv;
               }

               w[j0] += t0;
               w[j1] += t1;
               w[j2] += t2;
               w[j3] += t3;
            }

            for ( ; iz <= g_end; iz++ )
            {
               const int       j  = index[iz];
               const ScalarT*  a0 = a.data_ptr( j ) + row;
               typename B::vec s0 = B::zero();

               for ( int kk = 0; kk < whole; kk += L )
               {
                  s0 = B::fmadd( B::load( a0 + kk ), B::load( rp + kk ), s0 );
               }

               double t0 = B::hsum( s0 );
               for ( int kk = whole; kk < len; kk++ )
               {
                  t0 += static_cast<double>( a0[kk] ) * rp[kk];
               }
               w[j] += t0;
            }
         }
      }
   }
   B::zeroupper();
}
} // namespace US_NNLS_BACKEND_NS
