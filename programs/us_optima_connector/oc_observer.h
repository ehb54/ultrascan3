//! \file oc_observer.h
//! Observes one instrument: connection health, the current run and stage, run discovery for
//! submitted experiments, and the live feed of each bound run (LIVE-CONTRACT.md).
#ifndef OC_OBSERVER_H
#define OC_OBSERVER_H

#include "oc_config.h"
#include "oc_health.h"
#include "oc_interfaces.h"

#include <QHash>
#include <QSet>
#include <QJsonArray>

namespace US_OptimaConnector
{
   //! Who and what the observer works for
   struct InstrumentContext
   {
      QString instance;
      QString instanceIdFile; //!< The plugin host's instance-id file; its ID names the instance in the live feed
      int     instrumentId{ 0 };
      QString instrumentName;
      Timing  timing;
      qint64  startedMs{ 0 }; //!< Process start, part of every epoch
      QString workerId;        //!< This process's lease owner ID
   };

   class Observer : public ObservationSource
   {
      public:
         Observer( const InstrumentContext& context, OperationStore* store, NativeDb* native, CommandLink* link,
                   ScanReader* scans, FeedSink* feed, Clock* clock );

         //! One observation pass
         void          tick();
         //! A fresh observation of a run for a command decision: reads the database now
         Observation   observe( int runId ) override;
         //! Connection health (db, tls)
         const HealthTracker& health() const { return healthState; }
         //! The newest heartbeat
         Heartbeat     heartbeat() const;
         //! Runs being followed
         QList<int>    followedRuns() const { return feeds.keys(); }
         //! Snapshots written to optimaObservation, for tests and the status file
         QJsonObject   lastInstrumentSnapshot( const QString& channel ) const;

         //! The db snapshot of an instrument or run row (README "Observation snapshot")
         static QJsonObject dbSnapshot( const NativeRun& run, const QDateTime& at, int scanRows = -1 );
         //! The tls snapshot
         static QJsonObject tlsSnapshot( const Heartbeat& hb );
         //! A heartbeat string as a number, or null
         static QJsonValue  number( const QString& text );

      private:
         //! The plugin host's instance ID, read once the file exists; the configured name until then
         QString instanceId();

         struct TripleState
         {
            QString             runType;
            QString             key;
            QVector<double>     radius;
            QList<QPair<int, int>> keys;   //!< (stage, scan) of each published scan
            double              ymin{ 0.0 };
            double              ymax{ 0.0 };
            bool                hasExtent{ false };
         };

         struct RunFeed
         {
            Binding                     binding;
            NativeRun                   run;
            QString                     epoch;
            int                         epochCounter{ 0 };
            QHash<QString, TripleState> triples;     //!< By "<runType>|<key>"
            QList<OpticsScans>          layout;      //!< Optics and triples for the head
            int                         scanRows{ 0 };
            QList<QJsonObject>          system;      //!< Every status point of the run
            QDateTime                   lastPointHb;
            QDateTime                   lastScanRead;
            QDateTime                   lastRecord;
            QString                     progress;
            bool                        ended{ false };
            bool                        finalRead{ false };
            QString                     readError;
         };

         void checkDb( const QDateTime& now );
         void checkTls( const QDateTime& now );
         void recordInstrument( const QDateTime& now, bool force );
         void followBindings( const QDateTime& now );
         void discoverRun( const Binding& binding, const QDateTime& now );
         void followRun( RunFeed& feed, const QDateTime& now );
         void newEpoch( RunFeed& feed );
         bool readScans( RunFeed& feed, const QDateTime& now );
         void appendPoint( RunFeed& feed, const Heartbeat& hb, const QDateTime& now );
         void writeHead( RunFeed& feed, const QDateTime& now );
         void recordRun( RunFeed& feed, const QDateTime& now, bool force );
         QJsonObject controls( const RunFeed& feed, const QDateTime& now ) const;
         QJsonObject scanJson( const ScanRecord& scan, int seq ) const;
         bool heartbeatFresh( const QDateTime& now ) const;

         InstrumentContext ctx;

         QString instanceIdCache;
         OperationStore*   store;
         NativeDb*         native;
         CommandLink*      link;
         ScanReader*       scanReader;
         FeedSink*         feedSink;
         Clock*            clock;

         HealthTracker     healthState;
         NativeRun         current;           //!< The instrument's newest run at the last read
         QDateTime         currentAt;
         QDateTime         lastConnectTry;
         QDateTime         lastInstrumentRecord;
         QDateTime         lastBindings;
         QJsonObject       lastDb;
         QJsonObject       lastTls;
         QMap<int, RunFeed> feeds;             //!< By autoflow ID
         QHash<int, QString> bindProblems;     //!< By autoflow ID
         QHash<int, QSet<int>> boundRuns;      //!< Native runs this process has bound, by autoflow ID
   };
}

#endif
