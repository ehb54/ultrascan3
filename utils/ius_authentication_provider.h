//! \file ius_authentication_provider.h
#ifndef IUS_AUTHENTICATION_PROVIDER_H
#define IUS_AUTHENTICATION_PROVIDER_H

#include <QString>

//! \brief Who is signed in, or why that could not be established.
//! Only an authenticated result carries an actor: the others have an empty
//! instance, person ID 0 and user level 0.
class US_AuthenticationResult
{
   public:
      enum class Status
      {
         Authenticated, //!< The person is verified
         Cancelled,     //!< The person declined to sign in
         Refused,       //!< The institution rejected the person
         Unavailable    //!< The identity could not be established
      };

      //! \brief A verified person.
      //! Without an instance and a positive person ID there is no actor, and
      //! the result is Unavailable.
      //! \param instance  Stable identity of the institution's installation
      //! \param personID  The UltraScan person
      //! \param userLevel The person's verified account level
      static US_AuthenticationResult authenticated( const QString& instance, int personID, int userLevel )
      {
         if ( instance.isEmpty() || personID <= 0 )
         {
            return unavailable( QStringLiteral( "The signed-in person could not be identified." ) );
         }
         US_AuthenticationResult result( Status::Authenticated, QString() );
         result.instance_id = instance;
         result.person_id   = personID;
         result.user_level  = userLevel;
         return result;
      }
      static US_AuthenticationResult cancelled( const QString& message )
      {
         return { Status::Cancelled, message };
      }
      static US_AuthenticationResult refused( const QString& message )
      {
         return { Status::Refused, message };
      }
      static US_AuthenticationResult unavailable( const QString& message )
      {
         return { Status::Unavailable, message };
      }

      Status status() const
      {
         return outcome;
      }
      bool isAuthenticated() const
      {
         return outcome == Status::Authenticated;
      }
      QString instance() const
      {
         return instance_id;
      }
      int personID() const
      {
         return person_id;
      }
      int userLevel() const
      {
         return user_level;
      }
      //! \brief Why there is no actor, for the person; empty when authenticated.
      QString message() const
      {
         return reason;
      }

   private:
      US_AuthenticationResult( Status status, const QString& message ) : outcome( status ), reason( message )
      {
      }

      Status  outcome;
      QString reason;
      QString instance_id;
      int     person_id  = 0;
      int     user_level = 0;
};

//! \brief Establishes who is signed in to the desktop, so callers need not
//! know how. Connections stay with IUS_DBProvider.
class IUS_AuthenticationProvider
{
   public:
      virtual ~IUS_AuthenticationProvider() = default;

      //! \brief Establish or resolve the signed-in session.
      //! Callers ask for each protected action and keep no earlier answer.
      //! This is ordinary identity, not the fresh confirmation a signature needs.
      virtual US_AuthenticationResult resolveSession() = 0;
};

#endif
