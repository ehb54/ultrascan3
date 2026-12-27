//! \file us_password_provider.cpp
#include "us_password_provider.h"

#include <QObject>

#include "us_db2.h"
#include "us_profile_person_verifier.h"
#include "us_session.h"
#include "us_settings.h"

namespace
{
// A connection that was never attempted, saying why.
class NoConnection : public US_DB2
{
   public:
      explicit NoConnection( const QString& why ) : why( why )
      {
      }
      bool isConnected() override
      {
         return false;
      }
      int lastErrno() override
      {
         return US_DB2::NOT_CONNECTED;
      }
      QString lastError() override
      {
         return "US_DB2 error: could not connect\n" + why;
      }

   private:
      QString why;
};
} // namespace

bool US_PasswordProvider::profileCredentials( const QStringList& profile, QString& database, QString& person, QString& error )
{
   return read( Secret::Database, profile, database, error ) && read( Secret::Person, profile, person, error );
}

bool US_PasswordProvider::testProfile( const QStringList& profile,
                                       const QString&     database,
                                       const QString&     person,
                                       QString&           guid,
                                       QString&           error )
{
   guid.clear();
   QString dbPassword   = database;
   QString userPassword = person;
   if ( !editable() && !profileCredentials( profile, dbPassword, userPassword, error ) )
   {
      return false;
   }
   US_DB2 db;
   if ( !db.test_secure_connection(
           profile.value( 3 ), profile.value( 2 ), profile.value( 1 ), dbPassword, profile.value( 6 ), userPassword, error ) )
   {
      return false;
   }
   guid = db.value( 0 ).toString();
   return true;
}

std::unique_ptr<IUS_DB2> US_PasswordProvider::connect( const QStringList& profile )
{
   QString database_password;
   QString person_password;
   QString error;
   if ( profile.size() < 10 )
   {
      error = QStringLiteral( "US_DB2 error: DB not configured" );
   }
   else if ( read( Secret::Database, profile, database_password, error ) &&
             read( Secret::Person, profile, person_password, error ) )
   {
      std::unique_ptr<US_DB2> db( new US_DB2 );
      // A failure is reported by the connection itself.
      db->connectProfile( profile, database_password, person_password, error );
      return std::unique_ptr<IUS_DB2>( db.release() );
   }
   return noConnection( error );
}

std::unique_ptr<IUS_DB2> US_PasswordProvider::noConnection( const QString& why )
{
   return std::unique_ptr<IUS_DB2>( new NoConnection( why ) );
}

US_AuthenticationResult US_PasswordProvider::identify( IUS_DB2& db )
{
   const auto refusal = []( int status )
   {
      return status == IUS_DB2::NO_ACCT || status == IUS_DB2::INACTIVE || status == IUS_DB2::BADPASS ||
             status == IUS_DB2::NOTPERMITTED;
   };

   // A refused login closes the connection and keeps why; asking it again
   // would only report the closed connection.
   if ( !db.isConnected() && refusal( db.lastErrno() ) )
   {
      return US_AuthenticationResult::refused( db.lastError() );
   }

   db.query( QStringList( "get_user_info" ) );
   const int status = db.lastErrno();
   if ( status != IUS_DB2::OK || !db.next() )
   {
      return refusal( status ) ? US_AuthenticationResult::refused( db.lastError() )
                               : US_AuthenticationResult::unavailable( db.lastError() );
   }

   // get_user_info: ID, firstName, lastName, phone, email, userLevel
   const int personID  = db.value( 0 ).toInt();
   const int userLevel = db.value( 5 ).toInt();
   return US_AuthenticationResult::authenticated( db.instance(), personID, userLevel );
}

QString US_PasswordProvider::signingLabel() const
{
   return QStringLiteral( "Your Password" );
}

QString US_PasswordProvider::signingUnavailableReason()
{
   return US_Settings::defaultDB().size() < 10 ? QObject::tr( "No database profile is configured." ) : QString();
}

IUS_PasswordStore* US_PasswordProvider::passwords()
{
   return this;
}

US_SigningResult US_PasswordProvider::reconfirm( const QString&, const QString& secret, IUS_Prompt& )
{
   auto db = US_Session::instance().openDatabase();
   if ( db->lastErrno() != IUS_DB2::OK )
   {
      return US_SigningResult::unavailable( db->lastError() );
   }
   const US_AuthenticationResult actor = identify( *db );
   if ( !actor.isAuthenticated() )
   {
      return US_SigningResult::unavailable( actor.message() );
   }
   QString database_password;
   QString error;
   if ( !read( Secret::Database, US_Settings::defaultDB(), database_password, error ) )
   {
      return US_SigningResult::unavailable( error );
   }

   const US_PersonConfirmation check = US_ProfilePersonVerifier::forDefaultProfile( database_password ).confirm( actor, secret );
   switch ( check.status() )
   {
      case US_PersonConfirmation::Status::Confirmed:
         return US_SigningResult::confirmed( check.method() == US_PersonConfirmation::Method::Pam ? QStringLiteral( "pam" )
                                                                                                  : QStringLiteral( "password" ) );
      case US_PersonConfirmation::Status::Refused:
         return US_SigningResult::refused( check.message() );
      case US_PersonConfirmation::Status::Unavailable:
         break;
   }
   return US_SigningResult::unavailable( check.message() );
}

QString US_PasswordProvider::sessionSecret( const QStringList& )
{
   return {};
}

bool US_PasswordProvider::adoptSessionSecret( const QStringList&, const QString& secret )
{
   return secret.isEmpty();
}

bool US_PasswordProvider::logsInAsPerson() const
{
   return false;
}

void US_PasswordProvider::forgetSessionSecret( const QStringList& )
{
}

bool US_PasswordProvider::sessionLogin( const QStringList& profile, QString& user, QString& password, QString& error )
{
   user = profile.value( 1 );
   return read( Secret::Database, profile, password, error );
}
