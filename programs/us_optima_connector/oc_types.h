//! \file oc_types.h
//! Values passed between the Optima connector's executors and its adapters.
#ifndef OC_TYPES_H
#define OC_TYPES_H

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

namespace US_OptimaConnector
{
   //! Operation kinds of optimaOperation.kind
   enum class OpKind
   {
      Unknown,
      Submit,
      Stop,
      Skip,
      Handoff
   };

   OpKind  kindFromString( const QString& kind );
   QString kindToString( OpKind kind );

   //! One operation as optima_operation_get gives it
   struct Operation
   {
      QString     id;
      OpKind      kind{ OpKind::Unknown };
      int         instrumentId{ 0 };
      int         autoflowId{ 0 };     //!< 0 when none
      int         expectedRunId{ 0 };  //!< 0 when none
      int         expectedStage{ -1 }; //!< -1 when none
      int         actorId{ 0 };
      QString     reason;
      QString     state;               //!< PENDING, DISPATCHED, DONE, FAILED, UNCERTAIN, REFUSED
      QString     outcome;
      int         attempts{ 0 };
      QDateTime   createdAt;
      QDateTime   dispatchedAt;
      QString     transport;           //!< Command outcome: DELIVERED, NOT_DELIVERED, UNCERTAIN or empty
      QString     observed;            //!< Command outcome: APPLIED, NOT_APPLIED, INDETERMINATE or empty
      bool        uncertain{ false };
      bool        inFlight{ false };
      QJsonObject evidence;
   };

   //! A worker's hold on an operation
   struct Lease
   {
      QString   operationId;
      QString   worker;
      int       generation{ -1 };
      QDateTime expires;
      bool      valid() const { return generation >= 0; }
   };

   //! The result row of a persistence procedure
   struct StoreResult
   {
      QString   outcome;   //!< Empty when the call itself failed
      QString   error;
      QString   state;     //!< The operation's state after the call
      int       generation{ -1 };
      QDateTime leaseExpires;
      int       count1{ 0 }; //!< Procedure-specific counts (recover: released)
      int       count2{ 0 }; //!< (recover: uncertain)
      int       auditStatusId{ 0 };

      bool callFailed() const { return outcome.isEmpty(); }
      bool saved() const { return outcome == "SAVED"; }
      bool accepted() const { return outcome == "SAVED" || outcome == "REPLAYED" || outcome == "OK"; }
   };

   //! The frozen reviewed input of a submission
   struct ReviewedInput
   {
      int        inputId{ 0 };
      int        protocolId{ 0 };
      QString    protocolGuid;
      qulonglong protocolRevision{ 0 };
      QString    inputSha256;
      QByteArray input;
   };

   //! A workflow bound to a native experiment, with its selected run when there is one
   struct Binding
   {
      int       bindingId{ 0 };
      int       autoflowId{ 0 };
      QString   operationId;
      int       instrumentId{ 0 };
      int       experimentId{ 0 };
      int       runId{ 0 };          //!< 0 while waiting for the instrument
      bool      selected{ false };
      int       actorId{ 0 };        //!< The submitting operator
      QString   autoflowStatus;      //!< autoflow.status
      QString   runName;             //!< autoflow.runName
      QString   protocolName;
      int       durationS{ 0 };
      QDateTime runStarted;
      bool      gmp{ true };
      QString   expectedCellChannels;
      QString   expectedTriples;
   };

   //! One ExperimentRun row
   struct NativeRun
   {
      int     runId{ 0 };
      int     experimentId{ 0 };
      int     runStatus{ -1 };       //!< 2 acquiring, 5 complete, 0 aborted
      QString experimentName;
   };

   //! The last TLS status message
   struct Heartbeat
   {
      QDateTime receivedAt;
      QString   elapsed;
      QString   omega2t;
      QString   rpm;
      QString   temperature;
      QString   vacuum;
      int       stage{ -1 };
      int       stages{ -1 };
      QString   runningScan;
      QString   totalScans;
      bool      valid() const { return receivedAt.isValid(); }
   };

   //! What is known of the instrument and one run at an instant
   struct Observation
   {
      QDateTime observedAt;         //!< The older of the database read and the heartbeat
      QDateTime dbAt;
      QDateTime tlsAt;
      int       runId{ 0 };         //!< The run asked about
      int       runStatus{ -1 };    //!< Its RunStatus, -1 unknown
      int       currentRunId{ 0 };  //!< The instrument's newest run, 0 none
      int       currentStatus{ -1 }; //!< Its RunStatus
      int       stage{ -1 };
      int       stages{ -1 };
      QString   source;
      bool      valid() const { return observedAt.isValid(); }
      QJsonObject toJson() const;
   };

   //! One scan of one triple
   struct ScanRecord
   {
      int             stage{ 0 };
      int             scan{ 0 };
      double          timeS{ 0.0 };
      double          rpm{ 0.0 };
      double          temperature{ 0.0 };
      double          omega2t{ 0.0 };
      double          wavelength{ 0.0 };
      QVector<double> values;
   };

   //! The scans of one cell/channel/wavelength
   struct TripleScans
   {
      int               cell{ 0 };
      QString           channel;
      int               wavelength{ 0 };
      QVector<double>   radius;
      QList<ScanRecord> scans;
      QString key() const;          //!< "c/ch/w"
      QString sortKey() const;      //!< "c / ch / w", the desktop's order
   };

   //! The scans of one optical system
   struct OpticsScans
   {
      QString            name;      //!< Absorbance, Interference, Fluorescence, Wavelength
      QString            runType;   //!< RI, IP, FI, WI
      QList<TripleScans> triples;
   };

   //! Everything read from the scan tables of a run
   struct ScanSet
   {
      QList<OpticsScans> optics;
      int                rows{ 0 };  //!< Scan rows read
   };

   //! The result of writing a command line on the TLS connection
   struct WriteResult
   {
      enum Status
      {
         NotSent,     //!< Nothing can have reached the instrument
         Delivered,   //!< All bytes written to a verified connection and flushed
         Uncertain    //!< Timeout, disconnect during the write or a transport error
      };
      Status  status{ NotSent };
      QString note;
   };

   //! A submission's result
   //! A marked submission's outcome (SUBMISSION.md reconciliation rule)
   struct SubmitOutcome
   {
      enum Status
      {
         Created,    //!< No experiment carried the marker; one was inserted and committed
         Found,      //!< Exactly one experiment carries the marker; nothing was written
         NotFound,   //!< A search found no experiment with the marker
         Ambiguous,  //!< Several experiments carry the marker; a person decides
         Rejected,   //!< The input or the insert was refused; the transaction rolled back
         Unknown     //!< The answer was lost; something may have committed
      };
      Status                 status{ Unknown };
      int                    experimentId{ 0 };
      QList<int>             candidates;   //!< Ambiguous: every experiment with the marker
      QMap<QString, QString> details;
      QString                error;

      static QString name( Status status );
   };

   //! The job's marker: "lims:" and 32 lowercase hex digits
   bool    validMarker( const QString& marker );
   //! The Comments suffix that carries \p marker
   QString markerSuffix( const QString& marker );

   struct ChannelHealth
   {
      bool      ok{ false };
      QString   reason;
      QDateTime lastAttempt;
      QDateTime lastSuccess;
      QDateTime degradedSince;
   };

   //! ISO-8601 UTC with seconds, or null
   QString isoUtc( const QDateTime& when );
}

#endif
