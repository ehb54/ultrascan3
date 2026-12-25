//! \file us_master_password_provider.h
#ifndef US_MASTER_PASSWORD_PROVIDER_H
#define US_MASTER_PASSWORD_PROVIDER_H

#include "us_password_provider.h"

class US_Session;

//! \brief The interaction the master password provider needs.
class US_MasterPasswordPrompt : public virtual IUS_Prompt
{
   public:
      //! \brief Get the master password unlocked, asking if needed.
      virtual bool masterPassword() = 0;
};

//! \brief UltraScan's own mechanism, and the default: the profile's passwords
//! are encrypted with the master password, which is also what a sign-off asks
//! for. A sign-off therefore shows that someone knows it, not who.
class US_UTIL_EXTERN US_MasterPasswordProvider : public US_PasswordProvider
{
   public:
      //! \param session Whose unlock to use; null means US_Session::instance()
      explicit US_MasterPasswordProvider( const US_Session* session = nullptr );

      QString          unavailableReason() const override;
      bool             signIn( IUS_Prompt& prompt ) override;
      QString          signingLabel() const override;
      QString          signingUnavailableReason() override;
      US_SigningResult reconfirm( const QString& reason, const QString& secret, IUS_Prompt& prompt ) override;
      bool             editable() const override;
      bool             read( Secret which, const QStringList& profile, QString& value, QString& error ) override;
      bool             write( QStringList& profile, const QString& database, const QString& person, QString& error ) override;
      QString          sessionSecret( const QStringList& profile ) override;
      bool             adoptSessionSecret( const QStringList& profile, const QString& secret ) override;
      void             forgetSessionSecret( const QStringList& profile ) override;

   private:
      const US_Session& current() const;

      const US_Session* session;
};

#endif
