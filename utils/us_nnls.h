//! \file us_nnls.h
//! \brief Non-negative least-squares solver (Lazy-QR Lawson & Hanson).
#ifndef US_NNLS_H
#define US_NNLS_H

#include <atomic>
#include <memory>
#include <vector>

#include "us_extern.h"

/*! \brief Non-negative least-squares solver using Lazy-QR Lawson & Hanson.

    Solves the linear least-squares problem \f$ \min \|Ax - b\|_2 \f$
    subject to \f$ x \ge 0 \f$.

    Uses a Householder solver for \f$ m \le 32 \f$ and explicit chunked
    active \f$ Q_P R_P \f$ via twice-is-enough Classical Gram-Schmidt
    (CGS2/DGKS) with power-of-2 scaling for \f$ m > 32 \f$.

    Input matrix \c A and right-hand side \c b are read-only (never modified
    by the built-in Lazy-QR solver; an external \c _BF_NNLS_ \c libnnls.so,
    if loaded for \c double, may overwrite them).

    The \c float overload streams \c A as \c float while keeping the active
    QR factorization, residuals, and dual vector in \c double precision.

    \c Simd::Auto selects \c Avx (falling back to \c Scalar) on x86-64,
    \c Neon on AArch64, and \c Scalar elsewhere.  Every backend uses the same
    4-lane operation order with floating-point contraction disabled (no FMA,
    aligned with \c us_calc_fp.h), so results are strictly cross-ISA
    bit-identical across all backends.

    Columns that are proportional to within about 1e-8 can be exchanged or
    dropped when the residual is the same to rounding:  either one of them
    may then get all the weight, and the individual values of x for them
    carry no information.

    Instead of pointers for working space, \c nullptr can be given to let
    the solver allocate and free the required memory.
*/
class US_UTIL_EXTERN US_Nnls
{
   public:
      //! \brief Runtime SIMD backend selector for US_Nnls.
      enum class Simd
      {
         Auto,   // Avx -> Scalar on x86-64, Neon on AArch64, Scalar elsewhere
         Scalar, // Portable 4-lane scalar fallback (no FMA)
         Avx,    // x86-64 AVX1 4-lane (no FMA)
         Neon    // AArch64 NEON 4-lane (no FMA)
      };

      //! \brief Work memory of solve(), to be kept from one solve to the next
      //!        (of one thread at a time)
      struct Workspace
      {
            std::vector<std::unique_ptr<double[]>> q_chunks; //!< Orthonormal columns, 4 in each chunk
            int                                    rows = 0; //!< Rows of these columns
      };

      //! \brief Optional settings for solve() and solve_tikhonov():  a warm
      //!        start, and work memory (which does not change the result).
      struct Options
      {
            const int* initial_active = nullptr; //!< Initial active column indices in [0, n)
            int        initial_nsetp  = 0;       //!< Count of indices in initial_active
            Workspace* workspace      = nullptr; //!< Work memory to use and keep
      };

      /*! \brief Non-negative least-squares matrix solution (double).

          \param a      The m by n matrix A, column major.  Not modified by
                        the built-in Lazy-QR solver (an external _BF_NNLS_
                        library, if loaded for double, may overwrite it).
          \param a_dim1 Storage increment between columns in a[].
          \param m      Rows.
          \param n      Columns.
          \param b      On entry, the m-vector B.  Not modified by the
                        built-in Lazy-QR solver (an external _BF_NNLS_
                        library, if loaded for double, may overwrite it).
          \param x      On exit, the solution vector.  An element may
                        overflow to inf, with return code 0, if the true
                        solution is not representable.
          \param rnorm  On exit, Euclidean norm of the residual vector
                        (may be nullptr).
          \param wp     Optional n-array dual solution vector w[].  w[i]=0
                        for all i in set P and w[i]<=0 for all i in set Z.
                        Unspecified if b has a non-finite value (x is then 0).
          \param zzp    Optional m-array working space (unused by Lazy-QR;
                        retained for API compatibility and _BF_NNLS_).
          \param indexp Optional n-array working space index[].  On exit,
                        index[0..nsetp-1] holds the active set P and
                        index[nsetp..n-1] holds the passive set Z.
          \param itmax  Optional maximum iteration count (<= 0 means default
                        3 * n).
          \param abort_flag Optional atomic flag to request early abort.
          \return 0 = success,
                  1 = iteration count exceeded,
                  2 = erroneous dimensions or null required pointer,
                  3 = aborted through abort_flag.
      */
      static int  solve( double*                  a,
                         int                      a_dim1,
                         int                      m,
                         int                      n,
                         double*                  b,
                         double*                  x,
                         double*                  rnorm      = nullptr,
                         double*                  wp         = nullptr,
                         double*                  zzp        = nullptr,
                         int*                     indexp     = nullptr,
                         int                      itmax      = 0,
                         const std::atomic<bool>* abort_flag = nullptr );

      /*! \brief Non-negative least-squares solution with explicit warm-start options (double). */
      static int  solve( double*                  a,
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
                         const Options&           opts );

      /*! \brief Non-negative least-squares matrix solution (float A, double QR).

          Streams A as float without modifying A or B, while keeping the
          orthonormal basis Q_P, factor R_P, residual, and dual vector in
          double precision.  The arguments and return values are those of
          the double overload; x and wp are rounded to float on exit.
      */
      static int  solve( const float*             a,
                         int                      a_dim1,
                         int                      m,
                         int                      n,
                         const float*             b,
                         float*                   x,
                         double*                  rnorm      = nullptr,
                         float*                   wp         = nullptr,
                         float*                   zzp        = nullptr,
                         int*                     indexp     = nullptr,
                         int                      itmax      = 0,
                         const std::atomic<bool>* abort_flag = nullptr );

      /*! \brief Non-negative least-squares solution with explicit warm-start options (float A, double QR). */
      static int  solve( const float*             a,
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
                         const Options&           opts );

      /*! \brief Read-only double NNLS with virtual Tikhonov rows alpha * I
                 appended below the first m_data rows of A, and n virtual zero
                 rows appended below b[0..m_data-1].

          Equivalent to solving on an (m_data + n) x n matrix whose lower
          n x n block is alpha * I with a zero-padded right-hand side of
          length m_data + n, without copying A or modifying A or b.  b only
          needs length m_data (entries past m_data are never read).  Never
          delegates to _BF_NNLS_.
      */
      static int  solve_tikhonov( const double*            a,
                                  int                      a_dim1,
                                  int                      m_data,
                                  int                      n,
                                  const double*            b,
                                  double*                  x,
                                  double                   alpha,
                                  double*                  rnorm      = nullptr,
                                  double*                  wp         = nullptr,
                                  int*                     indexp     = nullptr,
                                  int                      itmax      = 0,
                                  const std::atomic<bool>* abort_flag = nullptr );

      /*! \brief Read-only double Tikhonov NNLS with explicit warm-start options. */
      static int  solve_tikhonov( const double*            a,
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
                                  const Options&           opts );

      //! \brief Whether solve() leaves its input A and B unmodified.
      //!
      //! Returns true for the built-in Lazy-QR solver, and false only when
      //! built with _BF_NNLS_ and an external libnnls.so was loaded (which
      //! may overwrite A and B in place).
      static bool preserves_inputs() noexcept;

      //! \brief Return the SIMD backend currently active in US_Nnls.
      static Simd active_simd() noexcept;

      //! \brief Select the SIMD backend for US_Nnls.
      //! \return Previously configured SIMD mode.
      static Simd set_simd( Simd mode ) noexcept;

      //! \brief Outer-loop iteration count of the most recent solve() or solve_tikhonov() call on this thread.
      static int  last_outer_iters() noexcept;
};

#endif
