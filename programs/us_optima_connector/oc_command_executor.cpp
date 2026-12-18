//! \file oc_command_executor.cpp
#include "oc_command_executor.h"

#include <QDebug>

namespace US_OptimaConnector
{
   CommandExecutor::CommandExecutor( const InstrumentContext& context, OperationStore* store, CommandLink* link,
                                     ObservationSource* source, PluginAvailability* gate, Clock* clock )
      : ctx( context ), store( store ), link( link ), source( source ), gate( gate ), clock( clock )
   {
   }

   QByteArray CommandExecutor::line( OpKind kind )
   {
      if ( kind == OpKind::Stop )
         return QByteArrayLiteral( "9\n" );
      if ( kind == OpKind::Skip )
         return QByteArrayLiteral( "6\n" );
      return QByteArray();
   }

   bool CommandExecutor::isActive( const QString& operationId ) const
   {
      for ( const Active& a : actives )
      {
         if ( a.op.id == operationId )
            return true;
      }
      return false;
   }

   CommandExecutor::Start CommandExecutor::refuse( const Lease& lease, const QString& reason, const Observation& obs )
   {
      QJsonObject ev;
      ev["refused"] = reason;
      ev["sent"]    = false;
      if ( obs.valid() )
         ev["observation"] = obs.toJson();
      const StoreResult r = store->finish( lease, "FAILED", ev );
      if ( !r.accepted() )
         qWarning() << "optima connector: refusal of" << lease.operationId << "not recorded:" << r.outcome << r.error;
      return Start::Refused;
   }

   CommandExecutor::Start CommandExecutor::start( const Lease& lease, const Operation& op )
   {
      const QDateTime now = clock->now();
      Observation     none;

      if ( op.kind != OpKind::Stop && op.kind != OpKind::Skip )
         return refuse( lease, "not a stop or skip", none );
      if ( !op.createdAt.isValid() || op.createdAt.secsTo( now ) > ctx.timing.maxQueueSeconds )
         return refuse( lease, QString( "the request is older than %1 s and is not sent" ).arg( ctx.timing.maxQueueSeconds ), none );

      QString reason;
      if ( !gate->available( reason ) )
         return refuse( lease, "the optima plugin is unavailable: " + reason, none );
      if ( !link->isVerified() && !link->ensureConnected( reason ) )
         return refuse( lease, "no verified TLS session with the instrument: " + reason, none );

      const Observation obs = source->observe( op.expectedRunId );
      if ( !obs.valid() || !obs.tlsAt.isValid() || obs.observedAt.secsTo( clock->now() ) > ctx.timing.freshSeconds )
         return refuse( lease, "no fresh observation of the instrument", obs );

      // The procedure compares what the instrument reports now with what the operator saw
      const bool acquiring    = obs.currentRunId != 0 && obs.currentStatus == 2;
      const int  observedRun  = acquiring ? obs.currentRunId : 0;
      const int  observedStage = acquiring ? obs.stage : -1;
      const StoreResult d     = store->dispatch( lease, observedRun, observedStage );
      if ( d.callFailed() )
      {
         qWarning() << "optima connector: dispatch mark of" << op.id << "unconfirmed; not sent:" << d.error;
         return Start::NotSent;
      }
      if ( d.outcome == "REPLAYED" )
      {
         // Marked earlier under this lease: the line may have been written, so it is never written again
         Active a;
         a.op                  = op;
         a.lease               = lease;
         a.window.kind         = op.kind;
         a.window.expectedRun  = op.expectedRunId;
         a.window.expectedStage = op.expectedStage;
         a.window.stages       = obs.stages;
         a.window.dispatchedAt = now;
         a.window.observeSeconds = ctx.timing.observeSeconds;
         a.window.freshSeconds = ctx.timing.freshSeconds;
         a.transport           = "UNCERTAIN";
         a.transportNote       = "the dispatch was already marked; the line is not written again";
         a.transportRecorded   = false;
         a.lastRenew           = now;
         actives << a;
         tick();
         return Start::Observing;
      }
      if ( !d.saved() )
         return Start::Refused;

      const QDateTime   dispatchedAt = clock->now();
      const WriteResult wr           = link->writeLine( line( op.kind ), ctx.timing.writeTimeoutMs );

      if ( wr.status == WriteResult::NotSent )
      {
         QJsonObject ev;
         ev["note"]   = "nothing can have reached the instrument";
         ev["detail"] = wr.note;
         Active a;
         a.op    = op;
         a.lease = lease;
         StoreResult r = store->commandOutcome( lease, "NOT_DELIVERED", wr.note.left( 500 ), "NOT_APPLIED", ev );
         if ( r.callFailed() )
         {
            a.transport         = "NOT_DELIVERED";
            a.transportNote     = wr.note;
            a.transportRecorded = false;
            a.audited           = true;
            a.lastRenew         = dispatchedAt;
            actives << a;
         }
         return Start::Undelivered;
      }

      Active a;
      a.op                    = op;
      a.lease                 = lease;
      a.window.kind           = op.kind;
      a.window.expectedRun    = op.expectedRunId;
      a.window.expectedStage  = op.expectedStage;
      a.window.stages         = obs.stages;
      a.window.dispatchedAt   = dispatchedAt;
      a.window.observeSeconds = ctx.timing.observeSeconds;
      a.window.freshSeconds   = ctx.timing.freshSeconds;
      a.transport             = wr.status == WriteResult::Delivered ? "DELIVERED" : "UNCERTAIN";
      a.transportNote         = wr.note.left( 500 );
      a.transportRecorded     = false;
      a.lastRenew             = dispatchedAt;
      actives << a;
      tick();
      return Start::Observing;
   }

   QJsonObject CommandExecutor::evidence( const Active& a, const QString& note, const Observation& obs ) const
   {
      QJsonObject ev;
      ev["note"]          = note;
      ev["transport"]     = a.transport.isEmpty() ? QJsonValue() : QJsonValue( a.transport );
      ev["dispatched_at"] = isoUtc( a.window.dispatchedAt );
      ev["observation"]   = obs.valid() ? QJsonValue( obs.toJson() ) : QJsonValue();
      if ( a.orphan )
         ev["recovered"] = true;
      if ( !a.auditProblem.isEmpty() )
         ev["audit_problem"] = a.auditProblem;
      return ev;
   }

   bool CommandExecutor::settle( Active& a, const QDateTime& now )
   {
      // The transport first: a value the procedure has not yet taken
      if ( !a.transportRecorded )
      {
         QJsonObject ev;
         if ( a.transport == "NOT_DELIVERED" )
            ev["note"] = "nothing can have reached the instrument";
         const StoreResult r = store->commandOutcome( a.lease, a.transport, a.transportNote,
                                                      a.transport == "NOT_DELIVERED" ? "NOT_APPLIED" : QString(), ev );
         if ( r.callFailed() )
            return false;
         a.transportRecorded = true;
         if ( a.transport == "NOT_DELIVERED" || r.outcome == "STATUS_CHANGED" || r.outcome == "NOT_FOUND" )
            return true;
      }

      // The audit record is due once delivery is delivered or uncertain
      if ( !a.audited )
      {
         const StoreResult r = store->audit( a.op.id );
         if ( r.accepted() )
         {
            a.audited = true;
            a.auditProblem.clear();
         }
         else
         {
            a.auditProblem = QString( "%1 %2" ).arg( r.outcome.isEmpty() ? QString( "CALL_FAILED" ) : r.outcome, r.error );
         }
      }

      // Keep the lease while observing
      if ( !a.orphan && a.lastRenew.secsTo( now ) >= qMax( 1, ctx.timing.leaseSeconds / 3 ) )
      {
         const StoreResult r = store->renew( a.lease, ctx.timing.leaseSeconds );
         if ( r.accepted() )
            a.lastRenew = now;
         else if ( r.outcome == "LEASE_NOT_HELD" )
         {
            // Recovered as UNCERTAIN meanwhile: observation continues without a lease
            a.orphan           = true;
            a.lease.generation = -1;
         }
      }

      const Observation    obs = source->observe( a.window.expectedRun );
      const Classification c   = classifyCommand( a.window, clock->now(), obs );
      if ( c.result == Classification::Pending )
         return false;

      const StoreResult r = store->commandOutcome( a.lease, QString(), QString(), c.observedValue(), evidence( a, c.note, obs ) );
      if ( r.accepted() || r.outcome == "KEY_CONFLICT" || r.outcome == "STATUS_CHANGED" || r.outcome == "NOT_FOUND" )
         return true;
      if ( r.outcome == "LEASE_NOT_HELD" )
      {
         a.orphan           = true;
         a.lease.generation = -1;
      }
      return false;
   }

   void CommandExecutor::adoptOrphans( const QDateTime& now )
   {
      if ( lastOrphanCheck.isValid() && lastOrphanCheck.secsTo( now ) < ctx.timing.observationRecordSeconds )
         return;
      lastOrphanCheck = now;

      Operation op;
      bool      found = false;
      QString   err;
      if ( !store->commandCurrent( ctx.instrumentId, op, found, err ) || !found )
         return;
      if ( op.state != "UNCERTAIN" || !op.observed.isEmpty() || isActive( op.id ) )
         return;

      Active a;
      a.op                    = op;
      a.lease.operationId     = op.id;
      a.lease.worker          = ctx.workerId;
      a.lease.generation      = -1;
      a.orphan                = true;
      a.window.kind           = op.kind;
      a.window.expectedRun    = op.expectedRunId;
      a.window.expectedStage  = op.expectedStage;
      a.window.dispatchedAt   = op.dispatchedAt.isValid() ? op.dispatchedAt : op.createdAt;
      a.window.observeSeconds = ctx.timing.observeSeconds;
      a.window.freshSeconds   = ctx.timing.freshSeconds;
      a.transport             = op.transport;
      a.transportRecorded     = true;
      a.audited               = false;
      a.lastRenew             = now;
      actives << a;
   }

   void CommandExecutor::tick()
   {
      const QDateTime now = clock->now();
      adoptOrphans( now );
      for ( int ii = actives.size() - 1; ii >= 0; ii-- )
      {
         if ( settle( actives[ii], now ) )
            actives.removeAt( ii );
      }
   }

   void CommandExecutor::shutdown()
   {
      for ( Active& a : actives )
      {
         if ( a.orphan )
            continue;
         if ( !a.transportRecorded )
         {
            const StoreResult r = store->commandOutcome( a.lease, a.transport, a.transportNote,
                                                         a.transport == "NOT_DELIVERED" ? "NOT_APPLIED" : QString(),
                                                         QJsonObject() );
            if ( !r.callFailed() )
               a.transportRecorded = true;
            if ( a.transport == "NOT_DELIVERED" )
               continue;
         }
         QJsonObject ev = evidence( a, "the connector stopped while observing; observation continues after restart", Observation() );
         store->finish( a.lease, "UNCERTAIN", ev );
      }
      actives.clear();
   }
}
