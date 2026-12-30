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
//! - eliminates from both ends toward a middle row. Each elimination is a
//!   chain of dependent operations; two chains run in parallel in the CPU;
//! - steps only the rows where the concentration is not negligible (below
//!   1e-30 of the greatest initial value), with a constant A.
class US_UTIL_EXTERN US_TridiagStepper
{
   public:
      //! \brief Set up for a number of rows and a form of B
      //! \param rows   Number of rows (at least 3)
      //! \param offset Column of the first diagonal of B relative to the row:
      //!               row j of B has cb[0][j], cb[1][j] and cb[2][j] in the
      //!               columns j+offset, j+offset+1 and j+offset+2. This is -1
      //!               for a fixed mesh, and -2 or 0 for a mesh that moves to
      //!               the right or left.
      US_TridiagStepper( int rows, int offset );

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
      void set_constant( const double* const* ca, const double* const* cb );

      //! \brief Advance the concentrations one step, with constant matrices
      void step();

      //! \brief Set matrices that vary linearly with a ratio, for step( ratio ):
      //!        A = ca1 + ratio * ( ca2 - ca1 ), and B likewise
      //! \param ca1 Diagonals of A at ratio 0
      //! \param cb1 Diagonals of B at ratio 0
      //! \param ca2 Diagonals of A at ratio 1
      //! \param cb2 Diagonals of B at ratio 1
      void set_varying( const double* const* ca1, const double* const* cb1, const double* const* ca2, const double* const* cb2 );

      //! \brief Advance the concentrations one step, with varying matrices
      //! \param ratio Ratio that gives the matrices of this step
      void step( double ratio );

   private:
      static constexpr int PAD = 2; // Zeros before and after the concentrations, read by B

      // A row of the scaled system  y[j] = s0 C[j+off] + s1 C[j+off+1] + s2 C[j+off+2] - link y[previous]
      struct Row
      {
            double s0;
            double s1;
            double s2;
            double link;
      };

      int                 nrows;
      int                 off;
      int                 low      = 0; // Rows [low,high) have concentrations above the floor
      int                 high     = 0;
      double              cfloor   = 0.0;   // Concentrations up to this are taken as zero
      bool                two_ways = false; // Constant A can be eliminated from both ends
      bool                windowed = false; // Constant A is solved in the rows above the floor only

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

      Diagonals           va;   // Varying A at ratio 0
      Diagonals           dva;  // Its change to ratio 1
      Diagonals           vb;   // Varying -B at ratio 0
      Diagonals           dvb;  // Its change to ratio 1
      Diagonals           work; // A of a varying step
      std::vector<double> rvec; // Work: right hand side
};
#endif
