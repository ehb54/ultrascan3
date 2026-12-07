//! \file us_profile_authentication_provider.cpp
#include "us_profile_authentication_provider.h"

#include <QStringList>

US_ProfileAuthenticationProvider::US_ProfileAuthenticationProvider( IUS_DB2& db ) : db( db )
{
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
   const int personID  = db.value( 0 ).toInt();
   const int userLevel = db.value( 5 ).toInt();
   return US_AuthenticationResult::authenticated( db.instance(), personID, userLevel );
}
