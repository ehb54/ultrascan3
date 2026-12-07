//! \file us_db_provider.cpp
#include "us_db_provider.h"

#include "us_passwd.h"
#include "us_session.h"

bool US_DialogPrompt::masterPassword()
{
   return !US_Passwd( parent ).getPasswd().isEmpty();
}

bool US_DBProvider::signIn( QWidget* parent )
{
   US_DialogPrompt prompt( parent );
   return US_Session::instance().securityProvider()->signIn( prompt );
}

std::unique_ptr<IUS_DB2> US_DBProvider::open( QWidget* parent )
{
   US_Session& session = US_Session::instance();

   // An installed provider authenticates on its own. Otherwise the security
   // provider signs in; if that fails, the connection fails at once without
   // contacting the server.
   if ( !session.hasProvider() )
   {
      signIn( parent );
   }
   return session.openDatabase();
}
