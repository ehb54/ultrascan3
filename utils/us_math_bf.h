//! \file us_math_bf.h
// UltraScan3: mathematics of the band forming experiment and its simulation.
//  The Bessel functions are provided by us_bessel.h (ported from
//  musl/FreeBSD/FDLIBM).

#ifndef US_MATH_BF_H
#define US_MATH_BF_H

#include "us_buffer.h"
#include "us_dataIO.h"
#include "us_extern.h"
#include "us_simparms.h"
#include <QtCore>
#include <array>
#include <atomic>
#include <memory>


#ifndef DbgLv
#define DbgLv( a )                                                                                                                 \
   if ( dbg_level >= a )                                                                                                           \
   qDebug() //!< debug-level-conditioned qDebug()
#endif

//! \brief A collection of mathematical routines related to the band forming experiment & simulation.
//! All functions are static.
class US_UTIL_EXTERN US_Math_BF final
{
   public:
      //! \brief Partition of a buffer's cosedimenting components into base,
      //!        equal-concentration, overlay excess, lower excess, and sedimenting groups.
      struct US_UTIL_EXTERN CosedPartition
      {
            QList<US_CosedComponent> base_comps;  //!< Lower-only non-diffusing/non-sedimenting (s == 0, D == 0)
            QList<US_CosedComponent> equal_comps; //!< Same concentration in overlay and lower layers (s == 0)
            QList<US_CosedComponent> upper_comps; //!< Overlay excess (s == 0) + uniform poly increments (conc=0, offset=c)
            QList<US_CosedComponent> lower_comps; //!< Lower excess or lower-only diffusing (s == 0, overlaying=false)
            QList<US_CosedComponent> sed_comps;   //!< Sedimenting excess components (s != 0)
            double                   base_density   = 0.0;
            double                   base_viscosity = 0.0;
            bool                     is_valid       = true; //!< False when a layer lists a component name twice

            //! \brief True when any gradient component (overlay, lower, or uniform poly increment) contributes
            bool                     needs_codiff() const;
            //! \brief True when any gradient component has a spatial step (conc != 0) requiring eigenfunction expansion
            bool                     needs_eigenvalues() const;
      };

      //! \brief Partition components into base, equal, upper/lower diffusive gradient, and sedimenting lists,
      //!        and compute base_density/base_viscosity without dividing increments by N or dividing by 0.
      static CosedPartition partition_cosed_components( const QList<US_CosedComponent>& comps );


      class US_UTIL_EXTERN Band_Forming_Gradient
      {
         public:
            double                   meniscus;          //!< Meniscus position in cm
            double                   bottom;            //!< Bottom position in cm
            double                   overlay_volume;    //!< Overlay volume in mL
            double                   overlay_thickness; //!< Overlay layer thickness in cm
            double                   cp_pathlen;        //!< Pathlength of centerpiece in cm
            double                   cp_angle;          //!< Angle of centerpiece sector
            QList<US_CosedComponent> cosed_component;   //!< Cosedimenting components
            bool                     is_empty;

            QList<US_CosedComponent> base_comps;     //!< The cosedimenting components, which form the base of the buffer
            QList<US_CosedComponent> upper_comps;    //!< The relative cosedimenting components in the upper part
            QList<US_CosedComponent> lower_comps;    //!< The relative cosedimenting components in the lower part
            double                   base_density;   //!< The density of the buffer base
            double                   base_viscosity; //!< The viscosity of the buffer base
            QVector<double>          eigenvalues;    //!< QVector with the found eigenvalues
            QVector<double>          pre_calc_betas; //!< Map eigenvalues to their precalculated norm * Integral value
            US_DataIO::RawData       dens_bfg_data;  //!< Scan like data of the gradient density
            US_DataIO::RawData       visc_bfg_data;  //!< Scan like data of the gradient viscosity
            US_DataIO::RawData       conc_bfg_data;  //!< Scan like data of the gradient concentration
            US_SimulationParameters  simparms;       //!< Simulation parameters
            //! \brief Create a band forming gradient
            //! \param m The double value representing the meniscus
            //! \param b The double value representing the bottom
            //! \param band_loading The double value representing the band loading volume in mL
            //! \param comps The cosedimenting components of the buffer
            //! \param pathlen The double value representing the path length of the cell in cm
            //! \param angle The double value representing the angle of the cell in degree
            Band_Forming_Gradient( double                    m,
                                   double                    b,
                                   double                    band_loading,
                                   QList<US_CosedComponent>& comps,
                                   double                    pathlen,
                                   double                    angle );
            //! \brief Copy the gradient's state; this object keeps its own lock.
            //! \note Compute eigenvalues (e.g. via get_eigenvalues()) before copying a gradient
            //!       that will be shared across threads; copies do not share lazy eigenvalue state.
            Band_Forming_Gradient( const US_Math_BF::Band_Forming_Gradient& bfg );
            Band_Forming_Gradient();

            //! \brief Copy the gradient's state; this object keeps its own lock.
            //! \note Compute eigenvalues (e.g. via get_eigenvalues()) before copying a gradient
            //!       that will be shared across threads; copies do not share lazy eigenvalue state.
            Band_Forming_Gradient& operator=( const Band_Forming_Gradient& bfg );

            bool                   operator==( const Band_Forming_Gradient& ) const;

            inline bool            operator!=( const Band_Forming_Gradient& bfg ) const
            {
               return !operator==( bfg );
            };
            //! \brief Calculate the eigenvalues
            bool get_eigenvalues();

            //! \brief Set the decay exponent D20 * beta^2 * dtime beyond which modes are left out
            //!        (default 50, exp(-50) ~ 2e-22); infinity or a value <= 0 keeps all modes
            void set_mode_cutoff( double exponent )
            {
               mode_cutoff = exponent;
            }

            //! \brief The decay exponent beyond which modes are left out
            double get_mode_cutoff() const
            {
               return mode_cutoff;
            }

            //! \brief The number of modes the expansion sums at time t and temperature T
            //!        (that of the slowest diffusing gradient component)
            //! \note Eigenvalues must already be computed (e.g. via get_eigenvalues()) before
            //!       calling active_modes(); otherwise it returns 0.
            int    active_modes( double t, double T ) const;

            //! \brief True when this gradient has any contributing component (overlay, lower, or uniform poly increment)
            bool   needs_gradient() const;
            //! \brief True when any active gradient component has a non-zero spatial step (conc != 0)
            bool   needs_eigenvalues() const;

            void   load_data( const US_DataIO::RawData* dens, const US_DataIO::RawData* visc, const US_DataIO::RawData* conc );

            //! \brief Check if the band forming gradient is suitable for the simulation
            //! \param n_meniscus The double value representing the new meniscus
            //! \param n_bottom The double value representing the new bottom
            //! \param n_overlay_volume The double value representing the new overlay volume
            //! \param n_cp_pathlen The double value representing the new path length of the cell
            //! \param n_cp_angle The double value representing the new angle of the cell
            //! \param n_cosed_component The new cosedimenting components
            //! \param n_maxTime The maximum time for the simulation
            //! \return A boolean if the band forming gradient is suitable
            //! \note Checks geometry, components, density, and viscosity (plus table time coverage),
            //!       and does NOT compare run temperature history. Callers reusing gradients across
            //!       datasets with different temperature histories must validate temperature
            //!       compatibility separately.
            bool   is_suitable( double                          n_meniscus,
                                double                          n_bottom,
                                double                          n_overlay_volume,
                                double                          n_cp_pathlen,
                                double                          n_cp_angle,
                                const QList<US_CosedComponent>& n_cosed_component,
                                int                             n_maxTime );

            //! \brief Calculate the equilibrium concentration of a cosedimenting component
            //! \param cosed_comp The cosedimenting component to calculate for
            double calc_eq_comp_conc( const US_CosedComponent& cosed_comp ) const;

            //! \brief Calculate the concentration of a given cosedimenting component at a given radius and a given time
            //! \param x The double value representing the radial position
            //! \param t The double value representing the point of time
            //! \param temp The double value representing the current temperature
            //! \param cosed_comp The cosedimenting component to calculate for
            double calc_comp_conc( const double& x, const double& t, const double& temp, const US_CosedComponent& cosed_comp );

            //! \brief Calculate and accumulate the density/viscosity increments of the band forming
            //!        gradient at radial positions x and time t into caller-initialized base arrays.
            //! \param N The number of elements in the arrays
            //! \param x The pointer to start of radial position array
            //! \param t The double value representing the point of time
            //! \param T The double value representing the experimental temperature
            //! \param Dens Caller-initialized density base array to which gradient increments are added
            //! \param Visc Caller-initialized viscosity base array to which gradient increments are added
            //! \return boolean flag for the success of the adjustment
            bool   calc_dens_visc( int N, const double* x, const double& t, const double& T, double* Dens, double* Visc );

            bool   adjust_sd( const double& x, const double& t, double& s, double& d, const double& T, const double& vbar );

            //! \brief Calculate the density/viscosity of the band forming gradient at a given radius x and a given point
            //! at time t
            //! \param x The double value representing the position
            //! \param t The double value representing the point of time
            //! \param T The double value representing the experimental temperature
            //! \param dens The double value representing the output density at the position and time
            //! \param visc The double value representing the output viscosity at the position and time
            //! \param conc The double value representing the output concentration at the position and time
            //! \return boolean flag for the success of the adjustment
            bool   calc_dens_visc( const double& x, const double& t, const double& T, double& dens, double& visc, double& conc );

            bool   calculate_gradient( US_SimulationParameters sim_params, US_DataIO::RawData* editedData );

            //! \brief Interpolate and accumulate the density and viscosity increments of the band forming
            //!        gradient at radial positions x and time t into caller-initialized base arrays.
            //! \param N The number of elements in the arrays
            //! \param x The pointer to start of radial position array
            //! \param t The double value representing the point of time
            //! \param temp The double value representing the current temperature
            //! \param DensCosed Caller-initialized density base array to which gradient increments are added
            //! \param ViscCosed Caller-initialized viscosity base array to which gradient increments are added
            void   interpolateCCodiff( int N, const double* x, double t, const double temp, double* DensCosed, double* ViscCosed );

            //! \brief Interpolate and accumulate the density, viscosity, and concentration increments of
            //!        the band forming gradient at radial positions x and time t into caller-initialized
            //!        base arrays.
            //! \param N The number of elements in the arrays
            //! \param x The pointer to start of radial position array
            //! \param t The double value representing the point of time
            //! \param temp The double value representing the current temperature
            //! \param DensCosed Caller-initialized density base array to which gradient increments are added
            //! \param ViscCosed Caller-initialized viscosity base array to which gradient increments are added
            //! \param ConcCosed Caller-initialized concentration array to which gradient concentrations are added
            void   interpolateCCodiff( int           N,
                                       const double* x,
                                       double        t,
                                       const double  temp,
                                       double*       DensCosed,
                                       double*       ViscCosed,
                                       double*       ConcCosed );

            double dt;

         private:
            // Thread safety: one gradient may be shared by several threads (an
            //  ASTFVM solver per thread).  The object itself is only written by
            //  the constructors, get_eigenvalues() and calculate_gradient(),
            //  which run before it is shared (get_eigenvalues() also lazily,
            //  under a lock).  The caches below are per thread, keyed by
            //  cache_id, so concurrent lookups never write shared state.
            struct ThreadCache;
            //! This thread's cache for this gradient (one of a few per thread)
            ThreadCache&                    thread_cache() const;
            //! Unique per object and per set of eigenvalues: identifies the caches
            quint64                         cache_id;
            //! True when geometry parameters are finite and physically valid
            bool                            has_valid_geometry() const;
            //! True when all component diffusion coefficients are finite and non-negative
            bool                            has_valid_diffusion() const;
            //! True when the overlay layer has positive volume and thickness
            bool                            has_overlay() const;
            //! True when an overlay layer is present and radius x lies inside it
            bool                            in_overlay( double x ) const;
            //! Summed density/viscosity increments and concentration of stationary stepped components
            std::array<double, 3>           stationary_contributions( bool in_ov ) const;
            //! Calculate eigenvalues and precomputed basis tables (caller holds eigen_mutex)
            bool                            compute_eigenvalues();
            //! Run get_eigenvalues() once, also when several threads ask at once
            bool                            ensure_eigenvalues();
            //! Shared implementation for both interpolateCCodiff overloads
            void                            interpolateCCodiffImpl( int           N,
                                                                    const double* x,
                                                                    double        t,
                                                                    double        temp,
                                                                    double*       DensCosed,
                                                                    double*       ViscCosed,
                                                                    double*       ConcCosed );
            //! Lock of ensure_eigenvalues(), one per object
            mutable std::shared_ptr<QMutex> eigen_mutex;
            //! Release/acquire flag published after eigenvalues and basis tables are ready
            std::atomic<bool>               eigenvalues_ready{ false };
            //! Modes with D20 * beta^2 * dtime above this are left out
            double                          mode_cutoff;
            //! The number of modes of a component with d_coeff at diffusion time dtime
            int                             modes_for( double d_coeff, double dtime ) const;
            //! The largest modes_for() of the stepped gradient components at diffusion time dtime
            int                             modes_at( double dtime ) const;
            //! Temperature history of calculate_gradient(): times and diffusion times
            //!  S(t) = integral of diffusion_scale( T(t') ) dt' from 0 to t
            QVector<double>                 dtime_t;
            QVector<double>                 dtime_S;
            //! D(T) / D20 of a co-diffusing component: (T / 293.15) * eta_w(20) / eta_w(T),
            //!  both viscosities from US_Math2::water_properties(); 1 at 20 C
            static double                   diffusion_scale( double T );
            //! Diffusion time at t: the time at 20 C over which a component with D20
            //!  spreads as far as with D(T(t')) over [0, t].  From the temperature
            //!  history where there is one, otherwise at the constant T given.
            double                          diffusion_time( double t, double T ) const;
            QVector<double>                 eig_J1b; //!< J1(beta_i * bottom), one per eigenvalue
            QVector<double>                 eig_Y1b; //!< Y1(beta_i * bottom), one per eigenvalue
            double                          total_volume;
            double                          lower_volume;

            //! \brief The eigenfunction values of all eigenvalues at radius x, from the row cache
            const double*                   eigenfunction_row( double x ) const;

            //! \brief norm * overlay integral * exp(-D20 beta^2 dtime) for every gradient component
            //!        (rows of eigenvalues.size(), zero beyond the component's modes_for() and for
            //!        uniform components), cached per thread for the last dtime
            const double*                   decay_weights( double dtime ) const;

            //! \brief Gradient component ci: the upper_comps, followed by the lower_comps
            const US_CosedComponent&        gradient_comp( int ci ) const;

            //! \brief Concentration of a component at radius x in the initial, unmixed layers
            double                          initial_conc( const US_CosedComponent& comp, double x ) const;

            //! \brief Concentration of gradient component ci at (x, t)
            double                          comp_conc( int ci, double x, double t, double temp ) const;

            //! \brief The summed gradient-component contributions at (x, t, T): density and
            //!        viscosity increments (without the base buffer) and concentration
            std::array<double, 3>           component_sums( double x, double t, double T ) const;


            int                             Nx;        // number of points in radial direction
            int                             dbg_level; // debug level
      };


      //! \brief Given an x, the internal radius a and the external radius b, return the value of the function
      //! \param x    The double value x to calculate the function f(x)
      //! \param a    The double value representing the internal radius a from the cell (top)
      //! \param b    The double value representing the external radius b from the cell (bottom)
      static double transcendental_equation( const double& x, const double& a, const double& b );
};

#endif
