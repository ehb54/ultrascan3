//! \file us_master_password_provider.cpp
#include "us_master_password_provider.h"

#include <QObject>

#ifndef NO_DB
#include "us_crypto.h"
#endif
#include "us_credential_source.h"
#include "us_session.h"

US_MasterPasswordProvider::US_MasterPasswordProvider( const US_Session* session ) : session( session )
{
}

const US_Session& US_MasterPasswordProvider::current() const
{
   return session != nullptr ? *session : US_Session::instance();
}

QString US_MasterPasswordProvider::unavailableReason() const
{
   return US_Session::isPasswordSet() ? QString() : QObject::tr( "The Master Password has not been set." );
}

bool US_MasterPasswordProvider::signIn( IUS_Prompt& prompt )
{
   auto* master = dynamic_cast<US_MasterPasswordPrompt*>( &prompt );
   return master != nullptr && master->masterPassword();
}

QString US_MasterPasswordProvider::signingLabel() const
{
   return QStringLiteral( "Master Password" );
}

QString US_MasterPasswordProvider::signingUnavailableReason()
{
   if ( !US_Session::isPasswordSet() )
   {
      return unavailableReason();
   }
   if ( !US_Session::isHashFormatKnown() )
   {
      return US_Session::describe( US_Session::Result::UnknownFormat );
   }
   return {};
}

US_SigningResult US_MasterPasswordProvider::reconfirm( const QString& reason, const QString& secret, IUS_Prompt& )
{
   // A sign-off never uses or updates the cached unlock.
   const US_Session::Result result = current().confirm( reason, secret );
   if ( result == US_Session::Result::Ok )
   {
      return US_SigningResult::confirmed( QStringLiteral( "master-password" ) );
   }
   return US_SigningResult::refused( US_Session::describe( result ) );
}

bool US_MasterPasswordProvider::editable() const
{
   return true;
}

bool US_MasterPasswordProvider::read( Secret which, const QStringList& profile, QString& value, QString& error )
{
   const QString master = current().masterKey();
   if ( master.isEmpty() )
   {
      error = QObject::tr( "The master password was not entered." );
      return false;
   }
   if ( profile.size() < 10 )
   {
      error = QObject::tr( "No database profile is configured." );
      return false;
   }
#ifdef NO_DB
   Q_UNUSED( which );
   value.clear();
   error = QObject::tr( "Saved database passwords are not available without database support." );
   return false;
#else
   const int at = which == Secret::Database ? 4 : 7;
   value        = US_Crypto::decrypt( profile.at( at ), master, profile.at( at + 1 ) );
   // A saved password that does not decrypt is not sent as an empty one.
   if ( value.isEmpty() && !profile.at( at ).isEmpty() )
   {
      error = QObject::tr( "The saved password cannot be read with this master password." );
      return false;
   }
   return true;
#endif
}

bool US_MasterPasswordProvider::write( QStringList& profile, const QString& database, const QString& person, QString& error )
{
   const QString master = current().masterKey();
   if ( master.isEmpty() )
   {
      error = QObject::tr( "The master password was not entered." );
      return false;
   }
   if ( profile.size() < 10 )
   {
      error = QObject::tr( "No database profile is configured." );
      return false;
   }
#ifdef NO_DB
   Q_UNUSED( database );
   Q_UNUSED( person );
   error = QObject::tr( "Saved database passwords are not available without database support." );
   return false;
#else
   const QStringList account = US_Crypto::encrypt( database, master );
   const QStringList own     = US_Crypto::encrypt( person, master );
   profile.replace( 4, account.at( 0 ) );
   profile.replace( 5, account.at( 1 ) );
   profile.replace( 7, own.at( 0 ) );
   profile.replace( 8, own.at( 1 ) );
   return true;
#endif
}

QString US_MasterPasswordProvider::sessionSecret( const QStringList& )
{
   return current().masterKey();
}

namespace
{
// Gives one candidate, the master password another program kept.
class KeptSecret : public US_CredentialSource
{
   public:
      explicit KeptSecret( const QString& secret ) : secret( secret )
      {
      }
      bool available() const override
      {
         return !secret.isEmpty();
      }
      Outcome request( const QString&, int, QString& value ) override
      {
         value = secret;
         return Outcome::Provided;
      }
      int maxAttempts() const override
      {
         return 1;
      }

   private:
      QString secret;
};
} // namespace

bool US_MasterPasswordProvider::adoptSessionSecret( const QStringList&, const QString& secret )
{
   if ( current().isUnlocked() )
   {
      return true;
   }
   KeptSecret source( secret );
   // Unlocking checks the candidate against the stored hash, as typing it would.
   // The session is only const here because tests pass their own.
   return const_cast<US_Session&>( current() ).unlock( source ) == US_Session::Result::Ok;
}

void US_MasterPasswordProvider::forgetSessionSecret( const QStringList& )
{
   const_cast<US_Session&>( current() ).lock();
}
