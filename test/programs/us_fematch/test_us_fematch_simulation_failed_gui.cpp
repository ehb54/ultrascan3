//! \file test_us_fematch_simulation_failed_gui.cpp
#include "us3_gui_test_main.h"
#include "us_constants.h"
#include "us_editor.h"
#include "us_fematch.h"
#include "us_math2.h"
#include "us_notify.h"

#include <QMessageBox>
#include <QStandardItemModel>
#include <QTimer>
#include <cmath>
#include <qwt_plot_curve.h>

namespace
{
// Records what the user would have been told, instead of a modal message box
class RecordingNotifier : public US_Notifier
{
   public:
      QList<Kind> kinds;
      QStringList texts;

      void        notify( Kind kind, QWidget*, const QString&, const QString& text ) override
      {
         kinds << kind;
         texts << text;
      }
};

// One speed, its scan times and omega-squared-t consistent with an acceleration
// that passes the time state check, which would otherwise ask in a dialog
US_DataIO::EditedData edited_data()
{
   const int             rpm    = 50000;
   const int             points = 60;
   const double          w2     = sq( rpm * M_PI / 30.0 );

   US_DataIO::EditedData edata{};
   edata.runID       = "fematch_failed";
   edata.editID      = "1";
   edata.dataType    = "RA";
   edata.cell        = "1";
   edata.channel     = "A";
   edata.wavelength  = "260";
   edata.description = "synthetic data";
   edata.meniscus    = 5.9;
   edata.bottom      = 7.2;
   edata.baseline    = 6.1;
   for ( int jj = 0; jj < points; jj++ )
   {
      edata.xvalues << 6.0 + 1.1 * jj / ( points - 1 );
   }
   for ( int ii = 0; ii < 6; ii++ )
   {
      US_DataIO::Scan scan;
      scan.seconds     = 600 + 600 * ii;
      scan.rpm         = rpm;
      scan.omega2t     = w2 * ( scan.seconds - 100.0 );
      scan.temperature = 20.0;
      scan.wavelength  = 260.0;
      for ( int jj = 0; jj < points; jj++ )
      {
         scan.rvalues << 0.5 / ( 1.0 + std::exp( -( jj - 8 * ii - 10 ) / 3.0 ) );
      }
      edata.scanData << scan;
   }
   return edata;
}

US_Model::SimulationComponent component( double s, double D, double concentration )
{
   US_Model::SimulationComponent sc;
   sc.s                    = s;
   sc.D                    = D;
   sc.signal_concentration = concentration;
   sc.vbar20               = TYPICAL_VBAR;
   sc.f_f0                 = 1.2;
   sc.mw                   = 5.0e4;
   return sc;
}

US_Model ideal_model()
{
   US_Model model;
   model.components << component( 4.0e-13, 6.0e-7, 0.5 );
   return model;
}

US_Model reacting_model()
{
   US_Model::Association association;
   association.rcomps << 0 << 1;
   association.stoichs << 2 << -1;
   association.k_d   = 1.0e-4;
   association.k_off = 1.0e-4;

   US_Model model;
   model.components << component( 4.0e-13, 6.0e-7, 0.4 ) << component( 6.4e-13, 4.8e-7, 0.1 );
   model.associations << association;
   return model;
}

US_CosedComponent sucrose()
{
   US_CosedComponent cosed;
   cosed.name          = "Sucrose";
   cosed.GUID          = "55555555-5555-5555-5555-555555555555";
   cosed.d_coeff       = 8.0e-6;
   cosed.vbar          = 0.62;
   cosed.conc          = 0.5;
   cosed.dens_coeff[0] = 1.05;
   cosed.visc_coeff[0] = 1.04;
   return cosed;
}

// The advanced dialog's mesh chooser
QComboBox* mesh_chooser( const US_AdvancedFem& dialog )
{
   for ( QComboBox* combo : dialog.findChildren<QComboBox*>() )
   {
      if ( combo->findText( "Claverie Mesh" ) >= 0 )
      {
         return combo;
      }
   }
   return nullptr;
}

bool offered( const QComboBox* combo, int index )
{
   const QStandardItemModel* items = qobject_cast<const QStandardItemModel*>( combo->model() );
   return items != nullptr && items->item( index )->isEnabled();
}

QPushButton* push_button( const QWidget* parent, const QString& text )
{
   for ( QPushButton* button : parent->findChildren<QPushButton*>() )
   {
      if ( button->text() == text )
      {
         return button;
      }
   }
   return nullptr;
}

// Press \a button in the acceleration warning once it is up, and record its title
void answer_warning( const QString& button, QStringList* titles, int tries = 250 )
{
   QTimer::singleShot( 20,
                       qApp,
                       [button, titles, tries]()
                       {
                          auto*        box    = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() );
                          QPushButton* answer = box != nullptr ? push_button( box, button ) : nullptr;
                          if ( answer == nullptr )
                          {
                             if ( tries > 0 )
                             {
                                answer_warning( button, titles, tries - 1 );
                             }
                             return;
                          }
                          *titles << box->windowTitle();
                          answer->click();
                       } );
}

int simulation_curves( const QwtPlot* plot )
{
   int count = 0;
   for ( const QwtPlotItem* item : plot->itemList( QwtPlotItem::Rtti_PlotCurve ) )
   {
      if ( item->title().text().startsWith( "SimCurve" ) )
      {
         count++;
      }
   }
   return count;
}
} // namespace

class US_FeMatchSimulationFailedTest : public QObject
{
      Q_OBJECT

   private slots:
      void initTestCase()
      {
         notifier = QSharedPointer<RecordingNotifier>::create();
         US_Notify::setNotifierForTests( notifier );
      }

      void cleanupTestCase()
      {
         US_Notify::setNotifierForTests( {} );
      }

      void init()
      {
         notifier->kinds.clear();
         notifier->texts.clear();
      }

      void refusedModelDropsTheEarlierResults()
      {
         US_FeMatch fematch;
         load( fematch );

         fematch.model_used = ideal_model();
         fematch.simulate_model();

         QVERIFY( notifier->kinds.isEmpty() );
         QVERIFY( fematch.haveSim );
         QVERIFY( !fematch.resids.isEmpty() );
         QVERIFY( fematch.le_variance->text() != "0.0" );
         QVERIFY( fematch.le_rmsd->text() != "0.0" );
         for ( const QPushButton* button : result_buttons( fematch ) )
         {
            QVERIFY2( button->isEnabled(), qPrintable( button->text() ) );
         }
         QVERIFY( !fematch.rbmapd.isNull() );
         QVERIFY( !fematch.eplotcd.isNull() );
         QVERIFY( !fematch.resplotd.isNull() );
         QVERIFY( simulation_curves( fematch.data_plot2 ) > 0 );
         const QPointer<US_Editor> report  = open_report( fematch );
         const QPointer<US_Plot3D> surface = open_3d_plot( fematch );
         QVERIFY( !report.isNull() && report->isVisible() );
         QVERIFY( !surface.isNull() && surface->isVisible() );

         // The finite volume solver, which a co-sedimenting buffer needs,
         // refuses a model with associations
         fematch.solution_rec.buffer.cosed_component << sucrose();
         fematch.model_used = reacting_model();
         fematch.simulate_model();

         QCOMPARE( notifier->kinds.size(), 1 );
         QVERIFY( notifier->kinds.first() == US_Notifier::Kind::Critical );
         verify_results_dropped( fematch );
         if ( QTest::currentTestFailed() )
         {
            return;
         }
         QTRY_VERIFY( report.isNull() );
         QTRY_VERIFY( surface.isNull() || !surface->isVisible() );
         QVERIFY2( notifier->texts.first().contains( "reacting/associating" ), qPrintable( notifier->texts.first() ) );

         // The run controls are back, for another attempt
         QVERIFY( fematch.pb_simumodel->isEnabled() );
         QVERIFY( QApplication::overrideCursor() == nullptr );

         // Without a simulation there is no report to show or save
         fematch.view_report();
         QVERIFY( fematch.findChildren<US_Editor*>().isEmpty() );
         fematch.save_data();
         QVERIFY( fematch.eplotcd.isNull() );
      }

      void newSolutionDropsTheEarlierResults()
      {
         US_FeMatch fematch;
         load( fematch );
         fematch.model_used = ideal_model();
         fematch.simulate_model();
         QVERIFY( fematch.haveSim );
         const QPointer<US_Editor> report  = open_report( fematch );
         const QPointer<US_Plot3D> surface = open_3d_plot( fematch );
         QVERIFY( !report.isNull() && report->isVisible() );
         QVERIFY( !surface.isNull() && surface->isVisible() );

         US_Solution solution_b;
         solution_b.solutionDesc       = "Solution B";
         solution_b.commonVbar20       = 0.71;
         solution_b.buffer.description = "buffer B";
         fematch.updateSolution( solution_b );

         QCOMPARE( fematch.le_solution->text(), QString( "Solution B" ) );
         verify_results_dropped( fematch );
         if ( QTest::currentTestFailed() )
         {
            return;
         }
         QTRY_VERIFY( report.isNull() );
         QTRY_VERIFY( surface.isNull() || !surface->isVisible() );

         // No report of Solution A's simulation can be opened under Solution B
         fematch.view_report();
         QVERIFY( fematch.findChildren<US_Editor*>().isEmpty() );
      }

      void acceptedAdvancedSettingsDropTheEarlierResults()
      {
         US_FeMatch fematch;
         load( fematch );
         fematch.model_loaded = ideal_model();
         fematch.model_used   = fematch.model_loaded;
         fematch.simulate_model();
         QVERIFY( fematch.haveSim );

         // Cancel changes nothing, so the results stay
         fematch.advanced();
         QPushButton* cancel = push_button( fematch.advdiag, "Cancel" );
         US3_QVERIFY( cancel != nullptr );
         cancel->click();
         QVERIFY( fematch.haveSim );
         QVERIFY( fematch.pb_view->isEnabled() );

         fematch.advanced();
         QPushButton* accept = push_button( fematch.advdiag, "Accept" );
         US3_QVERIFY( accept != nullptr );
         accept->click();
         verify_results_dropped( fematch );
      }

      void abortedWarningDropsTheEarlierResults()
      {
         US_FeMatch fematch;
         load( fematch );
         // Scans that imply a slow acceleration, which every run asks about
         for ( US_DataIO::Scan& scan : fematch.dataList[0].scanData )
         {
            scan.omega2t = sq( scan.rpm * M_PI / 30.0 ) * ( scan.seconds - 500.0 );
         }
         QStringList warnings;

         fematch.model_used = ideal_model();
         answer_warning( "Continue", &warnings );
         fematch.simulate_model();

         QCOMPARE( warnings.size(), 1 );
         QVERIFY2( warnings.first().contains( "Low Acceleration" ), qPrintable( warnings.first() ) );
         QVERIFY( fematch.haveSim );
         QCOMPARE( fematch.simparams.meshType, US_SimulationParameters::ASTFEM );
         QVERIFY( fematch.le_rmsd->text() != "0.0" );
         const QPointer<US_Editor> report  = open_report( fematch );
         const QPointer<US_Plot3D> surface = open_3d_plot( fematch );
         QVERIFY( !report.isNull() && report->isVisible() );
         QVERIFY( !surface.isNull() && surface->isVisible() );

         // A non-ideal model needs the finite volume solver
         fematch.model_used.components[0].sigma = 1.0e-2;
         answer_warning( "Abort", &warnings );
         fematch.simulate_model();

         QCOMPARE( warnings.size(), 2 );
         // Preparation had already replaced the earlier run's settings
         QCOMPARE( fematch.simparams.meshType, US_SimulationParameters::ASTFVM );
         QCOMPARE( fematch.simparams.gridType, US_SimulationParameters::MOVING );
         verify_results_dropped( fematch );
         if ( QTest::currentTestFailed() )
         {
            return;
         }
         QTRY_VERIFY( report.isNull() );
         QTRY_VERIFY( surface.isNull() || !surface->isVisible() );
         QVERIFY( notifier->kinds.isEmpty() );
         QVERIFY( QApplication::overrideCursor() == nullptr );
         QVERIFY( fematch.pb_simumodel->isEnabled() );

         // Neither slot makes a report when called directly
         fematch.view_report();
         QVERIFY( fematch.findChildren<US_Editor*>().isEmpty() );
         fematch.save_data();
         QVERIFY( fematch.eplotcd.isNull() );
         QVERIFY( !QDir( US_Settings::reportDir() + "/" + fematch.runID ).exists() );

         answer_warning( "Continue", &warnings );
         fematch.simulate_model();

         QCOMPARE( warnings.size(), 3 );
         QVERIFY( fematch.haveSim );
         QVERIFY( fematch.le_rmsd->text() != "0.0" );
         for ( const QPushButton* button : result_buttons( fematch ) )
         {
            QVERIFY2( button->isEnabled(), qPrintable( button->text() ) );
         }
         QVERIFY( QApplication::overrideCursor() == nullptr );
      }

      void fileMeshIsNotOffered()
      {
         US_Model               model = ideal_model();
         QMap<QString, QString> values;
         values["meshtype"] = "File: \"$ULTRASCAN/mesh.dat\"";
         US_AdvancedFem   dialog( &model, values );
         const QComboBox* mesh = mesh_chooser( dialog );

         US3_QVERIFY( mesh != nullptr );
         QVERIFY( mesh->itemText( 3 ).startsWith( "File:" ) );
         QVERIFY( !offered( mesh, 3 ) );
         QCOMPARE( mesh->currentIndex(), 0 );
      }

      void storedFileMeshIsNotSimulated()
      {
         US_FeMatch fematch;
         load( fematch );
         fematch.adv_vals["meshtype"] = "File: \"$ULTRASCAN/mesh.dat\"";
         fematch.adv_vals["modified"] = "true";
         fematch.model_used           = ideal_model();
         fematch.simulate_model();

         QCOMPARE( fematch.simparams.meshType, US_SimulationParameters::ASTFEM );
         QVERIFY( fematch.haveSim );
      }

      void onlyAZeroBandVolumeIsAStandardCell_data()
      {
         QTest::addColumn<QString>( "band_volume" );
         QTest::addColumn<bool>( "band_forming" );
         QTest::newRow( "0.1 uL" ) << "0.0001" << true;
         QTest::newRow( "0.5 uL" ) << "0.0005" << true;
         QTest::newRow( "none" ) << "0" << false;
      }

      void onlyAZeroBandVolumeIsAStandardCell()
      {
         QFETCH( QString, band_volume );
         QFETCH( bool, band_forming );

         US_FeMatch fematch;
         load( fematch );

         // A run in a band-forming centerpiece (abstract centerpiece 7)
         const QString run = "fematch_band";
         const QString dir = US_Settings::resultDir() + "/" + run;
         QVERIFY( QDir().mkpath( dir ) );
         QFile xml( dir + "/" + run + ".RA.xml" );
         QVERIFY( xml.open( QIODevice::WriteOnly | QIODevice::Text ) );
         xml.write( "<experiment><dataset cell=\"1\" channel=\"A\"><centerpiece id=\"7\"/></dataset></experiment>\n" );
         xml.close();
         fematch.dataList[0].runID      = run;
         fematch.runID                  = run;
         // Kept where the test has no centerpiece list to read
         fematch.simparams.band_forming = true;

         fematch.adv_vals["bandvolume"] = band_volume;
         fematch.model_used             = ideal_model();
         fematch.simulate_model();

         QCOMPARE( fematch.simparams.band_forming, band_forming );
         QCOMPARE( fematch.simparams.band_volume, band_volume.toDouble() );
      }

      void reactingModelIsNotOfferedAstfvm()
      {
         const QString          astfvm = "AST Finite Volume Method (ASTFVM)";
         QMap<QString, QString> values;
         values["meshtype"] = astfvm;

         US_Model       ideal = ideal_model();
         US_AdvancedFem for_ideal( &ideal, values );
         QVERIFY( offered( mesh_chooser( for_ideal ), 4 ) );
         QCOMPARE( mesh_chooser( for_ideal )->currentText(), astfvm );

         US_Model         reacting = reacting_model();
         US_AdvancedFem   for_reacting( &reacting, values );
         const QComboBox* mesh = mesh_chooser( for_reacting );
         QVERIFY( !offered( mesh, 4 ) );
         QCOMPARE( mesh->currentIndex(), 0 );
      }

      // The solver that compressibility calls for refuses reactions too
      void compressibleBufferRefusesAReactingModel()
      {
         US_FeMatch fematch;
         load( fematch );
         fematch.le_compress->setText( "4.0e-10" );
         fematch.model_used = reacting_model();
         fematch.simulate_model();

         QCOMPARE( notifier->kinds.size(), 1 );
         QVERIFY2( notifier->texts.first().contains( "reacting/associating" ), qPrintable( notifier->texts.first() ) );
         QVERIFY( !fematch.haveSim );
      }

      // A refusal by the solver itself keeps the general notice
      void solverRefusalIsReported()
      {
         US_FeMatch fematch;
         load( fematch );
         // The same component twice in one layer forms no gradient
         fematch.solution_rec.buffer.cosed_component << sucrose() << sucrose();
         fematch.model_used = ideal_model();
         fematch.simulate_model();

         QCOMPARE( notifier->kinds.size(), 1 );
         QVERIFY2( notifier->texts.first().contains( "could not be simulated" ), qPrintable( notifier->texts.first() ) );
         verify_results_dropped( fematch );
      }

   private:
      QSharedPointer<RecordingNotifier> notifier;

      static QList<QPushButton*>        result_buttons( const US_FeMatch& fematch )
      {
         return { fematch.pb_view, fematch.pb_save, fematch.pb_distrib, fematch.pb_plot3d, fematch.pb_plotres };
      }

      static QPointer<US_Editor> open_report( US_FeMatch& fematch )
      {
         fematch.view_report();
         return fematch.report_dialog;
      }

      // The plot window Plot 3D's controls open
      static QPointer<US_Plot3D> open_3d_plot( US_FeMatch& fematch )
      {
         fematch.eplotcd->do_3dplot();
         return fematch.eplotcd->widget_3dplot();
      }

      static void verify_results_dropped( const US_FeMatch& fematch )
      {
         QVERIFY( !fematch.haveSim );
         QVERIFY( fematch.resids.isEmpty() );
         QCOMPARE( fematch.le_variance->text(), QString( "0.0" ) );
         QCOMPARE( fematch.le_rmsd->text(), QString( "0.0" ) );
         for ( const QPushButton* button : result_buttons( fematch ) )
         {
            QVERIFY2( !button->isEnabled(), qPrintable( button->text() ) );
         }
         QVERIFY( fematch.rbmapd.isNull() );
         QVERIFY( fematch.eplotcd.isNull() );
         QVERIFY( fematch.resplotd.isNull() );
         QCOMPARE( simulation_curves( fematch.data_plot2 ), 0 );
         QVERIFY( fematch.data_plot1->itemList( QwtPlotItem::Rtti_PlotCurve ).isEmpty() );
      }

      // What Load Experiment and Load Model leave behind, without their dialogs
      static void load( US_FeMatch& fematch )
      {
         fematch.dkdb_cntrls->set_disk();

         const US_DataIO::EditedData edata = edited_data();
         US_DataIO::RawData          raw;
         raw.cell        = 1;
         raw.channel     = 'A';
         raw.description = edata.description;

         fematch.dataList << edata;
         fematch.rawList << raw;
         fematch.triples << "1 / A / 260";
         fematch.lw_triples->addItem( fematch.triples.first() );
         fematch.lw_triples->setCurrentRow( 0 );
         fematch.allExcls.fill( QList<int>(), 1 );
         fematch.edata                     = &fematch.dataList[0];
         fematch.runID                     = edata.runID;
         fematch.scanCount                 = edata.scanData.size();
         fematch.solution_rec.commonVbar20 = TYPICAL_VBAR;
         fematch.dataLoaded                = true;
         fematch.is_dmga_mc                = false; // As loading a single model sets it
         fematch.choose_speed_steps();
         fematch.pb_simumodel->setEnabled( true );
      }
};

US3_GUI_TEST_MAIN( US_FeMatchSimulationFailedTest )
#include "test_us_fematch_simulation_failed_gui.moc"
