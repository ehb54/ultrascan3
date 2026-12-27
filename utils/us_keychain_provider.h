//! \file us_keychain_provider.h
#ifndef US_KEYCHAIN_PROVIDER_H
#define US_KEYCHAIN_PROVIDER_H

#include "us_password_provider.h"

//! \brief Passwords printed by a program the user or site chooses, such as a
//! wrapper around the OS keychain or a secrets manager. No master password is
//! involved.
//!
//! The program is run without a shell, with three arguments added to its own:
//! which password, "database" or "person"; the server and database,
//! "host/name"; and whose it is, the database user name or the person's email.
//! It prints that password on standard output. A non-zero exit means it has
//! none. Only the database password must be non-empty.
class US_UTIL_EXTERN US_KeychainProvider : public US_PasswordProvider
{
   public:
      //! \brief The program named by US_SECRET_COMMAND, else by
      //! US_Settings::securitySecretCommand().
      US_KeychainProvider() = default;

      //! \param command The program followed by its own arguments
      //! \param timeout How long to wait, in ms; a keychain may ask the person
      explicit US_KeychainProvider( const QStringList& command, int timeout = 60000 );

      bool read( Secret which, const QStringList& profile, QString& value, QString& error ) override;

   private:
      QStringList secretCommand() const;

      QStringList command_given;
      bool        use_configuration = true;
      int         timeout           = 60000;
};

#endif
