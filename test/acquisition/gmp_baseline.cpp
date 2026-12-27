// GMP acquisition baseline: drives the real us_comproject GMP workflow headless, from
// protocol design through Live Update to LIMS import, and records what the desktop did.
// Configuration comes from US3_BL_* environment variables (see README.md).

#include <cstdlib>
#include <memory>
#include <QtWidgets>
#include <QtSql>
#include <QtNetwork>
#include <QtTest>
#include <qwt_plot.h>
#include <qwt_plot_curve.h>
#include <qwt_dial.h>
#include <qwt_thermo.h>
#include <qwt_scale_div.h>
#include <qwt_text.h>

#include "capture.h"
#include "modal_driver.h"

// Test-only access to the panels' widgets; this translation unit only.
#define private public
#define protected public
#include "us_com_project_gui.h"
#include "us_experiment_gui_optima.h"
#include "us_xpn_viewer_gui.h"
#include "us_convert_gui.h"
#undef private
#undef protected

#include "us_crypto.h"
#include "us_defines.h"
#include "us_db2.h"
#include "us_session.h"
#include "us_passwd.h"
#include "us_settings.h"

namespace
{
QString env( const char* name, const QString& fallback = QString() )
{
   const QString v = qEnvironmentVariable( name );
   return v.isEmpty() ? fallback : v;
}

// User selection: set the item, then the user-interaction signals the panels listen to.
bool choose( QComboBox* cb, const QRegularExpression& re )
{
   for ( int i = 0; i < cb->count(); ++i )
      if ( re.match( cb->itemText( i ) ).hasMatch() )
      {
         cb->setCurrentIndex( i );
         emit cb->activated( i );
         emit cb->textActivated( cb->itemText( i ) );
         return true;
      }
   return false;
}

QStringList items( QComboBox* cb )
{
   QStringList out;
   for ( int i = 0; i < cb->count(); ++i )
      out << cb->itemText( i );
   return out;
}

void typeInto( QLineEdit* le, const QString& text )
{
   le->setFocus();
   le->selectAll();
   le->clear();
   QTest::keyClicks( le, text );
   QTest::keyClick( le, Qt::Key_Return );
   emit le->editingFinished();
}

QJsonObject axis( QwtPlot* p, int a )
{
   QJsonObject o;
   const QwtScaleDiv sd = p->axisScaleDiv( a );
   o["lower"] = sd.lowerBound();
   o["upper"] = sd.upperBound();
   o["title"] = p->axisTitle( a ).text();
   return o;
}
}

// QSKIP/QFAIL return only from the enclosing function, so these must expand in the slot.
#define REQUIRE_NOT_BLOCKED() \
   do { if ( blocked ) QSKIP( "an earlier step failed" ); } while ( 0 )
// Fails the step (and later steps) on an unexpected dialog.
#define CHECK_DRIVER( step ) \
   do { if ( driver.failed() ) { blocked = true; \
      QFAIL( qPrintable( QString( "%1: %2" ).arg( step, driver.failureText() ) ) ); } } while ( 0 )

class GmpBaselineTest : public QObject
{
   Q_OBJECT

   private:
      ModalDriver        driver;
      QString            out;
      QString            runName, label, protoName;
      US_ComProjectMain* main     = nullptr;
      US_ExperimentMain* exper    = nullptr;
      US_XpnDataViewer*  viewer   = nullptr;
      US_ConvertGui*     convert  = nullptr;
      QJsonObject        optimaBefore;
      QJsonObject        limsBefore;
      QMap<QString, QString> liveDetails, importDetails;
      bool               liveDone   = false;
      bool               importDone = false;
      bool               blocked    = false;
      qint64             expId = 0, runId = 0, autoflowId = 0;
      QJsonArray         snapshots;
      QElapsedTimer      runClock;

      std::unique_ptr<US_DB2> limsDb;

      // Each capture opens its own LIMS connection; closeLims() ends it
      US_DB2* lims()
      {
         if ( !limsDb )
         {
            US_Passwd pw;
            limsDb = std::make_unique<US_DB2>( pw.getPasswd() );
         }
         return limsDb.get();
      }

      void closeLims() { limsDb.reset(); }

      void save( const QString& name, const QJsonValue& v )
      {
         QVERIFY2( Capture::writeJson( out + "/" + name, v ), qPrintable( name ) );
      }


      void next( const char* expectTab )
      {
         QTest::qWait( 300 );
         exper->pb_next->click();
         QVERIFY2( QTest::qWaitFor( [&]() { return exper->tabWidget->tabText(
                                     exper->tabWidget->currentIndex() ).contains( expectTab ); }, 20000 ),
                   qPrintable( QString( "tab %1 not reached; at %2" ).arg( expectTab,
                               exper->tabWidget->tabText( exper->tabWidget->currentIndex() ) ) ) );
         driver.note( QString( "tab %1" ).arg( exper->tabWidget->tabText( exper->tabWidget->currentIndex() ) ) );
      }

      QJsonObject protocolXml()
      {
         QString xml;
         QXmlStreamWriter w( &xml );
         w.setAutoFormatting( true );
         w.writeStartDocument();
         exper->currProto.toXml( w );
         w.writeEndDocument();
         QJsonObject o;
         o["xml"] = xml;
         return o;
      }

      QJsonObject plotJson( QwtPlot* p, bool full, bool allCurvesFull )
      {
         QJsonObject plot;
         plot["x"] = axis( p, QwtPlot::xBottom );
         plot["y"] = axis( p, QwtPlot::yLeft );
         plot["title"] = p->title().text();
         QJsonArray curves;
         const QwtPlotItemList list = p->itemList( QwtPlotItem::Rtti_PlotCurve );
         for ( int i = 0; i < list.size(); ++i )
         {
            auto* c = static_cast<QwtPlotCurve*>( list[ i ] );
            QJsonObject co;
            const size_t n = c->dataSize();
            co["title"] = c->title().text();
            co["n"]     = qint64( n );
            double ysum = 0, ymin = 1e300, ymax = -1e300;
            for ( size_t k = 0; k < n; ++k )
            {
               const double y = c->sample( k ).y();
               ysum += y; ymin = qMin( ymin, y ); ymax = qMax( ymax, y );
            }
            if ( n > 0 )
            {
               co["x0"] = c->sample( 0 ).x();
               co["xn"] = c->sample( n - 1 ).x();
               co["ymin"] = ymin; co["ymax"] = ymax; co["ysum"] = ysum;
            }
            const bool keep = full && ( allCurvesFull || i == 0 || i == list.size() / 2 || i == list.size() - 1 );
            if ( keep )
            {
               QJsonArray pts;
               for ( size_t k = 0; k < n; ++k )
                  pts.append( QJsonArray{ c->sample( k ).x(), c->sample( k ).y() } );
               co["points"] = pts;
            }
            curves.append( co );
         }
         plot["curves"]   = curves;
         plot["n_curves"] = list.size();
         return plot;
      }

      QJsonObject plotSnapshot( bool full )
      {
         QJsonObject s;
         s["t_ms"]  = runClock.elapsed();
         s["wall"]  = QDateTime::currentDateTimeUtc().toString( Qt::ISODateWithMs );
         QJsonObject st;
         // Only members the auto-mode constructor creates; the others are uninitialized there.
         const QList<QPair<const char*, QLineEdit*>> les = {
            { "status", viewer->le_status }, { "stage", viewer->le_stage },
            { "totscans", viewer->le_totscans }, { "omega2T", viewer->le_omega2T },
            { "elapsed", viewer->le_elapsed }, { "running", viewer->le_running },
            { "remaining", viewer->le_remaining }, { "lrange", viewer->le_lrange } };
         for ( const auto& p : les )
            if ( p.second )
               st[ p.first ] = p.second->text();
         s["status"] = st;
         QJsonObject sel;
         sel["optsys"]       = viewer->cb_optsys->currentText();
         sel["optsys_items"] = QJsonArray::fromStringList( items( viewer->cb_optsys ) );
         sel["cellchn"]      = viewer->cb_cellchn->currentText();
         sel["cellchn_items"] = QJsonArray::fromStringList( items( viewer->cb_cellchn ) );
         sel["pltrec"]       = viewer->cb_pltrec->currentText();
         sel["pltrec_index"] = viewer->cb_pltrec->currentIndex();
         sel["pltrec_count"] = viewer->cb_pltrec->count();
         QJsonObject vis;
         const QList<QPair<const char*, QWidget*>> ws = {
            { "pb_stop", viewer->pb_stop }, { "pb_skip_stage", viewer->pb_skip_stage },
            { "pb_prev", viewer->pb_prev }, { "pb_next", viewer->pb_next },
            { "pb_exclude", viewer->pb_exclude }, { "pb_saveauc", viewer->pb_saveauc },
            { "pb_reload", viewer->pb_reload }, { "pb_details", viewer->pb_details },
            { "pb_plot2d", viewer->pb_plot2d },
            { "pb_showtmst", viewer->pb_showtmst }, { "cb_rstart", viewer->cb_rstart },
            { "cb_rend", viewer->cb_rend }, { "ct_rinterv", viewer->ct_rinterv },
            { "ct_from", viewer->ct_from },
            { "ct_to", viewer->ct_to }, { "cb_optsys", viewer->cb_optsys },
            { "cb_cellchn", viewer->cb_cellchn }, { "cb_pltrec", viewer->cb_pltrec } };
         for ( const auto& p : ws )
            if ( p.second )
               vis[ p.first ] = QString( "%1%2" ).arg( p.second->isVisibleTo( viewer ) ? "visible" : "hidden" )
                                                 .arg( p.second->isEnabled() ? "" : ",disabled" );
         s["controls"]  = vis;
         s["selection"] = sel;
         s["plot"] = plotJson( viewer->data_plot, full, false );
         // Speed dial, temperature and vacuum gauges, and the RPM/temperature history plot.
         QJsonObject g;
         g["rpm_dial"]    = viewer->rpm_box->d_dial->value();
         g["rpm_label"]   = viewer->rpm_box->d_label->text();
         g["rpm_visible"] = viewer->rpm_box->isVisibleTo( viewer );
         g["temperature"]       = viewer->temperature_box->d_thermo->value();
         g["temperature_label"] = viewer->temperature_box->d_label->text();
         g["vacuum"]       = viewer->vacuum_box->d_thermo->value();
         g["vacuum_label"] = viewer->vacuum_box->d_label->text();
         g["vacuum_visible"] = viewer->vacuum_box->isVisibleTo( viewer );
         s["gauges"] = g;
         QJsonObject sys = plotJson( viewer->data_plot_rpm, full, true );
         sys["visible"] = viewer->data_plot_rpm->isVisibleTo( viewer );
         sys["y_right"] = axis( viewer->data_plot_rpm, QwtPlot::yRight );
         s["system_plot"] = sys;
         if ( runId > 0 )
            s["optima_scans"] = Capture::optimaScanCount( runId );
         return s;
      }

   private slots:
      void initTestCase()
      {
         out = env( "US3_BL_OUT", QDir::currentPath() + "/gmp-baseline-out" );
         QDir().mkpath( out );
         const QString stamp = QDateTime::currentDateTimeUtc().toString( "MMddhhmm" );
         runName   = env( "US3_BL_RUN_NAME", "T01-LNP-UV1-" + stamp );
         label     = env( "US3_BL_LABEL", "T01 desktop baseline " + stamp );
         protoName = env( "US3_BL_PROTOCOL", "T01-proto-" + stamp );

         QString err;
         QVERIFY2( Capture::openOptima( env( "US3_BL_OPTIMA_HOST" ), env( "US3_BL_OPTIMA_PORT", "5432" ).toInt(),
                                        env( "US3_BL_OPTIMA_DB", "AUC_DATA_DB" ), env( "US3_BL_OPTIMA_USER", "aucuser" ),
                                        env( "US3_BL_OPTIMA_PASS" ), err ), qPrintable( err ) );
         QVERIFY2( lims()->lastErrno() == US_DB2::OK, qPrintable( lims()->lastError() ) );

         optimaBefore = Capture::optimaMaxIds();
         for ( const auto& t : QList<QPair<QString, QString>>{
                  { "autoflow", "ID" }, { "protocol", "protocolID" }, { "analysisprofile", "aprofileID" },
                  { "autoflowReport", "reportID" }, { "autoflowStatus", "ID" }, { "experiment", "experimentID" },
                  { "rawData", "rawDataID" }, { "autoflowGMPReportEsign", "ID" } } )
         {
            limsBefore[ t.first ] = Capture::limsMax( lims(), t.first, t.second );
            QVERIFY2( limsBefore[ t.first ].toInteger() >= 0, qPrintable( "LIMS max ID unreadable: " + t.first ) );
         }
         closeLims();

         QJsonObject cfg;
         cfg["run_name"] = runName; cfg["label"] = label; cfg["protocol"] = protoName;
         cfg["optima_before"] = optimaBefore; cfg["lims_before"] = limsBefore;
         cfg["qt"] = QString( qVersion() );
         cfg["platform"] = QGuiApplication::platformName();
         cfg["responder_interval_s"] = env( "US3_BL_RESPONDER_INTERVAL", "unknown" );
         save( "00-config.json", cfg );

         // Dialogs every run meets
         driver.addRule( "certificate-expiry", "certificate.*expire|expires in", []( QWidget* w, const DialogInfo& ) {
            return ModalDriver::click( w, "OK" ) ? "OK" : "no OK"; } );
         driver.addRule( "no-runs", "no Optima runs to follow|no runs to follow", []( QWidget* w, const DialogInfo& ) {
            return ModalDriver::click( w, "OK" ) ? "OK" : "no OK"; }, 1 );
         driver.start();
         runClock.start();
      }

      void t1_startWorkflow()
      {
         main = new US_ComProjectMain;
         main->show();
         driver.note( "US_ComProjectMain shown" );
         main->call_AutoflowDialogue();
         CHECK_DRIVER( "start" );
         QVERIFY2( QTest::qWaitFor( [&]() {
                      exper = main->findChild<US_ExperimentMain*>();
                      return exper && exper->isVisible(); }, 30000 ), "experiment panel not shown" );
         viewer  = main->findChild<US_XpnDataViewer*>();
         convert = main->findChild<US_ConvertGui*>();
         QVERIFY( viewer );
         driver.note( "experiment panel shown", QJsonObject{
            { "tab", exper->tabWidget->tabText( exper->tabWidget->currentIndex() ) },
            { "investigator", exper->epanGeneral->le_investigator->text() } } );
         connect( viewer, &US_XpnDataViewer::experiment_complete_auto, this,
                  [this]( QMap<QString, QString>& d ) {
                     liveDetails = d; liveDone = true;
                     driver.note( "experiment_complete_auto" ); } );
      }

      void t2_designProtocol()
      {
         REQUIRE_NOT_BLOCKED();
         US_ExperGuiGeneral* g = exper->epanGeneral;

         // General
         typeInto( g->le_runid, runName );
         typeInto( g->le_label, label );
         typeInto( g->le_protocol, protoName );
         driver.addRule( "select-project", "US_ProjectGui", [this]( QWidget* w, const DialogInfo& ) {
            const QString want = env( "US3_BL_PROJECT", "WF-OQ-01 validation project" );
            bool sel = ModalDriver::selectRow( w, QRegularExpression( QRegularExpression::escape( want ) ) );
            for ( const char* b : { "Select Project", "Accept", "Select", "OK" } )
               if ( ModalDriver::click( w, b ) )
                  return QString( "row %1, %2" ).arg( sel ? "selected" : "NOT FOUND", b );
            return QString( "no accept button" );
         }, 1 );
         g->pb_project->click();
         CHECK_DRIVER( "project" );
         QVERIFY2( !g->le_project->text().isEmpty(), "project not selected" );
         driver.note( "general", QJsonObject{ { "runid", g->le_runid->text() }, { "label", g->le_label->text() },
                                              { "protocol", g->le_protocol->text() }, { "project", g->le_project->text() },
                                              { "temperature", g->ct_tempera->value() }, { "teq_delay", g->ct_tedelay->value() } } );

         // Lab/Rotor
         next( "Lab/Rotor" );
         US_ExperGuiRotor* r = exper->epanRotor;
         driver.addRule( "rotor-changed", "Rotor Changed", []( QWidget* w, const DialogInfo& ) {
            return ModalDriver::click( w, "OK" ) ? "OK" : "no OK"; } );
         QVERIFY2( choose( r->cb_rotor, QRegularExpression( env( "US3_BL_ROTOR", "AN60" ) ) ),
                   qPrintable( items( r->cb_rotor ).join( "; " ) ) );
         QTest::qWait( 500 );
         QVERIFY2( r->cb_optima->currentText().contains( "Optima" ), qPrintable( items( r->cb_optima ).join( "; " ) ) );
         QVERIFY2( QTest::qWaitFor( [&]() { return r->le_optima_connected->text().contains( "connected" )
                                            && !r->le_optima_connected->text().contains( "dis" ); }, 20000 ),
                   qPrintable( "Optima: " + r->le_optima_connected->text() ) );
         QVERIFY2( choose( r->cb_choose_operator, QRegularExpression( "^" + env( "US3_BL_OPERATOR_ID", "107" ) + "\\." ) ),
                   qPrintable( items( r->cb_choose_operator ).join( "; " ) ) );
         r->pb_add_oper->click();
         QVERIFY2( choose( r->cb_choose_rev, QRegularExpression( "^" + env( "US3_BL_REVIEWER_ID", "108" ) + "\\." ) ),
                   qPrintable( items( r->cb_choose_rev ).join( "; " ) ) );
         r->pb_add_rev->click();
         QVERIFY2( choose( r->cb_choose_appr, QRegularExpression( "^" + env( "US3_BL_APPROVER_ID", "109" ) + "\\." ) ),
                   qPrintable( items( r->cb_choose_appr ).join( "; " ) ) );
         r->pb_add_appr->click();
         CHECK_DRIVER( "lab/rotor" );
         driver.note( "lab/rotor", QJsonObject{ { "lab", r->cb_lab->currentText() }, { "rotor", r->cb_rotor->currentText() },
            { "calibration", r->cb_calibr->currentText() }, { "optima", r->cb_optima->currentText() },
            { "connection", r->le_optima_connected->text() }, { "exptype", r->cb_exptype->currentText() },
            { "operators", r->te_opers_to_assign->toPlainText() }, { "reviewers", r->te_revs_to_assign->toPlainText() },
            { "approvers", r->te_apprs_to_assign->toPlainText() } } );

         // Speeds (GMP: one speed step; defaults kept)
         next( "Speeds" );
         US_ExperGuiSpeeds* sp = exper->epanSpeeds;
         driver.note( "speeds", QJsonObject{ { "rpm", sp->ct_speed->value() }, { "accel", sp->ct_accel->value() },
            { "profiles", sp->sb_count->value() }, { "profiles_enabled", sp->sb_count->isEnabled() },
            { "duration_hh", sp->sb_durat_hh->value() }, { "duration_mm", sp->sb_durat_mm->value() },
            { "scans_per_cell", sp->le_scans_per_cell->text() } } );

         // Cells: one 2-channel cell opposite the counterbalance
         next( "Cells" );
         US_ExperGuiCells* c = exper->epanCells;
         const int cellRow = env( "US3_BL_CELL", "2" ).toInt() - 1;
         QVERIFY( cellRow >= 0 && cellRow < c->cc_cenps.size() );
         QVERIFY2( choose( c->cc_cenps[ cellRow ], QRegularExpression( env( "US3_BL_CENTERPIECE", "2-channel" ) ) ),
                   qPrintable( items( c->cc_cenps[ cellRow ] ).join( "; " ) ) );
         QJsonArray cells;
         for ( int i = 0; i < c->cc_cenps.size(); ++i )
            if ( c->cc_cenps[ i ]->isVisibleTo( c ) )
               cells.append( QString( "%1: %2 / %3" ).arg( i + 1 ).arg( c->cc_cenps[ i ]->currentText(),
                                                                        c->cc_winds[ i ]->currentText() ) );
         driver.note( "cells", QJsonObject{ { "cells", cells } } );

         // Solutions: every channel of the cell
         next( "Solutions" );
         US_ExperGuiSolutions* so = exper->epanSolutions;
         QJsonArray solus;
         for ( int i = 0; i < so->cc_solus.size(); ++i )
         {
            if ( !so->cc_solus[ i ]->isVisibleTo( so ) )
               continue;
            QVERIFY2( choose( so->cc_solus[ i ], QRegularExpression( QRegularExpression::escape(
                         env( "US3_BL_SOLUTION", "DNA fragment, 196 bp" ) ) ) ),
                      qPrintable( items( so->cc_solus[ i ] ).join( "; " ) ) );
            solus.append( so->cc_labls[ i ]->text() + " = " + so->cc_solus[ i ]->currentText() );
         }
         QVERIFY( !solus.isEmpty() );
         driver.note( "solutions", QJsonObject{ { "channels", solus } } );

         // Optics: UV/visible on every channel
         next( "Optics" );
         US_ExperGuiOptical* op = exper->epanOptical;
         QJsonArray optics;
         for ( int i = 0; i < op->cc_osyss.size(); ++i )
         {
            if ( !op->cc_labls[ i ]->isVisibleTo( op ) )
               continue;
            for ( QAbstractButton* b : op->cc_osyss[ i ]->buttons() )
               if ( b->isVisibleTo( op ) && b->text().contains( env( "US3_BL_OPTICS", "UV/visible" ) ) && !b->isChecked() )
                  b->click();
            QStringList on;
            for ( QAbstractButton* b : op->cc_osyss[ i ]->buttons() )
               if ( b->isChecked() )
                  on << b->text();
            optics.append( op->cc_labls[ i ]->text() + " = " + on.join( "+" ) );
         }
         driver.note( "optics", QJsonObject{ { "channels", optics } } );

         // Ranges: defaults (280 nm, 5.75-7.25 cm) unless a wavelength list is given
         next( "Ranges" );
         US_ExperGuiRanges* rg = exper->epanRanges;
         QJsonArray ranges;
         for ( int i = 0; i < rg->cc_wavls.size(); ++i )
            if ( rg->cc_labls[ i ]->isVisibleTo( rg ) )
               ranges.append( QString( "%1: %2, %3-%4 cm%5" ).arg( rg->cc_labls[ i ]->text(), rg->cc_lrngs[ i ]->text() )
                              .arg( rg->cc_lrads[ i ]->value() ).arg( rg->cc_hrads[ i ]->value() )
                              .arg( rg->cc_wavls[ i ]->isEnabled() ? "" : " (disabled)" ) );
         driver.note( "ranges", QJsonObject{ { "rows", ranges }, { "scan_interval", rg->le_scanint ? rg->le_scanint->text() : QString() },
                                             { "scan_count", rg->cb_scancount ? rg->cb_scancount->currentText() : QString() } } );

         next( "AProfile" );
         next( "Submit" );
         CHECK_DRIVER( "design" );
         save( "10-protocol-designed.json", protocolXml() );
      }

      void t3_submit()
      {
         REQUIRE_NOT_BLOCKED();
         US_ExperGuiUpload* up = exper->epanUpload;
         QJsonObject checks;
         for ( auto* ck : up->findChildren<QCheckBox*>() )
            if ( ck->isVisibleTo( up ) )
               checks[ ck->text() ] = ck->isChecked();
         driver.note( "submit panel", QJsonObject{ { "checks", checks }, { "submit_enabled", up->pb_submit->isEnabled() } } );
         QVERIFY2( up->pb_submit->isEnabled(), "Submit is disabled" );

         driver.addRule( "protocol-name", "Protocol Name|protocol name|Save.*Protocol", [this]( QWidget* w, const DialogInfo& d ) {
            if ( qobject_cast<QInputDialog*>( w ) )
            {
               ModalDriver::setField( w, "value", protoName );
               return ModalDriver::click( w, "OK" ) ? QString( "named " ) + protoName : QString( "no OK" );
            }
            return ModalDriver::click( w, "OK" ) ? QString( "OK: " ) + d.text.left( 80 ) : QString( "no OK" );
         } );
         driver.addRule( "confirm-submit", "Confirm Experiment Run Submission", []( QWidget* w, const DialogInfo& ) {
            for ( const char* b : { "OK", "Yes", "Submit" } )
               if ( ModalDriver::click( w, b ) )
                  return QString( b );
            return QString( "no confirm button" );
         }, 1 );
         driver.addRule( "gmp-submitter-form", "GMP Run Submitter Form", []( QWidget* w, const DialogInfo& ) {
            ModalDriver::setField( w, "Comment:", env( "US3_BL_COMMENT", "T01 desktop baseline submission" ) );
            ModalDriver::setField( w, "Master Password:", env( "US3_BL_MASTER_PW", "baseline-master" ) );
            return ModalDriver::click( w, "OK" ) ? "comment + master password, OK" : "no OK";
         }, 1 );

         // The desktop closes this itself once the instrument starts the method.
         driver.addRule( "live-update-wait", "Live Update.*Please start this method scan", []( QWidget*, const DialogInfo& ) {
            return QString( "leave open until the run starts" );
         }, 1 );

         up->pb_submit->click();
         CHECK_DRIVER( "submit" );
         QVERIFY2( QTest::qWaitFor( [&]() { return viewer->isVisible(); }, 120000 ), "Live Update not reached" );

         const QJsonObject since = Capture::optimaRowsSince( optimaBefore );
         save( "20-optima-submission-rows.json", since );
         const QJsonArray ed = since[ "ExperimentDefinition" ].toArray();
         QCOMPARE( ed.size(), 1 );
         expId = ed[ 0 ].toObject()[ "ExperimentId" ].toVariant().toLongLong();

         QJsonObject l;
         closeLims();
         l["autoflow"] = Capture::limsRows( lims(), "autoflow", QString( "ID > %1" ).arg( limsBefore[ "autoflow" ].toVariant().toLongLong() ) );
         const QJsonArray af = l[ "autoflow" ].toArray();
         QCOMPARE( af.size(), 1 );
         autoflowId = af[ 0 ].toObject()[ "ID" ].toVariant().toLongLong();
         const QString byAf = QString( "autoflowID = %1" ).arg( autoflowId );
         l["autoflowStages"]          = Capture::limsRows( lims(), "autoflowStages", byAf );
         l["autoflowStatus"]          = Capture::limsRows( lims(), "autoflowStatus", byAf );
         l["autoflowGMPReportEsign"]  = Capture::limsRows( lims(), "autoflowGMPReportEsign", byAf );
         l["protocol"]                = Capture::limsRows( lims(), "protocol", QString( "protocolID > %1" ).arg( limsBefore[ "protocol" ].toVariant().toLongLong() ) );
         l["analysisprofile"]         = Capture::limsRows( lims(), "analysisprofile", QString( "aprofileID > %1" ).arg( limsBefore[ "analysisprofile" ].toVariant().toLongLong() ) );
         l["autoflowReport"]          = Capture::limsRows( lims(), "autoflowReport", QString( "reportID > %1" ).arg( limsBefore[ "autoflowReport" ].toVariant().toLongLong() ) );
         save( "21-lims-submission-rows.json", l );
         closeLims();
         driver.note( "submitted", QJsonObject{ { "ExperimentId", expId }, { "autoflowID", autoflowId } } );
      }

      void t4_liveUpdate()
      {
         REQUIRE_NOT_BLOCKED();
         const int maxMin = env( "US3_BL_LIVE_TIMEOUT_MIN", "120" ).toInt();
         const int every  = env( "US3_BL_SNAPSHOT_S", "5" ).toInt() * 1000;
         driver.addRule( "live-info", "QMessageBox \\| [^|]*(Experiment|Run|Data).*(complete|finished|aborted)", []( QWidget* w, const DialogInfo& d ) {
            return ModalDriver::click( w, "OK" ) ? QString( "OK: " ) + d.text.left( 80 ) : QString( "no OK" ); } );
         // The converter opens when the run ends; "OK " is its only button and applies the 5.87 cm guess.
         driver.addRule( "reference-scans-auto", "Reference Scans: Automated Processing", []( QWidget* w, const DialogInfo& ) {
            return ModalDriver::click( w, "OK" ) ? QString( "OK (automatic reference scans)" ) : QString( "no OK" ); }, 1 );
         QElapsedTimer t; t.start();
         int fullEvery = 0;
         while ( !liveDone && t.elapsed() < qint64( maxMin ) * 60000 && !driver.failed() )
         {
            QTest::qWait( every );
            if ( runId == 0 )
            {
               const QJsonArray r = Capture::optimaRows( QString( "SELECT \"RunId\" FROM \"AUC_schema\".\"ExperimentRun\" WHERE \"ExperimentId\" = %1 ORDER BY \"RunId\"" ).arg( expId ) );
               if ( !r.isEmpty() )
               {
                  runId = r.last().toObject()[ "RunId" ].toVariant().toLongLong();
                  driver.note( "run observed", QJsonObject{ { "RunId", runId }, { "runs_for_experiment", r.size() } } );
               }
            }
            snapshots.append( plotSnapshot( ( ++fullEvery % 24 ) == 0 ) );
            if ( snapshots.size() % 12 == 0 )
               save( "30-live-snapshots.json", snapshots );
         }
         snapshots.append( plotSnapshot( true ) );
         save( "30-live-snapshots.json", snapshots );
         CHECK_DRIVER( "live update" );
         QVERIFY2( liveDone, "experiment_complete_auto not emitted in time" );

         QJsonObject d;
         for ( auto it = liveDetails.constBegin(); it != liveDetails.constEnd(); ++it )
            d[ it.key() ] = it.value();
         save( "31-live-complete-details.json", d );
         save( "32-optima-run-digest.json", Capture::optimaRunDigest( runId ) );
         const QString dataPath = liveDetails.value( "dataPath" );
         QJsonObject files;
         files["dataPath"] = dataPath;
         files["files"]    = Capture::fileManifest( dataPath, out + "/export" );
         save( "33-export-manifest.json", files );
         QJsonObject l;
         closeLims();
         const QString byAf = QString( "autoflowID = %1" ).arg( autoflowId );
         l["autoflow"]       = Capture::limsRows( lims(), "autoflow", QString( "ID = %1" ).arg( autoflowId ) );
         l["autoflowStages"] = Capture::limsRows( lims(), "autoflowStages", byAf );
         l["autoflowStatus"] = Capture::limsRows( lims(), "autoflowStatus", byAf );
         save( "34-lims-after-live.json", l );
         closeLims();
      }

      void t5_import()
      {
         REQUIRE_NOT_BLOCKED();
         QVERIFY( convert );
         connect( convert, &US_ConvertGui::saving_complete_auto, this, [this]( QMap<QString, QString>& d ) {
            importDetails = d; importDone = true;
            driver.note( "saving_complete_auto" ); } );
         driver.note( "import stage", QJsonObject{ { "convert_visible", convert->isVisible() } } );

         // Wait for the importer to load the data, then save as an operator would.
         QVERIFY2( QTest::qWaitFor( [&]() { return convert->pb_saveUS3 && convert->pb_saveUS3->isEnabled(); },
                                    env( "US3_BL_IMPORT_TIMEOUT_S", "900" ).toInt() * 1000 ),
                   "importer Save never enabled" );
         CHECK_DRIVER( "import load" );
         QJsonObject imp;
         imp["runID"] = convert->runID;
         QJsonArray triples;
         for ( const auto& t : std::as_const( convert->all_tripinfo ) )
            triples.append( t.tripleDesc );
         imp["triples"] = triples;
         save( "40-import-loaded.json", imp );

         driver.addRule( "gmp-import-form", "GMP.*Form|Submitter|Comment", []( QWidget* w, const DialogInfo& ) {
            ModalDriver::setField( w, "Comment:", env( "US3_BL_IMPORT_COMMENT", "T01 desktop baseline import" ) );
            ModalDriver::setField( w, "Master Password:", env( "US3_BL_MASTER_PW", "baseline-master" ) );
            return ModalDriver::click( w, "OK" ) ? "comment + master password, OK" : "no OK";
         } );
         driver.addRule( "save-complete", "Save is Complete", []( QWidget* w, const DialogInfo& ) {
            return ModalDriver::click( w, "OK" ) ? QString( "OK" ) : QString( "no OK" ); }, 1 );
         convert->pb_saveUS3->click();
         QVERIFY2( QTest::qWaitFor( [&]() { return importDone || driver.failed(); },
                                    env( "US3_BL_IMPORT_TIMEOUT_S", "900" ).toInt() * 1000 ), "saving_complete_auto not emitted" );
         CHECK_DRIVER( "import save" );

         QJsonObject d;
         for ( auto it = importDetails.constBegin(); it != importDetails.constEnd(); ++it )
            d[ it.key() ] = it.value();
         QJsonObject l;
         closeLims();
         const QString byAf = QString( "autoflowID = %1" ).arg( autoflowId );
         l["details"]        = d;
         l["autoflow"]       = Capture::limsRows( lims(), "autoflow", QString( "ID = %1" ).arg( autoflowId ) );
         l["autoflowStages"] = Capture::limsRows( lims(), "autoflowStages", byAf );
         l["autoflowStatus"] = Capture::limsRows( lims(), "autoflowStatus", byAf );
         l["experiment"]     = Capture::limsRows( lims(), "experiment", QString( "experimentID > %1" ).arg( limsBefore[ "experiment" ].toVariant().toLongLong() ) );
         l["rawData"]        = Capture::limsRows( lims(), "rawData", QString( "rawDataID > %1" ).arg( limsBefore[ "rawData" ].toVariant().toLongLong() ) );
         save( "41-lims-after-import.json", l );
         closeLims();
      }

      void cleanupTestCase()
      {
         driver.stop();
         save( "99-transcript.json", driver.transcript() );
         if ( main )
            main->hide();
         // Leave the process before the GMP window tears down the next stage.
         std::fflush( nullptr );
      }
};

int main( int argc, char** argv )
{
   if ( qEnvironmentVariableIsEmpty( "QT_QPA_PLATFORM" ) )
      qputenv( "QT_QPA_PLATFORM", "offscreen" );
   qputenv( "QT_OPENGL", "software" );
   qputenv( "LIBGL_ALWAYS_SOFTWARE", "1" );

   const QString outDir  = env( "US3_BL_OUT", QDir::currentPath() + "/gmp-baseline-out" );
   const QString sandbox = outDir + "/sandbox";
   QDir().mkpath( sandbox + "/settings" );
   qputenv( "US3_SETTINGS_ROOT", QFile::encodeName( sandbox + "/settings" ) );
   QSettings::setPath( QSettings::IniFormat, QSettings::UserScope, sandbox + "/settings" );
   QSettings::setPath( QSettings::IniFormat, QSettings::SystemScope, sandbox + "/settings" );

   QApplication app( argc, argv );
   QCoreApplication::setApplicationName( "ultrascan3-gmp-baseline" );
   QCoreApplication::setOrganizationName( US3 );

   const QString work = sandbox + "/work";
   for ( const char* d : { "", "/imports", "/tmp", "/etc/optima", "/data", "/archive", "/results", "/reports" } )
      QDir().mkpath( work + d );
   US_Settings::set_workBaseDir( work );
   US_Settings::set_importDir( work + "/imports" );
   US_Settings::set_tmpDir( work + "/tmp" );
   US_Settings::set_default_data_location( 1 );  // GMP mode requires Database

   // Master password, as Edit > Preferences stores it
   const QString master = env( "US3_BL_MASTER_PW", "baseline-master" );
   US_Settings::set_UltraScanPW( QCryptographicHash::hash( master.toLatin1(), QCryptographicHash::Sha1 ) );
   if ( !US_Session::instance().storeMasterPassword( master ) )
   {
      qFatal( "the master password could not be stored" );
   }

   // Default LIMS database entry, as Database Preferences stores it
   const QStringList dbpw  = US_Crypto::encrypt( env( "US3_BL_LIMS_DBPASS" ), master );
   const QStringList invpw = US_Crypto::encrypt( env( "US3_BL_USER_PASS" ), master );
   const QStringList entry = QStringList()
      << "T01 baseline LIMS" << env( "US3_BL_LIMS_DBUSER", "us3php" ) << env( "US3_BL_LIMS_DB", "uslims3_val" )
      << env( "US3_BL_LIMS_HOST" ) << dbpw.value( 0 ) << dbpw.value( 1 )
      << env( "US3_BL_USER_EMAIL" ) << invpw.value( 0 ) << invpw.value( 1 ) << env( "US3_BL_USER_GUID" );
   US_Settings::set_databases( QList<QStringList>() << entry );
   US_Settings::set_defaultDB( entry );

   // Instrument client certificate, named after the instrument
   const QString certDir = env( "US3_BL_CERT_DIR" );
   const QString certName = env( "US3_BL_CERT_NAME", "optima1" );
   for ( const char* ext : { ".pem", ".key" } )
   {
      QFile::remove( work + "/etc/optima/" + certName + ext );
      QFile::copy( certDir + "/" + certName + ext, work + "/etc/optima/" + certName + ext );
   }

   GmpBaselineTest test;
   const int rc = QTest::qExec( &test, argc, argv );
   // The desktop's widgets and threads hang in teardown; the record is already written.
   fflush( nullptr );
   std::_Exit( rc );
}

#include "gmp_baseline.moc"
