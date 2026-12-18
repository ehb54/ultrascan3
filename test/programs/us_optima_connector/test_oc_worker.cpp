//! \file test_oc_worker.cpp
//! The worker loop: plugin gate before any claim, routing by kind, handoff left to the plugin,
//! LIMS loss and the order of the queue.
#include "oc_fakes.h"
#include "oc_worker.h"

#include <QCryptographicHash>
#include <gtest/gtest.h>
#include <memory>

using namespace US_OptimaConnector;

namespace
{
   struct WorkerRig
   {
      FakeClock                         clock;
      FakeStore                         store{ &clock };
      FakeNative                        native;
      FakeLink                          link;
      FakeScans                         scans;
      FakeFeed                          feed;
      FakeSubmitter                     submitter;
      FakeGate                          gate;
      InstrumentContext                 ctx;
      QString                           worker{ QUuid::createUuid().toString( QUuid::WithoutBraces ) };
      std::unique_ptr<Observer>         obs;
      std::unique_ptr<CommandExecutor>  commands;
      std::unique_ptr<SubmitExecutor>   submits;
      std::unique_ptr<InstrumentWorker> w;

      WorkerRig()
      {
         ctx.instrumentId = 1;
         ctx.workerId     = worker;
         obs.reset( new Observer( ctx, &store, &native, &link, &scans, &feed, &clock ) );
         commands.reset( new CommandExecutor( ctx, &store, &link, obs.get(), &gate, &clock ) );
         submits.reset( new SubmitExecutor( ctx, &store, &submitter, &store, &gate, &clock ) );
         w.reset( new InstrumentWorker( ctx, worker, &store, obs.get(), commands.get(), submits.get(), &gate, &clock ) );
         native.addRun( 77, 41, 2 );
         link.beat( clock.now(), 2, 3 );
      }

      QString addSubmit()
      {
         const QString id = store.add( OpKind::Submit, 1 );
         ReviewedInput in;
         in.input         = "{\"contract\":1,\"marker\":\"lims:0123456789abcdef0123456789abcdef\"}";
         in.inputSha256   = QString::fromLatin1( QCryptographicHash::hash( in.input, QCryptographicHash::Sha256 ).toHex() );
         store.inputs[id] = in;
         return id;
      }

      void step( int secs = 1 )
      {
         clock.advance( secs );
         link.beat( clock.now(), link.hb.stage, link.hb.stages );
         w->tick( false );
      }
   };
}

TEST( Worker, DisabledPluginRefusesWithTheReasonAndClaimsNothingElse )
{
   WorkerRig     rig;
   const QString id = rig.store.add( OpKind::Stop, 1, 9, 77, 2 );
   rig.gate.ok      = false;
   rig.step();
   EXPECT_EQ( rig.store.row( id ).op.state, "FAILED" );
   EXPECT_TRUE( rig.store.row( id ).op.evidence.value( "refused" ).toString().contains( "not enabled" ) );
   EXPECT_TRUE( rig.link.written.isEmpty() );
   EXPECT_FALSE( rig.w->workerHealth().ok( "plugin" ) );
}

TEST( Worker, StopIsRoutedToTheCommandExecutor )
{
   WorkerRig     rig;
   const QString id = rig.store.add( OpKind::Stop, 1, 9, 77, 2 );
   rig.step();
   EXPECT_EQ( rig.link.written, QList<QByteArray>{ QByteArray( "9\n" ) } );
   EXPECT_TRUE( rig.commands->isActive( id ) );
   rig.native.runs[77].runStatus = 0;
   rig.step( 2 );
   EXPECT_EQ( rig.store.row( id ).op.state, "DONE" );
}

TEST( Worker, SubmitIsRoutedToTheSubmitExecutor )
{
   WorkerRig     rig;
   const QString id = rig.addSubmit();
   rig.step();
   EXPECT_EQ( rig.store.row( id ).op.state, "DONE" );
   EXPECT_EQ( rig.submitter.submits, 1 );
}

TEST( Worker, DispatchedSubmissionIsTakenBackAfterItsLeaseLapses )
{
   WorkerRig     rig;
   const QString id = rig.addSubmit();
   rig.store.row( id ).op.state = "DISPATCHED";
   rig.submitter.addMarked( "lims:0123456789abcdef0123456789abcdef" );
   rig.step();
   EXPECT_EQ( rig.store.row( id ).op.state, "DONE" );
   EXPECT_EQ( rig.submitter.inserts, 0 );
   EXPECT_FALSE( rig.store.calls.contains( "dispatch" ) );
}

TEST( Worker, TakenBackSubmissionWithThePluginDisabledIsUncertainNotFailed )
{
   WorkerRig     rig;
   const QString id = rig.addSubmit();
   rig.store.row( id ).op.state = "DISPATCHED";
   rig.gate.ok = false;
   rig.step();
   EXPECT_EQ( rig.store.row( id ).op.state, "UNCERTAIN" );
   EXPECT_EQ( rig.submitter.submits, 0 );
}

TEST( Worker, HandoffIsLeftForThePlugin )
{
   WorkerRig     rig;
   const QString id = rig.store.add( OpKind::Handoff, 1, 9 );
   rig.step();
   EXPECT_EQ( rig.store.row( id ).op.state, "PENDING" );
   EXPECT_TRUE( rig.store.row( id ).leaseOwner.isEmpty() );
}

TEST( Worker, LimsLossIsReportedAndNothingIsClaimed )
{
   WorkerRig     rig;
   const QString id    = rig.store.add( OpKind::Stop, 1, 9, 77, 2 );
   rig.store.connected = false;
   rig.step();
   EXPECT_FALSE( rig.w->workerHealth().ok( "lims" ) );
   EXPECT_EQ( rig.store.row( id ).op.state, "PENDING" );
   EXPECT_TRUE( rig.link.written.isEmpty() );
   rig.store.connected = true;
   rig.step();
   EXPECT_TRUE( rig.w->workerHealth().ok( "lims" ) );
}

TEST( Worker, ShutdownLeavesActiveCommandsUncertain )
{
   WorkerRig     rig;
   const QString id = rig.store.add( OpKind::Skip, 1, 9, 77, 2 );
   rig.step();
   rig.w->shutdown();
   EXPECT_EQ( rig.store.row( id ).op.state, "UNCERTAIN" );
   EXPECT_EQ( rig.link.written.size(), 1 );
}

TEST( Worker, StatusNamesTheInstrumentAndItsChannels )
{
   WorkerRig rig;
   rig.step();
   const QJsonObject s = rig.w->status();
   EXPECT_EQ( s.value( "instrument_id" ).toInt(), 1 );
   EXPECT_TRUE( s.contains( "health" ) );
}
