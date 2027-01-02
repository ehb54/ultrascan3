//! \file test_us_tridiag_stepper.cpp
// test_us_tridiag_stepper.cpp - US_TridiagStepper against a plain
//  US_AstfemMath::tridiag solve per time step.
#include "qt_test_base.h"
#include "us_astfem_math.h"
#include "us_tridiag_stepper.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>
#include <sstream>
#include <string>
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

double greatestValue( const std::vector<double>& values )
{
   double greatest = 0.0;
   for ( const double value : values )
   {
      greatest = std::max( greatest, std::abs( value ) );
   }
   return greatest;
}

// A loading that is zero except for rows [first,last)
std::vector<double> plateau( int rows, int first, int last )
{
   std::vector<double> conc( rows, 0.0 );
   std::fill( conc.begin() + first, conc.begin() + last, 1.0 );
   return conc;
}
using Method = US_TridiagStepper::Method;
using Simd   = US_TridiagStepper::Simd;

// Sizes around the least size for panels, with every remainder of rows modulo
//  8 (and so every length of the last panel), and some larger ones
const std::vector<int> panelSizes = { 40, 41, 42, 43, 44, 45, 46, 47, 63, 64, 65, 66, 100, 251, 602, 1001 };

// Constant off-diagonals and diagonal in A;  B is minus the identity
struct Uniform
{
      Uniform( int rows, double lower, double diag, double upper ) : ca( rows ), cb( rows )
      {
         for ( int jj = 0; jj < rows; jj++ )
         {
            ca.values[0][jj] = jj > 0 ? lower : 0.0;
            ca.values[1][jj] = diag;
            ca.values[2][jj] = jj < rows - 1 ? upper : 0.0;
            cb.values[1][jj] = -1.0;
         }
      }

      Bands ca;
      Bands cb;
};

std::vector<double> ramp( int rows )
{
   std::vector<double> conc( rows );
   for ( int jj = 0; jj < rows; jj++ )
   {
      conc[jj] = 1.0 + 0.3 * std::sin( 0.7 * jj );
   }
   return conc;
}

// One constant and one varying step on the same matrices, each against the
//  general solver
void expectSteps( const Uniform& mat, Method constant, Method varying )
{
   const int                 rows     = static_cast<int>( mat.ca.values[0].size() );
   const std::vector<double> loading  = ramp( rows );
   const std::vector<double> expected = plainStep( mat.ca, mat.cb, -1, loading );
   double                    greatest = 0.0;
   for ( const double value : expected )
   {
      greatest = std::max( greatest, std::abs( value ) );
   }

   US_TridiagStepper first( rows, -1 );
   first.set_conc( loading.data() );
   first.set_constant( mat.ca.rows_ptr.data(), mat.cb.rows_ptr.data() );
   EXPECT_TRUE( first.step() );
   EXPECT_EQ( first.last_method(), constant ) << "constant";
   EXPECT_LT( greatestDifference( expected, first.conc() ), 1.0e-12 * greatest ) << "constant";

   US_TridiagStepper second( rows, -1 );
   second.set_conc( loading.data() );
   second.set_varying( mat.ca.rows_ptr.data(), mat.cb.rows_ptr.data(), mat.ca.rows_ptr.data(), mat.cb.rows_ptr.data() );
   EXPECT_TRUE( second.step( 0.5 ) );
   EXPECT_EQ( second.last_method(), varying ) << "varying";
   EXPECT_LT( greatestDifference( expected, second.conc() ), 1.0e-12 * greatest ) << "varying";
}

// The concentrations of some constant and then some varying steps
std::vector<double> run( US_TridiagStepper& stepper, int rows, int offset, int& panelSteps )
{
   Bands ca1( rows ), cb1( rows ), ca2( rows ), cb2( rows );
   fill( ca1, cb1, offset, 0.4, 0.05 );
   fill( ca2, cb2, offset, 0.6, 0.1 );
   const std::vector<double> loading = plateau( rows, rows / 5, rows );
   std::vector<double>       result;
   const auto                record = [&]()
   {
      result.insert( result.end(), stepper.conc(), stepper.conc() + rows );
      panelSteps += stepper.last_method() == Method::Panels ? 1 : 0;
   };

   stepper.set_conc( loading.data() );
   stepper.set_constant( ca1.rows_ptr.data(), cb1.rows_ptr.data() );
   for ( int step = 0; step < 10; step++ )
   {
      EXPECT_TRUE( stepper.step() );
      record();
   }
   stepper.set_varying( ca1.rows_ptr.data(), cb1.rows_ptr.data(), ca2.rows_ptr.data(), cb2.rows_ptr.data() );
   for ( int step = 1; step <= 10; step++ )
   {
      EXPECT_TRUE( stepper.step( step * 0.1 ) );
      record();
   }
   return result;
}

bool sameBits( const std::vector<double>& a, const std::vector<double>& b )
{
   return a.size() == b.size() && std::memcmp( a.data(), b.data(), a.size() * sizeof( double ) ) == 0;
}

// Restores the backend selection
struct SimdMode
{
      explicit SimdMode( Simd mode ) : before( US_TridiagStepper::set_simd( mode ) )
      {
      }
      ~SimdMode()
      {
         US_TridiagStepper::set_simd( before );
      }
      Simd before;
};

// x of A x = rhs, by Gaussian elimination with partial pivoting in long double
std::vector<double> pivotingSolve( const Bands& ca, const std::vector<double>& rhs )
{
   const int                               rows = static_cast<int>( rhs.size() );
   std::vector<std::array<long double, 3>> mat( rows ); // Columns j, j+1, j+2 once row j leads
   std::vector<long double>                xx( rhs.begin(), rhs.end() );
   std::array<long double, 3>              lead = { ca.values[1][0], ca.values[2][0], 0.0L };
   for ( int jj = 0; jj < rows; jj++ )
   {
      if ( jj + 1 < rows )
      {
         std::array<long double, 3> next = { ca.values[0][jj + 1],
                                             ca.values[1][jj + 1],
                                             jj + 2 < rows ? ca.values[2][jj + 1] : 0.0 };
         if ( std::fabs( next[0] ) > std::fabs( lead[0] ) )
         {
            std::swap( lead, next );
            std::swap( xx[jj], xx[jj + 1] );
         }
         const long double factor = next[0] / lead[0];
         xx[jj + 1] -= factor * xx[jj];
         mat[jj] = lead;
         lead    = { next[1] - factor * lead[1], next[2] - factor * lead[2], 0.0L };
      }
      else
      {
         mat[jj] = lead;
      }
   }
   std::vector<double> result( rows );
   for ( int jj = rows - 1; jj >= 0; jj-- )
   {
      for ( int kk = 1; kk < 3 && jj + kk < rows; kk++ )
      {
         xx[jj] -= mat[jj][kk] * xx[jj + kk];
      }
      xx[jj] /= mat[jj][0];
      result[jj] = static_cast<double>( xx[jj] );
   }
   return result;
}

// One step of each mode with constant matrices;  B is minus the identity, so
//  the right hand side is the loading
void expectSolution( const Uniform&             mat,
                     const std::vector<double>& loading,
                     const std::vector<double>& expected,
                     const std::string&         what )
{
   const int rows     = static_cast<int>( loading.size() );
   double    greatest = 1.0;
   for ( const double value : expected )
   {
      greatest = std::max( greatest, std::abs( value ) );
   }

   std::vector<double> scalar[2];
   for ( const Simd mode : { Simd::Scalar, Simd::Auto } )
   {
      const SimdMode    use( mode );
      US_TridiagStepper constant( rows, -1 );
      US_TridiagStepper varying( rows, -1 );
      constant.set_conc( loading.data() );
      constant.set_constant( mat.ca.rows_ptr.data(), mat.cb.rows_ptr.data() );
      varying.set_conc( loading.data() );
      varying.set_varying( mat.ca.rows_ptr.data(), mat.cb.rows_ptr.data(), mat.ca.rows_ptr.data(), mat.cb.rows_ptr.data() );
      EXPECT_TRUE( constant.step() ) << what;
      EXPECT_TRUE( varying.step( 0.5 ) ) << what;
      EXPECT_LT( greatestDifference( expected, constant.conc() ), 1.0e-9 * greatest ) << "constant, " << what;
      EXPECT_LT( greatestDifference( expected, varying.conc() ), 1.0e-9 * greatest ) << "varying, " << what;

      const std::vector<double> result[2] = { { constant.conc(), constant.conc() + rows },
                                              { varying.conc(), varying.conc() + rows } };
      for ( int ii = 0; ii < 2; ii++ )
      {
         if ( mode == Simd::Scalar )
         {
            scalar[ii] = result[ii];
         }
         else
         {
            EXPECT_TRUE( sameBits( scalar[ii], result[ii] ) ) << "backends, " << what;
         }
      }
   }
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
               EXPECT_TRUE( stepper.step() );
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
         EXPECT_TRUE( stepper.step( ratio ) );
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
   EXPECT_TRUE( constant.step() );
   EXPECT_LT( greatestDifference( expected, constant.conc() ), 1.0e-13 );

   US_TridiagStepper varying( rows, -1 );
   varying.set_conc( loading.data() );
   varying.set_varying( ca.rows_ptr.data(), cb.rows_ptr.data(), ca.rows_ptr.data(), cb.rows_ptr.data() );
   EXPECT_TRUE( varying.step( 0.5 ) );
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
   EXPECT_TRUE( constant.step() );
   EXPECT_LT( greatestDifference( expected, constant.conc() ), 1.0e-13 );

   US_TridiagStepper varying( rows, -1 );
   varying.set_conc( loading.data() );
   varying.set_varying( ca.rows_ptr.data(), cb.rows_ptr.data(), ca.rows_ptr.data(), cb.rows_ptr.data() );
   EXPECT_TRUE( varying.step( 0.5 ) );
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
      EXPECT_TRUE( stepper.step() );
      ASSERT_NE( stepper.last_method(), Method::Panels );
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
      EXPECT_TRUE( stepper.step() );
      ASSERT_LT( greatestDifference( expected, stepper.conc() ), 1.0e-13 ) << "constant, step " << step;
      expected = plainStep( ca2, cb2, -1, expected );
      EXPECT_TRUE( stepper.step( 0.5 ) );
      ASSERT_LT( greatestDifference( expected, stepper.conc() ), 1.0e-13 ) << "varying, step " << step;
   }
}

TEST_F( TestUSTridiagStepper, PanelsMatchASolvePerStep )
{
   for ( const Simd mode : { Simd::Scalar, Simd::Auto } )
   {
      const SimdMode use( mode );
      for ( const int offset : { -2, -1, 0 } )
      {
         for ( const int rows : panelSizes )
         {
            Bands ca( rows ), cb( rows );
            fill( ca, cb, offset, 0.4, 0.05 );
            US_TridiagStepper   constant( rows, offset );
            US_TridiagStepper   varying( rows, offset );
            std::vector<double> expected = ramp( rows );
            constant.set_conc( expected.data() );
            constant.set_constant( ca.rows_ptr.data(), cb.rows_ptr.data() );
            varying.set_conc( expected.data() );
            varying.set_varying( ca.rows_ptr.data(), cb.rows_ptr.data(), ca.rows_ptr.data(), cb.rows_ptr.data() );

            for ( int step = 0; step < 20; step++ )
            {
               expected = plainStep( ca, cb, offset, expected );
               EXPECT_TRUE( constant.step() );
               EXPECT_TRUE( varying.step( 0.5 ) );
               ASSERT_EQ( constant.last_method(), Method::Panels ) << "rows " << rows;
               ASSERT_EQ( varying.last_method(), Method::Panels ) << "rows " << rows;
               ASSERT_LT( greatestDifference( expected, constant.conc() ), 1.0e-12 )
                  << "constant, offset " << offset << " rows " << rows << " step " << step;
               ASSERT_LT( greatestDifference( expected, varying.conc() ), 1.0e-12 )
                  << "varying, offset " << offset << " rows " << rows << " step " << step;
            }
         }
      }
   }
}

TEST_F( TestUSTridiagStepper, SmallSystemsAndNarrowBandsUseNoPanels )
{
   Uniform small( 39, 0.1, 1.0, 0.1 );
   expectSteps( small, Method::BothEnds, Method::BothEnds );

   const int                 rows = 251;
   Uniform                   mat( rows, 0.01, 1.0, 0.01 );
   const std::vector<double> loading = plateau( rows, 100, 110 );
   US_TridiagStepper         stepper( rows, -1 );
   stepper.set_conc( loading.data() );
   stepper.set_constant( mat.ca.rows_ptr.data(), mat.cb.rows_ptr.data() );
   EXPECT_TRUE( stepper.step() ); // All rows may have values after set_conc()
   EXPECT_EQ( stepper.last_method(), Method::Panels );
   EXPECT_TRUE( stepper.step() );
   EXPECT_EQ( stepper.last_method(), Method::BothEnds );
}

TEST_F( TestUSTridiagStepper, AllBackendsGiveTheSameBits )
{
#if defined( __aarch64__ ) || defined( _M_ARM64 )
   const Simd native = Simd::Neon;
#elif defined( __GNUC__ ) && defined( __x86_64__ )
   const Simd native = __builtin_cpu_supports( "avx" ) ? Simd::Avx : Simd::Scalar;
#else
   const Simd native = US_TridiagStepper::active_simd();
#endif
   ASSERT_EQ( US_TridiagStepper::active_simd(), native );

   for ( const int offset : { -2, -1, 0 } )
   {
      for ( const int rows : panelSizes )
      {
         std::vector<double> scalar;
         int                 panelSteps = 0;
         {
            const SimdMode    use( Simd::Scalar );
            US_TridiagStepper stepper( rows, offset );
            ASSERT_EQ( US_TridiagStepper::active_simd(), Simd::Scalar );
            scalar = run( stepper, rows, offset, panelSteps );
         }
         ASSERT_GE( panelSteps, 11 ) << "rows " << rows;
         for ( const Simd mode : { Simd::Auto, Simd::Avx, Simd::Neon } )
         {
            const SimdMode    use( mode );
            US_TridiagStepper stepper( rows, offset );
            int               steps = 0;
            EXPECT_EQ( US_TridiagStepper::active_simd(), mode == Simd::Auto || mode == native ? native : Simd::Scalar );
            EXPECT_TRUE( sameBits( scalar, run( stepper, rows, offset, steps ) ) )
               << "backend " << static_cast<int>( mode ) << " offset " << offset << " rows " << rows;
            EXPECT_EQ( steps, panelSteps ) << "backend " << static_cast<int>( mode );
         }
      }
   }
   if ( native == Simd::Scalar )
   {
      GTEST_SKIP() << "This CPU has the scalar backend only";
   }
}

// Infinite and NaN values must not turn into a solution of zeros, with panels
//  or without
TEST_F( TestUSTridiagStepper, ValuesThatAreNotFiniteStayVisible )
{
   for ( const int rows : { 30, 251 } )
   {
      for ( const double off : { 0.1, -0.1 } ) // With -0.1, infinite values do not cancel to NaN
      {
         for ( const double bad : { std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN() } )
         {
            Uniform mat( rows, off, 1.0, off );
            for ( int jj = 1; jj < rows - 1; jj++ )
            {
               mat.cb.values[0][jj] = -0.1;
               mat.cb.values[2][jj] = -0.1;
            }
            std::vector<double> loading = plateau( rows, 0, rows );
            loading[rows / 3]           = bad;
            US_TridiagStepper stepper( rows, -1 );
            stepper.set_conc( loading.data() );
            stepper.set_constant( mat.ca.rows_ptr.data(), mat.cb.rows_ptr.data() );
            for ( int step = 0; step < 3; step++ )
            {
               EXPECT_TRUE( stepper.step() );
               const double* conc = stepper.conc();
               EXPECT_FALSE( std::isfinite( conc[rows / 3] ) )
                  << "rows " << rows << " off " << off << " value " << bad << " step " << step;
               EXPECT_EQ( std::count( conc, conc + rows, 0.0 ), 0 )
                  << "rows " << rows << " off " << off << " value " << bad << " step " << step;
            }
         }
      }
   }
}

// Weak coupling:  the factors of a panel fall below the smallest normal number
TEST_F( TestUSTridiagStepper, PanelsMatchWithNegligibleFactors )
{
   for ( const double off : { 1.0e-2, 1.0e-6, 1.0e-40 } )
   {
      expectSteps( Uniform( 1001, off, 1.0, -off ), Method::Panels, Method::Panels );
   }
}

// A panel's first pivot is the diagonal element alone, without the rows before
//  the panel.  Off-diagonals of opposite signs keep the other pivots positive.
TEST_F( TestUSTridiagStepper, PanelsFallBackOnAPivotInsideAPanel )
{
   const int rows   = 251;
   const int length = ( rows - 7 ) / 8;
   for ( const double pivot : { 0.0, -0.05 } )
   {
      for ( const int panel : { 1, 4, 7 } )
      {
         Uniform mat( rows, 0.5, 2.0, -0.5 );
         mat.ca.values[1][panel * ( length + 1 )] = pivot;
         // A zero diagonal element has nothing to subtract from without loss
         const Method method                      = ( pivot == 0.0 ) ? Method::Pivoting : Method::BothEnds;
         expectSteps( mat, method, method );
      }
   }
}

// A negative pivot at a separator row, and in the rows left over at the end of
//  the last panel.  The elimination from both ends does not accept it either.
TEST_F( TestUSTridiagStepper, PanelsFallBackOnANegativePivot )
{
   const int rows = 46; // Panels of 4 rows, 7 left over
   for ( const int row : { 4, 24, 41 } )
   {
      Uniform mat( rows, 0.1, 1.0, 0.1 );
      mat.ca.values[1][row] = -1.0;
      expectSteps( mat, Method::DownOnly, Method::DownOnly );
   }
}

// Every panel pivot and every pivot that the elimination from both ends uses
//  is positive here, but the one of the fifth separator is -0.12.  Constant
//  matrices are solved from the first row down.
TEST_F( TestUSTridiagStepper, PanelsFallBackOnAReducedPivot )
{
   const int    rows     = 40; // Panels of 4 rows, separators at 4, 9, 14, 19, 24, 29, 34
   const int    sep      = 24;
   const double upper[6] = { 0.9, 0.5, -10.0, 11.0, 1.0, 0.0 };
   Uniform      mat( rows, 0.0, 1.0, 0.0 );
   for ( int kk = 0; kk < 6; kk++ )
   {
      mat.ca.values[2][sep + kk] = upper[kk];
      mat.ca.values[0][sep + kk] = ( kk > 0 ) ? 1.0 : 0.0;
   }
   mat.ca.values[1][sep + 3] = 12.0;
   mat.ca.values[1][sep + 4] = 2.0;
   expectSteps( mat, Method::DownOnly, Method::BothEnds );
}

// Factors that grow by about 2.7 per row over 20 rows of one panel.  All
//  pivots are positive, and the growth is small enough for the window.
TEST_F( TestUSTridiagStepper, PanelsFallBackWhenFactorsGrow )
{
   const int rows = 251;
   for ( const bool upper : { true, false } )
   {
      Uniform mat( rows, 0.01, 1.0, 0.01 );
      for ( int jj = 40; jj < 60; jj++ )
      {
         mat.ca.values[0][jj] = upper ? 0.1 : 2.0;
         mat.ca.values[2][jj] = upper ? 2.0 : 0.1;
      }
      expectSteps( mat, Method::BothEnds, Method::BothEnds );
   }
}

// Matrices whose elimination factors grow by about 1.3 per row in a stretch
//  of rows [first,last)
Uniform growing( int first, int last, double upper )
{
   Uniform mat( 251, 0.01, 1.0, 0.01 );
   for ( int jj = first; jj < last; jj++ )
   {
      mat.ca.values[0][jj] = 0.1;
      mat.ca.values[2][jj] = upper;
   }
   return mat;
}

// Little enough growth within each panel of 30 rows, but not in the system of
//  the separator rows
TEST_F( TestUSTridiagStepper, PanelsFallBackWhenSeparatorFactorsGrow )
{
   expectSteps( growing( 40, 130, 1.1 ), Method::BothEnds, Method::BothEnds );
}

// Growth of 5e10 in all, which every panel guard accepts.  It is too much for
//  dropping small values, which the panels of a constant A do.
TEST_F( TestUSTridiagStepper, NoConstantPanelsWithoutTheWindow )
{
   expectSteps( growing( 33, 121, 1.15 ), Method::BothEnds, Method::Panels );
}

// A step that cannot use the panels may follow one that could
TEST_F( TestUSTridiagStepper, VaryingStepsChooseTheMethodEachStep )
{
   const int rows = 251;
   Uniform   good( rows, 0.5, 2.0, -0.5 );
   Uniform   bad( rows, 0.5, 2.0, -0.5 );
   bad.ca.values[1][4 * 31] = -0.3; // At ratio 0.9 below 0:  the first pivot of panel 4

   US_TridiagStepper   stepper( rows, -1 );
   std::vector<double> expected = ramp( rows );
   stepper.set_conc( expected.data() );
   stepper.set_varying( good.ca.rows_ptr.data(), good.cb.rows_ptr.data(), bad.ca.rows_ptr.data(), bad.cb.rows_ptr.data() );
   for ( const double ratio : { 0.2, 0.9, 0.3 } )
   {
      Uniform mat( rows, 0.5, 2.0, -0.5 );
      mat.ca.values[1][4 * 31] = 2.0 + ratio * ( -0.3 - 2.0 );
      expected                 = plainStep( mat.ca, mat.cb, -1, expected );
      EXPECT_TRUE( stepper.step( ratio ) );
      EXPECT_EQ( stepper.last_method(), ratio < 0.5 ? Method::Panels : Method::BothEnds ) << "ratio " << ratio;
      ASSERT_LT( greatestDifference( expected, stepper.conc() ), 1.0e-12 ) << "ratio " << ratio;
   }
}

// A diagonal element that gets small as the ratio grows:  the panels then test
//  what each row subtracts, and refuse the step when that is too much
TEST_F( TestUSTridiagStepper, VaryingPanelsTestSmallDiagonals )
{
   const int rows = 251;
   const int at   = 4 * 31 + 5;
   Uniform   good( rows, 0.5, 2.0, -0.5 );
   Uniform   small( rows, 0.5, 2.0, -0.5 );
   small.ca.values[1][at] = 1.0e-8;

   US_TridiagStepper   stepper( rows, -1 );
   std::vector<double> loading = ramp( rows );
   stepper.set_varying( good.ca.rows_ptr.data(), good.cb.rows_ptr.data(), small.ca.rows_ptr.data(), small.cb.rows_ptr.data() );
   for ( const double ratio : { 0.2, 0.9999, 0.3, 1.0, 0.2 } )
   {
      Uniform mat( rows, 0.5, 2.0, -0.5 );
      mat.ca.values[1][at]               = 2.0 + ratio * ( 1.0e-8 - 2.0 );
      const std::vector<double> expected = pivotingSolve( mat.ca, loading );
      stepper.set_conc( loading.data() );
      EXPECT_TRUE( stepper.step( ratio ) );
      EXPECT_EQ( stepper.last_method(), ratio < 1.0 ? Method::Panels : Method::Pivoting ) << "ratio " << ratio;
      ASSERT_LT( greatestDifference( expected, stepper.conc() ), 1.0e-11 * greatestValue( expected ) ) << "ratio " << ratio;
   }
}

// An object that is used again gives the bits of a new one
TEST_F( TestUSTridiagStepper, ResetGivesTheResultsOfANewObject )
{
   US_TridiagStepper used( 3, -1 );
   for ( const int rows : { 1001, 40, 251, 5, 602, 3, 39, 64, 1001 } )
   {
      for ( const int offset : { -2, 0, -1 } )
      {
         int                       panelSteps = 0;
         US_TridiagStepper         fresh( rows, offset );
         const std::vector<double> expected = run( fresh, rows, offset, panelSteps );

         used.reset( rows, offset );
         EXPECT_EQ( used.last_method(), Method::None );
         EXPECT_TRUE( std::all_of( used.conc(), used.conc() + rows, []( double v ) { return v == 0.0; } ) );
         EXPECT_TRUE( sameBits( expected, run( used, rows, offset, panelSteps ) ) ) << "rows " << rows << " offset " << offset;
      }
   }
}

// A tiny last diagonal element is a usable pivot, but elimination from the last
//  row then loses the diagonal of the row above
TEST_F( TestUSTridiagStepper, ATinyLastDiagonalKeepsTheAccuracy )
{
   Uniform mat( 3, 0.0, 2.0, 1.0 );
   mat.ca.values[0] = { 0.0, 1.0, -1.0 };
   mat.ca.values[1] = { 2.0, 2.0, 1.0e-20 };

   const std::vector<double> loading = { 3.0, 4.0, -1.0 };
   const std::vector<double> ones( 3, 1.0 );
   expectSolution( mat, loading, ones, "last diagonal 1e-20" );
   expectSteps( mat, Method::Pivoting, Method::Pivoting );
}

// The pivot of the second row is zero from either end.  Nothing of a solve
//  before reset() may show.
TEST_F( TestUSTridiagStepper, AZeroPivotAfterResetDoesNotKeepEarlierValues )
{
   Uniform                   mat( 3, 1.0, 1.0, 1.0 );

   const std::vector<double> loading = { 2.0, 3.0, 2.0 };
   const std::vector<double> ones( 3, 1.0 );

   Uniform                   identity( 5, 0.0, 1.0, 0.0 );
   const std::vector<double> earlier = { 1.0, 7.0, 1.0, 1.0, 1.0 };

   for ( const bool reused : { false, true } )
   {
      for ( const bool varying : { false, true } )
      {
         US_TridiagStepper stepper( 5, -1 );
         if ( reused )
         {
            stepper.set_conc( earlier.data() );
            if ( varying )
            {
               stepper.set_varying( identity.ca.rows_ptr.data(),
                                    identity.cb.rows_ptr.data(),
                                    identity.ca.rows_ptr.data(),
                                    identity.cb.rows_ptr.data() );
               EXPECT_TRUE( stepper.step( 0.5 ) );
            }
            else
            {
               stepper.set_constant( identity.ca.rows_ptr.data(), identity.cb.rows_ptr.data() );
               EXPECT_TRUE( stepper.step() );
            }
         }
         stepper.reset( 3, -1 );
         stepper.set_conc( loading.data() );
         if ( varying )
         {
            stepper.set_varying( mat.ca.rows_ptr.data(), mat.cb.rows_ptr.data(), mat.ca.rows_ptr.data(), mat.cb.rows_ptr.data() );
            EXPECT_TRUE( stepper.step( 0.5 ) );
         }
         else
         {
            stepper.set_constant( mat.ca.rows_ptr.data(), mat.cb.rows_ptr.data() );
            EXPECT_TRUE( stepper.step() );
         }
         EXPECT_LT( greatestDifference( ones, stepper.conc() ), 1.0e-14 ) << "reused " << reused << " varying " << varying;
         EXPECT_EQ( stepper.last_method(), Method::Pivoting ) << "reused " << reused << " varying " << varying;
      }
   }
}

// Zero and small diagonal elements at the ends, next to the middle, at the
//  start, inside and at the end of a panel, at separators and in the rows left
//  over after the last panel
TEST_F( TestUSTridiagStepper, SmallDiagonalsAnywhereMatchAPivotingSolve )
{
   const double offs[][2] = { { 0.3, 0.3 }, { 0.5, -0.5 }, { -0.4, -0.4 }, { 1.0, 1.0e-30 }, { 1.0e-30, 1.0 }, { 3.0, -2.0 } };
   for ( const int rows : { 3, 4, 5, 39, 40, 41, 46, 47, 100, 251 } )
   {
      const int     length = ( rows >= 40 ) ? ( rows - 7 ) / 8 : 1;
      std::set<int> places;
      for ( const int at : { 0,
                             1,
                             rows / 2 - 1,
                             rows / 2,
                             rows / 2 + 1,
                             rows - 2,
                             rows - 1,
                             length - 1,
                             length,
                             length + 1,
                             length + 2,
                             4 * ( length + 1 ) + 1,
                             7 * ( length + 1 ) - 1,
                             7 * ( length + 1 ),
                             8 * length + 7 } )
      {
         if ( at >= 0 && at < rows )
         {
            places.insert( at );
         }
      }
      const std::vector<double> loading = ramp( rows );
      for ( const auto& off : offs )
      {
         for ( const int at : places )
         {
            for ( const double small : { 0.0, 1.0e-20, 1.0e-12, 1.0e-8, 1.0e-6, 1.0e-4, 1.0e-2 } )
            {
               Uniform mat( rows, off[0], 2.0, off[1] );
               mat.ca.values[1][at]               = small;
               const std::vector<double> expected = pivotingSolve( mat.ca, loading );
               // Some of these are (nearly) singular:  there is no solution to compare with
               double                    greatest = 0.0;
               for ( const double value : expected )
               {
                  greatest = std::isfinite( value ) ? std::max( greatest, std::abs( value ) ) : 1.0e300;
               }
               if ( greatest > 1.0e3 )
               {
                  continue;
               }
               std::ostringstream what;
               what << "rows " << rows << " at " << at << " diagonal " << small << " off " << off[0] << " " << off[1];
               expectSolution( mat, loading, expected, what.str() );
               if ( HasFailure() )
               {
                  return;
               }
            }
         }
      }
   }
}

// A row of zeros:  no pivoting helps, so the concentrations stay
TEST_F( TestUSTridiagStepper, ASingularMatrixKeepsTheConcentrations )
{
   for ( const int rows : { 3, 251 } )
   {
      for ( const int at : { 0, 1, rows - 1 } )
      {
         Uniform mat( rows, 0.1, 1.0, 0.1 );
         for ( int dd = 0; dd < 3; dd++ )
         {
            mat.ca.values[dd][at] = 0.0;
         }
         const std::vector<double> loading = ramp( rows );

         US_TridiagStepper         constant( rows, -1 );
         constant.set_conc( loading.data() );
         constant.set_constant( mat.ca.rows_ptr.data(), mat.cb.rows_ptr.data() );
         EXPECT_FALSE( constant.step() );
         EXPECT_EQ( greatestDifference( loading, constant.conc() ), 0.0 ) << "rows " << rows << " at " << at;

         US_TridiagStepper varying( rows, -1 );
         varying.set_conc( loading.data() );
         varying.set_varying( mat.ca.rows_ptr.data(), mat.cb.rows_ptr.data(), mat.ca.rows_ptr.data(), mat.cb.rows_ptr.data() );
         EXPECT_FALSE( varying.step( 0.5 ) );
         EXPECT_EQ( greatestDifference( loading, varying.conc() ), 0.0 ) << "rows " << rows << " at " << at;
      }
   }
}

// The matrix kept for pivoting serves every constant step, also between
//  varying steps
TEST_F( TestUSTridiagStepper, PivotingStepsRepeatAndAlternate )
{
   const int rows = 100;
   Uniform   bad( rows, 0.3, 2.0, 0.3 );
   bad.ca.values[1][rows - 1] = 1.0e-20;
   Uniform             good( rows, 0.1, 1.0, 0.1 );

   US_TridiagStepper   stepper( rows, -1 );
   std::vector<double> expected = ramp( rows );
   stepper.set_conc( expected.data() );
   stepper.set_constant( bad.ca.rows_ptr.data(), bad.cb.rows_ptr.data() );
   stepper.set_varying( good.ca.rows_ptr.data(), good.cb.rows_ptr.data(), good.ca.rows_ptr.data(), good.cb.rows_ptr.data() );
   for ( int step = 0; step < 5; step++ )
   {
      expected = pivotingSolve( bad.ca, expected );
      EXPECT_TRUE( stepper.step() );
      EXPECT_EQ( stepper.last_method(), Method::Pivoting );
      ASSERT_LT( greatestDifference( expected, stepper.conc() ), 1.0e-12 * greatestValue( expected ) ) << "constant, step " << step;
      expected = pivotingSolve( good.ca, expected );
      EXPECT_TRUE( stepper.step( 0.5 ) );
      ASSERT_LT( greatestDifference( expected, stepper.conc() ), 1.0e-12 * greatestValue( expected ) ) << "varying, step " << step;
   }
}
