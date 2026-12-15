//! \file us_reporter_historical_main.cpp
//! \brief Entry point for us_reporter_historical.

#include <QApplication>
#include <QFile>

#include <unistd.h>
#include <cstring>
#include <QJsonDocument>
#include <QTextStream>

#include "us_credential_source.h"
#include "us_defines.h"
#include "us_license_t.h"
#include "us_notify.h"
#include "us_reporter_historical.h"
#include "us_session.h"

namespace
{
// The result line has its own descriptor; library diagnostics that print to stdout go to stderr
QFile result_out;

int finish( const QJsonObject& result, int exit_code )
{
   QTextStream( &result_out ) << QJsonDocument( result ).toJson( QJsonDocument::Compact ) << Qt::endl;
   result_out.flush();
   return exit_code;
}

QJsonObject failed( const QJsonObject& failure )
{
   return QJsonObject{ { "status", "failed" }, { "failures", QJsonArray{ failure } } };
}
} // namespace

//! \brief Generates the historical report of one completed run with no window and no dialog.
int main( int argc, char* argv[] )
{
   result_out.open( dup( STDOUT_FILENO ), QIODevice::WriteOnly, QFileDevice::AutoCloseHandle );
   dup2( STDERR_FILENO, STDOUT_FILENO );
   US_ReporterHistorical::set_result_fd( (int) result_out.handle() );

   // Reads go through one snapshot connection that does not record logins; a capture's is also read only
   bool capture = false;
   for ( int i = 1; i < argc; ++i )
   {
      capture = capture || strcmp( argv[ i ], "--capture" ) == 0;
   }
   qputenv( "US3_DB_SHARED_SNAPSHOT", capture ? "ro" : "1" );

   if ( !qEnvironmentVariableIsSet( "QT_QPA_PLATFORM" ) )
   {
      qputenv( "QT_QPA_PLATFORM", "offscreen" );
   }
   QApplication application( argc, argv );
   QApplication::setApplicationName( "us_reporter_historical" );
   QApplication::setApplicationVersion( US_Version );
   QApplication::setOrganizationDomain( "ultrascan.aucsolutions.com" );
   QApplication::setOrganizationName( "AUC Solutions, LLC" );

   US_ReporterHistorical::install_crash_report();

   US_ReporterHistoricalOptions options;
   QString                 message;
   const int               parsed = US_ReporterHistorical::parse( QApplication::arguments(), options, message );
   if ( parsed >= 0 )
   {
      if ( parsed == 0 )
      {
         QTextStream( &result_out ) << message << Qt::endl;
      }
      else
      {
         QTextStream( stderr ) << message << Qt::endl;
      }
      return parsed;
   }

   // The license is checked without the registration dialog.
   QString license_error;
   if ( US_License_t::isValid( license_error ) != US_License_t::OK )
   {
      return finish( failed( QJsonObject{ { "kind", "license" }, { "detail", license_error } } ), 3 );
   }

   // The master password comes from US_MASTER_PASSWORD and is never asked for.
   if ( !qEnvironmentVariableIsSet( "US_MASTER_PASSWORD" ) )
   {
      return finish( failed( US_ReporterHistorical::missing_input( "US_MASTER_PASSWORD", "environment variable is not set" ) ), 3 );
   }
   US_Session& session = US_Session::instance();
   session.keepUnlockInProcess();
   session.setPromptSources(
      { QSharedPointer<US_CredentialSource>( new US_EnvironmentCredentialSource( "US_MASTER_PASSWORD" ) ) } );

   QJsonObject result;
   const int   exit_code = US_ReporterHistorical::run( options, result );
   return finish( result, exit_code );
}
