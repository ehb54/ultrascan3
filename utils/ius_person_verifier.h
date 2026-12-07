//! \file ius_person_verifier.h
#ifndef IUS_PERSON_VERIFIER_H
#define IUS_PERSON_VERIFIER_H

#include <QString>

#include "ius_authentication_provider.h"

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

//! \brief Checks a credential the person enters now, as a signature or audited
//! action needs. Being signed in, or having unlocked the master password, is
//! not enough. The answer applies to this call only: it is no token, and it
//! says nothing about what was reviewed.
class IUS_PersonVerifier
{
   public:
      virtual ~IUS_PersonVerifier() = default;

      //! \param actor  The signed-in person who must be the one confirming
      //! \param secret What they entered; it is not kept
      virtual US_PersonConfirmation confirm( const US_AuthenticationResult& actor, const QString& secret ) = 0;
};

#endif
