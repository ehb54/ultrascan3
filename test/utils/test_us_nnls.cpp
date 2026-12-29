//! \file test_us_nnls.cpp
//! \brief Focused unit tests for the Lazy-QR Lawson-Hanson US_Nnls solver.
#include "us_math2.h"
#include "us_nnls.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <random>
#include <thread>
#include <vector>

namespace
{
struct SimdGuard
{
      US_Nnls::Simd saved;
      explicit SimdGuard( US_Nnls::Simd mode ) : saved( US_Nnls::set_simd( mode ) )
      {
      }
      ~SimdGuard()
      {
         US_Nnls::set_simd( saved );
      }
};


static std::vector<US_Nnls::Simd> available_simd_modes()
{
   std::vector<US_Nnls::Simd> modes = { US_Nnls::Simd::Scalar };
#if defined( __x86_64__ ) || defined( _M_X64 )
   modes.push_back( US_Nnls::Simd::Sse2 );
   {
      SimdGuard g( US_Nnls::Simd::Avx );
      if ( US_Nnls::active_simd() == US_Nnls::Simd::Avx )
      {
         modes.push_back( US_Nnls::Simd::Avx );
      }
   }
#elif defined( __aarch64__ ) || defined( _M_ARM64 )
   modes.push_back( US_Nnls::Simd::Neon );
#endif
   return modes;
}

template <typename T>
double compute_residual_norm( const std::vector<T>& a, int a_dim1, int m, int n, const std::vector<T>& b, const std::vector<T>& x )
{
   double              sumsq = 0.0;
   double              scale = 0.0;
   std::vector<double> r( m );
   for ( int i = 0; i < m; i++ )
   {
      double val = static_cast<double>( b[i] );
      for ( int j = 0; j < n; j++ )
      {
         val -= static_cast<double>( a[static_cast<size_t>( j ) * a_dim1 + i] ) * static_cast<double>( x[j] );
      }
      r[i]  = val;
      scale = std::max( scale, std::fabs( val ) );
   }
   if ( !( scale > 0.0 ) || !std::isfinite( scale ) )
   {
      return scale;
   }
   for ( int i = 0; i < m; i++ )
   {
      const double t = r[i] / scale;
      sumsq += t * t;
   }
   return scale * std::sqrt( sumsq );
}

template <typename T>
void check_kkt( const std::vector<T>& a,
                int                   a_dim1,
                int                   m,
                int                   n,
                const std::vector<T>& b,
                const std::vector<T>& x,
                double                rnorm,
                double                dual_tol,
                double                stat_tol,
                double                rnorm_tol )
{
   std::vector<double> r( m );
   double              bnorm_sq = 0.0;
   double              b_scale  = 0.0;
   for ( int i = 0; i < m; i++ )
   {
      b_scale = std::max( b_scale, std::fabs( static_cast<double>( b[i] ) ) );
   }
   double bnorm = 0.0;
   if ( b_scale > 0.0 )
   {
      for ( int i = 0; i < m; i++ )
      {
         const double t = static_cast<double>( b[i] ) / b_scale;
         bnorm_sq += t * t;
      }
      bnorm = b_scale * std::sqrt( bnorm_sq );
   }

   for ( int i = 0; i < m; i++ )
   {
      double val = static_cast<double>( b[i] );
      for ( int j = 0; j < n; j++ )
      {
         val -= static_cast<double>( a[static_cast<size_t>( j ) * a_dim1 + i] ) * static_cast<double>( x[j] );
      }
      r[i] = val;
   }

   const double exact_rnorm = compute_residual_norm( a, a_dim1, m, n, b, x );
   EXPECT_NEAR( rnorm, exact_rnorm, rnorm_tol * ( 1.0 + bnorm ) );

   for ( int j = 0; j < n; j++ )
   {
      ASSERT_TRUE( std::isfinite( x[j] ) ) << "col " << j;
      EXPECT_GE( x[j], T( 0 ) ) << "col " << j;

      double g       = 0.0;
      double a_scale = 0.0;
      for ( int i = 0; i < m; i++ )
      {
         a_scale = std::max( a_scale, std::fabs( static_cast<double>( a[static_cast<size_t>( j ) * a_dim1 + i] ) ) );
      }
      double anorm = 0.0;
      if ( a_scale > 0.0 )
      {
         double asq = 0.0;
         for ( int i = 0; i < m; i++ )
         {
            const double t = static_cast<double>( a[static_cast<size_t>( j ) * a_dim1 + i] ) / a_scale;
            asq += t * t;
         }
         anorm = a_scale * std::sqrt( asq );
      }
      for ( int i = 0; i < m; i++ )
      {
         g += static_cast<double>( a[static_cast<size_t>( j ) * a_dim1 + i] ) * r[i];
      }
      const double denom = std::max( 1e-300, anorm * bnorm );
      if ( bnorm == 0.0 || anorm == 0.0 )
      {
         continue;
      }
      if ( x[j] > T( 0 ) )
      {
         EXPECT_LE( std::fabs( g ) / denom, stat_tol ) << "stationarity failed at col " << j;
      }
      else
      {
         EXPECT_LE( g / denom, dual_tol ) << "dual feasibility failed at col " << j;
      }
   }
}

// Generate an m x n matrix A = U * diag(sigma) * V^T with prescribed condition number kappa.
std::vector<double> make_conditioned_matrix( int m, int n, double kappa, uint32_t seed )
{
   std::mt19937                     gen( seed );
   std::normal_distribution<double> gauss( 0.0, 1.0 );
   std::vector<double>              a( static_cast<size_t>( m ) * n, 0.0 );
   const int                        k = std::min( m, n );

   // Build random orthonormal columns for U (m x k) and V (n x k) via CGS2
   auto                             make_ortho = [&]( int rows, int cols )
   {
      std::vector<double> q( static_cast<size_t>( rows ) * cols );
      for ( int j = 0; j < cols; j++ )
      {
         double* col = q.data() + static_cast<size_t>( j ) * rows;
         for ( int i = 0; i < rows; i++ )
         {
            col[i] = gauss( gen );
         }
         for ( int pass = 0; pass < 2; pass++ )
         {
            for ( int p = 0; p < j; p++ )
            {
               const double* qp  = q.data() + static_cast<size_t>( p ) * rows;
               double        dot = 0.0;
               for ( int i = 0; i < rows; i++ )
               {
                  dot += qp[i] * col[i];
               }
               for ( int i = 0; i < rows; i++ )
               {
                  col[i] -= dot * qp[i];
               }
            }
         }
         double sq = 0.0;
         for ( int i = 0; i < rows; i++ )
         {
            sq += col[i] * col[i];
         }
         const double inv = 1.0 / std::sqrt( sq );
         for ( int i = 0; i < rows; i++ )
         {
            col[i] *= inv;
         }
      }
      return q;
   };

   const std::vector<double> u = make_ortho( m, k );
   const std::vector<double> v = make_ortho( n, k );

   for ( int j = 0; j < n; j++ )
   {
      for ( int p = 0; p < k; p++ )
      {
         const double sigma = ( k > 1 ) ? std::pow( kappa, -static_cast<double>( p ) / ( k - 1 ) ) : 1.0;
         const double scale = sigma * v[static_cast<size_t>( p ) * n + j];
         for ( int i = 0; i < m; i++ )
         {
            a[static_cast<size_t>( j ) * m + i] += u[static_cast<size_t>( p ) * m + i] * scale;
         }
      }
   }
   return a;
}

// Construct a problem with overlapping sigmoid columns that triggers interior Givens removals.
void make_sigmoid_removal_problem( int m, int n, uint32_t seed, std::vector<double>& a, std::vector<double>& b )
{
   std::mt19937                     gen( seed );
   std::normal_distribution<double> noise( 0.0, 0.002 );
   a.assign( static_cast<size_t>( m ) * n, 0.0 );
   b.assign( m, 0.0 );

   for ( int j = 0; j < n; j++ )
   {
      const double center = 0.15 + 0.7 * static_cast<double>( j ) / std::max( 1, n - 1 );
      const double width  = 0.015 + 0.03 * ( j % 3 );
      for ( int i = 0; i < m; i++ )
      {
         const double rr                     = ( m > 1 ) ? ( static_cast<double>( i ) / ( m - 1 ) ) : 0.5;
         a[static_cast<size_t>( j ) * m + i] = 0.5 * std::erfc( ( center - rr ) / width );
      }
   }

   // Combine a sparse subset of narrow/wide sigmoids so intermediate columns enter then get pruned
   const int j0 = std::min( n - 1, 1 );
   const int j1 = std::min( n - 1, n / 2 );
   const int j2 = std::max( 0, n - 2 );
   for ( int i = 0; i < m; i++ )
   {
      b[i] = 0.6 * a[static_cast<size_t>( j0 ) * m + i] + 1.2 * a[static_cast<size_t>( j1 ) * m + i] +
             0.8 * a[static_cast<size_t>( j2 ) * m + i] + noise( gen );
   }
}

// Exact tie construction forcing pfeas == 0 multi-removals:
//   a_j = c * e_j for j < k, a_k = (1,...,1,s,0,...), b = (1,...,1,B,0,...) with B > s
//   and c > k + s*B so columns 0..k-1 enter first, then column k enters with exact tie
//   alpha = s / B that drives all x_0..x_{k-1} to 0.0 simultaneously.
void make_exact_tie_multiremoval_problem( int                  m,
                                          int                  k,
                                          double               c,
                                          double               s,
                                          double               B,
                                          std::vector<double>& a,
                                          std::vector<double>& b )
{
   const int n = k + 1;
   a.assign( static_cast<size_t>( m ) * n, 0.0 );
   b.assign( m, 0.0 );
   for ( int j = 0; j < k; j++ )
   {
      a[static_cast<size_t>( j ) * m + j] = c;
      a[static_cast<size_t>( k ) * m + j] = 1.0;
      b[j]                                = 1.0;
   }
   a[static_cast<size_t>( k ) * m + k] = s;
   b[k]                                = B;
}

// Minimal naive float-storage Householder Lawson-Hanson reference (mirrors a
// solver that stores Q*A and Q*B in float) to illustrate float-A/double-QR accuracy.
void naive_float_householder_nnls( std::vector<float> a, int m, int n, std::vector<float> b, std::vector<float>& x, double& rnorm )
{
   auto h12f = [&]( int mode, int lp, int l1, float* u, float* up, float* cm, int icv, int ncv )
   {
      if ( lp < 0 || lp >= l1 || l1 >= m )
      {
         return;
      }
      float cl = std::fabs( u[lp] );
      if ( mode == 1 )
      {
         for ( int i = l1; i < m; i++ )
         {
            cl = std::max( cl, std::fabs( u[i] ) );
         }
         if ( cl <= 0.0f )
         {
            return;
         }
         float clinv = 1.0f / cl;
         float sm    = ( u[lp] * clinv ) * ( u[lp] * clinv );
         for ( int i = l1; i < m; i++ )
         {
            const float d = u[i] * clinv;
            sm += d * d;
         }
         cl *= std::sqrt( sm );
         if ( u[lp] > 0.0f )
         {
            cl = -cl;
         }
         *up   = u[lp] - cl;
         u[lp] = cl;
      }
      if ( cl <= 0.0f || ncv <= 0 )
      {
         return;
      }
      float bb = ( *up ) * u[lp];
      if ( bb >= 0.0f )
      {
         return;
      }
      bb = 1.0f / bb;
      for ( int j = 0; j < ncv; j++ )
      {
         float* col = cm + static_cast<size_t>( j ) * icv;
         float  sm  = col[lp] * ( *up );
         for ( int i = l1; i < m; i++ )
         {
            sm += col[i] * u[i];
         }
         if ( sm != 0.0f )
         {
            sm *= bb;
            col[lp] += sm * ( *up );
            for ( int i = l1; i < m; i++ )
            {
               col[i] += sm * u[i];
            }
         }
      }
   };

   auto g1f = []( float a0, float b0, float& cc, float& ss, float& sig )
   {
      if ( std::fabs( a0 ) > std::fabs( b0 ) )
      {
         const float xr = b0 / a0;
         const float yr = std::sqrt( xr * xr + 1.0f );
         cc             = ( a0 >= 0.0f ) ? ( 1.0f / yr ) : ( -1.0f / yr );
         ss             = cc * xr;
         sig            = std::fabs( a0 ) * yr;
      }
      else if ( b0 != 0.0f )
      {
         const float xr = a0 / b0;
         const float yr = std::sqrt( xr * xr + 1.0f );
         ss             = ( b0 >= 0.0f ) ? ( 1.0f / yr ) : ( -1.0f / yr );
         cc             = ss * xr;
         sig            = std::fabs( b0 ) * yr;
      }
      else
      {
         cc  = 0.0f;
         ss  = 1.0f;
         sig = 0.0f;
      }
   };

   x.assign( n, 0.0f );
   std::vector<float> w( n, 0.0f );
   std::vector<float> zz( m, 0.0f );
   std::vector<int>   index( n );
   for ( int j = 0; j < n; j++ )
   {
      index[j] = j;
   }

   int iz1 = 0, iz2 = n - 1, nsetp = 0, npp1 = 0, iter = 0, itmax = 3 * n;
   while ( iz1 <= iz2 && nsetp < m )
   {
      for ( int iz = iz1; iz <= iz2; iz++ )
      {
         const int j  = index[iz];
         float     sm = 0.0f;
         for ( int i = npp1; i < m; i++ )
         {
            sm += a[static_cast<size_t>( j ) * m + i] * b[i];
         }
         w[j] = sm;
      }

      float wmax = 0.0f, up = 0.0f;
      int   izmax = 0, j_best = 0;
      while ( true )
      {
         wmax = 0.0f;
         for ( int iz = iz1; iz <= iz2; iz++ )
         {
            const int j = index[iz];
            if ( w[j] > wmax )
            {
               wmax  = w[j];
               izmax = iz;
            }
         }
         if ( wmax <= 0.0f )
         {
            break;
         }
         j_best                   = index[izmax];
         float*             col   = a.data() + static_cast<size_t>( j_best ) * m;
         const float        asave = col[npp1];
         std::vector<float> save( col + npp1, col + m );
         h12f( 1, npp1, npp1 + 1, col, &up, nullptr, 1, 0 );
         float unorm = 0.0f;
         for ( int i = 0; i < nsetp; i++ )
         {
            unorm += col[i] * col[i];
         }
         unorm = std::sqrt( unorm );
         if ( unorm + std::fabs( col[npp1] ) * 0.01f > unorm )
         {
            std::copy( b.begin(), b.end(), zz.begin() );
            h12f( 2, npp1, npp1 + 1, col, &up, zz.data(), 1, 1 );
            if ( zz[npp1] / col[npp1] > 0.0f )
            {
               break;
            }
         }
         std::copy( save.begin(), save.end(), col + npp1 );
         col[npp1] = asave;
         w[j_best] = 0.0f;
      }
      if ( wmax <= 0.0f )
      {
         break;
      }

      std::copy( zz.begin(), zz.end(), b.begin() );
      index[izmax] = index[iz1];
      index[iz1]   = j_best;
      iz1++;
      nsetp = npp1 + 1;
      npp1++;
      float* piv = a.data() + static_cast<size_t>( j_best ) * m;
      for ( int iz = iz1; iz <= iz2; iz++ )
      {
         h12f( 2, npp1 - 1, npp1, piv, &up, a.data() + static_cast<size_t>( index[iz] ) * m, 1, 1 );
      }
      for ( int i = npp1; i < m; i++ )
      {
         piv[i] = 0.0f;
      }
      w[j_best] = 0.0f;

      for ( int ip = nsetp - 1; ip >= 0; ip-- )
      {
         float sum = zz[ip];
         for ( int l = ip + 1; l < nsetp; l++ )
         {
            sum -= a[static_cast<size_t>( index[l] ) * m + ip] * zz[l];
         }
         zz[ip] = sum / a[static_cast<size_t>( index[ip] ) * m + ip];
      }

      while ( ++iter <= itmax )
      {
         float alpha = 2.0f;
         int   ip_rm = -1;
         for ( int ip = 0; ip < nsetp; ip++ )
         {
            const int l = index[ip];
            if ( zz[ip] <= 0.0f )
            {
               const float t = -x[l] / ( zz[ip] - x[l] );
               if ( alpha > t )
               {
                  alpha = t;
                  ip_rm = ip;
               }
            }
         }
         if ( alpha == 2.0f )
         {
            break;
         }
         for ( int ip = 0; ip < nsetp; ip++ )
         {
            const int l = index[ip];
            x[l]        = x[l] + alpha * ( zz[ip] - x[l] );
         }
         int pfeas = 1;
         do
         {
            const int col_rm = index[ip_rm];
            x[col_rm]        = 0.0f;
            for ( int j = ip_rm + 1; j < nsetp; j++ )
            {
               const int ii = index[j];
               index[j - 1] = ii;
               float* ai    = a.data() + static_cast<size_t>( ii ) * m;
               float  cc = 0.0f, ss = 0.0f, sig = 0.0f;
               g1f( ai[j - 1], ai[j], cc, ss, sig );
               ai[j - 1] = sig;
               ai[j]     = 0.0f;
               for ( int l = 0; l < n; l++ )
               {
                  if ( l != ii )
                  {
                     float*      al   = a.data() + static_cast<size_t>( l ) * m;
                     const float temp = al[j - 1];
                     al[j - 1]        = cc * temp + ss * al[j];
                     al[j]            = -ss * temp + cc * al[j];
                  }
               }
               const float temp = b[j - 1];
               b[j - 1]         = cc * temp + ss * b[j];
               b[j]             = -ss * temp + cc * b[j];
            }
            npp1 = nsetp - 1;
            nsetp--;
            iz1--;
            index[iz1] = col_rm;
            pfeas      = 1;
            for ( int j = 0; j < nsetp; j++ )
            {
               if ( x[index[j]] <= 0.0f )
               {
                  ip_rm = j;
                  pfeas = 0;
                  break;
               }
            }
         } while ( pfeas == 0 );
         std::copy( b.begin(), b.end(), zz.begin() );
         for ( int ip = nsetp - 1; ip >= 0; ip-- )
         {
            float sum = zz[ip];
            for ( int l = ip + 1; l < nsetp; l++ )
            {
               sum -= a[static_cast<size_t>( index[l] ) * m + ip] * zz[l];
            }
            zz[ip] = sum / a[static_cast<size_t>( index[ip] ) * m + ip];
         }
      }
      if ( iter > itmax )
      {
         break;
      }
      for ( int ip = 0; ip < nsetp; ip++ )
      {
         x[index[ip]] = zz[ip];
      }
   }

   double sm = 0.0;
   for ( int i = npp1; i < m; i++ )
   {
      sm += static_cast<double>( b[i] ) * static_cast<double>( b[i] );
   }
   rnorm = std::sqrt( sm );
}
} // namespace

TEST( USNnls, InvalidArgumentsReturnTwo )
{
   double a[4] = { 1.0, 0.0, 0.0, 1.0 };
   double b[2] = { 1.0, 1.0 };
   double x[2] = { 0.0, 0.0 };

   EXPECT_EQ( US_Nnls::solve( a, 2, 0, 2, b, x ), 2 );
   EXPECT_EQ( US_Nnls::solve( a, 2, 2, 0, b, x ), 2 );
   EXPECT_EQ( US_Nnls::solve( a, 2, -1, 2, b, x ), 2 );
   EXPECT_EQ( US_Nnls::solve( a, 2, 2, -1, b, x ), 2 );
   EXPECT_EQ( US_Nnls::solve( a, 1, 2, 2, b, x ), 2 );
   EXPECT_EQ( US_Nnls::solve( static_cast<double*>( nullptr ), 2, 2, 2, b, x ), 2 );
   EXPECT_EQ( US_Nnls::solve( a, 2, 2, 2, static_cast<double*>( nullptr ), x ), 2 );
   EXPECT_EQ( US_Nnls::solve( a, 2, 2, 2, b, static_cast<double*>( nullptr ) ), 2 );

   float af[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
   float bf[2] = { 1.0f, 1.0f };
   float xf[2] = { 0.0f, 0.0f };
   EXPECT_EQ( US_Nnls::solve( af, 1, 2, 2, bf, xf ), 2 );
   EXPECT_EQ( US_Nnls::solve( static_cast<float*>( nullptr ), 2, 2, 2, bf, xf ), 2 );
}

TEST( USNnls, DoesNotMutateAOrBWithPaddingStride )
{
   std::mt19937                           gen( 20261226 );
   std::uniform_real_distribution<double> uni( -2.0, 2.0 );
   for ( int m : { 11, 37 } )
   {
      SCOPED_TRACE( ::testing::Message() << "m=" << m );
      const int           a_dim1 = m + 6; // Padded stride > m
      const int           n      = 19;
      std::vector<double> ad( static_cast<size_t>( a_dim1 ) * n );
      std::vector<double> bd( m );
      for ( double& v : ad )
      {
         v = uni( gen );
      }
      for ( double& v : bd )
      {
         v = uni( gen );
      }
      const std::vector<double> ad_copy = ad;
      const std::vector<double> bd_copy = bd;
      std::vector<double>       xd( n, -1.0 );
      double                    rd = -1.0;

      ASSERT_EQ( US_Nnls::solve( ad.data(), a_dim1, m, n, bd.data(), xd.data(), &rd ), 0 );
      EXPECT_EQ( std::memcmp( ad.data(), ad_copy.data(), ad.size() * sizeof( double ) ), 0 );
      EXPECT_EQ( std::memcmp( bd.data(), bd_copy.data(), bd.size() * sizeof( double ) ), 0 );
      check_kkt( ad, a_dim1, m, n, bd, xd, rd, 1e-12, 1e-12, 1e-12 );

      std::vector<float> af( ad.size() );
      std::vector<float> bf( bd.size() );
      for ( size_t i = 0; i < ad.size(); i++ )
      {
         af[i] = static_cast<float>( ad[i] );
      }
      for ( size_t i = 0; i < bd.size(); i++ )
      {
         bf[i] = static_cast<float>( bd[i] );
      }
      const std::vector<float> af_copy = af;
      const std::vector<float> bf_copy = bf;
      std::vector<float>       xf( n, -1.0f );
      double                   rf = -1.0;

      ASSERT_EQ( US_Nnls::solve( af.data(), a_dim1, m, n, bf.data(), xf.data(), &rf ), 0 );
      EXPECT_EQ( std::memcmp( af.data(), af_copy.data(), af.size() * sizeof( float ) ), 0 );
      EXPECT_EQ( std::memcmp( bf.data(), bf_copy.data(), bf.size() * sizeof( float ) ), 0 );
      check_kkt( af, a_dim1, m, n, bf, xf, rf, 1e-5, 1e-5, 1e-5 );
   }
}

TEST( USNnls, BitIdenticalSimdVsScalarDouble )
{
   {
      SimdGuard g( US_Nnls::Simd::Avx );
      if ( US_Nnls::active_simd() != US_Nnls::Simd::Avx )
      {
         GTEST_SKIP() << "AVX not available on this CPU";
      }
   }

   struct Case
   {
         int      m;
         int      n;
         uint32_t seed;
   };
   const std::vector<Case> cases = {
      { 1, 1, 11 },     { 3, 5, 12 },   { 16, 16, 17 },
      { 17, 13, 13 },   { 32, 32, 18 }, { 33, 33, 19 }, // Both sides of the small-m cutoff
      { 515, 29, 14 },                                  // Slightly over 1 double 4096-byte block (512)
      { 4503, 27, 15 },                                 // Multiple 4096-byte blocks, odd m and n
      { 131, 45, 16 },
   };

   for ( const Case& tc : cases )
   {
      SCOPED_TRACE( ::testing::Message() << "m=" << tc.m << " n=" << tc.n << " seed=" << tc.seed );
      std::vector<double> a, b;
      make_sigmoid_removal_problem( tc.m, tc.n, tc.seed, a, b );

      std::vector<double> x_avx( tc.n, 0.0 ), x_sca( tc.n, 0.0 );
      std::vector<double> w_avx( tc.n, 0.0 ), w_sca( tc.n, 0.0 );
      double              r_avx = 0.0, r_sca = 0.0;
      int                 rc_avx = -1, rc_sca = -1;

      {
         SimdGuard g( US_Nnls::Simd::Avx );
         rc_avx = US_Nnls::solve( a.data(), tc.m, tc.m, tc.n, b.data(), x_avx.data(), &r_avx, w_avx.data() );
      }
      {
         SimdGuard g( US_Nnls::Simd::Scalar );
         rc_sca = US_Nnls::solve( a.data(), tc.m, tc.m, tc.n, b.data(), x_sca.data(), &r_sca, w_sca.data() );
      }

      ASSERT_EQ( rc_avx, rc_sca );
      EXPECT_EQ( std::memcmp( x_avx.data(), x_sca.data(), x_avx.size() * sizeof( double ) ), 0 );
      EXPECT_EQ( std::memcmp( w_avx.data(), w_sca.data(), w_avx.size() * sizeof( double ) ), 0 );
      EXPECT_EQ( std::memcmp( &r_avx, &r_sca, sizeof( double ) ), 0 );
      check_kkt( a, tc.m, tc.m, tc.n, b, x_avx, r_avx, 1e-11, 1e-11, 1e-11 );
   }
}

TEST( USNnls, BitIdenticalSimdVsScalarFloat )
{
   {
      SimdGuard g( US_Nnls::Simd::Avx );
      if ( US_Nnls::active_simd() != US_Nnls::Simd::Avx )
      {
         GTEST_SKIP() << "AVX not available on this CPU";
      }
   }

   struct Case
   {
         int      m;
         int      n;
         uint32_t seed;
   };
   const std::vector<Case> cases = {
      { 1, 1, 21 },
      { 7, 9, 22 },
      { 1027, 23, 23 }, // Slightly over 1 float 4096-byte block (1024)
      { 4503, 31, 24 }, // Multiple blocks, odd m and n
   };

   for ( const Case& tc : cases )
   {
      SCOPED_TRACE( ::testing::Message() << "m=" << tc.m << " n=" << tc.n << " seed=" << tc.seed );
      std::vector<double> ad, bd;
      make_sigmoid_removal_problem( tc.m, tc.n, tc.seed, ad, bd );
      std::vector<float> a( ad.size() ), b( bd.size() );
      for ( size_t i = 0; i < ad.size(); i++ )
      {
         a[i] = static_cast<float>( ad[i] );
      }
      for ( size_t i = 0; i < bd.size(); i++ )
      {
         b[i] = static_cast<float>( bd[i] );
      }

      std::vector<float> x_avx( tc.n, 0.0f ), x_sca( tc.n, 0.0f );
      std::vector<float> w_avx( tc.n, 0.0f ), w_sca( tc.n, 0.0f );
      double             r_avx = 0.0, r_sca = 0.0;
      int                rc_avx = -1, rc_sca = -1;

      {
         SimdGuard g( US_Nnls::Simd::Avx );
         rc_avx = US_Nnls::solve( a.data(), tc.m, tc.m, tc.n, b.data(), x_avx.data(), &r_avx, w_avx.data() );
      }
      {
         SimdGuard g( US_Nnls::Simd::Scalar );
         rc_sca = US_Nnls::solve( a.data(), tc.m, tc.m, tc.n, b.data(), x_sca.data(), &r_sca, w_sca.data() );
      }

      ASSERT_EQ( rc_avx, rc_sca );
      EXPECT_EQ( std::memcmp( x_avx.data(), x_sca.data(), x_avx.size() * sizeof( float ) ), 0 );
      EXPECT_EQ( std::memcmp( w_avx.data(), w_sca.data(), w_avx.size() * sizeof( float ) ), 0 );
      EXPECT_EQ( std::memcmp( &r_avx, &r_sca, sizeof( double ) ), 0 );
      check_kkt( a, tc.m, tc.m, tc.n, b, x_avx, r_avx, 1e-5, 1e-5, 1e-5 );
   }
}

TEST( USNnls, GivensInteriorAndMultiRemovalBitIdentity )
{
   {
      SimdGuard g( US_Nnls::Simd::Avx );
      if ( US_Nnls::active_simd() != US_Nnls::Simd::Avx )
      {
         GTEST_SKIP() << "AVX not available on this CPU";
      }
   }

   // 1. Exact tie construction forcing pfeas == 0 multi-removals on BOTH m <= 32 and m > 32.
   for ( auto mk : { std::make_pair( 10, 6 ), std::make_pair( 40, 6 ), std::make_pair( 520, 8 ) } )
   {
      const int m = mk.first;
      const int k = mk.second;
      const int n = k + 1;
      SCOPED_TRACE( ::testing::Message() << "tie m=" << m << " k=" << k );
      std::vector<double> a, b;
      const double        c = static_cast<double>( k + 10 );
      make_exact_tie_multiremoval_problem( m, k, c, 1.0, 2.0, a, b );

      std::vector<double> x_avx( n, 0.0 ), x_sca( n, 0.0 );
      std::vector<double> w_avx( n, 0.0 ), w_sca( n, 0.0 );
      double              r_avx = 0.0, r_sca = 0.0;
      int                 rc_avx = -1, rc_sca = -1;
      {
         SimdGuard g( US_Nnls::Simd::Avx );
         rc_avx = US_Nnls::solve( a.data(), m, m, n, b.data(), x_avx.data(), &r_avx, w_avx.data() );
      }
      {
         SimdGuard g( US_Nnls::Simd::Scalar );
         rc_sca = US_Nnls::solve( a.data(), m, m, n, b.data(), x_sca.data(), &r_sca, w_sca.data() );
      }
      ASSERT_EQ( rc_avx, 0 );
      ASSERT_EQ( rc_sca, 0 );
      // Confirm all k initially entered columns were simultaneously removed in favor of column k.
      for ( int j = 0; j < k; j++ )
      {
         EXPECT_EQ( x_avx[j], 0.0 ) << "col " << j << " should have been removed";
      }
      EXPECT_NEAR( x_avx[k], ( static_cast<double>( k ) + 2.0 ) / ( static_cast<double>( k ) + 1.0 ), 1e-13 );
      EXPECT_EQ( std::memcmp( x_avx.data(), x_sca.data(), x_avx.size() * sizeof( double ) ), 0 );
      EXPECT_EQ( std::memcmp( w_avx.data(), w_sca.data(), w_avx.size() * sizeof( double ) ), 0 );
      EXPECT_EQ( std::memcmp( &r_avx, &r_sca, sizeof( double ) ), 0 );
      check_kkt( a, m, m, n, b, x_avx, r_avx, 1e-12, 1e-12, 1e-12 );
   }

   // 2. Interior Givens removal (ip_rm < nsetp - 1): overlapping sigmoid columns where
   //    an earlier-entering column is removed while later columns remain active.
   {
      const int           m = 128;
      const int           n = 24;
      std::vector<double> a, b;
      make_sigmoid_removal_problem( m, n, 20261240u, a, b );

      std::vector<double> x_avx( n, 0.0 ), x_sca( n, 0.0 );
      std::vector<double> w_avx( n, 0.0 ), w_sca( n, 0.0 );
      double              r_avx = 0.0, r_sca = 0.0;
      int                 rc_avx = -1, rc_sca = -1;
      {
         SimdGuard g( US_Nnls::Simd::Avx );
         rc_avx = US_Nnls::solve( a.data(), m, m, n, b.data(), x_avx.data(), &r_avx, w_avx.data() );
      }
      {
         SimdGuard g( US_Nnls::Simd::Scalar );
         rc_sca = US_Nnls::solve( a.data(), m, m, n, b.data(), x_sca.data(), &r_sca, w_sca.data() );
      }
      ASSERT_EQ( rc_avx, 0 );
      ASSERT_EQ( rc_sca, 0 );
      EXPECT_EQ( std::memcmp( x_avx.data(), x_sca.data(), x_avx.size() * sizeof( double ) ), 0 );
      EXPECT_EQ( std::memcmp( w_avx.data(), w_sca.data(), w_avx.size() * sizeof( double ) ), 0 );
      EXPECT_EQ( std::memcmp( &r_avx, &r_sca, sizeof( double ) ), 0 );
      check_kkt( a, m, m, n, b, x_avx, r_avx, 1e-11, 1e-11, 1e-11 );

      // Verify an interior removal actually occurred using an exact constructed problem:
      //   cols 0,1,2 enter in order (duals 10, 9, 8), then col 3 enters and forces col 0
      //   (ip_rm = 0 < nsetp - 1 = 2) negative while cols 1, 2, 3 remain strictly positive.
      const int           mi = 40;
      const int           ni = 5;
      std::vector<double> ai( static_cast<size_t>( mi ) * ni, 0.0 );
      std::vector<double> bi( mi, 0.0 );
      ai[0 * mi + 0] = 10.0; // dual = 10.0 -> enters 1st
      ai[1 * mi + 1] = 9.0;  // dual = 9.0  -> enters 2nd
      ai[2 * mi + 2] = 8.0;  // dual = 8.0  -> enters 3rd
      ai[3 * mi + 0] = 1.0;
      ai[3 * mi + 3] = 1.0;
      bi[0]          = 1.0;
      bi[1]          = 1.0;
      bi[2]          = 1.0;
      bi[3]          = 2.0; // col 3 dual = 1*1 + 1*2 = 3.0 -> enters 4th, forces col 0 (ip_rm=0) to 0 while cols 1,2,3 stay > 0!

      std::vector<double> xi_avx( ni, 0.0 ), xi_sca( ni, 0.0 ), wi_avx( ni, 0.0 ), wi_sca( ni, 0.0 );
      double              ri_avx = 0.0, ri_sca = 0.0;
      {
         SimdGuard g( US_Nnls::Simd::Avx );
         rc_avx = US_Nnls::solve( ai.data(), mi, mi, ni, bi.data(), xi_avx.data(), &ri_avx, wi_avx.data() );
      }
      {
         SimdGuard g( US_Nnls::Simd::Scalar );
         rc_sca = US_Nnls::solve( ai.data(), mi, mi, ni, bi.data(), xi_sca.data(), &ri_sca, wi_sca.data() );
      }
      ASSERT_EQ( rc_avx, 0 );
      ASSERT_EQ( rc_sca, 0 );
      EXPECT_EQ( xi_avx[0], 0.0 );
      EXPECT_GT( xi_avx[1], 0.0 );
      EXPECT_GT( xi_avx[2], 0.0 );
      EXPECT_NEAR( xi_avx[3], 1.5, 1e-13 );
      EXPECT_EQ( std::memcmp( xi_avx.data(), xi_sca.data(), xi_avx.size() * sizeof( double ) ), 0 );
      EXPECT_EQ( std::memcmp( wi_avx.data(), wi_sca.data(), wi_avx.size() * sizeof( double ) ), 0 );
      EXPECT_EQ( std::memcmp( &ri_avx, &ri_sca, sizeof( double ) ), 0 );
   }
}

TEST( USNnls, HighConditionNumberAccuracy )
{
   const int                 m     = 80;
   const int                 n     = 20;
   const double              kappa = 1e8;
   const std::vector<double> a     = make_conditioned_matrix( m, n, kappa, 20260109u );

   // Dense positive xtrue so active set size k == n >= 16 at kappa = 1e8.
   std::vector<double>       xtrue( n, 0.0 );
   for ( int j = 0; j < n; j++ )
   {
      xtrue[j] = 0.5 + 0.1 * ( ( j * 7 ) % 11 );
   }

   std::vector<double> b_clean( m, 0.0 );
   for ( int j = 0; j < n; j++ )
   {
      for ( int i = 0; i < m; i++ )
      {
         b_clean[i] += a[static_cast<size_t>( j ) * m + i] * xtrue[j];
      }
   }

   // Noiseless
   {
      std::vector<double> x( n, 0.0 );
      double              rnorm = -1.0;
      ASSERT_EQ( US_Nnls::solve( const_cast<double*>( a.data() ), m, m, n, b_clean.data(), x.data(), &rnorm ), 0 );
      check_kkt( a, m, m, n, b_clean, x, rnorm, 1e-12, 1e-12, 1e-12 );

      int    active = 0;
      double err    = 0.0;
      double ref    = 0.0;
      for ( int j = 0; j < n; j++ )
      {
         if ( x[j] > 0.0 )
         {
            active++;
         }
         err += std::fabs( x[j] - xtrue[j] );
         ref += xtrue[j];
      }
      EXPECT_GE( active, 16 );
      EXPECT_LE( err / ref, 1e-6 );
   }

   // Noisy
   {
      std::mt19937                     gen( 20260110u );
      std::normal_distribution<double> noise( 0.0, 1e-11 );
      std::vector<double>              b_noisy = b_clean;
      double                           n_sq    = 0.0;
      for ( int i = 0; i < m; i++ )
      {
         const double e = noise( gen );
         b_noisy[i] += e;
         n_sq += e * e;
      }
      const double        noise_norm = std::sqrt( n_sq );

      std::vector<double> x( n, 0.0 );
      double              rnorm = -1.0;
      ASSERT_EQ( US_Nnls::solve( const_cast<double*>( a.data() ), m, m, n, b_noisy.data(), x.data(), &rnorm ), 0 );
      check_kkt( a, m, m, n, b_noisy, x, rnorm, 1e-12, 1e-12, 1e-12 );
      EXPECT_LE( rnorm, noise_norm * ( 1.0 + 1e-9 ) );

      int    active = 0;
      double err    = 0.0;
      double ref    = 0.0;
      for ( int j = 0; j < n; j++ )
      {
         if ( x[j] > 0.0 )
         {
            active++;
         }
         err += std::fabs( x[j] - xtrue[j] );
         ref += xtrue[j];
      }
      EXPECT_GE( active, 16 );
      EXPECT_LE( err / ref, 1e-1 );
   }
}

TEST( USNnls, FloatAMatchesDoubleQrAndBeatsNaiveFloatQr )
{
   const int                        m = 600;
   const int                        n = 40;
   std::mt19937                     gen( 20261227 );
   std::normal_distribution<double> noise( 0.0, 0.001 );

   std::vector<float>               af( static_cast<size_t>( m ) * n );
   std::vector<double>              ad( static_cast<size_t>( m ) * n );
   for ( int j = 0; j < n; j++ )
   {
      const double center = 0.2 + 0.6 * ( j % 20 ) / 19.0;
      const double width  = 0.01 + 0.005 * ( j / 20 );
      for ( int i = 0; i < m; i++ )
      {
         const double rr                      = static_cast<double>( i ) / ( m - 1 );
         const float  val                     = static_cast<float>( 0.5 * std::erfc( ( center - rr ) / width ) );
         af[static_cast<size_t>( j ) * m + i] = val;
         ad[static_cast<size_t>( j ) * m + i] = static_cast<double>( val );
      }
   }

   std::vector<float>  bf( m, 0.0f );
   std::vector<double> bd( m, 0.0 );
   for ( int i = 0; i < m; i++ )
   {
      const double raw = 0.3 * ad[5 * m + i] + 0.5 * ad[23 * m + i] + 0.2 * ad[37 * m + i] + noise( gen );
      bf[i]            = static_cast<float>( raw );
      bd[i]            = static_cast<double>( bf[i] );
   }

   std::vector<float>  xf( n, 0.0f ), xf_naive( n, 0.0f );
   std::vector<double> xd( n, 0.0 );
   double              rf = 0.0, rd = 0.0, rf_naive = 0.0;
   ASSERT_EQ( US_Nnls::solve( af.data(), m, m, n, bf.data(), xf.data(), &rf ), 0 );
   ASSERT_EQ( US_Nnls::solve( ad.data(), m, m, n, bd.data(), xd.data(), &rd ), 0 );
   naive_float_householder_nnls( af, m, n, bf, xf_naive, rf_naive );

   EXPECT_EQ( std::memcmp( &rf, &rd, sizeof( double ) ), 0 );
   for ( int j = 0; j < n; j++ )
   {
      EXPECT_FLOAT_EQ( xf[j], static_cast<float>( xd[j] ) );
   }

   // Compare against naive float-storage Householder QR on near-dependent columns
   const double true_rn_v3b   = compute_residual_norm( ad, m, m, n, bd, std::vector<double>( xf.begin(), xf.end() ) );
   const double true_rn_naive = compute_residual_norm( ad, m, m, n, bd, std::vector<double>( xf_naive.begin(), xf_naive.end() ) );
   EXPECT_LE( true_rn_v3b, true_rn_naive + 1e-12 );

   double err_v3b = 0.0, err_naive = 0.0;
   for ( int j = 0; j < n; j++ )
   {
      err_v3b += std::fabs( static_cast<double>( xf[j] ) - xd[j] );
      err_naive += std::fabs( static_cast<double>( xf_naive[j] ) - xd[j] );
   }
   EXPECT_LT( err_v3b, err_naive );
}

TEST( USNnls, UnderdeterminedAndSmallSquareSystems )
{
   const std::vector<std::pair<int, int>> dims = {
      { 1, 1 },   { 2, 2 },   { 3, 3 },   { 4, 4 },   { 6, 6 },   { 8, 8 },   { 12, 12 }, { 16, 16 },  { 16, 80 },
      { 17, 17 }, { 20, 20 }, { 32, 32 }, { 32, 80 }, { 33, 33 }, { 63, 64 }, { 64, 64 }, { 64, 256 },
   };
   std::mt19937                     gen( 20261228 );
   std::normal_distribution<double> gauss( 0.0, 1.0 );

   for ( const auto& mn : dims )
   {
      const int m = mn.first;
      const int n = mn.second;
      SCOPED_TRACE( ::testing::Message() << "m=" << m << " n=" << n );
      std::vector<double> a( static_cast<size_t>( m ) * n );
      std::vector<double> b( m );
      for ( double& v : a )
      {
         v = gauss( gen );
      }
      for ( double& v : b )
      {
         v = gauss( gen );
      }
      std::vector<double> x( n, 0.0 );
      double              rnorm = -1.0;

      ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b.data(), x.data(), &rnorm ), 0 );
      check_kkt( a, m, m, n, b, x, rnorm, 1e-11, 1e-11, 1e-11 );
   }
}

TEST( USNnls, DependentZeroAndDuplicateColumns )
{
   const int                              m = 12;
   const int                              n = 6;
   std::vector<double>                    a( static_cast<size_t>( m ) * n, 0.0 );
   std::mt19937                           gen( 20261229 );
   std::uniform_real_distribution<double> uni( -1.0, 1.0 );

   for ( int i = 0; i < m; i++ )
   {
      a[0 * m + i] = uni( gen );
      a[1 * m + i] = uni( gen );
      a[2 * m + i] = 0.0;                            // zero column
      a[3 * m + i] = a[0 * m + i];                   // exact duplicate
      a[4 * m + i] = a[0 * m + i] + a[1 * m + i];    // exact sum
      a[5 * m + i] = a[0 * m + i] * ( 1.0 + 1e-14 ); // near duplicate
   }
   std::vector<double> b( m );
   for ( int i = 0; i < m; i++ )
   {
      b[i] = 0.7 * a[0 * m + i] + 1.3 * a[1 * m + i] + 0.1 * uni( gen );
   }
   std::vector<double> x( n, 0.0 );
   double              rnorm = -1.0;

   ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b.data(), x.data(), &rnorm ), 0 );
   check_kkt( a, m, m, n, b, x, rnorm, 1e-11, 1e-11, 1e-11 );
   EXPECT_EQ( x[2], 0.0 );
}

TEST( USNnls, ExtremeSubnormalAndMismatchedScaling )
{
   std::mt19937                           gen( 20261230 );
   std::uniform_real_distribution<double> uni( -1.0, 1.0 );

   for ( int m : { 12, 40 } )
   {
      const int n = 12;
      SCOPED_TRACE( ::testing::Message() << "m=" << m );
      std::vector<double> a_base( static_cast<size_t>( m ) * n );
      std::vector<double> b_base( m );
      for ( double& v : a_base )
      {
         v = uni( gen );
      }
      for ( double& v : b_base )
      {
         v = uni( gen );
      }

      std::vector<double> x_base( n, 0.0 );
      double              r_base = 0.0;
      ASSERT_EQ( US_Nnls::solve( a_base.data(), m, m, n, b_base.data(), x_base.data(), &r_base ), 0 );

      // Uniform extreme scaling: 2^-530 and 2^+530
      for ( int exp : { -530, 530 } )
      {
         SCOPED_TRACE( ::testing::Message() << "uniform=2^" << exp );
         std::vector<double> a( a_base.size() );
         std::vector<double> b( b_base.size() );
         for ( size_t i = 0; i < a.size(); i++ )
         {
            a[i] = std::ldexp( a_base[i], exp );
         }
         for ( size_t i = 0; i < b.size(); i++ )
         {
            b[i] = std::ldexp( b_base[i], exp );
         }

         std::vector<double> x( n, 0.0 );
         double              rnorm = 0.0;
         ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b.data(), x.data(), &rnorm ), 0 );
         ASSERT_TRUE( std::isfinite( rnorm ) );
         const double r_ref = std::ldexp( r_base, exp );
         EXPECT_NEAR( rnorm, r_ref, 1e-12 * r_ref );
         for ( int j = 0; j < n; j++ )
         {
            ASSERT_TRUE( std::isfinite( x[j] ) );
            EXPECT_NEAR( x[j], x_base[j], 1e-12 * ( 1.0 + x_base[j] ) );
         }
      }

      // Subnormal r_max < 2^-1024: A ~ 1, b ~ 2^-1050
      {
         SCOPED_TRACE( "subnormal b=2^-1050" );
         std::vector<double> b_sub( b_base.size() );
         for ( size_t i = 0; i < b_sub.size(); i++ )
         {
            b_sub[i] = std::ldexp( b_base[i], -1050 );
         }
         std::vector<double> x_sub( n, 0.0 ), w_sub( n, 0.0 );
         double              r_sub = 0.0;
         ASSERT_EQ( US_Nnls::solve( a_base.data(), m, m, n, b_sub.data(), x_sub.data(), &r_sub, w_sub.data() ), 0 );
         EXPECT_TRUE( std::isfinite( r_sub ) );
         EXPECT_GT( r_sub, 0.0 );
         const double r_ref = std::ldexp( r_base, -1050 );
         EXPECT_NEAR( r_sub, r_ref, 1e-6 * r_ref );
         for ( int j = 0; j < n; j++ )
         {
            EXPECT_TRUE( std::isfinite( x_sub[j] ) );
            EXPECT_TRUE( std::isfinite( w_sub[j] ) );
         }
      }

      // Mismatched scaling: A ~ 2^-900, b ~ 2^-330 -> x ~ 2^+570
      {
         SCOPED_TRACE( "mismatched A=2^-900 b=2^-330" );
         std::vector<double> a_mm( a_base.size() );
         std::vector<double> b_mm( b_base.size() );
         for ( size_t i = 0; i < a_mm.size(); i++ )
         {
            a_mm[i] = std::ldexp( a_base[i], -900 );
         }
         for ( size_t i = 0; i < b_mm.size(); i++ )
         {
            b_mm[i] = std::ldexp( b_base[i], -330 );
         }
         std::vector<double> x_avx( n, 0.0 ), x_sca( n, 0.0 );
         std::vector<double> w_avx( n, 0.0 ), w_sca( n, 0.0 );
         double              r_avx = 0.0, r_sca = 0.0;
         {
            SimdGuard g( US_Nnls::Simd::Avx );
            ASSERT_EQ( US_Nnls::solve( a_mm.data(), m, m, n, b_mm.data(), x_avx.data(), &r_avx, w_avx.data() ), 0 );
         }
         {
            SimdGuard g( US_Nnls::Simd::Scalar );
            ASSERT_EQ( US_Nnls::solve( a_mm.data(), m, m, n, b_mm.data(), x_sca.data(), &r_sca, w_sca.data() ), 0 );
         }
         EXPECT_EQ( std::memcmp( x_avx.data(), x_sca.data(), x_avx.size() * sizeof( double ) ), 0 );
         EXPECT_EQ( std::memcmp( w_avx.data(), w_sca.data(), w_avx.size() * sizeof( double ) ), 0 );
         EXPECT_EQ( std::memcmp( &r_avx, &r_sca, sizeof( double ) ), 0 );

         const double r_ref = std::ldexp( r_base, -330 );
         EXPECT_NEAR( r_avx, r_ref, 1e-12 * r_ref );
         for ( int j = 0; j < n; j++ )
         {
            ASSERT_TRUE( std::isfinite( x_avx[j] ) );
            const double x_ref = std::ldexp( x_base[j], 570 );
            EXPECT_NEAR( x_avx[j], x_ref, 1e-12 * ( std::ldexp( 1.0, 570 ) + x_ref ) );
         }
      }
   }
}

TEST( USNnls, NanAndInfHandling )
{
   const double qnan = std::numeric_limits<double>::quiet_NaN();
   const double inf  = std::numeric_limits<double>::infinity();

   for ( int m : { 4, 40 } )
   {
      SCOPED_TRACE( ::testing::Message() << "m=" << m );
      std::vector<double> a( static_cast<size_t>( m ) * 2, 1.0 );
      for ( int i = 0; i < m; i++ )
      {
         a[0 * m + i] = static_cast<double>( i + 1 );
         a[1 * m + i] = static_cast<double>( m + i + 1 );
      }

      // NaN in b (double)
      std::vector<double> bnan( m, 1.0 );
      bnan[1] = qnan;
      std::vector<double> x( 2, -1.0 );
      double              r = 0.0;
      EXPECT_EQ( US_Nnls::solve( a.data(), m, m, 2, bnan.data(), x.data(), &r ), 0 );
      EXPECT_EQ( x[0], 0.0 );
      EXPECT_EQ( x[1], 0.0 );

      // +Inf in b
      std::vector<double> binf( m, 1.0 );
      binf[1] = inf;
      x.assign( 2, -1.0 );
      EXPECT_EQ( US_Nnls::solve( a.data(), m, m, 2, binf.data(), x.data(), &r ), 0 );
      EXPECT_TRUE( std::isfinite( x[0] ) );
      EXPECT_TRUE( std::isfinite( x[1] ) );

      // -Inf in b
      std::vector<double> bninf( m, 1.0 );
      bninf[1] = -inf;
      x.assign( 2, -1.0 );
      EXPECT_EQ( US_Nnls::solve( a.data(), m, m, 2, bninf.data(), x.data(), &r ), 0 );
      EXPECT_TRUE( std::isfinite( x[0] ) );
      EXPECT_TRUE( std::isfinite( x[1] ) );

      // NaN in A column 0, column 1 finite
      std::vector<double> anan = a;
      anan[1]                  = qnan;
      std::vector<double> bfin( m, 2.0 );
      x.assign( 2, -1.0 );
      EXPECT_EQ( US_Nnls::solve( anan.data(), m, m, 2, bfin.data(), x.data(), &r ), 0 );
      EXPECT_TRUE( std::isfinite( x[0] ) );
      EXPECT_TRUE( std::isfinite( x[1] ) );

      // +Inf in A column 0, column 1 finite
      std::vector<double> apinf = a;
      apinf[1]                  = inf;
      x.assign( 2, -1.0 );
      EXPECT_EQ( US_Nnls::solve( apinf.data(), m, m, 2, bfin.data(), x.data(), &r ), 0 );
      EXPECT_TRUE( std::isfinite( x[0] ) );
      EXPECT_TRUE( std::isfinite( x[1] ) );

      // -Inf in A column 0, column 1 finite
      std::vector<double> aninf = a;
      aninf[1]                  = -inf;
      x.assign( 2, -1.0 );
      EXPECT_EQ( US_Nnls::solve( aninf.data(), m, m, 2, bfin.data(), x.data(), &r ), 0 );
      EXPECT_TRUE( std::isfinite( x[0] ) );
      EXPECT_TRUE( std::isfinite( x[1] ) );
   }

   // Float NaN in b and Inf in A
   std::vector<float> af = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f };
   std::vector<float> bf = { 1.0f, std::numeric_limits<float>::quiet_NaN(), 3.0f, 4.0f };
   std::vector<float> xf = { -1.0f, -1.0f };
   double             rf = 0.0;
   EXPECT_EQ( US_Nnls::solve( af.data(), 4, 4, 2, bf.data(), xf.data(), &rf ), 0 );
   EXPECT_EQ( xf[0], 0.0f );
   EXPECT_EQ( xf[1], 0.0f );

   std::vector<float> af_inf = af;
   af_inf[0]                 = std::numeric_limits<float>::infinity();
   std::vector<float> bf_fin = { 1.0f, 2.0f, 3.0f, 4.0f };
   xf.assign( 2, -1.0f );
   EXPECT_EQ( US_Nnls::solve( af_inf.data(), 4, 4, 2, bf_fin.data(), xf.data(), &rf ), 0 );
   EXPECT_TRUE( std::isfinite( xf[0] ) );
   EXPECT_TRUE( std::isfinite( xf[1] ) );
}

TEST( USNnls, ForcedItmaxNsetpEqualsMAndAbort )
{
   std::mt19937                           gen( 20261231u );
   std::uniform_real_distribution<double> uni( -1.0, 1.0 );

   // Test itmax on both m <= 32 (including nsetp == m underdetermined) and m > 32.
   for ( auto mn : { std::make_pair( 10, 20 ), std::make_pair( 20, 40 ), std::make_pair( 34, 50 ), std::make_pair( 40, 15 ) } )
   {
      const int m         = mn.first;
      const int n         = mn.second;
      int       hit_itmax = 0;
      SCOPED_TRACE( ::testing::Message() << "m=" << m << " n=" << n );

      for ( int trial = 0; trial < 30; trial++ )
      {
         std::vector<double> a( static_cast<size_t>( m ) * n );
         std::vector<double> b( m );
         for ( double& v : a )
         {
            v = uni( gen );
         }
         for ( double& v : b )
         {
            v = uni( gen );
         }

         std::vector<double> xopt( n, 0.0 );
         double              ropt = 0.0;
         ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b.data(), xopt.data(), &ropt ), 0 );

         for ( int itmax = 1; itmax <= 3 * n; itmax++ )
         {
            std::vector<double> x( n, -1.0 );
            double              rnorm = -1.0;
            const int rc = US_Nnls::solve( a.data(), m, m, n, b.data(), x.data(), &rnorm, nullptr, nullptr, nullptr, itmax );
            ASSERT_TRUE( rc == 0 || rc == 1 );
            const double exact_rn = compute_residual_norm( a, m, m, n, b, x );
            EXPECT_NEAR( rnorm, exact_rn, 1e-10 );
            for ( double v : x )
            {
               EXPECT_GE( v, 0.0 );
            }
            if ( rc == 0 )
            {
               EXPECT_NEAR( rnorm, ropt, 1e-11 );
               break;
            }
            EXPECT_GE( rnorm, ropt - 1e-10 );
            hit_itmax++;
         }
      }
      EXPECT_GT( hit_itmax, 0 );
   }

   // Pre-set abort_flag on both m <= 32 and m > 32
   for ( int m : { 12, 40 } )
   {
      const int           n = 15;
      std::vector<double> a( static_cast<size_t>( m ) * n );
      std::vector<double> b( m );
      for ( double& v : a )
      {
         v = uni( gen );
      }
      for ( double& v : b )
      {
         v = uni( gen );
      }
      std::atomic<bool>   abort_flag{ true };
      std::vector<double> xab( n, -1.0 );
      double              rab = -1.0;
      EXPECT_EQ( US_Nnls::solve( a.data(), m, m, n, b.data(), xab.data(), &rab, nullptr, nullptr, nullptr, 0, &abort_flag ), 3 );
      EXPECT_NEAR( rab, compute_residual_norm( a, m, m, n, b, xab ), 1e-12 );
   }

   // Mid-solve abort_flag check on a larger solve
   {
      const int           m = 10000;
      const int           n = 80;
      std::vector<double> a( static_cast<size_t>( m ) * n );
      std::vector<double> b( m );
      for ( double& v : a )
      {
         v = uni( gen );
      }
      for ( double& v : b )
      {
         v = uni( gen );
      }
      std::atomic<bool> abort_flag{ false };
      std::thread       aborter(
         [&]()
         {
            std::this_thread::sleep_for( std::chrono::milliseconds( 2 ) );
            abort_flag.store( true, std::memory_order_relaxed );
         } );
      std::vector<double> xab( n, -1.0 );
      double              rab = -1.0;
      const int rc = US_Nnls::solve( a.data(), m, m, n, b.data(), xab.data(), &rab, nullptr, nullptr, nullptr, 0, &abort_flag );
      aborter.join();
      ASSERT_TRUE( rc == 3 || rc == 0 );
      for ( double v : xab )
      {
         EXPECT_GE( v, 0.0 );
      }
      EXPECT_NEAR( rab, compute_residual_norm( a, m, m, n, b, xab ), 1e-10 );
   }
}

namespace
{
// NNLS(A*D, b) = D^-1 NNLS(A, b) for a positive diagonal D.  Solve the
// well-scaled problem, then one whose columns differ by up to 2^900.
template <typename T> void check_column_scaling( int m, int n, const std::vector<int>& exponents, double tol, uint32_t seed )
{
   std::mt19937                     gen( seed );
   std::normal_distribution<double> gauss( 0.0, 1.0 );
   std::vector<T>                   a( static_cast<size_t>( m ) * n );
   std::vector<T>                   b( m );
   for ( T& v : a )
   {
      // positive entries keep b out of the cone, so the solution is unique
      const double g = gauss( gen );
      v              = static_cast<T>( ( n > m ) ? std::fabs( g ) : g );
   }
   for ( T& v : b )
   {
      v = static_cast<T>( gauss( gen ) );
   }

   std::vector<T> x0( n ), w0( n );
   double         r0 = 0.0;
   ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b.data(), x0.data(), &r0, w0.data() ), 0 );

   std::vector<int> e( n );
   std::vector<T>   as = a;
   for ( int j = 0; j < n; j++ )
   {
      e[j] = exponents[j % exponents.size()];
      for ( int i = 0; i < m; i++ )
      {
         as[static_cast<size_t>( j ) * m + i] = std::ldexp( a[static_cast<size_t>( j ) * m + i], e[j] );
      }
   }

   std::vector<T> x( n ), w( n );
   double         r = 0.0;
   ASSERT_EQ( US_Nnls::solve( as.data(), m, m, n, b.data(), x.data(), &r, w.data() ), 0 );
   EXPECT_NEAR( r, r0, tol * ( 1.0 + r0 ) );
   for ( int j = 0; j < n; j++ )
   {
      SCOPED_TRACE( ::testing::Message() << "col " << j << " scale 2^" << e[j] );
      const double x_unit = static_cast<double>( std::ldexp( x[j], e[j] ) );
      EXPECT_NEAR( x_unit, x0[j], tol * ( 1.0 + x0[j] ) );
      const double w_unit = std::ldexp( static_cast<double>( w[j] ), -e[j] );
      EXPECT_NEAR( w_unit, w0[j], 100.0 * tol );
   }
}
} // namespace

TEST( USNnls, MixedColumnScales )
{
   const std::vector<std::pair<int, int>> dims = {
      { 8, 2 }, { 8, 8 }, { 16, 16 }, { 17, 20 }, { 20, 80 }, { 32, 32 }, { 33, 33 }, { 40, 30 },
   };
   const std::vector<std::vector<int>> scales = {
      { 300, -300 }, { 70, -470 }, { 0, -600 }, { 500, 500 }, { -300, 0, 300 }, { 0, 100, -100 },
   };
   uint32_t seed = 20270101;
   for ( const auto& mn : dims )
   {
      for ( const auto& sc : scales )
      {
         SCOPED_TRACE( ::testing::Message() << "m=" << mn.first << " n=" << mn.second << " scales " << sc[0] << "," << sc[1] );
         check_column_scaling<double>( mn.first, mn.second, sc, 1e-9, ++seed );
      }
      SCOPED_TRACE( ::testing::Message() << "float m=" << mn.first << " n=" << mn.second );
      check_column_scaling<float>( mn.first, mn.second, { 90, -90 }, 1e-4, ++seed );
   }
}

TEST( USNnls, OrthogonalColumnsOfVeryDifferentScale )
{
   for ( int m : { 8, 40 } )
   {
      for ( auto e : { std::make_pair( 300, -300 ), std::make_pair( 70, -470 ), std::make_pair( 0, -600 ) } )
      {
         SCOPED_TRACE( ::testing::Message() << "m=" << m << " 2^" << e.first << " 2^" << e.second );
         std::vector<double> a( static_cast<size_t>( m ) * 2, 0.0 );
         std::vector<double> b( m, 0.0 );
         a[0]     = std::ldexp( 1.0, e.first );
         a[m + 1] = std::ldexp( 1.0, e.second );
         b[0]     = 2.0 * a[0];
         b[1]     = 3.0 * a[m + 1];
         std::vector<double> x( 2, -1.0 );
         double              r = -1.0;
         ASSERT_EQ( US_Nnls::solve( a.data(), m, m, 2, b.data(), x.data(), &r ), 0 );
         EXPECT_EQ( x[0], 2.0 );
         EXPECT_EQ( x[1], 3.0 );
      }
   }
}

TEST( USNnls, AbortAlreadySetWithDegenerateData )
{
   const double      qnan = std::numeric_limits<double>::quiet_NaN();
   const double      inf  = std::numeric_limits<double>::infinity();
   std::atomic<bool> abort_flag{ true };

   for ( int m : { 4, 40 } )
   {
      const std::vector<double> ones( static_cast<size_t>( m ) * 2, 1.0 );
      const std::vector<double> zeros( static_cast<size_t>( m ) * 2, 0.0 );
      std::vector<double>       anan = ones;
      anan[1]                        = qnan;
      const std::vector<double> bone( m, 1.0 );
      const std::vector<double> bzero( m, 0.0 );
      std::vector<double>       bnan = bone;
      bnan[1]                        = qnan;
      std::vector<double> binf       = bone;
      binf[1]                        = inf;

      const std::vector<std::pair<std::vector<double>, std::vector<double>>> cases = {
         { ones, bzero }, { ones, bnan }, { ones, binf }, { zeros, bone }, { anan, bone },
      };
      for ( size_t k = 0; k < cases.size(); k++ )
      {
         SCOPED_TRACE( ::testing::Message() << "m=" << m << " case " << k );
         std::vector<double> a = cases[k].first;
         std::vector<double> b = cases[k].second;
         std::vector<double> x( 2, -1.0 );
         double              r = -1.0;
         EXPECT_EQ( US_Nnls::solve( a.data(), m, m, 2, b.data(), x.data(), &r, nullptr, nullptr, nullptr, 0, &abort_flag ), 3 );
         EXPECT_EQ( x[0], 0.0 );
         EXPECT_EQ( x[1], 0.0 );
         const double bnorm = compute_residual_norm( a, m, m, 0, b, x );
         if ( std::isnan( bnorm ) )
         {
            EXPECT_TRUE( std::isnan( r ) );
         }
         else if ( std::isfinite( bnorm ) )
         {
            EXPECT_NEAR( r, bnorm, 1e-12 );
         }
         else
         {
            EXPECT_FALSE( std::isfinite( r ) );
         }
      }
   }
}

TEST( USNnls, NonFiniteBAndColumns )
{
   const double qnan = std::numeric_limits<double>::quiet_NaN();
   const double inf  = std::numeric_limits<double>::infinity();

   for ( int m : { 4, 40 } )
   {
      SCOPED_TRACE( ::testing::Message() << "m=" << m );
      std::vector<double> a( static_cast<size_t>( m ) * 2 );
      for ( int i = 0; i < m; i++ )
      {
         a[i]     = 1.0 + i;
         a[m + i] = 1.0 + ( i % 3 );
      }

      for ( double bad : { qnan, inf, -inf } )
      {
         std::vector<double> b( m, 1.0 );
         b[1] = bad;
         std::vector<double> x( 2, -1.0 ), w( 2, 0.0 );
         double              r = 0.0;
         EXPECT_EQ( US_Nnls::solve( a.data(), m, m, 2, b.data(), x.data(), &r, w.data() ), 0 );
         EXPECT_EQ( x[0], 0.0 ) << bad;
         EXPECT_EQ( x[1], 0.0 ) << bad;
         if ( std::isnan( bad ) )
         {
            EXPECT_TRUE( std::isnan( w[0] ) );
            EXPECT_TRUE( std::isnan( w[1] ) );
         }
      }

      // a column that is not finite must not keep the other one from being solved
      for ( double bad : { qnan, inf, -inf } )
      {
         for ( int e : { 0, -300 } )
         {
            std::vector<double> an = a;
            std::vector<double> b( m );
            for ( int i = 0; i < m; i++ )
            {
               an[m + i] = std::ldexp( a[m + i], e );
               b[i]      = 2.0 * a[m + i];
            }
            an[1] = bad;
            std::vector<double> x( 2, -1.0 );
            double              r = -1.0;
            EXPECT_EQ( US_Nnls::solve( an.data(), m, m, 2, b.data(), x.data(), &r ), 0 );
            EXPECT_EQ( x[0], 0.0 ) << bad;
            EXPECT_NEAR( std::ldexp( x[1], e ), 2.0, 1e-12 ) << bad << " 2^" << e;
         }
      }
   }
}

TEST( USNnls, DualsAreComparedInTheUnitsOfA )
{
   // Column 0 is scaled inside the solver:  its dual there is 0.5, in the units of A 2^100
   std::vector<double> a( 8, 0.0 );
   a[0]                  = std::ldexp( 1.0, 100 );
   a[4 + 1]              = 1.0;
   std::vector<double> b = { 1.0, 4.0, 0.0, 0.0 };
   std::vector<double> x( 2, -1.0 );
   std::vector<int>    index( 2, -1 );
   double              r = -1.0;

   ASSERT_EQ( US_Nnls::solve( a.data(), 4, 4, 2, b.data(), x.data(), &r, nullptr, nullptr, index.data() ), 0 );
   EXPECT_EQ( index[0], 0 ); // the first column to enter
   EXPECT_EQ( x[0], std::ldexp( 1.0, -100 ) );
   EXPECT_EQ( x[1], 4.0 );
}


namespace
{
template <typename T>
void expect_simd_scalar_bit_identical( const std::vector<T>& a, int a_dim1, int m, int n, const std::vector<T>& b, bool check_w )
{
   const std::vector<US_Nnls::Simd> modes = available_simd_modes();
   ASSERT_GE( modes.size(), 1u );

   std::vector<T> x_ref( n, T( 0 ) );
   std::vector<T> w_ref( n, T( 0 ) );
   std::vector<T> a_ref  = a;
   std::vector<T> b_ref  = b;
   double         r_ref  = -1.0;
   int            rc_ref = -1;
   {
      SimdGuard g( US_Nnls::Simd::Scalar );
      rc_ref = US_Nnls::solve( a_ref.data(), a_dim1, m, n, b_ref.data(), x_ref.data(), &r_ref, check_w ? w_ref.data() : nullptr );
   }
   EXPECT_EQ( a_ref, a );
   EXPECT_EQ( b_ref, b );

   for ( US_Nnls::Simd mode : modes )
   {
      if ( mode == US_Nnls::Simd::Scalar )
      {
         continue;
      }
      SCOPED_TRACE( static_cast<int>( mode ) );
      std::vector<T> x_cur( n, T( 0 ) );
      std::vector<T> w_cur( n, T( 0 ) );
      std::vector<T> a_cur  = a;
      std::vector<T> b_cur  = b;
      double         r_cur  = -1.0;
      int            rc_cur = -1;
      {
         SimdGuard g( mode );
         rc_cur =
            US_Nnls::solve( a_cur.data(), a_dim1, m, n, b_cur.data(), x_cur.data(), &r_cur, check_w ? w_cur.data() : nullptr );
      }
      EXPECT_EQ( rc_cur, rc_ref );
      EXPECT_EQ( std::memcmp( x_cur.data(), x_ref.data(), static_cast<size_t>( n ) * sizeof( T ) ), 0 );
      EXPECT_EQ( std::memcmp( &r_cur, &r_ref, sizeof( double ) ), 0 );
      if ( check_w )
      {
         EXPECT_EQ( std::memcmp( w_cur.data(), w_ref.data(), static_cast<size_t>( n ) * sizeof( T ) ), 0 );
      }
      EXPECT_EQ( a_cur, a );
      EXPECT_EQ( b_cur, b );
   }
}
} // namespace

TEST( USNnls, LargeSlabAndColumnGroups )
{
   // Crosses both the 128 KB double-residual slab boundary (16384 double rows,
   // so m = 33000 and 66000 span multiple slabs) and nnls_dual_col_group (64),
   // with non-zero entries in BOTH slabs.
   const int n = 132;
   {
      const int                              m = 33000;
      std::vector<double>                    a( static_cast<size_t>( m ) * n, 0.0 );
      std::vector<double>                    b( m, 0.0 );
      std::mt19937                           gen( 2026 );
      std::uniform_real_distribution<double> u( 0.0, 1.0 );
      for ( int j = 0; j < n; j++ )
      {
         const int start = ( j * 250 ) % ( m - 1024 );
         for ( int i = 0; i < 1024; i++ )
         {
            a[static_cast<size_t>( j ) * m + start + i] = 0.1 + u( gen );
         }
      }
      // Guarantee non-zero entries in slab 2 (row >= 32768) for active columns
      for ( int j : { 3, 29, 71, 118 } )
      {
         a[static_cast<size_t>( j ) * m + 32800 + j] = 0.5;
         for ( int i = 0; i < m; i++ )
         {
            b[i] += 0.5 * a[static_cast<size_t>( j ) * m + i];
         }
      }
      expect_simd_scalar_bit_identical( a, m, m, n, b, true );
   }
   {
      const int                             m = 66000;
      std::vector<float>                    a( static_cast<size_t>( m ) * n, 0.0f );
      std::vector<float>                    b( m, 0.0f );
      std::mt19937                          gen( 2027 );
      std::uniform_real_distribution<float> u( 0.0f, 1.0f );
      for ( int j = 0; j < n; j++ )
      {
         const int start = ( j * 505 ) % ( m - 1024 );
         for ( int i = 0; i < 1024; i++ )
         {
            a[static_cast<size_t>( j ) * m + start + i] = 0.1f + u( gen );
         }
      }
      // Guarantee non-zero entries in slab 2 (row >= 65536) for active columns
      for ( int j : { 3, 29, 71, 118 } )
      {
         a[static_cast<size_t>( j ) * m + 65600 + j] = 0.5f;
         for ( int i = 0; i < m; i++ )
         {
            b[i] += 0.5f * a[static_cast<size_t>( j ) * m + i];
         }
      }
      expect_simd_scalar_bit_identical( a, m, m, n, b, true );
   }
}

TEST( USNnls, SimdModeSwitchRoundTrip )
{
   SimdGuard guard( US_Nnls::Simd::Scalar );
   EXPECT_EQ( US_Nnls::active_simd(), US_Nnls::Simd::Scalar );
   EXPECT_NE( US_Nnls::active_simd(), US_Nnls::Simd::Avx );

#if defined( __x86_64__ ) || defined( _M_X64 )
   US_Nnls::set_simd( US_Nnls::Simd::Sse2 );
   EXPECT_EQ( US_Nnls::active_simd(), US_Nnls::Simd::Sse2 );
   EXPECT_NE( US_Nnls::active_simd(), US_Nnls::Simd::Avx );

   US_Nnls::set_simd( US_Nnls::Simd::Avx );
   const US_Nnls::Simd avx_state = US_Nnls::active_simd();
   EXPECT_TRUE( avx_state == US_Nnls::Simd::Avx || avx_state == US_Nnls::Simd::Sse2 );
   EXPECT_EQ( US_Nnls::active_simd(), avx_state );

   US_Nnls::set_simd( US_Nnls::Simd::Neon );
   EXPECT_EQ( US_Nnls::active_simd(), US_Nnls::Simd::Scalar );
   EXPECT_NE( US_Nnls::active_simd(), US_Nnls::Simd::Avx );

   US_Nnls::set_simd( US_Nnls::Simd::Auto );
   {
      const US_Nnls::Simd auto_state = US_Nnls::active_simd();
      EXPECT_TRUE( auto_state == US_Nnls::Simd::Avx || auto_state == US_Nnls::Simd::Sse2 );
      EXPECT_NE( auto_state, US_Nnls::Simd::AvxFma );
      EXPECT_NE( auto_state, US_Nnls::Simd::Avx512 );
   }

   US_Nnls::set_simd( US_Nnls::Simd::AvxFma );
   const US_Nnls::Simd fma_state = US_Nnls::active_simd();
   EXPECT_TRUE( fma_state == US_Nnls::Simd::AvxFma || fma_state == US_Nnls::Simd::Avx || fma_state == US_Nnls::Simd::Sse2 );
   EXPECT_EQ( US_Nnls::active_simd(), fma_state );

   US_Nnls::set_simd( US_Nnls::Simd::Avx512 );
   const US_Nnls::Simd avx512_state = US_Nnls::active_simd();
   EXPECT_TRUE( avx512_state == US_Nnls::Simd::Avx512 || avx512_state == US_Nnls::Simd::AvxFma ||
                avx512_state == US_Nnls::Simd::Avx || avx512_state == US_Nnls::Simd::Sse2 );
   EXPECT_EQ( US_Nnls::active_simd(), avx512_state );

   US_Nnls::set_simd( US_Nnls::Simd::NeonFma );
   EXPECT_EQ( US_Nnls::active_simd(), US_Nnls::Simd::Scalar );

   US_Nnls::set_simd( US_Nnls::Simd::AutoFast );
   EXPECT_EQ( US_Nnls::active_simd(), avx512_state );
#elif defined( __aarch64__ ) || defined( _M_ARM64 )
   US_Nnls::set_simd( US_Nnls::Simd::Auto );
   EXPECT_EQ( US_Nnls::active_simd(), US_Nnls::Simd::Neon );
   EXPECT_NE( US_Nnls::active_simd(), US_Nnls::Simd::NeonFma );

   US_Nnls::set_simd( US_Nnls::Simd::Neon );
   EXPECT_EQ( US_Nnls::active_simd(), US_Nnls::Simd::Neon );
   EXPECT_NE( US_Nnls::active_simd(), US_Nnls::Simd::Avx );

   US_Nnls::set_simd( US_Nnls::Simd::NeonFma );
   EXPECT_EQ( US_Nnls::active_simd(), US_Nnls::Simd::NeonFma );

   US_Nnls::set_simd( US_Nnls::Simd::AutoFast );
   EXPECT_EQ( US_Nnls::active_simd(), US_Nnls::Simd::NeonFma );

   US_Nnls::set_simd( US_Nnls::Simd::Sse2 );
   EXPECT_EQ( US_Nnls::active_simd(), US_Nnls::Simd::Scalar );
   EXPECT_NE( US_Nnls::active_simd(), US_Nnls::Simd::Avx );

   US_Nnls::set_simd( US_Nnls::Simd::Avx );
   EXPECT_EQ( US_Nnls::active_simd(), US_Nnls::Simd::Scalar );
   EXPECT_NE( US_Nnls::active_simd(), US_Nnls::Simd::Avx );

   US_Nnls::set_simd( US_Nnls::Simd::AvxFma );
   EXPECT_EQ( US_Nnls::active_simd(), US_Nnls::Simd::Scalar );

   US_Nnls::set_simd( US_Nnls::Simd::Avx512 );
   EXPECT_EQ( US_Nnls::active_simd(), US_Nnls::Simd::Scalar );
#endif
}

TEST( USNnls, BitIdenticalAcrossAllSimdPaths )
{
   std::vector<US_Nnls::Simd> modes = { US_Nnls::Simd::Scalar };
#if defined( __x86_64__ ) || defined( _M_X64 )
   modes.push_back( US_Nnls::Simd::Sse2 );
   {
      SimdGuard g( US_Nnls::Simd::Avx );
      if ( US_Nnls::active_simd() == US_Nnls::Simd::Avx )
      {
         modes.push_back( US_Nnls::Simd::Avx );
      }
   }
#elif defined( __aarch64__ ) || defined( _M_ARM64 )
   modes.push_back( US_Nnls::Simd::Neon );
#endif
#if defined( __x86_64__ ) || defined( _M_X64 ) || defined( __aarch64__ ) || defined( _M_ARM64 )
   ASSERT_GE( modes.size(), 2u );
#else
   GTEST_SKIP() << "No SIMD backend available on this architecture";
#endif

   auto check_double = [&]( const char* label, const std::vector<double>& a, int m, int n, const std::vector<double>& b )
   {
      SCOPED_TRACE( label );
      std::vector<double> x_ref( n, 0.0 ), w_ref( n, 0.0 );
      double              r_ref  = 0.0;
      int                 rc_ref = -1;
      {
         SimdGuard g( modes[0] );
         rc_ref = US_Nnls::solve(
            const_cast<double*>( a.data() ), m, m, n, const_cast<double*>( b.data() ), x_ref.data(), &r_ref, w_ref.data() );
      }
      for ( size_t mi = 1; mi < modes.size(); mi++ )
      {
         SCOPED_TRACE( ::testing::Message() << "mode=" << static_cast<int>( modes[mi] ) );
         std::vector<double> x( n, 0.0 ), w( n, 0.0 );
         double              r  = 0.0;
         int                 rc = -1;
         {
            SimdGuard g( modes[mi] );
            rc =
               US_Nnls::solve( const_cast<double*>( a.data() ), m, m, n, const_cast<double*>( b.data() ), x.data(), &r, w.data() );
         }
         ASSERT_EQ( rc, rc_ref );
         EXPECT_EQ( std::memcmp( x.data(), x_ref.data(), x.size() * sizeof( double ) ), 0 );
         EXPECT_EQ( std::memcmp( w.data(), w_ref.data(), w.size() * sizeof( double ) ), 0 );
         EXPECT_EQ( std::memcmp( &r, &r_ref, sizeof( double ) ), 0 );
      }
   };

   auto check_float = [&]( const char* label, const std::vector<float>& a, int m, int n, const std::vector<float>& b )
   {
      SCOPED_TRACE( label );
      std::vector<float> x_ref( n, 0.0f ), w_ref( n, 0.0f );
      double             r_ref  = 0.0;
      int                rc_ref = -1;
      {
         SimdGuard g( modes[0] );
         rc_ref = US_Nnls::solve( a.data(), m, m, n, b.data(), x_ref.data(), &r_ref, w_ref.data() );
      }
      for ( size_t mi = 1; mi < modes.size(); mi++ )
      {
         SCOPED_TRACE( ::testing::Message() << "mode=" << static_cast<int>( modes[mi] ) );
         std::vector<float> x( n, 0.0f ), w( n, 0.0f );
         double             r  = 0.0;
         int                rc = -1;
         {
            SimdGuard g( modes[mi] );
            rc = US_Nnls::solve( a.data(), m, m, n, b.data(), x.data(), &r, w.data() );
         }
         ASSERT_EQ( rc, rc_ref );
         EXPECT_EQ( std::memcmp( x.data(), x_ref.data(), x.size() * sizeof( float ) ), 0 );
         EXPECT_EQ( std::memcmp( w.data(), w_ref.data(), w.size() * sizeof( float ) ), 0 );
         EXPECT_EQ( std::memcmp( &r, &r_ref, sizeof( double ) ), 0 );
      }
   };

   // 1. Odd tails & multi-block double/float sigmoid problems (includes wp != nullptr)
   for ( auto mn : { std::make_pair( 33, 33 ), std::make_pair( 515, 29 ), std::make_pair( 1027, 23 ), std::make_pair( 4503, 27 ) } )
   {
      std::vector<double> ad, bd;
      make_sigmoid_removal_problem( mn.first, mn.second, 20261280u + mn.first, ad, bd );
      check_double( "sigmoid_double", ad, mn.first, mn.second, bd );

      std::vector<float> af( ad.size() ), bf( bd.size() );
      for ( size_t i = 0; i < ad.size(); i++ )
      {
         af[i] = static_cast<float>( ad[i] );
      }
      for ( size_t i = 0; i < bd.size(); i++ )
      {
         bf[i] = static_cast<float>( bd[i] );
      }
      check_float( "sigmoid_float", af, mn.first, mn.second, bf );
   }

   // 2. Column rejections (zero, duplicate, near-duplicate) on m > 32
   {
      const int                              m = 53;
      const int                              n = 11;
      std::vector<double>                    a( static_cast<size_t>( m ) * n, 0.0 );
      std::vector<double>                    b( m, 0.0 );
      std::mt19937                           gen( 20261281u );
      std::uniform_real_distribution<double> uni( -1.0, 1.0 );
      for ( int i = 0; i < m; i++ )
      {
         a[0 * m + i] = uni( gen );
         a[1 * m + i] = uni( gen );
         a[2 * m + i] = 0.0;
         a[3 * m + i] = a[0 * m + i];
         a[4 * m + i] = a[0 * m + i] + a[1 * m + i];
         a[5 * m + i] = a[0 * m + i] * ( 1.0 + 1e-14 );
         for ( int j = 6; j < n; j++ )
         {
            a[static_cast<size_t>( j ) * m + i] = uni( gen );
         }
         b[i] = 0.8 * a[0 * m + i] + 1.1 * a[1 * m + i] + 0.1 * uni( gen );
      }
      check_double( "rejections_double", a, m, n, b );
   }

   // 3. Exact tie multi-removal + interior Givens removal
   {
      std::vector<double> a, b;
      make_exact_tie_multiremoval_problem( 520, 8, 18.0, 1.0, 2.0, a, b );
      check_double( "tie_multiremoval", a, 520, 9, b );

      const int           mi = 41;
      const int           ni = 5;
      std::vector<double> ai( static_cast<size_t>( mi ) * ni, 0.0 );
      std::vector<double> bi( mi, 0.0 );
      ai[0 * mi + 0] = 10.0;
      ai[1 * mi + 1] = 9.0;
      ai[2 * mi + 2] = 8.0;
      ai[3 * mi + 0] = 1.0;
      ai[3 * mi + 3] = 1.0;
      bi[0]          = 1.0;
      bi[1]          = 1.0;
      bi[2]          = 1.0;
      bi[3]          = 2.0;
      check_double( "interior_removal", ai, mi, ni, bi );
   }

   // 4. Subnormals, NaN, and Inf on m > 32
   {
      const int                              m    = 67;
      const int                              n    = 9;
      const double                           qnan = std::numeric_limits<double>::quiet_NaN();
      const double                           inf  = std::numeric_limits<double>::infinity();
      std::mt19937                           gen( 20261282u );
      std::uniform_real_distribution<double> uni( -1.0, 1.0 );
      std::vector<double>                    a( static_cast<size_t>( m ) * n );
      std::vector<double>                    b( m );
      for ( double& v : a )
      {
         v = uni( gen );
      }
      for ( double& v : b )
      {
         v = std::ldexp( uni( gen ), -1050 );
      }
      check_double( "subnormal_b", a, m, n, b );

      for ( double& v : b )
      {
         v = uni( gen );
      }
      std::vector<double> bnan = b;
      bnan[37]                 = qnan;
      check_double( "nan_in_b", a, m, n, bnan );

      std::vector<double> binf = b;
      binf[37]                 = inf;
      check_double( "inf_in_b", a, m, n, binf );

      std::vector<double> anan = a;
      anan[2 * m + 19]         = qnan;
      check_double( "nan_in_a", anan, m, n, b );

      std::vector<double> ainf = a;
      ainf[2 * m + 19]         = -inf;
      check_double( "ninf_in_a", ainf, m, n, b );
   }
}


TEST( USNnls, PreservesInputsReportsBuiltInSolver )
{
   EXPECT_TRUE( US_Nnls::preserves_inputs() );
}

TEST( USNnls, TikhonovInvalidArguments )
{
   double a[8] = { 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0 };
   double b[4] = { 1.0, 2.0, 3.0, 4.0 };
   double x[2] = { -1.0, -1.0 };

   EXPECT_EQ( US_Nnls::solve_tikhonov( nullptr, 4, 4, 2, b, x, 0.5 ), 2 );
   EXPECT_EQ( US_Nnls::solve_tikhonov( a, 4, 4, 2, nullptr, x, 0.5 ), 2 );
   EXPECT_EQ( US_Nnls::solve_tikhonov( a, 4, 4, 2, b, nullptr, 0.5 ), 2 );
   EXPECT_EQ( US_Nnls::solve_tikhonov( a, 3, 4, 2, b, x, 0.5 ), 2 );  // a_dim1 < m_data
   EXPECT_EQ( US_Nnls::solve_tikhonov( a, 4, -1, 2, b, x, 0.5 ), 2 ); // m_data < 0
   EXPECT_EQ( US_Nnls::solve_tikhonov( a, 4, 4, 0, b, x, 0.5 ), 2 );  // n <= 0
   EXPECT_EQ( US_Nnls::solve_tikhonov( a, 4, 4, -2, b, x, 0.5 ), 2 ); // n < 0
   EXPECT_EQ( US_Nnls::solve_tikhonov( a, std::numeric_limits<int>::max(), std::numeric_limits<int>::max(), 1, b, x, 0.5 ),
              2 ); // m_data + n overflow
   EXPECT_EQ( US_Nnls::solve_tikhonov( a, std::numeric_limits<int>::max() - 1, std::numeric_limits<int>::max() - 1, 2, b, x, 0.5 ),
              2 ); // m_data + n overflow
}

TEST( USNnls, TikhonovVirtualRowsBitIdenticalToPaddedMatrix )
{
   const std::vector<std::pair<int, int>> shapes = {
      { 10, 4 },   // m_data + n = 14 <= 16 (small-m fast frame)
      { 20, 9 },   // m_data + n = 29 <= 32 (small-m larger frame)
      { 120, 15 }, // Lazy-QR main path
   };
   const std::vector<double> alphas = {
      -1.5, 0.0, 0.25, 3.5, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN(),
   };

   for ( const auto& shape : shapes )
   {
      const int                        m_data = shape.first;
      const int                        n      = shape.second;
      const int                        m_tot  = m_data + n;
      const int                        a_dim1 = m_data + 5; // extra ignored rows with sentinels
      std::mt19937                     rng( static_cast<uint32_t>( 0x71400000u + m_data * 17u + n ) );
      std::normal_distribution<double> dist( 0.0, 1.0 );

      std::vector<double>              a_data( static_cast<size_t>( a_dim1 ) * n, std::numeric_limits<double>::quiet_NaN() );
      std::vector<double>              a_pad( static_cast<size_t>( m_tot ) * n, 0.0 );
      std::vector<double>              b_unpadded( m_data, 0.0 );
      std::vector<double>              b_pad( m_tot, 0.0 );

      for ( int j = 0; j < n; j++ )
      {
         for ( int i = 0; i < m_data; i++ )
         {
            const double val                              = dist( rng );
            a_data[static_cast<size_t>( j ) * a_dim1 + i] = val;
            a_pad[static_cast<size_t>( j ) * m_tot + i]   = val;
         }
         // Populate ignored rows [m_data .. a_dim1 - 1] with non-zero sentinels
         a_data[static_cast<size_t>( j ) * a_dim1 + m_data] = 1e150;
         if ( m_data + 1 < a_dim1 )
         {
            a_data[static_cast<size_t>( j ) * a_dim1 + m_data + 1] = std::numeric_limits<double>::infinity();
         }
      }
      for ( int i = 0; i < m_data; i++ )
      {
         const double val = dist( rng );
         b_unpadded[i]    = val;
         b_pad[i]         = val;
      }

      for ( const double alpha : alphas )
      {
         for ( int j = 0; j < n; j++ )
         {
            a_pad[static_cast<size_t>( j ) * m_tot + m_data + j] = alpha;
         }

         std::vector<double> x_tik_avx( n, -1.0 ), w_tik_avx( n, -1.0 );
         std::vector<double> x_tik_sca( n, -1.0 ), w_tik_sca( n, -1.0 );
         std::vector<double> x_pad_avx( n, -1.0 ), w_pad_avx( n, -1.0 );
         std::vector<double> a_pad_copy = a_pad;
         std::vector<double> b_pad_copy = b_pad;
         double              rn_tik_avx = -1.0, rn_tik_sca = -1.0, rn_pad_avx = -1.0;

         int                 rc_tik_avx = 0, rc_tik_sca = 0, rc_pad_avx = 0;
         {
            SimdGuard g( US_Nnls::Simd::Avx );
            rc_tik_avx = US_Nnls::solve_tikhonov(
               a_data.data(), a_dim1, m_data, n, b_unpadded.data(), x_tik_avx.data(), alpha, &rn_tik_avx, w_tik_avx.data() );
            rc_pad_avx = US_Nnls::solve(
               a_pad_copy.data(), m_tot, m_tot, n, b_pad_copy.data(), x_pad_avx.data(), &rn_pad_avx, w_pad_avx.data() );
         }
         {
            SimdGuard g( US_Nnls::Simd::Scalar );
            rc_tik_sca = US_Nnls::solve_tikhonov(
               a_data.data(), a_dim1, m_data, n, b_unpadded.data(), x_tik_sca.data(), alpha, &rn_tik_sca, w_tik_sca.data() );
         }

         ASSERT_EQ( rc_tik_avx, rc_pad_avx ) << m_data << "x" << n << " alpha=" << alpha;
         EXPECT_EQ( rc_tik_sca, rc_tik_avx ) << m_data << "x" << n << " alpha=" << alpha;

         if ( std::isnan( rn_pad_avx ) )
         {
            EXPECT_TRUE( std::isnan( rn_tik_avx ) );
            EXPECT_TRUE( std::isnan( rn_tik_sca ) );
         }
         else
         {
            EXPECT_EQ( std::memcmp( &rn_tik_avx, &rn_pad_avx, sizeof( double ) ), 0 );
            EXPECT_EQ( std::memcmp( &rn_tik_avx, &rn_tik_sca, sizeof( double ) ), 0 );
         }

         for ( int j = 0; j < n; j++ )
         {
            auto expect_same = [&]( double lhs, double rhs, const char* what )
            {
               if ( std::isnan( rhs ) )
               {
                  EXPECT_TRUE( std::isnan( lhs ) ) << what << " " << m_data << "x" << n << " alpha=" << alpha << " j=" << j;
               }
               else
               {
                  EXPECT_EQ( std::memcmp( &lhs, &rhs, sizeof( double ) ), 0 )
                     << what << " " << m_data << "x" << n << " alpha=" << alpha << " j=" << j;
               }
            };
            expect_same( x_tik_avx[j], x_pad_avx[j], "x tik/pad" );
            expect_same( w_tik_avx[j], w_pad_avx[j], "w tik/pad" );
            expect_same( x_tik_avx[j], x_tik_sca[j], "x avx/sca" );
            expect_same( w_tik_avx[j], w_tik_sca[j], "w avx/sca" );
         }
      }
   }
}


TEST( USNnls, WarmStartMatchesColdStartAndHandlesBadSeeds )
{
   std::mt19937                           rng( 424242 );
   std::uniform_real_distribution<double> dist( -1.0, 1.0 );
   std::uniform_real_distribution<double> pos( 0.2, 2.0 );

   for ( int m : { 24, 120 } )
   {
      const int           n = 30;
      std::vector<double> a( static_cast<size_t>( m ) * n );
      for ( int j = 0; j < n; j++ )
      {
         for ( int i = 0; i < m; i++ )
         {
            a[static_cast<size_t>( j ) * m + i] = dist( rng );
         }
      }
      // Make column 5 an exact duplicate of column 2 (dependent column test).
      std::copy_n( a.data() + static_cast<size_t>( 2 ) * m, m, a.data() + static_cast<size_t>( 5 ) * m );

      std::vector<double> b( m, 0.0 );
      for ( int j : { 2, 7, 11, 14, 19, 25 } )
      {
         const double c = pos( rng );
         for ( int i = 0; i < m; i++ )
         {
            b[i] += c * a[static_cast<size_t>( j ) * m + i];
         }
      }
      for ( int i = 0; i < m; i++ )
      {
         b[i] += 0.05 * dist( rng );
      }

      std::vector<double> x_cold( n, 0.0 ), w_cold( n, 0.0 );
      double              r_cold = 0.0;
      ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b.data(), x_cold.data(), &r_cold, w_cold.data() ), 0 );

      std::vector<int> opt_seed;
      for ( int j = 0; j < n; j++ )
      {
         if ( x_cold[j] > 0.0 )
         {
            opt_seed.push_back( j );
         }
      }

      std::vector<int> bad_seed = { -5, 9999, 2, 2, 5, 0, 1, 3, 2, 29, n };
      bad_seed.insert( bad_seed.end(), opt_seed.begin(), opt_seed.end() );

      std::vector<std::vector<int>> seeds = { {}, opt_seed, bad_seed, { -1, n, n + 10 }, { 2, 5, 2, 5 } };
      for ( size_t s = 0; s < seeds.size(); s++ )
      {
         SCOPED_TRACE( ::testing::Message() << "m=" << m << " seed_case=" << s );
         US_Nnls::Options opts;
         opts.initial_active = seeds[s].empty() ? nullptr : seeds[s].data();
         opts.initial_nsetp  = static_cast<int>( seeds[s].size() );

         std::vector<double> x_warm( n, 0.0 ), w_warm( n, 0.0 );
         double              r_warm = 0.0;
         ASSERT_EQ( US_Nnls::solve(
                       a.data(), m, m, n, b.data(), x_warm.data(), &r_warm, w_warm.data(), nullptr, nullptr, 0, nullptr, opts ),
                    0 );

         EXPECT_NEAR( r_warm, r_cold, 1e-11 * ( 1.0 + r_cold ) );
         const double res_warm = compute_residual_norm( a, m, m, n, b, x_warm );
         EXPECT_NEAR( r_warm, res_warm, 1e-11 * ( 1.0 + r_cold ) );
         for ( int j = 0; j < n; j++ )
         {
            EXPECT_GE( x_warm[j], 0.0 );
            EXPECT_NEAR( x_warm[j], x_cold[j], 1e-11 * ( 1.0 + x_cold[j] ) );
         }
      }
   }
}

TEST( USNnls, WarmStartReducesOuterIterationsOnPerturbedB )
{
   std::mt19937                           rng( 1337 );
   std::uniform_real_distribution<double> dist( -1.0, 1.0 );
   std::uniform_real_distribution<double> pos( 0.5, 2.0 );

   const int                              m = 1000;
   const int                              n = 80;
   std::vector<double>                    a( static_cast<size_t>( m ) * n );
   for ( auto& v : a )
   {
      v = dist( rng );
   }

   std::vector<double> b( m, 0.0 );
   for ( int j = 0; j < 20; j++ )
   {
      const double c = pos( rng );
      for ( int i = 0; i < m; i++ )
      {
         b[i] += c * a[static_cast<size_t>( j * 4 ) * m + i];
      }
   }

   // Model MC iteration k -> k+1: solve on noisy b_mc1, then warm-start b_mc2 = b_mc1 + small delta.
   std::vector<double> b_mc1 = b;
   for ( int i = 0; i < m; i++ )
   {
      b_mc1[i] += 0.05 * dist( rng );
   }

   std::vector<double> x_cold( n, 0.0 ), w_cold( n, 0.0 );
   double              r_cold = 0.0;
   ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b_mc1.data(), x_cold.data(), &r_cold, w_cold.data() ), 0 );
   const int        cold_iters = US_Nnls::last_outer_iters();

   std::vector<int> seed;
   for ( int j = 0; j < n; j++ )
   {
      if ( x_cold[j] > 0.0 )
      {
         seed.push_back( j );
      }
   }
   ASSERT_GE( static_cast<int>( seed.size() ), 10 );

   std::vector<double> b_pert = b_mc1;
   for ( int i = 0; i < m; i++ )
   {
      b_pert[i] += 0.001 * dist( rng );
   }

   std::vector<double> x_ref( n, 0.0 ), w_ref( n, 0.0 );
   double              r_ref = 0.0;
   ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b_pert.data(), x_ref.data(), &r_ref, w_ref.data() ), 0 );
   const int        cold_pert_iters = US_Nnls::last_outer_iters();

   US_Nnls::Options opts;
   opts.initial_active = seed.data();
   opts.initial_nsetp  = static_cast<int>( seed.size() );
   std::vector<double> x_warm( n, 0.0 ), w_warm( n, 0.0 );
   double              r_warm = 0.0;
   ASSERT_EQ(
      US_Nnls::solve( a.data(), m, m, n, b_pert.data(), x_warm.data(), &r_warm, w_warm.data(), nullptr, nullptr, 0, nullptr, opts ),
      0 );
   const int warm_iters = US_Nnls::last_outer_iters();

   EXPECT_GT( cold_iters, 10 );
   EXPECT_GT( cold_pert_iters, 3 * warm_iters ) << "cold_pert_iters=" << cold_pert_iters << " warm_iters=" << warm_iters;
   EXPECT_NEAR( r_warm, r_ref, 1e-11 * ( 1.0 + r_ref ) );
   for ( int j = 0; j < n; j++ )
   {
      EXPECT_NEAR( x_warm[j], x_ref[j], 1e-11 * ( 1.0 + x_ref[j] ) );
   }
   RecordProperty( "cold_pert_iters", cold_pert_iters );
   RecordProperty( "warm_iters", warm_iters );
}

TEST( USNnls, WarmStartFloatMatchesColdStart )
{
   std::mt19937                           rng( 777 );
   std::uniform_real_distribution<double> dist( -1.0, 1.0 );
   std::uniform_real_distribution<double> pos( 0.2, 2.0 );

   const int                              m = 120;
   const int                              n = 30;
   std::vector<float>                     a( static_cast<size_t>( m ) * n );
   for ( auto& v : a )
   {
      v = static_cast<float>( dist( rng ) );
   }
   std::vector<float> b( m, 0.0f );
   for ( int j : { 1, 6, 12, 18, 24 } )
   {
      const float c = static_cast<float>( pos( rng ) );
      for ( int i = 0; i < m; i++ )
      {
         b[i] += c * a[static_cast<size_t>( j ) * m + i];
      }
   }

   std::vector<float> x_cold( n, 0.0f ), w_cold( n, 0.0f );
   double             r_cold = 0.0;
   ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b.data(), x_cold.data(), &r_cold, w_cold.data() ), 0 );

   std::vector<int> seed;
   for ( int j = 0; j < n; j++ )
   {
      if ( x_cold[j] > 0.0f )
      {
         seed.push_back( j );
      }
   }
   seed.push_back( -3 );
   seed.push_back( n + 5 );

   US_Nnls::Options opts;
   opts.initial_active = seed.data();
   opts.initial_nsetp  = static_cast<int>( seed.size() );
   std::vector<float> x_warm( n, 0.0f ), w_warm( n, 0.0f );
   double             r_warm = 0.0;
   ASSERT_EQ(
      US_Nnls::solve( a.data(), m, m, n, b.data(), x_warm.data(), &r_warm, w_warm.data(), nullptr, nullptr, 0, nullptr, opts ), 0 );

   EXPECT_NEAR( r_warm, r_cold, 1e-5 * ( 1.0 + r_cold ) );
   for ( int j = 0; j < n; j++ )
   {
      EXPECT_GE( x_warm[j], 0.0f );
      EXPECT_NEAR( x_warm[j], x_cold[j], 1e-5 * ( 1.0f + x_cold[j] ) );
   }
}

TEST( USNnls, WarmStartRespectsAbortFlag )
{
   std::mt19937                           rng( 555 );
   std::uniform_real_distribution<double> dist( -1.0, 1.0 );

   const int                              m = 80;
   const int                              n = 20;
   std::vector<double>                    a( static_cast<size_t>( m ) * n );
   for ( auto& v : a )
   {
      v = dist( rng );
   }
   std::vector<double> b( m, 0.0 );
   std::vector<int>    full_seed;
   for ( int j = 0; j < n; j++ )
   {
      full_seed.push_back( j );
      for ( int i = 0; i < m; i++ )
      {
         b[i] += 1.0 * a[static_cast<size_t>( j ) * m + i];
      }
   }

   std::atomic<bool> abort_flag( true );
   US_Nnls::Options  opts;
   opts.initial_active = full_seed.data();
   opts.initial_nsetp  = static_cast<int>( full_seed.size() );
   std::vector<double> x( n, -1.0 );
   double              r = -1.0;

   EXPECT_EQ( US_Nnls::solve( a.data(), m, m, n, b.data(), x.data(), &r, nullptr, nullptr, nullptr, 0, &abort_flag, opts ), 3 );
   for ( int j = 0; j < n; j++ )
   {
      EXPECT_EQ( x[j], 0.0 );
   }
}

TEST( USNnls, LastOuterItersResetsOnSmallMAndInvalidArgs )
{
   // First run a large-m solve so nnls_last_outer_iters() is non-zero.
   const int           m_big = 60, n_big = 8;
   std::vector<double> a_big( static_cast<size_t>( m_big ) * n_big, 0.0 );
   std::vector<double> b_big( m_big, 1.0 ), x_big( n_big, 0.0 );
   for ( int j = 0; j < n_big; j++ )
   {
      a_big[static_cast<size_t>( j ) * m_big + j] = 1.0;
   }
   ASSERT_EQ( US_Nnls::solve( a_big.data(), m_big, m_big, n_big, b_big.data(), x_big.data() ), 0 );
   EXPECT_GT( US_Nnls::last_outer_iters(), 0 );

   // Invalid-args call must reset nnls_last_outer_iters() to 0.
   EXPECT_EQ( US_Nnls::solve( static_cast<double*>( nullptr ), 1, 0, 0, nullptr, nullptr ), 2 );
   EXPECT_EQ( US_Nnls::last_outer_iters(), 0 );

   // Small-m (<= 32) call must record its own outer_iters.
   const int           m_sm = 8, n_sm = 4;
   std::vector<double> a_sm( static_cast<size_t>( m_sm ) * n_sm, 0.0 );
   std::vector<double> b_sm( m_sm, 1.0 ), x_sm( n_sm, 0.0 );
   for ( int j = 0; j < n_sm; j++ )
   {
      a_sm[static_cast<size_t>( j ) * m_sm + j] = 1.0;
   }
   ASSERT_EQ( US_Nnls::solve( a_sm.data(), m_sm, m_sm, n_sm, b_sm.data(), x_sm.data() ), 0 );
   EXPECT_EQ( US_Nnls::last_outer_iters(), n_sm );
}

TEST( USNnls, Math2ForwardingMatchesBitIdenticallyAndPreservesInputs )
{
   const int                              m = 128;
   const int                              n = 24;
   std::mt19937                           gen( 4242 );
   std::uniform_real_distribution<double> ud( -1.0, 1.0 );
   std::vector<double>                    ad( static_cast<size_t>( m ) * n );
   std::vector<double>                    bd( m );
   for ( auto& v : ad )
   {
      v = ud( gen );
   }
   for ( auto& v : bd )
   {
      v = ud( gen );
   }

   std::vector<double> ad1 = ad, bd1 = bd, xd1( n, 0.0 ), wd1( n, 0.0 );
   std::vector<double> ad2 = ad, bd2 = bd, xd2( n, 0.0 ), wd2( n, 0.0 );
   double              rd1 = 0.0, rd2 = 0.0;
   const int           rc1 = US_Nnls::solve( ad1.data(), m, m, n, bd1.data(), xd1.data(), &rd1, wd1.data() );
   const int           rc2 = US_Math2::nnls( ad2.data(), m, m, n, bd2.data(), xd2.data(), &rd2, wd2.data() );
   EXPECT_EQ( rc1, 0 );
   EXPECT_EQ( rc2, rc1 );
   EXPECT_EQ( std::memcmp( xd1.data(), xd2.data(), static_cast<size_t>( n ) * sizeof( double ) ), 0 );
   EXPECT_EQ( std::memcmp( wd1.data(), wd2.data(), static_cast<size_t>( n ) * sizeof( double ) ), 0 );
   EXPECT_EQ( std::memcmp( &rd1, &rd2, sizeof( double ) ), 0 );
   EXPECT_EQ( ad2, ad );
   EXPECT_EQ( bd2, bd );

   std::vector<float> af( ad.size() ), bf( bd.size() );
   for ( size_t i = 0; i < ad.size(); i++ )
   {
      af[i] = static_cast<float>( ad[i] );
   }
   for ( size_t i = 0; i < bd.size(); i++ )
   {
      bf[i] = static_cast<float>( bd[i] );
   }

   std::vector<float> af1 = af, bf1 = bf, xf1( n, 0.0f ), wf1( n, 0.0f );
   std::vector<float> af2 = af, bf2 = bf, xf2( n, 0.0f ), wf2( n, 0.0f );
   double             rf1 = 0.0, rf2 = 0.0;
   const int          rcf1 = US_Nnls::solve( af1.data(), m, m, n, bf1.data(), xf1.data(), &rf1, wf1.data() );
   const int          rcf2 = US_Math2::nnls( af2.data(), m, m, n, bf2.data(), xf2.data(), &rf2, wf2.data() );
   EXPECT_EQ( rcf1, 0 );
   EXPECT_EQ( rcf2, rcf1 );
   EXPECT_EQ( std::memcmp( xf1.data(), xf2.data(), static_cast<size_t>( n ) * sizeof( float ) ), 0 );
   EXPECT_EQ( std::memcmp( wf1.data(), wf2.data(), static_cast<size_t>( n ) * sizeof( float ) ), 0 );
   EXPECT_EQ( std::memcmp( &rf1, &rf2, sizeof( double ) ), 0 );
   EXPECT_EQ( af2, af );
   EXPECT_EQ( bf2, bf );
}

TEST( USNnls, TikhonovWarmStartBitIdenticalAcrossSimd )
{
   const std::vector<US_Nnls::Simd>       modes  = available_simd_modes();
   const int                              m_data = 160;
   const int                              n      = 32;
   const double                           alpha  = 0.25;
   std::mt19937                           gen( 9001 );
   std::uniform_real_distribution<double> u( 0.0, 1.0 );
   std::vector<double>                    a( static_cast<size_t>( m_data ) * n );
   std::vector<double>                    b( m_data, 0.0 );
   for ( auto& v : a )
   {
      v = u( gen );
   }
   for ( int j : { 2, 9, 17, 25 } )
   {
      for ( int i = 0; i < m_data; i++ )
      {
         b[i] += 0.5 * a[static_cast<size_t>( j ) * m_data + i];
      }
   }
   const int        seed[] = { 2, 9, 17 };
   US_Nnls::Options opts;
   opts.initial_active = seed;
   opts.initial_nsetp  = 3;

   std::vector<double> x_ref( n, 0.0 ), w_ref( n, 0.0 );
   double              r_ref  = 0.0;
   int                 rc_ref = -1;
   {
      SimdGuard g( US_Nnls::Simd::Scalar );
      rc_ref = US_Nnls::solve_tikhonov(
         a.data(), m_data, m_data, n, b.data(), x_ref.data(), alpha, &r_ref, w_ref.data(), nullptr, 0, nullptr, opts );
   }
   EXPECT_EQ( rc_ref, 0 );

   for ( US_Nnls::Simd mode : modes )
   {
      if ( mode == US_Nnls::Simd::Scalar )
      {
         continue;
      }
      std::vector<double> x_cur( n, 0.0 ), w_cur( n, 0.0 );
      double              r_cur  = 0.0;
      int                 rc_cur = -1;
      {
         SimdGuard g( mode );
         rc_cur = US_Nnls::solve_tikhonov(
            a.data(), m_data, m_data, n, b.data(), x_cur.data(), alpha, &r_cur, w_cur.data(), nullptr, 0, nullptr, opts );
      }
      EXPECT_EQ( rc_cur, rc_ref );
      EXPECT_EQ( std::memcmp( x_cur.data(), x_ref.data(), static_cast<size_t>( n ) * sizeof( double ) ), 0 );
      EXPECT_EQ( std::memcmp( w_cur.data(), w_ref.data(), static_cast<size_t>( n ) * sizeof( double ) ), 0 );
      EXPECT_EQ( std::memcmp( &r_cur, &r_ref, sizeof( double ) ), 0 );
   }
}

namespace
{
const char* simd_name( US_Nnls::Simd mode )
{
   switch ( mode )
   {
      case US_Nnls::Simd::Auto:
         return "Auto";
      case US_Nnls::Simd::Scalar:
         return "Scalar";
      case US_Nnls::Simd::Sse2:
         return "Sse2";
      case US_Nnls::Simd::Avx:
         return "Avx";
      case US_Nnls::Simd::Neon:
         return "Neon";
      case US_Nnls::Simd::AvxFma:
         return "AvxFma";
      case US_Nnls::Simd::Avx512:
         return "Avx512";
      case US_Nnls::Simd::NeonFma:
         return "NeonFma";
      case US_Nnls::Simd::AutoFast:
         return "AutoFast";
   }
   return "Unknown";
}

bool is_fast_simd( US_Nnls::Simd mode )
{
   return mode == US_Nnls::Simd::AvxFma || mode == US_Nnls::Simd::Avx512 || mode == US_Nnls::Simd::NeonFma;
}

std::vector<US_Nnls::Simd> available_fast_simd_modes()
{
   std::vector<US_Nnls::Simd> modes;
   for ( US_Nnls::Simd req : { US_Nnls::Simd::AvxFma, US_Nnls::Simd::Avx512, US_Nnls::Simd::NeonFma, US_Nnls::Simd::AutoFast } )
   {
      SimdGuard           g( req );
      const US_Nnls::Simd active = US_Nnls::active_simd();
      if ( is_fast_simd( active ) && ( req == US_Nnls::Simd::AutoFast || active == req ) )
      {
         modes.push_back( req );
      }
   }
   return modes;
}
} // namespace

TEST( USNnls, NonFiniteBEarlyExit )
{
   const int           m   = 40;
   const int           n   = 200;
   const double        inf = std::numeric_limits<double>::infinity();
   std::vector<double> a( static_cast<size_t>( m ) * n, 1.0 );
   for ( int j = 0; j < n; j++ )
   {
      for ( int i = 0; i < m; i++ )
      {
         a[static_cast<size_t>( j ) * m + i] = static_cast<double>( ( ( i + 1 ) * ( j + 3 ) ) % 17 + 1 );
      }
   }
   std::vector<double> b( m, 1.0 );
   b[1] = inf;

   const int        seed[] = { 0, 1, 2, 3 };
   US_Nnls::Options warm_opts;
   warm_opts.initial_active = seed;
   warm_opts.initial_nsetp  = 4;

   for ( bool use_wp : { false, true } )
   {
      for ( bool use_warm : { false, true } )
      {
         SCOPED_TRACE( ::testing::Message() << "use_wp=" << use_wp << " use_warm=" << use_warm );
         std::vector<double> x( n, -1.0 );
         std::vector<double> w( n, 0.0 );
         double              rn = 0.0;
         const int           rc = US_Nnls::solve( a.data(),
                                        m,
                                        m,
                                        n,
                                        b.data(),
                                        x.data(),
                                        &rn,
                                        use_wp ? w.data() : nullptr,
                                        nullptr,
                                        nullptr,
                                        0,
                                        nullptr,
                                        use_warm ? warm_opts : US_Nnls::Options{} );
         EXPECT_EQ( rc, 0 );
         EXPECT_EQ( US_Nnls::last_outer_iters(), 1 );
         EXPECT_FALSE( std::isfinite( rn ) );
         for ( int j = 0; j < n; j++ )
         {
            EXPECT_EQ( x[j], 0.0 ) << "col " << j;
         }
      }
   }
}

TEST( USNnls, OptInFastBackendsCorrectnessAndEdgeCases )
{
   const std::vector<US_Nnls::Simd> fast_modes = available_fast_simd_modes();
   if ( fast_modes.empty() )
   {
      GTEST_SKIP() << "No opt-in fast SIMD backend available on this CPU";
   }

   for ( US_Nnls::Simd req : fast_modes )
   {
      SimdGuard           mode_guard( req );
      const US_Nnls::Simd active = US_Nnls::active_simd();
      std::cout << "[USNnls] Testing fast mode request=" << simd_name( req ) << " active=" << simd_name( active ) << std::endl;
      SCOPED_TRACE( ::testing::Message() << "req=" << simd_name( req ) << " active=" << simd_name( active ) );

      // 1. Odd tails & AVX-512 width boundaries (double & float): KKT, wp, indexp, and agreement with Scalar.
      for ( auto mn : { std::make_pair( 33, 19 ),
                        std::make_pair( 39, 21 ),
                        std::make_pair( 40, 23 ),
                        std::make_pair( 515, 29 ),
                        std::make_pair( 4503, 27 ) } )
      {
         const int           m = mn.first;
         const int           n = mn.second;
         std::vector<double> ad, bd;
         make_sigmoid_removal_problem( m, n, 20261300u + static_cast<uint32_t>( m ), ad, bd );

         std::vector<double> xd( n, 0.0 ), wd( n, 0.0 ), xs( n, 0.0 ), ws( n, 0.0 );
         std::vector<int>    idxd( n, -1 ), idxs( n, -1 );
         double              rd = 0.0, rs = 0.0;
         ASSERT_EQ( US_Nnls::solve( ad.data(), m, m, n, bd.data(), xd.data(), &rd, wd.data(), nullptr, idxd.data() ), 0 );
         {
            SimdGuard gs( US_Nnls::Simd::Scalar );
            ASSERT_EQ( US_Nnls::solve( ad.data(), m, m, n, bd.data(), xs.data(), &rs, ws.data(), nullptr, idxs.data() ), 0 );
         }
         check_kkt( ad, m, m, n, bd, xd, rd, 1e-11, 1e-11, 1e-11 );
         EXPECT_NEAR( rd, rs, 1e-11 * ( 1.0 + rs ) );
         std::vector<int> sorted_d = idxd, sorted_s = idxs;
         std::sort( sorted_d.begin(), sorted_d.end() );
         std::sort( sorted_s.begin(), sorted_s.end() );
         for ( int j = 0; j < n; j++ )
         {
            EXPECT_EQ( sorted_d[j], j );
            EXPECT_EQ( sorted_s[j], j );
            EXPECT_NEAR( xd[j], xs[j], 1e-10 * ( 1.0 + xs[j] ) );
            EXPECT_NEAR( wd[j], ws[j], 1e-10 * ( 1.0 + std::fabs( ws[j] ) ) );
         }

         // Float A with double QR
         std::vector<float> af( ad.size() ), bf( bd.size() );
         for ( size_t i = 0; i < ad.size(); i++ )
         {
            af[i] = static_cast<float>( ad[i] );
         }
         for ( size_t i = 0; i < bd.size(); i++ )
         {
            bf[i] = static_cast<float>( bd[i] );
         }
         std::vector<float> xf( n, 0.0f ), wf( n, 0.0f ), xfs( n, 0.0f ), wfs( n, 0.0f );
         std::vector<int>   idxf( n, -1 );
         double             rf = 0.0, rfs = 0.0;
         ASSERT_EQ( US_Nnls::solve( af.data(), m, m, n, bf.data(), xf.data(), &rf, wf.data(), nullptr, idxf.data() ), 0 );
         {
            SimdGuard gs( US_Nnls::Simd::Scalar );
            ASSERT_EQ( US_Nnls::solve( af.data(), m, m, n, bf.data(), xfs.data(), &rfs, wfs.data() ), 0 );
         }
         check_kkt( af, m, m, n, bf, xf, rf, 1e-5, 1e-5, 1e-5 );
         EXPECT_NEAR( rf, rfs, 1e-5 * ( 1.0 + rfs ) );
         std::vector<int> sorted_f = idxf;
         std::sort( sorted_f.begin(), sorted_f.end() );
         for ( int j = 0; j < n; j++ )
         {
            EXPECT_EQ( sorted_f[j], j );
            EXPECT_NEAR( xf[j], xfs[j], 1e-4f * ( 1.0f + xfs[j] ) );
         }
      }

      // 2. Slab & column-group crossing (m = 33000 double, m = 17000 float, n = 132).
      {
         const int                              n = 132;
         const int                              m = 33000;
         std::vector<double>                    a( static_cast<size_t>( m ) * n, 0.0 );
         std::vector<double>                    b( m, 0.0 );
         std::mt19937                           gen( 20261310u );
         std::uniform_real_distribution<double> u( 0.0, 1.0 );
         for ( int j = 0; j < n; j++ )
         {
            const int start = ( j * 240 ) % ( m - 256 );
            for ( int i = 0; i < 256; i++ )
            {
               a[static_cast<size_t>( j ) * m + start + i] = 0.1 + u( gen );
            }
         }
         for ( int j : { 3, 29, 71, 118 } )
         {
            a[static_cast<size_t>( j ) * m + 32800 + j] = 0.5;
            for ( int i = 0; i < m; i++ )
            {
               b[i] += 0.5 * a[static_cast<size_t>( j ) * m + i];
            }
         }
         std::vector<double> x( n, 0.0 ), w( n, 0.0 ), xs( n, 0.0 ), ws( n, 0.0 );
         double              rn = 0.0, rns = 0.0;
         ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b.data(), x.data(), &rn, w.data() ), 0 );
         {
            SimdGuard gs( US_Nnls::Simd::Scalar );
            ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b.data(), xs.data(), &rns, ws.data() ), 0 );
         }
         EXPECT_NEAR( rn, rns, 1e-11 * ( 1.0 + rns ) );
         for ( int j = 0; j < n; j++ )
         {
            EXPECT_GE( x[j], 0.0 );
            EXPECT_NEAR( x[j], xs[j], 1e-10 * ( 1.0 + xs[j] ) );
            EXPECT_NEAR( w[j], ws[j], 1e-10 * ( 1.0 + std::fabs( ws[j] ) ) );
         }
      }
      {
         const int                             n = 132;
         const int                             m = 17000;
         std::vector<float>                    a( static_cast<size_t>( m ) * n, 0.0f );
         std::vector<float>                    b( m, 0.0f );
         std::mt19937                          gen( 20261311u );
         std::uniform_real_distribution<float> u( 0.0f, 1.0f );
         for ( int j = 0; j < n; j++ )
         {
            const int start = ( j * 120 ) % ( m - 256 );
            for ( int i = 0; i < 256; i++ )
            {
               a[static_cast<size_t>( j ) * m + start + i] = 0.1f + u( gen );
            }
         }
         for ( int j : { 3, 29, 71, 118 } )
         {
            a[static_cast<size_t>( j ) * m + 16500 + j] = 0.5f;
            for ( int i = 0; i < m; i++ )
            {
               b[i] += 0.5f * a[static_cast<size_t>( j ) * m + i];
            }
         }
         std::vector<float> x( n, 0.0f ), w( n, 0.0f ), xs( n, 0.0f ), ws( n, 0.0f );
         double             rn = 0.0, rns = 0.0;
         ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b.data(), x.data(), &rn, w.data() ), 0 );
         {
            SimdGuard gs( US_Nnls::Simd::Scalar );
            ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b.data(), xs.data(), &rns, ws.data() ), 0 );
         }
         EXPECT_NEAR( rn, rns, 1e-5 * ( 1.0 + rns ) );
         for ( int j = 0; j < n; j++ )
         {
            EXPECT_GE( x[j], 0.0f );
            EXPECT_NEAR( x[j], xs[j], 1e-4f * ( 1.0f + xs[j] ) );
         }
      }

      // 3. NaN / +Inf / -Inf in b (lanes 0..7 and tail, with/without wp, plus warm-start) and in A,
      //    plus subnormal b ~ 2^-1050.
      {
         const int                              m    = 45;
         const int                              n    = 9;
         const double                           qnan = std::numeric_limits<double>::quiet_NaN();
         const double                           inf  = std::numeric_limits<double>::infinity();
         std::mt19937                           gen( 20261312u );
         std::uniform_real_distribution<double> uni( -1.0, 1.0 );
         std::vector<double>                    a( static_cast<size_t>( m ) * n );
         std::vector<double>                    b_base( m );
         for ( double& v : a )
         {
            v = uni( gen );
         }
         for ( double& v : b_base )
         {
            v = uni( gen );
         }

         const int        seed[] = { 0, 1, 2 };
         US_Nnls::Options warm_opts;
         warm_opts.initial_active = seed;
         warm_opts.initial_nsetp  = 3;

         for ( int pos : { 0, 1, 2, 3, 4, 5, 6, 7, m - 1 } )
         {
            for ( double bad : { qnan, inf, -inf } )
            {
               for ( bool use_wp : { false, true } )
               {
                  for ( bool use_warm : { false, true } )
                  {
                     std::vector<double> b = b_base;
                     b[pos]                = bad;
                     std::vector<double> x( n, -1.0 ), w( n, 0.0 );
                     double              rn = 0.0;
                     ASSERT_EQ( US_Nnls::solve( a.data(),
                                                m,
                                                m,
                                                n,
                                                b.data(),
                                                x.data(),
                                                &rn,
                                                use_wp ? w.data() : nullptr,
                                                nullptr,
                                                nullptr,
                                                0,
                                                nullptr,
                                                use_warm ? warm_opts : US_Nnls::Options{} ),
                                0 );
                     EXPECT_EQ( US_Nnls::last_outer_iters(), 1 );
                     for ( int j = 0; j < n; j++ )
                     {
                        EXPECT_EQ( x[j], 0.0 );
                     }
                     if ( std::isnan( bad ) )
                     {
                        EXPECT_TRUE( std::isnan( rn ) );
                        if ( use_wp )
                        {
                           EXPECT_TRUE( std::isnan( w[0] ) );
                        }
                     }
                     else
                     {
                        EXPECT_FALSE( std::isfinite( rn ) );
                     }
                  }
               }
            }
         }

         // Non-finite column in A must not break solving finite columns.
         for ( double bad : { qnan, inf, -inf } )
         {
            std::vector<double> ab = a;
            ab[5]                  = bad;
            std::vector<double> x( n, -1.0 );
            double              rn = 0.0;
            ASSERT_EQ( US_Nnls::solve( ab.data(), m, m, n, b_base.data(), x.data(), &rn ), 0 );
            EXPECT_EQ( x[0], 0.0 );
            EXPECT_TRUE( std::isfinite( rn ) );
         }

         // Subnormal b ~ 2^-1050.
         std::vector<double> b_sub( m );
         for ( int i = 0; i < m; i++ )
         {
            b_sub[i] = std::ldexp( b_base[i], -1050 );
         }
         std::vector<double> x_sub( n, 0.0 ), w_sub( n, 0.0 ), x_sub_s( n, 0.0 ), w_sub_s( n, 0.0 );
         double              r_sub = 0.0, r_sub_s = 0.0;
         ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b_sub.data(), x_sub.data(), &r_sub, w_sub.data() ), 0 );
         {
            SimdGuard gs( US_Nnls::Simd::Scalar );
            ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b_sub.data(), x_sub_s.data(), &r_sub_s, w_sub_s.data() ), 0 );
         }
         EXPECT_TRUE( std::isfinite( r_sub ) );
         EXPECT_GT( r_sub, 0.0 );
         EXPECT_NEAR( r_sub, r_sub_s, 1e-6 * r_sub_s );
      }

      // 4. solve_tikhonov (with and without warm-start) vs explicit augmented solve + KKT.
      {
         const int                              m_data = 160;
         const int                              n      = 32;
         const int                              m_tot  = m_data + n;
         const double                           alpha  = 0.25;
         std::mt19937                           gen( 20261313u );
         std::uniform_real_distribution<double> u( 0.0, 1.0 );
         std::vector<double>                    a_data( static_cast<size_t>( m_data ) * n );
         std::vector<double>                    a_pad( static_cast<size_t>( m_tot ) * n, 0.0 );
         std::vector<double>                    b_data( m_data, 0.0 );
         std::vector<double>                    b_pad( m_tot, 0.0 );
         for ( int j = 0; j < n; j++ )
         {
            for ( int i = 0; i < m_data; i++ )
            {
               const double val                              = u( gen );
               a_data[static_cast<size_t>( j ) * m_data + i] = val;
               a_pad[static_cast<size_t>( j ) * m_tot + i]   = val;
            }
            a_pad[static_cast<size_t>( j ) * m_tot + m_data + j] = alpha;
         }
         for ( int j : { 2, 9, 17, 25 } )
         {
            for ( int i = 0; i < m_data; i++ )
            {
               b_data[i] += 0.5 * a_data[static_cast<size_t>( j ) * m_data + i];
            }
         }
         std::copy( b_data.begin(), b_data.end(), b_pad.begin() );

         std::vector<double> x_aug( n, 0.0 ), w_aug( n, 0.0 );
         double              r_aug = 0.0;
         ASSERT_EQ( US_Nnls::solve( a_pad.data(), m_tot, m_tot, n, b_pad.data(), x_aug.data(), &r_aug, w_aug.data() ), 0 );

         const int        seed[] = { 2, 9, 17 };
         US_Nnls::Options warm_opts;
         warm_opts.initial_active = seed;
         warm_opts.initial_nsetp  = 3;

         for ( bool use_warm : { false, true } )
         {
            std::vector<double> x_tik( n, 0.0 ), w_tik( n, 0.0 );
            double              r_tik = 0.0;
            ASSERT_EQ( US_Nnls::solve_tikhonov( a_data.data(),
                                                m_data,
                                                m_data,
                                                n,
                                                b_data.data(),
                                                x_tik.data(),
                                                alpha,
                                                &r_tik,
                                                w_tik.data(),
                                                nullptr,
                                                0,
                                                nullptr,
                                                use_warm ? warm_opts : US_Nnls::Options{} ),
                       0 );
            check_kkt( a_pad, m_tot, m_tot, n, b_pad, x_tik, r_tik, 1e-11, 1e-11, 1e-11 );
            EXPECT_NEAR( r_tik, r_aug, 1e-11 * ( 1.0 + r_aug ) );
            for ( int j = 0; j < n; j++ )
            {
               EXPECT_NEAR( x_tik[j], x_aug[j], 1e-10 * ( 1.0 + x_aug[j] ) );
               EXPECT_NEAR( w_tik[j], w_aug[j], 1e-10 * ( 1.0 + std::fabs( w_aug[j] ) ) );
            }
         }
      }

      // 5. Warm-start options (exact, partial, duplicate/out-of-range indices).
      {
         const int                              m = 120;
         const int                              n = 30;
         std::mt19937                           gen( 20261314u );
         std::uniform_real_distribution<double> dist( -1.0, 1.0 );
         std::uniform_real_distribution<double> pos( 0.2, 2.0 );
         std::vector<double>                    a( static_cast<size_t>( m ) * n );
         for ( double& v : a )
         {
            v = dist( gen );
         }
         std::copy_n( a.data() + static_cast<size_t>( 2 ) * m, m, a.data() + static_cast<size_t>( 5 ) * m );
         std::vector<double> b( m, 0.0 );
         for ( int j : { 2, 7, 11, 14, 19, 25 } )
         {
            const double c = pos( gen );
            for ( int i = 0; i < m; i++ )
            {
               b[i] += c * a[static_cast<size_t>( j ) * m + i];
            }
         }
         std::vector<double> x_cold( n, 0.0 ), w_cold( n, 0.0 );
         double              r_cold = 0.0;
         ASSERT_EQ( US_Nnls::solve( a.data(), m, m, n, b.data(), x_cold.data(), &r_cold, w_cold.data() ), 0 );
         std::vector<int> exact_seed;
         for ( int j = 0; j < n; j++ )
         {
            if ( x_cold[j] > 0.0 )
            {
               exact_seed.push_back( j );
            }
         }
         ASSERT_GE( exact_seed.size(), 2u );
         std::vector<int> partial_seed( exact_seed.begin(), exact_seed.begin() + exact_seed.size() / 2 );
         std::vector<int> bad_seed = { -5, n + 10, 2, 2, 5, 0, 29 };
         bad_seed.insert( bad_seed.end(), exact_seed.begin(), exact_seed.end() );

         for ( const std::vector<int>& seed : { exact_seed, partial_seed, bad_seed } )
         {
            US_Nnls::Options opts;
            opts.initial_active = seed.data();
            opts.initial_nsetp  = static_cast<int>( seed.size() );
            std::vector<double> x_w( n, 0.0 ), w_w( n, 0.0 );
            double              r_w = 0.0;
            ASSERT_EQ(
               US_Nnls::solve( a.data(), m, m, n, b.data(), x_w.data(), &r_w, w_w.data(), nullptr, nullptr, 0, nullptr, opts ), 0 );
            check_kkt( a, m, m, n, b, x_w, r_w, 1e-11, 1e-11, 1e-11 );
            EXPECT_NEAR( r_w, r_cold, 1e-11 * ( 1.0 + r_cold ) );
            for ( int j = 0; j < n; j++ )
            {
               EXPECT_NEAR( x_w[j], x_cold[j], 1e-10 * ( 1.0 + x_cold[j] ) );
            }
         }
      }

      // 6. Interior & multi-removal Givens rotations (rot_cols_dd): KKT + wp + indexp.
      {
         std::vector<double> a_tie, b_tie;
         make_exact_tie_multiremoval_problem( 520, 8, 18.0, 1.0, 2.0, a_tie, b_tie );
         std::vector<double> x_tie( 9, 0.0 ), w_tie( 9, 0.0 );
         std::vector<int>    idx_tie( 9, -1 );
         double              r_tie = 0.0;
         ASSERT_EQ(
            US_Nnls::solve( a_tie.data(), 520, 520, 9, b_tie.data(), x_tie.data(), &r_tie, w_tie.data(), nullptr, idx_tie.data() ),
            0 );
         for ( int j = 0; j < 8; j++ )
         {
            EXPECT_EQ( x_tie[j], 0.0 );
         }
         EXPECT_NEAR( x_tie[8], 10.0 / 9.0, 1e-12 );
         check_kkt( a_tie, 520, 520, 9, b_tie, x_tie, r_tie, 1e-11, 1e-11, 1e-11 );
         std::sort( idx_tie.begin(), idx_tie.end() );
         for ( int j = 0; j < 9; j++ )
         {
            EXPECT_EQ( idx_tie[j], j );
         }

         const int           mi = 41;
         const int           ni = 5;
         std::vector<double> ai( static_cast<size_t>( mi ) * ni, 0.0 );
         std::vector<double> bi( mi, 0.0 );
         ai[0 * mi + 0] = 10.0;
         ai[1 * mi + 1] = 9.0;
         ai[2 * mi + 2] = 8.0;
         ai[3 * mi + 0] = 1.0;
         ai[3 * mi + 3] = 1.0;
         bi[0]          = 1.0;
         bi[1]          = 1.0;
         bi[2]          = 1.0;
         bi[3]          = 2.0;
         std::vector<double> xi( ni, 0.0 ), wi( ni, 0.0 );
         std::vector<int>    idxi( ni, -1 );
         double              ri = 0.0;
         ASSERT_EQ( US_Nnls::solve( ai.data(), mi, mi, ni, bi.data(), xi.data(), &ri, wi.data(), nullptr, idxi.data() ), 0 );
         EXPECT_EQ( xi[0], 0.0 );
         EXPECT_GT( xi[1], 0.0 );
         EXPECT_GT( xi[2], 0.0 );
         EXPECT_NEAR( xi[3], 1.5, 1e-12 );
         check_kkt( ai, mi, mi, ni, bi, xi, ri, 1e-11, 1e-11, 1e-11 );
         std::sort( idxi.begin(), idxi.end() );
         for ( int j = 0; j < ni; j++ )
         {
            EXPECT_EQ( idxi[j], j );
         }
      }
   }
}
