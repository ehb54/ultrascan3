//! \file ius_token_store.h
#ifndef IUS_TOKEN_STORE_H
#define IUS_TOKEN_STORE_H

#include <QString>

//! \brief Where a person's sign-in session is kept, so the programs they run
//! use one session without each asking for a password.
//!
//! An entry belongs to one owner: the server, database and person signed in.
//! It holds the session token and what the program needs beside it to log in
//! to the database: the master password for the master password method, and
//! nothing for a server account. For a server without sessions an entry holds
//! the master password with no token, so the person's programs still sign in
//! once. Only US_Session and its providers use it.
class IUS_TokenStore
{
   public:
      struct Entry
      {
            QString token;       //!< The session token, sent in place of the person's password; empty without a session
            QString secret;      //!< What the program needs beside the token: the master password, or nothing
            qint64  expires = 0; //!< Seconds since the epoch, as the server gave them
            //! Whether the entry holds no session (it may still hold a secret)
            bool    isEmpty() const
            {
               return token.isEmpty();
            }
      };

      virtual ~IUS_TokenStore() = default;

      //! \brief The owner's entry, or an empty one if there is none or it has
      //! expired. An expired entry is removed.
      //! \return False if the store cannot be used, with the reason in error
      virtual bool load( const QString& owner, Entry& entry, QString& error ) = 0;

      //! \brief Keep the owner's entry, replacing theirs.
      virtual bool save( const QString& owner, const Entry& entry, QString& error ) = 0;

      //! \brief Remove the owner's entry if it still holds this token, so a
      //! newer session another program started is kept. An empty expected
      //! token removes any entry.
      virtual bool clear( const QString& owner, const QString& expected, QString& error ) = 0;

      //! \brief Remove every entry.
      virtual bool clearAll( QString& error ) = 0;
};

#endif
