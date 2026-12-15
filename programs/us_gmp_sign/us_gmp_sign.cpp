//! \file us_gmp_sign.cpp
//! Signs a GMP report for a caller that runs it as a separate process.
//!
//!   us_gmp_sign sign --host HOST[:PORT] --database DB --user LOGIN
//!                    --investigator-guid SERVICE_GUID --work-dir DIR  < request.json
//!   us_gmp_sign version  (same database options)  < {"autoflow_id": N}
//!   us_gmp_sign reassign (same database options)  < request.json
//!   us_gmp_sign --version  (includes the report formats it signs)
//!   us_gmp_sign --self-test
//!
//! version prints the run's report aggregate version and who may take each
//! role, writing nothing.  reassign changes who signs, by person ID; see
//! US_GmpAssignRequest and US_GmpDbSigningStore::assign.  --work-dir is
//! optional for both.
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
#include "us_gmp_assign_request.h"
#include "us_gmp_clock.h"
#include "us_gmp_db_signing_store.h"
#include "us_gmp_esign_status.h"
#include "us_gmp_pdf_composer.h"
#include "us_gmp_renderer.h"
#include "us_gmp_report_archive.h"
#include "us_gmp_report_format.h"
#include "us_gmp_report_printer.h"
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
#include <QJsonArray>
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
   // The report formats it signs, so a caller can check before offering one.
   o.insert( "formats", QJsonArray::fromStringList( US_GmpReportFormat::supported() ) );
   std::printf( "%s\n", QJsonDocument( o ).toJson( QJsonDocument::Compact ).constData() );
   return 0;
}

//! The result of a store call that did not complete.
US_GmpSignResult storeFailure( US_GmpStoreStatus status, const QString& reason, const QString& error )
{
   switch ( status )
   {
      case US_GmpStoreStatus::Busy:
         return US_GmpSignResult::make( US_GmpOutcome::Busy, reason, error );
      case US_GmpStoreStatus::Changed:
         return US_GmpSignResult::make( US_GmpOutcome::Conflict, reason, error );
      case US_GmpStoreStatus::Refused:
      case US_GmpStoreStatus::NotFound:
         return US_GmpSignResult::make(
            reason == "request_mismatch" ? US_GmpOutcome::Invalid : US_GmpOutcome::NotEligible, reason, error );
      case US_GmpStoreStatus::Unknown:
         return US_GmpSignResult::make( US_GmpOutcome::OutcomeUnknown, reason, error );
      default:
         return US_GmpSignResult::make( US_GmpOutcome::Failed, reason, error );
   }
}

QJsonArray candidateList( const QList<US_GmpCandidate>& people )
{
   QJsonArray a;
   for ( const US_GmpCandidate& c : people )
   {
      QJsonObject o;
      o.insert( "person_id", c.personID );
      o.insert( "label", c.label );
      a.append( o );
   }
   return a;
}

//! The version command: the aggregate version and the candidates.
int versionCommand( US_GmpDbSigningStore& store, const QByteArray& input )
{
   int     autoflowID = 0;
   QString error;
   if ( !US_GmpAssignRequest::autoflowFromProgramInput( input, autoflowID, error ) )
   {
      return invalid( "Invalid request: " + error );
   }
   const US_GmpResult<US_GmpAssignmentView> view = store.candidates( autoflowID );
   if ( view.status != US_GmpStoreStatus::Ok )
   {
      err() << "version " << autoflowID << ": " << view.reason << " " << view.error << Qt::endl;
      return answer( storeFailure( view.status, view.reason, view.error ) );
   }
   QJsonObject candidates;
   candidates.insert( "operators", candidateList( view.value.operators ) );
   candidates.insert( "reviewers", candidateList( view.value.reviewers ) );
   candidates.insert( "approvers", candidateList( view.value.approvers ) );
   QJsonObject o;
   o.insert( "result", "completed" );
   o.insert( "version", QString::fromLatin1( view.value.version ) );
   o.insert( "candidates", candidates );
   const QByteArray json = QJsonDocument( o ).toJson( QJsonDocument::Compact ) + "\n";
   std::fwrite( json.constData(), 1, static_cast<size_t>( json.size() ), stdout );
   std::fflush( stdout );
   return 0;
}

//! The reassign command.
int reassignCommand( US_GmpDbSigningStore& store, const QByteArray& input )
{
   US_GmpAssignRequest request;
   QString             error;
   if ( !US_GmpAssignRequest::fromProgramInput( input, request, error ) )
   {
      return invalid( "Invalid request: " + error );
   }
   const US_GmpResult<US_GmpSignResult> done = store.assign( request );
   if ( done.status == US_GmpStoreStatus::Ok )
   {
      return answer( done.value );
   }
   err() << "operation " << request.operationID.toString( QUuid::WithoutBraces ) << ": " << done.reason << " " << done.error
         << Qt::endl;
   return answer( storeFailure( done.status, done.reason, done.error ) );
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

   // A two-page base PDF report with its signature pages appended.
   QString composedText;
   if ( US_GmpPdfComposer::available() )
   {
      const QString base     = QDir( work.path() ).filePath( "base.pdf" );
      const QString sigPages = QDir( work.path() ).filePath( "signature-pages.pdf" );
      const QString composed = QDir( work.path() ).filePath( "composed.pdf" );
      if ( !US_GmpReportPrinter::print( "<h1>Self-test</h1><p>Page one</p><p style=\"page-break-before: always\">Page two</p>",
                                        base, "Self-test", error ) ||
           !US_GmpRenderer::writeSignaturePages( sheet, signed_, roles, "Self-test", sigPages, error ) ||
           !US_GmpPdfComposer::compose( base, sigPages, composed, error ) ||
           !US_GmpPdfComposer::pagesMatch( base, 0, composed, 0, 2, error ) )
      {
         err() << "self-test failed: base PDF report: " << error << Qt::endl;
         return 1;
      }
      const int basePages = US_GmpPdfComposer::pageCount( base, error );
      const int total     = US_GmpPdfComposer::pageCount( composed, error );
      if ( basePages != 2 || total != basePages + US_GmpPdfComposer::pageCount( sigPages, error ) )
      {
         err() << "self-test failed: base PDF report: " << basePages << " base pages, " << total << " composed" << Qt::endl;
         return 1;
      }
      composedText = QString( "; base PDF report %1 pages, %2 composed" ).arg( basePages ).arg( total );
   }
   std::printf( "self-test passed: %d bundle files, %d page%s, formats %s%s\n", files, pages, pages == 1 ? "" : "s",
                qPrintable( US_GmpReportFormat::supported().join( "," ) ), qPrintable( composedText ) );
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
   parser.setApplicationDescription( "Sign a GMP report." );
   const QCommandLineOption version_option( "version", "Print the version, api and schema as JSON" );
   const QCommandLineOption self_test_option( "self-test", "Check the bundle and render a sample report" );
   const QCommandLineOption host_option( "host", "Database host, optionally host:port", "host" );
   const QCommandLineOption db_option( "database", "Database name", "name" );
   const QCommandLineOption user_option( "user", "Database login; its password is read from $US_DB_PASSWORD", "user" );
   const QCommandLineOption guid_option(
      "investigator-guid", "personGUID of the service person; its password is read from $US_INV_PASSWORD", "guid" );
   const QCommandLineOption work_option( "work-dir", "Existing directory to make the request's workspace in", "path" );
   parser.addOptions( { version_option, self_test_option, host_option, db_option, user_option, guid_option, work_option } );
   parser.addPositionalArgument( "command", "sign, version or reassign" );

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
   const QStringList commands = parser.positionalArguments();
   const QString     command  = commands.size() == 1 ? commands.first() : QString();
   if ( command != "sign" && command != "version" && command != "reassign" )
   {
      err() << "usage: us_gmp_sign sign|version|reassign --host H --database D --user U --investigator-guid G [--work-dir DIR]"
            << Qt::endl;
      return invalid( "Expected the sign, version or reassign command" );
   }
   for ( const QCommandLineOption* o : { &host_option, &db_option, &user_option, &guid_option, &work_option } )
   {
      if ( parser.value( *o ).isEmpty() && ( o != &work_option || command == "sign" ) )
      {
         err() << "--" << o->names().first() << " is required" << Qt::endl;
         return invalid( "Missing option --" + o->names().first() );
      }
   }
   const QString workDir =
      parser.value( work_option ).isEmpty() ? QDir::tempPath() : QDir( parser.value( work_option ) ).absolutePath();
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
      QString( "us_gmp_sign " ) + US_Version );
   if ( command == "version" )
   {
      return versionCommand( store, input );
   }
   if ( command == "reassign" )
   {
      return reassignCommand( store, input );
   }

   US_GmpSignRequest request;
   US_GmpSigner      signer;
   QString           error;
   if ( !US_GmpSignRequest::fromProgramInput( input, request, signer, error ) )
   {
      return invalid( "Invalid request: " + error );
   }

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
