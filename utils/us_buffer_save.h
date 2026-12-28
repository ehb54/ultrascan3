//! \file us_buffer_save.h
#ifndef US_BUFFER_SAVE_H
#define US_BUFFER_SAVE_H

#include "ius_db2.h"
#include "us_buffer.h"
#include "us_extern.h"

//! The atomic buffer save: validates, builds the request and calls save_buffer.
//! Spectra and local files are not touched.
class US_UTIL_EXTERN US_BufferSave
{
   public:
      //! Outcome of a save, from the database's outcome names.
      enum Status
      {
         Saved,               //!< SAVED: the buffer was written.
         Replayed,            //!< REPLAYED: the same request was saved before; nothing was written again.
         Unchanged,           //!< An edit that changes nothing; nothing was sent.
         NotPermitted,        //!< NOT_PERMITTED: bad credentials, or no authority over the buffer or owner.
         InvalidRequest,      //!< INVALID_PAYLOAD, or a request that failed validation before it was sent.
         NotFound,            //!< NOT_FOUND: the buffer to edit does not exist.
         DuplicateGuid,       //!< DUPLICATE_GUID: a create with the GUID of an existing buffer.
         StaleRevision,       //!< STALE_REVISION: the buffer changed since the revision that was read.
         KeyConflict,         //!< KEY_CONFLICT: the request key was used for other contents or by another person.
         ComponentNotFound,   //!< COMPONENT_NOT_FOUND: a buffer component ID does not exist.
         Unsupported,         //!< INCOMPATIBLE_CONTRACT: the database does not support this contract version.
         TransactionOpen,     //!< TRANSACTION_ACTIVE: the standalone save refuses to run inside a transaction.
         TransactionRequired, //!< TRANSACTION_REQUIRED: the import entry needs the caller's transaction.
         TransactionLost,     //!< TRANSACTION_LOST: the database ended the caller's whole transaction.
         DbFailed             //!< WRITE_FAILED, a failed call or an unknown outcome; nothing was kept.
      };

      //! What the caller supplies.
      struct Request
      {
            US_Buffer        buffer;                //!< The buffer to store, with the full component list and concentrations.
            int              ownerID{ 0 };          //!< The person who owns the buffer; for an edit, the current owner.
            bool             isPrivate{ true };     //!< Private or public.
            const US_Buffer* stored{ nullptr };     //!< The buffer as last read, for an edit; null for a create.
            bool             storedPrivate{ true }; //!< The stored privacy, for an edit.
            qulonglong       expectedRevision{ 0 }; //!< The revision the edit is based on; unused for a create.
            QString          requestKey;            //!< A GUID to retry a request under; a new one when empty.
            bool             inImport{ false };     //!< Save inside the caller's open transaction (save_buffer_in_import).
      };

      //! Result of a save; the error text carries no record contents.
      struct Result
      {
            Status     status{ InvalidRequest };
            QString    outcome;       //!< The database's outcome name, or the reason nothing was sent.
            int        bufferID{ 0 }; //!< Set for Saved and Replayed.
            QString    bufferGUID;    //!< Set for Saved and Replayed.
            qulonglong revision{ 0 }; //!< The buffer's revision, for Saved and Replayed.
            QString    error;

            //! True when the buffer is stored: Saved or Replayed
            bool       stored() const
            {
               return status == Saved || status == Replayed;
            }
      };

      //! The contract version this class speaks.
      static constexpr int contractVersion = 1;

      //! Which save a server supports.
      enum Mode
      {
         Atomic, //!< The server offers save_buffer at this contract version.
         Legacy  //!< The older procedures; also the answer when the capability check fails.
      };

      //! One operation and contract version pair of buffer_save_capabilities.
      using Operation = QPair<QString, int>;

      //! The decision from the capability answer: Atomic only for outcome OK and save_buffer at this contract version.
      static Mode modeFromCapabilities( bool queried, const QString& outcome, const QList<Operation>& operations );

      //! Asks buffer_save_capabilities; a missing procedure or a failed call gives Legacy.
      static Mode chooseMode( IUS_DB2* db );

      //! Atomic only for outcome OK and save_buffer_in_import at this contract version.
      static Mode modeFromImportCapabilities( bool queried, const QString& outcome, const QList<Operation>& operations );

      //! Asks buffer_save_capabilities for the in-import entry; a missing procedure or a failed call gives Legacy.
      static Mode chooseImportMode( IUS_DB2* db );

      //! What an edit is based on, read when the buffer is loaded.
      struct Base
      {
            bool       valid{ false };
            int        ownerID{ 0 };
            bool       isPrivate{ true };
            qulonglong revision{ 0 };
      };

      //! Reads the owner, privacy and revision of a stored buffer; not valid on a legacy server or when a read fails.
      static Base readBase( IUS_DB2* db, int bufferID );

      //! What the desktop panels show after a save.
      struct Report
      {
            bool    stored{ false };  //!< The database holds the buffer.
            bool    warning{ false }; //!< Show as a warning, not an error; set with a stored buffer or an unchanged one.
            QString title;
            QString text; //!< Empty when there is nothing to show.
      };

      //! The message for a legacy saveToDB result code.
      static Report  reportForLegacyCode( int code, const QString& error );

      //! The message for an atomic save result.
      static Report  reportForResult( const Result& result );

      //! The desktop save: atomic or legacy as the server allows, then the spectrum and the local copy.
      //! A new buffer is saved private for the investigator in the settings.
      //! \p inImport saves in the caller's open transaction when the server has the in-import entry.
      static Report  saveForDesktop( IUS_DB2*         db,
                                     US_Buffer&       buffer,
                                     const US_Buffer* original,
                                     Base*            base,
                                     const QString&   requestKey = QString(),
                                     bool             inImport   = false );

      //! Map the database's outcome name to a status. An unknown name is DbFailed.
      static Status  statusFromOutcome( const QString& outcome );

      //! The rules the New Buffer and Edit panels apply; empty when the request passes, otherwise the reason.
      static QString validate( const Request& request );

      //! Builds the request JSON: a create carries every field, an edit only what differs from the stored buffer.
      //! \p changed is false for an edit that changes nothing; \p error is set when the buffer cannot be sent.
      static QString buildPayload( const Request& request, bool& changed, QString& error );

      //! Validates, then saves through save_buffer; an edit that changes nothing is not sent.
      static Result  save( IUS_DB2* db, const Request& request );

      //! Reads the revision an edit should expect with get_buffer_revision.
      static Status  readRevision( IUS_DB2* db, int bufferID, qulonglong& revision, QString* error = nullptr );
};
#endif
