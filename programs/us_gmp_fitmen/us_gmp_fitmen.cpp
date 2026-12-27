//! \file us_gmp_fitmen.cpp
//! Previews and applies a manual GMP fit-meniscus decision for a caller that
//! runs it as a separate process.
//!
//!   us_gmp_fitmen preview --host HOST[:PORT] --database DB --user LOGIN
//!                         --investigator-guid SERVICE_GUID  < request.json
//!   us_gmp_fitmen apply   (same options)  < request.json
//!   us_gmp_fitmen --version
//!   us_gmp_fitmen --self-test
//!
//! Each command reads one JSON request on stdin and writes one JSON result on
//! stdout, with the result's exit code (0 completed, 2 busy, 3 conflict, 4 not
//! eligible, 5 invalid, 6 failed, 7 outcome unknown).  preview writes nothing.
//! The database password is read from US_DB_PASSWORD and the service person's
//! from US_INV_PASSWORD, never from the command line.  It starts no other
//! process and reads no UltraScan settings or anything under HOME.
#include "us_db2.h"
#include "us_defines.h"
#include "us_gmp_fitmen_request.h"
#include "us_gmp_fitmen_store.h"
#include "us_program_input.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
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

int answer( const US_GmpFitmenResult& result )
{
   const QByteArray json = result.toJson() + "\n";
   std::fwrite( json.constData(), 1, static_cast<size_t>( json.size() ), stdout );
   std::fflush( stdout );
   return result.exitCode();
}

int invalid( const QString& message )
{
   return answer( US_GmpFitmenResult::make( US_GmpFitmenOutcome::Invalid, "invalid", message ) );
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

//! Checks the bundle's files against manifest.sha256, then fits a sample set.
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

   QVector<US_GmpFitmenRow> rows;
   for ( int ii = 0; ii < 9; ii++ )
   {
      const double m = 5.82 + 0.01 * ii;
      const double r = 0.004 + 0.5 * ( m - 5.86 ) * ( m - 5.86 );
      rows << US_GmpFitmenRow{ m, 0.0, r * r };
   }
   const US_GmpFitmenFit2D f = US_GmpFitmenFit::fit2d( US_GmpFitmenFit::parse( US_GmpFitmenFit::tableLines( rows, false ) ), 2 );
   QString                 error;
   const QByteArray        edit = US_GmpFitmenEdit::rewrite(
      "<meniscus radius=\"5.9\"/>\n<data_range left=\"5.98\" right=\"7.1\"/>\n", true, f.recommended, false, 0.0, error );
   if ( !f.ok || qAbs( f.recommended - 5.86 ) > 1e-3 || !edit.contains( "5.86000" ) )
   {
      err() << "self-test failed: the sample fit gave " << f.recommended << " " << f.error << error << Qt::endl;
      return 1;
   }
   std::printf( "self-test passed: %d bundle files, sample meniscus %.5f\n", files, f.recommended );
   return 0;
}
} // namespace

int main( int argc, char* argv[] )
{
   const QString    root = bundleRoot( argv[0] );
   QCoreApplication application( argc, argv );
   QCoreApplication::setApplicationName( "us_gmp_fitmen" );
   QCoreApplication::setApplicationVersion( US_Version );

   QCommandLineParser parser;
   parser.setApplicationDescription( "Preview or apply a manual GMP fit-meniscus decision." );
   const QCommandLineOption version_option( "version", "Print the version, api and schema as JSON" );
   const QCommandLineOption self_test_option( "self-test", "Check the bundle and fit a sample set" );
   const QCommandLineOption host_option( "host", "Database host, optionally host:port", "host" );
   const QCommandLineOption db_option( "database", "Database name", "name" );
   const QCommandLineOption user_option( "user", "Database login; its password is read from $US_DB_PASSWORD", "user" );
   const QCommandLineOption guid_option(
      "investigator-guid", "personGUID of the service person; its password is read from $US_INV_PASSWORD", "guid" );
   const QCommandLineOption work_option( "work-dir", "Existing directory for the request's private settings", "path" );
   parser.addOptions( { version_option, self_test_option, host_option, db_option, user_option, guid_option, work_option } );
   parser.addPositionalArgument( "command", "preview or apply" );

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
   if ( command != "preview" && command != "apply" )
   {
      err() << "usage: us_gmp_fitmen preview|apply --host H --database D --user U --investigator-guid G" << Qt::endl;
      return invalid( "Expected the preview or apply command" );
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
   QTemporaryDir requestDir( QDir( workDir ).filePath( "us_gmp_fitmen-XXXXXX" ) );
   if ( !requestDir.isValid() )
   {
      err() << "could not create a request directory in " << workDir << Qt::endl;
      return answer( US_GmpFitmenResult::make( US_GmpFitmenOutcome::Failed, "workspace", "The work directory is not writable" ) );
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

   US_GmpFitmenProgramRequest request;
   QString                    error;
   const bool                 parsed = command == "preview" ? US_GmpFitmenProgramRequest::previewFromJson( input, request, error )
                                                            : US_GmpFitmenProgramRequest::applyFromJson( input, request, error );
   if ( !parsed )
   {
      return invalid( "Invalid request: " + error );
   }

   const QString     host        = parser.value( host_option );
   const QString     database    = parser.value( db_option );
   const QString     user        = parser.value( user_option );
   const QString     serviceGuid = parser.value( guid_option );
   const QString     dbPassword  = qEnvironmentVariable( "US_DB_PASSWORD" );
   const QString     invPassword = qEnvironmentVariable( "US_INV_PASSWORD" );
   US_GmpFitmenStore store(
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
      QString( "us_gmp_fitmen " ) + US_Version );

   const US_GmpFitmenResult result =
      command == "preview"
         ? store.preview( request.requestID, request.actor, request.settings )
         : store.apply( request.operationID, request.requestID, request.actor, request.version, request.settings, request.choice );
   if ( result.outcome != US_GmpFitmenOutcome::Completed )
   {
      err() << command << " request " << request.requestID << ": " << US_GmpFitmenResult::outcomeText( result.outcome ) << " "
            << result.reason << " " << result.message << Qt::endl;
   }
   return answer( result );
}
