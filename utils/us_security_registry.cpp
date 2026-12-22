//! \file us_security_registry.cpp
#include "us_security_registry.h"

#include <QMap>
#include <QObject>
#include <functional>

#include "us_directory_provider.h"
#include "us_keychain_provider.h"
#include "us_master_password_provider.h"
#include "us_password_provider.h"
#include "us_session_token_provider.h"

namespace
{
using Factory = std::function<IUS_SecurityProvider*( const US_Session* )>;

const QMap<QString, Factory>& providers()
{
   static const QMap<QString, Factory> all = {
      { "master-password", []( const US_Session* session ) { return new US_MasterPasswordProvider( session ); } },
      { "keychain", []( const US_Session* ) { return new US_KeychainProvider; } },
      { "directory", []( const US_Session* ) { return new US_DirectoryProvider; } },
      // The same sources of passwords, with session tokens on the connections
      { "master-password-session",
        []( const US_Session* session ) {
           return new US_SessionTokenProvider( QSharedPointer<US_PasswordProvider>( new US_MasterPasswordProvider( session ) ) );
        } },
      { "keychain-session",
        []( const US_Session* )
        { return new US_SessionTokenProvider( QSharedPointer<US_PasswordProvider>( new US_KeychainProvider ) ); } },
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
      bool signOut() override
      {
         return false;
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
            { QStringLiteral( "directory" ), QObject::tr( "Network account (AD/LDAP)" ) } };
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
