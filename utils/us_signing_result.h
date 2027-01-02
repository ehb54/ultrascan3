//! \file us_signing_result.h
#ifndef US_SIGNING_RESULT_H
#define US_SIGNING_RESULT_H

#include <QString>

//! \brief Whether a sign-off was confirmed.
class US_SigningResult
{
   public:
      enum class Status
      {
         Confirmed,  //!< The signer proved it
         Refused,    //!< The proof was wrong, or this person may not sign
         Unavailable //!< It could not be checked
      };

      static US_SigningResult confirmed( const QString& method )
      {
         return { Status::Confirmed, method, QString() };
      }
      static US_SigningResult refused( const QString& message )
      {
         return { Status::Refused, QString(), message };
      }
      static US_SigningResult unavailable( const QString& message )
      {
         return { Status::Unavailable, QString(), message };
      }

      Status status() const
      {
         return outcome;
      }
      bool isConfirmed() const
      {
         return outcome == Status::Confirmed;
      }
      //! \brief How it was confirmed, e.g. "master-password"; else empty.
      QString method() const
      {
         return how;
      }
      QString message() const
      {
         return reason;
      }

   private:
      US_SigningResult( Status status, const QString& method, const QString& message ) :
          outcome( status ),
          how( method ),
          reason( message )
      {
      }

      Status  outcome;
      QString how;
      QString reason;
};

#endif
