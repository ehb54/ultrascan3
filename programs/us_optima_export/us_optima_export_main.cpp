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
//! {instance_id, instrument_id, native_experiment_id, native_run_id, chromatic_aberration,
//! optima_password, staging_dir} on stdin, the result on stdout. INSTANCE.json is the
//! connector's instance file (/etc/us-optima-connector/<instance>.json): the instrument's
//! optima_db gives the address, database and login. optima_password is the instrument
//! record's (instrument.optimaDBpassw, as the desktop reads it); it is never printed. The
//! converter ignores the request's chromatic_aberration field. After reading ExperimentStart
//! it uses the connector service account to look up the dated LIMS calibration, or the
//! undated profile of an instrument that has no dated one.
//! Exit 0 is a result, 75 a read failure to retry, 5 a request or configuration
//! the tool refuses.
#include "us_db2.h"
#include "us_defines.h"
#include "us_optima_export.h"
#include "us_program_input.h"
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
   if ( !r.calibrationNotice.isEmpty() )
   {
      o.insert( "calibration_notice", r.calibrationNotice );
   }
   if ( !r.calibrationEffectiveUTC.isEmpty() )
   {
      o.insert( "calibration_effective_utc", r.calibrationEffectiveUTC );
   }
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

// The connector instance file names a two-line login and service-person
// credential file. Do not expose either value in the converter response.
IUS_DB2* openCalibrationDB( const QJsonObject& root, US_DB2& db )
{
   const auto    lims     = root.value( "lims" ).toObject();
   const QString host     = lims.value( "host" ).toString();
   const int     port     = lims.value( "port" ).toInt( 3306 );
   const QString database = lims.value( "database" ).toString( root.value( "instance" ).toString() );
   const QString user     = lims.value( "user" ).toString();
   const QString guid     = root.value( "service_guid" ).toString();
   QFile         file( lims.value( "secret_file" ).toString() );
   if ( host.isEmpty() || database.isEmpty() || user.isEmpty() || guid.isEmpty() || port < 1 || port > 65535 ||
        !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
   {
      return nullptr;
   }
   QTextStream   stream( &file );
   const QString login   = stream.readLine();
   const QString service = stream.readLine();
   QString       error;
   if ( login.isEmpty() || service.isEmpty() ||
        !db.connectAuthenticated( host + ":" + QString::number( port ), database, user, login, guid, service, error ) )
   {
      return nullptr;
   }
   return &db;
}

//! The converter contract of the LIMS Optima plugin
int handoff( const QString& configPath )
{
   QByteArray input;
   switch ( us_read_program_input( stdin, 64 * 1024, input ) )
   {
      case US_ProgramInputStatus::TooLong:
         return invalid( "The request is too long" );
      case US_ProgramInputStatus::Unreadable:
         return invalid( "The request cannot be read" );
      case US_ProgramInputStatus::Complete:
         break;
   }
   const QJsonObject request = QJsonDocument::fromJson( input ).object();
   QFile             config( configPath );
   if ( !config.open( QIODevice::ReadOnly ) )
      return invalid( "--config names no readable connector instance file" );
   const QJsonObject root = QJsonDocument::fromJson( config.readAll() ).object();
   QString mismatch;
   if ( !US_OptimaExport::sameInstance( root, request.value( "instance_id" ).toVariant().toString(), mismatch ) )
      return invalid( mismatch );

   const int   instrumentId = request.value( "instrument_id" ).toInt();
   QJsonObject inst;
   for ( const QJsonValue& v : root.value( "instruments" ).toArray() )
   {
      if ( v.toObject().value( "instrument_id" ).toInt() == instrumentId )
         inst = v.toObject();
   }
   const int     expId = request.value( "native_experiment_id" ).toInt();
   const QString stage = request.value( "staging_dir" ).toString();

   US_OptimaExport::Options options;
   QString                  problem;
   if ( !US_OptimaExport::handoffOptions( request, inst, options, problem ) )
      return invalid( problem );
   if ( options.runId < 1 || expId < 1 || stage.isEmpty() || !QDir( stage ).exists() )
      return invalid( "the request names no run or no existing staging directory" );

   US_DB2 lims;
   options.openLims = [&]() { return openCalibrationDB( root, lims ); };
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
