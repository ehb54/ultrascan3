//! \file us_level_authorization.cpp
#include "us_level_authorization.h"

#include "us_settings.h"

int US_LevelAuthorization::minimumLevel( US_Action action )
{
   switch ( action )
   {
      case US_Action::CreateBufferComponent:
         return 2;
      case US_Action::SelectOtherInvestigator:
         return 3;
   }
   return 5; // above every level
}

bool US_LevelAuthorization::permits( const US_AuthenticationResult& actor, US_Action action )
{
   return actor.isAuthenticated() && actor.userLevel() >= minimumLevel( action );
}

bool US_LevelAuthorization::offers( US_Action action )
{
   return US_Settings::us_inv_level() >= minimumLevel( action );
}
