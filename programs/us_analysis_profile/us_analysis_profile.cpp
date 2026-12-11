//! \file us_analysis_profile.cp

#include "us_analysis_profile.h"
#include "us_ana_profile_load_gui.h"
#include "us_datafiles.h"
#include "us_license.h"
#include "us_report_gmp.h"
#include "us_sleep.h"
#include "us_table.h"
#include "us_util.h"

#ifndef DbgLv
#define DbgLv(a) if(dbg_level>=a)qDebug()
#endif

// Constructor:  build the main layout with tab widget panels
US_AnalysisProfileGui::US_AnalysisProfileGui() : US_Widgets()
{
   dbg_level    = US_Settings::us_debug();
   curr_panx    = 0;

   setWindowTitle( tr( "Define An Analysis Profile" ) );
   setPalette( US_GuiSettings::frameColor() );

   QVBoxLayout* main      = new QVBoxLayout( this );
   main->setSpacing         ( 2 );
   main->setContentsMargins ( 2, 2, 2, 2 );
   QGridLayout* statL     = new QGridLayout();
   QHBoxLayout* buttL     = new QHBoxLayout();

   connection_status    = false;
   automode             = false;
   abde_mode_aprofile   = false;
   velmwl_mode_aprofile = false;

   // Create tab and panel widgets
   tabWidget           = us_tabwidget();

   tabWidget->setTabPosition( QTabWidget::North );

DbgLv(1) << "MAIN: create panels";
   apanGeneral         = new US_AnaprofPanGen   ( this );
DbgLv(1) << "MAIN:  apGE done";
   apan2DSA            = new US_AnaprofPan2DSA  ( this );
DbgLv(1) << "MAIN:  ap2D done";
   apanPCSA            = new US_AnaprofPanPCSA  ( this );
DbgLv(1) << "MAIN:  apPC done";
//DbgLv(1) << "MAIN:  apUP done";
   statflag            = 0;

   // Add panels to the tab widget
   tabWidget->addTab( apanGeneral,   tr( "1: General" ) );
   tabWidget->addTab( apan2DSA,      tr( "2: 2DSA"    ) );
   tabWidget->addTab( apanPCSA,      tr( "3: PCSA"    ) );
//   tabWidget->addTab( apanStatus,    tr( "9: Status"  ) );
   tabWidget->setCurrentIndex( curr_panx );
DbgLv(1) << "MAIN:  tabs added";

   //tabWidget->tabBar()->setEnabled(false);

   // Add bottom buttons
   pb_help   = us_pushbutton( tr( "Help" ) );
   pb_next   = us_pushbutton( tr( "Next Panel" ) );
   pb_prev   = us_pushbutton( tr( "Previous Panel" ) );
   pb_close  = us_pushbutton( tr( "Close" ) );;
   pb_apply  = us_pushbutton( tr( "Save/Apply" ) );;
   pb_apply->setEnabled( false );

   buttL->addWidget( pb_help  );
   buttL->addWidget( pb_prev  );
   buttL->addWidget( pb_next  );
   buttL->addWidget( pb_close );
   buttL->addWidget( pb_apply );

   // Connect signals to slots
   connect( tabWidget, &QTabWidget::currentChanged,
            this,      &US_AnalysisProfileGui::newPanel );
   connect( pb_next,   &QAbstractButton::clicked,
            this,      &US_AnalysisProfileGui::panelUp );
   connect( pb_prev,   &QAbstractButton::clicked,
            this,      &US_AnalysisProfileGui::panelDown );
   connect( pb_close,  &QAbstractButton::clicked,
            this,      &US_AnalysisProfileGui::close_program );
   connect( pb_apply,  &QAbstractButton::clicked,
            this,      &US_AnalysisProfileGui::apply_profile );
   connect( pb_help,   &QAbstractButton::clicked,
            this,      &US_AnalysisProfileGui::help );

   connect( apanPCSA, &US_AnaprofPanPCSA::back_to_pcsa, this, &US_AnalysisProfileGui::back_to_pcsa  );

   main->addWidget( tabWidget );
   main->addLayout( statL );
   main->addLayout( buttL );

   connect( apanGeneral, &US_AnaprofPanGen::set_tabs_buttons_inactive,
            this,        &US_AnalysisProfileGui::disable_tabs_buttons );
   connect( apanGeneral, &US_AnaprofPanGen::set_tabs_buttons_active_readonly,
            this,        &US_AnalysisProfileGui::enable_tabs_buttons_readonly );
   connect( apanGeneral, &US_AnaprofPanGen::set_tabs_buttons_active,
            this,        &US_AnalysisProfileGui::enable_tabs_buttons );

   //int min_width = tabWidget->tabBar()->width();

   //setMinimumSize( QSize( min_width, 450 ) );
   setMinimumSize( 950, 450 );
   adjustSize();

   //apanGeneral->initPanel();
   //apanGeneral->loaded_proto = 0;
   //apanGeneral->update_inv();
DbgLv(1) << "MAIN:  CALL check_user_level()";
   apanGeneral->check_user_level();
DbgLv(1) << "MAIN:  CALL check_runname()";
   apanGeneral->check_runname();

DbgLv(1) << "MAIN:  CALL reset()";
//reset();
   resize( 500, 450 );

   // //test
   // US_AnaProfile profile1;
   // US_AnaProfile profile2;

   // if ( profile1 == profile2 )
   //   qDebug() << "ana profs EQUAL";
   // else
   //   qDebug() << "ana profs NOT EQUAL";
}


void US_AnalysisProfileGui::back_to_pcsa( void )
{
  if ( tabWidget-> currentIndex() != 2 )
    {
      tabWidget-> setCurrentIndex( 2 ) ;
      return;
    }
    
  emit back_to_pcsa_signal();
}

// Reset parameters to their defaults
void US_AnalysisProfileGui::reset( void )
{
DbgLv(1) << "MAIN:  Resetting internal protocol...";
   currProf = US_AnaProfile();
   loadProf = US_AnaProfile();
   initPanels();                      //if commented and nothing else done causes crash

   ap_xml.clear();
   profile_usable        = false;
   have_profile_snapshot = false;
}

// Set auto mode (comes from ComProject or Experiment)
void US_AnalysisProfileGui::auto_mode_passed( void )
{
   automode            = true;
}

// Set auto protocol and aprofile names
void US_AnalysisProfileGui::auto_name_passed( QString& p_protname, QString& p_aproname )
{
   currProf.protoname   = p_protname;
   currProf.aprofname   = p_aproname;

   if ( automode )
   {
      apanGeneral->disable_name_buttons();
//      apanGeneral->pass_names( p_protname, p_aproname );
   }
   apanGeneral->pass_names( p_protname, p_aproname );
DbgLv(1) << "APG: pass_names" << p_protname << p_aproname;
}

// Whether the profile being edited is still the one for this protocol. Renaming a
// protocol gives it a new name and GUID but keeps its ID and analysis profile.
static bool sameEditedProfile( const US_RunProtocol& a, const US_RunProtocol& b )
{
   return a.protoID == b.protoID && a.rpAprof.aprofGUID == b.rpAprof.aprofGUID && a.rpAprof.aprofname == b.rpAprof.aprofname;
}

static bool sameProfileProtocol( const US_RunProtocol& a, const US_RunProtocol& b )
{
   return a.protoGUID == b.protoGUID && a.protoID == b.protoID && a.protoname == b.protoname &&
          a.rpAprof.aprofGUID == b.rpAprof.aprofGUID && a.rpAprof.aprofname == b.rpAprof.aprofname;
}

static bool sameProfileInputs( const US_RunProtocol& a, const US_RunProtocol& b )
{
   if ( !sameProfileProtocol( a, b ) || a.rpSpeed != b.rpSpeed || a.rpSolut != b.rpSolut || a.rpOptic != b.rpOptic ||
        a.rpRange != b.rpRange )
   {
      return false;
   }
   if ( a.rpSpeed.ssteps.isEmpty() )
   {
      return true; // The speed comparison above also checks the step lists have equal length.
   }

   // SpeedStep equality omits the first step's stage delay and scan counts used by the profile.
   const auto& first_a = a.rpSpeed.ssteps.first();
   const auto& first_b = b.rpSpeed.ssteps.first();
   return first_a.delay_stage == first_b.delay_stage && first_a.scancount == first_b.scancount &&
          first_a.scancount_int == first_b.scancount_int;
}

bool US_AnalysisProfileGui::profileUsableFor( const US_RunProtocol& protocol ) const
{
   return profile_usable && profile_abde == abde_mode_aprofile && sameProfileInputs( profile_protocol, protocol );
}

// A successful Save As gives the already reviewed profile a new identity.
void US_AnalysisProfileGui::profileSavedAs( const US_RunProtocol& previous, const US_RunProtocol& saved )
{
   if ( profileUsableFor( previous ) )
   {
      profile_protocol = saved;
      ap_xml           = saved.rpAprof.ap_xml;
   }
}

// Update analysis profile based on inherited protocol
void US_AnalysisProfileGui::inherit_protocol( US_RunProtocol* iProto )
{
   profile_usable                            = false;
   const US_RunProtocol         requested    = *iProto;
   const bool                   same_profile = have_profile_snapshot && sameEditedProfile( profile_protocol, requested );
   // Re-read the saved profile on a protocol switch or when there is no cached XML.
   const bool                   read_saved   = ap_xml.isEmpty() || !same_profile;
   US_Passwd                    pw;
   QScopedPointer<US_DB2>       db;

   US_AnaProfileLoader::Options options;
   options.abde       = abde_mode_aprofile;
   options.read_saved = read_saved;
   options.start      = same_profile || !have_profile_snapshot ? &currProf : nullptr;
   options.progress   = progress_cb;
   options.xml        = same_profile ? ap_xml : QString();
   options.connect    = [&]() -> IUS_DB2*
   {
      db.reset( new US_DB2( pw.getPasswd() ) );
      return db.data();
   };

   const US_AnaProfileLoader::Result result = US_AnaProfileLoader::load( requested, nullptr, options );
   if ( !US_AnaProfileLoadGui::usable( this, result, false ) || !sameProfileInputs( requested, *iProto ) ||
        options.abde != abde_mode_aprofile )
   {
      return;
   }

   iProto->rpAprof.aprofGUID = iProto->protoGUID;
   iProto->rpAprof.aprofname = iProto->protoname;
   if ( read_saved )
   {
      ap_xml = result.xml;
   }
   scanCount     = requested.rpSpeed.ssteps.first().scancount;
   scanCount_int = requested.rpSpeed.ssteps.first().scancount_int;
   currProf      = result.profile;
   apanGeneral->showProfile( result.values );
   profile_protocol      = *iProto;
   profile_abde          = options.abde;
   have_profile_snapshot = true;
   profile_usable        = true;

   // A profile that was not saved has its channels from the General panel
   if ( !result.was_saved )
   {
      apan2DSA->sl_chnsel = childLValue( "general", "channels" );
      apanPCSA->sl_chnsel = apan2DSA->sl_chnsel;
   }
}

// Reset parameters to their defaults
void US_AnalysisProfileGui::close_program( void )
{
   emit us_exp_is_closed();
   close();
}

// Apply Profile
void US_AnalysisProfileGui::apply_profile( void )
{
DbgLv(1) << "MN:SL: APPLY_PROFILE";
}

// Set even spacing in the grid layout for all 12 columns
void US_AnalysisProfileGui::setColumnStretches( QGridLayout* genL )
{
   for ( int ii = 0; ii < 12; ii++ )
      genL->setColumnStretch( ii, 1 );
}

// Panel for run and other general parameters
US_AnaprofPanGen::US_AnaprofPanGen( QWidget* topw )
   : US_WidgetsDialog( topw, Qt::WindowFlags() )
{
   mainw               = (US_AnalysisProfileGui*)topw;
   dbg_level           = US_Settings::us_debug();
   use_db              = ( US_Settings::default_data_location() < 2 );
   panel               = new QVBoxLayout( this );
   panel->setSpacing        ( 2 );
   panel->setContentsMargins( 2, 2, 2, 2 );
   QLabel* lb_panel    = us_banner( tr( "1: Specify OD range and other general parameters" ) );
   panel->addWidget( lb_panel );


   
   // Create layout and GUI components
//   genL            = new QGridLayout();
   genL            = NULL;
   //middle_h = new QHBoxLayout;
   middle_h = new QGridLayout;
   left     = new QVBoxLayout;
   right    = new QVBoxLayout;
   
   pb_aproname     = us_pushbutton( tr( "Analysis Profile Name" ) );
   pb_protname     = us_pushbutton( tr( "Protocol Name" ) );

   // Set up line edits
   le_aproname     = us_lineedit( "(default)", 0, false );
   le_protname     = us_lineedit( "Test-1234", 0, false );
//   int ihgt        = pb_aproname->height();
//   QSpacerItem* spacer1 = new QSpacerItem( 20, ihgt );

//   genL       ->setObjectName( "GeneralLayout" );
   pb_aproname->setObjectName( "Aprof Button" );
   le_aproname->setObjectName( "Aprof LineEdit" );
   le_aproname->setAccessibleName( tr( "Analysis Profile Name" ) );
   pb_protname->setObjectName( "Proto Button" );
   le_protname->setObjectName( "Proto LineEdit" );
   le_protname->setAccessibleName( tr( "Protocol Name" ) );

   //pb_scan_excl->setObjectName( "Scan Exclusion" );

   // Set defaults
   currProf        = &mainw->currProf;
   
   // Build the general layout
   build_general_layout( );
QLayout* play=panel->layout();
DbgLv(1) << "APGe: layout-of-panel object:" << play;
QString plname=play->objectName();
DbgLv(1) << "APGe: layout-of-panel name:" << plname;
QList< QObject* > globjs = genL->children();
for (int jj=0; jj<globjs.count(); jj++)
 DbgLv(1) << "APGe: jj" << jj << "object" << globjs[jj]->objectName();

 //check_runname();

   // Do the initialization we do at panel entry
DbgLv(1) << "APGe: CALL initPanel()";
   initPanel();
DbgLv(1) << "APGe:  RTN initPanel()";
}

void US_AnaprofPanGen::build_general_layout()
{
   bool have_genl  = true;      // Flag if a general layout exists
   int nchn        = sl_chnsel.count();
DbgLv(1) << "APGe: bgL: nchn" << nchn << "sl_chnsel" << sl_chnsel;



   int kchnl       = nchn;
   int kchnh       = nchn;
   if ( nchn > 0  &&  genL != NULL )
   {
      kchnl           = le_lcrats.count();
      kchnl           = kchnl;
      kchnl           = qMin( kchnl, le_lctols.count() );
      kchnh           = qMax( kchnh, le_lctols.count() );
      kchnl           = qMin( kchnl, le_ldvols.count() );
      kchnh           = qMax( kchnh, le_ldvols.count() );
      kchnl           = qMin( kchnl, le_lvtols.count() );
      kchnh           = qMax( kchnh, le_lvtols.count() );
      kchnl           = qMin( kchnl, le_daends.count() );
      kchnh           = qMax( kchnh, le_daends.count() );

      kchnl           = qMin( kchnl, ck_runs.count() );
      kchnh           = qMax( kchnh, ck_runs.count() );

   }
   else if ( nchn == 0 )
   {
      kchnh           = 1;
   }

   //ALEXEY:  BUG !!! Always rebuild !!!  
 //    if (  nchn == kchnl  &&  nchn == kchnh )
 //    {  // Channel elements all have the same count
 // DbgLv(1) << "APGe: bgL: REBUILD skipped";
 //       return;
 //    }

   
   if ( genL != NULL )
   {
/*
QObject* pwidg=le_aproname->parent();
QList<QObject*> allObjects=pwidg->children();
for ( int ii=0; ii<allObjects.count(); ii++ )
{ QObject* child  = allObjects[ ii ];
  QString objname = child->objectName();
DbgLv(1) << "APGe: inP:   ox" << ii << "oName" << objname;
}
 */
      have_genl       = false;
      QObject* pwidg  = le_aproname->parent();
      QList< QObject* > allObjects = pwidg->children();
      for ( int ii = 0; ii < allObjects.count(); ii++ )
      {
         QObject* child  = allObjects[ ii ];
         QString objname = child->objectName();
DbgLv(1) << "APGe: bgL:   ox" << ii << "oName" << objname;
         if ( objname.isEmpty() )
            continue;

         if ( objname.contains( "GeneralLayout" ) )
         {  // Child is the general layout
            have_genl       = true;
DbgLv(1) << "APGe: bgL:    HAVE_GENL=true";
         }

         else if ( have_genl )
         {  // Child is a widget after layout was given
            if ( child->isWidgetType() )
            {
DbgLv(1) << "APGe: bgL:    CHILD DELETE (Widget)";
               genL->removeWidget( (QWidget*)child );
DbgLv(1) << "APGe: bgL:    CHILD DELETED (Widget)";
            }
            else
            {
DbgLv(1) << "APGe: bgL:    CHILD DELETE (Item)";
               genL->removeItem  ( (QLayoutItem*)child );
DbgLv(1) << "APGe: bgL:    CHILD DELETED (Item)";
            }
         }
         else
         {
DbgLv(1) << "APGe: bgL:    CHILD *NOT* DELETED  have_genl" << have_genl;
         }
      }

      scrollArea->takeWidget();
DbgLv(1) << "APGe: bgL:    scrollArea widget *REMOVED*";
      QList< QScrollArea* > ssaa = panel->findChildren< QScrollArea* >();
      if ( ssaa.count() == 1 )
      {
         QWidget* cwidg   = (QWidget*)ssaa[ 0 ];
         panel->removeWidget( cwidg );
DbgLv(1) << "APGe: bgL:    scrollArea child *REMOVED*";
      }
else
DbgLv(1) << "APGe: bgL:    scrollArea children count ZERO";


      delete genL;
      delete scrollArea;
      delete pb_applya;

      //delete containerWidget;
//   scrollArea      = new QScrollArea( this );
//   containerWidget = new QWidget;
//   genL->setContentsMargins ( 2, 2, 2, 2 );
//   containerWidget->setLayout( genL );
//   scrollArea->setWidgetResizable( true );
//   scrollArea->setWidget( containerWidget );
//   panel->addWidget( scrollArea );
   }

   genL            = new QGridLayout();
   genL->setObjectName( "GeneralLayout" );
   le_channs.clear();
   le_lcrats.clear();
   le_lctols.clear();
   le_ldvols.clear();
   le_lvtols.clear();
   le_daends.clear();

   //ABDE
   le_dens0s.clear();
   le_vbars .clear();
   le_MWs   .clear();
   //sb_ref_chs. clear();
   le_ref_chs. clear();
   sb_use_ref_chs. clear();

   ck_runs       .clear();
   ck_report_runs.clear();
   pb_reports    .clear();
   sb_repl_groups.clear();
   //internal_reports.clear();

   // Start building main layout
   int row         = 0;

   // genL->addWidget( pb_aproname,     row,    0, 1, 5 );
   // genL->addWidget( le_aproname,     row++,  5, 1, 6 );
   // genL->addWidget( pb_protname,     row,    0, 1, 5 );
   // genL->addWidget( le_protname,     row++,  5, 1, 6 );

   //Button to call geneal profile mask settings (section 1 of the report PDF)
   QPushButton* pb_gen_report_sttings    = us_pushbutton( tr( "General Report Settings" ) );
   
   //Scan exclusion at the beginnig && end of the channel's scan set:
   QPushButton* pb_scan_excl    = us_pushbutton( tr( "Excluded Scans Ranges" ) );

   genL->addWidget( pb_aproname,     row,    0, 1, 3 );
   genL->addWidget( le_aproname,     row,    3, 1, 6 );
   genL->addWidget( pb_gen_report_sttings,   row++,  9, 1, 3 );
   
   genL->addWidget( pb_protname,     row,    0, 1, 3 );
   genL->addWidget( le_protname,     row,    3, 1, 6 );

   if ( !mainw->abde_mode_aprofile )
     genL->addWidget( pb_scan_excl,    row++,  9, 1, 3 );
   else
   {
	   pb_scan_excl -> setVisible( false ); row++;
   }

   connect( pb_aproname, &QAbstractButton::clicked,
            this,        &US_AnaprofPanGen::apro_button_clicked );
   connect( pb_protname, &QAbstractButton::clicked,
            this,        &US_AnaprofPanGen::prot_button_clicked );
   connect( le_aproname, &QLineEdit::editingFinished,
            this,        &US_AnaprofPanGen::apro_text_changed );
   connect( le_protname, &QLineEdit::editingFinished,
            this,        &US_AnaprofPanGen::prot_text_changed );
   connect( pb_scan_excl, &QAbstractButton::clicked,
	    this,        &US_AnaprofPanGen::set_scan_ranges );
   connect( pb_gen_report_sttings, &QAbstractButton::clicked,
	    this,        &US_AnaprofPanGen::set_gen_report_settings );  
   
   // Build channel lists and rows
DbgLv(1) << "Ge:SL: nchn" << nchn << "sl_chnsel" << sl_chnsel;
   QLabel* lb_chann  = us_label( tr( "CellChannel:\n"
                                     "Optics: Solution" ) );
   lb_chann->setAlignment ( Qt::AlignVCenter | Qt::AlignLeft );
   lb_lcrat  = us_label( tr( "Loading\nRatio" ) );
   lb_lctol  = us_label( tr( "+/- %\nToler." ) );
   QLabel* lb_ldvol  = us_label( tr( "Loading\nVol. (" )
                                 + QString( QChar( 181 ) ) + "l)" );
   QLabel* lb_lvtol  = us_label( tr( "+/- %\nToler." ) );
   lb_daend  = us_label( tr( "Data End\n(cm)" ) );
   QLabel* lb_channelana  = us_label( tr( "Run" ) );
   QLabel* lb_runreport  = us_label( tr( "Run\nReport" ) );
   
   QLabel* lb_report  = us_label( tr( "Report" ) );

   QLabel* lb_repl_group  = us_label( tr( "Replicate\nGroup" ) );

   //Add new widgets for ABDE case:
   lbl_dens_0 = us_label( tr( "Loading \nDensity (g/ml):" ) );
   lbl_vbar = us_label( tr( "Gradient Mat. \n vbar (ml/g):" ) );
   lbl_MW = us_label( tr( "Gradient Mat. \n MW (g/mol):" ) );
   lbl_refc = us_label( tr( "Reference?" ) );
   lbl_use_refc = us_label( tr( "Use\nReference#:" ) );
   
   //END Add new widgets for ABDE case:
   
   
   lb_mwvprefs    = us_label( tr( "MWL\nPrefs." ) );
   pb_applya = us_pushbutton( tr( "Apply to All" ) );
   lb_chann ->setObjectName( "Chann Label" );
   lb_lcrat ->setObjectName( "LcRat Label" );
   lb_lctol ->setObjectName( "LcTol Label" );
   lb_ldvol ->setObjectName( "LdVol Label" );
   lb_lvtol ->setObjectName( "LvTol Label" );
   lb_daend ->setObjectName( "DaEnd Label" );
   pb_applya->setObjectName( "ApplyAll Button" );

   int lbhgt       = pb_aproname->height() * 2;
   lb_chann->setMaximumHeight( lbhgt );
   lb_lcrat->setMaximumHeight( lbhgt );
   lb_lctol->setMaximumHeight( lbhgt );
   lb_ldvol->setMaximumHeight( lbhgt );
   lb_lvtol->setMaximumHeight( lbhgt );
   lb_daend->setMaximumHeight( lbhgt );

   //ABDE
   lbl_dens_0->setMaximumHeight( lbhgt );
   lbl_vbar  ->setMaximumHeight( lbhgt );
   lbl_MW    ->setMaximumHeight( lbhgt );
   lbl_refc  ->setMaximumHeight( lbhgt );
   lbl_use_refc  ->setMaximumHeight( lbhgt );

   // genL->addWidget( lb_chann, row,    0, 2, 5 );
   // genL->addWidget( lb_lcrat, row,    5, 2, 1 );
   // genL->addWidget( lb_lctol, row,    6, 2, 1 );
   // genL->addWidget( lb_ldvol, row,    7, 2, 1 );
   // genL->addWidget( lb_lvtol, row,    8, 2, 1 );
   // genL->addWidget( lb_daend, row,    9, 2, 1 );
   // genL->addWidget( lb_channelana, row,  10, 2, 1 );
   // genL->addWidget( lb_report, row,   11, 2, 1 );
   // genL->addWidget( lb_mwvprefs,   row++,12, 2, 1 ); row++;

   genL->addWidget( lb_chann, row,    0, 2, 3 );
   if ( !mainw->abde_mode_aprofile )
     {
       genL->addWidget( lb_lcrat, row,    3, 2, 1 );
       genL->addWidget( lb_lctol, row,    4, 2, 1 );
       genL->addWidget( lb_ldvol, row,    5, 2, 1 );
       genL->addWidget( lb_lvtol, row,    6, 2, 1 );
       genL->addWidget( lb_daend, row,    7, 2, 1 );

       lbl_dens_0 -> setVisible( false );
       lbl_vbar   -> setVisible( false );
       lbl_MW     -> setVisible( false );
     }
   else
     {
       genL->addWidget( lbl_dens_0, row,    3, 2, 1 );
       genL->addWidget( lbl_vbar,   row,    4, 2, 1 );
       genL->addWidget( lbl_MW,     row,    5, 2, 1 );
       genL->addWidget( lb_ldvol,   row,    6, 2, 1 );
       genL->addWidget( lb_lvtol,   row,    7, 2, 1 );

       lb_lcrat -> setVisible( false );
       lb_lctol -> setVisible( false );
       lb_daend -> setVisible( false );
     }
   
   genL->addWidget( lb_channelana, row,  8, 2, 1 );
   genL->addWidget( lb_runreport, row,  9, 2, 1 );
   genL->addWidget( lb_report, row,  10, 2, 1 );
   genL->addWidget( lb_repl_group, row,  11, 2, 1 );

   if ( !mainw->abde_mode_aprofile )
     {
       genL->addWidget( lb_mwvprefs,   row++,12, 2, 1 ); row++;
       lbl_refc     -> setVisible( false );
       lbl_use_refc -> setVisible( false );
     }
   else
     {
       genL->addWidget( lbl_refc,      row,    12, 1, 1);//, Qt::AlignHCenter );
       genL->addWidget( lbl_use_refc,  row,    13, 1, 1);//, Qt::AlignHCenter );
       
       lb_mwvprefs -> setVisible( false );
       row++; row++;
     }
   
   // genL->setRowStretch( 0, 0 );
   // genL->setRowStretch( 1, 0 );

   row_global = row;
   QCheckBox*     ck_analysisrun;
   QCheckBox*     ck_reportrun;
   QPushButton*   pb_reportprefs;
   QCheckBox*     ck_mwvprefs;
   QSpinBox*      sb_repl_group;
   //QSpinBox*      sb_ref_ch;
   //QLineEdit*     le_ref_ch;
   QSpinBox*      sb_use_ref_ch;

   // Clear the right layout from QGroupboxes
   qDebug() << "Right.count(), gr_mwvbox.size() BEFORE deletion -- " << right->count() << gr_mwvbox.size();
   if ( right->layout() != NULL )
     {
       QLayoutItem* item;
       while ( ( item = right->layout()->takeAt( 0 ) ) != NULL )
	 {
	   delete item->widget();
	   delete item;
	 }
       //delete m_view->layout();
     }
   ck_mwv   .clear();
   gr_mwvbox.clear();
   //currProf->wvl_edit.clear();

   qDebug() << "Right.count(), gr_mwvbox.size() AFTER deletion -- " << right->count() << gr_mwvbox.size();
   //END clearing right

   
   QDoubleValidator *validator = new QDoubleValidator(0.0, 10000.0, 4, this);
   validator->setNotation(QDoubleValidator::StandardNotation);
   for ( int ii = 0; ii < nchn; ii++ )
   {
      QString schan( sl_chnsel[ ii ] );
DbgLv(1) << "Ge:SL:  ii" << ii << "schan" << schan;
 
      QLineEdit* le_chann = us_lineedit( schan, 0, true  );
      QLineEdit* le_lcrat = us_lineedit( "1.0", 0, false );
      QLineEdit* le_lctol = us_lineedit( "5",   0, false );
      QLineEdit* le_ldvol = us_lineedit( "460", 0, false );
      QLineEdit* le_lvtol = us_lineedit( "10",  0, false );
      QLineEdit* le_daend = us_lineedit( "7.0", 0, false );
      
      QString stchan      = QString::number( ii ) + ": ";
      le_chann->setObjectName( stchan + "channel" );
      le_chann->setAccessibleName( tr( "Channel (Row %1)" ).arg( ii + 1 ) );
      le_lcrat->setObjectName( stchan + "loadconc_ratio" );
      le_lcrat->setAccessibleName( tr( "Load Concentration Ratio (Row %1)" ).arg( ii + 1 ) );
      le_lctol->setObjectName( stchan + "loadconc_tolerance" );
      le_lctol->setAccessibleName( tr( "Load Concentration Tolerance (Row %1)" ).arg( ii + 1 ) );
      le_ldvol->setObjectName( stchan + "load_volume" );
      le_ldvol->setAccessibleName( tr( "Load Volume (Row %1)" ).arg( ii + 1 ) );
      le_lvtol->setObjectName( stchan + "loadvol_tolerance" );
      le_lvtol->setAccessibleName( tr( "Load Volume Tolerance (Row %1)" ).arg( ii + 1 ) );
      le_daend->setObjectName( stchan + "dataend" );
      le_daend->setAccessibleName( tr( "Data End (Row %1)" ).arg( ii + 1 ) );

      //set Validators for fields
      le_lcrat ->setValidator(validator);
      le_lctol ->setValidator(validator);
      le_ldvol ->setValidator(validator);
      le_lvtol ->setValidator(validator);
      le_daend ->setValidator(validator);

      le_channs << le_chann;
      le_lcrats << le_lcrat;
      le_lctols << le_lctol;
      le_ldvols << le_ldvol;
      le_lvtols << le_lvtol;
      le_daends << le_daend;

      //Add new widgets for ABDE case:
      QLineEdit* le_dens_0 = us_lineedit( "1.42",   0, false );
      QLineEdit* le_vbar   = us_lineedit( "0.2661", 0, false );
      QLineEdit* le_MW     = us_lineedit( "168.36", 0, false );
      
      //set Validators for fields
      le_dens_0 ->setValidator(validator);
      le_vbar   ->setValidator(validator);
      le_MW     ->setValidator(validator);
      
      // sb_ref_ch  = us_spinbox();
      // sb_ref_ch ->setObjectName( stchan + "RefChan --chann_name--" + schan );
      // sb_ref_ch ->setMinimum( 0 );
      // sb_ref_ch ->setMaximum( int(nchn/2.0) );
      // sb_ref_ch-> setEnabled( false );

      QLineEdit *le_ref_ch  =  us_lineedit( "", 0, true  );
      le_ref_ch ->setObjectName( stchan + "RefChan --chann_name--" + schan );
      le_ref_ch->setAccessibleName( tr( "Reference Channel" ) );

      sb_use_ref_ch  = us_spinbox();
      sb_use_ref_ch ->setObjectName( stchan + "RefUseChan --chann_name--" + schan );
      sb_use_ref_ch->setAccessibleName( tr( "Use Reference Channel" ) );
      sb_use_ref_ch->setMinimum( 0 );
      sb_use_ref_ch -> setEnabled( false );

      le_dens0s  << le_dens_0;
      le_vbars   << le_vbar;
      le_MWs     << le_MW;
      //sb_ref_chs << sb_ref_ch;
      le_ref_chs << le_ref_ch;
      sb_use_ref_chs << sb_use_ref_ch;
      //END Add new widgets for ABDE case:
      
      genL->addWidget( le_chann,  row,    0, 1, 3 );
      if ( !mainw->abde_mode_aprofile )
	{
	  genL->addWidget( le_lcrat,  row,    3, 1, 1 );
	  genL->addWidget( le_lctol,  row,    4, 1, 1 );
	  genL->addWidget( le_ldvol,  row,    5, 1, 1 );
	  genL->addWidget( le_lvtol,  row,    6, 1, 1 );
	  genL->addWidget( le_daend,  row,    7, 1, 1 );

	  le_dens_0 -> setVisible( false );
	  le_vbar   -> setVisible( false );
	  le_MW     -> setVisible( false );
	}
      else
	{
	  genL->addWidget( le_dens_0, row,    3, 1, 1 );
	  genL->addWidget( le_vbar,   row,    4, 1, 1 );
	  genL->addWidget( le_MW,     row,    5, 1, 1 );
	  genL->addWidget( le_ldvol,  row,    6, 1, 1 );
	  genL->addWidget( le_lvtol,  row,    7, 1, 1 );

	  le_lcrat -> setVisible( false );
	  le_lctol -> setVisible( false );
	  le_daend -> setVisible( false );
	}
      
      QFont font   = le_chann->property("font").value<QFont>();
      QFontMetrics fm(font);
      int pixelsWide = fm.horizontalAdvance( le_chann->text() );
      //int pixelsHigh = fm.height();
      //pb_aproname->setMinimumWidth( pixelsWide );
      le_chann->setMinimumWidth( pixelsWide*1.1 );
      le_chann->adjustSize();
      
      //ALEXEY: add checkbox to define analysis
      //ck_analysisrun = new QCheckBox( tr("Run"), this );
      ck_analysisrun = new QCheckBox( tr(""), this );
      ck_analysisrun ->setAutoFillBackground( true );
      ck_analysisrun ->setChecked( true );
      QString strow  = QString::number( ii );
      ck_analysisrun ->setObjectName( strow + ": Run" );
      ck_analysisrun->setAccessibleName( tr( "Run Analysis (Channel %1)" ).arg( schan ) );
      genL->addWidget( ck_analysisrun,  row,  8, 1, 1, Qt::AlignHCenter );
      connect( ck_analysisrun, &QAbstractButton::toggled,
               this,           &US_AnaprofPanGen::runChecked );

      ck_runs << ck_analysisrun;
      //END of run checkbox seciton

      //Run Report checkboxes
      ck_reportrun = new QCheckBox( tr(""), this );
      ck_reportrun ->setAutoFillBackground( true );
      ck_reportrun ->setChecked( true );
      ck_reportrun ->setObjectName( strow + ": RunReport" );
      ck_reportrun->setAccessibleName( tr( "Run Report (Channel %1)" ).arg( schan ) );
      genL->addWidget( ck_reportrun,  row,  9, 1, 1, Qt::AlignHCenter );
      connect( ck_reportrun, &QAbstractButton::toggled,
               this,         &US_AnaprofPanGen::reportRunChecked );

      ck_report_runs << ck_reportrun;
      //END of runReport cks
      

      //Report
      pb_reportprefs = us_pushbutton( tr( "Report" ) );
      pb_reportprefs ->setObjectName( strow + ": Report --chann_name--" + schan );
      genL->addWidget( pb_reportprefs,  row,  10, 1, 1, Qt::AlignHCenter );
      connect( pb_reportprefs, &QAbstractButton::clicked,
	       this,        &US_AnaprofPanGen::setReport );


      pb_reports << pb_reportprefs;
      //End of Report

      //Replicate Groups
      sb_repl_group  = us_spinbox();
      sb_repl_group->setObjectName( strow + ": Replicate --chann_name--" + schan );
      sb_repl_group->setAccessibleName( tr( "Replicate Group (Channel %1)" ).arg( schan ) );
      sb_repl_group->setMaximum( values.group_max );
      genL->addWidget( sb_repl_group,  row,  11, 1, 1, Qt::AlignHCenter );
      // connect( sb_repl_group, SIGNAL( clicked     ( ) ),
      //          this,        SLOT  ( setReplicate( ) ) );

      sb_repl_groups << sb_repl_group;
      
      //End Repl.groups
      
      //MWL prefs
      ck_mwvprefs = new QCheckBox( tr(""), this );
      ck_mwvprefs ->setAutoFillBackground( true );
      ck_mwvprefs ->setChecked( false );
      ck_mwvprefs ->setObjectName( strow + ": MWV" );
      ck_mwvprefs->setAccessibleName( tr( "Multiwavelength Preferences (Channel %1)" ).arg( schan ) );

      connect( ck_mwvprefs, &QAbstractButton::toggled,
               this,        &US_AnaprofPanGen::mwvChecked );

      ck_mwv << ck_mwvprefs;
      
      if ( !mainw->abde_mode_aprofile )
	{
	  genL->addWidget( ck_mwvprefs,  row,  12, 1, 1, Qt::AlignHCenter );

	  //sb_ref_ch     -> setVisible( false );
	  le_ref_ch     -> setVisible( false );
	  sb_use_ref_ch -> setVisible( false );
	}
      else
	{
	  //genL->addWidget( sb_ref_ch,      row,  12, 1, 1, Qt::AlignHCenter );
	  genL->addWidget( le_ref_ch,      row,  12, 1, 1);//, Qt::AlignHCenter );
	  genL->addWidget( sb_use_ref_ch,  row,  13, 1, 1, Qt::AlignHCenter );
	  
	  ck_mwvprefs -> setVisible( false );
	  ck_mwvprefs -> setChecked( false );
	}
      //END of MWL prefs
      
      if ( ii == 0 )
      {
	int appall_pos = ( mainw->abde_mode_aprofile ) ? 14 : 13;
	genL->addWidget( pb_applya, row++, appall_pos, 1, 2 );
	//genL->addWidget( pb_applya, row++, 13, 1, 2 );
	connect( pb_applya, &QAbstractButton::clicked,
		 this,      &US_AnaprofPanGen::applied_to_all );
      }
      else
      {
         row++;
      }

      //MWV dialog
      // //QGroupBox for Fit meniscus/bottom options
      QString ch_name_c = schan;
 
      //QList< double > wvlss = { 280, 340, 500 };
      QList< double > curr_wvls = currProf -> ch_wvls[ schan ];

      qDebug() << "In build_gen: curr_wvls.size() for schan -- " << curr_wvls.size() << " for " << schan;

      QString ch_name = ch_name_c.split(":")[0] + " : " + ch_name_c.split(":")[1];

      qDebug() << "In build_gen: ch_name -- " << ch_name;
      
      QGroupBox * wvl_box = createGroup( ch_name,  curr_wvls );
      scrollArea_r      = new QScrollArea( this );
      scrollArea_r       ->setMaximumWidth( (pixelsWide_w + pixelsWide_w +  pixelsWide_r )*3 );
      scrollArea_r       ->setWidgetResizable( true );
      //scrollArea_r     ->setObjectName( strow  + ",wvl_box," + ch_name );
      scrollArea_r     ->setObjectName( strow  + ": wvl_box");
      scrollArea_r     ->setWidget( wvl_box );
      
      gr_mwvbox << scrollArea_r;
      right->addWidget( scrollArea_r  );
      
      qDebug() << "Right.count(), gr_mwvbox.size() AFTER insert -- " << right->count() << gr_mwvbox.size(); ;
      // //END MWV dialog
      
      
      connect( le_lcrat,    &QLineEdit::editingFinished,
               this,        &US_AnaprofPanGen::lcrat_text_changed );
      connect( le_lctol,    &QLineEdit::editingFinished,
               this,        &US_AnaprofPanGen::lctol_text_changed );
      connect( le_ldvol,    &QLineEdit::editingFinished,
               this,        &US_AnaprofPanGen::ldvol_text_changed );
      connect( le_lvtol,    &QLineEdit::editingFinished,
               this,        &US_AnaprofPanGen::lvtol_text_changed );
      connect( le_daend,    &QLineEdit::editingFinished,
               this,        &US_AnaprofPanGen::daend_text_changed );
   }
DbgLv(1) << "Ge:SL: nchn" << nchn << "lcrat size" << le_lcrats.count();


   //Add button to set global combuned plot parameters
   QPushButton* pb_combplot_global    = us_pushbutton( tr( "Global Parameters for \nCombined Plots" ) );
   genL->addWidget( pb_combplot_global,    row++,  9, 2, 3 );
   connect( pb_combplot_global, &QAbstractButton::clicked,
	    this,         &US_AnaprofPanGen::set_combplot_parms );

   int ihgt        = pb_aproname->height();
   QSpacerItem* spacer1 = new QSpacerItem( 20, ihgt );
   genL->setRowStretch( row, 1 );
   genL->addItem( spacer1,  row++,  0, 1, 1 );
   mainw->setColumnStretches( genL );
   

//   QScrollArea *scrollArea  = new QScrollArea( this );
//   QWidget* containerWidget = new QWidget;
   scrollArea      = new QScrollArea( this );
   containerWidget = new QWidget;
   panel          ->setObjectName( "GeneralPanel" );
   scrollArea     ->setObjectName( "scrollArea" );
   containerWidget->setObjectName( "containerWidget" );
   genL           ->setSpacing         ( 2 );
   genL           ->setContentsMargins ( 2, 2, 2, 2 );
   containerWidget->setLayout( genL );

   scrollArea     ->setVerticalScrollBarPolicy( Qt::ScrollBarAsNeeded );
   scrollArea     ->setWidgetResizable( true );
   scrollArea     ->setWidget( containerWidget );
   //panel          ->addWidget( scrollArea );


   left  -> addWidget( scrollArea, Qt::AlignTop  );

   QWidget *controlsRestrictorWidget_right = new QWidget();
   controlsRestrictorWidget_right->setLayout( right );
   controlsRestrictorWidget_right->setMinimumHeight(500);

   QWidget *controlsRestrictorWidget_left = new QWidget();
   controlsRestrictorWidget_left->setLayout( left );
   controlsRestrictorWidget_left->setMinimumHeight(500);
 
   middle_h->addWidget( controlsRestrictorWidget_left, 0, 0 );
   middle_h->addWidget( controlsRestrictorWidget_right, 0, 7, -1, 2, Qt::AlignRight);
   
   //middle_h->setRowStretch( 0, 1);
   //Hide all gr_mwvbox instances:
   for ( int i=0; i < gr_mwvbox.size(); ++i )
     gr_mwvbox[ i ]->setVisible( false );

   panel->addLayout( middle_h );

   if ( mainw->abde_mode_aprofile )
     {
       controlsRestrictorWidget_right->hide();
       middle_h->removeWidget(controlsRestrictorWidget_left);
       middle_h->addWidget(controlsRestrictorWidget_left, 0, 0, 1, 9);
     }
   else
     {
       middle_h->removeWidget(controlsRestrictorWidget_left);
       middle_h->addWidget(controlsRestrictorWidget_left, 0, 0); // Reset to default 1x1 cell
       controlsRestrictorWidget_right->show();
     }
   
   panel->addStretch();
   
   adjustSize();
}

//Togle MWLPrefs checkbox
void US_AnaprofPanGen::mwvChecked( bool checked )
{
   QObject* sobj       = sender();      // Sender object
   QString oname       = sobj->objectName();
   int irow            = oname.section( ":", 0, 0 ).toInt();

   QString channel_name = sl_chnsel[ irow ];

   qDebug() << "oname, Channel name to MWL edit: Checked: " << oname << channel_name << " : " << checked;

   QString mwvbox_oname = QString::number( irow ) + ": wvl_box";
   qDebug() << "mwvbox_oname -- " << mwvbox_oname;

   //if checked, show groupbox dialog with all wavelengths
   if ( checked )
     {
        for ( int i=0; i < gr_mwvbox.size(); ++i )
	 {
	   if ( gr_mwvbox[ i ]->objectName() == mwvbox_oname )
	     {
	       //right->addWidget( gr_mwvbox[ i ]  );
	       gr_mwvbox[ i ]->setVisible( true );
	       break;
	     }
	 }
       //make all checkboxes unselectable ?
     }
   else
     {
       
       for ( int i=0; i < gr_mwvbox.size(); ++i )
	 {
	   if ( gr_mwvbox[ i ]->objectName() == mwvbox_oname )
	     {
	       //right->removeWidget( gr_mwvbox[ i ]  );
	       gr_mwvbox[ i ]->setVisible( false );
	       break;
	     }
	 }
     }
}


//create groupBox
QGroupBox * US_AnaprofPanGen::createGroup( QString & triple_name, QList< double > & wvls )
{
  QGroupBox *groupBox = new QGroupBox ( triple_name );
  groupBox -> setObjectName( triple_name );

  QPalette p = groupBox->palette();
  p.setColor(QPalette::Dark, Qt::white);
  groupBox->setPalette(p);

  groupBox-> setStyleSheet( "QGroupBox { font: bold;  background-color: qlineargradient(x1: 0, y1: 0, x2: 0, y2: 1, stop: 0 #E0E0E0, stop: 1 #FFFFFF); border: 2px solid gray; border-radius: 10px; margin-top: 10px; margin-bottom: 10px; padding-top: 5px; } QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 10px; margin: 0 5px; background-color: black; color: white; padding: 0 3px;}  QGroupBox::indicator { width: 13px; height: 13px; border: 1px solid grey; background-color: rgba(204, 204, 204, 255);} QGroupBox::indicator:hover {background-color: rgba(235, 235, 235, 255);} QLabel {background-color: rgb(105,105,105);}");
    
  groupBox->setFlat(true);

  //GUI
  QGridLayout* genL   = new QGridLayout();
  genL->setSpacing        ( 1 );
  //genL->setContentsMargins( 20, 10, 20, 15 );
  
  int row = 0;

  QLabel*     lb_wvl     = us_label( tr( "Wvl" ) );
  QFont font_w   = lb_wvl->property("font").value<QFont>();
  QFontMetrics fm_w(font_w);
  pixelsWide_w = fm_w.horizontalAdvance( lb_wvl->text() );
  
  QLabel*     lb_edit    = us_label( tr( "FitMen" ) );
  QFont font_e   = lb_edit->property("font").value<QFont>();
  QFontMetrics fm_e(font_e);
  pixelsWide_e = fm_e.horizontalAdvance( lb_edit->text() );
  // lb_edit->setMaximumWidth( pixelsWide_e*1.1 );
  // lb_edit->adjustSize();

  QLabel*     lb_run     = us_label( tr( "Run" ) );
  QFont font_r   = lb_run->property("font").value<QFont>();
  QFontMetrics fm_r(font_r);
  pixelsWide_r = fm_r.horizontalAdvance( lb_run->text() );
  // lb_run->setMaximumWidth( pixelsWide_r*1.1 );
  // lb_run->adjustSize();

  
  genL->addWidget( lb_wvl,    row,    0, 1, 1 );
  genL->addWidget( lb_edit,   row,    1, 1, 1 );
  genL->addWidget( lb_run,    row++,  2, 1, 1 );

  

  QLineEdit    * le_wvl;
  QRadioButton * rb_edit;
  QCheckBox    * ck_run;

      
  for ( int ii = 0; ii < wvls.size(); ii++ )
    {
      QString strow  = QString::number( ii );
      
      //wvl
      le_wvl = new QLineEdit;
      le_wvl ->setPlaceholderText( QString::number (wvls[ii]) );
      le_wvl ->setReadOnly(true);
      QFont font   = le_wvl->property("font").value<QFont>();
      QFontMetrics fm(font);
      int pixelsWide = fm.horizontalAdvance( le_wvl->placeholderText() );
      le_wvl->setMaximumWidth( pixelsWide*3 );
      le_wvl->adjustSize();
      
      genL->addWidget( le_wvl,  row,   0, 1, 1 );

      //edit meniscus
      rb_edit =  new QRadioButton(tr(""));
      rb_edit -> setObjectName( strow + ":triple_edit:" + QString::number (wvls[ii]) );
      genL->addWidget( rb_edit,  row,   1, 1, 1, Qt::AlignHCenter );
      
      // Extend the argument-less standard signal with the triple information for the slot
      QString arg_passed = triple_name + "," + strow;
  	  connect( rb_edit, &QRadioButton::clicked, [this, arg_passed] { rbEditClicked( arg_passed ); } );
            
      //Run checkbox
      ck_run = new QCheckBox( tr(""), this );
      ck_run ->setAutoFillBackground( true );
      ck_run ->setChecked( true );
      ck_run ->setObjectName( strow + ":triple_run:" + QString::number (wvls[ii]) );
      genL->addWidget( ck_run, row++, 2, 1, 1, Qt::AlignHCenter );
    }

  //Disable radiobtn && checkbox if Interf.
  if ( triple_name.split(":")[1].contains("Interf") &&  wvls.size() )
    {
      ck_run ->setEnabled( false );
      rb_edit->setEnabled( false );
    }

  //Disable radiobtn && checkbox if only 1 wvl in a channel (not MWL).
  if ( wvls.size() == 1 )
    {
      ck_run ->setEnabled( false );
      rb_edit->setEnabled( false );
    } 

  int ihgt_r        = pb_aproname->height();
  QSpacerItem* spacer2 = new QSpacerItem( 20, ihgt_r );
  genL ->setRowStretch( row, 1 );
  genL ->addItem( spacer2,  row++,  0, 1, 1 );

  groupBox->setLayout(genL);
   
  return groupBox;
}

//toggle radioBtns in groupBox layouts: bind radiobutton to checkbox
void US_AnaprofPanGen::rbEditClicked ( QString arg_passed )
{
   // QObject* sobj       = sender();      // Sender object
   // QString oname       = sobj->objectName();
   // QString irow        = oname.split(":")[0];

   // // casting to the known class sender connected with (QRadioButton)
   // QRadioButton* rb_edit = qobject_cast<QRadioButton*>(sender());

   // qDebug() << "Radiobtn CLICKED: oname, irow -- " << oname << irow;

   QString triple_name = arg_passed.split(",")[0];
   QString irow        = arg_passed.split(",")[1];
  
   //get QGroupBox associated with the clicked RadioButton
   QScrollArea *sa = NULL;
   for ( int i=0; i < gr_mwvbox.size(); ++i )
     {
       QGroupBox *gb = gr_mwvbox[ i ]->findChild<QGroupBox *>( );
       QString gbox_objectName =  gb->objectName();

       qDebug() << "gbox_objectName -- " << gbox_objectName;

       if ( gbox_objectName == triple_name )
	 {
	   sa = gr_mwvbox[ i ];
	   break;
	 }
     }

   qDebug() << "QGroubbox identified:  ObjectName -- " << sa->objectName();
   
   // Now get the checkbox located on the same row as radiobtn
   if ( sa != NULL )
     {
       //identify QRadioButton:
       QRadioButton* rb_selected = NULL;
       foreach (QRadioButton *rb, sa->findChildren<QRadioButton*>())
	 {
	   QString rb_row = (rb->objectName()).split(":")[0];
	   if ( rb_row == irow )
	     {
	       rb_selected = rb;
	       break;
	     }
	 }

       if ( rb_selected == NULL )
	 qDebug() << "No RadioButton selected ...";
       
       foreach (QCheckBox *ckbox, sa->findChildren<QCheckBox*>())
	 {
	   QString ck_row = (ckbox->objectName()).split(":")[0];
	   QString wvl    = (ckbox->objectName()).split(":")[2];
	   	     
	   if ( ck_row == irow )
	     {
	       if ( rb_selected -> isChecked() )
		 {
		   ckbox->setChecked( true );
		   ckbox->setEnabled( false );


		   // //ALEXEY_NEW_REPORT: this setting wvl will not be needed...
		   // //Update report.wavelength with the selected wvl for current channel:
		   // QMap<QString, US_ReportGMP>::iterator ri;
		   // QString chann_desc_short = triple_name;
		   // chann_desc_short.simplified();
		   // chann_desc_short.replace( " ", "" );
		   // for ( ri = internal_reports.begin(); ri != internal_reports.end(); ++ri )
		   //   {
		   //     qDebug() << "Key [chandesc] of internal_reports QMap VS triple_name:  " << ri.key() << " VS " << chann_desc_short;
		   //     if ( ri.key().contains( chann_desc_short ) )
		   // 	 {
		   // 	   qDebug() << "SETTING ref. wvl for channel -- " << wvl << " for " << ri.key();  
		   // 	   internal_reports[ ri.key() ].wavelength = wvl.toDouble();
		   // 	   break;
		   // 	 }
		   //   }
		   ///////////////////////////////////////////////////////
		 }
	       else
		 {
		   //ckbox->setChecked( true );
		   ckbox->setEnabled( true );
		 }
	     }
	   //Enable the rest of checkboxes (associated with not-checked  radiobuttons)
	   else
	     {
	        ckbox->setEnabled( true );
	     }
	   	     
	 }
     }
}

//Togle Report Run checkbox
void US_AnaprofPanGen::reportRunChecked( bool checked )
{
   const int row = sender()->objectName().section( ":", 0, 0 ).toInt();
   for ( int ii = 0; ii < values.use.size(); ii++ )
   {
      values.use[ii] = sb_use_ref_chs[ii]->value();
   }
   values.setReport( row, checked );
   showChannels();
}

//Togle Analysis Run checkbox
void US_AnaprofPanGen::runChecked( bool checked )
{
   const int row = sender()->objectName().section( ":", 0, 0 ).toInt();
   for ( int ii = 0; ii < values.use.size(); ii++ )
   {
      values.use[ii] = sb_use_ref_chs[ii]->value();
   }
   values.setRun( row, checked, mainw->abde_mode_aprofile );
   showChannels();

   showTabs();
}

// 2DSA and PCSA tabs are available if any channel is analyzed
void US_AnaprofPanGen::showTabs( void )
{
   if ( values.run.contains( 1 ) )
   {
      emit set_tabs_buttons_active();
   }
   else
   {
      emit set_tabs_buttons_inactive();
   }
}

// Show the values of the Run and Report boxes, and what they enable
void US_AnaprofPanGen::showChannels( void )
{
   const bool all_reports = !values.report.contains( 0 );
   for ( int ii = 0; ii < values.run.size(); ii++ )
   {
      const bool           run    = values.run[ii] != 0;
      const bool           report = values.report[ii] != 0;
      const QSignalBlocker block_run( ck_runs[ii] );
      const QSignalBlocker block_report( ck_report_runs[ii] );

      ck_runs[ii]->setChecked( run );
      ck_report_runs[ii]->setChecked( report );
      ck_report_runs[ii]->setEnabled( run );
      pb_reports[ii]->setEnabled( report );
      sb_repl_groups[ii]->setEnabled( report );
      le_ref_chs[ii]->setText( values.ref[ii] > 0 ? "Ref:" + QString::number( values.ref[ii] ) : QString() );
      sb_use_ref_chs[ii]->setMaximum( values.use_max[ii] );
      sb_use_ref_chs[ii]->setValue( values.use[ii] );
      sb_use_ref_chs[ii]->setEnabled( report && !all_reports );

      if ( !run )
      {
         gr_mwvbox[ii]->setVisible( false );
         ck_mwv[ii]->setChecked( false );
      }
      ck_mwv[ii]->setEnabled( run );
   }
}

//Report Btn clicked
void US_AnaprofPanGen::setReport( void )
{
   QObject* sobj       = sender();      // Sender object
   QString oname       = sobj->objectName();
   int irow            = oname.section( ":", 0, 0 ).toInt();

   QString channel_name = sl_chnsel[ irow ];

   qDebug() << "Set Report: Clicked: " << channel_name;
   qDebug() << "Report_oname -- " << oname;

   //Find out channel desc
   QString chan_desc = oname.section( "--chann_name--", 1, 1 );
   qDebug() << "Channel_desc -- " << chan_desc;

   
   //ALEXEY_NEW_REPORT: internal_reports[ chan_desc ] is now QMap < QString( wvl), US_ReportGMP >
   // OR should I create a small dialog with all channel's wvls, choose one && pass to US_ReportGui ? (one-by-one)
   //US_ReportGMP* chan_report = &(internal_reports[ chan_desc ]);

// //TESTING !!!!
//    QMap < QString, US_ReportGMP* > channel_report_map = report_map[ chan_desc ];
//    reportGui = new US_ReportGui( channel_report_map );
// ///////////////

   QMap < QString, US_ReportGMP* > channel_report_map;
   QMap < QString, US_ReportGMP>::iterator ri;
   for ( ri = internal_reports[ chan_desc ].begin(); ri != internal_reports[ chan_desc ].end(); ++ri )
     {
       QString wvl = ri.key();

       //qDebug() << "In setReport: wvl -- " << wvl;
       qDebug() << "Selected Report, wvl, channel_name[1internal] -- " << wvl << internal_reports[ chan_desc ][ wvl].channel_name;
       channel_report_map[ wvl ] = &( internal_reports[ chan_desc ][ wvl] );
       channel_report_map[ wvl ]->channel_name = chan_desc;
       qDebug() << "Selected Report, wvl, channel_name -- " << wvl << channel_report_map[ wvl ]->channel_name;
       qDebug() << "Selected Report, wvl, channel_name[2internal] -- " << wvl << internal_reports[ chan_desc ][ wvl].channel_name;
     }
         
   reportGui = new US_ReportGui(  channel_report_map );
   reportGui->setWindowFlags( Qt::Dialog | Qt::WindowTitleHint | Qt::WindowMinimizeButtonHint);
   reportGui->setWindowModality(Qt::ApplicationModal);
   
   connect( reportGui, &US_ReportGui::cancel_changes, this, &US_AnaprofPanGen::restore_report );

   //ALEXEY_NEW_REPORT: this signals may not be needed...
   // connect( reportGui, SIGNAL( apply_to_all_reports( US_ReportGMP* ) ), this, SLOT( apply_to_other_reports( US_ReportGMP* )  ) );
   // /////////////////////////////////////////////////////

   //abde
   if ( mainw->abde_mode_aprofile )
     reportGui->abde_mode_passed();
   // VELOCITY-MWL
   else if ( mainw->velmwl_mode_aprofile )
   {
      reportGui->velmwl_mode_passed();
   }

   reportGui->show();

}

//ALEXEY_NEW_REPORT: this method may not be needed...
void US_AnaprofPanGen::restore_report( QMap < QString, US_ReportGMP> & orig_report_map )
{
  QString channame = orig_report_map.values()[0].channel_name;
  qDebug() << "Channel Name in orig -- " << channame;
  
  internal_reports[ channame ] = orig_report_map;
}
/////////////////////////////////////////////////////

//ALEXEY_NEW_REPORT: this method may not be needed...
void US_AnaprofPanGen::apply_to_other_reports( US_ReportGMP* report )
{
  // QString primary_report_channel = report->channel_name;
  
  // QMap<QString, US_ReportGMP>::iterator ri;
  // for ( ri = internal_reports.begin(); ri != internal_reports.end(); ++ri )
  //   {
  //     if ( ri.key().contains( primary_report_channel ) )
  // 	continue;
      
  //     qDebug() << "Applying report's " << primary_report_channel << " settings to channel " << ri.key();  

  //     internal_reports[ ri.key() ].tot_conc            = report->tot_conc;
  //     internal_reports[ ri.key() ].rmsd_limit          = report->rmsd_limit;
  //     internal_reports[ ri.key() ].av_intensity        = report->av_intensity;
  //     //internal_reports[ ri.key() ].wavelength          = report->wavelength;
  //     //internal_reports[ ri.key() ].experiment_duration = report->experiment_duration;

  //     //Now go over reportItems:
  //     //1st, clear current array of reportItems:
  //     internal_reports[ ri.key() ].reportItems.clear();

  //     for ( int ic = 0; ic < report->reportItems.size(); ++ic )
  // 	{
  // 	  //US_ReportGMP::ReportItem copied_item = report->reportItems[ ic ];
  // 	  internal_reports[ ri.key() ].reportItems.push_back( report->reportItems[ ic ] );
  // 	}
  //   }
}
//////////////////////////////////////////////////////

int US_AnaprofPanGen::getProfiles( QStringList& prnames,
      QList< QStringList >& prentries )
{
DbgLv(1) << "APGe: getProtos IN";
//   prnames         = pr_names;   // Return a names list copy
//   prentries       = protdata;   // Return an entries list copy
DbgLv(1) << "APGe:  gP: prnames count" << prnames.count()
 << "prdat count" << prentries.count();
   return prnames.count();       // Return the current list count

}

bool US_AnaprofPanGen::updateProfiles( const QStringList )
{
   return true;
}

void US_AnaprofPanGen::disable_name_buttons()
{
   pb_protname->setEnabled( false );
   pb_aproname->setEnabled( false );
}

void US_AnaprofPanGen::pass_names( QString& protname, QString& aproname )
{
   le_protname->setText( protname );
   le_aproname->setText( aproname );
DbgLv(1) << "APGe:  pn: passed:" << protname << aproname
 << "McP names:" << mainw->currProf.protoname << mainw->currProf.aprofname
 << "GcP names:" << currProf->protoname << currProf->aprofname;
   currProf->protoname = protname;
   currProf->aprofname = aproname;

   if ( mainw->automode )
   {
      us_setReadOnly( le_protname, true );
      mainw->pb_help ->setVisible( false );
      mainw->pb_next ->setVisible( false );
      mainw->pb_prev ->setVisible( false );
      mainw->pb_close->setVisible( false );
      mainw->pb_apply->setVisible( false );
   }
}

// General Panel SLOTS

// Analysis Profile button clicked
void US_AnaprofPanGen::apro_button_clicked()
{
DbgLv(1) << "GP:SL: APRO BTN";
//*TEMPORARY
QMessageBox::information( this, "Under Development",
 "This will lead to an AnalysisProfileGui selection dialog" );
//*TEMPORARY
}

//Set general Rpeort settings
void US_AnaprofPanGen::set_gen_report_settings()
{
  QString reportMask_tmp;
  
  reportMask_tmp =
   "{"
      "\"A. General Settings\":        \"1\","
      "\"B. Lab/Rotor Parameters\":    \"1\","
      "\"C. Optima Machine Operator\": \"1\","
      "\"D. Speed Parameters\":        \"1\","
      "\"E. Cell Centerpiece Usage\":  \"1\","
      "\"F. Solutions for Channels\":"
               "["
                  "{\"Solution Information\":  \"1\"},"
                  "{\"Analyte Information\":   \"1\"},"
                  "{\"Buffer  Information\":   \"1\"}"
               "],"
      "\"G. Optics\":                  \"1\","
      "\"H. Ranges\":                  \"1\","
      "\"I. Scan Counts and Intervals for Optics\": \"1\","
      "\"J. Analysis Profile\":"
               "["
                  "{\"General Settings\":"
                          "{"
                             "\"Channel General Settings\":            \"1\","
                             "\"Report Parameters (per-triple)\":      \"1\","
                             "\"Report Item Parameters (per-triple)\": \"1\""
                           "}},"
                   "{\"2DSA Controls\":" 
                          "{"
                             "\"Job Flow Summary\":     \"1\","
                             "\"Per-Channel Profiles\": \"1\""
                          "}},"
                   "{\"PCSA Controls\":"
                          "{"
                              "\"Job Flow Summary\":     \"1\","
                              "\"Per-Channel Profiles\": \"1\""
                          "}}"
  
               "]"
   "}"
     ;
  
  //reportMask_tmp = "{\"A. General Settings\":\"2\",\"B. Lab/Rotor Parameters\":\"2\",\"C. Optima Machine Operator\":\"2\",\"D. Speed Parameters\":\"2\",\"E. Cell Centerpiece Usage\":\"2\",\"F. Solutions for Channels\":[{\"Solution Information\":\"0\"},{\"Analyte Information\":\"0\"},{\"Buffer  Information\":\"0\"}],\"G. Optics\":\"2\",\"H. Ranges\":\"0\",\"I. Scan Counts and Intervals for Optics\":\"2\",\"J. Analysis Profile\":[{\"General Settings\":{\"Channel General Settings\":\"0\",\"Report Item Parameters (per-triple)\":\"0\",\"Report Parameters (per-triple)\":\"0\"}},{\"2DSA Controls\":{\"Job Flow Summary\":\"2\",\"Per-Channel Profiles\":\"2\"}},{\"PCSA Controls\":{\"Job Flow Summary\":\"2\",\"Per-Channel Profiles\":\"2\"}}]}";
  
    
  //reportGenGui = new US_ReportGenGui( reportMask_tmp );
  reportGenGui = new US_ReportGenGui( currProf->report_mask );
  reportGenGui->setWindowFlags( Qt::Dialog | Qt::WindowTitleHint | Qt::WindowMinimizeButtonHint);
  reportGenGui->setWindowModality(Qt::ApplicationModal);
  
  connect( reportGenGui, &US_ReportGenGui::update_details, this, &US_AnaprofPanGen::update_gen_report_settings );

  //abde
  if ( mainw->abde_mode_aprofile )
    reportGenGui->abde_mode_passed();
     
  reportGenGui->show();
}

//Update general report mask settings
void US_AnaprofPanGen::update_gen_report_settings( QString& mask_updated )
{
  currProf->report_mask.clear();
  currProf->report_mask = mask_updated;
}

//Set Combined Plot Global Parms
void US_AnaprofPanGen::set_combplot_parms( ) 
{
  qDebug() << "currProf->combPlots_parms --  " << currProf->combPlots_parms;
  qDebug() << "loadProf->combPlots_parms --  " << mainw->loadProf.combPlots_parms;

  if ( currProf->combPlots_parms == mainw->loadProf.combPlots_parms )
    qDebug() << "They are EQUAL!";
  
  
  //collect all 'type-method' combinations across all triples:
  QStringList type_method_list;
  //int nchna   = currProf->pchans.count();
  int nchna    = le_channs.count();
  for ( int i = 0; i < nchna; i++ )
    {
      QString channel_desc_alt = currProf-> chndescs_alt[ i ];
      QString channel_desc     = currProf-> chndescs[ i ];

      bool triple_report = false;
      
      if ( ck_runs[ i ] -> isChecked()  )
	{
	  //now check if report will be run:
	  QString run_report;
	  if ( ck_report_runs[ i ] -> isChecked() )
	    triple_report = true;
	}

      if ( triple_report )
	{
	  QMap < QString, US_ReportGMP > chann_reports = internal_reports[ channel_desc_alt ];
	  QList < QString > ch_wavelengths             = chann_reports.keys();

	  int chann_wvl_number = ch_wavelengths.size();
	  for ( int jj = 0; jj < chann_wvl_number; ++jj )
	    {
	      QString wvl              = ch_wavelengths[ jj ];
	      US_ReportGMP c_reportGMP = chann_reports[ wvl ];

	      int report_items_number = c_reportGMP.reportItems.size();
	      for ( int kk = 0; kk < report_items_number; ++kk )
		{
		  US_ReportGMP::ReportItem curr_item = c_reportGMP.reportItems[ kk ];
		  QString c_type   = curr_item.type;
		  QString c_method = curr_item.method;

		  QString c_t_m = c_type + "," + c_method;
		  qDebug() << "c_t_m -- " << c_t_m;
		  type_method_list << c_t_m;
		}
	    }
	}
    }
  type_method_list.removeDuplicates();
  qDebug() << "Type-Method list: " << type_method_list;
  //end of collecting 'type-methods' combinations
  
  combPlotsGui = new US_CombPlotsGui( currProf->combPlots_parms, type_method_list ); 
  combPlotsGui ->setWindowFlags( Qt::Dialog | Qt::WindowTitleHint | Qt::WindowMinimizeButtonHint);
  combPlotsGui ->setWindowModality(Qt::ApplicationModal);
  
  connect( combPlotsGui, &US_CombPlotsGui::update_combplots_parms, this, &US_AnaprofPanGen::update_combplots_settings );
     
  combPlotsGui->show();
}

//Update combined plots global params
void US_AnaprofPanGen::update_combplots_settings( QString& combPlots_updated )
{
  currProf->combPlots_parms .clear();
  currProf->combPlots_parms = combPlots_updated;
}

  
//Scan Range to exclude
void US_AnaprofPanGen::set_scan_ranges()
{
  qDebug() << "Set_scan_ranges 2: scanCount && scanCount_int -- "
	   << mainw->scanCount << " && "
	   << mainw->scanCount_int;

  qDebug() << "Set_scan_ranges: SIZES:  currProf->chndescs, currProf->scan_excl_begin, "
	   << "currProf->scan_excl_end, currProf->scan_excl_nth -- "
	   << currProf->chndescs.size()
	   << currProf->scan_excl_begin.size()
	   << currProf->scan_excl_end.size()
	   << currProf->scan_excl_nth.size();

  //debug
  for ( int i=0; i < currProf->chndescs.size(); ++i  )
    qDebug() << "Ch_desc, scan_beg, scan_end, scan_nth -- "
	     << currProf->chndescs[i] << currProf->scan_excl_begin[i]
	     << currProf->scan_excl_end[i] << currProf->scan_excl_nth[i];
  for ( int i=0; i < currProf->scan_excl_begin.size(); ++i ) 
    qDebug() << "scan_beg, scan_end, scan_nth -- "
	     << currProf->scan_excl_begin[i] << currProf->scan_excl_end[i]
	     << currProf->scan_excl_nth[i];
  
  //scanExclGui = new US_ScanExclGui( currProf->chndescs, currProf->scan_excl_begin, currProf->scan_excl_end, mainw->scanCount, mainw->scanCount_int );
  scanExclGui = new US_ScanExclGui( sl_chnsel, currProf->scan_excl_begin, currProf->scan_excl_end,
				    currProf->scan_excl_nth, mainw->scanCount, mainw->scanCount_int );
  scanExclGui->setWindowFlags( Qt::Dialog | Qt::WindowTitleHint | Qt::WindowMinimizeButtonHint);
  scanExclGui->setWindowModality(Qt::ApplicationModal);
  
  connect( scanExclGui, &US_ScanExclGui::update_aprofile_scans, this, &US_AnaprofPanGen::update_excl_scans );
     
  scanExclGui->show();
}

//Update excl. scan ranges
void US_AnaprofPanGen::update_excl_scans( QStringList& scan_ranges_list )
{
  currProf->scan_excl_begin.clear();
  currProf->scan_excl_end.clear();
  currProf->scan_excl_nth.clear();

  qDebug() << "Scan update: init sizes scan_excl_begin, scan_excl_end, scan_excl_nth -- "
	   << currProf->scan_excl_begin.size()
	   << currProf->scan_excl_end.size()
	   << currProf->scan_excl_nth.size();

  for ( int i=0; i < scan_ranges_list.size(); ++i )
    {
      QString s_b   = scan_ranges_list[ i ].split(":")[0];
      QString s_e   = scan_ranges_list[ i ].split(":")[1];
      QString s_nth = scan_ranges_list[ i ].split(":")[2];
      
      currProf->scan_excl_begin << s_b.toInt();
      currProf->scan_excl_end   << s_e.toInt();
      currProf->scan_excl_nth   << s_nth.toInt();

      qDebug() << "in scan_list update [b, e, nth]: "
	       << s_b.toInt() << s_e.toInt() << s_nth.toInt();
    }

  qDebug() << "Scan update: final sizes scan_excl_beginn, scan_excl_end, scan_excl_nth -- "
	   << currProf->scan_excl_begin.size()
	   << currProf->scan_excl_end.size()
	   << currProf->scan_excl_nth.size();
}

// Protocol button clicked
void US_AnaprofPanGen::prot_button_clicked()
{
DbgLv(1) << "GP:SL: PROT BTN";
//*TEMPORARY
QMessageBox::information( this, "Under Development",
 "This will lead to a Protocol selection dialog" );
//*TEMPORARY
}

// Analysis Profile name text changed
void US_AnaprofPanGen::apro_text_changed( )
{
   QString str = le_aproname->text();
DbgLv(1) << "GP:SL: APRO TEXT" << str;
}

// Protocol name text changed
void US_AnaprofPanGen::prot_text_changed()
{
   QString str = le_protname->text();
DbgLv(1) << "GP:SL: PROT TEXT" << str;
}

// Load Concentration Ratio text changed
void US_AnaprofPanGen::lcrat_text_changed( )
{
   QObject* sobj      = sender();
   QString sname      = sobj->objectName();
   int chnx           = sname.section( ":", 0, 0 ).toInt();
   QString str        = le_lcrats[ chnx ]->text();
DbgLv(1) << "GP:SL: LCRAT TEXT" << str << sname << chnx;
}

// Load Concentration Tolerance text changed
void US_AnaprofPanGen::lctol_text_changed( )
{
   QObject* sobj      = sender();
   QString sname      = sobj->objectName();
   int chnx           = sname.section( ":", 0, 0 ).toInt();
   QString str        = le_lctols[ chnx ]->text();
DbgLv(1) << "GP:SL: LCTOL TEXT" << str << sname << chnx;
}

// Load Voluume text changed
void US_AnaprofPanGen::ldvol_text_changed( )
{
   QObject* sobj      = sender();
   QString sname      = sobj->objectName();
   int chnx           = sname.section( ":", 0, 0 ).toInt();
   QString str        = le_ldvols[ chnx ]->text();
DbgLv(1) << "GP:SL: LDVOL TEXT" << str << sname << chnx;
}

// Load Volume Tolerance text changed
void US_AnaprofPanGen::lvtol_text_changed( )
{
   QObject* sobj      = sender();
   QString sname      = sobj->objectName();
   int chnx           = sname.section( ":", 0, 0 ).toInt();
   QString str        = le_lvtols[ chnx ]->text();
DbgLv(1) << "GP:SL: LVTOL TEXT" << str << sname << chnx;
}

// Data End text changed
void US_AnaprofPanGen::daend_text_changed( )
{
   QObject* sobj      = sender();
   QString sname      = sobj->objectName();
   int chnx           = sname.section( ":", 0, 0 ).toInt();
   QString str        = le_daends[ chnx ]->text();
DbgLv(1) << "GP:SL: DAEND TEXT" << str << sname << chnx;
}

// Apply to All button clicked
void US_AnaprofPanGen::applied_to_all()
{
DbgLv(1) << "GP:SL: APPLIED ALL";
//*TEMPORARY
//QMessageBox::information( this, "Under Development",
// "This will lead to all channel rows being populated from row 0" );
//*TEMPORARY

   // Get the string values of the columns in row 0
   QString lcrat  = le_lcrats[ 0 ]->text();
   QString lctol  = le_lctols[ 0 ]->text();
   QString ldvol  = le_ldvols[ 0 ]->text();
   QString lvtol  = le_lvtols[ 0 ]->text();
   QString daend  = le_daends[ 0 ]->text();

   //abde
   QString lddens_c = le_dens0s[ 0 ]->text();
   QString vbar_c   = le_vbars[ 0 ]->text();
   QString mw_c     = le_MWs[ 0 ]->text();

   //run ana/reports
   bool runs_c     = ck_runs[ 0 ]->isChecked();
   bool rep_runs_c = ck_report_runs[ 0 ]->isChecked();
   
   for ( int jj = 1; jj < sl_chnsel.count(); jj++ )
   {  // Replace values in all other rows where row 0 changed
      if ( le_lcrats[ jj ]->text() != lcrat )
         le_lcrats[ jj ]->setText( lcrat );

      if ( le_lctols[ jj ]->text() != lctol )
         le_lctols[ jj ]->setText( lctol );

      if ( le_ldvols[ jj ]->text() != ldvol )
         le_ldvols[ jj ]->setText( ldvol );

      if ( le_lvtols[ jj ]->text() != lvtol )
         le_lvtols[ jj ]->setText( lvtol );

      if ( le_daends[ jj ]->text() != daend )
         le_daends[ jj ]->setText( daend );

      //abde
      if ( le_dens0s[ jj ]->text() != lddens_c )
	le_dens0s[ jj ]->setText( lddens_c );

      if ( le_vbars[ jj ]->text() != vbar_c )
	le_vbars[ jj ]->setText( vbar_c );

      if ( le_MWs[ jj ]->text() != mw_c )
	le_MWs[ jj ]->setText( mw_c );

      //also run ana/report
      ck_runs[ jj ]->setChecked( runs_c );
      ck_report_runs[ jj ]->setChecked( rep_runs_c );
   }
}


// Panel for 2DSA parameters
US_AnaprofPan2DSA::US_AnaprofPan2DSA( QWidget* topw )
   : US_WidgetsDialog( topw, Qt::WindowFlags() )
{
   changed             = false;
   mainw               = (US_AnalysisProfileGui*)topw;
   dbg_level           = US_Settings::us_debug();
   cchx                = 0;
   QVBoxLayout* panel  = new QVBoxLayout( this );
   panel->setSpacing        ( 2 );
   panel->setContentsMargins( 2, 2, 2, 2 );
   QLabel* lb_panel    = us_banner( tr( "2: Specify 2DSA Analysis Controls" ) );
   panel->addWidget( lb_panel );
   QGridLayout* genL   = new QGridLayout();

   // Labels and buttons
   QLabel*  lb_chnpro  = us_banner( tr( "Per-Channel Profile" ) );
   QLabel*  lb_chnsel  = us_label ( tr( "Channel [ Chn:Opt:Solut ]" ) );
   lb_smin    = us_label ( tr( "s Minimum:         " ) );
   lb_smax    = us_label ( tr( "s Maximum:         " ) );
   lb_sgrpts  = us_label ( tr( "s Grid Points:     " ) );
   lb_kmin    = us_label ( tr( "f/f0 Minimum:      " ) );
   lb_kmax    = us_label ( tr( "f/f0 Maximum:      " ) );
   lb_kgrpts  = us_label ( tr( "f/f0 Grid Points:  " ) );
   lb_varyvb  = us_label ( tr( "Varying Vbar:      " ) );
   lb_constk  = us_label ( tr( "Constant f/f0:     " ) );
   lb_grreps  = us_label ( tr( "Grid Repetitions:  " ) );
   pb_custmg  = us_pushbutton( tr( "Custom Grid" ) );;
   pb_applya  = us_pushbutton( tr( "Apply to All" ) );;
   pb_nextch  = us_pushbutton( tr( "Next Channel" ) );;
   
   ck_customgrid = new QCheckBox( tr("Choose Custom Grid:"), this );
   ck_customgrid ->setAutoFillBackground( true );
   ck_customgrid ->setChecked( false );

   QLabel*  lb_jflow   = us_banner( tr( "2DSA Job Flow"   ) );
   QLabel*  lb_sumry   = us_label ( tr( "Flow Summary:   "
                                        "2DSA, 2DSA-FM, FITMEN,"
                                        " 2DSA-IT, 2DSA-MC" ) );
   QLabel*  lb_jname1  = us_label ( tr( "2DSA" ) );
   QLabel*  lb_jname2  = us_label ( tr( "2DSA-FM" ) );
   QLabel*  lb_jname3  = us_label ( tr( "FITMEN" ) );
   QLabel*  lb_jname4  = us_label ( tr( "2DSA-IT" ) );
   QLabel*  lb_jname5  = us_label ( tr( "2DSA-MC" ) );
   QLabel*  lb_j1nois  = us_label ( tr( "(TI noise)" ) );
   QLabel*  lb_j2nois  = us_label ( tr( "(TI+RI noise)" ) );
   QLabel*  lb_j4nois  = us_label ( tr( "(TI+RI noise)" ) );
   QLabel*  lb_j2gpts  = us_label ( tr( "Meniscus Grid Points" ) );
   QLabel*  lb_j2mrng  = us_label ( tr( "Meniscus Fit Range (cm)" ) );
   QLabel*  lb_j2iter  = us_label ( tr( "Refinement Iterations" ) );
   
   QLabel*  lb_j4iter  = us_label ( tr( "Refinement Iterations" ) );
   QLabel*  lb_j5iter  = us_label ( tr( "Monte-Carlo Iterations" ) );

   //QGroupBox for Fit meniscus/bottom options
   meniscus_box = new QGroupBox(tr("Fit Meniscus | Bottom"));
   meniscus_box-> setStyleSheet( "QGroupBox { font: bold;  background-color: qlineargradient(x1: 0, y1: 0, x2: 0, y2: 1, stop: 0 #E0E0E0, stop: 1 #FFFFFF); border: 2px solid gray; border-radius: 10px; margin-top: 10px; margin-bottom: 10px; padding-top: 5px; } QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 10px; margin: 0 5px; background-color: black; color: white; padding: 0 3px;}  QGroupBox::indicator { width: 13px; height: 13px; border: 1px solid grey; background-color: rgba(204, 204, 204, 255);} QGroupBox::indicator:hover {background-color: rgba(235, 235, 235, 255);} QLabel {background-color: rgb(105,105,105);}");

   QRadioButton *fm  = new QRadioButton(tr("Fit Meniscus"));
   fm-> setObjectName("fm");
   QRadioButton *fb  = new QRadioButton(tr("Fit Bottom"));
   fb-> setObjectName("fb");
   QRadioButton *fmb = new QRadioButton(tr("Fit Meniscus and Bottom"));
   fmb-> setObjectName("fmb");
   
   fm->setChecked(true);
   QVBoxLayout *vbox = new QVBoxLayout;
   vbox->addWidget(fm);
   vbox->addWidget(fb);
   vbox->addWidget(fmb);
   vbox->addStretch(1);
   meniscus_box->setLayout(vbox);
   
   
//   int ihgt            = lb_smin->height();
//   QSpacerItem* spacer1 = new QSpacerItem( 20, ihgt );

   // Text boxes and other value elements
   le_smin         = us_lineedit( "1", 0, false );
   le_smax         = us_lineedit( "10", 0, false );
   le_sgrpts       = us_lineedit( "64", 0, false );
   le_kmin         = us_lineedit( "1", 0, false );
   le_kmax         = us_lineedit( "4", 0, false );
   le_kgrpts       = us_lineedit( "64", 0, false );
   le_grreps       = us_lineedit( "8", 0, false );
   le_smin->setAccessibleName( tr( "Sedimentation Coefficient Minimum" ) );
   le_smax->setAccessibleName( tr( "Sedimentation Coefficient Maximum" ) );
   le_sgrpts->setAccessibleName( tr( "Sedimentation Coefficient Grid Points" ) );
   le_kmin->setAccessibleName( tr( "Frictional Ratio Minimum" ) );
   le_kmax->setAccessibleName( tr( "Frictional Ratio Maximum" ) );
   le_kgrpts->setAccessibleName( tr( "Frictional Ratio Grid Points" ) );
   le_grreps->setAccessibleName( tr( "Grid Repetitions" ) );
   lb_smin->setBuddy( le_smin );
   lb_smax->setBuddy( le_smax );
   lb_sgrpts->setBuddy( le_sgrpts );
   lb_kmin->setBuddy( le_kmin );
   lb_kmax->setBuddy( le_kmax );
   lb_kgrpts->setBuddy( le_kgrpts );
   lb_grreps->setBuddy( le_grreps );

   le_custmg       = us_lineedit( "(none)", 0, true );
   le_custmg_name  = us_lineedit( "", 0, true );
   lb_custmg       = us_label ( tr( "CG GUID:" ) );
   lb_custmg_name  = us_label ( tr( "CG Name:" ) );
   le_custmg->setAccessibleName( tr( "Custom Grid GUID" ) );
   le_custmg_name->setAccessibleName( tr( "Custom Grid Name" ) );
   lb_custmg->setBuddy( le_custmg );
   lb_custmg_name->setBuddy( le_custmg_name );

   ck_varyvb       = new QCheckBox( "VV", this );
   ck_varyvb->setPalette( US_GuiSettings::normalColor() );
   ck_varyvb->setChecked( false );
   ck_varyvb->setAutoFillBackground( true  );
   le_constk       = us_lineedit( "2", 0, false );
   le_constk->setAccessibleName( tr( "Constant f/f0" ) );
   lb_constk->setBuddy( le_constk );

   cb_chnsel       = new QComboBox( this );
   sl_chnsel       = sibLValue( "general", "channels" );
   cb_chnsel->addItems( sl_chnsel );
   cb_chnsel->setCurrentIndex( cchx );
   cb_chnsel->setAccessibleName( tr( "Channel" ) );
   lb_chnsel->setBuddy( cb_chnsel );
   ck_j1run        = new QCheckBox( tr( "Run" ), this );
   ck_j1run ->setPalette( US_GuiSettings::normalColor() );
   ck_j1run->setChecked( false ); // 2DSA stage: unchecked by default (but selectable)
   ck_j1run ->setAutoFillBackground( true  );
   ck_j1run->setAccessibleName( tr( "Run 2DSA" ) );
   ck_j2run        = new QCheckBox( tr( "Run" ), this );
   ck_j2run ->setPalette( US_GuiSettings::normalColor() );
   ck_j2run ->setChecked( true );
   ck_j2run ->setAutoFillBackground( true  );
   ck_j2run->setAccessibleName( tr( "Run 2DSA-FM" ) );
   ck_j3run        = new QCheckBox( tr( "Run" ), this );
   ck_j3run ->setPalette( US_GuiSettings::normalColor() );
   ck_j3run ->setChecked( true );
   ck_j3run ->setAutoFillBackground( true  );
   ck_j3run->setAccessibleName( tr( "Run FITMEN" ) );
   ck_j4run        = new QCheckBox( tr( "Run" ), this );
   ck_j4run ->setPalette( US_GuiSettings::normalColor() );
   ck_j4run ->setChecked( true );
   ck_j4run ->setAutoFillBackground( true  );
   ck_j4run->setAccessibleName( tr( "Run 2DSA-IT" ) );
   ck_j5run        = new QCheckBox( tr( "Run" ), this );
   ck_j5run ->setPalette( US_GuiSettings::normalColor() );
   ck_j5run ->setChecked( true );
   ck_j5run ->setAutoFillBackground( true  );
   ck_j5run->setAccessibleName( tr( "Run 2DSA-MC" ) );
   le_j2gpts       = us_lineedit( "10", 0, false );
   le_j2mrng       = us_lineedit( "0.03", 0, false );
   le_j2iter       = us_lineedit( "1", 0, false );
   le_j2gpts->setAccessibleName( tr( "Meniscus Grid Points" ) );
   le_j2mrng->setAccessibleName( tr( "Meniscus Fit Range (cm)" ) );
   le_j2iter->setAccessibleName( tr( "2DSA-FM Refinement Iterations" ) );
   lb_j2gpts->setBuddy( le_j2gpts );
   lb_j2mrng->setBuddy( le_j2mrng );
   lb_j2iter->setBuddy( le_j2iter );

   ck_j3auto       = new QCheckBox( tr( "Auto-pick" ), this );
   ck_j3auto->setPalette( US_GuiSettings::normalColor() );
   ck_j3auto->setChecked( true );
   ck_j3auto->setAutoFillBackground( true  );
   ck_j3auto->setAccessibleName( tr( "FITMEN Auto-pick" ) );
   le_j4iter       = us_lineedit( "10", 0, false );
   le_j5iter       = us_lineedit( "100", 0, false );
   le_j4iter->setAccessibleName( tr( "2DSA-IT Refinement Iterations" ) );
   le_j5iter->setAccessibleName( tr( "2DSA-MC Monte-Carlo Iterations" ) );
   lb_j4iter->setBuddy( le_j4iter );
   lb_j5iter->setBuddy( le_j5iter );

   // Create main layout rows
   int row     = 0;
   genL->addWidget( lb_chnpro,  row++,  0, 1, 12 );
   genL->addWidget( lb_chnsel,  row,    0, 1,  3 );
   genL->addWidget( cb_chnsel,  row,    3, 1,  7 );
   genL->addWidget( pb_nextch,  row++, 10, 1,  2 );
   genL->addWidget( lb_smin,    row,    0, 1,  3 );
   genL->addWidget( le_smin,    row,    3, 1,  1 );
   genL->addWidget( lb_smax,    row,    4, 1,  3 );
   genL->addWidget( le_smax,    row,    7, 1,  1 );
   genL->addWidget( lb_sgrpts,  row,    8, 1,  3 );
   genL->addWidget( le_sgrpts,  row++, 11, 1,  1 );
   genL->addWidget( lb_kmin,    row,    0, 1,  3 );
   genL->addWidget( le_kmin,    row,    3, 1,  1 );
   genL->addWidget( lb_kmax,    row,    4, 1,  3 );
   genL->addWidget( le_kmax,    row,    7, 1,  1 );
   genL->addWidget( lb_kgrpts,  row,    8, 1,  3 );
   genL->addWidget( le_kgrpts,  row++, 11, 1,  1 );
   genL->addWidget( lb_grreps,  row,    0, 1,  3 );
   genL->addWidget( le_grreps,  row++,  3, 1,  1 );
   
   genL->addWidget( lb_varyvb,  row,    0, 1,  3 );
   genL->addWidget( ck_varyvb,  row,    3, 1,  1 );
   genL->addWidget( lb_constk,  row,    4, 1,  3 );
   genL->addWidget( le_constk,  row,    7, 1,  1 );
   genL->addWidget( pb_applya,  row++, 10, 1,  2 );

   //custom grid
   genL->addWidget( ck_customgrid,   row,   0, 1,  3 );
   genL->addWidget( pb_custmg,       row,   3, 1,  3 );
   genL->addWidget( lb_custmg_name,  row,   6, 1,  2 );
   genL->addWidget( le_custmg_name,  row++, 8, 1,  5 );
   genL->addWidget( lb_custmg,       row,   6, 1,  2 );
   genL->addWidget( le_custmg,       row++, 8, 1,  5 );
   
//   genL->addItem  ( spacer1,         row++,  0, 1, 12 );

   genL->addWidget( lb_jflow,   row++,  0, 1, 12 );
   genL->addWidget( lb_sumry,   row++,  0, 1, 12 );
   genL->addWidget( lb_jname1,  row,    0, 1,  2 );
   genL->addWidget( ck_j1run,   row,    2, 1,  1 );
   genL->addWidget( lb_j1nois,  row++,  3, 1,  2 );
   genL->addWidget( lb_jname2,  row,    0, 1,  2 );

   genL->addWidget( ck_j2run,   row,    2, 1,  1 );
   genL->addWidget( lb_j2nois,  row,    3, 1,  2 );
   genL->addWidget( lb_j2gpts,  row,    5, 1,  2 );
   genL->addWidget( le_j2gpts,  row,    7, 1,  1 );
   //Meniscus/bottom fit
   genL->addWidget( meniscus_box,  row++,  9, 4,  2 );
   genL->addWidget( lb_j2mrng,  row,    5, 1,  2 );
   genL->addWidget( le_j2mrng,  row++,  7, 1,  1 );
   genL->addWidget( lb_j2iter,  row,    5, 1,  2 );
   genL->addWidget( le_j2iter,  row++,  7, 1,  1 );  

   genL->addWidget( lb_jname3,  row,    0, 1,  2 );
   genL->addWidget( ck_j3run,   row,    2, 1,  1 );
   genL->addWidget( ck_j3auto,  row++,  5, 1,  2 );
   
      
   genL->addWidget( lb_jname4,  row,    0, 1,  2 );
   genL->addWidget( ck_j4run,   row,    2, 1,  1 );
   genL->addWidget( lb_j4nois,  row,    3, 1,  2 );
   genL->addWidget( lb_j4iter,  row,    5, 1,  2 );
   genL->addWidget( le_j4iter,  row++,  7, 1,  1 );
 
   genL->addWidget( lb_jname5,  row,    0, 1,  2 );
   genL->addWidget( ck_j5run,   row,    2, 1,  1 );
   genL->addWidget( lb_j5iter,  row,    5, 1,  2 );
   genL->addWidget( le_j5iter,  row++,  7, 1,  1 );

   mainw->setColumnStretches( genL );

   // Connect signals and slots
   connect( cb_chnsel,    qOverload< int >( &QComboBox::activated ),
            this,         &US_AnaprofPan2DSA::channel_selected );
   connect( pb_nextch,    &QAbstractButton::clicked,
            this,         &US_AnaprofPan2DSA::next_channel );
   connect( le_smin,      &QLineEdit::editingFinished,
            this,         &US_AnaprofPan2DSA::smin_changed );
   connect( le_smax,      &QLineEdit::editingFinished,
            this,         &US_AnaprofPan2DSA::smax_changed );
   connect( le_sgrpts,    &QLineEdit::editingFinished,
            this,         &US_AnaprofPan2DSA::sgpoints_changed );
   connect( le_kmin,      &QLineEdit::editingFinished,
            this,         &US_AnaprofPan2DSA::kmin_changed );
   connect( le_kmax,      &QLineEdit::editingFinished,
            this,         &US_AnaprofPan2DSA::kmax_changed );
   connect( le_kgrpts,    &QLineEdit::editingFinished,
            this,         &US_AnaprofPan2DSA::kgpoints_changed );
   connect( le_grreps,    &QLineEdit::editingFinished,
            this,         &US_AnaprofPan2DSA::grid_reps_changed );
   connect( pb_custmg,    &QAbstractButton::clicked,
            this,         &US_AnaprofPan2DSA::cust_grid_clicked );
   connect( le_custmg,    &QLineEdit::editingFinished,
            this,         &US_AnaprofPan2DSA::cust_grid_changed );
   connect( ck_varyvb,    &QAbstractButton::toggled,
            this,         &US_AnaprofPan2DSA::vary_vbar_checked );
   connect( le_constk,    &QLineEdit::editingFinished,
            this,         &US_AnaprofPan2DSA::constk_changed );
   connect( pb_applya,    &QAbstractButton::clicked,
            this,         &US_AnaprofPan2DSA::apply_all_clicked );
   connect( ck_customgrid, &QAbstractButton::toggled,
	    this,          &US_AnaprofPan2DSA::customGridChecked );

   
   connect( ck_j1run,     &QAbstractButton::toggled,
            this,         &US_AnaprofPan2DSA::job1_run_checked );
   connect( ck_j2run,     &QAbstractButton::toggled,
            this,         &US_AnaprofPan2DSA::job2_run_checked );
   connect( le_j2gpts,    &QLineEdit::editingFinished,
            this,         &US_AnaprofPan2DSA::mgpoints_changed );
   connect( le_j2mrng,    &QLineEdit::editingFinished,
            this,         &US_AnaprofPan2DSA::mfrange_changed );

   connect( le_j2iter,    &QLineEdit::editingFinished,
            this,         &US_AnaprofPan2DSA::mfiter_changed );
   
   connect( ck_j3run,     &QAbstractButton::toggled,
            this,         &US_AnaprofPan2DSA::job3_run_checked );
   connect( ck_j3auto,    &QAbstractButton::toggled,
            this,         &US_AnaprofPan2DSA::autopick_checked );
   connect( ck_j4run,     &QAbstractButton::toggled,
            this,         &US_AnaprofPan2DSA::job4_run_checked );
   connect( le_j4iter,    &QLineEdit::editingFinished,
            this,         &US_AnaprofPan2DSA::rfiters_changed );
   connect( ck_j5run,     &QAbstractButton::toggled,
            this,         &US_AnaprofPan2DSA::job5_run_checked );
   connect( le_j5iter,    &QLineEdit::editingFinished,
            this,         &US_AnaprofPan2DSA::mciters_changed );

   //hide custom grids
   pb_custmg->setVisible( false );
   le_custmg->setVisible( false );
   le_custmg_name->setVisible( false );
   lb_custmg->setVisible( false );
   lb_custmg_name->setVisible( false );

DbgLv(1) << "AP2d: addWidg/Layo II";
   // Complete overall layout
   panel->addLayout( genL );
   panel->addStretch();
   adjustSize();

DbgLv(1) << "AP2d: CALL initPanel()";
   initPanel();
DbgLv(1) << "AP2d:  RTN initPanel()";

//qDebug() << "SCANINT: " << ssvals[ 0 ][ "scanintv" ]  << ", SCANINT FROM rpSpeed: " <<  rpSpeed->ssteps[ 0 ].scanintv;
 lb_varyvb -> setVisible( false );
 lb_constk -> setVisible( false );
 ck_varyvb -> setVisible( false );
 le_constk -> setVisible( false );

 //set Validators
 setValidators();
}


void US_AnaprofPan2DSA::setValidators()
{
  QDoubleValidator *validator1 = new QDoubleValidator(0.0, 100.0, 2, this);
  validator1->setNotation(QDoubleValidator::StandardNotation);
  le_smin->setValidator(validator1);
  le_smax->setValidator(validator1);
  le_kmin->setValidator(validator1);
  le_kmax->setValidator(validator1);

  le_j2mrng->setValidator(validator1);

  QIntValidator *intValidator1 = new QIntValidator(1, 1000, this);
  le_sgrpts->setValidator(intValidator1);
  le_kgrpts->setValidator(intValidator1);
  le_grreps->setValidator(intValidator1);

  le_j2gpts->setValidator(intValidator1);
  le_j2iter->setValidator(intValidator1);
  le_j4iter->setValidator(intValidator1);
  le_j5iter->setValidator(intValidator1);
}

// 2DSA Panel Slots

// // Channel Selected
// void US_AnaprofPan2DSA::channel_selected( int chnx )
// {
//    int prvx    = cchx;
//    cchx        = chnx;
// DbgLv(1) << "2D:SL: CHAN_SEL" << chnx << "prvx" << prvx;
//    // Save parameters from previous channel and load current
//    gui_to_parms( prvx );
//    parms_to_gui( chnx );

//    // Enable/disable Next based on last index
//    int lndx    = sl_chnsel.count() - 1;
//    pb_nextch->setEnabled( chnx < lndx );
// }

// ALEXEY: Channel Selected modified to account for arbitrary channel selection
void US_AnaprofPan2DSA::channel_selected( int chnx )
{
   int prvx    = cchx;
   cchx        = chnx;
DbgLv(1) << "2D:SL: CHAN_SEL" << chnx << "prvx" << prvx;
   // Save parameters from previous channel and load current
   gui_to_parms( prvx );
   parms_to_gui( chnx );

   // Enable/disable Next based on last index
   int lndx = 0;
   if ( active_items_2dsa.size() )
     lndx = active_items_2dsa.last();
   
   //int lndx    = sl_chnsel.count() - 1;
   pb_nextch->setEnabled( chnx < lndx );
}

// Transfer gui elements to parms vector row
void US_AnaprofPan2DSA::gui_to_parms( int rowx )
{
   US_AnaProfile* currProf  = &mainw->currProf;
   US_AnaProfile::AnaProf2DSA::Parm2DSA parm1;
   int kchan       = currProf->pchans.count();
   int kparm       = currProf->ap2DSA.parms.size();
DbgLv(1) << "2D:SL-gp: rowx" << rowx << "kchan" << kchan << "kparm" << kparm;
   if ( rowx >= kparm )
   {
DbgLv(1) << "2D:SL-gp: *ERROR* rowx>=kparm";
      return;
   }
   parm1.s_min      = le_smin  ->text().toDouble();
   parm1.s_max      = le_smax  ->text().toDouble();
   parm1.k_min      = le_kmin  ->text().toDouble();
   parm1.k_max      = le_kmax  ->text().toDouble();
   parm1.ff0_const  = le_constk->text().toDouble();
   parm1.s_grpts    = le_sgrpts->text().toDouble();
   parm1.k_grpts    = le_kgrpts->text().toDouble();
   parm1.gridreps   = le_grreps->text().toDouble();
   parm1.varyvbar   = ck_varyvb->isChecked();
   parm1.have_custg = ( !le_custmg->text().isEmpty()  &&
                       le_custmg->text() != "(none)" );
   parm1.channel    = sl_chnsel[ rowx ];
   parm1.cust_grid  = le_custmg->text();
   parm1.cgrid_name = le_custmg_name->text();

   QString m_id = le_custmg_name->text().split(":")[0];
   parm1.cust_id = m_id.toInt();

   currProf->ap2DSA.parms.replace( rowx, parm1 );
}

// Transfer parms vector element to gui elements
void US_AnaprofPan2DSA::parms_to_gui( int rowx )
{
   US_AnaProfile* currProf  = &mainw->currProf;
   QVector< US_AnaProfile::AnaProf2DSA::Parm2DSA >*
      parms        = &currProf->ap2DSA.parms;
   int kchan       = currProf->pchans.count();
   int kparm       = currProf->ap2DSA.parms.size();
DbgLv(1) << "2D:SL-pg: rowx" << rowx << "kchan" << kchan << "kparm" << kparm;
   if ( rowx >= kparm )
   {
DbgLv(1) << "2D:SL-pg: *ERROR* rowx>=kparm";
      return;
   }
   US_AnaProfile::AnaProf2DSA::Parm2DSA
      parm1        = parms->at( rowx );
   le_smin  ->setText( QString::number( parm1.s_min     ) );
   le_smax  ->setText( QString::number( parm1.s_max     ) );
   le_kmin  ->setText( QString::number( parm1.k_min     ) );
   le_kmax  ->setText( QString::number( parm1.k_max     ) );
   le_constk->setText( QString::number( parm1.ff0_const ) );
   le_sgrpts->setText( QString::number( parm1.s_grpts   ) );
   le_kgrpts->setText( QString::number( parm1.k_grpts   ) );
   le_grreps->setText( QString::number( parm1.gridreps  ) );

   le_custmg      ->setText( parm1.cust_grid );
   le_custmg_name ->setText( parm1.cgrid_name );

   if ( parm1.have_custg )
     {
       ck_customgrid->setChecked( true );
       set_regular_grid( false );
       le_custmg      ->setText( parm1.cust_grid );
       le_custmg_name ->setText( parm1.cgrid_name );
     }
   else
     ck_customgrid->setChecked( false );
   
   QString chan    = parm1.channel;
   QString chan_l  = sl_chnsel[ rowx ];
DbgLv(1) << "2D:SL-pg:  rowx" << rowx << "channel" << chan << chan_l;
   if ( chan != chan_l )
   {  // Parms channel wrong, so replace with correct string
      parm1.channel     = chan_l;
      currProf->ap2DSA.parms.replace( rowx, parm1 );
DbgLv(1) << "2D:SL-pg:    chan replaced:" << parms->at( rowx ).channel;
      chan              = chan_l;
   }
   int ixchns      = cb_chnsel->findText( chan );
   if ( ixchns < 0 )
   {  // Channel string not found, so search for starting substring
      for ( int ii = 0; ii < cb_chnsel->count(); ii++ )
      {
         if ( cb_chnsel->itemText( ii ).startsWith( chan ) )
         {
            ixchns          = ii;
DbgLv(1) << "2D:SL-pg:   ixchns(I)" << ixchns << chan << cb_chnsel->itemText(ii);
            break;
         }
      }
   }
else
 DbgLv(1) << "2D:SL-pg:   ixchns(X)" << ixchns << chan << cb_chnsel->itemText(ixchns);
   cb_chnsel->setCurrentIndex( ixchns );

   pb_nextch->setEnabled( rowx < ( sl_chnsel.count() - 1 ) );

}

// // Next button clicked
// void US_AnaprofPan2DSA::next_channel( )
// {
// DbgLv(1) << "2D:SL: NEXT_CHAN";
//    int chnx    = qMin( cb_chnsel->currentIndex() + 1,
//                        sl_chnsel.count() - 1 );
//    cb_chnsel->setCurrentIndex( chnx );

//    channel_selected( chnx );
// }

// ALEXEY: Next Channel taking into account arbitrary selection of channels in Gen tab
void US_AnaprofPan2DSA::next_channel( )
{
DbgLv(1) << "2D:SL: NEXT_CHAN";
  int lndx = 0;
  if ( active_items_2dsa.size() )
    lndx = active_items_2dsa.last();

  for (int i=0; i<active_items_2dsa.size(); i++)
    qDebug() << "Active_Items: ii, value " << i << active_items_2dsa[i];

  qDebug() << "Last 2dsa index: " << lndx;
  qDebug() << "cb_chnsel->currentIndex(): " << cb_chnsel->currentIndex();

  int active_curr_ind = active_items_2dsa.indexOf( cb_chnsel->currentIndex() );

  qDebug() << "Active curr Ind (2DSA): " << active_curr_ind;
  int chnx    = qMin( active_items_2dsa[ active_curr_ind +1 ], lndx );
  cb_chnsel->setCurrentIndex( chnx );

  channel_selected( chnx );
}

// smin value changed
void US_AnaprofPan2DSA::smin_changed( )
{
DbgLv(1) << "2D:SL: SMIN_CHG";
}
void US_AnaprofPan2DSA::smax_changed( )
{
DbgLv(1) << "2D:SL: SMAX_CHG";
}
void US_AnaprofPan2DSA::sgpoints_changed( )
{
DbgLv(1) << "2D:SL: SGPTS_CHG";
}
void US_AnaprofPan2DSA::kmin_changed( )
{
DbgLv(1) << "2D:SL: KMIN_CHG";
}
void US_AnaprofPan2DSA::kmax_changed( )
{
DbgLv(1) << "2D:SL: KMAX_CHG";
}
void US_AnaprofPan2DSA::kgpoints_changed( )
{
DbgLv(1) << "2D:SL: KGPTS_CHG";
}
void US_AnaprofPan2DSA::grid_reps_changed( )
{
DbgLv(1) << "2D:SL: GRDREPS_CHG";
}

void US_AnaprofPan2DSA::cust_grid_changed( )
{
DbgLv(1) << "2D:SL: CUSTG_CHG";
}
void US_AnaprofPan2DSA::vary_vbar_checked( bool chkd )
{
DbgLv(1) << "2D:SL: VVBAR_CKD" << chkd;
}
void US_AnaprofPan2DSA::constk_changed( )
{
DbgLv(1) << "2D:SL: CONSTK_CHG";
}

void US_AnaprofPan2DSA::cust_grid_clicked( )
{
  DbgLv(1) << "2D:SL: CUSTG_CLK";

  QString mfilter ( "CustomGrid" );
  QString mdesc;
  US_Model model;

  US_ModelLoader* mloader = new US_ModelLoader( true, mfilter, model, mdesc, "" );
  if ( mloader->exec() != QDialog::Accepted ) return;
  
  // bool cgmdata = ! model.customGridData.grids.isEmpty() &&
  //   ! model.customGridData.components.isEmpty() &&
  //   model.customGridData.components.size() == model.components.size();
  // if ( ! cgmdata ) {
  //   QMessageBox::warning( this, "Warning!", "The following model doesn't have custom "
  // 			  "grid metadata!<br/><br/><b>" + mdesc + "</b>" );
  //   return;
  // }

  QString m_desc = model.description;
  QString m_guid = model.modelGUID;

  //also get modelID from GUID
  US_Passwd pw;
  US_DB2    db( pw.getPasswd() );
  
  if ( db.lastErrno() != US_DB2::OK )
    {
      QMessageBox::warning( this, tr( "Connection Problem" ),
			    tr( "Could not connect to database \n" ) +  db.lastError() );
      return;
    }
  QStringList q;
  q << "get_modelID" << m_guid;
  db.query( q );
  if ( db.lastErrno() != US_DB2::OK )
    return;
  db.next();
  QString m_id = db.value( 0 ).toString();

  //assign
  QString m_id_name = m_id + ":" + m_desc;  
  le_custmg       ->setText( m_guid );
  le_custmg_name  ->setText( m_id_name );
  
  //hide regular grid
  set_regular_grid( false );
}

void US_AnaprofPan2DSA::set_regular_grid( bool set )
{
  le_smin    ->setVisible( set );
  le_smax    ->setVisible( set );
  le_sgrpts  ->setVisible( set ); 
  le_kmin    ->setVisible( set ); 
  le_kmax    ->setVisible( set ); 
  le_kgrpts  ->setVisible( set ); 
  le_grreps  ->setVisible( set );
  //le_constk  ->setVisible( set );

  lb_smin    ->setVisible( set );   
  lb_smax    ->setVisible( set );   
  lb_sgrpts  ->setVisible( set ); 
  lb_kmin    ->setVisible( set );   
  lb_kmax    ->setVisible( set );   
  lb_kgrpts  ->setVisible( set ); 
  //lb_varyvb  ->setVisible( set ); 
  //lb_constk  ->setVisible( set ); 
  lb_grreps  ->setVisible( set ); 
  //ck_varyvb  ->setVisible( set );
}

void US_AnaprofPan2DSA::customGridChecked( bool checked )
{
  qDebug() << "In checking ck_customGrid; checked, !checked = "
	   << checked << !checked;

  pb_custmg->setVisible( checked );
  le_custmg->setVisible( checked );
  le_custmg_name->setVisible( checked );
  lb_custmg->setVisible( checked );
  lb_custmg_name->setVisible( checked );

  if (!checked)
    {
      //clear
      le_custmg_name ->setText("");
      le_custmg      ->setText("");
      
      //and show regular one
      set_regular_grid( true );
    }
}

void US_AnaprofPan2DSA::apply_all_clicked( )
{
  DbgLv(1) << "2D:SL: APLALL_CLK";
  // // Iterate over all active channels && apply gui_to_pams()
  // for (int i=0; i<active_items_2dsa.size(); i++)
  //   {
  //     gui_to_parms( i );
  //   }

  int active_curr_ind = active_items_2dsa.indexOf( cb_chnsel->currentIndex() );
  int chnx    = active_items_2dsa[ active_curr_ind ];

  qDebug() << "Apply to All: 2DSA: Current chan index -- " <<  active_curr_ind << chnx;

  US_AnaProfile* currProf  = &mainw->currProf;
  QVector< US_AnaProfile::AnaProf2DSA::Parm2DSA >* parms = &currProf->ap2DSA.parms;
  int kchan       = currProf->pchans.count();
  int kparm       = currProf->ap2DSA.parms.size();
  qDebug() << "2DSA: Size of chans, parms -- " << kchan <<  kparm;

  //Save current chan parameters
  gui_to_parms( chnx );

  //Get current row parameters:
  US_AnaProfile::AnaProf2DSA::Parm2DSA parm_curr  = parms->at( chnx );

  //Replace params for all other channels with the current ones:
  for ( int i = 0; i < kparm; ++i  )
    {
      QString chan_g  = parms->at( i ).channel;
      currProf->ap2DSA.parms.replace( i, parm_curr );
      currProf->ap2DSA.parms[ i ].channel = chan_g;
    }
}

void US_AnaprofPan2DSA::job1_run_checked( bool chkd )
{
DbgLv(1) << "2D:SL: JOB1RUN_CKD" << chkd;
}
void US_AnaprofPan2DSA::job2_run_checked( bool chkd )
{
DbgLv(1) << "2D:SL: JOB2RUN_CKD" << chkd;
}
void US_AnaprofPan2DSA::mgpoints_changed( )
{
DbgLv(1) << "2D:SL: J2MGPT_CHG";
}
void US_AnaprofPan2DSA::mfrange_changed( )
{
DbgLv(1) << "2D:SL: J2MRNG_CHG";
}
void US_AnaprofPan2DSA::mfiter_changed( )
{
DbgLv(1) << "2D:SL: J2ITER_CHG";
}
void US_AnaprofPan2DSA::job3_run_checked( bool chkd )
{
DbgLv(1) << "2D:SL: JOB3RUN_CKD" << chkd;
}
void US_AnaprofPan2DSA::autopick_checked( bool chkd )
{
DbgLv(1) << "2D:SL: J3AUTO_CKD" << chkd;
}
void US_AnaprofPan2DSA::job4_run_checked( bool chkd )
{
DbgLv(1) << "2D:SL: JOB4RUN_CKD" << chkd;
}
void US_AnaprofPan2DSA::rfiters_changed( )
{
DbgLv(1) << "2D:SL: J4RFITER_CHG";
}
void US_AnaprofPan2DSA::job5_run_checked( bool chkd )
{
DbgLv(1) << "2D:SL: JOB5RUN_CKD" << chkd;
}
void US_AnaprofPan2DSA::mciters_changed( )
{
DbgLv(1) << "2D:SL: J5_MCITER_CHG";
}


// Panel for PCSA parameters
US_AnaprofPanPCSA::US_AnaprofPanPCSA( QWidget* topw )
   : US_WidgetsDialog( topw, Qt::WindowFlags() )
{
DbgLv(1) << "APpc: IN";
   mainw               = (US_AnalysisProfileGui*)topw;
   dbg_level           = US_Settings::us_debug();
   cchx                = 0;
   QVBoxLayout* panel  = new QVBoxLayout( this );
   panel->setSpacing        ( 2 );
   panel->setContentsMargins( 2, 2, 2, 2 );
   QLabel* lb_panel    = us_banner( tr( "3: Define PCSA Analysis Controls" ) );
   panel->addWidget( lb_panel );
   ck_nopcsa       = new QCheckBox( tr( "Do NOT Include PCSA Among Analyses" ), this );
   ck_nopcsa  ->setPalette( US_GuiSettings::normalColor() );
   ck_nopcsa  ->setChecked( false );
   ck_nopcsa  ->setAutoFillBackground( true  );
   panel->addWidget( ck_nopcsa );
   QGridLayout* genL   = new QGridLayout();

   QLabel* lb_curvtype = us_label ( tr( "Curve Type:" ) );
   QLabel* lb_xaxistyp = us_label ( tr( "X Axis Type:" ) );
   QLabel* lb_yaxistyp = us_label ( tr( "Y Axis Type:" ) );
   QLabel* lb_zaxistyp = us_label ( tr( "Z Axis Type:" ) );
   QLabel* lb_zvalue   = us_label ( tr( "Z Value:" ) );
   QLabel* lb_xmin     = us_label ( tr( "X Minimum:" ) );
   QLabel* lb_xmax     = us_label ( tr( "X Maximum:" ) );
   QLabel* lb_ymin     = us_label ( tr( "Y Minimum:" ) );
   QLabel* lb_ymax     = us_label ( tr( "Y Maximum:" ) );
   QLabel* lb_varcount = us_label ( tr( "Variations Count:" ) );
   QLabel* lb_grfiters = us_label ( tr( "Grid Fit Iterations:" ) );
   QLabel* lb_crpoints = us_label ( tr( "Curve Resolution Points:" ) );
   QLabel* lb_regalpha = us_label ( tr( "Regularization Alpha:" ) );
   QLabel* lb_mciters  = us_label ( tr( "Monte-Carlo Iterations:" ) );
   QLabel* lb_tinoise  = us_label ( tr( "Fit Time-Invariant Noise:" ) );
   QLabel* lb_rinoise  = us_label ( tr( "Fit Radially-Invariant Noise:" ) );
   QLabel* lb_chnsel   = us_label ( tr( "Channel [ Chn:Opt:Solut ]" ) );
   QLabel* lb_tregtype = us_label ( tr( "Tikhonov Regularization:" ) );
           pb_applya   = us_pushbutton( tr( "Apply to All" ) );;
           pb_nextch   = us_pushbutton( tr( "Next Channel" ) );;

   QStringList sl_curvtype;
   sl_curvtype << tr( "All (IS + DS + SL)" )
               << tr( "Increasing Sigmoid" )
               << tr( "Decreasing Sigmoid" )
               << tr( "Straight Line" )
               << tr( "Horizontal Line [ C(s) ]" )
               << tr( "Second Order Power Law" );
   
   // QStringList sl_axistype;
   // sl_axistype << "s" << "f/f0" << "mw" << "vbar" << "D";
   QStringList sl_xaxistype;
   sl_xaxistype << "s";

   QStringList sl_yaxistype;
   sl_yaxistype << "f/f0" << "mw" << "vbar";
   
   QStringList sl_zaxistyp;
   //sl_zaxistyp << "vbar" << "f/f0" << "mw";
   sl_zaxistyp << "vbar" << "f/f0";

   
   cb_curvtype     = new QComboBox( this );
   cb_curvtype->setAccessibleName( tr( "Curve Type" ) );
   cb_curvtype->addItems( sl_curvtype );
   cb_curvtype->setCurrentIndex( 0 );
   
   cb_xaxistyp     = new QComboBox( this );
   cb_xaxistyp->setAccessibleName( tr( "X-Axis Type" ) );
   //cb_xaxistyp->addItems( sl_axistype );
   cb_xaxistyp->addItems( sl_xaxistype );
   cb_xaxistyp->setEnabled( false );
   
   le_xmin         = us_lineedit( "1", 0, false );
   le_xmax         = us_lineedit( "10", 0, false );

   //Add objectName
   le_xmin      -> setObjectName( "xmin" );
   le_xmin->setAccessibleName( tr( "X-Axis Minimum" ) );
   le_xmax      -> setObjectName( "xmax" );
   le_xmax->setAccessibleName( tr( "X-Axis Maximum" ) );

   cb_yaxistyp     = new QComboBox( this );
   cb_yaxistyp->setAccessibleName( tr( "Y-Axis Type" ) );
   //cb_yaxistyp->addItems( sl_axistype );
   cb_yaxistyp->addItems( sl_yaxistype );
   //cb_yaxistyp->setCurrentIndex( 1 );

   le_ymin         = us_lineedit( "1", 0, false );
   le_ymax         = us_lineedit( "5", 0, false );

   //Add objectName
   le_ymin      -> setObjectName( "ymin" );
   le_ymin->setAccessibleName( tr( "Y-Axis Minimum" ) );
   le_ymax      -> setObjectName( "ymax" );
   le_ymax->setAccessibleName( tr( "Y-Axis Maximum" ) );

   cb_zaxistyp     = new QComboBox( this );
   cb_zaxistyp->setAccessibleName( tr( "Z-Axis Type" ) );
   cb_zaxistyp->addItems( sl_zaxistyp );
   cb_zaxistyp->setEnabled( false );

   //le_zvalue       = us_lineedit( "0.732", 0, false );
   le_zvalue       = us_lineedit( "0", 0, false );
   //Add objectName
   le_zvalue      -> setObjectName( "zvalue" );
   le_zvalue->setAccessibleName( tr( "Z-Axis Value" ) );


   le_varcount     = us_lineedit( "10", 0, false );
   le_grfiters     = us_lineedit( "3", 0, false );
   le_crpoints     = us_lineedit( "200", 0, false );
   le_varcount->setAccessibleName( tr( "Variations Count" ) );
   le_grfiters->setAccessibleName( tr( "Grid Fit Iterations" ) );
   le_crpoints->setAccessibleName( tr( "Curve Resolution Points" ) );
   lb_varcount->setBuddy( le_varcount );
   lb_grfiters->setBuddy( le_grfiters );
   lb_crpoints->setBuddy( le_crpoints );
   ck_tregspec     = new QCheckBox( tr( "On-specified" ), this );
   ck_tregspec->setPalette( US_GuiSettings::normalColor() );
   ck_tregspec->setChecked( false );
   ck_tregspec->setAutoFillBackground( true  );
   ck_tregspec->setAccessibleName( tr( "Tikhonov Regularization On-specified" ) );
   ck_tregauto     = new QCheckBox( tr( "On-auto" ), this );
   ck_tregauto->setPalette( US_GuiSettings::normalColor() );
   ck_tregauto->setChecked( false );
   ck_tregauto->setAutoFillBackground( true  );
   ck_tregauto->setAccessibleName( tr( "Tikhonov Regularization On-auto" ) );
   le_regalpha     = us_lineedit( "0", 0, true );
   us_setReadOnly( le_regalpha, true );
   le_regalpha->setAccessibleName( tr( "Regularization Alpha" ) );
   lb_regalpha->setBuddy( le_regalpha );
   //le_mciters      = us_lineedit( "1", 0, false );
   le_mciters      = us_lineedit( "100", 0, true );
   le_mciters->setAccessibleName( tr( "Monte-Carlo Iterations" ) );
   lb_mciters->setBuddy( le_mciters );
   ck_tinoise      = new QCheckBox( "TI", this );
   ck_tinoise ->setPalette( US_GuiSettings::normalColor() );
   ck_tinoise ->setChecked( false );
   ck_tinoise ->setAutoFillBackground( true  );
   ck_tinoise->setAccessibleName( tr( "Fit Time-Invariant Noise" ) );
   ck_rinoise      = new QCheckBox( "RI", this );
   ck_rinoise ->setPalette( US_GuiSettings::normalColor() );
   ck_rinoise ->setChecked( false );
   ck_rinoise ->setAutoFillBackground( true  );
   ck_rinoise->setAccessibleName( tr( "Fit Radially-Invariant Noise" ) );
   QLabel*  lb_chnpro  = us_banner( tr( "Per-Channel Profile" ) );
   cb_chnsel       = new QComboBox( this );
   sl_chnsel       = sibLValue( "general", "channels" );
   cb_chnsel->addItems( sl_chnsel );
   cb_chnsel->setCurrentIndex( cchx );
   cb_chnsel->setAccessibleName( tr( "Channel" ) );
   lb_chnsel->setBuddy( cb_chnsel );
   //   int ihgt            = lb_curvtype->height();
   //   QSpacerItem* spacer1 = new QSpacerItem( 20, ihgt );

   // Create main layout rows
   int row             = 0;
   genL->addWidget( lb_chnpro,   row++,  0, 1, 12 );
   genL->addWidget( lb_chnsel,   row,    0, 1,  3 );
   genL->addWidget( cb_chnsel,   row,    3, 1,  7 );
   genL->addWidget( pb_nextch,   row++, 10, 1,  2 );
   genL->addWidget( lb_curvtype, row,    0, 1,  3 );
   genL->addWidget( cb_curvtype, row,    3, 1,  3 );
   genL->addWidget( pb_applya,   row++, 10, 1,  2 );
   genL->addWidget( lb_xaxistyp, row,    0, 1,  3 );
   genL->addWidget( cb_xaxistyp, row,    3, 1,  1 );
   genL->addWidget( lb_xmin,     row,    4, 1,  3 );
   genL->addWidget( le_xmin,     row,    7, 1,  1 );
   genL->addWidget( lb_xmax,     row,    8, 1,  3 );
   genL->addWidget( le_xmax,     row++, 11, 1,  1 );
   genL->addWidget( lb_yaxistyp, row,    0, 1,  3 );
   genL->addWidget( cb_yaxistyp, row,    3, 1,  1 );
   genL->addWidget( lb_ymin,     row,    4, 1,  3 );
   genL->addWidget( le_ymin,     row,    7, 1,  1 );
   genL->addWidget( lb_ymax,     row,    8, 1,  3 );
   genL->addWidget( le_ymax,     row++, 11, 1,  1 );
   genL->addWidget( lb_zaxistyp, row,    0, 1,  3 );
   genL->addWidget( cb_zaxistyp, row,    3, 1,  1 );
   genL->addWidget( lb_zvalue,   row,    4, 1,  3 );
   genL->addWidget( le_zvalue,   row,    7, 1,  1 );
   genL->addWidget( lb_varcount, row,    8, 1,  3 );
   genL->addWidget( le_varcount, row++, 11, 1,  1 );
   genL->addWidget( lb_grfiters, row,    0, 1,  3 );
   genL->addWidget( le_grfiters, row,    3, 1,  1 );
   genL->addWidget( lb_crpoints, row,    4, 1,  3 );
   genL->addWidget( le_crpoints, row++,  7, 1,  1 );
   genL->addWidget( lb_tinoise,  row,    4, 1,  3 );
   genL->addWidget( ck_tinoise,  row,    7, 1,  1 );
   genL->addWidget( lb_rinoise,  row,    8, 1,  3 );
   genL->addWidget( ck_rinoise,  row++, 11, 1,  1 );
   genL->addWidget( lb_tregtype, row,    0, 1,  3 );
   genL->addWidget( ck_tregspec, row,    3, 1,  2 );
   genL->addWidget( ck_tregauto, row,    5, 1,  2 );
   genL->addWidget( lb_regalpha, row,    8, 1,  3 );
   genL->addWidget( le_regalpha, row++, 11, 1,  1 );
   genL->addWidget( lb_mciters,  row,    0, 1,  3 );
   genL->addWidget( le_mciters,  row++,  3, 1,  1 );

   mainw->setColumnStretches( genL );
   panel->addLayout( genL );
   panel->addStretch();

   connect( ck_nopcsa,    &QAbstractButton::toggled,
            this,         &US_AnaprofPanPCSA::nopcsa_checked );
   connect( cb_chnsel,    qOverload< int >( &QComboBox::activated ),
            this,         &US_AnaprofPanPCSA::channel_selected );
   connect( pb_nextch,    &QAbstractButton::clicked,
            this,         &US_AnaprofPanPCSA::next_channel );
   connect( cb_curvtype,  qOverload< int >( &QComboBox::activated ),
            this,         &US_AnaprofPanPCSA::curvtype_selected );
   connect( pb_applya,    &QAbstractButton::clicked,
            this,         &US_AnaprofPanPCSA::apply_all_clicked );
   connect( cb_xaxistyp,  qOverload< int >( &QComboBox::activated ),
            this,         &US_AnaprofPanPCSA::xaxis_selected );

   // connect( le_xmin,      SIGNAL( editingFinished  ( )      ),
   //          this,         SLOT  ( xmin_changed     ( )      ) );
   // connect( le_xmax,      SIGNAL( editingFinished  ( )      ),
   //          this,         SLOT  ( xmax_changed     ( )      ) );
   // connect( le_xmin, SIGNAL( textChanged ( const QString& ) ),
   // 	       this,   SLOT  ( verify_xyz ( const QString& ) ) );
   // connect( le_xmax, SIGNAL( textChanged ( const QString& ) ),
   // 	       this,   SLOT  ( verify_xyz ( const QString& ) ) );

   connect( le_xmin, &QLineEdit::editingFinished,
   	       this,   &US_AnaprofPanPCSA::verify_xyz );
   connect( le_xmax, &QLineEdit::editingFinished,
   	       this,   &US_AnaprofPanPCSA::verify_xyz );
   

   connect( cb_yaxistyp,  qOverload< int >( &QComboBox::activated ),
            this,         &US_AnaprofPanPCSA::yaxis_selected );
   
   // connect( le_ymin,      SIGNAL( editingFinished  ( )      ),
   //          this,         SLOT  ( ymin_changed     ( )      ) );
   // connect( le_ymax,      SIGNAL( editingFinished  ( )      ),
   //          this,         SLOT  ( ymax_changed     ( )      ) );
   // connect( le_ymin, SIGNAL( textChanged ( const QString& ) ),
   // 	       this,   SLOT  ( verify_xyz ( const QString& ) ) );
   // connect( le_ymax, SIGNAL( textChanged ( const QString& ) ),
   // 	       this,   SLOT  ( verify_xyz ( const QString& ) ) );
   connect( le_ymin, &QLineEdit::editingFinished,
   	       this,   &US_AnaprofPanPCSA::verify_xyz );
   connect( le_ymax, &QLineEdit::editingFinished,
   	       this,   &US_AnaprofPanPCSA::verify_xyz );

   connect( cb_zaxistyp,  qOverload< int >( &QComboBox::activated ),
            this,         &US_AnaprofPanPCSA::zaxis_selected );
   
   // connect( le_zvalue,    SIGNAL( editingFinished  ( )      ),
   //          this,         SLOT  ( zvalue_changed   ( )      ) );
   // connect( le_zvalue, SIGNAL( textChanged ( const QString& ) ),
   // 	    this,   SLOT  ( verify_xyz ( const QString& ) ) );
   connect( le_zvalue,    &QLineEdit::editingFinished,
            this,         &US_AnaprofPanPCSA::verify_xyz );
   

   connect( le_varcount,  &QLineEdit::editingFinished,
            this,         &US_AnaprofPanPCSA::varcount_changed );
   connect( le_grfiters,  &QLineEdit::editingFinished,
            this,         &US_AnaprofPanPCSA::grfiters_changed );
   connect( le_crpoints,  &QLineEdit::editingFinished,
            this,         &US_AnaprofPanPCSA::crpoints_changed );
   connect( ck_tinoise,   &QAbstractButton::toggled,
            this,         &US_AnaprofPanPCSA::tinoise_checked );
   connect( ck_rinoise,   &QAbstractButton::toggled,
            this,         &US_AnaprofPanPCSA::rinoise_checked );
   connect( ck_tregspec,  &QAbstractButton::toggled,
            this,         &US_AnaprofPanPCSA::tregspec_checked );
   connect( ck_tregauto,  &QAbstractButton::toggled,
            this,         &US_AnaprofPanPCSA::tregauto_checked );
   connect( le_regalpha,  &QLineEdit::editingFinished,
            this,         &US_AnaprofPanPCSA::alpha_changed );
   connect( le_mciters,   &QLineEdit::editingFinished,
            this,         &US_AnaprofPanPCSA::mciters_changed );

   // Do first pass at initializing the panel layout
DbgLv(1) << "APpc: CALL initPanel()";
   initPanel();
DbgLv(1) << "APpc:  RTN initPanel()";
QString pval1 = sibSValue( "rotor", "rotor" );
DbgLv(1) << "APpc: rotor+rotor=" << pval1;

//set validators
 setValidators();
}

// PCSA Panel Slots

void US_AnaprofPanPCSA::setValidators()
{
  QDoubleValidator *validator1 = new QDoubleValidator(0.0, 100.0, 2, this);
  validator1->setNotation(QDoubleValidator::StandardNotation);
  le_xmin->setValidator(validator1);
  le_xmax->setValidator(validator1);
  le_ymin->setValidator(validator1);
  le_ymax->setValidator(validator1);
  le_zvalue ->setValidator(validator1);
  le_regalpha->setValidator(validator1);

  QIntValidator *intValidator1 = new QIntValidator(1, 1000, this);
  le_varcount->setValidator(intValidator1);
  le_grfiters->setValidator(intValidator1);
  le_crpoints->setValidator(intValidator1);
  le_mciters ->setValidator(intValidator1);
}


// NO PCSA Checked
void US_AnaprofPanPCSA::nopcsa_checked( bool chkd )
{
DbgLv(1) << "PC:SL: NOPCSA_CKD" << chkd;
}

// // Channel Selected
// void US_AnaprofPanPCSA::channel_selected( int chnx )
// {
// DbgLv(1) << "PC:SL: CHAN_SEL" << chnx;
//    int prvx    = cchx;
//    cchx        = chnx;
//    int lndx    = sl_chnsel.count() - 1;
//    pb_nextch->setEnabled( chnx < lndx );

// DbgLv(1) << "PC:SL: CHAN_SEL" << chnx << "prvx" << prvx;
//    // Save parameters from previous channel and load current
//    gui_to_parms( prvx );
//    parms_to_gui( chnx );

//    // Enable/disable Next based on last index
//    pb_nextch->setEnabled( chnx < lndx );
// }

// ALEXEY: Channel Selected modified to account for arbitrary chennle selection
void US_AnaprofPanPCSA::channel_selected( int chnx )
{
DbgLv(1) << "PC:SL: CHAN_SEL" << chnx;
   int prvx    = cchx;
   cchx        = chnx;
   //int lndx    = sl_chnsel.count() - 1;
   int lndx = 0;
   if ( active_items_pcsa.size() )
     lndx = active_items_pcsa.last();
   
   pb_nextch->setEnabled( chnx < lndx );

DbgLv(1) << "PC:SL: CHAN_SEL" << chnx << "prvx" << prvx;
   // Save parameters from previous channel and load current
   gui_to_parms( prvx );
   parms_to_gui( chnx );

   // Enable/disable Next based on last index
   pb_nextch->setEnabled( chnx < lndx );
}

// // Next Channel
// void US_AnaprofPanPCSA::next_channel( )
// {
// DbgLv(1) << "PC:SL: NEXT_CHAN";
//    int lndx    = sl_chnsel.count() - 1;
//    int chnx    = qMin( cb_chnsel->currentIndex() + 1, lndx );
//    cb_chnsel->setCurrentIndex( chnx );

//    channel_selected( chnx );
// }

// ALEXEY: Next Channel taking into account arbitrary selection of channels in Gen tab
void US_AnaprofPanPCSA::next_channel( )
{
DbgLv(1) << "PC:SL: NEXT_CHAN";
  int lndx = 0;
  if ( active_items_pcsa.size() )
    lndx = active_items_pcsa.last();

  for (int i=0; i<active_items_pcsa.size(); i++)
    qDebug() << "Active_Items: ii, value " << i << active_items_pcsa[i];

  qDebug() << "Last 2dsa index: " << lndx;
  qDebug() << "cb_chnsel->currentIndex(): " << cb_chnsel->currentIndex();

  int active_curr_ind = active_items_pcsa.indexOf( cb_chnsel->currentIndex() );

  qDebug() << "Active curr Ind (PCSA): " << active_curr_ind;
  int chnx    = qMin( active_items_pcsa[ active_curr_ind +1 ], lndx );
  cb_chnsel->setCurrentIndex( chnx );

  channel_selected( chnx );
}


// Transfer gui elements to parms vector row
void US_AnaprofPanPCSA::gui_to_parms( int rowx )
{
   US_AnaProfile* currProf  = &mainw->currProf;
   US_AnaProfile::AnaProfPCSA::ParmPCSA parm1;
   int kchan       = currProf->pchans.count();
   int kparm       = currProf->apPCSA.parms.size();
DbgLv(1) << "PC:SL-gp: rowx" << rowx << "kchan" << kchan << "kparm" << kparm;
   if ( rowx >= kparm )
   {
DbgLv(1) << "PC:SL-gp: *ERROR* rowx>=kparm";
      return;
   }

   parm1.x_min       = le_xmin    ->text().toDouble();
   parm1.x_max       = le_xmax    ->text().toDouble();
   parm1.y_min       = le_ymin    ->text().toDouble();
   parm1.y_max       = le_ymax    ->text().toDouble();
   parm1.z_value     = le_zvalue  ->text().toDouble();
   parm1.tr_alpha    = le_regalpha->text().toDouble();
   parm1.varcount    = le_varcount->text().toInt();
   parm1.grf_iters   = le_grfiters->text().toInt();
   parm1.creso_pts   = le_crpoints->text().toInt();
   parm1.mc_iters    = le_mciters ->text().toInt();
   parm1.noise_flag  = 0;
   parm1.noise_flag += ( ck_tinoise ->isChecked() ? 1 : 0 );
   parm1.noise_flag += ( ck_rinoise ->isChecked() ? 2 : 0 );
   parm1.treg_flag   = 0;
   parm1.treg_flag   = ( ck_tregspec->isChecked() ? 1 : 0 );

   //ALEXEY : bug fixed
   //parm1.treg_flag   = ( ck_tregauto->isChecked() ? 2 : 0 );
   if ( !ck_tregspec->isChecked() )
     parm1.treg_flag   = ( ck_tregauto->isChecked() ? 2 : 0 );

   //ALEXEY: handle treg_type text:
   if ( parm1.treg_flag == 0 )
     parm1.treg_type = "none";
   if ( parm1.treg_flag == 1 )
     parm1.treg_type = "specified_alpha";
   if ( parm1.treg_flag == 2 )
     parm1.treg_type = "auto_computed_alpha";
   
   parm1.curv_type   = cb_curvtype->currentText();
   parm1.x_type      = cb_xaxistyp->currentText();
   parm1.y_type      = cb_yaxistyp->currentText();
   parm1.z_type      = cb_zaxistyp->currentText();
   parm1.channel     = sl_chnsel[ rowx ];
DbgLv(1) << "PC:SL-gp:  curv_type" << parm1.curv_type << "channel" << parm1.channel;

 qDebug() << "In gui_to_parms:  ck_tregspec->isChecked(), parm1.treg_flag -- " <<  ck_tregspec->isChecked() << parm1.treg_flag;

   currProf->apPCSA.parms.replace( rowx, parm1 );
}

// Transfer parms vector element to gui elements
void US_AnaprofPanPCSA::parms_to_gui( int rowx )
{
   US_AnaProfile* currProf  = &mainw->currProf;
   QVector< US_AnaProfile::AnaProfPCSA::ParmPCSA >*
      parms        = &currProf->apPCSA.parms;
   int kchan       = currProf->pchans.count();
   int kparm       = currProf->apPCSA.parms.size();
DbgLv(1) << "PC:SL-pg: rowx" << rowx << "kchan" << kchan << "kparm" << kparm;
   if ( rowx >= kparm )
   {
DbgLv(1) << "PC:SL-pg: *ERROR* rowx>=kparm";
      return;
   }
   US_AnaProfile::AnaProfPCSA::ParmPCSA
      parm1        = parms->at( rowx );
   QString chan    = parm1.channel;
   QString chan_g  = cb_chnsel->itemText( rowx );
   QString chan_l  = sl_chnsel[ rowx ];
DbgLv(1) << "PC:SL-pg:  rowx" << rowx << "channel" << chan_g << chan << chan_l;

   int ixcurv      = cb_curvtype->findText( parm1.curv_type );
   if ( ixcurv < 0 )
   {  // Curve type not found, so search for starting substring
      for ( int ii = 0; ii < cb_curvtype->count(); ii++ )
      {
         if ( cb_curvtype->itemText( ii ).startsWith( parm1.curv_type ) )
         {
            ixcurv          = ii;
DbgLv(1) << "PC:SL-pg:   ixcurv" << ixcurv << parm1.curv_type << cb_curvtype->itemText(ii);
            break;
         }
      }
   }

   if ( chan != chan_g )
   {  // Parms channel wrong, so replace with correct string
      parm1.channel     = chan_g;
      currProf->apPCSA.parms.replace( rowx, parm1 );
DbgLv(1) << "PC:SL-pg:    chan replaced:" << parms->at( rowx ).channel;
      chan              = chan_g;
   }

   int ixchns      = cb_chnsel->findText( chan );
   if ( ixchns < 0 )
   {  // Channel string not found, so search for starting substring
      for ( int ii = 0; ii < cb_chnsel->count(); ii++ )
      {
         if ( cb_chnsel->itemText( ii ).startsWith( chan ) )
         {
            ixchns          = ii;
DbgLv(1) << "PC:SL-pg:   ixchns(I)" << ixchns << chan << cb_chnsel->itemText(ii);
            break;
         }
      }
   }
else
 DbgLv(1) << "PC:SL-pg:   ixchns(X)" << ixchns << chan << cb_chnsel->itemText(ixchns);

   le_xmin    ->setText( QString::number( parm1.x_min     ) );
   le_xmax    ->setText( QString::number( parm1.x_max     ) );
   le_ymin    ->setText( QString::number( parm1.y_min     ) );
   le_ymax    ->setText( QString::number( parm1.y_max     ) );
   le_zvalue  ->setText( QString::number( parm1.z_value   ) );
   le_regalpha->setText( QString::number( parm1.tr_alpha  ) );
   le_varcount->setText( QString::number( parm1.varcount  ) );
   le_grfiters->setText( QString::number( parm1.grf_iters ) );
   le_crpoints->setText( QString::number( parm1.creso_pts ) );
   le_mciters ->setText( QString::number( parm1.mc_iters  ) );
   ck_tinoise ->setChecked( ( parm1.noise_flag & 1 ) != 0 );
   ck_rinoise ->setChecked( ( parm1.noise_flag & 2 ) != 0 );
   ck_tregspec->setChecked( ( parm1.treg_flag  & 1 ) != 0 );
   ck_tregauto->setChecked( ( parm1.treg_flag  & 2 ) != 0 );
   cb_curvtype->setCurrentIndex( ixcurv );
   cb_xaxistyp->setCurrentIndex( cb_xaxistyp->findText( parm1.x_type    ) );
   cb_yaxistyp->setCurrentIndex( cb_yaxistyp->findText( parm1.y_type    ) );
   cb_zaxistyp->setCurrentIndex( cb_zaxistyp->findText( parm1.z_type    ) );
   cb_chnsel  ->setCurrentIndex( ixchns );
DbgLv(1) << "PC:SL-pg:  curv_type" << parm1.curv_type << "channel" << chan;
DbgLv(1) << "PC:SL-pg:   curvtype ndx" << cb_curvtype->currentIndex()
 << "chnsel ndx" << cb_chnsel->currentIndex();

 qDebug() << "In param_to_gui:  parm1.treg_flag -- " << parm1.treg_flag;
 
   pb_nextch  ->setEnabled( rowx < ( sl_chnsel.count() - 1 ) );
}

void US_AnaprofPanPCSA::apply_all_clicked( )
{
  DbgLv(1) << "PC:SL: APLALL_CLK";

  
  int active_curr_ind = active_items_pcsa.indexOf( cb_chnsel->currentIndex() );
  int chnx    = active_items_pcsa[ active_curr_ind ];

  qDebug() << "Current chan index -- " <<  active_curr_ind << chnx;

  US_AnaProfile* currProf  = &mainw->currProf;
  QVector< US_AnaProfile::AnaProfPCSA::ParmPCSA >* parms = &currProf->apPCSA.parms;
  int kchan       = currProf->pchans.count();
  int kparm       = currProf->apPCSA.parms.size();
  qDebug() << "Size of chans, parms -- " << kchan <<  kparm;

  //Save current chan parameters
  gui_to_parms( chnx );

  //Get current row parameters:
  US_AnaProfile::AnaProfPCSA::ParmPCSA parm_curr  = parms->at( chnx );

  //Replace params for all other channels with the current ones:
  for ( int i = 0; i < kparm; ++i  )
    {
      QString chan_g  = parms->at( i ).channel;
      currProf->apPCSA.parms.replace( i, parm_curr );
      currProf->apPCSA.parms[ i ].channel = chan_g;
    }
  

}
// Curve Type Selected
void US_AnaprofPanPCSA::curvtype_selected( int curx )
{
DbgLv(1) << "PC:SL: CTYPE_SEL" << curx;
}
// X Axis Selected
void US_AnaprofPanPCSA::xaxis_selected( int xaxx )
{
DbgLv(1) << "PC:SL: XAXIS_SEL" << xaxx;
}
// X Min Changed
void US_AnaprofPanPCSA::xmin_changed( )
{
DbgLv(1) << "PC:SL: XMIN_CHG";
}
// X Max Changed
void US_AnaprofPanPCSA::xmax_changed( )
{
DbgLv(1) << "PC:SL: XMAX_CHG";
}

//ALEXEY: New xyz validator
//void US_AnaprofPanPCSA::verify_xyz( const QString& text )
void US_AnaprofPanPCSA::verify_xyz(  )
{
  QObject* sobj       = sender();      // Sender object
  QString oname       = sobj->objectName();

  QString text;
  
  qDebug() << "QLineEdit oname -- " << oname;
  QLineEdit * curr_widget = NULL;

  QRegularExpression rx_double;

  
  if ( oname.contains("xmin") )
    {
      curr_widget = le_xmin;
      rx_double.setPattern("[+-]?\\d*\\.?\\d+");
    }
  if ( oname.contains("xmax") )
    {
      curr_widget = le_xmax;
      rx_double.setPattern("[+-]?\\d*\\.?\\d+");
    }
  if ( oname.contains("ymin") )
    {
      curr_widget = le_ymin;
      rx_double.setPattern("\\d*\\.?\\d+");
    }
  if ( oname.contains("ymax") )
    {
      curr_widget = le_ymax;
      rx_double.setPattern("\\d*\\.?\\d+");
    }
  if ( oname.contains("zvalue") )
    {
      curr_widget = le_zvalue;
      rx_double.setPattern("\\d*\\.?\\d+");
    }
  
  
  if ( curr_widget != NULL )
    {
      text = curr_widget->text();
      
      if ( !rx_double.match( text ).hasMatch() )
	{
	  QPalette *palette = new QPalette();
	  palette->setColor(QPalette::Text,Qt::white);
	  palette->setColor(QPalette::Base,Qt::red);
	  curr_widget->setPalette(*palette);

	  isErrorField[ oname ] = true;
	}
      else
	{
	  QPalette *palette = new QPalette();
	  palette->setColor(QPalette::Text,Qt::black);
	  palette->setColor(QPalette::Base,Qt::white);
	  curr_widget->setPalette(*palette);

	  isErrorField[ oname ] = false;

	  double x = text.toDouble();

	  //for xmin/xmax && y_min/y_max:
	  bind_min_max( oname, x );
	    
	}
    }
}

//Bind xmin/xmax or ymin/ymax
void US_AnaprofPanPCSA::bind_min_max( QString oname, double x )
{
  //x_min 
  if ( oname == "xmin" )
    {
      if ( x > 0 )
	{
	  if ( x < 0.1 )
	    {
	      le_xmin -> setText( QString::number( 0.1 ));
	      if ( le_xmax->text().toDouble() <= 0.1 )
		le_xmax -> setText( QString::number( 10 ));
	    }
	  else
	    {
	      if ( le_xmax->text().toDouble() < x )
		le_xmax -> setText( QString::number( x + 10 ));
	    }
	}

      if ( x < 0 )
	{
	  if ( x > -0.1 )
	    {
	      le_xmin -> setText( QString::number( -10 ));
	      le_xmax -> setText( QString::number( -0.1 ));
	    }
	  else
	    {
	      le_xmax -> setText( QString::number( -0.1 ));
	    }
	}
    }

  //x_max
  if ( oname == "xmax" )
    {
      if ( le_xmin->text().toDouble() > 0 )
	{
	  if ( x < le_xmin->text().toDouble() )
	    le_xmax -> setText( QString::number( le_xmin->text().toDouble() + 0.01 ));
	}
      if ( le_xmin->text().toDouble() < 0 )
	{
	  if ( x < le_xmin->text().toDouble() )
	    {
	      double new_xmax = le_xmin->text().toDouble() + 1;
	      if ( new_xmax < -0.1 ) 
		le_xmax -> setText( QString::number( new_xmax ));
	      else
		le_xmax -> setText( QString::number( -0.1 ));
	    }
	  else
	    {
	      if (  x > -0.1 )
		le_xmax -> setText( QString::number( -0.1 ));
	    }
		  
	}
    }

  //y_min
  if ( oname == "ymin" )
    {
      QString ytype =  cb_yaxistyp->currentText(  );

      //qDebug() << "In bind_min_max: ytype -- " << ytype;
      
      if ( ytype == "f/f0" ) 
	{
	  if ( le_ymin->text().toDouble() < 1.0 )
	    le_ymin -> setText( QString::number( 1 ) );
	}
    }

  //y_max
  if ( oname == "ymax" )
    {
      QString ytype =  cb_yaxistyp->currentText(  );
      
      if ( ytype == "f/f0" ) 
	{
	  if ( le_ymax->text().toDouble() < le_ymin->text().toDouble() )
	    le_ymax -> setText( QString::number( le_ymin->text().toDouble() + 0.01) );
	}
    }

  //z_value
  if ( oname == "zvalue" )
    {
      QString ztype =  cb_zaxistyp->currentText(  );
      qDebug() << "In bind_min_max: ztype -- " << ztype;
      
      if ( ztype == "f/f0" ) 
	{
	  if ( le_zvalue->text().toDouble() < 1.0 )
	    le_zvalue -> setText( QString::number( 1 ));
	}

      if ( ztype == "vbar" ) 
	{
	  if ( le_zvalue->text().toDouble() < 0 )
	    le_zvalue -> setText( QString::number( 0 ) );
	}
      
    }
  
}

//Check systax errors in the xyz fields
int US_AnaprofPanPCSA::check_syntax_xyz( void )
{
  int syntax_errors = 0;
  
  QMap<QString, bool>::iterator ri;
  for ( ri = isErrorField.begin(); ri != isErrorField.end(); ++ri )
    {
      if ( ri.value() )
	{
	  qDebug() << "Error for object name -- " << ri.key();
	  ++syntax_errors;
	}
    }

  return syntax_errors;
}


// Y Axis selected
void US_AnaprofPanPCSA::yaxis_selected( int yaxx )
{
  DbgLv(1) << "PC:SL: YAXIS_SEL" << yaxx << cb_yaxistyp->itemText( yaxx );
  QString ytype =  cb_yaxistyp->itemText( yaxx );

  if ( ytype == "f/f0" || ytype == "mw" )
    {
      if ( ytype == "f/f0" )
	{
	  //Default f/f0 range:
	  le_ymin -> setText( QString::number( 1 ));
	  le_ymax -> setText( QString::number( 4 ));
	}

      if ( ytype == "mw" )
	{
	  //Default mw range:
	  le_ymin -> setText( QString::number( 1 ));
	  le_ymax -> setText( QString::number( 1000 ));
	}
      
      int ind_z = cb_zaxistyp->findText("vbar");
      if ( ind_z != -1  )
	{
	  cb_zaxistyp -> setCurrentIndex( ind_z );
 
	  //default vbar: 0
	  le_zvalue -> setText( QString::number( 0 ));
	}
    }
  
  if ( ytype == "vbar" )
    {
      //Default vbar range:
      le_ymin -> setText( QString::number( 0.72 ));
      le_ymax -> setText( QString::number( 10   ));
      
      int ind_z = cb_zaxistyp->findText("f/f0");
      if ( ind_z != -1  )
	{
	  cb_zaxistyp -> setCurrentIndex( ind_z );

	  //default f/f0: 1
	  le_zvalue -> setText( QString::number( 1 ));
	}
    }
  
}
// Y Min changed
void US_AnaprofPanPCSA::ymin_changed( )
{
DbgLv(1) << "PC:SL: YMIN_CHG";
}
// Y Max changed
void US_AnaprofPanPCSA::ymax_changed( )
{
DbgLv(1) << "PC:SL: YMAX_CHG";
}
// Z Axis type selected
void US_AnaprofPanPCSA::zaxis_selected( int zaxx )
{
DbgLv(1) << "PC:SL: ZAXIS_SEL" << zaxx;
}
// Z Value changed
void US_AnaprofPanPCSA::zvalue_changed( )
{
DbgLv(1) << "PC:SL: ZVAL_CHG";
}
// Variations Count changed
void US_AnaprofPanPCSA::varcount_changed( )
{
DbgLv(1) << "PC:SL: VCNT_CHG";
}
// Grid Fit Iterations changed
void US_AnaprofPanPCSA::grfiters_changed( )
{
DbgLv(1) << "PC:SL: GFITER_CHG";
}
// Curve Resolution Points changed
void US_AnaprofPanPCSA::crpoints_changed( )
{
DbgLv(1) << "PC:SL: CRPTS_CHG";
}
// TI Noise checked
void US_AnaprofPanPCSA::tinoise_checked( bool chkd )
{
DbgLv(1) << "PC:SL: TNOI_CKD" << chkd;
}
// RI Noise checked
void US_AnaprofPanPCSA::rinoise_checked( bool chkd )
{
DbgLv(1) << "PC:SL: RNOI_CKD" << chkd;
}
// Regularization Type: On-Specified checked
void US_AnaprofPanPCSA::tregspec_checked( bool chkd )
{
DbgLv(1) << "PC:SL: TRSPEC_CKD" << chkd;
   if ( chkd )
   {  // On-Specified checked, so uncheck On-Auto
      ck_tregauto->setChecked( false );
   }
   // Alpha read-only except when On-Specified is checked
   us_setReadOnly( le_regalpha, !ck_tregspec->isChecked() );
}
// Regularization Type: On-Auto checked
void US_AnaprofPanPCSA::tregauto_checked( bool chkd )
{
DbgLv(1) << "PC:SL: TRAUTO_CKD" << chkd;
   if ( chkd )
   {  // On-Auto checked, so uncheck On-Specified
      ck_tregspec->setChecked( false );
   }
   // Alpha read-only except when On-Specified is checked
   us_setReadOnly( le_regalpha, !ck_tregspec->isChecked() );
}
// Regularization Alpha value changed
void US_AnaprofPanPCSA::alpha_changed( )
{
DbgLv(1) << "PC:SL: ALPHA_CHG";
}
// Monte-Carlo Iterations changed
void US_AnaprofPanPCSA::mciters_changed ( )
{
DbgLv(1) << "PC:SL: MCITER_CHG";
}

