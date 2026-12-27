// GMP import of a web-monitored run: opens a run the Optima plugin published (autoflow at EDITING with an
// optima-artifact reference) in the real us_comproject workflow, imports it from the stored artifact and records
// the same JSON as the acquisition baseline (31, 33, 40, 41). With US3_IW_THROUGH=edit it goes on through the
// automatic edit and its save, which creates the analysis requests (50, 51). Settings come from US3_BL_* (as the
// baseline) and US3_IW_* environment variables (see the acceptance README).

#include <cstdlib>
#include <QtWidgets>
#include <QtSql>
#include <QtTest>

#include "capture.h"
#include "modal_driver.h"

// Test-only access to the panels' widgets; this translation unit only.
#define private public
#define protected public
#include "us_com_project_gui.h"
#include "us_convert_gui.h"
#include "us_edit.h"
#include "us_select_item.h"
#undef private
#undef protected

#include "us_crypto.h"
#include "us_db2.h"
#include "us_defines.h"
#include "us_session.h"
#include "us_optima_artifact.h"
#include "us_passwd.h"
#include "us_settings.h"

namespace
{
QString env( const char* name, const QString& fallback = QString() )
{
   const QString v = qEnvironmentVariable( name );
   return v.isEmpty() ? fallback : v;
}

QJsonObject toJson( const QMap<QString, QString>& m )
{
   QJsonObject o;
   for ( auto it = m.constBegin(); it != m.constEnd(); ++it )
      o[ it.key() ] = it.value();
   return o;
}
}

#define REQUIRE_NOT_BLOCKED() \
   do { if ( blocked ) QSKIP( "an earlier step failed" ); } while ( 0 )
#define CHECK_DRIVER( step ) \
   do { if ( driver.failed() ) { blocked = true; \
      QFAIL( qPrintable( QString( "%1: %2" ).arg( step, driver.failureText() ) ) ); } } while ( 0 )

class GmpImportWebTest : public QObject
{
   Q_OBJECT

   private:
      ModalDriver        driver;
      QString            out;
      qint64             autoflowId = 0;
      QString            expect;     // imported | not-fetched
      US_ComProjectMain* main    = nullptr;
      US_ConvertGui*     convert = nullptr;
      QJsonObject        limsBefore;
      QJsonObject        before;     // autoflow row before the desktop opens it
      QMap<QString, QString> postDetails, importDetails, editDetails;
      bool                   postReached = false, importDone = false, notFetched = false, blocked = false, editDone = false;
      QString            notFetchedText;

      // A new connection per capture; a long-lived one goes stale across the workflow's own reconnects
      QJsonArray rows( const QString& table, const QString& where )
      {
         US_Passwd pw;
         US_DB2    db( pw.getPasswd() );
         if ( db.lastErrno() != US_DB2::OK )
            return QJsonArray{ QJsonObject{ { "error", db.lastError() } } };
         return Capture::limsRows( &db, table, where );
      }

      qint64 maxId( const QString& table, const QString& pk )
      {
         US_Passwd pw;
         US_DB2    db( pw.getPasswd() );
         return db.lastErrno() == US_DB2::OK ? Capture::limsMax( &db, table, pk ) : -1;
      }

      QJsonObject runRows()
      {
         const QString byAf = QString( "autoflowID = %1" ).arg( autoflowId );
         QJsonObject l;
         l["autoflow"]       = rows( "autoflow", QString( "ID = %1" ).arg( autoflowId ) );
         l["autoflowStages"] = rows( "autoflowStages", byAf );
         l["autoflowStatus"] = rows( "autoflowStatus", byAf );
         l["optimaArtifact"] = rows( "optimaArtifact", byAf );
         return l;
      }

      void save( const QString& name, const QJsonValue& v )
      {
         QVERIFY2( Capture::writeJson( out + "/" + name, v ), qPrintable( name ) );
      }

   private slots:
      void initTestCase()
      {
         out        = env( "US3_IW_OUT", env( "US3_BL_OUT", QDir::currentPath() + "/gmp-import-web-out" ) );
         autoflowId = env( "US3_IW_AUTOFLOW_ID" ).toLongLong();
         expect     = env( "US3_IW_EXPECT", "imported" );
         QDir().mkpath( out );
         QVERIFY2( autoflowId > 0, "US3_IW_AUTOFLOW_ID is not set" );

         for ( const auto& t : QList<QPair<QString, QString>>{ { "experiment", "experimentID" },
                                                               { "rawData", "rawDataID" },
                                                               { "autoflowStatus", "ID" },
                                                               { "editedData", "editedDataID" },
                                                               { "autoflowAnalysis", "requestID" } } )
         {
            limsBefore[ t.first ] = maxId( t.first, t.second );
            QVERIFY2( limsBefore[ t.first ].toInteger() >= 0, qPrintable( "LIMS max ID unreadable: " + t.first ) );
         }
         before = runRows();
         const QJsonObject af = before[ "autoflow" ].toArray().first().toObject();
         QVERIFY2( !af.isEmpty() && !af.contains( "error" ), "autoflow row not readable" );
         QJsonObject cfg;
         cfg["autoflow_id"] = autoflowId;
         // The run's names, which the record compare replaces by a placeholder
         cfg["run_name"]    = af[ "runName" ];
         cfg["protocol"]    = af[ "protName" ];
         cfg["label"]       = af[ "label" ];
         cfg["expect"]      = expect;
         cfg["status"]      = af[ "status" ];
         cfg["dataPath"]    = af[ "dataPath" ];
         cfg["reference"]   = US_OptimaArtifact::isReference( af[ "dataPath" ].toString() );
         cfg["lims_before"] = limsBefore;
         cfg["qt"]          = QString( qVersion() );
         cfg["platform"]    = QGuiApplication::platformName();
         cfg["client"]      = "desktop-import";
         save( "00-config.json", cfg );
         save( "35-lims-before-import.json", before );
         QCOMPARE( af[ "status" ].toString(), QString( "EDITING" ) );
         QVERIFY2( cfg[ "reference" ].toBool(), "dataPath is not an optima-artifact reference" );

         driver.addRule( "certificate-expiry", "certificate.*expire|expires in", []( QWidget* w, const DialogInfo& ) {
            return ModalDriver::click( w, "OK" ) ? "OK" : "no OK"; } );
         // Without a route to the instrument only protocol submission is suspended; the import reads the LIMS
         driver.addRule( "optima-unreachable",
                         "Optima System Data Server Connection Problem",
                         []( QWidget* w, const DialogInfo& ) { return ModalDriver::click( w, "OK" ) ? "OK" : "no OK"; } );
         // The run list: choose the published run by its ID, as an operator does
         driver.addRule( "select-run", "Select Optima Run to Follow", [this]( QWidget* w, const DialogInfo& ) {
            if ( !ModalDriver::selectRow( w, QRegularExpression( QString( "^%1 \\|" ).arg( autoflowId ) ) ) )
               return QString( "run %1 not listed" ).arg( autoflowId );
            QMetaObject::invokeMethod( w, "accepted", Qt::QueuedConnection );
            return QString( "selected %1" ).arg( autoflowId );
         }, 1 );
         driver.addRule( "not-fetched", "Optima Data Not Fetched", [this]( QWidget* w, const DialogInfo& d ) {
            notFetched = true;
            notFetchedText = d.text;
            return ModalDriver::click( w, "OK" ) ? "OK" : "no OK";
         } );
         driver.addRule( "reference-scans-auto", "Reference Scans: Automated Processing", []( QWidget* w, const DialogInfo& ) {
            return ModalDriver::click( w, "OK" ) ? "OK" : "no OK"; } );
         driver.start();
      }

      void t1_openRun()
      {
         main = new US_ComProjectMain;
         main->show();
         connect( main->epanInit, qOverload<QMap<QString, QString>&>( &US_InitDialogueGui::switch_to_post_processing_init ), this,
                  [this]( QMap<QString, QString>& d ) {
                     postDetails = d; postReached = true;
                     driver.note( "switch_to_post_processing_init" ); } );
         main->call_AutoflowDialogue();
         QVERIFY2( QTest::qWaitFor( [&]() { return postReached || notFetched || driver.failed(); }, 120000 ),
                   "the run did not reach import" );
         CHECK_DRIVER( "open run" );
         save( "31-import-details.json", toJson( postDetails ) );
         QVERIFY2( US_OptimaArtifact::isReference( postDetails.value( "dataPath" ) ),
                   qPrintable( "details carry no reference: " + postDetails.value( "dataPath" ) ) );
         convert = main->findChild<US_ConvertGui*>();
         QVERIFY( convert );
      }

      void t2_fetchAndLoad()
      {
         REQUIRE_NOT_BLOCKED();
         connect( convert, &US_ConvertGui::saving_complete_auto, this, [this]( QMap<QString, QString>& d ) {
            importDetails = d; importDone = true;
            driver.note( "saving_complete_auto" ); } );
         const int timeout = env( "US3_BL_IMPORT_TIMEOUT_S", "900" ).toInt() * 1000;
         QTest::qWaitFor( [&]() { return notFetched || driver.failed() || ( convert->pb_saveUS3 && convert->pb_saveUS3->isEnabled() ); }, timeout );
         CHECK_DRIVER( "import load" );
         if ( expect == "not-fetched" )
         {
            QVERIFY2( notFetched, "the import loaded although the artifact was expected to be unavailable" );
            QTest::qWait( 2000 );
            const QJsonObject after = runRows();
            save( "41-lims-after-import.json", after );
            // The run stays at EDITING with its reference, so a later retry can import it
            QCOMPARE( after[ "autoflow" ].toArray().first().toObject()[ "status" ].toString(), QString( "EDITING" ) );
            QCOMPARE( after[ "autoflow" ].toArray().first().toObject()[ "dataPath" ], before[ "autoflow" ].toArray().first().toObject()[ "dataPath" ] );
            save( "result.json", QJsonObject{ { "ok", true }, { "expect", expect }, { "message", notFetchedText }, { "autoflowID", autoflowId } } );
            blocked = true;
            return;
         }
         QVERIFY2( !notFetched, qPrintable( "artifact not fetched: " + notFetchedText ) );
         QVERIFY2( convert->pb_saveUS3->isEnabled(), "importer Save never enabled" );

         QJsonObject imp;
         imp["runID"] = convert->runID;
         imp["currentDir"] = convert->currentDir;
         QJsonArray triples;
         for ( const auto& t : std::as_const( convert->all_tripinfo ) )
            triples.append( t.tripleDesc );
         imp["triples"] = triples;
         save( "40-import-loaded.json", imp );

         // The fetched files, as the baseline records the desktop's export directory
         const QString fetched = QDir( US_Settings::importDir() ).absoluteFilePath( convert->runID );
         QJsonObject files;
         files["dataPath"] = postDetails.value( "dataPath" );
         files["fetched"]  = fetched;
         files["files"]    = Capture::fileManifest( fetched, out + "/export" );
         save( "33-export-manifest.json", files );
      }

      void t3_save()
      {
         REQUIRE_NOT_BLOCKED();
         driver.addRule( "gmp-import-form", "GMP.*Form|Submitter|Comment", []( QWidget* w, const DialogInfo& ) {
            ModalDriver::setField( w, "Comment:", env( "US3_IW_IMPORT_COMMENT", "T10 desktop import of a web-monitored run" ) );
            ModalDriver::setField( w, "Master Password:", env( "US3_BL_MASTER_PW", "baseline-master" ) );
            return ModalDriver::click( w, "OK" ) ? "comment + master password, OK" : "no OK";
         } );
         driver.addRule( "save-complete", "Save is Complete", []( QWidget* w, const DialogInfo& ) {
            return ModalDriver::click( w, "OK" ) ? QString( "OK" ) : QString( "no OK" ); }, 1 );
         // A combined run is saved one optics type at a time: the next one loads under its own run ID
         QStringList passes;
         for ( int pass = 0; pass < 2 && !importDone; pass++ )
         {
            passes << convert->runID;
            convert->pb_saveUS3->click();
            QVERIFY2( QTest::qWaitFor(
                         [&]() {
                            return importDone || driver.failed() ||
                                   ( convert->runID != passes.last() && convert->pb_saveUS3->isEnabled() );
                         },
                         env( "US3_BL_IMPORT_TIMEOUT_S", "900" ).toInt() * 1000 ),
                      "saving_complete_auto not emitted" );
            CHECK_DRIVER( "import save" );
         }
         QVERIFY2( importDone, "saving_complete_auto not emitted" );

         QJsonObject l = runRows();
         l["passes"]     = QJsonArray::fromStringList( passes );
         l["details"]    = toJson( importDetails );
         l["experiment"] = rows( "experiment", QString( "experimentID > %1" ).arg( limsBefore[ "experiment" ].toVariant().toLongLong() ) );
         l["rawData"]    = rows( "rawData", QString( "rawDataID > %1" ).arg( limsBefore[ "rawData" ].toVariant().toLongLong() ) );
         save( "41-lims-after-import.json", l );

         const QJsonObject af = l[ "autoflow" ].toArray().first().toObject();
         const bool advanced = af[ "status" ].toString() == "EDIT_DATA";
         const bool kept     = af[ "dataPath" ] == before[ "autoflow" ].toArray().first().toObject()[ "dataPath" ];
         save( "result.json", QJsonObject{ { "ok", advanced && kept && !l[ "rawData" ].toArray().isEmpty() },
                                           { "autoflowID", autoflowId }, { "runID", convert->runID },
                                           { "status", af[ "status" ] }, { "reference_kept", kept },
                                           { "rawData", l[ "rawData" ].toArray().size() } } );
         QVERIFY2( advanced, qPrintable( "autoflow status after import: " + af[ "status" ].toString() ) );
         QVERIFY2( kept, "the reference in dataPath changed on import" );
      }

      void t4_editAndRequest()
      {
         REQUIRE_NOT_BLOCKED();
         if ( env( "US3_IW_THROUGH" ) != "edit" )
         {
            QSKIP( "US3_IW_THROUGH is not edit" );
         }
         const int timeout = env( "US3_BL_IMPORT_TIMEOUT_S", "900" ).toInt() * 1000;
         US_Edit*  edit    = nullptr;
         QVERIFY2( QTest::qWaitFor(
                      [&]()
                      {
                         edit = main->epanEditing ? main->epanEditing->sdiag : nullptr;
                         return driver.failed() || ( edit && edit->pb_write && edit->pb_write->isEnabled() );
                      },
                      timeout ),
                   "the automatic edit did not become ready to save" );
         CHECK_DRIVER( "edit load" );
         connect( edit,
                  &US_Edit::edit_complete_auto,
                  this,
                  [this]( QMap<QString, QString>& d )
                  {
                     editDetails = d;
                     editDone    = true;
                     driver.note( "edit_complete_auto" );
                  } );

         QJsonObject loaded;
         loaded["runID"]    = edit->runID;
         loaded["triples"]  = QJsonArray::fromStringList( edit->triples );
         loaded["dataType"] = edit->dataType;
         save( "50-edit-loaded.json", loaded );

         driver.removeRule( "gmp-import-form" );
         driver.addRule( "gmp-edit-form",
                         "GMP Run EDIT Form",
                         []( QWidget* w, const DialogInfo& )
                         {
                            ModalDriver::setField(
                               w, "Comment:", env( "US3_IW_EDIT_COMMENT", "Desktop edit of a web-monitored run" ) );
                            ModalDriver::setField( w, "Master Password:", env( "US3_BL_MASTER_PW", "baseline-master" ) );
                            return ModalDriver::click( w, "OK" ) ? "comment + master password, OK" : "no OK";
                         } );
         driver.addRule(
            "edit-saved",
            "Saving of Edit Profiles is Complete",
            []( QWidget* w, const DialogInfo& ) { return ModalDriver::click( w, "OK" ) ? QString( "OK" ) : QString( "no OK" ); },
            1 );
         QStringList passes;
         for ( int pass = 0; pass < 2 && !editDone; pass++ )
         {
            passes << edit->runID;
            edit->pb_write->click();
            QVERIFY2( QTest::qWaitFor(
                         [&]()
                         { return editDone || driver.failed() || ( edit->runID != passes.last() && edit->pb_write->isEnabled() ); },
                         timeout ),
                      "edit_complete_auto not emitted" );
            CHECK_DRIVER( "edit save" );
         }
         QVERIFY2( editDone, "edit_complete_auto not emitted" );

         QJsonObject l = runRows();
         l["passes"]   = QJsonArray::fromStringList( passes );
         l["details"]  = toJson( editDetails );
         l["editedData"] =
            rows( "editedData", QString( "editedDataID > %1" ).arg( limsBefore["editedData"].toVariant().toLongLong() ) );
         l["autoflowAnalysis"] =
            rows( "autoflowAnalysis", QString( "requestID > %1" ).arg( limsBefore["autoflowAnalysis"].toVariant().toLongLong() ) );
         save( "51-lims-after-edit.json", l );

         const QJsonObject af       = l["autoflow"].toArray().first().toObject();
         const bool        analysis = af["status"].toString() == "ANALYSIS";
         save( "result.json",
               QJsonObject{ { "ok", analysis && !l["editedData"].toArray().isEmpty() },
                            { "autoflowID", autoflowId },
                            { "status", af["status"] },
                            { "analysisIDs", af["analysisIDs"] },
                            { "editedData", l["editedData"].toArray().size() },
                            { "requests", l["autoflowAnalysis"].toArray().size() } } );
         QVERIFY2( analysis, qPrintable( "autoflow status after edit: " + af["status"].toString() ) );
      }

      void cleanupTestCase()
      {
         driver.stop();
         save( "99-transcript.json", driver.transcript() );
         if ( main )
            main->hide();
         std::fflush( nullptr );
      }
};

int main( int argc, char** argv )
{
   if ( qEnvironmentVariableIsEmpty( "QT_QPA_PLATFORM" ) )
      qputenv( "QT_QPA_PLATFORM", "offscreen" );
   qputenv( "QT_OPENGL", "software" );
   qputenv( "LIBGL_ALWAYS_SOFTWARE", "1" );

   const QString outDir  = env( "US3_IW_OUT", env( "US3_BL_OUT", QDir::currentPath() + "/gmp-import-web-out" ) );
   const QString sandbox = outDir + "/sandbox";
   QDir().mkpath( sandbox + "/settings" );
   qputenv( "US3_SETTINGS_ROOT", QFile::encodeName( sandbox + "/settings" ) );
   QSettings::setPath( QSettings::IniFormat, QSettings::UserScope, sandbox + "/settings" );
   QSettings::setPath( QSettings::IniFormat, QSettings::SystemScope, sandbox + "/settings" );

   QApplication app( argc, argv );
   QCoreApplication::setApplicationName( "ultrascan3-gmp-import-web" );
   QCoreApplication::setOrganizationName( US3 );

   // An empty work tree: the import directory holds only what the importer fetches from the LIMS
   const QString work = sandbox + "/work";
   for ( const char* d : { "", "/imports", "/tmp", "/etc/optima", "/data", "/archive", "/results", "/reports" } )
      QDir().mkpath( work + d );
   US_Settings::set_workBaseDir( work );
   US_Settings::set_importDir( work + "/imports" );
   US_Settings::set_tmpDir( work + "/tmp" );
   US_Settings::set_default_data_location( 1 );

   const QString master = env( "US3_BL_MASTER_PW", "baseline-master" );
   US_Settings::set_UltraScanPW( QCryptographicHash::hash( master.toLatin1(), QCryptographicHash::Sha1 ) );
   US_Session::instance().storeMasterPassword( master );

   const QStringList dbpw  = US_Crypto::encrypt( env( "US3_BL_LIMS_DBPASS" ), master );
   const QStringList invpw = US_Crypto::encrypt( env( "US3_BL_USER_PASS" ), master );
   const QStringList entry = QStringList()
      << "T10 import LIMS" << env( "US3_BL_LIMS_DBUSER", "us3php" ) << env( "US3_BL_LIMS_DB", "uslims3_val" )
      << env( "US3_BL_LIMS_HOST" ) << dbpw.value( 0 ) << dbpw.value( 1 )
      << env( "US3_BL_USER_EMAIL" ) << invpw.value( 0 ) << invpw.value( 1 ) << env( "US3_BL_USER_GUID" );
   US_Settings::set_databases( QList<QStringList>() << entry );
   US_Settings::set_defaultDB( entry );

   // The instrument certificate is installed so the workflow starts as on an operator's desktop; the import does not use it
   const QString certDir  = env( "US3_BL_CERT_DIR" );
   const QString certName = env( "US3_BL_CERT_NAME", "optima1" );
   for ( const char* ext : { ".pem", ".key" } )
   {
      QFile::remove( work + "/etc/optima/" + certName + ext );
      QFile::copy( certDir + "/" + certName + ext, work + "/etc/optima/" + certName + ext );
   }

   GmpImportWebTest test;
   const int rc = QTest::qExec( &test, argc, argv );
   fflush( nullptr );
   std::_Exit( rc );
}

#include "gmp_import_web.moc"
