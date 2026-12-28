//! \file test_oc_command_executor.cpp
//! Stop and skip: refusals before dispatch, dispatch before the write, one write per operation,
//! delivery classification, audit, observed outcome, shutdown and restart recovery.
#include "oc_command_executor.h"
#include "oc_fakes.h"

#include <gtest/gtest.h>
#include <memory>

using namespace US_OptimaConnector;

namespace
{
   struct CommandRig
   {
      FakeClock                        clock;
      FakeStore                        store{ &clock };
      FakeLink                         link;
      FakeObservations                 obs;
      FakeGate                         gate;
      InstrumentContext                ctx;
      QString                          worker{ QUuid::createUuid().toString( QUuid::WithoutBraces ) };
      std::unique_ptr<CommandExecutor> ex;

      CommandRig()
      {
         ctx.instrumentId = 1;
         ctx.workerId     = worker;
         rebuild();
         fresh( 77, 2, 3, 2 );
      }

      void rebuild( const QString& id = QString() )
      {
         if ( !id.isEmpty() )
         {
            worker       = id;
            ctx.workerId = id;
         }
         ex.reset( new CommandExecutor( ctx, &store, &link, &obs, &gate, &clock ) );
      }

      void fresh( int run, int stage, int stages, int status )
      {
         obs.next               = Observation();
         obs.next.observedAt    = clock.now();
         obs.next.dbAt          = clock.now();
         obs.next.tlsAt         = clock.now();
         obs.next.currentRunId  = run;
         obs.next.currentStatus = status;
         obs.next.runStatus     = status;
         obs.next.stage         = stage;
         obs.next.stages        = stages;
         obs.next.source        = "db+tls";
      }

      Lease claim( const QString& id )
      {
         const StoreResult r = store.claim( worker, id, ctx.timing.leaseSeconds );
         Lease             l;
         l.operationId = id;
         l.worker      = worker;
         l.generation  = r.generation;
         l.expires     = r.leaseExpires;
         return l;
      }

      Operation op( const QString& id )
      {
         Operation o;
         QString   err;
         store.operation( id, o, err );
         return o;
      }

      QString add( OpKind kind, int stage = 2 ) { return store.add( kind, 1, 9, 77, stage ); }

      //! Advances and observes the run with \p status at \p stage, then settles
      void later( int secs, int stage, int status, int run = 77 )
      {
         clock.advance( secs );
         fresh( run, stage, 3, status );
         ex->tick();
      }
   };
}

TEST( CommandExecutor, LineBytesAreTheDesktops )
{
   EXPECT_EQ( CommandExecutor::line( OpKind::Stop ), QByteArray( "9\n" ) );
   EXPECT_EQ( CommandExecutor::line( OpKind::Skip ), QByteArray( "6\n" ) );
   EXPECT_TRUE( CommandExecutor::line( OpKind::Submit ).isEmpty() );
}

TEST( CommandExecutor, DeliveredStopIsDispatchedBeforeTheWriteAuditedAndObserved )
{
   CommandRig  rig;
   const QString id = rig.add( OpKind::Stop );
   QString       stateAtWrite;
   rig.link.onWrite = [&]() { stateAtWrite = rig.store.row( id ).op.state; };

   EXPECT_EQ( rig.ex->start( rig.claim( id ), rig.op( id ) ), CommandExecutor::Start::Observing );
   EXPECT_EQ( stateAtWrite, "DISPATCHED" );
   ASSERT_EQ( rig.link.written.size(), 1 );
   EXPECT_EQ( rig.link.written.first(), QByteArray( "9\n" ) );
   EXPECT_EQ( rig.store.row( id ).transport, "DELIVERED" );
   EXPECT_EQ( rig.store.row( id ).audits, 1 );
   EXPECT_EQ( rig.store.row( id ).op.state, "DISPATCHED" );

   rig.later( 3, 2, 0 );
   EXPECT_EQ( rig.store.row( id ).observed, "APPLIED" );
   EXPECT_EQ( rig.store.row( id ).op.state, "DONE" );
   EXPECT_EQ( rig.ex->activeCount(), 0 );
   EXPECT_EQ( rig.link.written.size(), 1 );
}

TEST( CommandExecutor, StaleIntentIsRefusedAndNothingIsSent )
{
   CommandRig    rig;
   const QString id = rig.add( OpKind::Stop );
   rig.clock.advance( rig.ctx.timing.maxQueueSeconds + 1 );
   rig.fresh( 77, 2, 3, 2 );
   EXPECT_EQ( rig.ex->start( rig.claim( id ), rig.op( id ) ), CommandExecutor::Start::Refused );
   EXPECT_TRUE( rig.link.written.isEmpty() );
   EXPECT_EQ( rig.store.row( id ).op.state, "FAILED" );
   EXPECT_TRUE( rig.store.row( id ).op.evidence.value( "refused" ).toString().contains( "older than" ) );
   EXPECT_FALSE( rig.store.calls.contains( "dispatch" ) );
}

TEST( CommandExecutor, UnavailablePluginIsRefusedWithItsReason )
{
   CommandRig    rig;
   const QString id = rig.add( OpKind::Skip );
   rig.gate.ok      = false;
   EXPECT_EQ( rig.ex->start( rig.claim( id ), rig.op( id ) ), CommandExecutor::Start::Refused );
   EXPECT_TRUE( rig.link.written.isEmpty() );
   EXPECT_TRUE( rig.store.row( id ).op.evidence.value( "refused" ).toString().contains( "not enabled" ) );
}

TEST( CommandExecutor, NoVerifiedSessionIsRefusedBeforeDispatch )
{
   CommandRig    rig;
   const QString id    = rig.add( OpKind::Stop );
   rig.link.verified   = false;
   rig.link.canConnect = false;
   rig.link.connectReason = "the peer's certificate is not trusted";
   EXPECT_EQ( rig.ex->start( rig.claim( id ), rig.op( id ) ), CommandExecutor::Start::Refused );
   EXPECT_FALSE( rig.store.calls.contains( "dispatch" ) );
   EXPECT_TRUE( rig.store.row( id ).op.evidence.value( "refused" ).toString().contains( "not trusted" ) );
}

TEST( CommandExecutor, MissingFreshObservationIsRefused )
{
   CommandRig    rig;
   const QString id = rig.add( OpKind::Stop );
   rig.obs.next.tlsAt = QDateTime();
   EXPECT_EQ( rig.ex->start( rig.claim( id ), rig.op( id ) ), CommandExecutor::Start::Refused );
   rig.fresh( 77, 2, 3, 2 );
   const QString id2 = rig.add( OpKind::Stop );
   rig.obs.next.observedAt = rig.clock.now().addSecs( -rig.ctx.timing.freshSeconds - 1 );
   EXPECT_EQ( rig.ex->start( rig.claim( id2 ), rig.op( id2 ) ), CommandExecutor::Start::Refused );
   EXPECT_TRUE( rig.link.written.isEmpty() );
}

TEST( CommandExecutor, StageMovedOnIsRefusedByTheDispatchCheck )
{
   CommandRig    rig;
   const QString id = rig.add( OpKind::Skip, 2 );
   rig.fresh( 77, 3, 3, 2 );
   EXPECT_EQ( rig.ex->start( rig.claim( id ), rig.op( id ) ), CommandExecutor::Start::Refused );
   EXPECT_EQ( rig.store.row( id ).op.state, "REFUSED" );
   EXPECT_TRUE( rig.link.written.isEmpty() );
}

TEST( CommandExecutor, RunNotAcquiringPassesNoRunToTheDispatchCheck )
{
   CommandRig    rig;
   const QString id = rig.add( OpKind::Stop );
   rig.fresh( 77, 2, 3, 5 );
   EXPECT_EQ( rig.ex->start( rig.claim( id ), rig.op( id ) ), CommandExecutor::Start::Refused );
   EXPECT_EQ( rig.store.row( id ).op.state, "REFUSED" );
   EXPECT_TRUE( rig.link.written.isEmpty() );
}

TEST( CommandExecutor, UnconfirmedDispatchMarkSendsNothing )
{
   CommandRig    rig;
   const QString id = rig.add( OpKind::Stop );
   rig.store.failOnce << "dispatch";
   EXPECT_EQ( rig.ex->start( rig.claim( id ), rig.op( id ) ), CommandExecutor::Start::NotSent );
   EXPECT_TRUE( rig.link.written.isEmpty() );
}

TEST( CommandExecutor, NothingSentIsUndeliveredAndNotAudited )
{
   CommandRig    rig;
   const QString id   = rig.add( OpKind::Stop );
   rig.link.writeStatus = WriteResult::NotSent;
   EXPECT_EQ( rig.ex->start( rig.claim( id ), rig.op( id ) ), CommandExecutor::Start::Undelivered );
   EXPECT_EQ( rig.store.row( id ).transport, "NOT_DELIVERED" );
   EXPECT_EQ( rig.store.row( id ).observed, "NOT_APPLIED" );
   EXPECT_EQ( rig.store.row( id ).op.state, "FAILED" );
   EXPECT_EQ( rig.store.row( id ).audits, 0 );
}

TEST( CommandExecutor, UncertainSkipIsAuditedAndClassifiedFromTheNextStage )
{
   CommandRig    rig;
   const QString id   = rig.add( OpKind::Skip, 2 );
   rig.link.writeStatus = WriteResult::Uncertain;
   EXPECT_EQ( rig.ex->start( rig.claim( id ), rig.op( id ) ), CommandExecutor::Start::Observing );
   EXPECT_EQ( rig.store.row( id ).transport, "UNCERTAIN" );
   EXPECT_TRUE( rig.store.row( id ).uncertain );
   EXPECT_EQ( rig.store.row( id ).audits, 1 );

   rig.later( 2, 2, 2 );
   EXPECT_TRUE( rig.store.row( id ).observed.isEmpty() );
   rig.later( 2, 3, 2 );
   EXPECT_EQ( rig.store.row( id ).observed, "APPLIED" );
   EXPECT_TRUE( rig.store.row( id ).observedEvidence.value( "note" ).toString().contains( "natural stage end" ) );
}

TEST( CommandExecutor, NoChangeToTheEndOfTheWindowIsNotApplied )
{
   CommandRig    rig;
   const QString id = rig.add( OpKind::Stop );
   rig.ex->start( rig.claim( id ), rig.op( id ) );
   for ( int tt = 0; tt < rig.ctx.timing.observeSeconds; tt += 5 )
      rig.later( 5, 2, 2 );
   rig.later( 1, 2, 2 );
   EXPECT_EQ( rig.store.row( id ).observed, "NOT_APPLIED" );
   EXPECT_EQ( rig.store.row( id ).op.state, "FAILED" );
}

TEST( CommandExecutor, AnotherRunCurrentIsIndeterminate )
{
   CommandRig    rig;
   const QString id = rig.add( OpKind::Stop );
   rig.ex->start( rig.claim( id ), rig.op( id ) );
   rig.later( 3, 1, 2, 78 );
   EXPECT_EQ( rig.store.row( id ).observed, "INDETERMINATE" );
   EXPECT_EQ( rig.store.row( id ).op.state, "UNCERTAIN" );
}

TEST( CommandExecutor, LeaseIsRenewedWhileObserving )
{
   CommandRig    rig;
   const QString id = rig.add( OpKind::Stop );
   rig.ex->start( rig.claim( id ), rig.op( id ) );
   const QDateTime before = rig.store.row( id ).leaseExpires;
   rig.later( rig.ctx.timing.leaseSeconds / 2, 2, 2 );
   EXPECT_GT( rig.store.row( id ).leaseExpires, before );
}

TEST( CommandExecutor, AuditFailureIsRetriedAndNoted )
{
   CommandRig    rig;
   const QString id = rig.add( OpKind::Stop );
   rig.store.failOnce << "audit";
   rig.ex->start( rig.claim( id ), rig.op( id ) );
   EXPECT_EQ( rig.store.row( id ).audits, 0 );
   rig.later( 1, 2, 2 );
   EXPECT_EQ( rig.store.row( id ).audits, 1 );
}

TEST( CommandExecutor, ShutdownLeavesItUncertainAndARestartObservesWithoutResending )
{
   CommandRig    rig;
   const QString id = rig.add( OpKind::Stop );
   rig.ex->start( rig.claim( id ), rig.op( id ) );
   rig.ex->shutdown();
   EXPECT_EQ( rig.store.row( id ).op.state, "UNCERTAIN" );
   EXPECT_TRUE( rig.store.row( id ).observed.isEmpty() );

   // A new process with a new worker ID adopts it from the instrument's command slot
   rig.rebuild( QUuid::createUuid().toString( QUuid::WithoutBraces ) );
   rig.later( 10, 2, 0 );
   EXPECT_EQ( rig.store.row( id ).observed, "APPLIED" );
   EXPECT_TRUE( rig.store.row( id ).observedEvidence.value( "recovered" ).toBool() );
   EXPECT_EQ( rig.link.written.size(), 1 );
}

TEST( CommandExecutor, DeadWorkerIsRecoveredAsUncertainAndNeverResent )
{
   CommandRig    rig;
   const QString id = rig.add( OpKind::Stop );
   rig.ex->start( rig.claim( id ), rig.op( id ) );

   // The process dies: no shutdown. Its lease expires and recovery marks the command uncertain.
   rig.rebuild( QUuid::createUuid().toString( QUuid::WithoutBraces ) );
   rig.clock.advance( rig.ctx.timing.leaseSeconds + 1 );
   EXPECT_EQ( rig.store.recover().count2, 1 );
   EXPECT_EQ( rig.store.row( id ).op.state, "UNCERTAIN" );
   EXPECT_EQ( rig.store.claim( rig.worker, id, 30 ).outcome, "STATUS_CHANGED" );

   rig.later( 1, 2, 5 );
   EXPECT_EQ( rig.store.row( id ).observed, "APPLIED" );
   EXPECT_EQ( rig.link.written.size(), 1 );
}

TEST( CommandExecutor, RecoveryDuringObservationContinuesWithoutTheLease )
{
   CommandRig    rig;
   const QString id = rig.add( OpKind::Stop );
   rig.ex->start( rig.claim( id ), rig.op( id ) );
   // The renewal is missed long enough for another worker's recovery to take the operation
   rig.clock.advance( rig.ctx.timing.leaseSeconds + 1 );
   rig.store.recover();
   rig.later( 1, 2, 2 );
   EXPECT_TRUE( rig.store.row( id ).observed.isEmpty() );
   rig.later( 2, 2, 0 );
   EXPECT_EQ( rig.store.row( id ).observed, "APPLIED" );
}
