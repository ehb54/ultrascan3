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

      //! \brief What another program of this person needs to connect to the
      //! profile's database without asking, kept with the session token, or
      //! alone on a server without sessions: the master password. Empty if
      //! nothing is to be kept, such as for a keychain, which another program
      //! reads for itself, or a server account, whose token is enough.
      virtual QString          sessionSecret( const QStringList& profile );

      //! \brief Take a secret another program kept with its session token.
      //! \return False if it is not accepted, e.g. no longer the master password
      virtual bool             adoptSessionSecret( const QStringList& profile, const QString& secret );

      //! \brief The database login connections with a session token use. By
      //! default the profile's own, with its saved password.
      virtual bool             sessionLogin( const QStringList& profile, QString& user, QString& password, QString& error );

      //! \brief Forget what this program holds to sign in, after its session
      //! ended, so that the next sign-in asks instead of starting a session
      //! unseen.
      virtual void             forgetSessionSecret( const QStringList& profile );

      //! \brief True if the database login is the person's own account, which
      //! the server checks through PAM, so a session starts with
      //! create_session_pam on that login.
      virtual bool             logsInAsPerson() const;

   protected:
      virtual bool profileCredentials( const QStringList& profile, QString& database, QString& person, QString& error );
      //! \brief A connection that was never attempted, saying why
      static std::unique_ptr<IUS_DB2> noConnection( const QString& why );
};

#endif
