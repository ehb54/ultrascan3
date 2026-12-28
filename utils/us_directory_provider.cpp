//! \file us_directory_provider.cpp
#include "us_directory_provider.h"

#include <QDateTime>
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

} // namespace

QString US_DirectoryProvider::noPersonPassword()
{
   return QStringLiteral( "-" );
}

US_DirectoryProvider::Held::~Held()
{
   wipe();
}

QString US_DirectoryProvider::Held::load( const QString& who )
{
   if ( !owner.isEmpty() && QDateTime::currentSecsSinceEpoch() >= expires )
   {
      wipe();
   }
   return who == owner ? value : QString();
}

void US_DirectoryProvider::Held::save( const QString& who, const QString& password, int seconds )
{
   clear( owner );
   owner   = who;
   value   = password;
   expires = QDateTime::currentSecsSinceEpoch() + seconds;
}

void US_DirectoryProvider::Held::clear( const QString& who, QString* expected )
{
   if ( who != owner || ( expected != nullptr && *expected != value ) )
   {
      return;
   }
   if ( expected != nullptr )
   {
      // A copy shares the characters; overwriting works only on the last one.
      expected->clear();
   }
   wipe();
}

void US_DirectoryProvider::Held::wipe()
{
   value.fill( QChar( 0 ) );
   value.clear();
   owner.clear();
   expires = 0;
}

US_DirectoryProvider::US_DirectoryProvider( int lifetime ) : lifetime( lifetime )
{
}

bool US_DirectoryProvider::login( const QStringList& profile, const QString& password, QString& error, bool& rejected )
{
   US_DB2     db;
   const bool ok = db.connect( profile.value( 3 ), profile.value( 2 ), profile.value( 1 ), password, error );
   rejected      = !ok && db.loginRejected();
   return ok;
}

bool US_DirectoryProvider::signIn( IUS_Prompt& prompt )
{
   return signInTo( US_Settings::defaultDB(), prompt );
}

bool US_DirectoryProvider::signInTo( const QStringList& profile, IUS_Prompt& prompt )
{
   {
      QMutexLocker lock( &mutex );
      problem.clear();
      declined = false;
      if ( profile.size() < 4 )
      {
         return false;
      }
      if ( !held.load( ownerOf( profile ) ).isEmpty() )
      {
         signedOwner = ownerOf( profile );
         return true;
      }
   }
   auto* ask = dynamic_cast<US_PasswordPrompt*>( &prompt );
   if ( ask == nullptr )
   {
      QMutexLocker lock( &mutex );
      problem = QObject::tr( "Signing in with a server account needs a password prompt." );
      return false;
   }

   // Few tries: a directory locks an account after repeated wrong passwords.
   QString error;
   bool    cancelled = false;
   for ( int attempt = 0; attempt < 3; attempt++ )
   {
      QString value;
      if ( !ask->password( profile.value( 0 ), profile.value( 1 ), error, value ) )
      {
         error     = QObject::tr( "Sign-in was cancelled." );
         cancelled = true;
         break;
      }
      // An empty password would make the login prompt on the terminal.
      if ( value.isEmpty() )
      {
         error = QObject::tr( "No password was entered." );
         continue;
      }

      bool rejected = false;
      if ( login( profile, value, error, rejected ) )
      {
         QMutexLocker lock( &mutex );
         held.save( ownerOf( profile ), value, lifetime );
         value.clear();
         signedOwner = ownerOf( profile );
         problem.clear();
         return true;
      }
      value.fill( QChar( 0 ) );
      if ( !rejected )
      {
         break;
      }
   }
   QMutexLocker lock( &mutex );
   problem  = error;
   declined = cancelled;
   return false;
}

QString US_DirectoryProvider::signInProblem()
{
   QMutexLocker lock( &mutex );
   return declined ? QString() : problem;
}

bool US_DirectoryProvider::holdsPassword()
{
   QMutexLocker lock( &mutex );
   return !held.value.isEmpty();
}

bool US_DirectoryProvider::signOut()
{
   QMutexLocker  lock( &mutex );
   const QString owner = signedOwner.isEmpty() ? ownerOf( US_Settings::defaultDB() ) : signedOwner;
   held.clear( owner );
   signedOwner.clear();
   return true;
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
   if ( !db->connectProfile( profile, password, noPersonPassword(), error ) && db->loginRejected() )
   {
      // Not to be tried again: the password has changed or the account is shut.
      QMutexLocker lock( &mutex );
      held.clear( ownerOf( profile ), &password );
      problem = error;
   }
   return std::unique_ptr<IUS_DB2>( db.release() );
}

QString US_DirectoryProvider::signingLabel() const
{
   return QStringLiteral( "Your Server Account Password" );
}

US_SigningResult US_DirectoryProvider::reconfirm( const QString& reason, const QString& secret, IUS_Prompt& prompt )
{
   // The signer's session comes first; asked again if it has expired.
   if ( !signIn( prompt ) )
   {
      QMutexLocker lock( &mutex );
      return US_SigningResult::unavailable( problem );
   }
   return US_PasswordProvider::reconfirm( reason, secret, prompt );
}

bool US_DirectoryProvider::profileCredentials( const QStringList& profile, QString& database, QString& person, QString& error )
{
   person = noPersonPassword();
   return read( Secret::Database, profile, database, error );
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
   QMutexLocker lock( &mutex );
   value = held.load( ownerOf( profile ) );
   if ( !value.isEmpty() )
   {
      signedOwner = ownerOf( profile );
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

bool US_DirectoryProvider::logsInAsPerson() const
{
   return true;
}

void US_DirectoryProvider::forgetSessionSecret( const QStringList& profile )
{
   QMutexLocker lock( &mutex );
   held.clear( ownerOf( profile ) );
}

bool US_DirectoryProvider::sessionLogin( const QStringList&, QString& user, QString& password, QString& error )
{
   {
      QMutexLocker lock( &mutex );
      user     = desktop_user;
      password = desktop_password;
   }
   if ( ( !user.isEmpty() && !password.isEmpty() ) || US_Settings::desktopAccount( user, password ) )
   {
      return true;
   }
   error = QObject::tr( "This computer has no desktop account for signing in with a server account. "
                        "Ask your administrator to set it up." );
   return false;
}

void US_DirectoryProvider::setDesktopAccount( const QString& user, const QString& password )
{
   QMutexLocker lock( &mutex );
   desktop_user     = user;
   desktop_password = password;
}
