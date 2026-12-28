//! \file oc_submit_executor.cpp
#include "oc_submit_executor.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>

namespace US_OptimaConnector
{
   SubmitExecutor::SubmitExecutor( const InstrumentContext& context, OperationStore* store, Submitter* submitter,
                                   RunRecordWriter* runs, PluginAvailability* gate, Clock* clock, int maxRetries )
      : ctx( context ), store( store ), submitter( submitter ), runs( runs ), gate( gate ), clock( clock ),
        maxRetries( maxRetries )
   {
   }

   bool SubmitExecutor::keep( Lease& lease )
   {
      const StoreResult r = store->renew( lease, ctx.timing.leaseSeconds );
      return r.accepted();
   }

   SubmitExecutor::Result SubmitExecutor::end( const Lease& lease, const QString& state, const QJsonObject& evidence,
                                               Result result )
   {
      const StoreResult r = store->finish( lease, state, evidence );
      if ( !r.accepted() )
      {
         qWarning() << "optima connector: submission" << lease.operationId << "not finished" << state << ":"
                    << r.outcome << r.error;
         return Result::Lost;
      }
      return result;
   }

   SubmitExecutor::Result SubmitExecutor::run( const Lease& leaseIn, const Operation& op )
   {
      Lease       lease = leaseIn;
      QString     err;
      QJsonObject ev;

      // The frozen input, checked against its digest
      ReviewedInput input;
      if ( !store->reviewedInput( op.id, input, err ) )
      {
         store->release( lease );
         qWarning() << "optima connector: reviewed input of" << op.id << "unreadable:" << err;
         return Result::Released;
      }
      const QString sha = QString::fromLatin1( QCryptographicHash::hash( input.input, QCryptographicHash::Sha256 ).toHex() );
      if ( input.input.isEmpty() || sha != input.inputSha256.toLower() )
      {
         ev["refused"] = "the reviewed input does not match its digest";
         ev["sent"]    = false;
         return end( lease, "FAILED", ev, Result::Refused );
      }

      // The job's own marker, the same on every attempt, reconciles a lost answer
      const QJsonObject job    = QJsonDocument::fromJson( input.input ).object();
      const QString     marker = job.value( "marker" ).toString();
      ev["marker"]             = marker;
      if ( !validMarker( marker ) )
      {
         ev["refused"] = "the reviewed input has no valid marker";
         ev["sent"]    = false;
         return end( lease, "FAILED", ev, Result::Refused );
      }
      // A submission taken back after dispatch (DISPATCHED under a new lease) resumes at the marker search
      const bool takenBack = op.state == "DISPATCHED";
      ev["taken_back"]     = takenBack;
      if ( !submitter->ready( err ) )
      {
         qWarning() << "optima connector: instrument database unavailable for" << op.id << ":" << err;
         if ( takenBack )
            return Result::Lost;  // the lease lapses and the submission is taken back again
         store->release( lease );
         return Result::Released;
      }

      if ( !takenBack )
      {
         // Rechecked immediately before the dispatch mark
         if ( !gate->available( err ) )
         {
            ev["refused"] = "the optima plugin is unavailable: " + err;
            ev["sent"]    = false;
            return end( lease, "FAILED", ev, Result::Refused );
         }

         const StoreResult d = store->dispatch( lease, 0, -1 );
         if ( d.callFailed() )
            return Result::Lost;
         if ( d.outcome == "REPLAYED" )
         {
            ev["uncertain"] = "the submission was already marked dispatched under this lease";
            return end( lease, "UNCERTAIN", ev, Result::Uncertain );
         }
         if ( !d.saved() )
            return Result::Refused;
      }

      SubmitOutcome out;
      int           attempt = 0;
      QJsonArray    attempts;
      auto note = [&attempts]( const QString& step, const SubmitOutcome& o ) {
         QJsonObject a;
         a["step"]    = step;
         a["outcome"] = SubmitOutcome::name( o.status );
         if ( o.experimentId > 0 )
            a["experiment_id"] = o.experimentId;
         if ( !o.error.isEmpty() )
            a["error"] = o.error;
         attempts.append( a );
      };
      auto ambiguous = [&]( const SubmitOutcome& o ) {
         QJsonArray ids;
         for ( const int id : o.candidates )
            ids.append( id );
         ev["uncertain"]  = "several experiments carry the submission's marker; a person must decide";
         ev["candidates"] = ids;
         ev["attempts"]   = attempts;
         return end( lease, "UNCERTAIN", ev, Result::Uncertain );
      };

      while ( true )
      {
         out = submitter->submitMarked( input, marker );
         note( "submit", out );
         if ( out.status == SubmitOutcome::Created )
         {
            qInfo() << "optima connector: submission" << op.id << "created experiment" << out.experimentId;
            break;
         }
         if ( out.status == SubmitOutcome::Found )
            break;
         if ( out.status == SubmitOutcome::Ambiguous )
            return ambiguous( out );
         if ( out.status == SubmitOutcome::Rejected || out.status == SubmitOutcome::NotFound )
         {
            ev["failed"]   = out.error;
            ev["written"]  = false;
            ev["attempts"] = attempts;
            return end( lease, "FAILED", ev, Result::Failed );
         }

         // The answer was lost: only a search under the lock that finds nothing allows another attempt
         if ( !keep( lease ) )
            return Result::Lost;
         const SubmitOutcome seen = submitter->findMarked( marker );
         note( "search", seen );
         if ( seen.status == SubmitOutcome::Found )
         {
            out = seen;
            break;
         }
         if ( seen.status == SubmitOutcome::Ambiguous )
            return ambiguous( seen );
         if ( seen.status != SubmitOutcome::NotFound )
         {
            ev["uncertain"] = "the answer was lost and the instrument database could not be searched: " + seen.error;
            ev["attempts"]  = attempts;
            return end( lease, "UNCERTAIN", ev, Result::Uncertain );
         }
         if ( attempt >= maxRetries )
         {
            ev["failed"]   = "the answer was lost and no experiment carries the marker";
            ev["written"]  = false;
            ev["attempts"] = attempts;
            return end( lease, "FAILED", ev, Result::Failed );
         }
         attempt++;
      }

      if ( out.status == SubmitOutcome::Found )
      {
         // An earlier attempt committed: its details are rebuilt without writing
         const int     id = out.experimentId;
         SubmitOutcome adopted;
         if ( !submitter->describe( input, id, adopted, err ) )
         {
            ev["uncertain"]     = "the marked experiment was found but its details could not be rebuilt: " + err;
            ev["experiment_id"] = id;
            ev["attempts"]      = attempts;
            return end( lease, "UNCERTAIN", ev, Result::Uncertain );
         }
         adopted.status       = SubmitOutcome::Found;
         adopted.experimentId = id;
         out                  = adopted;
         qInfo() << "optima connector: submission" << op.id << "found experiment" << id;
      }
      // optima_run_create compares every reported detail with the reviewed input
      out.details["marker"]        = marker;
      out.details["instrument_id"] = QString::number( ctx.instrumentId );
      ev["submit_outcome"]         = SubmitOutcome::name( out.status );
      ev["attempts"]       = attempts;

      ev["experiment_id"] = out.experimentId;
      if ( !keep( lease ) )
      {
         qWarning() << "optima connector: lease lost after submitting experiment" << out.experimentId << "for" << op.id;
         return Result::Lost;
      }

      int autoflowId = 0;
      if ( !runs->createRun( op, input, out, autoflowId, err ) )
      {
         ev["uncertain"] = "experiment submitted, but the LIMS run was not created: " + err;
         return end( lease, "UNCERTAIN", ev, Result::Uncertain );
      }
      ev["autoflow_id"] = autoflowId;
      keep( lease );

      const StoreResult b = store->bind( op.actorId, op.id, autoflowId, out.experimentId, 0, false );
      if ( !b.accepted() )
      {
         ev["uncertain"] = QString( "experiment submitted and run created, but not bound: %1 %2" ).arg( b.outcome, b.error );
         return end( lease, "UNCERTAIN", ev, Result::Uncertain );
      }
      return end( lease, "DONE", ev, Result::Done );
   }
}
