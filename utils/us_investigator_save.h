//! \file us_investigator_save.h
#ifndef US_INVESTIGATOR_SAVE_H
#define US_INVESTIGATOR_SAVE_H

#include "us_extern.h"
#include "ius_db2.h"

//! Save the contact fields of one investigator (a people row) without windows or settings.
//! Credentials, user level and account flags are never part of this save.
class US_UTIL_EXTERN US_InvestigatorSave
{
   public:
      //! Outcome of a save, from the database's outcome names.
      enum Status
      {
         Saved,            //!< The fields were written.
         Replayed,         //!< The same request was saved before; nothing was written again.
         NotPermitted,     //!< Bad credentials, or not the person and not an administrator.
         InvalidRequest,   //!< The request is malformed or a field is too long.
         NotFound,         //!< No person with that GUID.
         StaleRevision,    //!< The person changed since the revision that was read.
         DuplicateEmail,   //!< Another person has this email.
         KeyConflict,      //!< The request key was used for other contents.
         Unsupported,      //!< The database does not support this contract version or entry.
         TransactionOpen,  //!< A transaction is open; the standalone save refuses to run in it.
         DbFailed          //!< The database failed; nothing was kept.
      };

      //! The contact fields, by column name: fname, lname, address, city, state, zip, phone, email, organization.
      typedef QMap<QString, QString> Fields;

      //! What the caller supplies. Only the fields in the map are changed.
      struct Request
      {
            QString personGuid;                //!< The investigator to save.
            Fields  fields;                    //!< The new values of the fields to change.
            qulonglong expectedRevision{ 0 };  //!< The revision the caller read.
            QString requestKey;                //!< A new GUID for each user action; reuse it only to retry.
            int     actorID{ 0 };              //!< The signed-in person.
            int     actorLevel{ 0 };           //!< The signed-in person's user level.
            int     targetID{ 0 };             //!< The investigator's person ID.
      };

      //! Result of a save.
      struct Result
      {
            Status     status{ InvalidRequest };
            qulonglong revision{ 0 };          //!< The stored revision when Saved or Replayed.
            QString    error;                  //!< Carries no record contents.
      };

      //! One investigator as the database returns it.
      struct Person
      {
            Fields     fields;
            int        personID{ 0 };
            qulonglong revision{ 0 };
            bool       editable{ false };      //!< The signed-in person may save this investigator.
      };

      //! The contract version this class speaks.
      static constexpr int contractVersion = 1;

      //! The widest each field may be, as the database columns allow.
      static int maxLength( const QString& field );

      //! The desktop and the database let a person edit only their own record, and an administrator edit any.
      //! \return An empty string when allowed, otherwise the reason.
      static QString checkAuthority( int actorID, int actorLevel, int targetID );

      //! Known fields only, none blank (the desktop requires every field), none beyond its width.
      //! \return An empty string when valid, otherwise the reason.
      static QString validate( const Fields& fields );

      //! The JSON payload of the save call.
      static QString payload( const QString& personGuid, const Fields& fields );

      //! Map the database's outcome name to a status.
      static Status statusFromOutcome( const QString& outcome );

      //! Validate, check authority, and call save_investigator on an open connection. The call owns
      //! its transaction, so it must not run inside one.
      //! \param guid The signed-in person's GUID, as the connection was opened with.
      //! \param credential The password or session token the connection was opened with.
      static Result save( IUS_DB2* db, const QString& guid, const QString& credential, const Request& request );

      //! Read one investigator and the revision a save should expect, with get_investigator.
      static Status read( IUS_DB2* db, const QString& guid, const QString& credential,
                          const QString& personGuid, Person& person, QString* error = nullptr );
};
#endif
