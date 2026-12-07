//! \file ius_authorization_provider.h
#ifndef IUS_AUTHORIZATION_PROVIDER_H
#define IUS_AUTHORIZATION_PROVIDER_H

#include "us_authentication_result.h"

//! \brief What a person may be allowed to do. Add an action here when a
//! window's permission check moves behind IUS_AuthorizationProvider.
enum class US_Permission
{
   CreateBufferComponent,  //!< Add a buffer component to the database
   SelectOtherInvestigator //!< Work on another investigator's records
};

//! \brief Decides what the desktop lets a person do. The stored procedures
//! still check every request themselves, so a provider can only be as
//! permissive as they are.
class IUS_AuthorizationProvider
{
   public:
      virtual ~IUS_AuthorizationProvider() = default;

      //! \brief Whether this actor, just resolved, may do it now.
      virtual bool permits( const US_AuthenticationResult& actor, US_Permission action ) = 0;

      //! \brief Whether a window should offer it, without asking the server.
      //! A hint for enabling controls, not a decision to act.
      virtual bool offers( US_Permission action ) = 0;
};

#endif
