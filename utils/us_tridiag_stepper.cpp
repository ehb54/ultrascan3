//! \file us_tridiag_stepper.cpp
// clang-format off
#include "us_calc_fp.h" // First:  it also covers templates that headers declare
// clang-format on
#include "us_tridiag_stepper.h"
#include "us_astfem_math.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>

#if defined( __x86_64__ ) || defined( _M_X64 )
#define US_TRIDIAG_X64
#include <immintrin.h>
#if defined( _MSC_VER )
#include <intrin.h>
#endif
#elif defined( __aarch64__ ) || defined( _M_ARM64 )
#define US_TRIDIAG_ARM64
#if defined( _MSC_VER )
#include <arm64_neon.h>
#else
#include <arm_neon.h>
#endif
#endif

// The attributes are those of us_nnls.cpp.  Do NOT use target("avx,no-fma"):
//  GCC rejects it under -march=native with LTO.  Contraction is turned off
//  explicitly on all GCC backends instead.  noinline keeps MSVC from moving
//  AVX code into callers that also run without AVX.
#if defined( US_TRIDIAG_X64 ) && defined( __GNUC__ ) && !defined( __clang__ )
#define US_TRIDIAG_AVX __attribute__( ( target( "avx" ), optimize( "fp-contract=off" ) ) )
#define US_TRIDIAG_AVX_INLINE __attribute__( ( target( "avx" ), optimize( "fp-contract=off" ) ) ) inline
#elif defined( US_TRIDIAG_X64 ) && defined( __clang__ )
#define US_TRIDIAG_AVX __attribute__( ( target( "avx" ) ) )
#define US_TRIDIAG_AVX_INLINE __attribute__( ( target( "avx" ) ) ) inline
#elif defined( US_TRIDIAG_X64 ) && defined( _MSC_VER )
#define US_TRIDIAG_AVX __declspec( noinline )
#define US_TRIDIAG_AVX_INLINE __forceinline
#else
#define US_TRIDIAG_AVX
#define US_TRIDIAG_AVX_INLINE inline
#endif

#if defined( __GNUC__ ) && !defined( __clang__ )
#define US_TRIDIAG_PLAIN __attribute__( ( optimize( "fp-contract=off" ) ) )
#define US_TRIDIAG_PLAIN_INLINE __attribute__( ( optimize( "fp-contract=off" ) ) ) inline
#else
#define US_TRIDIAG_PLAIN
#define US_TRIDIAG_PLAIN_INLINE inline
#endif

namespace
{
// A pivot to divide by:  positive (so not NaN), and its inverse is finite
bool usable( const double pivot )
{
   return pivot >= std::numeric_limits<double>::min() && pivot <= std::numeric_limits<double>::max();
}

// The product subtracted from a diagonal may be at most this many times the
//  diagonal;  more means that the elimination without pivoting loses accuracy.
//  ASTFEM matrices stay below 1e5 (reached at s = 1e-9 while accelerating).
constexpr double MAX_PIVOT_GROWTH = 1.0e+6;

// False also for NaN
bool             subtracts_little( const double product, const double diagonal )
{
   return std::abs( product ) <= MAX_PIVOT_GROWTH * std::abs( diagonal );
}

// A pivot of the elimination down only, which may be negative
bool safe_pivot( const double pivot, const double product, const double diagonal )
{
   return usable( std::abs( pivot ) ) && subtracts_little( product, diagonal );
}

// True if US_AstfemMath::tridiag() solves this matrix accurately
bool down_only_is_safe( const double* aa, const double* bb, const double* cc, const int rows )
{
   double pivot = bb[0];
   bool   safe  = usable( std::abs( pivot ) );
   for ( int jj = 1; jj < rows && safe; jj++ )
   {
      const double product = aa[jj] * ( cc[jj - 1] / pivot );
      pivot                = bb[jj] - product;
      safe                 = safe_pivot( pivot, product, bb[jj] );
   }
   return safe;
}

// Tridiagonal solve with partial pivoting, as LAPACK dgtsv:  rows j and j+1
//  are interchanged if that gives the greater pivot, which puts an element into
//  the second upper diagonal du2.  All arrays are overwritten, x (the right
//  hand side) by the solution.  False if a pivot is zero (singular matrix).
bool solve_pivoted( const double* aa, double* bb, double* cc, double* du2, double* xx, const int rows )
{
   for ( int jj = 0; jj < rows - 1; jj++ )
   {
      const double below = aa[jj + 1];
      if ( std::abs( bb[jj] ) >= std::abs( below ) )
      {
         if ( bb[jj] == 0.0 )
         {
            return false;
         }
         const double factor = below / bb[jj];
         bb[jj + 1] -= factor * cc[jj];
         xx[jj + 1] -= factor * xx[jj];
         du2[jj] = 0.0;
      }
      else
      {
         const double factor = bb[jj] / below;
         const double diag   = bb[jj + 1];
         const double rhs    = xx[jj + 1];
         const double upper  = ( jj < rows - 2 ) ? cc[jj + 1] : 0.0;
         bb[jj]              = below;
         bb[jj + 1]          = cc[jj] - factor * diag;
         cc[jj]              = diag;
         du2[jj]             = upper;
         xx[jj + 1]          = xx[jj] - factor * rhs;
         xx[jj]              = rhs;
         if ( jj < rows - 2 )
         {
            cc[jj + 1] = -factor * upper;
         }
      }
   }
   if ( bb[rows - 1] == 0.0 )
   {
      return false;
   }

   xx[rows - 1] /= bb[rows - 1];
   xx[rows - 2] = ( xx[rows - 2] - cc[rows - 2] * xx[rows - 1] ) / bb[rows - 2];
   for ( int jj = rows - 3; jj >= 0; jj-- )
   {
      xx[jj] = ( xx[jj] - cc[jj] * xx[jj + 1] - du2[jj] * xx[jj + 2] ) / bb[jj];
   }
   return true;
}

// Values at or below the floor (1e-30 of the loading) are dropped only if no
//  value can grow by more than this factor in the substitution outward
constexpr double MAX_GROWTH = 1.0e+10;

// The panels multiply elimination factors over whole panels and take
//  differences of the results, which loses about as many digits as the factors
//  grow.  Panels are used only if no factor or run of factors exceeds this.
constexpr double MAX_SPIKE = 1.0e+4;

// A panel row subtracts at most MAX_SPIKE times its lower element from its
//  diagonal.  With this bound on lower / diagonal, MAX_PIVOT_GROWTH holds and
//  the panels need not test it row by row.
constexpr double MAX_LOWER = MAX_PIVOT_GROWTH / MAX_SPIKE;

// Smaller spike factors are set to zero:  they contribute nothing, and
//  arithmetic on denormal numbers is slow.  Products of two of them are
//  normal numbers too.
constexpr double NO_SPIKE = 1.0e-150;

// Systems below this size are not split into panels
constexpr int    MIN_PANEL_ROWS = 40;

constexpr int    PANELS     = US_TridiagStepper::PANELS;
constexpr int    SEPARATORS = US_TridiagStepper::SEPARATORS;

// Values per row of the panels in the varying matrices:  6 diagonals and
//  their changes
constexpr int    PACKED_ROW = 12 * PANELS;

// Products of factors along a recurrence:  false if a run of them grows too much.
//  growth is the greatest product of a run that ends here, or 1
bool             grows_little( double& growth, const double factor )
{
   const double next   = growth * std::abs( factor );
   const bool   little = next <= MAX_SPIKE; // False also for NaN
   growth              = next > 1.0 ? next : 1.0;
   return little;
}

// A spike factor, or zero if it is negligible
double spike_or_zero( const double factor )
{
   return std::abs( factor ) < NO_SPIKE ? 0.0 : factor;
}

// Backends of us_tridiag_kernels.inl:  four doubles, and the masks of their
//  comparisons.  All three must do the same operations.
struct TridiagScalarTraits
{
      struct vec
      {
            double v[4];
      };
      struct mask
      {
            bool m[4];
      };

      US_TRIDIAG_PLAIN_INLINE static vec load( const double* p )
      {
         return { { p[0], p[1], p[2], p[3] } };
      }
      US_TRIDIAG_PLAIN_INLINE static void store( double* p, const vec& a )
      {
         for ( int l = 0; l < 4; l++ )
         {
            p[l] = a.v[l];
         }
      }
      US_TRIDIAG_PLAIN_INLINE static vec set( double a, double b, double c, double d )
      {
         return { { a, b, c, d } };
      }
      US_TRIDIAG_PLAIN_INLINE static vec set1( double x )
      {
         return { { x, x, x, x } };
      }
      US_TRIDIAG_PLAIN_INLINE static vec add( const vec& a, const vec& b )
      {
         return { { a.v[0] + b.v[0], a.v[1] + b.v[1], a.v[2] + b.v[2], a.v[3] + b.v[3] } };
      }
      US_TRIDIAG_PLAIN_INLINE static vec sub( const vec& a, const vec& b )
      {
         return { { a.v[0] - b.v[0], a.v[1] - b.v[1], a.v[2] - b.v[2], a.v[3] - b.v[3] } };
      }
      US_TRIDIAG_PLAIN_INLINE static vec mul( const vec& a, const vec& b )
      {
         return { { a.v[0] * b.v[0], a.v[1] * b.v[1], a.v[2] * b.v[2], a.v[3] * b.v[3] } };
      }
      US_TRIDIAG_PLAIN_INLINE static vec div( const vec& a, const vec& b )
      {
         return { { a.v[0] / b.v[0], a.v[1] / b.v[1], a.v[2] / b.v[2], a.v[3] / b.v[3] } };
      }
      US_TRIDIAG_PLAIN_INLINE static vec neg( const vec& a )
      {
         return { { -a.v[0], -a.v[1], -a.v[2], -a.v[3] } };
      }
      US_TRIDIAG_PLAIN_INLINE static vec abs( const vec& a )
      {
         return { { std::fabs( a.v[0] ), std::fabs( a.v[1] ), std::fabs( a.v[2] ), std::fabs( a.v[3] ) } };
      }
      // a > b ? a : b
      US_TRIDIAG_PLAIN_INLINE static vec max( const vec& a, const vec& b )
      {
         return { { a.v[0] > b.v[0] ? a.v[0] : b.v[0],
                    a.v[1] > b.v[1] ? a.v[1] : b.v[1],
                    a.v[2] > b.v[2] ? a.v[2] : b.v[2],
                    a.v[3] > b.v[3] ? a.v[3] : b.v[3] } };
      }
      // a where least <= |a|, else 0
      US_TRIDIAG_PLAIN_INLINE static vec from( const vec& least, const vec& a )
      {
         return { { least.v[0] <= std::fabs( a.v[0] ) ? a.v[0] : 0.0,
                    least.v[1] <= std::fabs( a.v[1] ) ? a.v[1] : 0.0,
                    least.v[2] <= std::fabs( a.v[2] ) ? a.v[2] : 0.0,
                    least.v[3] <= std::fabs( a.v[3] ) ? a.v[3] : 0.0 } };
      }
      US_TRIDIAG_PLAIN_INLINE static mask le( const vec& a, const vec& b )
      {
         return { { a.v[0] <= b.v[0], a.v[1] <= b.v[1], a.v[2] <= b.v[2], a.v[3] <= b.v[3] } };
      }
      US_TRIDIAG_PLAIN_INLINE static mask both( const mask& a, const mask& b )
      {
         return { { a.m[0] && b.m[0], a.m[1] && b.m[1], a.m[2] && b.m[2], a.m[3] && b.m[3] } };
      }
      US_TRIDIAG_PLAIN_INLINE static bool all( const mask& a )
      {
         return a.m[0] && a.m[1] && a.m[2] && a.m[3];
      }
      // Rows become columns
      US_TRIDIAG_PLAIN_INLINE static void transpose( vec& a, vec& b, vec& c, vec& d )
      {
         const vec t0 = { { a.v[0], b.v[0], c.v[0], d.v[0] } };
         const vec t1 = { { a.v[1], b.v[1], c.v[1], d.v[1] } };
         const vec t2 = { { a.v[2], b.v[2], c.v[2], d.v[2] } };
         const vec t3 = { { a.v[3], b.v[3], c.v[3], d.v[3] } };
         a            = t0;
         b            = t1;
         c            = t2;
         d            = t3;
      }
      US_TRIDIAG_PLAIN_INLINE static void zeroupper()
      {
      }
};

#ifdef US_TRIDIAG_X64
struct TridiagAvxTraits
{
      using vec  = __m256d;
      using mask = __m256d;

      US_TRIDIAG_AVX_INLINE static vec load( const double* p )
      {
         return _mm256_loadu_pd( p );
      }
      US_TRIDIAG_AVX_INLINE static void store( double* p, vec a )
      {
         _mm256_storeu_pd( p, a );
      }
      US_TRIDIAG_AVX_INLINE static vec set( double a, double b, double c, double d )
      {
         return _mm256_setr_pd( a, b, c, d );
      }
      US_TRIDIAG_AVX_INLINE static vec set1( double x )
      {
         return _mm256_set1_pd( x );
      }
      US_TRIDIAG_AVX_INLINE static vec add( vec a, vec b )
      {
         return _mm256_add_pd( a, b );
      }
      US_TRIDIAG_AVX_INLINE static vec sub( vec a, vec b )
      {
         return _mm256_sub_pd( a, b );
      }
      US_TRIDIAG_AVX_INLINE static vec mul( vec a, vec b )
      {
         return _mm256_mul_pd( a, b );
      }
      US_TRIDIAG_AVX_INLINE static vec div( vec a, vec b )
      {
         return _mm256_div_pd( a, b );
      }
      US_TRIDIAG_AVX_INLINE static vec neg( vec a )
      {
         return _mm256_xor_pd( a, _mm256_set1_pd( -0.0 ) );
      }
      US_TRIDIAG_AVX_INLINE static vec abs( vec a )
      {
         return _mm256_andnot_pd( _mm256_set1_pd( -0.0 ), a );
      }
      US_TRIDIAG_AVX_INLINE static vec max( vec a, vec b )
      {
         return _mm256_max_pd( a, b );
      }
      US_TRIDIAG_AVX_INLINE static vec from( vec least, vec a )
      {
         return _mm256_and_pd( a, _mm256_cmp_pd( least, abs( a ), _CMP_LE_OQ ) );
      }
      US_TRIDIAG_AVX_INLINE static mask le( vec a, vec b )
      {
         return _mm256_cmp_pd( a, b, _CMP_LE_OQ );
      }
      US_TRIDIAG_AVX_INLINE static mask both( mask a, mask b )
      {
         return _mm256_and_pd( a, b );
      }
      US_TRIDIAG_AVX_INLINE static bool all( mask a )
      {
         return _mm256_movemask_pd( a ) == 0x0F;
      }
      US_TRIDIAG_AVX_INLINE static void transpose( vec& a, vec& b, vec& c, vec& d )
      {
         const __m256d t0 = _mm256_unpacklo_pd( a, b );
         const __m256d t1 = _mm256_unpackhi_pd( a, b );
         const __m256d t2 = _mm256_unpacklo_pd( c, d );
         const __m256d t3 = _mm256_unpackhi_pd( c, d );
         a                = _mm256_permute2f128_pd( t0, t2, 0x20 );
         b                = _mm256_permute2f128_pd( t1, t3, 0x20 );
         c                = _mm256_permute2f128_pd( t0, t2, 0x31 );
         d                = _mm256_permute2f128_pd( t1, t3, 0x31 );
      }
      US_TRIDIAG_AVX_INLINE static void zeroupper()
      {
         _mm256_zeroupper();
      }
};
#endif

#ifdef US_TRIDIAG_ARM64
struct TridiagNeonTraits
{
      struct vec
      {
            float64x2_t lo;
            float64x2_t hi;
      };
      struct mask
      {
            uint64x2_t lo;
            uint64x2_t hi;
      };

      US_TRIDIAG_PLAIN_INLINE static vec load( const double* p )
      {
         return { vld1q_f64( p ), vld1q_f64( p + 2 ) };
      }
      US_TRIDIAG_PLAIN_INLINE static void store( double* p, const vec& a )
      {
         vst1q_f64( p, a.lo );
         vst1q_f64( p + 2, a.hi );
      }
      US_TRIDIAG_PLAIN_INLINE static vec set( double a, double b, double c, double d )
      {
         return { vcombine_f64( vdup_n_f64( a ), vdup_n_f64( b ) ), vcombine_f64( vdup_n_f64( c ), vdup_n_f64( d ) ) };
      }
      US_TRIDIAG_PLAIN_INLINE static vec set1( double x )
      {
         return { vdupq_n_f64( x ), vdupq_n_f64( x ) };
      }
      US_TRIDIAG_PLAIN_INLINE static vec add( const vec& a, const vec& b )
      {
         return { vaddq_f64( a.lo, b.lo ), vaddq_f64( a.hi, b.hi ) };
      }
      US_TRIDIAG_PLAIN_INLINE static vec sub( const vec& a, const vec& b )
      {
         return { vsubq_f64( a.lo, b.lo ), vsubq_f64( a.hi, b.hi ) };
      }
      US_TRIDIAG_PLAIN_INLINE static vec mul( const vec& a, const vec& b )
      {
         return { vmulq_f64( a.lo, b.lo ), vmulq_f64( a.hi, b.hi ) };
      }
      US_TRIDIAG_PLAIN_INLINE static vec div( const vec& a, const vec& b )
      {
         return { vdivq_f64( a.lo, b.lo ), vdivq_f64( a.hi, b.hi ) };
      }
      US_TRIDIAG_PLAIN_INLINE static vec neg( const vec& a )
      {
         return { vnegq_f64( a.lo ), vnegq_f64( a.hi ) };
      }
      US_TRIDIAG_PLAIN_INLINE static vec abs( const vec& a )
      {
         return { vabsq_f64( a.lo ), vabsq_f64( a.hi ) };
      }
      // Not vmaxq_f64, which treats NaN otherwise than the other backends
      US_TRIDIAG_PLAIN_INLINE static vec max( const vec& a, const vec& b )
      {
         return { vbslq_f64( vcgtq_f64( a.lo, b.lo ), a.lo, b.lo ), vbslq_f64( vcgtq_f64( a.hi, b.hi ), a.hi, b.hi ) };
      }
      US_TRIDIAG_PLAIN_INLINE static vec from( const vec& least, const vec& a )
      {
         const float64x2_t zero = vdupq_n_f64( 0.0 );
         return { vbslq_f64( vcleq_f64( least.lo, vabsq_f64( a.lo ) ), a.lo, zero ),
                  vbslq_f64( vcleq_f64( least.hi, vabsq_f64( a.hi ) ), a.hi, zero ) };
      }
      US_TRIDIAG_PLAIN_INLINE static mask le( const vec& a, const vec& b )
      {
         return { vcleq_f64( a.lo, b.lo ), vcleq_f64( a.hi, b.hi ) };
      }
      US_TRIDIAG_PLAIN_INLINE static mask both( const mask& a, const mask& b )
      {
         return { vandq_u64( a.lo, b.lo ), vandq_u64( a.hi, b.hi ) };
      }
      US_TRIDIAG_PLAIN_INLINE static bool all( const mask& a )
      {
         const uint64x2_t t = vandq_u64( a.lo, a.hi );
         return ( vgetq_lane_u64( t, 0 ) & vgetq_lane_u64( t, 1 ) ) != 0;
      }
      US_TRIDIAG_PLAIN_INLINE static void transpose( vec& a, vec& b, vec& c, vec& d )
      {
         const vec t0 = { vzip1q_f64( a.lo, b.lo ), vzip1q_f64( c.lo, d.lo ) };
         const vec t1 = { vzip2q_f64( a.lo, b.lo ), vzip2q_f64( c.lo, d.lo ) };
         const vec t2 = { vzip1q_f64( a.hi, b.hi ), vzip1q_f64( c.hi, d.hi ) };
         const vec t3 = { vzip2q_f64( a.hi, b.hi ), vzip2q_f64( c.hi, d.hi ) };
         a            = t0;
         b            = t1;
         c            = t2;
         d            = t3;
      }
      US_TRIDIAG_PLAIN_INLINE static void zeroupper()
      {
      }
};
#endif
} // namespace

#ifdef US_TRIDIAG_X64
#define US_TRIDIAG_BACKEND_NS tridiag_avx
#define US_TRIDIAG_BACKEND_ATTR US_TRIDIAG_AVX
#define US_TRIDIAG_BACKEND_INLINE US_TRIDIAG_AVX_INLINE
#define US_TRIDIAG_BACKEND_T TridiagAvxTraits
#include "us_tridiag_kernels.inl"
#undef US_TRIDIAG_BACKEND_NS
#undef US_TRIDIAG_BACKEND_ATTR
#undef US_TRIDIAG_BACKEND_INLINE
#undef US_TRIDIAG_BACKEND_T
#endif

#ifdef US_TRIDIAG_ARM64
#define US_TRIDIAG_BACKEND_NS tridiag_neon
#define US_TRIDIAG_BACKEND_ATTR US_TRIDIAG_PLAIN
#define US_TRIDIAG_BACKEND_INLINE US_TRIDIAG_PLAIN_INLINE
#define US_TRIDIAG_BACKEND_T TridiagNeonTraits
#include "us_tridiag_kernels.inl"
#undef US_TRIDIAG_BACKEND_NS
#undef US_TRIDIAG_BACKEND_ATTR
#undef US_TRIDIAG_BACKEND_INLINE
#undef US_TRIDIAG_BACKEND_T
#endif

#define US_TRIDIAG_BACKEND_NS tridiag_scalar
#define US_TRIDIAG_BACKEND_ATTR US_TRIDIAG_PLAIN
#define US_TRIDIAG_BACKEND_INLINE US_TRIDIAG_PLAIN_INLINE
#define US_TRIDIAG_BACKEND_T TridiagScalarTraits
#include "us_tridiag_kernels.inl"
#undef US_TRIDIAG_BACKEND_NS
#undef US_TRIDIAG_BACKEND_ATTR
#undef US_TRIDIAG_BACKEND_INLINE
#undef US_TRIDIAG_BACKEND_T

namespace
{
std::atomic<US_TridiagStepper::Simd> tridiag_simd_mode( US_TridiagStepper::Simd::Auto );

#ifdef US_TRIDIAG_X64
bool has_avx()
{
#if defined( _MSC_VER )
   int info[4] = { 0, 0, 0, 0 };
   __cpuid( info, 0 );
   if ( info[0] < 1 )
   {
      return false;
   }
   __cpuid( info, 1 );
   const bool osxsave = ( info[2] & ( 1 << 27 ) ) != 0; // ECX[27]
   const bool avx_bit = ( info[2] & ( 1 << 28 ) ) != 0; // ECX[28]
   return osxsave && avx_bit && ( _xgetbv( 0 ) & 0x06 ) == 0x06;
#else
   __builtin_cpu_init();
   return __builtin_cpu_supports( "avx" );
#endif
}
#endif

struct TridiagKernels
{
      void ( *constant )( int, int, const double*, const double*, const double*, double*, const double*, double* );
      bool ( *varying )( int, int, const double*, const double* const*, double*, double, const double*, double*, bool );
};

const TridiagKernels& tridiag_kernels()
{
   static constexpr TridiagKernels scalar = { &tridiag_scalar::solve_constant, &tridiag_scalar::solve_varying };
#if defined( US_TRIDIAG_X64 )
   static constexpr TridiagKernels avx = { &tridiag_avx::solve_constant, &tridiag_avx::solve_varying };
   if ( US_TridiagStepper::active_simd() == US_TridiagStepper::Simd::Avx )
   {
      return avx;
   }
#elif defined( US_TRIDIAG_ARM64 )
   static constexpr TridiagKernels neon = { &tridiag_neon::solve_constant, &tridiag_neon::solve_varying };
   if ( US_TridiagStepper::active_simd() == US_TridiagStepper::Simd::Neon )
   {
      return neon;
   }
#endif
   return scalar;
}
} // namespace

US_TridiagStepper::Simd US_TridiagStepper::set_simd( Simd mode ) noexcept
{
   return tridiag_simd_mode.exchange( mode, std::memory_order_relaxed );
}

US_TridiagStepper::Simd US_TridiagStepper::active_simd() noexcept
{
   const Simd mode = tridiag_simd_mode.load( std::memory_order_relaxed );
#if defined( US_TRIDIAG_X64 )
   static const bool avx = has_avx();
   return ( avx && ( mode == Simd::Avx || mode == Simd::Auto ) ) ? Simd::Avx : Simd::Scalar;
#elif defined( US_TRIDIAG_ARM64 )
   return ( mode == Simd::Neon || mode == Simd::Auto ) ? Simd::Neon : Simd::Scalar;
#else
   (void) mode;
   return Simd::Scalar;
#endif
}

US_TridiagStepper::US_TridiagStepper( int rows, int offset )
{
   reset( rows, offset );
}

// The other arrays are sized by set_constant() and set_varying(), and every
//  element read is written first
void US_TridiagStepper::reset( int rows, int offset )
{
   nrows        = rows;
   off          = offset;
   low          = 0;
   high         = 0;
   cfloor       = 0.0;
   two_ways     = false;
   windowed     = false;
   pivoting     = false;
   const_panels = false;
   var_panels   = false;
   method       = Method::None;
   cvec.assign( rows + 2 * PAD, 0.0 );
   yvec.resize( rows );
}

void US_TridiagStepper::set_conc( const double* values )
{
   std::copy( values, values + nrows, cvec.begin() + PAD );

   double cmax   = 0.0;
   bool   finite = true;
   for ( int jj = 0; jj < nrows; jj++ )
   {
      cmax   = std::max( cmax, std::abs( values[jj] ) );
      finite = finite && std::isfinite( values[jj] );
   }

   // Infinite or NaN values must stay visible in the result, so then no value
   //  is at or below the floor
   cfloor = finite ? cmax * 1.0e-30 : -1.0;
   low    = 0;
   high   = nrows;
}

// Factor A from the first row down and from the last row up.  A step may
//  then join the two eliminations at any middle row m:  with the pivots
//  pdown[m] and pup[m], the equation left for C[m] has the coefficient
//  pdown[m] + pup[m] - b[m].
void US_TridiagStepper::set_constant( const double* const* ca, const double* const* cb )
{
   const double* aa = ca[0];
   const double* bb = ca[1];
   const double* cc = ca[2];

   pdown.resize( nrows );
   pup.resize( nrows );
   down.resize( nrows );
   up.resize( nrows );
   down_gam.resize( nrows );
   up_gam.resize( nrows );
   middle.resize( nrows );

   const auto scaled = [&]( const int jj, const double pivot, const double link )
   { return Row{ -cb[0][jj] / pivot, -cb[1][jj] / pivot, -cb[2][jj] / pivot, link / pivot }; };

   bool down_safe   = true; // The elimination down only is accurate
   bool down_little = true;
   for ( int jj = 0; jj < nrows; jj++ )
   {
      const double link    = ( jj > 0 ) ? aa[jj] : 0.0;
      const double product = ( jj > 0 ) ? link * down_gam[jj - 1] : 0.0;
      pdown[jj]            = ( jj > 0 ) ? bb[jj] - product : bb[jj];
      down_safe            = down_safe && safe_pivot( pdown[jj], product, bb[jj] );
      down_little          = down_little && subtracts_little( product, bb[jj] );
      down_gam[jj]         = ( jj < nrows - 1 ) ? cc[jj] / pdown[jj] : 0.0;
      down[jj]             = scaled( jj, pdown[jj], link );
   }

   // Without pivoting, all pivots should be positive like the diagonal.  If
   //  not, use the elimination down only, and if that is not accurate either,
   //  partial pivoting.
   two_ways = down_little;
   for ( int jj = nrows - 1; jj >= 0 && two_ways; jj-- )
   {
      const double link    = ( jj < nrows - 1 ) ? cc[jj] : 0.0;
      const double product = ( jj < nrows - 1 ) ? link * up_gam[jj + 1] : 0.0;
      pup[jj]              = ( jj < nrows - 1 ) ? bb[jj] - product : bb[jj];
      two_ways             = usable( pup[jj] ) && usable( pdown[jj] ) && subtracts_little( product, bb[jj] );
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

   // The panels solve all rows, so they need the same proof as the window that
   //  values below the floor may be dropped
   const_panels = windowed && nrows >= MIN_PANEL_ROWS && factor_panels( ca, cb );

   pivoting = !two_ways && !down_safe;
   if ( pivoting )
   {
      keep_constant( ca, cb );
   }
}

void US_TridiagStepper::keep_constant( const double* const* ca, const double* const* cb )
{
   for ( int dd = 0; dd < 3; dd++ )
   {
      ka.diag[dd].assign( ca[dd], ca[dd] + nrows );
      kb.diag[dd].resize( nrows );
      for ( int jj = 0; jj < nrows; jj++ )
      {
         kb.diag[dd][jj] = -cb[dd][jj];
      }
      work.diag[dd].resize( nrows + 1 );
   }
   rvec.resize( nrows );
   inverse.resize( nrows );
}

// Solve the system in work and rvec.  The concentrations change only if that
//  succeeds.
bool US_TridiagStepper::step_pivoting()
{
   method = Method::Pivoting;
   if ( !solve_pivoted( work.diag[0].data(), work.diag[1].data(), work.diag[2].data(), inverse.data(), rvec.data(), nrows ) )
   {
      return false;
   }
   std::copy( rvec.begin(), rvec.begin() + nrows, cvec.begin() + PAD );
   low  = 0;
   high = nrows;
   return true;
}

// Eliminate each panel as if it were a system of its own, with the values of
//  the separator rows next to it as unknowns:  in row k of a panel
//     C[k] = y[k] - g[k] C[k+1] - f[k] uL
//  and from its first row
//     C[0] = sum M[k] y[k] - ( sum M[k] f[k] ) uL + M[end] uR
//  with uL and uR the values of the separators before and after the panel.
//  With these the equations of the separator rows are a tridiagonal system.
bool US_TridiagStepper::factor_panels( const double* const* ca, const double* const* cb )
{
   const double* aa     = ca[0];
   const double* bb     = ca[1];
   const double* cc     = ca[2];
   const int     length = panel_length();
   const int     rest   = nrows - SEPARATORS - PANELS * length;
   const size_t  packed = static_cast<size_t>( PANELS ) * length;

   panel_fac.resize( 7 * packed );
   panel_work.resize( 3 * packed );
   double* s0   = panel_fac.data();
   double* s1   = s0 + packed;
   double* s2   = s1 + packed;
   double* link = s2 + packed;
   double* mm   = link + packed;
   double* gg   = mm + packed;
   double* ff   = gg + packed;

   double  vsum[PANELS];  // Sum of M f
   double  mlast[PANELS]; // M[end]
   double  glast[PANELS];
   double  flast[PANELS];

   for ( int pp = 0; pp < PANELS; pp++ )
   {
      const int start  = pp * ( length + 1 );
      const int size   = ( pp == SEPARATORS ) ? length + rest : length;
      double    gam    = 0.0;
      double    spike  = -1.0;
      double    weight = 1.0; // M
      double    sum    = 0.0;
      double    ggrow  = 1.0;
      double    lgrow  = 1.0;

      for ( int kk = 0; kk < size; kk++ )
      {
         const int    jj      = start + kk;
         const double sub     = ( jj > 0 ) ? aa[jj] : 0.0;
         const double product = sub * gam;
         const double pivot   = bb[jj] - product;
         if ( !usable( pivot ) || !subtracts_little( product, bb[jj] ) )
         {
            return false;
         }
         const double inv = 1.0 / pivot;
         const double lnk = sub * inv;
         gam              = ( ( jj < nrows - 1 ) ? cc[jj] : 0.0 ) * inv;
         spike            = -lnk * spike;
         if ( !grows_little( ggrow, gam ) || !grows_little( lgrow, lnk ) )
         {
            return false;
         }
         spike = spike_or_zero( spike );
         sum += weight * spike;

         if ( kk < length )
         {
            const size_t at = static_cast<size_t>( kk ) * PANELS + pp;
            s0[at]          = -cb[0][jj] * inv;
            s1[at]          = -cb[1][jj] * inv;
            s2[at]          = -cb[2][jj] * inv;
            link[at]        = lnk;
            mm[at]          = weight;
            gg[at]          = gam;
            ff[at]          = spike;
         }
         else
         {
            double* row = tail_fac + static_cast<size_t>( kk - length ) * 7;
            row[0]      = -cb[0][jj] * inv;
            row[1]      = -cb[1][jj] * inv;
            row[2]      = -cb[2][jj] * inv;
            row[3]      = lnk;
            row[4]      = weight;
            row[5]      = gam;
            row[6]      = spike;
         }
         weight = spike_or_zero( -weight * gam );
      }
      vsum[pp]  = sum;
      mlast[pp] = weight;
      glast[pp] = gam;
      flast[pp] = spike;
   }

   double gam   = 0.0;
   double ggrow = 1.0;
   double lgrow = 1.0;
   for ( int pp = 0; pp < SEPARATORS; pp++ )
   {
      const int    jj          = pp * ( length + 1 ) + length;
      const double lower       = ( pp > 0 ) ? -aa[jj] * flast[pp] : 0.0;
      const double from_before = aa[jj] * glast[pp];
      const double from_after  = cc[jj] * vsum[pp + 1];
      const double from_sep    = lower * gam;
      const double diag        = bb[jj] - from_before - from_after;
      const double upper       = ( pp < SEPARATORS - 1 ) ? cc[jj] * mlast[pp + 1] : 0.0;
      const double pivot       = diag - from_sep;
      if ( !usable( pivot ) || !subtracts_little( from_before, bb[jj] ) || !subtracts_little( from_after, bb[jj] ) ||
           !subtracts_little( from_sep, bb[jj] ) )
      {
         return false;
      }
      const double inv = 1.0 / pivot;
      gam              = upper * inv;
      if ( !grows_little( ggrow, gam ) || !grows_little( lgrow, lower * inv ) )
      {
         return false;
      }
      double* row = sep_fac + static_cast<size_t>( pp ) * 8;
      row[0]      = aa[jj];
      row[1]      = cc[jj];
      row[2]      = -cb[0][jj];
      row[3]      = -cb[1][jj];
      row[4]      = -cb[2][jj];
      row[5]      = inv;
      row[6]      = lower * inv;
      row[7]      = gam;
   }
   return true;
}

bool US_TridiagStepper::step()
{
   // Rows [first,last) have a nonzero right hand side (or are all rows)
   const int first = windowed ? std::max( 0, low - off - 2 ) : 0;
   const int last  = windowed ? std::min( nrows, high - off ) : nrows;
   if ( first >= last )
   {
      method = Method::None;
      return true;
   }

   // The panels solve all rows:  faster only if about half of them are needed
   //  anyway, and some more in small systems
   if ( const_panels && 2 * ( last - first ) >= nrows + MIN_PANEL_ROWS )
   {
      double* cn = cvec.data() + PAD;
      tridiag_kernels().constant( panel_length(),
                                  nrows - SEPARATORS - PANELS * panel_length(),
                                  panel_fac.data(),
                                  tail_fac,
                                  sep_fac,
                                  panel_work.data(),
                                  cn + off,
                                  cn );
      method = Method::Panels;
      drop_below_floor( 0, nrows );
      return true;
   }

   if ( pivoting )
   {
      const double* cold = cvec.data() + PAD + off;
      for ( int dd = 0; dd < 3; dd++ )
      {
         std::copy( ka.diag[dd].begin(), ka.diag[dd].end(), work.diag[dd].begin() );
      }
      for ( int jj = 0; jj < nrows; jj++ )
      {
         rvec[jj] = kb.diag[0][jj] * cold[jj] + kb.diag[1][jj] * cold[jj + 1] + kb.diag[2][jj] * cold[jj + 2];
      }
      return step_pivoting();
   }

   step_both_ends( first, last );
   return true;
}

// Zero the values at both ends of rows [from,to) that are at or below the
//  floor.  All other rows must be zero.
void US_TridiagStepper::drop_below_floor( int from, int to )
{
   double* cn = cvec.data() + PAD;
   for ( low = from; low < to && std::abs( cn[low] ) <= cfloor; low++ )
   {
      cn[low] = 0.0;
   }
   for ( high = to; high > low && std::abs( cn[high - 1] ) <= cfloor; high-- )
   {
      cn[high - 1] = 0.0;
   }
}

void US_TridiagStepper::step_both_ends( int first, int last )
{
   double*   cn  = cvec.data() + PAD;
   double*   yy  = yvec.data();
   const int mid = two_ways ? ( first + last ) / 2 : nrows - 1;
   method        = two_ways ? Method::BothEnds : Method::DownOnly;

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
   drop_below_floor( jd + 1, ju );
}

void US_TridiagStepper::set_varying( const double* const* ca1,
                                     const double* const* cb1,
                                     const double* const* ca2,
                                     const double* const* cb2 )
{
   for ( int dd = 0; dd < 3; dd++ )
   {
      for ( Diagonals* set : { &va, &dva, &vb, &dvb } )
      {
         set->diag[dd].resize( nrows );
      }
      work.diag[dd].resize( nrows + 1 );

      for ( int jj = 0; jj < nrows; jj++ )
      {
         va.diag[dd][jj]  = ca1[dd][jj];
         dva.diag[dd][jj] = ca2[dd][jj] - ca1[dd][jj];
         vb.diag[dd][jj]  = -cb1[dd][jj];
         dvb.diag[dd][jj] = cb1[dd][jj] - cb2[dd][jj];
      }
   }
   inverse.resize( nrows );
   rvec.resize( nrows );
   work.diag[0][nrows] = 0.0; // Read by the elimination from the last row

   // No elements outside of the matrix
   va.diag[0][0]          = 0.0;
   dva.diag[0][0]         = 0.0;
   va.diag[2][nrows - 1]  = 0.0;
   dva.diag[2][nrows - 1] = 0.0;

   var_panels   = nrows >= MIN_PANEL_ROWS;
   bounded_low  = 1.0;
   bounded_high = 0.0;
   if ( var_panels )
   {
      pack_panels();
      // The ratios of an accelerating rotor
      if ( lower_bounded( 0.0 ) && lower_bounded( 1.0 ) )
      {
         bounded_low  = 0.0;
         bounded_high = 1.0;
      }
   }
}

bool US_TridiagStepper::lower_bounded( const double ratio ) const
{
   bool bounded = true; // False also for NaN
   for ( int jj = 0; jj < nrows; jj++ )
   {
      const double lower = va.diag[0][jj] + ratio * dva.diag[0][jj];
      const double diag  = va.diag[1][jj] + ratio * dva.diag[1][jj];
      bounded            = bounded && std::abs( lower ) <= MAX_LOWER * diag;
   }
   return bounded;
}

// The bound is convex in the ratio:  it holds between two ratios if it holds
//  at both
bool US_TridiagStepper::panels_need_check( const double ratio )
{
   if ( ratio >= bounded_low && ratio <= bounded_high )
   {
      return false;
   }
   if ( !lower_bounded( ratio ) )
   {
      return true;
   }
   const bool none = bounded_low > bounded_high;
   bounded_low     = none ? ratio : std::min( bounded_low, ratio );
   bounded_high    = none ? ratio : std::max( bounded_high, ratio );
   return false;
}

// The panel rows of the 12 diagonals, in the order the kernel reads them
void US_TridiagStepper::pack_panels()
{
   const int    length = panel_length();
   const size_t packed = static_cast<size_t>( PANELS ) * length;
   panel_pack.resize( 12 * packed );
   panel_work.resize( 3 * packed );

   double* out = panel_pack.data();
   for ( int kk = 0; kk < length; kk++ )
   {
      for ( int dd = 0; dd < 3; dd++ )
      {
         for ( const Diagonals* set : { &va, &dva } )
         {
            for ( int pp = 0; pp < PANELS; pp++ )
            {
               *out++ = set->diag[dd][pp * ( length + 1 ) + kk];
            }
         }
      }
      for ( int dd = 0; dd < 3; dd++ )
      {
         for ( const Diagonals* set : { &vb, &dvb } )
         {
            for ( int pp = 0; pp < PANELS; pp++ )
            {
               *out++ = set->diag[dd][pp * ( length + 1 ) + kk];
            }
         }
      }
   }
}

bool US_TridiagStepper::step( double ratio )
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

   if ( var_panels )
   {
      const double* coef[12];
      for ( int dd = 0; dd < 3; dd++ )
      {
         coef[2 * dd]     = va.diag[dd].data();
         coef[2 * dd + 1] = dva.diag[dd].data();
         coef[2 * dd + 6] = vb.diag[dd].data();
         coef[2 * dd + 7] = dvb.diag[dd].data();
      }
      // It changes nothing if it cannot solve this step
      if ( tridiag_kernels().varying( panel_length(),
                                      nrows - SEPARATORS - PANELS * panel_length(),
                                      panel_pack.data(),
                                      coef,
                                      panel_work.data(),
                                      ratio,
                                      cold,
                                      cn,
                                      panels_need_check( ratio ) ) )
      {
         method = Method::Panels;
         return true;
      }
   }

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
   bool       safe  = true; // All pivots are usable, with little subtracted

   const auto eliminate_down = [&]()
   {
      const double link    = aa[jd] * idown;
      const double coup    = ( jd > 0 ) ? cc[jd - 1] : 0.0;
      ydown                = rr[jd] - link * ydown;
      const double product = link * coup;
      const double pivot   = bb[jd] - product;
      safe                 = safe && usable( pivot ) && subtracts_little( product, bb[jd] );
      idown                = 1.0 / pivot;
      yy[jd]               = ydown;
      inv[jd]              = idown;
      jd++;
   };
   const auto eliminate_up = [&]()
   {
      const double link    = cc[ju] * iup;
      const double coup    = aa[ju + 1];
      yup                  = rr[ju] - link * yup;
      const double product = link * coup;
      const double pivot   = bb[ju] - product;
      safe                 = safe && usable( pivot ) && subtracts_little( product, bb[ju] );
      iup                  = 1.0 / pivot;
      yy[ju]               = yup;
      inv[ju]              = iup;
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

   const double ldown     = aa[mid] * idown;
   const double lup       = cc[mid] * iup;
   const double from_down = ldown * cc[mid - 1];
   const double from_up   = lup * aa[mid + 1];
   const double pivot     = bb[mid] - from_down - from_up;

   if ( !safe || !usable( pivot ) || !subtracts_little( from_down, bb[mid] ) || !subtracts_little( from_up, bb[mid] ) )
   { // Not safe from both ends:  eliminate down only, or pivot
      if ( !down_only_is_safe( aa, bb, cc, nrows ) )
      {
         return step_pivoting();
      }
      method = Method::DownOnly;
      US_AstfemMath::tridiag( aa, bb, cc, rr, yy, nrows );
      std::copy( yy, yy + nrows, cn );
      return true;
   }

   method       = Method::BothEnds;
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
   return true;
}
