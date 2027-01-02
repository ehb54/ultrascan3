//! \file test_us_pcsa_rpscan_gui.cpp
//! \brief The PCSA alpha scan, with one and two threads.
//!
//! A scan in which every solute is cut, or whose alpha range is not usable,
//! must stop with a message and leave no curve to pick from.  A scan with
//! solutes plots finite values that do not depend on the thread count, for
//! any number of alphas, and that match a fit at each alpha.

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
// A small velocity dataset with one sharpening-free moving boundary, its
// readings multiplied by scale
QString make_dataset( const QString& work, US_SolveSim::DataSet& dset, double scale = 1.0 )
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
         scan.rvalues << scale * 0.25 * ( 1.0 + std::erf( ( radius - rmid ) / 0.08 ) );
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

// The points of the alpha points curve: one per alpha
QVector<QPointF> alpha_points( QWidget* dialog )
{
   QVector<QPointF> points;
   const QwtPlot*   plot = dialog->findChild<QwtPlot*>();

   for ( const QwtPlotItem* item : plot->itemList( QwtPlotItem::Rtti_PlotCurve ) )
   {
      const auto* curve = static_cast<const QwtPlotCurve*>( item );

      if ( curve->title().text() != "Alpha Points" )
      {
         continue;
      }

      for ( size_t ii = 0; ii < curve->dataSize(); ii++ )
      {
         points << curve->sample( static_cast<int>( ii ) );
      }
   }

   return points;
}

QString selected_alpha( QWidget* dialog )
{
   // The only line edit of the dialog that can be edited
   for ( QLineEdit* le : dialog->findChildren<QLineEdit*>() )
   {
      if ( !le->isReadOnly() && qobject_cast<QwtCounter*>( le->parentWidget() ) == nullptr )
      {
         return le->text();
      }
   }

   return QString();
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

      void defaultRange()
      {
         int                       nthr  = 2;
         double                    alpha = 0.0;
         QScopedPointer<US_RpScan> dialog( new US_RpScan( dsets, mrec, nthr, alpha ) );
         dialog->show();

         QCOMPARE( run_scan( dialog.data() ), QStringList() );
         QCOMPARE( alpha_points( dialog.data() ).size(), 40 ); // 0.020 to 0.800 by 0.020
      }

      void unusableRange_data()
      {
         QTest::addColumn<double>( "start" );
         QTest::addColumn<double>( "end" );
         QTest::addColumn<double>( "increment" );
         QTest::addColumn<int>( "threads" );
         QTest::addColumn<QString>( "expected" );

         for ( int threads : { 1, 2 } )
         {
            const QByteArray suffix = threads == 1 ? ", one thread" : ", two threads";
            QTest::newRow( "increment zero" + suffix ) << 0.1 << 0.8 << 0.0 << threads << "increment is zero";
            QTest::newRow( "end below start" + suffix ) << 0.8 << 0.1 << 0.1 << threads << "below";
            QTest::newRow( "end just below start" + suffix ) << 0.2 << 0.19 << 0.1 << threads << "below";
            QTest::newRow( "too many alphas" + suffix ) << 0.0 << 1000.0 << 0.001 << threads << "more than";
         }
      }

      void unusableRange()
      {
         QFETCH( double, start );
         QFETCH( double, end );
         QFETCH( double, increment );
         QFETCH( int, threads );
         QFETCH( QString, expected );

         int                       nthr  = threads;
         double                    alpha = 0.25;
         QScopedPointer<US_RpScan> dialog( new_dialog( nthr, alpha ) );

         // A good scan first: the refused one must not keep its curve
         QCOMPARE( run_scan( dialog.data() ), QStringList() );
         set_range( dialog.data(), start, end, increment );
         const QStringList messages = run_scan( dialog.data() );

         QCOMPARE( messages.size(), 1 );
         QVERIFY2( messages[0].contains( expected ), qPrintable( messages[0] ) );
         QVERIFY( has_line_text( dialog.data(), expected ) );
         QVERIFY( QApplication::overrideCursor() == nullptr );
         QVERIFY( curve_points( dialog.data() ).isEmpty() );
         button( dialog.data(), "Accept" )->click();
         QCOMPARE( alpha, 0.25 );
      }

      void fewAlphas_data()
      {
         QTest::addColumn<double>( "start" );
         QTest::addColumn<double>( "end" );
         QTest::addColumn<double>( "increment" );
         QTest::addColumn<int>( "threads" );
         QTest::addColumn<int>( "count" );

         QTest::newRow( "one alpha, one thread" ) << 0.2 << 0.2 << 0.1 << 1 << 1;
         QTest::newRow( "one alpha, increment zero" ) << 0.2 << 0.2 << 0.0 << 1 << 1;
         QTest::newRow( "one alpha, eight threads" ) << 0.2 << 0.2 << 0.1 << 8 << 1;
         QTest::newRow( "two alphas, one thread" ) << 0.2 << 0.3 << 0.1 << 1 << 2;
         QTest::newRow( "two alphas, eight threads" ) << 0.2 << 0.3 << 0.1 << 8 << 2;
         QTest::newRow( "three alphas, three threads" ) << 0.2 << 0.4 << 0.1 << 3 << 3;
         QTest::newRow( "three alphas, eight threads" ) << 0.2 << 0.4 << 0.1 << 8 << 3;
         QTest::newRow( "four alphas, two threads" ) << 0.2 << 0.5 << 0.1 << 2 << 4;
         QTest::newRow( "seven alphas, eight threads" ) << 0.2 << 0.8 << 0.1 << 8 << 7;
         // The count is rounded:  here the last alpha is 0.9
         QTest::newRow( "increment not dividing the range" ) << 0.1 << 0.8 << 0.4 << 2 << 3;
         QTest::newRow( "forty alphas, eight threads" ) << 0.02 << 0.8 << 0.02 << 8 << 40;
      }

      void fewAlphas()
      {
         QFETCH( double, start );
         QFETCH( double, end );
         QFETCH( double, increment );
         QFETCH( int, threads );
         QFETCH( int, count );

         check_scan( start, end, increment, threads, count );
      }

      void startAlphaZero_data()
      {
         QTest::addColumn<int>( "threads" );
         QTest::newRow( "one thread" ) << 1;
         QTest::newRow( "two threads" ) << 2;
      }

      void startAlphaZero()
      {
         QFETCH( int, threads );
         check_scan( 0.0, 0.8, 0.1, threads, 9 );
      }

      void manyAlphas()
      {
         // Nearly the largest scan:  its results must not pile up on the stack
         int                       nthr  = 8;
         double                    alpha = 0.0;
         QScopedPointer<US_RpScan> dialog( new_dialog( nthr, alpha ) );
         set_range( dialog.data(), 0.0, 1.0, 0.000101 );

         QCOMPARE( run_scan( dialog.data() ), QStringList() );
         QCOMPARE( alpha_points( dialog.data() ).size(), 9902 );
      }

      void zeroMaxima_data()
      {
         QTest::addColumn<double>( "scale" );
         QTest::newRow( "no concentration" ) << -1.0; // Only the norm is zero
         QTest::newRow( "no signal" ) << 0.0;         // Variance and norm are zero
      }

      void zeroMaxima()
      {
         QFETCH( double, scale );
         US_SolveSim::DataSet flat;
         const QString        error = make_dataset( work.path(), flat, scale );
         QVERIFY2( error.isEmpty(), qPrintable( error ) );
         QList<US_SolveSim::DataSet*> flat_sets = { &flat };

         int                          nthr  = 1;
         double                       alpha = 0.0;
         QScopedPointer<US_RpScan>    dialog( new US_RpScan( flat_sets, mrec, nthr, alpha ) );
         set_range( dialog.data(), 0.1, 0.8, 0.1 );
         dialog->show();

         QCOMPARE( run_scan( dialog.data() ), QStringList() );
         const QVector<QPointF> points = alpha_points( dialog.data() );
         QCOMPARE( points.size(), 8 );

         for ( const QPointF& point : points )
         {
            QVERIFY( std::isfinite( point.x() ) && std::isfinite( point.y() ) );
            QCOMPARE( point.y(), 0.0 );
         }

         for ( const QPointF& point : curve_points( dialog.data() ) )
         {
            QVERIFY( std::isfinite( point.x() ) && std::isfinite( point.y() ) );
         }

         const double selected = selected_alpha( dialog.data() ).toDouble();
         QVERIFY( selected >= 0.1 && selected <= 0.8 );
      }

      void noSecondScanWhileScanning_data()
      {
         QTest::addColumn<int>( "threads" );
         QTest::addColumn<double>( "end" );      // Alphas from 0.2 to this
         QTest::addColumn<QString>( "debug" );   // Debug text
         QTest::addColumn<QString>( "stopped" ); // Part of the warning, if any

         for ( int threads : { 1, 4 } )
         {
            const QByteArray suffix = threads == 1 ? ", one thread" : ", four threads";
            QTest::newRow( "full scan" + suffix ) << threads << 0.8 << "" << "";
            QTest::newRow( "unusable range" + suffix ) << threads << 0.1 << "" << "below";
            QTest::newRow( "every solute cut" + suffix ) << threads << 0.8 << "rmsCutoff=1e30" << "No solute";
         }
      }

      void noSecondScanWhileScanning()
      {
         QFETCH( int, threads );
         QFETCH( double, end );
         QFETCH( QString, debug );
         QFETCH( QString, stopped );
         US_Settings::set_debug_text( QStringList( { debug } ) );

         int                       nthr  = threads;
         double                    alpha = 0.0;

         // What a single scan shows
         QScopedPointer<US_RpScan> reference( new_dialog( nthr, alpha ) );
         set_range( reference.data(), 0.2, end, 0.1 );
         const QStringList      expected_messages = run_scan( reference.data() );
         const QVector<QPointF> expected_points   = curve_points( reference.data() );
         QCOMPARE( expected_messages.size(), stopped.isEmpty() ? 0 : 1 );
         QVERIFY( stopped.isEmpty() || expected_messages[0].contains( stopped ) );
         reference.reset();

         QScopedPointer<US_RpScan> dialog( new_dialog( nthr, alpha ) );
         set_range( dialog.data(), 0.2, end, 0.1 );
         QPushButton* start  = button( dialog.data(), "Start Scan" );
         QLineEdit*   status = nullptr;

         for ( QLineEdit* le : dialog->findChildren<QLineEdit*>() )
         {
            if ( le->isReadOnly() && le->text().isEmpty() )
            {
               status = le;
            }
         }

         QVERIFY( status != nullptr );
         dialog->activateWindow();
         QVERIFY( QTest::qWaitForWindowActive( dialog.data() ) );
         start->setFocus();
         QVERIFY( start->hasFocus() );

         // The scan writes to the status line as it goes;  click again at the
         // first change
         int  changes  = 0;
         int  enabled  = 0;
         int  finished = 0;
         bool moved    = false;
         connect( status,
                  &QLineEdit::textChanged,
                  dialog.data(),
                  [&]( const QString& text )
                  {
                     enabled += start->isEnabled() ? 1 : 0;
                     finished += text.contains( "alphas evaluated" ) ? 1 : 0;
                     moved = moved || qobject_cast<QPushButton*>( QApplication::focusWidget() ) != nullptr;

                     if ( ++changes == 1 )
                     {
                        QTest::mouseClick( start, Qt::LeftButton );
                     }
                  } );

         QCOMPARE( run_scan( dialog.data() ), expected_messages );

         QVERIFY( changes > 0 );
         QCOMPARE( enabled, 0 );
         QCOMPARE( finished, stopped.isEmpty() ? 1 : 0 );
         QVERIFY( !moved );
         QVERIFY( start->isEnabled() );
         QCOMPARE( dialog->focusWidget(), start );
         QCOMPARE( curve_points( dialog.data() ), expected_points );
      }

   private:
      void set_range( US_RpScan* dialog, double start, double end, double increment )
      {
         const QList<QwtCounter*> counters = dialog->findChildren<QwtCounter*>();
         counters[0]->setValue( start );
         counters[1]->setValue( end );
         counters[2]->setValue( increment );
      }

      // The plotted points of a scan are those of a fit at each alpha, and are
      // the same as with one thread;  the selected alpha is one of the range
      void check_scan( double start, double end, double increment, int threads, int count )
      {
         QVector<QPointF> single;

         for ( int pass = 0; pass < 2; pass++ )
         {
            int                       nthr  = pass == 0 ? 1 : threads;
            double                    alpha = 0.25;
            QScopedPointer<US_RpScan> dialog( new_dialog( nthr, alpha ) );
            set_range( dialog.data(), start, end, increment );

            QCOMPARE( run_scan( dialog.data() ), QStringList() );
            QVERIFY( has_line_text( dialog.data(), "alphas evaluated" ) );
            QVERIFY( QApplication::overrideCursor() == nullptr );
            const QVector<QPointF> points = alpha_points( dialog.data() );
            QCOMPARE( points.size(), count );

            for ( const QPointF& point : curve_points( dialog.data() ) )
            {
               QVERIFY( std::isfinite( point.x() ) && std::isfinite( point.y() ) );
            }

            if ( pass == 0 )
            {
               single = points;
               compare_with_fits( points, start, increment );

               if ( count < 7 )
               { // Too few points for an elbow: the middle alpha, and only the curve
                  QCOMPARE( curve_points( dialog.data() ).size(), 2 * count );
                  QCOMPARE( selected_alpha( dialog.data() ).toDouble(), start + ( count / 2 ) * increment );
               }
            }

            else
            {
               for ( int ii = 0; ii < count; ii++ )
               {
                  QCOMPARE( points[ii].x(), single[ii].x() );
                  QCOMPARE( points[ii].y(), single[ii].y() );
               }
            }

            // A pick on the plot selects an alpha of the range
            QVERIFY( QMetaObject::invokeMethod( dialog.data(), "mouse", Qt::DirectConnection, Q_ARG( QPointF, points.last() ) ) );
            const double last     = start + ( count - 1 ) * increment;
            const double selected = selected_alpha( dialog.data() ).toDouble();
            QVERIFY( selected >= start - 1e-9 && selected <= last + 1e-9 );
            button( dialog.data(), "Accept" )->click();
            QCOMPARE( alpha, selected );
         }
      }

      // Each point is (variance, norm) of a fit at its alpha, both times a
      // power of ten
      void compare_with_fits( const QVector<QPointF>& points, double start, double increment )
      {
         double xscale = 0.0;
         double yscale = 0.0;

         for ( int ii = 0; ii < points.size(); ii++ )
         {
            US_SolveSim::Simulation sim;
            sim.alpha    = start + ii * increment;
            sim.zsolutes = mrec.isolutes;
            US_SolveSim solvesim( dsets, 0, false );
            solvesim.calc_residuals( 0, 1, sim );

            if ( ii == 0 )
            {
               xscale = std::pow( 10.0, std::round( std::log10( points[0].x() / sim.variance ) ) );
               yscale = std::pow( 10.0, std::round( std::log10( points[0].y() / sim.xnormsq ) ) );
            }

            const QString where = QString( "alpha %1" ).arg( sim.alpha );
            QVERIFY2( std::abs( points[ii].x() - xscale * sim.variance ) <= 1e-7 * points[ii].x(), qPrintable( where ) );
            QVERIFY2( std::abs( points[ii].y() - yscale * sim.xnormsq ) <= 1e-7 * points[ii].y(), qPrintable( where ) );
         }
      }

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
