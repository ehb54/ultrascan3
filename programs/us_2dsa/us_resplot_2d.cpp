//! \file us_resplot_2d.cpp

#include "us_resplot_2d.h"
#include "us_2dsa.h"
#include "us_settings.h"
#include "us_gui_settings.h"
#include "us_gui_util.h"
#include "us_math2.h"
#include "us_constants.h"
#include <qwt_legend.h>

#include <QHeaderView>
#include <cmath>

// constructor:  residuals plot widget
US_ResidPlot2D::US_ResidPlot2D( QWidget* parent )
   : US_WidgetsDialog( nullptr, Qt::WindowFlags() )
{
   own_data        = false;
   task_rmsd       = 0.0;
   species_sim     = nullptr;
   species_ready   = false;
   build_gui( QString() );

   // get data pointers from parent widget

   have_ed   = false;
   have_sd   = false;
   have_ti   = false;
   have_ri   = false;
   have_bm   = false;
   skip_plot = true;
DbgLv(1) << "RP: P" << ( parent != 0 );

   if ( parent )
   {
      US_2dsa*  mainw = (US_2dsa*)parent;
      edata           = mainw->mw_editdata();
      sdata           = mainw->mw_simdata();
      excllist        = mainw->mw_excllist();
      ti_noise        = mainw->mw_ti_noise();
      ri_noise        = mainw->mw_ri_noise();
      have_ed         = ( edata != 0 );
      have_sd         = ( sdata != 0 );
      have_ti         = ( ti_noise != 0  &&  ti_noise->count > 0 );
      have_ri         = ( ri_noise != 0  &&  ri_noise->count > 0 );
DbgLv(1) << "RP:edata  " << have_ed << edata;
DbgLv(1) << "RP:sdata  " << have_sd << sdata;
DbgLv(1) << "RP:ti_noise count" << (have_ti ? ti_noise->count : 0);
DbgLv(1) << "RP:ri_noise count" << (have_ri ? ri_noise->count : 0);
   }

   else
   {
DbgLv(1) << "RP:edata  " << have_ed;
      qDebug() << "*ERROR* unable to get RP parent";
   }

   finish_setup();
}

// constructor:  residuals plot widget with its own data (e.g., of a fit task)
US_ResidPlot2D::US_ResidPlot2D( const US_DataIO::EditedData& edat,
                                const US_DataIO::RawData&    sdat,
                                const QVector< double >&     tinoi,
                                const QVector< double >&     rinoi,
                                const QString&               lbl,
                                const QString&               info,
                                const US_Species2DInput&     spinput )
   : US_WidgetsDialog( nullptr, Qt::WindowFlags() )
{
   own_data        = true;
   label           = lbl;
   species_in      = spinput;
   task_rmsd       = 0.0;
   species_sim     = nullptr;
   species_ready   = false;
   setAttribute( Qt::WA_DeleteOnClose, true );

   own_edata       = edat;
   own_sdata       = sdat;
   own_excl.clear();               // All scans of the data were fitted

   own_ti.type     = US_Noise::TI;
   own_ti.values   = tinoi;
   own_ti.count    = tinoi.size();
   if ( own_edata.pointCount() > 0 )
   {
      own_ti.minradius = own_edata.radius( 0 );
      own_ti.maxradius = own_edata.radius( own_edata.pointCount() - 1 );
   }
   own_ri.type     = US_Noise::RI;
   own_ri.values   = rinoi;
   own_ri.count    = rinoi.size();

   edata           = &own_edata;
   sdata           = &own_sdata;
   excllist        = &own_excl;
   ti_noise        = &own_ti;
   ri_noise        = &own_ri;
   have_ed         = ( edata->scanCount() > 0 );
   have_sd         = ( sdata->scanCount() > 0 );
   have_ti         = ( own_ti.count == edata->pointCount()  &&  own_ti.count > 0 );
   have_ri         = ( own_ri.count == edata->scanCount()   &&  own_ri.count > 0 );
   have_bm         = false;
   skip_plot       = true;

   const int nscans  = own_edata.scanCount();
   const int npoints = own_edata.pointCount();

   if ( have_ed  &&  have_sd  &&
        own_sdata.scanCount() == nscans  &&  own_sdata.pointCount() == npoints )
   {
      own_resid.resize( nscans * npoints );

      for ( int ss = 0; ss < nscans; ss++ )
      {
         const double rval = have_ri ? own_ri.values[ ss ] : 0.0;

         for ( int rr = 0; rr < npoints; rr++ )
         {
            const double tval = have_ti ? own_ti.values[ rr ] : 0.0;
            own_resid[ ss * npoints + rr ] =
               own_edata.value( ss, rr ) - own_sdata.value( ss, rr ) - tval - rval;
         }
      }

      task_rmsd = US_Species2D::rms( own_resid );
   }

   build_gui( info );

   if ( species_in.isValid() )
   {
      species_sim = new US_SpeciesSim2D( *species_in.dset, species_in.solutes,
                                         species_in.noisf, true,
                                         species_in.simcache.lock(), this );
      connect( species_sim, &US_SpeciesSim2D::progress,
               this,        &US_ResidPlot2D::species_progress );
      connect( species_sim, &QThread::finished,
               this,        &US_ResidPlot2D::species_done );
      species_sim->start();
   }

   finish_setup();
}

// Destructor
US_ResidPlot2D::~US_ResidPlot2D()
{
   if ( species_sim != nullptr )
   {
      species_sim->disconnect();
      species_sim->request_abort();
      species_sim->wait();
      delete species_sim;
      species_sim = nullptr;
   }

   if ( own_data  &&  resbmap )
      resbmap->close();            // The bitmap shows this dialog's data
}

// Lay out the GUI (with an optional description of the data)
void US_ResidPlot2D::build_gui( const QString& info )
{
   // lay out the GUI
   setWindowTitle( info.isEmpty()
      ? tr( "2-D Spectrum Analysis Data/Residuals Viewer" )
      : tr( "2DSA Task Data/Residuals Viewer:  %1" ).arg( label ) );
   setPalette( US_GuiSettings::frameColor() );

   p1size          = QSize( 560, 360 );
   p2size          = QSize( 560, 240 );

   dbg_level       = US_Settings::us_debug();
   resbmap         = 0;

   rightTabs       = nullptr;
   lb_spstatus     = nullptr;
   lb_sptbl_status = nullptr;
   cb_species      = nullptr;
   cb_spmode       = nullptr;
   le_sp_conc      = nullptr;
   le_sp_sigrms    = nullptr;
   le_sp_cancel    = nullptr;
   le_sp_visrms    = nullptr;
   le_sp_ti        = nullptr;
   le_sp_ri        = nullptr;
   le_sp_rmsdwo    = nullptr;
   tw_species      = nullptr;

   mainLayout      = new QHBoxLayout( this );
   leftLayout      = new QVBoxLayout();
   rightLayout     = new QVBoxLayout();
   datctrlsLayout  = new QGridLayout();
   resctrlsLayout  = new QGridLayout();
   buttonsLayout   = new QVBoxLayout();

   mainLayout->setSpacing        ( 2 );
   mainLayout->setContentsMargins( 2, 2, 2, 2 );

   QLabel* lb_datctrls    = us_banner( tr( "2DSA Data Viewer" ) );
   QLabel* lb_resctrls    = us_banner( tr( "2DSA Residuals Viewer" ) );
   QLabel* lb_vari        = us_label(  tr( "Variance:" ) );
   QLabel* lb_rmsd        = us_label(  tr( "RMSD:" ) );

   QPushButton* pb_close  = us_pushbutton( tr( "Close" ) );

   QLayout* lo_plteda =
      us_checkbox( tr( "Plot Experimental Data" ),      ck_plteda, true );
   QLayout* lo_subtin =
      us_checkbox( tr( "Subtract Time Invariant Noise" ),     ck_subtin );
   QLayout* lo_subrin =
      us_checkbox( tr( "Subtract Radially Invariant Noise" ), ck_subrin );
   QLayout* lo_pltsda =
      us_checkbox( tr( "Plot Simulated/Modeled Data" ), ck_pltsda, true );
   QLayout* lo_addtin =
      us_checkbox( tr( "Add Time Invariant Noise" ),          ck_addtin );
   QLayout* lo_addrin =
      us_checkbox( tr( "Add Radially Invariant Noise" ),      ck_addrin );
   QLayout* lo_pltres =
      us_checkbox( tr( "Plot Residuals" ),              ck_pltres, true );
   QLayout* lo_plttin =
      us_checkbox( tr( "Plot Time Invariant Noise" ),         ck_plttin );
   QLayout* lo_pltrin =
      us_checkbox( tr( "Plot Radially Invariant Noise" ),     ck_pltrin );
   QLayout* lo_pltran =
      us_checkbox( tr( "Plot Random Noise"     ),             ck_pltran  );
   QLayout* lo_shorbm =
      us_checkbox( tr( "Show Residuals Bitmap" ),             ck_shorbm );

   le_vari   = us_lineedit( "", -1, true );
   le_rmsd   = us_lineedit( "", -1, true );

   datctrlsLayout->addWidget( lb_datctrls, 0, 0, 1, 8 );
   datctrlsLayout->addLayout( lo_plteda,   1, 0, 1, 8 );
   datctrlsLayout->addLayout( lo_subtin,   2, 1, 1, 7 );
   datctrlsLayout->addLayout( lo_subrin,   3, 1, 1, 7 );
   datctrlsLayout->addLayout( lo_pltsda,   4, 0, 1, 8 );
   datctrlsLayout->addLayout( lo_addtin,   5, 1, 1, 7 );
   datctrlsLayout->addLayout( lo_addrin,   6, 1, 1, 7 );

   resctrlsLayout->addWidget( lb_resctrls, 0, 0, 1, 8 );
   resctrlsLayout->addLayout( lo_pltres,   1, 0, 1, 8 );
   resctrlsLayout->addLayout( lo_plttin,   2, 0, 1, 8 );
   resctrlsLayout->addLayout( lo_pltrin,   3, 0, 1, 8 );
   resctrlsLayout->addLayout( lo_pltran,   4, 0, 1, 8 );
   resctrlsLayout->addLayout( lo_shorbm,   5, 0, 1, 8 );
   resctrlsLayout->addWidget( lb_vari,     6, 0, 1, 3 );
   resctrlsLayout->addWidget( le_vari,     6, 3, 1, 5 );
   resctrlsLayout->addWidget( lb_rmsd,     7, 0, 1, 3 );
   resctrlsLayout->addWidget( le_rmsd,     7, 3, 1, 5 );

   buttonsLayout ->addWidget( pb_close );

   plotLayout1 = new US_Plot( data_plot1,
         tr( "Experimental Data" ),
         tr( "Radius (cm)" ),
         tr( "Absorbance" ) );

   plotLayout2 = new US_Plot( data_plot2,
         tr( "Residuals" ),
         tr( "Radius (cm)" ),
         tr( "OD Difference" ) );

   data_plot1->setCanvasBackground( Qt::black );
   data_plot2->setCanvasBackground( Qt::black );
   data_plot1->setMinimumSize( p1size );
   data_plot2->setMinimumSize( p2size );

   const bool show_species = ( own_data  &&  species_in.isValid() );

   if ( show_species )
   {
      rightTabs            = new QTabWidget( this );
      QWidget*     plotsPg = new QWidget( rightTabs );
      QVBoxLayout* plotsLt = new QVBoxLayout( plotsPg );
      plotsLt->setContentsMargins( 2, 2, 2, 2 );
      plotsLt->setSpacing( 2 );
      plotsLt->addLayout( plotLayout1 );
      plotsLt->addLayout( plotLayout2 );

      QWidget*     tablePg = new QWidget( rightTabs );
      QVBoxLayout* tableLt = new QVBoxLayout( tablePg );
      tableLt->setContentsMargins( 4, 4, 4, 4 );
      tableLt->setSpacing( 4 );
      lb_sptbl_status      = us_label( tr( "Simulating %1 fitted species..." )
                                       .arg( species_in.solutes.size() ) );
      tw_species           = new QTableWidget( tablePg );
      tw_species->setEditTriggers( QAbstractItemView::NoEditTriggers );
      tw_species->setSelectionBehavior( QAbstractItemView::SelectRows );
      tw_species->setSelectionMode( QAbstractItemView::SingleSelection );
      tw_species->setAlternatingRowColors( true );
      tw_species->verticalHeader()->setVisible( false );
      tableLt->addWidget( lb_sptbl_status );
      tableLt->addWidget( tw_species, 1 );

      rightTabs->addTab( plotsPg, tr( "Plots" ) );
      rightTabs->addTab( tablePg, tr( "All Species (%1)" )
                                  .arg( species_in.solutes.size() ) );
      rightLayout->addWidget( rightTabs );
   }
   else
   {
      rightLayout->addLayout( plotLayout1 );
      rightLayout->addLayout( plotLayout2 );
   }

   if ( ! info.isEmpty() )
   {  // Describe the data shown (e.g., which fit task)
      QLabel* lb_label   = us_banner( label );
      QLabel* lb_info    = us_label( info );
      lb_info->setWordWrap( true );
      lb_info->setTextInteractionFlags( Qt::TextSelectableByMouse );
      leftLayout ->addWidget( lb_label );
      leftLayout ->addWidget( lb_info  );
   }

   leftLayout ->addLayout( datctrlsLayout );
   leftLayout ->addLayout( resctrlsLayout );

   if ( show_species )
   {
      QGridLayout* spctrlsLayout = new QGridLayout();
      QLabel* lb_spbanner = us_banner( tr( "Species Breakdown" ) );
      lb_spstatus         = us_label( tr( "Simulating %1 species..." )
                                      .arg( species_in.solutes.size() ) );
      QLabel* lb_spsel    = us_label( tr( "Species:" ) );
      QLabel* lb_spmode   = us_label( tr( "Plot Mode:" ) );
      cb_species          = us_comboBox();
      cb_spmode           = us_comboBox();

      const int     stype = species_in.dset->solute_type;
      const QString ylbl  = US_Species2D::y_attr_label( stype );

      for ( int ii = 0; ii < species_in.solutes.size(); ii++ )
      {
         const US_Solute& sol  = species_in.solutes[ ii ];
         const double     yval = US_Species2D::y_attr_value( sol, stype );
         QString item          = QString( "#%1: s=%2 S, %3=%4, c=%5" )
                                 .arg( ii + 1 )
                                 .arg( sol.s * 1.0e+13, 0, 'g', 4 )
                                 .arg( ylbl )
                                 .arg( yval, 0, 'g', 4 )
                                 .arg( sol.c, 0, 'g', 4 );
         cb_species->addItem( item, ii );
      }

      cb_spmode->addItem( tr( "Task Data & Residuals" ), 0 );
      cb_spmode->addItem( tr( "(a) Full Signal:  c*a" ), 1 );
      cb_spmode->addItem( tr( "(b) Noise-Cancelled:  c*(a - center(a))" ), 2 );
      cb_spmode->addItem( tr( "(c) Fit-Visible:  c*center(a)" ), 3 );
      cb_spmode->addItem( tr( "(d) Residual w/o Species:  r + c*center(a)" ), 4 );

      QLabel* lb_sp_conc   = us_label( tr( "Conc.:" ) );
      QLabel* lb_sp_sigrms = us_label( tr( "Signal RMS:" ) );
      QLabel* lb_sp_cancel = us_label( tr( "Cancel %:" ) );
      QLabel* lb_sp_visrms = us_label( tr( "Visible RMS:" ) );
      QLabel* lb_sp_ti     = us_label( tr( "TI Share:" ) );
      QLabel* lb_sp_ri     = us_label( tr( "RI Share:" ) );
      QLabel* lb_sp_rmsdwo = us_label( tr( "RMSD w/o:" ) );

      le_sp_conc   = us_lineedit( "", -1, true );
      le_sp_sigrms = us_lineedit( "", -1, true );
      le_sp_cancel = us_lineedit( "", -1, true );
      le_sp_visrms = us_lineedit( "", -1, true );
      le_sp_ti     = us_lineedit( "", -1, true );
      le_sp_ri     = us_lineedit( "", -1, true );
      le_sp_rmsdwo = us_lineedit( "", -1, true );

      int srow = 0;
      spctrlsLayout->addWidget( lb_spbanner,  srow++, 0, 1, 4 );
      spctrlsLayout->addWidget( lb_spstatus,  srow++, 0, 1, 4 );
      spctrlsLayout->addWidget( lb_spsel,     srow,   0, 1, 1 );
      spctrlsLayout->addWidget( cb_species,   srow++, 1, 1, 3 );
      spctrlsLayout->addWidget( lb_spmode,    srow,   0, 1, 1 );
      spctrlsLayout->addWidget( cb_spmode,    srow++, 1, 1, 3 );
      spctrlsLayout->addWidget( lb_sp_conc,   srow,   0, 1, 1 );
      spctrlsLayout->addWidget( le_sp_conc,   srow,   1, 1, 1 );
      spctrlsLayout->addWidget( lb_sp_sigrms, srow,   2, 1, 1 );
      spctrlsLayout->addWidget( le_sp_sigrms, srow++, 3, 1, 1 );
      spctrlsLayout->addWidget( lb_sp_cancel, srow,   0, 1, 1 );
      spctrlsLayout->addWidget( le_sp_cancel, srow,   1, 1, 1 );
      spctrlsLayout->addWidget( lb_sp_visrms, srow,   2, 1, 1 );
      spctrlsLayout->addWidget( le_sp_visrms, srow++, 3, 1, 1 );
      spctrlsLayout->addWidget( lb_sp_ti,     srow,   0, 1, 1 );
      spctrlsLayout->addWidget( le_sp_ti,     srow,   1, 1, 1 );
      spctrlsLayout->addWidget( lb_sp_ri,     srow,   2, 1, 1 );
      spctrlsLayout->addWidget( le_sp_ri,     srow++, 3, 1, 1 );
      spctrlsLayout->addWidget( lb_sp_rmsdwo, srow,   0, 1, 1 );
      spctrlsLayout->addWidget( le_sp_rmsdwo, srow++, 1, 1, 3 );

      leftLayout->addLayout( spctrlsLayout );

      connect( cb_species, QOverload< int >::of( &QComboBox::currentIndexChanged ),
               this,       &US_ResidPlot2D::species_selected );
      connect( cb_spmode,  QOverload< int >::of( &QComboBox::currentIndexChanged ),
               this,       &US_ResidPlot2D::species_mode_changed );
      connect( tw_species, &QTableWidget::currentCellChanged,
               this,       &US_ResidPlot2D::species_table_row );
      connect( tw_species, &QTableWidget::cellDoubleClicked,
               this,       &US_ResidPlot2D::species_table_dblclick );

      update_species_stats();
   }

   leftLayout ->addStretch();
   leftLayout ->addLayout( buttonsLayout  );

   mainLayout->addLayout( leftLayout  );
   mainLayout->addLayout( rightLayout );

   connect( ck_plteda, &QAbstractButton::toggled,
            this,      &US_ResidPlot2D::pedaCheck );
   connect( ck_subtin, &QAbstractButton::toggled,
            this,      &US_ResidPlot2D::stinCheck );
   connect( ck_subrin, &QAbstractButton::toggled,
            this,      &US_ResidPlot2D::srinCheck );
   connect( ck_pltsda, &QAbstractButton::toggled,
            this,      &US_ResidPlot2D::psdaCheck );
   connect( ck_addtin, &QAbstractButton::toggled,
            this,      &US_ResidPlot2D::atinCheck );
   connect( ck_addrin, &QAbstractButton::toggled,
            this,      &US_ResidPlot2D::arinCheck );
   connect( ck_pltres, &QAbstractButton::toggled,
            this,      &US_ResidPlot2D::presCheck );
   connect( ck_plttin, &QAbstractButton::toggled,
            this,      &US_ResidPlot2D::ptinCheck );
   connect( ck_pltrin, &QAbstractButton::toggled,
            this,      &US_ResidPlot2D::prinCheck );
   connect( ck_pltran, &QAbstractButton::toggled,
            this,      &US_ResidPlot2D::pranCheck );
   connect( ck_shorbm, &QAbstractButton::toggled,
            this,      &US_ResidPlot2D::srbmCheck );

   connect( pb_close,  &QAbstractButton::clicked,
            this,      &US_ResidPlot2D::close_all );
}

// Set the controls for the data present, plot it and show the dialog
void US_ResidPlot2D::finish_setup()
{
   ck_subtin->setEnabled( have_ti );
   ck_subrin->setEnabled( have_ri );
   ck_addtin->setEnabled( have_ti );
   ck_addrin->setEnabled( have_ri );
   ck_plttin->setEnabled( have_ti );
   ck_pltrin->setEnabled( have_ri );

   ck_plteda->setChecked( true    );
   ck_subtin->setChecked( have_ti );
   ck_subrin->setChecked( have_ri );

   skip_plot = false;
   data_plot1->resize( p1size );
   data_plot2->resize( p2size );

   plot_data();

   setVisible( true );
   resize( p2size );
}

// plot-experimental-data box [un]checked
void US_ResidPlot2D::pedaCheck( bool chkd )
{
   if ( chkd )
   {  // box is being checked:  sub boxes enabled if data present
      ck_subtin->setEnabled( have_ti );
      ck_subrin->setEnabled( have_ri );
   }

   else
   {  // box is being unchecked:  sub boxes disabled
      ck_subtin->setEnabled( false );
      ck_subrin->setEnabled( false );
   }

   plot_data();
}

// subtract-ti-noise box [un]checked
void US_ResidPlot2D::stinCheck( bool )
{
   plot_data();
}

// subtract-ri-noise box [un]checked
void US_ResidPlot2D::srinCheck( bool )
{
   plot_data();
}

// plot-simulation-data box [un]checked
void US_ResidPlot2D::psdaCheck( bool chkd )
{
   if ( chkd )
   {  // box is being checked:  sub boxes enabled if data present
      ck_addtin->setEnabled( have_ti );
      ck_addrin->setEnabled( have_ri );
   }

   else
   {  // box is being unchecked:  sub boxes disabled
      ck_addtin->setEnabled( false );
      ck_addrin->setEnabled( false );
   }

   plot_data();
}

// add-ti-noise box [un]checked
void US_ResidPlot2D::atinCheck( bool )
{
   plot_data();
}

// add-ri-noise box [un]checked
void US_ResidPlot2D::arinCheck( bool )
{
   plot_data();
}

// plot-residuals  box [un]checked
void US_ResidPlot2D::presCheck( bool chkd )
{
   skip_plot = true;

   if ( chkd )
   {  // alternate residual plots unchecked
      connect_pboxes( false );
      ck_plttin->setChecked( false );
      ck_pltrin->setChecked( false );
      ck_pltran->setChecked( false );
      connect_pboxes( true  );
   }

   skip_plot = false;

   plot_data();
}

// plot-ti-noise box [un]checked
void US_ResidPlot2D::ptinCheck( bool chkd )
{
   skip_plot = true;

   if ( chkd )
   {  // alternate residual plots unchecked
      connect_pboxes( false );
      ck_pltres->setChecked( false );
      ck_pltrin->setChecked( false );
      ck_pltran->setChecked( false );
      connect_pboxes( true  );
   }

   skip_plot = false;

   plot_data();
}

// plot-ri-noise box [un]checked
void US_ResidPlot2D::prinCheck( bool chkd )
{
   skip_plot = true;

   if ( chkd )
   {  // alternate residual plots unchecked
      connect_pboxes( false );
      ck_pltres->setChecked( false );
      ck_plttin->setChecked( false );
      ck_pltran->setChecked( false );
      connect_pboxes( true  );
   }

   skip_plot = false;

   plot_data();
}

// plot-random-noise box [un]checked
void US_ResidPlot2D::pranCheck( bool chkd )
{
   skip_plot = true;

   if ( chkd )
   {  // alternate residual plots unchecked
      connect_pboxes( false );
      ck_pltres->setChecked( false );
      ck_plttin->setChecked( false );
      ck_pltrin->setChecked( false );
      connect_pboxes( true  );
   }

   skip_plot = false;

   plot_data();
}

// show-residual-bitmap box [un]checked
void US_ResidPlot2D::srbmCheck( bool chkd )
{
   if ( chkd )
   {  // bitmap checked:  replot to possibly build new map

      if ( have_bm )
      {  // if bitmap exists already, detect when closed
         connect( resbmap.data(), &QObject::destroyed,
                  this,    &US_ResidPlot2D::resids_closed );
      }

      plot_data();
   }
}

// close button clicked
void US_ResidPlot2D::close_all()
{
   if ( resbmap != 0 )
   {
      resbmap->close();
   }

   close();
}

// plot the data
void US_ResidPlot2D::plot_data()
{
   if ( skip_plot )  // avoid redundant successive calls
      return;

   plot_edata();     // plot experimental

   plot_rdata();     // plot residuals
}

// plot the experimental data
void US_ResidPlot2D::plot_edata()
{
   dataPlotClear( data_plot1 );
   data_plot1->setAxisAutoScale( QwtPlot::xBottom );
   data_plot1->setAxisAutoScale( QwtPlot::yLeft   );

   const int spmode = current_spmode();

   if ( spmode > 0 )
   {
      if ( ! have_ed )
      {
         data_plot1->replot();
         return;
      }

      const int spidx = cb_species ? cb_species->currentData().toInt() : -1;
      us_grid( data_plot1 );
      data_plot1->setAxisTitle( QwtPlot::xBottom, tr( "Radius (cm)" ) );
      data_plot1->setAxisTitle( QwtPlot::yLeft,
         tr( "Absorbance at " ) + edata->wavelength + tr( " nm" ) );

      if ( ! species_ready  ||  spidx < 0  ||  spidx >= species_cols.size() )
      {
         data_plot1->setTitle( species_sim != nullptr
            ? tr( "Species #%1 (computing...)" ).arg( spidx + 1 )
            : tr( "Species #%1 (unavailable)" ).arg( spidx + 1 ) );
         data_plot1->replot();
         return;
      }

      const QVector< double >& acol = species_cols[ spidx ];
      const int nscans  = edata->scanCount();
      const int npoints = edata->pointCount();
      const int ntot    = nscans * npoints;

      if ( acol.size() != ntot )
      {
         data_plot1->setTitle( tr( "Species #%1 (simulation unavailable)" )
                               .arg( spidx + 1 ) );
         data_plot1->replot();
         return;
      }

      const double conc = species_in.solutes[ spidx ].c;
      QVector< double > yvec( ntot );

      for ( int ii = 0; ii < ntot; ii++ )
         yvec[ ii ] = conc * acol[ ii ];

      QString title;
      QPen    pen_sp( US_GuiSettings::plotCurve() );

      if ( spmode == 1 )
      {
         title  = tr( "Species #%1 Full Signal:  c*a  (%2)" )
                  .arg( spidx + 1 ).arg( species_short_desc( spidx ) );
      }
      else if ( spmode == 2 )
      {
         QVector< double > yvis = yvec;
         US_Species2D::center( yvis, nscans, npoints, species_in.noisf );

         for ( int ii = 0; ii < ntot; ii++ )
            yvec[ ii ] -= yvis[ ii ];

         pen_sp = QPen( QColor( 255, 170, 0 ) );
         title  = tr( "Species #%1 Noise-Cancelled:  c*(a - center(a))  (%2)" )
                  .arg( spidx + 1 ).arg( species_short_desc( spidx ) );
      }
      else
      {
         US_Species2D::center( yvec, nscans, npoints, species_in.noisf );
         pen_sp = QPen( QColor( 80, 230, 140 ) );
         title  = ( spmode == 3 )
            ? tr( "Species #%1 Fit-Visible Signal:  c*center(a)  (%2)" )
              .arg( spidx + 1 ).arg( species_short_desc( spidx ) )
            : tr( "Species #%1 Fit-Visible Signal Removed:  c*center(a)  (%2)" )
              .arg( spidx + 1 ).arg( species_short_desc( spidx ) );
      }

      data_plot1->setTitle( title );

      QVector< double > rvec( npoints );
      QVector< double > vvec( npoints );

      for ( int jj = 0; jj < npoints; jj++ )
         rvec[ jj ] = edata->radius( jj );

      for ( int ii = 0; ii < nscans; ii++ )
      {
         const double* row = yvec.constData() + ii * npoints;

         for ( int jj = 0; jj < npoints; jj++ )
            vvec[ jj ] = row[ jj ];

         QString cname = tr( "Species %1 Scan %2" ).arg( spidx + 1 ).arg( ii );
         QwtPlotCurve* curv = us_curve( data_plot1, cname );
         curv->setPen( pen_sp );
         curv->setSamples( rvec.data(), vvec.data(), npoints );
      }

      data_plot1->replot();
      return;
   }

   bool   do_plteda = have_ed  &&  ck_plteda->isChecked();
   bool   do_pltsda = have_sd  &&  ck_pltsda->isChecked();
   bool   do_addtin = have_ti  &&  ck_addtin->isChecked();
   bool   do_subtin = have_ti  &&  ck_subtin->isChecked();
   bool   do_addrin = have_ri  &&  ck_addrin->isChecked();
   bool   do_subrin = have_ri  &&  ck_subrin->isChecked();

   int    points    = 0;
   int    count     = 0;
   double tinoi     = 0.0;
   double rinoi     = 0.0;
   double rl        = 0.0;
   //double vh        = 9999.0;
   double sval;

   if ( have_ed )
   {
      points   = edata->pointCount();
      rl       = edata->radius( 0 );
      //vh       = edata->value( 0, points - 1 );
      //vh      *= 1.05;
   }

   if ( !do_plteda  &&  !do_pltsda )
   {  // no real experimental plot specified:  re-do plot and return
      data_plot1->replot();
      return;
   }

   if ( do_plteda  &&  ! do_pltsda )
      data_plot1->setTitle( tr( "Experimental Data" ) );

   else if ( do_plteda  &&  do_pltsda )
      data_plot1->setTitle( tr( "Experimental and Simulated Data" ) );

   else
      data_plot1->setTitle( tr( "Simulated Data" ) );

   us_grid( data_plot1 );

   if ( do_plteda )
   {  // set title and values count for experimental data
      data_plot1->setAxisTitle( QwtPlot::yLeft,
         tr( "Absorbance at " ) + edata->wavelength + tr( " nm" ) );
      points   = edata->pointCount();
   }

   if ( do_pltsda )
   {  // set title and values count for simulation data
      if ( have_ed )
         data_plot1->setAxisTitle( QwtPlot::yLeft,
            tr( "Absorbance at " ) + edata->wavelength + tr( " nm" ) );
      else
         data_plot1->setAxisTitle( QwtPlot::yLeft, tr( "Absorbance" ) );

      count    = sdata->pointCount();
   }

   count    = ( points > count ) ? points : count;  // maximum array count

   QVector< double > rvec( count, 0.0 );
   QVector< double > vvec( count, 0.0 );

   double* rr  = rvec.data();
   double* vv  = vvec.data();

   QString       title;
   QwtPlotCurve* curv;
   QPen          pen_red(  Qt::red );
   QPen          pen_plot( US_GuiSettings::plotCurve() );

   if ( do_plteda )
   {  // plot experimental curves
      points   = edata->pointCount();
      count    = edata->scanCount();
      rinoi    = 0.0;
      tinoi    = 0.0;

      for ( int jj = 0; jj < points; jj++ )
      {  // get radii (x) just once
         rr[ jj ] = edata->radius( jj );
      }

      for ( int ii = 0; ii < count; ii++ )
      {  // get readings (y) for each scan
         if ( excllist->contains( ii ) )  continue;

         if ( do_subrin )
            rinoi    = ri_noise->values[ ii ];

         for ( int jj = 0; jj < points; jj++ )
         {  // each y is reading, optionally minus some noise
            if ( do_subtin )
               tinoi    = ti_noise->values[ jj ];

            vv[ jj ] = edata->value( ii, jj ) - rinoi - tinoi;
         }

         title   = tr( "Curve " ) + QString::number( ii );
         curv    = us_curve( data_plot1, title );

         curv->setPen    ( pen_plot );
         curv->setSamples( rr, vv, points );
      }
   }

   if ( do_pltsda )
   {  // plot simulation curves
      points   = sdata->pointCount();
      count    = sdata->scanCount();
      rinoi    = 0.0;
      tinoi    = 0.0;

      for ( int jj = 0; jj < points; jj++ )
      {  // get radii (x) just once
         rr[ jj ] = sdata->radius( jj );
      }

      for ( int ii = 0; ii < count; ii++ )
      {  // get readings (y) for each scan
         if ( excllist->contains( ii ) )  continue;

         if ( do_addrin )
            rinoi    = ri_noise->values[ ii ];

         for ( int jj = 0; jj < points; jj++ )
         {  // each y is reading, optionally plus some noise
            if ( do_addtin )
               tinoi    = ti_noise->values[ jj ];

            if ( rr[ jj ] >= rl )
               sval     = sdata->value( ii, jj ) + rinoi + tinoi;

            else
               sval     = edata->value( ii, jj ) - rinoi - tinoi;

            //if ( sval > vh )
            //   sval     = vv[ jj - 1 ];

            vv[ jj ] = sval;
         }

         title   = tr( "S-Curve " ) + QString::number( ii );
         curv    = us_curve( data_plot1, title );

         curv->setPen    ( pen_red );
         curv->setSamples( rr, vv, points );
      }
   }

   data_plot1->replot();
}

// plot the residual data
void US_ResidPlot2D::plot_rdata()
{
   dataPlotClear( data_plot2 );
   data_plot2->setAxisAutoScale( QwtPlot::yLeft );
   data_plot2->setAxisTitle( QwtPlot::yLeft, tr( "OD Difference" ) );

   const int spmode = current_spmode();

   if ( spmode == 4 )
   {
      if ( ! have_ed )
      {
         data_plot2->replot();
         return;
      }

      const int spidx   = cb_species ? cb_species->currentData().toInt() : -1;
      const int nscans  = edata->scanCount();
      const int npoints = edata->pointCount();
      const int ntot    = nscans * npoints;

      us_grid( data_plot2 );
      data_plot2->setAxisTitle( QwtPlot::xBottom, tr( "Radius (cm)" ) );

      const double xlo = edata->radius( 0 ) - 0.05;
      const double xhi = edata->radius( npoints - 1 ) + 0.05;
      double xr[ 2 ]   = { xlo, xhi };
      double yr[ 2 ]   = { 0.0, 0.0 };
      QwtPlotCurve* zc = us_curve( data_plot2, "zero-line" );
      zc->setPen( QPen( QBrush( Qt::red ), 2 ) );
      zc->setSamples( xr, yr, 2 );

      if ( ! species_ready  ||  spidx < 0  ||  spidx >= species_cols.size()  ||
           species_cols[ spidx ].size() != ntot  ||  own_resid.size() != ntot )
      {
         data_plot2->setTitle( species_sim != nullptr
            ? tr( "Residual Without Species #%1 (computing...)" ).arg( spidx + 1 )
            : tr( "Residual Without Species #%1 (unavailable)" ).arg( spidx + 1 ) );
         data_plot2->setAxisScale( QwtPlot::xBottom, xlo, xhi );
         data_plot2->replot();
         return;
      }

      const double conc = species_in.solutes[ spidx ].c;
      QVector< double > yvis( ntot );

      for ( int ii = 0; ii < ntot; ii++ )
         yvis[ ii ] = conc * species_cols[ spidx ][ ii ];

      US_Species2D::center( yvis, nscans, npoints, species_in.noisf );

      QVector< double > rvec( npoints );
      QVector< double > vvec( npoints );

      for ( int jj = 0; jj < npoints; jj++ )
         rvec[ jj ] = edata->radius( jj );

      const bool do_shorbm = ck_shorbm->isChecked();
      QVector< QVector< double > > resids;

      if ( do_shorbm )
         resids.resize( nscans );

      for ( int ii = 0; ii < nscans; ii++ )
      {
         for ( int jj = 0; jj < npoints; jj++ )
            vvec[ jj ] = own_resid[ ii * npoints + jj ] + yvis[ ii * npoints + jj ];

         if ( do_shorbm )
            resids[ ii ] = vvec;

         QwtPlotCurve* curv = us_curve( data_plot2, tr( "resids_wo_%1" ).arg( ii ) );
         curv->setPen( QPen( Qt::cyan ) );
         curv->setStyle( QwtPlotCurve::Dots );
         curv->setSamples( rvec.data(), vvec.data(), npoints );
      }

      const double rmsd_wo = ( spidx < species_stats.size() && species_stats[ spidx ].valid )
                             ? species_stats[ spidx ].rmsd_without
                             : 0.0;
      data_plot2->setTitle(
         tr( "Residual Without Species #%1:  r + c*center(a)  (RMSD %2 vs %3)" )
         .arg( spidx + 1 )
         .arg( rmsd_wo, 0, 'e', 4 )
         .arg( task_rmsd, 0, 'e', 4 ) );

      if ( do_shorbm )
      {
         if ( resbmap )
         {
            resbmap->replot( resids );
            resbmap->raise();
         }
         else
         {
            resbmap = new US_ResidsBitmap( resids );
            if ( own_data )
               resbmap->setWindowTitle( tr( "Residuals Pixel Map:  %1" ).arg( label ) );
            connect( resbmap.data(), &QObject::destroyed,
                     this,    &US_ResidPlot2D::resids_closed );
            resbmap->move( this->pos() + QPoint( 100, 100 ) );
            resbmap->show();
            resbmap->raise();
         }
      }

      data_plot2->setAxisScale( QwtPlot::xBottom, xlo, xhi );
      data_plot2->replot();
      return;
   }

   bool   do_pltres = have_ed  &&  ck_pltres->isChecked()  &&  have_sd;
   bool   do_plttin = have_ti  &&  ck_plttin->isChecked();
   bool   do_pltrin = have_ri  &&  ck_pltrin->isChecked();
   bool   do_pltran = have_ed  &&  ck_pltran->isChecked()  &&  have_sd;
   bool   do_shorbm = have_ed  &&  ck_shorbm->isChecked()  &&  have_sd;
   bool   do_addtin = have_ti  &&  ck_addtin->isChecked();
   bool   do_subtin = have_ti  &&  ck_subtin->isChecked();
   bool   do_addrin = have_ri  &&  ck_addrin->isChecked();
   bool   do_subrin = have_ri  &&  ck_subrin->isChecked();

   int    points    = edata->pointCount();
   int    count     = edata->scanCount();
   double tinoi     = 0.0;
   double rinoi     = 0.0;
   double rmsd      = 0.0;

   if ( !do_pltres  &&  !do_plttin  && !do_pltrin  &&
        !do_pltran  &&  !do_shorbm )
   {  // if no plots specified, just clean up plot and return
      data_plot2->replot();
      return;
   }

   us_grid( data_plot2 );
   data_plot2->setAxisTitle( QwtPlot::xBottom, tr( "Radius (cm)" ) );

   int vsize = qMax( sdata->pointCount(), qMax( points, count ) );

   QVector< double > rvec( vsize, 0.0 );
   QVector< double > vvec( vsize, 0.0 );

   double* rr  = rvec.data();
   double* vv  = vvec.data();

   QString       title;
   QwtPlotCurve* curv;
   QPen          pen_plot( Qt::green );

   // plot a zero line in red
   double xlo = edata->radius(          0 ) - 0.05;
   double xhi = edata->radius( points - 1 ) + 0.05;
   rr[ 0 ]    = !do_pltrin ? xlo : 0.0;
   rr[ 1 ]    = !do_pltrin ? xhi : double( count );
   vv[ 0 ]    = 0.0;
   vv[ 1 ]    = 0.0;
   curv       = us_curve( data_plot2, "zero-line" );
   curv->setPen    ( QPen( QBrush( Qt::red ), 2 ) );
   curv->setSamples( rr, vv, 2 );

   if ( do_pltres )
   {  // plot residuals
      data_plot2->setTitle( tr( "Residuals" ) );

      for ( int jj = 0; jj < points; jj++ )
      {  // get radii (x) just once
         rr[ jj ] = sdata->radius( jj );
      }

      int    kntva     = 0;

      for ( int ii = 0; ii < count; ii++ )
      {  // get readings (y) for each scan
         if ( excllist->contains( ii ) )  continue;

         rinoi    = 0.0;
         if ( do_subrin )
            rinoi    = ri_noise->values[ ii ];
         if ( do_addrin )
            rinoi   += ri_noise->values[ ii ];

         for ( int jj = 0; jj < points; jj++ )
         {  // each residual is e-value minus s-value
            tinoi    = 0.0;
            if ( do_subtin )
               tinoi    = ti_noise->values[ jj ];
            if ( do_addtin )
               tinoi   += ti_noise->values[ jj ];

            vv[ jj ] = edata->value( ii, jj ) - sdata->value( ii, jj )
                       - rinoi - tinoi;
            rmsd    += sq( vv[ jj ] );
            kntva++;
         }

         title   = tr( "resids " ) + QString::number( ii );
         curv    = us_curve( data_plot2, title );

         curv->setPen    ( pen_plot );
         curv->setStyle  ( QwtPlotCurve::Dots );
         curv->setSamples( rr, vv, points );
      }

      // display variance and RMSD
      rmsd   /= (double)( kntva );
      le_vari->setText( QString::number( rmsd ) );
      rmsd    = sqrt( rmsd );
      le_rmsd->setText( QString::number( rmsd ) );
//DbgLv(1) << "RP:(1res)rmsd" << rmsd;
//*Debug
//DbgLv(1) << "BEFORE data00" << edata->value(0,0);
//ti_noise->apply_to_data(*edata);
//DbgLv(1) << " TIrmv  data00" << edata->value(0,0);
//ti_noise->apply_to_data(*edata,false);
//DbgLv(1) << "  TIadd  data00" << edata->value(0,0);
//ri_noise->apply_to_data(*edata);
//DbgLv(1) << " RIrmv  data00" << edata->value(0,0);
//ri_noise->apply_to_data(*edata,false);
//DbgLv(1) << "  RIadd  data00" << edata->value(0,0);
//US_Noise::apply_noise(*edata,ti_noise);
//DbgLv(1) << " TIrmv  data00" << edata->value(0,0);
//US_Noise::apply_noise(*edata,ti_noise,false);
//DbgLv(1) << "  TIadd  data00" << edata->value(0,0);
//US_Noise::apply_noise(*edata,ri_noise);
//DbgLv(1) << " RIrmv  data00" << edata->value(0,0);
//US_Noise::apply_noise(*edata,ri_noise,false);
//DbgLv(1) << "  RIadd  data00" << edata->value(0,0);
   }

   else if ( do_plttin )
   {  // plot time-invariant noise
      data_plot2->setTitle( tr( "Time-Invariant Noise" ) );

      for ( int jj = 0; jj < points; jj++ )
      {  // accumulate radii and noise values
         rr[ jj ] = edata->radius( jj );
         vv[ jj ] = ti_noise->values[ jj ];
      }

      title   = tr( "ti_noise" );
      curv    = us_curve( data_plot2, title );

      curv->setPen    ( pen_plot );
      curv->setSamples( rr, vv, points );
   }

   else if ( do_pltrin )
   {  // plot radially-invariant noise
      data_plot2->setTitle( tr( "Radially-Invariant Noise" ) );

      for ( int ii = 0; ii < count; ii++ )
      {  // accumulate scan numbers and noise values
         rr[ ii ] = (double)( ii + 1 );
         vv[ ii ] = ri_noise->values[ ii ];
      }

      title   = tr( "ri_noise" );
      curv    = us_curve( data_plot2, title );
      xlo     = 1.0;
      xhi     = (double)count;

      data_plot2->setAxisTitle( QwtPlot::xBottom, tr( "Scan Number" ) );
      curv->setPen    ( pen_plot );
      curv->setSamples( rr, vv, count );
   }

   else if ( do_pltran )
   {  // plot random noise
      data_plot2->setTitle( tr( "Random Noise" ) );

      for ( int jj = 0; jj < points; jj++ )
      {  // get radii (x) just once
         rr[ jj ] = sdata->radius( jj );
      }

      int    kntva     = 0;

      for ( int ii = 0; ii < count; ii++ )
      {  // get random noise (y) for each scan
         if ( excllist->contains( ii ) )  continue;

         rinoi    = have_ri ? ri_noise->values[ ii ] : 0.0;

         for ( int jj = 0; jj < points; jj++ )
         {  // each random value is e-value minus s-value with optional noise
            tinoi    = have_ti ? ti_noise->values[ jj ] : 0.0;

            vv[ jj ] = edata->value( ii, jj ) - sdata->value( ii, jj )
                       - rinoi - tinoi;
            rmsd    += sq( vv[ jj ] );
            kntva++;
         }

         title   = tr( "random noise " ) + QString::number( ii );
         curv    = us_curve( data_plot2, title );

         curv->setPen    ( pen_plot );
         curv->setStyle  ( QwtPlotCurve::Dots );
         curv->setSamples( rr, vv, points );
      }

      // display variance and RMSD
      rmsd   /= (double)( kntva );
      le_vari->setText( QString::number( rmsd ) );
      rmsd    = sqrt( rmsd );
      le_rmsd->setText( QString::number( rmsd ) );
//DbgLv(1) << "RP:(2ran)rmsd" << rmsd;
   }


   if ( do_shorbm )
   {  // show residuals bitmap (if not already shown)

      QVector< QVector< double > > resids;
      QVector< double >            resscan;

      resids .resize( count );
      resscan.resize( points );
      rmsd      = 0.0;
      int kntva = 0;

      for ( int ii = 0; ii < count; ii++ )
      {  // build a vector for each scan
         if ( excllist->contains( ii ) )
         {
            resscan.fill( 0.0 );
            resids[ ii ] = resscan;
            continue;
         }

         rinoi    = 0.0;
         if ( do_subrin )
            rinoi    = ri_noise->values[ ii ];
         if ( do_addrin )
            rinoi   += ri_noise->values[ ii ];

         for ( int jj = 0; jj < points; jj++ )
         {  // build residual values within a scan
            tinoi    = 0.0;
            if ( do_subtin )
               tinoi    = ti_noise->values[ jj ];
            if ( do_addtin )
               tinoi   += ti_noise->values[ jj ];


            resscan[ jj ] = edata->value( ii, jj ) - sdata->value( ii, jj )
                            - rinoi - tinoi;
            rmsd         += sq( resscan[ jj ] );
            kntva++;
         }

         resids[ ii ] = resscan;
      }

      rmsd   /= (double)( kntva );
      le_vari->setText( QString::number( rmsd ) );
      rmsd    = sqrt( rmsd );
      le_rmsd->setText( QString::number( rmsd ) );

      if ( resbmap )
      {  // already have resbmap:  just replot residuals bitmap
         resbmap->replot( resids );
         resbmap->raise();
      }

      else
      {  // pop up a little dialog with residuals bitmap
         resbmap = new US_ResidsBitmap( resids );
         if ( own_data )
            resbmap->setWindowTitle( tr( "Residuals Pixel Map:  %1" ).arg( label ) );
         connect( resbmap.data(), &QObject::destroyed,
                  this,    &US_ResidPlot2D::resids_closed );
         resbmap->move( this->pos() + QPoint( 100, 100 ) );
         resbmap->show();
         resbmap->raise();
      }

      qApp->processEvents();
   }

   // display curves we have created; then clean up

   data_plot2->setAxisScale( QwtPlot::xBottom, xlo, xhi );
   data_plot2->replot();
}

// react to residual bitmap having been closed
void US_ResidPlot2D::resids_closed()
{
DbgLv(1) << "Resids BitMap Closed!!!";
   resbmap = 0;
   have_bm = false;
   ck_shorbm->setChecked( false );
}

// Return a QwtPlot pointer to the upper plot
QwtPlot* US_ResidPlot2D::rp_data_plot1()
{
   return data_plot1;
}

// Return a QwtPlot pointer to the lower plot
QwtPlot* US_ResidPlot2D::rp_data_plot2()
{
   return data_plot2;
}

// Connect/Disconnect plot type boxes
void US_ResidPlot2D::connect_pboxes( bool conn )
{
   if ( conn )
   {  // Connect slots for plot boxes
      connect( ck_pltres, &QAbstractButton::toggled,
               this,      &US_ResidPlot2D::presCheck );
      connect( ck_plttin, &QAbstractButton::toggled,
               this,      &US_ResidPlot2D::ptinCheck );
      connect( ck_pltrin, &QAbstractButton::toggled,
               this,      &US_ResidPlot2D::prinCheck );
      connect( ck_pltran, &QAbstractButton::toggled,
               this,      &US_ResidPlot2D::pranCheck );
   }

   else
   {  // Disconnect slots for plot boxes
      ck_pltres->disconnect();
      ck_plttin->disconnect();
      ck_pltrin->disconnect();
      ck_pltran->disconnect();
   }
}

int US_ResidPlot2D::current_spmode() const
{
   return ( cb_spmode != nullptr ) ? cb_spmode->currentData().toInt() : 0;
}

QString US_ResidPlot2D::species_short_desc( int spidx ) const
{
   if ( spidx < 0  ||  spidx >= species_in.solutes.size()  ||  ! species_in.dset )
      return QString();

   const US_Solute& sol   = species_in.solutes[ spidx ];
   const int        stype = species_in.dset->solute_type;
   const QString    ylbl  = US_Species2D::y_attr_label( stype );
   const double     yval  = US_Species2D::y_attr_value( sol, stype );

   return QString( "s=%1 S, %2=%3" )
          .arg( sol.s * 1.0e+13, 0, 'g', 4 )
          .arg( ylbl )
          .arg( yval, 0, 'g', 4 );
}

void US_ResidPlot2D::species_progress( int done, int total )
{
   QString msg = tr( "Simulating species (%1 / %2)..." ).arg( done ).arg( total );

   if ( lb_spstatus != nullptr )
      lb_spstatus->setText( msg );

   if ( lb_sptbl_status != nullptr )
      lb_sptbl_status->setText( msg );
}

void US_ResidPlot2D::species_done()
{
   if ( species_sim == nullptr )
      return;

   const bool ok = species_sim->completed();

   if ( ok )
   {
      species_cols  = species_sim->columns();
      const int nscans  = species_sim->scans();
      const int npoints = species_sim->points();
      const int nsol    = species_in.solutes.size();
      species_stats.resize( nsol );

      for ( int ii = 0; ii < nsol; ii++ )
      {
         const QVector< double > acol =
            ( ii < species_cols.size() ) ? species_cols[ ii ] : QVector< double >();
         species_stats[ ii ] = US_Species2D::analyze(
            acol, species_in.solutes[ ii ].c, own_resid,
            own_ti.values, own_ri.values,
            nscans, npoints, species_in.noisf );
      }

      species_ready = true;
   }

   species_sim->deleteLater();
   species_sim = nullptr;

   const int cur   = cb_species ? cb_species->currentIndex() : 0;
   const int stype = species_in.dset ? species_in.dset->solute_type : 0;
   const QString ylbl = US_Species2D::y_attr_label( stype );

   if ( cb_species != nullptr )
   {
      QSignalBlocker sb( cb_species );
      cb_species->clear();

      for ( int ii = 0; ii < species_in.solutes.size(); ii++ )
      {
         const US_Solute& sol  = species_in.solutes[ ii ];
         const double     yval = US_Species2D::y_attr_value( sol, stype );
         QString          cpct = tr( "n/a" );

         if ( ii < species_stats.size()  &&  species_stats[ ii ].valid )
            cpct = QString::number( species_stats[ ii ].cancel_pct, 'f', 2 ) + "%";

         QString item = QString( "#%1: s=%2 S, %3=%4, c=%5, %6" )
                        .arg( ii + 1 )
                        .arg( sol.s * 1.0e+13, 0, 'g', 4 )
                        .arg( ylbl )
                        .arg( yval, 0, 'g', 4 )
                        .arg( sol.c, 0, 'g', 4 )
                        .arg( cpct );
         cb_species->addItem( item, ii );
      }

      if ( cur >= 0  &&  cur < cb_species->count() )
         cb_species->setCurrentIndex( cur );
   }

   const QString done_msg = ok
      ? tr( "%1 fitted species analyzed (task RMSD: %2)" )
        .arg( species_in.solutes.size() )
        .arg( task_rmsd, 0, 'e', 4 )
      : tr( "Species analysis unavailable" );

   if ( lb_spstatus != nullptr )
      lb_spstatus->setText( done_msg );

   if ( lb_sptbl_status != nullptr )
      lb_sptbl_status->setText( done_msg );

   fill_species_table();
   update_species_stats();

   if ( current_spmode() > 0 )
      plot_data();
}

void US_ResidPlot2D::species_selected( int idx )
{
   update_species_stats();

   if ( tw_species != nullptr  &&  idx >= 0  &&  idx < tw_species->rowCount() )
   {
      QSignalBlocker sb( tw_species );
      tw_species->selectRow( idx );
   }

   if ( current_spmode() > 0 )
      plot_data();
}

void US_ResidPlot2D::species_mode_changed( int )
{
   update_mode_controls();
   plot_data();
}

void US_ResidPlot2D::species_table_row( int row, int, int, int )
{
   if ( cb_species == nullptr  ||  row < 0  ||  row >= cb_species->count() )
      return;

   if ( cb_species->currentIndex() != row )
      cb_species->setCurrentIndex( row );
}

void US_ResidPlot2D::species_table_dblclick( int row, int )
{
   if ( cb_species == nullptr  ||  row < 0  ||  row >= cb_species->count() )
      return;

   cb_species->setCurrentIndex( row );

   if ( rightTabs != nullptr )
      rightTabs->setCurrentIndex( 0 );

   if ( cb_spmode != nullptr  &&  current_spmode() == 0 )
      cb_spmode->setCurrentIndex( 4 );
}

void US_ResidPlot2D::update_mode_controls()
{
   const int  spmode   = current_spmode();
   const bool data_on  = ( spmode == 0 );
   const bool res_on   = ( spmode != 4 );

   ck_plteda->setEnabled( data_on );
   ck_pltsda->setEnabled( data_on );
   ck_subtin->setEnabled( data_on  &&  have_ti  &&  ck_plteda->isChecked() );
   ck_subrin->setEnabled( data_on  &&  have_ri  &&  ck_plteda->isChecked() );
   ck_addtin->setEnabled( data_on  &&  have_ti  &&  ck_pltsda->isChecked() );
   ck_addrin->setEnabled( data_on  &&  have_ri  &&  ck_pltsda->isChecked() );

   ck_pltres->setEnabled( res_on );
   ck_plttin->setEnabled( res_on  &&  have_ti );
   ck_pltrin->setEnabled( res_on  &&  have_ri );
   ck_pltran->setEnabled( res_on );
}

void US_ResidPlot2D::update_species_stats()
{
   if ( cb_species == nullptr )
      return;

   const int idx = cb_species->currentData().toInt();

   if ( idx < 0  ||  idx >= species_in.solutes.size() )
      return;

   le_sp_conc->setText( QString::number( species_in.solutes[ idx ].c, 'e', 4 ) );

   if ( ! species_ready  ||  idx >= species_stats.size()  ||
        ! species_stats[ idx ].valid )
   {
      const QString pending = ( species_sim != nullptr ) ? tr( "..." ) : tr( "-" );
      le_sp_sigrms->setText( pending );
      le_sp_cancel->setText( pending );
      le_sp_visrms->setText( pending );
      le_sp_ti    ->setText( pending );
      le_sp_ri    ->setText( pending );
      le_sp_rmsdwo->setText( pending );
      return;
   }

   const US_Species2DStats& st = species_stats[ idx ];
   le_sp_sigrms->setText( QString::number( st.signal_rms,  'e', 4 ) );
   le_sp_cancel->setText( QString::number( st.cancel_pct,  'f', 2 ) + " %" );
   le_sp_visrms->setText( QString::number( st.visible_rms, 'e', 4 ) );

   if ( ( species_in.noisf & 1 ) != 0 )
   {
      le_sp_ti->setText( QString( "%1 (%2%)" )
         .arg( st.ti_rms, 0, 'e', 3 )
         .arg( st.ti_rel * 100.0, 0, 'f', 1 ) );
   }
   else
   {
      le_sp_ti->setText( "-" );
   }

   if ( ( species_in.noisf & 2 ) != 0 )
   {
      le_sp_ri->setText( QString( "%1 (%2%)" )
         .arg( st.ri_rms, 0, 'e', 3 )
         .arg( st.ri_rel * 100.0, 0, 'f', 1 ) );
   }
   else
   {
      le_sp_ri->setText( "-" );
   }

   const double delta = st.rmsd_without - task_rmsd;
   const double dpct  = ( task_rmsd > 0.0 ) ? ( 100.0 * delta / task_rmsd ) : 0.0;
   le_sp_rmsdwo->setText( QString( "%1  (+%2, +%3%)" )
      .arg( st.rmsd_without, 0, 'e', 4 )
      .arg( delta, 0, 'e', 3 )
      .arg( dpct, 0, 'f', 2 ) );
}

void US_ResidPlot2D::fill_species_table()
{
   if ( tw_species == nullptr )
      return;

   const int     stype = species_in.dset ? species_in.dset->solute_type : 0;
   const QString ylbl  = US_Species2D::y_attr_label( stype );
   const int     nsol  = species_in.solutes.size();

   QStringList headers;
   headers << tr( "#" )
           << tr( "s (S)" )
           << ylbl
           << tr( "Conc." )
           << tr( "Signal RMS" )
           << tr( "Cancellable %" )
           << tr( "Visible RMS" )
           << tr( "TI Share (% fit)" )
           << tr( "RI Share (% fit)" )
           << tr( "RMSD w/o Species" );

   QSignalBlocker sb( tw_species );
   tw_species->clear();
   tw_species->setColumnCount( headers.size() );
   tw_species->setHorizontalHeaderLabels( headers );
   tw_species->setRowCount( nsol );

   auto set_cell = [&]( int row, int col, const QString& text )
   {
      QTableWidgetItem* it = new QTableWidgetItem( text );
      it->setTextAlignment( Qt::AlignRight | Qt::AlignVCenter );
      tw_species->setItem( row, col, it );
   };

   for ( int ii = 0; ii < nsol; ii++ )
   {
      const US_Solute& sol  = species_in.solutes[ ii ];
      const double     yval = US_Species2D::y_attr_value( sol, stype );

      set_cell( ii, 0, QString::number( ii + 1 ) );
      set_cell( ii, 1, QString::number( sol.s * 1.0e+13, 'f', 3 ) );
      set_cell( ii, 2, QString::number( yval, 'g', 4 ) );
      set_cell( ii, 3, QString::number( sol.c, 'e', 4 ) );

      if ( ii < species_stats.size()  &&  species_stats[ ii ].valid )
      {
         const US_Species2DStats& st = species_stats[ ii ];
         set_cell( ii, 4, QString::number( st.signal_rms, 'e', 4 ) );
         set_cell( ii, 5, QString::number( st.cancel_pct, 'f', 2 ) + " %" );
         set_cell( ii, 6, QString::number( st.visible_rms, 'e', 4 ) );
         set_cell( ii, 7, ( ( species_in.noisf & 1 ) != 0 )
                          ? QString( "%1 (%2%)" ).arg( st.ti_rms, 0, 'e', 3 )
                                                 .arg( st.ti_rel * 100.0, 0, 'f', 1 )
                          : QString( "-" ) );
         set_cell( ii, 8, ( ( species_in.noisf & 2 ) != 0 )
                          ? QString( "%1 (%2%)" ).arg( st.ri_rms, 0, 'e', 3 )
                                                 .arg( st.ri_rel * 100.0, 0, 'f', 1 )
                          : QString( "-" ) );
         set_cell( ii, 9, QString::number( st.rmsd_without, 'e', 4 ) );
      }
      else
      {
         for ( int col = 4; col <= 9; col++ )
            set_cell( ii, col, "-" );
      }
   }

   tw_species->resizeColumnsToContents();

   if ( cb_species != nullptr )
   {
      const int cur = cb_species->currentIndex();
      if ( cur >= 0  &&  cur < tw_species->rowCount() )
         tw_species->selectRow( cur );
   }
}

