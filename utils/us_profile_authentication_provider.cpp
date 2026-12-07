//! \file us_profile_authentication_provider.cpp
#include "us_profile_authentication_provider.h"

#include <QStringList>

#include "us_settings.h"

US_ProfileAuthenticationProvider::US_ProfileAuthenticationProvider( IUS_DB2& db, const QString& instance ) :
    db( db ),
    instance( instance )
{
}

QString US_ProfileAuthenticationProvider::profileInstance()
{
   // The profile's name is a label the person can change; the server and
   // database say which installation it is.
   const QStringList profile  = US_Settings::defaultDB();
   const QString     database = profile.value( 2 ).simplified();
   const QString     host     = profile.value( 3 ).simplified().toLower();
   if ( database.isEmpty() || host.isEmpty() )
   {
      return {};
   }
   return host + "/" + database;
}

US_AuthenticationResult US_ProfileAuthenticationProvider::resolveSession()
{
   db.query( QStringList( "get_user_info" ) );
   const int status = db.lastErrno();
   if ( status != IUS_DB2::OK || !db.next() )
   {
      switch ( status )
      {
         case IUS_DB2::NO_ACCT:
         case IUS_DB2::INACTIVE:
         case IUS_DB2::BADPASS:
         case IUS_DB2::NOTPERMITTED:
            return US_AuthenticationResult::refused( db.lastError() );
         default:
            return US_AuthenticationResult::unavailable( db.lastError() );
      }
   }

   // get_user_info: ID, firstName, lastName, phone, email, userLevel
   return US_AuthenticationResult::authenticated( instance, db.value( 0 ).toInt(), db.value( 5 ).toInt() );
}
