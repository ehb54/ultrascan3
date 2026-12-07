//! \file us_profile_person_verifier.cpp
#include "us_profile_person_verifier.h"

#include <QObject>
#include <QStringList>
#include <QUuid>
#include <utility>

#include "us_crypto.h"
#include "us_db2.h"
#include "us_settings.h"

namespace
{
US_ProfilePersonVerifier::Login loginAs( const QStringList& profile,
                                         const QString&     databasePassword,
                                         const QString&     personPassword )
{
   US_ProfilePersonVerifier::Login login;
   US_DB2                          db;
   const bool                      accepted = db.connectAuthenticated( profile.value( 3 ),
                                                  profile.value( 2 ),
                                                  profile.value( 1 ),
                                                  databasePassword,
                                                  profile.value( 9 ),
                                                  personPassword,
                                                  login.error );
   login.connected                          = db.isConnected();
   login.instance                           = db.instance();
   if ( !accepted )
   {
      login.status = login.connected ? db.lastErrno() : static_cast<int>( IUS_DB2::NOT_CONNECTED );
      return login;
   }

   db.query( QStringList( "get_user_info" ) );
   login.status = db.lastErrno();
   if ( login.status == IUS_DB2::OK && db.next() )
   {
      login.personID = db.value( 0 ).toInt();
   }
   else
   {
      login.error = db.lastError();
   }
   return login;
}

// The server's answers that mean this person may not confirm.
bool rejectsThePerson( int status )
{
   return status == IUS_DB2::NO_ACCT || status == IUS_DB2::INACTIVE || status == IUS_DB2::BADPASS ||
          status == IUS_DB2::NOTPERMITTED;
}
} // namespace

US_ProfilePersonVerifier::US_ProfilePersonVerifier( Connect connect, const QString& databasePassword ) :
    connect( std::move( connect ) ),
    saved_password( databasePassword )
{
}

US_ProfilePersonVerifier US_ProfilePersonVerifier::forDefaultProfile( const QString& masterKey )
{
   const QStringList profile = US_Settings::defaultDB();
   // Without a profile and a master key there is no password to log in with,
   // and confirm() answers Unavailable.
   QString           password;
   if ( profile.size() > 9 && !masterKey.isEmpty() )
   {
      password = US_Crypto::decrypt( profile.at( 4 ), masterKey, profile.at( 5 ) );
   }
   return US_ProfilePersonVerifier( [profile]( const QString& databasePassword, const QString& personPassword )
                                    { return loginAs( profile, databasePassword, personPassword ); },
                                    password );
}

US_PersonConfirmation US_ProfilePersonVerifier::confirm( const US_AuthenticationResult& actor, const QString& secret )
{
   if ( !actor.isAuthenticated() )
   {
      return US_PersonConfirmation::unavailable( QObject::tr( "There is no signed-in person to confirm." ) );
   }
   if ( secret.isEmpty() )
   {
      return US_PersonConfirmation::refused( QObject::tr( "No password was entered." ) );
   }
   // An empty database password would make a PAM login prompt on the terminal.
   if ( saved_password.isEmpty() )
   {
      return US_PersonConfirmation::unavailable( QObject::tr( "The database profile has no usable password." ) );
   }

   const QString unguessable = QUuid::createUuid().toString( QUuid::WithoutBraces );
   const Login   probe       = connect( saved_password, unguessable );
   if ( !probe.connected )
   {
      return US_PersonConfirmation::unavailable( probe.error );
   }

   const bool pam = probe.status == IUS_DB2::OK;
   if ( !pam && probe.status != IUS_DB2::BADPASS )
   {
      // Not knowing the account type, the secret is sent nowhere.
      return rejectsThePerson( probe.status ) ? US_PersonConfirmation::refused( probe.error )
                                              : US_PersonConfirmation::unavailable( probe.error );
   }

   const Login login = pam ? connect( secret, unguessable ) : connect( saved_password, secret );
   if ( !login.connected )
   {
      // For a PAM account the failed database login is the wrong password; the
      // server was reachable a moment ago.
      return pam ? US_PersonConfirmation::refused( login.error ) : US_PersonConfirmation::unavailable( login.error );
   }
   if ( login.status != IUS_DB2::OK )
   {
      return rejectsThePerson( login.status ) ? US_PersonConfirmation::refused( login.error )
                                              : US_PersonConfirmation::unavailable( login.error );
   }
   if ( login.personID != actor.personID() || login.instance != actor.instance() )
   {
      return US_PersonConfirmation::refused( QObject::tr( "The password is not the signed-in person's." ) );
   }
   return US_PersonConfirmation::confirmed( pam ? US_PersonConfirmation::Method::Pam : US_PersonConfirmation::Method::Password );
}
