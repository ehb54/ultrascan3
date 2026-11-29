//! \file us_gmp_sign.cpp
//! Signs a GMP report for the LIMS GMP Reports plugin.
//!
//!   us_gmp_sign sign --host HOST[:PORT] --database DB --user LOGIN
//!                    --investigator-guid SERVICE_GUID --work-dir DIR  < request.json
//!   us_gmp_sign --version
//!   us_gmp_sign --self-test
//!
//! sign reads one JSON request on stdin and writes one JSON result on stdout,
//! with the result's exit code (0 completed, 2 busy, 3 conflict, 4 not
//! eligible, 5 invalid, 6 failed, 7 outcome unknown).  The database password
//! is read from US_DB_PASSWORD and the service person's from US_INV_PASSWORD,
//! never from the command line.  Diagnostics go to stderr, and never hold the
//! comment or a password.  It starts no other process and reads no UltraScan
//! settings or anything under HOME.
#include "us_db2.h"
#include "us_defines.h"
#include "us_gmp_clock.h"
#include "us_gmp_db_signing_store.h"
#include "us_gmp_esign_status.h"
#include "us_gmp_renderer.h"
#include "us_gmp_report_archive.h"
#include "us_gmp_sign_request.h"
#include "us_gmp_sign_result.h"
#include "us_gmp_signing_operation.h"

#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTextStream>

#include <cstdio>

namespace
{
//! The api version of the program contract.
const int         kApi             = 1;
//! The us3_sql version whose procedures and tables it uses.
const char* const kSchema          = "4.3.0";
//! The longest request read from stdin.
const qint64      kMaxRequestBytes = 64 * 1024;

QTextStream&      err()
{
   static QTextStream stream( stderr );
   return stream;
}

//! The bundle directory: the parent of the directory holding the program
//! (native/linux-x86_64 for native/linux-x86_64/bin/us_gmp_sign).
QString bundleRoot( const char* argv0 )
{
   QFileInfo     self( "/proc/self/exe" );
   const QString exe = self.exists() ? self.canonicalFilePath() : QFileInfo( QString::fromLocal8Bit( argv0 ) ).absoluteFilePath();
   return QFileInfo( exe ).dir().absolutePath().remove( QRegularExpression( "/bin$" ) );
}

//! Points Qt at the bundle's plugins and fonts, before the application
//! starts, when the bundle has them.  The offscreen platform renders without
//! a display.
void useBundle( const QString& root )
{
   if ( qEnvironmentVariableIsEmpty( "QT_QPA_PLATFORM" ) )
   {
      qputenv( "QT_QPA_PLATFORM", "offscreen" );
   }
   if ( QDir( root + "/plugins" ).exists() )
   {
      qputenv( "QT_PLUGIN_PATH", QFile::encodeName( root + "/plugins" ) );
   }
   if ( QDir( root + "/fonts" ).exists() )
   {
      qputenv( "QT_QPA_FONTDIR", QFile::encodeName( root + "/fonts" ) );
   }
   // fontconfig reads only the bundle's fonts, whatever the host has.
   if ( QFile::exists( root + "/fonts/fonts.conf" ) )
   {
      qputenv( "FONTCONFIG_FILE", QFile::encodeName( root + "/fonts/fonts.conf" ) );
   }
}

//! Writes \a result to stdout and returns its exit code.
int answer( const US_GmpSignResult& result )
{
   const QByteArray json = result.toJson() + "\n";
   std::fwrite( json.constData(), 1, static_cast<size_t>( json.size() ), stdout );
   std::fflush( stdout );
   return result.exitCode();
}

int invalid( const QString& message )
{
   return answer( US_GmpSignResult::make( US_GmpOutcome::Invalid, "", message ) );
}

QByteArray readStdin( bool& tooLong )
{
   QFile in;
   if ( !in.open( stdin, QIODevice::ReadOnly ) )
   {
      tooLong = false;
      return QByteArray();
   }
   QByteArray input = in.read( kMaxRequestBytes + 1 );
   tooLong          = input.size() > kMaxRequestBytes;
   return input;
}

QString secret( const char* variable )
{
   return qEnvironmentVariable( variable );
}

int version()
{
   QJsonObject o;
   o.insert( "version", US_Version );
   o.insert( "api", kApi );
   o.insert( "schema", kSchema );
   std::printf( "%s\n", QJsonDocument( o ).toJson( QJsonDocument::Compact ).constData() );
   return 0;
}

//! Checks the bundle's files against manifest.sha256 ("<sha256>  <path>" per
//! line, paths relative to the bundle root), then renders, packs and reads
//! back a sample signed report.
int selfTest( const QString& root )
{
   QFile manifest( root + "/manifest.sha256" );
   if ( !manifest.open( QIODevice::ReadOnly ) )
   {
      err() << "self-test failed: no bundle manifest at " << manifest.fileName() << Qt::endl;
      return 1;
   }
   int files = 0;
   for ( const QByteArray& line : manifest.readAll().split( '\n' ) )
   {
      if ( line.trimmed().isEmpty() )
      {
         continue;
      }
      const int          gap  = line.indexOf( "  " );
      const QByteArray   want = line.left( gap );
      const QString      path = QString::fromUtf8( line.mid( gap + 2 ) );
      QFile              f( root + "/" + path );
      QCryptographicHash hash( QCryptographicHash::Sha256 );
      if ( gap != 64 || path.contains( ".." ) || !f.open( QIODevice::ReadOnly ) || !hash.addData( &f ) ||
           hash.result().toHex() != want )
      {
         err() << "self-test failed: bundle file differs from its manifest: " << path << Qt::endl;
         return 1;
      }
      ++files;
   }

#if QT_VERSION >= QT_VERSION_CHECK( 6, 0, 0 )
   const QStringList families = QFontDatabase::families();
#else
   const QStringList families = QFontDatabase().families();
#endif
   if ( families.isEmpty() )
   {
      err() << "self-test failed: no fonts" << Qt::endl;
      return 1;
   }

   QTemporaryDir work;
   QString       error;
   const QString runDir = QDir( work.path() ).filePath( "run/Self-Test" );
   QDir().mkpath( runDir );
   US_GmpEsignStatus status;
   US_GmpRoles       roles;
   US_GmpEsignStatus::parse( R"({"signed":[],"to_sign":["1. Test, Self"]})", status, error );
   US_GmpRoles::parse( R"(["1. Test, Self"])", "[]", "[]", roles, error );
   const US_GmpEsignStatus signed_ = status.withSignature(
      1, US_GmpDecision::Approve, QString::fromUtf8( "Self-test \xC3\xA4\xE6\x97\xA5" ), QDateTime::currentDateTimeUtc() );
   const QString sheet = US_GmpRenderer::signatureSheetHtml( signed_, roles );
   const QString pdf   = QDir( runDir ).filePath( "report.pdf" );
   const QString tar   = QDir( work.path() ).filePath( "signed.tar" );
   QStringList   members;
   if ( !work.isValid() || !US_GmpRenderer::writeSignatureSheet( sheet, QDir( runDir ).filePath( "eSignatures.pdf" ), error ) ||
        !US_GmpRenderer::writeReport( "<h1>Self-test</h1>", sheet, signed_, roles, pdf, error ) ||
        !US_GmpReportArchive::pack( QDir( work.path() ).filePath( "run" ), "Self-Test", tar, error ) ||
        !US_GmpReportArchive::list( tar, members, error ) || !members.contains( "Self-Test/report.pdf" ) )
   {
      err() << "self-test failed: " << error << Qt::endl;
      return 1;
   }
   const int pages = US_GmpRenderer::pageCount( pdf );
   std::printf( "self-test passed: %d bundle files, %d page%s\n", files, pages, pages == 1 ? "" : "s" );
   return pages > 0 ? 0 : 1;
}
} // namespace

int main( int argc, char* argv[] )
{
   const QString root = bundleRoot( argv[0] );
   useBundle( root );

   // The XDG cache (fontconfig's) goes in a directory removed on exit, never
   // under HOME.
   QTemporaryDir cache;
   if ( cache.isValid() )
   {
      qputenv( "XDG_CACHE_HOME", QFile::encodeName( cache.path() ) );
   }

   QGuiApplication application( argc, argv );
   QCoreApplication::setApplicationName( "us_gmp_sign" );
   QCoreApplication::setApplicationVersion( US_Version );

   QCommandLineParser parser;
   parser.setApplicationDescription( "Sign a GMP report for the LIMS GMP Reports plugin." );
   const QCommandLineOption version_option( "version", "Print the version, api and schema as JSON" );
   const QCommandLineOption self_test_option( "self-test", "Check the bundle and render a sample report" );
   const QCommandLineOption host_option( "host", "Database host, optionally host:port", "host" );
   const QCommandLineOption db_option( "database", "Database name", "name" );
   const QCommandLineOption user_option( "user", "Database login; its password is read from $US_DB_PASSWORD", "user" );
   const QCommandLineOption guid_option(
      "investigator-guid", "personGUID of the service person; its password is read from $US_INV_PASSWORD", "guid" );
   const QCommandLineOption work_option( "work-dir", "Existing directory to make the request's workspace in", "path" );
   parser.addOptions( { version_option, self_test_option, host_option, db_option, user_option, guid_option, work_option } );
   parser.addPositionalArgument( "command", "sign" );

   if ( !parser.parse( QCoreApplication::arguments() ) )
   {
      err() << parser.errorText() << Qt::endl;
      return invalid( "Bad options" );
   }
   if ( parser.isSet( version_option ) )
   {
      return version();
   }
   if ( parser.isSet( self_test_option ) )
   {
      return selfTest( root );
   }
   if ( parser.positionalArguments() != QStringList{ "sign" } )
   {
      err() << "usage: us_gmp_sign sign --host H --database D --user U --investigator-guid G --work-dir DIR" << Qt::endl;
      return invalid( "Expected the sign command" );
   }
   for ( const QCommandLineOption* o : { &host_option, &db_option, &user_option, &guid_option, &work_option } )
   {
      if ( parser.value( *o ).isEmpty() )
      {
         err() << "--" << o->names().first() << " is required" << Qt::endl;
         return invalid( "Missing option --" + o->names().first() );
      }
   }
   const QString workDir = QDir( parser.value( work_option ) ).absolutePath();
   if ( !QFileInfo( workDir ).isDir() || !QFileInfo( workDir ).isWritable() )
   {
      err() << "--work-dir is not a writable directory: " << workDir << Qt::endl;
      return answer( US_GmpSignResult::make( US_GmpOutcome::Failed, "workspace", "The work directory is not writable" ) );
   }

   // Each request works in a private directory, removed on exit, which also
   // holds US_Settings' store, so no settings are read or written elsewhere.
   QTemporaryDir requestDir( QDir( workDir ).filePath( "us_gmp_sign-XXXXXX" ) );
   if ( !requestDir.isValid() )
   {
      err() << "could not create a request directory in " << workDir << Qt::endl;
      return answer( US_GmpSignResult::make( US_GmpOutcome::Failed, "workspace", "The work directory is not writable" ) );
   }
   qputenv( "US3_SETTINGS_ROOT", QFile::encodeName( requestDir.filePath( "settings" ) ) );

   bool             tooLong = false;
   const QByteArray input   = readStdin( tooLong );
   if ( tooLong )
   {
      return invalid( "The request is too long" );
   }
   US_GmpSignRequest request;
   US_GmpSigner      signer;
   QString           error;
   if ( !US_GmpSignRequest::fromProgramInput( input, request, signer, error ) )
   {
      return invalid( "Invalid request: " + error );
   }

   const QString        host        = parser.value( host_option );
   const QString        database    = parser.value( db_option );
   const QString        user        = parser.value( user_option );
   const QString        serviceGuid = parser.value( guid_option );
   const QString        dbPassword  = secret( "US_DB_PASSWORD" );
   const QString        invPassword = secret( "US_INV_PASSWORD" );
   US_GmpDbSigningStore store(
      [=]( QString& connectError ) -> std::unique_ptr<IUS_DB2>
      {
         auto db = std::make_unique<US_DB2>();
         if ( !db->connectAuthenticated( host, database, user, dbPassword, serviceGuid, invPassword, connectError ) )
         {
            err() << "connect failed: " << connectError << Qt::endl;
            return nullptr;
         }
         return db;
      },
      QString( "plugin/gmp-signing " ) + US_Version );
   US_SystemClock         clock;
   US_GmpSigningOperation operation( store, clock, requestDir.path() );
   const US_GmpSignResult result = operation.sign( signer, request );
   if ( result.outcome != US_GmpOutcome::Completed )
   {
      err() << "operation " << request.operationID.toString( QUuid::WithoutBraces ) << ": "
            << US_GmpSignResult::outcomeText( result.outcome ) << " " << result.reason << Qt::endl;
   }
   return answer( result );
}
