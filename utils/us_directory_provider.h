//! \file us_directory_provider.h
#ifndef US_DIRECTORY_PROVIDER_H
#define US_DIRECTORY_PROVIDER_H

#include <QMutex>

#include "us_password_provider.h"
#include "us_shared_secret.h"

//! \brief The interaction a provider that asks for a password needs.
class US_PasswordPrompt : public virtual IUS_Prompt
{
   public:
      //! \brief Ask for the password of a database login.
      //! \param database The profile's description
      //! \param user     The login name
      //! \param problem  Why the last try failed, or empty
      //! \return False if the person declined
      virtual bool password( const QString& database, const QString& user, const QString& problem, QString& value ) = 0;
};

//! \brief Each person logs in to the database as themselves with their network
//! password, which the server checks through PAM against a directory such as
//! Active Directory. Nothing secret is saved: the password is asked for, held
//! in shared memory for the person's other programs, and forgotten after twelve
//! hours, at sign-out, or as soon as the server rejects it.
class US_UTIL_EXTERN US_DirectoryProvider : public US_PasswordProvider
{
   public:
      static constexpr int Lifetime = 12 * 3600;

      //! \brief Sent to log in, where the server ignores the person's UltraScan
      //! password for these accounts. The network password is only ever used
      //! to log in. read(Secret::Person) gives a different, unguessable value
      //! for the procedures that write one.
      static QString       noPersonPassword();

      //! \param segment  The shared segment's name; empty means this user's
      //! \param lifetime Seconds the password is held
      explicit US_DirectoryProvider( const QString& segment = QString(), int lifetime = Lifetime );

      bool                     signIn( IUS_Prompt& prompt ) override;
      bool                     signInTo( const QStringList& profile, IUS_Prompt& prompt ) override;
      bool                     signOut() override;
      std::unique_ptr<IUS_DB2> connect( const QStringList& profile ) override;
      QString                  signingLabel() const override;
      US_SigningResult         reconfirm( const QString& reason, const QString& secret, IUS_Prompt& prompt ) override;
      bool                     read( Secret which, const QStringList& profile, QString& value, QString& error ) override;
      bool write( QStringList& profile, const QString& database, const QString& person, QString& error ) override;

   private:
      bool            profileCredentials( const QStringList& profile, QString& database, QString& person, QString& error ) override;
      QMutex          mutex; //!< Guards held and problem, released before prompting or connecting.
      QString         signedOwner;
      US_SharedSecret held;
      int             lifetime;
      QString         problem; //!< Why there is no password to connect with
};

#endif
