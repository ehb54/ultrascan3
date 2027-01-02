//! \file us_worker_pc.h
#ifndef US_WORKER_PC_H
#define US_WORKER_PC_H

#include <QtCore>
#include <memory>

#include "us_dataIO.h"
#include "us_extern.h"
#include "us_model.h"
#include "us_noise.h"
#include "us_sim_cache.h"
#include "us_simparms.h"
#include "us_solve_sim.h"
#include "us_zsolute.h"

#ifndef DbgLv
#define DbgLv(a) if(dbg_level>=a)qDebug()
#endif

//! \brief Worker thread task packet
typedef struct work_packet_pc_s
{
   int     thrn;       //!< thread number (1,...)
   int     taskx;      //!< task index (0,...)
   int     depth;      //!< depth (0->fit, 1->alpha-scan)
   int     state;      //!< state flag (0-3 for READY,RUNNING,COMPLETE,ABORTED)
   int     noisf;      //!< noise flag (0-3 for NONE,TI,RI,BOTH)
   int                            nnls_cols = -1;   //!< fitted A-matrix columns for alpha scan (< 0 uses isolutes.size())
   bool                           refit_ok  = true; //!< false if the saved A,B do not fit the counts

   double  str_y;      //!< model start y value
   double  end_y;      //!< model end   y value
   double  par1;       //!< sigmoid model par1 value
   double  par2;       //!< sigmoid model par2 value
   double  par3;       //!< power law model par3 value

   QVector< US_ZSolute >    isolutes;    //!< input solutes
   QVector< US_ZSolute >    csolutes;    //!< computed solutes
   QVector< double >        ti_noise;    //!< computed ti noise
   QVector< double >        ri_noise;    //!< computed ri noise
   QVector< double >*       psv_nnls_a;  //!< pointer to nnls A matrix
   QVector< double >*       psv_nnls_b;  //!< pointer to nnls B matrix

   QList< US_SolveSim::DataSet* > dsets; //!< list of data set object pointers
   US_SolveSim::Simulation  sim_vals;    //!< simulation values

   std::shared_ptr<US_SimCache>   simcache; //!< simulation cache (or none)
} WorkPacketPc;

//! \brief Worker thread to do the actual computational work of PCSA analysis

//! \class WorkerThreadPc
//! This class is for each of the individual worker threads that do the
//! actual computational work of PCSA analysis.
class WorkerThreadPc : public QThread
{
   Q_OBJECT

   public:
      WorkerThreadPc( QObject* parent = 0 );
      ~WorkerThreadPc();

   public slots:
      //! \brief Define the work packet for a worker thread
      //! \param workin   Input work definition packet
      void define_work     ( WorkPacketPc& );
      //! \brief Get the results work packet of a completed worker thread
      //! \param workout  Output work definition packet
      void get_result      ( WorkPacketPc& );
      //! \brief Run the worker thread
      void run             ();
      //! \brief Set a flag so a worker thread will abort as soon as possible
      void flag_abort      ();
      //! \brief Public slot to forward a progress signal
      void forward_progress( int  );

   signals:
      void work_progress   ( int );
      void work_complete   ( WorkerThreadPc* );

   private:

      void calc_residuals   ( void );
      void calc_resids_ratio( void );
      long int                       max_rss( void );

      QMutex   mutex;        // mutex

      long int                       maxrss = 0; // maximum rss memory used

      double                         str_y = 0.0; // start model y value
      double                         end_y = 0.0; // end   model y value
      double                         par1  = 0.0; // task par1 value
      double                         par2  = 0.0; // task par2 value
      double                         par3  = 0.0; // task par3 value

      int     thrn;          // thread number (1,...)
      int                            taskx = 0;     // grid refinement task index
      int     depth;         // depth index
      int                            iter     = 0;  // iteration index
      int                            menmcx   = 0;  // meniscus / monte carlo index
      int                            typeref  = 0;  // type of refinement (0=UGRID, ...)
      int                            nscans   = 0;  // number of scans in experiment
      int                            npoints  = 0;  // number of radius points in experiment
      int                            nsolutes = 0;  // number of input solutes for this task
      int                            nnls_cols = -1; // fitted A-matrix columns for alpha scan
      bool                           refit_ok  = true; // result of the alpha scan task
      int                            noisflag = 0;  // noise flag (0-3 for NONE|TI|RI|BOTH)
      int     dbg_level;     // debug flag

      bool    abort;         // should this thread be aborted?

      US_DataIO::EditedData*         edata = nullptr; // experiment data (pointer)
      US_DataIO::RawData             sdata{};         // simulation data
      US_DataIO::RawData             rdata{};         // residuals
      US_Model                model;       // output model
      US_Noise                ri_noise;    // computed radially-invariant noise
      US_Noise                ti_noise;    // computed time-invariant noise
      US_Noise                ra_noise;    // computed random noise
      US_SimulationParameters simparms;    // simulation parameters

      QList< US_SolveSim::DataSet* > dsets;     // list of data set obj. ptrs.
      US_SolveSim::Simulation        sim_vals;  // simulation values
      US_SolveSim*                   solvesim;  // object for calc_residuals()
      std::shared_ptr<US_SimCache>   simcache;  // simulation cache (or none)
      US_SolveSim::DataSet           dset_wk{}; // local copy of data set

      QVector< US_ZSolute >   solutes_i;   // solutes input
      QVector< US_ZSolute >   solutes_c;   // solutes computed

      QVector<double>*               psv_nnls_a = nullptr; // pointer to saved nnls A matrix
      QVector<double>*               psv_nnls_b = nullptr; // pointer to saved nnls B matrix
};

#endif
