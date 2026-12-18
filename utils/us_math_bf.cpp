//! \file us_math_bf.cpp
// Created by Lukas on 18.08.2022.
//
#include "us_math_bf.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

#include "us_bessel.h"
#include "us_constants.h"
#include "us_math2.h"
#include "us_settings.h"
#include <QMutex>
#include <QMutexLocker>
#include <algorithm>
#include <array>
#include <atomic>
#include <vector>

namespace
{
// A new cache id for each gradient object and each set of eigenvalues; ids are
//  never reused, so a thread's cache cannot be taken for another gradient
quint64 next_cache_id()
{
   static std::atomic<quint64> last_id{ 0 };
   return ++last_id;
}

quint64 bits( const double value )
{
   quint64 b;
   std::memcpy( &b, &value, sizeof( b ) );
   return b;
}

// A solute's density or viscosity increment at concentration c, from its
//  coefficients of sqrt(c), c, c^2, c^3 and c^4 (indices 1 to 5)
double solute_increment( const double* coeff, const double c, const double sqrt_c )
{
   return coeff[1] * sqrt_c + c * ( coeff[2] + c * ( coeff[3] + c * ( coeff[4] + c * coeff[5] ) ) );
}

// Add one gradient component at concentration c to a point of the gradient
void add_component( const US_CosedComponent& comp, const double c, double& dens, double& visc, double& conc )
{
   const double sqrt_c = sqrt( fabs( c ) );
   dens += solute_increment( comp.dens_coeff, c, sqrt_c );
   visc += solute_increment( comp.visc_coeff, c, sqrt_c );
   conc += c;
}

// True when the coefficients make the density or viscosity depend on the
//  concentration (indices 1 to 5; index 0 is the base buffer's value)
bool has_increment( const US_CosedComponent& comp )
{
   for ( int ii = 1; ii < 6; ii++ )
   {
      if ( comp.dens_coeff[ii] != 0.0 || comp.visc_coeff[ii] != 0.0 )
      {
         return true;
      }
   }
   return false;
}

// The solvers take a centerpiece angle of 0 for a sector of 2.5 degrees
double sector_angle( const double angle )
{
   return angle == 0.0 ? 2.5 : angle;
}

// True when a component differs between the layers: it needs the expansion
bool has_step( const QList<US_CosedComponent>& comps )
{
   return std::any_of( comps.constBegin(), comps.constEnd(), []( const US_CosedComponent& comp ) { return comp.conc != 0.0; } );
}

// True when a component's diffusion coefficient is finite and non-negative
bool has_valid_diffusion( const US_CosedComponent& comp )
{
   return std::isfinite( comp.d_coeff ) && comp.d_coeff >= 0.0;
}

bool has_valid_diffusion( const QList<US_CosedComponent>& comps )
{
   return std::all_of(
      comps.constBegin(), comps.constEnd(), []( const US_CosedComponent& comp ) { return has_valid_diffusion( comp ); } );
}

// Size bounds of one thread's cache for one gradient
const int max_rows = 4096; // ~14 kB each with 1750 eigenvalues
const int n_slots  = 2;    // gradients cached per thread
} // namespace

bool US_Math_BF::CosedPartition::needs_codiff() const
{
   return !upper_comps.isEmpty() || !lower_comps.isEmpty();
}

bool US_Math_BF::CosedPartition::needs_eigenvalues() const
{
   return has_step( upper_comps ) || has_step( lower_comps );
}

US_Math_BF::CosedPartition US_Math_BF::partition_cosed_components( const QList<US_CosedComponent>& comps )
{
   QMap<QString, US_CosedComponent> upper_cosed;
   QMap<QString, US_CosedComponent> lower_cosed;
   QMap<QString, US_CosedComponent> equal_cosed;
   CosedPartition                   part;
   if ( !US_Buffer::split_cosed_layers( comps, upper_cosed, lower_cosed, equal_cosed ) )
   {
      part.is_valid = false;
      return part;
   }
   for ( const US_CosedComponent& cc : std::as_const( upper_cosed ) )
   {
      if ( cc.s_coeff != 0.0 )
      {
         part.sed_comps << cc;
      }
      else
      {
         part.upper_comps << cc;
      }
   }
   for ( const US_CosedComponent& cc : std::as_const( lower_cosed ) )
   {
      if ( cc.s_coeff != 0.0 )
      {
         part.sed_comps << cc;
      }
      else if ( cc.d_coeff == 0.0 && cc.concentration_offset == 0.0 )
      {
         part.base_comps << cc;
      }
      else
      {
         part.lower_comps << cc;
      }
   }
   for ( const US_CosedComponent& cc : std::as_const( equal_cosed ) )
   {
      if ( cc.s_coeff != 0.0 )
      {
         part.sed_comps << cc;
         continue;
      }
      part.equal_comps << cc;
      if ( has_increment( cc ) )
      {
         // The same everywhere: a gradient entry without a step, on an offset
         US_CosedComponent uniform    = cc;
         uniform.overlaying           = true;
         uniform.concentration_offset = cc.conc;
         uniform.conc                 = 0.0;
         uniform.d_coeff              = 0.0;
         part.upper_comps << uniform;
      }
   }

   // Every component carries the base buffer's density and viscosity as
   //  coefficient 0: the base is their mean.  The increments of the other
   //  coefficients belong to the gradient
   const QList<US_CosedComponent>& base =
      !part.base_comps.isEmpty() ? part.base_comps : ( !part.equal_comps.isEmpty() ? part.equal_comps : comps );
   if ( !base.isEmpty() )
   {
      for ( const US_CosedComponent& cc : base )
      {
         part.base_density += cc.dens_coeff[0];
         part.base_viscosity += cc.visc_coeff[0];
      }
      part.base_density /= base.size();
      part.base_viscosity /= base.size();
   }
   return part;
}

//! One thread's caches for one gradient
struct US_Math_BF::Band_Forming_Gradient::ThreadCache
{
      quint64                         owner     = 0; //!< cache_id of the gradient these belong to
      quint64                         last_used = 0; //!< for replacing the least recently used slot
      //! Eigenfunction values R(beta_i, x) for all eigenvalues, one row per exact radius
      QHash<quint64, QVector<double>> rows;
      //! Time weights per gradient component and eigenvalue, for (decay_t, decay_cut)
      QVector<double>                 decay_w;
      quint64                         decay_t     = 0;
      quint64                         decay_cut   = 0;
      bool                            decay_valid = false;

      void                            reset( const quint64 id )
      {
         owner = id;
         rows.clear();
         decay_w.clear();
         decay_valid = false;
      }
};

US_Math_BF::Band_Forming_Gradient::ThreadCache& US_Math_BF::Band_Forming_Gradient::thread_cache() const
{
   // Per thread: no locking, and no thread ever writes another one's cache
   static thread_local ThreadCache caches[n_slots];
   static thread_local quint64     use_count = 0;
   use_count++;
   int oldest = 0;
   for ( int ii = 0; ii < n_slots; ii++ )
   {
      if ( caches[ii].owner == cache_id )
      {
         caches[ii].last_used = use_count;
         return caches[ii];
      }
      if ( caches[ii].last_used < caches[oldest].last_used )
      {
         oldest = ii;
      }
   }
   caches[oldest].reset( cache_id );
   caches[oldest].last_used = use_count;
   return caches[oldest];
}

double US_Math_BF::Band_Forming_Gradient::diffusion_scale( const double T )
{
   // D(T) / D(20 C) by Stokes-Einstein with the water model of
   //  US_Math2::data_correction():  (T / 293.15) * eta_w(20) / eta_w(T).
   //  eta_w(20) from the same model, so that D(20 C) is D20 exactly (the
   //  model gives 1.00157 cP, VISC_20W is 1.0016 cP)
   static const double visc_w20 = []()
   {
      double dens_w, visc_w;
      US_Math2::water_properties( 20.0, dens_w, visc_w );
      return visc_w;
   }();
   static thread_local double last_T     = std::numeric_limits<double>::quiet_NaN();
   static thread_local double last_scale = 1.0;
   const double               tc         = ( T > 260.0 ) ? T - K0 : T; // degrees C
   if ( !std::isfinite( tc ) )
   {
      return std::numeric_limits<double>::quiet_NaN();
   }
   if ( std::isnan( last_T ) || tc != last_T )
   {
      double dens_w, visc_w;
      US_Math2::water_properties( tc, dens_w, visc_w );
      const double scale = ( tc + K0 ) / K20 * visc_w20 / visc_w;
      if ( !std::isfinite( scale ) || !( scale > 0.0 ) )
      {
         return std::numeric_limits<double>::quiet_NaN();
      }
      last_scale = scale;
      last_T     = tc;
   }
   return last_scale;
}

double US_Math_BF::Band_Forming_Gradient::diffusion_time( const double t, const double T ) const
{
   // The recorded temperature history, where calculate_gradient() made one
   const int nh = dtime_t.size();
   if ( nh > 0 && t <= dtime_t[nh - 1] )
   {
      if ( t <= dtime_t[0] )
      {
         return dtime_S[0] * t / dtime_t[0];
      }
      // First recorded time >= t: dtime_t[0] < t <= dtime_t[nh-1] puts it in
      //  [1, nh-1] (upper_bound would give nh for t == the last time)
      const int    jj = static_cast<int>( std::lower_bound( dtime_t.constBegin(), dtime_t.constEnd(), t ) - dtime_t.constBegin() );
      const double ff = ( t - dtime_t[jj - 1] ) / ( dtime_t[jj] - dtime_t[jj - 1] );
      return dtime_S[jj - 1] + ff * ( dtime_S[jj] - dtime_S[jj - 1] );
   }
   // Otherwise (or beyond it) at the temperature given
   if ( nh > 0 )
   {
      return dtime_S[nh - 1] + diffusion_scale( T ) * ( t - dtime_t[nh - 1] );
   }
   return diffusion_scale( T ) * t;
}

bool US_Math_BF::Band_Forming_Gradient::has_valid_geometry() const
{
   if ( !std::isfinite( meniscus ) || !std::isfinite( bottom ) || !std::isfinite( overlay_volume ) ||
        !std::isfinite( cp_pathlen ) || !std::isfinite( cp_angle ) )
   {
      return false;
   }
   if ( !( cp_angle > 0.0 && cp_pathlen > 0.0 && meniscus > 0.0 && bottom > meniscus && overlay_volume >= 0.0 ) )
   {
      return false;
   }
   const double vol = M_PI * cp_pathlen * cp_angle / 360.0 * ( sq( bottom ) - sq( meniscus ) );
   return std::isfinite( vol ) && vol > 0.0 && overlay_volume < vol;
}

bool US_Math_BF::Band_Forming_Gradient::has_valid_diffusion() const
{
   return ::has_valid_diffusion( cosed_component ) && ::has_valid_diffusion( upper_comps ) &&
          ::has_valid_diffusion( lower_comps ) && ::has_valid_diffusion( base_comps );
}

bool US_Math_BF::Band_Forming_Gradient::has_overlay() const
{
   return overlay_volume > 0.0 && overlay_thickness > 0.0;
}

bool US_Math_BF::Band_Forming_Gradient::in_overlay( const double x ) const
{
   return has_overlay() && !( x > meniscus + overlay_thickness );
}

std::array<double, 3> US_Math_BF::Band_Forming_Gradient::stationary_contributions( const bool in_ov ) const
{
   double    dens_inc = 0.0;
   double    visc_inc = 0.0;
   double    conc     = 0.0;
   const int n_comp   = static_cast<int>( upper_comps.size() + lower_comps.size() );
   for ( int ci = 0; ci < n_comp; ci++ )
   {
      const US_CosedComponent& comp = gradient_comp( ci );
      if ( comp.conc != 0.0 && comp.d_coeff == 0.0 )
      {
         const double c = ( comp.overlaying == in_ov ) ? comp.conc + comp.concentration_offset : comp.concentration_offset;
         add_component( comp, c, dens_inc, visc_inc, conc );
      }
   }
   return std::array<double, 3>{ dens_inc, visc_inc, conc };
}

bool US_Math_BF::Band_Forming_Gradient::ensure_eigenvalues()
{
   if ( !has_valid_diffusion() )
   {
      return false;
   }
   if ( eigenvalues_ready.load( std::memory_order_acquire ) )
   {
      return true;
   }
   // One lock per gradient: lazy setups of different gradients do not wait for
   //  each other
   QMutexLocker locker( eigen_mutex.get() );
   if ( eigenvalues.isEmpty() && !compute_eigenvalues() )
   {
      return false;
   }
   const bool ready = !eigenvalues.isEmpty();
   eigenvalues_ready.store( ready, std::memory_order_release );
   return ready;
}

int US_Math_BF::Band_Forming_Gradient::modes_for( const double d_coeff, const double dtime ) const
{
   if ( eigenvalues.isEmpty() || !std::isfinite( d_coeff ) || d_coeff < 0.0 )
   {
      return 0;
   }
   if ( !( d_coeff * dtime > 0.0 ) || !std::isfinite( mode_cutoff ) || mode_cutoff <= 0.0 )
   {
      return static_cast<int>( eigenvalues.size() );
   }
   // The eigenvalues are sorted: keep those with d_coeff * dtime * beta^2 <= cutoff
   const double beta_max = std::sqrt( mode_cutoff / ( d_coeff * dtime ) );
   return static_cast<int>( std::upper_bound( eigenvalues.constBegin(), eigenvalues.constEnd(), beta_max ) -
                            eigenvalues.constBegin() );
}

int US_Math_BF::Band_Forming_Gradient::modes_at( const double dtime ) const
{
   if ( eigenvalues.isEmpty() )
   {
      return 0;
   }
   int       n_modes = 0;
   const int n_comp  = static_cast<int>( upper_comps.size() + lower_comps.size() );
   for ( int ci = 0; ci < n_comp; ci++ )
   {
      const US_CosedComponent& comp = gradient_comp( ci );
      if ( comp.conc != 0.0 && std::isfinite( comp.d_coeff ) && comp.d_coeff > 0.0 )
      {
         n_modes = qMax( n_modes, modes_for( comp.d_coeff, dtime ) );
      }
   }
   return n_modes;
}

int US_Math_BF::Band_Forming_Gradient::active_modes( const double t, const double T ) const
{
   return modes_at( diffusion_time( t, T ) );
}

bool US_Math_BF::Band_Forming_Gradient::needs_gradient() const
{
   return !upper_comps.isEmpty() || !lower_comps.isEmpty();
}

bool US_Math_BF::Band_Forming_Gradient::needs_eigenvalues() const
{
   if ( !has_overlay() )
   {
      return false;
   }
   return has_step( upper_comps ) || has_step( lower_comps );
}

const US_CosedComponent& US_Math_BF::Band_Forming_Gradient::gradient_comp( const int ci ) const
{
   const int n_upper = static_cast<int>( upper_comps.size() );
   return ( ci < n_upper ) ? upper_comps[ci] : lower_comps[ci - n_upper];
}

double US_Math_BF::Band_Forming_Gradient::initial_conc( const US_CosedComponent& comp, const double x ) const
{
   // The component's excess is in the overlay (when present) or in the lower solution
   return ( comp.overlaying == in_overlay( x ) ) ? comp.conc + comp.concentration_offset : comp.concentration_offset;
}

US_Math_BF::Band_Forming_Gradient::Band_Forming_Gradient( const double              m,
                                                          const double              b,
                                                          const double              band_loading,
                                                          QList<US_CosedComponent>& comps,
                                                          const double              pathlen,
                                                          const double              angle ) :
    meniscus( m ),
    bottom( b ),
    overlay_volume( band_loading ),
    cp_pathlen( pathlen ),
    cp_angle( sector_angle( angle ) ),
    cosed_component( comps )
{
   eigenvalues.clear();
   base_comps.clear();
   upper_comps.clear();
   lower_comps.clear();
   cache_id    = next_cache_id();
   eigen_mutex = std::make_shared<QMutex>();
   eigenvalues_ready.store( false, std::memory_order_relaxed );
   mode_cutoff       = 50.0;
   dbg_level         = US_Settings::us_debug();
   base_density      = 0.0;
   base_viscosity    = 0.0;
   overlay_thickness = 0.0;
   total_volume      = 0.0;
   lower_volume      = 0.0;
   Nx                = 0;
   dt                = 0.0;
   visc_bfg_data     = US_DataIO::RawData();
   dens_bfg_data     = US_DataIO::RawData();
   conc_bfg_data     = US_DataIO::RawData();
   if ( !has_valid_geometry() || !::has_valid_diffusion( comps ) )
   {
      is_empty = true;
      return;
   }
   const US_Math_BF::CosedPartition part = US_Math_BF::partition_cosed_components( comps );
   if ( !part.is_valid )
   {
      is_empty = true;
      return;
   }
   total_volume = M_PI * cp_pathlen * cp_angle / 360.0 * ( sq( bottom ) - sq( meniscus ) );
   if ( overlay_volume > 0.0 )
   {
      const double base = sq( meniscus ) + overlay_volume * 360.0 / ( cp_angle * cp_pathlen * M_PI );
      overlay_thickness = sqrt( base ) - meniscus;
      lower_volume      = M_PI * cp_pathlen * cp_angle / 360.0 * ( sq( bottom ) - sq( meniscus + overlay_thickness ) );
   }
   else
   {
      overlay_thickness = 0.0;
      lower_volume      = total_volume;
   }
   base_comps     = part.base_comps;
   upper_comps    = part.upper_comps;
   lower_comps    = part.lower_comps;
   base_density   = part.base_density;
   base_viscosity = part.base_viscosity;
   DbgLv( 1 ) << "Constructor BFG finished bc uc lc" << base_comps.count() << upper_comps.count() << lower_comps.count();
   DbgLv( 1 ) << "Constructor BFG finished bd bv" << base_density << base_viscosity << cp_angle;

   is_empty = false;
}

US_Math_BF::Band_Forming_Gradient::Band_Forming_Gradient( const US_Math_BF::Band_Forming_Gradient& bfg ) :
    meniscus( bfg.meniscus ),
    bottom( bfg.bottom ),
    overlay_volume( bfg.overlay_volume ),
    overlay_thickness( bfg.overlay_thickness ),
    cp_pathlen( bfg.cp_pathlen ),
    cp_angle( bfg.cp_angle ),
    cosed_component( bfg.cosed_component ),
    is_empty( bfg.is_empty ),
    base_comps( bfg.base_comps ),
    upper_comps( bfg.upper_comps ),
    lower_comps( bfg.lower_comps ),
    base_density( bfg.base_density ),
    base_viscosity( bfg.base_viscosity ),
    eigenvalues( bfg.eigenvalues ),
    pre_calc_betas( bfg.pre_calc_betas ),
    dens_bfg_data( bfg.dens_bfg_data ),
    visc_bfg_data( bfg.visc_bfg_data ),
    conc_bfg_data( bfg.conc_bfg_data ),
    simparms( bfg.simparms ),
    dt( bfg.dt ),
    cache_id( next_cache_id() ),
    eigen_mutex( std::make_shared<QMutex>() ),
    mode_cutoff( bfg.mode_cutoff ),
    dtime_t( bfg.dtime_t ),
    dtime_S( bfg.dtime_S ),
    eig_J1b( bfg.eig_J1b ),
    eig_Y1b( bfg.eig_Y1b ),
    total_volume( bfg.total_volume ),
    lower_volume( bfg.lower_volume ),
    Nx( bfg.Nx ),
    dbg_level( bfg.dbg_level )
{
   // cache_id is new rather than copied: the caches are per thread and per id
   eigenvalues_ready.store( !eigenvalues.isEmpty(), std::memory_order_release );
}

US_Math_BF::Band_Forming_Gradient& US_Math_BF::Band_Forming_Gradient::operator=( const US_Math_BF::Band_Forming_Gradient& bfg )
{
   if ( this == &bfg )
   {
      return *this;
   }
   is_empty          = bfg.is_empty;
   meniscus          = bfg.meniscus;
   bottom            = bfg.bottom;
   overlay_volume    = bfg.overlay_volume;
   overlay_thickness = bfg.overlay_thickness;
   cp_pathlen        = bfg.cp_pathlen;
   cp_angle          = bfg.cp_angle;
   cosed_component   = bfg.cosed_component;
   base_comps        = bfg.base_comps;
   upper_comps       = bfg.upper_comps;
   lower_comps       = bfg.lower_comps;
   base_density      = bfg.base_density;
   base_viscosity    = bfg.base_viscosity;
   eigenvalues       = bfg.eigenvalues;
   pre_calc_betas    = bfg.pre_calc_betas;
   dens_bfg_data     = bfg.dens_bfg_data;
   visc_bfg_data     = bfg.visc_bfg_data;
   conc_bfg_data     = bfg.conc_bfg_data;
   simparms          = bfg.simparms;
   Nx                = bfg.Nx;
   dt                = bfg.dt;
   dbg_level         = bfg.dbg_level;
   eig_J1b           = bfg.eig_J1b;
   eig_Y1b           = bfg.eig_Y1b;
   dtime_t           = bfg.dtime_t;
   dtime_S           = bfg.dtime_S;
   mode_cutoff       = bfg.mode_cutoff;
   total_volume      = bfg.total_volume;
   lower_volume      = bfg.lower_volume;
   cache_id          = next_cache_id(); // the caches are per thread and per id
   if ( !eigen_mutex )
   {
      eigen_mutex = std::make_shared<QMutex>();
   }
   eigenvalues_ready.store( !eigenvalues.isEmpty(), std::memory_order_release );
   return *this;
}

void US_Math_BF::Band_Forming_Gradient::load_data( const US_DataIO::RawData* dens,
                                                   const US_DataIO::RawData* visc,
                                                   const US_DataIO::RawData* conc )
{
   auto reset_invalid = [&]()
   {
      dens_bfg_data = US_DataIO::RawData();
      visc_bfg_data = US_DataIO::RawData();
      conc_bfg_data = US_DataIO::RawData();
      Nx            = 0;
      is_empty      = true;
      cache_id      = next_cache_id();
   };

   if ( dens == nullptr || visc == nullptr || conc == nullptr || !has_valid_diffusion() )
   {
      reset_invalid();
      return;
   }

   const int n_scans = static_cast<int>( dens->scanData.size() );
   const int n_pts   = static_cast<int>( dens->xvalues.size() );
   if ( n_scans == 0 || n_pts < 2 || !has_valid_geometry() )
   {
      reset_invalid();
      return;
   }
   if ( static_cast<int>( visc->scanData.size() ) != n_scans || static_cast<int>( conc->scanData.size() ) != n_scans ||
        static_cast<int>( visc->xvalues.size() ) != n_pts || static_cast<int>( conc->xvalues.size() ) != n_pts )
   {
      reset_invalid();
      return;
   }

   for ( int ii = 0; ii < n_pts; ii++ )
   {
      const double rx   = dens->xvalues[ii];
      const double rx_v = visc->xvalues[ii];
      const double rx_c = conc->xvalues[ii];
      if ( !std::isfinite( rx ) || !std::isfinite( rx_v ) || !std::isfinite( rx_c ) || rx_v != rx || rx_c != rx ||
           ( ii > 0 && !( rx > dens->xvalues[ii - 1] ) ) )
      {
         reset_invalid();
         return;
      }
   }

   for ( int ss = 0; ss < n_scans; ss++ )
   {
      const double sec   = dens->scanData[ss].seconds;
      const double sec_v = visc->scanData[ss].seconds;
      const double sec_c = conc->scanData[ss].seconds;
      if ( !std::isfinite( sec ) || !std::isfinite( sec_v ) || !std::isfinite( sec_c ) || sec_v != sec || sec_c != sec ||
           ( ss > 0 && !( sec > dens->scanData[ss - 1].seconds ) ) )
      {
         reset_invalid();
         return;
      }
      if ( dens->scanData[ss].rvalues.size() != n_pts || visc->scanData[ss].rvalues.size() != n_pts ||
           conc->scanData[ss].rvalues.size() != n_pts )
      {
         reset_invalid();
         return;
      }
   }

   dens_bfg_data = *dens;
   visc_bfg_data = *visc;
   conc_bfg_data = *conc;
   is_empty      = false;
   Nx            = n_pts;
   cache_id      = next_cache_id();
}


bool US_Math_BF::Band_Forming_Gradient::get_eigenvalues()
{
   QMutexLocker locker( eigen_mutex.get() );
   eigenvalues_ready.store( false, std::memory_order_relaxed );
   const bool ok = compute_eigenvalues();
   eigenvalues_ready.store( ok, std::memory_order_release );
   return ok;
}

bool US_Math_BF::Band_Forming_Gradient::compute_eigenvalues()
{
   if ( is_empty || !has_valid_geometry() || !has_valid_diffusion() )
   {
      eigenvalues.clear();
      pre_calc_betas.clear();
      eig_J1b.clear();
      eig_Y1b.clear();
      cache_id = next_cache_id();
      return false;
   }

   const double    beta_min  = 0.01;
   const double    beta_step = 0.01;
   const int       n_grid    = 500000; // beta = 0.01, 0.02, ..., 5000.00
   const int       max_iter  = 20;
   QVector<double> roots;

   // One evaluation per grid point; each sign change is refined by the secant
   //  method bracketed inside [x_lo, x_hi] with bisection fallback
   double          x_prev = 0.0;
   double          f_prev = 0.0;
   for ( int ii = 0; ii < n_grid; ii++ )
   {
      const double x = beta_min + ii * beta_step;
      const double f = US_Math_BF::transcendental_equation( x, meniscus, bottom );
      if ( !std::isfinite( f ) )
      {
         x_prev = x;
         f_prev = f;
         continue;
      }
      if ( std::fabs( f ) < GSL_DBL_EPSILON && x > 0.0 )
      {
         roots << x; // a root on the grid
      }
      if ( std::isfinite( f_prev ) && f_prev * f < 0.0 )
      {
         double x_lo = x_prev;
         double f_lo = f_prev;
         double x_hi = x;
         double f_hi = f;
         double x0   = x_lo;
         double f0   = f_lo;
         double x1   = x_hi;
         double f1   = f_hi;
         for ( int nn = 0; nn < max_iter; nn++ )
         {
            if ( ( x_hi - x_lo ) <= GSL_DBL_EPSILON * x_hi )
            {
               roots << 0.5 * ( x_lo + x_hi );
               break;
            }
            double x2 = ( f1 != f0 ) ? ( x1 - ( x1 - x0 ) * f1 / ( f1 - f0 ) ) : 0.5 * ( x_lo + x_hi );
            if ( !std::isfinite( x2 ) || !( x2 > x_lo && x2 < x_hi ) )
            {
               x2 = 0.5 * ( x_lo + x_hi );
               if ( x2 == x_lo || x2 == x_hi )
               {
                  roots << x2;
                  break;
               }
            }
            const double f2 = US_Math_BF::transcendental_equation( x2, meniscus, bottom );
            if ( !std::isfinite( f2 ) )
            {
               break;
            }
            if ( std::fabs( f2 ) <= GSL_DBL_EPSILON )
            {
               roots << x2;
               break;
            }
            if ( f_lo * f2 < 0.0 )
            {
               x_hi = x2;
               f_hi = f2;
            }
            else
            {
               x_lo = x2;
               f_lo = f2;
            }
            if ( f2 == f1 )
            {
               x0 = x_lo;
               f0 = f_lo;
               x1 = x_hi;
               f1 = f_hi;
            }
            else
            {
               x0 = x1;
               f0 = f1;
               x1 = x2;
               f1 = f2;
            }
         }
      }
      x_prev = x;
      f_prev = f;
   }

   // Sorted, and one root where two are closer than the grid can tell apart
   std::sort( roots.begin(), roots.end() );
   QVector<double> new_eigenvalues;
   for ( const double root : roots )
   {
      if ( new_eigenvalues.isEmpty() || root - new_eigenvalues.last() >= beta_step + beta_step / 10.0 )
      {
         new_eigenvalues << root;
      }
   }

   const int       n_eig = static_cast<int>( new_eigenvalues.size() );
   QVector<double> new_pre_calc_betas( n_eig );
   QVector<double> new_eig_J1b( n_eig );
   QVector<double> new_eig_Y1b( n_eig );
   const double    rd = meniscus + overlay_thickness;
   for ( int i = 0; i < n_eig; i++ )
   {
      const double beta = new_eigenvalues[i];
      double       J1b, Y1b, J1m, Y1m, J1rd, Y1rd;
      US_Bessel::j1y1( beta * bottom, J1b, Y1b );
      US_Bessel::j1y1( beta * meniscus, J1m, Y1m );
      US_Bessel::j1y1( beta * rd, J1rd, Y1rd );
      new_eig_J1b[i]        = J1b;
      new_eig_Y1b[i]        = Y1b;
      // norm * integral of the eigenfunction over the overlay layer, Eqs. (9)-(10)
      const double norm_val = ( M_PI * M_PI / 2.0 ) * sq( beta ) * sq( J1m ) / ( sq( J1m ) - sq( J1b ) );
      const double integral = ( rd * J1rd - meniscus * J1m ) * Y1b + J1b * ( meniscus * Y1m - rd * Y1rd );
      new_pre_calc_betas[i] = 1.0 / beta * integral * norm_val;
   }

   // Populate basis tables before publishing eigenvalues
   pre_calc_betas = std::move( new_pre_calc_betas );
   eig_J1b        = std::move( new_eig_J1b );
   eig_Y1b        = std::move( new_eig_Y1b );
   eigenvalues    = std::move( new_eigenvalues );
   cache_id       = next_cache_id(); // values cached for the old eigenvalues are stale
   return !eigenvalues.isEmpty();
}

const double* US_Math_BF::Band_Forming_Gradient::eigenfunction_row( const double x ) const
{
   // Rows are keyed by the exact radius: the gradient table asks for the same
   //  radii at every time, so each row is computed once there.  The pointer
   //  stays valid until this thread's next lookup in this cache.
   ThreadCache&  tc    = thread_cache();
   const quint64 x_key = bits( x );
   const auto    it    = tc.rows.constFind( x_key );
   if ( it != tc.rows.constEnd() )
   {
      return it.value().constData();
   }
   // Bound the memory for callers with ever-new radii
   if ( tc.rows.size() >= max_rows )
   {
      tc.rows.clear();
   }
   const int       n_eig = eigenvalues.size();
   QVector<double> row( n_eig );
   double*         rv = row.data();
   for ( int i = 0; i < n_eig; i++ )
   {
      double j0, y0;
      US_Bessel::j0y0( eigenvalues[i] * x, j0, y0 );
      rv[i] = j0 * eig_Y1b[i] - y0 * eig_J1b[i];
   }
   return tc.rows.insert( x_key, row ).value().constData();
}

double US_Math_BF::Band_Forming_Gradient::calc_eq_comp_conc( const US_CosedComponent& cosed_comp ) const
{
   double init_volume;
   if ( cosed_comp.overlaying )
   {
      init_volume = overlay_volume;
   }
   else
   {
      // calculate the volume of the lower section
      init_volume = lower_volume;
   }
   return init_volume * cosed_comp.conc / total_volume + cosed_comp.concentration_offset;
}

double US_Math_BF::Band_Forming_Gradient::calc_comp_conc( const double&            x,
                                                          const double&            t,
                                                          const double&            temp,
                                                          const US_CosedComponent& cosed_comp )
{
   if ( is_empty || !has_valid_diffusion() || !::has_valid_diffusion( cosed_comp ) )
   {
      return 0.0;
   }
   if ( needs_eigenvalues() && !ensure_eigenvalues() )
   {
      return 0.0;
   }
   const int n_comp = static_cast<int>( upper_comps.size() + lower_comps.size() );
   for ( int ci = 0; ci < n_comp; ci++ )
   {
      if ( gradient_comp( ci ) == cosed_comp )
      {
         return comp_conc( ci, x, t, temp );
      }
   }
   // An entry as listed in the buffer, not as split into layer excesses
   if ( cosed_comp.s_coeff == 0.0 )
   {
      for ( int ci = 0; ci < n_comp; ci++ )
      {
         if ( gradient_comp( ci ).name == cosed_comp.name )
         {
            return comp_conc( ci, x, t, temp );
         }
      }
      // Not in the gradient: uniform in the cell, or a base that stays below
      const CosedPartition part = US_Math_BF::partition_cosed_components( cosed_component );
      for ( const US_CosedComponent& eq : part.equal_comps )
      {
         if ( eq.name == cosed_comp.name )
         {
            return eq.conc;
         }
      }
      for ( const US_CosedComponent& bc : part.base_comps )
      {
         if ( bc.name == cosed_comp.name )
         {
            return !in_overlay( x ) ? bc.conc : 0.0;
         }
      }
   }
   // Not a component of this gradient: the same expansion, without the weight cache
   if ( cosed_comp.conc == 0.0 )
   {
      return cosed_comp.concentration_offset;
   }
   if ( t < 1 || cosed_comp.d_coeff == 0.0 || !has_overlay() )
   {
      return initial_conc( cosed_comp, x );
   }
   if ( !ensure_eigenvalues() )
   {
      return 0.0;
   }
   const double  eq_conc    = calc_eq_comp_conc( cosed_comp );
   const double  dtime      = diffusion_time( t, temp );
   const double  exp_factor = -cosed_comp.d_coeff * dtime;
   const int     n_modes    = modes_for( cosed_comp.d_coeff, dtime );
   const double* row        = eigenfunction_row( x );
   double        decay      = 0.0;
   for ( int i = 0; i < n_modes; i++ )
   {
      decay += pre_calc_betas[i] * row[i] * exp( exp_factor * sq( eigenvalues[i] ) );
   }
   return eq_conc + decay * ( cosed_comp.overlaying ? cosed_comp.conc : -cosed_comp.conc );
}

const double* US_Math_BF::Band_Forming_Gradient::decay_weights( const double dtime ) const
{
   // norm * overlay integral * exp(-D20 beta^2 dtime) depends on the diffusion
   //  time (and on the mode cutoff) only: one vector per gradient component, made
   //  once per dtime and used at every x
   ThreadCache&    tc      = thread_cache();
   const quint64   s_key   = bits( dtime );
   const quint64   cut_key = bits( mode_cutoff );
   const qsizetype n_eig   = static_cast<qsizetype>( eigenvalues.size() );
   const qsizetype n_comp  = static_cast<qsizetype>( upper_comps.size() ) + static_cast<qsizetype>( lower_comps.size() );
   const qsizetype total   = n_comp * n_eig;
   if ( tc.decay_valid && s_key == tc.decay_t && cut_key == tc.decay_cut && tc.decay_w.size() == total )
   {
      return tc.decay_w.constData();
   }
   tc.decay_w.fill( 0.0, total );
   for ( qsizetype ci = 0; ci < n_comp; ci++ )
   {
      const US_CosedComponent& comp = gradient_comp( static_cast<int>( ci ) );
      if ( comp.conc == 0.0 || !std::isfinite( comp.d_coeff ) || comp.d_coeff <= 0.0 )
      {
         continue; // uniform or non-diffusing: nothing decays
      }
      const double exp_factor = -comp.d_coeff * dtime;
      const int    n_modes    = modes_for( comp.d_coeff, dtime );
      double*      w          = tc.decay_w.data() + ci * n_eig;
      for ( int i = 0; i < n_modes; i++ )
      {
         w[i] = pre_calc_betas[i] * exp( exp_factor * sq( eigenvalues[i] ) );
      }
   }
   tc.decay_t     = s_key;
   tc.decay_cut   = cut_key;
   tc.decay_valid = true;
   return tc.decay_w.constData();
}

double US_Math_BF::Band_Forming_Gradient::comp_conc( const int ci, const double x, const double t, const double temp ) const
{
   const US_CosedComponent& cosed_comp = gradient_comp( ci );
   if ( cosed_comp.conc == 0.0 )
   {
      return cosed_comp.concentration_offset;
   }
   if ( t < 1 || cosed_comp.d_coeff == 0.0 || !has_overlay() )
   {
      return initial_conc( cosed_comp, x );
   }
   const qsizetype n_eig   = static_cast<qsizetype>( eigenvalues.size() );
   const double    dtime   = diffusion_time( t, temp );
   const int       n_modes = modes_for( cosed_comp.d_coeff, dtime );
   // The row lookup can only clear the rows, not the weights: both pointers hold
   const double*   row     = eigenfunction_row( x );
   const double*   w       = decay_weights( dtime ) + static_cast<qsizetype>( ci ) * n_eig;
   double          decay   = 0.0;
   for ( int i = 0; i < n_modes; i++ )
   {
      decay += w[i] * row[i];
   }
   // The eigenfunctions integrate to zero over the cell: the lower solution's
   //  integral is the negative of the overlay's
   const double signed_conc = cosed_comp.overlaying ? cosed_comp.conc : -cosed_comp.conc;
   return calc_eq_comp_conc( cosed_comp ) + decay * signed_conc;
}

std::array<double, 3> US_Math_BF::Band_Forming_Gradient::component_sums( const double x, const double t, const double T ) const
{
   const double temp     = ( T > 260 ) ? T : T + K0;
   double       dens_inc = 0.0;
   double       visc_inc = 0.0;
   double       conc     = 0.0;
   const int    n_comp   = static_cast<int>( upper_comps.size() + lower_comps.size() );
   for ( int ci = 0; ci < n_comp; ci++ )
   {
      add_component( gradient_comp( ci ), comp_conc( ci, x, t, temp ), dens_inc, visc_inc, conc );
   }
   return std::array<double, 3>{ dens_inc, visc_inc, conc };
}

bool US_Math_BF::Band_Forming_Gradient::calc_dens_visc( const int     N,
                                                        const double* x,
                                                        const double& t,
                                                        const double& T,
                                                        double*       Dens,
                                                        double*       Visc )
{
   if ( is_empty || !has_valid_diffusion() || N < 0 || ( N > 0 && ( x == nullptr || Dens == nullptr || Visc == nullptr ) ) )
   {
      return false;
   }
   // Reject bad inputs before the first output is changed
   if ( !std::isfinite( t ) || !std::isfinite( T ) )
   {
      return false;
   }
   const double scale = diffusion_scale( T );
   if ( !std::isfinite( scale ) || !( scale > 0.0 ) )
   {
      return false;
   }
   for ( int i = 0; i < N; i++ )
   {
      if ( !std::isfinite( x[i] ) )
      {
         return false;
      }
   }
   if ( needs_eigenvalues() && !ensure_eigenvalues() )
   {
      return false;
   }
   // Dens and Visc hold the base buffer: add the gradient's increments
   for ( int i = 0; i < N; i++ )
   {
      const std::array<double, 3> sums = component_sums( x[i], t, T );
      Dens[i] += sums[0];
      Visc[i] += sums[1];
   }
   return true;
}

bool US_Math_BF::Band_Forming_Gradient::adjust_sd( const double& x,
                                                   const double& t,
                                                   double&       s,
                                                   double&       d,
                                                   const double& T,
                                                   const double& vbar )
{
   if ( is_empty || !has_valid_diffusion() )
   {
      return false;
   }
   const double buoyancy_20w = 1.0 - vbar * DENS_20W;
   if ( !std::isfinite( buoyancy_20w ) || std::abs( buoyancy_20w ) < 1.0e-12 )
   {
      return false;
   }
   if ( needs_eigenvalues() && !ensure_eigenvalues() )
   {
      return false;
   }
   const std::array<double, 3> sums = component_sums( x, t, T );
   // The gradient's values are at 20 C: scale them to T as US_Math2::
   //  data_correction() does a buffer's, and correct s and D from 20,w to T
   double                      dens_w, visc_w;
   const double                tc = ( T > 260.0 ) ? T - K0 : T;
   US_Math2::water_properties( tc, dens_w, visc_w );
   const double density   = ( base_density + sums[0] ) * dens_w / DENS_20W;
   const double viscosity = ( base_viscosity + sums[1] ) * visc_w / VISC_20W;
   if ( !std::isfinite( density ) || !std::isfinite( viscosity ) || !( viscosity > 0.0 ) )
   {
      return false;
   }
   s = s * VISC_20W * ( 1.0 - vbar * density ) / buoyancy_20w / viscosity;
   d = d * VISC_20W / viscosity * ( tc + K0 ) / K20;
   return true;
}


bool US_Math_BF::Band_Forming_Gradient::calc_dens_visc( const double& x,
                                                        const double& t,
                                                        const double& T,
                                                        double&       dens,
                                                        double&       visc,
                                                        double&       conc )
{
   if ( is_empty || !has_valid_diffusion() )
   {
      return false;
   }
   if ( !std::isfinite( x ) || !std::isfinite( t ) || !std::isfinite( T ) )
   {
      return false;
   }
   const double scale = diffusion_scale( T );
   if ( !std::isfinite( scale ) || !( scale > 0.0 ) )
   {
      return false;
   }
   if ( needs_eigenvalues() && !ensure_eigenvalues() )
   {
      return false;
   }
   const std::array<double, 3> sums = component_sums( x, t, T );
   dens                             = base_density + sums[0];
   visc                             = base_viscosity + sums[1];
   conc                             = sums[2];
   return true;
}

bool US_Math_BF::Band_Forming_Gradient::calculate_gradient( US_SimulationParameters sim_params, US_DataIO::RawData* editedData )
{
   if ( is_empty || !has_valid_diffusion() || editedData == nullptr || editedData->scanCount() <= 1 || !( bottom > meniscus ) )
   {
      return false;
   }
   // Limit the radial_resolution to 0.001
   const int r_points = static_cast<int>( ( bottom - meniscus ) / 0.001 + 1 );
   if ( r_points <= 1 )
   {
      return false;
   }
   const double duration = editedData->scanData.last().seconds;
   if ( !std::isfinite( duration ) || duration < 0.0 )
   {
      return false;
   }
   // Validate every recorded scan temperature and its diffusion scale before mutating state
   double max_scale = 1.0;
   for ( const US_DataIO::Scan& scan : editedData->scanData )
   {
      if ( !std::isfinite( scan.temperature ) )
      {
         return false;
      }
      const double scale = diffusion_scale( scan.temperature );
      if ( !std::isfinite( scale ) || !( scale > 0.0 ) )
      {
         return false;
      }
      max_scale = qMax( max_scale, scale );
   }
   if ( needs_eigenvalues() && !ensure_eigenvalues() )
   {
      return false;
   }
   auto reset_invalid = [&]()
   {
      dens_bfg_data = US_DataIO::RawData();
      visc_bfg_data = US_DataIO::RawData();
      conc_bfg_data = US_DataIO::RawData();
      dtime_t.clear();
      dtime_S.clear();
      Nx       = 0;
      is_empty = true;
      cache_id = next_cache_id();
   };
   simparms                = std::move( sim_params );
   int             bfg_idx = 1;
   QVector<double> x_values;
   simparms.radial_resolution = ( bottom - meniscus ) / static_cast<double>( r_points - 1 );
   for ( int ii = 0; ii < r_points; ii++ )
   {
      x_values << meniscus + ii * simparms.radial_resolution;
   }
   visc_bfg_data.xvalues = x_values;
   visc_bfg_data.xvalues.detach();
   dens_bfg_data = visc_bfg_data;
   dens_bfg_data.xvalues.detach();
   conc_bfg_data = visc_bfg_data;
   conc_bfg_data.xvalues.detach();
   Nx                         = visc_bfg_data.pointCount();
   simparms.radial_resolution = ( visc_bfg_data.radius( Nx - 1 ) - visc_bfg_data.radius( 0 ) ) / static_cast<double>( Nx - 1 );
   // The components forming the gradient, in either layer
   const QList<US_CosedComponent> gradient_comps  = upper_comps + lower_comps;
   // Calculate dt
   const bool                     overlay_present = has_overlay();
   double                         max_D           = 0.0;
   if ( overlay_present )
   {
      for ( const US_CosedComponent& comp : gradient_comps )
      {
         if ( comp.conc != 0.0 )
         {
            max_D = qMax( max_D, comp.d_coeff );
         }
      }
   }

   // Declares the scan structure and set the lower limit for dt to keep workload reasonable
   // (no diffusing gradient component: the profile stays the initial step,
   //  and the steps need a finite size all the same)
   dt = ( max_D > 0.0 ) ? qMax( simparms.radial_resolution * simparms.radial_resolution / 6 / max_D, 5.0 ) : 5.0;
   DbgLv( 2 ) << "max D " << max_D << "; dt " << dt;
   // Bound the grown steps: the slowest mode decays by at most exp(-0.02) per
   //  step at the warmest scan, and no step exceeds 600 s (unless dt does)
   const double beta1 = !eigenvalues.isEmpty() ? eigenvalues.first() : M_PI / ( bottom - meniscus );
   const double max_step =
      ( max_D > 0.0 && beta1 > 0.0 ) ? qMax( dt, qMin( 0.02 / ( max_scale * max_D * sq( beta1 ) ), 600.0 ) ) : 600.0;
   dens_bfg_data.scanData.clear();
   visc_bfg_data.scanData.clear();
   conc_bfg_data.scanData.clear();
   // Insert one scan at 1.0 s between the initial 0.00001 s scan and the first regular step
   //  when dt > 1.0 and duration >= 1.0, without lowering dt (ASTFVM caps its step to dt)
   const bool insert_t1            = ( dt > 1.0 && duration >= 1.0 );
   int        n_step               = qCeil( duration / dt ) + 1 + ( insert_t1 ? 1 : 0 );
   double     runtime              = 0.00001;
   double     next_regular_runtime = 0.0;
   // The diffusion time follows the recorded temperature; values cached for
   //  an earlier history are stale
   dtime_t.clear();
   dtime_S.clear();
   cache_id          = next_cache_id();
   double prev_scale = 0.0;
   int    scan_count = 1;
   double dt_scaling = 0.0;
   // CALCULATE VALUES
   for ( int ii = 0; ii < n_step; ii++ ) // iterate over all scans
   {
      // interpolate temperature
      while ( bfg_idx < editedData->scanCount() - 1 && runtime > editedData->scanData[bfg_idx].seconds )
      {
         bfg_idx++;
      }
      const US_DataIO::Scan& s0      = editedData->scanData[bfg_idx - 1];
      const US_DataIO::Scan& s1      = editedData->scanData[bfg_idx];
      const double           dt_scan = s1.seconds - s0.seconds;
      double                 temp;
      double                 rpm;
      double                 omega2t;
      if ( !( dt_scan > 0.0 ) )
      {
         const US_DataIO::Scan& nearest = ( runtime >= s1.seconds ) ? s1 : s0;
         temp                           = nearest.temperature;
         rpm                            = nearest.rpm;
         omega2t                        = nearest.omega2t;
      }
      else if ( runtime > s0.seconds && runtime < s1.seconds )
      {
         // a is the fraction of the interval already past, so the later
         // scan takes it
         const double a = ( runtime - s0.seconds ) / dt_scan;
         const double b = ( s1.seconds - runtime ) / dt_scan;
         temp           = b * s0.temperature + a * s1.temperature;
         rpm            = b * s0.rpm + a * s1.rpm;
         omega2t        = b * s0.omega2t + a * s1.omega2t;
      }
      else
      {
         const double m  = ( s1.temperature - s0.temperature ) / dt_scan;
         const double c  = s1.temperature - ( m * s1.seconds );
         temp            = m * runtime + c;
         // Outside the scans the nearest scan's temperature: a line through
         //  two noisy readings (0.1 C steps) extrapolated over the minutes
         //  before the first scan could be off by a degree, D by ~3 %
         temp            = ( runtime <= editedData->scanData.first().seconds )
                              ? editedData->scanData.first().temperature
                              : ( runtime >= editedData->scanData.last().seconds ? editedData->scanData.last().temperature : temp );
         const double m2 = ( s1.rpm - s0.rpm ) / dt_scan;
         const double c2 = s1.rpm - ( m2 * s1.seconds );
         rpm             = m2 * runtime + c2;
         const double m3 = ( s1.omega2t - s0.omega2t ) / dt_scan;
         const double c3 = s1.omega2t - ( m3 * s1.seconds );
         omega2t         = m3 * runtime + c3;
      }
      { // Diffusion time to this runtime (trapezoid over the temperature)
         const double scale = diffusion_scale( temp );
         if ( !std::isfinite( scale ) || !( scale > 0.0 ) )
         {
            reset_invalid();
            return false;
         }
         const double sval =
            dtime_t.isEmpty() ? scale * runtime : dtime_S.last() + 0.5 * ( prev_scale + scale ) * ( runtime - dtime_t.last() );
         dtime_t << runtime;
         dtime_S << sval;
         prev_scale = scale;
      }
      // The scan starts as the base buffer without the gradient's components
      US_DataIO::Scan scan;
      scan.temperature = temp;
      scan.rpm         = rpm;
      scan.seconds     = runtime;
      scan.omega2t     = omega2t;
      scan.rvalues.fill( base_density, Nx );
      dens_bfg_data.scanData.append( scan );
      scan.rvalues.fill( base_viscosity, Nx );
      visc_bfg_data.scanData.append( scan );
      scan.rvalues.fill( 0.0, Nx );
      conc_bfg_data.scanData.append( scan );
      if ( runtime > editedData->scanData.last().seconds )
      {
         break;
      }
      else if ( runtime > 5000 )
      {
         dt_scaling *= 1.05;
      }
      else if ( runtime > 4000 )
      {
         dt_scaling *= 1.01;
      }
      else if ( runtime > 3600 )
      {
         dt_scaling *= 1.005;
      }
      else if ( runtime > 1800 )
      {
         dt_scaling *= 1.001;
      }
      else if ( runtime > 1000 )
      {
         dt_scaling += dt * 0.1;
      }
      else if ( runtime > 300 )
      {
         dt_scaling += dt * 0.05;
      }
      dt_scaling = qMin( dt_scaling, max_step - dt );
      DbgLv( 3 ) << "BFG:CG: scan dt dt_scaling runtime" << scan_count << dt << dt_scaling << runtime;
      if ( insert_t1 && ii == 0 )
      {
         next_regular_runtime = runtime + qMin( dt + dt_scaling, max_step );
         runtime              = 1.0;
      }
      else if ( insert_t1 && ii == 1 )
      {
         runtime = next_regular_runtime;
      }
      else
      {
         runtime += qMin( dt + dt_scaling, max_step );
      }
      scan_count++;
   }

   // The values.  Every radius is computed: an early stop on fixed thresholds
   //  (6 points with |c| < 0.01 M, or rho and eta within 1e-3 of the base) froze
   //  rho and eta at their last value, 4e-4 g/mL off
   const int     n_scan = static_cast<int>( dens_bfg_data.scanData.size() );
   const double* radii  = dens_bfg_data.xvalues.constData();
   const auto    add_at = [&]( const int ss, const int jj, const US_CosedComponent& comp, const double c )
   {
      add_component( comp,
                     c,
                     dens_bfg_data.scanData[ss].rvalues[jj],
                     visc_bfg_data.scanData[ss].rvalues[jj],
                     conc_bfg_data.scanData[ss].rvalues[jj] );
   };

   // Before 1 s: the initial step
   int first = 0;
   while ( first < n_scan && dens_bfg_data.scanData[first].seconds < 1 )
   {
      for ( const US_CosedComponent& comp : gradient_comps )
      {
         for ( int jj = 0; jj < Nx; jj++ )
         {
            add_at( first, jj, comp, initial_conc( comp, radii[jj] ) );
         }
      }
      first++;
   }

   if ( first < n_scan && !gradient_comps.isEmpty() )
   {
      const bool          stepped     = needs_eigenvalues();
      // The eigenfunctions at all radii, for the modes left at the first time
      //  (the most: the diffusion time only grows).  Local, so that it is
      //  freed once the table is done
      const int           n_modes_max = stepped ? modes_at( dtime_S[first] ) : 0;
      std::vector<double> R;
      if ( n_modes_max > 0 )
      {
         R.resize( static_cast<size_t>( Nx ) * n_modes_max );
         for ( int jj = 0; jj < Nx; jj++ )
         {
            double* row = R.data() + static_cast<size_t>( jj ) * n_modes_max;
            for ( int i = 0; i < n_modes_max; i++ )
            {
               double j0, y0;
               US_Bessel::j0y0( eigenvalues[i] * radii[jj], j0, y0 );
               row[i] = j0 * eig_Y1b[i] - y0 * eig_J1b[i];
            }
         }
      }

      // The time weights are shared by all radii of a scan, so each point is
      //  one dot product per component
      std::vector<double> w( n_modes_max );
      for ( int ss = first; ss < n_scan; ss++ )
      {
         for ( const US_CosedComponent& comp : gradient_comps )
         {
            if ( comp.conc == 0.0 )
            {
               // Uniform: the same at every radius and time
               for ( int jj = 0; jj < Nx; jj++ )
               {
                  add_at( ss, jj, comp, comp.concentration_offset );
               }
               continue;
            }
            if ( !overlay_present || comp.d_coeff == 0.0 )
            {
               // Absent overlay or non-diffusing step: keep the initial profile directly to avoid Gibbs ringing
               for ( int jj = 0; jj < Nx; jj++ )
               {
                  add_at( ss, jj, comp, initial_conc( comp, radii[jj] ) );
               }
               continue;
            }
            const int    n_modes    = std::min( modes_for( comp.d_coeff, dtime_S[ss] ), n_modes_max );
            const double exp_factor = -comp.d_coeff * dtime_S[ss];
            for ( int i = 0; i < n_modes; i++ )
            {
               w[i] = pre_calc_betas[i] * exp( exp_factor * sq( eigenvalues[i] ) );
            }
            const double eq_conc     = calc_eq_comp_conc( comp );
            const double signed_conc = comp.overlaying ? comp.conc : -comp.conc;
            for ( int jj = 0; jj < Nx; jj++ )
            {
               const double* row   = R.data() + static_cast<size_t>( jj ) * n_modes_max;
               double        decay = 0.0;
               for ( int i = 0; i < n_modes; i++ )
               {
                  decay += w[i] * row[i];
               }
               add_at( ss, jj, comp, eq_conc + decay * signed_conc );
            }
         }
      }
   }

   DbgLv( 1 ) << "Calculated BFG for" << Nx << "radial points and" << scan_count << "scans";
   DbgLv( 1 ) << "Eigenvalues" << eigenvalues.size();
   if ( dbg_level > 2 )
   {
      DbgLv( 3 ) << "#####################################";
      // calculate and print the integral of scan curves
      double c_min = 9e+14;
      double c_max = 0.0;
      double c_avg = 0.0;

      for ( int ii = 0; ii < conc_bfg_data.scanData.size(); ii++ )
      {
         double csum  = 0.0;
         double p_val = conc_bfg_data.scanData[ii].rvalues[0];

         for ( int jj = 1; jj < conc_bfg_data.scanData[ii].rvalues.size(); jj++ )
         {
            double cval = conc_bfg_data.scanData[ii].rvalues[jj];
            csum += ( ( cval + p_val ) * 0.5 * ( sq( conc_bfg_data.xvalues[jj] ) - sq( conc_bfg_data.xvalues[jj - 1] ) ) );
            p_val = cval;
         }
         DbgLv( 2 ) << "Scan" << ii + 1 << " Time " << conc_bfg_data.scanData[ii].seconds << "  Integral" << csum;
         c_min = ( c_min < csum ) ? c_min : csum;
         c_max = ( c_max > csum ) ? c_max : csum;
         c_avg += csum;
      }

      c_avg /= static_cast<double>( conc_bfg_data.scanData.size() );
      double c_diff         = c_max - c_min;
      double c_diff_percent = static_cast<double>( qRound( 10000.0 * c_diff / c_avg ) ) / 100.0;
      DbgLv( 2 ) << "  Integral Min Max Mean" << c_min << c_max << c_avg;
      DbgLv( 2 ) << "  ( range of" << c_diff << "=" << c_diff_percent << " percent of mean )";
   }
   is_empty = false;
   return true;
}

void US_Math_BF::Band_Forming_Gradient::interpolateCCodiff( const int     N,
                                                            const double* x,
                                                            const double  t,
                                                            const double  temp,
                                                            double*       DensCosed,
                                                            double*       ViscCosed )
{
   interpolateCCodiffImpl( N, x, t, temp, DensCosed, ViscCosed, nullptr );
}

void US_Math_BF::Band_Forming_Gradient::interpolateCCodiff( const int     N,
                                                            const double* x,
                                                            const double  t,
                                                            const double  temp,
                                                            double*       DensCosed,
                                                            double*       ViscCosed,
                                                            double*       ConcCosed )
{
   if ( ConcCosed == nullptr )
   {
      return;
   }
   interpolateCCodiffImpl( N, x, t, temp, DensCosed, ViscCosed, ConcCosed );
}

void US_Math_BF::Band_Forming_Gradient::interpolateCCodiffImpl( const int     N,
                                                                const double* x,
                                                                const double  t,
                                                                const double  temp,
                                                                double*       DensCosed,
                                                                double*       ViscCosed,
                                                                double*       ConcCosed )
{
   // Check if the Gradient is properly initialized and inputs are valid
   if ( is_empty || !has_valid_diffusion() || cosed_component.isEmpty() || N <= 0 || x == nullptr || DensCosed == nullptr ||
        ViscCosed == nullptr || !std::isfinite( t ) || !std::isfinite( temp ) )
   {
      return;
   }

   // Without a precalculated 2+ scan table (or with ASTFEM), evaluate directly;
   //  only this path needs eigenvalues
   if ( simparms.meshType == US_SimulationParameters::ASTFEM || dens_bfg_data.scanData.size() < 2 )
   {
      if ( needs_eigenvalues() && !ensure_eigenvalues() )
      {
         return;
      }
      for ( int ii = 0; ii < N; ii++ )
      {
         if ( !std::isfinite( x[ii] ) )
         {
            continue;
         }
         const std::array<double, 3> sums = component_sums( x[ii], t, temp );
         DensCosed[ii] += sums[0];
         ViscCosed[ii] += sums[1];
         if ( ConcCosed != nullptr )
         {
            ConcCosed[ii] += sums[2];
         }
      }
      return;
   }

   const int scanCount  = dens_bfg_data.scanCount();
   const int pointCount = dens_bfg_data.pointCount();
   if ( scanCount < 2 || pointCount < 2 || Nx != pointCount || visc_bfg_data.scanCount() != scanCount ||
        visc_bfg_data.pointCount() != pointCount )
   {
      return;
   }
   if ( ConcCosed != nullptr && ( conc_bfg_data.scanCount() != scanCount || conc_bfg_data.pointCount() != pointCount ) )
   {
      return;
   }

   const auto*   scanData = dens_bfg_data.scanData.constData();
   const double* radius   = dens_bfg_data.xvalues.constData();
   for ( int ss = 0; ss < scanCount; ss++ )
   {
      if ( !std::isfinite( scanData[ss].seconds ) || ( ss > 0 && !( scanData[ss].seconds > scanData[ss - 1].seconds ) ) )
      {
         return;
      }
   }
   for ( int ii = 0; ii < pointCount; ii++ )
   {
      if ( !std::isfinite( radius[ii] ) || ( ii > 0 && !( radius[ii] > radius[ii - 1] ) ) )
      {
         return;
      }
   }

   int    scn = 2;
   double t0  = scanData[scn - 2].seconds;
   double t1  = scanData[scn - 1].seconds;
   while ( ( t1 < t ) && scn < scanCount )
   {
      t0 = t1;
      t1 = scanData[scn].seconds;
      scn++;
      DbgLv( 3 ) << "BFG:interpolate:      0 t 1" << t0 << t << t1 << "  N s" << scn;
   }
   DbgLv( 2 ) << "BFG:interpolate:   t0 t t1" << t0 << t << t1 << "  Nt scn" << scn;

   const double t_diff = t1 - t0;
   if ( !( t_diff > 0.0 ) || !std::isfinite( t_diff ) )
   {
      return;
   }
   if ( dens_bfg_data.scanData.at( scn - 2 ).rvalues.size() < pointCount ||
        dens_bfg_data.scanData.at( scn - 1 ).rvalues.size() < pointCount ||
        visc_bfg_data.scanData.at( scn - 2 ).rvalues.size() < pointCount ||
        visc_bfg_data.scanData.at( scn - 1 ).rvalues.size() < pointCount )
   {
      return;
   }
   if ( ConcCosed != nullptr && ( conc_bfg_data.scanData.at( scn - 2 ).rvalues.size() < pointCount ||
                                  conc_bfg_data.scanData.at( scn - 1 ).rvalues.size() < pointCount ) )
   {
      return;
   }

   const double          et1      = qMin( qMax( ( t - t0 ) / t_diff, 0.0 ), 1.0 );
   const double          et0      = 1.0 - et1;
   const double*         scn2dens = dens_bfg_data.scanData.at( scn - 2 ).rvalues.constData();
   const double*         scn1dens = dens_bfg_data.scanData.at( scn - 1 ).rvalues.constData();
   const double*         scn2visc = visc_bfg_data.scanData.at( scn - 2 ).rvalues.constData();
   const double*         scn1visc = visc_bfg_data.scanData.at( scn - 1 ).rvalues.constData();
   const double*         scn2conc = ( ConcCosed != nullptr ) ? conc_bfg_data.scanData.at( scn - 2 ).rvalues.constData() : nullptr;
   const double*         scn1conc = ( ConcCosed != nullptr ) ? conc_bfg_data.scanData.at( scn - 1 ).rvalues.constData() : nullptr;

   bool                  has_stat = false;
   std::array<double, 3> stat_up{ 0.0, 0.0, 0.0 };
   std::array<double, 3> stat_lo{ 0.0, 0.0, 0.0 };
   if ( has_overlay() )
   {
      const int n_grad = static_cast<int>( upper_comps.size() + lower_comps.size() );
      for ( int ci = 0; ci < n_grad; ci++ )
      {
         const US_CosedComponent& comp = gradient_comp( ci );
         if ( comp.conc != 0.0 && comp.d_coeff == 0.0 )
         {
            has_stat = true;
            break;
         }
      }
      if ( has_stat )
      {
         stat_up = stationary_contributions( true );
         stat_lo = stationary_contributions( false );
      }
   }

   int       k        = 1;
   const int Nx_limit = pointCount - 1;
   double    xs_k     = radius[k];
   for ( int jf = 0; jf < N; jf++ )
   {
      const double xj = x[jf];
      if ( !std::isfinite( xj ) )
      {
         continue;
      }
      if ( xj < radius[k - 1] && k > 1 )
      {
         k    = 1;
         xs_k = radius[k];
      }
      while ( ( xj > xs_k ) && ( k < Nx_limit ) )
      {
         k++;
         xs_k = radius[k];
      }

      const int    m       = k - 1;
      const double xs_m    = radius[m];
      const double xs_diff = xs_k - xs_m;
      if ( !( xs_diff > 0.0 ) || !std::isfinite( xs_diff ) )
      {
         return;
      }
      const double xik = qMin( qMax( ( xj - xs_m ) / xs_diff, 0.0 ), 1.0 );
      const double xim = 1.0 - xik;
      DbgLv( 3 ) << "jf=" << jf << " k=" << k << " m=" << m << " xj=" << xj << " xs[k]" << radius[k] << " Nx=" << pointCount
                 << " xik=" << xik << " xim=" << xim;

      const bool m_in_overlay = has_stat ? in_overlay( xs_m ) : false;
      const bool k_in_overlay = has_stat ? in_overlay( xs_k ) : false;
      if ( has_stat && m_in_overlay != k_in_overlay )
      {
         // Remove stationary steps at the straddling grid nodes before interpolating
         // the smooth diffusing part, then re-apply the exact stationary value at xj
         const std::array<double, 3>& stat_m         = m_in_overlay ? stat_up : stat_lo;
         const std::array<double, 3>& stat_k         = k_in_overlay ? stat_up : stat_lo;
         const std::array<double, 3>& stat_j         = in_overlay( xj ) ? stat_up : stat_lo;
         const double                 dens_interp_t0 = xim * ( scn2dens[m] - stat_m[0] ) + xik * ( scn2dens[k] - stat_k[0] );
         const double                 dens_interp_t1 = xim * ( scn1dens[m] - stat_m[0] ) + xik * ( scn1dens[k] - stat_k[0] );
         const double                 visc_interp_t0 = xim * ( scn2visc[m] - stat_m[1] ) + xik * ( scn2visc[k] - stat_k[1] );
         const double                 visc_interp_t1 = xim * ( scn1visc[m] - stat_m[1] ) + xik * ( scn1visc[k] - stat_k[1] );

         DensCosed[jf] += et0 * dens_interp_t0 + et1 * dens_interp_t1 + stat_j[0] - base_density;
         ViscCosed[jf] += et0 * visc_interp_t0 + et1 * visc_interp_t1 + stat_j[1] - base_viscosity;
         if ( ConcCosed != nullptr )
         {
            const double conc_interp_t0 = xim * ( scn2conc[m] - stat_m[2] ) + xik * ( scn2conc[k] - stat_k[2] );
            const double conc_interp_t1 = xim * ( scn1conc[m] - stat_m[2] ) + xik * ( scn1conc[k] - stat_k[2] );
            ConcCosed[jf] += et0 * conc_interp_t0 + et1 * conc_interp_t1 + stat_j[2];
         }
      }
      else
      {
         const double dens_interp_t0 = xim * scn2dens[m] + xik * scn2dens[k];
         const double dens_interp_t1 = xim * scn1dens[m] + xik * scn1dens[k];
         const double visc_interp_t0 = xim * scn2visc[m] + xik * scn2visc[k];
         const double visc_interp_t1 = xim * scn1visc[m] + xik * scn1visc[k];

         DensCosed[jf] += et0 * dens_interp_t0 + et1 * dens_interp_t1 - base_density;
         ViscCosed[jf] += et0 * visc_interp_t0 + et1 * visc_interp_t1 - base_viscosity;
         if ( ConcCosed != nullptr )
         {
            const double conc_interp_t0 = xim * scn2conc[m] + xik * scn2conc[k];
            const double conc_interp_t1 = xim * scn1conc[m] + xik * scn1conc[k];
            ConcCosed[jf] += et0 * conc_interp_t0 + et1 * conc_interp_t1;
         }
      }
   }
}

US_Math_BF::Band_Forming_Gradient::Band_Forming_Gradient()
{
   is_empty          = true;
   meniscus          = 0.0;
   bottom            = 0.0;
   overlay_volume    = 0.0;
   overlay_thickness = 0.0;
   cp_pathlen        = 0.0;
   cp_angle          = 0.0;
   cosed_component.clear();
   base_comps.clear();
   upper_comps.clear();
   lower_comps.clear();
   base_density   = 0.0;
   base_viscosity = 0.0;
   eigenvalues.clear();
   pre_calc_betas.clear();
   dens_bfg_data = US_DataIO::RawData();
   visc_bfg_data = US_DataIO::RawData();
   conc_bfg_data = US_DataIO::RawData();
   simparms      = US_SimulationParameters();
   Nx            = 0;
   dt            = 0;
   dbg_level     = US_Settings::us_debug();
   cache_id      = next_cache_id();
   eigen_mutex   = std::make_shared<QMutex>();
   eigenvalues_ready.store( false, std::memory_order_relaxed );
   mode_cutoff  = 50.0;
   total_volume = 0.0;
   lower_volume = 0.0;
}

bool US_Math_BF::Band_Forming_Gradient::operator==( const US_Math_BF::Band_Forming_Gradient& bfg ) const
{
   if ( cosed_component != bfg.cosed_component || is_empty != bfg.is_empty || meniscus != bfg.meniscus || bottom != bfg.bottom ||
        std::fabs( overlay_volume - bfg.overlay_volume ) > 1.0e-7 ||
        std::fabs( cp_pathlen - bfg.cp_pathlen ) > GSL_ROOT5_DBL_EPSILON ||
        std::fabs( cp_angle - bfg.cp_angle ) > GSL_ROOT5_DBL_EPSILON ||
        simparms.radial_resolution != bfg.simparms.radial_resolution || simparms.temperature != bfg.simparms.temperature ||
        dens_bfg_data.scanData.isEmpty() != bfg.dens_bfg_data.scanData.isEmpty() )
   {
      return false;
   }
   // Both tables, or neither: they end at the same time
   return dens_bfg_data.scanData.isEmpty() ||
          std::fabs( dens_bfg_data.scanData.constLast().seconds - bfg.dens_bfg_data.scanData.constLast().seconds ) <= 1.0e-5;
}

bool US_Math_BF::Band_Forming_Gradient::is_suitable( const double                    n_meniscus,
                                                     const double                    n_bottom,
                                                     const double                    n_overlay_volume,
                                                     const double                    n_cp_pathlen,
                                                     const double                    n_cp_angle,
                                                     const QList<US_CosedComponent>& n_cosed_component,
                                                     const int                       n_maxTime )
{
   if ( is_empty || dens_bfg_data.scanData.isEmpty() )
   {
      return false;
   }
   // Geometry to 1e-5 (cm, mL), well below a meniscus fit's grid step; the
   // overlay volume is ~1e-2 mL, so 4 decimals would not tell 10.0 from
   // 10.04 uL apart
   const double tol = 1.0e-5;
   if ( fabs( meniscus - n_meniscus ) > tol || fabs( bottom - n_bottom ) > tol ||
        fabs( overlay_volume - n_overlay_volume ) > tol * 1.0e-2 || fabs( cp_pathlen - n_cp_pathlen ) > tol ||
        fabs( cp_angle - sector_angle( n_cp_angle ) ) > tol || cosed_component != n_cosed_component )
   {
      return false;
   }
   // The table must reach the last time the simulation needs
   if ( dens_bfg_data.scanData.constLast().seconds < n_maxTime )
   {
      return false;
   }
   return true;
}

double US_Math_BF::transcendental_equation( const double& x, const double& a, const double& b )
{
   double ja, ya, jb, yb;
   US_Bessel::j1y1( x * a, ja, ya );
   US_Bessel::j1y1( x * b, jb, yb );
   return ja * yb - jb * ya;
}
