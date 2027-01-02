//! \file us_solve_sim.h
#ifndef US_SOLVE_SIM_H
#define US_SOLVE_SIM_H

#include <QtCore>
#include <algorithm>

#include "us_astfem_math.h"
#include "us_astfem_rsa.h"
#include "us_dataIO.h"
#include "us_model.h"
#include "us_noise.h"
#include "us_settings.h"
#include "us_sim_cache.h"
#include "us_simparms.h"
#include "us_solute.h"
#include "us_solution.h"
#include "us_zsolute.h"

#define SIMPARAMS US_SimulationParameters
#ifndef _NORM_CUTOFF_
#define _NORM_CUTOFF_ 1.00
#endif

//! \brief Solve a simulation, using an experiment data set,
//! a model, and simulation parameters
//!
//! The central method used herein is calc_residuals().

class US_UTIL_EXTERN US_SolveSim : public QObject
{
 Q_OBJECT

  public:

    //! Class containing information for each data set input to calc_residuals()
    class US_UTIL_EXTERN DataSet
    {
        public:
            QString                 requestID;    //!< Request ID for 2DSA/GA
            QString                 auc_file;     //!< Raw AUC file path
            QString                 edit_file;    //!< Edit file path
            QString                 tmst_file;    //!< TimeState file path
            QString                 model_file;   //!< Model file path
            QList< QString >        noise_files;  //!< Path(s) of noise file(s)
            US_DataIO::EditedData   run_data;     //!< Experiment data
            US_Model                model;        //!< Model input and output
            SIMPARAMS               simparams;    //!< Simulation parameters
            US_Solution             solution_rec; //!< Solution record
            double                  viscosity;    //!< Solution buffer viscosity
            double                  density;      //!< Solution buffer density
            double                  compress;     //!< Sol.buff. compressibility
            double                  temperature;  //!< Average run temperature

            double            vbar20;             //!< VBar at 20 degrees C
            double            vbartb;             //!< VBar at temperature
            double            s20w_correction;    //!< s data correction
            double            D20w_correction;    //!< D data correction
            double            rotor_stretch[ 2 ]; //!< Stretch coefficients
            double            centerpiece_bottom; //!< Base bottom
            double            zcoeffs[ 4 ];       //!< Solute Z coefficients

            int               solute_type;        //!< Solute type (0,1,2)
            bool              manual;             //!< visc.,dens. manual
    };

    //! Class for communicating simulation
    class US_UTIL_EXTERN Simulation
    {
      public:

         Simulation();

         double                variance;   //!< Total variance
         double                xnormsq;    //!< X-norm squared
         double                alpha;      //!< Tikhonov regularization factor
         QVector< double >     variances;  //!< Variances for data sets
         QVector< double >     ti_noise;   //!< Time-invariant noise 
         QVector< double >     ri_noise;   //!< Radially-invariant noise
         QVector< US_Solute >  solutes;    //!< Input/Output solutes
         QVector< US_ZSolute > zsolutes;   //!< Input/Output solutes
         long int              maxrss;     //!< Running max rss memory in KB
         int                   noisflag;   //!< Calculated-noise flag: 0-3
         int                   dbg_level;  //!< Debug level
         bool                  dbg_timing; //!< Debug-timing-prints flag
         US_DataIO::RawData    sim_data{}; //!< Simulation data
         US_DataIO::RawData    residuals{}; //!< Residuals data (run-sim-noi)
    };

    //! Constructor for the SolveSim class
    //!
    //! \param data_sets      The set of data sets for which to solve
    //! \param thrnrank       Thread number or processor rank (1,...)
    //! \param signal_wanted  Flag whether to emit progress signals
    US_SolveSim        ( QList< DataSet* >&, int, bool = false );

    //! \brief Non-negative least squares for concentrations with algebraic
    //!        removal of time-invariant (TI) and/or radially-invariant (RI)
    //!        noise, each data set having its own noise vectors
    //!
    //! For given concentrations, the least-squares TI noise (one value per
    //! radius) and RI noise (one value per scan) of a data set are the mean
    //! residuals over its scans and over its radii.  Eliminating them
    //! projects the data and each simulation onto the complement of the
    //! noise subspace:  the data rows of each data set are centered by their
    //! per-scan means (RI), per-radius means (TI), or both.  The
    //! concentrations are the NNLS solution of the projected system; the
    //! noise vectors follow from the removed means.
    //!
    //! \param noisflag  Noise flag:  1 = TI, 2 = RI, 3 = TI and RI
    //! \param nscans    Number of scans of each data set
    //! \param npoints   Number of radial points of each data set
    //! \param nsolutes  Number of solutes (columns of A)
    //! \param narows    Rows in each A column:  the nscans*npoints data rows
    //!                  (scan-major) of each data set in turn, followed by
    //!                  any Tikhonov rows
    //! \param nnls_a    A matrix, column-major (overwritten)
    //! \param nnls_b    B vector with narows values (overwritten)
    //! \param nnls_x    Output concentrations (nsolutes values)
    //! \param tinvec    Output TI noise (npoints values of each data set in
    //!                  turn), if noisflag has 1
    //! \param rinvec    Output RI noise (nscans values of each data set in
    //!                  turn), if noisflag has 2
    //! \param abort_flag Optional pointer to a flag that stops the NNLS
    //!                  solve (return code 3) when it becomes true
    //! \param out_active Optional output vector filled with the active column
    //!                  indices (x > 0, ascending);  empty if the solve failed
    //! \returns         Return code of US_Nnls::solve
    static int              nnls_noise( int                      noisflag,
                                        const QVector<int>&      nscans,
                                        const QVector<int>&      npoints,
                                        int                      nsolutes,
                                        int                      narows,
                                        QVector<double>&         nnls_a,
                                        QVector<double>&         nnls_b,
                                        QVector<double>&         nnls_x,
                                        QVector<double>&         tinvec,
                                        QVector<double>&         rinvec,
                                        const std::atomic<bool>* abort_flag = nullptr,
                                        QVector<int>*            out_active = nullptr );

    //! \brief nnls_noise with A, B and the concentrations in float precision
    //!        (the float NNLS of US_Nnls;  see SimFloatNNLS).  The noise
    //!        means and the noise are computed in double;  each projected
    //!        A and B value is computed in double and rounded once.
    static int              nnls_noise( int                      noisflag,
                                        const QVector<int>&      nscans,
                                        const QVector<int>&      npoints,
                                        int                      nsolutes,
                                        int                      narows,
                                        QVector<float>&          nnls_a,
                                        QVector<float>&          nnls_b,
                                        QVector<float>&          nnls_x,
                                        QVector<double>&         tinvec,
                                        QVector<double>&         rinvec,
                                        const std::atomic<bool>* abort_flag = nullptr,
                                        QVector<int>*            out_active = nullptr );

    //! \brief Flag from debug text "SimFloatNNLS=on":  calc_residuals builds
    //!        A and B and solves the NNLS in float precision (half the memory
    //!        of A).  Independent of "SimFloat" (float simulations).
    static bool float_nnls();

    static constexpr double DEFAULT_RMS_CUTOFF          = 0.005;
    static constexpr double DEFAULT_NOISE_CANCEL_CUTOFF = 99.95;

    //! \brief Scale-invariant raw-signal and noise-cancellable solute cutoffs
    struct Cutoffs
    {
          bool   use_legacy_norm  = false;
          double rms_cut          = DEFAULT_RMS_CUTOFF;
          double norm_cut         = _NORM_CUTOFF_;
          double noise_cancel_cut = DEFAULT_NOISE_CANCEL_CUTOFF;
    };

    //! \brief Parse raw-signal and noise-cancellable solute cutoffs from debug_text
    static Cutoffs read_cutoffs( const QStringList& debug_text = US_Settings::debug_text() );

    //! \brief Variance and xnorm-squared of a fit at another regularization
    //!        parameter, from the A and B saved by calc_residuals with padAB.
    //!        A and B are only read, so threads may share them.
    //! \param alpha       Regularization parameter
    //! \param nnls_a      Saved A, (ntotal + ncols) x ncols
    //! \param nnls_b      Saved B, at least ntotal + ncols values
    //! \param ntotal      Number of data points
    //! \param ncols       Number of columns:  last_nsolutes() of that fit
    //! \param variance    Returned variance
    //! \param xnormsq     Returned sum of squared concentrations
    //! \param active_set  Optional columns with a concentration above zero:
    //!                    read to warm-start the solve, and updated
    //! \returns           False, with no fit, if A or B is too small for the counts
    static bool    refit_alpha( double                 alpha,
                                const QVector<double>& nnls_a,
                                const QVector<double>& nnls_b,
                                int                    ntotal,
                                int                    ncols,
                                double&                variance,
                                double&                xnormsq,
                                QVector<int>*          active_set = nullptr );

    //! \brief Percentage of a simulation column's energy absorbed by fitted
    //!        TI/RI noise (across all datasets in the solve)
    static double column_cancel_percent( const double* col, const QVector<int>& nscans, const QVector<int>& npoints, int noisflag );

 public slots:

    //! \brief Static function to check if implied grid size is beyond limits
    //! \param data_sets The set of data sets for which to check
    //! \param s_max     S-value maximum
    //! \param smsg      Returned size error message (if return=true)
    //! \returns         Flag of size problem existing
    static bool checkGridSize( QList< DataSet* >&, double, QString& );

    //! \brief Check if implied grid size is beyond limits
    //! \param s_max     S-value maximum
    //! \param smsg      Returned size error message (if return=true)
    //! \returns         Flag of size problem existing
    bool check_grid_size( double, QString& );

    //! \brief Calculate a simulation and the resulting residuals
    //!
    //! \param offset         Starting data-sets offset
    //! \param dataset_count  Number of data sets for which to solve
    //! \param sim_vals       Simulation parameters object
    //! \param padAB          Optional flag to pad saved A and B
    //! \param ASave          Optional pointer for saving A matrix
    //! \param BSave          Optional pointer for saving B matrix
    //! \param NSave          Optional pointer for saving norm vector
    //!
    //! ASave and BSave are for refits at other alphas (see refit_alpha) and
    //! may only be given for a fit without TI and RI noise.  With n =
    //! last_nsolutes(), the columns left after the column cutoffs (fitted to
    //! zero or not), A is column-major.  With padAB it is (ntotal + n) x n:
    //! each column holds the ntotal data rows, then n regularization rows with
    //! alpha on the diagonal;  B holds the ntotal data values and at least n
    //! zeros.  Without padAB, A is ntotal x n and B has ntotal values.
    //!
    //! With debug text "SimFloatNNLS=on" (see float_nnls) A, B and the
    //! concentrations are floats and the NNLS is the float one;  sim_data,
    //! the residuals, the noise and the variance are computed in double.
    void calc_residuals( int, int, Simulation&, bool = false,
                         QVector< double >* = 0, QVector< double >*  = 0,
                         QVector< double >* = 0 );

    //! \brief Variance and concentrations of a few solutes from the normal
    //!        equations (a fast calc_residuals for small solute sets)
    //!
    //! The Gram matrix G = A'A and c = A'b of the simulations A and the data
    //! b are summed directly from the simulations;  the concentrations are
    //! the NNLS solution of min |Rx - d| with G = R'R (Cholesky) and
    //! R'd = c, which equals the NNLS solution of min |Ax - b|;  the variance
    //! is (b'b - 2x'c + x'Gx) / N.  No A matrix, simulation sum or residuals
    //! are built:  sim_vals.sim_data and sim_vals.residuals are not set.
    //! Results agree with calc_residuals to rounding (about 1e-10 relative).
    //!
    //! Only the plain case is handled:  standard s,k solutes (solute type 0,
    //! no zsolutes), no TI or RI noise, no Tikhonov regularization, no band
    //! forming, no data at or above the OD limit, loaded time states, and a
    //! well-conditioned G.  Otherwise nothing is changed and false is
    //! returned:  call calc_residuals instead.
    //! \param offset         Starting data-sets offset
    //! \param dataset_count  Number of data sets for which to solve
    //! \param sim_vals       Simulation (input solutes;  output solutes with
    //!                       non-zero concentration, variance, variances)
    //! \returns              Flag whether calculated
    bool        calc_variance_normal( int, int, Simulation& );

    //! \brief Set a flag so that the worker aborts at the earliest opportunity
    void abort_work    ( void );

    //! \brief Whether a simulation failed (calculate() returned an error),
    //!        which stopped the work:  the results are not a valid fit, and
    //!        calc_residuals() then sets the variance, and the variance of
    //!        each data set, to NaN
    bool        solve_failed( void ) const;

    //! \brief Active column indices (x > 0, ascending) produced by the NNLS of
    //!        the most recent calc_residuals.  The indices count the columns of
    //!        the A matrix:  the solutes left after the column cutoffs.
    const QVector<int>& last_active() const
    {
       return last_active_;
    }

    //! \brief Number of fitted NNLS matrix columns (after any cutoffs) from
    //!        the most recent calc_residuals() call.
    int last_nsolutes() const
    {
       return last_nsolutes_;
    }

    //! \brief Reuse simulations from a cache, and store new ones in it
    //! \param cache  Cache shared with other threads (or 0, the default,
    //!               for none); it must outlive the calc_residuals calls.
    //!               A cache in float mode turns on the rounding of
    //!               simulations to float precision, as it stores them.
    void        set_sim_cache( US_SimCache* cache )
    {
       simcache = cache;

       if ( cache != nullptr && cache->float_mode() )
       {
          simfloat = true;
       }
    }

  signals:
    //! \brief emit a signal that includes a progress step count
    void work_progress ( int );

  private:

    enum attr_type { ATTR_S, ATTR_K, ATTR_W, ATTR_V, ATTR_D, ATTR_F };

    QList< DataSet* >& data_sets;     // Data sets for which to solve

    int                thrnrank;      // Thread number or processor rank (1,...)
    bool               signal_wanted; // Flag whether to emit progress signals

    int                d_offs;        // Current data offset
    int                noisflag;      // Calc-noise flag (0-3 for no|ti|ri|both)
    int                dbg_level;     // Debug level
    bool               dbg_timing;    // Flag whether to print timings
    std::atomic<bool>  abort{ false }; // Flag to abort at next opportunity
    std::atomic<bool>  sim_failed{ false }; // Flag that a simulation failed
    bool               calc_ti;       // Calculate-TI-noise flag
    bool               calc_ri;       // Calculate-RI-noise flag
    bool               banddthr;      // Band-forming data threshold peak enhance
    QDateTime          startCalc;     // Start calc time for elapsed time prints

    US_SimCache*       simcache; // Simulation cache (or 0)
    bool                    simfloat; // Flag to round simulations to float precision
    bool                    nnlsfloat; // Flag to solve the NNLS in float precision
    QVector<int>            last_active_;       // Active column indices from last NNLS solve
    int                     last_nsolutes_ = 0; // Fitted column count from last calc_residuals()

    // calc_residuals with A, B and the concentrations of type T (double, or
    //  float for nnlsfloat)
    template <class T> void calc_residuals_t( int, int, Simulation&, bool, QVector<double>*, QVector<double>*, QVector<double>* );

    // Data set key of the simulation cache, kept with the parameter values
    // that the simulator may change (so the key is renewed when they do)
    class DsetKey
    {
       public:
          const DataSet*               dset;
          const US_DataIO::EditedData* edata;
          const void*                  tsobj;
          int                          nspeeds;
          int                          nsimprofs;
          bool                         sim;
          QByteArray                   key;
    };
    QList<DsetKey> dskeys; // Data set keys of a calc_residuals

    // Simulate a single-component model for a data set, or get the
    //  simulation from the cache (in float form with simfloat);  returns
    //  the cache key (if any)
    QByteArray     simulate( US_Model&, DataSet*, US_DataIO::EditedData*, US_SimCache::Sim& );

    // Band forming:  hold a simulation within the thresholds (it becomes a
    //  simulation of its own, in double form);  returns flag if all-zero
    bool           threshold_sim( US_SimCache::Sim& );

    // Mark the results invalid (NaN variance, one NaN variance per data
    //  set) if a simulation failed
    void           mark_failed_solve( Simulation&, int );

 private slots:
    // Limit data to thresholds
    bool data_threshold    ( US_DataIO::RawData*,
                             double, double, double, double );

    // Limit data to thresholds  (experiment data version)
    bool data_threshold    ( US_DataIO::EditedData*,
                             double, double, double, double );

    // Set a model component attribute value
    void set_comp_attr     ( US_Model::SimulationComponent&,
                             US_Solute&, int );

    // Output a debug print of time for a labelled event
    void DebugTime         ( QString );

    double angle_vectors( QVector<double>&, QVector<double>&, int );
    double angle_vectors( double*, double*, int );


};
#endif

