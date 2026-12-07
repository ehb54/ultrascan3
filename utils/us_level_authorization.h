//! \file us_level_authorization.h
#ifndef US_LEVEL_AUTHORIZATION_H
#define US_LEVEL_AUTHORIZATION_H

#include "ius_authorization_provider.h"
#include "us_extern.h"

//! \brief UltraScan's user levels: each action needs a minimum level.
class US_UTIL_EXTERN US_LevelAuthorization : public IUS_AuthorizationProvider
{
   public:
      static int minimumLevel( US_Action action );

      bool       permits( const US_AuthenticationResult& actor, US_Action action ) override;
      //! \brief Judged by the level saved at the last database login.
      bool       offers( US_Action action ) override;
};

#endif
