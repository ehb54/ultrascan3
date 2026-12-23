//! \file us_model_simulation.cpp
#include "us_model_simulation.h"
#include "us_astfem_math.h"
#include "us_astfem_rsa.h"
#include "us_constants.h"
#include "us_lamm_astfvm.h"
#include "us_math2.h"
#include "us_settings.h"
#include "us_thread_worker.h"
#include <QScopedValueRollback>
#include <cmath>

US_ModelSimulation::US_ModelSimulation( QObject* parent ) : QObject( parent )
{
}

US_ModelSimulation::~US_ModelSimulation()
{
   // The workers write into this object's lists until their threads end
   for ( const QPointer<QThread>& thread : threads )
   {
      if ( thread != nullptr )
      {
         thread->wait();
      }
   }
}

bool US_ModelSimulation::running() const
{
   return solving || thrdone < nthread;
}

QStringList US_ModelSimulation::prepare( IUS_DB2*                                              db,
                                         int                                                   invID,
                                         US_DataIO::EditedData&                                edata,
                                         const US_Model&                                       model,
                                         const QMap<QString, QString>&                         adv_vals,
                                         bool                                                  exp_steps,
                                         const QVector<US_SimulationParameters::SpeedProfile>& speed_steps,
                                         const QString&                                        tmst_fpath,
                                         US_SimulationParameters&                              simparams,
                                         US_DataIO::RawData&                                   sdata )
{
   const int nconc = edata.pointCount();

   // Initialize simulation parameters using edited data information
   simparams.initFromData( db, edata, !exp_steps, invID );
   if ( !edata.scanData.isEmpty() )
   {
      const double avg_temp = edata.average_temperature();
      simparams.temperature = std::isfinite( avg_temp ) ? avg_temp : NORMAL_TEMP;
   }
   else
   {
      simparams.temperature = NORMAL_TEMP;
   }
   simparams.simpoints = adv_vals.value( "simpoints" ).toInt();
   simparams.meshType  = US_SimulationParameters::ASTFEM;
   simparams.gridType  = US_SimulationParameters::MOVING;
   // The point spacing needs two points; with fewer, the default spacing,
   // not one left from an earlier run with the same parameters
   if ( nconc > 1 )
   {
      simparams.radial_resolution = ( edata.radius( nconc - 1 ) - edata.radius( 0 ) ) / ( nconc - 1 );
   }
   else
   {
      simparams.radial_resolution = US_SimulationParameters().radial_resolution;
   }

   if ( exp_steps )
   {
      simparams.speed_step = speed_steps;
   }

   QString gtyp = adv_vals.value( "gridtype" );
   QString bvol = adv_vals.value( "bandvolume" );

   if ( gtyp.contains( "Constant" ) )
   {
      simparams.gridType = US_SimulationParameters::FIXED;
   }

   // A model without components keeps the finite element mesh; simulate() refuses it
   if ( model.components.isEmpty() || ( model.components[0].sigma == 0.0 && model.components[0].delta == 0.0 ) )
   {
      simparams.meshType = US_SimulationParameters::ASTFEM;
   }
   else
   {
      simparams.meshType = US_SimulationParameters::ASTFVM;
   }

   simparams.firstScanIsConcentration = false;

   double concval1 = 0.0;

   if ( simparams.band_forming )
   {
      simparams.band_volume = bvol.toDouble();
   }
   else
   {
      simparams.band_volume = 0.0;
   }

   // A simulation copy of the experimental data without readings
   US_AstfemMath::initSimData( sdata, edata, concval1 );

   QFileInfo check_file( tmst_fpath );
   simparams.sim = ( edata.channel == "S" );

   if ( ( check_file.exists() ) && ( check_file.isFile() ) )
   {
      if ( US_AstfemMath::timestate_onesec( tmst_fpath, sdata ) )
      { // Load timestate that is already at 1-second-intervals
         simparams.simSpeedsFromTimeState( tmst_fpath );
         simparams.speedstepsFromSSprof();
      }

      else
      {
         // Build the profile from this simulation's speed steps without changing the run files.
         simparams.tsobj = nullptr;
         if ( US_AstfemMath::timestate_from_speedsteps( simparams, sdata ) > 0 )
         {
            simparams.speedstepsFromSSprof();
         }
      }
   }
   else
   {
      // No time state file: without a time state the solver builds this
      // run's profile from its speed steps, instead of reusing an earlier run's
      simparams.tsobj          = nullptr;
      simparams.sim_speed_prof = US_SimulationParameters().sim_speed_prof;

      if ( !simparams.sim && !simparams.speed_step.isEmpty() )
      { // Compute acceleration rate for non-astfem_sim data
         const double tfac                    = ( 4.0 / 3.0 );
         double       t2                      = simparams.speed_step[0].time_first;
         double       w2t                     = simparams.speed_step[0].w2t_first;
         double       om1t                    = simparams.speed_step[0].rotorspeed * M_PI / 30.0;
         double       w2                      = sq( om1t );
         double       t1                      = tfac * ( t2 - ( w2t / w2 ) );
         int          t_acc                   = (int) qRound( t1 );
         double       rate                    = (double) ( simparams.speed_step[0].rotorspeed ) / (double) t_acc;
         simparams.speed_step[0].acceleration = (int) qRound( rate );
      }
   }

   return US_AstfemMath::check_acceleration( simparams.speed_step, edata.scanData );
}

int US_ModelSimulation::threadCount( int ncomp )
{
   const int nthread = US_Settings::threads();
   const int ntc     = ( ncomp + nthread - 1 ) / nthread;
   return ( ntc > minThreadComponents() ) ? nthread : 1;
}

int US_ModelSimulation::threadCount( const US_Model& model )
{
   if ( !model.associations.isEmpty() || model.coSedSolute >= 0 )
   {
      return 1;
   }
   return threadCount( model.components.size() );
}

int US_ModelSimulation::minThreadComponents()
{
   bool      ok    = false;
   const int value = US_Settings::debug_value( "MinThreadComponents" ).toInt( &ok );
   return ( ok && value >= 0 ) ? value : 25;
}

US_Model US_ModelSimulation::solver_model( const US_Model& model_20w, const US_Model& model_exp, const US_Buffer& buffer )
{
   if ( buffer.cosed_component.isEmpty() )
   {
      return model_exp;
   }

   // The programs fill in what the 20,W model lacks while converting
   US_Model  model = model_20w;
   const int ncomp = qMin( model.components.size(), model_exp.components.size() );
   for ( int ii = 0; ii < ncomp; ii++ )
   {
      model.components[ii].vbar20              = model_exp.components[ii].vbar20;
      model.components[ii].molar_concentration = model_exp.components[ii].molar_concentration;
   }
   return model;
}

bool US_ModelSimulation::failed() const
{
   return failure;
}

bool US_ModelSimulation::simulate( US_Model&                model,
                                   US_SimulationParameters& simparams,
                                   US_DataIO::RawData&      sdata,
                                   const US_Buffer&         buffer,
                                   int                      dbg_level )
{
   // A run still going writes into its caller's data
   if ( running() || model.components.isEmpty() )
   {
      return false;
   }

   // The solvers process events, from which another run may be asked for
   const QScopedValueRollback<bool> in_solve( solving, true );
   int                              rc = 0;

   if ( simparams.meshType != US_SimulationParameters::ASTFVM && model.components[0].sigma == 0.0 &&
        model.components[0].delta == 0.0 && model.coSedSolute < 0 && buffer.compressibility == 0.0 &&
        buffer.cosed_component.isEmpty() )
   {
      US_Astfem_RSA astfem_rsa( model, simparams );

      connect( &astfem_rsa, &US_Astfem_RSA::current_component, this, &US_ModelSimulation::component );
      astfem_rsa.set_debug_flag( dbg_level );

      rc = astfem_rsa.calculate( sdata );
   }
   else
   {
      US_LammAstfvm astfvm( model, simparams );

      connect( &astfvm, &US_LammAstfvm::comp_progress, this, &US_ModelSimulation::component );

      // The buffer gives density, viscosity, compressibility and any cosedimenting components
      astfvm.set_buffer( buffer );
      rc = astfvm.calculate( sdata );
   }
   failure = ( rc != 0 );
   return !failure;
}

bool US_ModelSimulation::start( US_Model&                model,
                                US_SimulationParameters& simparams,
                                US_DataIO::RawData&      a_sdata,
                                const US_Buffer&         buffer,
                                int                      a_nthread )
{
   const int ncomp = model.components.size();
   if ( running() || ncomp == 0 )
   {
      return false;
   }

   failure = false;

   // A model with associations or a co-sedimenting solute stays whole
   const bool coupled = !model.associations.isEmpty() || model.coSedSolute >= 0;
   sdata              = &a_sdata;
   nthread            = qBound( 1, a_nthread, coupled ? 1 : ncomp );
   tsimdats.clear();
   tmodels.clear();
   kcomps.clear();
   tsimparams.clear();
   tbuffers.clear();
   threads.clear();

   // Build models for each thread
   for ( int ii = 0; ii < ncomp; ii++ )
   {
      if ( ii < nthread )
      { // First time through per thread:  get initial model and sim data
         tmodels << model;
         tmodels[ii].components.clear();
         US_DataIO::RawData sdat = *sdata;
         tsimdats << sdat;
         kcomps << 0;
         tsimparams << simparams;
         tbuffers << buffer;
      }

      // Partition thread models from round-robin fetch of components
      int jj = ii % nthread;
      tmodels[jj].components << model.components[ii];
   }

   thrdone = 0;

   // Build worker threads and begin running
   for ( int ii = 0; ii < nthread; ii++ )
   {
      US_ThreadWorker* tworker = new US_ThreadWorker( tmodels[ii], tsimparams[ii], tsimdats[ii], tbuffers[ii], ii );
      US_ThreadEx*     wthread = new US_ThreadEx();

      tworker->moveToThread( wthread );

      connect( wthread, &QThread::started, tworker, &US_ThreadWorker::calc_simulation );

      connect( tworker, &US_ThreadWorker::work_progress, this, &US_ModelSimulation::thread_progress );
      connect( tworker, &US_ThreadWorker::work_failed, this, &US_ModelSimulation::thread_failed );
      connect( tworker, &US_ThreadWorker::work_complete, this, &US_ModelSimulation::thread_complete );
      // Once its part is done, the thread stops; then it and its worker are
      // deleted. The stop is direct, so the destructor's wait() needs no event loop.
      connect( tworker, &US_ThreadWorker::work_complete, wthread, &QThread::quit, Qt::DirectConnection );
      connect( wthread, &QThread::finished, tworker, &QObject::deleteLater );
      connect( wthread, &QThread::finished, wthread, &QObject::deleteLater );

      threads << wthread;
      wthread->start();
   }
   return true;
}

// A worker's solver refused or failed; its signal comes before its completion
void US_ModelSimulation::thread_failed( int )
{
   failure = true;
}

// Update the count of components done in all threads
void US_ModelSimulation::thread_progress( int thr, int icomp )
{
   int kcomp   = 0;
   kcomps[thr] = icomp;
   for ( int ii = 0; ii < nthread; ii++ )
   {
      kcomp += kcomps[ii];
   }
   emit progress( kcomp );
}

// Count the threads done; when all are, add their simulations into sdata
void US_ModelSimulation::thread_complete( int )
{
   thrdone++;

   if ( thrdone >= nthread )
   {
      for ( int ii = 0; ii < sdata->scanData.size(); ii++ )
      {
         for ( int jj = 0; jj < sdata->xvalues.size(); jj++ )
         {
            double conc = sdata->value( ii, jj );

            for ( int kk = 0; kk < nthread; kk++ )
            {
               conc += tsimdats[kk].value( ii, jj );
            }

            sdata->setValue( ii, jj, conc );
         }
      }

      emit finished();
   }
}
