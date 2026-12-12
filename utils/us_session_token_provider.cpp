//! \file us_session_token_provider.cpp
#include "us_session_token_provider.h"

#include <QCoreApplication>
#include <QMutexLocker>
#include <QObject>
#include <QRandomGenerator>
#include <QRegularExpression>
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

std::unique_ptr<IUS_DB2> US_SessionTokenProvider::held_connection( const QStringList& profile )
{
   const QString held = cache.load( ownerOf( profile ) );
   QString       database_password;
   QString       error;
   if ( held.isEmpty() || !credentials->read( Secret::Database, profile, database_password, error ) )
   {
      return nullptr;
   }
   std::unique_ptr<US_DB2> db( new US_DB2 );
   if ( !db->connectProfile( profile, database_password, held, error ) )
   {
      return nullptr;
   }
   return std::unique_ptr<IUS_DB2>( db.release() );
}

std::unique_ptr<IUS_DB2> US_SessionTokenProvider::connect( const QStringList& profile )
{
   QMutexLocker locked( &mutex );
   if ( profile.size() < 10 )
   {
      return credentials->connect( profile );
   }
   owner             = ownerOf( profile );
   connected_profile = profile;
   start_renewing();

   // The shared session first, which needs no person password.
   if ( auto db = held_connection( profile ) )
   {
      db->statusQuery( QStringList( "renew_session" ) );
      return db;
   }

   // Otherwise a new session, which takes the person's password. A held token is
   // replaced only by a new one, so a server that cannot be reached does not
   // cost the other programs their session.
   std::unique_ptr<IUS_DB2> login = credentials->connect( profile );
   if ( login->lastErrno() != IUS_DB2::OK )
   {
      return login;
   }
   const QString token = newToken();
   if ( login->statusQuery( QStringList{ "create_session", token, QString::number( idle ) } ) != IUS_DB2::OK )
   {
      // A server that predates session tokens has no create_session: sign in with the password alone.
      static const QRegularExpression missing( "create_session\\s+does not exist" );
      if ( missing.match( login->lastError() ).hasMatch() )
      {
         return credentials->connect( profile );
      }
      return login; // its error says why there is no session
   }
   cache.save( owner, token, 12 * 3600 ); // the longest the server keeps one
   login.reset();

   if ( auto db = held_connection( profile ) )
   {
      return db;
   }
   return credentials->connect( profile );
}

void US_SessionTokenProvider::start_renewing()
{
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
   if ( connected_profile.isEmpty() )
   {
      return;
   }
   if ( auto db = held_connection( connected_profile ) )
   {
      db->statusQuery( QStringList( "renew_session" ) );
   }
}

void US_SessionTokenProvider::signOut()
{
   QMutexLocker      locked( &mutex );
   const QStringList profile = connected_profile.isEmpty() ? US_Settings::defaultDB() : connected_profile;
   if ( profile.size() < 10 )
   {
      return;
   }
   if ( auto db = held_connection( profile ) )
   {
      db->statusQuery( QStringList( "end_session" ) );
   }
   cache.clear( ownerOf( profile ) );
}

US_SigningResult US_SessionTokenProvider::reconfirm( const QString& reason, const QString& secret, IUS_Prompt& prompt )
{
   if ( secret.isEmpty() )
   {
      return US_SigningResult::refused( QObject::tr( "No password was entered." ) );
   }
   auto db = US_Session::instance().openDatabase();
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
