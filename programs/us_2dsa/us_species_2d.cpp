//! \file us_species_2d.cpp
//! \brief Per-species analysis of a 2DSA fit:  how much of the signal of each
//!        fitted species is absorbed by the fitted TI/RI noise.

#include "us_species_2d.h"

#include <algorithm>
#include <cmath>

namespace US_Species2D
{

void center( QVector<double>& x, int nscans, int npoints, int noisf )
{
   if ( nscans <= 0 || npoints <= 0 || x.size() != nscans * npoints )
   {
      return;
   }

   if ( ( noisf & 2 ) != 0 )
   { // RI: subtract each scan's mean over radius
      const double inv_np = 1.0 / (double) npoints;

      for ( int ss = 0; ss < nscans; ss++ )
      {
         double* row  = x.data() + ss * npoints;
         double  mean = 0.0;

         for ( int rr = 0; rr < npoints; rr++ )
         {
            mean += row[rr];
         }

         mean *= inv_np;

         for ( int rr = 0; rr < npoints; rr++ )
         {
            row[rr] -= mean;
         }
      }
   }

   if ( ( noisf & 1 ) != 0 )
   { // TI: subtract each radial point's mean over scans
      const double    inv_ns = 1.0 / (double) nscans;
      QVector<double> means( npoints, 0.0 );

      for ( int ss = 0; ss < nscans; ss++ )
      {
         const double* row = x.constData() + ss * npoints;

         for ( int rr = 0; rr < npoints; rr++ )
         {
            means[rr] += row[rr];
         }
      }

      for ( int rr = 0; rr < npoints; rr++ )
      {
         means[rr] *= inv_ns;
      }

      for ( int ss = 0; ss < nscans; ss++ )
      {
         double* row = x.data() + ss * npoints;

         for ( int rr = 0; rr < npoints; rr++ )
         {
            row[rr] -= means[rr];
         }
      }
   }
}

void noise_shares( const QVector<double>& y, int nscans, int npoints, int noisf, QVector<double>& ti, QVector<double>& ri )
{
   ti.fill( 0.0, qMax( 0, npoints ) );
   ri.fill( 0.0, qMax( 0, nscans ) );

   if ( nscans <= 0 || npoints <= 0 || y.size() != nscans * npoints )
   {
      return;
   }

   if ( ( noisf & 2 ) != 0 )
   { // RI share: per-scan mean of Y
      const double inv_np = 1.0 / (double) npoints;

      for ( int ss = 0; ss < nscans; ss++ )
      {
         const double* row = y.constData() + ss * npoints;
         double        sum = 0.0;

         for ( int rr = 0; rr < npoints; rr++ )
         {
            sum += row[rr];
         }

         ri[ss] = sum * inv_np;
      }
   }

   if ( ( noisf & 1 ) != 0 )
   { // TI share: per-radius mean over scans of (Y - ri)
      const double inv_ns = 1.0 / (double) nscans;

      for ( int ss = 0; ss < nscans; ss++ )
      {
         const double* row  = y.constData() + ss * npoints;
         const double  rval = ri[ss];

         for ( int rr = 0; rr < npoints; rr++ )
         {
            ti[rr] += ( row[rr] - rval );
         }
      }

      for ( int rr = 0; rr < npoints; rr++ )
      {
         ti[rr] *= inv_ns;
      }
   }
}

double cancel_percent( const QVector<double>& a, int nscans, int npoints, int noisf )
{
   if ( nscans <= 0 || npoints <= 0 || a.size() != nscans * npoints )
   {
      return qQNaN();
   }

   double norm2 = 0.0;

   for ( double v : a )
   {
      norm2 += v * v;
   }

   if ( norm2 <= 0.0 )
   {
      return qQNaN();
   }

   if ( ( noisf & 3 ) == 0 )
   {
      return 0.0;
   }

   QVector<double> ca = a;
   center( ca, nscans, npoints, noisf );

   double cnorm2 = 0.0;

   for ( double v : ca )
   {
      cnorm2 += v * v;
   }

   return qBound( 0.0, 100.0 * ( 1.0 - cnorm2 / norm2 ), 100.0 );
}

double rms( const QVector<double>& x )
{
   if ( x.isEmpty() )
   {
      return 0.0;
   }

   double s2 = 0.0;

   for ( double v : x )
   {
      s2 += v * v;
   }

   return std::sqrt( s2 / (double) x.size() );
}

US_Species2DStats analyze( const QVector<double>& a,
                           double                 conc,
                           const QVector<double>& resid,
                           const QVector<double>& ti_fit,
                           const QVector<double>& ri_fit,
                           int                    nscans,
                           int                    npoints,
                           int                    noisf )
{
   US_Species2DStats st;
   const int         ntot = nscans * npoints;

   if ( nscans <= 0 || npoints <= 0 || a.size() != ntot )
   {
      return st;
   }

   const double cpct = cancel_percent( a, nscans, npoints, noisf );

   if ( std::isnan( cpct ) )
   {
      return st;
   }

   st.valid      = true;
   st.conc       = conc;
   st.cancel_pct = cpct;

   QVector<double> y( ntot );

   for ( int ii = 0; ii < ntot; ii++ )
   {
      y[ii] = conc * a[ii];
   }

   QVector<double> y_vis = y;
   center( y_vis, nscans, npoints, noisf );

   QVector<double> y_can( ntot );

   for ( int ii = 0; ii < ntot; ii++ )
   {
      y_can[ii] = y[ii] - y_vis[ii];
   }

   st.signal_rms  = rms( y );
   st.cancel_rms  = rms( y_can );
   st.visible_rms = rms( y_vis );

   QVector<double> ti_sh;
   QVector<double> ri_sh;
   noise_shares( y, nscans, npoints, noisf, ti_sh, ri_sh );

   if ( ( noisf & 1 ) != 0 )
   {
      st.ti_rms         = rms( ti_sh );
      double ti_fit_rms = rms( ti_fit );
      st.ti_rel         = ( ti_fit_rms > 0.0 ) ? ( st.ti_rms / ti_fit_rms ) : 0.0;
   }

   if ( ( noisf & 2 ) != 0 )
   {
      st.ri_rms         = rms( ri_sh );
      double ri_fit_rms = rms( ri_fit );
      st.ri_rel         = ( ri_fit_rms > 0.0 ) ? ( st.ri_rms / ri_fit_rms ) : 0.0;
   }

   if ( resid.size() == ntot )
   {
      double s2 = 0.0;

      for ( int ii = 0; ii < ntot; ii++ )
      {
         double v = resid[ii] + y_vis[ii];
         s2 += v * v;
      }

      st.rmsd_without = std::sqrt( s2 / (double) ntot );
   }

   return st;
}

QVector<double> unit_simulation( US_SolveSim::DataSet&               dset,
                                 const US_Solute&                    sol,
                                 int                                 thrn,
                                 US_SimCache*                        cache,
                                 std::function<void( US_SolveSim* )> active )
{
   US_SolveSim::DataSet         dwk = dset;
   QList<US_SolveSim::DataSet*> dl;
   dl << &dwk;

   US_SolveSim ss( dl, thrn, false );

   if ( cache != nullptr )
   {
      ss.set_sim_cache( cache );
   }

   if ( active )
   {
      active( &ss );
   }

   US_SolveSim::Simulation sv;
   sv.solutes      = { sol };
   sv.solutes[0].c = 0.0;
   sv.noisflag     = 0;
   sv.dbg_level    = 0;

   QVector<double> av;
   QVector<double> bv;
   ss.calc_residuals( 0, 1, sv, false, &av, &bv );

   if ( active )
   {
      active( nullptr );
   }

   const int ntot = dwk.run_data.scanCount() * dwk.run_data.pointCount();

   if ( ss.solve_failed() || ntot <= 0 || av.size() != ntot )
   {
      return QVector<double>();
   }

   return av;
}

QString y_attr_label( int solute_type )
{
   int attr_y = 1; // f/f0

   if ( solute_type == 1 )
   {
      attr_y = 3; // vbar
   }
   else if ( solute_type == 2 )
   {
      attr_y = 4; // D
   }
   else if ( solute_type > 9 )
   {
      attr_y = ( solute_type >> 3 ) & 7;
   }

   switch ( attr_y )
   {
      case 0:
         return QStringLiteral( "s" );
      case 1:
         return QStringLiteral( "f/f0" );
      case 2:
         return QStringLiteral( "MW" );
      case 3:
         return QStringLiteral( "vbar" );
      case 4:
         return QStringLiteral( "D" );
      case 5:
         return QStringLiteral( "f" );
      default:
         return QStringLiteral( "f/f0" );
   }
}

double y_attr_value( const US_Solute& sol, int solute_type )
{
   int attr_y = 1;

   if ( solute_type == 1 )
   {
      attr_y = 3;
   }
   else if ( solute_type == 2 )
   {
      attr_y = 4;
   }
   else if ( solute_type > 9 )
   {
      attr_y = ( solute_type >> 3 ) & 7;
   }

   switch ( attr_y )
   {
      case 0:
         return sol.s * 1.0e+13;
      case 1:
         return sol.k;
      case 2:
      case 4:
      case 5:
         return sol.d;
      case 3:
         return sol.v;
      default:
         return sol.k;
   }
}

} // namespace US_Species2D

namespace
{

class SpeciesSimWorker : public QThread
{
   public:
      SpeciesSimWorker( const US_SolveSim::DataSet&     dset,
                        const QVector<US_Solute>&       sols,
                        int                             noisf,
                        bool                            keepcols,
                        std::shared_ptr<US_SimCache>    cache,
                        int                             nscans,
                        int                             npoints,
                        int                             thrn,
                        std::atomic<int>&               next_idx,
                        std::atomic<bool>&              aborted,
                        QMutex&                         actmutex,
                        QList<US_SolveSim*>&            actives,
                        QVector<double>&                pcts,
                        QVector<QVector<double>>&       cols,
                        QMutex&                         progmutex,
                        int&                            done_count,
                        std::function<void( int, int )> on_progress ) :
          dset( dset ),
          sols( sols ),
          noisf( noisf ),
          keepcols( keepcols ),
          cache( std::move( cache ) ),
          nscans( nscans ),
          npoints( npoints ),
          thrn( thrn ),
          next_idx( next_idx ),
          aborted( aborted ),
          actmutex( actmutex ),
          actives( actives ),
          pcts( pcts ),
          cols( cols ),
          progmutex( progmutex ),
          done_count( done_count ),
          on_progress( std::move( on_progress ) )
      {
      }

   protected:
      void run() override
      {
         const int nsol = sols.size();

         while ( !aborted.load() )
         {
            const int idx = next_idx.fetch_add( 1 );

            if ( idx >= nsol )
            {
               break;
            }

            US_SolveSim::DataSet dwk = dset;
            US_SolveSim*         cur = nullptr;

            QVector<double>      col = US_Species2D::unit_simulation( dwk,
                                                                 sols[idx],
                                                                 thrn,
                                                                 cache.get(),
                                                                 [&]( US_SolveSim* ss )
                                                                 {
                                                                    QMutexLocker lk( &actmutex );

                                                                    if ( ss != nullptr )
                                                                    {
                                                                       cur = ss;
                                                                       actives.append( ss );

                                                                       if ( aborted.load() )
                                                                       {
                                                                          ss->abort_work();
                                                                       }
                                                                    }
                                                                    else if ( cur != nullptr )
                                                                    {
                                                                       actives.removeAll( cur );
                                                                       cur = nullptr;
                                                                    }
                                                                 } );

            if ( aborted.load() )
            {
               break;
            }

            pcts[idx] = US_Species2D::cancel_percent( col, nscans, npoints, noisf );

            if ( keepcols )
            {
               cols[idx] = std::move( col );
            }

            int done_now = 0;
            {
               QMutexLocker lk( &progmutex );
               done_now = ++done_count;
            }

            if ( on_progress )
            {
               on_progress( done_now, nsol );
            }
         }
      }

   private:
      const US_SolveSim::DataSet&     dset;
      const QVector<US_Solute>&       sols;
      int                             noisf;
      bool                            keepcols;
      std::shared_ptr<US_SimCache>    cache;
      int                             nscans;
      int                             npoints;
      int                             thrn;
      std::atomic<int>&               next_idx;
      std::atomic<bool>&              aborted;
      QMutex&                         actmutex;
      QList<US_SolveSim*>&            actives;
      QVector<double>&                pcts;
      QVector<QVector<double>>&       cols;
      QMutex&                         progmutex;
      int&                            done_count;
      std::function<void( int, int )> on_progress;
};

} // namespace

US_SpeciesSim2D::US_SpeciesSim2D( const US_SolveSim::DataSet&  dset,
                                  const QVector<US_Solute>&    solutes,
                                  int                          noisf,
                                  bool                         keep,
                                  std::shared_ptr<US_SimCache> cache,
                                  QObject*                     parent ) :
    QThread( parent ),
    dataset( dset ),
    sols( solutes ),
    noisf( noisf ),
    keepcols( keep ),
    simcache( std::move( cache ) ),
    nscans( dset.run_data.scanData.size() ),
    npoints( dset.run_data.xvalues.size() ),
    aborted( false )
{
}

US_SpeciesSim2D::~US_SpeciesSim2D()
{
   request_abort();
   wait();
}

void US_SpeciesSim2D::request_abort()
{
   aborted.store( true );
   QMutexLocker lk( &actmutex );

   for ( US_SolveSim* ss : actives )
   {
      if ( ss != nullptr )
      {
         ss->abort_work();
      }
   }
}

void US_SpeciesSim2D::run()
{
   const int nsol = sols.size();
   pcts.fill( qQNaN(), nsol );
   cols.clear();

   if ( keepcols )
   {
      cols.resize( nsol );
   }

   if ( nsol == 0 || nscans <= 0 || npoints <= 0 )
   {
      return;
   }

   const int        nthr = qBound( 1, QThread::idealThreadCount(), nsol );
   std::atomic<int> next_idx( 0 );
   QMutex           progmutex;
   int              done_count = 0;

   auto             notify = [this]( int done, int total ) { emit progress( done, total ); };

   if ( nthr == 1 )
   {
      for ( int idx = 0; idx < nsol && !aborted.load(); idx++ )
      {
         US_SolveSim::DataSet dwk = dataset;
         US_SolveSim*         cur = nullptr;

         QVector<double>      col = US_Species2D::unit_simulation( dwk,
                                                              sols[idx],
                                                              1,
                                                              simcache.get(),
                                                              [&]( US_SolveSim* ss )
                                                              {
                                                                 QMutexLocker lk( &actmutex );

                                                                 if ( ss != nullptr )
                                                                 {
                                                                    cur = ss;
                                                                    actives.append( ss );

                                                                    if ( aborted.load() )
                                                                    {
                                                                       ss->abort_work();
                                                                    }
                                                                 }
                                                                 else if ( cur != nullptr )
                                                                 {
                                                                    actives.removeAll( cur );
                                                                    cur = nullptr;
                                                                 }
                                                              } );

         if ( aborted.load() )
         {
            break;
         }

         pcts[idx] = US_Species2D::cancel_percent( col, nscans, npoints, noisf );

         if ( keepcols )
         {
            cols[idx] = std::move( col );
         }

         emit progress( idx + 1, nsol );
      }

      return;
   }

   QList<SpeciesSimWorker*> workers;
   workers.reserve( nthr );

   for ( int ii = 0; ii < nthr; ii++ )
   {
      auto* wrk = new SpeciesSimWorker( dataset,
                                        sols,
                                        noisf,
                                        keepcols,
                                        simcache,
                                        nscans,
                                        npoints,
                                        ii + 1,
                                        next_idx,
                                        aborted,
                                        actmutex,
                                        actives,
                                        pcts,
                                        cols,
                                        progmutex,
                                        done_count,
                                        notify );
      workers << wrk;
      wrk->start();
   }

   for ( SpeciesSimWorker* wrk : workers )
   {
      wrk->wait();
      delete wrk;
   }
}
