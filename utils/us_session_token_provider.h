//! \file us_session_token_provider.h
#ifndef US_SESSION_TOKEN_PROVIDER_H
#define US_SESSION_TOKEN_PROVIDER_H

#include <QMutex>
#include <QPointer>
#include <QSharedPointer>
#include <QTimer>

#include "ius_token_store.h"
#include "us_password_provider.h"

//! \brief Signs in once with a password and then connects with a session token
//! in its place. Needs the session procedures of us3_sql; an older server is
//! connected to with the password, as before.
//!
//! The password provider says where passwords come from: the master password,
//! a keychain, or the person's server account (PAM). Sign-in starts a session
//! on the server, which returns how long it lasts. The token, with what another
//! program needs to connect, goes in the token store, so the person's other
//! programs use the same session without asking. While a program runs it
//! renews the session; one nobody renews ends after the idle time.
class US_UTIL_EXTERN US_SessionTokenProvider : public US_PasswordProvider
{
   public:
      static constexpr int Idle = 3600;

      //! \param credentials Where the passwords come from
      //! \param store       Where sessions are kept; null means the token file
      //! \param idle        Seconds a session lasts without being renewed
      explicit US_SessionTokenProvider( QSharedPointer<US_PasswordProvider> credentials,
                                        QSharedPointer<IUS_TokenStore>      store = {},
                                        int                                 idle  = Idle );

      ~US_SessionTokenProvider() override;

      QString                  unavailableReason() const override;
      bool                     signIn( IUS_Prompt& prompt ) override;
      bool                     signInTo( const QStringList& profile, IUS_Prompt& prompt ) override;
      QString                  signInProblem() override;
      bool                     signInForSetup( const QStringList& profile, IUS_Prompt& prompt ) override;
      bool                     testProfile( const QStringList& profile,
                                            const QString&     database,
                                            const QString&     person,
                                            QString&           guid,
                                            QString&           error ) override;
      bool                     signOut() override;
      bool                     release() override;
      std::unique_ptr<IUS_DB2> connect( const QStringList& profile ) override;
      QString                  signingLabel() const override;
      QString                  signingUnavailableReason() override;
      US_SigningResult         reconfirm( const QString& reason, const QString& secret, IUS_Prompt& prompt ) override;
      bool                     editable() const override;
      bool                     read( Secret which, const QStringList& profile, QString& value, QString& error ) override;
      bool write( QStringList& profile, const QString& database, const QString& person, QString& error ) override;

      //! \brief Where the passwords come from.
      QSharedPointer<US_PasswordProvider> credentialProvider() const;

      //! \brief Put off the idle end of the session last connected with. Runs
      //! on a timer in programs with an event loop.
      void                                renew();

      //! \brief The token the last connection used or started, or empty. For tests.
      QString                             currentToken() const;

   protected:
      //! \brief A new connection that logs in with a session token, or nothing. Tests replace it.
      //! \param refused Set when the server refused the token itself
      virtual std::unique_ptr<IUS_DB2> tokenConnection( const QStringList& login,
                                                        const QString&     password,
                                                        const QString&     token,
                                                        QString&           error,
                                                        bool&              refused );

   private:
      QSharedPointer<US_PasswordProvider> credentials;
      QSharedPointer<IUS_TokenStore>      shared;   //!< The person's other programs see it
      QSharedPointer<IUS_TokenStore>      private_; //!< Used instead when the shared store cannot be
      int                                 idle;
      mutable QMutex                      mutex;
      QString                             owner; //!< Server, database and person last connected
      QStringList                         connected_profile;
      QStringList                         signed_profile;                 //!< The profile last signed in to
      QString                             setup_session;                  //!< The owner whose session a setup test uses
      QString                             last_token;                     //!< The session this program last used
      bool                                using_sessions = false;         //!< The server has sessions
      QString                             without_sessions;               //!< The owner whose server has none
      bool                                shared_without_session = false; //!< Shared a sign-in to it
      bool                                renewing               = false;
      bool                                sign_in_failed         = false; //!< The password provider refused the last sign-in
      QPointer<QTimer>                    renewal;

      //! The store to use, after noting why the shared one cannot be.
      IUS_TokenStore&                     store();
      bool                                load( const QString& owner, IUS_TokenStore::Entry& entry, QString& error );
      void                                start_renewing();
      //! \brief Keep this program's sign-in to a server without sessions, with no
      //! token, so the person's other programs connect without asking.
      void                                share_without_session( const QStringList& profile );
      //! Whether this program signs in with a session, as far as it knows
      bool                                sessionsInUse() const;
      //! A PAM person's signature: their own login, and a grant for the session
      US_SigningResult                    confirmPam( const QStringList& profile, const QString& secret );
      //! After the session ended: forgets what this program holds, so the next sign-in asks
      std::unique_ptr<IUS_DB2>            ended( const QStringList& profile, const QString& token );
      //! Seconds the session has left, as the server says, or 0
      qint64                              seconds_left( IUS_DB2& db, const QStringList& profile, const QString& token );
      //! A connection with the session token, or nothing; refused says the server refused the token
      std::unique_ptr<IUS_DB2>            held_connection( const QStringList& profile,
                                                           const QString&     token,
                                                           bool*              refused = nullptr,
                                                           QString*           why     = nullptr );
};

#endif
