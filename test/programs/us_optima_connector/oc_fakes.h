//! \file oc_fakes.h
//! Test doubles of the connector's seams. FakeStore follows the state rules of
//! us3_optima_procs.sql (claim, lease, recover, dispatch, command outcome, finish).
#ifndef OC_FAKES_H
#define OC_FAKES_H

#include "oc_interfaces.h"

#include <QJsonArray>
#include <QMap>
#include <QSet>
#include <QTimeZone>
#include <QUuid>
#include <functional>

namespace US_OptimaConnector
{
   class FakeClock : public Clock
   {
      public:
         QDateTime t{ QDateTime( QDate( 2026, 12, 12 ), QTime( 10, 0, 0 ), QTimeZone::UTC ) };
         QDateTime now() const override { return t; }
         void      advance( int secs ) { t = t.addSecs( secs ); }
   };

   class FakeGate : public PluginAvailability
   {
      public:
         bool    ok{ true };
         QString reason{ "the optima plugin is not enabled for this instance" };
         bool    available( QString& why ) override
         {
            why = ok ? QString() : reason;
            return ok;
         }
   };

   class FakeStore : public OperationStore, public RunRecordWriter
   {
      public:
         struct Row
         {
            Operation   op;
            QString     leaseOwner;
            int         generation{ 0 };
            QDateTime   leaseExpires;
            bool        hasOutcome{ false };
            QString     transport;
            QString     transportNote;
            QString     observed;
            QJsonObject observedEvidence;
            bool        uncertain{ false };
            int         audits{ 0 };
         };

         explicit FakeStore( Clock* clock ) : clock( clock ) {}

         Clock*                         clock;
         QMap<QString, Row>             rows;
         QStringList                    order;
         QStringList                    calls;           //!< Method names in call order
         QSet<QString>                  failOnce;        //!< Methods whose next call fails as a lost connection
         bool                           connected{ true };
         QMap<QString, ReviewedInput>   inputs;
         QList<Binding>                 bindingList;
         QString                        bindOutcome{ "SAVED" };
         QList<QVariantList>            bindCalls;       //!< actor, op, autoflow, experiment, run, select
         QMap<QString, QJsonObject>     lastSnapshot;    //!< "<run>|<channel>"
         QMap<QString, bool>            lastOk;
         QMap<QString, QString>         lastReason;
         int                            observationCalls{ 0 };
         int                            nextAutoflow{ 900 };
         bool                           createRunFails{ false };
         QList<int>                     createdFor;      //!< Experiment IDs runs were created for
         QList<QMap<QString, QString>>  createdDetails;  //!< details_json of each run creation
         int                            boundRunOverride{ 0 };
         std::function<void()>          onDispatch;

         QString add( OpKind kind, int instrument, int autoflow = 0, int run = 0, int stage = -1, int actor = 201 )
         {
            Row r;
            r.op.id            = QUuid::createUuid().toString( QUuid::WithoutBraces );
            r.op.kind          = kind;
            r.op.instrumentId  = instrument;
            r.op.autoflowId    = autoflow;
            r.op.expectedRunId = run;
            r.op.expectedStage = stage;
            r.op.actorId       = actor;
            r.op.state         = "PENDING";
            r.op.createdAt     = clock->now();
            rows[r.op.id]      = r;
            order << r.op.id;
            return r.op.id;
         }

         Row& row( const QString& id ) { return rows[id]; }

         bool fail( const QString& method, StoreResult& r )
         {
            calls << method;
            if ( failOnce.remove( method ) || !connected )
            {
               r.outcome.clear();
               r.error = "lost connection";
               return true;
            }
            return false;
         }

         bool takeBack( const Row& r ) const
         {
            return r.op.kind == OpKind::Submit
                   && ( ( r.op.state == "DISPATCHED" && ( r.leaseOwner.isEmpty() || r.leaseExpires <= clock->now() ) )
                        || ( r.op.state == "UNCERTAIN" && r.op.outcome == "LEASE_EXPIRED" ) );
         }

         bool held( const Row& r, const QString& worker, int gen ) const
         {
            return r.leaseOwner == worker && r.generation == gen && r.leaseExpires > clock->now();
         }

         QString inFlight( int instrument, const QString& exclude ) const
         {
            for ( const QString& id : order )
            {
               const Row& r = rows[id];
               if ( r.op.instrumentId != instrument || id == exclude
                    || ( r.op.kind != OpKind::Stop && r.op.kind != OpKind::Skip ) )
                  continue;
               if ( r.op.state == "PENDING" || r.op.state == "DISPATCHED" || ( r.op.state == "UNCERTAIN" && r.observed.isEmpty() ) )
                  return id;
            }
            return QString();
         }

         StoreResult result( const QString& outcome, const QString& id, const QString& worker )
         {
            StoreResult r;
            r.outcome = outcome;
            if ( rows.contains( id ) )
            {
               r.state = rows[id].op.state;
               if ( rows[id].leaseOwner == worker )
               {
                  r.generation   = rows[id].generation;
                  r.leaseExpires = rows[id].leaseExpires;
               }
            }
            return r;
         }

         bool ensureConnected( QString& error ) override
         {
            if ( !connected )
               error = "LIMS down";
            return connected;
         }

         bool queue( int instrument, QStringList& ids, QString& error ) override
         {
            StoreResult r;
            if ( fail( "queue", r ) )
            {
               error = r.error;
               return false;
            }
            ids.clear();
            for ( const QString& id : order )
            {
               const Row& row = rows[id];
               const bool free = row.leaseOwner.isEmpty() || row.leaseExpires <= clock->now();
               if ( row.op.instrumentId == instrument
                    && ( ( row.op.state == "PENDING" && free ) || takeBack( row ) ) )
                  ids << id;
            }
            return true;
         }

         StoreResult recover() override
         {
            StoreResult r;
            if ( fail( "recover", r ) )
               return r;
            for ( Row& row : rows )
            {
               if ( row.op.state == "PENDING" && row.leaseExpires.isValid() && row.leaseExpires <= clock->now() )
               {
                  row.leaseOwner.clear();
                  row.leaseExpires = QDateTime();
                  r.count1++;
               }
               else if ( row.op.state == "DISPATCHED" && row.leaseExpires <= clock->now() )
               {
                  if ( row.hasOutcome && row.observed.isEmpty() )
                     row.uncertain = true;
                  row.op.state   = "UNCERTAIN";
                  row.op.outcome = "LEASE_EXPIRED";
                  row.leaseOwner.clear();
                  row.leaseExpires = QDateTime();
                  r.count2++;
               }
            }
            r.outcome = "SAVED";
            return r;
         }

         StoreResult claim( const QString& worker, const QString& id, int secs ) override
         {
            StoreResult r;
            if ( fail( "claim", r ) )
               return r;
            if ( !rows.contains( id ) )
               return result( "NOT_FOUND", id, worker );
            Row& row = rows[id];
            if ( takeBack( row ) )
            {
               // A submission taken back after dispatch stays or becomes DISPATCHED under a new generation
               row.op.state     = "DISPATCHED";
               row.op.outcome.clear();
               row.leaseOwner   = worker;
               row.generation++;
               row.leaseExpires = clock->now().addSecs( secs );
               row.op.attempts++;
               return result( "SAVED", id, worker );
            }
            if ( row.op.state != "PENDING" )
               return result( "STATUS_CHANGED", id, worker );
            if ( !row.leaseOwner.isEmpty() && row.leaseOwner != worker && row.leaseExpires > clock->now() )
               return result( "IN_USE", id, worker );
            if ( ( row.op.kind == OpKind::Stop || row.op.kind == OpKind::Skip ) && !inFlight( row.op.instrumentId, id ).isEmpty() )
               return result( "IN_USE", id, worker );
            row.leaseOwner   = worker;
            row.generation++;
            row.leaseExpires = clock->now().addSecs( secs );
            row.op.attempts++;
            return result( "SAVED", id, worker );
         }

         StoreResult renew( const Lease& lease, int secs ) override
         {
            StoreResult r;
            if ( fail( "renew", r ) )
               return r;
            Row& row = rows[lease.operationId];
            if ( !held( row, lease.worker, lease.generation ) || ( row.op.state != "PENDING" && row.op.state != "DISPATCHED" ) )
               return result( "LEASE_NOT_HELD", lease.operationId, lease.worker );
            row.leaseExpires = clock->now().addSecs( secs );
            return result( "SAVED", lease.operationId, lease.worker );
         }

         StoreResult release( const Lease& lease ) override
         {
            StoreResult r;
            if ( fail( "release", r ) )
               return r;
            Row& row = rows[lease.operationId];
            if ( !( row.leaseOwner == lease.worker && row.generation == lease.generation ) )
               return result( "LEASE_NOT_HELD", lease.operationId, lease.worker );
            if ( row.op.state != "PENDING" )
               return result( "STATUS_CHANGED", lease.operationId, lease.worker );
            row.leaseOwner.clear();
            row.leaseExpires = QDateTime();
            return result( "SAVED", lease.operationId, lease.worker );
         }

         Operation snapshot( const Row& row ) const
         {
            Operation op = row.op;
            op.transport = row.transport;
            op.observed  = row.observed;
            op.uncertain = row.uncertain;
            return op;
         }

         bool operation( const QString& id, Operation& op, QString& error ) override
         {
            StoreResult r;
            if ( fail( "operation", r ) )
            {
               error = r.error;
               return false;
            }
            if ( !rows.contains( id ) )
            {
               error = "NOT_FOUND";
               return false;
            }
            op = snapshot( rows[id] );
            return true;
         }

         bool commandCurrent( int instrument, Operation& op, bool& found, QString& error ) override
         {
            StoreResult r;
            if ( fail( "commandCurrent", r ) )
            {
               error = r.error;
               return false;
            }
            const QString id = inFlight( instrument, QString() );
            found            = !id.isEmpty();
            if ( found )
               op = snapshot( rows[id] );
            return true;
         }

         StoreResult dispatch( const Lease& lease, int observedRun, int observedStage ) override
         {
            StoreResult r;
            if ( fail( "dispatch", r ) )
               return r;
            Row& row = rows[lease.operationId];
            if ( !held( row, lease.worker, lease.generation ) )
               return result( "LEASE_NOT_HELD", lease.operationId, lease.worker );
            if ( row.op.state == "DISPATCHED" )
               return result( "REPLAYED", lease.operationId, lease.worker );
            if ( row.op.state != "PENDING" )
               return result( "STATUS_CHANGED", lease.operationId, lease.worker );
            if ( row.op.kind == OpKind::Stop || row.op.kind == OpKind::Skip )
            {
               const int bound = boundRunOverride ? boundRunOverride : row.op.expectedRunId;
               if ( bound != row.op.expectedRunId || observedRun != row.op.expectedRunId
                    || observedStage != row.op.expectedStage )
               {
                  row.op.state   = "REFUSED";
                  row.op.outcome = "STATUS_CHANGED";
                  row.leaseOwner.clear();
                  row.leaseExpires = QDateTime();
                  return result( "STATUS_CHANGED", lease.operationId, lease.worker );
               }
               row.hasOutcome = true;
            }
            row.op.state        = "DISPATCHED";
            row.op.dispatchedAt = clock->now();
            if ( onDispatch )
               onDispatch();
            return result( "SAVED", lease.operationId, lease.worker );
         }

         StoreResult commandOutcome( const Lease& lease, const QString& transport, const QString& note,
                                     const QString& observed, const QJsonObject& evidence ) override
         {
            StoreResult r;
            if ( fail( "commandOutcome", r ) )
               return r;
            if ( !rows.contains( lease.operationId ) || !rows[lease.operationId].hasOutcome )
               return result( "NOT_FOUND", lease.operationId, lease.worker );
            Row& row = rows[lease.operationId];
            if ( ( !transport.isEmpty() && !row.transport.isEmpty() && transport != row.transport )
                 || ( !observed.isEmpty() && !row.observed.isEmpty() && observed != row.observed ) )
               return result( "KEY_CONFLICT", lease.operationId, lease.worker );
            const bool fresh = ( !transport.isEmpty() && row.transport.isEmpty() ) || ( !observed.isEmpty() && row.observed.isEmpty() );
            if ( !fresh )
               return result( "REPLAYED", lease.operationId, lease.worker );
            if ( !( row.op.state == "DISPATCHED" || ( row.op.state == "UNCERTAIN" && row.observed.isEmpty() ) ) )
               return result( "STATUS_CHANGED", lease.operationId, lease.worker );
            if ( row.op.state == "DISPATCHED" && !held( row, lease.worker, lease.generation ) )
               return result( "LEASE_NOT_HELD", lease.operationId, lease.worker );
            if ( !transport.isEmpty() && row.transport.isEmpty() )
            {
               row.transport     = transport;
               row.transportNote = note;
               if ( transport == "UNCERTAIN" )
                  row.uncertain = true;
            }
            if ( !observed.isEmpty() && row.observed.isEmpty() )
            {
               row.observed         = observed;
               row.observedEvidence = evidence;
               if ( observed == "INDETERMINATE" )
                  row.uncertain = true;
               row.op.state   = observed == "APPLIED" ? "DONE" : ( observed == "NOT_APPLIED" ? "FAILED" : "UNCERTAIN" );
               row.op.outcome = observed;
               row.leaseOwner.clear();
               row.leaseExpires = QDateTime();
            }
            return result( "SAVED", lease.operationId, lease.worker );
         }

         StoreResult finish( const Lease& lease, const QString& state, const QJsonObject& evidence ) override
         {
            StoreResult r;
            if ( fail( "finish", r ) )
               return r;
            Row& row = rows[lease.operationId];
            if ( row.op.state == state )
               return result( "REPLAYED", lease.operationId, lease.worker );
            if ( !held( row, lease.worker, lease.generation ) )
               return result( "LEASE_NOT_HELD", lease.operationId, lease.worker );
            bool ok = false;
            if ( row.op.state == "PENDING" )
               ok = state == "FAILED";
            else if ( row.op.state == "DISPATCHED" && row.op.kind == OpKind::Submit )
               ok = true;
            else if ( row.op.state == "DISPATCHED" )
               ok = state == "UNCERTAIN";
            if ( !ok )
               return result( "STATUS_CHANGED", lease.operationId, lease.worker );
            if ( row.op.kind == OpKind::Submit && state == "DONE" && bindCallsFor( lease.operationId ) == 0 )
               return result( "STATUS_CHANGED", lease.operationId, lease.worker );
            if ( state == "UNCERTAIN" )
               row.uncertain = true;
            row.op.state    = state;
            row.op.outcome  = state;
            row.op.evidence = evidence;
            row.leaseOwner.clear();
            row.leaseExpires = QDateTime();
            return result( "SAVED", lease.operationId, lease.worker );
         }

         int bindCallsFor( const QString& id ) const
         {
            int n = 0;
            for ( const QVariantList& c : bindCalls )
               n += c.value( 1 ).toString() == id ? 1 : 0;
            return n;
         }

         StoreResult audit( const QString& id ) override
         {
            StoreResult r;
            if ( fail( "audit", r ) )
               return r;
            Row& row = rows[id];
            const bool due = row.hasOutcome && ( row.transport == "DELIVERED" || row.transport == "UNCERTAIN" || row.uncertain );
            if ( !due )
               return result( "STATUS_CHANGED", id, QString() );
            row.audits++;
            return result( row.audits == 1 ? "SAVED" : "REPLAYED", id, QString() );
         }

         StoreResult bind( int actor, const QString& id, int autoflow, int experiment, int run, bool select ) override
         {
            StoreResult r;
            if ( fail( "bind", r ) )
               return r;
            bindCalls << QVariantList{ actor, id, autoflow, experiment, run, select };
            r.outcome = bindOutcome;
            return r;
         }

         bool reviewedInput( const QString& id, ReviewedInput& input, QString& error ) override
         {
            StoreResult r;
            if ( fail( "reviewedInput", r ) )
            {
               error = r.error;
               return false;
            }
            if ( !inputs.contains( id ) )
            {
               error = "NOT_FOUND";
               return false;
            }
            input = inputs[id];
            return true;
         }

         bool bindings( int, QList<Binding>& list, QString& error ) override
         {
            StoreResult r;
            if ( fail( "bindings", r ) )
            {
               error = r.error;
               return false;
            }
            list = bindingList;
            return true;
         }

         StoreResult observation( int, int run, const QString& channel, bool ok, const QString& reason,
                                  const QJsonObject& snapshot ) override
         {
            StoreResult r;
            if ( fail( "observation", r ) )
               return r;
            observationCalls++;
            const QString key = QString( "%1|%2" ).arg( run ).arg( channel );
            lastOk[key]       = ok;
            lastReason[key]   = reason;
            if ( ok )
               lastSnapshot[key] = snapshot;
            r.outcome = "SAVED";
            return r;
         }

         bool createRun( const Operation&, const ReviewedInput&, const SubmitOutcome& s, int& autoflowId,
                         QString& error ) override
         {
            calls << "createRun";
            if ( createRunFails )
            {
               error = "optima_run_create refused";
               return false;
            }
            createdFor << s.experimentId;
            createdDetails << s.details;
            autoflowId = nextAutoflow++;
            return true;
         }
   };

   class FakeNative : public NativeDb
   {
      public:
         bool                         up{ true };
         QMap<int, NativeRun>         runs;      //!< By RunId
         int                          reads{ 0 };

         void addRun( int runId, int experiment, int status, const QString& name = "bl-run" )
         {
            NativeRun r;
            r.runId          = runId;
            r.experimentId   = experiment;
            r.runStatus      = status;
            r.experimentName = name;
            runs[runId]      = r;
         }
         bool ensureConnected( QString& error ) override
         {
            if ( !up )
               error = "connection refused";
            return up;
         }
         bool runsForExperiment( int experiment, QList<NativeRun>& list, QString& error ) override
         {
            if ( !ensureConnected( error ) )
               return false;
            list.clear();
            for ( const NativeRun& r : runs )
               if ( r.experimentId == experiment )
                  list << r;
            return true;
         }
         bool run( int runId, NativeRun& r, bool& found, QString& error ) override
         {
            if ( !ensureConnected( error ) )
               return false;
            reads++;
            found = runs.contains( runId );
            if ( found )
               r = runs[runId];
            return true;
         }
         bool currentRun( NativeRun& r, QString& error ) override
         {
            if ( !ensureConnected( error ) )
               return false;
            reads++;
            r = runs.isEmpty() ? NativeRun() : runs.last();
            return true;
         }
   };

   class FakeLink : public CommandLink
   {
      public:
         bool                 verified{ true };
         bool                 canConnect{ true };
         QString              connectReason{ "connection refused" };
         Heartbeat            hb;
         QList<QByteArray>    written;
         WriteResult::Status  writeStatus{ WriteResult::Delivered };
         int                  connects{ 0 };
         std::function<void()> onWrite;

         bool ensureConnected( QString& reason ) override
         {
            connects++;
            if ( canConnect )
               verified = true;
            else
               reason = connectReason;
            return verified;
         }
         bool        isVerified() const override { return verified; }
         Heartbeat   heartbeat() const override { return hb; }
         WriteResult writeLine( const QByteArray& line, int ) override
         {
            if ( onWrite )
               onWrite();
            WriteResult r;
            r.status = writeStatus;
            r.note   = writeStatus == WriteResult::Delivered ? "written and flushed" : "test transport";
            if ( writeStatus != WriteResult::NotSent )
               written << line;
            return r;
         }
         void disconnect() override { verified = false; }

         void beat( const QDateTime& at, int stage, int stages, const QString& rpm = "45000" )
         {
            hb.receivedAt  = at;
            hb.stage       = stage;
            hb.stages      = stages;
            hb.rpm         = rpm;
            hb.elapsed     = "120";
            hb.temperature = "20.0";
            hb.vacuum      = "0";
            hb.omega2t     = "1.2e10";
            hb.runningScan = "4";
            hb.totalScans  = "9";
         }
   };

   class FakeObservations : public ObservationSource
   {
      public:
         Observation next;
         int         calls{ 0 };
         Observation observe( int runId ) override
         {
            calls++;
            Observation o = next;
            o.runId       = runId;
            return o;
         }
   };

   //! Models ExperimentDefinition rows and the marker rule of the real adapter
   class FakeSubmitter : public Submitter
   {
      public:
         enum class Step
         {
            Normal,            //!< Inserted and committed, answer received
            Reject,            //!< Refused; rolled back
            LoseBeforeCommit,  //!< Answer lost; nothing committed
            LoseAfterCommit    //!< Answer lost; the rows committed
         };
         struct Experiment
         {
            int     id;
            QString comments;
         };

         QList<Experiment> table;
         QList<Step>       steps;          //!< Taken in order by submitMarked()
         int               nextId{ 41 };
         bool              reachable{ true };
         bool              searchFails{ false };
         int               submits{ 0 };   //!< submitMarked() calls
         int               inserts{ 0 };   //!< Experiments committed
         int               searches{ 0 };  //!< findMarked() calls
         QStringList       markers;
         std::function<void()> onSubmit;

         void addMarked( const QString& marker )
         {
            table << Experiment{ nextId++, "Run by Op: bl-run2 based on project P" + markerSuffix( marker ) };
         }

         QList<int> search( const QString& marker ) const
         {
            QList<int> ids;
            for ( const Experiment& e : table )
               if ( e.comments.endsWith( markerSuffix( marker ) ) )
                  ids << e.id;
            return ids;
         }

         static SubmitOutcome found( const QList<int>& ids )
         {
            SubmitOutcome o;
            o.candidates = ids;
            o.status     = ids.isEmpty() ? SubmitOutcome::NotFound
                                         : ( ids.size() == 1 ? SubmitOutcome::Found : SubmitOutcome::Ambiguous );
            if ( ids.size() == 1 )
               o.experimentId = ids.first();
            return o;
         }

         bool ready( QString& error ) override
         {
            if ( !reachable )
               error = "connection refused";
            return reachable;
         }

         SubmitOutcome submitMarked( const ReviewedInput&, const QString& marker ) override
         {
            submits++;
            markers << marker;
            if ( onSubmit )
               onSubmit();
            SubmitOutcome o;
            o.status = SubmitOutcome::Rejected;
            if ( !reachable )
            {
               o.error = "connection refused";
               return o;
            }
            const QList<int> ids = search( marker );
            if ( !ids.isEmpty() )
               return found( ids );
            const Step step = steps.isEmpty() ? Step::Normal : steps.takeFirst();
            if ( step == Step::Reject )
            {
               o.error = "\"AUC_schema\".\"CellParameters\": duplicate";
               return o;
            }
            if ( step == Step::LoseBeforeCommit )
            {
               o.status = SubmitOutcome::Unknown;
               return o;
            }
            addMarked( marker );
            inserts++;
            if ( step == Step::LoseAfterCommit )
            {
               o.status = SubmitOutcome::Unknown;
               return o;
            }
            o.status       = SubmitOutcome::Created;
            o.experimentId = table.last().id;
            return o;
         }

         SubmitOutcome findMarked( const QString& marker ) override
         {
            searches++;
            if ( searchFails )
            {
               SubmitOutcome o;
               o.error = "lookup failed";
               return o;
            }
            return found( search( marker ) );
         }

         bool describe( const ReviewedInput&, int id, SubmitOutcome& out, QString& ) override
         {
            out.experimentId            = id;
            out.details["experimentId"] = QString::number( id );
            return true;
         }
   };

   class FakeScans : public ScanReader
   {
      public:
         ScanSet set;
         bool    ok{ true };
         int     reads{ 0 };
         bool read( int, ScanSet& out, QString& error ) override
         {
            reads++;
            if ( !ok )
            {
               error = "scan read failed";
               return false;
            }
            out = set;
            return true;
         }

         //! One RI triple 2/A/280 with \p n scans on a grid of \p points starting at \p r0
         void make( int n, double r0 = 5.8, int points = 4 )
         {
            set = ScanSet();
            OpticsScans o;
            o.name    = "Absorbance";
            o.runType = "RI";
            TripleScans t;
            t.cell       = 2;
            t.channel    = "A";
            t.wavelength = 280;
            for ( int ii = 0; ii < points; ii++ )
               t.radius << r0 + 0.1 * ii;
            for ( int ss = 0; ss < n; ss++ )
            {
               ScanRecord s;
               s.stage = 1;
               s.scan  = ss + 1;
               s.timeS = 60.0 * ( ss + 1 );
               for ( int ii = 0; ii < points; ii++ )
                  s.values << 0.1 * ( ss + 1 ) + ii;
               t.scans << s;
            }
            o.triples << t;
            set.optics << o;
            set.rows = n;
         }
   };

   class FakeFeed : public FeedSink
   {
      public:
         QStringList                       epochs;
         QMap<QString, QList<QJsonObject>> scans;     //!< "<epoch>|<rt>|<triple>"
         QMap<QString, QVector<double>>    radius;
         QMap<QString, QList<QJsonObject>> system;    //!< By epoch
         QMap<int, QJsonObject>            heads;

         bool startEpoch( int, const QString& epoch, QString& ) override
         {
            epochs << epoch;
            return true;
         }
         bool writeRadius( int, const QString& epoch, const QString& rt, const QString& triple,
                           const QVector<double>& r, QString& ) override
         {
            radius[epoch + "|" + rt + "|" + triple] = r;
            return true;
         }
         bool appendScans( int, const QString& epoch, const QString& rt, const QString& triple,
                           const QList<QJsonObject>& s, QString& ) override
         {
            scans[epoch + "|" + rt + "|" + triple] << s;
            return true;
         }
         bool appendSystem( int, const QString& epoch, const QList<QJsonObject>& p, QString& ) override
         {
            system[epoch] << p;
            return true;
         }
         bool writeHead( int af, const QJsonObject& head, QString& ) override
         {
            heads[af] = head;
            return true;
         }
   };
}

#endif
