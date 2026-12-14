//! \file us_model_save.h
#ifndef US_MODEL_SAVE_H
#define US_MODEL_SAVE_H

#include "ius_db2.h"
#include "us_extern.h"

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>

//! The atomic save of a model or a noise file: builds the request and calls save_model or save_noise.
class US_UTIL_EXTERN US_ModelSave
{
   public:
      //! The kind of record to save.
      enum Kind
      {
         Model,
         Noise
      };

      //! Outcome of a save, from the database's outcome names.
      enum Status
      {
         Saved,           //!< SAVED: the record was written.
         Replayed,        //!< REPLAYED: the same request was saved before; nothing was written again.
         NotPermitted,    //!< NOT_PERMITTED: bad credentials, or no authority over the model.
         InvalidRequest,  //!< INVALID_PAYLOAD, or a request that failed validation before it was sent.
         NotFound,        //!< NOT_FOUND: the model or noise file does not exist.
         DuplicateGuid,   //!< DUPLICATE_GUID: a create with the GUID of an existing record.
         StaleRevision,   //!< STALE_REVISION: the model changed since the revision that was read.
         KeyConflict,     //!< KEY_CONFLICT: the request key was used for other contents or by another person.
         Unsupported,     //!< INCOMPATIBLE_CONTRACT: the database does not support this contract version.
         TransactionLost, //!< TRANSACTION_LOST: the database ended the caller's whole transaction.
         DbFailed         //!< WRITE_FAILED, a failed call or an unknown outcome; nothing was kept.
      };

      //! A model to store: a create when \c create is set, otherwise an edit of the stored model with this GUID.
      struct ModelRequest
      {
            QString    guid;
            int        ownerID{ 0 }; //!< The owner of a new model; unused for an edit.
            QString    editGUID;     //!< The edit the model was fitted to; may be empty.
            QString    description;
            QByteArray xml;
            double     variance{ 0.0 };
            double     meniscus{ 0.0 };
            bool       create{ true };
            qulonglong expectedRevision{ 0 }; //!< The revision the edit is based on; unused for a create.
            QString    requestKey;            //!< A GUID to retry a request under; a new one when empty.
      };

      //! A noise file to store under a model, found by GUID when it has one and by ID otherwise.
      struct NoiseRequest
      {
            QString    guid;
            int        modelID{ 0 };
            QString    modelGUID;
            int        editID{ 0 }; //!< 0 or an ID the caller may not use stores the unassigned edit.
            QString    noiseType;   //!< ri_noise or ti_noise.
            QString    description;
            QByteArray xml;
            bool       create{ true };
            qulonglong expectedRevision{ 0 }; //!< The model's revision for an edit; unused for a create.
            QString    requestKey;
      };

      //! Result of a save; the error text carries no record contents.
      struct Result
      {
            Status     status{ InvalidRequest };
            QString    outcome;       //!< The database's outcome name, or the reason nothing was sent.
            int        id{ 0 };       //!< The model or noise ID, for Saved and Replayed.
            QString    guid;          //!< The record's GUID, for Saved and Replayed.
            qulonglong revision{ 0 }; //!< The model's revision after the save, for Saved and Replayed.
            QString    error;

            //! True when the record is stored: Saved or Replayed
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
         Atomic, //!< The server offers the kind's save at this contract version.
         Legacy  //!< The older procedures; also the answer when the capability check fails.
      };

      //! One operation and contract version pair of model_save_capabilities.
      using Operation = QPair<QString, int>;

      //! The database operation of a kind: save_model or save_noise.
      static QString operationName( Kind kind );

      //! Atomic only for outcome OK and this kind's operation at this contract version.
      static Mode    modeFromCapabilities( bool queried, const QString& outcome, const QList<Operation>& operations, Kind kind );

      //! Asks model_save_capabilities; a missing procedure or a failed call gives Legacy.
      static Mode    chooseMode( IUS_DB2* db, Kind kind );

      //! Map the database's outcome name to a status. An unknown name is DbFailed.
      static Status  statusFromOutcome( const QString& outcome );

      //! The rules the database applies, checked before anything is sent; empty when the request passes.
      static QString validate( const ModelRequest& request );
      static QString validate( const NoiseRequest& request );

      //! The request JSON; empty when validate() refuses.
      static QString buildPayload( const ModelRequest& request );
      static QString buildPayload( const NoiseRequest& request );

      //! Validates, then saves through save_model.
      static Result  save( IUS_DB2* db, const ModelRequest& request );

      //! Validates, then saves through save_noise.
      static Result  save( IUS_DB2* db, const NoiseRequest& request );

      //! Reads the revision an edit should expect, with get_model_revision or get_noise_revision.
      //! \return Saved when read, otherwise NotFound, NotPermitted or DbFailed
      static Status  readRevision( IUS_DB2* db, Kind kind, int id, qulonglong& revision, QString* error = nullptr );

      //! The IUS_DB2 status the callers of the legacy write return for a result.
      static int     legacyStatus( const Result& result );

      //! A short reason for the panels' messages; empty for a stored record.
      static QString reasonFor( Kind kind, const Result& result );
};
#endif
