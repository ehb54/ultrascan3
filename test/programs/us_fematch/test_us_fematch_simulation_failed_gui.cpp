//! \file test_us_fematch_simulation_failed_gui.cpp
#include "us3_gui_test_main.h"
#include "us_constants.h"
#include "us_editor.h"
#include "us_fematch.h"
#include "us_math2.h"
#include "us_notify.h"

#include <cmath>
#include <qwt_plot_curve.h>

namespace
{
// Records what the user would have been told, instead of a modal message box
class RecordingNotifier : public US_Notifier
{
   public:
      QList<Kind> kinds;

      void        notify( Kind kind, QWidget*, const QString&, const QString& ) override
      {
         kinds << kind;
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

      void refusedModelDropsTheEarlierResults()
      {
         US_FeMatch fematch;
         load( fematch );

         US_Model ideal;
         ideal.components << component( 4.0e-13, 6.0e-7, 0.5 );
         fematch.model_used = ideal;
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

         // The finite volume solver, which a co-sedimenting buffer needs,
         // refuses a model with associations
         US_CosedComponent cosed;
         cosed.name          = "Sucrose";
         cosed.GUID          = "55555555-5555-5555-5555-555555555555";
         cosed.d_coeff       = 8.0e-6;
         cosed.vbar          = 0.62;
         cosed.conc          = 0.5;
         cosed.dens_coeff[0] = 1.05;
         cosed.visc_coeff[0] = 1.04;
         fematch.solution_rec.buffer.cosed_component << cosed;

         US_Model::Association association;
         association.rcomps << 0 << 1;
         association.stoichs << 2 << -1;
         association.k_d   = 1.0e-4;
         association.k_off = 1.0e-4;
         US_Model reacting;
         reacting.components << component( 4.0e-13, 6.0e-7, 0.4 ) << component( 6.4e-13, 4.8e-7, 0.1 );
         reacting.associations << association;
         fematch.model_used = reacting;
         fematch.simulate_model();

         QCOMPARE( notifier->kinds.size(), 1 );
         QVERIFY( notifier->kinds.first() == US_Notifier::Kind::Critical );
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

         // The run controls are back, for another attempt
         QVERIFY( fematch.pb_simumodel->isEnabled() );
         QVERIFY( QApplication::overrideCursor() == nullptr );

         // Without a simulation there is no report to show or save
         fematch.view_report();
         QVERIFY( fematch.findChildren<US_Editor*>().isEmpty() );
         fematch.save_data();
         QVERIFY( fematch.eplotcd.isNull() );
      }

   private:
      QSharedPointer<RecordingNotifier> notifier;

      static QList<QPushButton*>        result_buttons( const US_FeMatch& fematch )
      {
         return { fematch.pb_view, fematch.pb_save, fematch.pb_distrib, fematch.pb_plot3d, fematch.pb_plotres };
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
         fematch.choose_speed_steps();
         fematch.pb_simumodel->setEnabled( true );
      }
};

US3_GUI_TEST_MAIN( US_FeMatchSimulationFailedTest )
#include "test_us_fematch_simulation_failed_gui.moc"
