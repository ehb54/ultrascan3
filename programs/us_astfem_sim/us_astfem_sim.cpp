//! \file us_astfem_sim.cpp

#include "us_notify.h"
#include <QApplication>
#include <QScopedPointer>
#include <QScopedValueRollback>
#include <QTemporaryFile>

#include <cmath>

#include "us_astfem_math.h"
#include "us_astfem_rsa.h"
#include "us_astfem_sim.h"
#include "us_buffer_gui.h"
#include "us_clipdata.h"
#include "us_convert.h"
#include "us_db2.h"
#include "us_db_provider.h"
#include "us_defines.h"
#include "us_experiment.h"
#include "us_gui_settings.h"
#include "us_gui_util.h"
#include "us_hardware.h"
#include "us_headless_cli.h"
#include "us_lamm_astfvm.h"
#include "us_math2.h"
#include "us_model_gui.h"
#include "us_rotor_gui.h"
#include "us_settings.h"
#include "us_sim_input_loader.h"
#include "us_sim_inputs.h"
#include "us_sim_optics.h"
#include "us_sim_params_gui.h"
#include "us_sim_record.h"
#include "us_sim_schedule.h"
#include "us_time_state.h"
#include "us_util.h"

// Directory and run-ID suffix for one speed of a multi-speed run.
// Six digits cover the simulator's 100000 rpm maximum.
static QString speed_suffix( int rpm )
{
   return QString::asprintf( "-%06d", rpm );
}

static bool has_nonideal_solute( const US_Model& model )
{
   if ( model.coSedSolute >= 0 )
   {
      return true;
   }
   for ( const US_Model::SimulationComponent& sc : model.components )
   {
      if ( sc.sigma != 0.0 || sc.delta != 0.0 )
      {
         return true;
      }
   }
   return false;
}

static US_Model correct_model_for_buffer( const US_Model& model, const US_Buffer& buffer, double temperature )
{
   US_Model corrected = model;
   for ( int jc = 0; jc < corrected.components.size(); jc++ )
   {
      US_Math2::SolutionData sol_data;
      sol_data.density   = buffer.density;
      sol_data.viscosity = buffer.viscosity;
      sol_data.manual    = buffer.manual;
      sol_data.vbar20    = corrected.components.at( jc ).vbar20;
      sol_data.vbar      = US_Math2::adjust_vbar20( sol_data.vbar20, temperature );

      US_Math2::data_correction( temperature, sol_data );

      if ( std::isfinite( sol_data.s20w_correction ) && std::abs( sol_data.s20w_correction ) > 1.0e-12 )
      {
         corrected.components[jc].s /= sol_data.s20w_correction;
      }
      else
      {
         // Neutral buoyancy in the buffer: the solute does not sediment
         corrected.components[jc].s = 0.0;
      }
      if ( std::isfinite( sol_data.D20w_correction ) && sol_data.D20w_correction > 0.0 )
      {
         corrected.components[jc].D /= sol_data.D20w_correction;
      }
   }
   return corrected;
}

namespace
{
// Centerpiece to record for a run. The parameters dialog only chooses between
// standard and band forming, so the current ID (the default, or the one from
// --centerpiece) is kept while its shape agrees with that choice.
int resolved_centerpiece_id( int sim_centerpiece_id, const US_SimulationParameters& simparams )
{
   QList<US_AbstractCenterpiece> cp_list;
   US_AbstractCenterpiece::read_centerpieces( nullptr, cp_list );

   double max_speed = 0.0;
   for ( const US_SimulationParameters::SpeedProfile& step : simparams.speed_step )
   {
      max_speed = qMax( max_speed, static_cast<double>( step.rotorspeed ) );
   }

   bool   current_is_band = false;
   int    rated_band_id   = -1; // First band-forming centerpiece rated for max_speed
   int    fastest_band_id = 8;  // Epon-Helmut 2-channel band forming
   double fastest_rpm     = -1.0;
   for ( const US_AbstractCenterpiece& cp : cp_list )
   {
      const bool is_band = ( cp.shape == "band forming" );
      if ( cp.serial_number == sim_centerpiece_id )
      {
         if ( is_band == simparams.band_forming )
         {
            return sim_centerpiece_id;
         }
         current_is_band = is_band;
      }
      if ( !is_band )
      {
         continue;
      }
      if ( rated_band_id < 0 && cp.maxRPM >= max_speed )
      {
         rated_band_id = cp.serial_number;
      }
      if ( cp.maxRPM > fastest_rpm )
      {
         fastest_band_id = cp.serial_number;
         fastest_rpm     = cp.maxRPM;
      }
   }

   if ( simparams.band_forming )
   {
      return rated_band_id >= 0 ? rated_band_id : fastest_band_id;
   }
   return current_is_band ? 1 : sim_centerpiece_id; // 1: Simulation 1-channel standard
}
} // namespace

// Buffer properties that only ASTFVM simulates, for user messages; empty if none.
static QString astfvm_only_buffers( const US_Buffer& buffer )
{
   const bool cosed = !buffer.cosed_component.isEmpty();
   if ( buffer.compressibility > 0.0 )
   {
      return cosed ? US_Astfem_Sim::tr( "Compressible co-sedimenting or gradient buffers" )
                   : US_Astfem_Sim::tr( "Compressible buffers" );
   }
   return cosed ? US_Astfem_Sim::tr( "Co-sedimenting or gradient buffers" ) : QString();
}

// Why a run needs ASTFVM, for the command-line warning.
static QString astfvm_reasons( const US_Model& model, const US_Buffer& buffer )
{
   QStringList reasons;
   if ( !buffer.cosed_component.isEmpty() )
   {
      reasons << "co-sedimenting/gradient buffer";
   }
   if ( buffer.compressibility > 0.0 )
   {
      reasons << "compressible buffer";
   }
   if ( has_nonideal_solute( model ) )
   {
      reasons << "non-ideal solute";
   }
   return reasons.join( ", " );
}

// US_Astfem_Sim constructor
US_Astfem_Sim::US_Astfem_Sim( QWidget* p, Qt::WindowFlags f )
   : US_Widgets( true, p, f )
{
   dbg_level           = US_Settings::us_debug();
   tmst_tfpath         = "";
   // GUI runs default to RA; --runtype overrides the output type.
   run_type            = "RA";

   setWindowTitle( "UltraScan3 Simulation Module" );
   setPalette( US_GuiSettings::frameColor() );
   init_simparams();
   meniscus_ar         = 5.8 + simparams.bottom_position - 7.2;
   stopFlag            = false;
   sim_failed          = false;
   movieFlag           = false;
   save_movie          = false;
   time_correctionFlag = false;
   imagedir            = US_Settings::tmpDir() + "/movies";

   // Initialize buffer density to default water @ 20C:
   buffer.density      = DENS_20W;
   buffer.viscosity    = VISC_20W;
   // A solution record needs a buffer ID and GUID; buffers on disk have ID "0"
   buffer.bufferID     = QStringLiteral( "0" );
   buffer.GUID         = QStringLiteral( "5e4d0f4c-6b0f-4c0e-9d45-20c0a1f5b3a1" );
   buffer.description  = tr( "Water (20 C)" );
   rotor               = US_Rotor::Rotor();
   rotor_calibration   = US_Rotor::RotorCalibration();
   astfem              = nullptr;
   astfvm              = nullptr;

   clean_etc_dir();

   QGridLayout* main     = new QGridLayout( this );
   main->setSpacing( 2 );
   main->setContentsMargins ( 2, 2, 2, 2 );
   main->setColumnStretch( 1, 1 );

   pb_changeModel        = us_pushbutton( tr( "Model Control") );
   pb_buffer             = us_pushbutton( tr( "Define Buffer"),         false );
   pb_simParms           = us_pushbutton( tr( "Simulation Parameters"), false );
   pb_rotor              = us_pushbutton( tr( "Select rotor"),          false );
   pb_start              = us_pushbutton( tr( "Start Simulation" ),     false );
   pb_stop               = us_pushbutton( tr( "Stop Simulation" ),      false );
   pb_saveSim            = us_pushbutton( tr( "Save Simulation" ),      false );
   QPushButton* pb_help  = us_pushbutton( tr( "Help" )  );
   QPushButton* pb_close = us_pushbutton( tr( "Close" ) );
   QPalette pa( pb_close->palette() );
   te_status             = us_textedit();
   te_status->setPalette( pa );
   te_status->setTextBackgroundColor( pa.color( QPalette::Window ) );
   te_status->setTextColor(           pa.color( QPalette::WindowText ) );
   QFontMetrics fm( te_status->font() );
   te_status->setMaximumHeight( fm.lineSpacing() * 25 / 2 );

   QGridLayout* movie      = us_checkbox( "Show Movie", ck_movie, movieFlag );
   QGridLayout* lo_svmovie = us_checkbox( "Save Movie", ck_savemovie, false );
   QGridLayout* timeCorr   = us_checkbox( "Use Time Correction", ck_timeCorr,
                                           time_correctionFlag );
   QBoxLayout* buttonbox   = new QVBoxLayout;
   QBoxLayout* timeSpeed   = new QHBoxLayout;
   QBoxLayout* completion  = new QHBoxLayout;


   buttonbox->addWidget( pb_changeModel );
   buttonbox->addWidget( pb_buffer );
   buttonbox->addWidget( pb_simParms );
   buttonbox->addWidget( pb_rotor );
   buttonbox->addLayout( movie );
   buttonbox->addLayout( lo_svmovie );
   buttonbox->addLayout( timeCorr );
   buttonbox->addWidget( pb_start );
   buttonbox->addWidget( pb_stop );
   buttonbox->addWidget( pb_saveSim );
   buttonbox->addWidget( pb_help );
   buttonbox->addWidget( pb_close );
   buttonbox->addWidget( te_status );
   buttonbox->addStretch();

   connect( pb_changeModel,&QAbstractButton::clicked,
            this,          &US_Astfem_Sim::new_model );
   connect( pb_buffer,     &QAbstractButton::clicked,
            this,          &US_Astfem_Sim::new_buffer );
   connect( pb_simParms,   &QAbstractButton::clicked,
            this,          &US_Astfem_Sim::sim_parameters );
   connect( pb_rotor,      &QAbstractButton::clicked,
            this,          &US_Astfem_Sim::select_rotor );
   connect( ck_savemovie,  &QAbstractButton::toggled,
            this,          &US_Astfem_Sim::update_save_movie );
   connect( ck_timeCorr,   &QAbstractButton::clicked,
            this,          &US_Astfem_Sim::update_time_corr );
   connect( pb_start,      &QAbstractButton::clicked,
            this,          &US_Astfem_Sim::start_simulation );
   connect( pb_stop,       &QAbstractButton::clicked,
            this,          &US_Astfem_Sim::stop_simulation );
   connect( pb_saveSim,    &QAbstractButton::clicked,
            this,          &US_Astfem_Sim::save_scans );
   connect( pb_help,       &QAbstractButton::clicked,
            this,          &US_Astfem_Sim::help );
   connect( pb_close,      &QAbstractButton::clicked,
            this,          &QWidget::close );

   main->addLayout( buttonbox, 0, 0 );


   // Right Column
   QBoxLayout* plot = new QVBoxLayout;

   // Simulation Plot
   plot1            = new US_Plot( moviePlot,
                                   tr( "Simulation Window" ),
                                   tr( "Radius (cm)" ),
                                   tr( "Concentration" ) );
   us_grid  ( moviePlot );
   moviePlot->setMinimumSize( 600, 275);
   moviePlot->setAxisScale( QwtPlot::yLeft, 0.0, 2.0 );
   moviePlot->setAxisScale( QwtPlot::xBottom, simparams.meniscus, simparams.bottom );

   plot->addLayout( plot1 );


   QLabel* lb_time  = us_label( tr( "Time [s]:" ) );
   lcd_time         = us_lcd( 7, 0 );
   QLabel* lb_speed = us_label( tr( "Current Speed [rpm]:" ) );
   lcd_speed        = us_lcd( 6, 0 );
   QLabel* lb_scan  = us_label( tr( "Current Scan:" ) );
   lcd_scan         = us_lcd( 5, 0 );
   lb_time->setAlignment ( Qt::AlignCenter );
   lb_speed->setAlignment( Qt::AlignCenter );
   lb_scan->setAlignment( Qt::AlignCenter );

   timeSpeed->addWidget( lb_time );
   timeSpeed->addWidget( lcd_time );
   timeSpeed->addWidget( lb_speed );
   timeSpeed->addWidget( lcd_speed );
   timeSpeed->addWidget( lb_scan );
   timeSpeed->addWidget( lcd_scan );

   // Saved Scans
   plot2              = new US_Plot( scanPlot,
                                     tr( "Saved Scans" ),
                                     tr( "Radius (cm)" ),
                                     tr( "Concentration" ),
                                     true, "Concentration", "rainbow" );
   QwtPlotGrid* grid2 = us_grid  ( scanPlot );
   grid2->enableX(    true );
   grid2->enableY(    true );
   scanPlot->setMinimumSize( 600, 275);
   scanPlot->setAxisScale( QwtPlot::yLeft,   0.0, 2.0 );
   scanPlot->setAxisScale( QwtPlot::xBottom, simparams.meniscus, simparams.bottom );

   lb_component  = us_label( tr( "Component:" ) );
   lcd_component = us_lcd  ( 7, 0 );
   lb_progress   = us_label( tr( "% Completed:" ) );
   progress_value = 0;
   progress_maximum = 100;
   progress      = us_progressBar( 0, progress_maximum, progress_value );

   lb_component->setAlignment ( Qt::AlignCenter );
   lb_progress->setAlignment ( Qt::AlignCenter );

   completion->addWidget( lb_component );
   completion->addWidget( lcd_component );
   completion->addWidget( lb_progress );
   completion->addWidget( progress );

   plot->addLayout( timeSpeed );
   plot->addLayout( plot2 );
   plot->addLayout( completion );

   main->addLayout( plot, 0, 1 );
   // initialize variables
   total_conc = 0.0;
   times_comp = 0.0; // gets updated by change_status
   icomponent = 0;
   ncomponent = 0; // gets updated by change_status
   curve_count = 0;
   image_count = 0;


   change_status();
}

// Initialize the simulation from command-line arguments.
int US_Astfem_Sim::init_from_args( const US_SimCliArgs& args )
{
   // check if model is to be loaded
   bool gui_needed       = !args.close;
   bool error_occured = false;
   // Abort only when an explicitly requested input fails to load.
   bool loaded_model     = true;
   bool loaded_buffer    = true;
   bool loaded_simparams = true;
   bool loaded_rotor     = true;
   int  rotor_holes      = -1;
   bool errors_to_cl     = args.errors_cl;
   // Model, buffer and rotor come from the database or the local data
   // folders, as the data location says, without any dialog.
   const std::unique_ptr<IUS_DB2> inputs_db        = openSimInputDatabase( args );
   // The mesh type asked for: the --simparams file's, else the one in use now.
   US_SimulationParameters::MeshType requested_mesh   = simparams.meshType;
   // load model
   if ( !args.model.isEmpty() )
   {
      US_Model temp_model;
      QString  load_error;
      if ( US_SimInputLoader::model( args.model, inputs_db.get(), US_Settings::us_inv_ID(), temp_model, load_error ) )
      {
         change_model( temp_model );
      }
      else
      {
         reportSimInputFailure( "model", args.model, load_error, errors_to_cl, gui_needed, error_occured );
         loaded_model = false;
      }
   }
   // load buffer
   if ( !args.buffer.isEmpty() )
   {
      US_Buffer loaded;
      QString   load_error;
      if ( US_SimInputLoader::buffer( args.buffer, inputs_db.get(), US_Settings::us_inv_ID(), loaded, load_error ) )
      {
         change_buffer( loaded );
      }
      else
      {
         reportSimInputFailure( "buffer", args.buffer, load_error, errors_to_cl, gui_needed, error_occured );
         loaded_buffer = false;
      }
   }
   // load simulation parameters if needed
   if ( !args.simparams.isEmpty() )
   {
      QString          load_id = args.simparams;
      US_SimParamsGui* dialog = new US_SimParamsGui( simparams );
      bool success = dialog->load_params( load_id, simparams );
      dialog->close();
      if ( !success ) {
         reportHeadlessLoadFailure( "simparams", load_id, errors_to_cl, gui_needed, error_occured );
         loaded_simparams = false;
      }
      else {
         // The file omits bottom_position; mirror the loaded at-rest bottom.
         // An explicit --centerpiece overrides it below.
         simparams.bottom_position = simparams.bottom;
         requested_mesh            = simparams.meshType;
         if ( simparams.meshType == US_SimulationParameters::ASTFVM )
         {
            astfvm_auto_selected = false;
         }
         else if ( buffer.compressibility > 0.0 || !buffer.cosed_component.isEmpty() || has_nonideal_solute( system ) )
         {
            simparams.meshType   = US_SimulationParameters::ASTFVM;
            astfvm_auto_selected = true;
         }
         else
         {
            astfvm_auto_selected = false;
         }
         set_parameters();
      }
      delete dialog;
   }
   if ( requested_mesh != US_SimulationParameters::ASTFVM && simparams.meshType == US_SimulationParameters::ASTFVM )
   {
      qWarning().noquote() << "US_Astfem_Sim: promoting simulation meshType to ASTFVM, required by:"
                           << astfvm_reasons( system, buffer );
   }
   // load rotor if needed
   if ( !args.rotor.isEmpty() )
   {
      US_SimInputLoader::RotorChoice choice;
      QString                        load_error;
      if ( US_SimInputLoader::rotor( args.rotor, inputs_db.get(), choice, load_error ) )
      {
         this->rotor              = choice.rotor;
         this->rotor_calibration  = choice.calibration;
         simparams.rotorcoeffs[0] = choice.coeff1;
         simparams.rotorcoeffs[1] = choice.coeff2;
         simparams.rotorCalID     = QString::number( choice.calibration.ID );
         rotor_holes              = choice.holes;
      }
      else
      {
         reportSimInputFailure( "rotor", args.rotor, load_error, errors_to_cl, gui_needed, error_occured );
         loaded_rotor = false;
      }
   }

   // A centerpiece selects the row geometry and overrides the loaded bottom.
   // Preserve rotorCalID so its calibration remains in effect.
   // A channel letter implies its centerpiece row (S, A and B are row 0).
   int channel_row = -1;
   if ( args.channel != 0 )
   {
      QString unused;
      US_AbstractCenterpiece::parse_channel( QString( args.channel ), channel_row, unused );
   }

   if ( args.centerpiece >= 0 || args.centerpiece_row >= 0 )
   {
      // US_SimCli has validated both values.
      int cp = qMax( 0, args.centerpiece );
      int ch = args.centerpiece_row >= 0 ? args.centerpiece_row : qMax( 0, channel_row );

      if ( channel_row >= 0 && ch != channel_row )
      {
         reportHeadlessLoadFailure(
            "centerpiece",
            QString( US_SimCli::channelRowMismatchMessage ).arg( QChar( args.channel ) ).arg( channel_row ).arg( ch ),
            errors_to_cl,
            gui_needed,
            error_occured );
      }
      else
      {
         QString range_error = US_AbstractCenterpiece::validate( cp, ch );
         if ( !range_error.isEmpty() )
         {
            reportHeadlessLoadFailure( "centerpiece", range_error, errors_to_cl, gui_needed, error_occured );
         }
         else if ( !simparams.setHardware( nullptr, simparams.rotorCalID, cp, ch ) )
         { // Reject invalid geometry instead of using the default bottom.
            reportHeadlessLoadFailure(
               "centerpiece", "hardware definitions could not be applied", errors_to_cl, gui_needed, error_occured );
         }
         else
         { // Record the selected centerpiece in the experiment record.
            QList<US_AbstractCenterpiece> cp_list;
            US_AbstractCenterpiece::read_centerpieces( nullptr, cp_list );
            sim_centerpiece_id = cp_list[cp].serial_number;

            // Keep simparams.bottom at rest in sync with bottom_position and
            // preserve a positive band_volume when switching to a band-forming
            // centerpiece. Rebuild the radial grid if simparams was loaded.
            simparams.bottom = simparams.bottom_position;
            if ( simparams.band_forming && simparams.band_volume <= 0.0 )
            {
               simparams.band_volume = 0.015;
            }
            if ( !args.simparams.isEmpty() && loaded_simparams )
            {
               set_parameters();
            }
         }
      }
   }

   // CLI overrides for output type and reproducible identifiers.
   if ( !args.guid_seed.isEmpty() )
   {
      guid_seed = args.guid_seed;
   }

   if ( !args.edit_stamp.isEmpty() )
   {
      edit_stamp = args.edit_stamp;
   }

   if ( !args.run_type.isEmpty() )
   {
      run_type = args.run_type;
   }

   if ( !args.description.isEmpty() )
   {
      sim_description = args.description;
   }

   // Default output triple: cell 1, channel S.
   if ( args.cell != 0 )
   {
      sim_cell = args.cell;

      // The CLI allows 1 to 8; a loaded rotor may have fewer holes.
      if ( rotor_holes > 0 && sim_cell > rotor_holes )
      {
         reportHeadlessLoadFailure( "cell",
                                    QString( US_SimCli::cellBeyondRotorMessage ).arg( sim_cell ).arg( rotor_holes ),
                                    errors_to_cl,
                                    gui_needed,
                                    error_occured );
      }
   }

   if ( args.channel != 0 )
   {
      sim_channel = args.channel;
   }

   if ( args.noise_seed != 0 )
   {
      noise_seed = args.noise_seed;
   }

   if ( args.od_limit > 0.0 )
   {
      od_limit = args.od_limit;
   }

   {
      const QString problem = schedule_problem();
      if ( !problem.isEmpty() )
      {
         reportHeadlessLoadFailure( "simparams", problem, errors_to_cl, gui_needed, error_occured );
      }
   }

   if ( interference_mode() )
   {
      const QString problem = US_SimOptics::interferenceProblem( simparams.interference );
      if ( !problem.isEmpty() )
      {
         reportHeadlessLoadFailure( "simparams", problem, errors_to_cl, gui_needed, error_occured );
      }
   }

   if ( intensity_mode() || wavelength_scan_mode() )
   {
      QString problem = US_SimOptics::intensityProblem( simparams.intensity );
      if ( wavelength_scan_mode() )
      {
         if ( !simparams.wavelength_scan.given )
         {
            problem = US_SimCli::wavelengthScanMessage;
         }
         else if ( problem.isEmpty() )
         { // The position is checked against the cell when the run is saved.
            problem = US_SimOptics::wavelengthScanProblem( simparams.wavelength_scan, 0.0, 0.0 );
         }
      }
      if ( US_SimOptics::referenceChannel( sim_channel ) == 0 )
      {
         problem = QString( US_SimCli::intensityChannelMessage ).arg( QChar( sim_channel ) );
      }
      else if ( od_limit > 0.0 )
      {
         problem = US_SimCli::intensityOdLimitMessage;
      }
      if ( !problem.isEmpty() )
      {
         reportHeadlessLoadFailure( "runtype", problem, errors_to_cl, gui_needed, error_occured );
      }
   }
   // set movie flag if needed
   if ( args.movie && ck_movie != nullptr )
   {
      ck_movie->setChecked( true );
      movieFlag = true;
   }
   // set timecorr flag if needed
   if ( args.timecorr && ck_timeCorr != nullptr )
   {
      ck_timeCorr->setChecked( true );
      time_correctionFlag = true;
   }
   // check save directory
   if ( !args.save.isEmpty() )
   {
      // Check whether the path exists and is writable.
      QString save_path = args.save;
      QDir dir( save_path );
      if ( !dir.exists() )
      {
         if ( errors_to_cl )
         {
            qDebug() << "Error: save directory does not exist:" << save_path;
            exit( 2 );
         }
         error_occured = true;
         gui_needed = true;
      }
      else
      {
         // A stale file from a previous run into the same directory (an
         // edit XML with a different timestamp, a noise CSV from a run
         // that had noise, ...) would otherwise sit alongside the new
         // output and confuse a later loadData(). A multi-speed run
         // writes each speed step into a sibling directory suffixed with
         // its rpm (see speed_suffix()) rather than into save_path itself,
         // so save_path alone can look empty while a stale per-speed
         // directory from an earlier run is not; check those too.
         QStringList candidate_dirs;
         candidate_dirs << save_path;
         for ( int jd = 0; jd < simparams.speed_step.size(); jd++ )
         {
            candidate_dirs << save_path + speed_suffix( simparams.speed_step[jd].rotorspeed );
         }

         QStringList nonempty_dirs;
         for ( const QString& candidate : candidate_dirs )
         {
            QDir cdir( candidate );
            if ( cdir.exists() && !cdir.isEmpty() )
            {
               nonempty_dirs << candidate;
            }
         }

         // Refuse a non-empty directory rather than clear it: the path comes
         // straight from the command line, so a typo must never delete files.
         if ( !nonempty_dirs.isEmpty() )
         {
            if ( errors_to_cl )
            {
               qDebug() << "Error: save directory is not empty; choose an empty "
                           "or new directory:"
                        << nonempty_dirs;
               exit( 2 );
            }
            error_occured = true;
            gui_needed    = true;
         }
         else
         {
            // Check whether a file can be created in the directory, without
            // risking a collision with a same-named file the user already has.
            QTemporaryFile probe( dir.filePath( "us_astfem_sim_writable_XXXXXX" ) );
            if ( !probe.open() )
            {
               if ( errors_to_cl )
               {
                  qDebug() << "Error: save directory is not writable:" << save_path;
                  exit( 2 );
               }
               error_occured = true;
               gui_needed    = true;
            }
         }
      }
   }


   if ( !error_occured && loaded_model && loaded_buffer && loaded_simparams && loaded_rotor  )
   {
      // no error yet
      if ( args.start )
      {
         // start simulation
         start_simulation();

         if ( sim_failed )
         { // Do not save an unsuccessful simulation.
            DbgLv( 0 ) << "US_Astfem_Sim: simulation failed; nothing was saved";
            error_occured = true;
         }
         else if ( !args.save.isEmpty() )
         {
            // check if path is accessible and writable
            QString save_path = args.save;
            if ( !save_simulation( save_path, true, true ) )
            {
               DbgLv( 0 ) << "US_Astfem_Sim: save_simulation failed for" << save_path;
               error_occured = true;
            }
         }
      }
   }
   else
   {
      gui_needed = true;
   }
   if ( error_occured ) {
      return 2;
   }
   if ( gui_needed )
   {
      return 1;
   }
   return 0;
}

// Initialize simulation parameters
void US_Astfem_Sim::init_simparams( void )
{
   US_SimulationParameters::SpeedProfile sp;
   QString rotor_calibr = "0";
   double  rpm          = 45000.0; // Initialized rotor speed

   // set up bottom start and rotor coefficients from hardware file
   simparams.setHardware( nullptr, rotor_calibr, 0, 0 );

   // Store meniscus and bottom at rest; rotor stretch is applied per speed during simulation.
   double bottom        = simparams.bottom_position;
   double menisc_curr   = 5.8 + bottom - simparams.bottom_position;

   simparams.mesh_radius.clear();
   simparams.speed_step .clear();

   sp.duration_hours    = 2;         // Initialized experiment duration hours
   sp.duration_minutes  = 30.0;      // Initialized experiment duration minutes
   sp.delay_hours       = 0;    // Initialized time for accelerating from current rotor speed to next rotor speed in hours
   sp.delay_minutes     = 20.0; // Initialized time for accelerating from current rotor speed to next rotor speed in minutes
   sp.rotorspeed        = (int)rpm;  // Initialized rotor speed
   sp.avg_speed         = rpm;       // Initialized average speed
   sp.set_speed         = (int)rpm;  // Initialized set speed
   sp.scans             = 30;        // Initialized number of scans
   sp.acceleration      = 400;       // Acceleration speed of the rotor
   sp.acceleration_flag = true;      // Flag used for acceleration zone
   sp.delay_minutes     =( double)(sp.rotorspeed/(60.0*sp.acceleration));// Minimum delay ie. time to accelerate the rotor
   simparams.speed_step << sp;

   simparams.simpoints         = 200;    // Initialized number of radial grid points
   simparams.radial_resolution = 0.001;  // Increment in radial experimental grid
   simparams.meshType          = US_SimulationParameters::ASTFEM; // Used for solver option
   simparams.gridType          = US_SimulationParameters::MOVING; // Used for grid option
   simparams.meniscus          = menisc_curr;    // Meniscus for simulation
   simparams.bottom            = bottom;         // Bottom for simulation
   simparams.rnoise            = 0.0;
   simparams.lrnoise           = 0.0;
   simparams.tinoise           = 0.0;
   simparams.rinoise           = 0.0;
   simparams.baseline          = 0.0;
   simparams.band_volume       = 0.015;
   simparams.rotorCalID        = rotor_calibr;
   simparams.band_forming      = false;
   astfvm_auto_selected        = false;
}

void US_Astfem_Sim::new_model( void )
{
   // Open on an empty model: a named one would be pre-listed and stop
   // "List Available Models" from reading the disk or database.
   // Cancelling leaves the current model in place.
   US_Model     selected;
   US_ModelGui* dialog = new US_ModelGui( selected );
   connect( dialog, &US_ModelGui::valueChanged, this, &US_Astfem_Sim::change_model );
   dialog->exec();
}

void US_Astfem_Sim::change_model( US_Model m )
{
   system      = m;
   pb_buffer  ->setEnabled( true );
   pb_simParms->setEnabled( true );
   pb_rotor->setEnabled(true);
   pb_saveSim->setEnabled( false );
   // set default of FVM if model or buffer is non-ideal
   if ( has_nonideal_solute( system ) || buffer.compressibility > 0.0 || !buffer.cosed_component.isEmpty() )
   {
      if ( simparams.meshType != US_SimulationParameters::ASTFVM )
      {
         simparams.meshType   = US_SimulationParameters::ASTFVM;
         astfvm_auto_selected = true;
      }
   }
   else // normal (ideal) default
   {
      simparams.meshType   = US_SimulationParameters::ASTFEM;
      astfvm_auto_selected = false;
   }

   change_status();

   ncomponent  = system.components.size();
   icomponent  = 1;
}

void US_Astfem_Sim::new_buffer( void )
{
   US_BufferGui* dialog = new US_BufferGui( true, buffer );

   connect( dialog, qOverload<US_Buffer>( &US_BufferGui::valueChanged ), this, &US_Astfem_Sim::change_buffer );

   dialog->exec();
   qApp->processEvents();
}

void US_Astfem_Sim::change_buffer( US_Buffer b )
{
   const bool prev_nonideal_buf = buffer.compressibility > 0.0 || !buffer.cosed_component.isEmpty();
   buffer                       = b;
   const bool new_nonideal_buf  = buffer.compressibility > 0.0 || !buffer.cosed_component.isEmpty();
   pb_saveSim->setEnabled( false );

   if ( new_nonideal_buf )
   {
      if ( simparams.meshType != US_SimulationParameters::ASTFVM )
      {
         simparams.meshType   = US_SimulationParameters::ASTFVM;
         astfvm_auto_selected = true;
      }
   }
   else if ( prev_nonideal_buf && !has_nonideal_solute( system ) && astfvm_auto_selected )
   {
      simparams.meshType   = US_SimulationParameters::ASTFEM;
      astfvm_auto_selected = false;
   }

   change_status();
}

// Report on new simulation parameters
void US_Astfem_Sim::change_status()
{
   QStringList mtyps;
   mtyps << "ASTFEM" << "CLAVERIE" << "MOVING_HAT" << "USER" << "ASTFVM";
   QString simtype = mtyps[ (int)simparams.meshType ];

   int    dhrs  = simparams.speed_step[ 0 ].duration_hours;
   double dmns  = simparams.speed_step[ 0 ].duration_minutes;
   int    scns  = simparams.speed_step[ 0 ].scans;
   double spdls = simparams.speed_step[ 0 ].rotorspeed;
   int    nspd  = simparams.speed_step.count();

   for ( int ii = 1; ii < nspd; ii++ )
   {
      dhrs     += simparams.speed_step[ ii ].duration_hours;
      dmns     += simparams.speed_step[ ii ].duration_minutes;
      scns     += simparams.speed_step[ ii ].scans;
      spdls     = simparams.speed_step[ ii ].rotorspeed;
   }

   if ( dmns > 59 )
   {
      int khrs = dmns / 60;
      dmns    -= ( khrs * 60.0 );
      dhrs    += khrs;
   }

   times_comp   = dhrs * 3600.0 + dmns * 60.0;
   ncomponent   = system.components.size();
DbgLv(1) << "ASIM: chg_stat: ncomponent" << ncomponent << "times_comp" << times_comp;
   times_comp   = qMax( 100.0, times_comp );
   ncomponent   = qMax( 1, ncomponent );
   int maxts    = ncomponent * 100;
DbgLv(1) << "ASIM: chg_stat:  times_comp" << times_comp << "maxts" << maxts;
   progress->setRange( 1, maxts );
DbgLv(1) << "ASIM: chg_stat:  times_comp" << times_comp << "maxts" << maxts;

   te_status->setText( tr(
      "Model:\n  %1\n"
      "Buffer (density/viscosity/compress.):\n  %2 / %3 / %4\n"
      "SimParams (type/duration/scans):\n  %5 / %6 h %7 m / %8\n"
      "Speeds:  %9    Last speed:  %10" )
      .arg( system.description ).arg( buffer.density ).arg( buffer.viscosity )
      .arg( buffer.compressibility ).arg( simtype )
      .arg( dhrs ).arg( dmns ).arg( scns )
      .arg( nspd ).arg( spdls ) );
}

void US_Astfem_Sim::select_rotor(void)
{
   US_Rotor::Rotor rotor;
   US_Rotor::RotorCalibration calibration;

   US_Disk_DB_Controls*    disk_controls;
   disk_controls     = new US_Disk_DB_Controls( US_Disk_DB_Controls::Default );
   int dbdisk = ( disk_controls->db() ) ? US_Disk_DB_Controls::DB
                                        : US_Disk_DB_Controls::Disk;
DbgLv(1) << "dbdisk_from_us_astfem_sim" << dbdisk;

   US_RotorGui* rotorInfo = new US_RotorGui( true,    // signal_wanted
                                             dbdisk,
                                             rotor, calibration );

   connect( rotorInfo, &US_RotorGui::RotorCalibrationSelected, this, &US_Astfem_Sim::assignRotor );
   rotorInfo->exec();
DbgLv(1) << "simparams_rotorcoeffs" << simparams.rotorcoeffs[0] << simparams.rotorcoeffs[1];
}

void US_Astfem_Sim::assignRotor( US_Rotor::Rotor& rot, US_Rotor::RotorCalibration& calibration )
{
DbgLv(1) << "assignrotor is called" << calibration.coeff1 << calibration.coeff2;
   simparams.rotorcoeffs[0]   = calibration.coeff1;
   simparams.rotorcoeffs[1]   = calibration.coeff2;
   simparams.rotorCalID       = QString::number( calibration.ID );
   rotor = rot;
   pb_saveSim->setEnabled( false );
   DbgLv( 1 ) << "simparams_assign" << simparams.rotorcoeffs[0] << simparams.rotorcoeffs[1];
}

void US_Astfem_Sim::sim_parameters( void )
{
   simparams.meniscus = meniscus_ar;
   simparams.bottom   = simparams.bottom_position;
   DbgLv( 1 ) << "SimPar:MAIN:simp: nspeed" << simparams.speed_step.count() << "speed0" << simparams.speed_step[0].rotorspeed;

   const US_SimulationParameters::MeshType prev_mesh = simparams.meshType;
   US_SimParamsGui*                        dialog    = new US_SimParamsGui( simparams );

   connect( dialog,
            &US_SimParamsGui::complete,
            this,
            [this, prev_mesh]()
            {
               const QString fvm_buffers = astfvm_only_buffers( buffer );
               if ( !fvm_buffers.isEmpty() && simparams.meshType != US_SimulationParameters::ASTFVM )
               {
                  US_Notify::warning( this,
                                      tr( "ASTFVM Required" ),
                                      tr( "%1 require the ASTFVM solver.\n"
                                          "The mesh type has been restored to ASTFVM." )
                                         .arg( fvm_buffers ) );
                  simparams.meshType   = US_SimulationParameters::ASTFVM;
                  astfvm_auto_selected = true;
               }
               else if ( simparams.meshType != prev_mesh )
               {
                  astfvm_auto_selected = false;
               }
               set_parameters();
            } );

   dialog->exec();
}

void US_Astfem_Sim::set_parameters( void )
{
   pb_saveSim->setEnabled( false );
   // Below, the speed steps are rebuilt from this call's time state. A run's
   // record is written from the steps as they were given instead, by the
   // simparams file or the parameters dialog: any change from the last
   // rebuilt steps is a newly given set.
   if ( !US_SimSchedule::sameSpeedSteps( simparams.speed_step, rebuilt_steps ) )
   {
      loaded_steps = simparams.speed_step;
   }
   if ( simparams.schedule.given )
   { // Rebuilding a hardware-dependent grid must keep the configured step windows.
      simparams.speed_step = loaded_steps;
   }

   meniscus_ar   = simparams.meniscus; // Meniscus at rest
   simparams.sim = true;
   pb_start  ->setEnabled( true );
DbgLv(1) << "SimPar:MAIN:SetP:  nspeed" << simparams.speed_step.count()
 << "speed0" << simparams.speed_step[0].rotorspeed << "meniscus_ar" << meniscus_ar;
if ( dbg_level > 0 )
{
   simparams.debug();
}
DbgLv(1) << "==SimPar:MAIN:SetP";

   // Initialize all-speed raw data
   sim_data_all.xvalues .clear();
   sim_data_all.scanData.clear();
   sim_data_all.type[0] = run_type.at( 0 ).toLatin1();
   sim_data_all.type[1] = run_type.at( 1 ).toLatin1();

   QString guid = US_SimRecord::guid( guid_seed, "raw.all" );
   US_Util::uuid_parse( guid, (uchar*)sim_data_all.rawGUID );

   sim_data_all.cell        = sim_cell;
   sim_data_all.channel     = sim_channel;
   sim_data_all.description = sim_description;

   int points = qRound( ( simparams.bottom - simparams.meniscus ) / simparams.radial_resolution ) + 1;

   sim_data_all.xvalues.resize( points ); // Sets the size of radial grid points array

   for ( int jp = 0; jp < points; jp++ )
   {   // Calculate the radial grid points
      sim_data_all.xvalues[ jp ] = simparams.meniscus
                                   + jp * simparams.radial_resolution;
   }
   DbgLv( 1 ) << "SimPar:MAIN:SetP:  points" << points << "rad0 radn" << sim_data_all.xvalues[0]
              << sim_data_all.xvalues[points - 1];


   // Fill in speed steps with scan times and omega^2t; build raw data
   double s_speed = 0.0;
   int    nstep   = simparams.speed_step.count();

   double previous_speed = 0.0;
   double previous_time  = 0.0;
   double previous_w2t   = 0.0;
   schedule_firsts.clear();
   schedule_counts.clear();
   for ( int jj = 0; jj < nstep; jj++ )
   {
      US_SimulationParameters::SpeedProfile* sp = &simparams.speed_step[jj];
      if ( nstep > 0 && sp->set_speed < 1.0 )
      { // For multi-speed, insure values for set and average speeds
         s_speed       = qRound( sp->rotorspeed * 0.01 ) * 100.0;
         sp->set_speed = s_speed;
         sp->avg_speed = sp->rotorspeed;
      }
      const double    target_speed       = ( sp->set_speed == 0.0 ) ? sp->rotorspeed : sp->set_speed;
      const double    delay              = qRound( sp->delay_hours * 3600.0 + sp->delay_minutes * 60.0 );
      const double    duration           = qRound( sp->duration_hours * 3600.0 + sp->duration_minutes * 60.0 );
      const double    scanning_time      = duration - delay;
      const double    time_between_scans = ( sp->scans > 1 ) ? scanning_time / static_cast<double>( sp->scans - 1 ) : 0.0;
      US_DataIO::Scan scandata;
      scandata.temperature = simparams.temperature;
      scandata.rpm         = target_speed;
      scandata.wavelength  = system.wavelength;
      scandata.plateau     = 0.0;
      scandata.delta_r     = simparams.radial_resolution;
      scandata.rvalues.fill( 0.0, points );
      if ( simparams.schedule.given )
      {
         schedule_firsts << previous_time + delay;
         schedule_counts << sp->scans;
      }
      for ( int s = 0; s < sp->scans; s++ )
      {
         // A schedule staggers this channel's slot within the run's cycles.
         scandata.seconds = simparams.schedule.given
                               ? static_cast<double>( US_SimSchedule::scanTime( simparams.schedule, previous_time + delay, s ) )
                               : static_cast<double>( qRound( previous_time + delay + time_between_scans * s ) );
         scandata.omega2t = US_AstfemMath::calc_omega2t(
            previous_w2t, previous_speed, previous_time, target_speed, sp->acceleration, scandata.seconds );
         if ( s == 0 )
         {
            sp->time_first = scandata.seconds;
            sp->w2t_first  = scandata.omega2t;
            if ( sp->scans == 1 )
            {
               sp->time_last = sp->time_first;
               sp->w2t_last  = sp->w2t_first;
            }
         }
         else if ( s == sp->scans - 1 )
         {
            sp->time_last = scandata.seconds;
            sp->w2t_last  = scandata.omega2t;
         }
         DbgLv( 1 ) << "SimPar:MAIN:SetP: js time omega2t " << s << scandata.seconds << scandata.omega2t;
         sim_data_all.scanData << scandata;
      }
      if ( simparams.schedule.given && sp->scans > 0 )
      { // Chain from the configured step end, as writetimestate() does.
         // The final scan cycle can be much earlier, but does not end the step.
         const double step_end = previous_time + duration;
         previous_w2t =
            US_AstfemMath::calc_omega2t( previous_w2t, previous_speed, previous_time, target_speed, sp->acceleration, step_end );
         previous_time = step_end;
      }
      else
      {
         previous_time = sp->time_last;
         previous_w2t  = sp->w2t_last;
      }
      previous_speed = target_speed;
   }

   // Create a timestate for this speed profile set
   if ( !tmst_tfpath.isEmpty()  ||
        QFile( tmst_tfpath ).exists() )
   {  // Remove any previous temporary TMST
      QString tdef_tfpath = QString( tmst_tfpath )
                            .replace( ".tmst", ".xml" );
      QFile( tmst_tfpath ).remove();
      QFile( tdef_tfpath ).remove();
   }

   tmst_tfpath          = US_Settings::tmpDir() + "/p"
                          + QString::number( getpid() ) + "t"
                          + QDateTime::currentDateTime().toUTC()
                            .toString( "yyMMddhhmmss" )
                          + ".time_state.tmst";

   // A scheduled run's time state marks every slot's scans, not just this
   // channel's: the speed steps are read back from its first and last marked
   // scans, and they must come out the same for every channel of the run.
   US_DataIO::RawData marked = sim_data_all;
   if ( simparams.schedule.given && !sim_data_all.scanData.isEmpty() )
   {
      marked = US_SimSchedule::markedData( sim_data_all,
                                           US_SimSchedule::runMarkers( simparams.schedule, schedule_firsts, schedule_counts ) );
   }

   if ( US_AstfemMath::writetimestate( tmst_tfpath, simparams, marked ) < 0 )
   {
      qDebug() << "Error: could not write time state" << tmst_tfpath;
   }

   simparams.simSpeedsFromTimeState( tmst_tfpath );

   // Rebuild the speed steps (delay, first and last scan times and their
   // omega2t) from the time state, as the analysis programs do when they load
   // a run, so the steps this run records match what they will derive.
   simparams.speedstepsFromSSprof();
   rebuilt_steps = simparams.speed_step;
   if ( dbg_level > 0 )
   {
      simparams.debug();
   }

   // Report simulation parameters
   change_status();
}

void US_Astfem_Sim::stop_simulation( void )
{
   stopFlag  = true;

   if ( astfem )
      astfem->setStopFlag( stopFlag );

   if ( astfvm )
      astfvm->setStopFlag( stopFlag );
}

// Adjusts meniscus and bottom position based on rotor coefficients
void US_Astfem_Sim::adjust_limits( double speed )
{
   double stretch_value        = stretch( simparams.rotorcoeffs, speed );
   af_params.current_meniscus  = meniscus_ar               + stretch_value;
   af_params.current_bottom    = simparams.bottom_position + stretch_value;
DbgLv(1) << "ASIM: adjlim: stretch currmen currbott"
 << stretch_value << af_params.current_meniscus << af_params.current_bottom;
}

// Calculates stretch for rotor coefficients array and rpm
double US_Astfem_Sim::stretch( double* rotorcoeffs, double speed )
{
   return ( rotorcoeffs[ 0 ] * speed
          + rotorcoeffs[ 1 ] * sq( speed ) );
}

// Start simulation
void US_Astfem_Sim::start_simulation( void )
{
   sim_failed = false;
   interference_structure.clear(); // a new run draws its own fixed structure

   int           size_cv = system.components.size(); // Number of components in the system
   QVector<bool> reactVec( size_cv );                // Boolean array showing reaction case between system


   moviePlot->replot();
   curve_count = 0;
   image_count = 0;
   int nstep   = simparams.speed_step.size();
   dataPlotClear( scanPlot );
   scanPlot->setAxisAutoScale( QwtPlot::xBottom );
   scanPlot->replot();

   pb_stop->setEnabled( true );
   pb_start->setEnabled( false );
   pb_saveSim->setEnabled( false );

   // The astfem/astfvm simulation routines expects a dataset structure that
   // is initialized with a time and radius grid, and all concentration points
   // need to be set to zero. Each speed is a separate mfem_data set.
   sim_datas.resize( nstep );
   DbgLv( 1 ) << "start_simulation is called, steps:" << nstep;
   // Experimental grid setting starts from here
   int scan_offset = 0;
   for ( int jd = 0; jd < nstep; jd++ )
   {
      sim_datas[ jd ].xvalues .clear();
      sim_datas[ jd ].scanData.clear();
      sim_datas[jd].type[0] = run_type.at( 0 ).toLatin1();
      sim_datas[jd].type[1] = run_type.at( 1 ).toLatin1();

      // Each speed step is a separate run with its own raw GUID.
      QString guid = US_SimRecord::guid( guid_seed, QString( "raw.%1" ).arg( jd ) );
      US_Util::uuid_parse( guid, (uchar*)sim_datas[ jd ].rawGUID );

      sim_datas[jd].cell        = sim_cell;
      sim_datas[jd].channel     = sim_channel;
      sim_datas[jd].description = sim_description;

      simparams.meniscus      = meniscus_ar;
      simparams.bottom        = simparams.bottom_position;

      // Update meniscus and bottom
      adjust_limits( (double)simparams.speed_step[ jd ].rotorspeed );
      DbgLv( 1 ) << "start_simulation is called" << af_params.current_meniscus << af_params.current_bottom << "step=" << jd
                 << simparams.speed_step[jd].rotorspeed;

      // Number of radial grid points on the experimental grid; number of scans
      int points = qRound( ( af_params.current_bottom - af_params.current_meniscus ) / simparams.radial_resolution ) + 1;
      int nscans = simparams.speed_step[jd].scans;

      sim_datas[jd].xvalues.resize( points ); // Sets the size of radial grid points array

      for ( int jp = 0; jp < points; jp++ )
      { // Calculate the radial grid points
         sim_datas[jd].xvalues[jp] = af_params.current_meniscus + jp * simparams.radial_resolution;
      }
      DbgLv( 1 ) << "astfem_radial_ranges" << sim_datas[jd].xvalues[0] << sim_datas[jd].xvalues[points - 1]
                 << af_params.current_meniscus << af_params.current_bottom << jd;

      // Set the total size of scans for simulation
      sim_datas[jd].scanData.resize( nscans );

      int terpsize = ( points + 7 ) / 8;

      // For each scan set the informations for each scan on
      // the experimental grid.
      for ( int js = 0; js < nscans; js++ )
      {
         if ( scan_offset < sim_data_all.scanData.size() )
         {
            sim_datas[jd].scanData[js] = sim_data_all.scanData[scan_offset++];
         }
         sim_datas[jd].scanData[js].wavelength = system.wavelength;
         sim_datas[jd].scanData[js].plateau    = 0.0;
         sim_datas[jd].scanData[js].delta_r    = simparams.radial_resolution;
         sim_datas[jd].scanData[js].rvalues.fill( 0.0, points );
         sim_datas[jd].scanData[js].interpolated.fill( 0, terpsize );
      }
   }


   lb_progress->setText( tr( "% Completed:" ) );
   progress_text = lb_progress->text();
   progress->reset();
   lcd_component->display( 0 );
   lcd_scan->display( 0 );

   stopFlag         = false;

   simparams.mesh_radius.clear();
   simparams.sim    = true;
   simparams.firstScanIsConcentration = false;

   // Both ASTFEM and ASTFVM fill the composite dataset (sim_data_all).
   noise_to_composite = true;

   if ( system.associations.size() > 0 )
   {
      lb_component->setText( tr( "RA Step:" ) );
   }
   else
   {
      lb_component->setText( tr( "Component:" ) );
   }

   {
      const double                       bottom_ar = simparams.bottom_position;
      const QScopedValueRollback<double> guard_m( simparams.meniscus, meniscus_ar );
      const QScopedValueRollback<double> guard_b( simparams.bottom, bottom_ar );

      const int                          kscan  = sim_data_all.scanCount();
      const int                          points = qRound( ( bottom_ar - meniscus_ar ) / simparams.radial_resolution ) + 1;
      sim_data_all.xvalues.resize( points );

      // Initialize reading values to zero for all scans (all speeds), sized
      //  to this grid: a headless --centerpiece moves the bottom after
      //  set_parameters() laid out sim_data_all, and calculate() reads one
      //  radius per reading
      for ( int js = 0; js < kscan; js++ )
      {
         sim_data_all.scanData[js].rvalues.fill( 0.0, points );
         sim_data_all.scanData[js].interpolated.fill( 0, ( points + 7 ) / 8 );
      }

      for ( int jd = 0; jd < nstep; jd++ )
      {  // Set radius values for current speed's dataset
         const double stretch_fac = stretch( simparams.rotorcoeffs, simparams.speed_step[jd].rotorspeed );
         double       radval      = meniscus_ar + stretch_fac;
         sim_datas[jd].xvalues.resize( points );

         for ( int jp = 0; jp < points; jp++ )
         {
            sim_datas[jd].xvalues[jp] = radval;
            // Set radius value in composite dataset (for multi-speed)
            if ( jd == 0 )
               sim_data_all.xvalues[jp] = radval;
            radval += simparams.radial_resolution;
         }
         DbgLv( 1 ) << "out:astfem_radial_ranges" << sim_datas[jd].xvalues[0] << sim_datas[jd].xvalues[points - 1]
                    << af_params.current_meniscus << af_params.current_bottom << jd;
      }

      // Here we simulate on simulation grid and get
      // back the scans on desired grid i.e. either
      // experimental or simulation
      if ( simparams.meshType != US_SimulationParameters::ASTFVM )
      { // the normal case:  ASTFEM (finite element)
         const QString fvm_buffers = astfvm_only_buffers( buffer );
         if ( !fvm_buffers.isEmpty() )
         {
            const QString msg = tr( "%1 require the ASTFVM solver and cannot be simulated with ASTFEM." ).arg( fvm_buffers );
            DbgLv( 0 ) << "US_Astfem_Sim:" << msg;
            qWarning().noquote() << "US_Astfem_Sim:" << msg;
            US_Notify::critical( this, tr( "Simulation Failed" ), msg );
            sim_failed = true;
            pb_stop->setEnabled( false );
            pb_start->setEnabled( true );
            return;
         }

         if ( astfem )
         {
            astfem->disconnect();
            delete astfem;
            astfem = nullptr;
         }

         // make sure the selected model is adjusted for the selected temperature
         // and buffer conditions:
         // make a copy of the original system to correct s and D for visc and dens.
         // save original model unmodified, pass the density/viscosity corrected data
         // to astfem_rsa for simulating experimental space:
         US_Model system_corrected = correct_model_for_buffer( system, buffer, simparams.temperature );

         astfem = new US_Astfem_RSA( system_corrected, simparams );

         connect( astfem, &US_Astfem_RSA::new_scan, this, &US_Astfem_Sim::update_movie_plot );
         connect( astfem, &US_Astfem_RSA::current_component, this, &US_Astfem_Sim::update_progress );
         connect( astfem, &US_Astfem_RSA::new_time, this, &US_Astfem_Sim::update_time );
         connect( astfem, &US_Astfem_RSA::current_speed, this, &US_Astfem_Sim::update_speed );
         connect( astfem, &US_Astfem_RSA::calc_progress, this, &US_Astfem_Sim::show_progress );
         connect( astfem, &US_Astfem_RSA::calc_done, this, &US_Astfem_Sim::calc_over );

         astfem->set_movie_flag( ck_movie->isChecked() );
         astfem->set_buffer( buffer );
         astfem->set_debug_flag( dbg_level );

         // Set meniscus and bottom for composite dataset to 1st speed range during solve;
         // QScopedValueRollback restores them to at-rest values on scope exit.
         simparams.meniscus = sim_data_all.xvalues[0];
         simparams.bottom   = sim_data_all.xvalues[points - 1];

         // Compute the simulation dataset
         if ( astfem->calculate( sim_data_all ) < 0 )
         { // Stop before saving if the solver fails; restore the controls
            // that finish() would otherwise reset.
            DbgLv( 0 ) << "US_Astfem_Sim: simulation failed";
            US_Notify::critical( this, tr( "Simulation Failed" ), tr( "The solver could not simulate this model and buffer." ) );
            sim_failed = true;
            pb_stop->setEnabled( false );
            pb_start->setEnabled( true );
            delete astfem;
            astfem = nullptr;
            return;
         }
         calc_over();
      }
      else
      {
         if ( !system.associations.isEmpty() )
         {
            const QString msg = tr( "ASTFVM (required for co-sedimenting, compressible, or non-ideal simulations) does not support "
                                    "reacting/associating models." );
            DbgLv( 0 ) << "US_Astfem_Sim:" << msg;
            qWarning().noquote() << "US_Astfem_Sim:" << msg;
            US_Notify::critical( this, tr( "Simulation Failed" ), msg );
            sim_failed = true;
            pb_stop->setEnabled( false );
            pb_start->setEnabled( true );
            return;
         }

         if ( astfvm )
         {
            astfvm->disconnect();
            delete astfvm;
            astfvm = nullptr;
         }

         // US_LammAstfvm expects 20,W s/D when co-sedimenting buffer or legacy coSedSolute
         // is active; otherwise it expects experimental-space s/D at buffer/temperature.
         astfvm_model = ( buffer.cosed_component.isEmpty() && system.coSedSolute < 0 )
                           ? correct_model_for_buffer( system, buffer, simparams.temperature )
                           : system;

         // Set meniscus and bottom for composite dataset to 1st speed range BEFORE
         // constructing US_LammAstfvm so its constructor captures stretched limits;
         // QScopedValueRollback restores them to at-rest values on scope exit.
         simparams.meniscus = sim_data_all.xvalues[0];
         simparams.bottom   = sim_data_all.xvalues[points - 1];

         astfvm = new US_LammAstfvm( astfvm_model, simparams );

         connect( astfvm, &US_LammAstfvm::new_scan, this, &US_Astfem_Sim::update_movie_plot );
         connect( astfvm, &US_LammAstfvm::comp_progress, this, &US_Astfem_Sim::update_progress );
         connect( astfvm, &US_LammAstfvm::new_time, this, &US_Astfem_Sim::update_time );
         connect( astfvm, &US_LammAstfvm::calc_start, this, &US_Astfem_Sim::start_calc );
         connect( astfvm, &US_LammAstfvm::calc_progress, this, &US_Astfem_Sim::show_progress );
         connect( astfvm, &US_LammAstfvm::calc_done, this, &US_Astfem_Sim::calc_over );

         astfvm->setMovieFlag( ck_movie->isChecked() );
         astfvm->set_buffer( buffer );

         if ( astfvm->calculate( sim_data_all ) != 0 )
         { // Stop before saving if the solver fails, as for ASTFEM above.
            DbgLv( 0 ) << "US_Astfem_Sim: simulation failed";
            US_Notify::critical( this, tr( "Simulation Failed" ), tr( "The solver could not simulate this model and buffer." ) );
            sim_failed = true;
            pb_stop->setEnabled( false );
            pb_start->setEnabled( true );
            delete astfvm;
            astfvm = nullptr;
            return;
         }
         calc_over();
      }
   }

   finish();
}

void US_Astfem_Sim::finish( void )
{
   total_conc = 0.0;

   for ( int ii = 0; ii < system.components.size(); ii++ )
   {
      if ( ii != system.coSedSolute )
         total_conc += system.components[ ii ].signal_concentration;
   }


   // Seed after the solver so its random draws do not affect output noise.
   if ( noise_seed != 0 )
   {
      US_Math2::randomize( noise_seed );
   }

   ri_noise();
   baseline();
   random_noise();
   ti_noise();

   if ( noise_to_composite )
   {
      derive_speed_data();
   }

   // If we didn't interrupt, we need to set to 100 % complete at end of run
   if ( ! stopFlag )
   {
      update_progress( ncomponent );
DbgLv(1) << "FIN:  progress maxsize" << progress->maximum();
   }

   int jex  = simparams.speed_step.count() - 1;
   update_speed( (int)simparams.speed_step[ jex ].rotorspeed );

   const bool was_stopped = stopFlag;
   stopFlag               = false;
   for ( int i = 0; i < simparams.speed_step.size(); i++ )
   {
      plot( i );
   }

   pb_stop->setEnabled( false );
   pb_start  ->setEnabled( true );
   pb_saveSim->setEnabled( !was_stopped );

   if ( astfem )
   {
      delete astfem;
      astfem = nullptr;
   }

   if ( astfvm )
   {
      delete astfvm;
      astfvm = nullptr;
   }
}

void US_Astfem_Sim::ri_noise( void )
{
   csv_data_ri.clear();
   if ( simparams.rinoise == 0.0 ) return;
   // Interference records its own offsets, in fringes, when it is saved.
   if ( interference_mode() )
   {
      return;
   }


   QStringList header;
   header << "Time (s)" << "RI noise (OD)";
   int scan_offset = 0;

   // Add radially invariant noise
   for ( int jd = 0; jd < simparams.speed_step.size(); jd++ )
   {
      QVector<QVector<double>> csv_data;
      QVector<double> tv;
      QVector<double> rv;
      for ( int ks = 0; ks < sim_datas[ jd ].scanData.size(); ks++ )
      {
         double rinoise = US_Math2::box_muller( 0, total_conc * simparams.rinoise / 100 );
         US_DataIO::Scan& scan    = noise_scan( jd, scan_offset, ks );
         tv << scan.seconds;
         rv << rinoise;

         for ( int mp = 0; mp < sim_datas[ jd ].pointCount(); mp++ )
         {
            scan.rvalues[mp] += rinoise;
         }
      }
      csv_data << tv;
      csv_data << rv;
      US_CSV_Data csv;
      csv.setData( header, csv_data );
      csv_data_ri << csv;
      scan_offset += sim_datas[jd].scanData.size();
   }
}

void US_Astfem_Sim::baseline( void )
{
   if ( simparams.baseline == 0.0 ) return;
   if ( interference_mode() )
   {
      return;
   }

   // Add a constant baseline offset
   int scan_offset = 0;
   for ( int jd = 0; jd < simparams.speed_step.size(); jd++ )
   {
       for ( int ks = 0; ks < sim_datas[ jd ].scanData.size(); ks++ )
       {
          US_DataIO::Scan& scan = noise_scan( jd, scan_offset, ks );
          for ( int mp = 0; mp < sim_datas[jd].pointCount(); mp++ )
          {
             scan.rvalues[mp] += simparams.baseline;
          }
       }
       scan_offset += sim_datas[jd].scanData.size();
   }
}

bool US_Astfem_Sim::intensity_mode( void ) const
{
   return run_type == "RI";
}

bool US_Astfem_Sim::wavelength_scan_mode( void ) const
{
   return run_type == "WI";
}

bool US_Astfem_Sim::interference_mode( void ) const
{
   return run_type == "IP" && simparams.interference.given;
}

bool US_Astfem_Sim::intensity_noise( void ) const
{
   return ( intensity_mode() || wavelength_scan_mode() ) &&
          ( simparams.intensity.read_noise > 0.0 || simparams.intensity.shot_noise > 0.0 );
}

QString US_Astfem_Sim::schedule_problem( void ) const
{
   if ( simparams.telemetry.given )
   {
      const QString problem = US_SimSchedule::telemetryProblem( simparams.telemetry );
      if ( !problem.isEmpty() )
      {
         return problem;
      }
   }
   if ( !simparams.schedule.given )
   {
      return QString();
   }
   const QString problem = US_SimSchedule::scheduleProblem( simparams.schedule );
   if ( !problem.isEmpty() )
   {
      return problem;
   }
   // Validate against the configured window, not the timing rebuilt from scan
   // markers by speedstepsFromSSprof(). Every slot must fit in its own step.
   for ( int jd = 0; jd < loaded_steps.size() && jd < schedule_firsts.size(); jd++ )
   {
      const US_SimulationParameters::SpeedProfile& sp    = loaded_steps[jd];
      const double                                 delay = qRound( sp.delay_hours * 3600.0 + sp.delay_minutes * 60.0 );
      const double end  = schedule_firsts[jd] - delay + qRound( sp.duration_hours * 3600.0 + sp.duration_minutes * 60.0 );
      const int    last = US_SimSchedule::scanTime(
         simparams.schedule, schedule_firsts[jd], schedule_counts[jd] - 1, 0, simparams.schedule.slot_seconds.size() - 1 );
      if ( last > end )
      {
         return QString( "speed step %1's last scheduled scan, at %2 s, is after the step ends at %3 s; "
                         "give it fewer scans or a longer duration" )
            .arg( jd + 1 )
            .arg( last )
            .arg( end );
      }
   }
   return QString();
}

QString US_Astfem_Sim::record_run_telemetry( void )
{
   if ( !simparams.schedule.given && !simparams.telemetry.given )
   {
      return QString();
   }
   if ( !QFile( tmst_tfpath ).exists() )
   {
      return "no time state to record the run's schedule and telemetry in";
   }

   // The physics already read its speed profile, so the file can now become
   // the run's record: every slot's scan markers and the recorded telemetry.
   const QMap<int, int>    markers       = simparams.schedule.given
                                              ? US_SimSchedule::runMarkers( simparams.schedule, schedule_firsts, schedule_counts )
                                              : QMap<int, int>();
   // Written afresh from the speed steps as given on every save, so every
   // channel and simulator of a run records the same rows however often its
   // parameters were set up, and a second save does not record twice.
   US_SimulationParameters record_params = simparams;
   record_params.speed_step              = loaded_steps;
   record_params.sim                     = true;
   US_DataIO::RawData marked = simparams.schedule.given ? US_SimSchedule::markedData( sim_data_all, markers ) : sim_data_all;
   if ( US_AstfemMath::writetimestate( tmst_tfpath, record_params, marked ) < 0 )
   {
      return "could not write the time state " + tmst_tfpath;
   }
   QVector<US_SimSchedule::Row> rows;
   const QString                error =
      US_SimSchedule::recordRun( tmst_tfpath, simparams.schedule.given ? &markers : nullptr, simparams.telemetry, rows );
   if ( !error.isEmpty() )
   {
      return error;
   }

   if ( simparams.telemetry.given )
   { // The scan headers record what the time state records.
      for ( US_DataIO::RawData& data : sim_datas )
      {
         if ( !US_SimSchedule::recordScans( data, rows ) )
         {
            return "a scan time is outside the time state";
         }
      }
   }

   return QString();
}

double US_Astfem_Sim::buffer_absorbance( const US_DataIO::RawData& data ) const
{
   const double wavelength = data.scanData.isEmpty() ? 0.0 : data.scanData[0].wavelength;
   return US_SimOptics::bufferOD( buffer, wavelength, simparams.cp_pathlen );
}

void US_Astfem_Sim::random_noise( void )
{
   if ( simparams.rnoise == 0.0 && simparams.lrnoise == 0.0) return;
   // Intensity mode records counts noise instead; adding both would double it.
   if ( intensity_noise() || interference_mode() )
   {
      return;
   }
   // Add random noise
   if ( simparams.rnoise != 0.0 && simparams.lrnoise != 0.0)
   {
      int scan_offset = 0;
      for ( int jd = 0; jd < simparams.speed_step.size(); jd++ )
      {
          for ( int j = 0; j < sim_datas[ jd ].scanData.size(); j++ )
          {
             US_DataIO::Scan& scan = noise_scan( jd, scan_offset, j );
             for ( int k = 0; k < sim_datas[jd].pointCount(); k++ )
             {
                scan.rvalues[k] +=
                   US_Math2::box_muller( 0, total_conc * simparams.rnoise / 100 ) +      // based on total concentration
                   US_Math2::box_muller( 0, scan.rvalues[k] * simparams.lrnoise / 100 ); // based on local concentration
             } //'k' loop
          }//'j' loop
          scan_offset += sim_datas[jd].scanData.size();
       }//'i' loop
   }
   if ( simparams.rnoise != 0.0  &&  simparams.lrnoise == 0.0 )
   {
      int scan_offset = 0;
      for ( int jd = 0; jd < simparams.speed_step.size(); jd++)
      {
          for ( int ks = 0; ks < sim_datas[ jd ].scanData.size(); ks++ )
          {
             US_DataIO::Scan& scan = noise_scan( jd, scan_offset, ks );
             for ( int mp = 0; mp < sim_datas[jd].pointCount(); mp++ )
             {
                scan.rvalues[mp] += US_Math2::box_muller( 0, total_conc * simparams.rnoise / 100 ); // based on total concentration
             }
          }
          scan_offset += sim_datas[jd].scanData.size();
       }
   }
   if ( simparams.rnoise == 0.0 && simparams.lrnoise != 0.0)
   {
      int scan_offset = 0;
      for ( int jd = 0; jd < simparams.speed_step.size(); jd++ )
      {
          for ( int ks = 0; ks < sim_datas[ jd ].scanData.size(); ks++ )
          {
             US_DataIO::Scan& scan = noise_scan( jd, scan_offset, ks );
             for ( int mp = 0; mp < sim_datas[jd].pointCount(); mp++ )
             {
                scan.rvalues[mp] +=
                   US_Math2::box_muller( 0, scan.rvalues[mp] * simparams.lrnoise / 100 ); // based on local concentration
             }
          }
          scan_offset += sim_datas[jd].scanData.size();
      }
   }
}

void US_Astfem_Sim::ti_noise( void )
{
   csv_data_ti.clear();
   if ( simparams.tinoise == 0.0 ) return;
   // Interference records its own radial structure, in fringes, when saved.
   if ( interference_mode() )
   {
      return;
   }

   QVector< double > tinoise;
   // all speed steps are assumed to have the same number of the radial points of a single scan
   int points = sim_datas[0].pointCount();
   tinoise.resize( points );

   double val = US_Math2::box_muller( 0, total_conc * simparams.tinoise / 100 );
   for ( int mp = 0; mp < points; mp++ )
   {
      val += US_Math2::box_muller( 0, total_conc * simparams.tinoise / 100 );
      tinoise[ mp ] = val;
   }

   // Add time invariant noise
   int scan_offset = 0;
   for ( int jd = 0; jd < simparams.speed_step.size(); jd++ )
   {
      for ( int ks = 0; ks < sim_datas[ jd ].scanData.size(); ks++ )
      {
         US_DataIO::Scan& scan = noise_scan( jd, scan_offset, ks );
         for ( int mp = 0; mp < points; mp++ )
         {
            scan.rvalues[mp] += tinoise[mp];
         }
      }
      scan_offset += sim_datas[jd].scanData.size();
   }

   // save the TI into a csv file
   QDir dir( US_Settings::resultDir() );
   QStringList header{"Radial Points (cm)", "TI noise (OD)"};
   QVector<QVector<double>> csv_data;
   csv_data << sim_datas[0].xvalues;
   csv_data << tinoise;
   csv_data_ti.setData( header, csv_data );
}

// Select the scan for speed step jd and scan ks.
// ASTFEM noise uses the composite dataset; ASTFVM uses per-speed data.
US_DataIO::Scan& US_Astfem_Sim::noise_scan( int jd, int scan_offset, int ks )
{
   return noise_to_composite ? sim_data_all.scanData[scan_offset + ks] : sim_datas[jd].scanData[ks];
}

// Copy finalized ASTFEM composite scans to the per-speed datasets.
void US_Astfem_Sim::derive_speed_data( void )
{
   int scan_offset = 0;

   for ( int jd = 0; jd < sim_datas.size(); jd++ )
   {
      if ( scan_offset + sim_datas[jd].scanData.size() > sim_data_all.scanData.size() )
      {
         DbgLv( 0 ) << "ASIM:derive_speed_data: per-speed scan count exceeds "
                       "the composite's scan count; sim_failed set";
         sim_failed = true;
         return;
      }

      for ( int js = 0; js < sim_datas[jd].scanData.size(); js++ )
      {
         sim_datas[jd].scanData[js] = sim_data_all.scanData[scan_offset + js];
      }

      scan_offset += sim_datas[jd].scanData.size();
   }

   if ( scan_offset != sim_data_all.scanData.size() )
   {
      DbgLv( 0 ) << "ASIM:derive_speed_data: per-speed scan counts do not sum "
                    "to the composite's scan count; sim_failed set";
      sim_failed = true;
   }
}

void US_Astfem_Sim::save_scans( void )
{
DbgLv(1) << "ASIM:svscn: IN";
   QString odir        = QFileDialog::getExistingDirectory( this,
         tr( "Select a directory for the simulated data:" ),
         US_Settings::importDir() );
   if ( odir.isEmpty() ) {
      return;
   }
   QDir target_dir( odir );
   QDir parent_target_dir( odir );
   parent_target_dir.cdUp();
   QDir ultrascan_user_dir( US_Settings::workBaseDir() );
   // protect all ~/ultrascan/* locations
   if ( parent_target_dir.absolutePath() == ultrascan_user_dir.absolutePath() ) {
      US_Notify::critical( this, tr( "Error" ), tr( "Cannot save at this location." ) );
      return;
   }
   if ( target_dir.exists() && !target_dir.isEmpty() ) {
      // Ask the user if really everything should be deleted
      QString text = tr( "The directory <b>%1</b> is not empty. Do you want to risk overwriting the content?" )
                     .arg( target_dir.absolutePath() );
      QMessageBox::StandardButton response = QMessageBox::question(
         this,
         tr( "Confirm" ),
         text,
         QMessageBox::Yes | QMessageBox::No );
      if ( response != QMessageBox::Yes ) {
         return;
      }
      target_dir.removeRecursively();
      target_dir.mkpath( target_dir.absolutePath() );
   }
   if ( !save_simulation( odir ) )
   {
      DbgLv( 0 ) << "US_Astfem_Sim: save_simulation failed for" << odir;
      if ( !save_reported )
      {
         US_Notify::critical(
            this, tr( "Simulation Save Failed" ), tr( "Could not save all simulation files to\n%1." ).arg( odir ) );
      }
   }
}

bool US_Astfem_Sim::save_simulation( QString odir, bool supress_dialog, bool write_records )
{
   save_reported = false;
   saved_clip_meta.clear();

   const QString record_error = record_run_telemetry();
   if ( !record_error.isEmpty() )
   {
      qDebug() << "Error:" << record_error;
      return false;
   }

   QString run_id      = odir.section( "/", -1, -1 );
   int nstep           = simparams.speed_step.size();
   QString xdef_tfpath = QString( tmst_tfpath ).replace( ".tmst", ".xml" );
   bool have_tmst      = ( QFile( tmst_tfpath ).exists()  &&
                           QFile( xdef_tfpath ).exists() );

   if ( ! odir.isEmpty() )
   {  // The user gave a directory name, save in openAUC format
      odir               = odir.replace( "\\", "/" );
      simparams.sim      = true;

      if ( nstep == 1 )
      {  // Single-speed case
         QDir dir ( odir );

         if ( !save_xla( odir, sim_datas[0], 0, supress_dialog ) )
         {
            return false;
         }

         // Create a timestate in the same directory
         QString tmst_fbase = run_id  + ".time_state.tmst";
         QString tmst_fpath = odir + "/" + tmst_fbase;
         QString xdef_fpath = QString( tmst_fpath ).replace( ".tmst", ".xml" );
DbgLv(1) << "ASIM:svscn: 1-speed file paths"  << odir << tmst_fpath;

         if ( have_tmst )
         {  // Copy temporary timestate files to imports subdirectory
            QFile::remove( tmst_fpath );
            QFile::remove( xdef_fpath );
            QFile::copy(   tmst_tfpath, tmst_fpath );
            QFile::copy(   xdef_tfpath, xdef_fpath );
         }

         else
         {  // Create timestate file pair in imports subdirectory
            if ( US_AstfemMath::writetimestate( tmst_fpath, simparams, sim_datas[0] ) < 0 )
            {
               qDebug() << "Error: could not write time state" << tmst_fpath;
               return false;
            }
         }

         // Save TI noises
         if ( csv_data_ti.rowCount() > 0 ) {
            csv_data_ti.setFilePath( dir.absoluteFilePath( "ASTFEM_TI_NOISE.csv" ) );
            save_csv_noise( csv_data_ti );
         }
         // Save RI noises
         if ( !csv_data_ri.isEmpty() ) {
            csv_data_ri[ 0 ].setFilePath( dir.absoluteFilePath( "ASTFEM_RI_NOISE.csv" ) );
            save_csv_noise( csv_data_ri[ 0 ] );
         }

      }  // End:  single-speed case

      else
      { // Multi-speed case: each speed step is saved as its own complete run
         //  in a sibling directory suffixed with the rpm
         DbgLv( 1 ) << "ASIM:svscn: m-speed  have_tmst" << have_tmst;
         if ( have_tmst )
         {  // Copy temporary timestate file pairs to each speed's subdirectory
            //  and save AUC data there
            for ( int jd = 0; jd < nstep; jd++ )
            {
               int ispeed          = simparams.speed_step[ jd ].rotorspeed;
               QString spsufx          = speed_suffix( ispeed );
               QString run_id1     =  run_id + spsufx;
               QString odir1       =  odir   + spsufx;
               QString tmst_fpath1 =  odir1 + "/" + run_id1 + ".time_state.tmst";
               QString xdef_fpath1 =  odir1 + "/" + run_id1 + ".time_state.xml";
               QDir().mkpath( odir1 );

               if ( !save_xla( odir1, sim_datas[jd], jd, supress_dialog ) )
               {
                  return false;
               }

               QFile::remove( tmst_fpath1 );
               QFile::remove( xdef_fpath1 );
               QFile::copy(   tmst_tfpath, tmst_fpath1 );
               QFile::copy(   xdef_tfpath, xdef_fpath1 );
            }
         }

         else
         {  // Create timestate file pairs in first speed's subdirectory,
            //  copy them to the other each speed's subdirectory,
            //  and save AUC data in all
            int ispeed          = simparams.speed_step[ 0 ].rotorspeed;
            QString spsufx          = speed_suffix( ispeed );
            QString run_id1     =  run_id + spsufx;
            QString odir1       =  odir   + spsufx;
            QString tmst_fpath1 =  odir1 + "/" + run_id1 + ".time_state.tmst";
            QString xdef_fpath1 =  odir1 + "/" + run_id1 + ".time_state.xml";
            QDir().mkpath( odir1 );

            if ( US_AstfemMath::writetimestate( tmst_fpath1, simparams, sim_datas[0] ) < 0 )
            {
               qDebug() << "Error: could not write time state" << tmst_fpath1;
               return false;
            }

            for ( int jd = 0; jd < nstep; jd++ )
            {
               ispeed              = simparams.speed_step[ jd ].rotorspeed;
               spsufx              = speed_suffix( ispeed );
               QString run_id2     =  run_id + spsufx;
               QString odir2       =  odir   + spsufx;
               QDir().mkpath( odir2 );

               if ( !save_xla( odir2, sim_datas[jd], jd, supress_dialog ) )
               {
                  return false;
               }

               if ( jd > 0 )
               {
                  QString tmst_fpath2 =  odir2 + "/" + run_id2 + ".time_state.tmst";
                  QString xdef_fpath2 =  odir2 + "/" + run_id2 + ".time_state.xml";

                  QFile::remove( tmst_fpath2 );
                  QFile::remove( xdef_fpath2 );
                  QFile::copy(   tmst_fpath1, tmst_fpath2 );
                  QFile::copy(   xdef_fpath1, xdef_fpath2 );
               }
            }
         }

         // Save TI, RI noises beside the data each describes
         for ( int ii = 0; ii < nstep; ii++ )
         {
            int ispeed          = simparams.speed_step[ ii ].rotorspeed;
            QString spsufx          = speed_suffix( ispeed );
            QDir    dir( odir + spsufx );

            if ( csv_data_ti.rowCount() > 0 )
            {
               csv_data_ti.setFilePath( dir.absoluteFilePath( "ASTFEM_TI_NOISE.csv" ) );
               save_csv_noise( csv_data_ti );
            }

            if ( ii < csv_data_ri.size() && csv_data_ri[ii].rowCount() > 0 )
            {
               csv_data_ri[ii].setFilePath( dir.absoluteFilePath( "ASTFEM_RI_NOISE.csv" ) );
               save_csv_noise( csv_data_ri[ii] );
            }
         }
      } // End:  multi-speed case
   }  // End:  output directory specified
   // Interactive saves ask whether to also create experiment, solution, and edit records.
   if ( !write_records )
   {
      if ( supress_dialog )
      {
         return true;
      }

      QMessageBox msgBox( this );
      msgBox.setIcon( QMessageBox::Question );
      msgBox.setWindowTitle( tr( "Save edit?" ) );
      msgBox.setText( tr( "Do you want to save an edit for this simulation?" ) );
      msgBox.setInformativeText( tr( "Saving the edit will automatically create an edit and solution for this dataset.\n"
                                     "This allows you to directly analyze the data." ) );
      msgBox.addButton( QMessageBox::Yes );
      msgBox.addButton( QMessageBox::No );
      msgBox.setDefaultButton( QMessageBox::No );
      if ( msgBox.exec() != QMessageBox::Yes )
      {
         return true;
      }
   }

   // Ensure trailing /
   if ( odir.right( 1 ) != "/" )
   {
      odir += "/";
   }

   QString         runType = QString( QChar( sim_datas[0].type[0] ) ) + QString( QChar( sim_datas[0].type[1] ) );

   // All datasets share one solution: the model components and run buffer.
   QList<US_Model> models;
   QList<double>   wavelengths;
   models << system;
   wavelengths << system.wavelength;

   US_Solution sol = US_SimRecord::solution( models, wavelengths, buffer );

   // Set the GUID before saveToDisk() can generate one.
   if ( !guid_seed.isEmpty() )
   {
      // Key by run ID so reusing a seed with different inputs does not
      // silently overwrite a different run's stored solution.
      sol.solutionGUID = US_SimRecord::guid( guid_seed, "solution." + run_id );
   }

   if ( sol.analyteInfo.isEmpty() )
   {
      qDebug() << "Error: could not create solution record (no analyte info)";
      return false;
   }

   if ( !sol.saveToDisk() )
   {
      qDebug() << "Error: could not save solution record to disk";
      return false;
   }

   // Write experiment and edit records beside each dataset.
   // Each speed-specific run has its own directory, run ID, and raw GUID.
   const int nspeed = simparams.speed_step.count();
   QString   now    = edit_stamp.isEmpty() ? QDateTime::currentDateTimeUtc().toString( "yyMMddhhmm" ) : edit_stamp;

   for ( int jd = 0; jd < nspeed; jd++ )
   {
      US_DataIO::RawData&      sim_data   = sim_datas[jd];
      QString                  edir       = odir;
      QString                  edit_runid = run_id;

      // A speed-specific run records only its own speed step.
      QVector<SP_SPEEDPROFILE> speed_steps =
         ( nspeed > 1 ) ? QVector<SP_SPEEDPROFILE>{ simparams.speed_step[jd] } : simparams.speed_step;

      if ( nspeed > 1 )
      { // Match the RPM suffix used when saving the data.
         QString spsufx = speed_suffix( simparams.speed_step[jd].rotorspeed );
         edir           = odir.left( odir.length() - 1 ) + spsufx + "/";
         edit_runid     = run_id + spsufx;
      }

      // Recompute cell limits for this speed; af_params holds the last saved speed.
      adjust_limits( (double) simparams.speed_step[jd].rotorspeed );

      QString                cell       = QString::number( sim_data.cell );
      QString                channel    = QString( sim_data.channel );
      double                 wavelength = sim_data.scanData.first().wavelength;
      // A wavelength scan's field holds its radius, which takes the sentinel.
      QString                wl = ( wavelength < 99 || wavelength_scan_mode() ) ? QString( "123" ) : QString::number( wavelength );

      // saveToDisk() parses tripleDesc using the " / " separator.
      US_Experiment          experiment = US_SimRecord::experiment( rotor, simparams, edit_runid, runType, guid_seed );

      US_Convert::TripleInfo triple;
      triple.clear();
      triple.tripleID    = 1;
      triple.tripleDesc  = cell + " / " + channel + " / " + wl;
      triple.excluded    = false;
      triple.centerpiece = resolved_centerpiece_id( sim_centerpiece_id, simparams );
      triple.solution    = sol;
      memcpy( triple.tripleGUID, sim_data.rawGUID, sizeof( triple.tripleGUID ) );

      QList<US_Convert::TripleInfo> triples;
      triples << triple;

      // Intensity mode also wrote a reference dataset on the partner channel.
      const bool    has_ref     = ( intensity_mode() || wavelength_scan_mode() ) && jd < ref_raw_guids.size();
      const QString ref_channel = has_ref ? QString( QChar( US_SimOptics::referenceChannel( sim_data.channel ) ) ) : QString();
      if ( has_ref )
      {
         US_Convert::TripleInfo ref_triple = triple;
         ref_triple.tripleID               = 2;
         ref_triple.tripleDesc             = cell + " / " + ref_channel + " / " + wl;
         US_Util::uuid_parse( ref_raw_guids[jd], reinterpret_cast<uchar*>( ref_triple.tripleGUID ) );
         triples << ref_triple;
      }

      if ( experiment.saveToDisk( triples, runType, edit_runid, edir, speed_steps ) != US_Convert::OK )
      {
         qDebug() << "Error: could not write the experiment record for" << edit_runid;
         return false;
      }

      QString fname = edit_runid + "." + now + "." + runType + "." + cell + "." + channel + "." + wl + ".xml";

      DbgLv( 1 ) << "EDT:WrXml:  waveln" << wl;

      US_DataIO::EditValues ev;
      ev.expType    = "Velocity";
      ev.runID      = edit_runid;
      ev.cell       = cell;
      ev.channel    = channel;
      ev.wavelength = wl;
      ev.editGUID   = US_SimRecord::guid( guid_seed, "edit." + edit_runid );
      ev.dataGUID   = US_Util::uuid_unparse( reinterpret_cast<uchar*>( sim_data.rawGUID ) );

      const SavedClipMeta clip_meta = ( jd < saved_clip_meta.size() ) ? saved_clip_meta[jd] : SavedClipMeta();
      const double edit_bottom      = ( clip_meta.saved_max_radius > 0.0 ) ? clip_meta.saved_max_radius : af_params.current_bottom;
      US_SimulationParameters::editRadiiFromCell( ev, af_params.current_meniscus, edit_bottom, simparams.radial_resolution );
      // Preserve the physical (stretched) cell bottom; radial cropping only trims rangeRight/plateau.
      ev.bottom = af_params.current_bottom;
      // A clipped run's edit excludes the clipped readings (the solver drops
      // readings at or above ODlimit); otherwise nothing written is excluded.
      if ( has_ref )
      {
         ev.ODlimit = sample_max[jd];
      }
      else if ( clip_meta.clipped && !interference_mode() )
      {
         const double min_f   = static_cast<double>( static_cast<float>( clip_meta.min_d ) );
         const double max_f   = static_cast<double>( static_cast<float>( clip_meta.max_d ) );
         const double delta_w = ( clip_meta.max_d - clip_meta.min_d ) / 65535.0;
         const double delta_r = ( max_f - min_f ) / 65535.0;
         if ( clip_meta.max_d < clip_meta.clip_threshold )
         {
            // Cropping the radial range dropped all readings that reached the threshold.
            ev.ODlimit = clip_meta.clip_threshold;
         }
         else if ( delta_w > 0.0 && delta_r > 0.0 )
         {
            const double  clip_val = qMin( clip_meta.clip_threshold, clip_meta.max_d );
            const quint16 si_clip  = static_cast<quint16>(
               qBound<qint64>( qint64( 0 ), qRound64( ( clip_val - clip_meta.min_d ) / delta_w ), qint64( 65535 ) ) );
            const double stored_clip = min_f + static_cast<double>( si_clip ) * delta_r;
            // US_DataIO::writeEdits formats ODlimit with ('f', 8). Place ODlimit
            // halfway between the clip bin and the bin below it when delta_r exceeds
            // the 8-decimal rounding step so every reloaded clipped reading satisfies
            // value >= ODlimit and unclipped readings below the clip bin remain < ODlimit.
            ev.ODlimit = ( delta_r > 2.0e-8 ) ? ( stored_clip - 0.5 * delta_r ) : ( std::floor( stored_clip * 1.0e8 ) * 1.0e-8 );
         }
         else
         {
            ev.ODlimit = std::floor( min_f * 1.0e8 ) * 1.0e-8;
         }
      }
      else
      {
         ev.ODlimit = ( interference_mode() && jd < written_max.size() ) ? written_max[jd] : US_SimRecord::maxOD( sim_data );
      }
      if ( interference_mode() )
      { // The interference detector need not reach the bottom; edit only what it saw.
         const QVector<double> radii = US_SimOptics::interferenceRadii( simparams.interference );
         ev.rangeLeft                = qMax( ev.rangeLeft, radii.first() );
         ev.rangeRight               = qMin( ev.rangeRight, radii.last() );
      }

      // A wavelength scan has no radial boundary: its edit is the scanned range.
      const auto write_edit = [this]( const QString& path, US_DataIO::EditValues& values )
      {
         if ( !wavelength_scan_mode() )
         {
            return US_DataIO::writeEdits( path, values ) == US_DataIO::OK;
         }
         values.rangeLeft  = simparams.wavelength_scan.start;
         values.rangeRight = US_SimOptics::scanWavelengths( simparams.wavelength_scan ).last();
         return US_SimRecord::writeRangeEdit( path, values );
      };

      if ( !write_edit( edir + fname, ev ) )
      { // Report headless save failures without a modal dialog.
         qDebug() << "Error: could not write edit file" << edir + fname;
         return false;
      }

      if ( has_ref )
      {
         const QString ref_fname = edit_runid + "." + now + "." + runType + "." + cell + "." + ref_channel + "." + wl + ".xml";
         ev.channel              = ref_channel;
         ev.editGUID             = US_SimRecord::guid( guid_seed, "edit.ref." + edit_runid );
         ev.dataGUID             = ref_raw_guids[jd];
         ev.ODlimit              = ref_max[jd];

         if ( !write_edit( edir + ref_fname, ev ) )
         {
            qDebug() << "Error: could not write edit file" << edir + ref_fname;
            return false;
         }
      }
   }

   return true;
}

void US_Astfem_Sim::save_csv_noise( US_CSV_Data &csv )
{
   if ( csv.columnCount() != 2 ) return;
   csv.writeFile( "," );
}

// slot to update progress and lcd based on current component
void US_Astfem_Sim::update_progress( int component )
{
   if ( component == -1 )
   { // -1 component flags reset to maximum
      lcd_component->setMode( QLCDNumber::Hex );
      lcd_component->display( "rA " );
   }

   else if ( component < 0 )
   { // other negative component flags set maximum
      lcd_component->setMode( QLCDNumber::Dec );
      lcd_component->display( 0 );
   }

   else
   { // normal call sets progress value
      icomponent         = component;
      lcd_component->setMode( QLCDNumber::Dec );
      lcd_component->display( icomponent );
   }
}

bool US_Astfem_Sim::save_xla( const QString& dirname, US_DataIO::RawData sim_data, int i1, bool supress_dialog )
{
   DbgLv( 1 ) << "save_xla_is_called";
   simparams.meniscus = meniscus_ar;
   simparams.bottom   = simparams.bottom_position;

   adjust_limits( (double) simparams.speed_step[i1].rotorspeed );

   double mrad      = af_params.current_meniscus;
   double brad      = af_params.current_bottom;
   double grid_res  = simparams.radial_resolution;

DbgLv(1) << "save_xla_meniscus_bottom" <<  mrad << brad;

   // Add 30 points in front of meniscus
   int    points      = (int)( ( brad - mrad ) / grid_res ) + 31;

   double maxc        = 0.0;
   int    total_scans = sim_data.scanCount();
   int    old_points  = sim_data.pointCount();

   for ( int ii = 0; ii < total_scans; ii++ )
   {  // Accumulate the maximum computed OD value
      for ( int kk = 0; kk < old_points; kk++ )
         maxc = qMax( maxc, sim_data.value( ii, kk ) );
   }

   // Compute a data threshold that is scan 1's plateau reading times 3
   QVector< double > xtmpVec( total_scans );
   QVector< double > ytmpVec( total_scans );
   double *xtmp    = xtmpVec.data();
   double *ytmp    = ytmpVec.data();
   double intercept;
   double slope;
   double sigma;
   double correl;

   for ( int ii = 0; ii < total_scans; ii++ )
   {  // Build time,omega2t points
      xtmp[ ii ]      = sim_data.scanData[ ii ].seconds;
      ytmp[ ii ]      = sim_data.scanData[ ii ].omega2t;
   }

   // Fit to time,omega2t and use fit to compute the time correction
   US_Math2::linefit( &xtmp, &ytmp, &slope, &intercept, &sigma,
                      &correl, total_scans );

   double timecorr = -intercept / slope;
   double s20wcorr = -2.0;
   double omega    = sim_data.scanData[ 0 ].rpm * M_PI / 30.0;
   double oterm    = ( sim_data.scanData[ 0 ].seconds - timecorr )
                     * omega * omega * s20wcorr;
   double s1plat   = 0.0;
DbgLv(1) << "Sim:SV: slope intercept timecorr" << slope << intercept
 << timecorr << "x0 xn y0 yn" << xtmp[0] << xtmp[total_scans-1]
 << ytmp[0] << ytmp[total_scans-1] << "total_scans" << total_scans;

   for ( int jc = 0; jc < system.components.count(); jc++ )
   {
      US_Model::SimulationComponent* sc = &system.components[ jc ];
      double conc     = sc->signal_concentration;
      double sval     = sc->s;
      s1plat         += ( conc * exp( oterm * sval ) );
   }

   double dthresh  = maxc;
DbgLv(1) << "Sim:SV: maxc" << maxc << "s1plat" << s1plat
   << "dthresh" << dthresh << "total_conc" << total_conc;
   double maxrad   = brad;
   s1plat          = qMin( s1plat, ( dthresh * 0.5 ) );
DbgLv(1) << "Sim:SV: reset s1plat" << s1plat;
   if ( !supress_dialog )
   {
      US_ClipData* cd = new US_ClipData( dthresh, maxrad, mrad, total_conc );

      if ( ! cd->exec() )
      {
         maxrad         = brad;
         dthresh        = maxc;
      }
      // Keep the meniscus spike, twice s1plat, within the threshold too.
      s1plat = qMin( s1plat, ( dthresh * 0.5 ) );
   } else
   { // Headless: clip at --od-limit if given, else leave readings unclipped.
      maxrad  = brad;
      // Interference clips in fringes, after its scale, in toInterference().
      dthresh = ( od_limit > 0.0 && !interference_mode() ) ? od_limit : maxc;
      // Keep the meniscus spike, twice s1plat, within the threshold too.
      s1plat  = qMin( s1plat, ( dthresh * 0.5 ) );
   }


   // If the overall maximum reading exceeds the threshold,
   //  limit OD values in all scans to the threshold
   if ( maxc > dthresh )
   {
      int nchange     = 0;  // Total threshold changes
      int nmodscn     = 0;  // Modified scans


      for ( int js = 0; js < total_scans; js++ )
      {  // Examine each scan
         int kchange  = 0;  // Changes in a scan

         for ( int jp = 0; jp < old_points; jp++ )
         {  // Examine each reading point in a scan

            if ( sim_data.value( js, jp ) > dthresh )
            {  // Set a high value to the threshold and bump counts
               sim_data.setValue( js, jp, dthresh );
               nchange++;   // Bump the count of total threshold changes
               kchange++;   // Bump the count of threshold changes in this scan
            }
         }

         // Bump the count of scans in which a threshold limit was applied
         if ( kchange > 0 )
            nmodscn++;
      }
      DbgLv( 1 ) << "Sim:SV: OD-Limit nchange nmodscn" << nchange << nmodscn << "maxc dthresh" << maxc << dthresh;

      // Report that some readings were threshold-limited
      if ( !supress_dialog )
      {
         US_Notify::information( this,
                                 tr( "OD Values Limited to Threshold" ),
                                 tr( "%1 readings in %2 scans were reset to the threshold "
                                     "value of %3.\nThe maximum OD before thresholding was %4." )
                                    .arg( nchange )
                                    .arg( nmodscn )
                                    .arg( dthresh )
                                    .arg( maxc ) );
      }
   }


   const bool    clip_active = !interference_mode() && ( maxc > dthresh || ( supress_dialog && od_limit > 0.0 ) );
   SavedClipMeta clip_meta;
   clip_meta.clipped        = clip_active;
   clip_meta.clip_threshold = dthresh;

   if ( interference_mode() )
   { // The interference detector's own grid, in fringes, with its noise model.
      const QString problem = US_SimOptics::interferenceGeometryProblem( simparams.interference, mrad, brad );
      if ( !problem.isEmpty() )
      {
         qDebug() << "Error:" << problem;
         return false;
      }
      // One fixed structure for the whole run, shared by its speed steps.
      QVector<double>& structure = interference_structure;
      QVector<double>  offsets;
      US_SimOptics::toInterference( sim_data, simparams.interference, mrad, brad, total_conc, od_limit, structure, offsets );
      written_max.resize( qMax( (int) written_max.size(), i1 + 1 ) );
      written_max[i1] = US_SimRecord::maxOD( sim_data );

      // The ground truth an analysis fits, in the files the absorbance noise uses.
      QVector<double> times;
      for ( const US_DataIO::Scan& scan : sim_data.scanData )
      {
         times << scan.seconds;
      }
      csv_data_ti.setData( { "Radial Points (cm)", "TI noise (fringes)" }, { sim_data.xvalues, structure } );
      csv_data_ri.resize( qMax( (int) csv_data_ri.size(), i1 + 1 ) );
      csv_data_ri[i1].setData( { "Time (s)", "RI noise (fringes)" }, { times, offsets } );
      progress->setValue( total_scans );
   }
   else if ( wavelength_scan_mode() )
   { // Read at one radius when written below; the radial solution stays.
      const QString problem = US_SimOptics::wavelengthScanProblem( simparams.wavelength_scan, mrad, brad );
      if ( !problem.isEmpty() )
      {
         qDebug() << "Error:" << problem;
         return false;
      }
      progress->setValue( total_scans );
   }
   else if ( simparams.window.given )
   { // The instrument's fixed window: air, the cell, and past the bottom.
      const QString problem = US_SimOptics::windowProblem( simparams.window, mrad, brad );
      if ( !problem.isEmpty() )
      {
         qDebug() << "Error:" << problem;
         return false;
      }
      // In intensity mode the buffer and the region past the bottom are
      // applied as light, by toIntensity() below.
      const double air_sigma = intensity_noise() ? 0.0 : total_conc * simparams.rnoise / 100.0;
      const double buffer_od = intensity_mode() ? 0.0 : buffer_absorbance( sim_data );
      // In absorbance mode the clip threshold also caps the meniscus spike.
      const double cap       = intensity_mode() ? 0.0 : dthresh;
      US_SimOptics::toWindow( sim_data, simparams.window, mrad, brad, total_conc, air_sigma, buffer_od, cap, cap );
      progress->setValue( total_scans );
   }
   else
   {
      points = (int) ( ( maxrad - mrad ) / grid_res ) + 31;

      progress->setRange( 1, total_scans );
      progress->reset();

      QVector<double> tconc_v( points );
      double*         temp_conc = tconc_v.data();
      double          rad       = mrad - 30.0 * grid_res;
      sim_data.xvalues.resize( points );
      lb_progress->setText( "Writing..." );

      for ( int jp = 0; jp < points; jp++ )
      {
         sim_data.xvalues[jp] = rad;
         rad += grid_res;
      }

      for ( int js = 0; js < total_scans; js++ )
      {
         US_DataIO::Scan* scan = &sim_data.scanData[js];

         for ( int jp = 30; jp < points; jp++ )
         { // Position the computed concentration values after the first 30
            temp_conc[jp] = scan->rvalues[jp - 30];
         }

         for ( int jp = 0; jp < 30; jp++ )
         { // Zero the first 30 points
            temp_conc[jp] = 0.0;
         }

         temp_conc[30] = s1plat * 2.0; // Put a spike at the meniscus

         scan->rvalues.resize( points );

         // Resize and clear the interpolation bitmap for the output readings.
         scan->interpolated.fill( '\0', ( points + 7 ) / 8 );

         for ( int jp = 0; jp < points; jp++ )
         { // Store the values: first 30 then computed values
            scan->rvalues[jp] = temp_conc[jp];
         }

         progress->setValue( ( js + 1 ) );
      }

      if ( !sim_data.xvalues.isEmpty() )
      {
         // Mirror US_DataIO::writeRawData()/readRawData() float header reconstruction
         // so editRadiiFromCell's rangeRight never exceeds the reloaded xvalues.last().
         double rad_f = static_cast<double>( static_cast<float>( sim_data.xvalues.first() ) );
         if ( sim_data.xvalues.size() >= 2 )
         {
            const double dr_f = static_cast<double>( static_cast<float>( sim_data.xvalues[1] - sim_data.xvalues[0] ) );
            for ( int jp = 1; jp < sim_data.xvalues.size(); jp++ )
            {
               rad_f += dr_f;
            }
         }
         clip_meta.saved_max_radius = std::floor( rad_f * 1.0e8 ) * 1.0e-8;
      }
   }

   QString run_id    = dirname.section( "/", -1, -1 );

DbgLv(1) << "Sim:SV:  run_id_from_save_xla" << run_id;
   QString stype     = QString( QChar( sim_data.type[ 0 ] ) )
                     + QString( QChar( sim_data.type[ 1 ] ) );
   QString schann    = QString( QChar( sim_data.channel ) );
   int     cell      = sim_data.cell;
   int     wvlen     = qRound( sim_data.scanData[ 0 ].wavelength );
   wvlen             = ( wvlen < 99 || wavelength_scan_mode() ) ? 123 : wvlen;
   QString ofname    = QString( "%1/%2.%3.%4.%5.%6.auc" )
      .arg( dirname ).arg( run_id ).arg( stype ).arg( cell )
      .arg( schann  ).arg( wvlen  );

   int wstat = US_DataIO::OK;

   if ( intensity_mode() || wavelength_scan_mode() )
   { // The sample sector on this channel, the reference on its partner.
      US_DataIO::RawData sample;
      US_DataIO::RawData reference;
      if ( wavelength_scan_mode() )
      {
         QVector<double> buffer_od;
         for ( double wavelength : US_SimOptics::scanWavelengths( simparams.wavelength_scan ) )
         {
            buffer_od << US_SimOptics::bufferOD( buffer, wavelength, simparams.cp_pathlen );
         }
         US_SimOptics::toWavelengthScan( sim_data, simparams.intensity, simparams.wavelength_scan, buffer_od, sample, reference );
      }
      else
      {
         US_SimOptics::toIntensity( sim_data, simparams.intensity, mrad, brad, buffer_absorbance( sim_data ), sample, reference );
      }

      const QString guid = US_SimRecord::guid( guid_seed, QString( "raw.ref.%1" ).arg( i1 ) );
      US_Util::uuid_parse( guid, (uchar*) reference.rawGUID );

      const int nstep = simparams.speed_step.size();
      ref_raw_guids.resize( nstep );
      sample_max.resize( nstep );
      ref_max.resize( nstep );
      ref_raw_guids[i1] = guid;
      sample_max[i1]    = US_SimRecord::maxOD( sample );
      ref_max[i1]       = US_SimRecord::maxOD( reference );

      const QString refname = QString( "%1/%2.%3.%4.%5.%6.auc" )
                                 .arg( dirname )
                                 .arg( run_id )
                                 .arg( stype )
                                 .arg( cell )
                                 .arg( QChar( reference.channel ) )
                                 .arg( wvlen );
      wstat = US_DataIO::writeRawData( ofname, sample );
      if ( wstat == US_DataIO::OK )
      {
         ofname = refname;
         wstat  = US_DataIO::writeRawData( ofname, reference );
      }
   }
   else
   {
      double min_d = 1.0e99;
      double max_d = -1.0e99;
      for ( const US_DataIO::Scan& sc : sim_data.scanData )
      {
         for ( double v : sc.rvalues )
         {
            min_d = qMin( min_d, v );
            max_d = qMax( max_d, v );
         }
      }
      if ( min_d <= max_d )
      {
         clip_meta.min_d = min_d;
         clip_meta.max_d = max_d;
      }
      saved_clip_meta.resize( qMax( static_cast<int>( saved_clip_meta.size() ), i1 + 1 ) );
      saved_clip_meta[i1] = clip_meta;

      wstat = US_DataIO::writeRawData( ofname, sim_data );
   }
DbgLv(1) << "Sim:SV: after_write_rawdata" << ofname;

   if ( wstat != US_DataIO::OK )
   {  // Nothing was saved, so do not report completion
      progress->setValue( total_scans );
      lb_progress->setText( tr( "Save failed" ) );
      if ( supress_dialog )
      {
         qDebug() << "Error: could not write simulated data to" << ofname << "-" << US_DataIO::errorString( wstat );
      }
      else
      {
         save_reported = true;
         US_Notify::critical(
            this,
            tr( "Simulation Save Failed" ),
            tr( "The simulated data could not be written to\n%1\n\n%2" ).arg( ofname ).arg( US_DataIO::errorString( wstat ) ) );
      }
      return false;
   }

   progress->setValue( total_scans );
   lb_progress->setText( tr( "Completed" ) );
   return true;
}


void US_Astfem_Sim::plot( int step )
{
   QList< QColor > mcolors;
   int             nmcols     = plot2->map_colors( mcolors );
   double min_y_axis = 0.0;
   double max_y_axis = total_conc * 2.0;

   // Set plot scale for band-forming
   if ( simparams.band_forming )
   {
      max_y_axis = total_conc;
   }
   // adjust the plotting for the baseline offset if defined
   if ( simparams.baseline != 0.0)
   {
      min_y_axis += simparams.baseline;
      max_y_axis += simparams.baseline;
   }
   // For co-sedimenting solutes axes are auto-scaled
   if ( system.coSedSolute >= 0 || !buffer.cosed_component.isEmpty() )
   {
      scanPlot->setAxisAutoScale( QwtPlot::xBottom );
      scanPlot->setAxisAutoScale( QwtPlot::yLeft   );
   }
   else
   {
      scanPlot->setAxisAutoScale( QwtPlot::xBottom );
      scanPlot->setAxisScale( QwtPlot::yLeft, min_y_axis, max_y_axis );
   }

   QwtPlotGrid* grid2 = us_grid( scanPlot );
   grid2->enableX(    true );
   grid2->enableY(    true );

   // Walk scan index through previous steps
   int scanx        = 0;
   for ( int jj = 0; jj < step; jj++ )
      scanx           += sim_datas[ jj ].scanCount();

   // Plot the simulation
   if ( ! stopFlag )
    {
      int   scan_count = sim_datas[ step ].scanCount();
      int   points     = sim_datas[ step ].pointCount();
      int*  curve      = new int[ scan_count ];

      double*  x;
      double** y;

      x = new double  [ points ];
      y = new double* [ scan_count ];

      for ( int j = 0; j < points; j++ )
         x[ j ] = sim_datas[ step ].xvalues[ j ];

      for ( int j = 0; j < scan_count; j++ )
         y[ j ] = new double [ points ];

      for ( int j = 0; j < scan_count; j++ )
      {
         const int rcount = qMin( points, static_cast<int>( sim_datas[step].scanData[j].rvalues.size() ) );
         for ( int k = 0; k < points; k++ )
         {
            y[j][k] = ( k < rcount ) ? sim_datas[step].value( j, k ) : 0.0;
         }
      }

      for ( int j = 0; j < scan_count; j++ )
      {
         QString title = "Concentration" + QString::number( scanx+1 );
         QwtPlotCurve* plotCurve = new QwtPlotCurve( title );

         if ( nmcols > 0 )
            plotCurve->setPen ( QPen( mcolors[ scanx % nmcols ] ) );
         else
            plotCurve->setPen ( QPen( Qt::yellow ) );
         plotCurve->attach    ( scanPlot );
         plotCurve->setSamples( x, y[ j ], points );
         scanx++;
      }

      delete [] x;

      for ( int j = 0; j < scan_count; j++ ) delete [] y[ j ];
      delete [] y;

      delete [] curve;
      scanPlot->replot();
    }
}

// slot to update lcd based on current component
void US_Astfem_Sim::update_component( int component )
{
   lcd_component->setMode( QLCDNumber::Dec );
   lcd_component->display( component );
}

// slot to update progress by time step
void US_Astfem_Sim::show_progress( int time_step )
{
   progress->setValue( time_step );
}

// slot to initialize progress and set maximum steps
void US_Astfem_Sim::start_calc( int steps )
{
   progress_text    = lb_progress->text();
   progress_maximum = progress->maximum();
   progress_value   = progress->value();

   progress   ->setRange( 1, steps );
   progress   ->reset();
   lb_progress->setText( tr( "Calculating..." ) );
}

// slot to set progress to maximum
void US_Astfem_Sim::calc_over( void )
{
   progress_value = progress->maximum();
   progress   ->setValue  ( progress_value );
   lb_progress->setText( progress_text );
DbgLv(1) << "ASIM: over: progmax" << progress_value << "progress_text" << progress_text;
}

// slot to update movie plot
void US_Astfem_Sim::update_movie_plot( QVector< double >* x, double* c )
{
   QwtPlotGrid* grid2 = us_grid( moviePlot );
   grid2->enableX( true );
   grid2->enableY( true );
   moviePlot->setAxisAutoScale( QwtPlot::yLeft );
   moviePlot->setAxisScale( QwtPlot::xBottom, simparams.meniscus, simparams.bottom );

   double* r = new double [ x->size() ];

   for ( int i = 0; i < x->size(); i++ ) r[ i ] = (*x)[ i ];

   curve_count++;
   lcd_scan->display( curve_count );
   QwtPlotCurve* curve = new QwtPlotCurve( "Scan Number " + QString::number( curve_count ) );

   curve->setPen( QPen( US_GuiSettings::plotCurve(), 3 ) );
   curve->setSamples(r, c, x->size() );
   curve->attach ( moviePlot );

   moviePlot->replot();

   if ( save_movie )
   {
      QPixmap pmap;
      image_count++;
      imageName = imagedir + QString::asprintf( "frame%05d.png", image_count );
      if ( US_GuiUtil::save_png( imageName, moviePlot ) != 0 )
      {
         qWarning() << imageName << "plot not saved";
      }
   }

   qApp->processEvents();

   delete [] r;
   moviePlot->detachItems();
}

// slot to update movie plot
void US_Astfem_Sim::update_save_movie( bool ckd )
{
   save_movie   = ckd;

   if ( save_movie )
   {
      imagedir   = QFileDialog::getExistingDirectory( this,
            tr( "Select or create a movie frames directory" ),
            US_Settings::tmpDir() );
      if ( imagedir.isEmpty() )
      {
         imagedir   = US_Settings::tmpDir() + "/movies";
         QDir().mkpath( imagedir );
      }

      if ( ! imagedir.endsWith( "/" ) )
         imagedir   = imagedir + "/";
   }

}

void US_Astfem_Sim::update_time( double time )
{
   static int kstep = 0;
   double dtime = qRound( time );
   lcd_time ->display( dtime );

   if ( simparams.meshType != US_SimulationParameters::ASTFVM )
   {
      int tstep = (int) qRound( dtime * 100.0 / times_comp );
      tstep     = ( icomponent - 1 ) * 100 + tstep;
      if ( tstep != kstep )
      {
         show_progress( tstep );
         DbgLv( 1 ) << "ASIM: upd_tm: tstep" << tstep << "dtime" << dtime << "icomponent" << icomponent << "times_comp"
                    << times_comp;
      }
      kstep = tstep;
   }
}
