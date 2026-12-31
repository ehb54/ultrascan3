//! \file us_rotor_calc.cpp
//! Calculates a rotor calibration (rotor stretch) for a caller that runs it as a separate process.
//!
//!   us_rotor_calc scans      --host HOST[:PORT] --database DB --user LOGIN
//!                            --investigator-guid SERVICE_GUID --work-dir DIR < request.json
//!   us_rotor_calc calculate  (same options) < request.json
//!   us_rotor_calc --version
//!   us_rotor_calc --self-test
//!
//! Each command reads one JSON request on stdin and writes one JSON result on stdout, with the
//! result's exit code (0 completed, 4 not eligible, 5 invalid, 6 failed).  It reads the experiment's
//! data from the database and writes nothing to it.  The database password is read from
//! US_DB_PASSWORD and the service person's from US_INV_PASSWORD, never from the command line.  It
//! starts no other process and needs no display.  doc/rotor_calc.md has the contract.
#include "us_db2.h"
#include "us_defines.h"
#include "us_rotor_calibration_run.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTextStream>

#include <cmath>
#include <cstdio>

namespace
{
//! The api version of the program contract.
const int    kApi             = 1;
const qint64 kMaxRequestBytes = 64 * 1024;

QTextStream& err()
{
   static QTextStream stream( stderr );
   return stream;
}

int answer( const US_GmpFitmenResult& result )
{
   const QByteArray json    = result.toJson() + "\n";
   const size_t     written = std::fwrite( json.constData(), 1, static_cast<size_t>( json.size() ), stdout );
   if ( written != static_cast<size_t>( json.size() ) || std::fflush( stdout ) != 0 )
   {
      return US_GmpFitmenResult::exitCode( US_GmpFitmenOutcome::Failed );
   }
   return result.exitCode();
}

int invalid( const QString& message )
{
   return answer( US_GmpFitmenResult::make( US_GmpFitmenOutcome::Invalid, "request", message ) );
}

int version()
{
   QJsonObject o;
   o.insert( "version", US_Version );
   o.insert( "api", kApi );
   o.insert( "commands", QJsonArray::fromStringList( US_RotorCalibrationRequest::commands() ) );
   std::printf( "%s\n", QJsonDocument( o ).toJson( QJsonDocument::Compact ).constData() );
   return 0;
}

//! Calculates a sample run whose edges move 1e-7 cm per rpm.
int selfTest()
{
   US_RotorCalibrationRun::Data data;
   data.runID = "self-test";
   data.names << "1.A.260";
   US_DataIO::RawData triple;
   triple.type[0] = 'R';
   triple.type[1] = 'I';
   triple.cell    = 1;
   triple.channel = 'A';
   for ( int k = 0; k < 14001; k++ )
   {
      triple.xvalues << 5.8 + 0.0001 * k;
   }
   for ( int rpm = 10000; rpm <= 40000; rpm += 10000 )
   {
      US_DataIO::Scan scan;
      scan.rpm = rpm;
      for ( double r : triple.xvalues )
      {
         scan.rvalues << 100.0 + 1000.0 * qBound( 0.0, ( r - 5.9 - 1.0e-7 * rpm ) / 0.02, 1.0 );
      }
      triple.scanData << scan;
   }
   data.triples << triple;
   US_RotorCalibrationRequest request;
   request.command = "calculate";
   request.rotor   = "Self-test";
   US_RotorCalibrationCalc::Limit limit;
   limit.rect[0] = QRectF( QPointF( 5.85, 105.05 ), QPointF( 5.95, 1094.95 ) );
   limit.used[0] = true;
   request.regions.insert( "1.A.260", limit );
   const US_GmpFitmenResult result      = US_RotorCalibrationRun::calculate( data, request, QDateTime::currentDateTime() );
   const double             coefficient = result.data.value( "coefficients" ).toArray().at( 1 ).toDouble();
   if ( result.outcome != US_GmpFitmenOutcome::Completed || std::fabs( coefficient - 1.0e-7 ) > 5.0e-9 )
   {
      err() << "self-test failed: " << result.message << " coefficient " << coefficient << Qt::endl;
      return 1;
   }
   std::printf( "self-test passed: coefficient %.4e\n", coefficient );
   return 0;
}
} // namespace

int main( int argc, char* argv[] )
{
   QCoreApplication application( argc, argv );
   QCoreApplication::setApplicationName( "us_rotor_calc" );
   QCoreApplication::setApplicationVersion( US_Version );

   QCommandLineParser parser;
   parser.setApplicationDescription( "Calculate a rotor calibration from an experiment in the database." );
   const QCommandLineOption version_option( "version", "Print the version, api and commands as JSON" );
   const QCommandLineOption self_test_option( "self-test", "Calculate a sample calibration" );
   const QCommandLineOption host_option( "host", "Database host, optionally host:port", "host" );
   const QCommandLineOption db_option( "database", "Database name", "name" );
   const QCommandLineOption user_option( "user", "Database login; its password is read from $US_DB_PASSWORD", "user" );
   const QCommandLineOption guid_option(
      "investigator-guid", "personGUID of the service person; its password is read from $US_INV_PASSWORD", "guid" );
   const QCommandLineOption work_option( "work-dir", "Existing directory for the request's files and private settings", "path" );
   parser.addOptions( { version_option, self_test_option, host_option, db_option, user_option, guid_option, work_option } );
   parser.addPositionalArgument( "command", US_RotorCalibrationRequest::commands().join( ", " ) );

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
      return selfTest();
   }
   const QStringList commands = parser.positionalArguments();
   const QString     command  = commands.size() == 1 ? commands.first() : QString();
   if ( !US_RotorCalibrationRequest::commands().contains( command ) )
   {
      return invalid( "Expected one of the commands " + US_RotorCalibrationRequest::commands().join( ", " ) );
   }
   for ( const QCommandLineOption* o : { &host_option, &db_option, &user_option, &guid_option } )
   {
      if ( parser.value( *o ).isEmpty() )
      {
         return invalid( "Missing option --" + o->names().first() );
      }
   }

   QFile in;
   if ( !in.open( stdin, QIODevice::ReadOnly ) )
   {
      return invalid( "The request cannot be read" );
   }
   // A pipe can return less than was asked for before its end.
   QByteArray input;
   while ( input.size() <= kMaxRequestBytes )
   {
      const QByteArray part = in.read( kMaxRequestBytes + 1 - input.size() );
      if ( part.isEmpty() )
      {
         break;
      }
      input += part;
   }
   if ( input.size() > kMaxRequestBytes )
   {
      return invalid( "The request is too long" );
   }
   US_RotorCalibrationRequest request;
   QString                    error;
   if ( !US_RotorCalibrationRequest::fromJson( command, input, request, error ) )
   {
      return invalid( "Invalid request: " + error );
   }

   const QString workDir =
      parser.value( work_option ).isEmpty() ? QDir::tempPath() : QDir( parser.value( work_option ) ).absolutePath();
   QTemporaryDir requestDir( QDir( workDir ).filePath( "us_rotor_calc-XXXXXX" ) );
   if ( !requestDir.isValid() )
   {
      return answer( US_GmpFitmenResult::make( US_GmpFitmenOutcome::Failed, "workspace", "The work directory is not writable" ) );
   }
   qputenv( "US3_SETTINGS_ROOT", QFile::encodeName( requestDir.filePath( "settings" ) ) );

   US_DB2 db;
   if ( !db.connectAuthenticated( parser.value( host_option ),
                                  parser.value( db_option ),
                                  parser.value( user_option ),
                                  qEnvironmentVariable( "US_DB_PASSWORD" ),
                                  parser.value( guid_option ),
                                  qEnvironmentVariable( "US_INV_PASSWORD" ),
                                  error ) )
   {
      err() << "connect failed: " << error << Qt::endl;
      return answer( US_GmpFitmenResult::make( US_GmpFitmenOutcome::Failed, "connect", "The database could not be reached" ) );
   }
   const US_GmpFitmenResult result = US_RotorCalibrationRun::run( db, request, requestDir.path() );
   if ( result.outcome != US_GmpFitmenOutcome::Completed )
   {
      err() << command << " experiment " << request.experimentID << ": " << result.reason << " " << result.message << Qt::endl;
   }
   return answer( result );
}
