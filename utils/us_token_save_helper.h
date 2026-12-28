//! \file us_token_save_helper.h
#ifndef US_TOKEN_SAVE_HELPER_H
#define US_TOKEN_SAVE_HELPER_H

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>

#include "ius_db2.h"
#include "us_extern.h"

//! \brief One-shot headless save with a person's session token: connect once with
//! the configured database login and the token, check who the connection is, run the
//! save on that connection, and exit. No password path, prompt, shared cache or
//! renewal; a token the server refuses is an authentication failure.
//!
//! Request, read from standard input only: one JSON object,
//! {"person_guid": "<uuid>", "token": "<session token>"}.
//!
//! Configuration, trusted and per instance: a JSON file,
//! {"profile": [10 strings in US_Settings::defaultDB() order],
//!  "database_password_file": "<path, readable by its owner only>",
//!  "instance": "<optional host[:port]/database to expect>"}.
class US_UTIL_EXTERN US_TokenSaveHelper
{
   public:
      //! Process exit codes.
      enum ExitCode
      {
         Ok                   = 0,
         Usage                = 2, //!< Configuration missing or unusable
         BadInput             = 3, //!< The request on standard input is malformed
         AuthenticationFailed = 4, //!< The token or person was refused
         DatabaseUnavailable  = 5, //!< No connection, for a reason other than refusal
         IdentityMismatch     = 6, //!< Connected as another person or instance
         SaveFailed           = 7  //!< The save reported an error
      };

      struct Request
      {
            QString personGuid;
            QString token;
            QString requestKey;       //!< The save request's key (a GUID); the token proves who, the key identifies the save
            QString expectedRevision; //!< Empty for a create (sent as SQL NULL)
            QString payload;          //!< The solution save payload, a JSON object, passed through unchanged
      };

      struct Config
      {
            QStringList profile;          //!< A database profile; its person fields are not used
            QString     databasePassword; //!< The database login's password
            QString     instance;         //!< Expected instance; empty means host/database of the profile
      };

      struct Outcome
      {
            int     exitCode = Ok;
            QString message; //!< Never contains the token or a password
      };

      //! A connection made with the database password and the token as person credential.
      using Connector = std::function<
         std::unique_ptr<IUS_DB2>( const QStringList& profile, const QString& databasePassword, const QString& token )>;
      //! The save, given the authenticated connection; returns 0 or an IUS_DB2 status, and sets error.
      using Save = std::function<int( IUS_DB2& db, QString& error )>;

      static bool      parseRequest( const QByteArray& input, Request& request, QString& error );
      static bool      loadConfig( const QString& path, Config& config, QString& error );
      //! The connector using US_DB2::connectProfile.
      static Connector usDb2Connector();
      //! Calls save_solution on the authenticated connection with the request's key, revision and payload.
      //! On a stored result (SAVED or REPLAYED) returns 0; otherwise SaveFailed text is set in error.
      //! resultJson is one JSON object: outcome, solution_id, solution_guid, revision.
      static int       saveSolution( IUS_DB2& db, const Request& request, QString& resultJson, QString& error );
      static Outcome   run( const Config& config, const Request& request, const Connector& connector, const Save& save );
};

#endif
