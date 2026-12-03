//! \file us_reporter_historical_main.cpp
//! \brief Entry point for us_reporter_historical.

#include <QApplication>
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
int finish( const QJsonObject& result, int exit_code )
{
   QTextStream( stdout ) << QJsonDocument( result ).toJson( QJsonDocument::Compact ) << Qt::endl;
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
      QTextStream( parsed == 0 ? stdout : stderr ) << message << Qt::endl;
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
