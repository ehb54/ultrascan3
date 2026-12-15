#include "us_norm_profile.h"
#include "us_db_provider.h"
#include "us_license.h"
#include "us_license_t.h"
#include "us_load_auc.h"
#include "us_passwd.h"
#include "us_run_protocol.h"
#include "us_solution.h"
#include <QApplication>
#include <QFileInfo>

namespace
{
bool valid_abde_percentages( const QString& text, const QStringList& without_ranges )
{
   QJsonParseError error;
   const auto      document = QJsonDocument::fromJson( text.toUtf8(), &error );
   if ( error.error != QJsonParseError::NoError || !document.isObject() || document.object().isEmpty() )
   {
      return false;
   }
   const auto number = []( const QJsonValue& value )
   {
      bool         ok     = false;
      const double result = value.toString().toDouble( &ok );
      return ok && qIsFinite( result );
   };
   const auto ranges_valid = [&number]( const QJsonObject& ranges )
   {
      if ( ranges.isEmpty() )
      {
         return false;
      }
      for ( auto it = ranges.constBegin(); it != ranges.constEnd(); ++it )
      {
         if ( !number( it.value() ) )
         {
            return false;
         }
      }
      return true;
   };
   const auto channels = document.object();
   for ( auto it = channels.constBegin(); it != channels.constEnd(); ++it )
   {
      const auto channel = it.value().toObject();
      if ( !number( channel.value( "x_norm" ) ) || !number( channel.value( "meniscus" ) ) )
      {
         return false;
      }
      const auto percents = channel.value( "percents" ).toObject();
      if ( percents.isEmpty() )
      {
         if ( without_ranges.contains( it.key() ) && channel.value( "percents" ).isObject() )
         {
            continue;
         }
         return false;
      }
      if ( percents.constBegin().value().isObject() )
      {
         for ( auto sample = percents.constBegin(); sample != percents.constEnd(); ++sample )
         {
            if ( !ranges_valid( sample.value().toObject() ) )
            {
               return false;
            }
         }
      }
      else if ( !ranges_valid( percents ) )
      {
         return false;
      }
   }
   return true;
}
}

US_Norm_Profile::US_Norm_Profile( QString auto_mode ): US_Widgets()
{
    us_auto_mode = true;
    us_auto_mode_report = false;
    //this->protocol_details = protocol_details_p;
    
    setWindowTitle("Buoyancy Equilibrium Data Analysis");
    QPalette p = US_GuiSettings::frameColorDefault();
    setPalette( p );

    QLabel* lb_runinfo = us_label("Data Info");
    le_runinfo = us_lineedit("", 0, true);
    QHBoxLayout *runinfo_lyt = new QHBoxLayout();
    runinfo_lyt->addWidget(lb_runinfo);
    runinfo_lyt->addWidget(le_runinfo);

    QPushButton* pb_investigator = us_pushbutton( tr( "Select Investigator" ) );
//    connect( pb_investigator, SIGNAL( clicked() ), SLOT( sel_investigator() ) );
//    specs->addWidget( pb_investigator, s_row, 0 );

    if ( US_Settings::us_inv_level() < 1 )
       pb_investigator->setEnabled( false );

    
    int id = US_Settings::us_inv_ID();
    //int id = protocol_details[ "invID_passed" ].toInt();
    QString number  = ( id > 0 ) ?
                         QString::number( US_Settings::us_inv_ID() ) + ": "
                              : "";
    le_investigator = us_lineedit( number + US_Settings::us_inv_name(), -1, true );
    le_investigator->setMinimumWidth(150);
//    specs->addWidget( le_investigator, s_row++, 1, 1, 3 );
    QHBoxLayout *inv_lyt = new QHBoxLayout();
    inv_lyt->addWidget(pb_investigator);
    inv_lyt->addWidget(le_investigator);

    disk_controls = new US_Disk_DB_Controls;

    pb_load = us_pushbutton("Load Data");
    pb_reset = us_pushbutton("Reset Data");
    pb_save = us_pushbutton("Save");
    pb_close = us_pushbutton("Close");

    //chanels, next
    QLabel *lb_channList = us_banner("Channel Selection");
    QLabel *lb_chann = us_label("Channel");
    cb_chann      = us_comboBox();
    pb_next_chann = us_pushbutton("Next Channel");
    pb_prev_chann = us_pushbutton("Previous Channel");
    connect( cb_chann,  qOverload< int >( &QComboBox::currentIndexChanged ), 
	     this, &US_Norm_Profile::new_chann_auto );
    connect( pb_next_chann,   &QAbstractButton::clicked,
	     this, &US_Norm_Profile::next_chann_auto );
    connect( pb_prev_chann,   &QAbstractButton::clicked,
	     this, &US_Norm_Profile::prev_chann_auto );
    QGridLayout* chann_lyt = new QGridLayout();
    chann_lyt->addWidget(lb_chann,        0, 0, 1, 1);
    chann_lyt->addWidget(cb_chann,        0, 1, 1, 1);
    chann_lyt->addWidget(pb_prev_chann,   1, 0, 1, 1);
    chann_lyt->addWidget(pb_next_chann,   1, 1, 1, 1);
    
    QGridLayout* load_lyt = new QGridLayout();
    load_lyt->addWidget(pb_load,   0, 0, 1, 1);
    load_lyt->addWidget(pb_reset,  0, 1, 1, 1);
    load_lyt->addWidget(pb_close,       1, 0, 1, 1);
    load_lyt->addWidget(pb_save,        1, 1, 1, 1);

    QLabel *lb_inpList = us_banner("List of File(s)");
    lw_inpData = us_listwidget();

    QLabel *lb_selList = us_banner("Selected File(s)");
    lw_selData = us_listwidget();

    pb_rmItem = us_pushbutton("Remove Item");
    pb_cleanList = us_pushbutton("Clean List");

    ckb_xrange = new QCheckBox();
    QGridLayout *us_xrange = us_checkbox("Limit Radius",
                                                ckb_xrange);
    pb_pick_rp = us_pushbutton("Pick Two Points", false);

    ckb_norm_max = new QCheckBox();
    QGridLayout *us_norm_max = us_checkbox(" Normalize\n by Maximum",
                                         ckb_norm_max);
    pb_pick_norm = us_pushbutton("Pick a Point");

    QGridLayout *bottom_lyt = new QGridLayout();
    //bottom_lyt->addWidget(pb_rmItem,         0, 0, 1, 1);
    //bottom_lyt->addWidget(pb_cleanList,      0, 1, 1, 1);
    //bottom_lyt->addLayout(us_xrange,         1, 0, 1, 1);
    //bottom_lyt->addWidget(pb_pick_rp,        1, 1, 1, 1);
    bottom_lyt->addLayout(us_norm_max,       2, 0, 1, 1);
    bottom_lyt->addWidget(pb_pick_norm,      2, 1, 1, 1);

    //help && save btn
    int ihgt        = pb_pick_norm->height();
    QSpacerItem* spacer2 = new QSpacerItem( 10,25*ihgt, QSizePolicy::Expanding);
    bottom_lyt->addItem( spacer2,  3,  0, 1, 2 );

    QPushButton* pb_help   = us_pushbutton( tr( "Help" ) );
    pb_save_auto           = us_pushbutton( tr( "Save Profiles" ) );
    connect( pb_save_auto,  &QAbstractButton::clicked,
	     this, &US_Norm_Profile::save_auto );
    pb_save_auto->setEnabled(false);
    
    bottom_lyt->addWidget( pb_help,         4,   0, 1, 1 );
    bottom_lyt->addWidget( pb_save_auto,    4,   1, 1, 1 );

    ckb_rawData = new QCheckBox();
    QGridLayout *rawData_lyt = us_checkbox("Raw Data", ckb_rawData);
    ckb_rawData->setChecked(true);

    ckb_integral = new QCheckBox();
    QGridLayout *integral_lyt = us_checkbox("Integral", ckb_integral);
    ckb_integral->setChecked(true);

    ckb_norm = new QCheckBox();
    QGridLayout *norm_lyt = us_checkbox("Normalized", ckb_norm);
    ckb_norm->setChecked(true);

    ckb_legend = new QCheckBox();
    QGridLayout *legend_lyt = us_checkbox("Legend", ckb_legend);
    ckb_legend->setChecked(true);

    ckb_ranges = new QCheckBox();
    QGridLayout *ranges_lyt = us_checkbox("Ranges", ckb_ranges);
    ckb_ranges->setChecked(true);
    
    QHBoxLayout *intg_lyt = new QHBoxLayout();
    intg_lyt->addStretch(1);
    intg_lyt->addLayout(rawData_lyt);
    intg_lyt->addLayout(integral_lyt);
    intg_lyt->addLayout(norm_lyt);
    intg_lyt->addLayout(legend_lyt);
    intg_lyt->addLayout(ranges_lyt);
    intg_lyt->addStretch(1);

    usplot = new US_Plot( plot, tr( "" ),
                           tr( "Radius (in cm)" ), tr( "Absorbance" ),
                           true, "", "" );
    plot->setMinimumSize( 700, 400 );
    plot->enableAxis( QwtPlot::xBottom, true );
    plot->enableAxis( QwtPlot::yLeft  , true );
    //plot->enableAxis( QwtPlot::yRight  , true );
    plot->setCanvasBackground(QBrush(Qt::white));

    // Force US_Plot's lazily-created cross picker into existence now (it's
    // normally only built the first time zoom mode is toggled), then
    // darken its pen so the hover crosshair doesn't blend into the canvas.
    usplot->setZoomEnabled( false );
    if ( QwtPlotPicker* crossPicker = usplot->getPicker() )
    {
       crossPicker->setRubberBandPen( QPen( Qt::black ) );
       crossPicker->setTrackerPen  ( QPen( Qt::black ) );
    }

    QVBoxLayout* main_lyt = new QVBoxLayout();
    QHBoxLayout* body_lyt = new QHBoxLayout();
    QVBoxLayout* left_lyt = new QVBoxLayout();
    QVBoxLayout* right_lyt = new QVBoxLayout();

    left_lyt->addLayout(inv_lyt);
    //left_lyt->addLayout(disk_controls);
    left_lyt->addWidget(lb_channList);
    left_lyt->addLayout(chann_lyt);
    left_lyt->addLayout(load_lyt);
    left_lyt->addWidget(lb_inpList);
    left_lyt->addWidget(lw_inpData);
    left_lyt->addWidget(lb_selList);
    left_lyt->addWidget(lw_selData);
    left_lyt->addLayout(bottom_lyt);
    left_lyt->addStretch(1);

    right_lyt->addLayout(intg_lyt);
    right_lyt->addLayout(usplot);

    left_lyt->setContentsMargins( 1, 1, 1, 1);
    left_lyt->setSpacing(1);
    right_lyt->setContentsMargins( 1, 1, 1, 1);
    right_lyt->setSpacing(1);

    body_lyt->addLayout(left_lyt, 1);
    body_lyt->addLayout(right_lyt, 3);
    body_lyt->setContentsMargins( 1, 1, 1, 1);
    body_lyt->setSpacing(0);

    main_lyt->addLayout(runinfo_lyt);
    main_lyt->addLayout(body_lyt);
    main_lyt->setContentsMargins( 0, 0, 0, 0);
    main_lyt->setSpacing(0);
    this->setLayout(main_lyt);

    picker = new US_PlotPicker(plot);
    picker->setRubberBand  ( QwtPicker::VLineRubberBand );
    picker->setMousePattern( QwtEventPattern::MouseSelect1,
                              Qt::LeftButton, Qt::ControlModifier );
    picker->setRubberBandPen(QPen(Qt::black));
    picker->setTrackerPen(QPen(Qt::black));
    plotData();
    picker_state = XNONE;

    connect(pb_load, &QAbstractButton::clicked, this, &US_Norm_Profile::slt_loadAUC);
    connect(pb_close, &QAbstractButton::clicked, this, &QWidget::close);
    connect(pb_reset, &QAbstractButton::clicked, this, &US_Norm_Profile::slt_reset);
    connect(pb_save, &QAbstractButton::clicked, this, &US_Norm_Profile::slt_save);
    connect(lw_inpData, &QListWidget::itemDoubleClicked,
            this, &US_Norm_Profile::slt_addRmItem);
    connect(lw_inpData, &QListWidget::currentRowChanged, this, &US_Norm_Profile::slt_inItemSel);
    connect(lw_selData, &QListWidget::currentRowChanged, this, &US_Norm_Profile::slt_outItemSel);
    connect(pb_rmItem, &QAbstractButton::clicked, this, &US_Norm_Profile::slt_rmItem);
    connect(pb_cleanList, &QAbstractButton::clicked, this, &US_Norm_Profile::slt_cleanList);

    connect(pb_pick_rp, &QAbstractButton::clicked, this, &US_Norm_Profile::slt_pickRange);
    connect(pb_pick_norm, &QAbstractButton::clicked, this, &US_Norm_Profile::slt_pickPoint);
    //connect(pb_pick_norm, SIGNAL(clicked()), this, SLOT(slt_pickPoint_auto()));
    connect(ckb_xrange, US_CB_STATE_CHANGED, this, &US_Norm_Profile::slt_xrange);
    connect(ckb_legend, US_CB_STATE_CHANGED, this, &US_Norm_Profile::slt_legend);
    connect(ckb_integral, US_CB_STATE_CHANGED, this, &US_Norm_Profile::slt_integral);
    connect(ckb_norm, US_CB_STATE_CHANGED, this, &US_Norm_Profile::slt_norm);
    connect(ckb_rawData, US_CB_STATE_CHANGED, this, &US_Norm_Profile::slt_rawData);
    connect(ckb_norm_max, US_CB_STATE_CHANGED, this, &US_Norm_Profile::slt_norm_by_max);
    connect(ckb_ranges, US_CB_STATE_CHANGED, this, &US_Norm_Profile::slt_ranges);
    connect(picker, &US_PlotPicker::cMouseUp,
            this,   &US_Norm_Profile::slt_mouse);
    ckb_norm_max->setCheckState(Qt::Checked);

    //hide 
    pb_investigator ->hide();
    le_investigator ->hide();
    pb_load->hide();
    pb_reset->hide();
    pb_save->hide();
    pb_close->hide();
    pb_rmItem->hide();
    pb_cleanList->hide();
    ckb_xrange->hide();
    pb_pick_rp->hide();
    lb_inpList->hide(); 
    lw_inpData->hide(); 
    lb_selList->hide(); 
    lw_selData ->hide();
    
    //TEST: SWL, MWL
    // QMap<QString, QString> protocol_details;

    // //ABDE-MWL (CANADA-test)
    // protocol_details[ "invID_passed" ] = QString("2");
    // protocol_details[ "protocolName" ] = QString("GMP-test-ABDE-fromDisk");
    // protocol_details[ "aprofileguid" ] = QString("37a4c516-cf7f-4470-9102-8a98805c2cae");
    // protocol_details[ "filename" ]     = QString("AAV_GMP_test_030325-run2366-dataDiskRun-71");
    // protocol_details[ "analysisIDs"  ] = QString("");
    // protocol_details[ "expType" ]      = QString("ABDE");
    // protocol_details[ "dataSource" ]   = QString("dataDiskAUC");
    // protocol_details[ "statusID" ]     = QString("46");
    // protocol_details[ "autoflowID" ]   = QString("71");
    // //protocol_details["ssf_dir_name"]   = QString("/home/alexey/ultrascan/imports/SSF-AAV_GMP_test_030325-run2366-dataDiskRun-71");
    // /** When for REPORT: These next fields will be read from autoflowAnalysisABDE record: 
    // 	protocol_details["abde_etype"]     = QString("MWL");
    // 	protocol_details["directory_for_gmp"] = QString("");
    // 	protocol_details[ "baseline_corrections" ] = QString("");
    // 	protocol_details["filename_abde"]  = QString("SSF-AAV_GMP_test_030325-run2366-dataDiskRun-71");
    // 	protocol_details[ "channels_to_radial_ranges" ] = QString("2A:6.2-6.5,6.6-6.9;2B:5.8-7;4A:6.1-6.5,6.6-6.94;4B:6.25-6.55,6.65-7");
    // 	protocol_details[ "x_normalizations" ] = QString("");
    // /** plus info on x_norm form DB's JSON -- for MWL only**/

    // //ABDE-SWL (CANADA-test)
    // protocol_details[ "invID_passed" ] = QString("2");
    // protocol_details[ "protocolName" ] = QString("GMP-test-ABDE-Disk-SingleWVL");
    // protocol_details[ "aprofileguid" ] = QString("0a033cbb-8cc6-4efd-be99-81772f0c7d02");
    // protocol_details[ "filename" ]     = QString("McCue_AAVCsCl_25JAN25-run2255-dataDiskRun-72");
    // protocol_details[ "analysisIDs"  ] = QString("");
    // protocol_details[ "expType" ]      = QString("ABDE");
    // protocol_details[ "dataSource" ]   = QString("dataDiskAUC");
    // protocol_details[ "statusID" ]     = QString("47");
    // protocol_details[ "autoflowID" ]   = QString("72");
    // //protocol_details["ssf_dir_name"]   = QString("");
    // /** When for REPORT: These next fields will be read from autoflowAnalysisABDE record: 
    // 	protocol_details["abde_etype"]     = QString("SWL");
    // 	protocol_details["directory_for_gmp"] = QString("/home/alexey/ultrascan/results/McCue_AAVCsCl_25JAN25-run2255-dataDiskRun-72");
    // 	protocol_details[ "baseline_corrections" ] = QString("2A230:6.037,7.08,0.0175125,-0.034958");
    // 	protocol_details["filename_abde"]  = QString("McCue_AAVCsCl_25JAN25-run2255-dataDiskRun-72");
    // 	protocol_details[ "channels_to_radial_ranges" ] = QString("2A:6.2-6.5,6.6-6.9");
    // 	protocol_details[ "x_normalizations" ] = QString("");
    // /** plus info on x_norm form DB's JSON -- for MWL only**/
    
    // load_data_auto_report( protocol_details );     //<-- for REPORT
    //load_data_auto( protocol_details );             //<-- for ANALYSIS
    //END TEST
}


US_Norm_Profile::US_Norm_Profile(): US_Widgets()
{
    us_auto_mode = false;
    us_auto_mode_report = false;
    
    setWindowTitle("Buoyancy Equilibrium Data Analysis");
    QPalette p = US_GuiSettings::frameColorDefault();
    setPalette( p );

    QLabel* lb_runinfo = us_label("Data Info");
    le_runinfo = us_lineedit("", 0, true);
    QHBoxLayout *runinfo_lyt = new QHBoxLayout();
    runinfo_lyt->addWidget(lb_runinfo);
    runinfo_lyt->addWidget(le_runinfo);

    QPushButton* pb_investigator = us_pushbutton( tr( "Select Investigator" ) );
//    connect( pb_investigator, SIGNAL( clicked() ), SLOT( sel_investigator() ) );
//    specs->addWidget( pb_investigator, s_row, 0 );

    if ( US_Settings::us_inv_level() < 1 )
       pb_investigator->setEnabled( false );

    int id = US_Settings::us_inv_ID();
    QString number  = ( id > 0 ) ?
                         QString::number( US_Settings::us_inv_ID() ) + ": "
                              : "";
    le_investigator = us_lineedit( number + US_Settings::us_inv_name(), -1, true );
    le_investigator->setMinimumWidth(150);
//    specs->addWidget( le_investigator, s_row++, 1, 1, 3 );
    QHBoxLayout *inv_lyt = new QHBoxLayout();
    inv_lyt->addWidget(pb_investigator);
    inv_lyt->addWidget(le_investigator);

    disk_controls = new US_Disk_DB_Controls;

    pb_load = us_pushbutton("Load Data");
    pb_reset = us_pushbutton("Reset Data");
    pb_save = us_pushbutton("Save");
    pb_close = us_pushbutton("Close");

    QGridLayout* load_lyt = new QGridLayout();
    load_lyt->addWidget(pb_load,   0, 0, 1, 1);
    load_lyt->addWidget(pb_reset,  0, 1, 1, 1);
    load_lyt->addWidget(pb_close,       1, 0, 1, 1);
    load_lyt->addWidget(pb_save,        1, 1, 1, 1);

    QLabel *lb_inpList = us_banner("List of File(s)");
    lw_inpData = us_listwidget();

    QLabel *lb_selList = us_banner("Selected File(s)");
    lw_selData = us_listwidget();

    pb_rmItem = us_pushbutton("Remove Item");
    pb_cleanList = us_pushbutton("Clean List");

    ckb_xrange = new QCheckBox();
    QGridLayout *us_xrange = us_checkbox("Limit Radius",
                                                ckb_xrange);
    pb_pick_rp = us_pushbutton("Pick Two Points", false);

    ckb_norm_max = new QCheckBox();
    QGridLayout *us_norm_max = us_checkbox("Normalize by Maximum",
                                         ckb_norm_max);
    pb_pick_norm = us_pushbutton("Pick a Point");

    QGridLayout *bottom_lyt = new QGridLayout();
    bottom_lyt->addWidget(pb_rmItem,         0, 0, 1, 1);
    bottom_lyt->addWidget(pb_cleanList,      0, 1, 1, 1);
    bottom_lyt->addLayout(us_xrange,         1, 0, 1, 1);
    bottom_lyt->addWidget(pb_pick_rp,        1, 1, 1, 1);
    bottom_lyt->addLayout(us_norm_max,       2, 0, 1, 1);
    bottom_lyt->addWidget(pb_pick_norm,      2, 1, 1, 1);

    ckb_rawData = new QCheckBox();
    QGridLayout *rawData_lyt = us_checkbox("Raw Data", ckb_rawData);
    ckb_rawData->setChecked(true);

    ckb_integral = new QCheckBox();
    QGridLayout *integral_lyt = us_checkbox("Integral", ckb_integral);
    ckb_integral->setChecked(true);

    ckb_norm = new QCheckBox();
    QGridLayout *norm_lyt = us_checkbox("Normalized", ckb_norm);
    ckb_norm->setChecked(true);

    ckb_legend = new QCheckBox();
    QGridLayout *legend_lyt = us_checkbox("Legend", ckb_legend);
    ckb_legend->setChecked(true);

    QHBoxLayout *intg_lyt = new QHBoxLayout();
    intg_lyt->addStretch(1);
    intg_lyt->addLayout(rawData_lyt);
    intg_lyt->addLayout(integral_lyt);
    intg_lyt->addLayout(norm_lyt);
    intg_lyt->addLayout(legend_lyt);
    intg_lyt->addStretch(1);

    usplot = new US_Plot( plot, tr( "" ),
                           tr( "Radius (in cm)" ), tr( "Absorbance" ),
                           true, "", "" );
    plot->setMinimumSize( 700, 400 );
    plot->enableAxis( QwtPlot::xBottom, true );
    plot->enableAxis( QwtPlot::yLeft  , true );
    plot->setCanvasBackground(QBrush(Qt::white));

    // Force US_Plot's lazily-created cross picker into existence now (it's
    // normally only built the first time zoom mode is toggled), then
    // darken its pen so the hover crosshair doesn't blend into the canvas.
    usplot->setZoomEnabled( false );
    if ( QwtPlotPicker* crossPicker = usplot->getPicker() )
    {
       crossPicker->setRubberBandPen( QPen( Qt::black ) );
       crossPicker->setTrackerPen  ( QPen( Qt::black ) );
    }

    QVBoxLayout* main_lyt = new QVBoxLayout();
    QHBoxLayout* body_lyt = new QHBoxLayout();
    QVBoxLayout* left_lyt = new QVBoxLayout();
    QVBoxLayout* right_lyt = new QVBoxLayout();

    left_lyt->addLayout(inv_lyt);
    left_lyt->addLayout(disk_controls);
    left_lyt->addLayout(load_lyt);
    left_lyt->addWidget(lb_inpList);
    left_lyt->addWidget(lw_inpData);
    left_lyt->addWidget(lb_selList);
    left_lyt->addWidget(lw_selData);
    left_lyt->addLayout(bottom_lyt);
    left_lyt->addStretch(1);

    right_lyt->addLayout(intg_lyt);
    right_lyt->addLayout(usplot);

    left_lyt->setContentsMargins( 1, 1, 1, 1);
    left_lyt->setSpacing(1);
    right_lyt->setContentsMargins( 1, 1, 1, 1);
    right_lyt->setSpacing(1);

    body_lyt->addLayout(left_lyt, 1);
    body_lyt->addLayout(right_lyt, 3);
    body_lyt->setContentsMargins( 1, 1, 1, 1);
    body_lyt->setSpacing(0);

    main_lyt->addLayout(runinfo_lyt);
    main_lyt->addLayout(body_lyt);
    main_lyt->setContentsMargins( 0, 0, 0, 0);
    main_lyt->setSpacing(0);
    this->setLayout(main_lyt);

    picker = new US_PlotPicker(plot);
    picker->setRubberBand  ( QwtPicker::VLineRubberBand );
    picker->setMousePattern( QwtEventPattern::MouseSelect1,
                              Qt::LeftButton, Qt::ControlModifier );
    picker->setRubberBandPen(QPen(Qt::black));
    picker->setTrackerPen(QPen(Qt::black));
    plotData();
    picker_state = XNONE;

    connect(pb_load, &QAbstractButton::clicked, this, &US_Norm_Profile::slt_loadAUC);
    connect(pb_close, &QAbstractButton::clicked, this, &QWidget::close);
    connect(pb_reset, &QAbstractButton::clicked, this, &US_Norm_Profile::slt_reset);
    connect(pb_save, &QAbstractButton::clicked, this, &US_Norm_Profile::slt_save);
    connect(lw_inpData, &QListWidget::itemDoubleClicked,
            this, &US_Norm_Profile::slt_addRmItem);
    connect(lw_inpData, &QListWidget::currentRowChanged, this, &US_Norm_Profile::slt_inItemSel);
    connect(lw_selData, &QListWidget::currentRowChanged, this, &US_Norm_Profile::slt_outItemSel);
    connect(pb_rmItem, &QAbstractButton::clicked, this, &US_Norm_Profile::slt_rmItem);
    connect(pb_cleanList, &QAbstractButton::clicked, this, &US_Norm_Profile::slt_cleanList);

    connect(pb_pick_rp, &QAbstractButton::clicked, this, &US_Norm_Profile::slt_pickRange);
    connect(pb_pick_norm, &QAbstractButton::clicked, this, &US_Norm_Profile::slt_pickPoint);
    connect(ckb_xrange, US_CB_STATE_CHANGED, this, &US_Norm_Profile::slt_xrange);
    connect(ckb_legend, US_CB_STATE_CHANGED, this, &US_Norm_Profile::slt_legend);
    connect(ckb_integral, US_CB_STATE_CHANGED, this, &US_Norm_Profile::slt_integral);
    connect(ckb_norm, US_CB_STATE_CHANGED, this, &US_Norm_Profile::slt_norm);
    connect(ckb_rawData, US_CB_STATE_CHANGED, this, &US_Norm_Profile::slt_rawData);
    connect(ckb_norm_max, US_CB_STATE_CHANGED, this, &US_Norm_Profile::slt_norm_by_max);
    connect(picker, &US_PlotPicker::cMouseUp,
            this,   &US_Norm_Profile::slt_mouse);
    ckb_norm_max->setCheckState(Qt::Checked);
}



void US_Norm_Profile::slt_xrange(int state){
    QString qs = "QPushButton { background-color: %1 }";
    QColor color = US_GuiSettings::pushbColor().color(QPalette::Active, QPalette::Button);
    if (state == Qt::Checked){
        pb_pick_rp->setEnabled(true);
        if (x_min_picked == -1 && x_max_picked == -1) {
            pb_pick_rp->setStyleSheet(qs.arg("yellow"));
        } else {
            pb_pick_rp->setStyleSheet(qs.arg(color.name()));
        }
    }else{
        pb_pick_rp->setDisabled(true);
        pb_pick_rp->setStyleSheet(qs.arg(color.name()));
        enableWidgets(true);
    }
    selectData();
    return;
}

void US_Norm_Profile::slt_addRmItem(QListWidgetItem *item){
    QString text = item->text();
    int id = selFilenames.indexOf(text);
    if (id == -1){
        lw_selData->addItem(text);
        selFilenames.append(text);
        item->setForeground(Qt::red);
    } else {
        QListWidgetItem *selItem = lw_selData->item(id);
        delete selItem;
        selFilenames.removeAt(id);
        item->setForeground(Qt::black);
    }
    selectData();
}

void US_Norm_Profile::slt_rmItem(void){
    int row = lw_selData->currentRow();
    if (row < 0)
        return;
    int rowInp = filenames.indexOf(lw_selData->item(row)->text());
    lw_inpData->item(rowInp)->setForeground(Qt::black);
    selFilenames.removeAt(row);
    lw_selData->takeItem(row);
    selectData();
    if (lw_selData->count() == 0) {
        picker_state = XNONE;
    }
}

void US_Norm_Profile::slt_cleanList(void){
    picker_state = XNONE;
    for (int i = 0; i < lw_selData->count(); i++){
        int rowInp = filenames.indexOf(lw_selData->item(i)->text());
        lw_inpData->item(rowInp)->setForeground(Qt::black);
    }
    selFilenames.clear();
    lw_selData->clear();
    selectData();
}

void US_Norm_Profile::load_data_auto( QMap<QString,QString> & protocol_details )
{
  prot_details = protocol_details;
  slt_reset();
  data_per_channel. clear();
  data_per_channel_xnorm . clear();
  data_per_channel_meniscus. clear();
  data_per_channel_norm_cb. clear();
  data_per_channel_ranges_percents. clear();
  data_per_channel_ranges_percents_dna. clear();
  data_per_channel_ranges_percents_sample. clear();
  data_per_channel_processed. clear();
  data_per_channel_rmsd. clear();
  channels_ranges = protocol_details[ "channels_to_radial_ranges" ];
  abde_etype = protocol_details["abde_etype"];
  channels_rmsds = protocol_details["rmsds_for_gmp" ];
  slt_loadAUC_auto( protocol_details );
}

//for use in GMP REPORT
bool US_Norm_Profile::load_data_auto_report( QMap<QString, QString>& protocol_details )
{
  us_auto_mode_report = true;
  
  //Clean
  slt_reset();
  data_per_channel. clear();
  data_per_channel_xnorm . clear();
  data_per_channel_meniscus. clear();
  data_per_channel_norm_cb. clear();
  data_per_channel_ranges_percents. clear();
  data_per_channel_ranges_percents_dna. clear();
  data_per_channel_ranges_percents_sample. clear();
  data_per_channel_processed. clear();
  data_per_channel_rmsd. clear();
  data_per_channel_selected_signals. clear();
  
  //First, read autoflowAnalysisABDE record
  QMap<QString, QString> abde_analysis_parms =
    read_autoflowAnalysisABDE_record( protocol_details["autoflowID"] );

  qDebug() << "ABDE analysis PARMS: -- "
	   << abde_analysis_parms["ID"]
	   << abde_analysis_parms["etype"]
	   << abde_analysis_parms[ "xnorms_percents" ]
	   << abde_analysis_parms[ "filename_blc" ];

  const auto without_ranges = protocol_details.value( "abde_channels_without_ranges" ).split( ';' );
  if ( !valid_abde_percentages( abde_analysis_parms.value( "xnorms_percents" ), without_ranges ) )
  {
     return false;
  }
  QJsonParseError filename_error;
  const auto filename_document = QJsonDocument::fromJson( abde_analysis_parms.value( "filename_blc" ).toUtf8(), &filename_error );
  if ( filename_error.error != QJsonParseError::NoError || filename_document.object().value( "filename" ).toString().isEmpty() )
  {
     return false;
  }

  //parse respective JSONs
  parse_abde_analysis_jsons( abde_analysis_parms[ "xnorms_percents" ],
			     protocol_details,
			     data_per_channel_xnorm,
			     data_per_channel_norm_cb,
			     data_per_channel_ranges_percents_sample,
			     data_per_channel_rmsd,
			     data_per_channel_meniscus,
			     data_per_channel_selected_signals );

  parse_abde_analysis_jsons( abde_analysis_parms[ "filename_blc" ],
			     protocol_details,
			     data_per_channel_xnorm,
			     data_per_channel_norm_cb,
			     data_per_channel_ranges_percents_sample,
			     data_per_channel_rmsd,
			     data_per_channel_meniscus,
			     data_per_channel_selected_signals );
  
  //set some fields
  protocol_details["abde_etype"]     = abde_analysis_parms["etype"];
  prot_details = protocol_details;

  channels_ranges = protocol_details[ "channels_to_radial_ranges" ];
  abde_etype = protocol_details["abde_etype"];
  slt_loadAUC_auto_report( protocol_details );

  qDebug() << "[in load_for_REPORT]: us_auto_mode, abde_etype -- "
	   << us_auto_mode << abde_etype;

  if ( channList.isEmpty() )
  {
     return false;
  }
  for ( const auto& channel : channList )
  {
     if ( !without_ranges.contains( channel ) && data_per_channel_ranges_percents_sample.value( channel ).isEmpty() )
     {
        return false;
     }
  }
  emit pass_channels_info( channList );
  emit pass_rmsd_info( data_per_channel_rmsd );
  emit pass_menisc_info( data_per_channel_meniscus );
  emit pass_percents_info( data_per_channel_ranges_percents_sample );
  emit pass_selected_signals_info( data_per_channel_selected_signals );
  return true;
}

//return pointer to data_plot1
QwtPlot* US_Norm_Profile::rp_data_plot()
{
  return plot;
}

//Store the channel -> {analyte-label: pretty-description} map computed by the
//caller (US_ReporterGMP has DB/solution access to fetch analyte descriptions;
//this class only sees sanitized filename tokens as sample keys).
void US_Norm_Profile::set_channels_analytes_pretty_names( QMap< QString, QMap< QString, QString > >& chann_analytes_p )
{
  channs_analytes_pretty = chann_analytes_p;

  //load_data_auto_report() already auto-selected and drew the first channel
  //before this map could be built (it needs abde_channList, which only
  //becomes known as a result of that same load). Force a redraw of whatever
  //channel is currently on screen so its legend picks up the pretty names
  //too -- switching to any other channel afterward already redraws normally
  //via new_chann_auto(), so this only needs to cover the initial channel.
  if ( us_auto_mode && cb_chann->count() > 0 )
    plotData();
}

//Reduce a string to its lowercased letters/digits only, so that names which
//differ only by which separator characters (space, ':', '-', '(', ')', '/',
//'=', '_', ...) were substituted for filename-safety compare equal.
static QString us_norm_profile_normalize_for_match( const QString& s )
{
  QString out;
  out.reserve( s.size() );
  foreach ( QChar c, s )
    {
      if ( c.isLetterOrNumber() )
	out += c.toLower();
    }
  return out;
}

//Look up the human-readable analyte description matching a sanitized sample
//key for the given channel. Falls back to the sample key itself if no match.
QString US_Norm_Profile::prettify_sample_name( QString channame, QString sample_key )
{
  if ( !channs_analytes_pretty.contains( channame ) )
    return sample_key;

  QString target = us_norm_profile_normalize_for_match( sample_key );
  if ( target.isEmpty() )
    return sample_key;

  const QMap< QString, QString >& analytes = channs_analytes_pretty[ channame ];
  QMap< QString, QString >::const_iterator it;
  for ( it = analytes.begin(); it != analytes.end(); ++it )
    {
      if ( !it.key().startsWith( "Analyte #" ) )
	continue;   //skip the "Buffer:" entry -- not a sample

      if ( us_norm_profile_normalize_for_match( it.value() ) == target )
	return it.value();
    }
  return sample_key;   //no match -- fall back to the raw (sanitized) name
}

//At Save-Profiles time, let the user pick, per channel, which analyte
//signal(s) should appear in the Report's Integration Results section.
//Every checkbox defaults to checked, so a user who doesn't touch anything
//gets today's "show every signal" behavior. Uses data already gathered
//during this Analysis session (data_per_channel_ranges_percents_sample) --
//no extra DB round-trip needed.
bool US_Norm_Profile::show_signal_selection_dialog( QMap< QString, QStringList >& selected_signals )
{
  selected_signals.clear();

  QDialog dialog( this );
  dialog.setWindowTitle( tr( "Select Signals for Report" ) );

  QVBoxLayout* main_lyt = new QVBoxLayout( &dialog );

  QLabel* lb_instr = us_label( tr(
      "Select which analyte signal(s) should appear in the Report's "
      "\"Integration Results: Fraction of Total Concentration\" section, "
      "for each channel:" ) );
  lb_instr->setWordWrap( true );
  main_lyt->addWidget( lb_instr );

  QScrollArea* scroll = new QScrollArea( &dialog );
  scroll->setWidgetResizable( true );
  QWidget*     scroll_contents = new QWidget();
  QVBoxLayout* scroll_lyt      = new QVBoxLayout( scroll_contents );

  //channel -> {sample_key -> checkbox}, so we can read back what's checked
  //once the dialog is accepted.
  QMap< QString, QMap< QString, QCheckBox* > > chann_sample_ckbs;

  for ( int i = 0; i < channList.size(); ++i )
    {
      QString channame = channList[ i ];
      QStringList samples = data_per_channel_ranges_percents_sample[ channame ].keys();
      if ( samples.isEmpty() )
	continue;   //nothing computed yet for this channel -- nothing to pick

      QGroupBox*   gb     = new QGroupBox( tr( "Channel " ) + channame );
      QVBoxLayout* gb_lyt = new QVBoxLayout( gb );

      for ( int s = 0; s < samples.size(); ++s )
	{
	  QString sample_key   = samples[ s ];
	  QString display_name = prettify_sample_name( channame, sample_key );

	  QCheckBox* ckb = new QCheckBox( display_name );
	  ckb->setChecked( true );   //default: show every signal (today's behavior)
	  if ( samples.size() == 1 )
	    ckb->setEnabled( false );   //only one signal -- nothing to choose

	  gb_lyt->addWidget( ckb );
	  chann_sample_ckbs[ channame ][ sample_key ] = ckb;
	}

      scroll_lyt->addWidget( gb );
    }

  if ( chann_sample_ckbs.isEmpty() )
    return true;   //nothing to pick from -- proceed with an empty (="show all") selection

  scroll_lyt->addStretch();
  scroll_contents->setLayout( scroll_lyt );
  scroll->setWidget( scroll_contents );
  main_lyt->addWidget( scroll );

  QDialogButtonBox* btns = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel );
  connect( btns, &QDialogButtonBox::accepted, &dialog, &QDialog::accept );
  connect( btns, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );
  main_lyt->addWidget( btns );

  dialog.resize( 480, 480 );

  if ( dialog.exec() == QDialog::Rejected )
    return false;

  QMap< QString, QMap< QString, QCheckBox* > >::const_iterator ci;
  for ( ci = chann_sample_ckbs.begin(); ci != chann_sample_ckbs.end(); ++ci )
    {
      QString channame = ci.key();
      QMap< QString, QCheckBox* >::const_iterator cj;
      for ( cj = ci.value().begin(); cj != ci.value().end(); ++cj )
	{
	  if ( cj.value()->isChecked() )
	    selected_signals[ channame ] << cj.key();
	}
    }

  return true;
}

//ABDE: read all analytes (& possibly buffer) used in MWL-deconv. for one
//channel, out of an already-loaded run protocol. Shared static helper so
//every caller that needs a channel -> {"Analyte #1:":pretty, ...} map
//(this class, US_ReporterGMP, ...) goes through one implementation instead
//of keeping independent copies that can silently drift out of sync -- which
//is what previously left the Analysis-stage ABDE legends unprettified while
//the GMP-report ones were correct.
QMap< QString, QString > US_Norm_Profile::get_channels_analytes_mwl_abde(
        US_RunProtocol& proto, QString abde_channame )
{
  QMap< QString, QString > analytes_buffer_map;

  auto                     db = US_DBProvider::open();

  if ( db->lastErrno() != US_DB2::OK )
  {
     qDebug() << "[get_channels_analytes_mwl_abde] DB connection problem: " << db->lastError();
     return analytes_buffer_map;
  }

  for ( int ii = 0; ii < proto.rpRange.nranges; ii++ )
    {
      QString channel   = proto.rpRange.chrngs[ ii ].channel;
      QString channel_s = channel.split(",")[0].trimmed();
      channel_s.replace(" / ","");

      if ( channel_s == abde_channame )
	{
	  QList< double > all_wvls = proto.rpRange.chrngs[ ii ].wvlens;
	  int    nwavl      = all_wvls.count();
	  bool   buff_req   = proto.rpRange.chrngs[ ii ].abde_buffer_spectrum;
	  bool   mwl_deconv = proto.rpRange.chrngs[ ii ].abde_mwl_deconvolution;

	  if ( nwavl > 1 && mwl_deconv )
	    {
	      QString sol_id = proto.rpSolut.chsols[ii].sol_id;
	      US_Solution*   solution = new US_Solution;
	      int solutionID = sol_id.toInt();

	      int status = US_DB2::OK;
         status                = solution->readFromDB( solutionID, db.get() );
         // Error reporting
         if ( status == US_DB2::NO_BUFFER )
         {
            qDebug() << "[get_channels_analytes_mwl_abde] The buffer this "
                        "solution refers to was not found.";
            return analytes_buffer_map;
         }

         else if ( status == US_DB2::NO_ANALYTE )
         {
            qDebug() << "[get_channels_analytes_mwl_abde] One of the analytes "
                        "this solution refers to was not found.";
            return analytes_buffer_map;
         }

         else if ( status != US_DB2::OK )
         {
            qDebug() << "[get_channels_analytes_mwl_abde] DB error: " << db->lastError();
            return analytes_buffer_map;
         }
         //End of reading Solution:

         //Reading Analytes
         int num_analytes = solution->analyteInfo.size();
         for ( int i = 0; i < num_analytes; ++i )
         {
            US_Analyte analyte = solution->analyteInfo[i].analyte;
            QString    a_name  = analyte.description;

            QString    ana_name           = "Analyte #" + QString::number( i + 1 ) + ":";
            analytes_buffer_map[ana_name] = a_name;
         }

         //Reading Buffers
         if ( buff_req ) //only if buffer spectrum required
         {
            US_Buffer buffer = solution->buffer;
            QString   b_name = buffer.description;

            analytes_buffer_map["Buffer:"] = b_name;
         }
       }
   }
    }

  return analytes_buffer_map;
}

//For use in GMP REPORTing 
void US_Norm_Profile::slt_loadAUC_auto_report(QMap<QString,QString> & protocol_details)
{
  channList. clear();
  
  QVector< US_DataIO::RawData > allData;
  QStringList triples;
  QString workingDir;
  US_LoadAUC* dialog = new US_LoadAUC( false, protocol_details, allData, triples, workingDir );

  if (!us_auto_mode)
    if ( dialog->exec() == QDialog::Rejected )  return;
  
  QFileInfo finfo(workingDir);
  QString runid = finfo.baseName();
  QString dirname = finfo.dir().absolutePath();

  qDebug() << "workingDir, dirname, runid -- "
	   << workingDir << dirname << runid;
  qDebug() << "[in slt_loadAUC_auto_report() ], triples -- " << triples; 

  char chtype[ 3 ] = { 'R', 'A', '\0' };
  strncpy( chtype, allData[ 0 ].type, 2 );
  QString dataType = QString( chtype ).left( 2 );
  qDebug() << "Data type -- " << dataType;
  
  for (int i = 0; i < triples.size(); i++)
    {
      QStringList triple_n_list = triples[i].split(u'/');
      const QString channel       = triple_n_list[0].trimmed() + triple_n_list[1].trimmed();
      if ( !protocol_details.value( "abde_analyzed_channels" ).split( ';' ).contains( channel ) )
      {
         continue;
      }
      channList << channel;

      QStringList ccw = triples.at(i).split(u'/');
      US_DataIO::RawData rawData = allData.at(i);
      qDebug() << "RawData desc -- " << rawData.description;
      QString fn_for_plot_report = rawData.description;
      QStringList fn_for_plot_report_parts = fn_for_plot_report.split(" - ");
      QString fn_for_plot_report_parts_lastPart = fn_for_plot_report_parts.last(); // "AAV-DNA"

      // QString fn = tr("%1.%2.%3.%4.%5").arg(runid, dataType, ccw.at(0).trimmed(),
      // 					 ccw.at(1).trimmed(), ccw.at(2).trimmed());
      QString fn = tr("%1.%2.%3.%4.%5").arg(runid, dataType, ccw.at(0).trimmed(),
					 ccw.at(1).trimmed(), fn_for_plot_report_parts_lastPart);
      QString fp = tr("%1/%2.auc").arg(workingDir, fn);
      
      filenames << fn;
      filePaths << fp;
      lw_inpData->addItem(fn);
      xvalues << rawData.xvalues;
      yvalues << rawData.scanData.last().rvalues;
    }
  
  //clean chanlist
  channList. removeDuplicates();
  qDebug() << "filenames -- " << filenames;
  qDebug() << "filePaths -- " << filePaths;
  qDebug() << "channList -- " << channList;

  //emit pass_channels_info( channList );
  
  //debug
  for (int i=0; i<channList.size(); ++i )
    {
      //set all channs as "processed"
      data_per_channel_processed[ channList[i] ] = true;
      
      qDebug() << "channel, " << channList[i]
	       << ": data_per_channel_xnorm, data_per_channel_norm_cb, data_per_channel_rmsd, "
	       << " data_per_channel_ranges_percents, data_per_channel_meniscus -- "
	       << data_per_channel_xnorm[channList[i]]
	       << data_per_channel_norm_cb[channList[i]]
	       << data_per_channel_rmsd[channList[i]]
	       << data_per_channel_ranges_percents_sample[channList[i]]
	       << data_per_channel_meniscus[channList[i]];
	;
    }
  
  //Populate channels
  cb_chann -> addItems( channList );
  cb_chann->setCurrentIndex( 0 );
}

void US_Norm_Profile::slt_loadAUC_auto( QMap<QString,QString> & protocol_details)
{
  channList. clear();
  QString dirName;
  if ( abde_etype == "MWL" )
    dirName = protocol_details["ssf_dir_name"];
  else //SWL
    dirName = protocol_details["directory_for_gmp"];

  QStringList analyzed_channels;
  for ( const auto& entry : channels_ranges.split( ';' ) )
  {
     if ( entry.contains( ':' ) )
     {
        analyzed_channels << entry.section( ':', 0, 0 );
     }
  }

  QDir runDir( dirName );
  QStringList fileList = runDir.entryList(QStringList() << "*.auc", QDir::Files, QDir::Name);
  QStringList fPath;
  for (int i=0; i<fileList.size(); ++i )
    {
       const auto fields = fileList[i].split( '.' );
       if ( fields.size() < 5 )
       {
          continue;
       }
       const QString channel = fields[2] + fields[3];
       if ( !analyzed_channels.contains( channel ) )
       {
          continue;
       }
      fPath << dirName + "/" + fileList[i];
      channList << channel;
    }
  
  if (fPath.size() == 0)
    return;

  qDebug() << "fPath -- " << fPath;
  
  QStringList badFiles;
  for (int i = 0; i < fPath.size(); i++){
    if (filePaths.contains(fPath.at(i)))
      continue;
    US_DataIO::RawData rawData;
    int state = US_DataIO::readRawData(fPath.at(i), rawData);
    QFileInfo finfo = QFileInfo(fPath.at(i));
    if (state != US_DataIO::OK){
      badFiles << finfo.fileName();
      continue;
    }
    
    xvalues << rawData.xvalues;
    QString fname = finfo.fileName();
    fname.chop(4);
    filenames << fname;
    filePaths << fPath.at(i);
    lw_inpData->addItem(fname);
    yvalues << rawData.scanData.last().rvalues;
  }
  if (badFiles.size() != 0){
    QMessageBox::warning(this, "Error!",
			 "These files could not be loaded!\n" +
			 badFiles.join("\n"));
  }

  //clean chanlist
  channList. removeDuplicates();

  //read ePRofiles if non-MWL
  qDebug() << "in ABDE_norm: reading eProfiles BC-- "
	       << protocol_details[ "baseline_corrections" ];
  qDebug() << "in ABDE_norm: reading meniscus info -- "
	       << protocol_details[ "meniscus_info" ];
    
  //set x_norm to "-1" for each channel, and RMSDs
  QStringList channels_rmsds_l = channels_rmsds.split(";");

  for (int i=0; i<channList.size(); ++i )
    {
      data_per_channel_xnorm[channList[i]]   = -1;
      data_per_channel_norm_cb[channList[i]] = Qt::Checked; //2

      //set all channels as unprocessed
      data_per_channel_processed[ channList[i] ] = false;

      //also fill in the RMSD map: MWL-deconv.
      if ( abde_etype == "MWL" )
	{
	  for (int j=0; j<channels_rmsds_l.size(); ++j)
	    {
	      QStringList c_chan_rmsd = channels_rmsds_l[j].split(":");
	      QString c_chan_rmsd_channel =  c_chan_rmsd[0];
	      QString c_chan_rmsd_rmsd    =  c_chan_rmsd[1];
	      if ( c_chan_rmsd_channel == channList[i] )
		data_per_channel_rmsd[channList[i]] = c_chan_rmsd_rmsd.toDouble();
	    }
	}

      //and also, fill meniscus info per channel
      QStringList channels_menisc_l = protocol_details["meniscus_info"].split(",");
      for (int j=0; j<channels_menisc_l.size(); ++j)
	{
	  QStringList c_chan_menisc = channels_menisc_l[j].split(":");
	  QString c_chan_menisc_channel =  c_chan_menisc[0];
	  QString c_chan_menisc_menisc  =  c_chan_menisc[1];
	  if ( c_chan_menisc_channel == channList[i] )
	    data_per_channel_meniscus[channList[i]] = c_chan_menisc_menisc.toDouble();
	}
    }
  // //TEST
  // /* x_norm point for channel  "2A" ,  6.79865
  //    x_norm point for channel  "4A" ,  6.84741
  //    x_norm point for channel  "4B" ,  6.85515
  // */
  // data_per_channel_xnorm["2A"]   = 6.79865;
  // data_per_channel_xnorm["4A"]   = 6.84741;
  // data_per_channel_xnorm["4B"]   = 6.85515;
  // data_per_channel_norm_cb["2A"] = Qt::Unchecked;
  // data_per_channel_norm_cb["4A"] = Qt::Unchecked;
  // data_per_channel_norm_cb["4B"] = Qt::Unchecked;
  // //END TEST
  
  
  //Populate channels
  //channList. removeDuplicates();
  cb_chann -> addItems( channList );
  cb_chann->setCurrentIndex( 0 );
}

QString US_Norm_Profile::select_channel_public( int index )
{
  qDebug() << "[in select_channel_public()]: channame, index, abde_etype, us_auto_mode -- "
	   << cb_chann->itemText( index ) << index
	   << abde_etype <<  us_auto_mode;
  cb_chann->setCurrentIndex( index );

  emit pass_data_per_channel( data_per_channel );
  
  return cb_chann->itemText( index );
}

//[AUTO]go over channels
void US_Norm_Profile::new_chann_auto( int index )
{
  slt_cleanList();
  
  QString channame = cb_chann->itemText( index );
  qDebug() << "Index, ChannName: " << index << "," << channame;

  ckb_norm_max->setChecked( data_per_channel_norm_cb[ channame ] );

  for(int i=0; i<filenames.size(); ++i )
    {
      QStringList file_n_list = filenames[i].split(".");

      qDebug() << "file_n_list -- " << file_n_list;
      
      if ( channame.contains( file_n_list[2] ) &&
	   channame.contains( file_n_list[3] ) )
	{
	  qDebug() << " selecting file " << filenames[i];
	  lw_selData->addItem( filenames[i] );
	  selFilenames.append( filenames[i] );
	  //selectData();
	  selectData_auto();
	}
    }

  //set channels as processed
  data_per_channel_processed[ channame ] = true;
  
  //save btn
  pb_save_auto->setEnabled( areAllProcessed_auto() );
}

bool US_Norm_Profile::areAllProcessed_auto( void )
{
  bool all_processed = true;
  for (int i=0; i<channList.size(); ++i )
    {
      if ( !data_per_channel_processed[ channList[i] ])
	{
	  all_processed = false;
	  break;
	}
    }

  return all_processed;
}

bool US_Norm_Profile::areAllNormalized_auto( QString& msg )
{
  msg. clear();
  bool all_processed = true;
  for (int i=0; i<channList.size(); ++i )
    {
      if ( data_per_channel_xnorm[ channList[i] ] == -1 )
	{
	  msg += "WARNING: Distributions for some channel(s) are not normalized!";
	  msg += "\n\nThis will result in the non-normalized distributions in the GMP Report...";
	  all_processed = false;
	  break;
	}
    }

  return all_processed;
}

//[AUTO] next channel button
void US_Norm_Profile::next_chann_auto( void )
{
  int row = cb_chann->currentIndex() + 1;
  if ( (row + 1 ) <= cb_chann->count() )
    cb_chann->setCurrentIndex( row );
}

//[AUTO] prev channel button
void US_Norm_Profile::prev_chann_auto( void )
{
  int row = cb_chann->currentIndex() - 1;
  if ( row  >= 0 )
    cb_chann->setCurrentIndex( row );
}

void US_Norm_Profile::slt_loadAUC(){

   bool isLocal = ! disk_controls->db();
   if (! isLocal){
      QVector< US_DataIO::RawData > allData;
      QStringList triples;
      QString workingDir;
      US_LoadAUC* dialog = new US_LoadAUC( isLocal, allData, triples, workingDir );

      if ( dialog->exec() == QDialog::Rejected )  return;

      QFileInfo finfo(workingDir);
      QString runid = finfo.baseName();
      QString dirname = finfo.dir().absolutePath();

      for (int i = 0; i < triples.size(); i++){
         QStringList ccw = triples.at(i).split(u'/');
         US_DataIO::RawData rawData = allData.at(i);
         QString fn = tr("%1.%2.%3.%4").arg(runid, ccw.at(0).trimmed(),
                                            ccw.at(1).trimmed(), ccw.at(2).trimmed());
         QString fp = tr("%1.%2.auc").arg(dirname, fn);
         filenames << fn;
         filePaths << fp;
         lw_inpData->addItem(fn);
         xvalues << rawData.xvalues;
         yvalues << rawData.scanData.last().rvalues;
      }
   }else {
      QStringList fPath = QFileDialog::getOpenFileNames(this, tr("Open AUC File"),
                                                    US_Settings::importDir(),
                                                    tr(".auc (*.auc)"));
      if (fPath.size() == 0)
         return;

      QStringList badFiles;
      for (int i = 0; i < fPath.size(); i++){
         if (filePaths.contains(fPath.at(i)))
            continue;
         US_DataIO::RawData rawData;
         int state = US_DataIO::readRawData(fPath.at(i), rawData);
         QFileInfo finfo = QFileInfo(fPath.at(i));
         if (state != US_DataIO::OK){
           badFiles << finfo.fileName();
           continue;
         }

         xvalues << rawData.xvalues;
         QString fname = finfo.fileName();
         fname.chop(4);
         filenames << fname;
         filePaths << fPath.at(i);
         lw_inpData->addItem(fname);
         yvalues << rawData.scanData.last().rvalues;
      }
      if (badFiles.size() != 0){
      QMessageBox::warning(this, "Error!",
                              "These files could not be loaded!\n" +
                                  badFiles.join("\n"));
      }
   }
}

QMap<QString, QVector<double>> US_Norm_Profile::trapz(
                           QVector<double> xval, QVector<double> yval){
    QMap<QString, QVector<double>> out;
    QVector<double> yvalN;
    QVector<double> midxval;
    QVector<double> integral;
    QVector<double> integralN;

    const double *x = xval.data();
    const double *y = yval.data();
    int np = xval.size();
    double dx;
    double sum = 0;
    double maxY = -1e99;
    bool flag_pnorm = false;

    QString channame;
    
    if ( us_auto_mode )
      {
	channame = cb_chann->currentText(); 
	if (! ckb_norm_max->isChecked() && data_per_channel_xnorm[channame] > 0) {
	  flag_pnorm = true;
	}
      }
    else
      {
	if (! ckb_norm_max->isChecked() && x_norm > 0) {
	  flag_pnorm = true;
	}
      }

    for (int i = 1; i < np; i++){
        dx = x[i] - x[i - 1];
        sum += dx * ( y[i] + y[i - 1] ) * 0.5;
        integral << sum;
        midxval << 0.5 * (x[i] + x[i - 1]);
        maxY = qMax(maxY, y[i]);
    }

    double normY = 1;
    if ( us_auto_mode )
      {
	if (flag_pnorm && data_per_channel_xnorm[channame] <= x[0])
	  {
	    normY = y[0];
	  }
	else if (flag_pnorm && data_per_channel_xnorm[channame] >= x[np - 1])
	  {
	    normY = y[np - 1];
	  }
	else if (flag_pnorm && data_per_channel_xnorm[channame] > x[0] && data_per_channel_xnorm[channame] < x[np - 1])
	  {
	    for (int i = 1; i < np - 1; i++)
	      {
		if (x[i] >= data_per_channel_xnorm[channame])
		  {
		    normY = y[i];
		    break;
		  }
	      }
	  }
	else
	  {
	    normY = maxY;
	  }
      }
    else
      {
	if (flag_pnorm && x_norm <= x[0])
	  {
	    normY = y[0];
	  }
	else if (flag_pnorm && x_norm >= x[np - 1])
	  {
	    normY = y[np - 1];
	  }
	else if (flag_pnorm && x_norm > x[0] && x_norm < x[np - 1])
	  {
	    for (int i = 1; i < np - 1; i++)
	      {
		if (x[i] >= x_norm)
		  {
		    normY = y[i];
		    break;
		  }
	      }
	  }
	else
	  {
	    normY = maxY;
	  }
      }

    for (int i = 0; i < integral.size(); i++){
        integralN << integral.at(i) * 100 / sum;
        yvalN << yval.at(i) / normY;
    }
    yvalN << yval.last() / normY;
    out["midxval"] = midxval;
    out["yvaluesN"] = yvalN;
    out["integral"] = integral;
    out["integralN"] = integralN;
    return out;

}


QPair<int, int> US_Norm_Profile::getXlimit(QVector<double> xval_in,
                                           double xmin, double xmax){
    const double *xp = xval_in.data();
    int id1 = -1;
    int id2 = -1;
    int np = xval_in.size();
    for (int i = 0; i < np; i++){
        if (id1 == -1){
            if (xp[i] >= xmin){
                id1 = i;
            }
        } else {
            if (xp[i] >= xmax){
                id2 = i + 1;
                break;
            }
        }
    }
    if (id2 == -1){
        id2 = np;
    }
    QPair<int, int> pair;
    pair.first = id1;
    pair.second = id2 - id1;
    return pair;
}

void US_Norm_Profile::selectData(void){
    xvalues_sel.clear();
    yvalues_sel.clear();
    yvaluesN_sel.clear();
    integral_sel.clear();
    integralN_sel.clear();
    midxval_sel.clear();
    bool flag_limit = false;
    if (ckb_xrange->isChecked() && x_min_picked != -1 && x_max_picked != -1) {
        flag_limit = true;
    }
    QVector<int> inpIds;
    for (int i = 0; i < lw_selData->count(); i++){
        inpIds << filenames.indexOf(lw_selData->item(i)->text());
    }
    for (int i = 0; i < inpIds.size(); i++){
        int id = inpIds.at(i);
        if (flag_limit){
            QPair<int, int> pair= getXlimit(xvalues.at(id), x_min_picked, x_max_picked);
            xvalues_sel << xvalues.at(id).mid(pair.first, pair.second);
            yvalues_sel << yvalues.at(id).mid(pair.first, pair.second);
        } else {
            xvalues_sel << xvalues.at(id);
            yvalues_sel << yvalues.at(id);
        }

        QMap<QString, QVector<double>> trapzOut;
        trapzOut = trapz(xvalues_sel.last(), yvalues_sel.last());
        midxval_sel << trapzOut["midxval"];
        yvaluesN_sel << trapzOut["yvaluesN"];
        integral_sel << trapzOut["integral"];
        integralN_sel << trapzOut["integralN"];
    }
    plotData();
}

void US_Norm_Profile::selectData_auto(void){
    xvalues_sel.clear();
    yvalues_sel.clear();
    yvaluesN_sel.clear();
    integral_sel.clear();
    integralN_sel.clear();
    midxval_sel.clear();
    bool flag_limit = false;
    if (ckb_xrange->isChecked() && x_min_picked != -1 && x_max_picked != -1) {
        flag_limit = true;
    }
    QString channame = cb_chann->currentText();
    //data_per_channel_xnorm[ channame ] = x_norm;
    
    QVector<int> inpIds;
    for (int i = 0; i < lw_selData->count(); i++){
        inpIds << filenames.indexOf(lw_selData->item(i)->text());
	//get channame
	qDebug() << "in selectData_auto(): filename -- "
		 << lw_selData->item(i)->text();
	qDebug() << "current chann -- "
		 << channame;
    }
    for (int i = 0; i < inpIds.size(); i++){
        int id = inpIds.at(i);
	if ( abde_etype == "MWL" )
	  {
	    if (flag_limit){
	      QPair<int, int> pair= getXlimit(xvalues.at(id), x_min_picked, x_max_picked);
	      xvalues_sel << xvalues.at(id).mid(pair.first, pair.second);
	      yvalues_sel << yvalues.at(id).mid(pair.first, pair.second);
	    } else {
	      xvalues_sel << xvalues.at(id);
	      yvalues_sel << yvalues.at(id);
	    }
	  }
	else //SWL
	  {
	    //set x_min_picked, x_max_picked to data ranges in eProfile
	    double bl_slope  = 0;
	    double bl_interp = 0;
	    QString chann_blc = prot_details[ "baseline_corrections" ];
	    QStringList chann_blc_list = chann_blc.split(";");
	    qDebug() << "chann_blc_list -- " << chann_blc_list;
	    for (int bl=0; bl < chann_blc_list.size(); ++bl)
	      {
		QString chanblcinfo = chann_blc_list[bl];
		QString triple_name = chanblcinfo.split(":")[0];
		if ( triple_name.contains( channame ) )
		  {
		    QStringList edit_parms = chanblcinfo.split(":")[1].split(",");
		    x_min_picked = edit_parms[0].toDouble();
		    x_max_picked = edit_parms[1].toDouble();
		    bl_slope     = edit_parms[2].toDouble();
		    bl_interp    = edit_parms[3].toDouble();
		  }
	      }
	    
	    QPair<int, int> pair= getXlimit(xvalues.at(id), x_min_picked, x_max_picked);
	    xvalues_sel << xvalues.at(id).mid(pair.first, pair.second);
	    //yvalues_sel << yvalues.at(id).mid(pair.first, pair.second);
	    
	    //correct for base-lein first
	    QVector<double> yval_corrected;
	    for( int yv=0; yv<yvalues.at(id).size(); ++yv )
	      yval_corrected.push_back( yvalues.at(id)[yv] - (xvalues.at(id)[yv]*bl_slope + bl_interp));
	    
	    yvalues_sel << yval_corrected.mid(pair.first, pair.second);
	  }
	  

        QMap<QString, QVector<double>> trapzOut;
        trapzOut = trapz(xvalues_sel.last(), yvalues_sel.last());
        midxval_sel << trapzOut["midxval"];
        yvaluesN_sel << trapzOut["yvaluesN"];
        integral_sel << trapzOut["integral"];
        integralN_sel << trapzOut["integralN"];
    }
    //Add to qMap < channame, qMap < property, value> >;
    data_per_channel[ channame ]["midxval"]    = midxval_sel;
    data_per_channel[ channame ]["yvaluesN"]   = yvaluesN_sel;
    data_per_channel[ channame ]["integral"]   = integral_sel;
    data_per_channel[ channame ]["integralN"]  = integralN_sel;
    data_per_channel[ channame ]["xvalues"]    = xvalues_sel;
    data_per_channel[ channame ]["yvalues"]    = yvalues_sel;
        
    plotData();
}


void US_Norm_Profile::plotData(void){
    plot->detachItems(QwtPlotItem::Rtti_PlotItem, false);
    plot->enableAxis(QwtPlot::yRight, false);
    plot->enableAxis(QwtPlot::yLeft, false);

    QString channame;
    if (us_auto_mode)
      {
	channame = cb_chann->currentText();
	qDebug() << "in plotData(), channame -- " << channame;
      }
    
    if ( !us_auto_mode )
      {
	grid = us_grid(plot);
	QPen pen_mj = grid->majorPen();
	QPen pen_mn = grid->majorPen();
	pen_mj.setColor(Qt::black);
	pen_mn.setColor(Qt::black);
	grid->setMajorPen(pen_mj);
	grid->setMinorPen(pen_mn);
      }
    
    int tpncy = 255;
    QMap<QString, QColor> color;
    color["blue"]    = QColor(0  , 0  , 255, tpncy);
    color["orange"]  = QColor(255, 128, 0  , tpncy);
    color["green"]   = QColor(0  , 255, 0  , tpncy);
    color["cyan"]    = QColor(0  , 255, 255, tpncy);
    color["red"]     = QColor(255, 0  , 0  , tpncy);
    color["purple"]  = QColor(153, 51 , 255, tpncy);
    color["pink"]    = QColor(255, 0  , 255, tpncy);
    color["yellow"]  = QColor(200, 200, 0 , tpncy);
    color["black"]   = QColor(0  , 0  , 0  , 255);
    QVector<QColor> color_list;
    color_list <<  color["blue"] << color["orange"] << color["green"];
    color_list << color["cyan"] << color["red"] << color["purple"] ;
    color_list << color["pink"] << color["yellow"] << color["black"];
    int sz_clist = color_list.size();
    QPen pen = QPen(Qt::SolidPattern, 1, Qt::SolidLine, Qt::RoundCap, Qt::BevelJoin);
    pen.setWidth(2);

    QVector<Qt::PenStyle> penstyles_list;
    penstyles_list << Qt::DashLine << Qt::DotLine << Qt::DashDotLine << Qt::DashDotDotLine;

    //symbols
    QVector<QwtSymbol*> line_symbols;
    QwtSymbol *s_cross      = new QwtSymbol(QwtSymbol::Cross, QBrush(Qt::black), QPen(Qt::black), QSize(4, 4));
    QwtSymbol *s_xcross     = new QwtSymbol(QwtSymbol::XCross, QBrush(Qt::black), QPen(Qt::black), QSize(4, 4));
    QwtSymbol *s_hline      = new QwtSymbol(QwtSymbol::HLine, QBrush(Qt::black), QPen(Qt::black), QSize(4, 4));
    QwtSymbol *s_utriangle  = new QwtSymbol(QwtSymbol::UTriangle, QBrush(Qt::black), QPen(Qt::black), QSize(4, 4));
    QwtSymbol *s_dtriangle  = new QwtSymbol(QwtSymbol::DTriangle, QBrush(Qt::black), QPen(Qt::black), QSize(4, 4));
    line_symbols <<  s_cross << s_xcross << s_hline << s_utriangle << s_dtriangle;
    

    QwtText yTitle = plot->axisTitle(QwtPlot::yLeft);

    int nd = selFilenames.size();
    qDebug() << "[in plotData(): ] selFilenames -- " << selFilenames;
        
    bool plt_state = ckb_rawData->isChecked() || ckb_integral->isChecked();

    if (! plt_state || nd == 0){
        yTitle.setText("");
        plot->setAxisTitle(QwtPlot::yLeft, yTitle);
        plot->setAxisTitle(QwtPlot::yRight, yTitle);
        plot->replot();
        return;
    }

    const double *xp, *yp;
    QMap < QString, QVector<double>> xp_intN_sample, yp_intN_sample; 

    QVector<double> xp_intN_protein, yp_intN_protein;
    // QVector<double> xp_intN_dna, yp_intN_dna;

    double minX =  1e99;
    double maxX = -1e99;
    double minY =  1e99;
    double maxY = -1e99;

    double minY_global = minY;
    double maxY_global = maxY;

    if (ckb_rawData->isChecked()){
        bool norm = ckb_norm->isChecked();
        if (norm)
            yTitle.setText("Absorbance (normalized)");
        else
            yTitle.setText("Absorbance");

	if ( us_auto_mode )
	  {
	    plot->setAxisTitle(QwtPlot::yRight, yTitle);
	    plot->enableAxis(QwtPlot::yRight, true);
	  }
	else
	  {
	    plot->setAxisTitle(QwtPlot::yLeft, yTitle);
	    plot->enableAxis(QwtPlot::yLeft, true);
	  }
	
        for (int i = 0; i < nd; i++){
            int np = xvalues_sel.at(i).size();
            xp = xvalues_sel.at(i).data();
            pen.setColor(color_list.at(i % sz_clist));
	    
            //QString legend = tr("(D)_") + selFilenames.at(i);
	    QString legend;
	    if ( us_auto_mode )
	      {
		QString f_name   = selFilenames.at(i);
		qDebug() << "f_name -- " << f_name;
		QString afterDot = f_name.section('.', -1);
		qDebug() << "afterDot -- " << afterDot;
		int idx = afterDot.lastIndexOf('_');
		QString result_analyte = afterDot.left(idx); // e.g. "AAV-DNA"
		qDebug() << "result_analyte -- " << result_analyte;
		

		if ( us_auto_mode_report )
		  result_analyte = afterDot;

		if (abde_etype == "MWL")
		  {
		    /**
		    if ( selFilenames.at(i). contains("_002") ||
			 selFilenames.at(i). contains(".002") ||
			 selFilenames.at(i). endsWith(".2")   ||
			 selFilenames.at(i). contains("protein", Qt::CaseInsensitive) ||
			 selFilenames.at(i). contains("prot", Qt::CaseInsensitive) )
		      {
			legend = tr("(D)_") + channame + "-protein";
			//pen.setColor("red");
			pen.setColor("magenta");
		      }
		    else if ( selFilenames.at(i). contains("_001") ||
			      selFilenames.at(i). contains(".001") ||
			      selFilenames.at(i). endsWith(".1")   ||
			      selFilenames.at(i). contains("dna", Qt::CaseInsensitive) )
		      {
			legend = tr("(D)_") + channame + "-DNA";
			//pen.setColor("blue");
			pen.setColor("cyan");
		      }
		    else
		    **/
		    legend = tr("(D)_") + channame + ": " + prettify_sample_name( channame, result_analyte );
		  }
		else // SWL
		  {
		    legend = tr("(D)_") + channame;
		    pen.setColor("cyan");
		  }
	      }
	    else
	      legend = tr("(D)_") + selFilenames.at(i);

	    if (norm)
	      {
		if ( us_auto_mode )
		  yp = data_per_channel[ channame ]["yvaluesN"].at(i).data();
		else
		  yp = yvaluesN_sel.at(i).data();
	      }
	    else
	      yp = yvalues_sel.at(i).data();
            QwtPlotCurve* curve = us_curve(plot, legend);

	    if ( us_auto_mode )
	      {
		curve->setYAxis(QwtPlot::yRight);
		// if ( ckb_integral->isChecked() )
		//   curve->setItemAttribute( QwtPlotItem::Legend, false );
	      }
	    
            curve->setPen(pen);
            curve->setSamples(xp, yp, np);

            for (int j = 0; j < np; j++){
                minX = qMin(minX, xp[j]);
                maxX = qMax(maxX, xp[j]);
                minY = qMin(minY, yp[j]);
                maxY = qMax(maxY, yp[j]);
            }
        }
        double dy = (maxY - minY) * 0.05;
	
	if ( us_auto_mode )
	  plot->setAxisScale( QwtPlot::yRight, minY - dy, maxY + dy);
	else
	  plot->setAxisScale( QwtPlot::yLeft, minY - dy, maxY + dy);

	minY_global = minY;
	maxY_global = maxY;

	qDebug() << "[plotting rawData: minY_global, maxY_global ] -- "
		 << minY_global << maxY_global;
    }

    minY =  1e99;
    maxY = -1e99;

    if (ckb_integral->isChecked())
      {
	bool norm = ckb_norm->isChecked();
        if (norm)
	  yTitle.setText("Integral (%)");
        else
	  yTitle.setText("Integral");
	
	if ( us_auto_mode )
	  {
	    plot->setAxisTitle(QwtPlot::yLeft, yTitle);
	    plot->enableAxis(QwtPlot::yLeft, true);
	  }
	else
	  {
	    if (ckb_rawData->isChecked()){
	      plot->setAxisTitle(QwtPlot::yRight, yTitle);
	      plot->enableAxis(QwtPlot::yRight, true);
	    }
	    else {
	      plot->setAxisTitle(QwtPlot::yLeft, yTitle);
	      plot->enableAxis(QwtPlot::yLeft, true);
	    }
	  }
	
        for (int i = 0; i < nd; i++)
	  {
	    int np;
	    if ( us_auto_mode )
	      {
		np = data_per_channel[ channame ]["midxval"].at(i).size();
		xp = data_per_channel[ channame ]["midxval"].at(i).data();
	      }
	    else
	      {
		np = midxval_sel.at(i).size();
		xp = midxval_sel.at(i).data();
	      }
	    
	    pen.setColor(color_list.at(i % sz_clist));
	    
	    QString legend;
	    
	    if ( us_auto_mode )
	      {
		if (abde_etype == "MWL")
		  {
		    QString f_name   = selFilenames.at(i);
		    qDebug() << "[int]f_name -- " << f_name;
		    QString afterDot = f_name.section('.', -1);
		    qDebug() << "[int]afterDot -- " << afterDot;
		    int idx = afterDot.lastIndexOf('_');
		    QString result_analyte = afterDot.left(idx); // e.g. "AAV-DNA"
		    qDebug() << "[int]result_analyte -- " << result_analyte;

		    if ( us_auto_mode_report )
		      result_analyte = afterDot;
	    
		    /**
		    if ( selFilenames.at(i). contains("_002") ||
			 selFilenames.at(i). contains(".002") ||
			 selFilenames.at(i). endsWith(".2")   ||
			 selFilenames.at(i). contains("protein", Qt::CaseInsensitive) ||
			 selFilenames.at(i). contains("prot", Qt::CaseInsensitive))
		      {
			legend = tr("(I)_") + channame + "-protein";
			pen.setColor("red");
						
			xp_intN_protein = data_per_channel[ channame ]["midxval"][i];
			yp_intN_protein = data_per_channel[ channame ]["integralN"][i];
			//qDebug() << "yp_intN_protein, size() " << yp_intN_protein << ", size: " << yp_intN_protein.size();
		      }
		    else if ( selFilenames.at(i). contains("_001") ||
			      selFilenames.at(i). contains(".001") ||
			      selFilenames.at(i). endsWith(".1")   ||
			      selFilenames.at(i). contains("dna", Qt::CaseInsensitive) )
		      {
			legend = tr("(I)_") + channame + "-DNA";
			pen.setColor("blue");

			xp_intN_dna = data_per_channel[ channame ]["midxval"][i];
			yp_intN_dna = data_per_channel[ channame ]["integralN"][i];
		      }
		    else
		    ***/
		    legend = tr("(I)_") + channame + ": " + prettify_sample_name( channame, result_analyte );
		    xp_intN_sample[ result_analyte ] = data_per_channel[ channame ]["midxval"][i];
		    yp_intN_sample[ result_analyte ] = data_per_channel[ channame ]["integralN"][i];
			
		  }
		else //SWL or other
		  {
		    xp_intN_protein = data_per_channel[ channame ]["midxval"][i];
		    yp_intN_protein = data_per_channel[ channame ]["integralN"][i];
          xp_intN_sample["Sample"] = xp_intN_protein;
          yp_intN_sample["Sample"] = yp_intN_protein;
          legend                   = tr( "(I)_" ) + channame;
          pen.setColor( "darkBlue" );
        }
         }
         else
         {
            legend = tr( "(I)_" ) + selFilenames.at( i );
         }

            if (ckb_norm->isChecked())
	      {
		if ( us_auto_mode )
		  yp = data_per_channel[ channame ]["integralN"].at(i).data();
		else
		  yp = integralN_sel.at(i).data();
	      }
            else
	      {
		if ( us_auto_mode )
		  yp = data_per_channel[ channame ]["integral"].at(i).data();
		else
		  yp = integral_sel.at(i).data();
	      }
            QwtPlotCurve* curve = us_curve(plot, legend);

	    if ( us_auto_mode )
	      curve->setYAxis(QwtPlot::yLeft);
	    else
	      {
		if (ckb_rawData->isChecked())
		  curve->setYAxis(QwtPlot::yRight);
	      }
	    
	    curve->setPen(pen);
            curve->setSamples(xp, yp, np);

            for (int j = 0; j < np; j++){
                minX = qMin(minX, xp[j]);
                maxX = qMax(maxX, xp[j]);
                minY = qMin(minY, yp[j]);
                maxY = qMax(maxY, yp[j]);
            }
	  }

        double dy = (maxY - minY) * 0.05;

	if ( us_auto_mode ) 
	  {
	    plot->setAxisScale( QwtPlot::yLeft, minY - dy, maxY + dy);
	  }
	else
	  {
	    if (ckb_rawData->isChecked()){
	      plot->setAxisScale( QwtPlot::yRight, minY - dy, maxY + dy);
	    }
	    else {
	      plot->setAxisScale( QwtPlot::yLeft, minY - dy, maxY + dy);
	    }
	  }
	
	minY_global = minY;
	maxY_global = maxY;

	qDebug() << "[plotting Integral: minY_global, maxY_global ] -- "
		 << minY_global << maxY_global;
      } //end of in ckb_integral is Checked!!!
    
    //if [AUTO-ABDE] mode, add ranges
    if ( us_auto_mode && ckb_ranges->isChecked() )
      {
	QStringList c_ranges;
	QString channame = cb_chann->currentText();
	//e.g. "2A:6.2-6.5;2B:5.8-7;4A:6.1-6.5;4B:6.1-6.5"
	QString chann_ranges = channels_ranges;
	QStringList chann_ranges_l = chann_ranges.split(";");
	for (int i=0; i<chann_ranges_l.size(); ++i)
	  {
	    QString chann_ranges_c = chann_ranges_l[i];
	    QStringList chann_ranges_c_l = chann_ranges_c.split(":");
	    if ( chann_ranges_c_l[0] == channame )
	      {
            qDebug() << "channel " << channame << ", has range(s): " << chann_ranges_c_l.value( 1 );
            qDebug() << "List -- " << chann_ranges_c_l.value( 1 ).split( "," );
            if ( !chann_ranges_c_l.value( 1 ).isEmpty() )
            {
               c_ranges = chann_ranges_c_l[1].split( "," );
            }
            break;
         }
     }

     for ( int i = 0; i < c_ranges.size(); ++i )
     {
        QString point1_s = c_ranges[i].split( "-" )[0];
        QString point2_s = c_ranges[i].split( "-" )[1];
        double  point1   = point1_s.toDouble();
        double  point2   = point2_s.toDouble();

        // find intercection of point1 & 2 with the 'yp_intN_protein'
        // use xp_intN_protein as index
        // yp_intN_protein = data_per_channel[ channame ]["integralN"].at(i).data();
        if ( !us_auto_mode_report )
        {
           QStringList samples_list = xp_intN_sample.keys();
           for ( int sl = 0; sl < samples_list.size(); ++sl )
           {
              QString c_sample = samples_list[sl];
              find_percent_from_range( channame, c_sample, point1_s, point2_s, xp_intN_sample[c_sample], yp_intN_sample[c_sample] );
           }
           //find_percent_from_range( channame, "protein", point1_s, point2_s, xp_intN_protein, yp_intN_protein );
           //find_percent_from_range( channame, "dna", point1_s, point2_s, xp_intN_dna, yp_intN_dna );
        }

        QwtPlotCurve* v_line_peak1;
        double        r1[2];
        r1[0] = point1;
        r1[1] = point1;

        QwtPlotCurve* v_line_peak2;
        double        r2[2];
        r2[0] = point2;
        r2[1] = point2;

        QwtScaleDiv* y_axis = (QwtScaleDiv*) &( plot->axisScaleDiv( QwtPlot::yLeft ) );

        double       padding = ( y_axis->upperBound() - y_axis->lowerBound() ) / 30.0;

        qDebug() << "In Plotting ranges: y_axis->upperBound(), y_axis->lowerBound(), padding --- " << y_axis->upperBound()
                 << y_axis->lowerBound() << padding;
        qDebug() << "In Plotting ranges: maxY, minY ---  " << maxY << minY;
        qDebug() << "In Plotting ranges: maxY_global, minY_global ---  " << maxY_global << minY_global;

        double v[2];
        // v [ 0 ] = y_axis->upperBound() - padding;
        // v [ 1 ] = y_axis->lowerBound();// + padding;

        double dy = ( maxY_global - minY_global ) * 0.05;

        if ( ckb_integral->isChecked() )
        {
           v[0] = maxY_global; // + dy;
           v[1] = minY_global; // - dy;
        }
        else
        {
           v[0] = y_axis->upperBound() - padding;
           v[1] = y_axis->lowerBound() + padding;
        }

        //[TEST]get new samples
        QVector<double> x_vals_1( 60, point1 );
        QVector<double> x_vals_2( 60, point2 );
        QVector<double> y_vals_1, y_vals_2;
        double          delta_v = ( v[0] - v[1] ) / double( x_vals_1.size() );
        for ( int x1 = 0; x1 < x_vals_1.size(); ++x1 )
        {
           double c_val = v[1] + x1 * delta_v;
           y_vals_1.push_back( c_val );
           y_vals_2.push_back( c_val );
        }


        QString vline_name1 = "Low " + QString::number( i );
        QString vline_name2 = "High " + QString::number( i );

        // int color_index = i;
        // while ( color_index >= sz_clist )
        //   color_index -= sz_clist;

        // QPen pen1 = QPen( QBrush( color_list[ color_index ] ), 2.0, Qt::DotLine );
        // pen1.setColor("black");
        // int style_num = 0;
        // if ( i < penstyles_list.size() )
        //   style_num = i;
        // pen1.setStyle(penstyles_list[ style_num ]);
        QPen    pen1;
        pen1.setColor( Qt::black );
        pen1.setWidth( 1 );
        pen1.setStyle( Qt::NoPen );
        //pen1.setStyle(Qt::SolidLine);

        int symbol_number = 0;
        if ( i < line_symbols.size() )
        {
           symbol_number = i;
        }

        v_line_peak1 = us_curve( plot, vline_name1 );
        //v_line_peak1 ->setSamples( r1, v, 2 );
        v_line_peak1->setSamples( x_vals_1, y_vals_1 );

        v_line_peak2 = us_curve( plot, vline_name2 );
        //v_line_peak2 ->setSamples( r2, v, 2 );
        v_line_peak2->setSamples( x_vals_2, y_vals_2 );

        v_line_peak1->setPen( pen1 );
        v_line_peak2->setPen( pen1 );
        v_line_peak1->setRenderHint( QwtPlotCurve::RenderAntialiased, true );
        v_line_peak2->setRenderHint( QwtPlotCurve::RenderAntialiased, true );
        v_line_peak1->setSymbol( line_symbols[symbol_number] );
        v_line_peak2->setSymbol( line_symbols[symbol_number] );

        v_line_peak1->setItemAttribute( QwtPlotItem::Legend, false );
        v_line_peak2->setItemAttribute( QwtPlotItem::Legend, false );

        qDebug() << "Finish plotting vertical ranges";
     }
     //plot->replot();
      }

    if (ckb_legend->isChecked())
      {
	QwtLegend* legend = new QwtLegend();
	legend->setFrameStyle( QFrame::Box | QFrame::Sunken );
	plot->insertLegend( legend, QwtPlot::BottomLegend   );
      }
    else
      {
        plot->insertLegend( NULL, QwtPlot::BottomLegend );
      }
    
    double dx = (maxX - minX) * 0.05;
    plot->setAxisScale( QwtPlot::xBottom, minX - dx, maxX + dx);
    plot->replot();
}

void US_Norm_Profile::find_percent_from_range( QString channame, QString sample, QString point1_s, QString point2_s,
					       QVector< double> xp_intN_sample, QVector<double> yp_intN_sample )
{
  QString range = point1_s + "-" + point2_s;
  double p1 = point1_s.toDouble();
  double p2 = point2_s.toDouble();
  int p1_ind=0, p2_ind=0;

  qDebug() << "p1, p2 -- " << p1 << p2;
  //qDebug() << "[in find_percent_from_range() ] xp_intN_sample, size() " << xp_intN_sample << ", size: " << xp_intN_sample.size();
  for (int i=0; i<xp_intN_sample.size(); ++i )
    {
      if ( xp_intN_sample[i] <= p1 )
	p1_ind = i;
    }
  
  for (int i=0; i<xp_intN_sample.size(); ++i )
    {
      if ( xp_intN_sample[i] <= p2 )
	p2_ind = i;
    }
  qDebug() << "p1_ind " << p1_ind << ", y-value: " << yp_intN_sample[p1_ind];
  qDebug() << "p2_ind " << p2_ind << ", y-value: " << yp_intN_sample[p2_ind];
  
  // if ( sample == "protein" )
  //   data_per_channel_ranges_percents[ channame ][ range ] = double(yp_intN_sample[p2_ind] - yp_intN_sample[p1_ind]);
  // else if ( sample == "dna" )
  //   data_per_channel_ranges_percents_dna[ channame ][ range ] = double(yp_intN_sample[p2_ind] - yp_intN_sample[p1_ind]);
  // else
  //   qDebug() << "Sample type does not exists...";

  data_per_channel_ranges_percents_sample[ channame ][ sample ][ range ] = double(yp_intN_sample[p2_ind] - yp_intN_sample[p1_ind]);

  qDebug() << "sample " << sample <<  ", channel " << channame << ", range " << range << ", percent: "
	       <<  double(yp_intN_sample[p2_ind] - yp_intN_sample[p1_ind]);
}

void US_Norm_Profile::slt_legend(int state) {

    if (state == Qt::Checked) {
        QwtLegend* legend = new QwtLegend();
        legend->setFrameStyle( QFrame::Box | QFrame::Sunken );
        plot->insertLegend( legend, QwtPlot::BottomLegend   );
    } else {
        plot->insertLegend( NULL, QwtPlot::BottomLegend );
    }
    plot->replot();
}

void US_Norm_Profile::slt_ranges(int) {
    plotData();
}

void US_Norm_Profile::slt_rawData(int) {
    plotData();
}

void US_Norm_Profile::slt_integral(int) {
    plotData();
}

void US_Norm_Profile::slt_norm(int) {
  qDebug() << "ckb_ranges() checked ? " << ckb_ranges->isChecked();
    plotData();
}

void US_Norm_Profile::slt_pickRange(){
    x_min_picked = -1;
    x_max_picked = -1;
    if (selFilenames.size() == 0) return;
    if (picker_state == XNORM) return;

    picker_state = XRANGE;
    pb_pick_rp->setStyleSheet("QPushButton { background-color: red }");
    selectData();
    enableWidgets(false);
}

void US_Norm_Profile::slt_pickPoint() {
    if (selFilenames.size() == 0)  return;
    if (picker_state == XRANGE) return;
    pb_pick_norm->setStyleSheet("QPushButton { background-color: red }");
    if( us_auto_mode ) 
      selectData_auto();
    else
      selectData();
    enableWidgets(false);
    picker_state = XNORM;
}

// void US_Norm_Profile::slt_pickPoint_auto() {
//   qDebug() << "in slt_pickPoint_auto(): selFilenames -- "
// 	   << selFilenames;
//     if (selFilenames.size() == 0)  return;
//     // if (picker_state == XRANGE) return;
//     pb_pick_norm->setStyleSheet("QPushButton { background-color: red }");
//     selectData();
//     enableWidgets(false);
//     picker_state = XNORM;
// }


void US_Norm_Profile::slt_mouse(const QPointF& point){
    if (selFilenames.size() == 0) return;
    if (picker_state == XNONE) return;
    QColor color = US_GuiSettings::pushbColor().color(QPalette::Active, QPalette::Button);
    QString bkgc = tr("QPushButton { background-color: %1 }").arg(color.name());

    if (picker_state == XRANGE) {
        double x = point.x();
        if (x_min_picked == -1){
            x_min_picked = x;
            double miny = plot->axisScaleDiv(QwtPlot::yLeft).lowerBound();
            double maxy = plot->axisScaleDiv(QwtPlot::yLeft).upperBound();
            QVector<double> xx;
            QVector<double> yy;
            int np = 50;
            double dyy = (maxy - miny) / np;
            double y0 = miny;
            for (int i = 0; i < np; ++i){
                xx << x_min_picked;
                yy << y0 + i * dyy;
            }
            QPen pen(Qt::red);
            pen.setWidth(3);
            QwtPlotCurve* curve = us_curve( plot,"");
            curve->setStyle(QwtPlotCurve::Dots);
            curve->setPen(pen);
            curve->setSamples(xx.data(), yy.data(), np);
            //        grid = us_grid(plot);
            plot->replot();
        } else {
            if (x <= x_min_picked){
                QString mess("Pick a radial point greater than: %1 cm");
                QMessageBox::warning( this, tr( "Warning" ), mess.arg(x_min_picked));
                return;
            }
            x_max_picked = x;
            pb_pick_rp->setStyleSheet(bkgc);
            selectData();
            enableWidgets(true);
            picker_state = XNONE;
        }
    } else if (picker_state == XNORM) {
        x_norm = point.x();
        enableWidgets(true);
	if (!us_auto_mode )
	  pb_pick_norm->setStyleSheet(bkgc);

	picker_state = XNONE;
	if ( us_auto_mode )
	  {
	    QString channame = cb_chann->currentText();
	    data_per_channel_xnorm[ channame ] = point.x();
	    selectData_auto();
	  }
	else
	  selectData();
    }
}

void US_Norm_Profile::slt_reset(){
    slt_cleanList();
    lw_inpData->clear();
    filenames.clear();
    filePaths.clear();
    xvalues.clear();
    yvalues.clear();
    x_min_picked = -1;
    x_max_picked = -1;
    ckb_xrange->setCheckState(Qt::Unchecked);

    if ( us_auto_mode )
      {
	qDebug() << "[AUTO-mode] -- resetting!";
	
	channList. clear();
	cb_chann->clear();
	//cb_chann->disconnect();
	channels_ranges.clear();
	channels_rmsds .clear();
      }

}

void US_Norm_Profile::enableWidgets(bool state){
    pb_load->setEnabled(state);
    pb_reset->setEnabled(state);
    pb_save->setEnabled(state);
    pb_rmItem->setEnabled(state);
    pb_cleanList->setEnabled(state);
    lw_inpData->setEnabled(state);
    lw_selData->setEnabled(state);
    ckb_rawData->setEnabled(state);
    ckb_integral->setEnabled(state);
    ckb_legend->setEnabled(state);
    ckb_norm->setEnabled(state);
}

void US_Norm_Profile::slt_save(){
    int nd = selFilenames.size();
    if (nd == 0)
        return;

    QString fname = QFileDialog::getSaveFileName(this, tr("Save File"),
                               US_Settings::reportDir(),
                               tr("(*.csv)"));
    if (fname.size() == 0)
        return;

    QFileInfo inFInfo = QFileInfo(fname);
    QFileInfo outFInfo;
    if (inFInfo.suffix() == "csv")
        outFInfo = QFileInfo(inFInfo);
    else{
        fname = inFInfo.completeBaseName();
        fname.append(".csv");
        outFInfo = QFileInfo(inFInfo.dir(), fname);
    }

    qDebug() << outFInfo.absoluteFilePath();

    QFile file{outFInfo.absoluteFilePath()};
    if (file.open(QIODevice::WriteOnly)) {
        QTextStream outStream{&file};
        QVector<int> nPoints;
        for (int i = 0; i < nd; i++){
            nPoints << xvalues_sel.at(i).size();
            outStream << tr("Filename,X_scan,Scan,Scan_norm,");
            outStream << tr("X_integral,Integral,Integral_norm");
            if (i != nd - 1)
                outStream << tr(",");
            else
                outStream << "\n";
        }

        bool newLine = true;
        int line = 0;
        while (newLine){
            newLine = false;
            for (int i = 0; i < nd; i++){
//                outStream << tr("Filename,X_scan,X_integral,");
                int np = nPoints.at(i);

                if (line == 0) {           //Filename
                    outStream << selFilenames.at(i) << ",";
                } else {
                    outStream <<  " ,";
                }

                if (line < np){        //X_scan
                    outStream << QString::number(xvalues_sel.at(i).at(line), 'f', 4) << ",";
                    newLine = true;
                } else {
                    outStream <<  " ,";
                }

                if (line < np){        //Scan
                    outStream << QString::number(yvalues_sel.at(i).at(line), 'f', 6) << ",";
                    newLine = true;
                } else {
                    outStream <<  " ,";
                }

                if (line < np){        //Scan_norm
                    outStream << QString::number(yvaluesN_sel.at(i).at(line), 'f', 6) << ",";
                    newLine = true;
                } else {
                    outStream <<  " ,";
                }

                if (line < np - 1){    //X_integral
                    outStream << QString::number(midxval_sel.at(i).at(line), 'f', 4) << ",";
                    newLine = true;
                } else {
                    outStream <<  " ,";
                }

                if (line < np - 1){        //Integral
                    outStream << QString::number(integral_sel.at(i).at(line), 'f', 6) << ",";
                    newLine = true;
                } else {
                    outStream <<  " ,";
                }
                if (line < np - 1){        //Integral_norm
                    outStream << QString::number(integralN_sel.at(i).at(line), 'f', 6);
                    newLine = true;
                }

                if (i != nd - 1)
                    outStream << tr(",");
                else
                    outStream << "\n";
            }
            line ++;
        }
    }
    qDebug() << "Saved the csv file!";
    file.close();
}

void US_Norm_Profile::closeEvent(QCloseEvent *event)
{
    emit widgetClosed();
    event->accept();
}

void US_Norm_Profile::slt_inItemSel(int row)
{
    if (row < 0){
        return;
    } else {
        le_runinfo->setText(lw_inpData->item(row)->text());
    }
}

void US_Norm_Profile::slt_outItemSel(int row)
{
    if (row < 0){
        return;
    } else {
        le_runinfo->setText(lw_selData->item(row)->text());
    }
}

void US_Norm_Profile::slt_norm_by_max(int state)
{
  if (us_auto_mode)
    {
      QString channame = cb_chann->currentText();
      data_per_channel_norm_cb[ channame ] = state;
    }
  
  QString qs = "QPushButton { background-color: %1 }";
  QColor color = US_GuiSettings::pushbColor().color(QPalette::Active, QPalette::Button);
  if (state == Qt::Checked)
    {
      pb_pick_norm->setStyleSheet(qs.arg(color.name()));
      pb_pick_norm->setDisabled(true);
    }
  else
    {
      pb_pick_norm->setDisabled(false);
      if ( !us_auto_mode )
	{
	  if (x_norm == -1)
	    {
	      pb_pick_norm->setStyleSheet(qs.arg("yellow"));
	    }
	  else
	    {
	      pb_pick_norm->setStyleSheet(qs.arg(color.name()));
	    }
	}
    }
  if ( us_auto_mode ) 
    selectData_auto();
  else
    selectData();
}

void US_Norm_Profile::save_auto( void )
{
  QString msg_u;
  if (!areAllNormalized_auto( msg_u ) && abde_etype == "MWL" )
    {
      qDebug() << "NOT all channels NORMALIZED!!!";
      QMessageBox::StandardButton status = QMessageBox::warning( this,
						 tr( "Channel Normalization" ),
						 msg_u,
						 QMessageBox::Ok | QMessageBox::Cancel,
						 QMessageBox::Cancel );

      //NOTE: this used to be the deprecated 3-int-button overload of
      //QMessageBox::warning(), compared against "status != 0" -- but
      //QMessageBox::Ok is 0x400, not 0, so that check was true (and the
      //save silently aborted) no matter which button was clicked. Switched
      //to the modern StandardButton overload and an explicit Ok check so
      //clicking Ok actually proceeds.
      if ( status != QMessageBox::Ok ) return;
    }

    QJsonObject channels;
    for ( const auto& channel : channList )
    {
       QJsonObject samples;
       const auto  percentages = data_per_channel_ranges_percents_sample.value( channel );
       for ( auto sample = percentages.constBegin(); sample != percentages.constEnd(); ++sample )
       {
          QJsonObject ranges;
          for ( auto range = sample.value().constBegin(); range != sample.value().constEnd(); ++range )
          {
             ranges.insert( range.key(), QString::number( range.value() ) );
          }
          samples.insert( sample.key(), ranges );
       }
       QJsonObject record;
       record.insert( "x_norm", QString::number( data_per_channel_xnorm.value( channel ) ) );
       record.insert( "meniscus", QString::number( data_per_channel_meniscus.value( channel ) ) );
       if ( abde_etype == "MWL" )
       {
          record.insert( "rmsd", QString::number( data_per_channel_rmsd.value( channel ) ) );
       }
       record.insert( "percents", samples );
       channels.insert( channel, record );
    }
    QString     json_p = QString::fromUtf8( QJsonDocument( channels ).toJson( QJsonDocument::Compact ) );
    QStringList without_ranges;
    for ( const auto& entry : channels_ranges.split( ';' ) )
    {
       if ( entry.endsWith( ':' ) )
       {
          without_ranges << entry.section( ':', 0, 0 );
       }
    }
    if ( !valid_abde_percentages( json_p, without_ranges ) )
    {
       QMessageBox::warning(
          this, tr( "ABDE Analysis Incomplete" ), tr( "Analyze all channels and their integration ranges before saving." ) );
       return;
    }
    QMap<QString, QStringList> selected_signals;
    if ( !show_signal_selection_dialog( selected_signals ) )
    {
       return;
    }
    for ( const auto& channel : channList )
    {
       auto record = channels.value( channel ).toObject();
       record.insert( "selected_signals", QJsonArray::fromStringList( selected_signals.value( channel ) ) );
       channels.insert( channel, record );
    }
    json_p = QString::fromUtf8( QJsonDocument( channels ).toJson( QJsonDocument::Compact ) );

    //Determine filename (MWL or SWL)
    QString filename_p;
    if ( abde_etype == "MWL" )
    {
       filename_p = prot_details["ssf_dir_name"];
    }
    else //SWL
    {
       filename_p = prot_details["directory_for_gmp"];
    }

    QStringList filename_p_list = filename_p.split( "/" );
    if ( !filename_p_list.isEmpty() )
    {
       filename_p = filename_p_list.takeLast();
    }
    qDebug() << "Passed filename_p -- " << filename_p;

    QJsonObject filename_record;
    filename_record.insert( "filename", filename_p );
    if ( abde_etype == "SWL" )
    {
       filename_record.insert( "blcorrs", prot_details.value( "baseline_corrections" ) );
    }
    const QString filename_blc_p = QString::fromUtf8( QJsonDocument( filename_record ).toJson( QJsonDocument::Compact ) );

  // Determine if we are using the database
  std::unique_ptr<IUS_DB2> dbP;

  if ( disk_controls->db() )
  {
     dbP = US_DBProvider::open();

     if ( dbP->lastErrno() != US_DB2::OK )
     {
        QMessageBox::warning( this, tr( "Connection Problem" ), tr( "Could not connect to database: \n" ) + dbP->lastError() );
        return;
     }
  }

   /*************************************************************************************************************/
   // We need to  insert submission form dialog (with password...)
   /*************************************************************************************************************/
   QStringList qry1;
   qry1 <<  QString( "get_user_info" );
   dbP-> query( qry1 );
   dbP-> next();
   int u_ID        = dbP-> value( 0 ).toInt();
   QString u_fname = dbP-> value( 1 ).toString();
   QString u_lname = dbP-> value( 2 ).toString();
   int u_lev       = dbP-> value( 5 ).toInt();
   
   QString user_submitter = u_lname + ", " + u_fname;
   
   US_Passwd   pw_at;
   QMap < QString, QString > gmp_submitter_map  =
     pw_at.getPasswd_auditTrail( "GMP Run ABDE Form", "Please fill out GMP run ABDE-Analysis form:", user_submitter );
   
   int gmp_submitter_map_size = gmp_submitter_map.keys().size();
   qDebug() << "Submitter map: " << gmp_submitter_map.keys() << gmp_submitter_map.keys().size() << gmp_submitter_map_size
            << gmp_submitter_map.keys().isEmpty() << gmp_submitter_map["User:"] << gmp_submitter_map["Comment:"];

   if ( gmp_submitter_map_size == 0 ||  gmp_submitter_map.keys().isEmpty() )
     {
       //revert_autoflowAnalysisABDEstages_record( prot_details["autoflowID"] );
       return;
     }
   else
     {
       //check if saving already initiated /////////////////////////////////////////////////
       int status_analysis_abde_unique;
       status_analysis_abde_unique = read_autoflowAnalyisABDEstages_record( prot_details["autoflowID"] );
       
       qDebug() << "status_analysis_abde_unique -- " << status_analysis_abde_unique;

       // 1 means this session took the flag; 0 that another holds it, and
       // below 0 a database error, in which case nothing was taken either.
       if ( status_analysis_abde_unique != 1 )
       {
          if ( status_analysis_abde_unique < 0 )
          {
             QMessageBox::warning( this,
                                   tr( "ABDE Analysis Stage Not Claimed" ),
                                   tr( "The ABDE analysis stage could not be claimed because of a database error.\n\n"
                                       "The program will return to the autoflow runs dialog, where you can "
                                       "re-attach to the run." ) );
          }
          else
          {
             QMessageBox::information( this,
                                       tr( "The Program State Updated / Being Updated" ),
                                       tr( "The program advanced or is advancing to the next stage!\n\n"
                                           "This happened because you or different user "
                                           "has already saved ABDE analysis profiles into DB using different program "
                                           "session, and the program is proceeding to the next stage. \n\n"
                                           "The program will return to the autoflow runs dialog where "
                                           "you can re-attach to the actual current stage of the run. "
                                           "Please allow some time for the status to be updated." ) );
          }


          //slt_reset(); //TEMP
          emit back_to_runManager();
          return;
       }
     }
   /*************************************************************************************************************/

   //NOW, save ABDE profiles
   qry1.clear();
   qry1 << "update_autoflowAnalysisABDE_record"
	<< json_p
        << filename_blc_p
	<< prot_details[ "autoflowID" ];

   int status = dbP->statusQuery( qry1 );

   if ( status != US_DB2::OK )
   {
      if ( status == US_DB2::NO_AUTOFLOW_RECORD )
      {
         QMessageBox::warning( this,
                               tr( "AutoflowAnalysisABDE Record Not Updated" ),
                               tr( "No AutoflowAnalysisABDE record\n"
                                   "associated with this experiment." ) );
      }
      else
      {
         QMessageBox::warning( this,
                               tr( "AutoflowAnalysisABDE Record Not Updated" ),
                               tr( "The ABDE analysis could not be saved (status %1):\n" ).arg( status ) + dbP->lastError() );
      }
      revert_autoflowAnalysisABDEstages_record( prot_details["autoflowID"] );
      return;
   }

   //Also, update autoflowStatus's 'analysisABDE' && 'analysisABDEts' (new fields) with info from gmp_submitter_map:
   // The run is still at ABDE when either step fails, so the flag is released
   // and a later save rewrites the ABDE record.
   if ( !record_AnalysisABDE_status( gmp_submitter_map ) )
   {
      revert_autoflowAnalysisABDEstages_record( prot_details["autoflowID"] );
      return;
   }

   /***  FOR TEST */
   //Now, update parent autoflow record with 'REPORT' stage
   if ( !update_autoflow_record_atAnalysisABDE() ) //TEST (will turn ON!)
   {
      revert_autoflowAnalysisABDEstages_record( prot_details["autoflowID"] );
      return;
   }

   //Finally, switch to 6. REPORT -- need to communicate with parent autoflow_Analysis....
   emit abde_to_report( prot_details );
   /***/
}

bool US_Norm_Profile::record_AnalysisABDE_status( QMap<QString, QString> gmp_form )
{
  // Check DB connection
  auto db = US_DBProvider::open();

  if ( db->lastErrno() != US_DB2::OK )
    {
      QMessageBox::warning( this, tr( "Connection Problem" ),
			    tr( "Read protocol: Could not connect to database \n" ) + db->lastError() );
      return false;
    }
  
  QStringList qry;

  //get user info
  qry.clear();
  qry <<  QString( "get_user_info" );
  db->query( qry );
  db->next();

  int ID        = db->value( 0 ).toInt();
  QString fname = db->value( 1 ).toString();
  QString lname = db->value( 2 ).toString();
  QString email = db->value( 4 ).toString();
  int     level = db->value( 5 ).toInt();
  
  QString AnalysisABDE_Json;
  AnalysisABDE_Json. clear();
  AnalysisABDE_Json += "{ \"Person\": ";

  AnalysisABDE_Json += "[{";
  AnalysisABDE_Json += "\"ID\":\""     + QString::number( ID )     + "\",";
  AnalysisABDE_Json += "\"fname\":\""  + fname                     + "\",";
  AnalysisABDE_Json += "\"lname\":\""  + lname                     + "\",";
  AnalysisABDE_Json += "\"email\":\""  + email                     + "\",";
  AnalysisABDE_Json += "\"level\":\""  + QString::number( level )  + "\"";
  AnalysisABDE_Json += "}],";
  
  AnalysisABDE_Json += "\"Comment\": \""   + gmp_form[ "Comment:" ]   + "\"";
  
  AnalysisABDE_Json += "}";
  
  //Record to autoflowStatus:
  qry.clear();

  int autoflowStatusID = prot_details[ "statusID" ].toInt();
  
  if ( autoflowStatusID )
    {
      //update
      qry << "update_autoflowStatusAnalysisABDE_record"    // to implement: add 'analysisABDE' && 'analysisABDEts' to autoflowStatus!!!!!
	  << QString::number( autoflowStatusID )
	  << prot_details[ "autoflowID" ] 
	  << AnalysisABDE_Json;
      
	  db->query( qry );
     db.reset();
     return true;
    }
  else
    {
      QMessageBox::warning( this, tr( "AutoflowStatus Record Problem" ),
			    tr( "autoflowStatus (analysisABDE): There was a problem with identifying "
				"a record in autoflowStatus table for a given run! \n" ) );

      db.reset();
      return false;
    }

}


//Read autoflowABDEAnalysisStages record
int US_Norm_Profile::read_autoflowAnalyisABDEstages_record( QString autoflowID  )
{
   int status = 0;
  
   // Check DB connection
   auto db = US_DBProvider::open();

   if ( db->lastErrno() != US_DB2::OK )
     {
       QMessageBox::warning( this, tr( "Connection Problem" ),
			     tr( "Read protocol: Could not connect to database \n" ) + db->lastError() );
       db.reset();
       return US_DB2::DBERROR;
     }


   //qDebug() << "BEFORE query ";
   QStringList qry;
   qry << "autoflow_abde_analysis_status"
       << autoflowID;
   
   status = db->statusQuery( qry );
   //qDebug() << "AFTER query ";

   db.reset();
   return status;
}

//Set autoflowABDEAnalysisStages record back to "unlnown"
void US_Norm_Profile::revert_autoflowAnalysisABDEstages_record( QString autoflowID )
{
   // Check DB connection
   auto db = US_DBProvider::open();

   if ( db->lastErrno() != US_DB2::OK )
     {
       QMessageBox::warning( this, tr( "Connection Problem" ),
			     tr( "Read protocol: Could not connect to database \n" ) + db->lastError() );
       db.reset();
       return;
     }
   
   QStringList qry;
   qry << "autoflow_abde_analysis_status_revert"
       << autoflowID;

   qDebug() << "[in revert_autoflowAnalysisABDEstages_record(), query] -- "
	    << qry;
   
   db->query( qry );

   db.reset();
}

bool US_Norm_Profile::update_autoflow_record_atAnalysisABDE( void )
{
   // Check DB connection
   auto db = US_DBProvider::open();

   if ( db->lastErrno() != US_DB2::OK )
     {
       QMessageBox::warning( this, tr( "Connection Problem" ),
			     tr( "Read protocol: Could not connect to database \n" ) + db->lastError() );
       db.reset();
       return false;
     }

   QStringList qry;
   qry << "update_autoflow_at_analysis"
       << prot_details[ "autoflowID" ];

   //db->query( qry );

   int status = db->statusQuery( qry );

   if ( status != US_DB2::OK )
   {
      QMessageBox::warning( this,
                            tr( "Autoflow Record Not Updated" ),
                            status == US_DB2::NO_AUTOFLOW_RECORD
                               ? tr( "No autoflow record\n"
                                     "associated with this experiment." )
                               : tr( "The run could not be moved on to the report (status %1):\n" ).arg( status ) +
                                    db->lastError() );
      db.reset();
      return false;
   }
   db.reset();
   return true;
}


QMap <QString, QString> US_Norm_Profile::read_autoflowAnalysisABDE_record( QString aID )
{
  QMap <QString, QString> abde_analysis_parms;
  
   // Check DB connection
  auto                    db = US_DBProvider::open();

  if ( db->lastErrno() != US_DB2::OK )
  {
     QMessageBox::warning(
        this, tr( "Connection Problem" ), tr( "Read protocol: Could not connect to database \n" ) + db->lastError() );
     db.reset();
     return abde_analysis_parms;
  }

   QStringList qry;
   qry << "read_autoflowAnalysisABDE_record"
       << aID;
   db->query(qry);
   
   if ( db->lastErrno() == US_DB2::OK )      // Autoflow record exists
     {
       while ( db->next() )
	 {
	   abde_analysis_parms[ "ID" ]                = db->value( 0 ).toString();
	   abde_analysis_parms[ "etype" ]             = db->value( 1 ).toString();
	   abde_analysis_parms[ "xnorms_percents" ]   = db->value( 2 ).toString();
	   abde_analysis_parms[ "filename_blc" ]      = db->value( 3 ).toString();
	 }
     }

     db.reset();
     return abde_analysis_parms;
}

void US_Norm_Profile::parse_abde_analysis_jsons( QString abde_analysis_parms_string,
						 QMap <QString, QString>& protocol_details,
						 QMap <QString, double>&  data_chann_x_norm,
						 QMap< QString, int >& data_chann_x_norm_cb,
						 QMap< QString, QMap< QString, QMap < QString, double>>>& data_chann_range_percent_sample,
						 QMap <QString, double>&  data_chann_rmsd,
						 QMap <QString, double>&  data_chann_menisc,
						 QMap< QString, QStringList >& data_chann_selected_signals )
{
  QString channels_to_radial_ranges;
  
  if ( !abde_analysis_parms_string.isEmpty() )
    {
      QJsonDocument jsonDoc = QJsonDocument::fromJson( abde_analysis_parms_string.toUtf8() );
      QJsonObject json_obj = jsonDoc.object();
      
      foreach(const QString& key, json_obj.keys())
	{
	  QJsonValue value = json_obj.value(key);
	  qDebug() << "XNORMS, PERCENTS key, value: " << key << value;

	  if ( key == "filename" )
	    {
	      qDebug() << "PARSED filename_abde -- " << value.toString();
	      protocol_details[ "filename_abde" ] = value.toString();
	    }
	  else if ( key == "blcorrs" )
	    {
	      qDebug() << "PARSED blccorrs -- " << value.toString();
	      protocol_details[ "baseline_corrections" ] = value.toString();
	    }
	  else //channNames...
	    {
	      channels_to_radial_ranges += key + ":";
	      
	      QJsonObject json_obj_1 = value.toObject();
	      foreach(const QString& key_1, json_obj_1.keys())
		{
		  QJsonValue value_1 = json_obj_1.value(key_1);
		  qDebug() << "XNORMS-1, PERCENTS-1 key-1, value-1: " << key_1 << value_1;
		  if ( key_1 == "x_norm" )
		    {
		      double x_norm_val      = value_1.toString().toDouble();
		      data_chann_x_norm[key] = x_norm_val;
		      data_chann_x_norm_cb[key] = (x_norm_val != -1) ? Qt::Unchecked : Qt::Checked ;
		    }
		  else if ( key_1 == "meniscus" )
		    {
		      double menisc_val = value_1.toString().toDouble();
		      data_chann_menisc[key] = menisc_val;
		    }
		  else if ( key_1 == "rmsd" )
		    {
		       double rmsd_val      = value_1.toString().toDouble();
		       data_chann_rmsd[key] = rmsd_val;
		    }
		  else if ( key_1 == "selected_signals" )
		    {
		      //Which analyte-signal(s) the user picked, in
		      //show_signal_selection_dialog(), to show in this
		      //channel's Integration Results section. Absent from
		      //older (pre-feature) saved runs -- callers should treat
		      //a missing channel entry as "show every signal".
		      QStringList sel_sigs;
		      QJsonArray json_arr_sel = value_1.toArray();
		      //foreach(const QJsonValue& sel_val, json_arr_sel)
		      for (const QJsonValue& sel_val : json_arr_sel)
			sel_sigs << sel_val.toString();
		      data_chann_selected_signals[key] = sel_sigs;
		    }
		  else if ( key_1 == "percents" )
		    {
		      QStringList rad_ranges;
		      QJsonObject json_obj_2 = value_1.toObject();

		      //Detect which DB json format we're dealing with:
		      // new format:  "percents":{ sample:{ range:percent, ... }, ... }
		      // old format:  "percents":{ range:percent, ... }             (no sample tier)
		      //Peek at the first child value under "percents" -- if it is
		      //itself an object, we're in the new (nested-by-sample) format.
		      bool new_percents_format = false;
		      if ( !json_obj_2.isEmpty() )
			{
			  new_percents_format = json_obj_2.value( json_obj_2.keys().first() ).isObject();
			}

		      if ( new_percents_format )
			{
			  foreach(const QString& key_2, json_obj_2.keys())
			    {
			      //key_2 == "AAV-DNA" (sample)
			      QJsonObject json_obj_3 = json_obj_2.value(key_2).toObject();
			      foreach(const QString& key_3, json_obj_3.keys())
				{
				  QJsonValue value_3 = json_obj_3.value(key_3);
				  
				  //for ranges-to-percents
				  double percent_c = value_3.toString().toDouble();
				  data_chann_range_percent_sample[key][key_2][key_3] = percent_c;
			      
				  //ned to make somethimg like
				  //protocol_details[ "channels_to_radial_ranges" ]
				  //   = QString("2A:6.2-6.5,6.6-6.9;4A:6.1-6.5,6.6-6.94;4B:6.25-6.55,6.65-7");
				  rad_ranges << key_3;
				}
			    }
			}
		      else
			{
			  //Old (pre-multi-sample) DB format: "percents" is a flat
			  //range->percent map with no sample tier, e.g.
			  //{"5.8-7":"100"}. File it under a single default sample
			  //name ("Sample") so downstream code, which keys off
			  //data_chann_range_percent_sample[chan][sample][range],
			  //works unchanged for old records.
			  static const QString default_sample_name = "Sample";
			  foreach(const QString& key_2, json_obj_2.keys())
			    {
			      QJsonValue value_2 = json_obj_2.value(key_2);

			      //for ranges-to-percents
			      double percent_c = value_2.toString().toDouble();
			      data_chann_range_percent_sample[key][default_sample_name][key_2] = percent_c;

			      rad_ranges << key_2;
			    }
			}
		      rad_ranges.removeDuplicates();
		      channels_to_radial_ranges += rad_ranges.join(",");
		    }
		}
	      if ( channels_to_radial_ranges.endsWith( ":" ) )
		channels_to_radial_ranges.chop(1);
	    }
	  channels_to_radial_ranges += ";";
	}
      channels_to_radial_ranges.chop(1);
    }
  
  if ( !channels_to_radial_ranges.isEmpty() )
    {
      qDebug() << "[PARSE], channels_to_radial_ranges -- " << channels_to_radial_ranges;
      protocol_details[ "channels_to_radial_ranges" ] = channels_to_radial_ranges;
    }
}
