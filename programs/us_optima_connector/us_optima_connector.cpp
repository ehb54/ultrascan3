//! \file us_optima_connector.cpp
//! The supervised headless Optima connector for one LIMS instance.
//!   us_optima_connector --config FILE [--check-config] [--once]
#include "oc_config.h"
#include "oc_service.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QTextStream>
#include <QTimer>

#include <csignal>

namespace
{
   volatile std::sig_atomic_t stopRequested = 0;

   void onSignal( int )
   {
      stopRequested = 1;
   }
}

int main( int argc, char* argv[] )
{
   QCoreApplication app( argc, argv );
   QCoreApplication::setApplicationName( "us_optima_connector" );

   QCommandLineParser parser;
   parser.setApplicationDescription( "Optima connector for one LIMS instance" );
   parser.addHelpOption();
   const QCommandLineOption configOption( "config", "Configuration file", "file" );
   const QCommandLineOption checkOption( "check-config", "Check the configuration and secret files, then exit" );
   const QCommandLineOption onceOption( "once", "Run one pass and exit" );
   parser.addOptions( { configOption, checkOption, onceOption } );
   parser.process( app );

   QTextStream err( stderr );
   if ( !parser.isSet( configOption ) )
   {
      err << "--config is required\n";
      return 2;
   }

   US_OptimaConnector::Config config;
   QStringList                problems;
   if ( !US_OptimaConnector::ConfigLoader::load( parser.value( configOption ), config, problems ) )
   {
      err << "us_optima_connector: the configuration is refused:\n";
      for ( const QString& p : problems )
         err << "  " << p << "\n";
      return 78; // EX_CONFIG: systemd does not restart into the same refusal
   }
   if ( parser.isSet( checkOption ) )
   {
      err << "us_optima_connector: the configuration is complete\n";
      return 0;
   }

   std::signal( SIGTERM, onSignal );
   std::signal( SIGINT, onSignal );

   US_OptimaConnector::Service service( config );
   QString                     error;
   if ( !service.start( error ) )
   {
      err << "us_optima_connector: " << error << "\n";
      return 1;
   }
   if ( parser.isSet( onceOption ) )
   {
      service.tick( false );
      service.shutdown();
      return 0;
   }

   // Each pass runs to its end; a stop signal is acted on between passes
   QTimer timer;
   timer.setInterval( config.timing.tickMs );
   QObject::connect( &timer, &QTimer::timeout, [&]() {
      if ( stopRequested )
      {
         timer.stop();
         service.shutdown();
         app.quit();
         return;
      }
      service.tick( false );
   } );
   timer.start();
   return app.exec();
}
