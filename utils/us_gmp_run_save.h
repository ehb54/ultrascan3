//! \file us_gmp_run_save.h
#ifndef US_GMP_RUN_SAVE_H
#define US_GMP_RUN_SAVE_H

#include "ius_db2.h"
#include "us_extern.h"

//! GMP run creation and the failed-run reset: one atomic call when the server has it, otherwise the
//! separate procedures, stopping at the first one that fails. No window or local file is used.
class US_UTIL_EXTERN US_GmpRunSave
{
   public:
      //! The contract version this class speaks.
      static constexpr int contractVersion = 1;

      //! Which implementation a server supports.
      enum Mode
      {
         Atomic, //!< The server offers the operation at this contract version.
         Legacy  //!< The separate procedures; also the answer when the capability check fails.
      };

      //! One operation and contract version pair of gmp_run_capabilities.
      using Operation = QPair<QString, int>;

      static constexpr const char* createOperation = "save_gmp_run";
      static constexpr const char* resetOperation  = "reset_gmp_run";

      //! Atomic only for outcome OK and the named operation at this contract version.
      static Mode                  modeFromCapabilities( bool                    queried,
                                                         const QString&          outcome,
                                                         const QList<Operation>& operations,
                                                         const QString&          operation );

      //! Asks gmp_run_capabilities; a missing procedure or a failed call gives Legacy.
      static Mode                  chooseMode( IUS_DB2* db, const QString& operation );

      //! Where a new run comes from.
      enum Variant
      {
         Instrument, //!< Submitted to an instrument.
         DataDisk,   //!< Created from a data disk.
         ProtDev     //!< A protocol development run made from a finished run.
      };

      //! The e-signature record of a GMP run; the lists are JSON array text.
      struct Review
      {
            QString name, operators, reviewers, approvers, smes, log;
      };

      //! What the caller supplies for a new run.
      struct CreateRequest
      {
            Variant                variant{ Instrument };
            QMap<QString, QString> details; //!< The protocol details the run is built from.
            bool                   hasReview{ false };
            Review                 review;
            QString                statusJson;     //!< The first status record's JSON, with a review.
            QString                abdeType;       //!< SWL or MWL, for an ABDE run with a review.
            int                    historyID{ 0 }; //!< The finished run a ProtDev run was made from.
      };

      //! What the caller supplies for a reset.
      struct ResetRequest
      {
            int        autoflowID{ 0 };
            int        intensityID{ 0 }; //!< Zero or less when the run has none.
            int        statusID{ 0 };
            int        failedID{ 0 };
            QList<int> analysisIDs;
            QList<int> reportIDs;
            QString    expectedStatus; //!< The status the run was read at; empty for no check.
      };

      //! Result of either operation; the text carries no record contents.
      struct Result
      {
            QString outcome; //!< The database's outcome name, STEP_FAILED, or why nothing was sent.
            int     autoflowID{ 0 };
            int     reviewID{ 0 };
            int     statusID{ 0 };
            QString currentStatus; //!< For a reset: the run's status.
            QString step;          //!< For STEP_FAILED: the procedure that failed.
            QString detail;
            bool    atomic{ false };

            bool    stored() const
            {
               return outcome == QLatin1String( "SAVED" ) || outcome == QLatin1String( "REPLAYED" );
            }
      };

      //! The message for a result.
      struct Report
      {
            bool    stored{ false };
            QString title;
            QString text;
      };

      //! Remembers the key of the last request, so a repeat of the same request is sent under the same key.
      class US_UTIL_EXTERN KeyMemory
      {
         public:
            //! The remembered key when \p payload is the one last asked about, otherwise a new key.
            QString keyFor( const QString& payload );

         private:
            QString    key;
            QByteArray digest;
      };

      //! The JSON payload of save_gmp_run.
      static QString       createPayload( const CreateRequest& request );

      //! The payload without the log, whose timestamp changes between attempts; the text a request key is kept for.
      static QString       keyPayload( const CreateRequest& request );

      //! The request for \p variant built from the protocol details; a ProtDev run continues the run named by autoflowID.
      static CreateRequest requestFor( Variant variant, const QMap<QString, QString>& details );

      //! Writes the new run's IDs into \p details when \p result is stored, otherwise leaves them unchanged.
      static void          recordResult( const Result& result, QMap<QString, QString>& details );

      //! The JSON payload of reset_gmp_run.
      static QString       resetPayload( const ResetRequest& request );

      //! Creates the run with save_gmp_run. A new request key when \p requestKey is empty.
      static Result        createAtomic( IUS_DB2* db, const CreateRequest& request, const QString& requestKey );

      //! Creates the run with the separate procedures, stopping at the first failure.
      static Result        createLegacy( IUS_DB2* db, const CreateRequest& request );

      //! Resets the run with reset_gmp_run.
      static Result        resetAtomic( IUS_DB2* db, const ResetRequest& request, const QString& requestKey );

      //! Resets the run with the separate procedures, stopping at the first failure.
      static Result        resetLegacy( IUS_DB2* db, const ResetRequest& request );

      //! Chooses the mode and creates the run.
      static Result        create( IUS_DB2* db, const CreateRequest& request, const QString& requestKey );

      //! Chooses the mode and resets the run.
      static Result        reset( IUS_DB2* db, const ResetRequest& request, const QString& requestKey );

      //! The message for a create or reset result.
      static Report        reportForResult( const Result& result, bool isReset );
};
#endif
