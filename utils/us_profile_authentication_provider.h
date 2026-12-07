//! \file us_profile_authentication_provider.h
#ifndef US_PROFILE_AUTHENTICATION_PROVIDER_H
#define US_PROFILE_AUTHENTICATION_PROVIDER_H

#include <QString>

#include "ius_authentication_provider.h"
#include "ius_db2.h"
#include "us_extern.h"

//! \brief The person of the saved database profile, read on a connection
//! that profile authenticated.
//! The server answers get_user_info for the credentials the connection logged
//! in with, so the actor is never taken from the window or from the selected
//! investigator. Use the same connection for the action being protected.
class US_UTIL_EXTERN US_ProfileAuthenticationProvider : public IUS_AuthenticationProvider
{
   public:
      //! \param db       An open connection; it must outlive this provider
      //! \param instance The installation it is connected to, as profileInstance()
      US_ProfileAuthenticationProvider( IUS_DB2& db, const QString& instance );

      //! \brief The installation the default database profile names, as
      //! "host[:port]/database", or empty when none is configured.
      static QString          profileInstance();

      //! \brief Refused when the server rejects the person, Unavailable when it
      //! cannot say. This provider never prompts, so never returns Cancelled.
      US_AuthenticationResult resolveSession() override;

   private:
      IUS_DB2& db;
      QString  instance;
};

#endif
