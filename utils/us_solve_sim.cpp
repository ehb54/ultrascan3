//! \file us_solve_sim.cpp
// Floating-point policy:  the same sums on every CPU.  First, as GCC does not
//  apply it to member templates that a header declared before it.
// clang-format off
#include "us_calc_fp.h"
#include "us_solve_sim.h"
// clang-format on
#include "us_constants.h"
#include "us_debug_text.h"
#include "us_math2.h"
#include "us_memory.h"
#include "us_nnls.h"
#include "us_settings.h"
#include "us_util.h"
#include <cmath>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>
//#include "us_gui_settings.h"

// Define level-conditioned debug print that includes thread/processor
#ifdef DbgLv
#undef DbgLv
//!< special definition of DbgLv(a) for threads
#define DbgLv(a) if(dbg_level>=a)qDebug()<<"SS-w:"<<thrnrank<<":"
#endif


double zerothr = 0.020;    //!< zero threshold OD value
double linethr = 0.050;    //!< linear threshold OD value
double maxod   = 1.50;     //!< maximum OD value
double mfactor = 3.00;     //!< peak multiplier value
double mfactex = 1.00;     //!< peak multiplier - experiment
double minnzsc = 0.005;    //!< minimum non-zero scale factor

// Create a Solve-Simulation object
US_SolveSim::US_SolveSim( QList< DataSet* >& data_sets, int thrnrank,
   bool signal_wanted ) : QObject(), data_sets( data_sets ),
   thrnrank( thrnrank ), signal_wanted( signal_wanted )
{
   dbg_level    = 0;         // Default: no debug prints
   dbg_timing   = false;     // Default: no debug timing prints
   simcache     = nullptr;   // Default: no simulation cache
   simfloat     = US_SimCache::float_sims(); // Debug text "SimFloat=on"
   nnlsfloat    = float_nnls();              // Debug text "SimFloatNNLS=on"
   banddthr     = false;     // Default: no bandform data_threshold

   // If band-forming, possibly read in threshold control values
   if ( data_sets[ 0 ]->simparams.band_forming )
   {
      QString bfcname = US_Settings::appBaseDir() + "/etc/bandform.config";
      QFile   bfcfile( bfcname );
      if ( bfcfile.open( QIODevice::ReadOnly ) )
      {
         QTextStream tsi( &bfcfile );
         // Read in, in order: zero-thresh, linear-thresh, max-od, min-nz-scale
         while ( ! tsi.atEnd() )
         {
            QString fline  = tsi.readLine();
            int     cmx    = fline.indexOf( "#" ) - 1;
            double  val    = cmx > 0
                             ? fline.left( cmx ).simplified().toDouble() : 0.0;
            if ( cmx <= 0 )
               continue;
            else if ( fline.contains( "zero threshold" ) )
               zerothr  = val;
            else if ( fline.contains( "linear threshold" ) )
               linethr  = val;
            else if ( fline.contains( "maximum OD" ) )
               maxod    = val;
            else if ( fline.contains( "minimum non-zero" ) )
               minnzsc  = val;
            else if ( fline.contains( "sim multiply factor" ) )
               mfactor  = val;
            else if ( fline.contains( "exp multiply factor" ) )
               mfactex  = val;
         }
         bfcfile.close();

         banddthr    = true;
      }

if(thrnrank==1) DbgLv(1) << "CR:zthr lthr mxod mnzc mfac mfex bthr"
 << zerothr << linethr << maxod << minnzsc
 << mfactor << mfactex << banddthr;
   }
}

std::unique_ptr<US_SolveSim::WorkMemory::Work> US_SolveSim::WorkMemory::take()
{
   QMutexLocker locker( &mutex );

   if ( idle.empty() )
   {
      return std::make_unique<Work>();
   }

   std::unique_ptr<Work> work = std::move( idle.back() );
   idle.pop_back();
   return work;
}

void US_SolveSim::WorkMemory::give( std::unique_ptr<Work> work )
{
   QMutexLocker locker( &mutex );
   idle.push_back( std::move( work ) );
}

namespace
{
// Work memory for one calc_residuals:  of the fit, or its own without one
class WorkLease
{
   public:
      explicit WorkLease( US_SolveSim::WorkMemory* share ) :
          work( ( share != nullptr ) ? share->take() : std::make_unique<US_SolveSim::WorkMemory::Work>() ),
          share( share )
      {
      }

      ~WorkLease()
      {
         end();
      }

      WorkLease( const WorkLease& )            = delete;
      WorkLease& operator=( const WorkLease& ) = delete;

      // Give the memory back to the fit, or free it
      void       end()
      {
         if ( share != nullptr && work != nullptr )
         {
            share->give( std::move( work ) );
         }

         work.reset();
      }

      // Flag that the memory is kept for the next task
      bool is_kept() const
      {
         return share != nullptr;
      }

      // Settings of a solve with this memory
      US_Nnls::Options options() const
      {
         US_Nnls::Options opts;
         opts.workspace = is_kept() ? &work->nnls : nullptr;
         return opts;
      }

      std::unique_ptr<US_SolveSim::WorkMemory::Work> work;

   private:
      US_SolveSim::WorkMemory* share;
};

QVector<double>& fit_matrix( US_SolveSim::WorkMemory::Work& work, double )
{
   return work.a;
}

QVector<float>& fit_matrix( US_SolveSim::WorkMemory::Work& work, float )
{
   return work.a_float;
}

// Make room for a fit matrix.  Memory kept from an earlier task is used as it
//  is.  New memory to be kept has room for some columns more, as a refinement
//  iteration adds the solutes found so far to each subgrid.
template <class T> void size_fit_matrix( QVector<T>& matrix, int narows, int ncolumns, bool is_kept )
{
   constexpr qint64 MORE_COLUMNS = 32;
   const qint64     nvalues      = (qint64) narows * ncolumns;

   if ( matrix.capacity() < nvalues )
   {
      const qint64 room = (qint64) narows * ( ncolumns + ( is_kept ? MORE_COLUMNS : 0 ) );
      matrix            = QVector<T>(); // Free the old one first
      matrix.reserve( ( room <= std::numeric_limits<int>::max() ) ? room : nvalues );
   }

   if ( matrix.size() < nvalues )
   {
      matrix.resize( nvalues );
   }
}
} // namespace

// Create a Simulation object
US_SolveSim::Simulation::Simulation()
{
   variance      = 0.0;
   xnormsq       = 0.0;
   alpha         = 0.0;
   maxrss        = 0;
   variances.clear();
   ti_noise .clear();
   ri_noise .clear();
   solutes  .clear();
   zsolutes .clear();
   dbg_level     = 0;
   dbg_timing    = false;
   noisflag      = 0;
}

// Sum of term( ii ) for ii in [0, count), added in four lanes and then the
//  rest:  a fixed order of the additions, which the compiler can vectorise
//  without reordering them.  A term may also write element ii of an array.
template <class Term> static inline double sum_in_lanes( const int count, const Term& term )
{
   double lane[4] = { 0.0, 0.0, 0.0, 0.0 };
   int    ii      = 0;

   for ( ; ii + 4 <= count; ii += 4 )
   {
      for ( int kk = 0; kk < 4; kk++ )
      {
         lane[kk] += term( ii + kk );
      }
   }

   double sum = ( lane[0] + lane[1] ) + ( lane[2] + lane[3] );

   for ( ; ii < count; ii++ )
   {
      sum += term( ii );
   }

   return sum;
}

// Fill an A column (from index ka on) with a simulation.  Where pb is given
//  (OD limit substitutions in B), a point whose B value (from index bx on)
//  is a substituted zero gets zero in A, and bx is advanced too.  The squares
//  of the values go to norm_a.  The readings of a scan are doubles or (float
//  form) floats, which convert exactly;  A and B hold doubles or (float NNLS)
//  floats.
template <class T, class TA>
static void fill_a_scan( const T* sv, const TA* pb, int& bx, TA* pa, int& ka, const int npoints, double& norm_a )
{
   if ( pb == nullptr )
   { // No substitutions:  the plain copy (the hot path)
      TA* dst = pa + ka;
      norm_a += sum_in_lanes( npoints,
                              [&]( const int rr )
                              {
                                 const double sval = sv[rr];
                                 dst[rr]           = (TA) sval;
                                 return sval * sval;
                              } );
      ka += npoints;
      return;
   }

   for ( int rr = 0; rr < npoints; rr++ )
   {
      if ( pb[bx++] == 0.0 )
      {
         pa[ka++] = TA( 0 );
         continue;
      }

      const double sval = sv[rr];
      pa[ka++]          = (TA) sval;
      norm_a += sq( sval );
   }
}

template <class X> struct NoDeduce
{
      using type = X;
};

template <class TA>
static void fill_a_column( const US_SimCache::Sim&            sim,
                           const typename NoDeduce<TA>::type* pb, // (TA from nnls_a)
                           int&                               bx,
                           QVector<TA>&                       nnls_a,
                           int&                               ka,
                           const int                          nscans,
                           const int                          npoints,
                           double&                            norm_a )
{
   TA* pa = nnls_a.data();

   for ( int ss = 0; ss < nscans; ss++ )
   {
      if ( sim.is_float() )
      {
         fill_a_scan( sim.fscan( ss ), pb, bx, pa, ka, npoints, norm_a );
      }
      else
      {
         fill_a_scan( sim.dscan( ss ), pb, bx, pa, ka, npoints, norm_a );
      }
   }
}

// Append the Tikhonov rows of one A column: ksolutes values, the alpha
//  diagonal element at row colx.  The column length is ksolutes (the solutes
//  count before any norm cut), as the rebuild after norm cuts assumes.
template <class TA>
static void append_tikhonov_rows( QVector<TA>& nnls_a, int& ka, const int colx, const int ksolutes, const double alphad )
{
   for ( int aa = 0; aa < ksolutes; aa++ )
   {
      nnls_a[ka++] = (TA) ( ( aa == colx ) ? alphad : 0.0 );
   }
}

// The A or B values as doubles (shared if they are)
static QVector<double> as_doubles( const QVector<double>& vals )
{
   return vals;
}

static QVector<double> as_doubles( const QVector<float>& vals )
{
   QVector<double> dvals( vals.size() );

   for ( int ii = 0; ii < vals.size(); ii++ )
   {
      dvals[ii] = vals[ii];
   }

   return dvals;
}

static void move_or_convert_doubles( QVector<double>& dst, QVector<double>& src )
{
   dst = std::move( src );
}

static void move_or_convert_doubles( QVector<double>& dst, QVector<float>& src )
{
   dst = as_doubles( src );
}

// Flag from debug text that the NNLS of calc_residuals is in float precision
bool US_SolveSim::float_nnls()
{
   const QStringList dbgtxt = US_Settings::debug_text();

   for ( const QString& dtext : dbgtxt )
   {
      QString name  = dtext.section( "=", 0, 0 ).trimmed();
      QString value = dtext.section( "=", 1, 1 ).trimmed();

      if ( name.compare( "SimFloatNNLS", Qt::CaseInsensitive ) == 0 )
      {
         return QStringList( { "on", "1", "true", "yes" } ).contains( value, Qt::CaseInsensitive );
      }
   }

   return false;
}

// Parse raw-signal and noise-cancellable solute cutoffs from debug_text.
// Entries are processed in effective debug_text order (highest-precedence
// layer first); the first valid rmsCutoff or normCutoff decides the raw-signal
// cutoff, and the first valid noiseCancelCutoff decides the noise cutoff.
US_SolveSim::Cutoffs US_SolveSim::read_cutoffs( const QStringList& debug_text )
{
   Cutoffs cutoffs;
   bool    raw_decided    = false;
   bool    cancel_decided = false;

   auto    is_off = []( const QString& val )
   {
      return val.compare( "off", Qt::CaseInsensitive ) == 0 || val.compare( "false", Qt::CaseInsensitive ) == 0 ||
             val.compare( "no", Qt::CaseInsensitive ) == 0;
   };

   for ( const QString& dtext : debug_text )
   {
      bool          removed = false;
      QString       value;
      const QString key = US_DebugText::entry_key( dtext, &removed, &value );

      if ( removed || key.isEmpty() )
      {
         continue;
      }

      if ( !raw_decided && key.compare( "rmsCutoff", Qt::CaseInsensitive ) == 0 )
      {
         if ( is_off( value ) )
         {
            cutoffs.use_legacy_norm = false;
            cutoffs.rms_cut         = 0.0;
            raw_decided             = true;
         }
         else
         {
            bool         ok  = false;
            const double val = value.toDouble( &ok );

            if ( ok && std::isfinite( val ) && val >= 0.0 )
            {
               cutoffs.use_legacy_norm = false;
               cutoffs.rms_cut         = val;
               raw_decided             = true;
            }
         }
      }
      else if ( !raw_decided && key.compare( "normCutoff", Qt::CaseInsensitive ) == 0 )
      {
         bool         ok  = false;
         const double val = value.toDouble( &ok );

         if ( ok && std::isfinite( val ) && val >= 0.0 )
         {
            cutoffs.use_legacy_norm = true;
            cutoffs.norm_cut        = val;
            raw_decided             = true;
         }
      }
      else if ( !cancel_decided && key.compare( "noiseCancelCutoff", Qt::CaseInsensitive ) == 0 )
      {
         if ( is_off( value ) )
         {
            cutoffs.noise_cancel_cut = 100.0;
            cancel_decided           = true;
         }
         else
         {
            bool         ok  = false;
            const double val = value.toDouble( &ok );

            if ( ok && std::isfinite( val ) && val > 0.0 )
            {
               cutoffs.noise_cancel_cut = ( val >= 100.0 ) ? 100.0 : val;
               cancel_decided           = true;
            }
         }
      }

      if ( raw_decided && cancel_decided )
      {
         break;
      }
   }

   return cutoffs;
}

// Remove the noise means from the data rows of one data set of a vector (B
//  or an A column):  the per-scan means (RI), the per-radius means of what is
//  then left (TI), or both.  The removed means go to v_tilde and v_bar;  the
//  return value is the sum of squares of the result.  The values are doubles
//  or (float NNLS) floats;  means and differences are double, and each value
//  is rounded once.
template <class T>
static double remove_noise_means( T*         vals,
                                  const int  nscans,
                                  const int  npoints,
                                  const bool calc_ti,
                                  const bool calc_ri,
                                  double*    v_tilde,
                                  double*    v_bar )
{
   if ( calc_ri )
   { // Per-scan means:  average over radius at each time
      const double avgscale = 1.0 / (double) npoints;

      for ( int ss = 0; ss < nscans; ss++ )
      {
         const T* svals = vals + static_cast<size_t>( ss ) * npoints;
         v_tilde[ss]    = sum_in_lanes( npoints, [&]( const int rr ) { return (double) svals[rr]; } ) * avgscale;
      }
   }

   if ( calc_ti )
   { // Per-radius means:  average over time at each radius
      const double avgscale = 1.0 / (double) nscans;

      for ( int rr = 0; rr < npoints; rr++ )
      {
         v_bar[rr] = 0.0;
      }

      for ( int ss = 0; ss < nscans; ss++ )
      {
         const T*     svals = vals + static_cast<size_t>( ss ) * npoints;
         const double smean = calc_ri ? v_tilde[ss] : 0.0;

         for ( int rr = 0; rr < npoints; rr++ )
         {
            v_bar[rr] += ( (double) svals[rr] - smean );
         }
      }

      for ( int rr = 0; rr < npoints; rr++ )
      {
         v_bar[rr] *= avgscale;
      }
   }

   double norm2 = 0.0;

   for ( int ss = 0; ss < nscans; ss++ )
   {
      T*           svals = vals + static_cast<size_t>( ss ) * npoints;
      const double smean = calc_ri ? v_tilde[ss] : 0.0;

      if ( calc_ti )
      {
         norm2 += sum_in_lanes( npoints,
                                [&]( const int rr )
                                {
                                   const double dval = ( (double) svals[rr] - smean ) - v_bar[rr];
                                   svals[rr]         = (T) dval;
                                   return dval * dval;
                                } );
      }
      else
      {
         norm2 += sum_in_lanes( npoints,
                                [&]( const int rr )
                                {
                                   const double dval = (double) svals[rr] - smean;
                                   svals[rr]         = (T) dval;
                                   return dval * dval;
                                } );
      }
   }

   return norm2;
}

// The noise means of a solve:  those removed from B and, column by column,
//  from A.  A vector holds the data rows of each data set in turn;  any
//  Tikhonov rows below them are noise-free and are left as they are.
struct NoiseMeans
{
      NoiseMeans( const int noisflag, const QVector<int>& nscans, const QVector<int>& npoints, const int ncolumns ) :
          calc_ti( ( noisflag & 1 ) != 0 ),
          calc_ri( ( noisflag & 2 ) != 0 ),
          nscans( nscans ),
          npoints( npoints )
      {
         for ( int ee = 0; ee < nscans.size(); ee++ )
         {
            ntinois += npoints[ee];
            nrinois += nscans[ee];
         }

         a_tilde.fill( 0.0, nrinois );
         a_bar.fill( 0.0, ntinois );
         L_tildes.fill( 0.0, static_cast<qsizetype>( ncolumns ) * nrinois );
         L_bars.fill( 0.0, static_cast<qsizetype>( ncolumns ) * ntinois );
      }

      template <class T> void project_b( T* bvals )
      {
         project( bvals, a_tilde.data(), a_bar.data() );
      }

      // Project column number cc;  returns the squared norm of the result
      template <class T> double project_column( T* col, const int cc )
      {
         return project(
            col, L_tildes.data() + static_cast<size_t>( cc ) * nrinois, L_bars.data() + static_cast<size_t>( cc ) * ntinois );
      }

      template <class T> double project( T* vals, double* v_tilde, double* v_bar ) const
      {
         double norm2 = 0.0;

         for ( int ee = 0; ee < nscans.size(); ee++ )
         {
            norm2 += remove_noise_means( vals, nscans[ee], npoints[ee], calc_ti, calc_ri, v_tilde, v_bar );
            vals += static_cast<size_t>( nscans[ee] ) * npoints[ee];
            v_tilde += nscans[ee];
            v_bar += npoints[ee];
         }

         return norm2;
      }

      const bool         calc_ti;
      const bool         calc_ri;
      const QVector<int> nscans;      // Scans of each data set
      const QVector<int> npoints;     // Radial points of each data set
      int                ntinois = 0; // TI noise values of all data sets
      int                nrinois = 0; // RI noise values of all data sets
      QVector<double>    a_tilde;     // Data scan means
      QVector<double>    a_bar;       // Data radius means
      QVector<double>    L_tildes;    // Sim scan means
      QVector<double>    L_bars;      // Sim radius means
};

// ||P_perp a||_2^2 across the data rows of all data sets, leaving the column
//  as it is (the projection of a copy)
template <class T>
static double column_projected_norm2( const T* col, const QVector<int>& nscans, const QVector<int>& npoints, const int noisflag )
{
   NoiseMeans means( noisflag, nscans, npoints, 1 );
   size_t     ntotal = 0;

   for ( int ee = 0; ee < nscans.size(); ee++ )
   {
      ntotal += static_cast<size_t>( nscans[ee] ) * npoints[ee];
   }

   QVector<T> copy( col, col + ntotal );

   return means.project_column( copy.data(), 0 );
}

double US_SolveSim::column_cancel_percent( const double*       col,
                                           const QVector<int>& nscans,
                                           const QVector<int>& npoints,
                                           const int           noisflag )
{
   if ( col == nullptr || nscans.isEmpty() || nscans.size() != npoints.size() )
   {
      return qQNaN();
   }

   size_t ntot = 0;

   for ( int ee = 0; ee < nscans.size(); ee++ )
   {
      if ( nscans[ee] <= 0 || npoints[ee] <= 0 )
      {
         return qQNaN();
      }

      ntot += static_cast<size_t>( nscans[ee] ) * npoints[ee];
   }

   double norm2 = 0.0;

   for ( size_t ii = 0; ii < ntot; ii++ )
   {
      norm2 += col[ii] * col[ii];
   }

   if ( norm2 <= 0.0 )
   {
      return qQNaN();
   }

   if ( ( noisflag & 3 ) == 0 )
   {
      return 0.0;
   }

   const double proj2 = column_projected_norm2( col, nscans, npoints, noisflag );
   const double pct   = 100.0 * ( 1.0 - proj2 / norm2 );
   return qBound( 0.0, pct, 100.0 );
}

// Whether to cut the A column in col (its raw data rows).  Where means is
//  given (noise fitted), a column that passes the raw signal cutoff is also
//  projected in place here, as column cc of means:  it is still in cache.
template <class T>
static bool should_cut_column( T*                          col,
                               const double                norm_a2,
                               const int                   ntotal,
                               const QVector<int>&         dscans,
                               const QVector<int>&         dpoints,
                               const int                   noisflag,
                               const US_SolveSim::Cutoffs& cutoffs,
                               NoiseMeans*                 means,
                               const int                   cc )
{
   if ( cutoffs.use_legacy_norm )
   {
      if ( sqrt( norm_a2 ) < cutoffs.norm_cut )
      {
         return true;
      }
   }
   else if ( cutoffs.rms_cut > 0.0 )
   {
      const double raw_rms = ( ntotal > 0 ) ? sqrt( norm_a2 / (double) ntotal ) : 0.0;

      if ( raw_rms < cutoffs.rms_cut )
      {
         return true;
      }
   }

   const bool cancel_test = ( noisflag & 3 ) != 0 && cutoffs.noise_cancel_cut < 100.0 && norm_a2 > 0.0;

   if ( means == nullptr && !cancel_test )
   {
      return false;
   }

   const double proj_norm2 =
      ( means != nullptr ) ? means->project_column( col, cc ) : column_projected_norm2( col, dscans, dpoints, noisflag );

   return cancel_test && proj_norm2 < norm_a2 * ( 100.0 - cutoffs.noise_cancel_cut ) * 0.01;
}

// Solve the NNLS of a projected system (B and the columns of A, see
//  NoiseMeans) and reconstruct the noise from the removed means
template <class T>
static int solve_projected( const NoiseMeans&        means,
                            const int                nsolutes,
                            const int                narows,
                            QVector<T>&              nnls_a,
                            QVector<T>&              nnls_b,
                            QVector<T>&              nnls_x,
                            QVector<double>&         tinvec,
                            QVector<double>&         rinvec,
                            const std::atomic<bool>* abort_flag,
                            QVector<int>*            out_active,
                            const US_Nnls::Options&  opts = US_Nnls::Options() )
{
   if ( out_active != nullptr )
   {
      out_active->clear();
   }

   // Concentrations are the NNLS solution of the projected system
   int rc = 0;
   if ( nsolutes > 0 )
   {
      rc = US_Nnls::solve( nnls_a.data(),
                           narows,
                           narows,
                           nsolutes,
                           nnls_b.data(),
                           nnls_x.data(),
                           nullptr,
                           nullptr,
                           nullptr,
                           nullptr,
                           0,
                           abort_flag,
                           opts );
      if ( out_active != nullptr && rc == 0 )
      {
         for ( int cc = 0; cc < nsolutes; cc++ )
         {
            if ( nnls_x[cc] > T( 0 ) )
            {
               out_active->append( cc );
            }
         }
      }
   }

   // Noise is the data mean less the mean of the fitted simulations
   if ( means.calc_ti )
   {
      for ( int rr = 0; rr < means.ntinois; rr++ )
      {
         double        tinoi = means.a_bar[rr];
         const double* lbars = means.L_bars.constData();

         for ( int cc = 0; cc < nsolutes; cc++ )
         {
            /* Quit, Return code doesn't matter since calling function also returns without reading anything*/
            if ( abort_flag && abort_flag->load( std::memory_order_relaxed ) )
            {
               if ( out_active != nullptr )
               {
                  out_active->clear();
               }
               return 3;
            }
            tinoi -= nnls_x[cc] * lbars[static_cast<size_t>( cc ) * means.ntinois + rr];
         }

         tinvec[rr] = tinoi;
      }
   }

   if ( means.calc_ri )
   {
      for ( int ss = 0; ss < means.nrinois; ss++ )
      {
         double        rinoi = means.a_tilde[ss];
         const double* ltils = means.L_tildes.constData();

         for ( int cc = 0; cc < nsolutes; cc++ )
         {
            /* Quit, Return code doesn't matter since calling function also returns without reading anything*/
            if ( abort_flag && abort_flag->load( std::memory_order_relaxed ) )
            {
               if ( out_active != nullptr )
               {
                  out_active->clear();
               }
               return 3;
            }
            rinoi -= nnls_x[cc] * ltils[static_cast<size_t>( cc ) * means.nrinois + ss];
         }

         rinvec[ss] = rinoi;
      }
   }

   return rc;
}

// Static function to check the grid size implied by data and model
bool US_SolveSim::checkGridSize( QList< DataSet* >& data_sets,
                                 double s_max, QString& smsg )
{
   const long tstep_max = 600000L;  // Grid time steps maximum
                                    //  (e.g., handles s=100 for rpm=60000)
   bool   too_large = false;
   double s_show    = s_max * 1.0e13;
   smsg             = QString( "" );

   for ( int dd = 0; dd < data_sets.size(); dd++ )
   {
      US_SimulationParameters* sparams
                       = &data_sets[ dd ]->simparams;
      QVector< US_SimulationParameters::SpeedProfile > speed_step
                       = sparams->speed_step;
      double meniscus  = sparams->meniscus;
      double bottom    = sparams->bottom;
      int    rpm_max   = sparams->speed_step[ 0 ].rotorspeed;
      int    time_max  = 0;
      int    rsimpts   = sparams->simpoints - 1;

      for ( int ss = 0; ss < speed_step.size(); ss++ )
      {
         int    duration  = qRound( speed_step[ ss ].duration_hours * 3600.0
                                  + speed_step[ ss ].duration_minutes * 60.0 );
         time_max         = qMax( time_max, duration );
         rpm_max          = qMax( rpm_max, speed_step[ ss ].rotorspeed );
      }

      double omega_s  = sq( rpm_max * M_PI / 30.0 );
      double lgbmrat  = log( bottom / meniscus );
      double somgfac  = s_max * omega_s;
      double dt       = lgbmrat / ( somgfac * rsimpts );
      long   tsteps   = (long)( time_max / dt ) + 1L;
//if(thrnrank==1) DbgLv(1) << "CK: tsteps" << tsteps << "tstep_max" << tstep_max << "dt omg rpm"
// << dt << omega_s << rpm_max << "bot men rat sfac spts tmax" << bottom << meniscus << lgbmrat
// << somgfac << rsimpts << time_max;

      if ( tsteps > tstep_max )
      {
qDebug() << "CK: tsteps" << tsteps << "dt omg rpm" << dt << omega_s << rpm_max
 << "bot men rat sfac spts tmax" << bottom << meniscus << lgbmrat
 << somgfac << rsimpts << time_max;
         too_large       = true;
         smsg += tr( "The combination of rotor speed, the ratio of sedimentation\n"
                     "over diffusion coefficient, and length of experiment\n"
                     "caused the program to exceed available memory.\n"
                     "Please sufficiently reduce any of these to bring\n"
                     "the program into a feasible range.\n\n"
                     "Related data and simulation parameters include:\n"
                     "   Maximum speed = %1 RPM ;\n"
                     "   Maximum S value = %2 x 1e-13 ;\n"
                     "   Computed grid time steps and radius points  = %3 ;\n"
                     "   Program-imposed grid time steps upper limit = %4 .\n" )
                  .arg( rpm_max ).arg( s_show ).arg( tsteps ).arg( tstep_max );
      }
   }

   return too_large;
}

// Check the grid size implied by data and model (class method)
bool US_SolveSim::check_grid_size( double s_max, QString& smsg )
{
   return checkGridSize( data_sets, s_max, smsg );
}

// Do the real work of a 2dsa/ga thread/processor:  simulation from solutes set
//  (A, B and the NNLS in double, or in float with "SimFloatNNLS=on")
void US_SolveSim::calc_residuals( int offset, int dataset_count, Simulation& sim_vals,
   bool padAB, QVector< double >* ASave, QVector< double >* BSave,
   QVector< double >* NSave )
{
   last_active_.clear(); // No stale indices if this fit ends before its NNLS
   last_nsolutes_ = 0;

   if ( nnlsfloat )
   {
      calc_residuals_t<float>( offset, dataset_count, sim_vals, padAB, ASave, BSave, NSave );
   }
   else
   {
      calc_residuals_t<double>( offset, dataset_count, sim_vals, padAB, ASave, BSave, NSave );
   }
}

// calc_residuals with A, B and the concentrations of type T
template <class T>
void US_SolveSim::calc_residuals_t( int              offset,
                                    int              dataset_count,
                                    Simulation&      sim_vals,
                                    bool             padAB,
                                    QVector<double>* ASave,
                                    QVector<double>* BSave,
                                    QVector<double>* NSave )
{
   QVector< double > sv_nnls_a;
   QVector< double > sv_nnls_b;

   dbg_level     = sim_vals.dbg_level;            // Debug level
   dbg_timing    = sim_vals.dbg_timing;           // Debug-timing flag
   noisflag      = sim_vals.noisflag;             // Noise-calculation flag
   int nsolutes  = sim_vals.solutes.size();       // Input solutes count
   int nzsol     = sim_vals.zsolutes.size();      // Input zsolutes count
   calc_ti       = ( ( noisflag & 1 ) != 0 );     // Calculate-TI flag
   calc_ri       = ( ( noisflag & 2 ) != 0 );     // Calculate-RI flag
   startCalc     = QDateTime::currentDateTime();  // Start calc time for timings
   int ntotal    = 0;                             // Total points count
   int ntinois   = 0;                             // TI noise value count
   int nrinois   = 0;                             // RI noise value count
   double alphad = sim_vals.alpha;                // Alpha for diagonal
   int lim_offs  = offset + dataset_count;        // Offset limit
   d_offs        = offset;                        // Initial data offset
   bool use_zsol = ( nzsol > 0 );                 // Flag use ZSolutes
   nsolutes      = use_zsol ? nzsol : nsolutes;   // Count of used solutes
   int npoints   = data_sets[ 0 ]->run_data.pointCount();
   int nscans    = data_sets[ 0 ]->run_data.scanCount();
   const Cutoffs cutoffs   = read_cutoffs();
   if ( thrnrank < 2 )
   {
      DbgLv( 1 ) << "CR: CUTOFFS legacy" << cutoffs.use_legacy_norm << "rms" << cutoffs.rms_cut << "norm" << cutoffs.norm_cut
                 << "cancel" << cutoffs.noise_cancel_cut;
   }

//   double norm_cs   = norm_cut;

#if 0
#ifdef NO_DB
US_Settings::set_us_debug( dbg_level );
#endif
#endif
   //-----------------------------------------------------------
   if ( banddthr )
   {
      mfactor       = data_sets[ 0 ]->simparams.cp_width;
      if ( mfactor < 0.0 )
      {
         mfactor       = 1.0;
         zerothr       = 0.0;
         linethr       = 0.0;
         maxod         = 1.0e+20;
      }
if(thrnrank<2) DbgLv(1) << "CR:zthr lthr mxod mfac"
 << zerothr << linethr << maxod << mfactor;
   }
   //----------------------------------------------------------

   US_DataIO::EditedData wdata;

   QVector<int>          dscans;  // Scans of each data set
   QVector<int>          dpoints; // Radial points of each data set
   dscans.reserve( dataset_count );
   dpoints.reserve( dataset_count );

   for ( int ee = offset; ee < lim_offs; ee++ )
   {  // Count scan,point totals for all data sets
      DataSet* dset = data_sets[ ee ];
      nscans        = dset->run_data.scanCount();
      npoints       = dset->run_data.pointCount();
      dscans << nscans;
      dpoints << npoints;
      ntotal       += ( nscans * npoints );
      ntinois      += npoints;
      nrinois      += nscans;
   }
   //----------------------------------------------------------
   bool tikreg   = ( sim_vals.alpha != 0.0 );
   int  narows   = tikreg ? ( ntotal + nsolutes ) : ntotal;

   // Set up and clear work vectors
   int  navals   = narows * nsolutes;   // Size of "A" matrix
   WorkLease   lease( workmem );
   QVector<T>& nnls_a = fit_matrix( *lease.work, T() );
   size_fit_matrix( nnls_a, narows, nsolutes, lease.is_kept() );

   if ( banddthr )
   { // (Band forming can leave columns unfilled)
      std::fill_n( nnls_a.data(), navals, T( 0 ) );
   }

   QVector<T> nnls_b( narows, T( 0 ) );
   QVector<T> nnls_x( nsolutes, T( 0 ) );
   DbgLv( 1 ) << "   CR:na nb nx" << navals << narows << nsolutes << "  nt ns" << ntotal << nsolutes;

   QVector< double > tinvec( ntinois,  0.0 );
   QVector< double > rinvec( nrinois,  0.0 );

   QVector< double > sv_norm( nsolutes, 0.0 );

   // Set up for a single-component model
   US_Model model;
   model.components.resize( 1 );

   US_Model::SimulationComponent zcomponent; // Zeroed component to init models
   zcomponent.s     = 0.0;
   zcomponent.D     = 0.0;
   zcomponent.mw    = 0.0;
   zcomponent.f     = 0.0;
   zcomponent.f_f0  = 0.0;
   //-------------------------------------------------------------
   if ( banddthr )
   {  // If band forming, hold data within thresholds
      //mfactex=mfactor;
      wdata          = data_sets[ d_offs ]->run_data;
      data_threshold( &wdata, zerothr, linethr, maxod, mfactex );
   }
   //-------------------------------------------------------------
DebugTime("BEG:calcres");
   // Populate b array with experiment data concentrations
   int    kb      = 0;
   int    kodl    = 0;
   double norm_b  = 0.0;
#if 0
   double s0max  = 0.0;
#endif
   //==================================================================
   for ( int ee = offset; ee < lim_offs; ee++ )
   {
      US_DataIO::EditedData* edata = &data_sets[ ee ]->run_data;
      edata          = banddthr ? &wdata : edata;
      npoints        = edata->pointCount();
      nscans         = edata->scanCount();
      double odlim   = edata->ODlimit;

      T*     pb = nnls_b.data();

      for ( int ss = 0; ss < nscans; ss++ )
      {
         const double* ev = edata->scanData.at( ss ).rvalues.constData();

         for ( int rr = 0; rr < npoints; rr++ )
         {  // Fill the B matrix with experiment data (or zero)
            double evalue = ev[rr];
            //DbgLv(1)<<"subha_OD limit for scan "<< ss << rr << evalue << odlim;

            if ( evalue >= odlim )
            {  // Where ODlimit is exceeded, substitute 0.0 and bump count
               evalue         = 0.0;
               kodl++;
DbgLv(1)<<"subha_OD limit exceeded for scan no " << ss << rr << odlim << kodl;
            }
#if 0
            else if ( ss == 0 )
            {  // Find max of scan 0 values
               s0max          = qMax( s0max, evalue );
            }
#endif

            // Store the B value in a row for a dataset
            pb[kb++] = (T) evalue;
            norm_b        += sq( evalue );

         }  //"rr"-based for loop
      }  // "ss"-based for loop
   } // "ee"-based for loop
//DebugTime("END:clcr-NB");

   norm_b         = norm_b > 0.0 ? sqrt( norm_b ) : 0.0;
DbgLv(1)<<"kodl= " << kodl << "norm_b" << norm_b;
DbgLv(1) << "   CR:B fill kodl" << kodl;
#if 0
   // If needed, scale the alpha used in A-matrix appendix diagonals
   if ( tikreg )
   {
      alphad         = ( s0max == 0.0 ) ? sim_vals.alpha
                       : ( sim_vals.alpha * sqrt( s0max ) );
   }
#endif

   if ( abort ) return;

   QList<US_SimCache::Sim> simulations; // All simulations, this run
   simulations.reserve( static_cast<qsizetype>( nsolutes ) * dataset_count );
   QList<QByteArray>         simkeys; // Their cache keys (if any)
   QList<US_SimCache::Sim>   rawsims; // ... as simulated (shared
                                      //  unless thresholded)
   dskeys.clear();                    // Renew cache data set keys

   // Simulate data using models, each with a single s,f/f0 component
   int increp    = nsolutes / 10;                 // Progress report increment
       increp    = ( increp < 10 ) ? 10 : increp;
   int kstep     = 0;                             // Progress step count
   int ka        = 0;                             // nnls_a output index
   int ksols     = 0;
   int stype     = data_sets[ offset ]->solute_type;

   if ( use_zsol )
   {
      std::sort( sim_vals.zsolutes.begin(), sim_vals.zsolutes.end() );
   }
   else
   {
      std::sort( sim_vals.solutes.begin(), sim_vals.solutes.end() );
   }

   int count_cut  = 0;         // Count of A columns cut by norm tolerance
   int ksolutes   = nsolutes;  // Saved original number of solutes (columns)
   QList< int > cutsols;       // List of original solute indecies for cuts
   QList< int > usesols;       // List of original solute indecies for used

   // With noise, project each A column as soon as it is filled and in cache
   //  (B after the fill, which reads it for the OD limit).  Band forming is
   //  left to nnls_noise:  it can leave columns unfilled.
   std::optional<NoiseMeans> noise_means;

   if ( ( calc_ti || calc_ri ) && !banddthr )
   {
      noise_means.emplace( noisflag, dscans, dpoints, ksolutes );
   }

   NoiseMeans* fill_means = noise_means ? &*noise_means : nullptr;

   //=========================================================================
   // Build up the A matrix for one of three cases:
   //  (1) Normal:      stype=0;    s,k,constant-vbar
   //  (2) Stype mask:  stype=1|>9; any x,y,z  (e.g, s,v,constant-k)
   //  (3) Custom:      stype=2;    custom grid
   //=========================================================================

   if ( stype == 0 )
   {
DbgLv(1)<<"stype == 0 case" <<"nsolutes="<< nsolutes << "offset="<< offset << "lim_offs"<< lim_offs;
      //======================================================================
      // Normal case of varying f/f0 with constant vbar
      //======================================================================
      int attr_x     = 0;      // Default X is s
      int attr_y     = 1;      // Default Y is f/f0
      int attr_z     = 3;      // Default Z is vbar
      int smask      = ( attr_x << 6 ) | ( attr_y << 3 ) | attr_z;
      DataSet* dset  = data_sets[ 0 ];

DbgLv(2) << "   CR:BF s20wcorr D20wcorr" << dset->s20w_correction
 << dset->D20w_correction << "manual" << dset->solution_rec.buffer.manual
 << "vbar20" << dset->vbar20;

//DebugTime("BEG:clcr-NA");
      for ( int cc = 0; cc < ksolutes; cc++ )
      {  // Solve for each solute
         if ( abort ) return;
         int bx         = 0;
         int kacol      = ka;
         double norm_a  = 0.0;
#if 0
         double norm_s  = norm_cs;
         QList< double > enorms;
#endif

//DebugTime("BEG: clcr-NA-eeloop");
         for ( int ee = offset; ee < lim_offs; ee++ )
         {  // Solve for each data set
            DataSet*               dset  = data_sets[ ee ];
            US_DataIO::EditedData* edata = banddthr ? &wdata : &dset->run_data;
            US_DataIO::RawData     simdat;
            npoints     = edata->pointCount();
            nscans      = edata->scanCount();
            zcomponent.vbar20     = dset->vbar20;
            //            int kasub      = ka;

            // Set model with standard space s and k
            if ( use_zsol )
            {
               US_ZSolute::set_mcomp_values( model.components[ 0 ],
                                             sim_vals.zsolutes[ cc ], smask );
            }
            else
            {
               model.components[ 0 ] = zcomponent;
               set_comp_attr( model.components[ 0 ], sim_vals.solutes[ cc ],
                              attr_x );
               set_comp_attr( model.components[ 0 ], sim_vals.solutes[ cc ],
                              attr_y );
            }

            // Fill in the missing component values
            model.update_coefficients();
//DbgLv(1) << "CR:   cc" << cc << "model s,k,w,v,d,c"
// << model.components[0].s << model.components[0].f_f0
// << model.components[0].mw << model.components[0].vbar20
// << model.components[0].D << model.components[0].signal_concentration;

            // Convert to experimental space
            model.components[ 0 ].s   /= dset->s20w_correction;
            model.components[ 0 ].D   /= dset->D20w_correction;
//DbgLv(1) << "CR:     exp.space model s,k,w,v,d,c"
// << model.components[0].s << model.components[0].f_f0
// << model.components[0].mw << model.components[0].vbar20
// << model.components[0].D << model.components[0].signal_concentration;

            // (simulate() initializes the simulation with the experiment's
            //  grid, unless it comes from the cache)
            DbgLv( 2 ) << "   CR:111  rss now" << US_Memory::rss_now() << "cc" << cc;

            DbgLv( 2 ) << "   CR:112  rss now" << US_Memory::rss_now() << "cc" << cc;
            if ( dbg_level > 1 && thrnrank < 2 && cc == 0 )
            {
               model.debug();
               dset->simparams.debug();
            }

            // Check if timestate file exists or not
            if ( dset->simparams.tsobj == NULL  ||
                 dset->simparams.sim_speed_prof.count() < 1 )
            {  // Simparms does not yet have a loaded timestate
DbgLv(0) << "solve_sim_calc_residuals_1 : TSOBJ" << dset->simparams.tsobj
 << "ssprof count" << dset->simparams.sim_speed_prof.count();
               dset->simparams.tsobj = NULL;           // Insure TimeState object and
               dset->simparams.sim_speed_prof.clear(); //  speed prof are both cleared.
               QString runID     = edata->runID;
#ifdef NO_DB
               QString tmst_fpath = ( dset->tmst_file.isEmpty() ) ?
                                    "../" + runID + ".time_state.tmst" :
                                    dset->tmst_file;
#else
               QString tmst_fpath = US_Settings::resultDir() +"/" + runID +"/" + runID + ".time_state.tmst";
#endif
               QFileInfo check_file( tmst_fpath );

               if ( ( check_file.exists() )  &&  ( check_file.isFile() ) )
               {  // Timestate file exists
                  US_AstfemMath::initSimData( simdat, *edata, 0.0 );
                  bool intv_1sec  = US_AstfemMath::timestate_onesec( tmst_fpath, simdat );
DbgLv(0) << "solve_sim_calc_residuals_1 : intv_1sec" << intv_1sec;

                  if ( intv_1sec )
                  {  // Timestate is already at 1-second interval, so load it
                     dset->simparams.simSpeedsFromTimeState( tmst_fpath );
DbgLv(0) << "solve_sim_calc_residuals_1 : sim_speed_prof count" << dset->simparams.sim_speed_prof.count()
 << " intv_1sec" << intv_1sec;
                  }
DbgLv(0) << "solve_sim_calc_residuals_1 : timestate file exists" << tmst_fpath
 << " timestateobject=" << dset->simparams.tsobj << "sspknt=" << dset->simparams.sim_speed_prof.count();
DbgLv(0) << "solve_sim_calc_residuals_1 : ntimes" << dset->simparams.tsobj->time_count();
               }
               else
               {  // Timestate file does not exist (will be created in astfem_rsa)
DbgLv(0) << "solve_sim_1: timestate file does not exist" << tmst_fpath << dset->tmst_file;
               }
            }
else
 DbgLv(2) << "solve_sim_1: timestate object exists  sspknt=" << dset->simparams.sim_speed_prof.count()
  << " timestateobject=" << dset->simparams.tsobj;

//DebugTime("BEG: clcr-NA-astfem");
DbgLv( 2 ) << "solve_sim_2: smeni sbott" << dset->simparams.meniscus << dset->simparams.bottom;
DbgLv( 2 ) << "   CR:113  rss now" << US_Memory::rss_now() << "cc" << cc;
US_SimCache::Sim sim;
QByteArray       simkey = simulate( model, dset, edata, sim );
US_SimCache::Sim rawsim = sim; // As simulated, for cache (shared)
//DebugTime("END: clcr-NA-astfem");
DbgLv( 2 ) << "   CR:114  rss now" << US_Memory::rss_now() << "cc" << cc;
if ( abort )
{
   mark_failed_solve( sim_vals, dataset_count );
   return;
}

if ( banddthr )
{ // If band forming, hold data within thresholds; skip if all-zero
   if ( threshold_sim( sim ) )
   {
      continue;
   }

   ksols++;
}

simulations << sim; // Save simulation (each dataset,solute)

if ( simcache != nullptr )
{ // Keep key and simulation, to keep any survivor in the cache
   simkeys << simkey;
   rawsims << rawsim;
}
DbgLv(2) << "   CR:115  rss now" << US_Memory::rss_now() << "cc" << cc;

            // Populate the A matrix for the NNLS routine with simulation
DbgLv(1) << "   CR: A fill kodl" << kodl << "bndthr ksol" << banddthr << ksols
 << "  kacol" << kacol;

            if ( kodl == 0 )
            {  // Normal case of no ODlimit substitutions

               fill_a_column( sim, nullptr, bx, nnls_a, ka, nscans, npoints, norm_a );
               DbgLv( 1 ) << " T0O0:norm_of_the_vector" << norm_a << sim_vals.solutes[cc].s << sim_vals.solutes[cc].k;
               //------------------------------------------------

//DbgLv(2) << "   CR:116  rss now" << US_Memory::rss_now() << "cc" << cc;
//if(lim_offs>1&&(thrnrank==1||thrnrank==11))
// DbgLv(1) << "CR: kacol ka" << kacol << ka
//  << "nnA s...k" << nnls_a[ks] << nnls_a[ks+1]
//  << nnls_a[ka-2] << nnls_a[ka-1]
//  << "cc ee" << cc << ee;
            }

            else
            {  // Special case where ODlimit substitutions are in B matrix
DbgLv(1)<<"stype==0 but from else part";

fill_a_column( sim, nnls_b.constData(), bx, nnls_a, ka, nscans, npoints, norm_a );
DbgLv(1) << " T0O1:norm_of_the_vector" << norm_a << sim_vals.solutes[cc].s << sim_vals.solutes[cc].k;
            }

DbgLv(1) << "CR: NNLS A filled ee" << ee << lim_offs;
DbgLv(1) << "CR: NNLS  &simdat" << &simdat;
DbgLv(1) << "CR: NNLS  &model " << &model;
DbgLv(1) << "CR: NNLS  &nnls_a" << &nnls_a;
DbgLv( 1 ) << "CR: NNLS  &simulations" << &simulations;
//DebugTime("END:   clcr-NA-eeiter");
         }  // Each data set of constant vbar (stype=1)
//DebugTime("END: clcr-NA-eeloop");
DbgLv(1) << "CR: NNLS A filled lo" << lim_offs;
         //NSave = v2;
         //----------------------------------------
         if ( tikreg )
         {  // For Tikhonov Regularization append to each column
            append_tikhonov_rows( nnls_a, ka, cc - count_cut, ksolutes, alphad );
         }

         const double norm_a2 = norm_a;
         norm_a               = norm_a > 0.0 ? sqrt( norm_a ) : 0.0;
#if 0
         if ( norm_s < norm_cs )
         {
DbgLv(0)<< " norm_s norm_a norm_b" << norm_s << norm_a << norm_b
 << "enorms" << enorms;
            norm_a         = norm_s;
         }
#endif

         if ( should_cut_column(
                 nnls_a.data() + kacol, norm_a2, ntotal, dscans, dpoints, noisflag, cutoffs, fill_means, cc - count_cut ) )
         {                           // Column falls below raw RMS/norm or noise-cancellable cutoff:  skip column
            ka             = kacol;  // Reset to replace this column
            nsolutes--;              // Decrement solutes count
            count_cut++;             // Bump count of cut columns
            cutsols << cc;           // Save original index of cut solute
//DbgLv(0)<< " norm is becoming zero -- norm_a" << norm_a
// << "count_cut" << count_cut << "cc" << cc;
         }
         else
         {
            usesols << cc;           // Save original index of used solute
         }
DbgLv(1)<< " T0:NCt: norm_of_the_vector" << norm_a  << "s k"
 << sim_vals.solutes[cc].s << sim_vals.solutes[cc].k;

         if ( signal_wanted  &&  ++kstep == increp )
         {  // If asked for and step at increment, signal progress
            emit work_progress( increp );
            kstep = 0;               // Reset step count
         }
DbgLv(1) << "CR: NNLS A filled cc" << cc << nsolutes;
      }   // Each solute of constant vbar
//DebugTime("END:clcr-NA");
// x  x  x  x  x  x  x  x
//DbgLv(1) << "CR: NNLS A filled nsol ksol cutsol[n]"
// << nsolutes << ksolutes << cutsols[cutsols.size()-1];
   }   // Constant vbar

   else if ( stype == 1  ||  stype > 9 )
   {
      //======================================================================
      // Special case of varying vbar with constant f/f0  (or other)
      //======================================================================
//DbgLv(1) << "stype == 1  ||  stype > 9 case :";
      int attr_x     = 0;      // Default X is s
      int attr_y     = 3;      // Default Y is vbar
      int attr_z     = 1;      // Default fixed is f/f0
      int smask      = ( attr_x << 6 ) | ( attr_y << 3 ) | attr_z;

      if ( stype > 9 )
      {  // Explicitly given attribute types
          attr_x     = ( stype >> 6 ) & 7;
          attr_y     = ( stype >> 3 ) & 7;
          attr_z     =   stype        & 7;
          smask      = stype;
      }
      DbgLv( 1 ) << "CR: attr_ x,y,z" << attr_x << attr_y << attr_z << stype << smask << "use_zsol" << use_zsol;

      if ( !use_zsol && !sim_vals.solutes.isEmpty() )
      {
         zcomponent.vbar20          = data_sets[ 0 ]->vbar20;
         set_comp_attr( zcomponent, sim_vals.solutes[ 0 ], attr_z );
      }

      double vbartb  = data_sets[ 0 ]->vbartb;  // In case Z is vbar
      double scorre  = data_sets[ 0 ]->s20w_correction;
      double dcorre  = data_sets[ 0 ]->D20w_correction;

      for ( int cc = 0; cc < ksolutes; cc++ )
      {  // Solve for each solute
         if ( abort ) return;
         int bx         = 0;
         int kacol      = ka;
         double norm_a  = 0.0;
DbgLv(1) << "CR: cc" << cc << " use_zsol" << use_zsol;

         for ( int ee = offset; ee < lim_offs; ee++ )
         {  // Solve for each data set
            US_Math2::SolutionData  sd;
            DataSet*               dset  = data_sets[ ee ];
            US_DataIO::EditedData* edata = banddthr ? &wdata : &dset->run_data;
            US_DataIO::RawData     simdat;
            nscans         = edata->scanCount();
            npoints        = edata->pointCount();
            model.components[ 0 ]  = zcomponent;

            // Set model with standard space s,k,v  (or other 3 attributes)
            if ( use_zsol )
            {
               US_ZSolute::set_mcomp_values( model.components[ 0 ],
                                             sim_vals.zsolutes[ cc ], smask );
//DbgLv(1) << "CR:   cc" << cc << "model s,k,w,v,d,c"
// << model.components[0].s << model.components[0].f_f0
// << model.components[0].mw << model.components[0].vbar20
// << model.components[0].D << model.components[0].signal_concentration;
            }
            else
            {
               set_comp_attr( model.components[ 0 ], sim_vals.solutes[ cc ],
                              attr_x );
               set_comp_attr( model.components[ 0 ], sim_vals.solutes[ cc ],
                              attr_y );
               set_comp_attr( model.components[ 0 ], sim_vals.solutes[ cc ],
                              attr_z );
            }

            // Fill in the missing component values
            model.update_coefficients();

            // Convert to experimental space
            double avtemp  = dset->temperature;
            sd.viscosity   = dset->viscosity;
            sd.density     = dset->density;
            sd.manual      = dset->manual;
            sd.vbar20      = model.components[ 0 ].vbar20;
            if ( attr_z != 3 )
            {  // Vbar not fixed:  temperature adjust vbar20
               sd.vbar        = US_Math2::adjust_vbar20( sd.vbar20, avtemp );
               US_Math2::data_correction( avtemp, sd );
            }
            else
            {  // Vbar fixed:  use already computed vbar, corrections
               sd.vbar        = vbartb;
               sd.s20w_correction = scorre;
               sd.D20w_correction = dcorre;
            }

            model.components[ 0 ].s   /= sd.s20w_correction;
            model.components[ 0 ].D   /= sd.D20w_correction;
//DbgLv(1) << "CR:     exp.space model s,k,w,v,d,c"
// << model.components[0].s << model.components[0].f_f0
// << model.components[0].mw << model.components[0].vbar20
// << model.components[0].D << model.components[0].signal_concentration;

            // (simulate() initializes the simulation with the experiment's
            //  grid, unless it comes from the cache)

            if ( dbg_level>1 && thrnrank<2 && cc==0 )
            {
                model.debug(); dset->simparams.debug();
            }
DbgLv(1) << "CR:  simdat nsc npt" << simdat.scanCount() << simdat.pointCount();

            // Calculate Astfem_RSA solution (Lamm equations)
            //
            if ( dset->simparams.tsobj == NULL  ||
                 dset->simparams.sim_speed_prof.count() < 1 )
            {  // Simparms does not yet have a loaded timestate
DbgLv(0) << "solve_sim_calc_residuals_2 : TSOBJ" << dset->simparams.tsobj
 << "ssprof count" << dset->simparams.sim_speed_prof.count();
               QString runID     = edata->runID;
#ifdef NO_DB
               QString tmst_fpath = ( dset->tmst_file.isEmpty() ) ?
                                    "../" + runID + ".time_state.tmst" :
                                    dset->tmst_file;
#else
               QString tmst_fpath = US_Settings::resultDir() +"/" + runID +"/" + runID + ".time_state.tmst";
#endif
               QFileInfo check_file( tmst_fpath );

               if ( ( check_file.exists() )  &&  ( check_file.isFile() ) )
               {  // Timestate file exists
                  US_AstfemMath::initSimData( simdat, *edata, 0.0 );
                  bool intv_1sec  = US_AstfemMath::timestate_onesec( tmst_fpath, simdat );
DbgLv(1) << "solve_sim_calc_residuals_2 : intv_1sec" << intv_1sec;

                  if ( intv_1sec )
                  {
                     dset->simparams.simSpeedsFromTimeState( tmst_fpath );
DbgLv(0) << "solve_sim_calc_residuals_2 : sim_speed_prof count" << dset->simparams.sim_speed_prof.count()
 << " intv_1sec" << intv_1sec;
                  }
DbgLv(1) << "solve_sim_calc_residuals_2 : timestate file exists" << tmst_fpath
 << " timestateobject=" << dset->simparams.tsobj << "sspknt=" << dset->simparams.sim_speed_prof.count();
DbgLv(1) << "solve_sim_calc_residuals_2 : ntimes" << dset->simparams.tsobj->time_count();
               }
               else
               {  // Timestate file does not exist (will be created in astfem_rsa)
DbgLv(1) << "solve_sim_2: timestate file does not exist" << tmst_fpath << dset->tmst_file;
               }
            }

            US_SimCache::Sim sim;
            QByteArray       simkey = simulate( model, dset, edata, sim );
            US_SimCache::Sim rawsim = sim; // As simulated, for cache (shared)
#if 0
int nsc=simdat.scanCount();
int npt=simdat.pointCount();
int ms=nsc/2;
int ls=nsc-1;
int mp=npt/2;
int lp=npt-1;
DbgLv(1) << "CR: edat:"
 << edata->value( 0, 0) << edata->value( 0,mp) << edata->value( 0,lp)
 << edata->value(ms, 0) << edata->value(ms,mp) << edata->value(ms,lp)
 << edata->value(ls, 0) << edata->value(ls,mp) << edata->value(ls,lp);
DbgLv(1) << "CR: sdat:"
 << simdat.value( 0, 0) << simdat.value( 0,mp) << simdat.value( 0,lp)
 << simdat.value(ms, 0) << simdat.value(ms,mp) << simdat.value(ms,lp)
 << simdat.value(ls, 0) << simdat.value(ls,mp) << simdat.value(ls,lp);
#endif
            if ( abort )
            {
               mark_failed_solve( sim_vals, dataset_count );
               return;
            }

            if ( banddthr )
            {  // If band forming, hold data within thresholds; skip if all-zero
               if ( threshold_sim( sim ) )
               {
                  continue;
               }

               ksols++;
            }

            simulations << sim; // Save simulation (each datset,solute)

            if ( simcache != nullptr )
            { // Keep key and simulation, to keep any survivor in the cache
               simkeys << simkey;
               rawsims << rawsim;
            }

            // Populate the A matrix for the NNLS routine with simulation
DbgLv(1) << "   CR: A-fill  bndthr" << banddthr << "kodl ksols" << kodl << ksols;
            int ks         = ka;

            if ( kodl == 0 )
            {  // Normal case of no ODlimit substitutions
               fill_a_column( sim, nullptr, bx, nnls_a, ka, nscans, npoints, norm_a );
            }
            else
            {  // Special case where ODlimit substitutions are in B matrix
               fill_a_column( sim, nnls_b.constData(), bx, nnls_a, ka, nscans, npoints, norm_a );
            }

//DbgLv(1) << "CR: ks ka" << ks << ka
// << "nnA s...k" << nnls_a[ks] << nnls_a[ks+1] << nnls_a[ka-2] << nnls_a[ka-1]
// << "cc ee" << cc << ee << "kodl" << kodl;
DbgLv(1) << "CR: cc ee" << cc << ee << "ks ka" << ks << ka << "nnls_a sz"
 << nnls_a.count() << "  sz-kd" << (nnls_a.count()-ka);
         }  // Each data set

         if ( tikreg )
         {  // For Tikhonov Regularization append to each column
DbgLv(1) << "CR: cc" << cc << " (PRE-tikreg)";
append_tikhonov_rows( nnls_a, ka, cc - count_cut, ksolutes, alphad );
         }
         const double norm_a2 = norm_a;
         norm_a         = norm_a > 0.0 ? sqrt( norm_a ) : 0.0;

         if ( should_cut_column(
                 nnls_a.data() + kacol, norm_a2, ntotal, dscans, dpoints, noisflag, cutoffs, fill_means, cc - count_cut ) )
         {
            ka             = kacol;
            nsolutes--;
            count_cut++;
            cutsols << cc;
//DbgLv(1)<< " norm is becoming zero -- norm_a" << norm_a << "count_cut" << count_cut;
         }
         else
            usesols << cc;
         if ( signal_wanted  &&  ++kstep == increp )
         {  // If asked for and step at increment, signal progress
            emit work_progress( increp );
            kstep = 0;                     // Reset step count
         }
      }   // Each solute
   }  // Constant f/f0  (or other stype>9)

   else
   {
DbgLv(1)<<" Special case of custom grid";
      //======================================================================
      // Special case of custom grid
      //======================================================================
      int attr_x     = 0;      // Set X is s
      int attr_y     = 4;      // Set Y is D
      int attr_z     = 3;      // Set Z is vbar
      int smask      = ( attr_x << 6 ) | ( attr_y << 3 ) | attr_z;

      for ( int cc = 0; cc < ksolutes; cc++ )
      {  // Solve for each solute
         if ( abort ) return;
         int bx         = 0;
         int kacol      = ka;
         double norm_a  = 0.0;

         for ( int ee = offset; ee < lim_offs; ee++ )
         {  // Solve for each data set
            US_Math2::SolutionData  sd;
            DataSet*               dset   = data_sets[ ee ];
            US_DataIO::EditedData* edata  = banddthr ? &wdata : &dset->run_data;
            US_DataIO::RawData     simdat;
            npoints        = edata->pointCount();
            nscans         = edata->scanCount();
            double avtemp  = dset->temperature;
            zcomponent.vbar20     = dset->vbar20;
            model.components[ 0 ] = zcomponent;

            if ( use_zsol )
            {
               US_ZSolute::set_mcomp_values( model.components[ 0 ],
                                             sim_vals.zsolutes[ cc ], smask );
            }
            else
            {
               set_comp_attr( model.components[ 0 ], sim_vals.solutes[ cc ],
                              attr_x );
               set_comp_attr( model.components[ 0 ], sim_vals.solutes[ cc ],
                              attr_y );
               set_comp_attr( model.components[ 0 ], sim_vals.solutes[ cc ],
                              attr_z );
            }

            // Fill in the missing component values
            model.update_coefficients();

            // Convert to experimental space
            sd.viscosity   = dset->viscosity;
            sd.density     = dset->density;
            sd.manual      = dset->manual;
            sd.vbar20      = model.components[ 0 ].vbar20;
            sd.vbar        = US_Math2::adjust_vbar20( sd.vbar20, avtemp );

            US_Math2::data_correction( avtemp, sd );

            model.components[ 0 ].s   /= sd.s20w_correction;
            model.components[ 0 ].D   /= sd.D20w_correction;

            // (simulate() initializes the simulation with the experiment's
            //  grid, unless it comes from the cache)

            if ( dbg_level>1 && thrnrank<2 && cc==0 )
            {
               model.debug(); dset->simparams.debug();
            }

            // Check if timestate file exists or not
            if ( dset->simparams.tsobj == NULL  ||
                 dset->simparams.sim_speed_prof.count() < 1 )
            {  // Simparms does not yet have a loaded timestate
DbgLv(0) << "solve_sim_calc_residuals_3 : TSOBJ" << dset->simparams.tsobj
 << "ssprof count" << dset->simparams.sim_speed_prof.count();
               QString runID     = edata->runID;
#ifdef NO_DB
               QString tmst_fpath = ( dset->tmst_file.isEmpty() ) ?
                                    "../" + runID + ".time_state.tmst" :
                                    dset->tmst_file;
#else
               QString tmst_fpath = US_Settings::resultDir() +"/" + runID +"/" + runID + ".time_state.tmst";
#endif
               QFileInfo check_file( tmst_fpath );

               if ( ( check_file.exists() )  &&  ( check_file.isFile() ) )
               {  // Timestate file exists
                  US_AstfemMath::initSimData( simdat, *edata, 0.0 );
                  bool intv_1sec  = US_AstfemMath::timestate_onesec( tmst_fpath, simdat );
DbgLv(1) << "solve_sim_calc_residuals_3 : intv_1sec" << intv_1sec;

                  if ( intv_1sec )
                  {
                     dset->simparams.simSpeedsFromTimeState( tmst_fpath );
DbgLv(0) << "solve_sim_calc_residuals_3 : sim_speed_prof count" << dset->simparams.sim_speed_prof.count()
 << " intv_1sec" << intv_1sec;
                  }
DbgLv(1) << "solve_sim_calc_residuals_3 : timestate file exists" << tmst_fpath
 << " timestateobject=" << dset->simparams.tsobj << "sspknt=" << dset->simparams.sim_speed_prof.count();
DbgLv(1) << "solve_sim_calc_residuals_3 : ntimes" << dset->simparams.tsobj->time_count();
               }
               else
               {  // Timestate file does not exist (will be created in astfem_rsa)
DbgLv(1) << "solve_sim_3: timestate file does not exist" << tmst_fpath << dset->tmst_file;
               }
            }

            US_SimCache::Sim sim;
            QByteArray       simkey = simulate( model, dset, edata, sim );
            US_SimCache::Sim rawsim = sim; // As simulated, for cache (shared)
            if ( abort )
            {
               mark_failed_solve( sim_vals, dataset_count );
               return;
            }

            if ( banddthr )
            {  // If band forming, hold data within thresholds; skip if all-zero
               if ( threshold_sim( sim ) )
               {
                  continue;
               }

               ksols++;
            }

            simulations << sim; // Save simulation (each datset,solute)

            if ( simcache != 0 )
            { // Keep key and simulation, to keep any survivor in the cache
               simkeys << simkey;
               rawsims << rawsim;
            }

/*DEBUG*/
int ks=ka;
/*DEBUG*/

            // Populate the A matrix for the NNLS routine with simulation
            if ( kodl == 0 )
            {  // Normal case of no ODlimit substitutions
               fill_a_column( sim, nullptr, bx, nnls_a, ka, nscans, npoints, norm_a );
            }
            else
            {  // Special case where ODlimit substitutions are in B matrix
               fill_a_column( sim, nnls_b.constData(), bx, nnls_a, ka, nscans, npoints, norm_a );
            }
DbgLv(1) << "CR: ks ka" << ks << ka
 << "nnA s...k" << nnls_a[ks] << nnls_a[ks+1]
 << nnls_a[ka-2] << nnls_a[ka-1]
 << "cc ee" << cc << ee << "kodl" << kodl;
         }  // Each data set, custom grid

         if ( tikreg )
         {  // For Tikhonov Regularization append to each column
            append_tikhonov_rows( nnls_a, ka, cc - count_cut, ksolutes, alphad );
         }

         const double norm_a2 = norm_a;
         norm_a         = norm_a > 0.0 ? sqrt( norm_a ) : 0.0;

         if ( should_cut_column(
                 nnls_a.data() + kacol, norm_a2, ntotal, dscans, dpoints, noisflag, cutoffs, fill_means, cc - count_cut ) )
         {
            ka             = kacol;
            nsolutes--;
            count_cut++;
            cutsols << cc;
//DbgLv(1)<< " norm is becoming zero -- norm_a" << norm_a << "count_cut" << count_cut;
         }
         else
            usesols << cc;
DbgLv(1)<< " norm_of_the_vector" << norm_a  << "s k"
 << sim_vals.solutes[cc].s << sim_vals.solutes[cc].k;
         if ( signal_wanted  &&  ++kstep == increp )
         {  // If asked for and step at increment, signal progress
            emit work_progress( increp );
            kstep = 0;                     // Reset step count
         }
      }   // Each solute, custom grid
   }   // Custom grid

   if ( NSave != NULL )
   {
      sv_norm.resize( nsolutes );
      *NSave       = sv_norm;
DbgLv(1) << "saving_norms  size=" << sv_norm.size() << nsolutes;
for ( int ii = 0; ii< sv_norm.size(); ii++ )
 DbgLv(1) << "ii" << ii << "norm_value" << sv_norm[ii] << (*NSave)[ii];
   }

//DebugTime("BEG:clcr-so");
   if ( count_cut > 0 )
   {  // Compress solutes down to those uncut by norm comparison
      int kk       = 0;

      if ( use_zsol )
      {
         for ( int cc = 0; cc < ksolutes; cc++ )
         {
            if ( cutsols.contains( cc ) )  continue;

            sim_vals.zsolutes[ kk++ ] = sim_vals.zsolutes[ cc ];
         }
      }

      else
      {
         for ( int cc = 0; cc < ksolutes; cc++ )
         {
            if ( cutsols.contains( cc ) )  continue;

            sim_vals.solutes[ kk++ ]  = sim_vals.solutes[ cc ];
         }
      }

      if ( kk != nsolutes )
      {
         qDebug() << "KK!=NSOLUTES:  kk" << kk << "nsolutes" << nsolutes
                  << "ksolutes" << ksolutes
                  << "count_cut" << count_cut << cutsols.count();
      }
DbgLv(1)<< " norm cuts for #solutes=" << ksolutes << ":  count_cut" << count_cut;
   }

   if ( tikreg  &&  ( nsolutes != ksolutes ) )
   {  // For regularization and norm-tolerance change in solutes, redo A
      narows       = ntotal + nsolutes;
      int ja       = 0;
      int ka       = 0;

      for ( int cc = 0; cc < nsolutes; cc++ )
      {
         // Copy simulation point row values
         for ( int aa = 0; aa < ntotal; aa++ )
         {
            nnls_a[ ka++ ] = nnls_a[ ja++ ];
         }

         // Rebuild alpha-diagonal part of row
         for ( int aa = 0; aa < nsolutes; aa++ )
         {
            nnls_a[ka++] = (T) ( ( aa == cc ) ? alphad : 0.0 );
         }

         // Bump past old alpha-diagonal rows of input
         ja          += ksolutes;
      }
   }

   nsolutes = banddthr ? ksols : nsolutes;

   if ( signal_wanted  &&  kstep > 0 )  // If signals and steps done, report
      emit work_progress( kstep );

   if ( abort ) return;

#if 0
   /////////////////////////////////////////////////////
   // Build the nsolutes x nsolutes angles vector
   /////////////////////////////////////////////////////
   int nangles  = nsolutes * nsolutes;
   double angle = 0.0;
   QVector< double > angles( nangles, 0.0 );
   double* mav  = nnls_a.data();
   for( int ii = 0; ii < nsolutes; ii++ )
   {  // Compute angles for this column compared to ones beyond it
      double* av1  = mav + ( ii * narows );
      int aa       = ii * nsolutes + ii + 1;
      for ( int jj = ii + 1; jj < nsolutes; jj++, aa++ )
      {
         double* av2  = mav + ( jj * narows );
         angle        = angle_vectors( av1, av2, ntotal );
         angles[ aa ] = angle;
      }
   }
   // Fill in angles in lower half that are already computed
   for( int ii = 1; ii < nsolutes; ii++ )
   {  // Copy angles for columns before this one
      for ( int jj = 0; jj < ii; jj++ )
      {
         int aa       = ii * nsolutes + jj;
         int aa1      = jj * nsolutes + ii;
         angles[ aa ] = angles[ aa1 ];
      }
   }
   // Now print all the angles
   int aa       = 0;
   double afact = 180.0 / M_PI;
   for( int ii = 0; ii < nsolutes; ii++ )
   {  // Print the angles for solute ii
      qDebug() << thrnrank << "w:ANGL: row=" << ii
               << "s=" << ( sim_vals.solutes[ ii ].s * 1e+13 )
               << "k=" << sim_vals.solutes[ ii ].k
               << "nsol=" << nsolutes;
      QString arow( " angles=" );
      for ( int jj = 0; jj < nsolutes; jj++ )
      {  // Compose each angle value string for each column of the row
         double aval  = angles[ aa++ ] * afact;
         arow        += QString::asprintf( "%6.1f", aval );
      }
      qDebug() << thrnrank << "w:ANGL:" << arow;
   }
#endif


   int kstodo   = nsolutes / 50;          // Set steps count for NNLS
   kstodo       = qMax( kstodo, 2 );
DbgLv(1) << "   CR:200  rss now" << US_Memory::rss_now() << "thrn" << thrnrank;
//DebugTime("BEG:clcr-cn");
//------------------------------------------
//Check linear independence of nnls_a matrix
//------------------------------------------
DbgLv(1)<<"subha_nnls_a size: " << nnls_a.size() << nscans << npoints << "nsolutes=" << nsolutes;
//------------------------------------------

if ( calc_ti || calc_ri )
{ // Compute concentrations with TI and/or RI noise algebraically removed
   if ( abort )
   {
      return;
   }
   DbgLv( 1 ) << "  noise NNLS: noisflag" << noisflag << "nscans npoints" << dscans << dpoints << "nsolutes narows" << nsolutes
              << narows;

   int nnlsrc = 0;

   if ( noise_means )
   { // The columns of A are projected already
      noise_means->project_b( nnls_b.data() );
      nnlsrc = solve_projected(
         *noise_means, nsolutes, narows, nnls_a, nnls_b, nnls_x, tinvec, rinvec, &abort, &last_active_, lease.options() );
   }
   else
   {
      nnlsrc =
         nnls_noise( noisflag, dscans, dpoints, nsolutes, narows, nnls_a, nnls_b, nnls_x, tinvec, rinvec, &abort, &last_active_ );
   }

   if ( nnlsrc == 1 )
   { // Iteration limit:  concentrations are feasible, but not optimal
      DbgLv( 0 ) << "CR: *WARNING* NNLS iteration limit reached, nsolutes narows" << nsolutes << narows;
   }

   if ( nnlsrc == 2 )
   {
      DbgLv( 0 ) << "CR: *WARNING* NNLS failed due to invalid dimensions, nsolutes dscans dpoints narows" << nsolutes << dscans
                 << dpoints << narows;
   }

   if ( abort )
   {
      return;
   }

   if ( signal_wanted )
   { // Report noise and NNLS steps done
      emit work_progress( sq( nsolutes ) / 10 + kstodo );
   }
} // End tinoise and/or rinoise calculation

   else
   {  // No TI or RI noise
      if ( abort ) return;
      DbgLv( 2 ) << "   CR:210  rss now" << US_Memory::rss_now() << "thrn" << thrnrank;

      const bool save_ab        = ( ASave != nullptr && BSave != nullptr );
      const bool save_ab_before = save_ab && std::is_same<T, double>::value && !US_Nnls::preserves_inputs();

      if ( save_ab )
      {
         narows = tikreg ? ( ntotal + nsolutes ) : ntotal;
         navals = narows * nsolutes;
         nnls_a.resize( navals );
         if ( save_ab_before )
         {
            sv_nnls_a = as_doubles( nnls_a );
            sv_nnls_b = as_doubles( nnls_b );
            DbgLv( 1 ) << "no_ti_or_ri: CR: sv_nnls_a size" << sv_nnls_a.size() << nnls_a.size();
         }
      }

      if ( nsolutes > 0 )
      {
         //DebugTime("BEG:clcr-nl");
         int nnlsrc = US_Nnls::solve( nnls_a.data(),
                                      narows,
                                      narows,
                                      nsolutes,
                                      nnls_b.data(),
                                      nnls_x.data(),
                                      nullptr,
                                      nullptr,
                                      nullptr,
                                      nullptr,
                                      0,
                                      &abort,
                                      lease.options() );
         if ( nnlsrc == 0 )
         {
            for ( int cc = 0; cc < nsolutes; cc++ )
            {
               if ( nnls_x[cc] > T( 0 ) )
               {
                  last_active_.append( cc );
               }
            }
         }
         //DebugTime("END:clcr-nl");

         if ( nnlsrc == 1 )
         { // Iteration limit:  concentrations are feasible, but not optimal
            DbgLv( 0 ) << "CR: *WARNING* NNLS iteration limit reached, nsolutes narows" << nsolutes << narows;
         }

         DbgLv( 2 ) << "   CR:211  rss now" << US_Memory::rss_now() << "thrn" << thrnrank;
         if ( lim_offs > 1 && ( thrnrank == 1 || thrnrank == 11 ) )
         {
            DbgLv( 1 ) << "CR: narows nsolutes" << narows << nsolutes;
            DbgLv( 1 ) << "CR:  a0 a1 b0 b1" << nnls_a[0] << nnls_a[1] << nnls_b[0] << nnls_b[1];
         }
      }

      if ( abort ) return;

      if ( save_ab && !save_ab_before )
      { // Save after solve (moving when T == double) so peak RSS stays 1x A
         move_or_convert_doubles( sv_nnls_a, nnls_a );
         move_or_convert_doubles( sv_nnls_b, nnls_b );
         DbgLv( 1 ) << "no_ti_or_ri: CR: sv_nnls_a size" << sv_nnls_a.size() << nnls_a.size();
      }

      if ( signal_wanted )
         emit work_progress( kstodo );     // Report no-noise NNLS steps done
      // Note:  ti_noise and ri_noise are already zero

   }  // End of core calculations

   last_nsolutes_  = nsolutes;
   sim_vals.maxrss = US_Memory::rss_max( sim_vals.maxrss );
//DbgLv(1) << "   CR:na  rss now,max" << US_Memory::rss_now() << sim_vals.maxrss;
DbgLv(1) << "   CR:na  rss now,max" << US_Memory::rss_now() << sim_vals.maxrss
 << &sim_vals;

lease.end(); // (nnls_a)
nnls_b.clear();
//DebugTime("END:clcr-nn");

DbgLv(1) << "CR: kstodo" << kstodo;
   if ( abort ) return;

   // Size simulation data and initialize concentrations to zero
   int kscans = 0;
   int jscan  = 0;

   for ( int ee = offset; ee < lim_offs; ee++ )
   {
      US_DataIO::RawData tdata;      // Init temp sim data with edata's grid
      US_AstfemMath::initSimData( tdata, data_sets[ ee ]->run_data, 0.0 );

      int nscans  = tdata.scanData.size();
      kscans     += nscans;
      sim_vals.sim_data.scanData.resize( kscans );

      if ( ee == offset )
      {
         sim_vals.sim_data = tdata;   // Init (first) dataset sim data
         jscan += nscans;
      }
      else
      {
         for ( int ss = 0; ss < nscans; ss++ )
         {  // Append zeroed-scans sim_data for multiple data sets
DbgLv(1) << "CR:     ss jscan" << ss << jscan << "ee kscans nscans" << ee << kscans << nscans;
            sim_vals.sim_data.scanData[ jscan++ ] = tdata.scanData[ ss ];
         }
      }
DbgLv(2) << "   CR:221  rss now" << US_Memory::rss_now() << "thrn" << thrnrank;
   }

if( lim_offs>1&&( thrnrank==1||thrnrank==11 ) )
 DbgLv(1) << "CR:       jscan kscans" << jscan << kscans;

   // This is a little tricky.  The simulations structure was created above
   // in a loop that alternates experiments with each solute.  In the loop
   // below, the simulation structure alters that order to group all solutes
   // for each experiment together

if(thrnrank==1) DbgLv(1) << "CR: nsolutes" << nsolutes;
if( lim_offs>1&&( thrnrank==1||thrnrank==11 ) ) DbgLv(1) << "CR: nsolutes" << nsolutes;

   for ( int cc = 0; cc < nsolutes; cc++ )
   {
      double soluval = nnls_x[ cc ];  // Computed concentration, this solute
      if(thrnrank==1) DbgLv(1) << "CR: cc soluval" << cc << soluval;
      if(lim_offs>1&&(thrnrank==1||thrnrank==11)) DbgLv(1) << "CR: cc soluval" << cc << soluval;

      if ( soluval > 0.0 )
      {  // If concentration non-zero, need to sum in simulation data
if( lim_offs>1&&(thrnrank==1||thrnrank==11) )
 DbgLv(1) << "CR: cc soluval" << cc << soluval << "cc-old" << usesols[cc];
         int scnx    = 0;
         int sim_ix  = usesols[ cc ] * dataset_count;

         if ( simcache != 0 )
         { // Keep the simulations of a surviving solute in the cache
            int sim_lx = qMin( sim_ix + dataset_count, (int) simkeys.size() );

            for ( int jx = sim_ix; jx < sim_lx; jx++ )
            {
               simcache->store_sim( simkeys[jx], rawsims[jx], true );
            }
         }
if(soluval>1.0)
 DbgLv(1) << thrnrank << ": SOLUVAL" << soluval << "cc" << cc << "sim_ix" << sim_ix
  << "ksol nsol" << ksolutes << nsolutes;

         for ( int ee = offset; ee < lim_offs; ee++, sim_ix++ )
         {
            // Input sims (ea.dset, ea.solute); out sims (sum.solute, ea.dset)
//            int sim_ix  = cc * dataset_count + ee - offset;
            const US_SimCache::Sim* idata   = &simulations[sim_ix];
            US_DataIO::RawData*     sdata = &sim_vals.sim_data;
            int nscans  = idata->scanCount();
            int npoints = idata->pointCount();
if(lim_offs>1&&(thrnrank==1||thrnrank==11))
 DbgLv(1) << "CR:    ee sim_ix np ns scnx" << ee << sim_ix << npoints << nscans << scnx;
if(soluval>1.0)
 DbgLv(1) << thrnrank << ":  SOLUVAL>1  ee nscans npoints" << ee << nscans << npoints
  << "idatamm" << idata->value(nscans/2,npoints/2);

            for ( int ss = 0; ss < nscans; ss++, scnx++ )
            {
               double* sv = sdata->scanData[scnx].rvalues.data();

               if ( idata->is_float() )
               { // (Floats convert exactly:  the same sums as from doubles)
                  const float* iv = idata->fscan( ss );

                  for ( int rr = 0; rr < npoints; rr++ )
                  {
                     sv[rr] += ( soluval * (double) iv[rr] );
                  }
               }
               else
               {
                  const double* iv = idata->dscan( ss );

                  for ( int rr = 0; rr < npoints; rr++ )
                  {
                     sv[rr] += ( soluval * iv[rr] );
                  }
               }
            }
DbgLv(2) << "   CR:231  rss now" << US_Memory::rss_now() << "thrn" << thrnrank;
//*DEBUG*
int ss=nscans/2;
int rr=npoints/2;
if ( thrnrank==1 )
{
 DbgLv(1) << "CR:   scnx ss rr" << scnx << ss << rr;
 if( use_zsol )
 {
DbgLv(1) << "CR:     x y z" << sim_vals.zsolutes[cc].x*1.0e+13
 << sim_vals.zsolutes[cc].y << sim_vals.zsolutes[cc].z << "sval" << soluval
 << "idat sdat" << idata->value(ss,rr) << sdata->value(ss,rr);
  if ( soluval>100.0 )
  {
   double drval=0.0; double dmax=0.0; double dsum=0.0;
   for ( int ss=0;ss<nscans;ss++ )
   {
    for ( int rr=0; rr<npoints; rr++ )
     { drval=idata->value(ss,rr); dmax=qMax(dmax,drval); dsum+=drval; }
   }
DbgLv(1) << "CR:B x y" << sim_vals.zsolutes[cc].x*1.0e+13
 << sim_vals.zsolutes[cc].y << "sval" << soluval << "amax asum" << dmax << dsum;
  }
 }
 else
 {
DbgLv(1) << "CR:     s k v" << sim_vals.solutes[cc].s*1.0e+13
 << sim_vals.solutes[cc].k << sim_vals.solutes[cc].v << "sval" << soluval
 << "idat sdat" << idata->value(ss,rr) << sdata->value(ss,rr);
  if ( soluval>100.0 )
  {
   double drval=0.0; double dmax=0.0; double dsum=0.0;
   for ( int ss=0;ss<nscans;ss++ )
   {
    for ( int rr=0; rr<npoints; rr++ )
    { drval=idata->value(ss,rr); dmax=qMax(dmax,drval); dsum+=drval; }
   }
DbgLv(1) << "CR:B s k" << sim_vals.solutes[cc].s*1.0e+13
 << sim_vals.solutes[cc].k << "sval" << soluval << "amax asum" << dmax << dsum;
  }
 }
}
//*DEBUG*
         }
      }
   }
   QVector<double> rmsds( dataset_count );
   QVector<int> kntva( dataset_count );
   double variance   = 0.0;
   int    tinoffs    = 0;
   int    rinoffs    = 0;
   int    ktotal     = 0;
   int    scnx       = 0;
   int    kdsx       = 0;
   US_DataIO::RawData*     sdata = &sim_vals.sim_data;
   US_DataIO::RawData*     resid = &sim_vals.residuals;
   sim_vals.residuals            =  sim_vals.sim_data;
DbgLv(2) << "   CR:301  rss now" << US_Memory::rss_now() << "thrn" << thrnrank;

   // Calculate residuals and rmsd values
   for ( int ee = offset; ee < lim_offs; ee++, kdsx++ )
   {
      DataSet*                dset  = data_sets[ ee ];
      US_DataIO::EditedData*  edata = banddthr ? &wdata : &dset->run_data;
      int    npoints   = edata->pointCount();
      int    nscans    = edata->scanCount();
      int    kntcs     = 0;
      double varidset  = 0.0;

      const double*           tiv = tinvec.constData() + tinoffs;

      for ( int ss = 0; ss < nscans; ss++, scnx++ )
      {  // Create residuals dset:  exp - sim - noise(s)
         const double* ev  = edata->scanData.at( ss ).rvalues.constData();
         const double* sv  = sdata->scanData.at( scnx ).rvalues.constData();
         double*       rv  = resid->scanData[scnx].rvalues.data();
         double        riv = rinvec[ss + rinoffs];

         for ( int rr = 0; rr < npoints; rr++ )
         {
            double resval = ev[rr] - sv[rr] - tiv[rr] - riv;
            rv[rr]        = resval;

            double r2    = sq( resval );
            variance    += r2;
            varidset    += r2;
            kntcs++;
         }
      }

      rmsds[ kdsx ]  = varidset;          // Variance for a data set
      kntva[ kdsx ]  = kntcs;
      ktotal        += kntcs;
      tinoffs       += npoints;
      rinoffs       += nscans;
DbgLv(1) << "CR: kdsx variance" << kdsx << varidset << variance;
   }

   sim_vals.variances.resize( dataset_count );
   variance         /= (double)ktotal;    // Total sets variance
   sim_vals.variance = variance;
   int kk    = 0;

   for ( int ee = offset; ee < lim_offs; ee++ )
   {  // Scale variances for each data set
      sim_vals.variances[ kk ] = rmsds[ kk ] / (double)( kntva[ kk ] );
DbgLv(1) << "CR:     kk variance" <<  sim_vals.variances[kk];
      kk++;
   }

   // Store solutes for return
   kk        = 0;

   if ( use_zsol )
   {  // Use xyZ type solutes
      for ( int cc = 0; cc < nsolutes; cc++ )
      {
         if ( nnls_x[ cc ] > 0.0 )
         {  // Store solutes with non-zero concentrations
            sim_vals.zsolutes[ cc ].c = nnls_x[ cc ];
            sim_vals.zsolutes[ kk++ ] = sim_vals.zsolutes[ cc ];
         }
      }
   }
   else
   {  // Use old type solutes
      for ( int cc = 0; cc < nsolutes; cc++ )
      {
         if ( nnls_x[ cc ] > 0.0 )
         {  // Store solutes with non-zero concentrations
            sim_vals.solutes[ cc ].c = nnls_x[ cc ];
            sim_vals.solutes[ kk++ ] = sim_vals.solutes[ cc ];
         }
      }
   }
DbgLv(2) << "   CR:310  rss now" << US_Memory::rss_now() << "thrn" << thrnrank;

   // Truncate solutes at non-zero count
DbgLv(1) << "CR: out solutes size" << kk;

   if ( use_zsol )
   {
      sim_vals.zsolutes.resize( qMax( kk, 1 ) );
      if ( kk == 0 )
      {
         sim_vals.zsolutes[0].c = 0.0;
      }
DbgLv(1) << "CR:   jj solute-c" << 0 << sim_vals.zsolutes[0].c;
DbgLv(1) << "CR:   jj solute-c" << 1 << (kk>1?sim_vals.zsolutes[1].c:0.0);
DbgLv(1) << "CR:   jj solute-c" << kk-2 << (kk>1?sim_vals.zsolutes[kk-2].c:0.0);
DbgLv(1) << "CR:   jj solute-c" << kk-1 << (kk>0?sim_vals.zsolutes[kk-1].c:0.0);
   }
   else
   {
      sim_vals.solutes.resize( qMax( kk, 1 ) );
      if ( kk == 0 )
      {
         sim_vals.solutes[0].c = 0.0;
      }
DbgLv(1) << "CR:   jj solute-c" << 0 << sim_vals.solutes[0].c;
DbgLv(1) << "CR:   jj solute-c" << 1 << (kk>1?sim_vals.solutes[1].c:0.0);
DbgLv(1) << "CR:   jj solute-c" << kk-2 << (kk>1?sim_vals.solutes[kk-2].c:0.0);
DbgLv(1) << "CR:   jj solute-c" << kk-1 << (kk>0?sim_vals.solutes[kk-1].c:0.0);
   }
   if ( abort ) return;
   //double sum3 = 0.0;
   // Fill noise objects with any calculated vectors
   if ( calc_ti )
   {
      sim_vals.ti_noise << tinvec;
      //double sum2 = 0.0,nnls_ti_norm = 0.0;
      //for ( int i = 0; i <  sim_vals.ti_noise.size(); i++ )
      //    sum2 +=  pow ( sim_vals.ti_noise[i],2.0 );
      //sum3 = sqrt ( sum2 );
      //nnls_ti_norm +=  sum3;
//DbgLv(1)<<"nnls_ti_norm" <<  nnls_ti_norm;
   }

   if ( calc_ri )
   {
      sim_vals.ri_noise << rinvec;
      //double sum3 = 0.0,nnls_ri_norm;
      //for ( int i = 0; i <  sim_vals.ri_noise.size(); i++ )
      //    sum3 +=  pow ( sim_vals.ri_noise[i],2.0 );
      //nnls_ri_norm = sqrt ( sum3 );
//DbgLv(1)<<"nnls_ri_norm" <<  nnls_ri_norm;
   }

   // Compute and return the xnorm-squared value of concentrations
   const int nnls_nsols = nsolutes;
   nsolutes = ( use_zsol ) ? sim_vals.zsolutes.size()
                           : sim_vals.solutes.size();
DbgLv(1) << "CR:     nsolutes" << nsolutes;
   double xnorm = 0.0;
   for ( int jj = 0; jj < nsolutes; jj++ )
   {
      double cval = use_zsol ? sim_vals.zsolutes[ jj ].c
                             : sim_vals.solutes [ jj ].c;
      xnorm      += sq( cval );
   }
DbgLv(2) << "   CR:320  rss now" << US_Memory::rss_now() << "thrn" << thrnrank;

   sim_vals.xnormsq = xnorm;
DbgLv(1) << "CR:       xnormsq" << xnorm;

DbgLv(1) << "ASave=" << ASave << "BSave=" << BSave;

   // If specified, return the A and B matrices (with or without padding)
   if ( ASave != NULL  &&  BSave != NULL )
   {
DbgLv(1) << "entering for saving";
if ( nnls_nsols == 0 )
{
   ASave->clear();
   ( *BSave ) = sv_nnls_b;
}
else if ( padAB )
{ // Return A and B with padding for regularization
   if ( tikreg )
   { // If regularization was used, return A and B with padding intact
      ( *ASave ) = sv_nnls_a;
      ( *BSave ) = sv_nnls_b;
   }

   else
   { // If no regularization, return A and B with padding added
      ASave->clear();
      BSave->clear();
      int kk = 0;

      for ( int cc = 0; cc < nsolutes; cc++ )
      { // Save and pad A matrix, a column at a time
         for ( int jj = 0; jj < ntotal; jj++ )
         { // Save an A column
            ( *ASave ) << sv_nnls_a[kk++];
         }

         for ( int jj = 0; jj < nsolutes; jj++ )
         {
            ( *ASave ) << 0.0; // Pad an A column (zeroes for now)
         }
      }

      for ( int jj = 0; jj < ntotal; jj++ )
      { // Save the B matrix (vector)
         ( *BSave ) << sv_nnls_b[jj];
      }

      for ( int cc = 0; cc < nsolutes; cc++ )
      {
         ( *BSave ) << 0.0; // Pad the B vector with zeroes
      }
   }

   // If we are doing padding, it is in preparation for regularization.
   // So, if any noise was calculated, it should be added to the
   // B vector.
   if ( calc_ri || calc_ti )
   {
      int nscans  = data_sets[0]->run_data.scanCount();
      int npoints = data_sets[0]->run_data.pointCount();
      int kk      = 0;

      for ( int ss = 0; ss < nscans; ss++ )
      {
         double rinoi = calc_ri ? rinvec[ss] : 0.0;

         for ( int rr = 0; rr < npoints; rr++ )
         {
            double tinoi = calc_ti ? tinvec[rr] : 0.0;
            ( *BSave )[kk++] += ( tinoi + rinoi );
         }
      }
   }
}

      else
      {  // Return A and B without any regularization padding
         if ( tikreg )
         {  // If regularization was used, remove padding
            ASave->clear();
            BSave->clear();
            int    kk    = 0;

            for ( int cc = 0; cc < nsolutes; cc++ )
            {
               for ( int jj = 0; jj < ntotal; jj++ )
               {  // Save an A column
                  (*ASave) << sv_nnls_a[ kk++ ];
               }

               kk  += nsolutes;    // Bump past regularization padding
            }

            for ( int jj = 0; jj < ntotal; jj++ )
            {  // Save the B matrix (vector)
               (*BSave) << sv_nnls_b[ jj ];
            }
         }

         else
         {  // If no regularization, return A and B as they are
            (*ASave)     = sv_nnls_a;
            (*BSave)     = sv_nnls_b;
DbgLv(1) << "CR: ASv: sv_nnls_a size" << sv_nnls_a.size() << ASave->size();
         }
      }
   }
DbgLv(2) << "   CR:777  rss now" << US_Memory::rss_now() << "thrn" << thrnrank;

DebugTime("END:calcres");

   return;
}

// Set abort flag
void US_SolveSim::abort_work()
{
   abort.store( true, std::memory_order_relaxed );
}

// Compute concentrations by NNLS with TI and/or RI noise algebraically removed
template <class T>
static int nnls_noise_t( const int                noisflag,
                         const QVector<int>&      nscans,
                         const QVector<int>&      npoints,
                         const int                nsolutes,
                         const int                narows,
                         QVector<T>&              nnls_a,
                         QVector<T>&              nnls_b,
                         QVector<T>&              nnls_x,
                         QVector<double>&         tinvec,
                         QVector<double>&         rinvec,
                         const std::atomic<bool>* abort_flag,
                         QVector<int>*            out_active = nullptr )
{
   if ( out_active != nullptr )
   {
      out_active->clear();
   }
   // Also with no columns, and before the inputs are changed
   if ( abort_flag && abort_flag->load( std::memory_order_relaxed ) )
   {
      return 3;
   }

   // Project data and simulations onto the complement of the noise
   //  subspace (data rows only)
   NoiseMeans means( noisflag, nscans, npoints, nsolutes );
   means.project_b( nnls_b.data() );

   for ( int cc = 0; cc < nsolutes; cc++ )
   {
      /* Quit, Return code doesn't matter since calling function also returns without reading anything*/
      if ( abort_flag && abort_flag->load( std::memory_order_relaxed ) )
      {
         return 3;
      }
      means.project_column( nnls_a.data() + static_cast<size_t>( cc ) * narows, cc );
   }

   return solve_projected( means, nsolutes, narows, nnls_a, nnls_b, nnls_x, tinvec, rinvec, abort_flag, out_active );
}

int US_SolveSim::nnls_noise( const int                noisflag,
                             const QVector<int>&      nscans,
                             const QVector<int>&      npoints,
                             const int                nsolutes,
                             const int                narows,
                             QVector<double>&         nnls_a,
                             QVector<double>&         nnls_b,
                             QVector<double>&         nnls_x,
                             QVector<double>&         tinvec,
                             QVector<double>&         rinvec,
                             const std::atomic<bool>* abort_flag,
                             QVector<int>*            out_active )
{
   return nnls_noise_t(
      noisflag, nscans, npoints, nsolutes, narows, nnls_a, nnls_b, nnls_x, tinvec, rinvec, abort_flag, out_active );
}

// (A, B and the concentrations in float precision)
int US_SolveSim::nnls_noise( const int                noisflag,
                             const QVector<int>&      nscans,
                             const QVector<int>&      npoints,
                             const int                nsolutes,
                             const int                narows,
                             QVector<float>&          nnls_a,
                             QVector<float>&          nnls_b,
                             QVector<float>&          nnls_x,
                             QVector<double>&         tinvec,
                             QVector<double>&         rinvec,
                             const std::atomic<bool>* abort_flag,
                             QVector<int>*            out_active )
{
   return nnls_noise_t(
      noisflag, nscans, npoints, nsolutes, narows, nnls_a, nnls_b, nnls_x, tinvec, rinvec, abort_flag, out_active );
}

// Variance and concentrations of a few solutes from the normal equations
bool US_SolveSim::calc_variance_normal( int offset, int dataset_count, Simulation& sim_vals )
{
   int nsolutes = sim_vals.solutes.size();
   int lim_offs = offset + dataset_count;

   if ( nsolutes < 1 || sim_vals.zsolutes.size() > 0 || sim_vals.noisflag != 0 || sim_vals.alpha != 0.0 || banddthr )
   {
      return false;
   }

   for ( int ee = offset; ee < lim_offs; ee++ )
   {
      const DataSet* dset = data_sets[ee];

      if ( dset->solute_type != 0 || dset->simparams.tsobj == nullptr || dset->simparams.sim_speed_prof.count() < 1 )
      {
         return false;
      }
   }

   const Cutoffs cutoffs = read_cutoffs();

   dbg_level  = sim_vals.dbg_level;
   dbg_timing = sim_vals.dbg_timing;
   std::sort( sim_vals.solutes.begin(), sim_vals.solutes.end() );
   dskeys.clear();

   // Per data set:  b'b, c = A'b and G = A'A (upper triangle, row-major)
   const int                   ngram = nsolutes * nsolutes;
   QVector<double>             btb( dataset_count, 0.0 );
   QVector<double>             cvec( dataset_count * nsolutes, 0.0 );
   QVector<double>             gram( dataset_count * ngram, 0.0 );
   QVector<int>                npts( dataset_count, 0 );
   QVector<US_SimCache::Sim>   sims( nsolutes * dataset_count );
   QVector<QByteArray>         simkeys( nsolutes * dataset_count );
   QVector<const double*>      sv( nsolutes );
   QVector<double>             svrows; // Scan readings of float-form simulations
   US_Model                    model;
   model.components.resize( 1 );

   for ( int ee = offset; ee < lim_offs; ee++ )
   {
      int                    kd      = ee - offset;
      DataSet*               dset    = data_sets[ee];
      US_DataIO::EditedData* edata   = &dset->run_data;
      int                    nscans  = edata->scanCount();
      int                    npoints = edata->pointCount();
      double                 odlim   = edata->ODlimit;
      npts[kd]                       = nscans * npoints;

      for ( int cc = 0; cc < nsolutes; cc++ )
      { // Simulate each solute (standard s,k with constant vbar), as calc_residuals
         if ( abort )
         {
            return false;
         }

         US_Model::SimulationComponent& comp = model.components[0];
         comp                                = US_Model::SimulationComponent();
         comp.s                              = 0.0;
         comp.D                              = 0.0;
         comp.mw                             = 0.0;
         comp.f                              = 0.0;
         comp.f_f0                           = 0.0;
         comp.vbar20                         = dset->vbar20;
         set_comp_attr( comp, sim_vals.solutes[cc], ATTR_S );
         set_comp_attr( comp, sim_vals.solutes[cc], ATTR_K );
         model.update_coefficients();
         comp.s /= dset->s20w_correction;
         comp.D /= dset->D20w_correction;

         simkeys[kd * nsolutes + cc] = simulate( model, dset, edata, sims[kd * nsolutes + cc] );
      }

      if ( abort )
      { // Includes a failed simulation:  do not fit with it
         return false;
      }

      double* gm  = gram.data() + kd * ngram;
      double* cv  = cvec.data() + kd * nsolutes;
      double  bsq = 0.0;
      svrows.resize( static_cast<qsizetype>( nsolutes ) * npoints );

      for ( int ss = 0; ss < nscans; ss++ )
      {
         const double* ev = edata->scanData.at( ss ).rvalues.constData();

         for ( int cc = 0; cc < nsolutes; cc++ )
         {
            const US_SimCache::Sim& sim = sims[kd * nsolutes + cc];

            if ( sim.is_float() )
            { // The scan's readings as doubles (exactly)
               const float* fv  = sim.fscan( ss );
               double*      row = svrows.data() + static_cast<qsizetype>( cc ) * npoints;

               for ( int rr = 0; rr < npoints; rr++ )
               {
                  row[rr] = fv[rr];
               }

               sv[cc] = row;
            }
            else
            {
               sv[cc] = sim.dscan( ss );
            }
         }

         double bsqs = 0.0; // Per scan (pairwise-style summation)

         for ( int rr = 0; rr < npoints; rr++ )
         {
            if ( ev[rr] >= odlim )
            { // OD limit substitutions:  only calc_residuals handles them
               return false;
            }

            bsqs += sq( ev[rr] );
         }

         bsq += bsqs;

         for ( int ii = 0; ii < nsolutes; ii++ )
         {
            const double* ai = sv[ii];
            double        ci = 0.0;

            for ( int rr = 0; rr < npoints; rr++ )
            {
               ci += ai[rr] * ev[rr];
            }

            cv[ii] += ci;

            for ( int jj = ii; jj < nsolutes; jj++ )
            {
               const double* aj  = sv[jj];
               double        gij = 0.0;

               for ( int rr = 0; rr < npoints; rr++ )
               {
                  gij += ai[rr] * aj[rr];
               }

               gm[ii * nsolutes + jj] += gij;
            }
         }
      }

      btb[kd] = bsq;
   }

   // Totals over data sets;  drop columns whose norm is below the cutoff
   QVector<double> gtot( ngram, 0.0 );
   QVector<double> ctot( nsolutes, 0.0 );
   double          btot = 0.0;
   int             ntot = 0;

   for ( int kd = 0; kd < dataset_count; kd++ )
   {
      for ( int kk = 0; kk < ngram; kk++ )
      {
         gtot[kk] += gram[kd * ngram + kk];
      }

      for ( int cc = 0; cc < nsolutes; cc++ )
      {
         ctot[cc] += cvec[kd * nsolutes + cc];
      }

      btot += btb[kd];
      ntot += npts[kd];
   }

   QVector<int> use; // Indexes of used solutes

   for ( int cc = 0; cc < nsolutes; cc++ )
   {
      const double norm_a2 = gtot[cc * nsolutes + cc];
      const bool   keep    = cutoffs.use_legacy_norm
                                ? ( sqrt( norm_a2 ) >= cutoffs.norm_cut )
                                : ( cutoffs.rms_cut <= 0.0 || ( ntot > 0 && sqrt( norm_a2 / (double) ntot ) >= cutoffs.rms_cut ) );
      if ( keep )
      {
         use << cc;
      }
   }

   const int       nuse = use.size();
   QVector<double> xx( nsolutes, 0.0 );

   if ( nuse > 0 )
   { // Cholesky G = R'R (R upper triangular, column-major for nnls), R'd = c
      QVector<double> rr( static_cast<qsizetype>( nuse ) * nuse, 0.0 );
      QVector<double> dd( nuse, 0.0 );
      QVector<double> xu( nuse, 0.0 );
      const double    RCOND = 1.0e-10; // Minimum pivot^2 / diagonal

      for ( int jj = 0; jj < nuse; jj++ )
      {
         for ( int ii = 0; ii <= jj; ii++ )
         {
            double sum = gtot[use[ii] * nsolutes + use[jj]];

            for ( int kk = 0; kk < ii; kk++ )
            {
               sum -= rr[kk + ii * nuse] * rr[kk + jj * nuse];
            }

            if ( ii < jj )
            {
               rr[ii + jj * nuse] = sum / rr[ii + ii * nuse];
            }
            else
            {
               double gjj = gtot[use[jj] * nsolutes + use[jj]];

               if ( !( sum > RCOND * gjj ) )
               { // (Nearly) dependent columns:  use the QR path
                  return false;
               }

               rr[jj + jj * nuse] = sqrt( sum );
            }
         }
      }

      for ( int ii = 0; ii < nuse; ii++ )
      { // Forward substitution R'd = c
         double sum = ctot[use[ii]];

         for ( int kk = 0; kk < ii; kk++ )
         {
            sum -= rr[kk + ii * nuse] * dd[kk];
         }

         dd[ii] = sum / rr[ii + ii * nuse];
      }

      int nnlsrc =
         US_Math2::nnls( rr.data(), nuse, nuse, nuse, dd.data(), xu.data(), nullptr, nullptr, nullptr, nullptr, 0, &abort );

      if ( nnlsrc != 0 || abort )
      {
         return false;
      }

      for ( int ii = 0; ii < nuse; ii++ )
      {
         xx[use[ii]] = xu[ii];
      }
   }

   // Variances:  b'b - 2x'c + x'Gx  (G upper triangle)
   auto quad = [&]( const double* gm, const double* cv, double bsq )
   {
      double xgx = 0.0;
      double xc  = 0.0;

      for ( int ii = 0; ii < nsolutes; ii++ )
      {
         if ( xx[ii] == 0.0 )
         {
            continue;
         }

         xc += xx[ii] * cv[ii];
         xgx += sq( xx[ii] ) * gm[ii * nsolutes + ii];

         for ( int jj = ii + 1; jj < nsolutes; jj++ )
         {
            xgx += 2.0 * xx[ii] * xx[jj] * gm[ii * nsolutes + jj];
         }
      }

      return qMax( 0.0, bsq - 2.0 * xc + xgx );
   };

   sim_vals.variances.resize( dataset_count );

   for ( int kd = 0; kd < dataset_count; kd++ )
   {
      sim_vals.variances[kd] = quad( gram.constData() + kd * ngram, cvec.constData() + kd * nsolutes, btb[kd] ) / (double) npts[kd];
   }

   sim_vals.variance = quad( gtot.constData(), ctot.constData(), btot ) / (double) ntot;

   // Solutes with non-zero concentrations
   int kk = 0;

   for ( int cc = 0; cc < nsolutes; cc++ )
   {
      if ( xx[cc] > 0.0 )
      {
         sim_vals.solutes[cc].c = xx[cc];
         sim_vals.solutes[kk++] = sim_vals.solutes[cc];
      }
   }

   sim_vals.solutes.resize( kk );

   if ( simcache != nullptr )
   { // Keep the simulations of surviving solutes in the cache
      for ( int cc = 0; cc < nsolutes; cc++ )
      {
         if ( xx[cc] > 0.0 )
         {
            for ( int kd = 0; kd < dataset_count; kd++ )
            {
               simcache->store_sim( simkeys[kd * nsolutes + cc], sims[kd * nsolutes + cc], true );
            }
         }
      }
   }

   return true;
}

// Simulate a single-component model for a data set (simulation data
//  initialized to the experiment grid), or get the simulation from the cache.
//  A cache hit skips US_Astfem_RSA::calculate and so its side effects on
//  dset->simparams (timestate load, speed_step expansion, the sim flag);
//  nothing after the simulation in calc_residuals may depend on them.
//  With simfloat the simulation is in float form (rounded), shared with any
//  cache in float mode:  neither a hit nor a store copies its readings.
QByteArray US_SolveSim::simulate( US_Model& model, DataSet* dset, US_DataIO::EditedData* edata, US_SimCache::Sim& sim )
{
   QByteArray simkey;

   if ( simcache != 0 )
   {
      // Data set key, renewed if the simulator changed the parameters
      const SIMPARAMS& sparms = dset->simparams;
      DsetKey*         dskey  = 0;

      for ( int kk = 0; kk < dskeys.size(); kk++ )
      {
         if ( dskeys[kk].dset == dset && dskeys[kk].edata == edata )
         {
            dskey = &dskeys[kk];
            break;
         }
      }

      if ( dskey == 0 )
      {
         dskeys << DsetKey();
         dskey        = &dskeys.last();
         dskey->dset  = dset;
         dskey->edata = edata;
      }

      if ( dskey->key.isEmpty() || dskey->tsobj != sparms.tsobj || dskey->nspeeds != sparms.speed_step.size() ||
           dskey->nsimprofs != sparms.sim_speed_prof.size() || dskey->sim != sparms.sim )
      {
         dskey->tsobj     = sparms.tsobj;
         dskey->nspeeds   = sparms.speed_step.size();
         dskey->nsimprofs = sparms.sim_speed_prof.size();
         dskey->sim       = sparms.sim;
         dskey->key       = simcache->dataset_key_memo( sparms, *edata );
      }

      simkey = US_SimCache::sim_key( dskey->key, model.components[0] );

      if ( simcache->fetch_sim( simkey, sim ) )
      {
         return simkey;
      }
   }

   // Initialize simulation data with the experiment's grid
   //  (kept between simulations:  with a block store its readings are copied)
   US_DataIO::RawData& simdat = sim_work;
   US_AstfemMath::initSimData( simdat, *edata, 0.0 );

   US_Astfem_RSA astfem_rsa( model, dset->simparams );

   astfem_rsa.set_debug_flag( dbg_level );

   const int rc = astfem_rsa.calculate( simdat );

   if ( rc < 0 )
   { // A failed solve leaves the simulation unusable (all zero):  neither
      //  cache it nor fit with it.  Stop the work and flag the failure.
      DbgLv( 0 ) << "US_SolveSim::simulate: w" << thrnrank << "the simulation failed (" << rc << ") -- stopping the fit";
      sim_failed.store( true, std::memory_order_relaxed );
      abort.store( true, std::memory_order_relaxed );
      return QByteArray();
   }

   // Float form (rounded to float precision, as a cache in float mode stores
   //  it) or double form (in a block of the cache's store or shared)
   sim = US_SimCache::Sim::from_raw( simdat, simfloat, ( simcache != nullptr ) ? simcache->block_store() : nullptr );

   if ( simcache != 0 && rc == 0 )
   {
      simcache->store_sim( simkey, sim, false );
   }

   return simkey;
}

// After a stop:  if a simulation failed, mark the results invalid, so that
//  they cannot be taken for a fit.  The failure comes before calc_residuals
//  sizes the variances, so they are sized here:  one per data set.
void US_SolveSim::mark_failed_solve( Simulation& sim_vals, int dataset_count )
{
   if ( sim_failed.load( std::memory_order_relaxed ) )
   {
      sim_vals.variance = qQNaN();
      sim_vals.variances.fill( qQNaN(), dataset_count );
   }
}

bool US_SolveSim::solve_failed() const
{
   return sim_failed.load( std::memory_order_relaxed );
}

// Debug message with thread/processor number and elapsed time value
void US_SolveSim::DebugTime( QString mtext )
{
   if ( dbg_timing )
   {
      qDebug() << "w" << thrnrank << "TM:" << mtext
               << startCalc.msecsTo( QDateTime::currentDateTime() ) / 1000.0;
   }
}

// Band forming:  hold a simulation within the thresholds, as the double
//  values the readings give (the simulation as computed stays unchanged,
//  for the cache);  return flag if all-zero.  The thresholded simulation is
//  in double form, also with "SimFloat=on":  band-forming fits keep the
//  task's simulations in double memory (only the cache holds floats).
bool US_SolveSim::threshold_sim( US_SimCache::Sim& sim )
{
   US_DataIO::RawData simdat;
   sim.to_raw( simdat );

   const bool allzero = data_threshold( &simdat, zerothr, linethr, maxod, mfactor );
   sim                = US_SimCache::Sim::from_raw( simdat, false );
   return allzero;
}

// Modify amplitude of data by thresholds and return flag if all-zero result
bool US_SolveSim::data_threshold( US_DataIO::RawData* sdata,
      double zerothr, double linethr, double maxod, double mfactor )
{
   int    nnzro   = 0;
   int    nzset   = 0;
   int    nntrp   = 0;
   int    nclip   = 0;
   int    npoints = sdata->pointCount();
   int    nscans  = sdata->scanCount();
   double clipout = mfactor * maxod;
   double thrfact = mfactor / (double)( linethr - zerothr );
double maxs=0.0;
double maxsi=0.0;

   for ( int ss = 0; ss < nscans; ss++ )
   {
      for ( int rr = 0; rr < npoints; rr++ )
      {
         double avalue = sdata->value( ss, rr );
maxsi=qMax(maxsi,avalue);

         if ( avalue < zerothr )
         {  // Less than zero threshold:  set to zero
            avalue        = 0.0;
            nzset++;
         }

         else if ( avalue < linethr )
         {  // Between zero and linear threshold:  set to interpolated value
            avalue       *= ( ( avalue - zerothr ) * thrfact );
            nntrp++;
         }

         else if ( avalue < maxod )
         {  // Under maximum OD:  set to factor times input
            avalue       *= mfactor;
         }

         else
         {  // Over maximum OD;  set to factor times maximum
            avalue        = clipout;
            nclip++;
         }

         if ( avalue != 0.0 )
            nnzro++;
maxs=qMax(maxs,avalue);

         sdata->setValue( ss, rr, avalue );
      }
   }

   int lownnz = qRound( minnzsc * (double)( nscans * npoints ) );
   nnzro      = ( nnzro < lownnz ) ? 0 : nnzro;
DbgLv(1) << "  CR:THR: nnzro zs nt cl" << nnzro << nzset << nntrp << nclip;
//if(nnzro>0) {DbgLv(1) << "CR:THR: maxs" << maxs << maxsi << "mfact" << mfactor;}
//else        {DbgLv(1) << "CR:THz: maxs" << maxs << nnzro << "mfact" << mfactor;}

   return ( nnzro == 0 );
}

// Modify amplitude by thresholds and flag if all-zero (for experiment data)
bool US_SolveSim::data_threshold( US_DataIO::EditedData* edata,
      double zerothr, double linethr, double maxod, double mfactor )
{
   int    nnzro   = 0;
   int    npoints = edata->pointCount();
   int    nscans  = edata->scanCount();
   double clipout = mfactor * maxod;
   double thrfact = mfactor / (double)( linethr - zerothr );

   for ( int ss = 0; ss < nscans; ss++ )
   {
      for ( int rr = 0; rr < npoints; rr++ )
      {
         double avalue = edata->value( ss, rr );

         if ( avalue < zerothr )
         {  // Less than zero threshold:  set to zero
            avalue        = 0.0;
         }

         else if ( avalue < linethr )
         {  // Between zero and linear threshold:  set to interpolated value
            avalue       *= ( ( avalue - zerothr ) * thrfact );
         }

         else if ( avalue < maxod )
         {  // Under maximum OD:  set to factor times input
            avalue       *= mfactor;
         }

         else
         {  // Over maximum OD;  set to factor times maximum
            avalue        = clipout;
         }

         if ( avalue != 0.0 )
            nnzro++;

         edata->setValue( ss, rr, avalue );
      }
   }

   return ( nnzro == 0 );
}

// Set a model component attribute value
void US_SolveSim::set_comp_attr( US_Model::SimulationComponent& component,
      US_Solute& solute, int attr_type )
{
   switch ( attr_type )
   {
      default:
      case ATTR_S:          // Sedimentation Coefficient
         component.s      = solute.s;
         break;
      case ATTR_K:          // Frictional Ratio
         component.f_f0   = solute.k;
         break;
      case ATTR_W:          // Molecular Weight
         component.mw     = solute.d;
         break;
      case ATTR_V:          // Partial Specific Volume (vbar)
         component.vbar20 = solute.v;
         break;
      case ATTR_D:          // Diffusion Coefficient
         component.D      = solute.d;
         break;
      case ATTR_F:          // Frictional Coefficient
         component.f      = solute.d;
         break;
   }
}

//-----------------------------------------
// Subroutine to find angle between vectors
//-----------------------------------------
double US_SolveSim::angle_vectors( QVector<double>& v1, QVector<double>& v2, int nn )
{
   double angle = 0.0;
   double sum1  = 0.0;
   double sum2  = 0.0;
   double sum3  = 0.0;

   for ( int ii = 0; ii < nn; ii++ )
   {
      sum1        += ( v1[ ii ] * v2[ ii ] );
      sum2        += ( v1[ ii ] * v1[ ii ] );
      sum3        += ( v2[ ii ] * v2[ ii ] );
   }

   sum1         = ( sum1 != 0.0 ) ? sum1 : 1e-20;
   sum2         = ( sum2 != 0.0 ) ? sum2 : 1e-20;
   angle        = acos( sum1 / ( sqrt( sum2 ) * sqrt( sum3 ) ) );
DbgLv(1)<<"angle between two vectors: " << angle  << "sum1="<< sum1 <<"sum2="<< sum2 << "sum3=" <<  sum3;
   return angle;
}

double US_SolveSim::angle_vectors( double* v1, double* v2, int nn )
{
   double angle = 0.0;
   double sum1  = 0.0;
   double sum2  = 0.0;
   double sum3  = 0.0;

   for ( int ii = 0; ii < nn; ii++ )
   {
      sum1        += ( v1[ ii ] * v2[ ii ] );
      sum2        += ( v1[ ii ] * v1[ ii ] );
      sum3        += ( v2[ ii ] * v2[ ii ] );
   }

   sum1         = ( sum1 != 0.0 ) ? sum1 : 1e-20;
   sum2         = ( sum2 != 0.0 ) ? sum2 : 1e-20;
   angle        = acos( sum1 / ( sqrt( sum2 ) * sqrt( sum3 ) ) );
DbgLv(1)<<"angle between two vectors: " << angle  << "sum1="<< sum1 <<"sum2="<< sum2 << "sum3=" <<  sum3;
   return angle;
}

