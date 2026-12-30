//! \file test_us_tridiag_stepper.cpp
// test_us_tridiag_stepper.cpp - US_TridiagStepper against a plain
//  US_AstfemMath::tridiag solve per time step.
#include "qt_test_base.h"
#include "us_astfem_math.h"
#include "us_tridiag_stepper.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
// Three diagonals by row, as US_Astfem_RSA has them
struct Bands
{
      explicit Bands( int rows ) : values( 3, std::vector<double>( rows, 0.0 ) )
      {
         for ( std::vector<double>& diag : values )
         {
            rows_ptr.push_back( diag.data() );
         }
      }

      std::vector<std::vector<double>> values;
      std::vector<double*>             rows_ptr;
};

// A diffusing and drifting system like that of the Lamm equation:  A has the
//  new state, B (first column at row + offset) the old one
void fill( Bands& ca, Bands& cb, int offset, double diffusion, double drift )
{
   const int rows = static_cast<int>( ca.values[0].size() );
   for ( int jj = 0; jj < rows; jj++ )
   {
      const double width = 1.0 + 0.5 * std::sin( 0.05 * jj );
      ca.values[0][jj]   = jj > 0 ? width / 6.0 - diffusion - drift : 0.0;
      ca.values[1][jj]   = width * 2.0 / 3.0 + 2.0 * diffusion;
      ca.values[2][jj]   = jj < rows - 1 ? width / 6.0 - diffusion + drift : 0.0;
      for ( int kk = 0; kk < 3; kk++ )
      {
         const int    col  = jj + offset + kk;
         const double mass = ( kk == 1 ) ? 2.0 / 3.0 : 1.0 / 6.0;
         const double diff = ( kk == 1 ) ? 2.0 : -1.0;
         cb.values[kk][jj] = ( col >= 0 && col < rows ) ? -width * mass + 0.5 * diffusion * diff : 0.0;
      }
   }
}

// One step with the general solver
std::vector<double> plainStep( const Bands& ca, const Bands& cb, int offset, const std::vector<double>& conc )
{
   const int           rows = static_cast<int>( conc.size() );
   std::vector<double> rhs( rows, 0.0 );
   std::vector<double> next( rows, 0.0 );
   for ( int jj = 0; jj < rows; jj++ )
   {
      for ( int kk = 0; kk < 3; kk++ )
      {
         const int col = jj + offset + kk;
         if ( col >= 0 && col < rows )
         {
            rhs[jj] -= cb.values[kk][jj] * conc[col];
         }
      }
   }
   US_AstfemMath::tridiag( ca.rows_ptr[0], ca.rows_ptr[1], ca.rows_ptr[2], rhs.data(), next.data(), rows );
   return next;
}

double greatestDifference( const std::vector<double>& expected, const double* actual )
{
   double diff = 0.0;
   for ( size_t jj = 0; jj < expected.size(); jj++ )
   {
      const double value = std::abs( expected[jj] - actual[jj] );
      if ( !( value <= diff ) ) // Also if it is NaN, which then stays
      {
         diff = value;
      }
      if ( std::isnan( diff ) )
      {
         break;
      }
   }
   return diff;
}

// A loading that is zero except for rows [first,last)
std::vector<double> plateau( int rows, int first, int last )
{
   std::vector<double> conc( rows, 0.0 );
   std::fill( conc.begin() + first, conc.begin() + last, 1.0 );
   return conc;
}
} // namespace

class TestUSTridiagStepper : public QtTestBase
{
};

// All mesh types, odd and even sizes, and loadings that leave zero rows at
//  either or both ends:  the band of nonzero rows widens and moves
TEST_F( TestUSTridiagStepper, ConstantMatricesMatchASolvePerStep )
{
   for ( const int offset : { -2, -1, 0 } )
   {
      for ( const int rows : { 3, 4, 5, 60, 251 } )
      {
         const std::vector<std::vector<double>> loadings = { plateau( rows, 0, rows ),
                                                             plateau( rows, 0, 1 ),
                                                             plateau( rows, rows - 1, rows ),
                                                             plateau( rows, rows / 3, rows / 3 + 1 ),
                                                             plateau( rows, 0, 0 ) };
         for ( size_t load = 0; load < loadings.size(); load++ )
         {
            Bands ca( rows );
            Bands cb( rows );
            fill( ca, cb, offset, 0.4, 0.05 );

            US_TridiagStepper stepper( rows, offset );
            stepper.set_conc( loadings[load].data() );
            stepper.set_constant( ca.rows_ptr.data(), cb.rows_ptr.data() );

            std::vector<double> expected = loadings[load];
            for ( int step = 0; step < 300; step++ )
            {
               expected = plainStep( ca, cb, offset, expected );
               stepper.step();
               ASSERT_LT( greatestDifference( expected, stepper.conc() ), 1.0e-13 )
                  << "offset " << offset << " rows " << rows << " loading " << load << " step " << step;
            }
         }
      }
   }
}

TEST_F( TestUSTridiagStepper, VaryingMatricesMatchASolvePerStep )
{
   for ( const int rows : { 3, 4, 5, 60, 251 } )
   {
      Bands ca1( rows ), cb1( rows ), ca2( rows ), cb2( rows ), ca( rows ), cb( rows );
      fill( ca1, cb1, -1, 0.4, 0.0 );
      fill( ca2, cb2, -1, 0.6, 0.1 );

      US_TridiagStepper   stepper( rows, -1 );
      std::vector<double> expected = plateau( rows, 0, rows - 1 );
      stepper.set_conc( expected.data() );
      stepper.set_varying( ca1.rows_ptr.data(), cb1.rows_ptr.data(), ca2.rows_ptr.data(), cb2.rows_ptr.data() );

      for ( int step = 1; step <= 100; step++ )
      {
         const double ratio = step * 0.01;
         for ( int dd = 0; dd < 3; dd++ )
         {
            for ( int jj = 0; jj < rows; jj++ )
            {
               ca.values[dd][jj] = ca1.values[dd][jj] + ratio * ( ca2.values[dd][jj] - ca1.values[dd][jj] );
               cb.values[dd][jj] = cb1.values[dd][jj] + ratio * ( cb2.values[dd][jj] - cb1.values[dd][jj] );
            }
         }
         expected = plainStep( ca, cb, -1, expected );
         stepper.step( ratio );
         ASSERT_LT( greatestDifference( expected, stepper.conc() ), 1.0e-13 ) << "rows " << rows << " step " << step;
      }
   }
}

// A matrix with a zero pivot from the last row up can only be eliminated
//  from the first row down
TEST_F( TestUSTridiagStepper, FallsBackWhenEliminationFromTheEndFails )
{
   const int rows = 5;
   Bands     ca( rows );
   Bands     cb( rows );
   for ( int jj = 0; jj < rows; jj++ )
   {
      ca.values[0][jj] = jj > 0 ? 1.0 : 0.0;
      ca.values[1][jj] = 2.0;
      ca.values[2][jj] = jj < rows - 1 ? 1.0 : 0.0;
      cb.values[1][jj] = -1.0;
   }
   ca.values[1][rows - 1] = 0.0; // Last diagonal element:  the first pivot from the end

   const std::vector<double> loading  = { 1.0, 2.0, 3.0, 4.0, 5.0 };
   const std::vector<double> expected = plainStep( ca, cb, -1, loading );

   US_TridiagStepper         constant( rows, -1 );
   constant.set_conc( loading.data() );
   constant.set_constant( ca.rows_ptr.data(), cb.rows_ptr.data() );
   constant.step();
   EXPECT_LT( greatestDifference( expected, constant.conc() ), 1.0e-13 );

   US_TridiagStepper varying( rows, -1 );
   varying.set_conc( loading.data() );
   varying.set_varying( ca.rows_ptr.data(), cb.rows_ptr.data(), ca.rows_ptr.data(), cb.rows_ptr.data() );
   varying.step( 0.5 );
   EXPECT_LT( greatestDifference( expected, varying.conc() ), 1.0e-13 );
}

// The zero pivot is the last one before the middle row, where it makes the
//  pivot of the middle row infinite
TEST_F( TestUSTridiagStepper, FallsBackOnAZeroPivotNextToTheMiddle )
{
   const int rows = 3;
   Bands     ca( rows );
   Bands     cb( rows );
   ca.values[0] = { 0.0, 1.0, -1.0 };
   ca.values[1] = { 2.0, 2.0, 0.0 };
   ca.values[2] = { 1.0, 1.0, 0.0 };
   cb.values[1] = { -1.0, -1.0, -1.0 };

   const std::vector<double> loading  = { 1.0, 2.0, 3.0 };
   const std::vector<double> expected = { 2.0, -3.0, 6.0 };

   US_TridiagStepper         constant( rows, -1 );
   constant.set_conc( loading.data() );
   constant.set_constant( ca.rows_ptr.data(), cb.rows_ptr.data() );
   constant.step();
   EXPECT_LT( greatestDifference( expected, constant.conc() ), 1.0e-13 );

   US_TridiagStepper varying( rows, -1 );
   varying.set_conc( loading.data() );
   varying.set_varying( ca.rows_ptr.data(), cb.rows_ptr.data(), ca.rows_ptr.data(), cb.rows_ptr.data() );
   varying.step( 0.5 );
   EXPECT_LT( greatestDifference( expected, varying.conc() ), 1.0e-13 );
}

// The value of the last row decays over 38 rows, then grows over 100 rows.
//  Row 0 is below the floor after the first step, but not after more steps.
TEST_F( TestUSTridiagStepper, KeepsSmallValuesThatGrow )
{
   const int rows = 138;
   Bands     ca( rows );
   Bands     cb( rows );
   for ( int jj = 0; jj < rows; jj++ )
   {
      const bool grows = jj < 100;
      ca.values[0][jj] = jj > 0 ? ( grows ? 0.1 : 0.01 ) : 0.0;
      ca.values[1][jj] = 1.0;
      ca.values[2][jj] = jj < rows - 1 ? ( grows ? 2.0 : 0.01 ) : 0.0;
      cb.values[1][jj] = -1.0;
   }
   std::vector<double> expected( rows, 0.0 );
   expected[rows - 1] = 1.0;

   US_TridiagStepper stepper( rows, -1 );
   stepper.set_conc( expected.data() );
   stepper.set_constant( ca.rows_ptr.data(), cb.rows_ptr.data() );
   for ( int step = 1; step <= 60; step++ )
   {
      expected        = plainStep( ca, cb, -1, expected );
      double greatest = 0.0;
      for ( const double value : expected )
      {
         greatest = std::max( greatest, std::abs( value ) );
      }
      stepper.step();
      ASSERT_LT( greatestDifference( expected, stepper.conc() ), 1.0e-9 * greatest ) << "step " << step;
   }
   EXPECT_GT( std::abs( expected[0] ), 1.0e-6 );
}

// A step with varying matrices fills all rows, so a later constant step must
//  not keep to the rows that had values before it
TEST_F( TestUSTridiagStepper, ConstantAndVaryingStepsMayAlternate )
{
   const int rows = 251;
   Bands     ca( rows ), cb( rows ), ca2( rows ), cb2( rows );
   fill( ca, cb, -1, 0.01, 0.0 );
   fill( ca2, cb2, -1, 100.0, 0.1 ); // Spreads to all rows in a step
   US_TridiagStepper   stepper( rows, -1 );
   std::vector<double> expected = plateau( rows, 100, 110 );
   stepper.set_conc( expected.data() );
   stepper.set_constant( ca.rows_ptr.data(), cb.rows_ptr.data() );
   stepper.set_varying( ca2.rows_ptr.data(), cb2.rows_ptr.data(), ca2.rows_ptr.data(), cb2.rows_ptr.data() );
   for ( int step = 1; step <= 20; step++ )
   {
      expected = plainStep( ca, cb, -1, expected );
      stepper.step();
      ASSERT_LT( greatestDifference( expected, stepper.conc() ), 1.0e-13 ) << "constant, step " << step;
      expected = plainStep( ca2, cb2, -1, expected );
      stepper.step( 0.5 );
      ASSERT_LT( greatestDifference( expected, stepper.conc() ), 1.0e-13 ) << "varying, step " << step;
   }
}
