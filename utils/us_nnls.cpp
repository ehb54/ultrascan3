//! \file us_nnls.cpp
//! \brief Lazy-QR Lawson & Hanson NNLS solver (US_Nnls) with unified SIMD kernels.

#include "us_nnls.h"
#include "us_calc_fp.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

#if defined( __x86_64__ ) || defined( _M_X64 )
#define US_NNLS_X64
#include <immintrin.h>
#if defined( _MSC_VER )
#include <intrin.h>
#endif
#elif defined( __aarch64__ ) || defined( _M_ARM64 )
#define US_NNLS_ARM64
#if defined( _MSC_VER )
#include <arm64_neon.h>
#include <intrin.h>
#else
#include <arm_neon.h>
#endif
#endif

#ifdef _BF_NNLS_
#include <QDebug>
#include <dlfcn.h>

class libnnls
{
   public:
      using nnls_fn = int ( * )( double*, int, int, int, double*, double*, double*, double*, double*, int* );

      nnls_fn nnls = nullptr;

      libnnls()
      {
         qDebug() << "BF-NNLS: Trying to load libnnls";

         lib = dlopen( "libnnls.so", RTLD_NOW );
         if ( lib == nullptr )
         {
            qDebug() << "BF-NNLS: Unable to load libnnls";
            return;
         }

         void* sym = dlsym( lib, "nnls" );
         std::memcpy( &nnls, &sym, sizeof( nnls ) );
         if ( nnls == nullptr )
         {
            qDebug() << "BF-NNLS: Unable to find nnls symbol inside libnnls";
            return;
         }

         qDebug() << "BF-NNLS: libnnls successfully loaded";
      }

      libnnls( const libnnls& )            = delete;
      libnnls& operator=( const libnnls& ) = delete;
      libnnls( libnnls&& )                 = delete;
      libnnls& operator=( libnnls&& )      = delete;

      ~libnnls()
      {
         if ( lib != nullptr )
         {
            dlclose( lib );
         }
      }

   private:
      void* lib = nullptr;
};

static libnnls libnnls0;
#endif


// Lazy-QR Lawson & Hanson NNLS with a Householder solver for
// m <= 32, explicit chunked active Q_P R_P via twice-is-enough Classical
// Gram-Schmidt (CGS2/DGKS) for m > 32, read-only A and B, full double working
// precision for both double and float A, strict cross-ISA bit-identical 4-lane
// AVX/SSE2/NEON kernels by default (no FMA), and opt-in AVX+FMA, AVX-512, and
// NEON+FMA backends.

#if defined( _MSC_VER )
#define US_NNLS_RESTRICT __restrict
#elif defined( __GNUC__ ) || defined( __clang__ )
#define US_NNLS_RESTRICT __restrict__
#else
#define US_NNLS_RESTRICT
#endif

// Do NOT use target("avx,no-fma") or target("sse2,no-avx"): GCC rejects
// target("avx,no-fma") under -march=native/LTO, and GCC 15 at -O0 (as well as
// GCC 13+/14+ under -march=x86-64-v3/-march=native) rejects target("sse2,no-avx")
// when inlining always_inline _mm_setzero_pd() into a caller with explicit no-avx.
// SSE2 is already the architectural baseline on x86-64.
// Disable floating-point contraction explicitly with optimize("fp-contract=off")
// on ALL GCC backend attributes (explicit FMA intrinsics are unaffected, while
// scalar tails stay consistent and IPA inlining never sees mismatched options).
// Prevent MSVC from hoisting AVX/AVX-512 code out of non-AVX callers with noinline.
#if defined( US_NNLS_X64 ) && defined( __GNUC__ ) && !defined( __clang__ )
#define US_NNLS_AVX __attribute__( ( target( "avx" ), optimize( "fp-contract=off" ) ) )
#define US_NNLS_AVX_INLINE __attribute__( ( target( "avx" ), optimize( "fp-contract=off" ) ) ) inline
#define US_NNLS_AVX_FMA __attribute__( ( target( "avx,fma" ), optimize( "fp-contract=off" ) ) )
#define US_NNLS_AVX_FMA_INLINE __attribute__( ( target( "avx,fma" ), optimize( "fp-contract=off" ) ) ) inline
#define US_NNLS_AVX512 __attribute__( ( target( "avx512f,avx512dq,fma" ), optimize( "fp-contract=off" ) ) )
#define US_NNLS_AVX512_INLINE __attribute__( ( target( "avx512f,avx512dq,fma" ), optimize( "fp-contract=off" ) ) ) inline
#define US_NNLS_SSE2 __attribute__( ( optimize( "fp-contract=off" ) ) )
#define US_NNLS_SSE2_INLINE __attribute__( ( optimize( "fp-contract=off" ) ) ) inline
#define US_NNLS_PLAIN __attribute__( ( optimize( "fp-contract=off" ) ) )
#elif defined( US_NNLS_X64 ) && defined( __clang__ )
#define US_NNLS_AVX __attribute__( ( target( "avx" ) ) )
#define US_NNLS_AVX_INLINE __attribute__( ( target( "avx" ) ) ) inline
#define US_NNLS_AVX_FMA __attribute__( ( target( "avx,fma" ) ) )
#define US_NNLS_AVX_FMA_INLINE __attribute__( ( target( "avx,fma" ) ) ) inline
#define US_NNLS_AVX512 __attribute__( ( target( "avx512f,avx512dq,fma" ) ) )
#define US_NNLS_AVX512_INLINE __attribute__( ( target( "avx512f,avx512dq,fma" ) ) ) inline
#define US_NNLS_SSE2
#define US_NNLS_SSE2_INLINE inline
#define US_NNLS_PLAIN
#elif defined( US_NNLS_X64 ) && defined( _MSC_VER )
#define US_NNLS_AVX __declspec( noinline )
#define US_NNLS_AVX_INLINE inline
#define US_NNLS_AVX_FMA __declspec( noinline )
#define US_NNLS_AVX_FMA_INLINE inline
#define US_NNLS_AVX512 __declspec( noinline )
#define US_NNLS_AVX512_INLINE inline
#define US_NNLS_SSE2 __declspec( noinline )
#define US_NNLS_SSE2_INLINE inline
#define US_NNLS_PLAIN
#elif defined( __GNUC__ ) && !defined( __clang__ )
#define US_NNLS_AVX
#define US_NNLS_AVX_INLINE inline
#define US_NNLS_AVX_FMA
#define US_NNLS_AVX_FMA_INLINE inline
#define US_NNLS_AVX512
#define US_NNLS_AVX512_INLINE inline
#define US_NNLS_SSE2
#define US_NNLS_SSE2_INLINE inline
#define US_NNLS_PLAIN __attribute__( ( optimize( "fp-contract=off" ) ) )
#else
#define US_NNLS_AVX
#define US_NNLS_AVX_INLINE inline
#define US_NNLS_AVX_FMA
#define US_NNLS_AVX_FMA_INLINE inline
#define US_NNLS_AVX512
#define US_NNLS_AVX512_INLINE inline
#define US_NNLS_SSE2
#define US_NNLS_SSE2_INLINE inline
#define US_NNLS_PLAIN
#endif

#if defined( US_NNLS_ARM64 ) && defined( __GNUC__ ) && !defined( __clang__ )
#define US_NNLS_NEON __attribute__( ( optimize( "fp-contract=off" ) ) )
#define US_NNLS_NEON_INLINE __attribute__( ( optimize( "fp-contract=off" ) ) ) inline
#else
#define US_NNLS_NEON
#define US_NNLS_NEON_INLINE inline
#endif

#if defined( _MSC_VER )
#define US_NNLS_NOINLINE __declspec( noinline )
#else
#define US_NNLS_NOINLINE __attribute__( ( noinline ) )
#endif

/*****************************************************************************
 *
 *  Compute orthogonal rotation matrix:
 *    (C, S) so that (C, S)(A) = ( sqrt( A**2 + B**2 ) )
 *    (-S,C)         (-S,C)(B)   ( 0                 )
 *  Compute sig = sqrt(A**2+B**2):
 *    sig is computed last to allow for the possibility that sig may be in
 *    the same location as A or B.
 */
US_NNLS_PLAIN static void nnls_givens( double a, double b, double* cterm, double* sterm, double* sig )
{
   double d1;
   double xr;
   double yr;

   if ( std::fabs( a ) > std::fabs( b ) )
   {
      xr     = b / a;
      d1     = xr;
      yr     = std::sqrt( d1 * d1 + 1.0 );
      d1     = 1.0 / yr;
      *cterm = ( a >= 0.0 ? std::fabs( d1 ) : -std::fabs( d1 ) );
      *sterm = ( *cterm ) * xr;
      *sig   = std::fabs( a ) * yr;
   }
   else if ( b != 0.0 )
   {
      xr     = a / b;
      d1     = xr;
      yr     = std::sqrt( d1 * d1 + 1.0 );
      d1     = 1.0 / yr;
      *sterm = ( b >= 0.0 ? std::fabs( d1 ) : -std::fabs( d1 ) );
      *cterm = ( *sterm ) * xr;
      *sig   = std::fabs( b ) * yr;
   }
   else
   {
      *sig   = 0.0;
      *cterm = 0.0;
      *sterm = 1.0;
   }
}


namespace
{
std::atomic<US_Nnls::Simd> nnls_simd_mode( US_Nnls::Simd::Auto );
thread_local int           nnls_outer_iters_last = 0;

#ifdef US_NNLS_X64
struct NnlsCpuFeatures
{
      bool avx    = false;
      bool avxfma = false;
      bool avx512 = false;
};

NnlsCpuFeatures nnls_detect_cpu()
{
   NnlsCpuFeatures f;
#if defined( _MSC_VER )
   int info[4] = { 0, 0, 0, 0 };
   __cpuid( info, 0 );
   const int max_leaf = info[0];
   if ( max_leaf < 1 )
   {
      return f;
   }
   __cpuid( info, 1 );
   const bool osxsave = ( info[2] & ( 1 << 27 ) ) != 0; // ECX[27]
   const bool avx_bit = ( info[2] & ( 1 << 28 ) ) != 0; // ECX[28]
   const bool fma_bit = ( info[2] & ( 1 << 12 ) ) != 0; // ECX[12]
   if ( !osxsave )
   {
      return f;
   }
   const unsigned long long xcr0   = _xgetbv( 0 );
   const bool               ymm_os = ( xcr0 & 0x06 ) == 0x06;
   const bool               zmm_os = ( xcr0 & 0xE6 ) == 0xE6;
   f.avx                           = ymm_os && avx_bit;
   f.avxfma                        = f.avx && fma_bit;
   if ( max_leaf >= 7 )
   {
      __cpuidex( info, 7, 0 );
      const bool avx512f_bit  = ( info[1] & ( 1 << 16 ) ) != 0; // EBX[16]
      const bool avx512dq_bit = ( info[1] & ( 1 << 17 ) ) != 0; // EBX[17]
      f.avx512                = f.avxfma && zmm_os && avx512f_bit && avx512dq_bit;
   }
#else
   __builtin_cpu_init();
   f.avx    = __builtin_cpu_supports( "avx" );
   f.avxfma = f.avx && __builtin_cpu_supports( "fma" );
   f.avx512 = f.avxfma && __builtin_cpu_supports( "avx512f" ) && __builtin_cpu_supports( "avx512dq" );
#endif
   return f;
}
#endif

template <typename T> constexpr int nnls_block_of()
{
   return static_cast<int>( 4096 / sizeof( T ) );
}

// Residual r is always double; keep r slab at 128 KB (16384 rows) so r plus
// streaming A blocks, index[], w[], and stack fit comfortably in 256 KB L2.
constexpr int nnls_dual_slab_rows()
{
   return static_cast<int>( ( 128 * 1024 ) / sizeof( double ) );
}

constexpr int nnls_dual_col_group = 64;

// Column-source adapters with vectorized float->double loading.
template <typename T> struct NnlsContigCols
{
      const T* base;
      int      stride;

      const T* data_ptr( int j ) const
      {
         return base + static_cast<size_t>( j ) * stride;
      }

      int data_rows( int m ) const
      {
         return m;
      }

      void   load_col( int j, int m, double* dst, US_Nnls::Simd simd ) const;

      double tik_alpha() const
      {
         return 0.0;
      }

      bool has_tik() const
      {
         return false;
      }
};

struct NnlsTikhonovCols
{
      const double* base;
      int           stride;
      int           m_data;
      double        alpha;

      const double* data_ptr( int j ) const
      {
         return base + static_cast<size_t>( j ) * stride;
      }

      int data_rows( int /*m*/ ) const
      {
         return m_data;
      }

      void   load_col( int j, int m, double* dst, US_Nnls::Simd simd ) const;

      double tik_alpha() const
      {
         return alpha;
      }

      bool has_tik() const
      {
         return true;
      }
};

// Overflow/underflow-safe Euclidean norm of double[m] (NaN/Inf-preserving).
US_NNLS_PLAIN double nnls_max_abs_dd_scalar_direct( const double* v, int m )
{
   double mx = 0.0;
   for ( int i = 0; i < m; i++ )
   {
      const double a = std::fabs( v[i] );
      if ( std::isnan( a ) )
      {
         return a;
      }
      if ( a > mx )
      {
         mx = a;
      }
   }
   return mx;
}

US_NNLS_PLAIN double nnls_scaled_norm( const double* v, int m )
{
   const double scale = nnls_max_abs_dd_scalar_direct( v, m );
   if ( !( scale > 0.0 ) || !std::isfinite( scale ) )
   {
      return scale;
   }
   double sum = 0.0;
   for ( int i = 0; i < m; i++ )
   {
      const double t = v[i] / scale;
      sum += t * t;
   }
   return scale * std::sqrt( sum );
}

// ============================================================================
// Backend traits structs for us_nnls_kernels.inl
// ============================================================================

#ifdef US_NNLS_X64
// Shared AVX/AVX+FMA helper definitions instantiated with each backend's own
// target attribute so no cross-target inheritance or inlining mismatch occurs.
#define US_NNLS_DEFINE_AVX_COMMON( ATTR )                                                                                          \
   static constexpr int lanes = 4;                                                                                                 \
   using vec                  = __m256d;                                                                                           \
   using nan_state            = int;                                                                                               \
                                                                                                                                   \
   ATTR static vec zero()                                                                                                          \
   {                                                                                                                               \
      return _mm256_setzero_pd();                                                                                                  \
   }                                                                                                                               \
                                                                                                                                   \
   ATTR static vec set1( double x )                                                                                                \
   {                                                                                                                               \
      return _mm256_set1_pd( x );                                                                                                  \
   }                                                                                                                               \
                                                                                                                                   \
   ATTR static vec load( const double* p )                                                                                         \
   {                                                                                                                               \
      return _mm256_loadu_pd( p );                                                                                                 \
   }                                                                                                                               \
                                                                                                                                   \
   ATTR static vec load( const float* p )                                                                                          \
   {                                                                                                                               \
      return _mm256_cvtps_pd( _mm_loadu_ps( p ) );                                                                                 \
   }                                                                                                                               \
                                                                                                                                   \
   ATTR static void store( double* p, vec v )                                                                                      \
   {                                                                                                                               \
      _mm256_storeu_pd( p, v );                                                                                                    \
   }                                                                                                                               \
                                                                                                                                   \
   ATTR static vec add( vec a, vec b )                                                                                             \
   {                                                                                                                               \
      return _mm256_add_pd( a, b );                                                                                                \
   }                                                                                                                               \
                                                                                                                                   \
   ATTR static vec mul( vec a, vec b )                                                                                             \
   {                                                                                                                               \
      return _mm256_mul_pd( a, b );                                                                                                \
   }                                                                                                                               \
                                                                                                                                   \
   ATTR static nan_state nan_init()                                                                                                \
   {                                                                                                                               \
      return 0;                                                                                                                    \
   }                                                                                                                               \
                                                                                                                                   \
   ATTR static bool has_nan( nan_state nan_m )                                                                                     \
   {                                                                                                                               \
      return nan_m != 0;                                                                                                           \
   }                                                                                                                               \
                                                                                                                                   \
   /* Exact in-register reduction (s[0] + s[1]) + (s[2] + s[3]) with zero */                                                       \
   /* stack traffic, so _mm256_zeroupper() is never between a store and load. */                                                   \
   ATTR static double hsum( vec s )                                                                                                \
   {                                                                                                                               \
      const __m128d lo  = _mm256_castpd256_pd128( s );                                                                             \
      const __m128d hi  = _mm256_extractf128_pd( s, 1 );                                                                           \
      const __m128d p01 = _mm_add_sd( lo, _mm_unpackhi_pd( lo, lo ) );                                                             \
      const __m128d p23 = _mm_add_sd( hi, _mm_unpackhi_pd( hi, hi ) );                                                             \
      return _mm_cvtsd_f64( _mm_add_sd( p01, p23 ) );                                                                              \
   }                                                                                                                               \
                                                                                                                                   \
   ATTR static vec abs_nan_max( vec v, vec mxv, nan_state& nan_m )                                                                 \
   {                                                                                                                               \
      const __m256d sign = _mm256_set1_pd( -0.0 );                                                                                 \
      const __m256d a    = _mm256_andnot_pd( sign, v );                                                                            \
      nan_m |= _mm256_movemask_pd( _mm256_cmp_pd( a, a, _CMP_UNORD_Q ) );                                                          \
      return _mm256_max_pd( a, mxv );                                                                                              \
   }                                                                                                                               \
                                                                                                                                   \
   ATTR static double hmax( vec m )                                                                                                \
   {                                                                                                                               \
      const __m128d lo = _mm256_castpd256_pd128( m );                                                                              \
      const __m128d hi = _mm256_extractf128_pd( m, 1 );                                                                            \
      const __m128d m1 = _mm_max_pd( lo, hi );                                                                                     \
      return _mm_cvtsd_f64( _mm_max_sd( m1, _mm_unpackhi_pd( m1, m1 ) ) );                                                         \
   }                                                                                                                               \
                                                                                                                                   \
   ATTR static void prefetch( const void* p )                                                                                      \
   {                                                                                                                               \
      _mm_prefetch( reinterpret_cast<const char*>( p ), _MM_HINT_T0 );                                                             \
   }                                                                                                                               \
                                                                                                                                   \
   ATTR static void zeroupper()                                                                                                    \
   {                                                                                                                               \
      _mm256_zeroupper();                                                                                                          \
   }

struct NnlsAvxTraits
{
      US_NNLS_DEFINE_AVX_COMMON( US_NNLS_AVX_INLINE )

      US_NNLS_AVX_INLINE static vec fmadd( vec a, vec b, vec c )
      {
         return add( c, mul( a, b ) );
      }
};

struct NnlsAvxFmaTraits
{
      US_NNLS_DEFINE_AVX_COMMON( US_NNLS_AVX_FMA_INLINE )

      US_NNLS_AVX_FMA_INLINE static vec fmadd( vec a, vec b, vec c )
      {
         return _mm256_fmadd_pd( a, b, c );
      }
};

#undef US_NNLS_DEFINE_AVX_COMMON

struct NnlsAvx512Traits
{
      static constexpr int lanes = 8;
      using vec                  = __m512d;
      using nan_state            = int;

      US_NNLS_AVX512_INLINE static vec zero()
      {
         return _mm512_setzero_pd();
      }

      US_NNLS_AVX512_INLINE static vec set1( double x )
      {
         return _mm512_set1_pd( x );
      }

      US_NNLS_AVX512_INLINE static vec load( const double* p )
      {
         return _mm512_loadu_pd( p );
      }

      US_NNLS_AVX512_INLINE static vec load( const float* p )
      {
         return _mm512_cvtps_pd( _mm256_loadu_ps( p ) );
      }

      US_NNLS_AVX512_INLINE static void store( double* p, vec v )
      {
         _mm512_storeu_pd( p, v );
      }

      US_NNLS_AVX512_INLINE static vec add( vec a, vec b )
      {
         return _mm512_add_pd( a, b );
      }

      US_NNLS_AVX512_INLINE static vec mul( vec a, vec b )
      {
         return _mm512_mul_pd( a, b );
      }

      US_NNLS_AVX512_INLINE static vec fmadd( vec a, vec b, vec c )
      {
         return _mm512_fmadd_pd( a, b, c );
      }

      US_NNLS_AVX512_INLINE static nan_state nan_init()
      {
         return 0;
      }

      US_NNLS_AVX512_INLINE static bool has_nan( nan_state nan_m )
      {
         return nan_m != 0;
      }

      US_NNLS_AVX512_INLINE static double hsum( vec s )
      {
         const __m256d lo256 = _mm512_castpd512_pd256( s );
         const __m256d hi256 = _mm512_extractf64x4_pd( s, 1 );
         const __m256d sum4  = _mm256_add_pd( lo256, hi256 );
         const __m128d lo    = _mm256_castpd256_pd128( sum4 );
         const __m128d hi    = _mm256_extractf128_pd( sum4, 1 );
         const __m128d p01   = _mm_add_sd( lo, _mm_unpackhi_pd( lo, lo ) );
         const __m128d p23   = _mm_add_sd( hi, _mm_unpackhi_pd( hi, hi ) );
         return _mm_cvtsd_f64( _mm_add_sd( p01, p23 ) );
      }

      US_NNLS_AVX512_INLINE static vec abs_nan_max( vec v, vec mxv, nan_state& nan_m )
      {
         const __m512d sign = _mm512_set1_pd( -0.0 );
         const __m512d a    = _mm512_andnot_pd( sign, v );
         nan_m |= static_cast<int>( _mm512_cmp_pd_mask( a, a, _CMP_UNORD_Q ) );
         return _mm512_max_pd( a, mxv );
      }

      US_NNLS_AVX512_INLINE static double hmax( vec m )
      {
         const __m256d lo256 = _mm512_castpd512_pd256( m );
         const __m256d hi256 = _mm512_extractf64x4_pd( m, 1 );
         const __m256d max4  = _mm256_max_pd( lo256, hi256 );
         const __m128d lo    = _mm256_castpd256_pd128( max4 );
         const __m128d hi    = _mm256_extractf128_pd( max4, 1 );
         const __m128d m1    = _mm_max_pd( lo, hi );
         return _mm_cvtsd_f64( _mm_max_sd( m1, _mm_unpackhi_pd( m1, m1 ) ) );
      }

      US_NNLS_AVX512_INLINE static void prefetch( const void* p )
      {
         _mm_prefetch( reinterpret_cast<const char*>( p ), _MM_HINT_T0 );
      }

      US_NNLS_AVX512_INLINE static void zeroupper()
      {
         _mm256_zeroupper();
      }
};

struct NnlsSse2Traits
{
      static constexpr int lanes = 4;
      struct vec
      {
            __m128d lo;
            __m128d hi;
      };
      using nan_state = int;

      US_NNLS_SSE2_INLINE static vec zero()
      {
         return { _mm_setzero_pd(), _mm_setzero_pd() };
      }

      US_NNLS_SSE2_INLINE static vec set1( double x )
      {
         const __m128d v = _mm_set1_pd( x );
         return { v, v };
      }

      US_NNLS_SSE2_INLINE static vec load( const double* p )
      {
         return { _mm_loadu_pd( p ), _mm_loadu_pd( p + 2 ) };
      }

      US_NNLS_SSE2_INLINE static vec load( const float* p )
      {
         const __m128 f4 = _mm_loadu_ps( p );
         return { _mm_cvtps_pd( f4 ), _mm_cvtps_pd( _mm_movehl_ps( f4, f4 ) ) };
      }

      US_NNLS_SSE2_INLINE static void store( double* p, vec v )
      {
         _mm_storeu_pd( p, v.lo );
         _mm_storeu_pd( p + 2, v.hi );
      }

      US_NNLS_SSE2_INLINE static vec add( vec a, vec b )
      {
         return { _mm_add_pd( a.lo, b.lo ), _mm_add_pd( a.hi, b.hi ) };
      }

      US_NNLS_SSE2_INLINE static vec mul( vec a, vec b )
      {
         return { _mm_mul_pd( a.lo, b.lo ), _mm_mul_pd( a.hi, b.hi ) };
      }

      US_NNLS_SSE2_INLINE static vec fmadd( vec a, vec b, vec c )
      {
         return add( c, mul( a, b ) );
      }

      US_NNLS_SSE2_INLINE static nan_state nan_init()
      {
         return 0;
      }

      US_NNLS_SSE2_INLINE static bool has_nan( nan_state nan_m )
      {
         return nan_m != 0;
      }

      US_NNLS_SSE2_INLINE static double hsum( vec s )
      {
         const __m128d p01 = _mm_add_sd( s.lo, _mm_unpackhi_pd( s.lo, s.lo ) );
         const __m128d p23 = _mm_add_sd( s.hi, _mm_unpackhi_pd( s.hi, s.hi ) );
         return _mm_cvtsd_f64( _mm_add_sd( p01, p23 ) );
      }

      US_NNLS_SSE2_INLINE static vec abs_nan_max( vec v, vec mxv, nan_state& nan_m )
      {
         const __m128d sign = _mm_set1_pd( -0.0 );
         const __m128d alo  = _mm_andnot_pd( sign, v.lo );
         const __m128d ahi  = _mm_andnot_pd( sign, v.hi );
         nan_m |= _mm_movemask_pd( _mm_cmpunord_pd( alo, alo ) );
         nan_m |= _mm_movemask_pd( _mm_cmpunord_pd( ahi, ahi ) );
         return { _mm_max_pd( alo, mxv.lo ), _mm_max_pd( ahi, mxv.hi ) };
      }

      US_NNLS_SSE2_INLINE static double hmax( vec m )
      {
         const __m128d m1 = _mm_max_pd( m.lo, m.hi );
         return _mm_cvtsd_f64( _mm_max_sd( m1, _mm_unpackhi_pd( m1, m1 ) ) );
      }

      US_NNLS_SSE2_INLINE static void prefetch( const void* p )
      {
         _mm_prefetch( reinterpret_cast<const char*>( p ), _MM_HINT_T0 );
      }

      US_NNLS_SSE2_INLINE static void zeroupper()
      {
      }
};
#endif // US_NNLS_X64

#ifdef US_NNLS_ARM64
struct NnlsNeonTraits
{
      static constexpr int lanes = 4;
      struct vec
      {
            float64x2_t lo;
            float64x2_t hi;
      };
      using nan_state = uint64x2_t;

      US_NNLS_NEON_INLINE static vec zero()
      {
         const float64x2_t z = vdupq_n_f64( 0.0 );
         return { z, z };
      }

      US_NNLS_NEON_INLINE static vec set1( double x )
      {
         const float64x2_t v = vdupq_n_f64( x );
         return { v, v };
      }

      US_NNLS_NEON_INLINE static vec load( const double* p )
      {
         return { vld1q_f64( p ), vld1q_f64( p + 2 ) };
      }

      US_NNLS_NEON_INLINE static vec load( const float* p )
      {
         return { vcvt_f64_f32( vld1_f32( p ) ), vcvt_f64_f32( vld1_f32( p + 2 ) ) };
      }

      US_NNLS_NEON_INLINE static void store( double* p, vec v )
      {
         vst1q_f64( p, v.lo );
         vst1q_f64( p + 2, v.hi );
      }

      US_NNLS_NEON_INLINE static vec add( vec a, vec b )
      {
         return { vaddq_f64( a.lo, b.lo ), vaddq_f64( a.hi, b.hi ) };
      }

      US_NNLS_NEON_INLINE static vec mul( vec a, vec b )
      {
         return { vmulq_f64( a.lo, b.lo ), vmulq_f64( a.hi, b.hi ) };
      }

      US_NNLS_NEON_INLINE static vec fmadd( vec a, vec b, vec c )
      {
         return add( c, mul( a, b ) );
      }

      US_NNLS_NEON_INLINE static nan_state nan_init()
      {
         return vdupq_n_u64( ~uint64_t{ 0 } );
      }

      US_NNLS_NEON_INLINE static bool has_nan( nan_state ok_mask )
      {
         return ( vgetq_lane_u64( ok_mask, 0 ) & vgetq_lane_u64( ok_mask, 1 ) ) == 0;
      }

      US_NNLS_NEON_INLINE static double hsum( vec s )
      {
         const double p01 = vgetq_lane_f64( s.lo, 0 ) + vgetq_lane_f64( s.lo, 1 );
         const double p23 = vgetq_lane_f64( s.hi, 0 ) + vgetq_lane_f64( s.hi, 1 );
         return p01 + p23;
      }

      US_NNLS_NEON_INLINE static vec abs_nan_max( vec v, vec mxv, nan_state& ok_mask )
      {
         ok_mask = vandq_u64( ok_mask, vandq_u64( vceqq_f64( v.lo, v.lo ), vceqq_f64( v.hi, v.hi ) ) );
         return { vmaxq_f64( vabsq_f64( v.lo ), mxv.lo ), vmaxq_f64( vabsq_f64( v.hi ), mxv.hi ) };
      }

      US_NNLS_NEON_INLINE static double hmax( vec m )
      {
         const float64x2_t m1 = vmaxq_f64( m.lo, m.hi );
         const double      a  = vgetq_lane_f64( m1, 0 );
         const double      b  = vgetq_lane_f64( m1, 1 );
         return a > b ? a : b;
      }

      US_NNLS_NEON_INLINE static void prefetch( const void* p )
      {
#if defined( _MSC_VER )
         __prefetch( p );
#else
         __builtin_prefetch( p, 0, 3 );
#endif
      }

      US_NNLS_NEON_INLINE static void zeroupper()
      {
      }
};

struct NnlsNeonFmaTraits : NnlsNeonTraits
{
      US_NNLS_NEON_INLINE static vec fmadd( vec a, vec b, vec c )
      {
         return { vfmaq_f64( c.lo, a.lo, b.lo ), vfmaq_f64( c.hi, a.hi, b.hi ) };
      }
};
#endif // US_NNLS_ARM64

struct NnlsScalarTraits
{
      static constexpr int lanes = 4;
      struct vec
      {
            double v[4];
      };
      using nan_state = int;

      US_NNLS_PLAIN inline static vec zero()
      {
         return { { 0.0, 0.0, 0.0, 0.0 } };
      }

      US_NNLS_PLAIN inline static vec set1( double x )
      {
         return { { x, x, x, x } };
      }

      US_NNLS_PLAIN inline static vec load( const double* p )
      {
         return { { p[0], p[1], p[2], p[3] } };
      }

      US_NNLS_PLAIN inline static vec load( const float* p )
      {
         return {
            { static_cast<double>( p[0] ), static_cast<double>( p[1] ), static_cast<double>( p[2] ), static_cast<double>( p[3] ) }
         };
      }

      US_NNLS_PLAIN inline static void store( double* p, vec x )
      {
         p[0] = x.v[0];
         p[1] = x.v[1];
         p[2] = x.v[2];
         p[3] = x.v[3];
      }

      US_NNLS_PLAIN inline static vec add( vec a, vec b )
      {
         return { { a.v[0] + b.v[0], a.v[1] + b.v[1], a.v[2] + b.v[2], a.v[3] + b.v[3] } };
      }

      US_NNLS_PLAIN inline static vec mul( vec a, vec b )
      {
         return { { a.v[0] * b.v[0], a.v[1] * b.v[1], a.v[2] * b.v[2], a.v[3] * b.v[3] } };
      }

      US_NNLS_PLAIN inline static vec fmadd( vec a, vec b, vec c )
      {
         return add( c, mul( a, b ) );
      }

      US_NNLS_PLAIN inline static nan_state nan_init()
      {
         return 0;
      }

      US_NNLS_PLAIN inline static bool has_nan( nan_state nan_m )
      {
         return nan_m != 0;
      }

      US_NNLS_PLAIN inline static double hsum( vec s )
      {
         return ( s.v[0] + s.v[1] ) + ( s.v[2] + s.v[3] );
      }

      US_NNLS_PLAIN inline static vec abs_nan_max( vec v, vec mxv, nan_state& nan_m )
      {
         vec out;
         for ( int i = 0; i < 4; i++ )
         {
            const double a = std::fabs( v.v[i] );
            if ( std::isnan( a ) )
            {
               nan_m    = 1;
               out.v[i] = mxv.v[i];
            }
            else
            {
               out.v[i] = ( a > mxv.v[i] ) ? a : mxv.v[i];
            }
         }
         return out;
      }

      US_NNLS_PLAIN inline static double hmax( vec m )
      {
         const double a = m.v[0] > m.v[1] ? m.v[0] : m.v[1];
         const double b = m.v[2] > m.v[3] ? m.v[2] : m.v[3];
         return a > b ? a : b;
      }

      US_NNLS_PLAIN inline static void prefetch( const void* )
      {
      }

      US_NNLS_PLAIN inline static void zeroupper()
      {
      }
};

// ============================================================================
// Instantiate unified SIMD kernels from us_nnls_kernels.inl
// ============================================================================

#ifdef US_NNLS_X64
#define US_NNLS_BACKEND_NS nnls_avx512
#define US_NNLS_BACKEND_ATTR US_NNLS_AVX512
#define US_NNLS_BACKEND_T NnlsAvx512Traits
#include "us_nnls_kernels.inl"
#undef US_NNLS_BACKEND_NS
#undef US_NNLS_BACKEND_ATTR
#undef US_NNLS_BACKEND_T

#define US_NNLS_BACKEND_NS nnls_avxfma
#define US_NNLS_BACKEND_ATTR US_NNLS_AVX_FMA
#define US_NNLS_BACKEND_T NnlsAvxFmaTraits
#include "us_nnls_kernels.inl"
#undef US_NNLS_BACKEND_NS
#undef US_NNLS_BACKEND_ATTR
#undef US_NNLS_BACKEND_T

#define US_NNLS_BACKEND_NS nnls_avx
#define US_NNLS_BACKEND_ATTR US_NNLS_AVX
#define US_NNLS_BACKEND_T NnlsAvxTraits
#include "us_nnls_kernels.inl"
#undef US_NNLS_BACKEND_NS
#undef US_NNLS_BACKEND_ATTR
#undef US_NNLS_BACKEND_T

#define US_NNLS_BACKEND_NS nnls_sse2
#define US_NNLS_BACKEND_ATTR US_NNLS_SSE2
#define US_NNLS_BACKEND_T NnlsSse2Traits
#include "us_nnls_kernels.inl"
#undef US_NNLS_BACKEND_NS
#undef US_NNLS_BACKEND_ATTR
#undef US_NNLS_BACKEND_T
#endif

#ifdef US_NNLS_ARM64
#define US_NNLS_BACKEND_NS nnls_neonfma
#define US_NNLS_BACKEND_ATTR US_NNLS_NEON
#define US_NNLS_BACKEND_T NnlsNeonFmaTraits
#include "us_nnls_kernels.inl"
#undef US_NNLS_BACKEND_NS
#undef US_NNLS_BACKEND_ATTR
#undef US_NNLS_BACKEND_T

#define US_NNLS_BACKEND_NS nnls_neon
#define US_NNLS_BACKEND_ATTR US_NNLS_NEON
#define US_NNLS_BACKEND_T NnlsNeonTraits
#include "us_nnls_kernels.inl"
#undef US_NNLS_BACKEND_NS
#undef US_NNLS_BACKEND_ATTR
#undef US_NNLS_BACKEND_T
#endif

#define US_NNLS_BACKEND_NS nnls_scalar
#define US_NNLS_BACKEND_ATTR US_NNLS_PLAIN
#define US_NNLS_BACKEND_T NnlsScalarTraits
#include "us_nnls_kernels.inl"
#undef US_NNLS_BACKEND_NS
#undef US_NNLS_BACKEND_ATTR
#undef US_NNLS_BACKEND_T

// ============================================================================
// Runtime SIMD dispatch table and wrappers
// ============================================================================
struct NnlsKernels
{
      double ( *max_abs_dd )( const double*, int );
      double ( *sumsq_dd )( const double*, int );
      void ( *copy_fd )( const float*, double*, int );
      void ( *scale_mul_dd )( double*, int, double );
      double ( *dot_dd )( const double*, const double*, int );
      void ( *dot4_dd )( const double*, const double*, const double*, const double*, const double*, int, double* );
      void ( *axpy_dd )( double*, double, const double*, int );
      void (
         *axpy4_dd )( double*, double, const double*, double, const double*, double, const double*, double, const double*, int );
      void ( *rot_cols_dd )( double*, double*, int, double, double );
};

#define US_NNLS_MAKE_KERNEL_TABLE( NS )                                                                                            \
   { &NS::max_abs_dd, &NS::sumsq_dd, &NS::copy_fd,  &NS::scale_mul_dd, &NS::dot_dd,                                                \
     &NS::dot4_dd,    &NS::axpy_dd,  &NS::axpy4_dd, &NS::rot_cols_dd }

US_NNLS_PLAIN static const NnlsKernels& nnls_kernels_for( US_Nnls::Simd simd )
{
   static constexpr NnlsKernels kScalar = US_NNLS_MAKE_KERNEL_TABLE( nnls_scalar );
#ifdef US_NNLS_X64
   static constexpr NnlsKernels kSse2   = US_NNLS_MAKE_KERNEL_TABLE( nnls_sse2 );
   static constexpr NnlsKernels kAvx    = US_NNLS_MAKE_KERNEL_TABLE( nnls_avx );
   static constexpr NnlsKernels kAvxFma = US_NNLS_MAKE_KERNEL_TABLE( nnls_avxfma );
   static constexpr NnlsKernels kAvx512 = US_NNLS_MAKE_KERNEL_TABLE( nnls_avx512 );
#elif defined( US_NNLS_ARM64 )
   static constexpr NnlsKernels kNeon    = US_NNLS_MAKE_KERNEL_TABLE( nnls_neon );
   static constexpr NnlsKernels kNeonFma = US_NNLS_MAKE_KERNEL_TABLE( nnls_neonfma );
#endif
   switch ( simd )
   {
#ifdef US_NNLS_X64
      case US_Nnls::Simd::Avx512:
         return kAvx512;
      case US_Nnls::Simd::AvxFma:
         return kAvxFma;
      case US_Nnls::Simd::Avx:
         return kAvx;
      case US_Nnls::Simd::Sse2:
         return kSse2;
#elif defined( US_NNLS_ARM64 )
      case US_Nnls::Simd::NeonFma:
         return kNeonFma;
      case US_Nnls::Simd::Neon:
         return kNeon;
#endif
      default:
         return kScalar;
   }
}

#undef US_NNLS_MAKE_KERNEL_TABLE

US_NNLS_PLAIN double nnls_max_abs( const double* v, int m, US_Nnls::Simd simd )
{
   return nnls_kernels_for( simd ).max_abs_dd( v, m );
}

US_NNLS_PLAIN double nnls_norm2_dd( const double* v, int m, US_Nnls::Simd simd )
{
   if ( m <= 0 )
   {
      return 0.0;
   }
   const double sum_sq = nnls_kernels_for( simd ).sumsq_dd( v, m );
   if ( sum_sq >= 1e-200 && sum_sq <= 1e+200 )
   {
      return std::sqrt( sum_sq );
   }
   return nnls_scaled_norm( v, m );
}

US_NNLS_PLAIN void nnls_copy_to_double( const double* src, double* dst, int m, US_Nnls::Simd simd )
{
   (void) simd;
   std::copy_n( src, m, dst );
}

US_NNLS_PLAIN void nnls_copy_to_double( const float* src, double* dst, int m, US_Nnls::Simd simd )
{
   nnls_kernels_for( simd ).copy_fd( src, dst, m );
}

template <typename T> US_NNLS_PLAIN void NnlsContigCols<T>::load_col( int j, int m, double* dst, US_Nnls::Simd simd ) const
{
   nnls_copy_to_double( data_ptr( j ), dst, m, simd );
}

US_NNLS_PLAIN void NnlsTikhonovCols::load_col( int j, int m, double* dst, US_Nnls::Simd simd ) const
{
   if ( m_data > 0 )
   {
      nnls_copy_to_double( data_ptr( j ), dst, m_data, simd );
   }
   for ( int i = m_data; i < m; i++ )
   {
      dst[i] = 0.0;
   }
   dst[m_data + j] = alpha;
}

US_NNLS_PLAIN double nnls_dot( const double* a, const double* b, int m, US_Nnls::Simd simd )
{
   return nnls_kernels_for( simd ).dot_dd( a, b, m );
}

US_NNLS_PLAIN void nnls_scale_dd( double* v, int m, double vnorm, US_Nnls::Simd simd )
{
   if ( vnorm >= 1e-100 && vnorm <= 1e+100 )
   {
      nnls_kernels_for( simd ).scale_mul_dd( v, m, 1.0 / vnorm );
   }
   else
   {
      int          exp_n  = 0;
      const double mant_n = std::frexp( vnorm, &exp_n );
      const double inv_m  = 1.0 / mant_n;
      for ( int i = 0; i < m; i++ )
      {
         v[i] = std::ldexp( v[i], -exp_n ) * inv_m;
      }
   }
}

// Compute w[index[iz]] = a_{index[iz]}^T r for all iz in [iz1, iz2]
// using L2-slabbed, column-grouped 4-column blocked passes over ColSource.
template <typename T, typename ColSource>
US_NNLS_PLAIN void nnls_compute_dual( const ColSource&         a,
                                      int                      m,
                                      const int*               index,
                                      int                      iz1,
                                      int                      iz2,
                                      const double*            r,
                                      double*                  w,
                                      US_Nnls::Simd            simd,
                                      const std::atomic<bool>* abort_flag = nullptr )
{
   for ( int iz = iz1; iz <= iz2; iz++ )
   {
      w[index[iz]] = 0.0;
   }

   if ( iz1 > iz2 )
   {
      return;
   }

   const int m_data = a.data_rows( m );
   if ( m_data > 0 )
   {
      switch ( simd )
      {
#ifdef US_NNLS_X64
         case US_Nnls::Simd::Avx512:
            nnls_avx512::compute_dual<T, ColSource>( a, m_data, index, iz1, iz2, r, w, abort_flag );
            break;
         case US_Nnls::Simd::AvxFma:
            nnls_avxfma::compute_dual<T, ColSource>( a, m_data, index, iz1, iz2, r, w, abort_flag );
            break;
         case US_Nnls::Simd::Avx:
            nnls_avx::compute_dual<T, ColSource>( a, m_data, index, iz1, iz2, r, w, abort_flag );
            break;
         case US_Nnls::Simd::Sse2:
            nnls_sse2::compute_dual<T, ColSource>( a, m_data, index, iz1, iz2, r, w, abort_flag );
            break;
#elif defined( US_NNLS_ARM64 )
         case US_Nnls::Simd::NeonFma:
            nnls_neonfma::compute_dual<T, ColSource>( a, m_data, index, iz1, iz2, r, w, abort_flag );
            break;
         case US_Nnls::Simd::Neon:
            nnls_neon::compute_dual<T, ColSource>( a, m_data, index, iz1, iz2, r, w, abort_flag );
            break;
#endif
         default:
            nnls_scalar::compute_dual<T, ColSource>( a, m_data, index, iz1, iz2, r, w, abort_flag );
            break;
      }
   }

   if ( a.has_tik() )
   {
      const double alpha = a.tik_alpha();
      for ( int iz = iz1; iz <= iz2; iz++ )
      {
         const int j = index[iz];
         w[j] += alpha * r[m_data + j];
      }
   }
}

US_NNLS_PLAIN void nnls_qt_vec( const std::vector<std::unique_ptr<double[]>>& q_chunks,
                                int                                           m,
                                int                                           k,
                                const double*                                 v,
                                double*                                       h,
                                US_Nnls::Simd                                 simd )
{
   const NnlsKernels& kernels = nnls_kernels_for( simd );
   int                i       = 0;
   for ( ; i + 3 < k; i += 4 )
   {
      const double* q0 = q_chunks[i >> 2].get();
      const double* q1 = q0 + m;
      const double* q2 = q1 + m;
      const double* q3 = q2 + m;
      kernels.dot4_dd( q0, q1, q2, q3, v, m, h + i );
   }
   for ( ; i < k; i++ )
   {
      const double* qi = q_chunks[i >> 2].get() + static_cast<size_t>( i & 3 ) * m;
      h[i]             = kernels.dot_dd( qi, v, m );
   }
}

US_NNLS_PLAIN void nnls_axpy( double* y, double alpha, const double* x, int m, US_Nnls::Simd simd )
{
   nnls_kernels_for( simd ).axpy_dd( y, alpha, x, m );
}

US_NNLS_PLAIN void nnls_sub_q_vec( double*                                       v,
                                   const std::vector<std::unique_ptr<double[]>>& q_chunks,
                                   int                                           m,
                                   int                                           k,
                                   const double*                                 h,
                                   US_Nnls::Simd                                 simd )
{
   const NnlsKernels& kernels = nnls_kernels_for( simd );
   int                i       = 0;
   for ( ; i + 3 < k; i += 4 )
   {
      const double* q0 = q_chunks[i >> 2].get();
      const double* q1 = q0 + m;
      const double* q2 = q1 + m;
      const double* q3 = q2 + m;
      kernels.axpy4_dd( v, -h[i], q0, -h[i + 1], q1, -h[i + 2], q2, -h[i + 3], q3, m );
   }
   for ( ; i < k; i++ )
   {
      const double* qi = q_chunks[i >> 2].get() + static_cast<size_t>( i & 3 ) * m;
      kernels.axpy_dd( v, -h[i], qi, m );
   }
}

US_NNLS_PLAIN void nnls_rot_cols( double* q0, double* q1, int m, double cc, double ss, US_Nnls::Simd simd )
{
   nnls_kernels_for( simd ).rot_cols_dd( q0, q1, m, cc, ss );
}

US_NNLS_PLAIN void nnls_backsolve( const double* R, int r_stride, int k, const double* c, double* zz )
{
   std::copy_n( c, k, zz );
   for ( int l = k - 1; l >= 0; l-- )
   {
      const double* col = R + static_cast<size_t>( l ) * r_stride;
      const double  z   = zz[l] / col[l];
      zz[l]             = z;
      for ( int i = 0; i < l; i++ )
      {
         zz[i] -= col[i] * z;
      }
   }
}

US_NNLS_PLAIN void nnls_reorth_residual( const std::vector<std::unique_ptr<double[]>>& q_chunks,
                                         int                                           m,
                                         int                                           k,
                                         double*                                       c,
                                         double*                                       r,
                                         double*                                       dc,
                                         US_Nnls::Simd                                 simd )
{
   if ( k <= 0 )
   {
      return;
   }
   nnls_qt_vec( q_chunks, m, k, r, dc, simd );
   for ( int i = 0; i < k; i++ )
   {
      c[i] += dc[i];
   }
   nnls_sub_q_vec( r, q_chunks, m, k, dc, simd );
}

// Largest m of the small-m solver
constexpr int             nnls_small_max_m = 32;

// Apply a constructed Householder transformation (u, up) to one vector.
// b_raw = up * u[lpivot] < 0; b_inv is its inverse, or 0 where that is unsafe.
US_NNLS_PLAIN inline void nnls_h12_apply_small( int                            lpivot,
                                                int                            l1,
                                                int                            m,
                                                const double* US_NNLS_RESTRICT u,
                                                double                         up,
                                                double                         b_raw,
                                                double                         b_inv,
                                                double* US_NNLS_RESTRICT       col )
{
   double sm = col[lpivot] * up;
   for ( int k = l1; k < m; k++ )
   {
      sm += col[k] * u[k];
   }
   if ( sm != 0.0 )
   {
      const double factor = ( b_inv != 0.0 ) ? ( sm * b_inv ) : ( sm / b_raw );
      col[lpivot]         = col[lpivot] + factor * up;
      for ( int k = l1; k < m; k++ )
      {
         col[k] = col[k] + factor * u[k];
      }
   }
}

inline double nnls_h12_inverse( double b_raw )
{
   return ( b_raw <= -1e-200 && b_raw >= -1e+200 ) ? ( 1.0 / b_raw ) : 0.0;
}

// Unit-stride double Householder transformation of the small-m solver (handles
// extreme/subnormal norms without overflow).  cm, if not null, is one vector.
US_NNLS_PLAIN inline void nnls_h12_small( int                      mode,
                                          int                      lpivot,
                                          int                      l1,
                                          int                      m,
                                          double* US_NNLS_RESTRICT u,
                                          double*                  up,
                                          double* US_NNLS_RESTRICT cm )
{
   if ( lpivot < 0 || lpivot >= l1 || l1 >= m )
   {
      return;
   }

   double cl = std::fabs( u[lpivot] );
   if ( mode == 2 )
   {
      if ( cl <= 0.0 || !std::isfinite( cl ) )
      {
         return;
      }
   }
   else
   {
      for ( int j = l1; j < m; j++ )
      {
         const double d = std::fabs( u[j] );
         if ( std::isnan( d ) || d > cl )
         {
            cl = d;
         }
      }
      if ( cl <= 0.0 || !std::isfinite( cl ) )
      {
         return;
      }

      double sm = 0.0;
      if ( cl >= 1e-200 && cl <= 1e+200 )
      {
         const double clinv = 1.0 / cl;
         double       d1    = u[lpivot] * clinv;
         sm                 = d1 * d1;
         for ( int j = l1; j < m; j++ )
         {
            d1 = u[j] * clinv;
            sm += d1 * d1;
         }
      }
      else
      {
         double d1 = u[lpivot] / cl;
         sm        = d1 * d1;
         for ( int j = l1; j < m; j++ )
         {
            d1 = u[j] / cl;
            sm += d1 * d1;
         }
      }

      cl *= std::sqrt( sm );
      if ( u[lpivot] > 0.0 )
      {
         cl = -cl;
      }
      *up       = u[lpivot] - cl;
      u[lpivot] = cl;
   }

   if ( cm == nullptr )
   {
      return;
   }

   const double b_raw = ( *up ) * u[lpivot];
   if ( !( b_raw < 0.0 ) || !std::isfinite( b_raw ) )
   {
      return;
   }

   nnls_h12_apply_small( lpivot, l1, m, u, *up, b_raw, nnls_h12_inverse( b_raw ), cm );
}

// Solve R_P z = z in place, column by column; column l of R_P is aw[index[l]].
US_NNLS_PLAIN inline void nnls_backsolve_small( const double* aw, int m, const int* index, int nsetp, double* US_NNLS_RESTRICT zz )
{
   for ( int l = nsetp - 1; l >= 0; l-- )
   {
      const double* col = aw + static_cast<size_t>( index[l] ) * m;
      const double  z   = zz[l] / col[l];
      zz[l]             = z;
      for ( int i = 0; i < l; i++ )
      {
         zz[i] -= col[i] * z;
      }
   }
}

// Index in Z of the largest positive dual, compared in the units of the caller's
// A (w[j] * 2^col_exp[j], which may not be representable).  -1 if there is none.
US_NNLS_PLAIN US_NNLS_NOINLINE int nnls_select_scaled( const double* w, const int* col_exp, const int* index, int iz1, int iz2 )
{
   int    best      = -1;
   int    best_exp  = 0;
   double best_mant = 0.0;
   for ( int iz = iz1; iz <= iz2; iz++ )
   {
      const int j = index[iz];
      if ( w[j] > 0.0 )
      {
         int          e    = 0;
         const double mant = std::frexp( w[j], &e );
         e += col_exp[j];
         if ( best < 0 || e > best_exp || ( e == best_exp && mant > best_mant ) )
         {
            best      = iz;
            best_exp  = e;
            best_mant = mant;
         }
      }
   }
   return best;
}

// Solver for m <= nnls_small_max_m (ISA-independent so SIMD and scalar stay
// 100% bit-identical): copies A and B to stack storage (heap when n > NMAX)
// and solves via single-lane double Householder Lawson-Hanson.  Caller's A and
// B remain strictly read-only.  Requires m <= MMAX and, when n <= NMAX,
// m * n <= MMAX * NMAX.  noinline:  each instance keeps its own stack frame, so
// the smallest one needs no stack probe (__chkstk) on MSVC.
template <class T, class OutT, class ColSource, int MMAX, int NMAX>
US_NNLS_PLAIN US_NNLS_NOINLINE int nnls_small_m( const ColSource&         a,
                                                 int                      m,
                                                 int                      n,
                                                 const T*                 b,
                                                 OutT*                    x,
                                                 double*                  rnorm,
                                                 OutT*                    wp,
                                                 int*                     indexp,
                                                 int                      itmax,
                                                 const std::atomic<bool>* abort_flag )
{
   double                    a_stack[MMAX * NMAX];
   double                    b_stack[MMAX];
   double                    w_stack[NMAX];
   double                    x_stack[NMAX];
   double                    zz_stack[MMAX];
   int                       idx_stack[NMAX];
   std::unique_ptr<double[]> scratch;
   std::unique_ptr<int[]>    idx_heap;

   double*                   aw    = a_stack;
   double*                   bw    = b_stack;
   double*                   w_dbl = w_stack;
   double*                   x_dbl = x_stack;
   double*                   zz    = zz_stack;
   int*                      index = indexp;

   if ( n > NMAX )
   {
      const size_t nsz = static_cast<size_t>( n );
      const size_t msz = static_cast<size_t>( m );
      scratch.reset( new double[msz * nsz + 2 * msz + 2 * nsz] );
      aw    = scratch.get();
      bw    = aw + msz * nsz;
      zz    = bw + msz;
      w_dbl = zz + msz;
      x_dbl = w_dbl + nsz;
   }
   if ( index == nullptr )
   {
      if ( n <= NMAX )
      {
         index = idx_stack;
      }
      else
      {
         idx_heap.reset( new int[static_cast<size_t>( n )] );
         index = idx_heap.get();
      }
   }

   // Copy A and B widened to double (read-only caller buffers).
   // Track max IEEE-754 exponent bits in integers: avoids FP dependency chains,
   // fabs, isnan, and frexp on the common normal-range path while catching any
   // column of A, or B, with NaN/Inf (0x7ff), only zeros/subnormals (0x000), or
   // an extreme largest magnitude (> 2^+-64).
   constexpr uint64_t kExpMask = 0x7ff0000000000000ull;
   constexpr uint64_t kExpLo   = ( 1023ull - 64ull ) << 52;
   constexpr uint64_t kExpHi   = ( 1023ull + 64ull ) << 52;

   bool               a_extreme = false;
   for ( int j = 0; j < n; j++ )
   {
      double* dst = aw + static_cast<size_t>( j ) * m;
      a.load_col( j, m, dst, US_Nnls::Simd::Scalar );
      uint64_t col_max = 0;
      for ( int i = 0; i < m; i++ )
      {
         const double val  = dst[i];
         uint64_t     bits = 0;
         std::memcpy( &bits, &val, sizeof( bits ) );
         const uint64_t exp_b = bits & kExpMask;
         if ( exp_b > col_max )
         {
            col_max = exp_b;
         }
      }
      a_extreme |= ( col_max < kExpLo ) | ( col_max > kExpHi );
   }

   uint64_t  b_max_exp = 0;
   const int b_rows    = a.data_rows( m );
   for ( int i = 0; i < b_rows; i++ )
   {
      const double val = static_cast<double>( b[i] );
      bw[i]            = val;
      uint64_t bits    = 0;
      std::memcpy( &bits, &val, sizeof( bits ) );
      const uint64_t exp_b = bits & kExpMask;
      if ( exp_b > b_max_exp )
      {
         b_max_exp = exp_b;
      }
   }
   for ( int i = b_rows; i < m; i++ )
   {
      bw[i] = 0.0;
   }

   for ( int j = 0; j < n; j++ )
   {
      x_dbl[j] = 0.0;
      w_dbl[j] = 0.0;
      index[j] = j;
   }

   const bool       aborted         = abort_flag && abort_flag->load( std::memory_order_relaxed );
   bool             a_has_nonfinite = false;
   int              exp_b           = 0;
   std::vector<int> col_exp_vec; // 2^col_exp[j] scales column j; empty if unscaled

   // Slow path for B only if zero, subnormal, extreme, NaN, or Inf.
   if ( b_max_exp < kExpLo || b_max_exp > kExpHi )
   {
      double b_abs_max = 0.0;
      for ( int i = 0; i < m; i++ )
      {
         const double av = std::fabs( bw[i] );
         if ( std::isnan( av ) )
         {
            b_abs_max = av;
            break;
         }
         if ( av > b_abs_max )
         {
            b_abs_max = av;
         }
      }
      if ( !std::isfinite( b_abs_max ) || b_abs_max == 0.0 )
      {
         for ( int j = 0; j < n; j++ )
         {
            x[j] = OutT( 0 );
            if ( wp != nullptr )
            {
               // the dual at x = 0 is A^T b (NaN or Inf for such a b)
               double sm = 0.0;
               for ( int i = 0; b_abs_max != 0.0 && i < m; i++ )
               {
                  sm += aw[static_cast<size_t>( j ) * m + i] * bw[i];
               }
               wp[j] = static_cast<OutT>( sm );
            }
         }
         if ( rnorm != nullptr )
         {
            *rnorm = b_abs_max;
         }
         return aborted ? 3 : 0;
      }
      (void) std::frexp( b_abs_max, &exp_b );
      if ( std::abs( exp_b ) <= 64 )
      {
         exp_b = 0;
      }
      else
      {
         for ( int i = 0; i < m; i++ )
         {
            bw[i] = std::ldexp( bw[i], -exp_b );
         }
      }
   }

   // Slow path for A only if a column is zero, subnormal, extreme, or not finite:
   // each column out of range gets its own power of 2, so that columns of very
   // different magnitude keep their Householder products representable.
   if ( a_extreme )
   {
      col_exp_vec.assign( static_cast<size_t>( n ), 0 );
      bool scaled = false;
      bool zero_a = true;
      for ( int j = 0; j < n; j++ )
      {
         double* col       = aw + static_cast<size_t>( j ) * m;
         double  a_fin_max = 0.0;
         for ( int i = 0; i < m; i++ )
         {
            const double av = std::fabs( col[i] );
            if ( !std::isfinite( av ) )
            {
               a_has_nonfinite = true;
            }
            else if ( av > a_fin_max )
            {
               a_fin_max = av;
            }
         }
         if ( a_fin_max == 0.0 )
         {
            continue;
         }
         zero_a    = false;
         int exp_a = 0;
         (void) std::frexp( a_fin_max, &exp_a );
         if ( std::abs( exp_a ) > 64 )
         {
            for ( int i = 0; i < m; i++ )
            {
               col[i] = std::ldexp( col[i], -exp_a );
            }
            col_exp_vec[j] = exp_a;
            scaled         = true;
         }
      }
      if ( zero_a )
      {
         for ( int j = 0; j < n; j++ )
         {
            x[j] = OutT( 0 );
            if ( wp != nullptr )
            {
               wp[j] = OutT( 0 );
            }
         }
         if ( rnorm != nullptr )
         {
            const double rn = nnls_scaled_norm( bw, m );
            *rnorm          = ( exp_b != 0 ) ? std::ldexp( rn, exp_b ) : rn;
         }
         return aborted ? 3 : 0;
      }
      if ( !scaled )
      {
         col_exp_vec.clear();
      }
   }
   const int* col_exp = col_exp_vec.empty() ? nullptr : col_exp_vec.data();

   if ( itmax <= 0 )
   {
      itmax = n * 3;
   }

   int          iz1         = 0;
   int          iz2         = n - 1;
   int          nsetp       = 0;
   int          npp1        = 0;
   int          iter        = 0;
   int          outer_iters = 0;
   int          ret         = 0;
   const double dfact       = 0.01;

   while ( iz1 <= iz2 && nsetp < m )
   {
      if ( abort_flag && abort_flag->load( std::memory_order_relaxed ) )
      {
         ret = 3;
         break;
      }
      outer_iters++;

      // Compute dual gradient w[j] = a_j^T b (for rows npp1..m-1)
      for ( int iz = iz1; iz <= iz2; iz++ )
      {
         const int     j   = index[iz];
         const double* col = aw + static_cast<size_t>( j ) * m;
         if ( a_has_nonfinite )
         {
            bool col_ok = true;
            for ( int i = 0; i < m; i++ )
            {
               if ( !std::isfinite( col[i] ) )
               {
                  col_ok = false;
                  break;
               }
            }
            if ( !col_ok )
            {
               w_dbl[j] = 0.0;
               continue;
            }
         }
         double sm = 0.0;
         for ( int i = npp1; i < m; i++ )
         {
            sm += col[i] * bw[i];
         }
         w_dbl[j] = sm;
      }

      double wmax   = 0.0;
      int    izmax  = 0;
      int    j_best = 0;
      double up     = 0.0;

      while ( true )
      {
         wmax = 0.0;
         if ( col_exp == nullptr )
         {
            for ( int iz = iz1; iz <= iz2; iz++ )
            {
               const int j = index[iz];
               if ( w_dbl[j] > wmax )
               {
                  wmax  = w_dbl[j];
                  izmax = iz;
               }
            }
         }
         else
         {
            const int iz = nnls_select_scaled( w_dbl, col_exp, index, iz1, iz2 );
            if ( iz >= 0 )
            {
               izmax = iz;
               wmax  = w_dbl[index[iz]];
            }
         }

         if ( !( wmax > 0.0 ) )
         {
            break;
         }

         j_best             = index[izmax];
         double*      col   = aw + static_cast<size_t>( j_best ) * m;
         // mode 1 changes only the pivot element of col
         const double asave = col[npp1];

         up = 0.0;
         nnls_h12_small( 1, npp1, npp1 + 1, m, col, &up, nullptr );

         double unorm = 0.0;
         if ( nsetp > 0 )
         {
            double usq = 0.0;
            for ( int i = 0; i < nsetp; i++ )
            {
               usq += col[i] * col[i];
            }
            if ( usq >= 1e-200 && usq <= 1e+200 )
            {
               unorm = std::sqrt( usq );
            }
            else
            {
               unorm = nnls_scaled_norm( col, nsetp );
            }
         }

         const double diag = col[npp1];
         if ( std::isfinite( unorm ) && std::isfinite( diag ) && ( std::fabs( diag ) > 0.0 ) &&
              ( unorm + std::fabs( diag ) * dfact > unorm ) )
         {
            for ( int i = 0; i < m; i++ )
            {
               zz[i] = bw[i];
            }
            nnls_h12_small( 2, npp1, npp1 + 1, m, col, &up, zz );
            const double ztest = zz[npp1] / diag;
            if ( std::isfinite( ztest ) && ( ztest > 0.0 ) )
            {
               break;
            }
         }

         col[npp1]     = asave;
         w_dbl[j_best] = 0.0;
      }

      if ( ret != 0 || !( wmax > 0.0 ) )
      {
         break;
      }

      // Accept j_best into passive set P
      for ( int i = 0; i < m; i++ )
      {
         bw[i] = zz[i];
      }
      index[izmax] = index[iz1];
      index[iz1]   = j_best;
      iz1++;
      nsetp = npp1 + 1;
      npp1++;

      if ( iz1 <= iz2 && npp1 < m )
      {
         const double* piv   = aw + static_cast<size_t>( j_best ) * m;
         const double  b_raw = up * piv[npp1 - 1];
         if ( b_raw < 0.0 && std::isfinite( b_raw ) )
         {
            const double b_inv = nnls_h12_inverse( b_raw );
            for ( int iz = iz1; iz <= iz2; iz++ )
            {
               double* zcol = aw + static_cast<size_t>( index[iz] ) * m;
               nnls_h12_apply_small( npp1 - 1, npp1, m, piv, up, b_raw, b_inv, zcol );
            }
         }
      }

      if ( npp1 < m )
      {
         double* piv = aw + static_cast<size_t>( j_best ) * m;
         for ( int i = npp1; i < m; i++ )
         {
            piv[i] = 0.0;
         }
      }
      w_dbl[j_best] = 0.0;

      // Backsolve R_P z = b[0..nsetp-1]
      nnls_backsolve_small( aw, m, index, nsetp, zz );

      // Secondary loop: enforce x >= 0 via Givens rotations
      while ( ++iter <= itmax )
      {
         double alpha = 2.0;
         int    ip_rm = -1;
         for ( int ip = 0; ip < nsetp; ip++ )
         {
            const int col_idx = index[ip];
            if ( zz[ip] <= 0.0 )
            {
               const double t = -x_dbl[col_idx] / ( zz[ip] - x_dbl[col_idx] );
               if ( alpha > t )
               {
                  alpha = t;
                  ip_rm = ip;
               }
            }
         }

         if ( alpha == 2.0 )
         {
            break;
         }

         for ( int ip = 0; ip < nsetp; ip++ )
         {
            const int col_idx = index[ip];
            x_dbl[col_idx]    = x_dbl[col_idx] + alpha * ( zz[ip] - x_dbl[col_idx] );
         }

         int pfeas = 1;
         do
         {
            const int col_rm = index[ip_rm];
            x_dbl[col_rm]    = 0.0;

            for ( int j = ip_rm + 1; j < nsetp; j++ )
            {
               const int ii = index[j];
               index[j - 1] = ii;
               double* ai   = aw + static_cast<size_t>( ii ) * m;
               double  cc   = 0.0;
               double  ss   = 0.0;
               double  sig  = 0.0;
               nnls_givens( ai[j - 1], ai[j], &cc, &ss, &sig );
               ai[j - 1] = sig;
               ai[j]     = 0.0;

               for ( int l = 0; l < n; l++ )
               {
                  if ( l != ii )
                  {
                     double*      al   = aw + static_cast<size_t>( l ) * m;
                     const double temp = al[j - 1];
                     al[j - 1]         = cc * temp + ss * al[j];
                     al[j]             = ( -ss ) * temp + cc * al[j];
                  }
               }

               const double temp = bw[j - 1];
               bw[j - 1]         = cc * temp + ss * bw[j];
               bw[j]             = ( -ss ) * temp + cc * bw[j];
            }

            npp1 = nsetp - 1;
            nsetp--;
            iz1--;
            index[iz1] = col_rm;

            pfeas = 1;
            for ( int j = 0; j < nsetp; j++ )
            {
               if ( x_dbl[index[j]] <= 0.0 )
               {
                  ip_rm = j;
                  pfeas = 0;
                  break;
               }
            }
         } while ( pfeas == 0 );

         for ( int i = 0; i < m; i++ )
         {
            zz[i] = bw[i];
         }
         nnls_backsolve_small( aw, m, index, nsetp, zz );
      }

      if ( iter > itmax )
      {
         ret = 1;
         break;
      }

      for ( int ip = 0; ip < nsetp; ip++ )
      {
         x_dbl[index[ip]] = zz[ip];
      }
   }

   for ( int j = 0; j < n; j++ )
   {
      const int shift = exp_b - ( ( col_exp != nullptr ) ? col_exp[j] : 0 );
      x[j]            = static_cast<OutT>( ( shift != 0 ) ? std::ldexp( x_dbl[j], shift ) : x_dbl[j] );
   }

   if ( wp != nullptr )
   {
      if ( nsetp == m && ret == 0 )
      {
         for ( int j = 0; j < n; j++ )
         {
            wp[j] = OutT( 0 );
         }
      }
      else
      {
         for ( int j = 0; j < n; j++ )
         {
            const int shift = exp_b + ( ( col_exp != nullptr ) ? col_exp[j] : 0 );
            wp[j]           = static_cast<OutT>( ( shift != 0 ) ? std::ldexp( w_dbl[j], shift ) : w_dbl[j] );
         }
      }
   }

   if ( rnorm != nullptr )
   {
      double rn = 0.0;
      if ( nsetp == m && ret == 0 )
      {
         rn = 0.0;
      }
      else if ( ret == 1 && nsetp > 0 )
      {
         double d1[MMAX];
         for ( int ii = 0; ii < nsetp; ii++ )
         {
            double val = bw[ii];
            for ( int l = ii; l < nsetp; l++ )
            {
               val -= aw[static_cast<size_t>( index[l] ) * m + ii] * x_dbl[index[l]];
            }
            d1[ii] = val;
         }
         const double r_n = ( npp1 < m ) ? nnls_scaled_norm( bw + npp1, m - npp1 ) : 0.0;
         const double d_n = nnls_scaled_norm( d1, nsetp );
         const double mx  = std::max( r_n, d_n );
         if ( !( mx > 0.0 ) || !std::isfinite( mx ) )
         {
            rn = mx;
         }
         else
         {
            const double tr = r_n / mx;
            const double td = d_n / mx;
            rn              = mx * std::sqrt( tr * tr + td * td );
         }
      }
      else if ( npp1 < m )
      {
         double sum_sq = 0.0;
         for ( int i = npp1; i < m; i++ )
         {
            sum_sq += bw[i] * bw[i];
         }
         rn = ( sum_sq >= 1e-200 && sum_sq <= 1e+200 ) ? std::sqrt( sum_sq ) : nnls_scaled_norm( bw + npp1, m - npp1 );
      }
      *rnorm = ( exp_b != 0 ) ? std::ldexp( rn, exp_b ) : rn;
   }

   nnls_outer_iters_last = outer_iters;
   return ret;
}

// Remove active column at position ip_rm from P using Givens rotations on R_P,
// c, and Q_P, and restore its component into residual r.
US_NNLS_PLAIN static int nnls_remove_from_passive( int                                     ip_rm,
                                                   int*                                    index,
                                                   double*                                 x_dbl,
                                                   std::vector<double>&                    R,
                                                   int                                     q_cap,
                                                   double*                                 c,
                                                   std::vector<std::unique_ptr<double[]>>& q_chunks,
                                                   int                                     m,
                                                   double*                                 r,
                                                   int&                                    nsetp,
                                                   int&                                    iz1,
                                                   US_Nnls::Simd                           simd )
{
   auto      q_col_ptr = [&]( int col ) -> double* { return q_chunks[col >> 2].get() + static_cast<size_t>( col & 3 ) * m; };
   const int col_rm    = index[ip_rm];
   x_dbl[col_rm]       = 0.0;

   for ( int j = ip_rm; j < nsetp - 1; j++ )
   {
      index[j] = index[j + 1];
      std::copy_n( R.data() + static_cast<size_t>( j + 1 ) * q_cap, j + 2, R.data() + static_cast<size_t>( j ) * q_cap );
   }

   for ( int j = ip_rm; j < nsetp - 1; j++ )
   {
      double  cc  = 0.0;
      double  ss  = 0.0;
      double  sig = 0.0;
      double* rj  = R.data() + static_cast<size_t>( j ) * q_cap;
      nnls_givens( rj[j], rj[j + 1], &cc, &ss, &sig );
      rj[j]     = sig;
      rj[j + 1] = 0.0;

      for ( int l = j + 1; l < nsetp - 1; l++ )
      {
         double*      rl = R.data() + static_cast<size_t>( l ) * q_cap;
         const double t0 = rl[j];
         const double t1 = rl[j + 1];
         rl[j]           = cc * t0 + ss * t1;
         rl[j + 1]       = ( -ss ) * t0 + cc * t1;
      }

      const double c0 = c[j];
      const double c1 = c[j + 1];
      c[j]            = cc * c0 + ss * c1;
      c[j + 1]        = ( -ss ) * c0 + cc * c1;

      nnls_rot_cols( q_col_ptr( j ), q_col_ptr( j + 1 ), m, cc, ss, simd );
   }

   nsetp--;
   iz1--;
   index[iz1] = col_rm;
   nnls_axpy( r, c[nsetp], q_col_ptr( nsetp ), m, simd );
   return col_rm;
}
} // namespace

bool US_Nnls::preserves_inputs() noexcept
{
#ifdef _BF_NNLS_
   return libnnls0.nnls == nullptr;
#else
   return true;
#endif
}

US_Nnls::Simd US_Nnls::active_simd() noexcept
{
   const Simd mode = nnls_simd_mode.load( std::memory_order_relaxed );
   if ( mode == Simd::Scalar )
   {
      return Simd::Scalar;
   }
#ifdef US_NNLS_X64
   static const NnlsCpuFeatures cpu = nnls_detect_cpu();
   switch ( mode )
   {
      case Simd::Sse2:
         return Simd::Sse2;
      case Simd::Avx:
         return cpu.avx ? Simd::Avx : Simd::Sse2;
      case Simd::AvxFma:
         return cpu.avxfma ? Simd::AvxFma : ( cpu.avx ? Simd::Avx : Simd::Sse2 );
      case Simd::Avx512:
      case Simd::AutoFast:
         return cpu.avx512 ? Simd::Avx512 : ( cpu.avxfma ? Simd::AvxFma : ( cpu.avx ? Simd::Avx : Simd::Sse2 ) );
      case Simd::Neon:
      case Simd::NeonFma:
         return Simd::Scalar;
      case Simd::Auto:
      default:
         return cpu.avx ? Simd::Avx : Simd::Sse2;
   }
#elif defined( US_NNLS_ARM64 )
   switch ( mode )
   {
      case Simd::Neon:
      case Simd::Auto:
         return Simd::Neon;
      case Simd::NeonFma:
      case Simd::AutoFast:
         return Simd::NeonFma;
      default:
         return Simd::Scalar;
   }
#else
   return Simd::Scalar;
#endif
}

US_Nnls::Simd US_Nnls::set_simd( Simd mode ) noexcept
{
   return nnls_simd_mode.exchange( mode, std::memory_order_relaxed );
}

int US_Nnls::last_outer_iters() noexcept
{
   return nnls_outer_iters_last;
}

// The Lazy-QR Lawson & Hanson NNLS (see US_Nnls::solve).
// A and B are never modified.  Q_P, R_P, c, r and w are kept in double even
// when T is float (float-A / double-QR).
template <class T, class OutT, class ColSource>
US_NNLS_PLAIN static int nnls_core( const ColSource&         a,
                                    int                      m,
                                    int                      n,
                                    const T*                 b,
                                    OutT*                    x,
                                    double*                  rnorm,
                                    OutT*                    wp,
                                    OutT*                    zzp,
                                    int*                     indexp,
                                    int                      itmax,
                                    const std::atomic<bool>* abort_flag,
                                    const US_Nnls::Options&  opts )
{
   /* Check the parameters */
   if ( m <= 0 || n <= 0 || b == nullptr || x == nullptr )
   {
      return 2;
   }

   (void) zzp;

   // Small-m solver: the choice depends ONLY on m and n (never on ISA), so SIMD
   // and scalar stay 100% bit-identical.  The first instance has a small frame.
   // Warm-start options are gracefully ignored for m <= nnls_small_max_m.
   if ( m <= 16 && n <= 16 )
   {
      return nnls_small_m<T, OutT, ColSource, 16, 16>( a, m, n, b, x, rnorm, wp, indexp, itmax, abort_flag );
   }
   if ( m <= nnls_small_max_m )
   {
      return nnls_small_m<T, OutT, ColSource, nnls_small_max_m, 64>( a, m, n, b, x, rnorm, wp, indexp, itmax, abort_flag );
   }

   const US_Nnls::Simd                    simd  = US_Nnls::active_simd();
   const int                              k_max = std::min( m, n );

   // Scratch buffers kept in double precision for both float and double A.
   std::vector<double>                    work_r( static_cast<size_t>( m ) );
   std::vector<double>                    work_r_scaled;
   std::vector<double>                    work_v( static_cast<size_t>( m ) );
   std::vector<double>                    work_h( static_cast<size_t>( k_max ) );
   std::vector<double>                    work_h1( static_cast<size_t>( k_max ) );
   std::vector<double>                    work_h2( static_cast<size_t>( k_max ) );
   std::vector<double>                    work_dc( static_cast<size_t>( k_max ) );
   std::vector<double>                    work_c( static_cast<size_t>( k_max ) );
   std::vector<double>                    work_zz( static_cast<size_t>( k_max ) );
   std::vector<double>                    work_w( static_cast<size_t>( n ) );
   std::vector<double>                    work_x( static_cast<size_t>( n ) );
   std::vector<int>                       work_index( static_cast<size_t>( n ) );

   double*                                r     = work_r.data();
   double*                                v     = work_v.data();
   double*                                h     = work_h.data();
   double*                                h1    = work_h1.data();
   double*                                h2    = work_h2.data();
   double*                                dc    = work_dc.data();
   double*                                c     = work_c.data();
   double*                                zz    = work_zz.data();
   double*                                w_dbl = work_w.data();
   double*                                x_dbl = work_x.data();
   int*                                   index = work_index.data();

   std::vector<std::unique_ptr<double[]>> q_chunks;
   auto q_col_ptr = [&]( int col ) -> double* { return q_chunks[col >> 2].get() + static_cast<size_t>( col & 3 ) * m; };

   int  q_cap = ( k_max <= 32 ) ? k_max : 16;
   std::vector<double> R( static_cast<size_t>( q_cap ) * q_cap, 0.0 );

   for ( int j = 0; j < n; j++ )
   {
      w_dbl[j] = 0.0;
      x_dbl[j] = 0.0;
      x[j]     = OutT( 0 );
      index[j] = j;
   }
   const int b_rows = a.data_rows( m );
   for ( int i = 0; i < b_rows; i++ )
   {
      r[i] = static_cast<double>( b[i] );
   }
   for ( int i = b_rows; i < m; i++ )
   {
      r[i] = 0.0;
   }

   if ( itmax <= 0 )
   {
      itmax = n * 3;
   }

   int          iz1           = 0;
   int          iz2           = n - 1;
   int          nsetp         = 0;
   int          iter          = 0;
   int          outer_iters   = 0;
   int          ret           = 0;
   double       r_reorth_norm = nnls_norm2_dd( r, m, simd );
   int          dual_exp      = 0;

   const double dfact = 0.01; // Full double QR independence factor for both double and float A

   // Helper: grow Q_P and R_P storage for one more active column at nsetp.
   auto         ensure_qr_capacity = [&]()
   {
      if ( static_cast<size_t>( nsetp >> 2 ) >= q_chunks.size() )
      {
         // Intentionally uninitialized allocation in C++17 (prior to C++20 make_unique_for_overwrite).
         q_chunks.push_back( std::unique_ptr<double[]>( new double[4 * static_cast<size_t>( m )] ) );
      }
      if ( nsetp >= q_cap )
      {
         const int           new_cap = std::min( k_max, q_cap < 16 ? 16 : q_cap * 2 );
         std::vector<double> new_R( static_cast<size_t>( new_cap ) * new_cap, 0.0 );
         for ( int col = 0; col < nsetp; col++ )
         {
            std::copy_n(
               R.data() + static_cast<size_t>( col ) * q_cap, col + 1, new_R.data() + static_cast<size_t>( col ) * new_cap );
         }
         R.swap( new_R );
         q_cap = new_cap;
      }
   };

   // Active-set warm-starting: seed P with initial_active[0..initial_nsetp-1]
   // via CGS2, then prune any non-positive z via Givens removals before the outer loop.
   if ( opts.initial_active != nullptr && opts.initial_nsetp > 0 && std::isfinite( nnls_max_abs( r, m, simd ) ) )
   {
      std::vector<int> pos( static_cast<size_t>( n ) );
      for ( int j = 0; j < n; j++ )
      {
         pos[j] = j;
      }

      for ( int s = 0; s < opts.initial_nsetp && nsetp < k_max; s++ )
      {
         if ( abort_flag && abort_flag->load( std::memory_order_relaxed ) )
         {
            ret = 3;
            break;
         }

         const int j = opts.initial_active[s];
         if ( j < 0 || j >= n || pos[j] < iz1 )
         {
            continue;
         }

         double* q_new = nullptr;
         double  vnorm = 0.0;
         if ( nsetp == 0 )
         {
            if ( q_chunks.empty() )
            {
               q_chunks.push_back( std::unique_ptr<double[]>( new double[4 * static_cast<size_t>( m )] ) );
            }
            q_new = q_col_ptr( 0 );
            a.load_col( j, m, q_new, simd );
            vnorm = nnls_norm2_dd( q_new, m, simd );
         }
         else
         {
            a.load_col( j, m, v, simd );
            nnls_qt_vec( q_chunks, m, nsetp, v, h1, simd );
            nnls_sub_q_vec( v, q_chunks, m, nsetp, h1, simd );

            nnls_qt_vec( q_chunks, m, nsetp, v, h2, simd );
            nnls_sub_q_vec( v, q_chunks, m, nsetp, h2, simd );

            for ( int i = 0; i < nsetp; i++ )
            {
               h[i] = h1[i] + h2[i];
            }
            vnorm = nnls_norm2_dd( v, m, simd );
         }

         const double unorm = ( nsetp > 0 ) ? nnls_norm2_dd( h, nsetp, simd ) : 0.0;
         if ( !( std::isfinite( unorm ) && std::isfinite( vnorm ) && ( vnorm > 0.0 ) && ( unorm + vnorm * dfact > unorm ) ) )
         {
            continue;
         }

         ensure_qr_capacity();
         q_new = q_col_ptr( nsetp );
         if ( nsetp > 0 )
         {
            std::copy_n( v, m, q_new );
         }
         nnls_scale_dd( q_new, m, vnorm, simd );
         const double c_new = nnls_dot( q_new, r, m, simd );
         if ( !std::isfinite( c_new ) )
         {
            continue;
         }

         double* r_col = R.data() + static_cast<size_t>( nsetp ) * q_cap;
         for ( int i = 0; i < nsetp; i++ )
         {
            r_col[i] = h[i];
         }
         r_col[nsetp] = vnorm;
         c[nsetp]     = c_new;

         const int iz        = pos[j];
         const int displaced = index[iz1];
         index[iz]           = displaced;
         pos[displaced]      = iz;
         index[iz1]          = j;
         pos[j]              = iz1;
         iz1++;
         nsetp++;

         nnls_axpy( r, -c_new, q_new, m, simd );
         const double r_new_norm = nnls_norm2_dd( r, m, simd );
         if ( std::isfinite( r_new_norm ) && std::isfinite( r_reorth_norm ) && ( r_new_norm < 0.5 * r_reorth_norm ) )
         {
            nnls_reorth_residual( q_chunks, m, nsetp, c, r, dc, simd );
            r_reorth_norm = nnls_norm2_dd( r, m, simd );
         }
      }

      if ( ret == 0 && nsetp > 0 )
      {
         nnls_reorth_residual( q_chunks, m, nsetp, c, r, dc, simd );
         r_reorth_norm = nnls_norm2_dd( r, m, simd );
         nnls_backsolve( R.data(), q_cap, nsetp, c, zz );

         while ( nsetp > 0 )
         {
            if ( abort_flag && abort_flag->load( std::memory_order_relaxed ) )
            {
               ret = 3;
               break;
            }

            int    ip_rm = -1;
            double zmin  = 0.0;
            for ( int ip = 0; ip < nsetp; ip++ )
            {
               if ( !( zz[ip] > 0.0 ) || !std::isfinite( zz[ip] ) )
               {
                  if ( ip_rm < 0 || !std::isfinite( zz[ip] ) || zz[ip] < zmin )
                  {
                     ip_rm = ip;
                     zmin  = zz[ip];
                  }
               }
            }
            if ( ip_rm < 0 )
            {
               break;
            }
            nnls_remove_from_passive( ip_rm, index, x_dbl, R, q_cap, c, q_chunks, m, r, nsetp, iz1, simd );
            if ( nsetp > 0 )
            {
               nnls_reorth_residual( q_chunks, m, nsetp, c, r, dc, simd );
               r_reorth_norm = nnls_norm2_dd( r, m, simd );
               nnls_backsolve( R.data(), q_cap, nsetp, c, zz );
            }
            else
            {
               r_reorth_norm = nnls_norm2_dd( r, m, simd );
            }
         }

         if ( ret == 0 )
         {
            for ( int ip = 0; ip < nsetp; ip++ )
            {
               x_dbl[index[ip]] = zz[ip];
            }
         }
      }
   }

   /* Main outer loop */
   while ( ret == 0 && iz1 <= iz2 && nsetp < m )
   {
      if ( abort_flag && abort_flag->load( std::memory_order_relaxed ) )
      {
         ret = 3;
         break;
      }
      outer_iters++;

      // Scale residual by an exact power of 2 whenever |exp_r| > 64 using ldexp
      // so subnormals (r_max < 2^-1024) never overflow ldexp(1.0, -exp_r) to +inf.
      const double  r_max   = nnls_max_abs( r, m, simd );
      const double* r_for_w = r;
      dual_exp              = 0;

      if ( !std::isfinite( r_max ) )
      {
         if ( wp != nullptr )
         {
            nnls_compute_dual<T, ColSource>( a, m, index, iz1, iz2, r, w_dbl, simd, abort_flag );
            if ( abort_flag && abort_flag->load( std::memory_order_relaxed ) )
            {
               ret = 3;
            }
         }
         break;
      }
      if ( r_max == 0.0 )
      {
         for ( int iz = iz1; iz <= iz2; iz++ )
         {
            w_dbl[index[iz]] = 0.0;
         }
         break;
      }
      else
      {
         int exp_r = 0;
         std::frexp( r_max, &exp_r );
         if ( exp_r > 64 || exp_r < -64 )
         {
            work_r_scaled.resize( static_cast<size_t>( m ) );
            for ( int i = 0; i < m; i++ )
            {
               work_r_scaled[i] = std::ldexp( r[i], -exp_r );
            }
            r_for_w  = work_r_scaled.data();
            dual_exp = -exp_r;
         }
      }

      nnls_compute_dual<T, ColSource>( a, m, index, iz1, iz2, r_for_w, w_dbl, simd, abort_flag );

      if ( abort_flag && abort_flag->load( std::memory_order_relaxed ) )
      {
         ret = 3;
         break;
      }

      double wmax   = 0.0;
      int    izmax  = 0;
      int    j_best = 0;
      double c_new  = 0.0;
      double vnorm  = 0.0;

      while ( true )
      {
         wmax = 0.0;
         for ( int iz = iz1; iz <= iz2; iz++ )
         {
            const int j = index[iz];
            if ( w_dbl[j] > wmax )
            {
               wmax  = w_dbl[j];
               izmax = iz;
            }
         }

         if ( !( wmax > 0.0 ) )
         {
            break;
         }

         j_best = index[izmax];
         if ( nsetp == 0 )
         {
            if ( q_chunks.empty() )
            {
               q_chunks.push_back( std::unique_ptr<double[]>( new double[4 * static_cast<size_t>( m )] ) );
            }
            double* q_new = q_col_ptr( 0 );
            a.load_col( j_best, m, q_new, simd );
            vnorm = nnls_norm2_dd( q_new, m, simd );
         }
         else
         {
            a.load_col( j_best, m, v, simd );
            nnls_qt_vec( q_chunks, m, nsetp, v, h1, simd );
            nnls_sub_q_vec( v, q_chunks, m, nsetp, h1, simd );

            nnls_qt_vec( q_chunks, m, nsetp, v, h2, simd );
            nnls_sub_q_vec( v, q_chunks, m, nsetp, h2, simd );

            for ( int i = 0; i < nsetp; i++ )
            {
               h[i] = h1[i] + h2[i];
            }
            vnorm = nnls_norm2_dd( v, m, simd );
         }

         const double unorm = ( nsetp > 0 ) ? nnls_norm2_dd( h, nsetp, simd ) : 0.0;
         if ( std::isfinite( unorm ) && std::isfinite( vnorm ) && ( vnorm > 0.0 ) && ( unorm + vnorm * dfact > unorm ) )
         {
            ensure_qr_capacity();
            double* q_new = q_col_ptr( nsetp );
            if ( nsetp > 0 )
            {
               std::copy_n( v, m, q_new );
            }
            nnls_scale_dd( q_new, m, vnorm, simd );
            c_new              = nnls_dot( q_new, r, m, simd );
            const double ztest = c_new / vnorm;
            if ( std::isfinite( ztest ) && ( ztest > 0.0 ) )
            {
               break;
            }
         }

         w_dbl[j_best] = 0.0;
      }

      if ( !( wmax > 0.0 ) )
      {
         break;
      }

      // Accept column j_best into active set P (q_new already holds normalized column).
      double* q_new = q_col_ptr( nsetp );
      double* r_col = R.data() + static_cast<size_t>( nsetp ) * q_cap;
      for ( int i = 0; i < nsetp; i++ )
      {
         r_col[i] = h[i];
      }
      r_col[nsetp] = vnorm;
      c[nsetp]     = c_new;

      index[izmax] = index[iz1];
      index[iz1]   = j_best;
      iz1++;
      nsetp++;
      w_dbl[j_best] = 0.0;

      // Update residual orthogonally: r -= c_new * q_new
      nnls_axpy( r, -c_new, q_new, m, simd );
      const double r_new_norm = nnls_norm2_dd( r, m, simd );
      if ( std::isfinite( r_new_norm ) && std::isfinite( r_reorth_norm ) && ( r_new_norm < 0.5 * r_reorth_norm ) )
      {
         nnls_reorth_residual( q_chunks, m, nsetp, c, r, dc, simd );
         r_reorth_norm = nnls_norm2_dd( r, m, simd );
      }

      // Solve R_P z = c
      nnls_backsolve( R.data(), q_cap, nsetp, c, zz );

      /* Secondary inner loop: enforce x >= 0 via Givens removals on R_P and Q_P */
      while ( ++iter <= itmax )
      {
         double alpha = 2.0;
         int    ip_rm = -1;
         for ( int ip = 0; ip < nsetp; ip++ )
         {
            if ( zz[ip] <= 0.0 )
            {
               const int    col_idx = index[ip];
               const double denom   = x_dbl[col_idx] - zz[ip];
               const double t       = ( denom != 0.0 ) ? ( x_dbl[col_idx] / denom ) : 0.0;
               if ( t < alpha )
               {
                  alpha = t;
                  ip_rm = ip;
               }
            }
         }

         if ( ip_rm < 0 )
         {
            break;
         }

         for ( int ip = 0; ip < nsetp; ip++ )
         {
            const int col_idx = index[ip];
            x_dbl[col_idx]    = x_dbl[col_idx] + alpha * ( zz[ip] - x_dbl[col_idx] );
         }

         // Remove column ip_rm and any additional columns that hit <= 0 via round-off
         int pfeas = 1;
         do
         {
            nnls_remove_from_passive( ip_rm, index, x_dbl, R, q_cap, c, q_chunks, m, r, nsetp, iz1, simd );

            pfeas = 1;
            for ( int ip = 0; ip < nsetp; ip++ )
            {
               if ( x_dbl[index[ip]] <= 0.0 )
               {
                  ip_rm = ip;
                  pfeas = 0;
                  break;
               }
            }
         } while ( pfeas == 0 && nsetp > 0 );

         // Reorthogonalize residual after removal to keep r exact
         if ( nsetp > 0 )
         {
            nnls_reorth_residual( q_chunks, m, nsetp, c, r, dc, simd );
         }
         r_reorth_norm = nnls_norm2_dd( r, m, simd );

         if ( nsetp > 0 )
         {
            nnls_backsolve( R.data(), q_cap, nsetp, c, zz );
         }
      } // end secondary loop

      if ( iter > itmax )
      {
         ret = 1;
         break;
      }

      for ( int ip = 0; ip < nsetp; ip++ )
      {
         x_dbl[index[ip]] = zz[ip];
      }
   } // end main outer loop

   /* Write solution vector x */
   for ( int j = 0; j < n; j++ )
   {
      x[j] = static_cast<OutT>( x_dbl[j] );
   }

   /* Write optional dual vector w */
   if ( wp != nullptr )
   {
      if ( ret == 3 || ( nsetp == m && ret == 0 ) )
      {
         for ( int j = 0; j < n; j++ )
         {
            wp[j] = OutT( 0 );
         }
      }
      else
      {
         for ( int j = 0; j < n; j++ )
         {
            wp[j] = static_cast<OutT>( ( dual_exp != 0 ) ? std::ldexp( w_dbl[j], -dual_exp ) : w_dbl[j] );
         }
      }
   }

   /* Write optional index partition */
   if ( indexp != nullptr )
   {
      for ( int j = 0; j < n; j++ )
      {
         indexp[j] = index[j];
      }
   }

   /* Compute overflow/underflow-safe residual norm */
   if ( rnorm != nullptr )
   {
      double rn = 0.0;
      if ( nsetp == m && ret == 0 )
      {
         rn = 0.0;
      }
      else if ( ret == 1 && nsetp > 0 )
      {
         // At itmax, x does not satisfy R_P x_P = c: combine ||r||_2 and ||c - R_P x_P||_2
         double* d1 = dc; // reuse dc (length k_max >= nsetp)
         for ( int ii = 0; ii < nsetp; ii++ )
         {
            double val = c[ii];
            for ( int l = ii; l < nsetp; l++ )
            {
               val -= R[static_cast<size_t>( l ) * q_cap + ii] * x_dbl[index[l]];
            }
            d1[ii] = val;
         }
         const double r_n = ( nsetp < m ) ? nnls_norm2_dd( r, m, simd ) : 0.0;
         const double d_n = nnls_norm2_dd( d1, nsetp, simd );
         const double mx  = std::max( r_n, d_n );
         if ( !( mx > 0.0 ) || !std::isfinite( mx ) )
         {
            rn = mx;
         }
         else
         {
            const double tr = r_n / mx;
            const double td = d_n / mx;
            rn              = mx * std::sqrt( tr * tr + td * td );
         }
      }
      else if ( ret == 3 )
      {
         // Aborted: compute exact residual norm directly from x_dbl
         for ( int i = 0; i < b_rows; i++ )
         {
            r[i] = static_cast<double>( b[i] );
         }
         for ( int i = b_rows; i < m; i++ )
         {
            r[i] = 0.0;
         }
         for ( int j = 0; j < n; j++ )
         {
            if ( x_dbl[j] != 0.0 )
            {
               a.load_col( j, m, v, simd );
               nnls_axpy( r, -x_dbl[j], v, m, simd );
            }
         }
         rn = nnls_norm2_dd( r, m, simd );
      }
      else
      {
         rn = nnls_norm2_dd( r, m, simd );
      }
      *rnorm = rn;
   }

   nnls_outer_iters_last = outer_iters;
   return ret;
}

// Non-negative least-squares matrix solution (double)
int US_Nnls::solve( double*                  a,
                    int                      a_dim1,
                    int                      m,
                    int                      n,
                    double*                  b,
                    double*                  x,
                    double*                  rnorm,
                    double*                  wp,
                    double*                  zzp,
                    int*                     indexp,
                    int                      itmax,
                    const std::atomic<bool>* abort_flag )
{
   return solve( a, a_dim1, m, n, b, x, rnorm, wp, zzp, indexp, itmax, abort_flag, Options{} );
}

// Non-negative least-squares matrix solution with explicit options (double)
int US_Nnls::solve( double*                  a,
                    int                      a_dim1,
                    int                      m,
                    int                      n,
                    double*                  b,
                    double*                  x,
                    double*                  rnorm,
                    double*                  wp,
                    double*                  zzp,
                    int*                     indexp,
                    int                      itmax,
                    const std::atomic<bool>* abort_flag,
                    const Options&           opts )
{
   nnls_outer_iters_last = 0;
#ifdef _BF_NNLS_
   if ( libnnls0.nnls != nullptr && itmax <= 0 && abort_flag == nullptr && opts.initial_nsetp <= 0 )
   {
      qDebug() << "BF-NNLS: Using libnnls";
      return libnnls0.nnls( a, a_dim1, m, n, b, x, rnorm, wp, zzp, indexp );
   }
#endif

   if ( m <= 0 || n <= 0 || a == nullptr || b == nullptr || x == nullptr || a_dim1 < m )
   {
      return 2;
   }
   return nnls_core<double, double, NnlsContigCols<double>>(
      NnlsContigCols<double>{ a, a_dim1 }, m, n, b, x, rnorm, wp, zzp, indexp, itmax, abort_flag, opts );
}

// Non-negative least-squares matrix solution, in float precision
int US_Nnls::solve( const float*             a,
                    int                      a_dim1,
                    int                      m,
                    int                      n,
                    const float*             b,
                    float*                   x,
                    double*                  rnorm,
                    float*                   wp,
                    float*                   zzp,
                    int*                     indexp,
                    int                      itmax,
                    const std::atomic<bool>* abort_flag )
{
   return solve( a, a_dim1, m, n, b, x, rnorm, wp, zzp, indexp, itmax, abort_flag, Options{} );
}

// Non-negative least-squares matrix solution with explicit options (float)
int US_Nnls::solve( const float*             a,
                    int                      a_dim1,
                    int                      m,
                    int                      n,
                    const float*             b,
                    float*                   x,
                    double*                  rnorm,
                    float*                   wp,
                    float*                   zzp,
                    int*                     indexp,
                    int                      itmax,
                    const std::atomic<bool>* abort_flag,
                    const Options&           opts )
{
   nnls_outer_iters_last = 0;
   if ( m <= 0 || n <= 0 || a == nullptr || b == nullptr || x == nullptr || a_dim1 < m )
   {
      return 2;
   }
   return nnls_core<float, float, NnlsContigCols<float>>(
      NnlsContigCols<float>{ a, a_dim1 }, m, n, b, x, rnorm, wp, zzp, indexp, itmax, abort_flag, opts );
}

// Read-only double NNLS with virtual Tikhonov rows alpha * I below m_data rows
int US_Nnls::solve_tikhonov( const double*            a,
                             int                      a_dim1,
                             int                      m_data,
                             int                      n,
                             const double*            b,
                             double*                  x,
                             double                   alpha,
                             double*                  rnorm,
                             double*                  wp,
                             int*                     indexp,
                             int                      itmax,
                             const std::atomic<bool>* abort_flag )
{
   return solve_tikhonov( a, a_dim1, m_data, n, b, x, alpha, rnorm, wp, indexp, itmax, abort_flag, Options{} );
}

// Read-only double NNLS with virtual Tikhonov rows alpha * I and explicit options
int US_Nnls::solve_tikhonov( const double*            a,
                             int                      a_dim1,
                             int                      m_data,
                             int                      n,
                             const double*            b,
                             double*                  x,
                             double                   alpha,
                             double*                  rnorm,
                             double*                  wp,
                             int*                     indexp,
                             int                      itmax,
                             const std::atomic<bool>* abort_flag,
                             const Options&           opts )
{
   nnls_outer_iters_last = 0;
   if ( m_data < 0 || n <= 0 || a == nullptr || b == nullptr || x == nullptr )
   {
      return 2;
   }
   if ( m_data > std::numeric_limits<int>::max() - n )
   {
      return 2;
   }
   const int m = m_data + n;
   if ( a_dim1 < m_data )
   {
      return 2;
   }
   return nnls_core<double, double, NnlsTikhonovCols>(
      NnlsTikhonovCols{ a, a_dim1, m_data, alpha }, m, n, b, x, rnorm, wp, nullptr, indexp, itmax, abort_flag, opts );
}
