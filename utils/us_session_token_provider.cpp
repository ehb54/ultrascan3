//! \file us_session_token_provider.cpp
#include "us_session_token_provider.h"

#include <QCoreApplication>
#include <QMutexLocker>
#include <QObject>
#include <QRandomGenerator>
#include <QThread>

#include "us_db2.h"
#include "us_session.h"
#include "us_settings.h"

namespace
{
QString newToken()
{
   quint32 words[8];
   QRandomGenerator::system()->fillRange( words );
   return QString::fromLatin1( QByteArray( reinterpret_cast<const char*>( words ), sizeof( words ) ).toHex() );
}

QString ownerOf( const QStringList& profile )
{
   return QStringList{ profile.value( 3 ), profile.value( 2 ), profile.value( 9 ) }.join( "\n" );
}
} // namespace

US_SessionTokenProvider::US_SessionTokenProvider( QSharedPointer<US_PasswordProvider> credentials,
                                                  int                                 idle,
                                                  const QString&                      cache ) :
    credentials( credentials ),
    idle( idle ),
    cache( cache.isEmpty() ? US_SharedSecret::userSegment( QStringLiteral( "Session" ) ) : cache )
{
   // Attach now, so the segment lasts as long as this program.
   this->cache.load( QString() );
}

US_SessionTokenProvider::~US_SessionTokenProvider()
{
   delete renewal.data();
}

QString US_SessionTokenProvider::unavailableReason() const
{
   return credentials->unavailableReason();
}

bool US_SessionTokenProvider::signIn( IUS_Prompt& prompt )
{
   return credentials->signIn( prompt );
}

QString US_SessionTokenProvider::currentToken() const
{
   QMutexLocker locked( &mutex );
   return owner.isEmpty() ? QString() : cache.load( owner );
}

std::unique_ptr<IUS_DB2> US_SessionTokenProvider::held_connection( const QStringList& profile, const QString& held, bool* rejected )
{
   QString       database_password;
   QString       error;
   if ( held.isEmpty() || !credentials->read( Secret::Database, profile, database_password, error ) )
   {
      return nullptr;
   }
   std::unique_ptr<US_DB2> db( new US_DB2 );
   if ( !db->connectProfile( profile, database_password, held, error ) )
   {
      if ( rejected )
      {
         *rejected = db->lastErrno() == IUS_DB2::BADPASS;
      }
      return nullptr;
   }
   return std::unique_ptr<IUS_DB2>( db.release() );
}

std::unique_ptr<IUS_DB2> US_SessionTokenProvider::connect( const QStringList& profile )
{
   QMutexLocker locked( &mutex );
   if ( profile.size() < 10 || profile.value( 9 ).isEmpty() )
   {
      return noConnection( QObject::tr( "A complete database profile is required for session tokens." ) );
   }
   owner = ownerOf( profile );
   connected_profile = profile;
   renewing = false;
   // A failed token login is not permission to retry with the person's password.
   bool available = false;
   const QString held = cache.load( owner, &available );
   if ( !available ) return noConnection( QObject::tr( "The session cache is unavailable." ) );
   if ( !held.isEmpty() )
   {
      bool      rejected = false;
      auto      db       = held_connection( profile, held, &rejected );
      const int status   = db ? db->statusQuery( QStringList( "renew_session" ) ) : IUS_DB2::NOT_CONNECTED;
      if ( rejected || status == IUS_DB2::BADPASS )
      {
         // Keep the refusal shared until explicit logout. An automatic retry
         // from another desktop process must not start a password session.
         return noConnection( QObject::tr( "The server refused this session. Choose File > Sign out, then sign in again." ) );
      }
      if ( status != IUS_DB2::OK )
      {
         return noConnection( QObject::tr( "The session could not be renewed. Check the connection and try again." ) );
      }
      start_renewing();
      return db;
   }

   std::unique_ptr<IUS_DB2> login = credentials->connect( profile );
   if ( login->lastErrno() != IUS_DB2::OK )
   {
      return login;
   }
   const QString token = newToken();
   if ( login->statusQuery( QStringList{ "create_session", token, QString::number( idle ) } ) != IUS_DB2::OK )
   {
      return noConnection( login->lastError() );
   }
   login.reset();
   if ( !cache.save( owner, token, 12 * 3600 ) )
   {
      return noConnection( QObject::tr( "The session token could not be stored." ) );
   }
   auto db = held_connection( profile, token );
   if ( !db )
   {
      cache.clear( owner, token );
      return noConnection( QObject::tr( "The new session could not be opened." ) );
   }
   start_renewing();
   return db;
}

void US_SessionTokenProvider::start_renewing()
{
   renewing = true;
   QCoreApplication* app = QCoreApplication::instance();
   if ( renewal || app == nullptr || QThread::currentThread() != app->thread() )
   {
      return;
   }
   renewal = new QTimer( app );
   QObject::connect( renewal.data(), &QTimer::timeout, renewal.data(), [this]() { renew(); } );
   renewal->start( qMax( 1, idle / 3 ) * 1000 );
}

void US_SessionTokenProvider::renew()
{
   QMutexLocker locked( &mutex );
   if ( !renewing || connected_profile.isEmpty() )
   {
      return;
   }
   const QString token = cache.load( owner );
   auto db = held_connection( connected_profile, token );
   if ( !db || db->statusQuery( QStringList( "renew_session" ) ) != IUS_DB2::OK )
   {
      // Stop background attempts. The next foreground connection must revalidate.
      renewing = false;
   }
}

bool US_SessionTokenProvider::signOut()
{
   QMutexLocker locked( &mutex );
   const QStringList profile = connected_profile.isEmpty() ? US_Settings::defaultDB() : connected_profile;
   renewing = false;
   if ( profile.size() < 10 ) return false;
   const QString scope = ownerOf( profile );
   bool available = false;
   const QString token = cache.load( scope, &available );
   if ( !available ) return false;
   if ( token.isEmpty() ) return true;
   bool       rejected = false;
   auto       db       = held_connection( profile, token, &rejected );
   const int  status   = db ? db->statusQuery( QStringList( "end_session" ) ) : IUS_DB2::NOT_CONNECTED;
   const bool ended    = rejected || status == IUS_DB2::OK || status == IUS_DB2::BADPASS;
   // A concurrent sign-in may have published a replacement during the server call.
   return cache.clear( scope, token ) && ended;
}

US_SigningResult US_SessionTokenProvider::reconfirm( const QString& reason, const QString& secret, IUS_Prompt& prompt )
{
   if ( secret.isEmpty() )
   {
      return US_SigningResult::refused( QObject::tr( "No password was entered." ) );
   }
   const QStringList profile = US_Settings::defaultDB();
   {
      QMutexLocker locked( &mutex );
      if ( !owner.isEmpty() && owner != ownerOf( profile ) )
      {
         return US_SigningResult::unavailable( QObject::tr( "The active database changed. Reopen the signing form." ) );
      }
   }
   auto db = connect( profile );
   if ( db->lastErrno() != IUS_DB2::OK )
   {
      return US_SigningResult::unavailable( db->lastError() );
   }
   const int status = db->statusQuery( QStringList{ "confirm_password", secret } );
   if ( status == IUS_DB2::OK )
   {
      return US_SigningResult::confirmed( QStringLiteral( "password" ) );
   }
   if ( status == IUS_DB2::NOTPERMITTED )
   {
      // A PAM person is confirmed by logging in to the database as themselves.
      return US_PasswordProvider::reconfirm( reason, secret, prompt );
   }
   return US_SigningResult::refused( db->lastError() );
}

bool US_SessionTokenProvider::editable() const
{
   return credentials->editable();
}

bool US_SessionTokenProvider::read( Secret which, const QStringList& profile, QString& value, QString& error )
{
   return credentials->read( which, profile, value, error );
}

bool US_SessionTokenProvider::write( QStringList& profile, const QString& database, const QString& person, QString& error )
{
   return credentials->write( profile, database, person, error );
}
