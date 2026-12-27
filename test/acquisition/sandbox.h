// The desktop sandbox the harness programs run in: platform, settings root, work folders, master password,
// the LIMS database entry and the instrument client certificate, from US3_BL_* settings.
#pragma once

#include <QtWidgets>

#include "us_crypto.h"
#include "us_defines.h"
#include "us_session.h"
#include "us_settings.h"

namespace Sandbox
{
inline QString env( const char* name, const QString& fallback = QString() )
{
   const QString v = qEnvironmentVariable( name );
   return v.isEmpty() ? fallback : v;
}

// Before QApplication
inline QString prepare( const QString& defaultOut )
{
   if ( qEnvironmentVariableIsEmpty( "QT_QPA_PLATFORM" ) )
      qputenv( "QT_QPA_PLATFORM", "offscreen" );
   qputenv( "QT_OPENGL", "software" );
   qputenv( "LIBGL_ALWAYS_SOFTWARE", "1" );

   const QString outDir  = env( "US3_BL_OUT", QDir::currentPath() + defaultOut );
   const QString sandbox = outDir + "/sandbox";
   QDir().mkpath( sandbox + "/settings" );
   qputenv( "US3_SETTINGS_ROOT", QFile::encodeName( sandbox + "/settings" ) );
   QSettings::setPath( QSettings::IniFormat, QSettings::UserScope, sandbox + "/settings" );
   QSettings::setPath( QSettings::IniFormat, QSettings::SystemScope, sandbox + "/settings" );

   return sandbox;
}

// After QApplication
inline void configure( const QString& sandbox, const char* appName )
{
   QCoreApplication::setApplicationName( appName );
   QCoreApplication::setOrganizationName( US3 );

   const QString work = sandbox + "/work";
   for ( const char* d : { "", "/imports", "/tmp", "/etc/optima", "/data", "/archive", "/results", "/reports" } )
      QDir().mkpath( work + d );
   US_Settings::set_workBaseDir( work );
   US_Settings::set_importDir( work + "/imports" );
   US_Settings::set_tmpDir( work + "/tmp" );
   US_Settings::set_default_data_location( 1 );  // GMP mode requires Database

   // Master password, as Edit > Preferences stores it
   const QString master = env( "US3_BL_MASTER_PW", "baseline-master" );
   US_Settings::set_UltraScanPW( QCryptographicHash::hash( master.toLatin1(), QCryptographicHash::Sha1 ) );
   if ( !US_Session::instance().storeMasterPassword( master ) )
   {
      qFatal( "the master password could not be stored" );
   }

   // Default LIMS database entry, as Database Preferences stores it
   const QStringList dbpw  = US_Crypto::encrypt( env( "US3_BL_LIMS_DBPASS" ), master );
   const QStringList invpw = US_Crypto::encrypt( env( "US3_BL_USER_PASS" ), master );
   const QStringList entry = QStringList()
      << "T01 baseline LIMS" << env( "US3_BL_LIMS_DBUSER", "us3php" ) << env( "US3_BL_LIMS_DB", "uslims3_val" )
      << env( "US3_BL_LIMS_HOST" ) << dbpw.value( 0 ) << dbpw.value( 1 )
      << env( "US3_BL_USER_EMAIL" ) << invpw.value( 0 ) << invpw.value( 1 ) << env( "US3_BL_USER_GUID" );
   US_Settings::set_databases( QList<QStringList>() << entry );
   US_Settings::set_defaultDB( entry );

   // Instrument client certificate, named after the instrument
   const QString certDir = env( "US3_BL_CERT_DIR" );
   const QString certName = env( "US3_BL_CERT_NAME", "optima1" );
   for ( const char* ext : { ".pem", ".key" } )
   {
      QFile::remove( work + "/etc/optima/" + certName + ext );
      QFile::copy( certDir + "/" + certName + ext, work + "/etc/optima/" + certName + ext );
   }
}
}
