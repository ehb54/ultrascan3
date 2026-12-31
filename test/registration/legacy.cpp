//! \file legacy.cpp
// Can also be linked against the pre-change utility library.
#include "us_defines.h"
#include "us_license_t.h"
#include "us_settings.h"
#include <QtCore>
int main( int argc, char** argv )
{
   if ( argc != 2 || qEnvironmentVariableIsEmpty( "US3_SETTINGS_ROOT" ) )
   {
      return 2;
   }
   QCoreApplication app( argc, argv );
   QFile            response( QString::fromLocal8Bit( argv[1] ) + "/legacy" );
   if ( !response.open( QIODevice::ReadOnly ) )
   {
      return 2;
   }
   auto parts = QString::fromLatin1( response.readAll().trimmed() ).split( '-' );
   if ( parts.size() != 3 || parts.first() != "0" )
   {
      return 2;
   }
   QStringList settings = { "Example", "Synthetic", "Lab", "Example", "Test",  "TX", "12345", "12345", "lab+reg@example.invalid",
                            PLATFORM,  OS,          "4.3", parts[1],  parts[2] };
   if ( US_Settings::license().isEmpty() )
   {
      US_Settings::set_license( settings );
   }
   QString msg;
   return US_Settings::license() == settings && US_License_t::isValid( msg ) == US_License_t::OK ? 0 : 1;
}
