//! \file us_lamm_astfvm.h
#ifndef US_LAMMASTFVM_H
#define US_LAMMASTFVM_H

#include "us_astfem_math.h"
#include "us_astfem_rsa.h"
#include "us_buffer.h"
#include "us_constants.h"
#include "us_dataIO.h"
#include "us_extern.h"
#include "us_math_bf.h"
#include "us_model.h"
#include "us_simparms.h"

#include <atomic>
#include <functional>
#include <memory>

#ifndef DbgLv
#define DbgLv(a) if(dbg_level>=a)qDebug() //!< debug-level-conditioned qDebug()
#endif

//! \brief Module to calculate simulation data by AST Finite Volume Method
class US_UTIL_EXTERN US_LammAstfvm : public QObject
{
   Q_OBJECT

   public:

      //! \brief Finite volume mesh for ASTFVM solution
      class Mesh 
      {
         public: 
   
            //! \brief Changeable non-ideal mesh
            //! \param xl    Left X (radius) value
            //! \param xr    Right X (radius) value
            //! \param Nelem Number of elements
            //! \param Opt   Mesh option (0 for uniform)
            Mesh( double, double, int, int );

            //! \brief Destroy mesh
            ~Mesh();

            // Owns raw arrays; copying would double-delete them
            Mesh( const Mesh& )              = delete;
            Mesh&   operator=( const Mesh& ) = delete;

            //! \brief Initialize mesh
            //! \param s  Sedimentation coefficient
            //! \param D  Diffusion coefficient
            //! \param w2 Omega squared
            void InitMesh( double, double, double );

            //! \brief Refine mesh
            //! \param u0     Current concentration array
            //! \param u1     Next concentration array
            //! \param ErrTol Error tolerance
            void RefineMesh( double*, double*, double );

            //! \brief Refine mesh around a specific radial interval
            //! \param r_min  Start of refinement region
            //! \param width  Width of refinement region
            //! \param ErrTol Error tolerance
            void    RefineAround( double, double, double );

            int     Nv;       //!< Number of grids
            int     Ne;       //!< Number of elements
            double* x;        //!< radius coordinates of grids

         private:
            int     dbg_level;       // debug level
            int     MaxRefLev;
            int     MonScale;
            double  MonCutoff;
            double  SmoothingWt;
            int     SmoothingCyl;

            int*    Eid;      // elem id
            int*    RefLev;   // refinement level of an elem
            double* MeshDen;  // desired mesh density
            int*    Mark;     // ref/unref marker

            // private functions
            void        ComputeMeshDen_D3( const double*, const double* ) const;
            static void Smoothing( int, double*, double, int );
            void        Unrefine( double );
            void        Refine( double );
      };

      //! \brief Salt and co-sedimenting buffer data for co-sedimenting solves
      class US_UTIL_EXTERN CosedData
      {
         public:
            //! \brief Construct an empty CosedData container
            CosedData();

            //! \brief Create salt data (legacy single co-sedimenting solute)
            //! \param amodel    Model with all components to simulate
            //! \param asparms   Simulation parameters for all components
            //! \param asim_data Simulation AUC data for all components
            CosedData( const US_Model&, const US_SimulationParameters&, US_DataIO::RawData* );

            //! \brief Create co-sedimenting data for explicit buffer components
            //! \param amodel      Model containing the sedimenting buffer component
            //! \param asparms     Simulation parameters for all components
            //! \param asim_data   Simulation AUC data for all components
            //! \param cosed_comps Explicit co-sedimenting component list
            //! \param density     Base buffer density
            //! \param viscosity   Base buffer viscosity
            CosedData( const US_Model&,
                       US_SimulationParameters,
                       US_DataIO::RawData*,
                       const QList<US_CosedComponent>*,
                       double,
                       double );

            //! \brief Destroy co-sedimenting data
            ~CosedData();

            //! \brief Initialize time & concentration arrays for legacy salt
            void initSalt();

            //! \brief Interpolate concentration of legacy single salt solute
            //! \param N     Number of elements in arrays
            //! \param x     X (radius) array
            //! \param t     Current time value
            //! \param Csalt Concentration of salt for current time
            void                              InterpolateCSalt( int, const double*, double, double* );

            //! \brief Interpolate and accumulate density/viscosity increments
            //!        for all co-sedimenting buffer components at (x, t)
            //! \param N         Number of elements in arrays
            //! \param x         X (radius) array
            //! \param t         Current time value
            //! \param DensCosed Output density increment array
            //! \param ViscCosed Output viscosity increment array
            void                              InterpolateCCosed( int, const double*, double, double*, double* ) const;

            //! \brief Build the co-sedimenting tables for a buffer's sedimenting components
            //! \param model    Model supplying the run's settings (its components are not simulated)
            //! \param simparams Simulation parameters of the run
            //! \param auc_data Simulated-data grid (scan times and radii) the tables are made for
            //! \param buffer   Buffer with the co-sedimenting components
            //! \param error    If given, set to the reason when nothing could be built (empty otherwise)
            //! \param proceed  If given, called with the component name before each component simulation;
            //!                 returning false cancels the build
            //! \returns       The tables; nullptr with an empty error when the buffer has no sedimenting
            //!                 component or proceed cancelled, nullptr with an error text on failure
            static std::unique_ptr<CosedData> create( const US_Model&                                   model,
                                                      const US_SimulationParameters&                    simparams,
                                                      US_DataIO::RawData*                               auc_data,
                                                      const US_Buffer&                                  buffer,
                                                      QString*                                          error   = nullptr,
                                                      const std::function<bool( const QString& name )>& proceed = {} );

            //! \brief Check whether these tables fit a buffer and simulation parameters for a run
            //! \param simparams Simulation parameters of the run
            //! \param buffer    Buffer of the run
            //! \param t_end     Time of the run's last scan in seconds (0 to skip the coverage check)
            //! \returns        True when the tables can be used as they are
            bool                              is_suitable( const US_SimulationParameters&, const US_Buffer&, double t_end ) const;

            //! \brief Check whether cached co-sedimenting data matches current parameters
            bool is_suitable( const US_SimulationParameters&, const QList<US_CosedComponent>&, double, double, double, double )
               const;

            US_DataIO::RawData                sa_data; //!< 1-component simulation for co-sed
            QMap<QString, US_DataIO::RawData> cosed_comp_data;
            QList<US_CosedComponent>          cosed_components;
            US_Model                          model;    //!< co-sed model
            US_SimulationParameters           simparms; //!< co-sed simulation parameters
            bool                              is_empty = true;

         private:
            int                                            Nx        = 0;       // number of points in radial direction
            int                                            Nt        = 0;       // number of points in time direction
            int                                            scn       = 0;       // index to next available salt data scan
            double*                                        xs        = nullptr; // grids in radial direction
            double                                         t0        = 0.0;     // 1st time intervals in use.
            double                                         t1        = 0.0;     // 2nd time intervals in use.
            double*                                        Cs0       = nullptr; // salt concentration for the 1st time interval
            double*                                        Cs1       = nullptr; // salt concentration for the 2nd time interval
            int                                            dbg_level = 0;       // debug level
            double                                         dens      = 0.0;     // base density
            double                                         visc      = 0.0;     // base viscosity
            double                                         meniscus  = 0.0;
            double                                         bottom    = 0.0;
            double                                         bottom_position = 0.0;
            double                                         rotorcoeffs[2]{};
            bool                                           band_forming   = false;
            double                                         overlay_volume = 0.0;
            double                                         cp_angle       = 0.0;
            double                                         cp_pathlen     = 0.0;
            double                                         temperature    = 0.0;
            QVector<US_SimulationParameters::SpeedProfile> speed_step;
            QVector<double>                                xsVec;  // Vector for xs
            QVector<double>                                Cs0Vec; // Vector for Cs0
            QVector<double>                                Cs1Vec; // Vector for Cs1
      };

      CosedData*                         saltdata            = nullptr; //!< data handle for co-sedimenting
      US_Math_BF::Band_Forming_Gradient* bandFormingGradient = nullptr; //!< band-forming gradient handle
      QMap<QString, US_DataIO::RawData>  cosed_comp_data;               //!< per-component co-sed scans

      //! \brief Create Lamm equations AST Finite Volume Method solver
      //! \param rmodel     Reference to model on which solution is based
      //! \param rsimparms  Reference to simulation parameters
      //! \param parent     Parent object (may be nullptr)
      US_LammAstfvm( US_Model&, US_SimulationParameters&, QObject* = nullptr );

      //! \brief Destroy FVM solver (frees only solver-owned gradient/cosed state)
      ~US_LammAstfvm() override;

      //! \brief Main method to calculate FVM solution
      //! Input-space contract: model components are solved with buffer-corrected
      //! (experimental-space) s and D for Cases 0 (ideal), 1 (concentration-
      //! dependent), and 3 (compressibility), whereas Case 2 (co-sedimenting)
      //! expects s and D in 20,W space for the non-salt solutes and adjusts them
      //! locally for salt (the legacy salt component is passed unadjusted to
      //! US_Astfem_RSA).
      //! \param sim_data Reference to simulated AUC data to produce
      //! \returns        Non-zero if invalid inputs, timestate failure, multiple non-ideal conditions,
      //!                 or if the buffer's co-sedimenting or band-forming gradient data is unusable.
      //!                 Reacting models (`!model.associations.isEmpty()`) and multi-speed co-sedimenting buffer runs return non-zero.
      int  calculate( US_DataIO::RawData& );

      //! \brief Set buffer parameters: density, compressibility, and optional prebuilt gradients.
      //!        When the buffer carries explicit co-sedimenting or diffusing components
      //!        (!buffer.cosed_component.isEmpty()), the solver expects model component s and D
      //!        at 20,w reference conditions and scales them locally for run temperature and the
      //!        evolving buffer gradient. Without cosed_component entries, model s and D are used
      //!        directly at run conditions unless adjusted upstream.
      //! \param buffer Buffer object to examine
      //! \param bfg    Optional caller-owned band-forming gradient (may be nullptr)
      //! \param csD    Optional caller-owned co-sedimentation data (may be nullptr)
      void   set_buffer( US_Buffer, US_Math_BF::Band_Forming_Gradient* = nullptr, CosedData* = nullptr );

      //! \brief Calculate solution for a model component
      //! \param compx Index to model component to use in solution pass
      //! \returns     Non-zero if multiple non-ideal conditions
      int  solve_component( int ); 

      //! \brief Set the mesh speed factor: 1.0 (moving) or 0.0 (non-moving)
      //! \param speed   Mesh speed factor of 1.0 or 0.0
      void SetMeshSpeedFactor( double );

      //! \brief Set the mesh refinement option:  1 to refine, 0 to not refine
      //! \param Opt     Mesh refinement option flag: 1/0 for yes/no.
      void SetMeshRefineOpt( int );

      //! \brief Set stop flag
      //! \param flag    Flag for whether to stop
      void setStopFlag ( bool );

      //! \brief Validate band-forming gradient and compute/recompute if needed
      //! \returns False when no usable gradient exists for the buffer
      bool   validate_bfg();

      //! \brief Validate co-sedimenting component data and compute/recompute if needed
      void   validate_csd();

      //! \brief Set a flag for whether to emit signals for movie mode.
      //! \param flag    Flag for whether or not to operate in show-movie mode.
      void setMovieFlag( bool );

      //! \brief Set the implicit weight of the predictor and corrector time steps.
      //! \param theta  0.5 = Crank-Nicolson, 1.0 = backward Euler.
      //!               Clamped to [0.5, 1.0]; default 0.55; non-finite values ignored.
      void   setImplicitWeight( double theta );

      //! \brief Return the implicit weight of the predictor and corrector time steps.
      //! \returns Current implicit weight in [0.5, 1.0]
      double implicitWeight() const
      {
         return theta_impl;
      }

   signals:
      //! \brief Signal calculation start and give maximum steps
      //! \param nsteps Number of expected total calculation progress steps
      void calc_start( int nsteps );

      //! \brief Signal calculation progress, giving running step count
      //! \param istep Current progress step count
      void calc_progress( int istep );

      //! \brief Signal that calculations are complete
      void calc_done( void );

      //! \brief Signal component progress, giving running component number
      //! \param icomp Current component begun (1,...)
      void comp_progress( int icomp );

      //! \brief Signal that calculation step is complete.
      //! The connected slot receives the radius vector and concentration
      //! array from loops in calculate functions.
      void new_scan     ( QVector< double >*, double* );

      //! \brief Signal component progress, giving running component number
      //! The connected slot receives the scan time value from calc. functions.a
      void new_time     ( double );

   private:
      bool                      owns_bfg      = false; //!< true if bandFormingGradient was allocated by this solver
      bool                      owns_saltdata = false; //!< true if saltdata was allocated by this solver

      US_Model&                 model;       // input model
      US_SimulationParameters&  simparams;   // input simulation parameters
      US_DataIO::RawData*       auc_data = nullptr; // input/output AUC data

      US_AstfemMath::MfemData   af_data{}; // internal data

      Mesh*                     msh = nullptr; // radial grid

      int     NonIdealCaseNo;  // non-ideal case number
                               // = 0 : ideal, constant s, D
                               // = 1 : concentration dependent
                               // = 2 : co-sedimenting
                               // = 3 : compressibility

      double  sigma;           // constant for concentration dependence (s)
      double  delta;           // constant for concentration dependence (D)
                               // non-ideal case
                               // s = s_0/(1+sigma*C), D=D_0/(1+delta*C)

      double                    density       = DENS_20W; // buffer density
      double                    viscosity     = VISC_20W; // buffer viscosity
      double                    compressib    = 0.0;      // factor for compressibility
      bool                      manual        = false;    // manual unscaled buffer values
      bool                      cosed_needed  = false;    // sedimenting buffer component present
      bool                      codiff_needed = false;    // diffusing gradient component present
      double                    vbar_salt     = 0.0;      // vbar of the salt
      QList<US_CosedComponent>  cosed_components;         // buffer co-sedimenting/diffusing components
      US_Buffer                 buffer_;                  // buffer given to set_buffer()

      double  MeshSpeedFactor; // = 1: mesh following sedimentation
                               // = 0: fixed mesh in each time step

      int     MeshRefineOpt;   // = 1: perform mesh local refinement
                               // = 0: no mesh refinement

      int     comp_x;          // current component index
      int     dbg_level;       // debug level

      std::atomic<bool>         stopFlag;        // flag to stop processing (set from any thread)
      bool    movieFlag;       // flag to operate in show-movie mode

      double                    param_m;                      // m of cell (meniscus)
      double                    param_b;                      // b of cell (bottom)
      double                    param_s20w        = 0.0;      // standard (20 C water) s value
      double                    param_D20w        = 0.0;      // standard (20 C water) D value
      double                    param_s           = 0.0;      // base s value (sedimentation coefficient)
      double                    param_D           = 0.0;      // base D value (diffusion coefficient)
      double                    param_dens_tb     = DENS_20W; // run-temp buffer density
      double                    param_visc_tb     = VISC_20W; // run-temp buffer viscosity
      double                    param_wdens_ratio = 1.0;      // water density, run temp / 20 C
      double                    param_wvisc_ratio = 1.0;      // water viscosity, run temp / 20 C
      double                    param_w2;                     // rpm-based omega-sq-t, w2=(rpm*pi/30)^2
      double                    param_w2_t0   = 0.0;          // omega-squared at t0
      double                    param_w2_t0dt = 0.0;          // omega-squared at t0+dt
      QVector<double>           rpm_timestate;                // flattened per-second rpm profile
      QVector<double>           w2t_timestate;                // flattened per-second w2t profile

      double  err_tol;         // error tolerance for mesh refinement
      double                    theta_impl = 0.55; // implicit weight of predictor/corrector steps

      double  d_coeff[ 6 ];    // SD Adjust buffer density coefficients
      double  v_coeff[ 6 ];    // SD Adjust buffer viscosity coefficients

      // private functions

      void                      set_bfg( US_Math_BF::Band_Forming_Gradient*, bool );
      void                      set_csd( CosedData*, bool );
      void                      prepare_cosed_data();
      static void effectiveBaseProperties( const US_Math_BF::CosedPartition&, const US_Buffer&, double, double&, double& );
      static QList<US_CosedComponent> normalizeSedComponents( const QList<US_CosedComponent>& );
      static QString                  cosedCompKey( const US_CosedComponent& );

      //! \brief Get the non-ideal case number from model parameters
      //! \returns Non-zero if multiple non-ideal conditions
      int  nonIdealCaseNo( void );

      //! \brief Set up non-ideal case type 1 (concentration-dependent)
      //! \param sigma_k Sigma constant to modify sedimentation coefficient
      //! \param delta_k Delta constant to modify diffusion coefficient
      void SetNonIdealCase_1( double, double );

      //! \brief Set up non-ideal case type 2 (co-sedimenting)
      void SetNonIdealCase_2( void   );

      //! \brief Set up non-ideal case type 3 (compressibility)
      //! \param mropt   Reference to mesh refine option flag to set
      //! \param err_tol Reference to error tolerance factor to set
      void SetNonIdealCase_3( int&, double& );

      // Lamm equation step for sedimentation difference - predict
      void                            LammStepSedDiff_P( double, double, int, const double*, const double*, double* ) const;

      // Lamm equation step for sedimentation difference - calculate
      void LammStepSedDiff_C( double, double, int, const double*, const double*, int, const double*, const double*, double* ) const;

      // Project piecewise quadratic solution onto mesh
      void ProjectQ( int, const double*, const double*, int, const double*, double* ) const;

      // Integrate piecewise quadratic function defined on mesh
      static double            IntQs( const double*, const double*, int, double, int, double );

      // Perform quadratic interpolation to fill out radius,conc. vectors
      static void              quadInterpolate( const double*, const double*, int, const QVector<double>&, QVector<double>& );

      static void              LocateStar( int, const double*, int, const double*, int*, double* );

      // Adjust s and D arrays
      void                     AdjustSD( double, int, const double*, const double*, double*, double* ) const;

      // Integral of omega-squared from one time to another, s, over the
      // per-second speed profile
      double                   w2_integral( double, double ) const;

      static void              fun_phi( double, double* );

      static void              fun_dphi( double, double* );

      static void              fun_Iphi( double, double* );

      static double            IntQ( const double*, const double*, double, double );


      static void              LsSolver53( int, double**, double*, double* );

      // load internal data from caller's raw data
      void                     load_mfem_data( US_DataIO::RawData&, US_AstfemMath::MfemData&, bool = true ) const;

      // store internal data to caller's raw data
      void                     store_mfem_data( US_DataIO::RawData&, US_AstfemMath::MfemData& ) const;

      mutable QVector<int>     scratch_ke_;
      mutable QVector<double>  scratch_mem_;
      mutable QVector<double>  scratch_rhs_;
      mutable QVector<double>  scratch_mtx_data_;
      mutable QVector<double*> scratch_mtx_;
      mutable QVector<double>  scratch_ux_;
      mutable QVector<double>  scratch_xi_;
      mutable QVector<double>  scratch_visc_;
      mutable QVector<double>  scratch_dens_;
};
#endif
