//! \file us_session.cpp
#include "us_session.h"

#include <QCryptographicHash>
#include <QMutex>
#include <QMutexLocker>
#include <QObject>

#ifndef NO_DB
#include "us_crypto.h"
#endif
#include "us_db2.h"
#include "us_global.h"
#include "us_level_authorization.h"
#include "us_memory_token_store.h"
#include "us_security_registry.h"
#include "us_settings.h"

namespace
{
// The accepted password in the process's shared record, which serializes
// threads and processes itself.
class SharedMemoryStore : public US_Session::Store
{
   public:
      bool load( QString& password, QString& error ) const override
      {
         return succeeded( US_Global::instance().readPasswd( password ), error );
      }
      bool save( const QString& password, QString& error ) override
      {
         return succeeded( US_Global::instance().writePasswd( password ), error );
      }

   private:
      static bool succeeded( const US_GlobalStatus& status, QString& error )
      {
         if ( !status.ok() )
         {
            error = status.message();
         }
         return status.ok();
      }
};

// Keeps its own unlock, falling back to another process's cached one until
// this process locks; never writes the shared cache. Another process's unlock
// is only a convenience here, so a shared cache that cannot be read counts as
// holding none, and headless runs work without shared memory.
class InProcessStore : public US_Session::Store
{
   public:
      explicit InProcessStore( QSharedPointer<US_Session::Store> shared ) : shared( shared )
      {
      }

      bool load( QString& password, QString& ) const override
      {
         password.clear();
         if ( locked )
         {
            return true;
         }
         if ( !value.isEmpty() )
         {
            password = value;
            return true;
         }
         QString unused;
         if ( !shared->load( password, unused ) )
         {
            password.clear();
         }
         return true;
      }
      bool save( const QString& password, QString& ) override
      {
         value  = password;
         locked = password.isEmpty();
         return true;
      }

   private:
      QSharedPointer<US_Session::Store> shared;
      QString                           value;
      bool                              locked = false;
};

bool isLatin1( const QString& text )
{
   return QString::fromLatin1( text.toLatin1() ) == text;
}

// Whether every saved AES-GCM database password decrypts with the password; true when there are none.
bool savedCredentialsOpenWith( const QString& password )
{
#ifdef NO_DB
   Q_UNUSED( password )
   return true;
#else
   QList<QStringList> records = US_Settings::databases();
   records << US_Settings::defaultDB();
   for ( const QStringList& record : records )
   {
      // Fields 4 and 5 hold the database password; earlier releases kept the investigator's on an older key.
      const QString cipher = record.value( 4 );
      const QString meta   = record.value( 5 );
      // Salt, IV and tag: 44 bytes; the AES-CBC format carries a 16 byte IV.
      if ( cipher.isEmpty() || meta.size() != 88 )
      {
         continue;
      }
      if ( US_Crypto::decrypt( cipher, password, meta ).isEmpty() )
      {
         return false;
      }
   }
   return true;
#endif
}
} // namespace

US_Session* US_Session::override_session = nullptr;

US_Session& US_Session::instance()
{
   if ( override_session != nullptr )
   {
      return *override_session;
   }
   static US_Session session( QSharedPointer<Store>( new SharedMemoryStore ) );
   return session;
}

US_SessionOverride::US_SessionOverride( QSharedPointer<US_Session::Store> store ) :
    replacement( store ),
    previous( US_Session::override_session )
{
   US_Session::override_session = &replacement;
}

US_SessionOverride::~US_SessionOverride()
{
   US_Session::override_session = previous;
}

US_Session::US_Session( QSharedPointer<Store> store ) : store( store )
{
}

bool US_Session::isPasswordSet()
{
   return !US_Settings::UltraScanPW().isEmpty();
}

bool US_Session::isHashFormatKnown()
{
   return US_Settings::UltraScanPWFormat() == CurrentHashFormat;
}

QString US_Session::unstorableReason( const QString& password )
{
   if ( !isLatin1( password ) )
   {
      return QObject::tr( "The password can only use Latin-1 characters." );
   }
   if ( password.toLatin1().size() > US_Global::PasswdBytes )
   {
      return QObject::tr( "The password can be at most %1 characters long." ).arg( US_Global::PasswdBytes );
   }
   return QString();
}

QString US_Session::describe( Result result )
{
   switch ( result )
   {
      case Result::Ok:
         return QObject::tr( "The master password was accepted." );
      case Result::NotSet:
         return QObject::tr( "The Master Password has not been set." );
      case Result::Wrong:
         return QObject::tr( "The password is incorrect." );
      case Result::Cancelled:
         return QObject::tr( "No master password was entered." );
      case Result::Unavailable:
         return QObject::tr( "The master password is not available: set US_MASTER_PASSWORD or run from a terminal." );
      case Result::UnknownFormat:
         return QObject::tr( "The master password was saved by a newer version of UltraScan, which this version "
                             "cannot check. Use the newer version to unlock the database or change the password." );
      case Result::StorageFailed:
         return QObject::tr( "UltraScan could not access the shared password cache." );
   }
   return QString();
}

QString US_Session::storageError() const
{
   QMutexLocker locked( &mutex );
   return storage_error;
}

bool US_Session::load( QString& cached ) const
{
   QString error;
   if ( !store->load( cached, error ) )
   {
      cached.clear();
      storage_error = error;
      return false;
   }
   return true;
}

bool US_Session::isUnlocked() const
{
   return !masterKey().isEmpty();
}

US_Session::Result US_Session::unlock( US_CredentialSource& source )
{
   QMutexLocker locked( &mutex );
   QString      cached;
   if ( !load( cached ) )
   {
      return Result::StorageFailed;
   }
   if ( !keyFrom( cached ).isEmpty() )
   {
      return Result::Ok;
   }
   if ( !isPasswordSet() )
   {
      return Result::NotSet;
   }
   if ( !isHashFormatKnown() )
   {
      return Result::UnknownFormat;
   }

   const int limit = source.maxAttempts();
   for ( int attempt = 1; limit == 0 || attempt <= limit; attempt++ )
   {
      QString candidate;
      switch ( source.request( QObject::tr( "Master password" ), attempt, candidate ) )
      {
         case US_CredentialSource::Outcome::Cancelled:
            return Result::Cancelled;
         case US_CredentialSource::Outcome::Unavailable:
            return Result::Unavailable;
         case US_CredentialSource::Outcome::Provided:
            break;
      }

      if ( matches( candidate ) )
      {
         QString error;
         if ( !store->save( candidate, error ) )
         {
            // Not cached means other programs cannot use it: stay locked.
            storage_error = error;
            accepted.clear();
            return Result::StorageFailed;
         }
         accepted = candidate;
         return Result::Ok;
      }
      source.rejected();
   }
   return Result::Wrong;
}

US_Session::Result US_Session::unlock( const QList<US_CredentialSource*>& sources )
{
   QMutexLocker locked( &mutex );
   QString      cached;
   if ( !load( cached ) )
   {
      return Result::StorageFailed;
   }
   if ( !keyFrom( cached ).isEmpty() )
   {
      return Result::Ok;
   }
   if ( !isPasswordSet() )
   {
      return Result::NotSet;
   }
   if ( !isHashFormatKnown() )
   {
      return Result::UnknownFormat;
   }
   for ( US_CredentialSource* source : sources )
   {
      if ( source != nullptr && source->available() )
      {
         return unlock( *source );
      }
   }
   return Result::Unavailable;
}

bool US_Session::lock()
{
   QMutexLocker locked( &mutex );
   accepted.clear();
   QString error;
   if ( !store->save( QString(), error ) )
   {
      storage_error = error;
      return false;
   }
   return true;
}

QString US_Session::masterKey() const
{
   QMutexLocker locked( &mutex );
   QString      cached;
   load( cached );
   return keyFrom( cached );
}

QString US_Session::keyFrom( const QString& cached ) const
{
   // The cache decides, so a lock or a password change by another process
   // reaches this one. The shared cache holds at most 64 Latin-1 bytes, so
   // while it still holds what this process accepted, that password is used
   // as entered rather than as read back.
   if ( accepted.isEmpty() || cached.isEmpty() )
   {
      return cached;
   }
   char field[US_Global::PasswdBytes];
   US_Global::encodePasswd( accepted, field );
   if ( cached == accepted || cached == US_Global::decodePasswd( field ) )
   {
      return accepted;
   }
   return cached;
}

US_Session::Result US_Session::confirm( const QString& reason, const QString& candidate ) const
{
   Q_UNUSED( reason )
   if ( !isPasswordSet() )
   {
      return Result::NotSet;
   }
   if ( !isHashFormatKnown() )
   {
      return Result::UnknownFormat;
   }
   return matches( candidate ) ? Result::Ok : Result::Wrong;
}

bool US_Session::matches( const QString& candidate ) const
{
   const QByteArray stored = US_Settings::UltraScanPW();
   if ( stored.isEmpty() || !isHashFormatKnown() || hashOf( candidate ) != stored )
   {
      return false;
   }
   // The hash identifies only a Latin-1 password without '?'; others must also open any saved credentials.
   return ( isLatin1( candidate ) && !candidate.contains( QLatin1Char( '?' ) ) ) || savedCredentialsOpenWith( candidate );
}

bool US_Session::storeMasterPassword( const QString& password )
{
   QMutexLocker locked( &mutex );
   US_Settings::set_UltraScanPW( hashOf( password ) );
   US_Settings::set_UltraScanPWFormat( CurrentHashFormat );
   QString error;
   if ( !store->save( password, error ) )
   {
      storage_error = error;
      accepted.clear();
      return false;
   }
   accepted = password;
   return true;
}

void US_Session::keepUnlockInProcess( DesktopUnlock desktop )
{
   QMutexLocker locked( &mutex );
   if ( desktop == DesktopUnlock::Ignore )
   {
      accepted.clear();
      store.reset( new MemoryStore );
      // Its sign-in sessions stay in this process too; a provider made earlier is dropped unused.
      token_store.reset( new US_MemoryTokenStore );
      configured_security.clear();
      setup_security.clear();
      return;
   }
   store = QSharedPointer<Store>( new InProcessStore( store ) );
}

QSharedPointer<IUS_TokenStore> US_Session::tokenStore() const
{
   QMutexLocker locked( &mutex );
   return token_store;
}

void US_Session::setTokenStore( QSharedPointer<IUS_TokenStore> store )
{
   QMutexLocker locked( &mutex );
   token_store = store;
}

void US_Session::setPromptSources( const QList<QSharedPointer<US_CredentialSource>>& sources )
{
   QMutexLocker locked( &mutex );
   prompt_sources = sources;
   prompt_failure = Result::Ok;
}

bool US_Session::hasPromptSources() const
{
   QMutexLocker locked( &mutex );
   return !prompt_sources.isEmpty();
}

US_Session::Result US_Session::unlockWithPromptSources()
{
   QMutexLocker locked( &mutex );
   if ( prompt_failure != Result::Ok )
   {
      return prompt_failure;
   }
   QList<US_CredentialSource*> sources;
   for ( const QSharedPointer<US_CredentialSource>& source : prompt_sources )
   {
      sources << source.data();
   }
   const Result result = unlock( sources );
   // A shared cache that failed may work next time; the other failures stay.
   prompt_failure      = result == Result::StorageFailed ? Result::Ok : result;
   return result;
}

std::unique_ptr<IUS_DB2> US_Session::openDatabase( IUS_Prompt* prompt )
{
   // Connect outside the lock, so other threads do not wait on the server.
   QSharedPointer<IUS_DBProvider> current;
   {
      QMutexLocker locked( &mutex );
      current = provider;
   }
   if ( current && US_Settings::requiredSecurityProvider().isEmpty() )
   {
      return current->open();
   }
   const QStringList profile  = US_Settings::defaultDB();
   const auto        security = resolveProvider( profile, true );
   // Without a complete profile there is nothing to sign in to; the
   // connection says so instead of asking for a password.
   if ( prompt && profile.size() >= 10 && !security->signInTo( profile, *prompt ) )
   {
      QString reason = security->unavailableReason();
      if ( reason.isEmpty() )
      {
         reason = security->signInProblem();
      }
      return US_SecurityRegistry::unavailable( reason.isEmpty() ? QObject::tr( "Sign-in was cancelled or refused." ) : reason )
         ->connect( profile );
   }
   return security->connect( profile );
}

void US_Session::setProvider( QSharedPointer<IUS_DBProvider> provider )
{
   QMutexLocker locked( &mutex );
   this->provider = provider;
}

bool US_Session::hasProvider() const
{
   QMutexLocker locked( &mutex );
   return !provider.isNull() && US_Settings::requiredSecurityProvider().isEmpty();
}

US_AuthenticationResult US_Session::resolveActor( IUS_DB2& db )
{
   // Ask outside the lock, so other threads do not wait on the server.
   return securityProvider()->identify( db );
}

QString US_Session::securityProviderName( const QStringList& profile )
{
   // The environment overrides what is saved.
   QString name = qEnvironmentVariable( "US_SECURITY_PROVIDER" );
   if ( name.isEmpty() )
   {
      name = profile.value( 10 );
   }
   if ( name.isEmpty() )
   {
      name = US_Settings::securityProvider();
   }
   if ( name.isEmpty() )
   {
      name = US_Settings::requiredSecurityProvider();
      if ( name.isEmpty() )
      {
         name = QStringLiteral( "master-password" );
      }
   }
   return name;
}

QString US_Session::providerPolicyError( const QString& required, const QString& selected )
{
   if ( required.isEmpty() )
   {
      return {};
   }
   if ( !US_SecurityRegistry::names().contains( required ) )
   {
      return QObject::tr( "The administrator's requiredSecurityProvider setting is invalid or unavailable." );
   }
   if ( selected != required )
   {
      return QObject::tr( "This installation requires %1. Check the profile and US_SECURITY_PROVIDER override." ).arg( required );
   }
   return {};
}

namespace
{
QStringList providerScope( const QStringList& profile )
{
   return { profile.value( 3 ), profile.value( 2 ), profile.value( 1 ), profile.value( 9 ) };
}

// Server, database and login; the person's GUID is only known once a setup test has passed.
QStringList setupScope( const QStringList& profile )
{
   return { profile.value( 3 ), profile.value( 2 ), profile.value( 1 ) };
}
}

bool US_Session::signInForSetup( const QStringList& profile, IUS_Prompt& prompt, QSharedPointer<IUS_SecurityProvider>& security )
{
   security = resolveProvider( profile, false );
   {
      // Kept before asking, so the next step of the same setup does not ask again.
      QMutexLocker guard( &mutex );
      setup_security = security;
      // An installed provider answers for every profile and is never matched by name.
      setup_name     = security == installed_security ? QString() : securityProviderName( profile );
      setup_scope    = setupScope( profile );
   }
   return security->signInForSetup( profile, prompt );
}

bool US_Session::signOut()
{
   QSharedPointer<IUS_SecurityProvider> active, setup;
   {
      QMutexLocker guard( &mutex );
      active = installed_security ? installed_security : configured_security;
      setup.swap( setup_security );
   }
   // A changed preference must not redirect logout to a different account.
   if ( !active )
   {
      active = securityProvider();
   }
   const bool setupEnded = !setup || setup == active || setup->signOut();
   const bool ended      = active->signOut() && setupEnded;
   const bool cleared    = lock();
   return ended && cleared;
}

QString US_Session::profileConfigurationError( const QStringList& profile )
{
   const QString selected  = profile.value( 10 );
   const QString effective = securityProviderName( profile );
   const QString policy    = providerPolicyError( US_Settings::requiredSecurityProvider(), effective );
   if ( !policy.isEmpty() )
   {
      return policy;
   }
   const auto names = US_SecurityRegistry::names();
   if ( !selected.isEmpty() && !names.contains( selected ) )
   {
      return QObject::tr( "Select a supported sign-in method for this profile." );
   }
   if ( !names.contains( effective ) )
   {
      return QObject::tr( "Unknown sign-in method. Check US_SECURITY_PROVIDER and the default provider setting." );
   }
   if ( !selected.isEmpty() && selected != effective )
   {
      return QObject::tr( "US_SECURITY_PROVIDER overrides this selection. Remove the override before saving." );
   }
   return {};
}

QSharedPointer<IUS_SecurityProvider> US_Session::securityProvider( const QStringList& profile )
{
   return resolveProvider( profile, false );
}

QSharedPointer<IUS_SecurityProvider> US_Session::securityProvider()
{
   return resolveProvider( US_Settings::defaultDB(), true );
}

QSharedPointer<IUS_SecurityProvider> US_Session::resolveProvider( const QStringList& profile, bool activate )
{
   const QString     required = US_Settings::requiredSecurityProvider();
   const QString     name     = securityProviderName( profile );
   const QString     policy   = providerPolicyError( required, name );
   const QStringList scope    = providerScope( profile );
   QMutexLocker      locked( &mutex );
   if ( !required.isEmpty() && ( installed_security || provider ) )
   {
      return US_SecurityRegistry::unavailable(
         QObject::tr( "An installed provider cannot override the required sign-in method." ) );
   }
   if ( installed_security )
   {
      return installed_security;
   }
   if ( !policy.isEmpty() )
   {
      return US_SecurityRegistry::unavailable( policy );
   }
   if ( configured_security && name == configured_name && configured_scope == scope )
   {
      return configured_security;
   }
   if ( activate && configured_security )
   {
      // A provider can contact its server or read the session's master key.
      // Never hold the session mutex across that call.
      const auto previous = configured_security;
      locked.unlock();
      // Another profile takes its place; that is not a sign-out for other programs.
      const bool ended = previous->release();
      locked.relock();
      if ( !ended || previous != configured_security )
      {
         return US_SecurityRegistry::unavailable(
            QObject::tr( "Could not end the previous sign-in. Check the server and try again." ) );
      }
      if ( previous == setup_security )
      {
         setup_security.clear();
      }
   }
   // A sign-in made while setting up this profile carries on.
   const bool setup    = setup_security && name == setup_name && setupScope( profile ) == setup_scope;
   auto       selected = setup ? setup_security : US_SecurityRegistry::create( name, this );
   if ( activate )
   {
      configured_security = selected;
      configured_name     = name;
      configured_scope    = scope;
   }
   return selected;
}

void US_Session::setSecurityProvider( QSharedPointer<IUS_SecurityProvider> provider )
{
   QMutexLocker locked( &mutex );
   installed_security = provider;
}

QSharedPointer<IUS_AuthorizationProvider> US_Session::authorization()
{
   QMutexLocker locked( &mutex );
   if ( authorization_provider )
   {
      return authorization_provider;
   }
   return QSharedPointer<IUS_AuthorizationProvider>( new US_LevelAuthorization );
}

void US_Session::setAuthorization( QSharedPointer<IUS_AuthorizationProvider> provider )
{
   QMutexLocker locked( &mutex );
   authorization_provider = provider;
}

QByteArray US_Session::hashOf( const QString& password )
{
   return QCryptographicHash::hash( password.toLatin1(), QCryptographicHash::Sha1 );
}
