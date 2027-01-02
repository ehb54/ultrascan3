//! \file test_us_pcsa_rpscan_gui.cpp
//! \brief The PCSA alpha scan, with one and two threads.
//!
//! A scan in which every solute is cut must stop with a message and leave no
//! curve to pick from.  A scan with solutes plots finite values that do not
//! depend on the thread count.

#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScopedPointer>
#include <QTemporaryDir>
#include <QTimer>
#include <cmath>
#include <cstring>
#include <qwt_counter.h>
#include <qwt_plot.h>
#include <qwt_plot_curve.h>

#include "us3_gui_test_main.h"
#include "us_dataIO.h"
#include "us_rpscan.h"
#include "us_settings.h"
#include "us_solve_sim.h"
#include "us_util.h"

namespace
{
// A small velocity dataset with one sharpening-free moving boundary
QString make_dataset( const QString& work, US_SolveSim::DataSet& dset )
{
   const QString      runID    = "testpcsascan";
   const QString      aucname  = runID + ".RI.1.A.260.auc";
   const QString      editname = runID + ".e1.RI.1.A.260.xml";

   US_DataIO::RawData raw;
   memcpy( raw.type, "RI", 2 );
   raw.cell        = 1;
   raw.channel     = 'A';
   raw.description = "PCSA alpha scan test data";
   US_Util::uuid_parse( "00000000-0000-4000-8000-000000007c5a", (uchar*) raw.rawGUID );
   for ( int rr = 0; rr <= 100; rr++ )
   {
      raw.xvalues << 5.95 + rr * 0.012;
   }
   for ( int ss = 0; ss < 15; ss++ )
   {
      US_DataIO::Scan scan;
      scan.temperature  = 20.0;
      scan.rpm          = 60000.0;
      scan.seconds      = 600.0 + 400.0 * ss;
      scan.omega2t      = 6.2832e3 * 6.2832e3 * ( scan.seconds - 100.0 );
      scan.wavelength   = 260.0;
      scan.plateau      = 0.0;
      scan.delta_r      = 0.012;
      scan.nz_stddev    = false;
      scan.interpolated = QByteArray( ( raw.xvalues.size() + 7 ) / 8, '\0' );
      const double rmid = 5.905 * exp( 4.0e-13 * scan.omega2t );
      for ( double radius : raw.xvalues )
      {
         scan.rvalues << 0.25 * ( 1.0 + std::erf( ( radius - rmid ) / 0.08 ) );
      }
      raw.scanData << scan;
   }

   US_DataIO::EditValues ev;
   ev.expType    = "Velocity";
   ev.runID      = runID;
   ev.cell       = "1";
   ev.channel    = "A";
   ev.wavelength = "260";
   ev.editGUID   = "00000000-0000-4000-8000-000000007c5b";
   ev.dataGUID   = US_Util::uuid_unparse( (uchar*) raw.rawGUID );
   ev.meniscus   = 5.905;
   ev.bottom     = 7.2;
   ev.rangeLeft  = 6.0;
   ev.rangeRight = 7.1;
   ev.plateau    = 7.0;
   ev.baseline   = 7.12;
   ev.ODlimit    = 1.5;

   if ( US_DataIO::writeRawData( work + "/" + aucname, raw ) != US_DataIO::OK ||
        US_DataIO::writeEdits( work + "/" + editname, ev ) != US_DataIO::OK ||
        US_DataIO::loadData( work, editname, dset.run_data ) != US_DataIO::OK )
   {
      return "cannot write or load the data files";
   }

   dset.simparams.initFromData( nullptr, dset.run_data, true );
   dset.viscosity       = 1.001940;
   dset.density         = 0.998234;
   dset.compress        = 0.0;
   dset.temperature     = 20.0;
   dset.vbar20          = 0.72;
   dset.vbartb          = 0.72;
   dset.s20w_correction = 1.0;
   dset.D20w_correction = 1.0;
   dset.solute_type     = 0;
   dset.manual          = false;
   return QString();
}

QPushButton* button( QWidget* dialog, const QString& text )
{
   for ( QPushButton* pb : dialog->findChildren<QPushButton*>() )
   {
      if ( pb->text() == text )
      {
         return pb;
      }
   }

   return nullptr;
}

bool has_line_text( QWidget* dialog, const QString& part )
{
   for ( QLineEdit* le : dialog->findChildren<QLineEdit*>() )
   {
      if ( le->text().contains( part ) )
      {
         return true;
      }
   }

   return false;
}

// The points of all plotted curves, curve by curve
QVector<QPointF> curve_points( QWidget* dialog )
{
   QVector<QPointF> points;
   const QwtPlot*   plot = dialog->findChild<QwtPlot*>();

   for ( const QwtPlotItem* item : plot->itemList( QwtPlotItem::Rtti_PlotCurve ) )
   {
      const auto* curve = static_cast<const QwtPlotCurve*>( item );

      for ( size_t ii = 0; ii < curve->dataSize(); ii++ )
      {
         points << curve->sample( static_cast<int>( ii ) );
      }
   }

   return points;
}
} // namespace

class US_PcsaRpScanGuiTest : public QObject
{
      Q_OBJECT

   private slots:
      void initTestCase()
      {
         QVERIFY( work.isValid() );
         const QString error = make_dataset( work.path(), dset );
         QVERIFY2( error.isEmpty(), qPrintable( error ) );

         for ( int ii = 1; ii <= 8; ii++ )
         {
            mrec.isolutes << US_ZSolute( ii * 1.0e-13, 1.3, dset.vbar20 );
         }
         mrec.str_y = 1.3;
         mrec.end_y = 1.3;
         mrec.par1  = 1.3;
         mrec.par2  = 0.0;
      }

      void cleanup()
      {
         US_Settings::set_debug_text( QStringList() );
      }

      void everySoluteCut_data()
      {
         QTest::addColumn<int>( "threads" );
         QTest::newRow( "one thread" ) << 1;
         QTest::newRow( "two threads" ) << 2;
      }

      void everySoluteCut()
      {
         QFETCH( int, threads );
         US_Settings::set_debug_text( QStringList( { "rmsCutoff=1e30" } ) );

         int                       nthr  = threads;
         double                    alpha = 0.25;
         QScopedPointer<US_RpScan> dialog( new_dialog( nthr, alpha ) );
         QStringList               messages = run_scan( dialog.data() );

         QCOMPARE( messages.size(), 1 );
         QVERIFY2( messages[0].contains( "No solute" ), qPrintable( messages[0] ) );
         QVERIFY( has_line_text( dialog.data(), "No solute" ) );
         QVERIFY( QApplication::overrideCursor() == nullptr );
         QVERIFY( curve_points( dialog.data() ).isEmpty() );

         // Neither a pick on the empty plot nor Accept changes the alpha
         QVERIFY(
            QMetaObject::invokeMethod( dialog.data(), "mouse", Qt::DirectConnection, Q_ARG( QPointF, QPointF( 1.0, 1.0 ) ) ) );
         QVERIFY( curve_points( dialog.data() ).isEmpty() );
         button( dialog.data(), "Accept" )->click();
         QCOMPARE( alpha, 0.25 );
      }

      void scanWithSolutes()
      {
         QVector<QPointF> points[2];

         for ( int threads = 1; threads <= 2; threads++ )
         {
            int                       nthr  = threads;
            double                    alpha = 0.0;
            QScopedPointer<US_RpScan> dialog( new_dialog( nthr, alpha ) );

            QCOMPARE( run_scan( dialog.data() ), QStringList() );
            QVERIFY( has_line_text( dialog.data(), "alphas evaluated" ) );
            points[threads - 1] = curve_points( dialog.data() );
            // The V-X line and the alpha points have one sample per alpha
            QVERIFY( points[threads - 1].size() >= 16 );

            for ( const QPointF& point : points[threads - 1] )
            {
               QVERIFY( std::isfinite( point.x() ) && std::isfinite( point.y() ) );
            }

            button( dialog.data(), "Accept" )->click();
            QVERIFY( alpha >= 0.1 && alpha <= 0.8 );
         }

         QCOMPARE( points[1].size(), points[0].size() );

         for ( int ii = 0; ii < points[0].size(); ii++ )
         {
            QCOMPARE( points[1][ii].x(), points[0][ii].x() );
            QCOMPARE( points[1][ii].y(), points[0][ii].y() );
         }
      }

   private:
      // A scan dialog set to the eight alphas 0.1, 0.2, ..., 0.8
      US_RpScan* new_dialog( int& nthr, double& alpha )
      {
         US_RpScan*               dialog   = new US_RpScan( dsets, mrec, nthr, alpha );
         const QList<QwtCounter*> counters = dialog->findChildren<QwtCounter*>();
         counters[0]->setValue( 0.1 );
         counters[1]->setValue( 0.8 );
         counters[2]->setValue( 0.1 );
         dialog->show();
         return dialog;
      }

      // Click "Start Scan" and return the texts of the message boxes it showed
      QStringList run_scan( US_RpScan* dialog )
      {
         QStringList messages;
         QTimer      closer;
         connect( &closer,
                  &QTimer::timeout,
                  this,
                  [&messages]()
                  {
                     if ( auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() ) )
                     {
                        messages << box->text();
                        box->accept();
                     }
                  } );
         closer.start( 20 );
         button( dialog, "Start Scan" )->click();
         return messages;
      }

      QTemporaryDir                work;
      US_SolveSim::DataSet         dset;
      QList<US_SolveSim::DataSet*> dsets = { &dset };
      US_ModelRecord               mrec;
};

US3_GUI_TEST_MAIN( US_PcsaRpScanGuiTest )

#include "test_us_pcsa_rpscan_gui.moc"
