//! \file us_session_token_provider.h
#ifndef US_SESSION_TOKEN_PROVIDER_H
#define US_SESSION_TOKEN_PROVIDER_H

#include <QMutex>
#include <QPointer>
#include <QSharedPointer>
#include <QTimer>

#include "us_password_provider.h"
#include "us_shared_secret.h"

//! \brief The shared database login, with a short-lived session token where the
//! person's password goes. It needs the session procedures of us3_sql.
//!
//! The person's password is used to start a session. The token is cached in
//! shared memory, so the person's other programs use the same session without
//! it. While a program runs, its session is renewed; one nobody renews ends
//! after the idle time, and every session ends after twelve hours.
class US_UTIL_EXTERN US_SessionTokenProvider : public US_PasswordProvider
{
   public:
      //! \param credentials Where the passwords come from, e.g. the master
      //! password or keychain provider
      //! \param idle        Seconds a session lasts without being renewed
      //! \param cache       The shared segment's name; empty means this user's
      explicit US_SessionTokenProvider( QSharedPointer<US_PasswordProvider> credentials,
                                        int                                 idle  = 3600,
                                        const QString&                      cache = QString() );

      ~US_SessionTokenProvider() override;

      QString                  unavailableReason() const override;
      bool                     signOut() override;
      bool                     signIn( IUS_Prompt& prompt ) override;
      std::unique_ptr<IUS_DB2> connect( const QStringList& profile ) override;
      US_SigningResult         reconfirm( const QString& reason, const QString& secret, IUS_Prompt& prompt ) override;
      bool                     editable() const override;
      bool                     read( Secret which, const QStringList& profile, QString& value, QString& error ) override;
      bool    write( QStringList& profile, const QString& database, const QString& person, QString& error ) override;

      //! \brief Put off the idle end of the session last connected with. Runs on
      //! a timer in programs with an event loop.
      void    renew();

      //! \brief The token the last connection used or started, or empty. For tests.
      QString currentToken() const;

   private:
      QSharedPointer<US_PasswordProvider> credentials;
      int                                 idle;
      mutable QMutex                      mutex;
      mutable US_SharedSecret             cache;
      QString                             owner; //!< Server, database and person last connected
      QStringList                         connected_profile;
      bool                                renewing = false;
      QPointer<QTimer>                    renewal;

      void                                start_renewing();
      //! A connection using the cached session, or nothing
      std::unique_ptr<IUS_DB2> held_connection( const QStringList& profile, const QString& token, bool* rejected = nullptr );
};

#endif
