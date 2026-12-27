//! \file us_security_registry.cpp
#include "us_security_registry.h"

#include <QMap>
#include <QObject>
#include <functional>

#include "us_directory_provider.h"
#include "us_keychain_provider.h"
#include "us_master_password_provider.h"
#include "us_password_provider.h"
#include "us_session.h"
#include "us_session_token_provider.h"

namespace
{
using Factory = std::function<IUS_SecurityProvider*( const US_Session* )>;

// Sessions are kept where the session says, by default in the shared sign-in file.
IUS_SecurityProvider* tokens( US_PasswordProvider* credentials, const US_Session* session )
{
   return new US_SessionTokenProvider( QSharedPointer<US_PasswordProvider>( credentials ),
                                       session != nullptr ? session->tokenStore() : QSharedPointer<IUS_TokenStore>() );
}

const QMap<QString, Factory>& providers()
{
   // Every way of signing in starts a session and connects with its token,
   // which the person's other programs share. An older server without the
   // session procedures is connected to with the password, as before.
   static const QMap<QString, Factory> all = {
      { "master-password",
        []( const US_Session* session ) { return tokens( new US_MasterPasswordProvider( session ), session ); } },
      { "keychain", []( const US_Session* session ) { return tokens( new US_KeychainProvider, session ); } },
      { "directory", []( const US_Session* session ) { return tokens( new US_DirectoryProvider, session ); } },
   };
   return all;
}

class UnavailableProvider : public US_PasswordProvider
{
   public:
      explicit UnavailableProvider( const QString& name ) : name( name )
      {
      }
      QString unavailableReason() const override
      {
         return name;
      }
      bool signIn( IUS_Prompt& ) override
      {
         return false;
      }
      // There is no sign-in to end, so a corrected setting can replace it.
      bool signOut() override
      {
         return true;
      }
      std::unique_ptr<IUS_DB2> connect( const QStringList& ) override
      {
         return noConnection( unavailableReason() );
      }
      bool testProfile( const QStringList&, const QString&, const QString&, QString& guid, QString& error ) override
      {
         guid.clear();
         error = unavailableReason();
         return false;
      }
      US_AuthenticationResult identify( IUS_DB2& ) override
      {
         return US_AuthenticationResult::unavailable( unavailableReason() );
      }
      QString signingUnavailableReason() override
      {
         return unavailableReason();
      }
      US_SigningResult reconfirm( const QString&, const QString&, IUS_Prompt& ) override
      {
         return US_SigningResult::unavailable( unavailableReason() );
      }
      bool read( Secret, const QStringList&, QString&, QString& error ) override
      {
         error = unavailableReason();
         return false;
      }

   private:
      QString name;
};
} // namespace

QList<US_SecurityRegistry::Choice> US_SecurityRegistry::choices()
{
   return { { QString(), QObject::tr( "Use default" ) },
            { QStringLiteral( "master-password" ), QObject::tr( "Master password" ) },
            { QStringLiteral( "directory" ), QObject::tr( "Server account (PAM)" ) } };
}

QStringList US_SecurityRegistry::names()
{
   return providers().keys();
}

QSharedPointer<IUS_SecurityProvider> US_SecurityRegistry::create( const QString& name, const US_Session* session )
{
   const Factory factory = providers().value( name );
   return factory ? QSharedPointer<IUS_SecurityProvider>( factory( session ) )
                  : unavailable( QObject::tr( "Unknown security provider: %1" ).arg( name ) );
}

QSharedPointer<IUS_SecurityProvider> US_SecurityRegistry::unavailable( const QString& reason )
{
   return QSharedPointer<IUS_SecurityProvider>( new UnavailableProvider( reason ) );
}
