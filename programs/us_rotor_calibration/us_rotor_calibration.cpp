//! \file us_rotor_calibration.cpp
#include "us_rotor_calibration.h"
#include "us_abstractrotor_gui.h"
#include "us_db2.h"
#include "us_db_provider.h"
#include "us_get_dbexp.h"
#include "us_gui_settings.h"
#include "us_gui_util.h"
#include "us_license.h"
#include "us_license_t.h"
#include "us_math2.h"
#include "us_rotor.h"
#include "us_rotor_gui.h"
#include "us_run_details2.h"
#include "us_settings.h"
#include "us_util.h"
#include <qwt_scale_div.h>

//! \brief Main program for US_RotorCalibration. Loads translators and starts
//         the class US_FitMeniscus.
int main(int argc, char* argv[])
{
   QApplication application(argc, argv);

   #include "main1.inc"

   // License is OK.  Start up.

   US_RotorCalibration w;
   w.show();                   //!< \memberof QWidget
   return application.exec();  //!< \memberof QApplication
}

US_RotorCalibration::US_RotorCalibration() : US_Widgets()
{
   unsigned int row = 0;

   rotor    = "Default Rotor";
   newlimit = false;
   zoomed = false;

   setWindowTitle(tr("Edit Rotor Calibration"));
   setPalette(US_GuiSettings::frameColor());

   QGridLayout* top = new QGridLayout(this);
   top->setSpacing         (2);
   top->setContentsMargins (2, 2, 2, 2);

   QLabel* lb_instructions = us_label(tr("Instructions:"), -1);
   top->addWidget(lb_instructions, row, 0, 1, 1);

   le_instructions = us_lineedit("", -1);
   le_instructions->setReadOnly(true);
   le_instructions->setText(tr("Please load a calibration data set..."));
   top->addWidget(le_instructions, row++, 1);

   // Radio buttons
   disk_controls = new US_Disk_DB_Controls(US_Disk_DB_Controls::Default);
   connect(disk_controls, &US_Disk_DB_Controls::changed,
                           this, &US_RotorCalibration::source_changed);
   top->addLayout(disk_controls, row++, 0);

   pb_load = us_pushbutton(tr("Load Calibration Data"));
   connect(pb_load, &QAbstractButton::clicked, this, &US_RotorCalibration::load);
   top->addWidget(pb_load, row++, 0);

   QLabel* lb_cell = us_label(tr("Current Cell:"), -1);
   int     height  = lb_instructions->size().height();
   lb_cell->setMaximumHeight(height);
   top->setColumnStretch(row, 0);

   top->addWidget(lb_cell, row++, 0);

   ct_cell = new QwtCounter(this); // Update range upon load
   //ct_cell = us_counter (2, 0, 0);
   ct_cell->setSingleStep(1);
   top->addWidget(ct_cell, row++, 0);

   QLabel* lb_channel = us_label(tr("Current Channel:"), -1);
   lb_channel->setMaximumHeight(height);
   top->addWidget(lb_channel, row++, 0);

   ct_channel = new QwtCounter (this); // Update range upon load
   //ct_channel = us_counter (2, 0, 0); // Update range upon load
   ct_channel->setSingleStep(1);
   top->addWidget(ct_channel, row++, 0);

   QLabel* lb_wavelengths = us_label(tr("Current Wavelength:"), -1);
   lb_wavelengths->setMaximumHeight(height);
   top->addWidget(lb_wavelengths, row++, 0);

   cb_wavelengths = us_comboBox();
   top->addWidget(cb_wavelengths, row++, 0);

   QLabel* lb_minrpm = us_label(tr("Ignore speeds below:"), -1);
   lb_minrpm->setMaximumHeight(height);
   top->addWidget(lb_minrpm, row++, 0);

   cb_minrpm= us_comboBox();
   top->addWidget(cb_minrpm, row++, 0);
	QString str;
	QStringList sl;
	for (int i=1000; i<21000; i+=1000)
	{
		str.setNum(i,10);
		sl << str;
	}
	minrpm=10000;
	cb_minrpm->insertItems(0, sl);
   cb_minrpm->setCurrentText( QString::number( minrpm ) );
   connect( cb_minrpm, &QComboBox::currentTextChanged, this, &US_RotorCalibration::changeminrpm );

   QGridLayout* lo_6channel = us_checkbox(tr("Use 7-Slot Cal. Mask"), cb_6channel, false);
   connect (cb_6channel, &QAbstractButton::clicked, this, &US_RotorCalibration::use_6channel);
   top->addLayout(lo_6channel, row++, 0);

   QGridLayout* lo_top = us_radiobutton(tr("Top of channel"), rb_top);
   connect(rb_top, &QAbstractButton::clicked, this, &US_RotorCalibration::update_position);
   top->addLayout(lo_top, row++, 0);

   QGridLayout* lo_bottom = us_radiobutton(tr("Bottom of channel"), rb_bottom);
   connect(rb_bottom, &QAbstractButton::clicked, this, &US_RotorCalibration::update_position);
   top->addLayout(lo_bottom, row++, 0);

   QGridLayout* lo_assigned = us_checkbox(tr("Limits are assigned"), cb_assigned, false);
   connect (cb_assigned, &QAbstractButton::clicked, this, &US_RotorCalibration::update_used);
   top->addLayout(lo_assigned, row++, 0);

   pb_accept = us_pushbutton(tr("Next"));
   pb_accept->setEnabled(false);
   connect(pb_accept, &QAbstractButton::clicked, this, &US_RotorCalibration::next);
   top->addWidget(pb_accept, row++, 0);

   pb_calculate = us_pushbutton(tr("Calculate"));
   pb_calculate->setEnabled(false);
   connect(pb_calculate, &QAbstractButton::clicked, this, &US_RotorCalibration::calculate);
   top->addWidget(pb_calculate, row++, 0);

   //QLabel* lb_spacer = us_banner(tr(""));
   //lb_spacer->setMaximumHeight(height);
   //top->addWidget(lb_spacer, row++, 0);
   top->addItem(new QSpacerItem(0, 0), row++, 0);

   pb_save = us_pushbutton(tr("Save Rotor Calibration"));
   connect(pb_save, &QAbstractButton::clicked, this, &US_RotorCalibration::save);
   pb_save->setEnabled(false);
   top->addWidget(pb_save, row++, 0);

   pb_view = us_pushbutton(tr("View Calibration Report"));
   connect(pb_view, &QAbstractButton::clicked, this, &US_RotorCalibration::view);
   pb_view->setEnabled(false);
   top->addWidget(pb_view, row++, 0);

   QPushButton* pb_help = us_pushbutton(tr("Help"));
   connect(pb_help, &QAbstractButton::clicked, this, &US_RotorCalibration::help);
   top->addWidget(pb_help, row++, 0);

   pb_reset = us_pushbutton(tr("Reset"));
   pb_reset->setEnabled (false);
   connect(pb_reset, &QAbstractButton::clicked, this, &US_RotorCalibration::reset);
   top->addWidget(pb_reset, row++, 0);

   QPushButton* pb_close = us_pushbutton(tr("Close"));
   connect(pb_close, &QAbstractButton::clicked, this, &QWidget::close);
   top->addWidget(pb_close, row++, 0);

   // Plot layout on right side of window
   plot = new US_Plot(data_plot,
         tr("Intensity Data\n(Channel A in red, Channel B in green)"),
         tr("Radius (in cm)"), tr("Intensity"));

   data_plot->setMinimumSize(700, 400);
   data_plot->enableAxis(QwtPlot::xBottom, true);
   data_plot->enableAxis(QwtPlot::yLeft  , true);
   data_plot->setAxisScale(QwtPlot::xBottom, 5.7, 7.3);
   data_plot->setAxisAutoScale(QwtPlot::yLeft);
   data_plot->setCanvasBackground( QBrush(Qt::white) );

   connect (plot, &US_Plot::zoomedCorners,
             this, &US_RotorCalibration::currentRectf);


   top->addLayout(plot, 1, 1, row - 1, 1);

   top->setColumnStretch(0, 0);
   top->setColumnStretch(1, 1);

   pick = new US_PlotPicker(data_plot);

   // Set rubber band to display for Control+Left Mouse Button
   pick->setRubberBand  (QwtPicker::VLineRubberBand);
   pick->setMousePattern(QwtEventPattern::MouseSelect1, Qt::LeftButton, Qt::ControlModifier);
}

void US_RotorCalibration::use_6channel()
{
   rb_top->setEnabled(false);
   rb_bottom->setEnabled(false);
   cb_assigned->setEnabled(false);
   ct_cell->setEnabled(false);
   ct_channel->setEnabled(false);
   le_instructions->setText(tr("Please zoom all useful vertical regions..."));
   zoomed = true;
}

void US_RotorCalibration::reset()
{
   cb_wavelengths->disconnect();
   cb_wavelengths->clear();
   data.scanData.clear();
   allData.clear();
   triples.clear();
   bounds.clear();
   bounds_rect.clear();
   dataPlotClear( data_plot );
   data_plot    ->replot();
   plot->btnZoom->setChecked(false);
   current_triple = -1;

   pb_load      ->setEnabled(true );
   pb_reset     ->setEnabled(false);
   pb_accept    ->setEnabled(false);
   pb_calculate ->setEnabled(false);
   pb_save      ->setEnabled(false);
   pb_view      ->setEnabled(false);

   cb_assigned  ->setChecked(false);

   QPalette p     = US_GuiSettings::pushbColor();

//   disconnect(ct_cell);
//   disconnect(ct_channel);
//   ct_cell        ->setRange(0, 0, 1);
//   ct_channel     ->setRange(0, 0, 1);
//   connect (ct_channel, SIGNAL(valueChanged (double)), this, SLOT(update_channel(double)));
//   connect (ct_cell,    SIGNAL(valueChanged (double)), this, SLOT(update_cell(double)));

   rotor          = "Default Rotor";
   le_instructions->setText("Please load a calibration data set...");
}

// Process situation where the disk/db selection has changed
void US_RotorCalibration::source_changed(bool db)
{
   QStringList DB = US_Settings::defaultDB();

   if (db && (DB.size() < 5))
   {
      QMessageBox::warning(this,
         tr("Attention"),
         tr("There is no default database set."));
   }

   load();
   reset();
}

// Changes the default data location
void US_RotorCalibration::update_disk_db(bool db)
{
   (db) ? disk_controls->set_db() : disk_controls->set_disk();
}

// Function to load calibration data
void US_RotorCalibration::load(void)
{
   if (disk_controls->db())
      loadDB();

   else
      loadDisk();

}

// load the experimental calibration dataset and store all data in allData,
// an array of all scans, cells, channels and wavelengths.
void US_RotorCalibration::loadDisk(void)
{
   // Ask for data directory
   workingDir = QFileDialog::getExistingDirectory(this,
         tr("US3 Raw Data Directory"),
         US_Settings::resultDir(),
         QFileDialog::DontResolveSymlinks);

   // Restore area beneath dialog
   qApp->processEvents();

   if (workingDir.isEmpty()) return;

   workingDir.replace("\\", "/");  // WIN32 issue
   if (workingDir.right(1) != "/") workingDir += "/"; // Ensure trailing /

   reset();

   QStringList components =  workingDir.split("/", Qt::SkipEmptyParts);

   runID = components.last();

   QStringList nameFilters = QStringList("*.auc");

   QDir d(workingDir);

   files =  d.entryList(nameFilters,
         QDir::Files | QDir::Readable, QDir::Name);

   if (files.size() == 0)
   {
      QMessageBox::warning(this,
            tr("No Files Found"),
            tr("There were no files of the form *.auc\n"
                "found in the specified directory."));
      return;
   }

   // Look for cell / channel / wavelength combinations
   maxcell=0;
   maxchannel=0;
   for (int i = 0; i < files.size(); i++)
   {
      QStringList part = files[i].split(".");

      QString t = part[2] + " / " + part[3] + " / " + part[4];
   if ((part[3] == "A") && (maxchannel < 1)) maxchannel = 1;
   if ((part[3] == "B") && (maxchannel < 2)) maxchannel = 2;
   if ((part[3] == "C") && (maxchannel < 3)) maxchannel = 3;
   if ((part[3] == "D") && (maxchannel < 4)) maxchannel = 4;
   if ((part[3] == "E") && (maxchannel < 5)) maxchannel = 5;
   if ((part[3] == "F") && (maxchannel < 6)) maxchannel = 6;
   if ((part[3] == "G") && (maxchannel < 7)) maxchannel = 7;
   if ((part[3] == "H") && (maxchannel < 8)) maxchannel = 8;
      if (maxcell < part[2].toInt())
      {
         maxcell = part[2].toInt();
      }
      if (! triples.contains(t)) triples << t;
   }
   ct_cell   ->setRange(1, maxcell);
   ct_channel->setRange(1, maxchannel);
   ct_cell   ->setSingleStep(1);
   ct_channel->setSingleStep(1);

   // Read all data
   if (workingDir.right(1) != "/") workingDir += "/"; // Ensure trailing /

   QString file;
   foreach (file, files)
   {
      QString filename = workingDir + file;

      int result = US_DataIO::readRawData(filename, data);
      if (result != US_DataIO::OK)
      {
         QMessageBox::warning(this,
            tr("UltraScan Error"),
            tr("Could not read data file.\n")
            + US_DataIO::errorString(result) + "\n" + filename);
         return;
      }

      allData << data;
      data.scanData.clear();
   }

   if (allData.isEmpty())
   {
      QMessageBox::warning(this,
         tr("UltraScan Error"),
         tr("Could not read any data file."));
      return;
   }

   dataType = QString(QChar(data.type[0]))
            + QString(QChar(data.type[1]));

   if (dataType != "RI")
   {
   if (dataType != "FI")
      {
         le_instructions->setText(tr("Attention - ") + runID +
            tr(" is not absorbance or fluorescence intensity data,\nit is ") +
            dataType + tr(" data - aborting."));
         return;
      }
   }
   Limit tmp_limit;
   limit.clear();
   for (int i=0; i<allData.size(); i++) // all the triples
   {
      tmp_limit.used[0] = false;
      tmp_limit.used[1] = false;
      limit.push_back(tmp_limit);
   }

   current_triple = -1;
   top_of_cell = false;
   pb_reset->setEnabled (true);
   pb_accept->setEnabled(true);
   next();
}

void US_RotorCalibration::loadDB(void)
{
   auto db = US_DBProvider::open();
   wavelengths.clear();
   if ( db->lastErrno() != US_DB2::OK )
   {
      QMessageBox::information(this,
             tr("Error"),
             tr("Database connectivity error"));

      return;
   }

   // Present a dialog to ask user which experiment to load
   QString expID;
   US_GetDBExp dialog(expID);
   if (dialog.exec() == QDialog::Rejected)
      return;

   if (expID == QString(""))
      return;

   // Restore area beneath dialog
   qApp->processEvents();

   // Get the rawDataID's that correspond to this experiment
   QStringList q("get_rawDataIDs");
   q  << expID;
   db->query( q );

   QStringList rawDataIDs;
   QStringList filenames;

   while ( db->next() )
   {
      rawDataIDs << db->value( 0 ).toString();
      filenames << db->value( 2 ).toString();
   }

   if (rawDataIDs.size() < 1)
   {
      QMessageBox::information(this,
             tr("Error"),
             tr("There were no auc files found in the database."));
      return;
   }

   // Take the last run's data away
   reset();

   // Set the runID
   QStringList parts =  filenames[0].split(".");
   runID = parts[0];

   // Look for cell / channel / wavelength combinations
   maxcell=0;
   maxchannel=0;
   for (int i = 0; i < filenames.size(); i++)
   {
      QStringList part = filenames[i].split(".");

      QString t = part[2] + " / " + part[3] + " / " + part[4];
      wavelengths << part[4];
      qDebug() << t ;
   if ((part[3] == "A") && (maxchannel < 1)) maxchannel = 1;
   if ((part[3] == "B") && (maxchannel < 2)) maxchannel = 2;
   if ((part[3] == "C") && (maxchannel < 3)) maxchannel = 3;
   if ((part[3] == "D") && (maxchannel < 4)) maxchannel = 4;
   if ((part[3] == "E") && (maxchannel < 5)) maxchannel = 5;
   if ((part[3] == "F") && (maxchannel < 6)) maxchannel = 6;
   if ((part[3] == "G") && (maxchannel < 7)) maxchannel = 7;
   if ((part[3] == "H") && (maxchannel < 8)) maxchannel = 8;
      if (maxcell < part[2].toInt())
      {
         maxcell = part[2].toInt();
      }
      if (! triples.contains(t)) triples << t;
   }
   ct_cell   ->setRange(1, maxcell);
   ct_channel->setRange(1, maxchannel);
   ct_cell   ->setSingleStep(1);
   ct_channel->setSingleStep(1);
   cb_wavelengths->addItems(wavelengths);
   // Load the data
   QDir dir;
   QString  tempdir  = US_Settings::tmpDir() + "/";
   if (! dir.exists(tempdir))
   {
      if (! dir.mkpath(tempdir))
      {
         qDebug() << "Error: Could not create temporary directory for auc files\n"
                  << tempdir;
         return ;
      }
   }

   for (int i = 0; i < rawDataIDs.size(); i++)
   {
      QString filename = tempdir + filenames[i];
      int     readStatus = db->readBlobFromDB( filename, QString( "download_aucData" ), rawDataIDs[i].toInt() );
      if (readStatus != US_DB2::OK)
      {
         QMessageBox::warning( this, tr( "Error" ), tr( "Error downloading the data.\n" ) + db->lastError() + "\n" + filename );
         return;
      }

      int result = US_DataIO::readRawData(filename, data);
      if (result != US_DataIO::OK)
      {
         QMessageBox::warning(this,
            tr("Error"),
            tr("Could not read data file.\n")
            + US_DataIO::errorString(result) + "\n" + filename);
         return;
      }

      dataType = QString(QChar(data.type[0]))
               + QString(QChar(data.type[1]));

      if (dataType != "RI")
      {
         if (dataType != "FI")
         {
            QMessageBox::information(this, tr("Error"),
                runID + tr(" is not absorbance or fluorescence intensity data,\nit is ") +
                dataType + tr(" data - aborting."));
            return;
         }
      }

      allData << data;
      data.scanData.clear();

      QFile(filename).remove();
   }

   Limit tmp_limit;
   limit.clear();
   for (int i=0; i<allData.size(); i++) // all the triples
   {
      tmp_limit.used[0] = false;
      tmp_limit.used[1] = false;
      limit.push_back(tmp_limit);
   }
   qDebug() << "Size of allData:" << allData.size();

   current_triple = -1;
   top_of_cell = false;
   pb_reset->setEnabled (true);
   pb_accept->setEnabled(true);
   connect( cb_wavelengths,    qOverload< int >( &QComboBox::currentIndexChanged ),
            this, &US_RotorCalibration::changeLambda);
   next();
}

// plot all selected limit regions. Routine will automatically
// filter out desired cells only, and show only upper or lower regions
void US_RotorCalibration::plotAll(void)
{
   dataPlotClear( data_plot );
   data_plot->setTitle(tr("Intensity Data"));
   data_plot->setAxisTitle(QwtPlot::xBottom, tr("Radius (in cm)"));
   data_plot->setAxisTitle(QwtPlot::yLeft, tr("Intensity"));
   QwtPlotCurve* c1;
   QwtPlotCurve* c2;
   QPen channelAPen(Qt::red);
   QPen channelBPen(Qt::green);
   for (int j=0; j<allData[current_triple].scanData.size(); j++) //all scans in each triple
   {
      QString title="";
      QString guid = US_Util::uuid_unparse((uchar*)allData[current_triple].rawGUID);
      char type[3];
      type[2] = '\0';
      memcpy(type, allData[current_triple].type, 2);
      QTextStream ts(&title);
      ts << tr("Cell ") << allData[current_triple].cell
      << tr(", Channel ") << allData[current_triple].channel
      << tr(", Speed ") << allData[current_triple].scanData[j].rpm
      << tr(", Scan ") << j
      << tr(", GUID ") << guid
      << tr(", Type ") << type;
      //qDebug() << title;
      c1 = us_curve(data_plot, title);
      c2 = us_curve(data_plot, title);
      c1->setPaintAttribute(QwtPlotCurve::ClipPolygons, true);
      c2->setPaintAttribute(QwtPlotCurve::ClipPolygons, true);
      int size = (int) (allData[current_triple].pointCount()/2)-1;
      double *x1 = new double [size];
      double *y1 = new double [size];
      double *x2 = new double [size];
      double *y2 = new double [size];
      for (int k=0; k<size; k++)
      {
         x1[k] = allData[current_triple].radius(k);
         y1[k] = allData[current_triple].value(j, k);
      }
      for (int k=0; k<size; k++)
      {
         x2[k] = allData[current_triple].radius(size+k);
         y2[k] = allData[current_triple].value(j, size+k);
      }
      ct_channel->disconnect();
      if ((QString) allData[current_triple].channel == "A") ct_channel->setValue(1);
      if ((QString) allData[current_triple].channel == "B") ct_channel->setValue(2);
      if ((QString) allData[current_triple].channel == "C") ct_channel->setValue(3);
      if ((QString) allData[current_triple].channel == "D") ct_channel->setValue(4);
      if ((QString) allData[current_triple].channel == "E") ct_channel->setValue(5);
      if ((QString) allData[current_triple].channel == "F") ct_channel->setValue(6);
      if ((QString) allData[current_triple].channel == "G") ct_channel->setValue(7);
      if ((QString) allData[current_triple].channel == "H") ct_channel->setValue(8);
      connect (ct_channel, &QwtCounter::valueChanged, this, &US_RotorCalibration::update_channel);
      c1->setSamples(x1, y1, size);
      c2->setSamples(x2, y2, size);
      if (top_of_cell)
      {
         c1->setPen(channelAPen);
         c2->setPen(channelBPen);
      }
      else
      {
         c1->setPen(channelBPen);
         c2->setPen(channelAPen);
      }
      delete[] x1;
      delete[] y1;
      delete[] x2;
      delete[] y2;
   }
   if (top_of_cell)
   {
      data_plot->setAxisScale(QwtPlot::xBottom, 5.7, 7.3);
      cb_assigned->setChecked(limit[current_triple].used[0]);
      rb_top->setChecked(true);
   }
   else
   {
      data_plot->setAxisScale(QwtPlot::xBottom, 5.7, 7.3);
      cb_assigned->setChecked(limit[current_triple].used[1]);
      rb_bottom->setChecked(true);
   }
   data_plot->replot();
}

// check the limits of the zoomed region and store them in limits[],
// for each limit of the cells and counterbalance. If a limit has been defined,
// set the flag for this limit set to true. (disabled) Only assign rectangles that result
// from zoom actions when newlimit is true. Set newlimit to false immediately
// afterwards to prevent automatic zoom actions to override a zoom limit
void US_RotorCalibration::currentRect (QRectF rect)
{
   if (cb_6channel->isChecked())
   {
      divide(rect);
   }
   else
   {
      if (newlimit)
      {
         if (top_of_cell)
         {
            limit[current_triple].rect[0] = rect;
            limit[current_triple].used[0] = true;
            cb_assigned->setChecked(true);
         }
         else
         {
            limit[current_triple].rect[1] = rect;
            limit[current_triple].used[1] = true;
            cb_assigned->setChecked(true);
         }
         if (!cb_6channel->isChecked())
         {
            pb_calculate->setEnabled(true);
         }
      }
      newlimit = false;
   }
}

void US_RotorCalibration::currentRectf (QRectF rectf)
{
   QRectF rect;
   rect.setBottom(rectf.bottom());
   rect.setTop(rectf.top());
   rect.setLeft(rectf.left());
   rect.setRight(rectf.right());
qDebug() << "Going into currentRectf..";
   if (cb_6channel->isChecked())
   {
      divide(rect);
   }
   else
   {
      if (newlimit)
      {
         if (top_of_cell)
         {
            limit[current_triple].rect[0] = rect;
            limit[current_triple].used[0] = true;
            cb_assigned->setChecked(true);
         }
         else
         {
            limit[current_triple].rect[1] = rect;
            limit[current_triple].used[1] = true;
            cb_assigned->setChecked(true);
         }
         pb_calculate->setEnabled(true);
      }
      newlimit = false;
   }
}

void US_RotorCalibration::divide(QRectF rect)
{
   zoom_mask = rect;
   QRectF tmp_rect;
   if (zoomed)
   {
      le_instructions->setText(tr("Please control-left click between each vertical region, then click calculate..."));
   }
   pick->disconnect();
   connect(pick, &US_PlotPicker::cMouseUp,
   this, &US_RotorCalibration::mouse);
   bounds.clear();
   pb_accept->setEnabled(false);
}

// takes each separator line drawn for multi-channel calibration mask
// and plots it into the graph, and saves the separator line's radius
// values to the array bounds.
void US_RotorCalibration::mouse (const QPointF& p)
{
   bounds.push_back(p.x());
   double r[2];

   r[0] = p.x();
   r[1] = p.x();

   QwtScaleDiv* y_axis = (QwtScaleDiv*)&data_plot->axisScaleDiv(QwtPlot::yLeft);

   //double padding = (y_axis->upperBound() - y_axis->lowerBound()) / 30.0;

   double v[2];
   v [0] = y_axis->upperBound();// - padding;
   v [1] = y_axis->lowerBound();// + padding;

   v_line = us_curve(data_plot, "V-Line");
   v_line->setSamples(r, v, 2);

   QPen pen = QPen(QBrush(Qt::blue), 2.0);
   v_line->setPen(pen);

   data_plot->replot();
   pb_calculate->setEnabled(true);
}

// Once a limit region has been zoomed the user will accept the limits and
// the routine will automatically cycle to the next limit region. If all limit
// regions have been assigned, the routine will automatically calculate the
// stretch coefficients.
// This function will set up the desired limit region for zooming to capture
// the corresponding limit[] entry
void US_RotorCalibration::next()
{
   if (!top_of_cell)
   {
      current_triple ++;
      if (current_triple == allData.size())
      {
         current_triple --; // make sure we don't go out of bound
         le_instructions->setText("All vertical regions have been reviewed, calculating rotor calibration...");
         pb_accept->setEnabled(false);
         le_instructions->setText(tr("calculating..."));
         calculate();
         return;
      }
      current_cell = allData[current_triple].cell;
      current_channel = (QString) allData[current_triple].channel;
      ct_cell->disconnect();
      ct_channel->disconnect();
      ct_cell->setValue(allData[current_triple].cell);
      if ((QString) allData[current_triple].channel == "A") ct_channel->setValue(1.0);
      if ((QString) allData[current_triple].channel == "B") ct_channel->setValue(2.0);
      if ((QString) allData[current_triple].channel == "C") ct_channel->setValue(3.0);
      if ((QString) allData[current_triple].channel == "D") ct_channel->setValue(4.0);
      if ((QString) allData[current_triple].channel == "E") ct_channel->setValue(5.0);
      if ((QString) allData[current_triple].channel == "F") ct_channel->setValue(6.0);
      if ((QString) allData[current_triple].channel == "G") ct_channel->setValue(7.0);
      if ((QString) allData[current_triple].channel == "H") ct_channel->setValue(8.0);
      connect (ct_cell, &QwtCounter::valueChanged, this, &US_RotorCalibration::update_cell);
      connect (ct_channel, &QwtCounter::valueChanged, this, &US_RotorCalibration::update_channel);
   }
   top_of_cell = !top_of_cell;
   pb_accept->setEnabled(true);
   le_instructions->setText(tr("Please zoom the left vertical region and click "
                               "\"Accept\" when done zooming..."));
   update_plot();
}

// Calculates the stretch coefficients from the assigned regions
// (US_RotorCalibrationCalc), plots them and makes the report.
void US_RotorCalibration::calculate()
{
   le_instructions->setText(tr("calculating..."));
   qApp->processEvents();
   if (cb_6channel->isChecked())
   {
     calc_6channel();
     return;
   }

   US_RotorCalibrationCalc::Source source;
   source.rotor     = rotor;
   source.runID     = runID;
   source.performed = QDateTime::currentDateTime();
   if ( refused( US_RotorCalibrationCalc::regionsProblem( allData, limit ) ) )
   {
      return;
   }
   show_result( US_RotorCalibrationCalc::fromRegions( allData, limit, maxchannel, source ) );
}

void US_RotorCalibration::calc_6channel( void )
{
   US_RotorCalibrationCalc::Source source;
   source.rotor      = rotor;
   source.runID      = runID;
   source.wavelength = cb_wavelengths->currentText();
   source.performed  = QDateTime::currentDateTime();
   if ( refused( US_RotorCalibrationCalc::maskProblem( allData, zoom_mask, bounds, minrpm ) ) )
   {
      return;
   }
   show_result( US_RotorCalibrationCalc::fromMask( allData, zoom_mask, bounds, minrpm, source ) );
   pb_calculate->setEnabled( false );
}

// Shows why the regions give no usable calibration; false when there is no problem
bool US_RotorCalibration::refused( const QString& problem )
{
   if ( problem.isEmpty() )
   {
      return false;
   }
   le_instructions->setText( tr( "The calibration was not calculated." ) );
   pb_save->setEnabled( false );
   pb_view->setEnabled( false );
   QMessageBox::warning( this, tr( "Data Problem" ), problem );
   return true;
}

// Keeps the coefficients and the report, and plots the stretch
void US_RotorCalibration::show_result( const US_RotorCalibrationCalc::Result& result )
{
   for ( bool fitted : result.fitted )
   {
      if ( !fitted )
      {
         QMessageBox::warning( this, tr( "Data Problem" ), tr( "The data is inadequate for this fit order" ) );
      }
   }
   std::copy( result.coef, result.coef + 3, coef );
   fileText = result.report;

   const bool mask = cb_6channel->isChecked();
   const int  size = result.x.size();
   plot->btnZoom->setChecked(false);
   dataPlotClear( data_plot );
   data_plot->replot();

   QwtSymbol* sym1 = new QwtSymbol;
   QwtSymbol* sym2 = new QwtSymbol;

   sym1->setStyle(QwtSymbol::Ellipse);
   sym1->setBrush( QColor( mask ? Qt::blue : Qt::cyan ) );
   sym1->setPen( QColor( mask ? Qt::black : Qt::white ) );
   sym1->setSize( mask ? 15 : 10 );

   sym2->setStyle(QwtSymbol::Cross);
   sym2->setBrush( QColor( mask ? Qt::black : Qt::white ) );
   sym2->setPen( QColor( mask ? Qt::black : Qt::white ) );
   sym2->setSize( mask ? 15 : 10 );

   QwtPlotCurve* c1 = us_curve( data_plot, "Rotor Stretch" );
   c1->setSymbol (sym1);
   c1->setStyle  (QwtPlotCurve::NoCurve);
   c1->setSamples( result.x.data(), result.y.data(), size );

   QwtPlotCurve* c2 = us_curve( data_plot, "+std Dev" );
   c2->setSymbol (sym2);
   c2->setStyle  (QwtPlotCurve::NoCurve);
   c2->setSamples( result.x.data(), result.sd1.data(), size );

   QwtPlotCurve* c3 = us_curve( data_plot, "+std Dev" );
   c3->setSymbol (sym2);
   c3->setStyle  (QwtPlotCurve::NoCurve);
   c3->setSamples( result.x.data(), result.sd2.data(), size );

   QVector< double > xfit(501);
   QVector< double > yfit(501);

   for (int i = 0; i < 501; i++)
   {
      xfit[i] = (double) i * 60000.0 / 500.0;
      yfit[i] = result.stretch( xfit[i] );
   }

   QwtPlotCurve* c4 = us_curve( data_plot, "fit" );
   c4->setStyle  (QwtPlotCurve::Lines);
   c4->setPen( QColor( mask ? Qt::blue : Qt::yellow ) );
   c4->setSamples(xfit.data(), yfit.data(), 501);

   data_plot->setTitle(tr("Rotor Stretch\n"
               "(Error bars = 1 standard deviation)"));

   data_plot->setAxisTitle(QwtPlot::xBottom, tr("Revolutions per minute"));
   data_plot->setAxisTitle(QwtPlot::yLeft,   tr("Stretch (in cm)"));
   data_plot->setAxisAutoScale(QwtPlot::xBottom);
   data_plot->setAxisAutoScale(QwtPlot::yLeft);
   data_plot->replot();

   pb_save->setEnabled(true);
   pb_view->setEnabled(true);
}

void US_RotorCalibration::save(void)
{
   // load up calibration data
   US_Rotor::RotorCalibration current;

   // ID would be added later
   // This is a GUID for the calibration profile
   current.GUID        = US_Util::new_guid();
   current.coeff1      = coef[1];
   current.coeff2      = coef[2];
   current.report      = fileText;
   current.lastUpdated = QDate::currentDate();
   current.omega2t     = 0.0;     // replace ??

   // Let's verify that the experiment GUID is in the db
   // and matches the current runID
   auto db = US_DBProvider::open();

   if ( db->lastErrno() != US_DB2::OK )
   {
      QMessageBox::information(this,
             tr("Error"),
             tr("Database connectivity error"));

      return;
   }

   // Let's see if we can find the run ID
   QStringList q("get_experiment_info_by_runID");
   q << runID
     << QString::number(US_Settings::us_inv_ID());
   db->query( q );

   if ( db->lastErrno() == US_DB2::NOROWS )
   {
      QMessageBox::information(this,
             tr("Error"),
             tr("The current runID cannot be found in the database"));

      return;
   }

   // Ok, let's get more info
   db->next();
   current.calibrationExperimentID   = db->value( 1 ).toString().toInt();
   current.calibrationExperimentGUID = db->value( 2 ).toString();
   current.rotorID                   = db->value( 6 ).toString().toInt();

   q.clear();
   q  << "get_rotor_info"
      << QString::number(current.rotorID);
   db->query( q );
   db->next();
   current.rotorGUID = db->value( 0 ).toString();
   const QString name = db->value( 1 ).toString();
   if ( !name.isEmpty() )
   {
      const QString line = "CALIBRATION REPORT FOR ROTOR: ";
      fileText.replace( line + rotor + "\n", line + name + "\n" );
      rotor          = name;
      current.report = fileText;
   }

   US_RotorGui* rotorDialog = new US_RotorGui(
                              current,                    // calibration data
                              true,                       // this is a new calibration
                              false,                      // signal wanted
                              US_Disk_DB_Controls::DB);  // disk or db

   rotorDialog->exec();

}

// locate the corresponding triple for a particular cell/channel combination
void US_RotorCalibration::findTriple()
{
   pb_accept->setEnabled(true);
   current_triple = 0;
   while(current_triple < allData.size())
   {
      if (current_cell == allData[current_triple].cell
          && current_channel == (QString) allData[current_triple].channel)
      {
         break;
      }
      current_triple ++;
   }
   if ( current_triple >= allData.size() )
   {
      // No data for this cell and channel
      current_triple = allData.size() - 1;
      cb_assigned->setChecked( false );
      return;
   }
   if (top_of_cell)
   {
      cb_assigned->setChecked(limit[current_triple].used[0]);
   }
   else
   {
      cb_assigned->setChecked(limit[current_triple].used[1]);
   }
   if (current_triple == allData.size()-1)
   {
      pb_accept->setEnabled(false);
   }
}

void US_RotorCalibration::update_used()
{
   cb_assigned->setChecked(false);
   if (top_of_cell)
   {
      limit[current_triple].used[0] = false;
   }
   else
   {
      limit[current_triple].used[1] = false;
   }
}

void US_RotorCalibration::update_plot()
{
   newlimit = false;
   plot->btnZoom->setChecked(false);
   plotAll();
   plot->btnZoom->setChecked(true);
   newlimit = true;
}

void US_RotorCalibration::update_cell(double val)
{
   current_cell = (int) val;
   findTriple();
   update_plot();
}

void US_RotorCalibration::update_channel(double val)
{
   current_channel = QString( QChar( 'A' + (int) val - 1 ) );
   findTriple();
   update_plot();
}

void US_RotorCalibration::update_position()
{
   top_of_cell = rb_top->isChecked();
   update_plot();
}

void US_RotorCalibration::view()
{
   US_Editor *edit = new US_Editor (US_Editor::LOAD, true);
   edit->setWindowTitle(tr("Rotor Calibration Report"));
   edit->move(this->pos() + QPoint(100, 100));
   edit->resize(600, 500);
   edit->e->setFont(US_Widgets::fixedFont());
   edit->e->setText(fileText);
   edit->show();
}

void US_RotorCalibration::changeLambda(int l)
{
   current_triple = l;
   zoomed = false;
   bounds.clear();
   bounds_rect.clear();
//   use_6channel();
   le_instructions->setText(tr("Please zoom all useful vertical regions..."));
   update_plot();
}

void US_RotorCalibration::changeminrpm(QString str)
{
	minrpm = str.toInt();
}
