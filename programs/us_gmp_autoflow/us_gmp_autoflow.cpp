//! \file us_gmp_autoflow.cpp
//! Prepares and saves the GMP import and edit stages of a run for a caller
//! that runs it as a separate process.
//!
//!   us_gmp_autoflow import-prepare --host HOST[:PORT] --database DB --user LOGIN
//!                                  --investigator-guid SERVICE_GUID --work-dir DIR < request.json
//!   us_gmp_autoflow import-save    (same options) < request.json
//!   us_gmp_autoflow edit-prepare   (same options) < request.json
//!   us_gmp_autoflow edit-save      (same options) < request.json
//!   us_gmp_autoflow analysis-status (same options) < request.json
//!   us_gmp_autoflow analysis-cancel (same options) < request.json
//!   us_gmp_autoflow analysis-complete (same options) < request.json
//!   us_gmp_autoflow --version
//!   us_gmp_autoflow --self-test
//!
//! Each command reads one JSON request on stdin and writes one JSON result on
//! stdout, with the result's exit code (0 completed, 2 busy, 3 conflict, 4 not
//! eligible, 5 invalid, 6 failed, 7 outcome unknown).  A prepare and
//! analysis-status write nothing to the database.  The database password is
//! read from US_DB_PASSWORD and the service person's from US_INV_PASSWORD,
//! never from the command line.  It starts no other process and needs no
//! display.  doc/gmp_autoflow.md has the contract.
#include "us_db2.h"
#include "us_defines.h"
#include "us_gmp_autoflow_request.h"
#include "us_gmp_autoflow_store.h"
#include "us_gmp_edit_calc.h"
#include "us_program_input.h"
#include "us_settings.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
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
const int         kMaxRequestBytes = 64 * 1024;

QTextStream&      err()
{
   static QTextStream stream( stderr );
   return stream;
}

QString bundleRoot( const char* argv0 )
{
   QFileInfo     self( "/proc/self/exe" );
   const QString exe = self.exists() ? self.canonicalFilePath() : QFileInfo( QString::fromLocal8Bit( argv0 ) ).absoluteFilePath();
   return QFileInfo( exe ).dir().absolutePath().remove( QRegularExpression( "/bin$" ) );
}

int answer( const US_GmpAutoflowResult& result )
{
   const QByteArray json = result.toJson() + "\n";
   std::fwrite( json.constData(), 1, static_cast<size_t>( json.size() ), stdout );
   std::fflush( stdout );
   return result.exitCode();
}

int invalid( const QString& message )
{
   return answer( US_GmpAutoflowResult::make( US_GmpAutoflowOutcome::Invalid, "invalid", message ) );
}

int version()
{
   QJsonObject o;
   o.insert( "version", US_Version );
   o.insert( "api", kApi );
   o.insert( "schema", kSchema );
   o.insert( "commands", QJsonArray::fromStringList( US_GmpAutoflowRequest::commands() ) );
   std::printf( "%s\n", QJsonDocument( o ).toJson( QJsonDocument::Compact ).constData() );
   return 0;
}

//! Checks the bundle's files against manifest.sha256, then edits a sample triple.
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

   // A sample triple: a meniscus peak at 5.95 over a flat solution.
   US_DataIO::RawData data;
   for ( int rr = 0; rr < 600; rr++ )
   {
      data.xvalues << 5.8 + 0.002 * rr;
   }
   for ( int ss = 0; ss < 10; ss++ )
   {
      US_DataIO::Scan scan;
      for ( int rr = 0; rr < 600; rr++ )
      {
         scan.rvalues << ( qAbs( data.xvalues[rr] - 5.95 ) < 0.003 ? 1.5 : 0.4 );
      }
      data.scanData << scan;
   }
   double                                  plateau = 0.0;
   QVector<US_DataIO::RawData>             all{ data };
   const QList<US_GmpEditCalc::TripleEdit> edits = US_GmpEditCalc::automaticEdits(
      all, QStringList{ "2 / A / 280" }, QList<double>{ 6.9 }, QList<QStringList>{ { "0", "0", "1" } }, false, plateau );
   US_GmpEditCalc::Jobs jobs;
   jobs.twoDsa   = true;
   jobs.twoDsaFm = true;
   if ( edits.size() != 1 || qAbs( edits[0].meniscus - 5.95 ) > 0.003 || !US_GmpEditCalc::checkEdit( edits[0] ).isEmpty() ||
        US_GmpEditCalc::analysisJson( jobs, true ) != "{\"to_process\":[\"2DSA\",\"2DSA_FM\"]}" )
   {
      err() << "self-test failed: the sample edit gave meniscus " << ( edits.isEmpty() ? 0.0 : edits[0].meniscus ) << Qt::endl;
      return 1;
   }
   std::printf( "self-test passed: %d bundle files, sample meniscus %.4f\n", files, edits[0].meniscus );
   return 0;
}
} // namespace

int main( int argc, char* argv[] )
{
   const QString    root = bundleRoot( argv[0] );
   QCoreApplication application( argc, argv );
   QCoreApplication::setApplicationName( "us_gmp_autoflow" );
   QCoreApplication::setApplicationVersion( US_Version );

   QCommandLineParser parser;
   parser.setApplicationDescription( "Prepare or save the GMP import and edit stages of a run." );
   const QCommandLineOption version_option( "version", "Print the version, api and schema as JSON" );
   const QCommandLineOption self_test_option( "self-test", "Check the bundle and edit a sample triple" );
   const QCommandLineOption host_option( "host", "Database host, optionally host:port", "host" );
   const QCommandLineOption db_option( "database", "Database name", "name" );
   const QCommandLineOption user_option( "user", "Database login; its password is read from $US_DB_PASSWORD", "user" );
   const QCommandLineOption guid_option(
      "investigator-guid", "personGUID of the service person; its password is read from $US_INV_PASSWORD", "guid" );
   const QCommandLineOption work_option( "work-dir", "Existing directory for the request's files and private settings", "path" );
   parser.addOptions( { version_option, self_test_option, host_option, db_option, user_option, guid_option, work_option } );
   parser.addPositionalArgument( "command", US_GmpAutoflowRequest::commands().join( ", " ) );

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
   if ( !US_GmpAutoflowRequest::commands().contains( command ) )
   {
      err() << "usage: us_gmp_autoflow " << US_GmpAutoflowRequest::commands().join( "|" )
            << " --host H --database D --user U --investigator-guid G" << Qt::endl;
      return invalid( "Expected one of the commands " + US_GmpAutoflowRequest::commands().join( ", " ) );
   }
   for ( const QCommandLineOption* o : { &host_option, &db_option, &user_option, &guid_option } )
   {
      if ( parser.value( *o ).isEmpty() )
      {
         err() << "--" << o->names().first() << " is required" << Qt::endl;
         return invalid( "Missing option --" + o->names().first() );
      }
   }
   const QString workDir =
      parser.value( work_option ).isEmpty() ? QDir::tempPath() : QDir( parser.value( work_option ) ).absolutePath();
   QTemporaryDir requestDir( QDir( workDir ).filePath( "us_gmp_autoflow-XXXXXX" ) );
   if ( !requestDir.isValid() )
   {
      err() << "could not create a request directory in " << workDir << Qt::endl;
      return answer(
         US_GmpAutoflowResult::make( US_GmpAutoflowOutcome::Failed, "workspace", "The work directory is not writable" ) );
   }
   qputenv( "US3_SETTINGS_ROOT", QFile::encodeName( requestDir.filePath( "settings" ) ) );

   QByteArray input;
   switch ( us_read_program_input( stdin, kMaxRequestBytes, input ) )
   {
      case US_ProgramInputStatus::TooLong:
         return invalid( "The request is too long" );
      case US_ProgramInputStatus::Unreadable:
         return invalid( "The request cannot be read" );
      case US_ProgramInputStatus::Complete:
         break;
   }

   US_GmpAutoflowRequest request;
   QString               error;
   if ( !US_GmpAutoflowRequest::fromJson( command, input, request, error ) )
   {
      return invalid( "Invalid request: " + error );
   }

   const QString       host        = parser.value( host_option );
   const QString       database    = parser.value( db_option );
   const QString       user        = parser.value( user_option );
   const QString       serviceGuid = parser.value( guid_option );
   const QString       dbPassword  = qEnvironmentVariable( "US_DB_PASSWORD" );
   const QString       invPassword = qEnvironmentVariable( "US_INV_PASSWORD" );
   US_GmpAutoflowStore store(
      [=]( QString& connectError ) -> std::unique_ptr<IUS_DB2>
      {
         auto db = std::make_unique<US_DB2>();
         if ( !db->connectAuthenticated( host, database, user, dbPassword, serviceGuid, invPassword, connectError ) )
         {
            err() << "connect failed: " << connectError << Qt::endl;
            return nullptr;
         }
         // The signed-in person, as the desktop records it at login
         db->query( QStringList( "get_user_info" ) );
         if ( db->lastErrno() == IUS_DB2::OK && db->next() )
         {
            US_Settings::set_us_inv_name( db->value( 2 ).toString() + ", " + db->value( 1 ).toString() );
            US_Settings::set_us_inv_ID( db->value( 0 ).toInt() );
            US_Settings::set_us_inv_level( db->value( 5 ).toInt() );
         }
         return db;
      },
      QString( "us_gmp_autoflow " ) + US_Version,
      requestDir.filePath( "work" ) );

   US_GmpAutoflowResult result;
   if ( command == "import-prepare" )
   {
      result = store.importPrepare( request.autoflowID, request.actor, request.import, request.scanView );
   }
   else if ( command == "import-save" )
   {
      result = store.importSave(
         request.operationID, request.autoflowID, request.actor, request.version, request.import, request.comment );
   }
   else if ( command == "analysis-status" )
   {
      result = store.analysisStatus( request.autoflowID, request.actor );
   }
   else if ( command == "analysis-fit" )
   {
      result = store.analysisFit( request.operationID, request.autoflowID, request.actor, request.requestID );
   }
   else if ( command == "analysis-cancel" )
   {
      result = store.analysisCancel( request.operationID, request.autoflowID, request.actor, request.requestID, request.comment );
   }
   else if ( command == "analysis-complete" )
   {
      result = store.analysisComplete(
         request.operationID, request.autoflowID, request.actor, request.analysisIDs, request.without, request.comment );
   }
   else if ( command == "edit-prepare" )
   {
      result = store.editPrepare( request.autoflowID, request.actor, request.edit, request.scanView );
   }
   else
   {
      result =
         store.editSave( request.operationID, request.autoflowID, request.actor, request.version, request.edit, request.comment );
   }
   if ( result.outcome != US_GmpAutoflowOutcome::Completed )
   {
      err() << command << " run " << request.autoflowID << ": " << US_GmpAutoflowResult::outcomeText( result.outcome ) << " "
            << result.reason << " " << result.message << Qt::endl;
   }
   return answer( result );
}
