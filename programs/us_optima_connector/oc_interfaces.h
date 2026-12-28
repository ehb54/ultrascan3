//! \file oc_interfaces.h
//! The seams of the Optima connector: persistence, the native database, the TLS link,
//! submission, scan reading, the live feed and the clock. Adapters implement them over
//! US_DB2, Qt SQL, US_LinkSsl and US_XpnData; tests implement them with fakes.
#ifndef OC_INTERFACES_H
#define OC_INTERFACES_H

#include "oc_types.h"

namespace US_OptimaConnector
{
   //! Time source
   class Clock
   {
      public:
         virtual ~Clock() = default;
         virtual QDateTime now() const = 0;
   };

   //! The system clock in UTC
   class SystemClock : public Clock
   {
      public:
         QDateTime now() const override { return QDateTime::currentDateTimeUtc(); }
   };

   //! Whether the optima plugin may act for the instance now
   class PluginAvailability
   {
      public:
         virtual ~PluginAvailability() = default;
         //! False with the reason when it is not installed, enabled and licensed
         virtual bool available( QString& reason ) = 0;
   };

   //! The instance's persistence procedures (us3_optima_procs.sql), called as the service account
   class OperationStore
   {
      public:
         virtual ~OperationStore() = default;

         //! Whether the LIMS connection is usable; reconnects when not
         virtual bool        ensureConnected( QString& error ) = 0;

         //! PENDING submit, stop and skip operations of the instrument, oldest first (planned optima_operation_queue)
         virtual bool        queue( int instrumentId, QStringList& operationIds, QString& error ) = 0;
         //! optima_operation_recover
         virtual StoreResult recover() = 0;
         //! optima_operation_claim
         virtual StoreResult claim( const QString& worker, const QString& operationId, int leaseSeconds ) = 0;
         //! optima_operation_lease renew
         virtual StoreResult renew( const Lease& lease, int leaseSeconds ) = 0;
         //! optima_operation_lease release
         virtual StoreResult release( const Lease& lease ) = 0;
         //! optima_operation_get
         virtual bool        operation( const QString& operationId, Operation& op, QString& error ) = 0;
         //! optima_command_current for an instrument; found false when no command holds the slot
         virtual bool        commandCurrent( int instrumentId, Operation& op, bool& found, QString& error ) = 0;
         //! optima_operation_dispatch; observedRun 0 and observedStage -1 pass null
         virtual StoreResult dispatch( const Lease& lease, int observedRun, int observedStage ) = 0;
         //! optima_command_outcome; empty strings pass null. An UNCERTAIN command needs no lease.
         virtual StoreResult commandOutcome( const Lease& lease, const QString& transport, const QString& note,
                                             const QString& observed, const QJsonObject& evidence ) = 0;
         //! optima_operation_finish
         virtual StoreResult finish( const Lease& lease, const QString& state, const QJsonObject& evidence ) = 0;
         //! optima_command_audit
         virtual StoreResult audit( const QString& operationId ) = 0;
         //! optima_run_bind, acting for the operator; runId 0 passes null
         virtual StoreResult bind( int actorId, const QString& operationId, int autoflowId, int experimentId, int runId,
                                   bool select ) = 0;
         //! The reviewed input of a submission (planned optima_reviewed_input_get)
         virtual bool        reviewedInput( const QString& operationId, ReviewedInput& input, QString& error ) = 0;
         //! The instrument's bindings of runs not yet past LIVE_UPDATE (planned optima_run_bindings)
         virtual bool        bindings( int instrumentId, QList<Binding>& list, QString& error ) = 0;
         //! optima_observation_record; runId 0 records the instrument
         virtual StoreResult observation( int instrumentId, int runId, const QString& channel, bool ok,
                                          const QString& reason, const QJsonObject& snapshot ) = 0;
   };

   //! Creates the LIMS run (autoflow record) of a committed submission
   class RunRecordWriter
   {
      public:
         virtual ~RunRecordWriter() = default;
         //! The new autoflow ID; false with \p error when it was not created
         virtual bool createRun( const Operation& op, const ReviewedInput& input, const SubmitOutcome& submitted,
                                 int& autoflowId, QString& error ) = 0;
   };

   //! Reads of the instrument's PostgreSQL database
   class NativeDb
   {
      public:
         virtual ~NativeDb() = default;
         //! Opens or checks the connection
         virtual bool ensureConnected( QString& error ) = 0;
         //! The runs of a native experiment, by RunId
         virtual bool runsForExperiment( int experimentId, QList<NativeRun>& runs, QString& error ) = 0;
         //! One run; found false when it does not exist
         virtual bool run( int runId, NativeRun& run, bool& found, QString& error ) = 0;
         //! The instrument's newest run (largest RunId) whatever its status, runId 0 when none
         virtual bool currentRun( NativeRun& run, QString& error ) = 0;
   };

   //! The certificate-authenticated TLS session with the instrument
   class CommandLink
   {
      public:
         virtual ~CommandLink() = default;
         //! Connects when not connected; false with \p reason when there is no verified session
         virtual bool        ensureConnected( QString& reason ) = 0;
         //! Whether a verified session is open now
         virtual bool        isVerified() const = 0;
         //! The newest status message
         virtual Heartbeat   heartbeat() const = 0;
         //! Writes one line; never retried
         virtual WriteResult writeLine( const QByteArray& line, int timeoutMs ) = 0;
         //! Drops the session
         virtual void        disconnect() = 0;
   };

   //! Writes a reviewed submission to the Optima database, reconciled by the job's marker. Each call
   //! holds a PostgreSQL advisory lock on the marker for its transaction.
   class Submitter
   {
      public:
         virtual ~Submitter() = default;
         //! Whether the instrument database can be reached now
         virtual bool          ready( QString& error ) = 0;
         //! Searches for the marker; none: inserts the rows with the marker in Comments and commits (CREATED);
         //! one: FOUND; several: AMBIGUOUS; refused: REJECTED; answer lost: UNKNOWN
         virtual SubmitOutcome submitMarked( const ReviewedInput& input, const QString& marker ) = 0;
         //! Searches only: FOUND, NOT_FOUND, AMBIGUOUS or UNKNOWN
         virtual SubmitOutcome findMarked( const QString& marker ) = 0;
         //! The protocol details of this input as experiment \p experimentId, without writing
         virtual bool          describe( const ReviewedInput& input, int experimentId, SubmitOutcome& outcome,
                                         QString& error ) = 0;
   };

   //! A fresh observation of a run for a command decision
   class ObservationSource
   {
      public:
         virtual ~ObservationSource() = default;
         virtual Observation observe( int runId ) = 0;
   };

   //! Reads a run's scans as the desktop builds them (US_XpnData)
   class ScanReader
   {
      public:
         virtual ~ScanReader() = default;
         virtual bool read( int runId, ScanSet& scans, QString& error ) = 0;
   };

   //! One status series point
   struct SystemPoint
   {
      int       seq{ 0 };
      QDateTime observedAt;
      double    elapsedS{ 0.0 };
      double    instrumentS{ 0.0 };
      double    rpm{ 0.0 };
      double    temperature{ 0.0 };
      double    vacuum{ 0.0 };
   };

   //! Where the live feed of a run is published for the plugin's reader
   class FeedSink
   {
      public:
         virtual ~FeedSink() = default;
         //! Starts a new epoch: earlier data of the run no longer applies
         virtual bool startEpoch( int autoflowId, const QString& epoch, QString& error ) = 0;
         //! A triple's radius grid (once per epoch)
         virtual bool writeRadius( int autoflowId, const QString& epoch, const QString& runType, const QString& triple,
                                   const QVector<double>& radius, QString& error ) = 0;
         //! Scan records with their sequence numbers, appended
         virtual bool appendScans( int autoflowId, const QString& epoch, const QString& runType, const QString& triple,
                                   const QList<QJsonObject>& scans, QString& error ) = 0;
         //! Status points, appended
         virtual bool appendSystem( int autoflowId, const QString& epoch, const QList<QJsonObject>& points,
                                    QString& error ) = 0;
         //! Replaces the run's head
         virtual bool writeHead( int autoflowId, const QJsonObject& head, QString& error ) = 0;
   };
}

#endif
