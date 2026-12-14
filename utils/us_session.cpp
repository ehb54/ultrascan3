//! \file us_session.cpp
#include "us_session.h"

#include <QCryptographicHash>
#include <QMutex>
#include <QMutexLocker>
#include <QObject>

#include "us_crypto.h"
#include "us_db2.h"
#include "us_global.h"
#include "us_settings.h"

namespace
{
// The accepted password in the user's shared memory (US_Global).
class SharedMemoryStore : public US_Session::Store
{
   public:
      QString load() const override
      {
         QMutexLocker locked( &mutex );
         return global.passwd();
      }
      void save( const QString& password ) override
      {
         QMutexLocker locked( &mutex );
         global.setPasswd( password );
      }

   private:
      // One US_Global for every thread of the process.
      mutable QMutex    mutex;
      mutable US_Global global;
};

// Keeps its own unlock, falling back to another process's cached one until
// this process locks; never writes the shared cache.
class InProcessStore : public US_Session::Store
{
   public:
      explicit InProcessStore( QSharedPointer<US_Session::Store> shared ) : shared( shared )
      {
      }

      QString load() const override
      {
         if ( locked )
         {
            return QString();
         }
         return value.isEmpty() ? shared->load() : value;
      }
      void save( const QString& password ) override
      {
         value  = password;
         locked = password.isEmpty();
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

// Whether every saved AES-GCM database credential decrypts with the password.
bool savedCredentialsOpenWith( const QString& password )
{
   QList<QStringList> records = US_Settings::databases();
   records << US_Settings::defaultDB();
   int opened = 0;
   for ( const QStringList& record : records )
   {
      // Fields 4 and 5 hold the database password, 7 and 8 the investigator's.
      for ( int field : { 4, 7 } )
      {
         const QString cipher = record.value( field );
         const QString meta   = record.value( field + 1 );
         // Salt, IV and tag: 44 bytes; the legacy format carries a 16 byte IV.
         if ( cipher.isEmpty() || meta.size() != 88 )
         {
            continue;
         }
         if ( US_Crypto::decrypt( cipher, password, meta ).isEmpty() )
         {
            return false;
         }
         opened++;
      }
   }
   return opened > 0;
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
   const int format = US_Settings::UltraScanPWFormat();
   return format == CurrentHashFormat || format == LegacyHashFormat;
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
   }
   return QString();
}

bool US_Session::isUnlocked() const
{
   return !masterKey().isEmpty();
}

US_Session::Result US_Session::unlock( US_CredentialSource& source )
{
   QMutexLocker locked( &mutex );
   if ( isUnlocked() )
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
         accepted = candidate;
         store->save( candidate );
         return Result::Ok;
      }
      source.rejected();
   }
   return Result::Wrong;
}

US_Session::Result US_Session::unlock( const QList<US_CredentialSource*>& sources )
{
   QMutexLocker locked( &mutex );
   if ( isUnlocked() )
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

void US_Session::lock()
{
   QMutexLocker locked( &mutex );
   accepted.clear();
   store->save( QString() );
}

QString US_Session::masterKey() const
{
   // The cache decides, so a lock or a password change by another process
   // reaches this one. The shared cache holds at most 64 Latin-1 bytes, so
   // while it still holds what this process accepted, that password is used
   // as entered rather than as read back.
   QMutexLocker  locked( &mutex );
   const QString cached = store->load();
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
   if ( stored.isEmpty() )
   {
      return false;
   }
   const int format = US_Settings::UltraScanPWFormat();
   if ( format == CurrentHashFormat )
   {
      return hashOf( candidate ) == stored;
   }
   if ( format != LegacyHashFormat || legacyHashOf( candidate ) != stored )
   {
      return false;
   }
   // A legacy hash identifies only a Latin-1 password without '?'; others are confirmed by the saved credentials.
   const bool identified = isLatin1( candidate ) && !candidate.contains( QLatin1Char( '?' ) );
   if ( !identified && !savedCredentialsOpenWith( candidate ) )
   {
      return false;
   }
   US_Settings::set_UltraScanPW( hashOf( candidate ) );
   US_Settings::set_UltraScanPWFormat( CurrentHashFormat );
   return true;
}

void US_Session::storeMasterPassword( const QString& password )
{
   QMutexLocker locked( &mutex );
   US_Settings::set_UltraScanPW( hashOf( password ) );
   US_Settings::set_UltraScanPWFormat( CurrentHashFormat );
   accepted = password;
   store->save( password );
}

void US_Session::keepUnlockInProcess()
{
   QMutexLocker locked( &mutex );
   store = QSharedPointer<Store>( new InProcessStore( store ) );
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
   prompt_failure = unlock( sources );
   return prompt_failure;
}

std::unique_ptr<IUS_DB2> US_Session::openDatabase()
{
   // Connect outside the lock, so other threads do not wait on the server.
   QSharedPointer<IUS_DBProvider> current;
   {
      QMutexLocker locked( &mutex );
      current = provider;
   }
   if ( current )
   {
      return current->open();
   }
   return std::unique_ptr<IUS_DB2>( new US_DB2( masterKey() ) );
}

void US_Session::setProvider( QSharedPointer<IUS_DBProvider> provider )
{
   QMutexLocker locked( &mutex );
   this->provider = provider;
}

bool US_Session::hasProvider() const
{
   QMutexLocker locked( &mutex );
   return !provider.isNull();
}

QByteArray US_Session::hashOf( const QString& password )
{
   return QCryptographicHash::hash( password.toUtf8(), QCryptographicHash::Sha1 );
}

QByteArray US_Session::legacyHashOf( const QString& password )
{
   return QCryptographicHash::hash( password.toLatin1(), QCryptographicHash::Sha1 );
}
