// One desktop e-signature on a published GMP report: loads the run's report in the real e-signer as the signer whose
// turn it is, signs it through the e-signing form and records the signing status before and after (70, 71).
// Settings come from US3_BL_* (as the baseline; the investigator is the signer) and US3_ES_* environment variables.

#include <QtSql>
#include <QtTest>
#include <QtWidgets>
#include <cstdlib>

#include "capture.h"
#include "modal_driver.h"

// Test-only access to the e-signer's widgets and slots; this translation unit only.
#define private public
#define protected public
#include "us_esigner_gmp.h"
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

class GmpEsignWebTest : public QObject
{
      Q_OBJECT

   private:
      ModalDriver        driver;
      QString            out;
      qint64             autoflowId = 0;
      US_eSignaturesGMP* esigner    = nullptr;
      bool               signedOk   = false;
      QString            refusal;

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

      QJsonObject signing()
      {
         const QJsonArray r = rows( "autoflowGMPReportEsign", QString( "autoflowID = %1" ).arg( autoflowId ) );
         return r.isEmpty() ? QJsonObject() : r.first().toObject();
      }

      static QJsonObject parse( const QJsonObject& esign )
      {
         return QJsonDocument::fromJson( esign["eSignStatusJson"].toString().toUtf8() ).object();
      }

      void save( const QString& name, const QJsonValue& v )
      {
         QVERIFY2( Capture::writeJson( out + "/" + name, v ), qPrintable( name ) );
      }

   private slots:
      void initTestCase()
      {
         out        = env( "US3_ES_OUT", QDir::currentPath() + "/gmp-esign-web-out" );
         autoflowId = env( "US3_ES_AUTOFLOW_ID" ).toLongLong();
         QDir().mkpath( out );
         QVERIFY2( autoflowId > 0, "US3_ES_AUTOFLOW_ID is not set" );

         const QJsonObject before = signing();
         save( "70-signing-before.json", before );
         QVERIFY2( !before.isEmpty() && !before.contains( "error" ), "no signing record for the run" );
         QVERIFY2( !parse( before )["to_sign"].toArray().isEmpty(), "nobody is left to sign" );

         driver.addRule(
            "esign-form",
            "GMP e-Signing Form",
            []( QWidget* w, const DialogInfo& )
            {
               ModalDriver::setField( w, "Comment:", env( "US3_ES_COMMENT", "Desktop e-signature in the completion test" ) );
               for ( QLineEdit* e : w->findChildren<QLineEdit*>() )
               {
                  if ( e->echoMode() == QLineEdit::Password )
                  {
                     e->setText( env( "US3_ES_SECRET", env( "US3_BL_MASTER_PW", "baseline-master" ) ) );
                  }
               }
               return ModalDriver::click( w, "OK" ) ? QString( "comment + secret, OK" ) : QString( "no OK" );
            },
            1 );
         driver.addRule(
            "signed",
            "Successful e-Signing",
            [this]( QWidget* w, const DialogInfo& )
            {
               signedOk = true;
               return ModalDriver::click( w, "OK" ) ? "OK" : "no OK";
            },
            1 );
         driver.addRule(
            "refused",
            "Not e-Signed|Not Eligible|Wrong Order|e-Signing Not Completed|GMP Report e-Signed",
            [this]( QWidget* w, const DialogInfo& d )
            {
               refusal = d.title + ": " + d.text;
               return ModalDriver::click( w, "OK" ) ? "OK" : "no OK";
            },
            1 );
         driver.start();
      }

      void t1_signOnce()
      {
         esigner = new US_eSignaturesGMP();
         esigner->show();
         esigner->loadGMPReportDB_assigned_auto( QString::number( autoflowId ) );
         CHECK_DRIVER( "load report" );
         QVERIFY2( esigner->gmpRunID_eSign == QString::number( autoflowId ), "the run's report was not loaded" );
         QVERIFY2( esigner->pb_esign_report->isEnabled(), "e-Sign Report is not enabled" );

         const QString signer = parse( signing() )["to_sign"].toArray().first().toString();
         QMetaObject::invokeMethod( esigner->pb_esign_report, "click", Qt::QueuedConnection );
         QTest::qWaitFor( [&]() { return signedOk || !refusal.isEmpty() || driver.failed(); },
                          env( "US3_ES_TIMEOUT_S", "300" ).toInt() * 1000 );
         CHECK_DRIVER( "sign" );
         QTest::qWait( 1000 );

         const QJsonObject after  = signing();
         const QJsonObject status = parse( after );
         save( "71-signing-after.json", after );
         bool recorded = false;
         for ( const auto& s : status["signed"].toArray() )
         {
            recorded = recorded || s.toObject().contains( signer );
         }
         save( "result.json",
               QJsonObject{ { "ok", signedOk && recorded && !status["to_sign"].toArray().contains( signer ) },
                            { "autoflowID", autoflowId },
                            { "signer", signer },
                            { "refusal", refusal },
                            { "to_sign", status["to_sign"] },
                            { "eSignStatusAll", after["eSignStatusAll"] } } );
         QVERIFY2( refusal.isEmpty(), qPrintable( refusal ) );
         QVERIFY2( signedOk, "no success notice" );
         QVERIFY2( recorded, qPrintable( "no signature recorded for " + signer ) );
         QVERIFY2( !status["to_sign"].toArray().contains( signer ), "the signer is still in the queue" );
      }

      void cleanupTestCase()
      {
         driver.stop();
         save( "99-transcript.json", driver.transcript() );
         if ( esigner )
         {
            esigner->hide();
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

   const QString outDir  = env( "US3_ES_OUT", QDir::currentPath() + "/gmp-esign-web-out" );
   const QString sandbox = outDir + "/sandbox";
   QDir().mkpath( sandbox + "/settings" );
   qputenv( "US3_SETTINGS_ROOT", QFile::encodeName( sandbox + "/settings" ) );
   QSettings::setPath( QSettings::IniFormat, QSettings::UserScope, sandbox + "/settings" );
   QSettings::setPath( QSettings::IniFormat, QSettings::SystemScope, sandbox + "/settings" );

   QApplication app( argc, argv );
   QCoreApplication::setApplicationName( "ultrascan3-gmp-esign-web" );
   QCoreApplication::setOrganizationName( US3 );

   const QString work = sandbox + "/work";
   for ( const char* d : { "", "/tmp", "/reports" } )
   {
      QDir().mkpath( work + d );
   }
   US_Settings::set_workBaseDir( work );
   US_Settings::set_tmpDir( work + "/tmp" );
   US_Settings::set_default_data_location( 1 );

   const QString master = env( "US3_BL_MASTER_PW", "baseline-master" );
   US_Settings::set_UltraScanPW( QCryptographicHash::hash( master.toLatin1(), QCryptographicHash::Sha1 ) );
   US_Session::instance().storeMasterPassword( master );

   const QStringList dbpw  = US_Crypto::encrypt( env( "US3_BL_LIMS_DBPASS" ), master );
   const QStringList invpw = US_Crypto::encrypt( env( "US3_BL_USER_PASS" ), master );
   const QStringList entry = QStringList() << "GMP e-signing LIMS" << env( "US3_BL_LIMS_DBUSER", "us3php" )
                                           << env( "US3_BL_LIMS_DB", "uslims3_val" ) << env( "US3_BL_LIMS_HOST" ) << dbpw.value( 0 )
                                           << dbpw.value( 1 ) << env( "US3_BL_USER_EMAIL" ) << invpw.value( 0 ) << invpw.value( 1 )
                                           << env( "US3_BL_USER_GUID" );
   US_Settings::set_databases( QList<QStringList>() << entry );
   US_Settings::set_defaultDB( entry );

   GmpEsignWebTest test;
   const int       rc = QTest::qExec( &test, argc, argv );
   fflush( nullptr );
   std::_Exit( rc );
}

#include "gmp_esign_web.moc"
