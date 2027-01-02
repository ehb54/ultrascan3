#include "us_mpi_analysis.h"

#include "us_archive.h"
#include "us_astfem_math.h"
#include "us_math2.h"
#include "us_memory.h"
#include "us_revision.h"
#include "us_settings.h"
#include "us_sleep.h"
#include "us_util.h"
#include <numeric>

#include <QtCore/QString>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <mpi.h>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

#define ELAPSED_SECS (startTime.msecsTo(QDateTime::currentDateTime())/1000.0)

// Message handler possibly needed for qDebug()
void myMessageOutput( QtMsgType type, const QMessageLogContext& /*context*/, const QString &msg )
{
   const QByteArray localMsg = msg.toLocal8Bit();
   switch ( type ) {
   case QtDebugMsg:
      fprintf( stderr, "%s\n", localMsg.constData() );
      break;
   case QtInfoMsg:
      fprintf( stderr, "Info: %s\n", localMsg.constData() );
      break;
   case QtWarningMsg:
      fprintf( stderr, "Warning: %s\n", localMsg.constData() );
      break;
   case QtCriticalMsg:
      fprintf( stderr, "Critical: %s\n", localMsg.constData() );
      break;
   case QtFatalMsg:
      fprintf( stderr, "Fatal: %s\n", localMsg.constData() );
      abort();
   }
}


int main( int argc, char* argv[] )
{
#ifdef NEED_MSG_HANDLER
   // On some systems we need to install a message handler for qDebug()
   qInstallMessageHandler( myMessageOutput );
#endif

   // Only the main thread calls MPI;  the simulation cache's memory watch
   //  runs in a thread of its own (see create_sim_cache)
   int thread_level = MPI_THREAD_SINGLE;
   MPI_Init_thread( &argc, &argv, MPI_THREAD_FUNNELED, &thread_level );
   const QCoreApplication application( argc, argv );

   QStringList cmdargs;

   for ( int jj = 0; jj < argc; jj++ )
      cmdargs << argv[ jj ];

   new US_MPI_Analysis( argc, cmdargs );
}

// Constructor
US_MPI_Analysis::US_MPI_Analysis( int nargs, QStringList& cmdargs ) : QObject()
{
   MPI_Comm_size( MPI_COMM_WORLD, &proc_count );
   MPI_Comm_rank( MPI_COMM_WORLD, &my_rank );

   dbg_level    = 0;
   dbg_timing   = false;
   mc_iterations       = 1; // Read by abort() before parameters are known
   max_iterations      = 1;
   port                = 0; // No udp server until the job xml is parsed
   maxrss       = 0L;
   minimize_opt = 2;
   in_gsm       = false;
   min_experiment_size = def_experiment_size;
   QString tarfile;
   QString jxmlfili;
   QMap<QString, QString> cmd_task_params; // Task parameters given on
                                           //  the command line
   task_params[ "walltime"    ] = "1440";
   task_params[ "mgroupcount" ] = "1";
   task_params[ "subgridsize" ] = "100";

   // Get some task parameters from the command line
   QString hpcfile; // hpcrequest file given on the command line
   parse_command_line( nargs, cmdargs, tarfile, jxmlfili, hpcfile, cmd_task_params );

   attr_x = ATTR_S;
   attr_y = ATTR_K;
   attr_z = ATTR_V;

   if ( my_rank == 0 )
   {
      socket = new QUdpSocket( this );
   }

   output_dir = QDir::currentPath() + "/output";
   unpack_inputs( tarfile );

   MPI_Barrier( MPI_COMM_WORLD ); // Sync everybody up

   if ( proc_count < 2 )
   { // All analyses distribute their work from a master to workers
      abort_all( "us_mpi_analysis needs at least 2 processes (a master and a worker)" );
   }


   startTime    = QDateTime::currentDateTime();
   analysisDate = startTime.toUTC().toString( "yyMMddhhmm" );
   set_count    = 0;
   iterations   = 1;

   previous_values.variance = 1.0e39; // A large number

   concentrations.clear();

   data_sets.clear();
   data_sets_bfgs.clear();
   data_sets_csDs.clear();
   buckets.clear();
   maxods.clear();

   // Read, set up and validate the job description
   read_job_config( find_job_file( hpcfile ) );

   // The parameter defaults are part of job_config.params
   const uint seed = job_config.params.seed;
   deme_seed       = US_Math2::randomize( seed ); // Seed 0: from the time

   read_task_parameters( jxmlfili, cmd_task_params );
   announce_start( tarfile );
   load_data();


   // After reading all input, set the working directory for file output.
   QDir::setCurrent( output_dir );

   set_fit_controls();
   set_ga_controls();

   bool redo_ss  = false; // By default, accept speed step as is
   int  ntmsf_ne = 0;     // Number timestate files non-empty
   int  ntmsf_ex = 0;     // Number timestate files that exist
   int  ntmsf_1s = 0;     // Nbr tstate files at 1-sec interval
   prepare_datasets( redo_ss, ntmsf_ne, ntmsf_ex, ntmsf_1s );
   prepare_timestates( ntmsf_ne, ntmsf_ex, ntmsf_1s );
   prepare_speed_steps( redo_ss );
   check_grid_size();


   count_calc_residuals = 0; // Internal instrumentation
   menibott_ndx         = 0;
   meniscus_run         = 0;
   bottom_run           = 0;
   mc_iteration         = 0;

   choose_groups();


   // Collective over all ranks, so before any masters-group split
   create_node_comm();
   create_sim_cache();

   // One seed for all ranks:  the job seed, or for seed 0 the time seed of
   //  rank 0 (the ranks' own time seeds can match, within a millisecond).
   //  The GA and DMGA workers offset it by rank, so every deme gets its own
   //  random sequence, on one node and across nodes.
   MPI_Bcast( &deme_seed, 1, MPI_UNSIGNED, 0, MPI_COMM_WORLD );

   if ( seed == 0 && my_rank == 0 )
   {
      DbgLv( 0 ) << "Random seed from the time:" << deme_seed;
   }

   MPI_Barrier( MPI_COMM_WORLD );
   calculate_cosed();
   MPI_Barrier( MPI_COMM_WORLD );

   if ( mgroup_count < 2 )
   {
      start(); // Start standard job
   }

   else if ( is_composite_job )
   {
      pm_cjobs_start(); // Start parallel-masters job (composite)
   }

   else
   {
      pmasters_start(); // Start parallel-masters job (mc_iters)
   }
}

// Read the command line: keyed task parameters (walltime, master groups,
//  subgrid size), the job archive and the job xml file
void US_MPI_Analysis::parse_command_line( int                     nargs,
                                          QStringList&            cmdargs,
                                          QString&                tarfile,
                                          QString&                jxmlfili,
                                          QString&                hpcfile,
                                          QMap<QString, QString>& cmd_task_params ) const
{
   // Command line special parameter keys
   const QString wallkey( "-walltime" );
   const QString pmgckey( "-mgroupcount" );
   const QString sgszkey( "-sgsize" );
   // Alternate versions of those keys
   const QString wallkey2( "-WallTimeLimit" );
   const QString pmgckey2( "-MGroupCount" );
   const QString sgszkey2( "-SubGridSize" );
   const QString wallkey3( "-wallTimeLimit" );
   const QString pmgckey3( "-pmgc" );
   const QString sgszkey3( "-subgridsize" );

   for ( int jj = 1; jj < nargs; jj++ )
   {
      const QString cmdarg = cmdargs[jj];
      if ( my_rank == 0 )
      {
         DbgLv( 0 ) << "CmdArg: jj" << jj << "cmdarg" << cmdarg;
      }

      if ( cmdarg.startsWith( "-" ) )
      {  // Argument pair is keyed set (.e.g., "-maxwall <n>")
         QString cmdval = "";
         const int valx   = cmdarg.indexOf( "=" );

         if ( valx > 0 )
         {  // Syntax is "-key=value"
            cmdval         = cmdarg.mid( valx + 1 ).simplified();
         }

         else if ( ( jj + 1 ) < nargs )
         {  // Syntax is "-key value"
            cmdval         = cmdargs[ ++jj ];
         }

         if ( cmdarg.contains( wallkey )   ||
              cmdarg.contains( wallkey2 )  ||
              cmdarg.contains( wallkey3 ) )
         {  // Get maximum wall time in minutes
            cmd_task_params["walltime"] = cmdval;
         }

         else if ( cmdarg.startsWith( "-hpcrequest" ) )
         { // The hpcrequest file, if the archive has more than one
            hpcfile = cmdval;
         }

         else if ( cmdarg.contains( pmgckey )   ||
                   cmdarg.contains( pmgckey2 )  ||
                   cmdarg.contains( pmgckey3 ) )
         {  // Get number of parallel masters groups
            cmd_task_params["mgroupcount"] = cmdval;
         }
         else if ( cmdarg.contains( sgszkey )   ||
                   cmdarg.contains( sgszkey2 )  ||
                   cmdarg.contains( sgszkey3 ) )
         {  // Get minimum subgrid size in solute points
            cmd_task_params["subgridsize"] = cmdval;
         }
         else
         {
            DbgLv( 0 ) << "CmdArg -- unknown cmdarg " << cmdarg << "cmdval" << cmdval;
         }
         if ( my_rank == 0 )
         {
            DbgLv( 0 ) << "CmdArg:   valx" << valx << "cmdval" << cmdval;
         }
      }

      else if ( tarfile.isEmpty() )
      {  // First non-keyed argument is tar file path
         tarfile      = cmdarg;
      }

      else
      {  // Second non-keyed argument is jobxmlfile
         jxmlfili     = cmdarg;
      }
   }
   if ( my_rank == 0 )
   {
      DbgLv( 0 ) << "CmdArg: walltime" << cmd_task_params.value( "walltime" );
      DbgLv( 0 ) << "CmdArg: mgroupcount" << cmd_task_params.value( "mgroupcount" );
      DbgLv( 0 ) << "CmdArg: minexpsize" << cmd_task_params.value( "subgridsize" );
      DbgLv( 0 ) << "CmdArg: tarfile" << tarfile;
      DbgLv( 0 ) << "CmdArg: jxmlfili" << jxmlfili;
   }
}

// Unpack the job archive and create an empty output directory (rank 0)
void US_MPI_Analysis::unpack_inputs( const QString& tarfile )
{
   QStringList ffilt;
   const QDir    wkdir    = QDir::current();
   const QString work_dir = QDir::currentPath();

   if ( my_rank == 0 )
   {
      DbgLv( 0 ) << "wkdir=" << wkdir;
      DbgLv( 0 ) << "work_dir=" << work_dir;
      DbgLv(0) << "Us_Mpi_Analysis  " << GIT_REVISION;

      // Unpack the input tarfile
      US_Archive archive;
      const bool ok = archive.extract( tarfile );
      if ( !ok ) {
         const QString error = archive.getError();
         abort( "Could not unpack\n " + error + "\n" + tarfile );
      }

      // Create a dedicated output directory and make sure it's empty
      // During testing, it may not always be empty
      wkdir.mkdir  ( output_dir );

      QDir odir( output_dir );
      ffilt.clear();
      ffilt << "*";
      const QStringList files = odir.entryList( ffilt, QDir::Files );
      QString     file;

      foreach( file, files ) odir.remove( file );
      DbgLv(0) << "Start:  processor_count" << proc_count;
   }
}

// The hpcrequest file: the one given on the command line, else the one
//  hpc*.xml in the work or input directory.  Rank 0 looks for it, so all
//  ranks use (or abort without) the same file.  Collective over
//  MPI_COMM_WORLD.
QString US_MPI_Analysis::find_job_file( const QString& hpcfile )
{
   if ( !hpcfile.isEmpty() )
   {
      return hpcfile;
   }

   QString xmlfile;
   if ( my_rank == 0 )
   {
      const QDir    wkdir     = QDir::current();
      const QString input_dir = QDir::currentPath() + "/input";
      QStringList   ffilt;

      ffilt << "hpc*.xml";
      QStringList files = wkdir.entryList( ffilt );
      if ( files.size() == 0 )
      {
         files = QDir( input_dir ).entryList( ffilt );
         if ( files.size() == 1 )
         {
            xmlfile = input_dir + "/" + files[0];
         }
      }
      else if ( files.size() == 1 )
      {
         xmlfile = files[0];
      }
   }

   xmlfile = shared_text( xmlfile );
   if ( xmlfile.isEmpty() )
   {
      abort_all( "Could not find unique hpc input file." );
   }

   return xmlfile;
}

// Read the task parameters (walltime, master groups) from the job xml
//  file, given or found, then apply those of the command line
void US_MPI_Analysis::read_task_parameters( const QString& jxmlfili, const QMap<QString, QString>& cmd_task_params )
{
   const QDir    wkdir     = QDir::current();
   const QString input_dir = QDir::currentPath() + "/input";
   QStringList   ffilt;

   QString jxmlfile  = jxmlfili;

   // Parse task xml file if present or needed (input argument or detected file)
   if ( jxmlfile.isEmpty() && my_rank == 0 )
   { // Not on command line: rank 0 looks for its presence in the work directory
      ffilt.clear();
      ffilt << "*jobxmlfile.xml";
      ffilt << "jobxmlfile.xml";
      QStringList jfiles = QDir( input_dir ).entryList( ffilt, QDir::Files );
      if ( my_rank == 0 )
      {
         DbgLv( 0 ) << "  jfiles size" << jfiles.size();
      }

      if ( jfiles.size() > 0 )
      {  // Files found in ./input
         jxmlfile           = input_dir + "/" + jfiles[ 0 ];
      }

      else
      {  // Files not found in ./input, so try base work directory
         ffilt << "us3.pbs";
         jfiles          = wkdir.entryList( ffilt, QDir::Files );
         jxmlfile           = jfiles.size() > 0 ? jfiles[ 0 ] : "";
      }
      if ( my_rank == 0 )
      {
         DbgLv( 0 ) << "  jfiles size" << jfiles.size() << "jxmlfile" << jxmlfile;
      }
   }

   // All ranks parse the file rank 0 found (task_parse is collective)
   task_parse( jxmlfili.isEmpty() ? shared_text( jxmlfile ) : jxmlfile );

   // Task parameters given on the command line take precedence over
   //  those of the job xml file
   for ( auto it = cmd_task_params.constBegin(); it != cmd_task_params.constEnd(); ++it )
   {
      task_params[it.key()] = it.value();
   }
}

// Report the start, on stdout and to the udp server
void US_MPI_Analysis::announce_start( const QString& tarfile )
{
   if ( my_rank == 0 )
   {  // Save submit time
      submitTime      = QFileInfo( tarfile ).lastModified();
      DbgLv( 0 ) << "submitTime " << submitTime << " mgroupcount" << task_params["mgroupcount"].toInt() << " walltime"
                 << task_params["walltime"].toInt();

      printf( "Us_Mpi_Analysis %s has started.\n", GIT_REVISION );
   }

   group_rank = my_rank;    // Temporary setting for send_udp

   const QString msg_start = QString( "Starting --  " ) + QString( GIT_REVISION );
   send_udp( msg_start );   // Can't send udp message until xmlfile is parsed
}

// Load the edited data of each dataset and apply its noise files
void US_MPI_Analysis::load_data( void )
{
   // Read data; the first error ends the reading on this rank, and all
   //  ranks then abort with the error of the first rank that has one
   QString       error;
   QElapsedTimer timer;
   timer.start();

   for ( int ii = 0; ii < data_sets.size() && error.isEmpty(); ii++ )
   {
      US_SolveSim::DataSet* dset = data_sets[ii];
      int                   result;

      try
      {
         result = US_DataIO::loadData( ".", dset->edit_file, dset->run_data );
      }
      catch ( int ierror )
      {
         result = ierror;
      }
      catch ( US_DataIO::ioError ioerror )
      {
         result = ioerror;
      }

      // Test hook: debug_text "fail_load_rank=<n>" lets rank n fail
      //  to read the data, as an I/O error on one node would
      if ( job_config.debug_value( "fail_load_rank" ) == QString::number( my_rank ) )
      {
         result = US_DataIO::CANTOPEN;
      }

      if ( result != US_DataIO::OK )
      {
         DbgLv( 0 ) << "BAD DATA. error" << result << "rank" << my_rank;
         error = "Bad data file " + dset->auc_file + " " + dset->edit_file;
         break;
      }

      for ( int jj = 0; jj < dset->noise_files.size() && error.isEmpty(); jj++ )
      {
         US_Noise noise;

         if ( noise.load( dset->noise_files[jj] ) != 0 || noise.apply_to_data( dset->run_data ) != 0 )
         {
            error = "Bad noise file " + dset->noise_files[jj];
         }
      }

      dset->temperature = dset->run_data.average_temperature();
      dset->vbartb      = US_Math2::calcCommonVbar( dset->solution_rec, dset->temperature );
   }

   if ( dbg_timing )
   { // Time to read the data, over the ranks (each reads all datasets)
      double msecs = (double) timer.elapsed();
      double npts  = 0.0;
      for ( US_SolveSim::DataSet* dset : data_sets )
      {
         npts += (double) dset->run_data.scanCount() * dset->run_data.pointCount();
      }
      double tmin = 0.0, tmax = 0.0, tsum = 0.0;
      MPI_Reduce( &msecs, &tmin, 1, MPI_DOUBLE, MPI_MIN, 0, MPI_COMM_WORLD );
      MPI_Reduce( &msecs, &tmax, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD );
      MPI_Reduce( &msecs, &tsum, 1, MPI_DOUBLE, MPI_SUM, 0, MPI_COMM_WORLD );
      if ( my_rank == 0 )
      {
         DbTiming << "TIMING: load_data ranks" << proc_count << "datasets" << data_sets.size() << "points" << npts
                  << "msec min mean max" << tmin << tsum / proc_count << tmax;
      }
   }

   abort_if_any( error );
}

// Iteration counts, meniscus and bottom fit values, and the checks of
//  compatible options
void US_MPI_Analysis::set_fit_controls( void )
{
   // Set some minimums
   max_iterations  = job_config.params.max_iterations;
   max_iterations  = qMax( max_iterations, 1 );

   mc_iterations   = job_config.params.mc_iterations;
   mc_iterations   = qMax( mc_iterations, 1 );

   // Set Fit-Meniscus/Bottom parameters
   fit_mb_select   = job_config.params.fit_mb_select;
   meniscus_range  = job_config.params.meniscus_range;
   meniscus_points = job_config.params.meniscus_points;
   fit_mb_select   = ( meniscus_points > 1 ) ?  qMax( 1, fit_mb_select ) : 0;
   fit_meni        = ( ( fit_mb_select & 1 ) != 0 );
   fit_bott        = ( ( fit_mb_select & 2 ) != 0 );
   fit_menbot      = ( fit_meni  &&  fit_bott );
   if ( my_rank == 0 )
   {
      DbgLv( 0 ) << "FMB: fit_mb_select" << fit_mb_select << "    fit_meni _bott _menbot" << fit_meni << fit_bott << fit_menbot;
   }

   if ( fit_menbot )
   {  // Meniscus-and-bottom fit iterations will be run
      bottom_range    = meniscus_range;
      bottom_points   = meniscus_points;
      menibott_count  = meniscus_points * bottom_points;
   }

   else if ( fit_meni )
   {  // Meniscus-only fit iterations will be run
      bottom_range    = 0.0;
      bottom_points   = 1;
      menibott_count  = meniscus_points;
   }

   else if ( fit_bott )
   {  // Bottom-only fit iterations will be run
      bottom_range    = meniscus_range;
      bottom_points   = meniscus_points;
      meniscus_range  = 0.0;
      meniscus_points = 1;
      menibott_count  = bottom_points;
   }

   else
   {  // No meniscus/bottom fit
      meniscus_range  = 0.0;
      meniscus_points = 1;
      bottom_range    = 0.0;
      bottom_points   = 1;
      menibott_count  = 1;
   }
   if ( my_rank == 0 )
   {
      DbgLv( 0 ) << "FMB: meni range points" << meniscus_range << meniscus_points << "  bott range points" << bottom_range
                 << bottom_points;
   }

   // Do some parameter checking
   count_datasets     = data_sets.size();
   is_global_fit      = job_config.params.global_fit;
   is_composite_job   = ( count_datasets > 1  &&  ! is_global_fit );
   if ( my_rank == 0 )
   {
      DbgLv(0) << " count_datasets   " << count_datasets;
      DbgLv(0) << " is_global_fit    " << is_global_fit;
      DbgLv(0) << " is_composite_job " << is_composite_job;
   }

   if ( is_global_fit )
   {
      if ( data_sets[ 0 ]->simparams.speed_step.count() > 1 )
      {  // Change concentrations back to 1.0 if multi-speed/global-fit
         concentrations.resize( count_datasets );
         for ( int ee = 0; ee < count_datasets; ee++ )
         {
            concentrations[ ee ] = 1.0;
         }
      }

      if ( meniscus_points > 1 )
      {
         abort_all( "Meniscus fit is not compatible with global fit" );
      }

      if ( concentrations.count() < count_datasets )
      {
         abort_all( "Unable to obtain all total_concentrations with global fit" );
      }

      else
      {
         double concen_min  = 99999.9;
         for ( int ee = 0; ee < count_datasets; ee++ )
         {
            concen_min         = qMin( concen_min, concentrations[ ee ] );
         }
         if ( concen_min <= 0.0 )
         {
            abort_all( "Unable to obtain all total_concentrations with global fit" );
         }
      }

   }

   if ( meniscus_points > 1  &&  mc_iterations > 1 )
   {
      abort_all( "Meniscus fit is not compatible with Monte Carlo analysis" );
   }

   const bool noise = job_config.params.tinoise_option > 0 || job_config.params.rinoise_option > 0;

   if ( ! analysis_type.startsWith( "PCSA" )  &&
        mc_iterations > 1  &&  noise )
   {
      abort_all( "Monte Carlo iteration is not compatible with noise computation" );
   }

   if ( is_global_fit  &&  noise )
   {
      abort_all( "Global fit is not compatible with noise computation" );
   }

   if ( analysis_type.startsWith( "GA" ) || analysis_type.startsWith( "DMGA" ) )
   {
      for ( int ee = 0; ee < data_sets.size(); ee++ )
      {
         if ( !data_sets[ee]->solution_rec.buffer.cosed_component.isEmpty() )
         {
            abort_all( QString( "Dataset %1: co-sedimenting buffer components are not supported for %2 analysis" )
                          .arg( ee + 1 )
                          .arg( analysis_type ) );
         }
      }
   }

   // Calculate meniscus values
   meniscus_values.resize( meniscus_points );

   const double meniscus_start = data_sets[0]->run_data.meniscus - meniscus_range / 2.0;

   const double dmen = fit_meni ? ( meniscus_range / ( meniscus_points - 1 ) ) : 0.0;

   for ( int ii = 0; ii < meniscus_points; ii++ )
   {
      meniscus_values[ ii ]  = meniscus_start + dmen * ii;
   }

   // Get lower limit of data and last (largest) meniscus value
   const double start_range   = data_sets[0]->run_data.radius( 0 );
   const double last_meniscus = meniscus_values[meniscus_points - 1];
   if ( my_rank == 0 )
   {
      DbgLv( 0 ) << "FMB: meniscus:  start delta" << meniscus_start << dmen;
   }

   if ( last_meniscus >= start_range )
   {
      if ( my_rank == 0 )
      {
         qDebug() << "*ERROR* Meniscus value extends into data";
         qDebug() << " data meniscus" << data_sets[0]->run_data.meniscus;
         qDebug() << " meniscus_start" << meniscus_start;
         qDebug() << " meniscus_range" << meniscus_range;
         qDebug() << " meniscus_points" << meniscus_points;
         qDebug() << " meniscus delta" << dmen;
         qDebug() << " last_meniscus" << last_meniscus;
         qDebug() << " left_data" << start_range;
      }
      abort_all( "Meniscus value extends into data" );
   }

   // Calculate bottom values
   bottom_values.resize( bottom_points );

   // Use bottom from edited data if it is given
   const double bottom_ds    = dataset_bottom( 0 );
   const double bottom_start = bottom_ds - bottom_range / 2.0;

   const double dbot = fit_bott ? ( bottom_range / ( bottom_points - 1 ) ) : 0.0;

   for ( int ii = 0; ii < bottom_points; ii++ )
   {
      bottom_values[ ii ]  = bottom_start + dbot * ii;
   }
   if ( my_rank == 0 )
   {
      DbgLv( 0 ) << "FMB: bottom:  start delta" << bottom_start << dbot;
   }
}

// GA and DMGA controls
void US_MPI_Analysis::set_ga_controls( void )
{
   population              = job_config.params.ga.population;
   generations             = job_config.params.ga.generations;
   crossover               = job_config.params.ga.crossover;
   mutation                = job_config.params.ga.mutation;
   plague                  = job_config.params.ga.plague;
   migrate_count           = job_config.params.ga.migration;
   elitism                 = job_config.params.ga.elitism;
   mutate_sigma            = job_config.params.ga.mutate_sigma;
   p_mutate_s              = job_config.params.ga.p_mutate_s;
   p_mutate_k              = job_config.params.ga.p_mutate_k;
   p_mutate_sk             = job_config.params.ga.p_mutate_sk;
   regularization          = job_config.params.ga.regularization;
   concentration_threshold = job_config.params.ga.conc_threshold;
   minimize_opt            = job_config.params.ga.minimize_opt;
   minimize_opt            = ( minimize_opt == 0 ? 2 : minimize_opt );
}

// The path of a dataset's timestate file from the output directory the
//  analysis runs in: the given file in the work directory, or
//  <runID>.time_state.tmst if none is given
QString US_MPI_Analysis::timestate_path( const QString& tmst_file, const QString& runID )
{
   if ( tmst_file.isEmpty() )
   {
      return "../" + runID + ".time_state.tmst";
   }
   return tmst_file.startsWith( "../" ) ? tmst_file : "../" + tmst_file;
}

// Per dataset: s and D corrections, simulation parameters, data points and
//  maximum OD (data scaled for a global fit); flag speed steps to compute
//  from the data and count the timestate files given, existing and at
//  1-second intervals
void US_MPI_Analysis::prepare_datasets( bool& redo_ss, int& ntmsf_ne, int& ntmsf_ex, int& ntmsf_1s )
{
   total_points     = 0;
   double ds_concen = 1.0;

   // Calculate s, D corrections for calc_residuals; simulation parameters
   for ( int ee = 0; ee < data_sets.size(); ee++ )
   {
      US_SolveSim::DataSet*  ds    = data_sets[ ee ];
      US_DataIO::EditedData* edata = &ds->run_data;

      // Convert to a different structure and calculate the s and D corrections
      US_Math2::SolutionData sd;
      sd.density   = ds->density;
      sd.viscosity = ds->viscosity;
      sd.manual    = ds->manual;
      sd.vbar20    = ds->vbar20;
      sd.vbar      = ds->vbartb;
      ds_concen    = is_global_fit ? concentrations[ ee ] : 1.0;
      ds_concen    = ( ds_concen > 0.0 ) ? ( 1.0 / ds_concen ) : 1.0;
      if ( my_rank == 0 )
      {
         DbgLv( 0 ) << "density/viscosity/comm vbar20/commvbar/compress" << sd.density << sd.viscosity << sd.vbar20 << sd.vbar
                    << ds->compress;
      }

      US_Math2::data_correction( ds->temperature, sd );

      ds->s20w_correction = sd.s20w_correction;
      ds->D20w_correction = sd.D20w_correction;
      if ( my_rank == 0 )
      {
         DbgLv( 0 ) << "s20w_correction/D20w_correction" << sd.s20w_correction << sd.D20w_correction;
      }

      // Set up simulation parameters for the data set

      const int  nssp       = ds->simparams.speed_step.count();
      const bool incl_speed = ( nssp < 1 );
      ds->simparams.initFromData( NULL, *edata, incl_speed );
      if ( my_rank == 0 )
      {
         DbgLv( 0 ) << "incl_speed" << incl_speed << "nssp" << nssp << "bottom_ds bottom_cp" << dataset_bottom( ee )
                    << ds->centerpiece_bottom;
      }

      if ( ! incl_speed &&  ! redo_ss )
      {  // If experiment speed step used, test against data set times
         const int stm1 = ds->simparams.speed_step[0].time_first;
         const int stm2 = ds->simparams.speed_step[nssp - 1].time_last;
         const int nesc = edata->scanData.size();
         const int etm1 = edata->scanData[0].seconds;
         const int etm2 = edata->scanData[nesc - 1].seconds;
         if ( my_rank == 0 )
         {
            DbgLv( 0 ) << "etm1 stm1" << etm1 << stm1 << "stm2 etm2" << stm2 << etm2;
         }

         if ( etm1 < stm1  ||  etm2 > stm2 )
         {  // If data time range outside that of speed step, flag it
            redo_ss             = true;
         }
      }

      ds->simparams.rotorcoeffs[ 0 ]  = ds->rotor_stretch[ 0 ];
      ds->simparams.rotorcoeffs[ 1 ]  = ds->rotor_stretch[ 1 ];
      ds->simparams.bottom_position   = ds->centerpiece_bottom;
      // Same bottom as the workers:  edited, else stretched centerpiece
      ds->simparams.bottom            = dataset_bottom( ee );
      // Without a band volume there is no band, as in a standard cell
      if ( ds->simparams.band_volume <= 0.0 )
      {
         ds->simparams.band_volume  = 0.0;
         ds->simparams.band_forming = false;
      }
      else
      {
         ds->simparams.band_forming = true;
      }
      // The solver and the co-sedimenting gradient work at the temperature of the experiment
      ds->simparams.temperature = ds->temperature;
      if ( !ds->solution_rec.buffer.cosed_component.isEmpty() && ( ds->simparams.meshType != US_SimulationParameters::ASTFVM ||
                                                                   ds->simparams.gridType != US_SimulationParameters::MOVING ) )
      {
         if ( my_rank == 0 )
         {
            DbgLv( 0 ) << "Dataset" << ee + 1 << "has co-sedimenting buffer components: forcing ASTFVM + MOVING mesh (was meshType"
                       << ds->simparams.meshType << "gridType" << ds->simparams.gridType << ")";
         }
         ds->simparams.meshType = US_SimulationParameters::ASTFVM;
         ds->simparams.gridType = US_SimulationParameters::MOVING;
      }
      US_SolveSim::DataSet*  ds0      = data_sets[ 0 ];

      // If we have a timestate file set, add to simparams
      if ( ! ds->tmst_file.isEmpty() )
      {  // Dataset has non-empty timestate file string
         ntmsf_ne++;
         const QString   tmst_fpath = timestate_path( ds->tmst_file, ds->run_data.runID );
         const QFileInfo check_file( tmst_fpath );

         if ( ( check_file.exists() )  &&  ( check_file.isFile() ) )
         {  // Dataset timestate file exists
            ntmsf_ex++;
            US_DataIO::RawData simdat;
            US_AstfemMath::initSimData( simdat, *edata, 0.0 );
            if ( US_AstfemMath::timestate_onesec( tmst_fpath, simdat ) )
            {  // Timestate file is at 1-second-interval
               ntmsf_1s++;
            }
            else
            {  // Existing timestate file is not at 1-second-interval
            }
         }
      }
      else
      {  // Dataset's timestate file string is empty
         if ( ee > 0  &&  ! ds0->tmst_file.isEmpty() )
         {  // Dataset 0's timestate file is not empty:  copy
            ds->tmst_file      = ds0->tmst_file;
         }
      }

      // Accumulate total points and set dataset index,points
      const int npoints = edata->scanCount() * edata->pointCount();
      ds_startx << total_points;
      ds_points << npoints;
      total_points       += npoints;

      //      // Initialize concentrations vector in case of global fit
      //      concentrations << 1.0;

      // Accumulate maximum OD for each dataset
      //   and, if global-fit, normalize-scale the data
      const double odlim      = edata->ODlimit;
      double odmax      = 0.0;

      for ( int ss = 0; ss < edata->scanCount(); ss++ )
      {
         for ( int rr = 0; rr < edata->pointCount(); rr++ )
         {
            const double dval = edata->value( ss, rr ) * ds_concen;
            odmax             = qMax( odmax, dval );
            edata->setValue( ss, rr, dval );
         }
      }

      odmax             = qMin( odmax, odlim );
      DbgLv( 2 ) << "ee" << ee << "odlim odmax" << odlim << odmax;

      maxods << odmax;
   }
}

// Write timestate files where none or no 1-second ones are given (rank 0),
//  then load the timestate of each dataset
void US_MPI_Analysis::prepare_timestates( int ntmsf_ne, int ntmsf_ex, int ntmsf_1s )
{
   bool redo_tstate = false; // By default, accept timestate as is

   // Determine whether we need to re-do timestate files
   if ( ( ntmsf_ne == 0 )  ||          // No non-empty tmst_files
        ( ntmsf_ex < ntmsf_ne )  ||    //  or not all given exist
        ( ntmsf_1s < ntmsf_ex ) )      //  or not all at 1-second,
      redo_tstate             = true;  // Then need to re-do

   // Rank 0 decides, since it writes the files: the counts come from each
   //  rank's view of the file system
   int redo = redo_tstate ? 1 : 0;
   MPI_Bcast( &redo, 1, MPI_INT, 0, MPI_COMM_WORLD );
   redo_tstate = ( redo != 0 );
   DbgLv( 0 ) << "rank" << my_rank << ": redo_tstate" << redo_tstate << "ntmsf_ne ntmsf_ex ntmsf_1s" << ntmsf_ne << ntmsf_ex
              << ntmsf_1s;

   if ( redo_tstate )
   {  // We need to re-do the timestate files

      if ( my_rank == 0 )
      { // Do any writing or re-writing of timestates in master process
         QStringList tmsf_fs;

         const bool  is_sim = ( data_sets[0]->run_data.channel == "S" );
         DbgLv( 0 ) << "rank" << my_rank << ": is_sim" << is_sim << "chan" << data_sets[0]->run_data.channel;

         for ( int ee = 0; ee < count_datasets; ee++ )
         {  // Examine each data set for associated timestate
            US_SolveSim::DataSet*  ds    = data_sets[ ee ];
            ds->simparams.sim  = is_sim;
            QString tmst_fpath           = timestate_path( ds->tmst_file, ds->run_data.runID );
            QString tmst_fdefs = QString( tmst_fpath ).replace( ".tmst", ".xml" );
            QString tmst_fpsav = tmst_fpath + "-orig";
            QString tmst_fdsav = tmst_fdefs + "-orig";

            if ( ntmsf_ne == 0 )
            {  // No tmst_file given:  create one
               tmst_fpath         = timestate_path( QString(), ds->run_data.runID );
               tmst_fdefs         = QString( tmst_fpath ).replace( ".tmst", ".xml" );

               if ( ee == 0 )
               {  // First (only) dataset:  create a tmst file set
                  US_DataIO::RawData simdat;
                  US_AstfemMath::initSimData( simdat, ds->run_data, 0.0 );
                  US_AstfemMath::writetimestate( tmst_fpath, ds->simparams, simdat );
                  tmsf_fs << tmst_fpath;
               }

               else if ( ! tmsf_fs.contains( tmst_fpath ) )
               {  // Not-first dataset, but unique file:  create another file set
                  US_DataIO::RawData simdat;
                  US_AstfemMath::initSimData( simdat, ds->run_data, 0.0 );
                  US_AstfemMath::writetimestate( tmst_fpath, ds->simparams, simdat );
                  tmsf_fs << tmst_fpath;
               }

               ds->tmst_file      = tmst_fpath;   // Save the used timestate file set
               DbgLv( 0 ) << "rank" << my_rank << ": ee" << ee << "(NE)tmst_file" << ds->tmst_file;
            }

            else if ( ntmsf_ex == 1  &&  ntmsf_1s == 0 )
            {  // Existing tmst_file given, but not at 1-second interval
               tmst_fpsav         = tmst_fpath + "-orig";
               tmst_fdsav         = tmst_fdefs + "-orig";
               const QString tmst_fpold = tmst_fpath;
               const QString tmst_fdold = tmst_fdefs;
               tmst_fpath               = timestate_path( QString(), ds->run_data.runID );
               tmst_fdefs         = QString( tmst_fpath ).replace( ".tmst", ".xml" );

               if ( ee == 0 )
               {
                  // Rename existing (non-1sec-intv) files
                  QFile::rename( tmst_fpold, tmst_fpsav );
                  QFile::rename( tmst_fdold, tmst_fdsav );
                  // Create a new 1-second-interval file set
                  US_DataIO::RawData simdat;
                  US_AstfemMath::initSimData( simdat, ds->run_data, 0.0 );
                  US_AstfemMath::writetimestate( tmst_fpath, ds->simparams, simdat );
                  tmsf_fs << tmst_fpath;
               }

               ds->tmst_file      = tmst_fpath;   // Save the used timestate file set
               DbgLv( 0 ) << "rank" << my_rank << ": ee" << ee << "(E1)tmst_file" << ds->tmst_file;
            }

            else if ( ntmsf_ex > 1  &&  ntmsf_1s < ntmsf_ex )
            {  // Existing tmst_files given, but not all at 1-second interval
               tmst_fpsav         = tmst_fpath + "-orig";
               tmst_fdsav         = tmst_fdefs + "-orig";
               const QString tmst_fpold = tmst_fpath;
               const QString tmst_fdold = tmst_fdefs;
               tmst_fpath               = timestate_path( QString(), ds->run_data.runID );
               tmst_fdefs         = QString( tmst_fpath ).replace( ".tmst", ".xml" );

               if ( ! tmsf_fs.contains( tmst_fpath )  &&
                    ! QFile( tmst_fpath ).exists() )
               {  // Unique data set timestate file that does not yet exist
                  QFile::rename( tmst_fpold, tmst_fpsav );
                  QFile::rename( tmst_fdold, tmst_fdsav );
                  // Create a new 1-second-interval file set
                  US_DataIO::RawData simdat;
                  US_AstfemMath::initSimData( simdat, ds->run_data, 0.0 );
                  US_AstfemMath::writetimestate( tmst_fpath, ds->simparams, simdat );
                  tmsf_fs << tmst_fpath;
               }

               ds->tmst_file      = tmst_fpath;   // Save the used timestate file set
               DbgLv( 0 ) << "rank" << my_rank << ": ee" << ee << "(EX)tmst_file" << ds->tmst_file;
            }

            else if ( !QFile( tmst_fpath ).exists() )
            { // Timestate file given, but not present:  create one as if
               //  none were given
               tmst_fpath = timestate_path( QString(), ds->run_data.runID );

               if ( !tmsf_fs.contains( tmst_fpath ) )
               {
                  US_DataIO::RawData simdat;
                  US_AstfemMath::initSimData( simdat, ds->run_data, 0.0 );
                  US_AstfemMath::writetimestate( tmst_fpath, ds->simparams, simdat );
                  tmsf_fs << tmst_fpath;
               }

               ds->tmst_file = tmst_fpath; // Save the used timestate file set
               DbgLv( 0 ) << "rank" << my_rank << ": ee" << ee << "(MS)tmst_file" << ds->tmst_file;
            }

            ds->simparams.simSpeedsFromTimeState( tmst_fpath );
         }
      }

      //      // Get all processes synched up, then fix non-master processes
      // Get all processes synched up, then build timestate objects
      MPI_Barrier( MPI_COMM_WORLD );

      // All ranks use the timestate files rank 0 chose
      QByteArray tmst_names;
      if ( my_rank == 0 )
      {
         QStringList names;
         for ( const US_SolveSim::DataSet* ds : data_sets )
         {
            names << ds->tmst_file;
         }
         tmst_names = names.join( '\n' ).toUtf8();
      }
      int nsize = tmst_names.size();
      MPI_Bcast( &nsize, 1, MPI_INT, 0, MPI_COMM_WORLD );
      tmst_names.resize( nsize );
      MPI_Bcast( tmst_names.data(), nsize, MPI_BYTE, 0, MPI_COMM_WORLD );
      if ( my_rank != 0 )
      {
         QStringList names = QString::fromUtf8( tmst_names ).split( '\n' );
         for ( int ee = 0; ee < count_datasets && ee < names.size(); ee++ )
         {
            data_sets[ee]->tmst_file = names[ee];
         }
      }
   }  // END:  Re-do timestate files

   // Load dataset timestate(s)  [ and maybe adjust bottom ]

   for ( int ee = 0; ee < count_datasets; ee++ )
   {
      US_SolveSim::DataSet*  ds    = data_sets[ ee ];
      ds->tmst_file                = timestate_path( ds->tmst_file, ds->run_data.runID );

      if ( QFile( ds->tmst_file ).exists() )
      {
         DbgLv( 0 ) << "rank" << my_rank << ": ee" << ee << "   tmst UPLOADED";
         // Build simulation speed profile from time state
         ds->simparams.simSpeedsFromTimeState( ds->tmst_file );
         // Build speed steps from simulation speed profile
         ds->simparams.speedstepsFromSSprof();
      }
      DbgLv( 0 ) << "rank" << my_rank << ": ee" << ee << "tmst_file" << ds->tmst_file << "ssp count"
                 << ds->simparams.sim_speed_prof.count();

#if 0
      // If EditedData has a bottom, use that to adjust bottom_position
      US_DataIO::EditedData* edata = &ds->run_data;

      if ( edata->bottom > 0.0 )
      {
         // Compute speed-adjusted bottom and compare that to edit value
         double bottom_pos  = ds->simparams.bottom_position;
         double speed       = edata->scanData[ 0 ].rpm;
         double bottom_clc  = US_AstfemMath::calc_bottom( speed, bottom_pos,
                                  ds->simparams.rotorcoeffs );
         if ( bottom_clc != edata->bottom )
         {  // Calculated and dataset bottoms differ:
            // We change the centerpiece unstretched bottom position so
            // that Astfem_Rsa's adjust_limits() function arrives at a
            // post-stretch bottom value equal to what is in the EditedData
            ds->simparams.bottom_position += ( edata->bottom - bottom_clc );
            if ( my_rank == 0 )
             DbgLv(0) << "rank" << my_rank << ": ee" << ee << "bottom_pos" << bottom_pos
  << "speed" << speed << "bottom_clc bottom_ds" << bottom_clc << edata->bottom
  << "adj.bottom_pos" << ds->simparams.bottom_position;
         }
      }
#endif
   }  // END: datasets loop to upload timestate
}

// Compute speed steps from the data if flagged, check accelerations
void US_MPI_Analysis::prepare_speed_steps( bool redo_ss )
{
   if ( my_rank == 0 )
   {
      DbgLv( 0 ) << "rank" << my_rank << ": redo_ss" << redo_ss;
   }

   if ( redo_ss )
   {  // If speed step re-do flagged, set all speed steps from data
      for ( int ee = 0; ee < data_sets.size(); ee++ )
      {
         US_SolveSim::DataSet*  ds    = data_sets[ ee ];

         ds->simparams.computeSpeedSteps( &ds->run_data.scanData,
                                          ds->simparams.speed_step );
         if ( my_rank == 0 )
         {
            DbgLv( 0 ) << "rank" << my_rank << ": ee" << ee << "speed_step RE-DONE from data";
         }
         const int nssp = ds->simparams.speed_step.count();
         const int stm1 = ds->simparams.speed_step[0].time_first;
         const int stm2 = ds->simparams.speed_step[nssp - 1].time_last;
         if ( my_rank == 0 )
         {
            DbgLv( 0 ) << my_rank << ": stm1" << stm1 << "stm2" << stm2;
            ds->simparams.debug();
         }
      }
   }

   // Check for low acceleration in every dataset
   for ( int ee = 0; ee < data_sets.size(); ee++ )
   {
      US_SolveSim::DataSet*  dset    = data_sets[ ee ];
      const QStringList check_results = US_AstfemMath::check_acceleration( dset->simparams.speed_step, dset->run_data.scanData );
      if ( !check_results.isEmpty() ) {
          DbgLv(0) << "rank: " << my_rank << "  Dataset " << ee << " Name: "
          << dset->run_data.runID << check_results.join(" ");
      }
   }
}

// Check GA buckets and the implied simulation grid size
void US_MPI_Analysis::check_grid_size( void )
{
   double s_max  = job_config.params.grid.s_max * 1.0e-13;
   double x_max  = job_config.params.grid.x_max * 1.0e-13;
   s_max         = ( s_max == 0.0 ) ? x_max : s_max;
   double  y_max = 1e-39;

   // Check GA buckets
   if ( analysis_type == "GA" )
   {
      if ( buckets.size() < 1 )
         abort_all( "No buckets defined" );

      QList< QRectF > bucket_rects;
      x_max             = buckets[ 0 ].x_max;

      // Put into Qt rectangles (upper left, lower right points)
      for ( int i = 0; i < buckets.size(); i++ )
      {
         limitBucket( buckets[ i ] );

         bucket_rects << QRectF( 
               QPointF( buckets[ i ].x_min, buckets[ i ].y_max ),
               QPointF( buckets[ i ].x_max, buckets[ i ].y_min ) );

         x_max             = qMax( x_max, buckets[ i ].x_max );
         y_max             = qMax( y_max, buckets[ i ].y_max );
      }

      x_max            *= 1.0e-13;

      for ( int i = 0; i < bucket_rects.size() - 1; i++ )
      {
         for ( int j = i + 1; j < bucket_rects.size(); j++ )
         {
            if ( bucket_rects[ i ].intersects( bucket_rects[ j ] ) )
            {
               const QRectF bukov = bucket_rects[i].intersected( bucket_rects[j] );
               const double sdif  = bukov.width();
               const double fdif  = bukov.height();

               if ( my_rank == 0 )
               {
                  DbgLv(0) << "Bucket" << i << "overlaps bucket" << j;
                  DbgLv(0) << " Overlap: st w h" << bukov.topLeft()
                    << sdif << fdif;
                  DbgLv(0) << "  Bucket i" << bucket_rects[i].topLeft()
                    << bucket_rects[i].bottomRight();
                  DbgLv(0) << "  Bucket j" << bucket_rects[j].topLeft()
                    << bucket_rects[j].bottomRight();
                  DbgLv(0) << "  Bucket i right "
                    << QString::asprintf( "%22.18f", bucket_rects[i].right( ) );
                  DbgLv(0) << "  Bucket j left  "
                    << QString::asprintf( "%22.18f", bucket_rects[j].left( ) );
                  DbgLv(0) << "  Bucket i bottom"
                    << QString::asprintf( "%22.18f", bucket_rects[i].bottom( ) );
                  DbgLv(0) << "  Bucket j top   "
                    << QString::asprintf( "%22.18f", bucket_rects[j].top( ) );
               }

               if ( qMin( sdif, fdif ) < 1.e-6 )
               { // Ignore the overlap if it is trivial
                  if ( my_rank == 0 )
                     DbgLv(0) << "Trivial overlap is ignored.";
                  continue;
               }

               abort_all( "Buckets overlap" );
            }
         }
      }

      s_max         = x_max;            // By default s_max is x_max for GA
   }

   // Do a check of implied grid size
   QString smsg;
   double  zval = job_config.params.ga.bucket_fixed;
   if ( analysis_type.startsWith( "PCSA" ) )
      zval = job_config.params.z_value;

   if ( attr_x != ATTR_S )
   {  // We will need to determine the maximum s value
      if ( attr_y == ATTR_S )           // s_max may be y_max
         s_max         = y_max * 1.0e-13;
      else if ( attr_z == ATTR_S )      // s_max may be fixed value
         s_max         = zval  * 1.0e-13;
      else if ( analysis_type == "GA" )
      {                                 // s_max may need computing
         s_max         = 1e-39;
         zval          = ( attr_z == ATTR_V ) ? data_sets[ 0 ]->vbar20 : zval;
         zval          = ( zval == 0.0      ) ? data_sets[ 0 ]->vbar20 : zval;
         US_Model::SimulationComponent zcomp;
         zcomp.s       = 0.0;
         zcomp.f_f0    = 0.0;
         zcomp.mw      = 0.0;
         zcomp.vbar20  = 0.0;
         zcomp.D       = 0.0;
         zcomp.f       = 0.0;

         for ( int jj = 0; jj < buckets.size(); jj++ )
         {  // Compute s using given x,y,fixed and find the max
            const double                  xval  = buckets[jj].x_max;
            const double                  yval  = buckets[jj].y_max;
            US_Model::SimulationComponent mcomp = zcomp;
            set_comp_attrib( mcomp, xval, attr_x );
            set_comp_attrib( mcomp, yval, attr_y );
            set_comp_attrib( mcomp, zval, attr_z );
            US_Model::calc_coefficients( mcomp );
            if ( my_rank == 0 )
            {
               DbgLv( 0 ) << "ckGrSz:  buck" << jj << "xv yv zv" << xval << yval << zval << "mc s k w v d f" << mcomp.s
                          << mcomp.f_f0 << mcomp.mw << mcomp.vbar20 << mcomp.D << mcomp.f;
            }
            s_max         = qMax( s_max, mcomp.s );
         }
      }

   }

   s_max         = ( s_max == 0.0 ) ? 10e-13 : s_max;
   if ( my_rank == 0 )
   {
      DbgLv( 0 ) << "ckGrSz: s_max" << s_max << "attr_x,y,z" << attr_x << attr_y << attr_z;
   }

   bool g_too_big  = false;
   if ( data_sets[ 0 ]->simparams.sim_speed_prof.count() < 2 )
        g_too_big  = US_SolveSim::checkGridSize( data_sets, s_max, smsg );
   if ( my_rank == 0 )
   {
      DbgLv( 0 ) << "ckGrSz: ssp count" << data_sets[0]->simparams.sim_speed_prof.count() << "g_too_big" << g_too_big;
   }
   if ( g_too_big && my_rank == 0 )
   {
      qDebug() << smsg;
      printf( "%s", smsg.toLatin1().data() );
   }
   // The speed profile comes from each rank's timestate file: abort on all
   //  ranks if any found the grid too large
   abort_if_any( g_too_big ? "Implied Grid Size is Too Large!" : QString() );
}

// Determine the masters-group count and related controls
void US_MPI_Analysis::choose_groups( void )
{
   // Determine masters-group count and related controls
   mgroup_count = task_params[ "mgroupcount" ].toInt();
   max_walltime = task_params[ "walltime"    ].toInt();
   min_experiment_size = task_params[ "subgridsize" ].toInt();

   if ( is_composite_job )
   {
      if ( count_datasets < 2 )
      {
         mgroup_count = 1;
      }

      // The supervisor starts every group on a dataset of its own, so use
      //  no more groups than datasets
      mgroup_count = qMin( mgroup_count, count_datasets );
   }
   else
   {
      if ( mc_iterations < 2  ||  mgroup_count > ( mc_iterations + 2 ) )
         mgroup_count = 1;
   }

   // Groups of equal size, so that every rank is in a group the supervisor
   //  drives, and with a worker for every group master:  group 0 also holds
   //  the supervisor (rank 0), so groups need at least 3 ranks
   const int mgroup_asked = task_params["mgroupcount"].toInt();
   mgroup_count     = qMax( 1, mgroup_count );

   while ( mgroup_count > 1 && ( ( proc_count % mgroup_count ) != 0 || ( proc_count / mgroup_count ) < 3 ) )
   {
      mgroup_count--;
   }

   if ( mgroup_count != mgroup_asked && mgroup_asked > 1 && my_rank == 0 )
   {
      DbgLv( 0 ) << "Masters groups reduced from" << mgroup_asked << "to" << mgroup_count << "for" << proc_count << "processes";
      send_udp( "Masters groups reduced from " + QString::number( mgroup_asked ) + " to " + QString::number( mgroup_count ) +
                " for " + QString::number( proc_count ) + " processes" );
   }

   gcores_count = proc_count / mgroup_count;
}


// Create the communicator of the ranks on this node, which can share
//  memory (MPI_COMM_TYPE_SHARED).  The simulation cache is shared over it.
void US_MPI_Analysis::create_node_comm( void )
{
   // Debug text "NodeSplit=N" (for tests) splits the ranks into N groups
   //  that act as separate nodes, each with its own shared memory
   const int nsplit = job_config.debug_value( "NodeSplit" ).toInt();

   if ( nsplit > 1 )
   {
      MPI_Comm_split( MPI_COMM_WORLD, my_rank % nsplit, my_rank, &node_comm );
   }
   else
   {
      MPI_Comm_split_type( MPI_COMM_WORLD, MPI_COMM_TYPE_SHARED, my_rank, MPI_INFO_NULL, &node_comm );
   }
   MPI_Comm_rank( node_comm, &node_rank );
   MPI_Comm_size( node_comm, &node_size );

   // World ranks of the node leaders (node rank 0)
   QVector<int> node_ranks( proc_count );
   MPI_Allgather( &node_rank, 1, MPI_INT, node_ranks.data(), 1, MPI_INT, MPI_COMM_WORLD );
   node_leaders.clear();

   for ( int rr = 0; rr < proc_count; rr++ )
   {
      if ( node_ranks[rr] == 0 )
      {
         node_leaders << rr;
      }
   }

   int node_count = node_leaders.size();

   if ( my_rank == 0 )
   {
      DbgLv( 0 ) << "Node communicator: nodes" << node_count << "ranks on master node" << node_size;
   }
}

// Seed the random generator of a GA or DMGA deme:  the shared seed offset
//  by the world rank, so that no two demes draw the same sequence
void US_MPI_Analysis::seed_deme_random( void )
{
   uint seed = deme_seed + 7919u * static_cast<uint>( my_rank );

   // (0 would ask randomize() for a time seed)
   US_Math2::randomize( ( seed != 0 ) ? seed : 1u );
}

// The simulation cache for the solver:  the node's shared cache, else the
//  GA's per-rank cache (made only when there is no shared cache), else none
US_SimCache* US_MPI_Analysis::solver_cache( void ) const
{
   if ( sim_cache != nullptr )
   {
      return sim_cache;
   }

   return ga_simcache;
}

// Create the simulation cache shared by the ranks of this node (collective
//  over node_comm).  Its size comes from the node's first rank.
void US_MPI_Analysis::create_sim_cache( void )
{
   // A GA (and DMGA) keeps the simulations used last; the other methods
   //  repeat the same solutes and keep the first ones.  Debug text
   //  SimCachePolicy=first or recent overrides, also for the GA's fallback
   //  cache in each rank (setup_ga_simcache).
   const bool                  is_ga       = analysis_type.startsWith( "GA" );
   const QString               policy_text = job_config.debug_value( "SimCachePolicy" ).toLower();
   US_MPI_NodeSimCache::Policy policy =
      ( is_ga || analysis_type.startsWith( "DMGA" ) ) ? US_MPI_NodeSimCache::RECENT : US_MPI_NodeSimCache::KEEP_FIRST;

   // Parallel masters groups fit different datasets or meniscus/bottom
   //  points at once, so no master may clear the cache when its own fit
   //  changes:  keeping the first simulations would hold the first fits'
   //  forever and store none of the later ones.  The recent ones follow the
   //  groups' current fits.
   if ( !is_ga && mgroup_count > 1 && policy == US_MPI_NodeSimCache::KEEP_FIRST )
   {
      policy = US_MPI_NodeSimCache::RECENT;
   }

   if ( policy_text == "first" )
   {
      policy = US_MPI_NodeSimCache::KEEP_FIRST;
   }
   else if ( policy_text == "recent" )
   {
      policy = US_MPI_NodeSimCache::RECENT;
   }

   // Where this MPI implementation keeps shared windows:  the cache must fit
   //  the free space there
   const std::string backing = US_MPI_NodeSimCache::probe_backing( node_comm );
   rank_cache_recent         = ( policy == US_MPI_NodeSimCache::RECENT );

   // The job's predicted peak on this node (2DSA, PCSA, DMGA:  a GA keeps
   //  its own sizing, as with a cache of each rank)
   const qint64      predicted = is_ga ? 0 : predicted_node_bytes();

   // Expected bytes of one simulation:  the smallest data set grid (in float
   //  mode, "SimFloat=on", the readings are floats:  the slot table must
   //  hold about twice as many simulations)
   const bool        floats    = US_SimCache::float_sims();
   const qint64      rbytes    = floats ? 4 : 8;
   qint64            sim_bytes = 0;

   for ( int ee = 0; ee < data_sets.size(); ee++ )
   {
      US_DataIO::EditedData& edata   = data_sets[ee]->run_data;
      qint64                 nscans  = edata.scanCount();
      qint64                 npoints = edata.pointCount();
      qint64                 nbytes  = nscans * ( npoints * rbytes + 128 ) + npoints * 8 + 256;
      sim_bytes                      = ( ee == 0 ) ? nbytes : qMin( sim_bytes, nbytes );
   }

   // The node's first rank finds the limits of this job on this node.  With
   //  a limit, the cache may at first hold what the predicted peak leaves
   //  below it; once the job's real peak is known, the master has the room
   //  fitted to it (fit_sim_cache_rooms).
   static const double        PREDICTED_MARGIN = 1.25; // On the predicted peak
   US_MPI_NodeSimCache::Watch watch;
   qint64                     sizes[3]  = { 0, 0, 0 }; // Capacity, wanted capacity, GA cache of each rank
   qint64                     room      = -1;
   qint64                     shm_bytes = -1;

   if ( node_rank == 0 )
   {
      watch.cgroup        = US_MPI_MemLimit::find_cgroup();
      watch.job_limit     = job_memory_limit( watch.cgroup );
      watch.stress        = ( job_config.debug_value( "SimCacheStress" ).toInt() != 0 );
      watch.shm_dir       = backing;
      shm_bytes           = backing.empty() ? US_MPI_MemLimit::shm_free() : US_MPI_MemLimit::fs_free( backing );
      const qint64 wanted = sim_cache_bytes( watch.job_limit, policy == US_MPI_NodeSimCache::RECENT, is_ga, shm_bytes );

      // The whole window (its slot table too) must fit the free space
      qint64       cap = US_MPI_NodeSimCache::fit_window( wanted, shm_bytes, sim_bytes, policy );

      if ( is_ga && wanted > 0 && cap < wanted / 2 )
      { // Shared memory holds less than half of the GA's cache (e.g. a
         //  container's 64 MB /dev/shm):  a cache in each rank, in its own
         //  memory, as without the node's cache
         sizes[2] = wanted / qMax( 1, node_size );
         cap      = 0;
         DbgLv( 0 ) << "Simulation caching in each rank: shared memory holds" << shm_bytes / ( 1024 * 1024 )
                    << "MB, too little for the node's cache of" << wanted / ( 1024 * 1024 ) << "MB";
      }

      sizes[0] = cap;
      sizes[1] = wanted;

      if ( !is_ga && cap > 0 && watch.job_limit > 0 )
      {
         room = qMin( cap, US_MPI_MemLimit::cache_room( watch.job_limit, predicted, PREDICTED_MARGIN ) );
      }
   }

   MPI_Bcast( sizes, 3, MPI_LONG_LONG, 0, node_comm );
   const qint64 cap = sizes[0];

   if ( cap <= 0 )
   {
      rank_cache_bytes = is_ga ? sizes[2] : 0;

      if ( my_rank == 0 && rank_cache_bytes <= 0 )
      {
         DbgLv( 0 ) << "Simulation caching is off";
      }
      return;
   }

   sim_cache = new US_MPI_NodeSimCache( node_comm, cap, sim_bytes, policy, room, shm_bytes, floats );

   if ( !sim_cache->valid() )
   { // A GA falls back to a cache in each rank (setup_ga_simcache)
      delete sim_cache;
      sim_cache        = nullptr;
      rank_cache_bytes = is_ga ? sizes[1] / qMax( 1, node_size ) : 0;
   }
   else
   { // The data sets live for the whole job:  memorize their keys (forgotten
      //  when the fit context changes)
      sim_cache->set_key_memo( true );

      // The memory watch is a thread that makes no MPI calls:  MPI must allow
      //  threads, though (MPI_THREAD_FUNNELED)
      int thread_level = MPI_THREAD_SINGLE;
      MPI_Query_thread( &thread_level );

      if ( node_rank == 0 && thread_level >= MPI_THREAD_FUNNELED )
      {
         if ( !sim_cache->backing().empty() )
         { // The window itself, rather than the probe
            watch.shm_dir = sim_cache->backing();
         }
         sim_cache->start_watch( watch );
      }
      else if ( node_rank == 0 )
      {
         DbgLv( 0 ) << "Simulation cache: no memory watch, as MPI provides no threads (level" << thread_level << ")";
      }
   }

   if ( my_rank == 0 )
   {
      const qint64  MB    = 1024 * 1024;
      const QString where = backing.empty() ? QString( "shared memory" ) : QString::fromStdString( backing );
      const int     inmem = US_MPI_MemLimit::in_memory_fs( backing );
      QString       text =
         QString( "Simulation cache: %1 %2 MB per node in %3%4, %5; job memory limit %6 MB" )
            .arg( sim_cache ? "shared by the ranks of each node," : "could not be allocated;" )
            .arg( cap / MB )
            .arg( where )
            .arg( inmem == 0 ? " (on a disk)" : "" )
            .arg( policy == US_MPI_NodeSimCache::RECENT ? "keeps the simulations used last" : "keeps the first simulations" )
            .arg( watch.job_limit / MB );

      if ( sim_cache != nullptr && !is_ga && watch.job_limit > 0 )
      {
         text += QString( "; room %1 MB for a predicted peak of %2 MB" ).arg( sim_cache->room() / MB ).arg( predicted / MB );
      }

      qDebug().noquote() << text;
   }
}

// Predicted peak memory of this job on this node (collective over node_comm;
//  the sum on the node's first rank):  each rank's memory now, and what it
//  needs to solve its largest set of solutes (US_MPI_MemLimit::solve_bytes,
//  the estimate of the 2DSA fit control).  A refinement job holds a subgrid
//  and the survivors of the iteration before, and jobs at depth merge the
//  survivors of two:  half a subgrid more covers both.
qint64 US_MPI_Analysis::predicted_node_bytes( void )
{
   const int noise_terms = ( job_config.params.tinoise_option > 0 ? 1 : 0 ) + ( job_config.params.rinoise_option > 0 ? 2 : 0 );
   qint64    readings    = 0;

   for ( int ee = 0; ee < data_sets.size(); ee++ )
   {
      US_DataIO::EditedData& edata = data_sets[ee]->run_data;
      const qint64           count = (qint64) edata.scanCount() * edata.pointCount();
      readings                     = is_global_fit ? readings + count : qMax( readings, count );
   }

   qint64                              solutes = 100; // DMGA:  a model's few components, at most
   const US_MPI_JobConfig::Parameters& par     = job_config.params;

   if ( analysis_type.startsWith( "2DSA" ) )
   {
      const int reps = qMax( 1, par.grid.repetitions() );
      solutes        = data_sets[0]->model_file.isEmpty()
                          ? (qint64) ( par.grid.s_points() / reps ) * (qint64) ( par.grid.ff0_points() / reps )
                          : 150; // Custom grid:  subgrids of at most 150 solutes
   }
   else if ( analysis_type.startsWith( "PCSA" ) )
   {
      solutes = qMax( 1, par.pcsa.curves_points );
   }

   solutes = solutes + ( solutes + 1 ) / 2;

   // This rank's memory now:  private memory where known, else the RSS
   qint64 now       = US_MPI_MemLimit::private_bytes( { (long) QCoreApplication::applicationPid() } );
   now              = ( now > 0 ) ? now : (qint64) US_Memory::rss_now() * 1024;
   qint64 mine =
      now + US_MPI_MemLimit::solve_bytes( readings, solutes, noise_terms, US_SimCache::float_sims(), US_SolveSim::float_nnls() );
   qint64 node_peak = 0;
   MPI_Reduce( &mine, &node_peak, 1, MPI_LONG_LONG, MPI_SUM, 0, node_comm );
   return node_peak;
}

// The bytes this job may use on this node (0: no limit known):  the tightest
//  of the Slurm allocation, the cgroup and debug text "SimCacheLimitMB=N"
qint64 US_MPI_Analysis::job_memory_limit( const US_MPI_MemLimit::Cgroup& cgroup )
{
   qint64 limit = 0;

   auto   tighten = [&limit]( qint64 bytes )
   {
      if ( bytes > 0 )
      {
         limit = ( limit > 0 ) ? qMin( limit, bytes ) : bytes;
      }
   };

   tighten( US_MPI_MemLimit::slurm_limit( node_size ) );
   tighten( cgroup.limit );
   tighten( job_config.debug_value( "SimCacheLimitMB" ).toLongLong() * 1024 * 1024 );
   return limit;
}

// Bytes of the simulation cache of this node, which must fit the free bytes
//  of the file system holding it (shm_bytes, negative: unknown).  Debug text
//  "SimCache=off" turns caching off and "SimCacheMB=N" sets N megabytes per
//  node, for every method (US_SimCache::debug_size:  the first of the two in
//  the effective list decides, so a job's entry overrides an installation
//  default of the other key).  Without them, the host's size for the cache
//  of one job (US3_SIM_CACHE_MB) bounds the default size of every method.
//  A GA by default takes a quarter of the memory its ranks may use on this
//  node, at most 4 GB per rank;  less than 16 MB per rank is not worth a
//  cache.  (A GA's size is not fitted to shared memory here:  the caller
//  decides between the node's cache and one in each rank.)  The other
//  methods get a cache only with a job memory limit or the host's size:  by
//  default their share (ranks / cores) of 80% of the node memory, but at
//  most a quarter of the memory now available, half of the job's limit,
//  the host's size and most of the free shared memory.  A cache of recent
//  simulations needs little:  a GA reuses nearly as much with 4 GB per data
//  set as with all it can get.
qint64 US_MPI_Analysis::sim_cache_bytes( qint64 job_limit, bool recent, bool is_ga, qint64 shm_bytes )
{
   const qint64 MB    = 1024 * 1024;
   qint64       bytes = 0;

   if ( US_SimCache::debug_size( job_config.debug_text(), bytes ) )
   {
      return is_ga ? bytes : US_MPI_MemLimit::fit_shared_memory( bytes, shm_bytes );
   }

   // The host's size for the cache of one job on it (environment variable
   //  US3_SIM_CACHE_MB, e.g. set by a LIMS server for its jobs; 0: none)
   bool         host_set = false;
   const qint64 host_mb  = qEnvironmentVariable( "US3_SIM_CACHE_MB" ).trimmed().toLongLong( &host_set );
   host_set              = host_set && host_mb >= 0;

   if ( is_ga )
   {
      static const qint64 MAX_MB      = 4096; // Largest default size per rank
      static const qint64 FALLBACK_MB = 512;  // Default size per rank if no memory size is known
      static const qint64 MIN_MB      = 16;   // Smallest cache worth having per rank
      const int           nranks      = qMax( 1, node_size );
      qint64              node_total  = -1;
      qint64              node_avail  = -1;

      if ( !US_MPI_MemLimit::node_memory( node_total, node_avail ) )
      {
         node_avail = -1;
      }

      qint64 rank_cap =
         US_MPI_MemLimit::default_cache_bytes( job_limit, node_avail, node_size, 0.25, MAX_MB * MB, FALLBACK_MB * MB );

      if ( host_set )
      {
         rank_cap = qMin( rank_cap, host_mb * MB / nranks );
      }

      rank_cap = ( rank_cap >= MIN_MB * MB ) ? rank_cap : 0;

      if ( my_rank == 0 )
      {
         DbgLv( 0 ) << "GA simulation cache per rank (MB):" << rank_cap / MB << "ranks on node" << node_size
                    << "job memory limit on node (MB, 0 none)" << job_limit / MB << "node available (MB)"
                    << ( ( node_avail >= 0 ) ? node_avail / MB : -1 ) << "host size US3_SIM_CACHE_MB"
                    << ( host_set ? host_mb : -1 );
      }

      // (Fitted to shared memory by the caller, which falls back to a cache
      //  in each rank if shared memory is too small)
      return rank_cap * nranks;
   }

   if ( job_limit <= 0 && !host_set )
   { // Without a limit nothing bounds the caches of all jobs on the node:
      //  a host that shares its memory (a LIMS server's database and web
      //  server) must set the size
      if ( my_rank == 0 )
      {
         DbgLv( 0 ) << "Simulation caching is off: no job memory limit, and no size in US3_SIM_CACHE_MB";
      }
      return 0;
   }

   if ( job_limit <= 0 )
   {
      return US_MPI_MemLimit::fit_shared_memory( host_mb * MB, shm_bytes );
   }

   int memavail = 0;
   int memtotal = 0;
   US_Memory::memory_profile( &memavail, &memtotal );
   int    ncores = qMax( 1, QThread::idealThreadCount() );
   double share  = 0.8 * (double) memtotal * (double) qMin( node_size, ncores ) / (double) ncores;
   double capmb  = qMin( share, 0.25 * (double) memavail );
   qint64 wanted = qMax( (qint64) 0, (qint64) capmb ) * MB;

   if ( recent )
   {
      wanted = qMin( wanted, 4096 * MB * qMax( 1, (int) data_sets.size() ) );
   }

   if ( host_set )
   {
      wanted = qMin( wanted, host_mb * MB );
   }

   return US_MPI_MemLimit::allowed_capacity( wanted, job_limit, shm_bytes );
}

// Free the simulation cache and the node communicator (collective over the
//  node's ranks).  The node's first rank reports the cache use.
void US_MPI_Analysis::free_node_comm( void )
{
   if ( sim_cache != nullptr )
   {
      US_SimCache::Stats st     = sim_cache->node_stats();
      qint64             nfetch = st.hits + st.misses;

      if ( node_rank == 0 )
      {
         char hostname[MPI_MAX_PROCESSOR_NAME];
         int  hlen = 0;
         MPI_Get_processor_name( hostname, &hlen );
         QString text = QString( "Simulation cache (%1): %2 of %3 simulations reused (%4%);"
                                 " %5 stored in %6 of %7 MB (%12 MB of memory held); %8 not stored for lack of room;"
                                 " %9 evicted; emptied %10 times for lack of memory, freeing %11 MB%13" )
                           .arg( QString::fromLatin1( hostname, hlen ) )
                           .arg( st.hits )
                           .arg( nfetch )
                           .arg( nfetch > 0 ? 100.0 * st.hits / nfetch : 0.0, 0, 'f', 1 )
                           .arg( st.entries )
                           .arg( st.bytes / 1048576.0, 0, 'f', 1 )
                           .arg( st.max_bytes / 1048576 )
                           .arg( st.rejected )
                           .arg( st.evicted )
                           .arg( sim_cache->releases() )
                           .arg( sim_cache->released_bytes() / 1048576 )
                           .arg( sim_cache->resident_bytes() / 1048576.0, 0, 'f', 1 )
                           .arg( st.floats ? QString( "; readings stored as floats" ) : QString() );
         qDebug().noquote() << text;
      }

      delete sim_cache;
      sim_cache = nullptr;
   }

   if ( node_comm != MPI_COMM_NULL )
   {
      MPI_Comm_free( &node_comm );
   }

   free_cosed_data();
}

US_MPI_Analysis::~US_MPI_Analysis()
{
   free_cosed_data();
}

void US_MPI_Analysis::free_cosed_data()
{
   data_sets_csDs.clear();
   data_sets_bfgs.clear();
   max_cached_tables = 8;
}

void US_MPI_Analysis::calculate_cosed()
{
   free_cosed_data();

   QString local_error;

   for ( int ee = 0; ee < data_sets.size() && local_error.isEmpty(); ee++ )
   {
      DATASET*               dset  = data_sets[ee];
      US_DataIO::EditedData& edata = dset->run_data;
      const US_Buffer&       buf   = dset->solution_rec.buffer;

      if ( buf.cosed_component.isEmpty() || dset->simparams.meshType != US_SimulationParameters::ASTFVM || edata.scanCount() == 0 ||
           edata.pointCount() < 2 )
      {
         continue;
      }

      const US_Math_BF::CosedPartition part = US_Math_BF::partition_cosed_components( buf.cosed_component );

      // Co-diffusing components alone need no table, and data sets alike share one
      if ( !( part.is_valid && part.sed_comps.isEmpty() ) && cached_cosed_data( ee ) == nullptr )
      {
         US_DataIO::RawData raw_data;
         US_AstfemMath::initSimData( raw_data, edata, 0.0 );

         QString                                   error;
         std::unique_ptr<US_LammAstfvm::CosedData> csD =
            US_LammAstfvm::CosedData::create( dset->model, dset->simparams, &raw_data, buf, &error );
         if ( !error.isEmpty() )
         {
            local_error = QString( "Dataset %1: %2" ).arg( ee + 1 ).arg( error );
            break;
         }
         if ( csD != nullptr )
         {
            keep_cosed_data( std::move( csD ), ee );
         }
      }

      if ( part.needs_codiff() )
      {
         if ( edata.scanCount() > 1 && bfg_for( ee ) == nullptr )
         {
            local_error = QString( "Dataset %1: could not build co-diffusing band-forming gradient (check band_volume, "
                                   "centerpiece pathlength/angle, and scan temperatures)" )
                             .arg( ee + 1 );
            break;
         }
      }
   }

   // Every rank computes the same tables, but one failing alone must not leave the others waiting
   abort_if_any( local_error );
}

US_Math_BF::Band_Forming_Gradient* US_MPI_Analysis::bfg_for( int ds_index )
{
   if ( ds_index < 0 || ds_index >= data_sets.size() )
   {
      return nullptr;
   }

   DATASET*                       dset = data_sets[ds_index];
   const US_SimulationParameters& sp   = dset->simparams;
   if ( sp.meshType != US_SimulationParameters::ASTFVM )
   {
      return nullptr;
   }

   QList<US_CosedComponent> comps = dset->solution_rec.buffer.cosed_component;
   if ( comps.isEmpty() || !US_Math_BF::partition_cosed_components( comps ).needs_codiff() )
   {
      return nullptr;
   }

   US_DataIO::EditedData& edata = dset->run_data;
   if ( edata.scanCount() == 0 || edata.pointCount() < 2 )
   {
      return nullptr;
   }

   // A gradient table holds for one temperature history, not only for one mean
   QVector<double> scan_temps;
   QVector<double> scan_times;
   for ( const US_DataIO::Scan& scan : std::as_const( edata.scanData ) )
   {
      if ( !std::isfinite( scan.temperature ) || !std::isfinite( scan.seconds ) )
      {
         return nullptr;
      }
      scan_temps << scan.temperature;
      scan_times << scan.seconds;
   }

   const auto same_values = []( const QVector<double>& aa, const QVector<double>& bb )
   {
      return std::equal( aa.constBegin(),
                         aa.constEnd(),
                         bb.constBegin(),
                         bb.constEnd(),
                         []( double va, double vb )
                         { return std::isfinite( va ) && std::isfinite( vb ) && std::abs( va - vb ) <= 1.0e-6; } );
   };

   const int auc_last_sec = static_cast<int>( std::ceil( edata.scanData.constLast().seconds ) );

   for ( int ii = static_cast<int>( data_sets_bfgs.size() ) - 1; ii >= 0; ii-- )
   {
      CachedBfg& entry = *data_sets_bfgs[ii];
      if ( qAbs( entry.bfg.simparms.temperature - sp.temperature ) <= 1.0e-6 && same_values( entry.scan_temps, scan_temps ) &&
           same_values( entry.scan_times, scan_times ) &&
           entry.bfg.is_suitable( sp.meniscus, sp.bottom, sp.band_volume, sp.cp_pathlen, sp.cp_angle, comps, auc_last_sec ) )
      {
         std::rotate( data_sets_bfgs.begin() + ii, data_sets_bfgs.begin() + ii + 1, data_sets_bfgs.end() );
         return &data_sets_bfgs.back()->bfg;
      }
   }

   US_Math_BF::Band_Forming_Gradient bfg( sp.meniscus, sp.bottom, sp.band_volume, comps, sp.cp_pathlen, sp.cp_angle );
   if ( bfg.is_empty || !bfg.needs_gradient() )
   {
      return nullptr;
   }

   if ( bfg.needs_eigenvalues() )
   {
      bfg.get_eigenvalues();
   }

   US_DataIO::RawData raw_data;
   US_AstfemMath::initSimData( raw_data, edata, 0.0 );
   if ( !bfg.calculate_gradient( sp, &raw_data ) )
   {
      return nullptr;
   }

   while ( static_cast<int>( data_sets_bfgs.size() ) >= max_cached_tables )
   {
      data_sets_bfgs.erase( data_sets_bfgs.begin() );
   }

   data_sets_bfgs.push_back( std::make_unique<CachedBfg>( CachedBfg{ bfg, scan_temps, scan_times } ) );
   return &data_sets_bfgs.back()->bfg;
}

// The co-sedimentation data for a data set, or nullptr if it has none.  Ranks
//  miss independently: nothing collective here
US_LammAstfvm::CosedData* US_MPI_Analysis::cosed_data_for( int ee )
{
   if ( ee < 0 || ee >= data_sets.size() )
   {
      return nullptr;
   }

   DATASET*         dset = data_sets[ee];
   const US_Buffer& buf  = dset->solution_rec.buffer;
   if ( dset->simparams.meshType != US_SimulationParameters::ASTFVM || buf.cosed_component.isEmpty() ||
        dset->run_data.scanCount() == 0 || dset->run_data.pointCount() < 2 )
   {
      return nullptr;
   }

   const US_Math_BF::CosedPartition part = US_Math_BF::partition_cosed_components( buf.cosed_component );
   if ( !part.is_valid || part.sed_comps.isEmpty() )
   {
      return nullptr;
   }

   US_LammAstfvm::CosedData* cached = cached_cosed_data( ee );
   if ( cached != nullptr )
   {
      return cached;
   }

   US_DataIO::RawData raw_data;
   US_AstfemMath::initSimData( raw_data, dset->run_data, 0.0 );

   QString                                   error;
   std::unique_ptr<US_LammAstfvm::CosedData> csD =
      US_LammAstfvm::CosedData::create( dset->model, dset->simparams, &raw_data, buf, &error );
   if ( csD == nullptr || csD->is_empty )
   {
      DbgLv( 1 ) << "CosedData not built for dataset" << ee + 1 << error;
      return nullptr;
   }

   return keep_cosed_data( std::move( csD ), ee );
}

// The most recently used cached table suiting a data set, or nullptr
US_LammAstfvm::CosedData* US_MPI_Analysis::cached_cosed_data( int ee )
{
   const DATASET* dset  = data_sets[ee];
   const double   t_end = !dset->run_data.scanData.isEmpty() ? dset->run_data.scanData.constLast().seconds : 0.0;

   for ( int ii = static_cast<int>( data_sets_csDs.size() ) - 1; ii >= 0; ii-- )
   {
      const US_LammAstfvm::CosedData* csD = data_sets_csDs[ii].get();

      if ( !csD->is_empty && csD->is_suitable( dset->simparams, dset->solution_rec.buffer, t_end ) )
      {
         std::rotate( data_sets_csDs.begin() + ii, data_sets_csDs.begin() + ii + 1, data_sets_csDs.end() );
         return data_sets_csDs.back().get();
      }
   }

   return nullptr;
}

// Cache a table built for a data set, dropping the least recently used one
US_LammAstfvm::CosedData* US_MPI_Analysis::keep_cosed_data( std::unique_ptr<US_LammAstfvm::CosedData> csD, int ee_build )
{
   const US_SimulationParameters& sp = data_sets[ee_build]->simparams;
   DbgLv( 1 ) << "CosedData built for dataset" << ee_build + 1 << "meniscus" << sp.meniscus << "bottom" << sp.bottom;

   if ( static_cast<int>( data_sets_csDs.size() ) >= max_cached_tables )
   {
      data_sets_csDs.erase( data_sets_csDs.begin() );
   }

   data_sets_csDs.push_back( std::move( csD ) );
   return data_sets_csDs.back().get();
}

// Main function  (single master group)
void US_MPI_Analysis::start( void )
{
   my_communicator         = MPI_COMM_WORLD;
   my_workers              = proc_count - 1;
   gcores_count            = proc_count;
   group_rank              = my_rank;

   // Real processing goes here
   if ( analysis_type.startsWith( "2DSA" ) )
   {
      iterations = job_config.params.montecarlo_value;

      if ( iterations < 1 ) iterations = 1;

      if ( my_rank == 0 ) 
          _2dsa_master();
      else
          _2dsa_worker();
   }

   else if ( analysis_type.startsWith( "GA" ) )
   {
      if ( my_rank == 0 ) 
          ga_master();
      else
          ga_worker();
   }

   else if ( analysis_type.startsWith( "DMGA" ) )
   {
      if ( my_rank == 0 ) 
          dmga_master();
      else
          dmga_worker();
   }

   else if ( analysis_type.startsWith( "PCSA" ) )
   {
      if ( my_rank == 0 ) 
          pcsa_master();
      else
          pcsa_worker();
   }

   int exit_status = 0;

   // Pack results
   if ( my_rank == 0 )
   {
      // Get job end time (after waiting so it has greatest time stamp)
      US_Sleep::msleep( 900 );
      const QDateTime endTime      = QDateTime::currentDateTime();
      bool reduced_iter = false;

      if ( mc_iterations > 0 )
      {
         const int kc_iterations = job_config.params.mc_iterations;

         if ( mc_iterations < kc_iterations )
         {
            reduced_iter = true;
            exit_status  = 99;
         }
      }

      // Build file with run-time statistics
      const int walltime = qRound( submitTime.msecsTo( endTime ) / 1000.0 );
      const int cputime  = qRound( startTime.msecsTo( endTime ) / 1000.0 );
      const int maxrssmb = qRound( (double) maxrss / 1024.0 );
      const int kc_iters = data_sets.size();

      stats_output( walltime, cputime, maxrssmb,
            submitTime, startTime, endTime );

      // Create archive file of outputs and remove other output files
      update_outputs( true );

      // Send "Finished" message.
      const int wt_hr  = walltime / 3600;
      const int wt_min = ( walltime - wt_hr * 3600 ) / 60;
      const int wt_sec = walltime - wt_hr * 3600 - wt_min * 60;
      const int ct_hr  = cputime / 3600;
      const int ct_min = ( cputime - ct_hr * 3600 ) / 60;
      const int ct_sec = cputime - ct_hr * 3600 - ct_min * 60;
      printf( "Us_Mpi_Analysis has finished successfully"
              " (Wall=%d:%02d:%02d Cpu=%d:%02d:%02d).\n"
              , wt_hr, wt_min, wt_sec, ct_hr, ct_min, ct_sec );
      fflush( stdout );

      if ( count_datasets < kc_iters )
      {
         send_udp( "Finished:  maxrss " + QString::number( maxrssmb )
               + " MB,  total run seconds " + QString::number( cputime )
               + "  (Reduced Datasets Count)" );
         DbgLv(0) << "Finished:  maxrss " << maxrssmb
                  << "MB,  total run seconds " << cputime
                  << "  (Reduced Datasets Count)";
      }

      else if ( reduced_iter )
      {
         send_udp( "Finished:  maxrss " + QString::number( maxrssmb )
               + " MB,  total run seconds " + QString::number( cputime )
               + "  (Reduced MC Iterations)" );
         DbgLv(0) << "Finished:  maxrss " << maxrssmb
                  << "MB,  total run seconds " << cputime
                  << "  (Reduced MC Iterations)";

      }

      else
      {
         send_udp( "Finished:  maxrss " + QString::number( maxrssmb )
               + " MB,  total run seconds " + QString::number( cputime ) );
         DbgLv(0) << "Finished:  maxrss " << maxrssmb
                  << "MB,  total run seconds " << cputime;
      }
   }

   free_node_comm();
   MPI_Finalize();
   exit( exit_status );
}

// Send udp
void US_MPI_Analysis::send_udp( const QString& message )
{
   QByteArray msg;

   if ( my_rank == 0 )
   { // Send UDP message from supervisor (or single-group master)
      const QString jobid = db_name + "-" + requestID + ": ";
      msg           = QString( jobid + message ).toLatin1();
      socket->writeDatagram( msg.data(), msg.size(), server, port );
   }

   else if ( group_rank == 0 )
   {  // For pm group master, forward message to supervisor
      const int     super = 0;
      const QString gpfix = QString( "(pmg %1) " ).arg( my_group );
      msg           = QString( gpfix + message ).toLatin1();
      int     size  = msg.size();

      MPI_Send( &size,
                sizeof( int ),
                MPI_BYTE,
                super,
                UDPSIZE,
                MPI_COMM_WORLD );

      MPI_Send( msg.data(),
                size,
                MPI_BYTE,
                super,
                UDPMSG,
                MPI_COMM_WORLD );
   }
}

// Update and return the maximum memory used.  The ranks' values are summed
//  for the job's memory, so the node's shared cache is counted only once.
long int US_MPI_Analysis::max_rss( void )
{
   const long int correction = ( sim_cache != nullptr ) ? (long int) ( sim_cache->rss_correction() / 1024 ) : 0L;
   maxrss                    = qMax( maxrss, US_Memory::rss_now() + correction );
   return maxrss;
}

// Return the total and currently available physical memory in bytes.
//  The available amount is 0 where the platform does not report it (macOS).
void US_MPI_Analysis::phys_memory( qint64& total, qint64& avail )
{
#ifdef Q_OS_WIN
   MEMORYSTATUSEX mstatx;
   mstatx.dwLength = sizeof( mstatx );
   GlobalMemoryStatusEx( &mstatx );
   total = (qint64) mstatx.ullTotalPhys;
   avail = (qint64) mstatx.ullAvailPhys;
#else
   qint64 pgsize = (qint64) sysconf( _SC_PAGE_SIZE );
   total         = (qint64) sysconf( _SC_PHYS_PAGES ) * pgsize;
#ifdef _SC_AVPHYS_PAGES
   avail = (qint64) sysconf( _SC_AVPHYS_PAGES ) * pgsize;
#else
   avail = 0;
#endif
#endif
}

// Abort the job from this rank alone: report the message, also to the udp
//  server, then MPI_Abort.  Rank 0 also archives the outputs; from another
//  rank nothing is archived.  The other ranks need not take part, so any
//  rank may call it at any time.
void US_MPI_Analysis::abort( const QString& message, int error )
{
   const QString text = ( my_rank == 0 ) ? message : QString( "%1 (rank %2)" ).arg( message ).arg( my_rank );
   printf( "\n  ***ABORTED***:  %s\n\n", text.toLatin1().data() );
   fflush( stdout );

   if ( my_rank == 0 )
   {
      send_udp( "Abort.  " + message );
      archive_outputs();
   }

   else
   { // send_udp() would need rank 0: send from this rank
      QUdpSocket       rank_socket;
      const QByteArray msg = QString( db_name + "-" + requestID + ": Abort.  " + text ).toLatin1();
      rank_socket.writeDatagram( msg, server, port );
   }

   free_cosed_data();
   DbgLv( 0 ) << my_rank << ": " << message;
   MPI_Abort( MPI_COMM_WORLD, error );
   exit( error );
}

// Abort the job from all ranks, which found the same error: rank 0 reports
//  it and archives the outputs while the others wait, then MPI_Abort.
//  Collective over MPI_COMM_WORLD.
void US_MPI_Analysis::abort_all( const QString& message, int error )
{
   if ( my_rank == 0 )
   {
      printf( "\n  ***ABORTED***:  %s\n\n", message.toLatin1().data() );
      fflush( stdout );
      send_udp( "Abort.  " + message );
      archive_outputs();
   }

   MPI_Barrier( MPI_COMM_WORLD ); // Rank 0 reports before the job ends

   free_cosed_data();
   DbgLv( 0 ) << my_rank << ": " << message;
   MPI_Abort( MPI_COMM_WORLD, error );
   exit( error );
}

// Abort the job from all ranks if any rank found an error (a non-empty
//  local_error): the message of the first such rank is reported.
//  Collective over MPI_COMM_WORLD.
void US_MPI_Analysis::abort_if_any( const QString& local_error )
{
   int failed = local_error.isEmpty() ? proc_count : my_rank;
   int first  = proc_count;
   MPI_Allreduce( &failed, &first, 1, MPI_INT, MPI_MIN, MPI_COMM_WORLD );

   if ( first == proc_count )
   {
      return; // No rank failed
   }

   QByteArray text  = local_error.toUtf8();
   int        nsize = text.size();
   MPI_Bcast( &nsize, 1, MPI_INT, first, MPI_COMM_WORLD );
   text.resize( nsize );
   MPI_Bcast( text.data(), nsize, MPI_BYTE, first, MPI_COMM_WORLD );

   QString message = QString::fromUtf8( text );
   if ( first != 0 )
   {
      message += QString( " (rank %1)" ).arg( first );
   }
   abort_all( message );
}

// Create the archive of the outputs and remove the other output files
//  (rank 0).  Before all input is read the current directory is the work
//  directory, which holds the job's input files: leave it alone.
void US_MPI_Analysis::archive_outputs( void )
{
   static bool archiving = false; // update_outputs() may abort, too
   const QDir  odir( output_dir );

   if ( !archiving && !output_dir.isEmpty() && QDir::current() == odir && !odir.entryList( QDir::Files ).isEmpty() )
   {
      archiving = true;
      update_outputs( true );
   }
}

// Create output statistics file
void US_MPI_Analysis::stats_output( int       walltime,
                                    int       cputime,
                                    int       maxrssmb,
                                    QDateTime submit_time,
                                    QDateTime start_time,
                                    QDateTime endTime )
{
   const QString fname = "job_statistics.xml";
   QFile   file( fname );

   if ( ! file.open( QIODevice::WriteOnly | QIODevice::Text ) )
   {
      DbgLv(0) << "*WARNING* Unable to open job_statistics.xml file for write.";
      return;
   }

   const QString    sSubmitTime = submit_time.toString( Qt::ISODate ).replace( "T", " " );
   const QString    sStartTime  = start_time.toString( Qt::ISODate ).replace( "T", " " );
   const QString    sEndTime    = endTime.toString( Qt::ISODate ).replace( "T", " " );

   QXmlStreamWriter xml( &file );

   xml.setAutoFormatting( true );
   xml.writeStartDocument();
   xml.writeDTD          ( "<!DOCTYPE US_Statistics>" );
   xml.writeStartElement ( "US_JobStatistics" );
   xml.writeAttribute    ( "version", "1.0" );
   xml.writeStartElement ( "statistics" );
   xml.writeAttribute    ( "walltime",     QString::number( walltime   ) );
   xml.writeAttribute    ( "cputime",      QString::number( cputime    ) );
   xml.writeAttribute    ( "cpucount",     QString::number( proc_count ) );
   xml.writeAttribute    ( "maxmemory",    QString::number( maxrssmb   ) );
   xml.writeAttribute    ( "cluster",      cluster                     );
   xml.writeAttribute    ( "analysistype", analysis_type               );
   xml.writeEndElement   ();  // statistics

   xml.writeStartElement ( "id" );
   xml.writeAttribute    ( "requestguid",  requestGUID  );
   xml.writeAttribute    ( "dbname",       db_name      );
   xml.writeAttribute    ( "requestid",    requestID    );
   xml.writeAttribute    ( "submittime",   sSubmitTime  );
   xml.writeAttribute    ( "starttime",    sStartTime   );
   xml.writeAttribute    ( "endtime",      sEndTime     );
   xml.writeAttribute    ( "maxwalltime",  QString::number( max_walltime ) );
   xml.writeAttribute    ( "groupcount",   QString::number( mgroup_count ) );
   xml.writeEndElement   ();  // id
   xml.writeEndElement   ();  // US_JobStatistics
   xml.writeEndDocument  ();

   file.close();

   // Add the file name of the statistics file to the output list
   QFile f( "analysis_files.txt" );
   if ( ! f.open( QIODevice::WriteOnly | QIODevice::Text | QIODevice::Append ) )
   {
      abort( "Could not open 'analysis_files.txt' for writing", -1 );
      return;
   }

   QTextStream out( &f );
   out << fname << "\n";
   f.close();
   return;
}

// Insure vertexes of a bucket do not exceed physically possible limits
void US_MPI_Analysis::limitBucket( Bucket& buk ) const
{
   if ( buk.x_min > 0.0 )
   {  // All-positive s's start at 0.1 at least (other attribs are different)
      double xmin = 0.1;
      xmin        = ( attr_x == ATTR_K ) ? 1.0   : xmin;
      xmin        = ( attr_x == ATTR_V ) ? 0.01  : xmin;
      xmin        = ( attr_x == ATTR_D ) ? 1.e-9 : xmin;
      xmin        = ( attr_x == ATTR_F ) ? 1.e-9 : xmin;
      const double xinc = xmin / 1000.0;
      buk.x_min   = qMax( xmin, buk.x_min );
      buk.x_max   = qMax( ( buk.x_min + xinc ), buk.x_max );
   }

   else if ( buk.x_max <= 0.0 )
   {  // All-negative s's end at -0.1 at most
      buk.x_max   = qMin( -0.1, buk.x_max );
      buk.x_min   = qMin( ( buk.x_max - 0.0001 ), buk.x_min );
   }

   else if ( ( buk.x_min + buk.x_max ) >= 0.0 )
   {  // Mostly positive clipped to all positive starting at 0.1
      buk.x_min   = 0.1;
      buk.x_max   = qMax( 0.2, buk.x_max );
   }

   else
   {  // Mostly negative clipped to all negative ending at -0.1
      buk.x_min   = qMin( -0.2, buk.x_min );
      buk.x_max   = -0.1;
   }

   if ( attr_y == ATTR_K )
   {  // If y-type is "ff0", insure minimum is at least 1.0
      buk.y_min   = qMax(  1.0, buk.y_min );
      buk.y_max   = qMax( ( buk.y_min + 0.0001 ), buk.y_max );
   }
}

// Get the A,b matrices for a data set
void US_MPI_Analysis::dset_matrices( int dsx, int* nsolutesP,
      QVector< double >& nnls_a, QVector< double >& nnls_b,
      QVector< int >& c_used )
{
   double norm_cut = 1.0;

   // If debug text modifies norm_cut value, apply it
   QStringList dbgtxt = US_Settings::debug_text();
   for ( int ii = 0; ii < dbgtxt.count(); ii++ )
   {
      if ( dbgtxt[ ii ].startsWith( "normCutoff=" ) )
      {
         norm_cut        = QString( dbgtxt[ ii ] ).section( "=", 1, 1 ).toDouble();
         DbgLv( 0 ) << "DSM: NORM_CUT:    norm_cut" << norm_cut;
      }
   }

   const int    nsolutes    = *nsolutesP;            // Solutes (columns)
   int ksolutes    = nsolutes;              // Output solutes count
   const int    rowx        = ds_startx[dsx];        // Initial dataset row index
   const int    ndspts      = ds_points[dsx];        // Number dataset points (rows)
   const double concen      = concentrations[dsx];   // Dataset concentration
   int ka          = 0;                     // Output A index
   int kc          = 0;                     // Column-used index
   int jj          = rowx;                  // Global matrix index
   const int    inccx       = total_points - ndspts; // Next-column increment
   DbgLv( 0 ) << "DSM: dsx" << dsx << "rowx ndspts" << rowx << ndspts << "nsolutes" << nsolutes << "concen" << concen << "inccx"
              << inccx;

   // Copy the data set portion of the global A matrix
   for ( int cc = 0; cc < nsolutes; cc++ )
   {
      const int kas      = ka; // Save column start index
      double norm_a   = 0.0;

      for ( int pp = 0; pp < ndspts; pp++, ka++, jj++ )
      {  // Copy A column and accumulate column norm
         nnls_a[ ka ]    = gl_nnls_a[ jj ];
         norm_a         += sq( nnls_a[ ka ] );
      }

      norm_a          = sqrt( norm_a );  // Complete norm calculation

      if ( norm_a < norm_cut )           // Test norm tolerance
      {  // This column should be excluded
         ksolutes--;             // Decrement column count
         ka              = kas;  // Set to overwrite this column
         DbgLv( 0 ) << "DSM: NORM_CUT:  norm_a" << norm_a << "ksol" << ksolutes;
      }

      else
      {  // This column is used
         c_used[ kc++ ]  = cc;   // Save original column index
      }

      jj             += inccx;   // Bump to start of next column`
   }

   if ( ksolutes < nsolutes )
   {  // Norm tolerance has excluded some columns
      nnls_a.resize( static_cast<qsizetype>( ksolutes ) * ndspts ); // Resize A matrix
      *nsolutesP      = ksolutes;         // Save new solutes count
      DbgLv( 0 ) << "DSM:   ASIZE" << nnls_a.size() << "c_used[n]" << c_used[kc - 1];
   }

   // Copy and restore scaling for data set portion of the global b matrix
   jj              = rowx;

   for ( int kk = 0; kk < ndspts; kk++, jj++ )
   {
      nnls_b[ kk ]    = gl_nnls_b[ jj ] * concen;
   }
}

// Calculate residuals (FE Modeling and NNLS)
void US_MPI_Analysis::calc_residuals( int         offset,
                                      int         dataset_count,
                                      SIMULATION& simu_values )
{
   count_calc_residuals++;

   // Solver diagnostics: the given level if above 1, otherwise level 1
   // only on a few ranks when debugging is on
   const bool do_dbg     = ( dbg_level > 0 && ( group_rank < 2 || group_rank == ( proc_count / 2 ) ) );
   const int  dbglvsv    = simu_values.dbg_level;
   simu_values.dbg_level = ( dbglvsv > 1 ) ? dbglvsv : ( do_dbg ? 1 : 0 );

   QVector<US_Solute> isols;
   if ( dbg_level > 0 )
   {
      isols = simu_values.solutes;
      if ( do_dbg )
      {
         DbgLv( 1 ) << "w:" << my_rank << ": CALC_RES : count" << count_calc_residuals << "offs dsknt" << offset << dataset_count
                    << "nsoli" << isols.size() << "nsolz" << simu_values.zsolutes.size();
      }
   }

   US_SolveSim solvesim( data_sets, my_rank, false );
   solvesim.set_sim_cache( solver_cache() );
   solve_residuals( solvesim, offset, dataset_count, simu_values );
   if ( solvesim.solve_failed() )
   {
      abort( "ASTFVM simulation failed during residual calculation (check buffer components, band_volume, centerpiece geometry, "
             "and model associations)" );
   }

   simu_values.dbg_level = dbglvsv;

   if ( dbg_level > 0 )
   {
      bool hicee = false;
      for ( int jj = 0; jj < simu_values.solutes.size(); jj++ )
      {
         if ( simu_values.solutes[jj].c > 1.0 )
         {
            hicee = true;
         }
      }

      if ( do_dbg || hicee )
      {
         debug_residuals( offset, dataset_count, simu_values, isols );
      }
   }
}

// calc_residuals with each data set pointed at its own gradient and
//  co-sedimentation data, for this solve only
void US_MPI_Analysis::solve_residuals( US_SolveSim&     solvesim,
                                       int              offset,
                                       int              dataset_count,
                                       SIMULATION&      simu_values,
                                       bool             padAB,
                                       QVector<double>* ASave,
                                       QVector<double>* BSave )
{
   // No entry used by this solve may be dropped for another one of it
   max_cached_tables = std::max( max_cached_tables, dataset_count );

   // Longest run first, so that data sets alike share the table built for it
   const auto t_end = [this]( int ee )
   {
      const US_DataIO::EditedData& edata = data_sets[ee]->run_data;
      return edata.scanData.isEmpty() ? 0.0 : edata.scanData.constLast().seconds;
   };
   QVector<int> order( dataset_count );
   std::iota( order.begin(), order.end(), offset );
   std::stable_sort( order.begin(), order.end(), [&t_end]( int aa, int bb ) { return t_end( aa ) > t_end( bb ); } );

   for ( int ee : std::as_const( order ) )
   {
      data_sets[ee]->bfg = bfg_for( ee );
      data_sets[ee]->csD = cosed_data_for( ee );
   }

   solvesim.calc_residuals( offset, dataset_count, simu_values, padAB, ASave, BSave );

   // The caches may drop these before the next solve
   for ( int ee : std::as_const( order ) )
   {
      data_sets[ee]->bfg = nullptr;
      data_sets[ee]->csD = nullptr;
   }
}

// Variance and concentrations for a GA fitness:  from the normal equations
//  where US_SolveSim handles the case (see calc_variance_normal), otherwise
//  from calc_residuals.  The simulation and residual data are not set.
void US_MPI_Analysis::calc_fitness_residuals( int offset, int dataset_count, SIMULATION& simu_values )
{
   if ( ga_normal == 0 || dbg_level > 0 )
   {
      ga_qr_count++;
      calc_residuals( offset, dataset_count, simu_values );
      return;
   }

   SIMULATION qr_values;

   if ( ga_normal_check != 0 )
   {
      qr_values = simu_values;
   }

   US_SolveSim solvesim( data_sets, my_rank, false );
   solvesim.set_sim_cache( solver_cache() );

   if ( !solvesim.calc_variance_normal( offset, dataset_count, simu_values ) )
   {
      ga_qr_count++;
      calc_residuals( offset, dataset_count, simu_values );
      return;
   }

   ga_normal_count++;

   if ( ga_normal_check != 0 )
   { // Compare with the QR path:  variance and concentrations
      calc_residuals( offset, dataset_count, qr_values );
      double dvar = qAbs( simu_values.variance - qr_values.variance ) / qMax( qr_values.variance, 1.0e-300 );
      double csum = 0.0;
      double dc   = 0.0;
      QMap<QPair<double, double>, double> qrc;

      for ( const US_Solute& sol : qr_values.solutes )
      {
         qrc[qMakePair( sol.s, sol.k )] = sol.c;
         csum += sol.c;
      }

      for ( const US_Solute& sol : simu_values.solutes )
      {
         dc = qMax( dc, qAbs( sol.c - qrc.value( qMakePair( sol.s, sol.k ), 0.0 ) ) );
         qrc.remove( qMakePair( sol.s, sol.k ) );
      }

      for ( double cval : qrc )
      {
         dc = qMax( dc, cval );
      }

      ga_normal_dvar = qMax( ga_normal_dvar, dvar );
      ga_normal_dc   = qMax( ga_normal_dc, dc / qMax( csum, 1.0e-300 ) );
   }
}

// Print data, simulation and dataset values after a residuals calculation
void US_MPI_Analysis::debug_residuals( int offset, int dataset_count, SIMULATION& simu_values, QVector<US_Solute>& isols )
{
 DbgLv(1) << "w:" << my_rank << ": ss.ca_re completed";
 const int nsolz             = simu_values.zsolutes.size();
 const int nsoli             = ( nsolz > 0 ) ? nsolz : isols.size();
 int nsolo=simu_values.solutes.size();
 nsolo = (nsolz>0) ? simu_values.zsolutes.size() : nsolo;
 US_DataIO::EditedData* edat = &data_sets[offset]->run_data;
 US_SolveSim::DataSet*  dset = data_sets[offset];
 US_DataIO::RawData*    sdat = &simu_values.sim_data;
 int nsc = edat->scanCount();
 int nrp = edat->pointCount();
 double d0 = edat->scanData[0].rvalues[0];
 double d1 = edat->scanData[0].rvalues[1];
 double dh = edat->scanData[nsc/2].rvalues[nrp/2];
 double dm = edat->scanData[nsc-1].rvalues[nrp-2];
 double dn = edat->scanData[nsc-1].rvalues[nrp-1];
 DbgLv(1) << "w:" << my_rank << ":d(01hmn)" << d0 << d1 << dh << dm << dn;
 double dt = 0.0;
 for ( int ss=0;ss<nsc;ss++ )
  for ( int rr=0;rr<nrp;rr++ ) dt += edat->scanData[ss].rvalues[rr];
 DbgLv(1) << "w:" << my_rank << ":dtot" << dt;
 double s0 = sdat->value(0,0);
 double s1 = sdat->value(0,1);
 double sh = sdat->value(nsc/2,nrp/2);
 double sm = sdat->value(nsc-1,nrp-2);
 double sn = sdat->value(nsc-1,nrp-1);
 DbgLv(1) << "w:" << my_rank << ": s(01hmn)" << s0 << s1 << sh << sm << sn;
 if ( dataset_count > 1  &&  (offset+1) < data_sets.size() ) {
  edat = &data_sets[offset+1]->run_data;
  const int nxx = nsc;
  nsc = edat->scanCount();
  nrp = edat->pointCount();
  d0 = edat->scanData[0].rvalues[0];
  d1 = edat->scanData[0].rvalues[1];
  dh = edat->scanData[nsc/2].rvalues[nrp/2];
  dm = edat->scanData[nsc-1].rvalues[nrp-2];
  dn = edat->scanData[nsc-1].rvalues[nrp-1];
  DbgLv(1) << "w:" << my_rank << ":d2(01hmn)" << d0 << d1 << dh << dm << dn;
  dt = 0.0;
  for ( int ss=0;ss<nsc;ss++ )
   for ( int rr=0;rr<nrp;rr++ ) dt += edat->scanData[ss].rvalues[rr];
  DbgLv(1) << "w:" << my_rank << ":dtot" << dt;
  s0 = sdat->value(nxx+0,0);
  s1 = sdat->value(nxx+0,1);
  sh = sdat->value(nxx+nsc/2,nrp/2);
  sm = sdat->value(nxx+nsc-1,nrp-2);
  sn = sdat->value(nxx+nsc-1,nrp-1);
  DbgLv(1) << "w:" << my_rank << ": s2(01hmn)" << s0 << s1 << sh << sm << sn;
 }
 DbgLv(1) << "w:" << my_rank << ":  nsoli nsolo" << nsoli << nsolo;
 DbgLv(1) << "w:" << my_rank << ":  simpt men bott temp coef1"
  << dset->simparams.simpoints
  << dset->simparams.meniscus
  << dset->simparams.bottom
  << dset->simparams.temperature
  << dset->simparams.rotorcoeffs[ 0 ];
 DbgLv(1) << "w:" << my_rank << ":  vbar soltype manual visc dens"
  << dset->vbar20 << dset->solute_type << dset->manual
  << dset->viscosity << dset->density;
 DbgLv(1) << "w:" << my_rank << ":  noisf alpha" << simu_values.noisflag
  << simu_values.alpha << "s20w_c D20w_c vbar" << dset->s20w_correction
  << dset->D20w_correction << dset->vbar20;
 if ( dataset_count > 1  &&  (offset+1) < data_sets.size() ) {
  dset = data_sets[offset+1];
  DbgLv(1) << "w:" << my_rank << ":  2)simpt men bott temp coef1"
   << dset->simparams.simpoints
   << dset->simparams.meniscus
   << dset->simparams.bottom
   << dset->simparams.temperature
   << dset->simparams.rotorcoeffs[ 0 ];
  DbgLv(1) << "w:" << my_rank << ":  2)vbar soltype manual visc dens"
   << dset->vbar20 << dset->solute_type << dset->manual
   << dset->viscosity << dset->density;
  DbgLv(1) << "w:" << my_rank << ":  2)noisf alpha" << simu_values.noisflag
   << simu_values.alpha << "s20w_c D20w_c vbar" << dset->s20w_correction
   << dset->D20w_correction << dset->vbar20;
 }
 const int nn = isols.size() - 1;
 const int mm = nn / 2;
 if ( nn > mm )
 DbgLv(1) << "w:" << my_rank << ": sol0 solm soln"
  << isols[0].s << isols[0].k << isols[0].c
  << isols[mm].s << isols[mm].k << isols[mm].c
  << isols[nn].s << isols[nn].k << isols[nn].c;
}

// Write model (and maybe noise) output at the end of an iteration
void US_MPI_Analysis::write_output( void )
{
   US_SolveSim::Simulation sim = simulation_values;

   const double                 save_meniscus = meniscus_value;
   const double                 save_bottom   = bottom_value;
   const US_Model::AnalysisType mdl_type      = model_type( analysis_type );
   int mxdssz   = -1;

   if ( mdl_type == US_Model::TWODSA  ||  mdl_type == US_Model::GA )
   {
      sim.solutes  = calculated_solutes[ max_depth ]; 
      mxdssz       = sim.solutes.size();
   }

   else if ( mdl_type == US_Model::DMGA )
   {  // Handle DMGA need for dummy solutes
      const QVector<US_Solute> solvec;
      max_depth    = 0;
      calculated_solutes.clear();
      calculated_solutes << solvec;
      sim.solutes  = solvec;
      DbgLv( 1 ) << "MAST: wrout: mdl_type DMGA";
   }

   else if ( mdl_type == US_Model::PCSA )
   {  // PCSA: Order model records and pick best model
      max_depth    = 0;
      std::sort( mrecs.begin(), mrecs.end() );
      DbgLv( 1 ) << "MAST: wrout: mdl_type PCSA  mrecs size" << mrecs.size();
      if ( dbg_level > 0 )
      {
         for ( int jj = 0; jj < mrecs.size(); jj++ )
         {
            DbgLv( 1 ) << "M:wo: jj" << jj << "typ tx" << mrecs[jj].ctype << mrecs[jj].taskx << "isz csz"
                       << mrecs[jj].isolutes.size() << mrecs[jj].csolutes.size() << "rmsd" << mrecs[jj].rmsd << "sy ey"
                       << mrecs[jj].str_y << mrecs[jj].end_y << "p1 p2" << mrecs[jj].par1 << mrecs[jj].par2;
         }
      }
      sim.zsolutes = mrecs[ 0 ].csolutes;
      mxdssz       = sim.zsolutes.size();
      sim.ti_noise = mrecs[ 0 ].ti_noise;
      sim.ri_noise = mrecs[ 0 ].ri_noise;
   }
   DbgLv( 1 ) << "WrO: mxdssz" << mxdssz;

   if ( mxdssz == 0 )
   { // Handle the case of a zero-solute final model
      const int simssz = simulation_values.zsolutes.size();
      const int dm1ssz = max_depth > 0 ? calculated_solutes[max_depth - 1].size() : 0;
      DbgLv( 0 ) << "*WARNING* Final solutes size" << mxdssz
         << "max_depth" << max_depth << "Sim and Depth-1 solutes size"
         << simssz << dm1ssz;
      if ( simssz > 0 )
      { // Use the last result solutes if there are some
         sim.zsolutes = simulation_values.zsolutes;
         DbgLv( 0 ) << "   SimValues solutes used";
      }
      else if ( dm1ssz > 0 )
      { // Else use the max-depth-minus-1 solutes if there are some
         //sim.zsolutes = calculated_solutes[ max_depth - 1 ];
         DbgLv( 0 ) << "   CalcValue[mxdepth-1] solutes used";
      }
      else
      { // Else report the bad situation of no solutes available
         DbgLv( 0 ) << "   *ERROR* No solutes will be used";
      }
   }

   DbgLv( 1 ) << "WrO: meniscus_run" << meniscus_run << "mvsz" << meniscus_values.size();
   meniscus_value  = meniscus_run < meniscus_values.size() 
                     ? meniscus_values[ meniscus_run ] : save_meniscus;
   bottom_value    = bottom_run < bottom_values.size() 
                     ? bottom_values[ bottom_run ] : save_bottom;

   if ( mdl_type == US_Model::PCSA )
   {
      DbgLv( 1 ) << "WrO: std::sort solutes  sssz" << sim.zsolutes.size();
      std::sort( sim.zsolutes.begin(), sim.zsolutes.end() );
   }

   else if ( mdl_type != US_Model::DMGA )
   {
      DbgLv( 1 ) << "WrO: std::sort solutes  sssz" << sim.solutes.size();
      std::sort( sim.solutes.begin(), sim.solutes.end() );
   }

   DbgLv( 1 ) << "WrO: wr_model  mdl_type" << mdl_type;
   write_model( sim, mdl_type );
   meniscus_value  = save_meniscus;
   bottom_value    = save_bottom;

   DbgLv( 1 ) << "WrO: wr_noise";
   if ( job_config.params.tinoise_option > 0 )
   {
      write_noise( US_Noise::TI, sim.ti_noise );
   }

   if ( job_config.params.rinoise_option > 0 )
   {
      write_noise( US_Noise::RI, sim.ri_noise );
   }

   DbgLv( 1 ) << "WrO: wr_mrecs";
   if ( mdl_type == US_Model::PCSA )
   {  // Output mrecs for PCSA, if we have a final mrecs vector
      const int tikreg   = job_config.params.pcsa.tikreg_option;
      const int mc_iters = job_config.params.mc_iterations;

      if ( tikreg == 0  &&  mc_iters < 2 )
         write_mrecs();
   }
}

// Write global model outputs at the end of an iteration
void US_MPI_Analysis::write_global( void )
{
   US_SolveSim::Simulation  sim      = simulation_values;
                wksim_vals           = simulation_values;
   US_SolveSim::Simulation* gsim     = &simulation_values;
   //US_SolveSim::Simulation* gsim     = &wksim_vals;
   const US_Model::AnalysisType mdl_type = model_type( analysis_type );

   int nsolutes = ( mdl_type != US_Model::DMGA ) ? sim.solutes.size() : -1;
   nsolutes     = ( mdl_type != US_Model::PCSA ) ? nsolutes : sim.zsolutes.size();

   DbgLv( 0 ) << "WrGlob: mciter mxdepth" << mc_iteration + 1 << max_depth << "simvsols size" << nsolutes;
   if ( nsolutes == 0 )
   { // Handle the case of a zero-solute final model
      DbgLv( 0 ) << "   *ERROR* No solutes available for global model";
      return;
   }

   if ( mdl_type == US_Model::TWODSA )
   {
      // 2DSA: Recompute the global fit and save A and b matrices for later use
      US_SolveSim solvesim( data_sets, my_rank, false );
      solvesim.set_sim_cache( sim_cache );
      solve_residuals( solvesim, 0, data_sets.size(), wksim_vals, false, &gl_nnls_a, &gl_nnls_b );
      if ( solvesim.solve_failed() )
      {
         abort( "ASTFVM simulation failed during 2DSA global recompute (check buffer components, band_volume, centerpiece "
                "geometry, and model associations)" );
      }
      DbgLv( 0 ) << "WrGlob:  glob recompute nsols" << wksim_vals.solutes.size() << "globrec A,b sizes" << gl_nnls_a.size()
                 << gl_nnls_b.size();
      nsolutes             = gsim->solutes.size();
      sim.variance         = wksim_vals.variance;

      // Compute the average concentration and output superglobal model
      double avg_conc      = 0.0;
      for ( int ee = 0; ee < data_sets.size(); ee++ )
      {
         avg_conc            += concentrations[ ee ];
         sim.variances[ ee ]  = wksim_vals.variances[ ee ];
      }
      avg_conc            /= (double)( data_sets.size() );

      for ( int cc = 0; cc < nsolutes; cc++ )
      {
         sim.solutes[ cc ].c   = gsim->solutes[ cc ].c * avg_conc;
         DbgLv( 0 ) << "WrGlob:     cc" << cc << "conc-in" << gsim->solutes[cc].c << "SGconc-out" << sim.solutes[cc].c;
      }

      write_superg( sim, mdl_type );

      DbgLv( 0 ) << "WrGlob: dssize" << data_sets.size() << "concsize" << concentrations.size() << "simsolssz" << sim.solutes.size()
                 << "gsimsolssz" << gsim->solutes.size() << nsolutes;
      // Build and write scaled global models
      for ( int ee = 0; ee < data_sets.size(); ee++ )
      {
         US_DataIO::EditedData* edata = &data_sets[ ee ]->run_data;
         current_dataset      = ee;
         meniscus_value       = edata->meniscus;
         sim.variance         = sim.variances[ ee ];
         const double concentration   = concentrations[ee];
         nsolutes             = gsim->solutes.size();
         DbgLv( 0 ) << "WrGlob:   currds" << ee << "concen" << concentration;

         for ( int cc = 0; cc < nsolutes; cc++ )
         {
            sim.solutes[ cc ].c   = gsim->solutes[ cc ].c * concentration;
            DbgLv( 0 ) << "WrGlob:     cc" << cc << "conc-in" << gsim->solutes[cc].c << "conc-out" << sim.solutes[cc].c;
         }


         DbgLv( 0 ) << "WrGlob:    call write_model(1)";
         // Output the model from global solute points
         write_model( sim, mdl_type, true );

         // Grab dataset portion of A and b, then re-fit
         wksim_vals           = sim;
         wksim_vals.solutes.clear();
         const int         kscans           = edata->scanCount();
         const int         kpoints          = edata->pointCount();
         const int         narows           = kscans * kpoints;
         const int         navals           = narows * nsolutes;
         int ksolutes         = 0;
         QVector< double > nnls_a( navals,   0.0 );
         QVector< double > nnls_b( narows,   0.0 );
         QVector< double > nnls_x( nsolutes, 0.0 );
         QVector< int >    c_used( nsolutes, 0   );
         DbgLv( 0 ) << "WrGlob:    ks kp nar nav" << kscans << kpoints << narows << navals;

         dset_matrices( ee, &nsolutes, nnls_a, nnls_b, c_used );

         DbgLv( 0 ) << "WrGlob:    mats built; calling NNLS";
         US_Math2::nnls( nnls_a.data(), narows, narows, nsolutes,
                         nnls_b.data(), nnls_x.data() );

         DbgLv( 0 ) << "WrGlob:     building solutes from nnls_x";
         for ( int cc = 0; cc < nsolutes; cc++ )
         {
            const double soluval = nnls_x[cc];
            if ( soluval > 0.0 )
            {
               const int jcu        = c_used[cc];
               US_Solute solu       = sim.solutes[ jcu ];
               solu.c               = soluval;
               wksim_vals.solutes << solu;
               ksolutes++;
               if ( soluval > 1.0 )
               {
                  DbgLv( 0 ) << "WrGlob:     SOLUVAL" << soluval << "ee cc" << ee << cc << "ksol" << ksolutes;
                  double avlo = 1e+100;
                  double avhi = 0.0;
                  double avav = 0.0;
                  double bvlo = 1e+100;
                  double bvhi = 0.0;
                  double bvav = 0.0;
                  int    ja   = cc * narows;
                  for ( int jb = 0; jb < narows; jb++ )
                  {
                     const double aval = nnls_a[ja++];
                     avlo              = qMin( avlo, aval );
                     avhi              = qMax( avhi, aval );
                     avav += aval;
                     const double bval = nnls_b[jb];
                     bvlo              = qMin( bvlo, bval );
                     bvhi              = qMax( bvhi, bval );
                     bvav += bval;
                  }
                  DbgLv( 0 ) << "WrGlob:      A lo,hi,av" << avlo << avhi << avav << "B lo,hi,av" << bvlo << bvhi << bvav;
               }
            }
         }
         DbgLv( 0 ) << "WrGlob:    currds" << ee << "nsol ksol" << nsolutes << ksolutes;

         // Output the model refitted to individual dataset
         write_model( wksim_vals, mdl_type, false );
      }
   }

   else if ( mdl_type == US_Model::GA )
   {  // GA:  Compute and output each dataset model
      //      wksim_vals           = simulation_values;
      US_SolveSim solvesim( data_sets, my_rank, false );
      solvesim.set_sim_cache( sim_cache );
      solve_residuals( solvesim, 0, data_sets.size(), wksim_vals, false, &gl_nnls_a, &gl_nnls_b );
      if ( solvesim.solve_failed() )
      {
         abort( "ASTFVM simulation failed during GA global recompute (check buffer components, band_volume, centerpiece "
                "geometry, and model associations)" );
      }
      DbgLv( 1 ) << "WrGlob:  glob recompute nsols" << wksim_vals.solutes.size() << "globrec A,b sizes" << gl_nnls_a.size()
                 << gl_nnls_b.size();

      // Compute the average concentration and output superglobal model
      nsolutes             = gsim->solutes.size();
      //      nsolutes             = wksim_vals.solutes.size();
      //      gsim->solutes        = wksim_vals.solutes;
      double avg_conc      = 0.0;
      for ( int ee = 0; ee < data_sets.size(); ee++ )
      {
         avg_conc            += concentrations[ ee ];
      }
      avg_conc            /= (double)( data_sets.size() );
      DbgLv( 1 ) << "WrGlob:   avg_conc" << avg_conc;

      for ( int cc = 0; cc < nsolutes; cc++ )
      {
         sim.solutes[ cc ].c   = gsim->solutes[ cc ].c * avg_conc;
         DbgLv( 1 ) << "WrGlob:     cc" << cc << "conc-in" << gsim->solutes[cc].c << "SGconc-out" << sim.solutes[cc].c;
      }

      write_superg( sim, mdl_type );
      DbgLv( 1 ) << "WrGlob: dssize" << data_sets.size() << "concsize" << concentrations.size() << "simsolssz" << sim.solutes.size()
                 << "gsimsolssz" << gsim->solutes.size() << nsolutes;

      // Build and write scaled global models
      for ( int ee = 0; ee < data_sets.size(); ee++ )
      {
         US_DataIO::EditedData* edata = &data_sets[ ee ]->run_data;
         current_dataset      = ee;
         meniscus_value       = edata->meniscus;
         sim.variance         = sim.variances[ ee ];
         const double concentration   = concentrations[ee];
         DbgLv( 1 ) << "WrGlob:   currds" << ee << "concen" << concentration;

         for ( int cc = 0; cc < nsolutes; cc++ )
         {
            sim.solutes[ cc ].c   = gsim->solutes[ cc ].c * concentration;
            DbgLv( 1 ) << "WrGlob:     cc" << cc << "conc-in" << gsim->solutes[cc].c << "conc-out" << sim.solutes[cc].c;
         }

         // Output the model from global solute points
         write_model( sim, mdl_type, true );

         // Grab dataset portion of A and b, then re-fit
         wksim_vals           = sim;
         wksim_vals.solutes.clear();
         const int         kscans           = edata->scanCount();
         const int         kpoints          = edata->pointCount();
         const int         narows           = kscans * kpoints;
         const int         navals           = narows * nsolutes;
         int ksolutes         = 0;
         QVector< double > nnls_a( navals,   0.0 );
         QVector< double > nnls_b( narows,   0.0 );
         QVector< double > nnls_x( nsolutes, 0.0 );
         QVector< int >    c_used( nsolutes, 0   );

         dset_matrices( ee, &nsolutes, nnls_a, nnls_b, c_used );

         US_Math2::nnls( nnls_a.data(), narows, narows, nsolutes,
                         nnls_b.data(), nnls_x.data() );

         for ( int cc = 0; cc < nsolutes; cc++ )
         {
            const double soluval = nnls_x[cc];
            if ( soluval > 0.0 )
            {
               const int jcu        = c_used[cc];
               US_Solute solu       = sim.solutes[ jcu ];
               solu.c               = soluval;
               wksim_vals.solutes << solu;
               ksolutes++;
            }
         }

         // Output the model refitted to the individual dataset
         write_model( wksim_vals, mdl_type, false );
         DbgLv( 1 ) << "WrGlob:    currds" << ee << "nsol ksol" << nsolutes << ksolutes;
      }
   }

   else if ( mdl_type == US_Model::PCSA )
   {  // PCSA: Recompute the global fit and save A and b matrices for later use
      US_SolveSim solvesim( data_sets, my_rank, false );
      solvesim.set_sim_cache( sim_cache );
      solve_residuals( solvesim, 0, data_sets.size(), wksim_vals, false, &gl_nnls_a, &gl_nnls_b );
      if ( solvesim.solve_failed() )
      {
         abort( "ASTFVM simulation failed during PCSA global recompute (check buffer components, band_volume, centerpiece "
                "geometry, and model associations)" );
      }
      nsolutes             = gsim->zsolutes.size();
      DbgLv( 1 ) << "WrGlob:  glob recompute nzsols" << wksim_vals.zsolutes.size() << nsolutes << "globrec A,b sizes"
                 << gl_nnls_a.size() << gl_nnls_b.size();
      double dsum_b = 0.0;
      for ( int ii = 0; ii < gl_nnls_b.size(); ii++ )
      {
         dsum_b += gl_nnls_b[ii];
      }
      DbgLv( 1 ) << "WrGlob:   ALL dsum_b" << dsum_b;

      // Compute the average concentration and output superglobal model
      double avg_conc      = 0.0;
      for ( int ee = 0; ee < data_sets.size(); ee++ )
      {
         //concentrations[ee] *= 0.5;
         avg_conc            += concentrations[ ee ];
      }
      avg_conc            /= (double)( data_sets.size() );

      for ( int cc = 0; cc < nsolutes; cc++ )
      {
         sim.zsolutes[ cc ].c  = gsim->zsolutes[ cc ].c * avg_conc;
         DbgLv( 1 ) << "WrGlob:     cc" << cc << "conc-in" << gsim->zsolutes[cc].c << "SGconc-out" << sim.zsolutes[cc].c;
      }

      write_superg( sim, mdl_type );

      DbgLv( 1 ) << "WrGlob: dssize" << data_sets.size() << "concsize" << concentrations.size() << "simsolssz"
                 << sim.zsolutes.size() << "gsimsolssz" << gsim->zsolutes.size() << nsolutes;
      double dsum_b_all = 0.0;
      // Build and write scaled global models
      for ( int ee = 0; ee < data_sets.size(); ee++ )
      {
         US_DataIO::EditedData* edata = &data_sets[ ee ]->run_data;
         const int              ks    = edata->scanCount();
         const int              kp    = edata->pointCount();
         DbgLv( 1 ) << "WrGlob:  ee" << ee << "AA-dset(m)" << edata->value( ks / 2, kp / 2 );
         current_dataset      = ee;
         meniscus_value       = edata->meniscus;
         sim.variance         = sim.variances[ ee ];
         const double concentration = concentrations[ee];
         DbgLv( 1 ) << "WrGlob:   currds" << ee << "concen" << concentration;

         for ( int cc = 0; cc < nsolutes; cc++ )
         {
            sim.zsolutes[ cc ].c  = gsim->zsolutes[ cc ].c * concentration;
            DbgLv( 1 ) << "WrGlob:     cc" << cc << "conc-in" << gsim->zsolutes[cc].c << "conc-out" << sim.zsolutes[cc].c;
         }

         DbgLv( 1 ) << "WrGlob:    call write_model(1)";
         // Output the model from global solute points
         write_model( sim, mdl_type, true );

         // Grab dataset portion of A and b, then re-fit
         wksim_vals           = sim;
         wksim_vals.zsolutes.clear();
         const int         kscans           = edata->scanCount();
         const int         kpoints          = edata->pointCount();
         const int         narows           = kscans * kpoints;
         const int         navals           = narows * nsolutes;
         int ksolutes         = 0;
         QVector< double > nnls_a( navals,   0.0 );
         QVector< double > nnls_b( narows,   0.0 );
         QVector< double > nnls_x( nsolutes, 0.0 );
         QVector< int >    c_used( nsolutes, 0   );
         DbgLv( 1 ) << "WrGlob:    ks kp nar nav" << kscans << kpoints << narows << navals;

         dset_matrices( ee, &nsolutes, nnls_a, nnls_b, c_used );
         double ds_sum_b = 0.0;
         for ( int ii = 0; ii < narows; ii++ )
         {
            ds_sum_b += nnls_b[ii];
         }
         DbgLv( 1 ) << "WrGlob:      ee" << ee << "dsum_b" << ds_sum_b << "stx pts" << ds_startx[ee] << ds_points[ee] << narows
                    << "conc" << concentrations[ee];
         dsum_b_all += ds_sum_b;

         DbgLv( 1 ) << "WrGlob:    mats built; calling NNLS";
         US_Math2::nnls( nnls_a.data(), narows, narows, nsolutes,
                         nnls_b.data(), nnls_x.data() );

         DbgLv( 1 ) << "WrGlob:     building solutes from nnls_x";
         double sum_sol = 0.0;
         for ( int cc = 0; cc < nsolutes; cc++ )
         {
            const double soluval = nnls_x[cc];
            if ( soluval > 0.0 )
            {
               const int  jcu       = c_used[cc];
               US_ZSolute solu      = sim.zsolutes[ jcu ];
               solu.c               = soluval;
               wksim_vals.zsolutes << solu;
               ksolutes++;
               sum_sol += soluval;
            }
         }
         DbgLv( 1 ) << "WrGlob:    currds" << ee << "nsol ksol" << nsolutes << ksolutes << sim.zsolutes.size() << "sum_sol"
                    << sum_sol;

         // Output the model refitted to individual dataset
         write_model( wksim_vals, mdl_type, false );
      }
      DbgLv( 1 ) << "WrGlob:     dsum_b_all" << dsum_b_all;
   }

   else if ( mdl_type == US_Model::DMGA )
   {                                                  // DMGA:  Output the superglobal model and each dataset model
      const US_Model fit_model = data_sets[0]->model; // Fit to scaled data

      // The fit model is in OD at the average of the datasets' total
      // concentrations:  it is the superglobal model as it is
      const double   avg_conc = average_concentration();

      meniscus_value = data_sets[0]->run_data.meniscus;
      bottom_value   = 0.0; // Bottom is not fitted
      write_superg( sim, mdl_type );

      for ( int ee = 0; ee < data_sets.size(); ee++ )
      {
         current_dataset     = ee;
         meniscus_value      = data_sets[ee]->run_data.meniscus;
         sim.variance        = sim.variances[ee];
         data_sets[0]->model = fit_model;
         scale_concentrations( data_sets[0]->model, concentrations[ee] / avg_conc );

         write_model( sim, mdl_type, true );
      }

      data_sets[0]->model = fit_model;
   }

   current_dataset      = 0;
}

// Shutdown the workers.   Actually this doesn't necessarily shut them down,
// it breaks out of the processing loop.
void US_MPI_Analysis::shutdown_all( void )
{
   MPI_Job job;
   job.command = MPI_Job::SHUTDOWN;
   DbgLv( 1 ) << "2dsa master shutdown : master maxrss" << maxrss;

   for ( int i = 1; i <= my_workers; i++ )
   {
      MPI_Send( &job, 
         sizeof( job ), 
         MPI_BYTE,
         i,               // Send to each worker
         MPI_Job::MASTER,
         my_communicator );

      maxrss += work_rss[ i ];
      DbgLv( 1 ) << "2dsa master shutdown : worker" << i << " upd. maxrss" << maxrss << "  wkrss" << work_rss[i];
   }
}

// Write model output at the end of an iteration
void US_MPI_Analysis::write_model( const SIMULATION&      sim, 
                                   US_Model::AnalysisType type,
                                   bool                   glob_sols )
{
   US_DataIO::EditedData* edata = &data_sets[ current_dataset ]->run_data;

   // Fill in and write out the model file
   US_Model model;
   int subtype       = ( type == US_Model::PCSA ) ? mrecs[ 0 ].ctype : 0;

   DbgLv( 1 ) << "wrMo: type" << type << "(DMGA=" << US_Model::DMGA << ") (PCSA=" << US_Model::PCSA << ") subtype=" << subtype;
   if ( type == US_Model::DMGA )
   {  // For discrete GA, get the already constructed model
      model             = data_sets[ 0 ]->model;
      DbgLv( 1 ) << "wrMo:  model comps" << model.components.size();
   }

   // 2DSA and single masters count Monte Carlo iterations from 0, the
   //  parallel GA and DMGA group masters from 1
   const bool mc_from_0 = ( mgroup_count < 2 || is_composite_job || analysis_type.startsWith( "2DSA" ) );
   const int  mc_iter   = mc_from_0 ? ( mc_iteration + 1 ) : mc_iteration;
   model.monteCarlo  = mc_iterations > 1;
   model.wavelength  = edata->wavelength.toDouble();
   model.modelGUID   = ( ! model.monteCarlo  ||  mc_iter == 1 )
                       ? US_Util::new_guid() : modelGUID;
   DbgLv( 1 ) << "wrMo:  mc mciter mGUID" << model.monteCarlo << mc_iter << model.modelGUID;
   model.editGUID    = edata->editGUID;
   model.requestGUID = requestGUID;
   model.dataDescrip = edata->description;
   //model.optics      = ???  How to get this?  Is is needed?
   model.analysis    = type;
   const QString runID = edata->runID;

   if ( fit_menbot )
      model.global      = US_Model::MENIBOTT;

   else if ( fit_meni )
      model.global      = US_Model::MENISCUS;

   else if ( fit_bott )
      model.global      = US_Model::BOTTOM;

   else if ( is_global_fit )
   {
      model.global      = US_Model::GLOBAL;
      subtype          += ( glob_sols ? SUBT_SC : SUBT_VR );
      model.modelGUID   = US_Util::new_guid();
      modelGUID         = model.modelGUID;
   }

   else
      model.global = US_Model::NONE;
   DbgLv( 0 ) << "wrMo:  is_glob glob_sols" << is_global_fit << glob_sols << "f_men f_bot f_mbo" << fit_meni << fit_bott
              << fit_menbot << "m.glob" << model.global;

   model.meniscus    = meniscus_value;
   model.bottom      = fit_bott ? bottom_value : 0.0;
   model.variance    = sim.variance;

   // demo1_veloc. 1A999. e201101171200_a201101171400_2DSA us3-0000003           .model
   // demo1_veloc. 1A999. e201101171200_a201101171400_2DSA us3-0000003           .ri_noise
   // demo1.veloc. 1A999. e201101171200_a201101171400_2DSA_us3-0000003_i01-m62345.ri_noise
   // demo1_veloc. 1A999. e201101171200_a201101171400_2DSA_us3-0000003_mc001     .model
   // runID.tripleID.analysisID.recordType
   //    analysisID = editID_analysisDate_analysisType_requestID_iterID (underscores)
   //       editID:     
   //       requestID: from lims or 'local' 
   //       analysisType : 2DSA GA others
   //       iterID:       'i01-m62345' for meniscus, mc001 for monte carlo, i01 default 
   //      
   //       recordType: ri_noise, ti_noise, model

   const QString tripleID = edata->cell + edata->channel + edata->wavelength;
   const QString dates    = "e" + edata->editID + "_a" + analysisDate;
   DbgLv( 1 ) << "wrMo: tripleID" << tripleID << "dates" << dates;
   QString iterID;

   if ( mc_iterations > 1 )
      iterID = QString::asprintf( "mc%04d", mc_iter );
   else if ( fit_menbot )
      iterID = QString::asprintf( "i%02d-m%05db%05d", 
                                  menibott_ndx + 1,
                                  (int)( meniscus_value * 10000 ),
                                  (int)( bottom_value * 10000 ) );
   else if (  fit_meni )
      iterID = QString::asprintf( "i%02d-m%05d", 
                                  meniscus_run + 1,
                                  (int)( meniscus_value * 10000 ) );
   else if (  fit_bott )
      iterID = QString::asprintf( "i%02d-b%05d", 
                                  bottom_run + 1,
                                  (int)( bottom_value * 10000 ) );
   else
      iterID = "i01";

   const QString mdlid     = tripleID + "." + iterID;
   QString id        = model.typeText( subtype );
   if ( analysis_type.contains( "CG" ) )
      id                = id.replace( "2DSA", "2DSA-CG" );
   if ( max_iterations > 1  &&  mc_iterations == 1 )
      id               += "-IT";
   const QString analyID = dates + "_" + id + "_" + requestID + "_" + iterID;
   const int     stype   = data_sets[current_dataset]->solute_type;
   const double  vbar20  = data_sets[current_dataset]->vbar20;

   model.description = runID + "." + tripleID + "." + analyID + ".model";
   DbgLv( 0 ) << "wrMo: model descr" << model.description;

   // Save as class variable for later reference
   modelGUID         = model.modelGUID;

   if ( type == US_Model::PCSA )
   {  // For PCSA, construct the model from zsolutes
      for ( int ii = 0; ii < sim.zsolutes.size(); ii++ )
      {
         US_ZSolute zsolute = sim.zsolutes[ ii ];

         US_Model::SimulationComponent component;
         US_ZSolute::set_mcomp_values( component, zsolute, stype, true );
         component.name     = QString::asprintf( "SC%04d", ii + 1 );

         US_Model::calc_coefficients( component );
         model.components << component;
      }
   }

   else if ( type != US_Model::DMGA )
   {  // For other non-DMGA, construct the model from solutes
      for ( int ii = 0; ii < sim.solutes.size(); ii++ )
      {
         const US_Solute* solute = &sim.solutes[ ii ];

         US_Model::SimulationComponent component;
         component.s       = solute->s;
         component.f_f0    = solute->k;
         component.name    = QString::asprintf( "SC%04d", ii + 1 );
         // component.vbar20  = (attr_z == ATTR_V) ? vbar20 : solute->v;
         if ( stype == 0) {
            component.vbar20  = vbar20;
         } else {
            component.vbar20  = solute->v;
         }
         component.signal_concentration = solute->c;

         US_Model::calc_coefficients( component );
         model.components << component;
      }
   }
   DbgLv( 1 ) << "wrMo: stype" << stype << QString::asprintf( "0%o", stype ) << "attr_z vbar20 mco0.v" << attr_z << vbar20
              << model.components[0].vbar20;

   const QString fext      = model.monteCarlo ? ".mdl.tmp" : ".model.xml";
   const QString fileid    = "." + id + "." + mdlid + fext;
   QString fn        = runID + fileid;
   const int     lenfn     = fn.length();

   if ( lenfn > 96 )
   { // Insure a model file name less than 100 characters in length (tar limit)
      const int lenri   = runID.length() + 96 - lenfn;
      fn                = runID.left( lenri ) + fileid;
   }

   // Output the model to a file
   model.write( fn );

   // Save the model in case needed for noise
   data_sets[ current_dataset ]->model = model;

   // Add the file name of the model file to the output list
   QFile fileo( "analysis_files.txt" );

   if ( ! fileo.open( QIODevice::WriteOnly | QIODevice::Text
                                           | QIODevice::Append ) )
   {
      abort( "Could not open 'analysis_files.txt' for writing" );
      return;
   }

   QTextStream tsout( &fileo );

   const QString meniscus = QString::number( meniscus_value, 'e', 4 );
   const QString variance = QString::number( sim.variance, 'e', 4 );

   int run     = 1;

   if ( menibott_ndx > 0 ) 
       run        = menibott_ndx + 1;
   else if ( mc_iterations > 0 )
       run        = mc_iter;

   const QString runstring = "Run: " + QString::number( run ) + " " + tripleID;

   tsout << fn << ";meniscus_value=" << meniscus_value
               << ";MC_iteration="   << mc_iter
               << ";variance="       << sim.variance
               << ";run="            << runstring
               << ";bottom_value="   << bottom_value
               << "\n";
   fileo.close();
}

// Write noise output at the end of an iteration
void US_MPI_Analysis::write_noise( US_Noise::NoiseType      type, 
                                   const QVector< double >& noise_data )
{
   US_DataIO::EditedData* data = &data_sets[ current_dataset ]->run_data;

   QString  type_name;
   US_Noise noise;

   if ( type == US_Noise::TI ) 
   {
      type_name         = "ti";
      const int radii   = data->pointCount();
      noise.minradius   = data->radius( 0 );
      noise.maxradius   = data->radius( radii - 1 );
   }
   else
   {
      type_name = "ri";
   }

   // demo1_veloc.1A999.e201101171200_a201101171400_2DSA us3-0000003
   //    _i01
   //    _mc001
   //    _i01-m62345.ri_noise
   //                        .model
   //                        .ri_noise
   // runID.tripleID.analysID.recordType
   //    analysID = editID_analysisDate_analysisType_requestID_iterID
   //       editID:     
   //       requestID: from lims or 'local' 
   //       analysisType : 2DSA GA others
   //       iterID:       'i01-m62345' for meniscus,
   //                     'mc001' for monte carlo, 'i01' default 
   //      
   //       recordType: ri_noise, ti_noise, model

   const QString tripleID   = data->cell + data->channel + data->wavelength;
   const QString dates      = "e" + data->editID + "_a" + analysisDate;
   QString anType     = "_" + data_sets[ current_dataset ]->model.typeText()
                        + "_";
   if ( analysis_type.contains( "CG" ) )
      anType             = anType.replace( "2DSA", "2DSA-CG" );

   QString iterID;

   if ( mc_iterations > 1 )           // MonteCarlo iteration
      iterID = QString::asprintf( "mc%04d", mc_iteration + 1 );

   else if ( fit_menbot )             // Meniscus+Bottom fit
      iterID = QString::asprintf( "i%02d-m%05db%05d", 
                                  menibott_ndx + 1,
                                  (int)( meniscus_value * 10000 ),
                                  (int)( bottom_value * 10000 ) );
   else if (  fit_meni )              // Meniscus fit
      iterID = QString::asprintf( "i%02d-m%05d", 
                                  meniscus_run + 1,
                                  (int)( meniscus_value * 10000 ) );
   else if (  fit_bott )              // Bottom fit
      iterID = QString::asprintf( "i%02d-b%05d", 
                                  bottom_run + 1,
                                  (int)( bottom_value * 10000 ) );

   else                               // Non-iterative single
      iterID = "i01";

   const QString analysID = dates + anType + requestID + "_" + iterID;

   noise.description = data->runID + "." + tripleID + "." + analysID
      + "." + type_name + "_noise";

   noise.type        = type;
   noise.noiseGUID   = US_Util::new_guid();
   noise.modelGUID   = modelGUID;
   noise.values      = noise_data;
   noise.count       = noise_data.size();

   // Add in input noise for associated noise type
   // We are not checking for errors here, because that was checked when
   // the input noise was applied.

   US_Noise         input_noise;
   QList< QString > noise_filenames = data_sets[ current_dataset ]->noise_files;

   for ( int j = 0; j < noise_filenames.size(); j++ )
   {
      const QString fn = "../" + noise_filenames[j];
      input_noise.load( fn );
      if ( input_noise.type == type ) noise.sum_noise( input_noise );
   }

   const QString fn = type_name + ".noise." + noise.noiseGUID + ".xml";
   noise.write( fn );

   // Add the file name of the noise file to the output list
   QFile f( "analysis_files.txt" );
   if ( ! f.open( QIODevice::WriteOnly | QIODevice::Text | QIODevice::Append ) )
   {
      abort( "Could not open 'analysis_files.txt' for writing", -1 );
      return;
   }

   QTextStream out( &f );
   out << fn << "\n";
   f.close();
}

// Find the next available worker that is ready for processing
int US_MPI_Analysis::ready_worker( )
{
   // Find next ready worker by searching status array
   int worker = worker_status.indexOf( READY, worknext );
   const int w1     = worker;
   const int w1n    = worknext;
   worker     = ( worker > 0 ) ? worker :
                worker_status.indexOf( READY, 1 );

   // Set index to start with on next search
   worknext   = ( worker > 0 ) ? ( worker + 1 ) : 1;
   worknext   = ( worknext > my_workers ) ? 1 : worknext;
   DbgLv( 1 ) << "ready_worker  w1 w1n worker worknext" << w1 << w1n << worker << worknext;
   if ( w1 < 0 )
   {
      DbgLv( 1 ) << "ready_worker  worker_status" << worker_status;
   }

   return worker;
}

// Update the output TAR file after composite job output has been produced
void US_MPI_Analysis::update_outputs( bool is_final )
{
   // Get a list of output files, minus any TAR file
   QDir odir( "." );
   QStringList files = odir.entryList( QStringList( "*" ), QDir::Files );
   DbgLv( 0 ) << my_rank << ": UpdOut : final" << is_final << "files size" << files.size();

   if ( files.size() == 1  &&  files[ 0 ] == "analysis-results.tar" )
   {  // If the tar file exists alone, do nothing here
      DbgLv( 0 ) << my_rank << ": A single output file, the archive, already exists!!!";
      return;
   }

   // Otherwise, remove the tar file from the list of output files
   files.removeOne( "analysis-results.tar" );

   // Sort file list
   files.sort();

   QString mc_error; // A composite model which belongs to no data set

   // For Monte Carlo, replace component temporary model files with
   //  concatenated model files
   if ( mc_iterations > 1 )
   {
      // Get a list of model files currently present
      QStringList mfilt;
      mfilt << "*.mdl.tmp" << "*.model.xml";
      QStringList mfiles = odir.entryList( mfilt, QDir::Files );
      QStringList mtrips;
      mfiles.sort();
      DbgLv( 0 ) << my_rank << ": MC : mfiles count" << mfiles.count();

      // Scan for unique triples
      for ( int ii = 0; ii < mfiles.size(); ii++ )
      {
         const QString mftrip = QString( mfiles[ii] ).section( ".", 0, -4 );
         if ( ! mtrips.contains( mftrip ) )
            mtrips << mftrip;
      }

      const int kmt = mtrips.count();
      DbgLv( 0 ) << my_rank << ": MC : mtrips count" << kmt;
      DbgLv( 0 ) << my_rank << ": MC : mtrips[0]" << mtrips[0];
      if ( kmt > 1 )
      {
         DbgLv( 0 ) << my_rank << ": MC : mtrips[n]" << mtrips[kmt - 1];
      }
      // Get a list of files in the text file
      QStringList tfiles;
      QFile filet( "analysis_files.txt" );
      if ( filet.open( QIODevice::ReadOnly | QIODevice::Text ) )
      {
         QTextStream tstxt( &filet );
         while ( ! tstxt.atEnd() )
         {
            const QString line  = tstxt.readLine();
            const QString fname = line.section( ";", 0, 0 );
            tfiles << fname;
         }
         filet.close();
      }
      DbgLv( 0 ) << my_rank << ": MC : tfiles count" << tfiles.count();

      // Open text file for appending composite file names
      QFile fileo( "analysis_files.txt" );
      if ( ! fileo.open( QIODevice::WriteOnly | QIODevice::Text
                                              | QIODevice::Append ) )
      {
         abort( "Could not open 'analysis_files.txt' for writing" );
         return;
      }
      QTextStream tsout( &fileo );

      // For each triple, build or update a composite model file
      for ( int ii = 0; ii < mtrips.size(); ii++ )
      {
         // Build a list of model files relating to this triple
         const QString mftrip   = mtrips[ii];
         const QString tripleID = QString( mftrip ).section( ".", -1, -1 );
         QStringList   mtfilt;
         mtfilt << mftrip + ".mc0*";
         QStringList mtfiles = odir.entryList( mtfilt, QDir::Files );
         DbgLv( 0 ) << my_rank << ": MC : ii" << ii << "mftrip" << mftrip << "mtf count" << mtfiles.count();

         // Skip composite build if not yet enough triple mc iteration models
         if ( mtfiles.count() < mc_iterations )  continue;

         // Build a composite model file and get its name
         const QString cmfname = US_Model::composite_mc_file( mtfiles, true );
         DbgLv( 0 ) << my_rank << ":  ii" << ii << "cmfname" << cmfname;

         if ( cmfname.isEmpty() )  continue;

         // Remove iteration (non-composite) files from the list
         for ( int jj = 0; jj < mtfiles.size(); jj++ )
         {
            if ( mtfiles[ jj ] != cmfname )
            {
               files.removeOne( mtfiles[ jj ] );
               DbgLv( 0 ) << my_rank << ": ii,jj" << ii << jj << "REMOVED from list:" << mtfiles[jj];
            }
         }

         // Add the composite file name to the list if need be
         if ( ! files.contains( cmfname ) )
         {
            files << cmfname;
            DbgLv( 0 ) << my_rank << ":     files.size" << files.size() << "after cmfname add";
         }

         // Add composite name to text file if need be
         const int f_iters = QString( cmfname ).section( ".", -3, -3 ).mid( 3 ).toInt();
         if ( ! tfiles.contains( cmfname )  &&
              ( is_final  ||  f_iters == mc_iterations ) )
         {
            US_Model model2;
            DbgLv( 0 ) << my_rank << ":      model2.load(" << cmfname << ")";
            model2.load( cmfname );
            DbgLv( 0 ) << my_rank << ":       model2.description" << model2.description;
            const QString runstring = "Run: " + QString::number( ii + 1 ) + " " + tripleID;
            const int     ds_index  = dataset_index_for_mc_model( model2, mftrip, tripleID );
            if ( ds_index < 0 )
            {
               mc_error = QString( "Could not find the dataset of the composite Monte Carlo model %1" ).arg( cmfname );
               continue;
            }
            model2.variance = rmsd_combined_mc_models( model2, ds_index );
            tsout << cmfname 
                  << ";meniscus_value=" << model2.meniscus
                  << ";MC_iteration="   << mc_iterations
                  << ";variance="       << model2.variance
                  << ";run="            << runstring << "\n";

            tfiles << cmfname;

            if ( analysis_type.contains( "PCSA" ) )
            {
               const int mrx          = mrecs[2].taskx == mrecs[0].taskx ? 2 : 1;
               mrecs[ mrx ].modelGUID = model2.modelGUID;
            }
         }
      }

      fileo.close();
   }

   // Create the archive file containing all outputs
   US_Archive archive;
   QString filename = "analysis-results.tar";
   const bool ok       = archive.compress( files, filename );
   if ( !ok ) {
      const QString error = archive.getError();
      abort( "Could not compress files\n " + error + "\n" + filename );
   }

   for ( int jf = 0; jf < files.size(); jf++ )
   {
      DbgLv( 0 ) << my_rank << "   tar file" << jf << ":" << files[jf];
   }

   // If this is the final call, remove all but the archive file
   if ( is_final )
   {  // Remove the files we just put into the tar archive
      DbgLv( 0 ) << my_rank << ": All output files except the archive are now removed.";
      QString file;
      foreach( file, files ) odir.remove( file );
   }

   // Reported after the archive is written, so that it keeps the outputs
   if ( !mc_error.isEmpty() )
   {
      abort( mc_error );
   }
}

// The data set of a composite Monte Carlo model, found by its edit, its
//  description or its triple; -1 if none or more than one matches
int US_MPI_Analysis::dataset_index_for_mc_model( const US_Model& model, const QString& mftrip, const QString& tripleID ) const
{
   if ( model.global == US_Model::SUPERGLOBAL )
   {
      return data_sets.isEmpty() ? -1 : 0;
   }

   const auto triple_of    = []( const US_DataIO::EditedData& ed ) { return ed.cell + ed.channel + ed.wavelength; };
   const auto unique_match = [this]( const auto& matches )
   {
      int found = -1;
      for ( int ee = 0; ee < data_sets.size(); ee++ )
      {
         if ( matches( data_sets[ee]->run_data ) )
         {
            if ( found >= 0 )
            {
               return -1;
            }
            found = ee;
         }
      }
      return found;
   };

   int index = -1;
   if ( !model.editGUID.isEmpty() && model.editGUID != QLatin1String( "00000000-0000-0000-0000-000000000000" ) )
   {
      index = unique_match( [&model]( const US_DataIO::EditedData& ed ) { return ed.editGUID == model.editGUID; } );
   }
   if ( index < 0 )
   {
      index = unique_match( [&]( const US_DataIO::EditedData& ed )
                            { return model.description.startsWith( ed.runID + "." + triple_of( ed ) + "." ); } );
   }
   if ( index < 0 )
   {
      index = unique_match( [&]( const US_DataIO::EditedData& ed ) { return triple_of( ed ) == tripleID; } );
   }
   if ( index < 0 )
   { // Several runs with this triple:  the file name starts with the run ID
      index = unique_match( [&]( const US_DataIO::EditedData& ed )
                            { return triple_of( ed ) == tripleID && mftrip.startsWith( ed.runID + "." ); } );
   }
   return index;
}

double US_MPI_Analysis::rmsd_combined_mc_models( US_Model& model, int ds_index )
{
   if ( ds_index < 0 || ds_index >= data_sets.size() )
   {
      abort( QString( "No dataset %1 for a combined Monte Carlo model" ).arg( ds_index + 1 ) );
   }

   DATASET*     dset          = data_sets[ds_index];
   const double avtemp        = dset->temperature;
   const bool   use_astfvm    = ( dset->simparams.meshType == US_SimulationParameters::ASTFVM );
   const bool   use_cosed_20w = use_astfvm && !dset->solution_rec.buffer.cosed_component.isEmpty();

   US_Model     sim_model = model; // The caller's model stays in standard space

   for ( int ii = 0; ii < sim_model.components.size(); ii++ )
   {
      US_Model::SimulationComponent* component = &sim_model.components[ii];

      if ( !use_cosed_20w )
      {
         US_Math2::SolutionData sd;
         sd.viscosity = dset->viscosity;
         sd.density   = dset->density;
         sd.manual    = dset->manual;
         sd.vbar20    = component->vbar20;
         sd.vbar      = US_Math2::adjust_vbar20( sd.vbar20, avtemp );
         US_Math2::data_correction( avtemp, sd );
         const double scorr = sd.s20w_correction;
         const double dcorr = sd.D20w_correction;
         component->s /= scorr;
         component->D /= dcorr;
      }
      if ( component->extinction > 0.0 )
         component->molar_concentration = component->signal_concentration / component->extinction;
   }

   SIMPARAMS simparms = dset->simparams;
   US_DataIO::RawData    sdata;
   US_DataIO::EditedData edata = dset->run_data;
   US_AstfemMath::initSimData( sdata, edata, 0.0 );
   if ( use_astfvm )
   {
      US_LammAstfvm lamm_astfvm( sim_model, simparms );
      lamm_astfvm.set_buffer( dset->solution_rec.buffer, bfg_for( ds_index ), cosed_data_for( ds_index ) );
      if ( lamm_astfvm.calculate( sdata ) != 0 )
      {
         abort( "Could not simulate the combined Monte Carlo model" );
      }
   }
   else
   {
      US_Astfem_RSA astfem_rsa( sim_model, simparms );
      astfem_rsa.calculate( sdata );
   }

   const QVector<double> ti_noise = simulation_values.ti_noise;
   const QVector<double> ri_noise = simulation_values.ri_noise;
   const int             nscans   = edata.scanCount();
   const int             npoints  = edata.pointCount();
   double variance = 0.0;
   const bool            fit_ti   = ( ti_noise.size() == npoints );
   const bool            fit_ri   = ( ri_noise.size() == nscans );
   int    kpts     = 0;
   DbgLv( 1 ) << "Combined MC Model: nscans:" << nscans << "npoints:" << npoints << "fit_ti:" << fit_ti << "fit_ri:" << fit_ri
              << "size ti_noise:" << ti_noise.size() << "size ri_noise:" << ri_noise.size();
   for ( int ii = 0; ii < nscans; ii++ )
   {
      const double rin = fit_ri ? ri_noise.at( ii ) : 0.0;
      for ( int jj = 0; jj < npoints; jj++ )
      { // Calculate the residuals and the RMSD
         const double tin  = fit_ti ? ti_noise.at( jj ) : 0.0;
         const double diff = edata.value( ii, jj ) - sdata.value( ii, jj ) - rin - tin;
         variance += sq( diff );
         kpts++;
      }
   }

   if ( kpts > 0 )
   {
      variance /= static_cast<double>( kpts );
   }
   return variance;
}

// Average of the datasets' total concentrations
double US_MPI_Analysis::average_concentration() const
{
   double total = 0.0;

   for ( int ee = 0; ee < data_sets.size(); ee++ )
   {
      total += concentrations[ee];
   }

   return total / (double) data_sets.size();
}

// Multiply a model's component concentrations by a factor
void US_MPI_Analysis::scale_concentrations( US_Model& model, double factor )
{
   for ( int cc = 0; cc < model.components.size(); cc++ )
   {
      model.components[cc].signal_concentration *= factor;
      model.components[cc].molar_concentration *= factor;
   }
}

// Return the model type flag for a given analysis type string
US_Model::AnalysisType US_MPI_Analysis::model_type( const QString& a_type )
{
   US_Model::AnalysisType
      m_type      = US_Model::TWODSA;
   if (      a_type.startsWith( "GA" ) )
      m_type      = US_Model::GA;
   else if ( a_type.startsWith( "DMGA" ) )
      m_type      = US_Model::DMGA;
   else if ( a_type.startsWith( "PCSA" ) )
      m_type      = US_Model::PCSA;

   return m_type;
}

// Write superglobal model output at the end of an iteration
void US_MPI_Analysis::write_superg( const SIMULATION&      sim, 
                                    US_Model::AnalysisType type )
{
   const QString uaGUID( "00000000-0000-0000-0000-000000000000" );
   US_DataIO::EditedData* edata = &data_sets[ 0 ]->run_data;

   // Fill in and write out the model file
   US_Model model;
   const int              subtype = ( type == US_Model::PCSA ) ? mrecs[0].ctype : 0;

   DbgLv( 1 ) << "wrMo: type" << type << "(DMGA=" << US_Model::DMGA << ") (PCSA=" << US_Model::PCSA << ") subtype=" << subtype;
   if ( type == US_Model::DMGA )
   {  // For discrete GA, get the already constructed model
      model             = data_sets[ 0 ]->model;
      DbgLv( 1 ) << "wrMo:  model comps" << model.components.size();
   }

   // 2DSA and single masters count Monte Carlo iterations from 0, the
   //  parallel GA and DMGA group masters from 1
   const bool mc_from_0 = ( mgroup_count < 2 || is_composite_job || analysis_type.startsWith( "2DSA" ) );
   const int  mc_iter   = mc_from_0 ? ( mc_iteration + 1 ) : mc_iteration;
   model.monteCarlo  = mc_iterations > 1;
   model.wavelength  = edata->wavelength.toDouble();
   model.modelGUID   = ( ! model.monteCarlo  ||  mc_iter == 1 )
                       ? US_Util::new_guid() : modelGUID;
   DbgLv( 1 ) << "wrMo:  mc mciter mGUID" << model.monteCarlo << mc_iter << model.modelGUID;
   model.editGUID    = uaGUID;
   model.requestGUID = requestGUID;
   model.dataDescrip = edata->description;
   model.analysis    = type;
   model.global      = US_Model::SUPERGLOBAL;
   const QString runID = edata->runID;

   model.meniscus    = meniscus_value;
   model.variance    = sim.variance;

   const QString tripleID = edata->cell + edata->channel + edata->wavelength;
   const QString dates    = "e" + edata->editID + "_a" + analysisDate;
   DbgLv( 1 ) << "wrMo: tripleID" << tripleID << "dates" << dates;
   QString iterID;

   if ( mc_iterations > 1 )
      iterID = QString::asprintf( "mc%04d", mc_iter );
   else if ( fit_menbot )
      iterID = QString::asprintf( "i%02d-m%05db%05d", 
                                  menibott_ndx + 1,
                                  (int)( meniscus_value * 10000 ),
                                  (int)( bottom_value * 10000 ) );
   else if (  fit_meni )
      iterID = QString::asprintf( "i%02d-m%05d", 
                                  meniscus_run + 1,
                                  (int)( meniscus_value * 10000 ) );
   else if (  fit_bott )
      iterID = QString::asprintf( "i%02d-b%05d", 
                                  bottom_run + 1,
                                  (int)( bottom_value * 10000 ) );
   else
      iterID = "i01";

   const QString mdlid     = tripleID + "." + iterID;
   QString id        = model.typeText( subtype );
   if ( analysis_type.contains( "CG" ) )
      id                = id.replace( "2DSA", "2DSA-CG" );
   if ( max_iterations > 1  &&  mc_iterations == 1 )
      id               += "-IT";
   const QString analyID = dates + "_" + id + "_" + requestID + "_" + iterID;
   const int     stype   = data_sets[current_dataset]->solute_type;
   const double  vbar20  = data_sets[current_dataset]->vbar20;

   model.description = runID + "." + tripleID + "." + analyID + ".model";
   DbgLv( 1 ) << "wrMo: model descr" << model.description;

   // Save as class variable for later reference
   modelGUID         = model.modelGUID;

   if ( type == US_Model::PCSA )
   {  // For PCSA, construct the model from zsolutes
      for ( int ii = 0; ii < sim.zsolutes.size(); ii++ )
      {
         US_ZSolute zsolute = sim.zsolutes[ ii ];

         US_Model::SimulationComponent component;
         US_ZSolute::set_mcomp_values( component, zsolute, stype, true );
         component.name     = QString::asprintf( "SC%04d", ii + 1 );

         US_Model::calc_coefficients( component );
         model.components << component;
      }
   }

   else if ( type != US_Model::DMGA )
   {  // For other non-DMGA, construct the model from solutes
      for ( int ii = 0; ii < sim.solutes.size(); ii++ )
      {
         const US_Solute* solute = &sim.solutes[ ii ];

         US_Model::SimulationComponent component;
         component.s       = solute->s;
         component.f_f0    = solute->k;
         component.name    = QString::asprintf( "SC%04d", ii + 1 );
         component.vbar20  = (attr_z == ATTR_V) ? vbar20 : solute->v;
         component.signal_concentration = solute->c;

         US_Model::calc_coefficients( component );
         model.components << component;
      }
   }
   DbgLv( 1 ) << "wrMo: stype" << stype << QString::asprintf( "0%o", stype ) << "attr_z vbar20 mco0.v" << attr_z << vbar20
              << model.components[0].vbar20;

   const QString fext      = model.monteCarlo ? ".mdl.tmp" : ".model.xml";
   const QString fileid    = "." + id + "." + mdlid + fext;
   QString fn        = runID + fileid;
   const int     lenfn     = fn.length();

   if ( lenfn > 96 )
   { // Insure a model file name less than 100 characters in length (tar limit)
      const int lenri   = runID.length() + 96 - lenfn;
      fn                = runID.left( lenri ) + fileid;
   }

   // Output the model to a file
   model.write( fn );

   // Add the file name of the model file to the output list
   QFile fileo( "analysis_files.txt" );

   if ( ! fileo.open( QIODevice::WriteOnly | QIODevice::Text
                                           | QIODevice::Append ) )
   {
      abort( "Could not open 'analysis_files.txt' for writing" );
      return;
   }

   QTextStream tsout( &fileo );

   const QString meniscus = QString::number( meniscus_value, 'e', 4 );
   const QString variance = QString::number( sim.variance, 'e', 4 );

   int run     = 1;

   if ( menibott_ndx > 0 ) 
       run        = menibott_ndx + 1;
   else if ( mc_iterations > 0 )
       run        = mc_iter;

   const QString runstring = "Run: " + QString::number( run ) + " " + tripleID;

   tsout << fn << ";meniscus_value=" << meniscus_value
               << ";MC_iteration="   << mc_iter
               << ";variance="       << sim.variance
               << ";run="            << runstring
               << ";bottom_value="   << bottom_value
               << "\n";
   fileo.close();
}

