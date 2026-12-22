//! \file us_2dsa_process.h
#ifndef US_2DSA_PROCESS_H
#define US_2DSA_PROCESS_H

#include <QtCore>
#include <memory>

#include "us_dataIO.h"
#include "us_db2.h"
#include "us_extern.h"
#include "us_lamm_astfvm.h"
#include "us_math_bf.h"
#include "us_model.h"
#include "us_noise.h"
#include "us_sim_cache.h"
#include "us_simparms.h"
#include "us_solute.h"
#include "us_widgets.h"
#include "us_worker_2d.h"

#ifndef DbgLv
#define DbgLv(a) if(dbg_level>=a)qDebug()
#endif

#ifndef SS_DATASET
#define SS_DATASET US_SolveSim::DataSet
#endif

//! \brief Record of one 2DSA fit task, kept for grid visualization
struct US_2dsaTaskRecord
{
      int                         iter     = 0;     //!< Refinement iteration index (0,...)
      int                         depth    = 0;     //!< Task depth (0 for subgrid tasks)
      int                         taskx    = 0;     //!< Task index (subgrid index, depth 0)
      int                         mmtype   = 0;     //!< Pass type: 0 none, 1 meniscus/bottom,
                                                    //!<  2 Monte Carlo
      int                         mmiter   = 0;     //!< Meniscus/Monte Carlo pass (0,...)
      int                         noisf    = 0;     //!< Noise flag of the task (0-3)
      int                         typeref  = 0;     //!< Refinement type of the task
      bool                        final    = false; //!< Flag: final NNLS of an iteration
      bool                        done     = false; //!< Flag: results have been received
      double                      variance = 0.0;   //!< Fit variance (when done)
      QVector<US_Solute>          isolutes;         //!< Input solutes of the task
      QVector<US_Solute>          csolutes;         //!< Calculated (non-zero) solutes
      QVector<double>             ti_noise;         //!< Fitted TI noise (when done)
      QVector<double>             ri_noise;         //!< Fitted RI noise (when done)
      //! Data set (data and simulation parameters) the task fitted, shared by
      //!  the records of a pass, so the task can be computed again
      std::shared_ptr<SS_DATASET> dset;
      //! Simulation cache of the fit (while the fit keeps it)
      std::weak_ptr<US_SimCache>  simcache;
};

//! \brief 2DSA Processor object

/*! \class US_2dsaProcess
 *
    This class sets up a set of 2DSA simulations for a
    grid across an s and k range. It divides the refinements
    in the grid across a specified number of worker threads.
*/
class US_2dsaProcess : public QObject
{
   Q_OBJECT

   public:

      //! The type of refinement used
      enum RefineType { UGRID, LUGRID, RLGRID, SOLCO, CLIPLO };

      //! The state of a task
      enum TaskState  { READY, WORKING, ABORTED };

      //! \brief Create a 2DSA processor object
      //! \param dsets     Pointer to input experiment data
      //! \param parent    Pointer to parent object
      explicit US_2dsaProcess( QList<SS_DATASET*>&, QObject* = nullptr );

      //! \brief Destroy the 2DSA processor object and owned co-sedimenting data
      ~US_2dsaProcess() override;

      //! \brief Get the simulation cache of the current fit (none when no
      //!        fit runs, or when debug text turns caching off)
      std::shared_ptr<US_SimCache> sim_cache( void ) const
      {
         return simcache;
      }

      //! \brief Start the fit calculations
      //! \param sll     s lower limit
      //! \param sul     s upper limit
      //! \param nss     number of s steps
      //! \param kll     k lower limit
      //! \param kul     k upper limit
      //! \param nks     number of k steps
      //! \param ngr     number of grid refinements
      //! \param nthr    number of threads
      //! \param noif    noise flag: 0-3 for none|ti|ri|both
      void start_fit( double, double, int, double, double, int,
                      int, int, int );

      //! \brief Set up iteration-related parameters for a fit
      //! \param mxiter  Maximum refinement iterations
      //! \param mciter  Number of monte carlo iterations
      //! \param mniter  Number of meniscus iterations
      //! \param vtoler  Variance difference tolerance
      //! \param menrng  Meniscus range
      //! \param cff0    Constant f/f0 (or 0.0)
      //! \param jgref   Flag of refine/solute type
      //! \param fittyp  Flag of fit: 0-3 -> none,meni,bott,menbot
      void set_iters( int, int, int, double, double, double, int,
                      int = 0 );

      //! \brief Get results upon completion of all refinements
      //! \param da_sim  Calculated simulation data
      //! \param da_res  Residuals data (exper - simul)
      //! \param da_mdl  Composite model
      //! \param da_tin  Time-invariant noise (or null)
      //! \param da_rin  Radially-invariant noise (or null)
      //! \returns       Success flag:  true if successful
      bool get_results( US_DataIO::RawData*, US_DataIO::RawData*,
                        US_Model*, US_Noise*, US_Noise* );

      //! \brief Get results upon completion of all refinements
      //! \param mp_val  Calculated simulation data
      //! \returns       Success flag:  true if successful
      bool get_values( QMap< QString, QString >& );

      //! \brief Stop the current fit processing
      void stop_fit(       void );

      //! \brief Clear all data memory for the processor
      void clear_data(     void );

      //! \brief Estimate progress steps after depth 0
      //! \param ncsol Number of last calculated solutes
      //! \returns     Number of estimated remaining steps
      int  estimate_steps( int  );

      //! \brief Precompute shared co-sedimenting and band-forming gradient data
      void                            calculate_cosedimenting_component( void );

      //! \brief Get the co-sedimenting data shared with the workers
      //! \returns       The data, or null when none is needed
      const US_LammAstfvm::CosedData* cosed_data( void ) const
      {
         return csD.get();
      }

      //! \brief Get the band-forming gradient shared with the workers
      //! \returns       The gradient, or null when none is needed
      US_Math_BF::Band_Forming_Gradient* band_gradient( void ) const
      {
         return bfg;
      }

      //! \brief Get message for last error
      //! \returns       Message about last error
      QString lastError( void ) { return errMsg; }

      //! \brief Get the records of all fit tasks of the current
      //!        (or last) meniscus/Monte Carlo iteration
      //! \returns  List of task records in the order queued
      QList<US_2dsaTaskRecord> task_records( void ) const
      {
         return task_recs;
      }

      // Number of doubles in a solute object
      static const int solute_doubles = sizeof( US_Solute ) / sizeof( double );

private:

      signals:
      void progress_update(  int  );
      void process_complete( int  );
      void stage_complete(   int,     int  );
      void message_update(   QString, bool );
      void task_recorded( void );

   private:
      QList< SS_DATASET* >&      dsets;      // List of dataset pointers

      long int maxrss;

      long int max_rss( void );

      QList< WorkerThread2D* >   wthreads;   // worker threads
      QList< WorkPacket2D >      job_queue;  // job queue

      QVector< int >             wkstates;   // worker thread states
      QVector< int >             wkdepths;   // worker thread depths
      QVector< int >             tkdepths;   // task packet depths

      QVector< double >          sigmas;     // monte carlo sigma variations
      QVector< double >          normv;      // norm values for A columns
      QList< double >            itvaris;    // iteration variances

      QList< QVector< US_Solute > > c_solutes;  // calculated solutes
      QList< QVector< US_Solute > > orig_sols;  // original solutes
      QList< QVector< US_Solute > > ical_sols;  // iteration calculated solutes
      QList<US_2dsaTaskRecord>             task_recs;  // records of fit tasks
      std::shared_ptr<SS_DATASET>          rec_dset;   // data set of the records
      QList<QMap<int, QVector<US_Solute>>> ord_results;
      // task results by depth, taskx (ordered)

      US_DataIO::EditedData*     edata;      // experimental data (mc_iter)
      US_DataIO::EditedData*     bdata;      // base experimental data
      US_DataIO::EditedData      wdata;      // work experimental data

      US_DataIO::RawData         sdata;      // simulation data
      US_DataIO::RawData         sdata1;     // simulation data (mc iter 1)

      US_DataIO::RawData         rdata;      // residuals data

      US_Model                   model;      // constructed model

      US_Noise                   ti_noise;   // time-invariant noise
      US_Noise                   ri_noise;   // radially-invariant noise
      
      US_SimulationParameters*   simparms;   // simulation parameters

      QList<US_CosedComponent>                  cosed_components;      // co-sedimenting buffer components
      US_Math_BF::Band_Forming_Gradient*        bfg = nullptr;         // band-forming gradient
      std::shared_ptr<US_LammAstfvm::CosedData> csD;                   // co-sedimenting simulation data, shared with workers
      bool                                      codiff_needed = false; // band-forming gradient needed
      bool                                      cosed_needed  = false; // co-sedimenting simulation needed

      QObject*   parentw;      // parent object

      QString    errMsg;       // message from last error
      QString    s_rfiter;     // current process refine iteration as text
      QString    s_mmiter;     // current process mc/fit iteration as text
      QString    s_variance;   // current process variance as text
      QString    s_meniscus;   // current process meniscus as text
      QString    s_bottom;     // current process bottom as text

      int        dbg_level;    // debug level
      int        nthreads;     // number of worker threads
      int        nssteps;      // number of s steps
      int        nksteps;      // number of k steps
      int        ngrefine;     // number of grid refinements
      int        jgrefine;     // grid refinement type flag (+ve., -1, -2)
      int        nctotal;      // number of total compute-progress steps
      int                           ncfirst;      // compute-progress steps of a model's first iteration
      int        kcsteps;      // count of completed progress steps
      int        noisflag;     // noise out flag: 0(none), 1(ti), 2(ri), 3(both)
      int        nscans;       // number of experiment scans
      int        npoints;      // number of reading points per experiment scan
      int        nsubgrid;     // number of subgrids (tasks)
      int        kctask;       // count of completed subgrid tasks
      int        kstask;       // count of started subgrid tasks;
      int        mmiters;      // number of meniscus or monte carlo iterations
      int        mmtype;       // mm type: 0,1,2 for NONE|MENISCUS|MONTECARLO
      int        maxtsols;     // maximum number of task solutes
      int        mintsols;     // minimum number of depth 1ff task solutes
      int        maxdepth;     // maximum depth of iteration jobs
      int        maxiters;     // maximum number of refinement iterations
      int        r_iter;       // refinement iteration index
      int        mm_iter;      // meniscus/MC iteration index
      int        ntisols;      // number total task input solutes
      int        ntcsols;      // number total task computed solutes
      int        fit_type;     // fit type flag: 0-3 => none,meni,bott,menbot

      bool                                      abort = false; // flag used with stop_fit clicked

      std::shared_ptr<US_SimCache>  simcache;     // simulation cache of the fit
      bool       fnoionly;     // flag to use noise flag on final call only
      bool       ff_none;      // fit flag: no fits
      bool       ff_omeni;     // fit flag: only fit-meniscus
      bool       ff_obott;     // fit flag: only fit-bottom
      bool       ff_menbot;    // fit flag: fit-meniscus+bottom
      bool       ff_meni;      // fit flag: fit-meniscus (omeni or menbot)
      bool       ff_bott;      // fit flag: fit-bottom (obott or menbot)
      bool                                 ord_merge = false; // debug flag: merge results in task order
      int                                  pool_set  = 0;     // debug merge pool size (0 for default)
      int                                  pool_lim  = 0;     // working merge pool size override

      double     slolim;       // s lower limit
      double     suplim;       // s upper limit
      double     klolim;       // k lower limit
      double     kuplim;       // k upper limit
      double     gdelta_s;     // grid delta in s
      double     gdelta_k;     // grid delta in k
      double     sdelta_s;     // subgrid delta in s
      double     sdelta_k;     // subgrid delta in k
      double     varitol;      // variance difference tolerance
      double     vari_curr;    // current variance
      double     menrange;     // meniscus range
      double     mendelta;     // meniscus delta per iteration
      double     cnstff0;      // constant f/f0 (or 0.0)

      QElapsedTimer      timer;        // timer for elapsed time measure

   private slots:
      void queue_task( WorkPacket2D&, double, double,
                       int, int, int, QVector< US_Solute > );
      void process_job(      WorkerThread2D* );
      void process_final(    WorkerThread2D* );
      void step_progress(    int );
      void final_computes(   void );
      void iterate(          void );
      void set_meniscus(     void );
      void set_monteCarlo(   void );
      void set_gaussians(    void );
      void requeue_tasks(    void );
      void submit_job(       WorkPacket2D&, int );
      void free_worker(      int  );
      int  running_at_depth( int );
      int  queued_at_depth(  int );
      int  jobs_at_depth(    int );
      QString pmessage_head( void );
      WorkPacket2D next_job( void );
      bool memory_check    ( void );
      void         record_result( const WorkPacket2D&, bool );
      void         record_task( const WorkPacket2D&, bool );
      void         process_ordered( const WorkPacket2D& );
      void         submit_ready( void );
      int          merge_limit( void );
      void         reset_merge( void );
};
#endif

