//! \file oc_worker.cpp
#include "oc_worker.h"

#include <QDebug>

namespace US_OptimaConnector
{
   InstrumentWorker::InstrumentWorker( const InstrumentContext& context, const QString& workerId, OperationStore* store,
                                       Observer* observer, CommandExecutor* commands, SubmitExecutor* submits,
                                       PluginAvailability* gate, Clock* clock )
      : ctx( context ), worker( workerId ), store( store ), observer( observer ), commands( commands ),
        submits( submits ), gate( gate ), clock( clock )
   {
   }

   void InstrumentWorker::tick( bool stopping )
   {
      const QDateTime now = clock->now();
      lastTick            = now;

      QString err;
      const bool lims = store->ensureConnected( err );
      health.update( "lims", lims, lims ? QString() : "LIMS database: " + err, now );

      observer->tick();
      if ( lims )
      {
         commands->tick();
         claimQueued( now, stopping );
      }
      lastProgress = clock->now();
      health.update( "worker", true, QString(), lastProgress );
   }

   void InstrumentWorker::claimQueued( const QDateTime& now, bool stopping )
   {
      if ( stopping )
         return;
      if ( lastQueue.isValid() && lastQueue.secsTo( now ) < ctx.timing.queueSeconds )
         return;
      lastQueue = now;

      QStringList ids;
      QString     err;
      if ( !store->queue( ctx.instrumentId, ids, err ) )
      {
         health.update( "lims", false, "LIMS operation queue: " + err, now );
         return;
      }

      QString    gateReason;
      const bool enabled = gate->available( gateReason );
      health.update( "plugin", enabled, enabled ? QString() : gateReason, now );

      for ( const QString& id : ids )
      {
         if ( commands->isActive( id ) )
            continue;
         const StoreResult c = store->claim( worker, id, ctx.timing.leaseSeconds );
         if ( !c.saved() || c.generation < 0 )
            continue;

         Lease lease;
         lease.operationId = id;
         lease.worker      = worker;
         lease.generation  = c.generation;
         lease.expires     = c.leaseExpires;

         Operation op;
         if ( !store->operation( id, op, err ) )
         {
            store->release( lease );
            continue;
         }
         // A submission may be taken back after dispatch; anything else is taken only while PENDING
         const bool takenBack = op.kind == OpKind::Submit && op.state == "DISPATCHED";
         if ( op.instrumentId != ctx.instrumentId || ( op.state != "PENDING" && !takenBack ) )
         {
            store->release( lease );
            continue;
         }

         lastOperation = id;
         handled++;
         if ( !enabled && takenBack )
         {
            // Rows may already exist on the instrument, so it is not failed
            QJsonObject ev;
            ev["uncertain"] = "the optima plugin is unavailable while a dispatched submission was resumed: " + gateReason;
            const StoreResult r = store->finish( lease, "UNCERTAIN", ev );
            lastResult          = QString( "uncertain (plugin unavailable) %1" ).arg( r.outcome );
            qInfo() << "optima connector:" << ctx.instance << "operation" << id << lastResult;
            continue;
         }
         if ( !enabled && op.kind != OpKind::Handoff )
         {
            // Refused with the reason: a queued operation is never kept for a later enablement
            QJsonObject ev;
            ev["refused"] = "the optima plugin is unavailable: " + gateReason;
            ev["sent"]    = false;
            const StoreResult r = store->finish( lease, "FAILED", ev );
            lastResult          = QString( "refused (plugin unavailable) %1" ).arg( r.outcome );
            qInfo() << "optima connector:" << ctx.instance << "operation" << id << lastResult;
            continue;
         }
         switch ( op.kind )
         {
            case OpKind::Submit:
            {
               const SubmitExecutor::Result r = submits->run( lease, op );
               lastResult                     = QString( "submit %1" ).arg( int( r ) );
               break;
            }
            case OpKind::Stop:
            case OpKind::Skip:
            {
               const CommandExecutor::Start r = commands->start( lease, op );
               lastResult                     = QString( "%1 %2" ).arg( kindToString( op.kind ) ).arg( int( r ) );
               break;
            }
            default:
               // Handoffs are run by the plugin's handoff worker
               store->release( lease );
               lastResult = "released " + kindToString( op.kind );
               break;
         }
         qInfo() << "optima connector:" << ctx.instance << "instrument" << ctx.instrumentId << "operation" << id << lastResult;
      }
   }

   void InstrumentWorker::shutdown()
   {
      commands->shutdown();
   }

   QJsonObject InstrumentWorker::status() const
   {
      QJsonObject obj;
      obj["instrument_id"]  = ctx.instrumentId;
      obj["instrument"]     = ctx.instrumentName;
      obj["worker_id"]      = worker;
      obj["last_tick_at"]   = isoUtc( lastTick );
      obj["last_progress"]  = isoUtc( lastProgress );
      obj["last_operation"] = lastOperation;
      obj["last_result"]    = lastResult;
      obj["handled"]        = handled;
      obj["commands_open"]  = commands->activeCount();
      QJsonObject channels  = observer->health().toJson();
      const QJsonObject own = health.toJson();
      for ( auto it = own.begin(); it != own.end(); ++it )
         channels[it.key()] = it.value();
      obj["health"] = channels;
      QJsonArray runs;
      for ( const int id : observer->followedRuns() )
         runs.append( id );
      obj["followed_runs"] = runs;
      return obj;
   }
}
