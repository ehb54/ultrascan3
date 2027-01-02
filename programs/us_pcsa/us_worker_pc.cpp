//! \file us_worker_pc.cpp
#include "us_worker_pc.h"
#include "us_astfem_math.h"
#include "us_astfem_rsa.h"
#include "us_constants.h"
#include "us_math2.h"
#include "us_model.h"
#include "us_settings.h"
#include "us_sleep.h"
#include "us_util.h"


// construct worker thread
WorkerThreadPc::WorkerThreadPc( QObject* parent )
   : QThread( parent )
{
   dbg_level  = US_Settings::us_debug();
   abort      = false;
   solvesim   = NULL;
   thrn       = -1;
   depth      = 0;
DbgLv(1) << "PC(WT): Thread created";
}

// worker thread destructor
WorkerThreadPc::~WorkerThreadPc()
{
#if 1
   if ( solvesim != NULL )
      delete solvesim;
#endif

DbgLv(1) << "PC(WT):   Thread destroy - (1)finished?" << isFinished() << thrn;
   if ( ! wait( 2000 ) )
   {
      DbgLv(1) << "Thread destroy wait timeout(2secs) : Thread" << thrn;
   }
DbgLv(1) << "PC(WT):   Thread destroy - (2)finished?" << isFinished() << thrn;
DbgLv(1) << "PC(WT):    Thread destroyed" << thrn;
}

// define work for a worker thread
void WorkerThreadPc::define_work( WorkPacketPc& workin )
{
   mutex.lock();
   str_y       = workin.str_y;
   end_y       = workin.end_y;
   par1        = workin.par1;
   par2        = workin.par2;
   par3        = workin.par3;
   thrn        = workin.thrn;
   taskx       = workin.taskx;
   noisflag    = workin.noisf;
   nnls_cols   = workin.nnls_cols;
   depth       = workin.depth;
   psv_nnls_a  = workin.psv_nnls_a;
   psv_nnls_b  = workin.psv_nnls_b;

   solutes_i   = workin.isolutes;
   simcache    = workin.simcache;

   QString phdr = QString( "PC(WT)dw:%1:%2:" ).arg( taskx ).arg( thrn );
   if ( depth > 0 )
   {
      DbgLv( 1 ) << phdr << "depth1 psv_nnlsab" << psv_nnls_a << psv_nnls_b;
   }
else { 
DbgLv(1) << phdr << "DefWk: sols size" << solutes_i.size(); }
   dset_wk              = *(workin.dsets[ 0 ]);  // local copy of data set
   dset_wk.noise_files  = workin.dsets[ 0 ]->noise_files;
   dset_wk.run_data     = workin.dsets[ 0 ]->run_data;
   dset_wk.model        = workin.dsets[ 0 ]->model;
   dset_wk.simparams    = workin.dsets[ 0 ]->simparams;
   dset_wk.solution_rec = workin.dsets[ 0 ]->solution_rec;
   dset_wk.solute_type  = workin.dsets[ 0 ]->solute_type;
   dsets.clear();
   dsets << &dset_wk;                        // save its pointer
DbgLv(1) << phdr << "DefWk:   stype" << dsets[0]->solute_type;

   sim_vals             = workin.sim_vals;
   sim_vals.variance    = workin.sim_vals.variance;
   sim_vals.ti_noise    = workin.sim_vals.ti_noise;
   sim_vals.ri_noise    = workin.sim_vals.ti_noise;
   sim_vals.zsolutes    = solutes_i;
   mutex.unlock();
}

// get results of a completed worker thread
void WorkerThreadPc::get_result( WorkPacketPc& workout )
{
   mutex.lock();
DbgLv(1) << "PC(WT): get_result IN";
   workout.str_y    = str_y;
   workout.end_y    = end_y;
   workout.par1     = par1;
   workout.par2     = par2;
   workout.par3     = par3;
   workout.thrn     = thrn;
   workout.taskx    = taskx;
   workout.noisf    = noisflag;
   workout.nnls_cols = nnls_cols;
   workout.depth    = depth;
   workout.refit_ok  = refit_ok;

   workout.isolutes = solutes_i;
   workout.csolutes = solutes_c;
   workout.ti_noise = ti_noise.values;
   workout.ri_noise = ri_noise.values;
   workout.sim_vals = sim_vals;
   workout.dsets    = dsets;
//*DEBUG*
int nn=workout.csolutes.size();
int kk=nn/2;
int ni=solutes_i.size();
if(depth==0) {
DbgLv(1) << "PC(WT): thr nn" << thrn << nn << "out sol0 solk soln"
 << workout.csolutes[0].c << workout.csolutes[kk].c << workout.csolutes[nn-1].c
 << "ni sol0 soln x" << ni << solutes_i[0].x*1.e13 << solutes_i[ni-1].x*1.e13
 << "c" << solutes_i[0].c << solutes_i[ni-1].c; }
else {
DbgLv(1) << "PC(WT): thr nn" << thrn << nn 
 << "ni sol0 soln x" << ni << solutes_i[0].x*1.e13 << solutes_i[ni-1].x*1.e13
 << "c" << solutes_i[0].c << solutes_i[ni-1].c; }
//*DEBUG*
   mutex.unlock();
}

// run the worker thread
void WorkerThreadPc::run()
{
QString phdr = QString( "WT:RUN:%1:%2:" ).arg(taskx).arg(thrn);
   calc_residuals();              // do all the work here

DbgLv(1) << phdr << "   sig w_c";
   emit work_complete( this );    // signal that a thread's work is done

DbgLv(1) << phdr << "     c_r return";
   quit();
   exec();
}

// set a flag so that a worker thread will abort as soon as possible
void WorkerThreadPc::flag_abort()
{
   solvesim->abort_work();
}

// Do the real work of a thread:  solution from solutes set
void WorkerThreadPc::calc_residuals()
{
QString phdr = QString( "PC(WT):CR:%1:%2:" ).arg(taskx).arg(thrn);
DbgLv(1) << phdr << "depth" << depth;

   if ( depth == 0 )
   {  // Fit task:  do full compute of model
      solvesim            = new US_SolveSim( dsets, thrn, true );
      solvesim->set_sim_cache( simcache.get() );
      DbgLv( 1 ) << phdr << " A)dsets size" << dsets.size();

      sim_vals.zsolutes   = solutes_i;
      sim_vals.noisflag   = noisflag;
      sim_vals.dbg_level  = dbg_level;
      sim_vals.dbg_timing = US_Settings::debug_match( "pcsaTiming" );
int ns=solutes_i.size();
DbgLv(1) << phdr << " B)sols_i size" << ns << "stype" << dsets[0]->solute_type;
for(int js=0; js<ns; js++) {
 if (js<4 || (js+5)>ns)
  DbgLv(1) << phdr << "  soli: js" << js << " sol.x,y,z,c"
    << solutes_i[js].x << solutes_i[js].y << solutes_i[js].z << solutes_i[js].c;
}

      solvesim->calc_residuals( 0, 1, sim_vals );

      solutes_c           = sim_vals.zsolutes;
DbgLv(1) << phdr << " C)sols_c size" << solutes_c.size();
      ti_noise.values     = sim_vals.ti_noise;
      ri_noise.values     = sim_vals.ri_noise;
DbgLv(1) << phdr << "sim,res ptCounts" << sim_vals.sim_data.pointCount()
 << sim_vals.residuals.pointCount();
   }

   else
   {  // Alpha scan task:  apply alpha using saved A,B matrices
      int    nscans       = dsets[ 0 ]->run_data.scanCount();
      int    npoints      = dsets[ 0 ]->run_data.pointCount();
      int    nisols       = ( nnls_cols >= 0 ) ? nnls_cols : solutes_i.size();
      double variance     = 0.0;
      double xnormsq      = 0.0;
      double alpha        = sim_vals.alpha;

      // No lock:  the saved matrices are only read while the scan threads run
      refit_ok = US_SolveSim::refit_alpha( alpha, *psv_nnls_a, *psv_nnls_b, nscans * npoints, nisols, variance, xnormsq );
      DbgLv( 1 ) << phdr << "alpha" << alpha << "vari xnsq" << variance << xnormsq;

      sim_vals.variance   = variance;
      sim_vals.xnormsq    = xnormsq;
DbgLv(1) << phdr << "      sv.xnormsq" << sim_vals.xnormsq;
   }

   return;
}

// Slot to forward a progress signal
void WorkerThreadPc::forward_progress( int steps )
{
   emit work_progress( steps );
}
