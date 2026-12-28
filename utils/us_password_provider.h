//! \file us_password_provider.h
#ifndef US_PASSWORD_PROVIDER_H
#define US_PASSWORD_PROVIDER_H

#include "ius_security_provider.h"
#include "us_extern.h"

//! \brief The base for mechanisms that sign in to the database with passwords.
//! A subclass says where they come from. Signing off asks for the person's own
//! UltraScan or PAM password.
class US_UTIL_EXTERN US_PasswordProvider : public IUS_SecurityProvider, public IUS_PasswordStore
{
   public:
      bool                     testProfile( const QStringList& profile,
                                            const QString&     database,
                                            const QString&     person,
                                            QString&           guid,
                                            QString&           error ) override;
      std::unique_ptr<IUS_DB2> connect( const QStringList& profile ) override;
      US_AuthenticationResult  identify( IUS_DB2& db ) override;
      QString                  signingLabel() const override;
      QString                  signingUnavailableReason() override;
      US_SigningResult         reconfirm( const QString& reason, const QString& secret, IUS_Prompt& prompt ) override;
      IUS_PasswordStore*       passwords() override;

   protected:
      virtual bool profileCredentials( const QStringList& profile, QString& database, QString& person, QString& error );
      //! \brief A connection that was never attempted, saying why
      static std::unique_ptr<IUS_DB2> noConnection( const QString& why );
};

#endif
