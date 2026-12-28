//! \file us_token_save.cpp
//! \brief Headless save as a person, using a session token read from standard input.
//! Usage: us_token_save --config <path>; see US_TokenSaveHelper for the formats.

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFile>
#include <QTextStream>

#include "us_token_save_helper.h"

int main( int argc, char* argv[] )
{
   QCoreApplication   app( argc, argv );
   QTextStream        err( stderr );

   QCommandLineParser parser;
   parser.setApplicationDescription( "Save as a person with a session token read from standard input." );
   parser.addHelpOption();
   parser.addOption( { "config", "Per-instance configuration file.", "path" } );
   parser.process( app );

   US_TokenSaveHelper::Config config;
   QString                    error;
   if ( !US_TokenSaveHelper::loadConfig( parser.value( "config" ), config, error ) )
   {
      err << error << Qt::endl;
      return US_TokenSaveHelper::Usage;
   }

   QFile in;
   in.open( stdin, QIODevice::ReadOnly );
   US_TokenSaveHelper::Request request;
   if ( !US_TokenSaveHelper::parseRequest( in.read( 262144 ), request, error ) )
   {
      err << error << Qt::endl;
      return US_TokenSaveHelper::BadInput;
   }

   // One JSON line on standard output carries the save's outcome, solution and revision
   QString    resultJson;
   const auto save = [&request, &resultJson]( IUS_DB2& db, QString& why )
   { return US_TokenSaveHelper::saveSolution( db, request, resultJson, why ); };

   const auto outcome = US_TokenSaveHelper::run( config, request, US_TokenSaveHelper::usDb2Connector(), save );
   if ( outcome.exitCode != US_TokenSaveHelper::Ok )
   {
      err << outcome.message << Qt::endl;
   }
   if ( !resultJson.isEmpty() )
   {
      QTextStream( stdout ) << resultJson << Qt::endl;
   }
   return outcome.exitCode;
}
