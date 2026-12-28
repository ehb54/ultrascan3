//! \file oc_adapters.h
//! Adapters of the connector's seams over UltraScan classes: US_LinkSsl (TLS), Qt SQL (the
//! Optima PostgreSQL reads), US_XpnData (scans) and US_DB2 (the LIMS procedures).
#ifndef OC_ADAPTERS_H
#define OC_ADAPTERS_H

#include "oc_config.h"
#include "oc_interfaces.h"

#include <QSqlDatabase>
#include <memory>

class Link;
class US_DB2;

namespace US_OptimaConnector
{
   //! CommandLink over a verifying US_LinkSsl
   class TlsLink : public CommandLink
   {
      public:
         TlsLink( const TlsEndpoint& endpoint, int connectTimeoutMs );
         ~TlsLink() override;

         bool        ensureConnected( QString& reason ) override;
         bool        isVerified() const override;
         Heartbeat   heartbeat() const override;
         WriteResult writeLine( const QByteArray& line, int timeoutMs ) override;
         void        disconnect() override;

      private:
         TlsEndpoint           endpoint;
         int                   timeoutMs;
         std::unique_ptr<Link> link;
   };

   //! NativeDb over a Qt PostgreSQL connection to the instrument database
   class NativePg : public NativeDb
   {
      public:
         NativePg( const DbEndpoint& endpoint, const QString& connectionName );
         ~NativePg() override;

         bool ensureConnected( QString& error ) override;
         bool runsForExperiment( int experimentId, QList<NativeRun>& runs, QString& error ) override;
         bool run( int runId, NativeRun& run, bool& found, QString& error ) override;
         bool currentRun( NativeRun& run, QString& error ) override;

         //! The open connection, for the submission adapter
         QSqlDatabase database() const;

      private:
         bool select( const QString& where, const QVariantList& args, QList<NativeRun>& runs, QString& error );

         DbEndpoint endpoint;
         QString    name;
   };

   //! ScanReader over US_XpnData: the desktop's import and raw data build
   class XpnScanReader : public ScanReader
   {
      public:
         explicit XpnScanReader( const DbEndpoint& endpoint );
         bool read( int runId, ScanSet& scans, QString& error ) override;

      private:
         DbEndpoint endpoint;
         QString    password; //!< Taken when the scan-order connection was last opened
   };

   //! OperationStore over US_DB2, signed in as the plugin's service person. It also creates the
   //! LIMS run of a committed submission (planned optima_run_create).
   class LimsStore : public OperationStore, public RunRecordWriter
   {
      public:
         explicit LimsStore( const InstanceConfig& instance );
         ~LimsStore() override;

         bool        ensureConnected( QString& error ) override;
         bool        queue( int instrumentId, QStringList& operationIds, QString& error ) override;
         StoreResult recover() override;
         StoreResult claim( const QString& worker, const QString& operationId, int leaseSeconds ) override;
         StoreResult renew( const Lease& lease, int leaseSeconds ) override;
         StoreResult release( const Lease& lease ) override;
         bool        operation( const QString& operationId, Operation& op, QString& error ) override;
         bool        commandCurrent( int instrumentId, Operation& op, bool& found, QString& error ) override;
         StoreResult dispatch( const Lease& lease, int observedRun, int observedStage ) override;
         StoreResult commandOutcome( const Lease& lease, const QString& transport, const QString& note,
                                     const QString& observed, const QJsonObject& evidence ) override;
         StoreResult finish( const Lease& lease, const QString& state, const QJsonObject& evidence ) override;
         StoreResult audit( const QString& operationId ) override;
         StoreResult bind( int actorId, const QString& operationId, int autoflowId, int experimentId, int runId,
                           bool select ) override;
         bool        reviewedInput( const QString& operationId, ReviewedInput& input, QString& error ) override;
         bool        bindings( int instrumentId, QList<Binding>& list, QString& error ) override;
         StoreResult observation( int instrumentId, int runId, const QString& channel, bool ok, const QString& reason,
                                  const QJsonObject& snapshot ) override;

         bool        createRun( const Operation& op, const ReviewedInput& input, const SubmitOutcome& submitted,
                                int& autoflowId, QString& error ) override;

         //! Fills the instrument's name, Optima database address and login, and TLS address from its record
         bool        instrumentRecord( InstrumentConfig& instrument, QString& error );

         //! Rows of the last call, as strings; NULL as a null QString
         static QStringList row( US_DB2* db, int columns );

      private:
         StoreResult call( const QStringList& args, int columns, QStringList& first );
         StoreResult operationResult( const QStringList& args );
         bool        operationRow( const QStringList& cols, Operation& op ) const;

         InstanceConfig          instance;
         std::unique_ptr<US_DB2> db;
         bool                    broken{ true };
   };
}

#endif
