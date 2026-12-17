//! \file us_directory_provider.cpp
#include "us_directory_provider.h"

#include <QObject>
#include <QUuid>

#include "us_db2.h"
#include "us_settings.h"

namespace
{
// Server, database and login name
QString ownerOf( const QStringList& profile )
{
   return QStringList{ profile.value( 3 ), profile.value( 2 ), profile.value( 1 ) }.join( "\n" );
}

// The server saying no to the login, as opposed to not being reachable
bool rejected( const QString& error )
{
   return error.contains( QStringLiteral( "Access denied" ) );
}
} // namespace

QString US_DirectoryProvider::noPersonPassword()
{
   return QStringLiteral( "-" );
}

US_DirectoryProvider::US_DirectoryProvider( const QString& segment, int lifetime ) :
    held( segment.isEmpty() ? US_SharedSecret::userSegment( QStringLiteral( "Network" ) ) : segment ),
    lifetime( lifetime )
{
   // Attach now, so the segment lasts as long as this program.
   held.load( QString() );
}

bool US_DirectoryProvider::signIn( IUS_Prompt& prompt )
{
   return signInTo( US_Settings::defaultDB(), prompt );
}

bool US_DirectoryProvider::signInTo( const QStringList& profile, IUS_Prompt& prompt )
{
   problem.clear();
   if ( profile.size() < 4 || !held.load( ownerOf( profile ) ).isEmpty() )
   {
      return true; // connect() reports a profile that is not configured
   }
   auto* ask = dynamic_cast<US_PasswordPrompt*>( &prompt );
   if ( ask == nullptr )
   {
      problem = QObject::tr( "Signing in with a network account needs a password prompt." );
      return false;
   }

   // Few tries: a directory locks an account after repeated wrong passwords.
   for ( int attempt = 0; attempt < 3; attempt++ )
   {
      QString value;
      if ( !ask->password( profile.value( 0 ), profile.value( 1 ), problem, value ) )
      {
         problem = QObject::tr( "Sign-in was cancelled." );
         return false;
      }
      // An empty password would make the login prompt on the terminal.
      if ( value.isEmpty() )
      {
         problem = QObject::tr( "No password was entered." );
         continue;
      }

      US_DB2  db;
      QString error;
      if ( db.connect( profile.value( 3 ), profile.value( 2 ), profile.value( 1 ), value, error ) )
      {
         if ( !held.save( ownerOf( profile ), value, lifetime ) )
         {
            problem = QObject::tr( "The password could not be held for UltraScan to use." );
            return false;
         }
         problem.clear();
         return true;
      }
      problem = error;
      if ( !rejected( error ) )
      {
         break;
      }
   }
   return false;
}

void US_DirectoryProvider::signOut()
{
   held.clear( ownerOf( US_Settings::defaultDB() ) );
}

std::unique_ptr<IUS_DB2> US_DirectoryProvider::connect( const QStringList& profile )
{
   if ( profile.size() < 10 )
   {
      return noConnection( QStringLiteral( "US_DB2 error: DB not configured" ) );
   }
   QString password;
   QString error;
   if ( !read( Secret::Database, profile, password, error ) )
   {
      return noConnection( error );
   }

   std::unique_ptr<US_DB2> db( new US_DB2 );
   if ( !db->connectProfile( profile, password, noPersonPassword(), error ) && rejected( error ) )
   {
      // Not to be tried again: the password has changed or the account is shut.
      held.clear( ownerOf( profile ) );
      problem = error;
   }
   return std::unique_ptr<IUS_DB2>( db.release() );
}

QString US_DirectoryProvider::signingLabel() const
{
   return QStringLiteral( "Your Network Password" );
}

US_SigningResult US_DirectoryProvider::reconfirm( const QString& reason, const QString& secret, IUS_Prompt& prompt )
{
   // The signer's session comes first; asked again if it has expired.
   if ( !signIn( prompt ) )
   {
      return US_SigningResult::unavailable( problem );
   }
   return US_PasswordProvider::reconfirm( reason, secret, prompt );
}

bool US_DirectoryProvider::read( Secret which, const QStringList& profile, QString& value, QString& error )
{
   if ( which == Secret::Person )
   {
      // The server ignores this account's UltraScan password, but a procedure
      // such as update_person still takes one, and an older server writes it
      // as the person's password. A different value every time leaves nobody
      // knowing what that password is.
      value = QUuid::createUuid().toString( QUuid::WithoutBraces );
      return true;
   }
   value = held.load( ownerOf( profile ) );
   if ( !value.isEmpty() )
   {
      return true;
   }
   error = problem.isEmpty() ? QObject::tr( "You are not signed in." ) : problem;
   return false;
}

bool US_DirectoryProvider::write( QStringList& profile, const QString&, const QString&, QString& )
{
   // Nothing secret goes into the profile.
   for ( int at : { 4, 5, 7, 8 } )
   {
      if ( at < profile.size() )
      {
         profile[at].clear();
      }
   }
   return true;
}
