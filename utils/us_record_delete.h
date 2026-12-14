//! \file us_record_delete.h
#ifndef US_RECORD_DELETE_H
#define US_RECORD_DELETE_H

#include "ius_db2.h"
#include "us_extern.h"

#include <QList>
#include <QPair>
#include <QString>

//! The atomic delete of a solution, buffer, analyte, project, model, noise file, run protocol or analysis profile, or the legacy procedure when the server lacks it.
class US_UTIL_EXTERN US_RecordDelete
{
   public:
      //! The kind of record to delete.
      enum Kind
      {
         Solution,
         Buffer,
         Analyte,
         Model,
         Noise,
         Protocol, //!< A run protocol; its analysis profile is not touched.
         Aprofile, //!< An analysis profile with its reports and items.
         Project
      };

      //! Outcome of a delete, from the database's outcome names.
      enum Status
      {
         Deleted,        //!< DELETED: the record and its dependent rows were removed.
         Replayed,       //!< REPLAYED: the same request was deleted before; nothing was removed again.
         NotPermitted,   //!< NOT_PERMITTED: bad credentials, or no authority over the record.
         InvalidRequest, //!< INVALID_PAYLOAD, or a request that failed validation before it was sent.
         NotFound,       //!< NOT_FOUND: the record does not exist.
         InUse, //!< IN_USE: an experiment, protocol, solution or GMP run still uses the record, or a GMP run produced the model.
         StaleRevision,   //!< STALE_REVISION: the record changed since the revision that was read.
         KeyConflict,     //!< KEY_CONFLICT: the request key was used for other contents or by another person.
         Unsupported,     //!< INCOMPATIBLE_CONTRACT: the database does not support this contract version.
         TransactionLost, //!< TRANSACTION_LOST: the database ended the caller's whole transaction.
         DbFailed         //!< WRITE_FAILED, a failed call or an unknown outcome; nothing was kept.
      };

      //! What the caller supplies.
      struct Request
      {
            Kind       kind{ Solution };
            int        id{ 0 };               //!< The record ID.
            qulonglong expectedRevision{ 0 }; //!< The revision read when the record was selected.
            QString    requestKey;            //!< A GUID to retry a request under; a new one when empty.
      };

      //! Result of a delete; the error text carries no record contents.
      struct Result
      {
            Status     status{ InvalidRequest };
            QString    outcome;       //!< The database's outcome name, or the reason nothing was sent.
            int        id{ 0 };       //!< Set for Deleted and Replayed.
            qulonglong revision{ 0 }; //!< The revision the deleted record had, for Deleted and Replayed.
            QString    error;

            //! True when the record is gone: Deleted or Replayed
            bool       deleted() const
            {
               return status == Deleted || status == Replayed;
            }
      };

      //! The contract version this class speaks.
      static constexpr int contractVersion = 1;

      //! Which delete a server supports.
      enum Mode
      {
         Atomic, //!< The server offers the atomic delete of this kind at this contract version.
         Legacy  //!< The older procedure; also the answer when the capability check fails.
      };

      //! One operation and contract version pair of delete_atomic_capabilities.
      using Operation = QPair<QString, int>;

      //! The database operation of a kind, such as delete_buffer_atomic.
      static QString operationName( Kind kind );

      //! The legacy procedure of a kind, such as delete_buffer.
      static QString legacyName( Kind kind );

      //! The capabilities procedure that lists a kind's operation.
      static QString capabilityProcedure( Kind kind );

      //! The decision from the capability answer: Atomic only for outcome OK and this kind's operation at this contract version.
      static Mode    modeFromCapabilities( bool queried, const QString& outcome, const QList<Operation>& operations, Kind kind );

      //! Asks the kind's capabilities procedure; a missing procedure or a failed call gives Legacy.
      static Mode    chooseMode( IUS_DB2* db, Kind kind );

      //! What a delete is based on, read when the record is selected.
      struct Base
      {
            bool       valid{ false };
            Kind       kind{ Solution };
            int        id{ 0 };
            qulonglong revision{ 0 };
      };

      //! Reads the revision of a stored record; not valid on a legacy server or when a read fails.
      static Base   readBase( IUS_DB2* db, Kind kind, int id );

      //! Reads the revision to expect, with get_solution_revision, get_buffer_revision, get_analyte_revision, get_project_revision, get_model_revision,
      //! get_noise_revision (a noise file's revision is its model's), get_protocol_revision or get_aprofile_revision.
      //! \return Deleted when read, otherwise NotFound, NotPermitted or DbFailed
      static Status readRevision( IUS_DB2* db, Kind kind, int id, qulonglong& revision, QString* error = nullptr );

      //! What the desktop panels show after a delete.
      struct Report
      {
            enum Outcome
            {
               Removed,
               Refused, //!< In use, stale, not found or not permitted: the record is kept or already gone.
               Failed
            };
            Outcome outcome{ Failed };
            bool    inUse{ false };   //!< The record is in use.
            bool    deleted{ false }; //!< The record is gone.
            QString title;
            QString text;                           //!< Empty when there is nothing to show.
            int     legacyCode{ IUS_DB2::DBERROR }; //!< The IUS_DB2 status that describes the outcome.
      };

      //! The message for a legacy delete result code.
      static Report reportForLegacyCode( Kind kind, int code, const QString& error );

      //! The message for an atomic delete result.
      static Report reportForResult( Kind kind, const Result& result );

      //! The desktop delete: atomic or legacy as the server allows; \p base is read now when null or not valid for this record.
      static Report deleteForDesktop( IUS_DB2*       db,
                                      Kind           kind,
                                      int            id,
                                      const Base*    base       = nullptr,
                                      const QString& requestKey = QString() );

      //! Map the database's outcome name to a status. An unknown name is DbFailed.
      static Status statusFromOutcome( const QString& outcome );

      //! Validates, then deletes through the kind's atomic procedure on an open authenticated connection.
      static Result remove( IUS_DB2* db, const Request& request );
};
#endif
