// GMP completion of a run whose analysis has finished: opens the run (autoflow at ANALYSIS) in the real
// us_comproject workflow, lets the analysis stage find every triple done and move the run to REPORT, and lets the
// reporter generate and publish the report, which moves the run to E-SIGNATURES and into history. It records the
// run's rows before and after (60, 61). Settings come from US3_BL_* (as the baseline) and US3_CW_* environment
// variables (see the acceptance README).

#include <QtSql>
#include <QtTest>
#include <QtWidgets>
#include <cstdlib>

#include "capture.h"
#include "modal_driver.h"

// Test-only access to the panels' widgets; this translation unit only.
#define private public
#define protected public
#include "us_com_project_gui.h"
#undef private
#undef protected

#include "us_crypto.h"
#include "us_db2.h"
#include "us_defines.h"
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
}

#define CHECK_DRIVER( step )                                                                                                       \
   do                                                                                                                              \
   {                                                                                                                               \
      if ( driver.failed() )                                                                                                       \
         QFAIL( qPrintable( QString( "%1: %2" ).arg( step, driver.failureText() ) ) );                                             \
   } while ( 0 )

class GmpCompleteWebTest : public QObject
{
      Q_OBJECT

   private:
      ModalDriver        driver;
      QString            out;
      qint64             autoflowId  = 0;
      US_ComProjectMain* main        = nullptr;
      bool               reportReady = false;

      // A new connection per capture; a long-lived one goes stale across the workflow's own reconnects
      QJsonArray         rows( const QString& table, const QString& where )
      {
         US_Passwd pw;
         US_DB2    db( pw.getPasswd() );
         if ( db.lastErrno() != US_DB2::OK )
         {
            return QJsonArray{ QJsonObject{ { "error", db.lastError() } } };
         }
         return Capture::limsRows( &db, table, where );
      }

      QJsonObject runRows()
      {
         const QString byAf = QString( "autoflowID = %1" ).arg( autoflowId );
         QJsonObject   l;
         l["autoflow"]                = rows( "autoflow", QString( "ID = %1" ).arg( autoflowId ) );
         l["autoflowHistory"]         = rows( "autoflowHistory", QString( "ID = %1" ).arg( autoflowId ) );
         l["autoflowStages"]          = rows( "autoflowStages", byAf );
         l["autoflowStatus"]          = rows( "autoflowStatus", byAf );
         l["autoflowAnalysis"]        = rows( "autoflowAnalysis", byAf );
         l["autoflowAnalysisHistory"] = rows( "autoflowAnalysisHistory", byAf );
         l["autoflowGMPReport"]       = rows( "autoflowGMPReport", QString( "autoflowHistoryID = %1" ).arg( autoflowId ) );
         l["autoflowGMPReportEsign"]  = rows( "autoflowGMPReportEsign", byAf );
         return l;
      }

      QString historyStatus()
      {
         const QJsonArray h = rows( "autoflowHistory", QString( "ID = %1" ).arg( autoflowId ) );
         return h.isEmpty() ? QString() : h.first().toObject()["status"].toString();
      }

      void save( const QString& name, const QJsonValue& v )
      {
         QVERIFY2( Capture::writeJson( out + "/" + name, v ), qPrintable( name ) );
      }

   private slots:
      void initTestCase()
      {
         out        = env( "US3_CW_OUT", QDir::currentPath() + "/gmp-complete-web-out" );
         autoflowId = env( "US3_CW_AUTOFLOW_ID" ).toLongLong();
         QDir().mkpath( out );
         QVERIFY2( autoflowId > 0, "US3_CW_AUTOFLOW_ID is not set" );

         const QJsonObject before = runRows();
         save( "60-lims-before-completion.json", before );
         const QJsonObject af = before["autoflow"].toArray().first().toObject();
         QVERIFY2( !af.isEmpty() && !af.contains( "error" ), "autoflow row not readable" );
         QCOMPARE( af["status"].toString(), QString( "ANALYSIS" ) );
         QVERIFY2( before["autoflowAnalysis"].toArray().isEmpty(), "analysis requests are still running" );

         driver.addRule( "certificate-expiry",
                         "certificate.*expire|expires in",
                         []( QWidget* w, const DialogInfo& ) { return ModalDriver::click( w, "OK" ) ? "OK" : "no OK"; } );
         driver.addRule( "optima-unreachable",
                         "Optima System Data Server Connection Problem",
                         []( QWidget* w, const DialogInfo& ) { return ModalDriver::click( w, "OK" ) ? "OK" : "no OK"; } );
         driver.addRule(
            "select-run",
            "Select Optima Run to Follow",
            [this]( QWidget* w, const DialogInfo& )
            {
               if ( !ModalDriver::selectRow( w, QRegularExpression( QString( "^%1 \\|" ).arg( autoflowId ) ) ) )
               {
                  return QString( "run %1 not listed" ).arg( autoflowId );
               }
               QMetaObject::invokeMethod( w, "accepted", Qt::QueuedConnection );
               return QString( "selected %1" ).arg( autoflowId );
            },
            1 );
         // The analysis stage reports that every triple is done (and names any that failed)
         driver.addRule(
            "all-processed",
            "All Triples Processed",
            []( QWidget* w, const DialogInfo& ) { return ModalDriver::click( w, "OK" ) ? "OK" : "no OK"; },
            1 );
         // The reporter's progress window closes itself
         driver.addRule(
            "report-progress", "GMP Report Generator", []( QWidget*, const DialogInfo& ) { return QString( "leave open" ); } );
         // The report is published; close the notice without opening a viewer
         driver.addRule(
            "report-ready",
            "Report Generation Complete|Report PDF Ready",
            [this]( QWidget* w, const DialogInfo& )
            {
               reportReady = true;
               auto* d     = qobject_cast<QDialog*>( w );
               if ( !d )
               {
                  return QString( "not a dialog" );
               }
               QMetaObject::invokeMethod( d, "reject", Qt::QueuedConnection );
               return QString( "closed" );
            },
            1 );
         driver.start();
      }

      void t1_completeAndReport()
      {
         main = new US_ComProjectMain;
         main->show();
         main->call_AutoflowDialogue();
         const int timeout = env( "US3_CW_TIMEOUT_S", "1800" ).toInt() * 1000;
         QTest::qWaitFor( [&]() { return driver.failed() || ( reportReady && historyStatus() == "E-SIGNATURES" ); }, timeout );
         CHECK_DRIVER( "complete and report" );
         QTest::qWait( 2000 );

         const QJsonObject after = runRows();
         save( "61-lims-after-report.json", after );
         const QJsonArray history = after["autoflowHistory"].toArray();
         const QJsonArray reports = after["autoflowGMPReport"].toArray();
         const QJsonArray esign   = after["autoflowGMPReportEsign"].toArray();
         const QString    queue   = esign.isEmpty() ? QString() : esign.first().toObject()["eSignStatusJson"].toString();
         save( "result.json",
               QJsonObject{ { "ok",
                              reportReady && after["autoflow"].toArray().isEmpty() && history.size() == 1 &&
                                 history.first().toObject()["status"].toString() == "E-SIGNATURES" && reports.size() == 1 &&
                                 !queue.isEmpty() },
                            { "autoflowID", autoflowId },
                            { "report_notice", reportReady },
                            { "history_status", history.isEmpty() ? QJsonValue() : history.first().toObject()["status"] },
                            { "reports", reports.size() },
                            { "signing_status", queue } } );
         QVERIFY2( reportReady, "the report notice was not shown" );
         QVERIFY2( after["autoflow"].toArray().isEmpty(), "the run is still live" );
         QCOMPARE( history.size(), 1 );
         QCOMPARE( history.first().toObject()["status"].toString(), QString( "E-SIGNATURES" ) );
         QCOMPARE( reports.size(), 1 );
         QVERIFY2( !queue.isEmpty(), "the signing queue was not started" );
      }

      void cleanupTestCase()
      {
         driver.stop();
         save( "99-transcript.json", driver.transcript() );
         if ( main )
         {
            main->hide();
         }
         std::fflush( nullptr );
      }
};

int main( int argc, char** argv )
{
   if ( qEnvironmentVariableIsEmpty( "QT_QPA_PLATFORM" ) )
   {
      qputenv( "QT_QPA_PLATFORM", "offscreen" );
   }
   qputenv( "QT_OPENGL", "software" );
   qputenv( "LIBGL_ALWAYS_SOFTWARE", "1" );

   const QString outDir  = env( "US3_CW_OUT", QDir::currentPath() + "/gmp-complete-web-out" );
   const QString sandbox = outDir + "/sandbox";
   QDir().mkpath( sandbox + "/settings" );
   qputenv( "US3_SETTINGS_ROOT", QFile::encodeName( sandbox + "/settings" ) );
   QSettings::setPath( QSettings::IniFormat, QSettings::UserScope, sandbox + "/settings" );
   QSettings::setPath( QSettings::IniFormat, QSettings::SystemScope, sandbox + "/settings" );

   QApplication app( argc, argv );
   QCoreApplication::setApplicationName( "ultrascan3-gmp-complete-web" );
   QCoreApplication::setOrganizationName( US3 );

   const QString work = sandbox + "/work";
   for ( const char* d : { "", "/imports", "/tmp", "/etc/optima", "/data", "/archive", "/results", "/reports" } )
   {
      QDir().mkpath( work + d );
   }
   US_Settings::set_workBaseDir( work );
   US_Settings::set_importDir( work + "/imports" );
   US_Settings::set_tmpDir( work + "/tmp" );
   US_Settings::set_default_data_location( 1 );

   const QString master = env( "US3_BL_MASTER_PW", "baseline-master" );
   US_Settings::set_UltraScanPW( QCryptographicHash::hash( master.toLatin1(), QCryptographicHash::Sha1 ) );
   US_Session::instance().storeMasterPassword( master );

   const QStringList dbpw  = US_Crypto::encrypt( env( "US3_BL_LIMS_DBPASS" ), master );
   const QStringList invpw = US_Crypto::encrypt( env( "US3_BL_USER_PASS" ), master );
   const QStringList entry = QStringList() << "GMP completion LIMS" << env( "US3_BL_LIMS_DBUSER", "us3php" )
                                           << env( "US3_BL_LIMS_DB", "uslims3_val" ) << env( "US3_BL_LIMS_HOST" ) << dbpw.value( 0 )
                                           << dbpw.value( 1 ) << env( "US3_BL_USER_EMAIL" ) << invpw.value( 0 ) << invpw.value( 1 )
                                           << env( "US3_BL_USER_GUID" );
   US_Settings::set_databases( QList<QStringList>() << entry );
   US_Settings::set_defaultDB( entry );

   // The instrument certificate is installed so the workflow starts as on an operator's desktop
   const QString certDir  = env( "US3_BL_CERT_DIR" );
   const QString certName = env( "US3_BL_CERT_NAME", "optima1" );
   for ( const char* ext : { ".pem", ".key" } )
   {
      QFile::remove( work + "/etc/optima/" + certName + ext );
      QFile::copy( certDir + "/" + certName + ext, work + "/etc/optima/" + certName + ext );
   }

   GmpCompleteWebTest test;
   const int          rc = QTest::qExec( &test, argc, argv );
   fflush( nullptr );
   std::_Exit( rc );
}

#include "gmp_complete_web.moc"
