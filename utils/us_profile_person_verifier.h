//! \file us_profile_person_verifier.h
#ifndef US_PROFILE_PERSON_VERIFIER_H
#define US_PROFILE_PERSON_VERIFIER_H

#include <QString>
#include <functional>

#include "ius_db2.h"
#include "ius_person_verifier.h"
#include "us_extern.h"

//! \brief Confirms the saved profile's person against the database.
//!
//! The server checks a person's UltraScan password, except for a PAM account:
//! there it ignores that password and trusts the database login. So each
//! confirmation first logs in with a random person password. If the server
//! accepts it, the account is PAM and the secret is checked as the database
//! password; if the server rejects the password, the secret is checked as the
//! person password. Any other answer decides nothing.
class US_UTIL_EXTERN US_ProfilePersonVerifier : public IUS_PersonVerifier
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
      //! \param masterKey Decrypts the saved database password
      static US_ProfilePersonVerifier forDefaultProfile( const QString& masterKey );

      US_PersonConfirmation           confirm( const US_AuthenticationResult& actor, const QString& secret ) override;

   private:
      Connect connect;
      QString saved_password;
};

#endif
