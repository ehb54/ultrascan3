//! \file us_2dsa.cpp

#include "us_db_provider.h"
#include <QApplication>
#include <QTimer>
#include <QtSvg>
#include <cmath>

#include "us_2dsa.h"
#include "us_analysis_control_2d.h"
#include "us_analyte_gui.h"
#include "us_constants.h"
#include "us_data_loader.h"
#include "us_db2.h"
#include "us_gui_settings.h"
#include "us_gui_util.h"
#include "us_investigator.h"
#include "us_lamm_astfvm.h"
#include "us_license.h"
#include "us_license_t.h"
#include "us_loadable_noise.h"
#include "us_matrix.h"
#include "us_noise_loader.h"
#include "us_plot_control_2d.h"
#include "us_resids_bitmap.h"
#include "us_settings.h"
#include "us_show_norm.h"
#include "us_util.h"

// ALEXEY: main() moved out to us_2dsa_main.cpp, mirroring
// us_mwl_species_fit.cpp/us_mwl_species_fit_main.cpp's split -- US_2dsa
// is now also constructed headlessly (see the protocol_details-taking
// auto constructor below), so it needs to be linkable as a plain
// class from us_autoflow_analysis.cpp without pulling in a second
// main() and colliding with the real one.

// constructor, based on AnalysisBase
US_2dsa::US_2dsa() : US_AnalysisBase2()
{
   setWindowTitle( tr( "2-Dimensional Spectrum Analysis" ) );
   setObjectName( "US_2dsa" );
   dbg_level  = US_Settings::us_debug();
   // Insure working etc is populated with color maps
   clean_etc_dir();

   // Build local and 2dsa-specific GUI elements
   te_results = NULL;
   baserss    = 0;

   QLabel* lb_analysis = us_banner( tr( "Analysis Controls" ) );
   QLabel* lb_scan     = us_banner( tr( "Scan Control"       ) );

   QLabel* lb_status   = us_label ( tr( "Status\nInfo:" ) );
   te_status           = us_textedit();
   QLabel* lb_from     = us_label ( tr( "Scan focus from:" ) );
   QLabel* lb_to       = us_label ( tr( "to:"   ) );

   pb_exclude   = us_pushbutton( tr( "Exclude Scan Range" ) );
   pb_exclude->setEnabled( false );
   pb_fitcntl   = us_pushbutton( tr( "Fit Control"   ) );
   pb_plt3d     = us_pushbutton( tr( "3-D Plot"      ) );
   pb_pltres    = us_pushbutton( tr( "Residual Plot" ) );

   connect( pb_exclude, &QPushButton::clicked,     this, &US_2dsa::exclude );
   connect( pb_fitcntl, &QPushButton::clicked,     this, &US_2dsa::open_fitcntl );
   connect( pb_plt3d,   &QPushButton::clicked,     this, &US_2dsa::open_3dplot );
   connect( pb_pltres,  &QPushButton::clicked,     this, &US_2dsa::open_resplot );
   connect( pb_close,   &QPushButton::clicked,     this, &US_2dsa::close_all );
   connect( ct_from,    &QwtCounter::valueChanged, this, &US_2dsa::exclude_from );
   connect( ct_to,      &QwtCounter::valueChanged, this, &US_2dsa::exclude_to );

   // To modify controls layout, first make Base elements invisible
   
   QWidget* widg;
   for ( int ii = 0; ii < controlsLayout->count(); ii++ )
   {
      if ( ( widg = controlsLayout->itemAt( ii )->widget() ) != 0 )
         widg      ->setVisible( false );
   }
   ct_from         ->setVisible(true);
   ct_to           ->setVisible(true);
   pb_exclude      ->setVisible(true);
   pb_reset_exclude->setVisible(true);
   // Effectively disable boundaries to turn off cyan portion of plot2
   ct_boundaryPercent->disconnect   ();
   ct_boundaryPercent->setRange     ( 0.0, 300.0 );
   ct_boundaryPercent->setSingleStep( 1.0 );
   ct_boundaryPercent->setValue     ( 300.0 );
   ct_boundaryPercent->setEnabled   ( false );
   ct_boundaryPos    ->disconnect   ();
   ct_boundaryPos    ->setRange     ( -50.0, 300.0 );
   ct_boundaryPos    ->setSingleStep( 1.0 );
   ct_boundaryPos    ->setValue     ( -50.0 );
   ct_boundaryPos    ->setEnabled   ( false );


   // Add variance and rmsd to parameters layout
   QLabel* lb_vari     = us_label ( tr( "Variance:" ) );
   le_vari             = us_lineedit( "0.00000", 0, true );
   QLabel* lb_rmsd     = us_label ( tr( "RMSD:" ) );
   le_rmsd             = us_lineedit( "0.00000", 0, true );
   int row   = parameterLayout->rowCount();
   parameterLayout->addWidget( lb_vari,     row,   0, 1, 1 );
   parameterLayout->addWidget( le_vari,     row,   1, 1, 1 );
   parameterLayout->addWidget( lb_rmsd,     row,   2, 1, 1 );
   parameterLayout->addWidget( le_rmsd,     row++, 3, 1, 1 );

   // Reconstruct controls layout with some 2dsa-specific elements
   row       = 0;
   controlsLayout->addWidget( lb_scan,      row++, 0, 1, 3 );
   controlsLayout->addWidget( lb_from,      row,   0, 1, 1 );
   controlsLayout->addWidget( ct_from,      row++, 1, 1, 2 );
   controlsLayout->addWidget( lb_to,        row,   0, 1, 1 );
   controlsLayout->addWidget( ct_to,        row++, 1, 1, 2 );
   controlsLayout->addWidget( pb_exclude,   row,   0, 1, 1 );
   controlsLayout->addWidget( pb_reset_exclude, row++, 1, 1, 2 );
   controlsLayout->addWidget( lb_analysis,  row++, 0, 1, 3 );

   controlsLayout->addWidget( pb_fitcntl,   row,   0, 1, 1 );
   controlsLayout->addWidget( pb_plt3d,     row,   1, 1, 1 );
   controlsLayout->addWidget( pb_pltres,    row++, 2, 1, 1 );

   controlsLayout->addWidget( lb_status,    row,   0, 1, 1 );
   controlsLayout->addWidget( te_status,    row,   1, 1, 2 );
   row      += 3;

   // Set initial status text
   te_status->setAlignment( Qt::AlignCenter | Qt::AlignVCenter );
   te_status->setText( tr(
       "Solution not initiated...\n"
       "RMSD:  0.000000,\n"
       "Variance: 0.000000e-05 .\n"
       "Iterations:  0" ) );
   us_setReadOnly( te_status, true );

   connect( pb_help, &QPushButton::clicked, this, &US_2dsa::help );
   connect( pb_view, &QPushButton::clicked, this, &US_2dsa::view );
   connect( pb_save, &QPushButton::clicked, this, &US_2dsa::save );

   pb_view   ->setEnabled( false );
   pb_save   ->setEnabled( false );
   pb_fitcntl->setEnabled( false );
   pb_plt3d  ->setEnabled( false );
   pb_pltres ->setEnabled( false );
   pb_exclude->setEnabled( false );
   ct_from   ->setEnabled( false );
   ct_to     ->setEnabled( false );

   edata        = 0;
   resplotd     = 0;
   eplotcd      = 0;
   analcd       = 0;

   rbd_pos      = this->pos() + QPoint(  100, 100 );
   epd_pos      = this->pos() + QPoint(  400, 200 );
   acd_pos      = this->pos() + QPoint(  500,  50 );

   dsets.clear();
   dsets << &dset;

   us_gmp_auto_mode      = false;
   save_failed           = false;
   auto_save_failed      = false;
   auto_complete_emitted = false;
   astfvm_auto_forced    = false;
   saved_mesh_type       = US_SimulationParameters::ASTFEM;
   saved_grid_type       = US_SimulationParameters::MOVING;
}

// ALEXEY: Auto-mode constructor -- runs a headless 2DSA-IT fit+save for a
// single Approved VEL-MWL channel. Built identically to the interactive
// constructor above (same widgets/layout -- kept even though most of it
// is never seen, exactly as US_MwlSpeciesFit's auto constructor keeps its
// own widget setup, since AnalysisBase2/this class assume those controls
// exist) and then, instead of returning idle, drives load() -> run_2dsa_
// auto() synchronously, emitting twodsa_complete_s() when done. See
// us_2dsa.h's declaration for the expected protocol_details_p contents.
US_2dsa::US_2dsa( QMap<QString, QString>& protocol_details_p ) : US_2dsa()
{
   us_gmp_auto_mode       = true;
   auto_triple_idx        = 0;
   auto_last_tripleID     = "";
   auto_complete_emitted  = false;
   this->protocol_details = protocol_details_p;
   chann_to_process_2dsa  = protocol_details["chan_to_analyse"];

   setWindowTitle( tr( "2-Dimensional Spectrum Analysis (VEL-MWL, channel %1)" ).arg( chann_to_process_2dsa ) );

   qDebug() << "[US_2dsa] auto constructor: channel" << chann_to_process_2dsa << "this" << (void*) this;

   // Load THIS channel's deconvolved edited data (see load()'s
   // us_gmp_auto_mode branch below -- mirrors US_MwlSpeciesFit::load()).
   load();

   if ( !dataLoaded )
   {
      qDebug() << "[US_2dsa] auto constructor: load() failed for channel" << chann_to_process_2dsa;
      auto_complete_emitted = true;
      bool success          = false;
      emit twodsa_complete_s( chann_to_process_2dsa, success, 0 );
      return;
   }

   // Run the fit and (on completion, via analysis_done( 2 )) save it --
   // see run_2dsa_auto()'s header comment for the one outstanding
   // dependency (US_AnalysisControl2D::fit_auto()).
   run_2dsa_auto();
}

// slot to handle the completion of a 2-D spectrum analysis stage
void US_2dsa::analysis_done( int updflag )
{
   if ( updflag == (-1) )
   {  // fit has been aborted or reset for new fit
      clear_results();

      qApp->processEvents();
      return;
   }

   if ( updflag == (-2) )
   {  // update model,noise lists and RMSD
      models << model;

      if ( ti_noise.count > 0 )
         ti_noises << ti_noise;

      if ( ri_noise.count > 0 )
         ri_noises << ri_noise;

      QString mdesc = model.description;
      QString avari = mdesc.mid( mdesc.indexOf( "VARI=" ) + 5 );
      double  vari  = avari.section( " ", 0, 0 ).toDouble();
      double  rmsd  = sqrt( vari );
      le_vari->setText( QString::number( vari ) );
      le_rmsd->setText( QString::number( rmsd ) );
DbgLv(0) << "Analysis Done VARI" << vari << "model,noise counts"
 << models.count() << (ti_noises.count()+ri_noises.count())
 << "menisc bott"
 << mdesc.mid( mdesc.indexOf( "MENISCUS=" ) + 9 ).section( " ", 0, 0 )
 << mdesc.mid( mdesc.indexOf( "BOTTOM=" ) + 7 ).section( " ", 0, 0 );

      qApp->processEvents();
      return;
   }

   if ( updflag == ( -3 ) )
   { // headless auto-mode fit failed (stage 6); defer completion so callers connecting
      // after synchronous constructor failures still receive it
      if ( us_gmp_auto_mode && !auto_complete_emitted )
      {
         auto_save_failed      = true;
         auto_complete_emitted = true;
         const int completed   = auto_triple_idx;
         QTimer::singleShot( 0, this, [this, completed]() { emit twodsa_complete_s( chann_to_process_2dsa, false, completed ); } );
      }
      return;
   }

   // if here, an analysis is all done

   bool plotdata     = ( updflag == 1 );
   bool savedata     = ( updflag == 2 );

DbgLv(1) << "Analysis Done" << updflag;
DbgLv(1) << "  model components size" << model.components.size();
DbgLv(1) << "  edat0 sdat0 rdat0 tnoi0"
 << edata->value(0,0) << sdata.value(0,0) << rdata.value(0,0)
 << ((ti_noise.count>0)?ti_noise.values[0]:0.0);

   pb_plt3d ->setEnabled( true );
   pb_pltres->setEnabled( true );
   pb_view  ->setEnabled( true );
   pb_save  ->setEnabled( true );

   // Plot data in main window
   data_plot();

   if ( plotdata )
   {  // Plot 3D and Residuals
      open_3dplot();
      open_resplot();
   }

   else if ( savedata )
   {  // Save the data and reports
      if ( us_gmp_auto_mode )
      {
         emit twodsa_progress_s( "save", auto_triple_idx, dataList.size(), 0, 1 );
      }

      save_failed = false;
      save();

      if ( us_gmp_auto_mode )
      {
         if ( !save_failed )
         { // Record only a model that is in the DB
            record_2dsa_model_in_velmwl();
         }
         emit twodsa_progress_s( "save", auto_triple_idx, dataList.size(), 1, 1 );
      }

      // ALEXEY: A VEL-MWL-Approved channel can resolve to more than one
      // deconvolved species (S/1, S/2, ... -- see US_MwlSpeciesFit's
      // per-species output), each loaded as its own row of dataList/
      // lw_triples by load()'s auto branch. Only once every species for
      // THIS channel has been fit+saved is the channel actually done --
      // report back to the caller (US_Analysis_auto::twodsa_channel_
      // complete(), via start_next_2dsa_channel() in
      // us_autoflow_analysis.cpp) so it can advance to the next Approved
      // VEL-MWL channel. Mirrors US_MwlSpeciesFit's accept_velmwl_s()
      // pattern. Otherwise, stay on this same US_2dsa instance and run
      // the next species with the same (default) fit settings.
      //
      // ALEXEY: run_2dsa_auto() for the next species is deferred via
      // QTimer::singleShot(0, ...) rather than called directly here --
      // we are still on the call stack of the JUST-FINISHED species'
      // US_AnalysisControl2D::completed_process()/save() (which is what
      // called down into here), and run_2dsa_auto() retires that same
      // analcd/processor pair (analcd->close(), a fresh
      // US_AnalysisControl2D + US_2dsaProcess) to start the next one.
      // Doing that inline, still nested inside the old object's own
      // in-progress member-function call, risks exactly the kind of
      // stale-state/duplicate-completion overlap that produced doubled,
      // mis-labeled saves here (same class of issue as the reentrant
      // channel-to-channel advance at the US_Analysis_auto level -- see
      // twodsa_channel_complete()). Posting it instead lets this call
      // stack (and the old analcd's) fully unwind and return to the Qt
      // event loop first, so the next species starts clean.
      if ( us_gmp_auto_mode )
      {
         ++auto_triple_idx;

         qDebug() << "[US_2dsa] analysis_done(2): channel" << chann_to_process_2dsa << "just-saved edata cell/channel/wvln"
                  << edata->cell << edata->channel << edata->wavelength << "auto_triple_idx now" << auto_triple_idx
                  << "dataList.size()" << dataList.size() << "this" << (void*) this;

         if ( auto_triple_idx < dataList.size() )
         {
            if ( !auto_complete_emitted )
            {
               QTimer::singleShot( 0, this, &US_2dsa::run_2dsa_auto );
            }
         }
         else if ( !auto_complete_emitted )
         {
            auto_complete_emitted = true;
            bool success          = !auto_save_failed;
            emit twodsa_complete_s( chann_to_process_2dsa, success, dataList.size() );
         }
      }
   }

   // For multiple models (e.g., Fit-Meniscus) report on best
   int nmodels     = models.count();
   bool fitMeni    = ( model.global == US_Model::MENISCUS );
   if ( nmodels > 1  &&  fitMeni )
   {
      double b_rmsd   = 1.0e+99;
      double b_meni   = 0.0;
      double b_bott   = 0.0;

      for ( int ii = 0; ii < nmodels; ii++ )
      {
         QString mdesc = models[ ii ].description;
DbgLv(2) << "FitMens Done:  ii desc" << ii << mdesc;
         double vari   = mdesc.mid( mdesc.indexOf( "VARI=" ) + 5 )
                         .section( " ", 0, 0 ).toDouble();
         double rmsd   = sqrt( vari );

         if ( rmsd < b_rmsd )
         {
            b_rmsd        = rmsd;
            b_meni        = mdesc.mid( mdesc.indexOf( "MENISCUS=" ) + 9 )
                            .section( " ", 0, 0 ).toDouble();
            b_bott        = mdesc.mid( mdesc.indexOf( "BOTTOM=" ) + 7 )
                            .section( " ", 0, 0 ).toDouble();
DbgLv(1) << "FitMens Done:    b_ rmsd,meni,bott" << b_rmsd << b_meni << b_bott
 << "  ix" << (ii+1);
         }
      }
DbgLv(1) << "FitMens Done: BEST rmsd,meniscus,bottom"
 << b_rmsd << b_meni << b_bott;

   }
}

// Disable what shows or saves results, and drop the lists of models and noises
void US_2dsa::clear_results()
{
   pb_view->setEnabled( false );
   pb_save->setEnabled( false );
   pb_plt3d->setEnabled( false );
   pb_pltres->setEnabled( false );
   models.clear();
   ti_noises.clear();
   ri_noises.clear();
}

// load the experiment data, mostly thru AnalysisBase; then disable view,save
void US_2dsa::load( void )
{
   auto_complete_emitted = false;
   if ( us_gmp_auto_mode )
   {
      // ALEXEY: Headless equivalent of US_AnalysisBase2::load(), mirroring
      // US_MwlSpeciesFit::load()'s own us_gmp_auto_mode branch: build a
      // protocol_details-driven US_DataLoader instead of the interactive
      // one, and skip dialog->exec() entirely -- US_DataLoader's
      // protocol_details-taking constructor is responsible for resolving
      // and loading exactly this channel's (chann_to_process_2dsa /
      // protocol_details["chan_to_analyse"]) deconvolved edited data
      // without prompting, the same way it resolves the run's raw data
      // for US_MwlSpeciesFit's own auto path.
      dataLoaded = false;
      dataList.clear();
      rawList.clear();
      excludedScans.clear();
      triples.clear();
      savedValues.clear();

      // Block (do NOT disconnect) the list/counter signals while loading, exactly
      // as US_AnalysisBase2::load() does. disconnect() would permanently drop the
      // base-class lw_triples -> new_triple() connection, so new_triple()/update()
      // would never run and runID, density, viscosity, vbar, solution_rec, noise
      // and scan exclusions would stay at their reset_data() defaults.
      QSignalBlocker b_lw_triples( lw_triples );
      lw_triples->clear();
      QSignalBlocker b_ct_from( ct_from );
      ct_from->setValue( 0 );
      b_ct_from.unblock();

      const bool     edlast = true;
      const int      dbdisk = ( disk_controls->db() ) ? US_Disk_DB_Controls::DB : US_Disk_DB_Controls::Disk;
      QString        description;

      emit           twodsa_progress_s( "load", -1, -1, 0, 1 );

      US_DataLoader* dialog =
         new US_DataLoader( edlast, dbdisk, rawList, dataList, triples, description, protocol_details, "none" );
      connect( dialog, &US_DataLoader::changed, this, &US_2dsa::update_disk_db );
      connect( dialog, &US_DataLoader::progress, this, &US_2dsa::set_progress );

      if ( dataList.isEmpty() )
      {
         qDebug() << "[US_2dsa] load(): auto US_DataLoader returned no data" << "for channel" << chann_to_process_2dsa;
         emit twodsa_progress_s( "load", -1, 0, 1, 1 );
         return;
      }

      emit twodsa_progress_s( "load", -1, dataList.size(), 1, 1 );

      if ( disk_controls->db() )
      {
         directory = tr( "(database)" );
      }
      else
      {
         directory = description.section( description.left( 1 ), 4, 4 );
         directory = directory.left( directory.lastIndexOf( "/" ) );
      }

      for ( int ii = 0; ii < triples.size(); ii++ )
      {
         lw_triples->addItem( triples.at( ii ) );
      }

      const int nscans = dataList[0].scanCount();

      for ( int ii = 0; ii < nscans; ii++ )
      {
         savedValues << dataList[0].scanData[ii].rvalues;
      }

      noiflags.fill( -1, dataList.size() );
      allExcls.fill( excludedScans, dataList.size() );
      rinoises.fill( US_Noise(), dataList.size() );
      tinoises.fill( US_Noise(), dataList.size() );
      b_lw_triples.unblock();
      lw_triples->setCurrentRow( 0 );   // fires new_triple( 0 ) -> update( 0 )

      qDebug() << "[US_2dsa] load(): auto -- runID" << runID << "edata runID" << dataList[0].runID
               << "editID" << dataList[0].editID << "buffLoaded" << buffLoaded << "density" << density
               << "viscosity" << viscosity << "vbar" << vbar << "manual" << manual
               << "solution" << solution_rec.solutionDesc << "invID" << inv_ID();

      dataLoaded = true;
      emit dataAreLoaded();
      qApp->processEvents();
   }
   else
   {
      US_AnalysisBase2::load(); // load edited experiment data (interactive)
   }

   if ( !dataLoaded )
   {
      return;
   }

   pb_view->setEnabled( false ); // disable view,save buttons for now
   pb_save->setEnabled( false );

   loadDB  = disk_controls->db();
   edata   = &dataList[0]; // point to first loaded data
   discard_fit();          // an open Fit Control holds the previous data
   baserss = 0;
   if ( astfvm_auto_forced )
   {
      dset.simparams.meshType = saved_mesh_type;
      dset.simparams.gridType = saved_grid_type;
      astfvm_auto_forced      = false;
   }
   speed_steps.clear();
   ti_noises.clear();
   ri_noises.clear();

   // Get speed steps from disk or DB experiment
   if ( loadDB )
   { // Fetch the speed steps for the experiment from the database
      auto        dbP = US_DBProvider::open();
      QStringList query;
      QString     expID;
      int         idExp = 0;
      query << "get_experiment_info_by_runID" << runID << QString::number( inv_ID() );
      qDebug() << "[US_2dsa] load(): speed-step query runID" << runID << "invID" << inv_ID();
      dbP->query( query );

      if ( dbP->lastErrno() == IUS_DB2::OK )
      {
         dbP->next();
         idExp = dbP->value( 1 ).toInt();
         US_SimulationParameters::speedstepsFromDB( dbP.get(), idExp, speed_steps );

         DbgLv( 1 ) << "2dsa_load: speed step count" << speed_steps.count() << "idExp" << idExp;
         if ( speed_steps.count() > 0 )
         {
            DbgLv( 1 ) << "2dsa_load:  speed step_ w2tfirst w2tlast timefirst timelast" << speed_steps[0].w2t_first
                       << speed_steps[0].w2t_last << speed_steps[0].time_first << speed_steps[0].time_last;
         }

         // Check out whether we need to read TimeState from the DB
         QString tmst_fpath = US_Settings::resultDir() + "/" + runID + "/" + runID + ".time_state.tmst";

         bool    newfile = US_TimeState::dbSyncToLF( dbP.get(), tmst_fpath, idExp );
         DbgLv( 0 ) << "2DS:LD: newfile" << newfile << "idExp" << idExp << "tmst_fpath" << tmst_fpath;
      }
   }

   else
   {  // Read run experiment file and parse out speed steps
      QString expfpath = directory + "/" + runID + "."
                       + edata->dataType + ".xml";
DbgLv(1) << "LD: expf path" << expfpath;
      QFile xfi( expfpath )
         ;
      if ( xfi.open( QIODevice::ReadOnly ) )
      {  // Read and parse "<speedstep>" lines in the XML
         QXmlStreamReader xmli( &xfi );

         while ( ! xmli.atEnd() )
         {
            xmli.readNext();

            if ( xmli.isStartElement()  &&  xmli.name() == "speedstep" )
            {
               SP_SPEEDPROFILE  sp;
               US_SimulationParameters::speedstepFromXml( xmli, sp );
               speed_steps << sp;
DbgLv(1) << "LD:  sp: rotspeed" << sp.rotorspeed << "t1" << sp.time_first;
            }
         }

         xfi.close();
      }
   }

   int nssp      = speed_steps.count();
   int nssc      = ( nssp < 1 ) ? 0 : speed_steps[ nssp - 1 ].scans;

DbgLv(1)<< "2dsa_no. of speeds " << nssp <<"no of scans "<< nssc
 <<" triple_count= "<< lw_triples->count();

   if ( nssp > 0 )
   {  
      for  ( int ii = 0; ii < nssp ; ii++)
      {
         int stm1   = speed_steps[ ii ].time_first;
         int stm2   = speed_steps[ ii ].time_last;
         for ( int ds = 0; ds  < lw_triples->count(); ds++ )
         {
            edata      = &dataList[ ds ];
            int lesc   = edata->scanCount() - 1;
            int etm1 = edata->scanData[ 0 ].seconds;
            int etm2   = edata->scanData[ lesc ].seconds;
            if ( etm1 < stm1  ||  etm2 > stm2 )
            {  // Data times beyond speed step ranges, so flag use of data ranges
DbgLv(1) << "2dsa: Data is beyond range" << "limits from scans" << etm1 << etm2 << ds;
DbgLv(1) << "2dsa: Data is beyond range" << "limits from speed_profs " << stm1 << stm2 << ds;
               //nssp = 0 ;
               //speed_steps.clear();            
               break;
            }
         }
      }   
   }

   exp_steps     = ( nssp > 0 );      // Flag use of experiment speed steps
   edata         = &dataList[ 0 ];    // Point to first loaded data
DbgLv(1) << " 2dsa: exp_steps" << exp_steps << "nssp" << nssp ;
qDebug() << "[US_2dsa][DBG] load: loadDB" << loadDB << "runID" << runID << "exp_steps" << exp_steps << "nssp" << nssp
         << "nscans" << edata->scanCount() << "r_first" << ( edata->xvalues.isEmpty() ? 0.0 : edata->xvalues.first() )
         << "r_last" << ( edata->xvalues.isEmpty() ? 0.0 : edata->xvalues.last() ) << "meniscus" << edata->meniscus
         << "bottom" << edata->bottom << "editID" << edata->editID << "dataGUID" << edata->dataGUID;
//*DEBUG*
for ( int js=0; js<edata->scanCount(); js++ )
{
DbgLv(1) << " 2dsa: js" << js << "secs" << edata->scanData[js].seconds
 << "speed" << edata->scanData[js].rpm;
}
//*DEBUG*
}

// Select a solution; an accepted change makes Fit Control and the fit results obsolete
void US_2dsa::get_solution()
{
   const US_Solution previous      = solution_rec;
   const double      old_density   = density;
   const double      old_viscosity = viscosity;
   const double      old_vbar      = vbar;
   const bool        old_manual    = manual;

   US_AnalysisBase2::get_solution();

   // A cancelled dialog, or accepting the same solution again, changes none of these
   if ( solution_rec.solutionGUID != previous.solutionGUID || solution_rec.solutionDesc != previous.solutionDesc ||
        solution_rec.buffer.GUID != previous.buffer.GUID ||
        solution_rec.buffer.compressibility != previous.buffer.compressibility ||
        solution_rec.buffer.cosed_component != previous.buffer.cosed_component || density != old_density ||
        viscosity != old_viscosity || vbar != old_vbar || manual != old_manual )
   {
      discard_fit();
   }
}

// Stop and close Fit Control and discard what was fitted with it
void US_2dsa::discard_fit()
{
   if ( analcd != nullptr )
   {
      acd_pos = analcd->pos();
      analcd->abandon();
      analcd = nullptr;
   }

   // Windows that show the discarded results
   for ( US_show_norm* norms : findChildren<US_show_norm*>() )
   {
      norms->close();
      norms->deleteLater();
   }
   if ( resplotd != nullptr )
   {
      resplotd->disconnect();
      resplotd->close();
      resplotd->deleteLater();
      resplotd = nullptr;
   }
   if ( eplotcd != nullptr )
   {
      eplotcd->disconnect();
      eplotcd->close();
      eplotcd->deleteLater();
      eplotcd = nullptr;
   }
   if ( te_results != nullptr )
   {
      te_results->close();
   }

   sdata.scanData.clear();
   rdata.scanData.clear();
   ti_noise.values.clear();
   ri_noise.values.clear();
   ti_noise.count = 0;
   ri_noise.count = 0;
   clear_results(); // not analysis_done( -1 ), which processes events

   le_vari->setText( "0.00000" );
   le_rmsd->setText( "0.00000" );
   te_status->setText( tr( "Solution not initiated..." ) );
   dataPlotClear( data_plot1 );
   data_plot1->replot();
   data_plot();
}

// plot the data
void US_2dsa::data_plot( void )
{
   // Disable base2 cyan boundary portion
   ct_boundaryPercent->setValue( 300.0 );
   ct_boundaryPos    ->setValue( -50.0 );

   US_AnalysisBase2::data_plot();      // plot experiment data

   pb_fitcntl->setEnabled( true );
   ct_from   ->setEnabled( true );
   ct_to     ->setEnabled( true );

   if ( ! dataLoaded  ||
        sdata.scanData.size() != edata->scanData.size() )
   {
DbgLv(1) << "2dsa: from data plot : data are different  edata:" << edata->scanData.size() 
 << "sdata:" << sdata.scanData.size();
      return;
   }

   // set up to plot simulation data and residuals
   int npoints = edata->pointCount();
   int nscans  = edata->scanCount();

DbgLv(1) << "edited data size " << npoints << nscans;
   int count   = ( npoints > nscans ) ? npoints : nscans;

   QVector< double > rvec( count, 0.0 );
   QVector< double > vvec( count, 0.0 );
   double* ra = rvec.data();
   double* va = vvec.data();
   QString title;
   QwtPlotCurve* cc;
   QPen pen_red(  Qt::red );
   QPen pen_cyan( Qt::cyan );
   QPen pen_plot( Qt::green );

   bool have_ri = ri_noise.count > 0;
   bool have_ti = ti_noise.count > 0;
   double rl = edata->radius( 0 );
   double vh = edata->value( 0, 0 ) * 0.05;
   rl       -= 0.05;
   vh       += ( vh - edata->value( 0, 0 ) ) * 0.05;

   // plot the simulation data in red on top of experiment data
   for ( int ii = 0; ii < nscans; ii++ )
   {
      if ( excludedScans.contains( ii ) ) continue;

      int    kk  = 0;
      double rr  = 0.0;
      double vv  = 0.0;
      double rn  = have_ri ? ri_noise.values[ ii ] : 0.0;

      for ( int jj = 0; jj < npoints; jj++ )
      {
         double tn  = have_ti ? ti_noise.values[ jj ] : 0.0;
         rr         = sdata.radius( jj );
         vv         = sdata.value( ii, jj++ ) + rn + tn;
         if ( rr > rl )
         {
            ra[ kk   ] = rr;
            va[ kk++ ] = vv;
         }
      }
      title = "SimCurve " + QString::number( ii );
      cc    = us_curve( data_plot2, title );
      cc->setPen( pen_red );
      cc->setSamples( ra, va, kk );
   }

   data_plot2->replot();           // replot combined exper,simul data

   dataPlotClear( data_plot1 );

   us_grid( data_plot1 );
   data_plot1->setAxisTitle( QwtPlot::xBottom, tr( "Radius (cm)" ) );
   data_plot1->setAxisTitle( QwtPlot::yLeft,   tr( "OD Difference" ) );
   double vari    = 0.0;
   int    kntva   = 0;

   // build vector of radius values
   for ( int jj = 0; jj < npoints; jj++ )
      ra[ jj ]  = sdata.radius( jj );

   // build and plot residual points
   for ( int ii = 0; ii < nscans; ii++ )
   {
      double rinoi = have_ri ? ri_noise.values[ ii ] : 0.0;

      for ( int jj = 0; jj < npoints; jj++ )
      {
         double tinoi = have_ti ? ti_noise.values[ jj ] : 0.0;
         va[ jj ]     = edata->value( ii, jj ) - sdata.value( ii, jj )
                        - tinoi - rinoi;
         vari        += sq( va[ jj ] );
         kntva++;
      }

      // plot dots of residuals at current scan
      title    = "resids " + QString::number( ii );
      cc       = us_curve( data_plot1, title );
      cc->setPen(   pen_plot );
      cc->setStyle( QwtPlotCurve::Dots );
      cc->setSamples(  ra, va, npoints );
   }

   data_plot1->setAxisAutoScale( QwtPlot::xBottom );
   data_plot1->setAxisAutoScale( QwtPlot::yLeft   );
   data_plot1->setTitle( tr( "Residuals" ) );

   // plot zero line through residuals plot
   double xlo = edata->radius(           0 ) - 0.05;
   double xhi = edata->radius( npoints - 1 ) + 0.05;
   ra[ 0 ]    = xlo;
   ra[ 1 ]    = xhi;
   va[ 0 ]    = 0.0;
   va[ 1 ]    = 0.0;
   cc         = us_curve( data_plot1, "zero-line" );
   cc->setPen( QPen( QBrush( Qt::red ), 2 ) );
   cc->setSamples( ra, va, 2 );

   // draw the plot
   data_plot1->setAxisScale( QwtPlot::xBottom, xlo, xhi );
   data_plot1->replot();

   // report on variance and rmsd
   vari    /= (double)( kntva );
   rmsd     = sqrt( vari );
   le_vari->setText( QString::number( vari ) );
   le_rmsd->setText( QString::number( rmsd ) );
DbgLv(1) << "Data Plot VARI" << vari;
}

// view data report
void US_2dsa::view( void )
{
   // Create the report text
   QString rtext;
   QTextStream ts( &rtext );
   write_report( ts );

   // Create US_Editor and display report
   if ( te_results == NULL )
   {
      te_results = new US_Editor( US_Editor::DEFAULT, true, QString(), this );
      te_results->resize( 780, 700 );
      QString auto_positioning = US_Settings::debug_value("auto_positioning");
      if ( global_positioning && !auto_positioning.isEmpty() && auto_positioning.toLower() == "true" )
      {
         QPoint p = g.global_position();
         te_results->move( p.x() + 30, p.y() + 30 );
      }
      te_results->e->setFont( QFont( US_GuiSettings::fontFamily(),
                                     US_GuiSettings::fontSize() ) );
   }

   te_results->e->setHtml( rtext );
   te_results->show();
}

// Save data (model,noise), report, and PNG image files
void US_2dsa::save( void )
{
   QString analysisDate = QDateTime::currentDateTime().toUTC()
                          .toString( "yyMMddhhmm" );
   QString reqGUID      = US_Util::new_guid();
   QString runID        = edata->runID;
   QString editID       = ( edata->editID.length() == 12 ) ?
                          edata->editID.mid( 2 ) :
                          edata->editID;
   QString dates        = "e" + editID + "_a" + analysisDate;
   bool    cusGrid      = model.description.contains( "CUSTOMGRID" );
   bool    refIter      = model.description.contains( "REFITERS" );
DbgLv(1) << "2DSA:SV: cusGrid" << cusGrid << "desc" << model.description;
   bool    fitMeni      = ( model.global == US_Model::MENISCUS );
   bool    fitBott      = ( model.global == US_Model::BOTTOM );
   bool    fitMeBo      = ( model.global == US_Model::MENIBOTT );
   bool    montCar      = model.monteCarlo;
   QStringList dbFailed;    // Models whose DB write failed; their disk copies remain
   QStringList noiseFailed; // Noises whose DB write failed
   QString analysisType = QString( cusGrid ? "2DSA-CG" : "2DSA" )
                        + QString( fitMeni ? "-FM" : "" )
                        + QString( fitBott ? "-FB" : "" )
                        + QString( fitMeBo ? "-FMB" : "" )
                        + QString( refIter ? "-IT" : "" )
                        + QString( montCar ? "-MC" : "" );
   QString requestID    = "local";
   QString tripleID     = edata->cell + edata->channel + edata->wavelength; 
   QString analysisID   = dates + "_" + analysisType + "_" + requestID + "_";
   QString dext         = "." + tripleID;
   QString dext2        = ".e" + editID + "-" + dext.mid( 1 );
   QString descbase     = runID + "." + tripleID + "." + analysisID;

   QString reppath  = US_Settings::reportDir();
   QString respath  = US_Settings::resultDir();
   QString mdlpath;
   QString noipath;
   int     nmodels  = models.size();             // number of models to save
   int     knois    = qMin( ti_noise.count, 1 )
                    + qMin( ri_noise.count, 1 );  // noise files per model
   int     nnoises  = nmodels * knois;           // number of noises to save
   double  meniscus = edata->meniscus;
   double  bottom   = edata->bottom;
   double  dwavelen = edata->wavelength.toDouble();
   QApplication::setOverrideCursor( QCursor( Qt::WaitCursor ) );

   // Test existence or create needed subdirectories
   if ( ! mkdir( reppath, runID ) )
   {
      qDebug() << "*** Unable to create or find the report directory ***";
      QApplication::restoreOverrideCursor();
      save_failed = true;
      report_save_failures(
         tr( "The report directory could not be found or created; nothing was saved.\n" ), QStringList(), QStringList() );
      return;
   }

   if ( ! US_Model::model_path( mdlpath ) )
   {
      qDebug() << "*** Unable to create or find the model directory ***";
      QApplication::restoreOverrideCursor();
      save_failed = true;
      report_save_failures(
         tr( "The model directory could not be found or created; nothing was saved.\n" ), QStringList(), QStringList() );
      return;
   }

   if ( knois > 0  && ! US_Noise::noise_path( noipath ) )
   {
      qDebug() << "*** Unable to create or find the noise directory ***";
      QApplication::restoreOverrideCursor();
      save_failed = true;
      report_save_failures(
         tr( "The noise directory could not be found or created; nothing was saved.\n" ), QStringList(), QStringList() );
      return;
   }

   // Save the model and any noise file(s)

   std::unique_ptr<IUS_DB2> dbP = loadDB ? US_DBProvider::open() : nullptr;
   QDir        dirm( mdlpath );
   QDir        dirn( noipath );
   mdlpath             += "/";
   noipath             += "/";
   QStringList mfilt( "M*.xml" );
   QStringList nfilt( "N*.xml" );
   QStringList mdnams   =  dirm.entryList( mfilt, QDir::Files, QDir::Name );
   QStringList ndnams   =  dirn.entryList( nfilt, QDir::Files, QDir::Name );
   QStringList mnames;
   QStringList nnames;
   QStringList tnames;
   QString     mname    = "M0000000.xml";
   QString     nname    = "N0000000.xml";
   QString     tmppath  = US_Settings::tmpDir() + "/";
   int         indx     = 1;
   int         kmodels  = 0;
   int         knoises  = 0;
   bool        have_ti  = ( ti_noises.size() > 0 );
   bool        have_ri  = ( ri_noises.size() > 0 );

   while( indx > 0 )
   {  // build a list of available model file names
      mname = "M" + QString::asprintf( "%07i", indx++ ) + ".xml";
      if ( ! mdnams.contains( mname ) )
      {  // no name with this index exists, so add it new-name list
         mnames << mname;
         if ( ++kmodels >= nmodels )
            break;
      }
   }

   indx   = 1;

   while( indx > 0 )
   {  // build a list of available noise file names
      nname = "N" + QString::asprintf( "%07i", indx++ ) + ".xml";
      if ( ! ndnams.contains( nname ) )
      {  // add to the list of new-name noises
         nnames << nname;
         if ( ++knoises >= nnoises )
            break;
      }
   }
//double tino = ti_noise.count > 0 ? ti_noise.values[0] : 0.0;
//double tini = ti_noise_in.count > 0 ? ti_noise_in.values[0] : 0.0;
//double rino = ri_noise.count > 0 ? ri_noise.values[0] : 0.0;
//double rini = ri_noise_in.count > 0 ? ri_noise_in.values[0] : 0.0;
//DbgLv(1) << "  Pre-sum tno tni" << tino << tini << "rno rni" << rino << rini;

   for ( int jj = 0; jj < nmodels; jj++ )
   {  // loop to output models and noises
      model             = models[ jj ];         // model to output
      QString mdesc     = model.description;    // description from processor
      double  variance  = mdesc.mid( mdesc.indexOf( "VARI=" ) + 5 )
                          .section( ' ', 0, 0 ).toDouble();
      // create the iteration part of model description:
      // e.g.,"i01" normally; "i03-m60190" for meniscus; "mc017" for monte carlo
      QString iterID    = "i01";
      int     iterNum   = jj + 1;

      if ( montCar )
         iterID = QString::asprintf( "mc%04d", iterNum );

      else if ( fitMeni )
      {
         meniscus          = mdesc.mid( mdesc.indexOf( "MENISCUS=" ) + 9 )
                             .section( ' ', 0, 0 ).toDouble();
         bottom            = mdesc.mid( mdesc.indexOf( "BOTTOM=" ) + 7 )
                             .section( ' ', 0, 0 ).toDouble();
         if ( bottom > 0.0 )
            iterID = QString::asprintf( "i%02d-m%05db%05d", iterNum, qRound( meniscus * 10000 ),
                                        qRound( bottom * 10000 ) );
         else
            iterID = QString::asprintf( "i%02d-m%05d", iterNum, qRound( meniscus * 10000 ) );
      }
      else if ( fitBott )
      {
         bottom            = mdesc.mid( mdesc.indexOf( "BOTTOM=" ) + 7 )
                             .section( ' ', 0, 0 ).toDouble();
         iterID = QString::asprintf( "i%02d-b%05d", iterNum, qRound( bottom * 10000 ) );
      }

      // fill in actual model parameters needed for output
      model.description = descbase + iterID + ".model";
      mname             = QString( model.description );
      mname             = montCar ?
                          tmppath + mname.replace( ".model", ".mdl.tmp" ) :
                          mdlpath + mnames[ jj ];
      model.modelGUID   = US_Util::new_guid();
      model.editGUID    = edata->editGUID;
      model.requestGUID = reqGUID;
      model.analysis    = US_Model::TWODSA;
      model.variance    = variance;
      model.meniscus    = meniscus;
      model.bottom      = bottom;
      model.wavelength  = dwavelen;
      model.dataDescrip = edata->description;

      for ( int cc = 0; cc < model.components.size(); cc++ )
         model.components[ cc ].name = QString::asprintf( "SC%04d", cc + 1 );

      // output the model
      if ( dbP == NULL  ||  montCar )
      {
         model.write( mname );
      }
      else if ( model.write( dbP.get() ) != IUS_DB2::OK )
      {
         dbFailed << model.description + ": " + model.message;
      }

      if ( montCar )
         tnames << mname;

      int kk  = jj * knois;

      if ( have_ti )
      {  // output a TI noise
         ti_noise             = ti_noises[ jj ];
         ti_noise.description = descbase + iterID + ".ti_noise";
         ti_noise.type        = US_Noise::TI;
         ti_noise.modelGUID   = model.modelGUID;
         ti_noise.noiseGUID   = US_Util::new_guid();
         nname                = noipath + nnames[ kk++ ];
         int nicount          = ti_noise_in.count;

         if ( nicount > 0 )   // Sum in any input noise
            ti_noise.sum_noise( ti_noise_in, true );

         const bool ondisk = ( ti_noise.write( nname ) == IUS_DB2::OK );

         if ( dbP.get() != nullptr && ti_noise.write( dbP.get() ) != IUS_DB2::OK )
         {
            noiseFailed << noise_failure( ti_noise, ondisk );
         }

         if ( nicount > 0 )   // Remove input noise in case re-plotted
         {
            US_Noise noise_rmv = ti_noise_in;

            for ( int kk = 0; kk < nicount; kk++ )
               noise_rmv.values[ kk ] *= -1.0;

            ti_noise.sum_noise( noise_rmv, true );
         }
      }

      if ( have_ri )
      {  // output an RI noise
         ri_noise             = ri_noises[ jj ];
         ri_noise.description = descbase + iterID + ".ri_noise";
         ri_noise.type        = US_Noise::RI;
         ri_noise.modelGUID   = model.modelGUID;
         ri_noise.noiseGUID   = US_Util::new_guid();
         nname                = noipath + nnames[ kk++ ];
         int nicount          = ri_noise_in.count;

         if ( nicount > 0 )   // Sum in any input noise
            ri_noise.sum_noise( ri_noise_in, true );

         const bool ondisk = ( ri_noise.write( nname ) == IUS_DB2::OK );

         if ( dbP.get() != nullptr && ri_noise.write( dbP.get() ) != IUS_DB2::OK )
         {
            noiseFailed << noise_failure( ri_noise, ondisk );
         }

         if ( nicount > 0 )   // Remove input noise in case re-plotted
         {
            US_Noise noise_rmv = ri_noise_in;

            for ( int kk = 0; kk < nicount; kk++ )
               noise_rmv.values[ kk ] *= -1.0;

            ri_noise.sum_noise( noise_rmv, true );
         }
      }
   }
   //tino = ti_noise.count > 0 ? ti_noise.values[0] : 0.0;
   //rino = ri_noise.count > 0 ? ri_noise.values[0] : 0.0;
//DbgLv(1) << "  Post-sum tno rno" << tino << rino;
   mname          = mdlpath + mnames[ 0 ];

   if ( montCar )
   {  // For Monte Carlo, create a composite of MC iteration files
      QString tname  = US_Model::composite_mc_file( tnames, true );
      tnames[ 0 ]    = tname;
      QFile( tname ).rename( mname );    // Move/rename to model directory

      if ( dbP != NULL )
      {  // If DB, load and store in the database
         model.load( mname );

         US_Model model2 = model;
         qDebug() << "::::: nmodel=" << model.components.size() << " nmodel2=" << model2.components.size();
         const bool use_cosed_20w =
            ( dset.simparams.meshType == US_SimulationParameters::ASTFVM && !dset.solution_rec.buffer.cosed_component.isEmpty() );
         double avtemp  = dset.temperature;
         for ( int ii = 0; ii < model2.components.size(); ii++ )
         {
            US_Model::SimulationComponent* component = &model2.components[ ii ];

            US_Math2::SolutionData  sd;
            sd.viscosity   = dset.viscosity;
            sd.density     = dset.density;
            sd.manual      = dset.manual;
            sd.vbar20      = model2.components[ ii ].vbar20;
            sd.vbar        = US_Math2::adjust_vbar20( sd.vbar20, avtemp );
            US_Math2::data_correction( avtemp, sd );
            double scorr   = sd.s20w_correction;
            double dcorr   = sd.D20w_correction;
            if ( !use_cosed_20w )
            {
               component->s /= scorr;
               component->D /= dcorr;
            }
            if ( component->extinction > 0.0 )
               component->molar_concentration = component->signal_concentration / component->extinction;
         }

         SIMPARAMS simparms = dset.simparams;
         int drow = lw_triples->currentRow();
         US_AstfemMath::initSimData( sdata, dataList[ drow ], 0.0 );
         int sim_rc = 0;
         if ( dset.simparams.meshType == US_SimulationParameters::ASTFVM )
         {
            US_LammAstfvm* lamm = new US_LammAstfvm( model2, simparms );
            lamm->set_buffer( dset.solution_rec.buffer, nullptr, nullptr );
            sim_rc = lamm->calculate( sdata );
            delete lamm;
         }
         else
         {
            US_Astfem_RSA* astfem_rsa = new US_Astfem_RSA( model2, simparms );
            sim_rc                    = astfem_rsa->calculate( sdata );
            delete astfem_rsa;
         }

         if ( sim_rc != 0 )
         {
            qWarning() << "[US_2dsa] save(): composite Monte Carlo re-simulation failed (rc=" << sim_rc << ")";
            dbFailed << model.description + ": " + tr( "Composite simulation failed (rc=%1)" ).arg( sim_rc );
         }
         else
         {
            int    kpts     = 0;
            double variance = 0.0;
            bool   sub_ri   = ri_noise.values.size() > 0 ? true : false;
            bool   sub_ti   = ti_noise.values.size() > 0 ? true : false;
            qDebug() << "::::: sub_ri=" << sub_ri << " sub_ti=" << sub_ti;
            for ( int ii = 0; ii < sdata.scanCount(); ii++ )
            {
               double rin = sub_ri ? ri_noise.values.at( ii ) : 0.0;
               for ( int jj = 0; jj < sdata.pointCount(); jj++ )
               { // Calculate the residuals and the RMSD
                  double tin  = sub_ti ? ti_noise.values.at( jj ) : 0.0;
                  double diff = edata->value( ii, jj ) - sdata.value( ii, jj ) - rin - tin;
                  variance += sq( diff );
                  kpts++;
               }
            }
            variance /= static_cast<double>( kpts );
            le_vari->setText( QString::number( variance ) );
            le_rmsd->setText( QString::number( sqrt( variance ) ) );
            model.variance = variance;
            if ( model.write( dbP.get() ) != IUS_DB2::OK )
            {
               dbFailed << model.description + ": " + model.message;
            }
         }
      }
   }

   else
   {  // For non-MC, save the model name for message to follow
      tnames.clear();
      tnames << mname;
   }

   if ( dbP != NULL )
   {
      dbP.reset();
   }

   reppath           = reppath + "/" + runID + "/";
   respath           = respath + "/" + runID + "/";
   QString analybase = fitMeni ? "2DSA-FM" : ( montCar ? "2DSA-MC" : "2DSA" );
   analybase         = fitBott ? "2DSA-FB" : analybase;
   analybase         = fitMeBo ? "2DSA-FMB" : analybase;
   QString analynode = "/" + analybase + ".";
   QString filebase  = reppath  + analybase + dext + ".";
   QString htmlFile  = filebase + "report.html";
   QString plot1File = filebase + "velocity.svgz";
   QString plot2File = filebase + "residuals.png";
   QString plot3File = filebase + "rbitmap.png";
   QString plot4File = filebase + "velocity_nc.svgz";
   QString fitFile   = filebase + ( fitBott ?
                                    "fitbot.dat" :
                                    "fitmen.dat" );
   QString fresFile  = respath  + QString( fitFile )
                                  .section( "/", -1, -1 );
   QString dsinfFile = QString( filebase ).replace( analynode, "/dsinfo." )
                                + "dataset_info.html";

   // Write a general dataset information html file
   write_dset_report( dsinfFile );

   // Write HTML report file
   QFile rep_f( htmlFile );

   if ( ! rep_f.open( QIODevice::WriteOnly | QIODevice::Text ) )
   {
      QApplication::restoreOverrideCursor();
      report_save_failures( tr( "The report file %1 could not be written.\n" ).arg( htmlFile ), dbFailed, noiseFailed );
      return;
   }

   QTextStream ts( &rep_f );
   write_report( ts );
   rep_f.close();

   if ( resplotd == NULL )
   {
      resplotd = new US_ResidPlot2D( this );
      resplotd->move( rbd_pos );

      // ALEXEY: save() needs resplotd constructed/laid out purely so
      // rp_data_plot2()/rp_data_plot1() below have real QwtPlot geometry
      // to render plot1File/plot2File/plot4File from -- it was never
      // meant to be seen here (that's open_resplot()'s job, for the
      // interactive Plot button / analysis_done(1), both skipped in
      // auto mode -- see completed_process()'s own comment). In auto
      // mode, WA_DontShowOnScreen + show() takes it through a normal
      // show()/resize() lifecycle (so the plots inside it lay out
      // exactly as they would interactively) without ever painting
      // anything on screen, instead of setVisible(true).
      if ( us_gmp_auto_mode )
      {
         resplotd->setAttribute( Qt::WA_DontShowOnScreen, true );
         resplotd->show();
      }
      else
      {
         resplotd->setVisible( true );
      }

      connect( resplotd.data(), &QObject::destroyed, this, &US_2dsa::resplot_done );
   }

   // Write plots
   write_plot( plot1File, data_plot2 );
   write_plot( plot2File, resplotd->rp_data_plot2() );
   write_bmap( plot3File );
   write_plot( plot4File, resplotd->rp_data_plot1() );
   
   // use a dialog to tell the user what we've output
   QString wmsg = tr( "Wrote:\n" );

   mname = loadDB ? tnames[ 0 ] : mdlpath + mnames[ 0 ];
   wmsg  = wmsg + mname + "\n";                // list 1st (only?) model file

   if ( knois > 0 )
   {
      nname = noipath + nnames[ 0 ];           // list 1st noise file(s)
      wmsg  = wmsg + nname + "\n";

      if ( knois > 1 )
      {
         nname = noipath + nnames[ 1 ];
         wmsg  = wmsg + nname + "\n";
      }
   }

   if ( nmodels > 1  &&  ! montCar )
   {
      int kk = ( nmodels - 2 ) * ( knois + 1 );
      wmsg   = wmsg + " ...  ( "
                    + QString::number( kk ) + tr( " files unshown )\n" );
      kk     = nmodels - 1;
      mname  = mdlpath + mnames[ kk ];         // list last model file
      wmsg   = wmsg + mname + "\n";

      if ( knois > 0 )
      {                                        // list last noise file(s)
         kk    *= knois;
         nname  = noipath + nnames[ kk++ ];
         wmsg   = wmsg + nname + "\n";

         if ( knois > 1 )
         {
            nname  = noipath + nnames[ kk ];
            wmsg   = wmsg + nname + "\n";
         }
      }
   }

   // list report and plot files
   wmsg = wmsg + htmlFile  + "\n"
               + plot1File + "\n"
               + plot2File + "\n"
               + plot3File + "\n"
               + plot4File + "\n";
   QStringList repfiles;
   update_filelist( repfiles, htmlFile  );
   update_filelist( repfiles, plot1File );
   update_filelist( repfiles, plot2File );
   update_filelist( repfiles, plot3File );
   update_filelist( repfiles, plot4File );

   // Add fit files if fit-meniscus or fit-bottom
   if ( fitMeni  ||  fitBott )
   {
      QString fitstr = fit_meniscus_data();

      QFile rep_f( fitFile );
      QFile res_f( fresFile );

      if ( rep_f.open( QIODevice::WriteOnly | QIODevice::Text ) )
      {
         QTextStream ts( &rep_f );
         ts << fitstr;
         rep_f.close();
         wmsg = wmsg + fitFile  + "\n";
         update_filelist( repfiles, fitFile );
      }

      if ( res_f.open( QIODevice::WriteOnly | QIODevice::Text ) )
      {
         QTextStream ts( &res_f );
         ts << fitstr;
         res_f.close();
         wmsg = wmsg + fresFile + "\n";
      }
   }

   wmsg = wmsg + dsinfFile + "\n";
   update_filelist( repfiles, dsinfFile );

   if ( disk_controls->db() )
   {  // Write report files to the database
      reportFilesToDB( repfiles );

      wmsg += tr( "\nReport files were also saved to the database." );
   }

   QApplication::restoreOverrideCursor();

   if ( dbFailed.isEmpty() && noiseFailed.isEmpty() )
   {
      if ( !us_gmp_auto_mode )
      {
         QMessageBox::information( this, tr( "Successfully Written" ), wmsg );
      }
      else
      {
         qDebug() << "[US_2dsa] save(): auto-mode write complete:" << wmsg;
      }
   }
   else
   {
      report_save_failures( wmsg, dbFailed, noiseFailed );
   }
}

// Describe a noise whose DB write failed, saying whether its local copy was saved.
QString US_2dsa::noise_failure( const US_Noise& noise, bool ondisk )
{
   return noise.description + ": " + noise.message +
          ( ondisk ? tr( "; a local copy was saved" ) : tr( "; no local copy could be saved either" ) );
}

// Tell the user why save() did not complete: the head line and which models and noises it
// could not write to the DB. In GMP auto mode there is no one to tell: log it and make the
// channel report failure; when a model is not in the DB, mark the save failed so that
// analysis_done() does not record it.
void US_2dsa::report_save_failures( const QString& head, const QStringList& models, const QStringList& noises )
{
   QString msg = head;
   if ( !models.isEmpty() )
   {
      msg += tr( "\nThese models could not be saved to the database:\n" ) + models.join( "\n" ) + "\n";
   }
   if ( !noises.isEmpty() )
   {
      msg += tr( "\nThese noises could not be saved to the database:\n" ) + noises.join( "\n" ) + "\n";
   }

   save_failed      = save_failed || !models.isEmpty();
   auto_save_failed = true;

   if ( us_gmp_auto_mode )
   {
      qWarning() << "[US_2dsa] save(): auto-mode save failed:" << msg;
   }
   else
   {
      QMessageBox::warning( this, tr( "Results Not Fully Saved" ), msg );
   }
}

// Return pointer to main window edited data
US_DataIO::EditedData* US_2dsa::mw_editdata()
{
   int drow = lw_triples->currentRow();
   edata    = ( drow >= 0 ) ? &dataList[ drow ] : 0;
DbgLv(1) << "(M)mw_ed" << edata;
   return edata;
}

// Return pointers to main window data and GUI elements

US_DataIO::RawData*         US_2dsa::mw_simdata()      { return &sdata;    }
US_DataIO::RawData*         US_2dsa::mw_resdata()      { return &rdata;    }
QList< int >*               US_2dsa::mw_excllist()     { return &excludedScans;}
US_Model*                   US_2dsa::mw_model()        { return &model;    }
US_Noise*                   US_2dsa::mw_ti_noise()     { return &ti_noise; }
US_Noise*                   US_2dsa::mw_ri_noise()     { return &ri_noise; }
QVector<double>*            US_2dsa::mw_Anorm()        { return &normvA; }
QPointer< QTextEdit    >    US_2dsa::mw_status_text()  { return te_status;  }
int*                        US_2dsa::mw_base_rss()     { return &baserss;  }

// Open residuals plot window
void US_2dsa::open_resplot()
{
   if ( resplotd != 0 )
   {
      rbd_pos  = resplotd->pos();
      resplotd->close();
   }
   else
      rbd_pos  = this->pos() + QPoint(  100, 100 );

   resplotd = new US_ResidPlot2D( this );
   resplotd->move( rbd_pos );
   resplotd->setVisible( true );
   connect( resplotd.data(), &QObject::destroyed, this, &US_2dsa::resplot_done );
}

// Open 3-D plot control window
void US_2dsa::open_3dplot()
{
   if ( eplotcd )
   {
      epd_pos  = eplotcd->pos();
      eplotcd->close();
   }
   else
      epd_pos  = this->pos() + QPoint(  400, 200 );

   eplotcd = new US_PlotControl2D( this, &model );
   eplotcd->move( epd_pos );
   eplotcd->show();
}

// ALEXEY: Factored out of open_fitcntl() (unchanged behavior) so the
// headless auto path (run_2dsa_auto()) can build `dset`/simparams
// identically without going through the interactive dialog below.
// Returns false (dset left untouched) if drow is out of range.
bool US_2dsa::prep_fit_dataset( int drow )
{
   if ( drow < 0 || drow >= dataList.size() )
   {
      return false;
   }

   edata                         = &dataList[drow];
   double                 avTemp = edata->average_temperature();
   double                 vbar20 = US_Math2::calcCommonVbar( solution_rec, 20.0 );
   double                 vbartb = US_Math2::calcCommonVbar( solution_rec, avTemp );

   US_Math2::SolutionData sd;
   sd.density   = density;
   sd.viscosity = viscosity;
   sd.vbar20    = vbar20;
   sd.vbar      = vbartb;
   sd.manual    = manual;
   US_Math2::data_correction( avTemp, sd );
   DbgLv( 0 ) << "2DSA s_corr D_corr" << sd.s20w_correction << sd.D20w_correction << "manual" << sd.manual << "vbar20" << vbar20;
   DbgLv( 0 ) << "2DSA d_corr v vW vT d dW dT" << sd.viscosity << sd.viscosity_wt << sd.viscosity_tb << sd.density << sd.density_wt
              << sd.density_tb;
   loadDB      = disk_controls->db();
   std::unique_ptr<IUS_DB2> dbP = loadDB ? US_DBProvider::open() : nullptr;

   // Initialize simulation parameters from data.
   // Skip adding speed steps if this is multi-speed, initially,
   // but set speed steps to the experiment vector.
   dset.simparams.initFromData( dbP.get(), dataList[drow], !exp_steps );
   if ( dataLoaded )
   {
      dset.solution_rec = solution_rec;
      if ( !dset.solution_rec.buffer.cosed_component.isEmpty() )
      {
         if ( !astfvm_auto_forced )
         {
            saved_mesh_type    = dset.simparams.meshType;
            saved_grid_type    = dset.simparams.gridType;
            astfvm_auto_forced = true;
         }
         dset.simparams.meshType = US_SimulationParameters::ASTFVM;
         dset.simparams.gridType = US_SimulationParameters::MOVING;
      }
      else if ( astfvm_auto_forced )
      {
         dset.simparams.meshType = saved_mesh_type;
         dset.simparams.gridType = saved_grid_type;
         astfvm_auto_forced      = false;
      }
   }
   edata->bottom = ( edata->bottom > 0.0 ) ? edata->bottom : 0.0;
   //                     dset.simparams.bottom;
   DbgLv( 1 ) << "2DSA:o_fit: ebottom" << edata->bottom;

   if ( exp_steps )
   {
      dset.simparams.speed_step = speed_steps;
   }

   // Build a TimeState object now if possible
   DbgLv( 1 ) << "2dsa : checking timestate object need";
   dset.simparams.sim    = ( dataList[drow].channel == "S" );
   bool      need_tsfile = true;
   QString   tmst_fpath  = US_Settings::resultDir() + "/" + runID + "/" + runID + ".time_state.tmst";
   QFileInfo check_file( tmst_fpath );

   US_AstfemMath::initSimData( sdata, dataList[drow], 0.0 );

   if ( check_file.exists() && check_file.isFile() )
   {
      bool intv_1sec = US_AstfemMath::timestate_onesec( tmst_fpath, sdata );
      DbgLv( 1 ) << "2dsa :  intv_1sec" << intv_1sec;

      if ( intv_1sec )
      {
         dset.simparams.simSpeedsFromTimeState( tmst_fpath );
         DbgLv( 1 ) << "2dsa :   tsobj,ssp created";
         need_tsfile = false;
      }
      DbgLv( 1 ) << "2dsa : timestate file exists" << tmst_fpath << " timestateobject = " << dset.simparams.tsobj
                 << "stepscount=" << dset.simparams.speed_step.size();
   }

   if ( need_tsfile )
   {
      US_AstfemMath::timestate_from_speedsteps( dset.simparams, sdata );
      DbgLv( 1 ) << "2dsa : timestate newly created.  timestateobject = " << dset.simparams.tsobj << "exp_steps=" << exp_steps
                 << "sspknt" << dset.simparams.sim_speed_prof.count();
   }

   //   if ( dset.simparams.sim_speed_prof.count() > 1 )
   //   {  // If from multi-speed, compute speed steps from sim speed profile
   //      dset.simparams.speedstepsFromSSprof();
   //   }
   // Compute speed steps from sim speed profile
   dset.simparams.speedstepsFromSSprof();

   dset.run_data        = dataList[drow];
   dset.viscosity       = viscosity;
   dset.density         = density;
   dset.temperature           = avTemp;
   dset.simparams.temperature = std::isfinite( avTemp ) ? avTemp : NORMAL_TEMP;
   dset.vbar20          = vbar20;
   dset.vbartb          = vbartb;
   dset.s20w_correction = sd.s20w_correction;
   dset.D20w_correction = sd.D20w_correction;
   dset.manual          = manual;
   qDebug() << "[US_2dsa][DBG] prep_fit_dataset: drow" << drow << "triple" << edata->cell << edata->channel << edata->wavelength
            << "runID" << runID << "edata runID" << edata->runID << "editID" << edata->editID << "invID" << inv_ID()
            << "loadDB" << loadDB << "buffLoaded" << buffLoaded << "solution" << solution_rec.solutionDesc;
   qDebug() << "[US_2dsa][DBG]   density" << density << "viscosity" << viscosity << "manual" << manual << "temp" << avTemp
            << "vbar20" << vbar20 << "vbartb" << vbartb << "s20w_corr" << sd.s20w_correction << "D20w_corr" << sd.D20w_correction;
   qDebug() << "[US_2dsa][DBG]   tmst_fpath" << tmst_fpath << "exists" << QFileInfo( tmst_fpath ).exists() << "need_tsfile(synthetic)"
            << need_tsfile << "exp_steps" << exp_steps << "nsteps" << dset.simparams.speed_step.size()
            << "sim_speed_prof" << dset.simparams.sim_speed_prof.count();
   qDebug() << "[US_2dsa][DBG]   bottom" << dset.simparams.bottom << "meniscus" << dset.simparams.meniscus << "rotorcoeffs"
            << dset.simparams.rotorcoeffs[0] << dset.simparams.rotorcoeffs[1] << "scans" << dset.run_data.scanCount();
   DbgLv( 1 ) << "Bottom" << dset.simparams.bottom << "rotorcoeffs" << dset.simparams.rotorcoeffs[0]
              << dset.simparams.rotorcoeffs[1];
   DbgLv( 1 ) << "SimulationParameter --";
   if ( dbg_level > 0 )
   {
      dset.simparams.debug();
   }

   if ( dbP != NULL )
   {
      dbP.reset();
   }

   return true;
}

// Open fit analysis control window
void US_2dsa::open_fitcntl()
{
   int drow = lw_triples->currentRow();
   if ( !prep_fit_dataset( drow ) )
   {
      return;
   }

   if ( analcd != 0 )
   {
      acd_pos = analcd->pos();
      analcd->close();
   }
   else
   {
      acd_pos = this->pos() + QPoint( 500, 50 );
   }

   analcd = new US_AnalysisControl2D( dsets, loadDB, this );
   analcd->move( acd_pos );
   analcd->show();
   qApp->processEvents();
}

// ALEXEY: Headless equivalent of open_fitcntl(), for us_gmp_auto_mode.
// Builds `dset` exactly as the interactive path does (prep_fit_dataset()),
// for the species/triple at auto_triple_idx (see load()'s auto branch --
// a VEL-MWL-Approved channel's deconvolved edit can carry more than one
// species, each its own row of dataList; analysis_done()'s savedata
// branch advances auto_triple_idx and calls back in here for each one in
// turn), then constructs US_AnalysisControl2D exactly as open_fitcntl()
// does and calls its fit_auto() -- the headless equivalent of a "Start
// Fit" click (runs a full uniform-grid fit at that dialog's default
// parameters -- the same settings every time this is called for this
// channel; see its own header comment for exactly what those are). On
// completion, fit_auto()'s own auto-mode handling calls back into this->
// analysis_done( 2 ) itself (what a "Save Results" click would do),
// exactly as the interactive path does on a real click -- so nothing
// else is needed here: analysis_done( 2 ) already calls save() and (see
// its own auto-mode hook, above) already decides there whether to loop
// back into run_2dsa_auto() for the next species or emit
// twodsa_complete_s() for the whole channel.
void US_2dsa::run_2dsa_auto( void )
{
   if ( !us_gmp_auto_mode || auto_complete_emitted )
   {
      return;
   }

   qDebug() << "[US_2dsa] run_2dsa_auto(): channel" << chann_to_process_2dsa << "auto_triple_idx" << auto_triple_idx
            << "dataList.size()" << dataList.size() << "this" << (void*) this;

   if ( dataList.isEmpty() || auto_triple_idx >= dataList.size() )
   {
      qDebug() << "[US_2dsa] run_2dsa_auto(): no data loaded for channel" << chann_to_process_2dsa << "species index"
               << auto_triple_idx << "-- aborting.";
      if ( !auto_complete_emitted )
      {
         auto_complete_emitted = true;
         bool success          = false;
         emit twodsa_complete_s( chann_to_process_2dsa, success, 0 );
      }
      return;
   }

   // ALEXEY: Advance the triple-list selection to match auto_triple_idx
   // BEFORE building dset/starting the fit. This mirrors what happens
   // interactively when a user clicks the next row in lw_triples: it
   // fires new_triple( auto_triple_idx ) (clears models/noises/plot,
   // restores edata->dataType, calls US_AnalysisBase2::new_triple()) and,
   // critically, keeps lw_triples->currentRow() in sync with
   // auto_triple_idx for the rest of this species' fit. mw_editdata()
   // re-derives edata from lw_triples->currentRow(), so without this the
   // fit machinery silently falls back to whatever triple was selected
   // last (previously always species 1, since load() only ever sets row
   // 0) even though prep_fit_dataset() below points edata/dset at the
   // right species at this instant.
   lw_triples->setCurrentRow( auto_triple_idx );
   qDebug() << "[US_2dsa][DBG] run_2dsa_auto: auto_triple_idx" << auto_triple_idx << "lw_triples row" << lw_triples->currentRow()
            << "triple" << ( auto_triple_idx >= 0 && auto_triple_idx < triples.size() ? triples.at( auto_triple_idx ) : QString( "?" ) )
            << "runID" << runID << "buffLoaded" << buffLoaded << "density" << density << "viscosity" << viscosity << "vbar" << vbar;

   if ( !prep_fit_dataset( auto_triple_idx ) )
   {
      qDebug() << "[US_2dsa] run_2dsa_auto(): prep_fit_dataset failed for" << "channel" << chann_to_process_2dsa << "species index"
               << auto_triple_idx << "-- aborting.";
      if ( !auto_complete_emitted )
      {
         auto_complete_emitted = true;
         bool success          = false;
         emit twodsa_complete_s( chann_to_process_2dsa, success, auto_triple_idx );
      }
      return;
   }

   // ALEXEY: Skip this species entirely if a model is already recorded
   // for it in autoflowAnalysisVelMwl -- i.e. a prior, since-abandoned
   // run of this same channel already fit+saved+recorded it (see
   // update_autoflowAnalysisVelMwl_channel_2dsaModel()'s "first model
   // wins" rule), and this is a later re-run picking the channel back
   // up. Re-fitting it would waste real time (a full 2DSA-IT grid fit)
   // for a model record_2dsa_model_in_velmwl() would then just refuse
   // to link anyway, since the DB write would lose that race. Advancing
   // past a skipped species uses the exact same "next species" pattern
   // as a just-completed one below (deferred via QTimer::singleShot()
   // for the same reentrancy reason -- see that comment).
   if ( us_gmp_auto_mode && species_model_already_recorded( auto_triple_idx ) )
   {
      qDebug() << "[US_2dsa] run_2dsa_auto(): channel" << chann_to_process_2dsa << "species index" << auto_triple_idx
               << "already has a model" << "on record -- skipping its fit and moving to the next" << "species.";

      emit twodsa_progress_s( "skip", auto_triple_idx, dataList.size(), 1, 1 );

      ++auto_triple_idx;

      if ( auto_triple_idx < dataList.size() )
      {
         QTimer::singleShot( 0, this, &US_2dsa::run_2dsa_auto );
      }
      else if ( !auto_complete_emitted )
      {
         auto_complete_emitted = true;
         bool success          = !auto_save_failed;
         emit twodsa_complete_s( chann_to_process_2dsa, success, dataList.size() );
      }
      return;
   }

   qDebug() << "[US_2dsa] run_2dsa_auto(): fitting edata cell/channel/wvln" << edata->cell << edata->channel << edata->wavelength;

   // ALEXEY: Sanity check -- confirm the triple actually advanced. This is
   // the same string save() uses (tripleID = cell+channel+wavelength) to
   // label the report/model files, e.g. "2S1". The lw_triples->
   // setCurrentRow() call above is what's supposed to guarantee this
   // differs from the previous species (by keeping mw_editdata()'s
   // lw_triples->currentRow()-based lookup in sync with auto_triple_idx);
   // this check is the regression guard in case that ever silently stops
   // working again (e.g. a future change to new_triple()/mw_editdata()
   // reintroduces the stale-selection bug this was added to fix). Fail
   // loudly here rather than silently re-fitting/re-saving the same
   // triple under a new model number.
   QString tripleID = edata->cell + edata->channel + edata->wavelength;

   if ( auto_triple_idx > 0 && tripleID == auto_last_tripleID )
   {
      qCritical() << "[US_2dsa] run_2dsa_auto(): SANITY CHECK FAILED --" << "channel" << chann_to_process_2dsa << "auto_triple_idx"
                  << auto_triple_idx << "resolved to tripleID" << tripleID
                  << "which is IDENTICAL to the previous species'"
                     " tripleID. The triple selection did not advance --"
                     " aborting this channel instead of re-fitting/"
                     "re-saving"
                  << tripleID << "a second time.";
      if ( !auto_complete_emitted )
      {
         auto_complete_emitted = true;
         bool success          = false;
         emit twodsa_complete_s( chann_to_process_2dsa, success, auto_triple_idx );
      }
      return;
   }

   auto_last_tripleID = tripleID;

   if ( analcd != 0 )
   { // retire the previous species' control dialog before starting the
      // next one (mirrors open_fitcntl()'s own close()-before-replace).
      analcd->close();
   }

   analcd = new US_AnalysisControl2D( dsets, loadDB, this );

   // ALEXEY: Relay analcd's own (never-shown, since analcd is never
   // show()n on this path) fit-progress counters up as twodsa_progress_s
   // ("fit", ...) -- see relay_fit_progress()/twodsa_progress_s()'s own
   // header comments. Reconnected fresh here every species, since analcd
   // itself is rebuilt every species (the qt::UniqueConnection default
   // isn't a concern -- the old analcd this replaces is a different
   // object entirely, so there's nothing stale to accumulate).
   connect( analcd, &US_AnalysisControl2D::fit_progress_s, this, &US_2dsa::relay_fit_progress );

   // Prime the progress consumer with this species' identity right away,
   // rather than waiting for analcd's first real fit_progress_s tick.
   emit twodsa_progress_s( "fit", auto_triple_idx, dataList.size(), 0, 1 );

   // ALEXEY: Apply this channel's Analysis-Profile grid-fit parameters
   // (s_min/s_max/s_grpts/k_min/k_max/k_grpts -- populated into
   // protocol_details by US_Analysis_auto::start_next_2dsa_channel(),
   // per-channel, before this US_2dsa was even constructed) and force
   // the iterative-refinement method on at 10 iterations, BEFORE
   // fit_auto()/Start Fit. See US_AnalysisControl2D::
   // apply_auto_fit_params()'s own header comment for exactly what this
   // does and doesn't override.
   analcd->apply_auto_fit_params( protocol_details );

   analcd->fit_auto();
}

// ALEXEY: See header comment. Relays analcd's fit_progress_s up as
// twodsa_progress_s( "fit", ... ), stamped with which species (of how
// many) this progress belongs to.
void US_2dsa::relay_fit_progress( int step, int total )
{
   emit twodsa_progress_s( "fit", auto_triple_idx, dataList.size(), step, total );
}

// ALEXEY: See header comment. Read-side counterpart of
// record_2dsa_model_in_velmwl() below -- looks up whether dataList/
// lw_triples row `drow` already has a model recorded in
// autoflowAnalysisVelMwl.channelDecisions[ chann_to_process_2dsa ]
// .models[ "S"+dataList[drow].wavelength ], via get_
// autoflowAnalysisVelMwl_channel_2dsaModel(). Any failure to determine
// this one way or the other (missing protocol_details fields, DB
// connection failure) is treated as "not recorded" -- i.e. the species
// gets fit -- rather than silently skipping a species this call
// couldn't actually confirm is already done; a spurious re-fit is
// wasted time, a spurious skip is a missing model.
bool US_2dsa::species_model_already_recorded( int drow )
{
   QString autoflowID_s = protocol_details.value( "autoflowID" );

   if ( autoflowID_s.isEmpty() || chann_to_process_2dsa.isEmpty() || drow < 0 || drow >= dataList.size() )
   {
      return false;
   }

   QString   species = "S" + dataList[drow].wavelength;

   auto      dbP = US_DBProvider::open();

   if ( dbP->lastErrno() != US_DB2::OK )
   {
      qWarning() << "[US_2dsa] species_model_already_recorded(): DB" << "connection failed -- assuming channel"
                 << chann_to_process_2dsa << "species" << species << "has NOT been fit yet (will fit it now).";
      dbP.reset();
      return false;
   }

   QStringList qry;
   qry << "get_autoflowAnalysisVelMwl_channel_2dsaModel" << autoflowID_s << chann_to_process_2dsa << species;

   dbP->query( qry );

   bool recorded = false;

   if ( dbP->lastErrno() == US_DB2::OK && dbP->next() )
   {
      QString recorded_modelGUID = dbP->value( 0 ).toString();
      recorded                   = !recorded_modelGUID.isEmpty();

      if ( recorded )
      {
         qDebug() << "[US_2dsa] species_model_already_recorded(): channel" << chann_to_process_2dsa << "species" << species
                  << "already has model" << recorded_modelGUID << "on record.";
      }
   }
   // else: US_DB2::NO_AUTOFLOW_RECORD (nothing recorded yet) or any
   // other error -- either way, nothing this call could confirm as
   // recorded, so `recorded` stays false and the species gets fit.

   dbP.reset();

   return recorded;
}

// ALEXEY: See header comment. Writes this species' modelGUID into
// autoflowAnalysisVelMwl.channelDecisions[ chann_to_process_2dsa ]
// .models[ "S"+edata->wavelength ], via a small dedicated DB connection
// (save() may have already used/closed its own via disk_controls->db(),
// and this write happens after save() has fully returned).
void US_2dsa::record_2dsa_model_in_velmwl( void )
{
   if ( !us_gmp_auto_mode )
   {
      return;
   }

   QString autoflowID_s = protocol_details.value( "autoflowID" );
   QString species      = "S" + edata->wavelength;

   if ( autoflowID_s.isEmpty() || chann_to_process_2dsa.isEmpty() || model.modelGUID.isEmpty() )
   {
      qWarning() << "[US_2dsa] record_2dsa_model_in_velmwl(): missing" << "autoflowID" << autoflowID_s << "/ channel"
                 << chann_to_process_2dsa << "/ modelGUID" << model.modelGUID << "-- not recording species" << species
                 << "'s model in autoflowAnalysisVelMwl.";
      return;
   }

   auto dbP = US_DBProvider::open();

   if ( dbP->lastErrno() != US_DB2::OK )
   {
      qWarning() << "[US_2dsa] record_2dsa_model_in_velmwl(): DB connection" << "failed -- channel" << chann_to_process_2dsa
                 << "species" << species << "'s model" << model.modelGUID << "not"
                 << "recorded in autoflowAnalysisVelMwl (its report/model" << "files on disk/DB are unaffected).";
      dbP.reset();
      return;
   }

   QStringList qry;
   qry << "update_autoflowAnalysisVelMwl_channel_2dsaModel" << autoflowID_s << chann_to_process_2dsa << species << model.modelGUID;

   qDebug() << "qry -- " << qry;

   // ALEXEY: "First model wins" (same rule/reason as US_MwlSpeciesFit::
   // record_velmwl_channel_decision() -- see this procedure's own header
   // comment): the DB row for this exact channel+species is only ever
   // written once, so this call may lose the race to an earlier
   // session -- or to an earlier, since-abandoned run of this same
   // channel -- rather than to a genuine failure. The procedure returns
   // a second result set reporting what actually ended up recorded
   // (newly_recorded, recorded_modelGUID), the same shape as
   // update_autoflowAnalysisVelMwl_channel_decision() -- so
   // query()+next() is required here, not statusQuery().
   dbP->query( qry );

   if ( dbP->lastErrno() != US_DB2::OK )
   {
      qWarning() << "[US_2dsa] record_2dsa_model_in_velmwl(): DB write" << "failed for channel" << chann_to_process_2dsa
                 << "species" << species << "model" << model.modelGUID << ":" << dbP->lastError();
   }
   else if ( dbP->next() )
   {
      bool    newly_recorded     = dbP->value( 0 ).toBool();
      QString recorded_modelGUID = dbP->value( 1 ).toString();

      if ( newly_recorded )
      {
         qDebug() << "[US_2dsa] record_2dsa_model_in_velmwl(): recorded" << "channel" << chann_to_process_2dsa << "species"
                  << species << "model" << model.modelGUID << "in autoflowAnalysisVelMwl.";
      }
      else
      {
         qWarning() << "[US_2dsa] record_2dsa_model_in_velmwl(): channel" << chann_to_process_2dsa << "species" << species
                    << "already had a model on record" << "(" << recorded_modelGUID << ") -- this species'" << "freshly fit model"
                    << model.modelGUID << "was" << "NOT recorded over it (its report/model files on"
                    << "disk/DB are unaffected, just not linked here).";
      }
   }

   dbP.reset();
}

// ALEXEY: Override of US_AnalysisBase2::update() -- see header comment.
// Runs the base class's own update() unchanged (same runID/solution/
// buffer refresh logic for the given triple), but in us_gmp_auto_mode
// watches for it popping up a QMessageBox (its two un-gated
// QMessageBox::warning() calls on a solution/buffer fetch failure) and
// auto-dismisses it instead of leaving the headless pipeline blocked on
// a human OK click. QMessageBox::warning()/exec() run a nested event
// loop, so a QTimer ticking on this same thread still fires while it's
// up -- that's what lets us catch and close it from here without
// touching US_AnalysisBase2::update() itself.
void US_2dsa::update( int selection )
{
   if ( !us_gmp_auto_mode )
   {
      US_AnalysisBase2::update( selection );
      return;
   }

   QTimer dismisser;
   dismisser.setInterval( 50 );

   connect( &dismisser,
            &QTimer::timeout,
            this,
            [this]()
            {
               QMessageBox* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() );

               if ( box != nullptr )
               {
                  qWarning() << "[US_2dsa] update(): auto-mode -- dismissing" << "blocking QMessageBox" << box->windowTitle() << ":"
                             << box->text();
                  box->close();
               }
            } );

   dismisser.start();

   US_AnalysisBase2::update( selection );

   dismisser.stop();
}

// Distribution information HTML string
QString US_2dsa::distrib_info()
{
   int ncomp     = model.components.size();
   
   if ( ncomp == 0 )
      return "";

   QString maDesc    = model.description;
   QString runID     = edata->runID;

   if ( maDesc.startsWith( runID ) )
   {  // Saved model:  get analysis description from model description
      maDesc            = maDesc.section( ".", -2, -2 ).section( "_", 1, -1 );
   }

   else
   {  // No saved model yet:  compose analysis description
      QString adate     = "a" + QDateTime::currentDateTime().toUTC()
                          .toString( "yyMMddhhmm" );
      bool    cusGrid   = model.description.contains( "CUSTOMGRID" );
      bool    refIter   = model.description.contains( "REFITERS" );
      bool    fitMeni   = ( model.global == US_Model::MENISCUS );
      bool    fitBott   = ( model.global == US_Model::BOTTOM );
      bool    fitMeBo   = ( model.global == US_Model::MENIBOTT );
      bool    montCar   = model.monteCarlo;
DbgLv(1) << "2DSA:SV: cusGrid" << cusGrid << "desc" << model.description;
      QString anType    = QString( cusGrid ? "2DSA-CG" : "2DSA" )
                        + QString( fitMeni ? "-FM" : "" )
                        + QString( fitBott ? "-FB" : "" )
                        + QString( fitMeBo ? "-FMB" : "" )
                        + QString( refIter ? "-IT" : "" )
                        + QString( montCar ? "-MC" : "" );
      maDesc            = adate + "_" + anType + "_local_i01";
   }

   QString mstr = "\n" + indent( 4 )
      + tr( "<h3>Data Analysis Settings:</h3>\n" )
      + indent( 4 ) + "<table>\n";

   mstr += table_row( tr( "Model Analysis:" ),
                      maDesc );
   mstr += table_row( tr( "Number of Components:" ),
                      QString::number( ncomp ) );
   mstr += table_row( tr( "Residual RMS Deviation:" ),
                      QString::number( rmsd )  );

   double sum_mw  = 0.0;
   double sum_s   = 0.0;
   double sum_D   = 0.0;
   double sum_c   = 0.0;
   double mink    = 1e+99;
   double maxk    = -1e+99;
   double minv    = 1e+99;
   double maxv    = -1e+99;

   for ( int ii = 0; ii < ncomp; ii++ )
   {
      double conc = model.components[ ii ].signal_concentration;
      sum_c      += conc;
      sum_mw     += model.components[ ii ].mw * conc;
      sum_s      += model.components[ ii ].s  * conc;
      sum_D      += model.components[ ii ].D  * conc;
      mink        = qMin( mink, model.components[ ii ].f_f0   );
      maxk        = qMax( maxk, model.components[ ii ].f_f0   );
      minv        = qMin( minv, model.components[ ii ].vbar20 );
      maxv        = qMax( maxv, model.components[ ii ].vbar20 );
   }

   bool cnstvb    = ( ( maxk - mink ) / qAbs( maxk )
                    > ( maxv - minv ) / qAbs( maxv ) );

   mstr += table_row( tr( "Weight Average s20,W:" ),
                      QString::asprintf( "%6.4e", ( sum_s  / sum_c ) ) );
   mstr += table_row( tr( "Weight Average D20,W:" ),
                      QString::asprintf( "%6.4e", ( sum_D  / sum_c ) ) );
   mstr += table_row( tr( "W.A. Molecular Weight:" ),
                      QString::asprintf( "%6.4e", ( sum_mw / sum_c ) ) );
   mstr += table_row( tr( "Total Concentration:" ),
                      QString::asprintf( "%6.4e", sum_c ) );

   if ( cnstvb )
      mstr += table_row( tr( "Constant Vbar at 20" ) + DEGC + ":",
                         QString().number( maxv ) );
   else
      mstr += table_row( tr( "Constant f/f0:" ),
                         QString().number( maxk ) );

   mstr += indent( 4 ) + "</table>\n\n";

   mstr += indent( 4 ) + tr( "<h3>Distribution Information:</h3>\n" )
      + indent( 4 ) + "<table>\n";

   if ( cnstvb )
      mstr += table_row( tr( "Molecular Wt." ), tr( "S Apparent" ),
                         tr( "S 20,W" ),        tr( "D Apparent" ),
                         tr( "D 20,W" ),        tr( "f / f0" ),
                         tr( "Concentration" ) );
   else
      mstr += table_row( tr( "Molecular Wt." ), tr( "S Apparent" ),
                         tr( "S 20,W" ),        tr( "D Apparent" ),
                         tr( "D 20,W" ),        tr( "Vbar20" ),
                         tr( "Concentration" ) );

   int    drow     = lw_triples->currentRow();
   edata           = &dataList[ drow ];
   double avTemp   = edata->average_temperature();
   double vbar20   = US_Math2::calcCommonVbar( solution_rec, 20.0   );
   double vbartb   = US_Math2::calcCommonVbar( solution_rec, avTemp );
   US_Math2::SolutionData sd;
   sd.density      = density;
   sd.viscosity    = viscosity;
   sd.vbar20       = vbar20;
   sd.vbar         = vbartb;
   sd.manual       = manual;
DbgLv(1) << "Data_Corr manual" << sd.manual << "avTemp" << avTemp << "vbar20" << sd.vbar20
 << "vbart" << sd.vbar;
   US_Math2::data_correction( avTemp, sd );

   for ( int ii = 0; ii < ncomp; ii++ )
   {
      double conc = model.components[ ii ].signal_concentration;
      double perc = 100.0 * conc / sum_c;
      double s_ap = model.components[ ii ].s;
      double D_ap = model.components[ ii ].D;
      double f_f0 = model.components[ ii ].f_f0;

      if ( !cnstvb )
      {
         vbar20      = model.components[ ii ].vbar20;
         f_f0        = vbar20;
         sd.vbar20   = vbar20;
         sd.vbar     = US_Math2::adjust_vbar20( vbar20, avTemp );
         US_Math2::data_correction( avTemp, sd );
      }

      s_ap       /= sd.s20w_correction;
      D_ap       /= sd.D20w_correction;

      mstr       += table_row(
            QString::asprintf( "%10.4e", model.components[ ii ].mw ),
            QString::asprintf( "%10.4e", s_ap                      ),
            QString::asprintf( "%10.4e", model.components[ ii ].s  ),
            QString::asprintf( "%10.4e", D_ap                      ),
            QString::asprintf( "%10.4e", model.components[ ii ].D  ),
            QString::asprintf( "%10.4e", f_f0                      ),
            QString::asprintf( "%10.4e (%5.2f %%)", conc, perc     ) );
   }

   mstr += indent( 4 ) + "</table>\n";
   
   return mstr;
}

// Iteration information HTML string
QString US_2dsa::iteration_info()
{
   int nmodels   = models.size();
   
   if ( nmodels < 2 )
      return "";

   model            = models[ nmodels - 1 ];
   bool    fitMeni  = ( model.global == US_Model::MENISCUS );
   bool    montCar  = model.monteCarlo;
   QString anType   = montCar ? "Monte Carlo" : "Fit Meniscus";

   QString mstr   = "\n" + indent( 4 )
      + tr( "<h3>Multiple Model Settings:</h3>\n" )
      + indent( 4 ) + "<table>\n";

   mstr += table_row( tr( "Number of Model Iterations:" ),
                      QString::number( nmodels ) );
   mstr += table_row( tr( "Iteration Analysis Type:" ), anType );

   if ( fitMeni )
   {
      QString mdesc    = models[ 0 ].description;
      QString mend1    = mdesc.mid( mdesc.indexOf( "MENISCUS=" ) + 9 );
              mdesc    = model.description;
      QString mend2    = mdesc.mid( mdesc.indexOf( "MENISCUS=" ) + 9 );
      double  bmenis   = edata->meniscus;
      double  smenis   = mend1.toDouble();
      double  emenis   = mend2.toDouble();
      double  rmenis   = emenis - smenis;
      mstr += table_row( tr( "Meniscus Range:" ),
                         QString::number( rmenis ) );
      mstr += table_row( tr( "Base Experiment Meniscus:" ),
                         QString::number( bmenis ) );
      mstr += table_row( tr( "Start Fit Meniscus:" ),
                         QString::number( smenis ) );
      mstr += table_row( tr( "End Fit Meniscus:" ),
                         QString::number( emenis ) );
   }

   mstr += indent( 4 ) + "</table>\n\n";

   mstr += indent( 4 ) + tr( "<h3>Fit / Iteration Information:</h3>\n" )
      + indent( 4 ) + "<table>\n";

   if ( montCar )
      mstr += table_row( tr( "Iteration" ),
                         tr( "Iteration ID" ),
                         tr( "RMSD" ) );

   else
      mstr += table_row( tr( "Iteration" ),
                         tr( "Meniscus" ),
                         tr( "Bottom" ),
                         tr( "RMSD" ) );

   for ( int ii = 0; ii < nmodels; ii++ )
   {
      QString itnum = QString::number( ii + 1 ).rightJustified( 4, '_' );
      QString mdesc = models[ ii ].description;
      QString avari = mdesc.mid( mdesc.indexOf( "VARI=" ) + 5 );
      double  rmsd  = sqrt( avari.section( " ", 0, 0 ).toDouble() );
      QString armsd = QString::asprintf( "%10.8f", rmsd );

      if ( montCar )
      {
         QString itID  = QString::asprintf( "i%04i", ii + 1 );
         mstr         += table_row( itnum, itID, armsd );
      }

      else
      {
         QString ameni = mdesc.mid( mdesc.indexOf( "MENISCUS=" ) + 9 )
                         .section( " ", 0, 0 );
         QString abott = mdesc.mid( mdesc.indexOf( "BOTTOM=" ) + 7 )
                         .section( " ", 0, 0 );
         mstr         += table_row( itnum, ameni, abott, armsd );
      }
   }

   mstr += indent( 4 ) + "</table>\n";
   
   return mstr;
}

// Write HTML report file
void US_2dsa::write_report( QTextStream& ts )
{
   ts << html_header( QString( "US_2dsa" ),
                      tr( "2-Dimensional Spectrum Analysis" ),
                      edata );
   ts << distrib_info();
   ts << iteration_info();
   ts << indent( 2 ) + "</body>\n</html>\n";
}

// Write resids bitmap plot file
void US_2dsa::write_bmap( const QString plotFile )
{
   // Generate the residuals array
   bool have_ri = ri_noise.count > 0;
   bool have_ti = ti_noise.count > 0;
   int  npoints = edata->pointCount();
   int  nscans  = edata->scanCount();
   QVector< double >            resscn( npoints );
   QVector< QVector< double > > resids( nscans  );

   for ( int ii = 0; ii < nscans; ii++ )
   {
      double rnoi  = have_ri ? ri_noise.values[ ii ] : 0.0;

      for ( int jj = 0; jj < npoints; jj++ )
      {
         double tnoi  = have_ti ? ti_noise.values[ jj ] : 0.0;
         resscn[ jj ] = edata->value( ii, jj ) - sdata.value(  ii, jj )
                        - rnoi - tnoi;
      }

      resids[ ii ] = resscn;
   }

   // Generate the residuals bitmap plot
   US_ResidsBitmap* resbmap = new US_ResidsBitmap( resids );
#if QT_VERSION > 0x050000
   QPixmap pixmap  = ((QWidget*)resbmap)->grab();
#else
   QPixmap pixmap  = QPixmap::grabWidget( resbmap, 0, 0,
                                 resbmap->width(), resbmap->height() );
#endif

   // Save the pixmap to the specified file
   if ( ! pixmap.save( plotFile ) )
      qDebug() << "*ERROR* Unable to write file" << plotFile;

   resbmap->close();
}

// New triple selected
void US_2dsa::new_triple( int index )
{
   edata = &dataList[ index ];

   // Restore pure data type string (other values added in 2dsa processing)
   edata->dataType = edata->dataType.section( " ", 0, 0 );

   sdata.scanData.clear();                 // Clear simulation and upper plot
   dataPlotClear( data_plot1 );
   models     .clear();
   ti_noises  .clear();
   ri_noises  .clear();

   // Temporarily restore any loaded noise vectors from triples vectors
   ti_noise           = tinoises[ index ];
   ri_noise           = rinoises[ index ];

   US_AnalysisBase2::new_triple( index );  // New triple as in any analysis

   // Move any loaded noise vectors to the "in" versions
   ti_noise_in        = ti_noise;
   ri_noise_in        = ri_noise;
   ti_noise_in.values = ti_noise.values;
   ri_noise_in.values = ri_noise.values;
   ti_noise_in.count  = ti_noise_in.values.size();
   ri_noise_in.count  = ri_noise_in.values.size();
   tinoises[ index ]  = ti_noise_in;
   rinoises[ index ]  = ri_noise_in;
   ti_noise.values.clear();
   ri_noise.values.clear();
   ti_noise.count     = 0;
   ri_noise.count     = 0;
}

// Fit meniscus data table string
QString US_2dsa::fit_meniscus_data()
{
   QString mstr  = "";
   int nmodels   = models.size();
   
   if ( nmodels < 2 )
      return mstr;

    bool usemen  = ( QString( models[ 0 ].description )
                     .indexOf( "MENISCUS=" ) > 0 );
    bool usebot  = ( QString( models[ 0 ].description )
                     .indexOf( "BOTTOM=" ) > 0 );

   for ( int ii = 0; ii < nmodels; ii++ )
   {
      QString mdesc = models[ ii ].description;
      QString avari = mdesc.mid( mdesc.indexOf( "VARI=" ) + 5 );
      double  variv = avari.section( " ", 0, 0 ).toDouble();
      double  rmsd  = ( variv > 0.0 ) ? sqrt( variv ) : 0.0;
      QString armsd = QString::asprintf( "%10.8f", rmsd );
      if ( usemen && usebot )
      {
         QString ameni = mdesc.mid( mdesc.indexOf( "MENISCUS=" ) + 9 )
                         .section( " ", 0, 0 );
         QString abott = mdesc.mid( mdesc.indexOf( "BOTTOM=" ) + 7 )
                         .section( " ", 0, 0 );
         mstr         += ( ameni + " " + abott + " " + armsd + "\n" );
DbgLv(1) << "fitmdat:  ii" << ii << "meni bott rmsd"
 << ameni << abott << armsd;
      }
      else if ( usemen )
      {
         QString ameni = mdesc.mid( mdesc.indexOf( "MENISCUS=" ) + 9 )
                         .section( " ", 0, 0 );
         mstr         += ( ameni + " " + armsd + "\n" );
DbgLv(1) << "fitmdat:  ii" << ii << "meni rmsd"
 << ameni << armsd;
      }
      else if ( usebot )
      {
         QString abott = mdesc.mid( mdesc.indexOf( "BOTTOM=" ) + 7 )
                         .section( " ", 0, 0 );
         mstr         += ( abott + " " + armsd + "\n" );
DbgLv(1) << "fitbdat:  ii" << ii << "bott rmsd"
 << abott << armsd;
      }
   }
   
   return mstr;
}

// Public slot to mark residual plot dialog closed
void US_2dsa::resplot_done()
{
   resplotd     = 0;
}

// Close all opened subwindows, then close this one
void US_2dsa::close_all()
{
   if ( resplotd != 0 )
   {
      resplotd->disconnect();
      resplotd->close();
   }
   if ( eplotcd  != 0 )
   {
      eplotcd ->disconnect();
      eplotcd ->close();
   }
   if ( analcd   != 0 )
   {
      analcd  ->disconnect();
      analcd  ->close();
   }

   close();
}

void US_2dsa::reset() {
   US_AnalysisBase2::reset();
   reset_data();
   reset_gui();
}

void US_2dsa::reset_gui() {
   // close open windows
   if ( resplotd ) {
      resplotd->disconnect();
      resplotd->close();
   }
   if ( eplotcd )
   {
      eplotcd->disconnect();
      eplotcd->close();
   }
   if ( analcd )
   {
      analcd->disconnect();
      analcd->close();
   }
   if ( analcd1 )
   {
      analcd1->disconnect();
      analcd1->close();
   }
   if ( te_results != nullptr ) {
      te_results->disconnect();
      te_results->close();
      te_results = nullptr;
   }

   // Reset 2DSA specific GUI elements
   te_status->setText( tr(
       "Solution not initiated...\n"
       "RMSD:  0.000000,\n"
       "Variance: 0.000000e-05 .\n"
       "Iterations:  0" ) );

   le_vari->setText( "0.00000" );
   le_rmsd->setText( "0.00000" );
   ct_boundaryPercent->disconnect   ();
   ct_boundaryPercent->setRange     ( 0.0, 300.0 );
   ct_boundaryPercent->setSingleStep( 1.0 );
   ct_boundaryPercent->setValue     ( 300.0 );
   ct_boundaryPercent->setEnabled   ( false );
   ct_boundaryPos    ->disconnect   ();
   ct_boundaryPos    ->setRange     ( -50.0, 300.0 );
   ct_boundaryPos    ->setSingleStep( 1.0 );
   ct_boundaryPos    ->setValue     ( -50.0 );
   ct_boundaryPos    ->setEnabled   ( false );
   pb_view   ->setEnabled( false );
   pb_save   ->setEnabled( false );
   pb_fitcntl->setEnabled( false );
   pb_plt3d  ->setEnabled( false );
   pb_pltres ->setEnabled( false );
   pb_exclude->setEnabled( false );
   ct_from   ->setEnabled( false );
   ct_to     ->setEnabled( false );
}

void US_2dsa::reset_data() {
   baserss            = 0;
   astfvm_auto_forced = false;
   saved_mesh_type    = US_SimulationParameters::ASTFEM;
   saved_grid_type    = US_SimulationParameters::MOVING;
   dsets.clear();
   dset = SS_DATASET();
   dsets << &dset;
   speed_steps.clear();
   normvA.clear();
   models.clear();
   ri_noises.clear();
   ti_noises.clear();
   tinoises.clear();
   rinoises.clear();
}
