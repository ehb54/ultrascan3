//! \file us_keychain_provider.cpp
#include "us_keychain_provider.h"

#include <QObject>
#include <QProcess>

#include "us_settings.h"

US_KeychainProvider::US_KeychainProvider( const QStringList& command, int timeout ) :
    command_given( command ),
    use_configuration( false ),
    timeout( timeout )
{
}

QStringList US_KeychainProvider::secretCommand() const
{
   if ( !use_configuration )
   {
      return command_given;
   }
   const QString program = qEnvironmentVariable( "US_SECRET_COMMAND" );
   return program.isEmpty() ? US_Settings::securitySecretCommand() : QStringList( program );
}

bool US_KeychainProvider::read( Secret which, const QStringList& profile, QString& value, QString& error )
{
   const QStringList command = secretCommand();
   if ( command.isEmpty() || command.first().isEmpty() )
   {
      error = QObject::tr( "No secret command is configured." );
      return false;
   }
   if ( profile.size() < 10 )
   {
      error = QObject::tr( "No database profile is configured." );
      return false;
   }
   const bool    database = which == Secret::Database;
   const QString name     = database ? QStringLiteral( "database" ) : QStringLiteral( "person" );
   const QString server   = profile.at( 3 ) + "/" + profile.at( 2 );
   const QString account  = profile.at( database ? 1 : 6 );

   QProcess      process;
   process.start( command.first(), command.mid( 1 ) << name << server << account, QIODevice::ReadOnly );
   if ( !process.waitForStarted( timeout ) || !process.waitForFinished( timeout ) )
   {
      process.kill();
      process.waitForFinished( 1000 );
      error = QObject::tr( "The secret command did not run to completion: %1" ).arg( command.first() );
      return false;
   }
   // Its output is not repeated in the reason, as it may hold the secret.
   if ( process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 )
   {
      error = QObject::tr( "The secret command has no %1 password (exit %2)." ).arg( name ).arg( process.exitCode() );
      return false;
   }

   value = QString::fromUtf8( process.readAllStandardOutput() );
   if ( value.endsWith( '\n' ) )
   {
      value.chop( 1 );
   }
   if ( value.endsWith( '\r' ) )
   {
      value.chop( 1 );
   }
   if ( value.isEmpty() && which == Secret::Database )
   {
      error = QObject::tr( "The secret command printed no database password." );
      return false;
   }
   return true;
}
