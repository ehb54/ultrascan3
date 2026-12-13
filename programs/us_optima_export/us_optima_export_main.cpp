//! \file us_optima_export_main.cpp
//! Converts one Optima run to the files the GMP live update writes.
//!
//!   us_optima_export --host HOST [--port PORT] [--database DB] --user LOGIN
//!                    --run-id RUNID --output-dir DIR [--chromoab TABLE]
//!                    [--correct-radii YES|NO]
//!   us_optima_export --handoff --config INSTANCE.json  < request.json
//!   us_optima_export --version
//!
//! It reads the run by its native ExperimentRun.RunId and writes
//! <runID>.<RI|IP|FI|WI>.<cell>.<A|B>.<wl>.auc, <runID>.time_state.tmst and
//! <runID>.time_state.xml flat into DIR, then prints one JSON object. The
//! Optima database password is read from US_OPTIMA_PASSWORD. Exit codes: 0
//! written, 3 no data, 4 no connection, 5 invalid arguments, 6 errors.
//!
//! --handoff implements the LIMS Optima plugin's converter contract: the request
//! {instance_id, instrument_id, native_experiment_id, native_run_id, staging_dir}
//! on stdin, the result on stdout. INSTANCE.json is the connector's instance file
//! (/etc/us-optima-connector/<instance>.json): the instrument's optima_db gives the
//! address, database and login, and its postgres_secret_file the password. The
//! instrument's chromatic aberration table (instrument.chromaticAB, as the desktop
//! reads it) comes from the request's chromatic_aberration, else the instrument's
//! chromatic_aberration in the connector file.
//! Exit 0 is a result, 75 a read failure to retry, 5 a request or configuration
//! the tool refuses.
#include "us_defines.h"
#include "us_optima_export.h"
#include "us_revision.h"
#include "us_xpn_data.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cstdio>

namespace
{
QString converterVersion()
{
   return QString( "us_optima_export %1+%2 %3%4" ).arg( US_Version, BUILDNUM, GIT_REVISION, QString( LOCAL_CHANGES ).trimmed() );
}

int print( const QJsonObject& o, int code )
{
   std::printf( "%s\n", QJsonDocument( o ).toJson( QJsonDocument::Compact ).constData() );
   std::fflush( stdout );
   return code;
}

QJsonObject resultJson( const US_OptimaExport::Result& r )
{
   QJsonObject o;
   o.insert( "converter_version", converterVersion() );
   o.insert( "experiment_name", r.experimentName );
   o.insert( "run_name", r.runName );
   o.insert( "run_status", r.runStatus );
   o.insert( "optics_collected", QJsonArray::fromStringList( r.optics ) );
   o.insert( "files", QJsonArray::fromStringList( r.files ) );
   o.insert( "tmstamp_ok", r.tmstampOK );
   o.insert( "correct_radii", r.correctRadii );
   o.insert( "no_data", r.noData );
   o.insert( "errors", QJsonArray::fromStringList( r.errors ) );
   return o;
}

int invalid( const QString& message )
{
   QJsonObject o;
   o.insert( "converter_version", converterVersion() );
   o.insert( "errors", QJsonArray{ message } );
   return print( o, 5 );
}

//! The first line of a secret file only the service may read; empty with \p problem otherwise
QString readSecret( const QString& path, QString& problem )
{
   QFileInfo info( path );
   if ( info.isSymLink() )
      info = QFileInfo( info.symLinkTarget() );
   QFile file( path );
   if ( !info.isFile() || !file.open( QIODevice::ReadOnly ) )
   {
      problem = QString( "%1 cannot be read" ).arg( path );
      return QString();
   }
   if ( info.permissions() & ( QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::WriteGroup ) )
   {
      problem = QString( "%1 is open to other users; restrict it (chmod 600 or 640)" ).arg( path );
      return QString();
   }
   QString value = QString::fromUtf8( file.readLine() );
   while ( value.endsWith( '\n' ) || value.endsWith( '\r' ) )
      value.chop( 1 );
   if ( value.isEmpty() )
      problem = QString( "%1 is empty" ).arg( path );
   return value;
}

//! The converter contract of the LIMS Optima plugin
int handoff( const QString& configPath )
{
   QFile input;
   input.open( stdin, QIODevice::ReadOnly );
   const QJsonObject request = QJsonDocument::fromJson( input.read( 64 * 1024 ) ).object();
   QFile             config( configPath );
   if ( !config.open( QIODevice::ReadOnly ) )
      return invalid( "--config names no readable connector instance file" );
   const QJsonObject root = QJsonDocument::fromJson( config.readAll() ).object();
   if ( root.value( "instance" ).toString() != request.value( "instance_id" ).toVariant().toString() )
      return invalid( "the request is for another instance than the connector file" );

   const int   instrumentId = request.value( "instrument_id" ).toInt();
   QJsonObject inst;
   for ( const QJsonValue& v : root.value( "instruments" ).toArray() )
   {
      if ( v.toObject().value( "instrument_id" ).toInt() == instrumentId )
         inst = v.toObject();
   }
   const QJsonObject db    = inst.value( "optima_db" ).toObject();
   const int         expId = request.value( "native_experiment_id" ).toInt();
   const QString     stage = request.value( "staging_dir" ).toString();

   US_OptimaExport::Options options;
   options.host      = db.value( "host" ).toString();
   options.port      = db.value( "port" ).toInt( 5432 );
   options.dbname    = db.value( "database" ).toString( "AUC_DATA_DB" );
   options.user      = db.value( "user" ).toString();
   options.chromoab  = US_OptimaExport::chromaticFor( request, inst );
   options.runId     = request.value( "native_run_id" ).toInt();
   options.outputDir = stage;
   if ( inst.isEmpty() || options.host.isEmpty() || options.user.isEmpty() )
      return invalid( QString( "the connector file gives no optima_db host and user for instrument %1" ).arg( instrumentId ) );
   if ( options.runId < 1 || expId < 1 || stage.isEmpty() || !QDir( stage ).exists() )
      return invalid( "the request names no run or no existing staging directory" );
   QString problem;
   options.password = readSecret( inst.value( "postgres_secret_file" ).toString(), problem );
   if ( !problem.isEmpty() )
      return invalid( "postgres_secret_file: " + problem );

   US_XpnData                    xpn;
   const US_OptimaExport::Result r = US_OptimaExport::run( xpn, options );
   xpn.close();
   if ( r.readFailed )
      return print( resultJson( r ), 75 );
   if ( !r.found || r.experimentId != expId )
      return invalid( QString( "native run %1 is not a run of experiment %2" ).arg( options.runId ).arg( expId ) );
   return print( resultJson( r ), 0 );
}
} // namespace

int main( int argc, char* argv[] )
{
   QCoreApplication application( argc, argv );
   QCoreApplication::setApplicationName( "us_optima_export" );
   QCoreApplication::setApplicationVersion( US_Version );

   QCommandLineParser parser;
   parser.setApplicationDescription( "Convert one Optima run to .auc and time-state files." );
   const QCommandLineOption version_option( "version", "Print the converter version as JSON" );
   const QCommandLineOption host_option( "host", "Optima database host", "host" );
   const QCommandLineOption port_option( "port", "Optima database port", "port", "5432" );
   const QCommandLineOption db_option( "database", "Optima database name", "name", "AUC_DATA_DB" );
   const QCommandLineOption user_option( "user", "Optima database user", "login" );
   const QCommandLineOption run_option( "run-id", "Native ExperimentRun.RunId", "id" );
   const QCommandLineOption out_option( "output-dir", "Directory the files are written to", "dir" );
   const QCommandLineOption chromo_option( "chromoab", "The instrument's chromatic aberration table", "table" );
   const QCommandLineOption radii_option( "correct-radii", "The run's correctRadii before export", "YES|NO", "YES" );
   const QCommandLineOption handoff_option( "handoff", "Read the converter request on stdin" );
   const QCommandLineOption config_option( "config", "The connector's instance file for --handoff", "file" );
   parser.addOptions( { version_option, host_option, port_option, db_option, user_option, run_option, out_option,
                        chromo_option, radii_option, handoff_option, config_option } );
   if ( !parser.parse( application.arguments() ) )
      return invalid( parser.errorText() );

   if ( parser.isSet( version_option ) )
   {
      QJsonObject o;
      o.insert( "converter_version", converterVersion() );
      return print( o, 0 );
   }

   if ( parser.isSet( handoff_option ) )
      return handoff( parser.value( config_option ) );

   US_OptimaExport::Options options;
   bool                     port_ok = false;
   bool                     run_ok  = false;
   options.host         = parser.value( host_option );
   options.port         = parser.value( port_option ).toInt( &port_ok );
   options.dbname       = parser.value( db_option );
   options.user         = parser.value( user_option );
   options.password     = qEnvironmentVariable( "US_OPTIMA_PASSWORD" );
   options.runId        = parser.value( run_option ).toInt( &run_ok );
   options.outputDir    = parser.value( out_option );
   options.chromoab     = parser.value( chromo_option );
   options.correctRadii = parser.value( radii_option );
   if ( options.host.isEmpty() || options.user.isEmpty() || options.outputDir.isEmpty() || !port_ok || !run_ok ||
        options.runId < 1 )
      return invalid( "--host, --user, --run-id and --output-dir are required" );

   US_XpnData                    xpn;
   const US_OptimaExport::Result r = US_OptimaExport::run( xpn, options );
   xpn.close();

   const QJsonObject o = resultJson( r );
   if ( !r.connected )
      return print( o, 4 );
   if ( r.noData )
      return print( o, 3 );
   return print( o, r.errors.isEmpty() ? 0 : 6 );
}
