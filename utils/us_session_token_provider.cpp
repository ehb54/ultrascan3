//! \file us_session_token_provider.cpp
#include "us_session_token_provider.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QMutexLocker>
#include <QObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QThread>
#include <QUuid>

#include "us_db2.h"
#include "us_memory_token_store.h"
#include "us_settings.h"
#include "us_token_file.h"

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

// Only a GUID and a hex token go into a statement built here.
bool isGuid( const QString& value )
{
   return !QUuid::fromString( value ).isNull() && value.size() == 36;
}

// The server's error for an unknown procedure, ER_SP_DOES_NOT_EXIST
enum
{
   UnknownProcedure = 1305
};

QString notCutOverMessage()
{
   return QObject::tr( "Signing in with a server account needs a database server that only runs "
                       "UltraScan's procedures. Ask your administrator to finish its upgrade." );
}

// How long a sign-in to a server without sessions is shared between programs:
// as long as a master password session on a server that has them. The server
// keeps no session, so this program's clock measures it.
constexpr qint64 secondsWithoutSession = 12 * 3600;

QString          expiredMessage()
{
   return QObject::tr( "Your session has expired. Sign in again." );
}

// Whether a saved profile has this server, database, login, email and person.
bool isSaved( const QStringList& profile )
{
   QList<QStringList> records = US_Settings::databases();
   records << US_Settings::defaultDB();
   for ( const QStringList& record : records )
   {
      bool same = record.size() >= 10 && profile.size() >= 10;
      for ( int field : { 1, 2, 3, 6, 9 } )
      {
         same = same && record.value( field ) == profile.value( field );
      }
      if ( same )
      {
         return true;
      }
   }
   return false;
}
} // namespace

US_SessionTokenProvider::US_SessionTokenProvider( QSharedPointer<US_PasswordProvider> credentials,
                                                  QSharedPointer<IUS_TokenStore>      store,
                                                  int                                 idle ) :
    credentials( credentials ),
    shared( store ? store : QSharedPointer<IUS_TokenStore>( new US_TokenFile ) ),
    idle( idle )
{
}

US_SessionTokenProvider::~US_SessionTokenProvider()
{
   delete renewal.data();
}

QSharedPointer<US_PasswordProvider> US_SessionTokenProvider::credentialProvider() const
{
   return credentials;
}

IUS_TokenStore& US_SessionTokenProvider::store()
{
   return private_ ? *private_ : *shared;
}

bool US_SessionTokenProvider::load( const QString& who, IUS_TokenStore::Entry& entry, QString& error )
{
   if ( store().load( who, entry, error ) )
   {
      return true;
   }
   // Not private, or not lockable: this program keeps its session to itself
   // and the person's other programs each ask.
   qWarning() << "Sign-in sessions are not shared between programs:" << error;
   private_.reset( new US_MemoryTokenStore );
   return private_->load( who, entry, error );
}

QString US_SessionTokenProvider::unavailableReason() const
{
   return credentials->unavailableReason();
}

bool US_SessionTokenProvider::signIn( IUS_Prompt& prompt )
{
   return signInTo( US_Settings::defaultDB(), prompt );
}

bool US_SessionTokenProvider::signInTo( const QStringList& profile, IUS_Prompt& prompt )
{
   if ( profile.size() >= 10 && !profile.value( 9 ).isEmpty() )
   {
      QMutexLocker          locked( &mutex );
      IUS_TokenStore::Entry entry;
      QString               error;
      load( ownerOf( profile ), entry, error );
      sign_in_failed = false;
      // Another program's session, with what this one needs to use it.
      // On a server without sessions the entry holds the secret and no token.
      if ( ( !entry.isEmpty() || !entry.secret.isEmpty() ) && credentials->adoptSessionSecret( profile, entry.secret ) )
      {
         // Remembered, so a sign-out elsewhere is noticed even if this program never connects.
         if ( entry.isEmpty() )
         {
            shared_without_session = true;
         }
         else
         {
            last_token = entry.token;
         }
         signed_profile = profile;
         return true;
      }
      // The sign-in this program used has ended: ask, not sign in unseen.
      if ( !entry.isEmpty() || !last_token.isEmpty() || ( shared_without_session && entry.secret.isEmpty() ) )
      {
         shared_without_session = false;
         ended( profile, entry.token );
      }
   }
   const bool   signed_in = credentials->signInTo( profile, prompt );
   QMutexLocker locked( &mutex );
   sign_in_failed = !signed_in;
   if ( signed_in )
   {
      last_token.clear();
      signed_profile = profile;
   }
   return signed_in;
}

bool US_SessionTokenProvider::signInForSetup( const QStringList& profile, IUS_Prompt& prompt )
{
   // Only a server account's test needs the password this program no longer holds.
   if ( !credentials->logsInAsPerson() )
   {
      return signInTo( profile, prompt );
   }
   {
      QMutexLocker          locked( &mutex );
      IUS_TokenStore::Entry entry;
      QString               error;
      setup_session.clear();
      sign_in_failed = false;
      // The session proves a saved profile only; an edited one is tested with the password.
      if ( isSaved( profile ) && !profile.value( 9 ).isEmpty() )
      {
         load( ownerOf( profile ), entry, error );
         if ( !entry.isEmpty() && credentials->adoptSessionSecret( profile, entry.secret ) )
         {
            setup_session = ownerOf( profile );
            return true;
         }
      }
   }
   const bool   signed_in = credentials->signInTo( profile, prompt );
   QMutexLocker locked( &mutex );
   sign_in_failed = !signed_in;
   return signed_in;
}

QString US_SessionTokenProvider::signInProblem()
{
   {
      QMutexLocker locked( &mutex );
      if ( !sign_in_failed )
      {
         return {};
      }
   }
   return credentials->signInProblem();
}

bool US_SessionTokenProvider::testProfile( const QStringList& profile,
                                           const QString&     database,
                                           const QString&     person,
                                           QString&           guid,
                                           QString&           error )
{
   QMutexLocker locked( &mutex );
   if ( setup_session.isEmpty() || setup_session != ownerOf( profile ) || !isSaved( profile ) )
   {
      locked.unlock();
      return credentials->testProfile( profile, database, person, guid, error );
   }
   // Signed in through the session other programs share: the test connects with it.
   guid.clear();
   IUS_TokenStore::Entry entry;
   load( ownerOf( profile ), entry, error );
   bool    refused = false;
   QString why;
   auto    db = held_connection( profile, entry.token, &refused, &why );
   if ( !db )
   {
      if ( entry.isEmpty() || refused )
      {
         // Ended meanwhile: the next test asks for the password.
         setup_session.clear();
         ended( profile, entry.token );
         error = expiredMessage();
      }
      else
      {
         error = why;
      }
      return false;
   }
   db->query( QStringList( "get_user_info" ) );
   if ( db->lastErrno() != IUS_DB2::OK || !db->next() )
   {
      error = db->lastError();
      return false;
   }
   // get_user_info: ID, firstName, lastName, phone, email, userLevel
   if ( db->value( 4 ).toString().compare( profile.value( 6 ), Qt::CaseInsensitive ) != 0 )
   {
      error = QObject::tr( "The email address is not the one of the signed-in account." );
      return false;
   }
   guid = profile.value( 9 );
   return true;
}

QString US_SessionTokenProvider::currentToken() const
{
   QMutexLocker locked( &mutex );
   if ( owner.isEmpty() )
   {
      return {};
   }
   IUS_TokenStore::Entry entry;
   QString               error;
   const_cast<US_SessionTokenProvider*>( this )->store().load( owner, entry, error );
   return entry.token;
}

std::unique_ptr<IUS_DB2> US_SessionTokenProvider::tokenConnection( const QStringList& login,
                                                                   const QString&     password,
                                                                   const QString&     token,
                                                                   QString&           error,
                                                                   bool&              refused )
{
   std::unique_ptr<US_DB2> db( new US_DB2 );
   if ( !db->connectProfile( login, password, token, error ) )
   {
      refused = db->lastErrno() == IUS_DB2::BADPASS;
      return nullptr;
   }
   return std::unique_ptr<IUS_DB2>( db.release() );
}

std::unique_ptr<IUS_DB2> US_SessionTokenProvider::held_connection( const QStringList& profile,
                                                                   const QString&     token,
                                                                   bool*              refused,
                                                                   QString*           why )
{
   QString                  user;
   QString                  password;
   QString                  error;
   bool                     rejected = false;
   std::unique_ptr<IUS_DB2> db;
   if ( !token.isEmpty() && credentials->sessionLogin( profile, user, password, error ) )
   {
      QStringList login = profile;
      login[1]          = user;
      db                = tokenConnection( login, password, token, error, rejected );
   }
   if ( !db )
   {
      if ( refused )
      {
         *refused = rejected;
      }
      if ( why )
      {
         *why = error;
      }
   }
   return db;
}

qint64 US_SessionTokenProvider::seconds_left( IUS_DB2& db, const QStringList& profile, const QString& token )
{
   const QString guid = profile.value( 9 );
   if ( !isGuid( guid ) )
   {
      return 0;
   }
   db.rawQuery( QStringLiteral( "CALL renew_session('%1', '%2')" ).arg( guid, token ) );
   if ( db.next() && db.value( 0 ).toInt() == IUS_DB2::OK )
   {
      return db.value( 2 ).toLongLong();
   }
   return 0;
}

std::unique_ptr<IUS_DB2> US_SessionTokenProvider::connect( const QStringList& profile )
{
   // The historical report's read-only connection must write nothing, and a session is a written row.
   if ( qEnvironmentVariableIsSet( "US3_DB_SHARED_SNAPSHOT" ) && !credentials->logsInAsPerson() )
   {
      return credentials->connect( profile );
   }
   if ( profile.size() < 10 )
   {
      // Says the database is not configured, without asking.
      return credentials->connect( profile );
   }
   QMutexLocker locked( &mutex );
   if ( profile.value( 9 ).isEmpty() )
   {
      return noConnection( QObject::tr( "A complete database profile is required for session tokens." ) );
   }
   owner             = ownerOf( profile );
   connected_profile = profile;
   renewing          = false;

   IUS_TokenStore::Entry entry;
   QString               error;
   load( owner, entry, error );
   if ( entry.isEmpty() && entry.secret.isEmpty() && ( !last_token.isEmpty() || shared_without_session ) )
   {
      // Signed out, or expired, in another program: not restarted unseen.
      shared_without_session = false;
      return ended( profile, QString() );
   }
   if ( entry.isEmpty() && !entry.secret.isEmpty() )
   {
      // A sign-in to a server without sessions, shared by another program.
      if ( credentials->adoptSessionSecret( profile, entry.secret ) )
      {
         using_sessions         = false;
         without_sessions       = owner;
         shared_without_session = true;
         auto db                = credentials->connect( profile );
         // A sign-in made after the secret changed replaces the entry no other program can use.
         if ( db->lastErrno() == IUS_DB2::OK && credentials->sessionSecret( profile ) != entry.secret )
         {
            share_without_session( profile );
         }
         return db;
      }
      store().clear( owner, QString(), error );
   }
   if ( !entry.isEmpty() )
   {
      if ( !credentials->adoptSessionSecret( profile, entry.secret ) )
      {
         return ended( profile, entry.token );
      }
      bool      refused = false;
      auto      db      = held_connection( profile, entry.token, &refused );
      const int status  = db ? db->statusQuery( QStringList( "renew_session" ) ) : IUS_DB2::NOT_CONNECTED;
      if ( refused || status == IUS_DB2::BADPASS )
      {
         return ended( profile, entry.token );
      }
      if ( status != IUS_DB2::OK )
      {
         return noConnection( QObject::tr( "The session could not be renewed. Check the connection and try again." ) );
      }
      last_token     = entry.token;
      using_sessions = true;
      start_renewing();
      return db;
   }

   if ( owner == without_sessions )
   {
      auto db = credentials->connect( profile );
      if ( db->lastErrno() == IUS_DB2::OK && !shared_without_session )
      {
         share_without_session( profile );
      }
      return db;
   }
   const bool person = credentials->logsInAsPerson();
   if ( person )
   {
      // Checked before the server account password is used.
      QString user;
      QString password;
      if ( !credentials->sessionLogin( profile, user, password, error ) )
      {
         return noConnection( error );
      }
   }
   std::unique_ptr<IUS_DB2> login;
   if ( person )
   {
      // A plain login as the person: their account may only start a session.
      QString password;
      if ( !credentials->read( Secret::Database, profile, password, error ) )
      {
         return noConnection( error );
      }
      std::unique_ptr<US_DB2> own( new US_DB2 );
      const bool              in = own->connect( profile.value( 3 ), profile.value( 2 ), profile.value( 1 ), password, error );
      password.fill( QChar( 0 ) );
      if ( !in )
      {
         if ( own->loginRejected() )
         {
            credentials->forgetSessionSecret( profile );
         }
         return noConnection( error );
      }
      login.reset( own.release() );
   }
   else
   {
      login = credentials->connect( profile );
      if ( login->lastErrno() != IUS_DB2::OK )
      {
         return login;
      }
   }
   login->rawQuery( QStringLiteral( "CALL server_capabilities()" ) );
   if ( !login->next() )
   {
      // Only the server's own "no such procedure" marks an older server. Any
      // other failure is not taken for one.
      if ( login->lastFailure().serverCode != UnknownProcedure )
      {
         return noConnection( login->lastError() );
      }
      if ( person )
      {
         return noConnection( notCutOverMessage() );
      }
      // Connected to with the password, as before, on a connection the failed
      // check has not marked.
      using_sessions   = false;
      without_sessions = owner;
      login.reset();
      auto db = credentials->connect( profile );
      if ( db->lastErrno() == IUS_DB2::OK )
      {
         share_without_session( profile );
      }
      return db;
   }
   // A server account only signs in where the desktop account reaches nothing
   // without a session.
   if ( person && login->value( 5 ).toInt() != 1 )
   {
      return noConnection( notCutOverMessage() );
   }

   const QString token  = newToken();
   const int     status = person
                         // The PAM login itself proved the person; no password goes in the call.
                             ? login->statusQuery( QStringLiteral( "CALL create_session_pam('%1', %2)" ).arg( token ).arg( idle ) )
                             : login->statusQuery( QStringList{ "create_session", token, QString::number( idle ) } );
   if ( status != IUS_DB2::OK )
   {
      return noConnection( login->lastError() );
   }
   login.reset();
   if ( person )
   {
      // The server account password has done its job.
      credentials->forgetSessionSecret( profile );
   }

   auto db = held_connection( profile, token );
   if ( !db )
   {
      return noConnection( QObject::tr( "The new session could not be opened." ) );
   }
   // The server decides how long the session lasts.
   const qint64 seconds = seconds_left( *db, profile, token );
   if ( seconds <= 0 )
   {
      return noConnection( QObject::tr( "The server did not say how long the session lasts." ) );
   }
   entry.token   = token;
   entry.secret  = credentials->sessionSecret( profile );
   entry.expires = QDateTime::currentSecsSinceEpoch() + seconds;
   if ( !store().save( owner, entry, error ) )
   {
      qWarning() << "Sign-in sessions are not shared between programs:" << error;
      private_.reset( new US_MemoryTokenStore );
      private_->save( owner, entry, error );
   }
   last_token     = token;
   using_sessions = true;
   start_renewing();
   return db;
}

bool US_SessionTokenProvider::sessionsInUse() const
{
   QMutexLocker locked( &mutex );
   if ( using_sessions )
   {
      return true;
   }
   const QStringList profile = US_Settings::defaultDB();
   if ( profile.size() < 10 )
   {
      return false;
   }
   IUS_TokenStore::Entry entry;
   QString               error;
   const_cast<US_SessionTokenProvider*>( this )->store().load( ownerOf( profile ), entry, error );
   return !entry.isEmpty();
}

void US_SessionTokenProvider::share_without_session( const QStringList& profile )
{
   // Only what the person's other programs need to connect: the master
   // password. A method that keeps nothing has nothing to share.
   IUS_TokenStore::Entry entry;
   entry.secret = credentials->sessionSecret( profile );
   if ( entry.secret.isEmpty() )
   {
      return;
   }
   entry.expires = QDateTime::currentSecsSinceEpoch() + secondsWithoutSession;
   QString error;
   if ( store().save( owner, entry, error ) )
   {
      shared_without_session = true;
   }
   else
   {
      qWarning() << "Sign-ins are not shared between programs:" << error;
   }
}

std::unique_ptr<IUS_DB2> US_SessionTokenProvider::ended( const QStringList& profile, const QString& token )
{
   QString error;
   if ( !token.isEmpty() )
   {
      // Removed only if it is still this token, so a newer session another
      // program started is kept.
      store().clear( ownerOf( profile ), token, error );
   }
   last_token.clear();
   renewing = false;
   credentials->forgetSessionSecret( profile );
   return noConnection( expiredMessage() );
}

void US_SessionTokenProvider::start_renewing()
{
   renewing              = true;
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
   IUS_TokenStore::Entry entry;
   QString               error;
   store().load( owner, entry, error );
   auto db = held_connection( connected_profile, entry.token );
   if ( !db || db->statusQuery( QStringList( "renew_session" ) ) != IUS_DB2::OK )
   {
      // Stop background attempts. The next connection checks the session again.
      renewing = false;
   }
}

bool US_SessionTokenProvider::signOut()
{
   QMutexLocker      locked( &mutex );
   // The database this program used or signed in to, not one made the default since.
   const QStringList profile = !connected_profile.isEmpty() ? connected_profile
                               : !signed_profile.isEmpty()  ? signed_profile
                                                            : US_Settings::defaultDB();
   renewing                  = false;
   bool finished             = true;
   if ( profile.size() >= 10 )
   {
      const QString         scope = ownerOf( profile );
      IUS_TokenStore::Entry entry;
      QString               error;
      if ( load( scope, entry, error ) && !entry.isEmpty() && credentials->adoptSessionSecret( profile, entry.secret ) )
      {
         bool      refused = false;
         auto      db      = held_connection( profile, entry.token, &refused );
         const int status  = db ? db->statusQuery( QStringList( "end_session" ) ) : IUS_DB2::NOT_CONNECTED;
         // A session the server no longer knows has ended too.
         finished          = refused || status == IUS_DB2::OK || status == IUS_DB2::BADPASS;
      }
      // A session another program started meanwhile is kept.
      finished = store().clear( scope, entry.token, error ) && finished;
      credentials->forgetSessionSecret( profile );
   }
   last_token.clear();
   shared_without_session = false;
   return credentials->signOut() && finished;
}

bool US_SessionTokenProvider::release()
{
   {
      // The session and its shared entry stay for the person's other programs.
      QMutexLocker locked( &mutex );
      renewing               = false;
      shared_without_session = false;
      last_token.clear();
      setup_session.clear();
      signed_profile.clear();
      connected_profile.clear();
   }
   return credentials->release();
}

QString US_SessionTokenProvider::signingLabel() const
{
   // With a session, a signature takes the person's own password; a server
   // without sessions signs as before.
   if ( sessionsInUse() && !credentials->logsInAsPerson() )
   {
      return US_PasswordProvider::signingLabel();
   }
   return credentials->signingLabel();
}

QString US_SessionTokenProvider::signingUnavailableReason()
{
   return credentials->signingUnavailableReason();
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
   {
      QMutexLocker locked( &mutex );
      if ( !using_sessions )
      {
         locked.unlock();
         return credentials->reconfirm( reason, secret, prompt );
      }
   }
   if ( credentials->logsInAsPerson() )
   {
      return confirmPam( profile, secret );
   }
   // The server records a one-use grant for this session's next signature.
   const int status = db->statusQuery( QStringList{ "confirm_password", secret } );
   if ( status == IUS_DB2::OK )
   {
      return US_SigningResult::confirmed( QStringLiteral( "password" ) );
   }
   if ( status == IUS_DB2::NOTPERMITTED )
   {
      // A PAM person on a shared login proves who they are by their own login.
      return confirmPam( profile, secret );
   }
   return US_SigningResult::refused( db->lastError() );
}

US_SigningResult US_SessionTokenProvider::confirmPam( const QStringList& profile, const QString& secret )
{
   QString token;
   {
      QMutexLocker locked( &mutex );
      token = last_token;
   }
   const QString guid = profile.value( 9 );
   if ( token.isEmpty() || !isGuid( guid ) )
   {
      return US_SigningResult::unavailable( expiredMessage() );
   }
   US_DB2  login;
   QString error;
   if ( !login.connect( profile.value( 3 ), profile.value( 2 ), profile.value( 1 ), secret, error ) )
   {
      return login.loginRejected() ? US_SigningResult::refused( error ) : US_SigningResult::unavailable( error );
   }
   login.rawQuery( QStringLiteral( "CALL confirm_pam_signature('%1', '%2')" ).arg( guid, token ) );
   if ( login.next() && login.value( 0 ).toInt() == IUS_DB2::OK )
   {
      return US_SigningResult::confirmed( QStringLiteral( "pam" ) );
   }
   return US_SigningResult::refused( login.lastError().isEmpty() ? QObject::tr( "The signature was refused." )
                                                                 : login.lastError() );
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
