//! \file us_directory_provider.h
#ifndef US_DIRECTORY_PROVIDER_H
#define US_DIRECTORY_PROVIDER_H

#include <QMutex>

#include "us_password_provider.h"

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

//! \brief Each person logs in to the database as themselves with their server
//! account password, which the server checks through PAM, against a directory
//! such as Active Directory or the server's own accounts. Nothing secret is
//! saved: the password is asked for, held in this program's memory, and wiped
//! after twelve hours, at sign-out, or as soon as the server rejects it.
class US_UTIL_EXTERN US_DirectoryProvider : public US_PasswordProvider
{
   public:
      static constexpr int Lifetime = 12 * 3600;

      //! \brief Sent to log in, where the server ignores the person's UltraScan
      //! password for these accounts. The server account password is only ever used
      //! to log in. read(Secret::Person) gives a different, unguessable value
      //! for the procedures that write one.
      static QString       noPersonPassword();

      //! \param lifetime Seconds the password is held
      explicit US_DirectoryProvider( int lifetime = Lifetime );

      bool                     signIn( IUS_Prompt& prompt ) override;
      bool                     signInTo( const QStringList& profile, IUS_Prompt& prompt ) override;
      bool                     signOut() override;
      QString                  signInProblem() override;
      std::unique_ptr<IUS_DB2> connect( const QStringList& profile ) override;
      QString                  signingLabel() const override;
      US_SigningResult         reconfirm( const QString& reason, const QString& secret, IUS_Prompt& prompt ) override;
      bool                     read( Secret which, const QStringList& profile, QString& value, QString& error ) override;
      void                     forgetSessionSecret( const QStringList& profile ) override;
      bool                     logsInAsPerson() const override;
      bool write( QStringList& profile, const QString& database, const QString& person, QString& error ) override;
      //! The site's desktop account: the server account password only starts the session.
      bool sessionLogin( const QStringList& profile, QString& user, QString& password, QString& error ) override;

      //! \brief Use this desktop account instead of the site setting. For tests.
      void setDesktopAccount( const QString& user, const QString& password );

   protected:
      //! \brief Log in to the profile's database with this password.
      //! \param rejected Set when the server refused the password itself
      virtual bool login( const QStringList& profile, const QString& password, QString& error, bool& rejected );

      //! \brief Whether a password is in memory, expired or not.
      bool         holdsPassword();

   private:
      //! \brief The password this program signed in with, for one owner.
      struct Held
      {
            QString owner;
            QString value;
            qint64  expires = 0;

            ~Held();
            //! The owner's password; one whose time is up is wiped.
            QString load( const QString& who );
            void    save( const QString& who, const QString& password, int seconds );
            //! Wipes the password. Given an expected value, clears only that
            //! one, and empties the caller's copy first so no copy outlives it.
            void    clear( const QString& who, QString* expected = nullptr );
            void    wipe();
      };

      bool    profileCredentials( const QStringList& profile, QString& database, QString& person, QString& error ) override;
      QMutex  mutex; //!< Guards held and problem, released before prompting or connecting.
      //! Whether the person closed the last password prompt.
      bool    declined = false;
      QString signedOwner;
      Held    held;
      int     lifetime;
      QString problem;      //!< Why there is no password to connect with
      QString desktop_user; //!< Set by tests; else the site setting
      QString desktop_password;
};

#endif
