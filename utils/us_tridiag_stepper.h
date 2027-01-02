//! \file us_tridiag_stepper.h
#ifndef US_TRIDIAG_STEPPER_H
#define US_TRIDIAG_STEPPER_H

#include "us_extern.h"
#include <vector>

//! \brief Advances a concentration vector C in time by solving
//!        A * Cnew = - B * Cold in each step, with a tridiagonal A and
//!        a B of three neighboring diagonals.
//!
//! This is the time loop of the Lamm equation solution for one component
//! (US_Astfem_RSA::calculate_ni). It gives the values of a
//! US_AstfemMath::tridiag() solve per step, to rounding, but
//! - factors a constant A once, so that a step has no divisions;
//! - splits large systems into 8 panels that are solved in lockstep, four in
//!   each SIMD vector, and joined by a system of the 7 rows between them;
//! - else eliminates from both ends toward a middle row. Each elimination is a
//!   chain of dependent operations; two chains run in parallel in the CPU;
//! - steps only the rows where the concentration is not negligible (below
//!   1e-30 of the greatest initial value), with a constant A.
//!   This is for steps that do not amplify a state, as those of the Lamm
//!   equation:  it bounds the error of one step, not its growth over many.
//!
//! A matrix that cannot be eliminated without pivoting in an accurate way (a
//! pivot or a diagonal that is tiny next to its neighbors) is solved with
//! partial pivoting.
//!
//! Which method solves a step depends on the numbers only, never on the CPU.
//! All SIMD backends do the same operations in the same order, without FMA,
//! so they give the same bits.
class US_UTIL_EXTERN US_TridiagStepper
{
   public:
      static constexpr int PANELS     = 8;          //!< Parts of a system solved side by side
      static constexpr int SEPARATORS = PANELS - 1; //!< Rows between the panels

      //! \brief SIMD backend of the panels
      enum class Simd
      {
         Auto,   // Avx -> Scalar on x86-64, Neon on AArch64, Scalar elsewhere
         Scalar, // Portable 4-lane code
         Avx,    // x86-64 AVX (no FMA)
         Neon    // AArch64 NEON (no FMA)
      };

      //! \brief How a step was solved
      enum class Method
      {
         None,     // No step yet, or nothing to solve
         Panels,   // In 8 panels
         BothEnds, // By elimination from both ends
         DownOnly, // By elimination from the first row down
         Pivoting  // By elimination with partial pivoting
      };

      //! \brief Select the backend, for tests
      //! \returns The mode selected before
      static Simd set_simd( Simd mode ) noexcept;

      //! \brief The backend that steps use now
      static Simd active_simd() noexcept;

      //! \brief Set up for a number of rows and a form of B
      //! \param rows   Number of rows (at least 3)
      //! \param offset Column of the first diagonal of B relative to the row:
      //!               row j of B has cb[0][j], cb[1][j] and cb[2][j] in the
      //!               columns j+offset, j+offset+1 and j+offset+2. This is -1
      //!               for a fixed mesh, and -2 or 0 for a mesh that moves to
      //!               the right or left.
      US_TridiagStepper( int rows, int offset );

      //! \brief Return to the state of a new object, but keep the storage.
      //!        set_conc() and set_constant() or set_varying() are needed again.
      //!        The pointer from conc() is no longer valid.
      //! \param rows   Number of rows (at least 3)
      //! \param offset As for the constructor
      void   reset( int rows, int offset );

      //! \brief How the last step was solved
      Method last_method() const
      {
         return method;
      }

      //! \brief Set the concentrations
      //! \param values One value for each row
      void          set_conc( const double* values );

      //! \brief Get the current concentrations
      //! \returns One value for each row
      const double* conc() const
      {
         return cvec.data() + PAD;
      }

      //! \brief Set constant matrices, for step()
      //! \param ca Lower, main and upper diagonal of A, by row
      //! \param cb Three diagonals of B, by row; elements outside of the
      //!           matrix must be zero
      void               set_constant( const double* const* ca, const double* const* cb );

      //! \brief Advance the concentrations one step, with constant matrices
      //! \returns False if the matrix is singular;  the concentrations then stay
      [[nodiscard]] bool step();

      //! \brief Set matrices that vary linearly with a ratio, for step( ratio ):
      //!        A = ca1 + ratio * ( ca2 - ca1 ), and B likewise
      //! \param ca1 Diagonals of A at ratio 0
      //! \param cb1 Diagonals of B at ratio 0
      //! \param ca2 Diagonals of A at ratio 1
      //! \param cb2 Diagonals of B at ratio 1
      void set_varying( const double* const* ca1, const double* const* cb1, const double* const* ca2, const double* const* cb2 );

      //! \brief Advance the concentrations one step, with varying matrices
      //! \param ratio Ratio that gives the matrices of this step
      //! \returns False if the matrix is singular;  the concentrations then stay
      [[nodiscard]] bool step( double ratio );

   private:
      // Zeros before and after the concentrations.  B reads up to 2 of them;  the
      //  panels load 4 rows at a time and may read up to 7 past the last row.
      static constexpr int PAD = 8;

      // A row of the scaled system  y[j] = s0 C[j+off] + s1 C[j+off+1] + s2 C[j+off+2] - link y[previous]
      struct Row
      {
            double s0;
            double s1;
            double s2;
            double link;
      };

      int                 nrows    = 0;
      int                 off      = 0;
      int                 low      = 0; // Rows [low,high) have concentrations above the floor
      int                 high     = 0;
      double              cfloor   = 0.0;   // Concentrations up to this are taken as zero
      bool                two_ways = false; // Constant A can be eliminated from both ends
      bool                windowed = false; // Constant A is solved in the rows above the floor only
      bool                pivoting = false; // Constant A needs partial pivoting

      std::vector<double> cvec;     // Concentrations, with PAD zeros on both sides
      std::vector<double> yvec;     // Work: eliminated right hand side
      std::vector<Row>    down;     // Elimination from the first row down
      std::vector<Row>    up;       // Elimination from the last row up
      std::vector<double> down_gam; // C[j] = y[j] - down_gam[j] C[j+1]
      std::vector<double> up_gam;   // C[j] = y[j] - up_gam[j]   C[j-1]
      std::vector<double> middle;   // Factor of the row where the eliminations meet
      std::vector<double> inverse;  // Work: inverse pivots

      // Three diagonals, by row
      struct Diagonals
      {
            std::vector<double> diag[3];
      };

      Diagonals           va;    // Varying A at ratio 0
      Diagonals           dva;   // Its change to ratio 1
      Diagonals           vb;    // Varying -B at ratio 0
      Diagonals           dvb;   // Its change to ratio 1
      Diagonals           work;  // A of a varying step
      Diagonals           ka;    // Constant A, kept only if it needs pivoting
      Diagonals           kb;    // Constant -B, likewise
      std::vector<double> rvec;  // Work: right hand side
      std::vector<double> pdown; // Work: pivots from the first row down
      std::vector<double> pup;   // Work: pivots from the last row up

      // Panels:  PANELS of panel_length() rows each, with a separator row after all
      //  but the last, which also has the remaining rows (up to SEPARATORS).
      //  Arrays
      //  "by row and panel" have PANELS values for each row of the panels.
      bool                const_panels = false; // The constant A can be solved in panels
      bool                var_panels   = false; // set_varying() has packed the matrices
      double              bounded_low  = 1.0;   // Ratios [low,high] at which the panels need no test of
      double              bounded_high = 0.0;   //  what is subtracted per row;  none if low > high
      Method              method       = Method::None;
      std::vector<double> panel_fac;                     // Constant factors, by row and panel
      std::vector<double> panel_pack;                    // Varying matrices, by row and panel
      std::vector<double> panel_work;                    // Work, by row and panel
      double              tail_fac[SEPARATORS * 7] = {}; // Constant factors of the remaining rows
      double              sep_fac[SEPARATORS * 8]  = {}; // Constant separator rows and their system

      int                 panel_length() const
      {
         return ( nrows - SEPARATORS ) / PANELS;
      }

      bool factor_panels( const double* const* ca, const double* const* cb );
      void pack_panels();
      bool lower_bounded( double ratio ) const;
      bool panels_need_check( double ratio );
      void step_both_ends( int first, int last );
      void drop_below_floor( int from, int to );
      void keep_constant( const double* const* ca, const double* const* cb );
      bool step_pivoting();
};
#endif
