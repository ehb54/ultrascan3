//! \file us_profile_person_verifier.h
#ifndef US_PROFILE_PERSON_VERIFIER_H
#define US_PROFILE_PERSON_VERIFIER_H

#include <QString>
#include <functional>

#include "ius_db2.h"
#include "us_authentication_result.h"
#include "us_extern.h"

//! \brief Whether the signed-in person just proved who they are.
class US_PersonConfirmation
{
   public:
      enum class Status
      {
         Confirmed,  //!< The secret is the signed-in person's own
         Refused,    //!< It is not, or the person may not confirm
         Unavailable //!< It could not be checked
      };
      enum class Method
      {
         None,     //!< Not confirmed
         Password, //!< The person's UltraScan password
         Pam       //!< The password the server checks through PAM
      };

      static US_PersonConfirmation confirmed( Method method )
      {
         return { Status::Confirmed, method, QString() };
      }
      static US_PersonConfirmation refused( const QString& message )
      {
         return { Status::Refused, Method::None, message };
      }
      static US_PersonConfirmation unavailable( const QString& message )
      {
         return { Status::Unavailable, Method::None, message };
      }

      Status status() const
      {
         return outcome;
      }
      bool isConfirmed() const
      {
         return outcome == Status::Confirmed;
      }
      Method method() const
      {
         return how;
      }
      //! \brief Why it was not confirmed, for the person; empty when it was.
      QString message() const
      {
         return reason;
      }

   private:
      US_PersonConfirmation( Status status, Method method, const QString& message ) :
          outcome( status ),
          how( method ),
          reason( message )
      {
      }

      Status  outcome;
      Method  how;
      QString reason;
};

//! \brief Checks a credential the saved profile's person enters now, against the
//! database. Being signed in, or having unlocked the master password, is not
//! enough. The answer applies to this call only: it is no token, and it says
//! nothing about what was reviewed.
//!
//! The server checks a person's UltraScan password, except for a PAM account:
//! there it ignores that password and trusts the database login. So each
//! confirmation first logs in with a random person password. If the server
//! accepts it, the account is PAM and the secret is checked as the database
//! password; if the server says the password is wrong, the secret is checked as
//! the person password. Any other answer decides nothing, and the secret is not
//! sent.
class US_UTIL_EXTERN US_ProfilePersonVerifier
{
   public:
      //! \brief What one login to the profile's database found.
      struct Login
      {
            bool    connected = false;                  //!< The database login succeeded
            int     status    = IUS_DB2::NOT_CONNECTED; //!< OK when the person was accepted
            QString instance;                           //!< The installation reached
            int     personID = 0;                       //!< The accepted person
            QString error;                              //!< Why not
      };
      //! \brief Logs in afresh as the profile's account and person with these
      //! passwords.
      using Connect = std::function<Login( const QString& databasePassword, const QString& personPassword )>;

      //! \param connect          How to log in
      //! \param databasePassword The profile's saved database password
      US_ProfilePersonVerifier( Connect connect, const QString& databasePassword );

      //! \brief For the default database profile.
      //! \param databasePassword Its database password; empty answers Unavailable
      static US_ProfilePersonVerifier forDefaultProfile( const QString& databasePassword );

      //! \param actor  The signed-in person who must be the one confirming
      //! \param secret What they entered; it is not kept
      US_PersonConfirmation           confirm( const US_AuthenticationResult& actor, const QString& secret );

   private:
      Connect connect;
      QString saved_password;
};

#endif
