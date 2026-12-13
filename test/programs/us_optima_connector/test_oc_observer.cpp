//! \file test_oc_observer.cpp
//! Independent health of the database and TLS, snapshot keys, run discovery and binding, the live
//! feed's sequence numbers and epochs, status points and completion.
#include "oc_fakes.h"
#include "oc_observer.h"

#include <gtest/gtest.h>
#include <memory>

#include <QFile>
#include <QTemporaryDir>

using namespace US_OptimaConnector;

namespace
{
   struct ObserverRig
   {
      FakeClock                 clock;
      FakeStore                 store{ &clock };
      FakeNative                native;
      FakeLink                  link;
      FakeScans                 scans;
      FakeFeed                  feed;
      InstrumentContext         ctx;
      std::unique_ptr<Observer> obs;

      ObserverRig()
      {
         ctx.instance       = "uslims3_test";
         ctx.instrumentId   = 1;
         ctx.instrumentName = "Optima 1";
         ctx.startedMs      = 1000;
         obs.reset( new Observer( ctx, &store, &native, &link, &scans, &feed, &clock ) );
         link.beat( clock.now(), 2, 3 );
      }

      void bindWaiting( int autoflow = 9, int experiment = 41 )
      {
         Binding b;
         b.autoflowId   = autoflow;
         b.operationId  = "11111111-2222-4333-8444-555555555555";
         b.instrumentId = 1;
         b.experimentId = experiment;
         b.actorId      = 201;
         b.runName      = "bl-run2";
         b.expectedCellChannels = "2";
         b.expectedTriples      = "6";
         store.bindingList = { b };
      }

      void bindSelected( int run, int autoflow = 9, int experiment = 41 )
      {
         bindWaiting( autoflow, experiment );
         store.bindingList[0].runId      = run;
         store.bindingList[0].selected   = true;
         store.bindingList[0].runStarted = clock.now().addSecs( -100 );
      }

      void step( int secs )
      {
         clock.advance( secs );
         link.beat( clock.now(), link.hb.stage, link.hb.stages );
         obs->tick();
      }

      QString scanKey() const { return feed.epochs.last() + "|RI|2/A/280"; }
   };
}

TEST( Observer, DatabaseLossIsReportedApartFromTls )
{
   ObserverRig rig;
   rig.native.addRun( 77, 41, 2 );
   rig.obs->tick();
   EXPECT_TRUE( rig.obs->health().ok( "db" ) );
   EXPECT_TRUE( rig.obs->health().ok( "tls" ) );

   rig.native.up = false;
   rig.step( 1 );
   EXPECT_FALSE( rig.obs->health().ok( "db" ) );
   EXPECT_TRUE( rig.obs->health().channel( "db" ).reason.contains( "connection refused" ) );
   EXPECT_TRUE( rig.obs->health().ok( "tls" ) );
   EXPECT_FALSE( rig.store.lastOk["0|db"] );
   EXPECT_TRUE( rig.store.lastOk["0|tls"] );
}

TEST( Observer, SilentTlsServerIsStale )
{
   ObserverRig rig;
   rig.native.addRun( 77, 41, 2 );
   rig.obs->tick();
   rig.clock.advance( rig.ctx.timing.heartbeatStaleSeconds + 1 );
   rig.obs->tick();
   EXPECT_FALSE( rig.obs->health().ok( "tls" ) );
   EXPECT_TRUE( rig.obs->health().channel( "tls" ).reason.contains( "no status message" ) );
   EXPECT_TRUE( rig.obs->health().ok( "db" ) );
}

TEST( Observer, UnverifiedSessionIsRetriedAtTheReconnectInterval )
{
   ObserverRig rig;
   rig.link.verified   = false;
   rig.link.canConnect = false;
   rig.obs->tick();
   EXPECT_EQ( rig.link.connects, 1 );
   EXPECT_TRUE( rig.obs->health().channel( "tls" ).reason.contains( "connection refused" ) );
   rig.step( 1 );
   EXPECT_EQ( rig.link.connects, 1 );
   rig.step( rig.ctx.timing.reconnectSeconds );
   EXPECT_EQ( rig.link.connects, 2 );
}

TEST( Observer, TheTlsReasonIsPrefixedOnceBetweenReconnectAttempts )
{
   ObserverRig rig;
   rig.link.verified   = false;
   rig.link.canConnect = false;
   rig.obs->tick();
   for ( int ii = 0; ii < 3; ii++ )
      rig.step( 1 );
   EXPECT_EQ( rig.obs->health().channel( "tls" ).reason, "TLS: connection refused" );
}

TEST( Observer, InstrumentSnapshotsCarryThePluginsKeys )
{
   ObserverRig rig;
   rig.native.addRun( 77, 41, 2, "bl-run2" );
   rig.obs->tick();
   const QJsonObject db  = rig.store.lastSnapshot["0|db"];
   const QJsonObject tls = rig.store.lastSnapshot["0|tls"];
   EXPECT_EQ( db.value( "run_id" ).toInt(), 77 );
   EXPECT_EQ( db.value( "run_status" ).toInt(), 2 );
   EXPECT_EQ( db.value( "experiment_id" ).toInt(), 41 );
   EXPECT_EQ( tls.value( "stage" ).toInt(), 2 );
   EXPECT_EQ( tls.value( "stages" ).toInt(), 3 );
   EXPECT_DOUBLE_EQ( tls.value( "rpm" ).toDouble(), 45000.0 );
   EXPECT_TRUE( tls.value( "omega2t" ).isDouble() );
   EXPECT_TRUE( tls.value( "elapsed" ).isDouble() );
   EXPECT_EQ( tls.value( "running_scan" ).toInt(), 4 );
   EXPECT_EQ( tls.value( "total_scans" ).toInt(), 9 );
}

TEST( Observer, HeadNamesThePluginHostsInstanceId )
{
   // The plugin reads the head only when run.instance is its instance ID, not the database name
   QTemporaryDir dir;
   QFile         f( dir.filePath( "instance-id" ) );
   ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
   f.write( "bb3493d4-d1ba-4da6-a3e8-df0d34ca2f78\n" );
   f.close();
   ObserverRig rig;
   rig.ctx.instanceIdFile = f.fileName();
   rig.obs.reset( new Observer( rig.ctx, &rig.store, &rig.native, &rig.link, &rig.scans, &rig.feed, &rig.clock ) );
   rig.native.addRun( 77, 41, 2 );
   rig.bindSelected( 77 );
   rig.scans.make( 1 );
   rig.obs->tick();
   EXPECT_EQ( rig.feed.heads[9]["run"].toObject().value( "instance" ).toString(), "bb3493d4-d1ba-4da6-a3e8-df0d34ca2f78" );
}

TEST( Observer, HeadCountsAreNumbers )
{
   ObserverRig rig;
   rig.native.addRun( 77, 41, 2 );
   rig.bindSelected( 77 );
   rig.scans.make( 1 );
   rig.obs->tick();
   const QJsonObject head = rig.feed.heads[9];
   EXPECT_EQ( head["run"].toObject().value( "expected_cellchannels" ).toInt( -1 ), 2 );
   EXPECT_EQ( head["run"].toObject().value( "expected_triples" ).toInt( -1 ), 6 );
   const QJsonObject hb = head["heartbeat"].toObject();
   EXPECT_TRUE( hb.value( "omega2t" ).isDouble() );
   EXPECT_TRUE( hb.value( "running_scan" ).isDouble() );
   EXPECT_TRUE( hb.value( "total_scans" ).isDouble() );
}

TEST( Observer, NoRunMeansNullRunId )
{
   ObserverRig rig;
   rig.obs->tick();
   EXPECT_TRUE( rig.store.lastSnapshot["0|db"].value( "run_id" ).isNull() );
   EXPECT_TRUE( rig.store.lastSnapshot["0|db"].value( "run_status" ).isNull() );
}

TEST( Observer, WaitingExperimentIsBoundWhenItsOnlyRunAppears )
{
   ObserverRig rig;
   rig.bindWaiting();
   rig.obs->tick();
   EXPECT_TRUE( rig.store.bindCalls.isEmpty() );
   EXPECT_TRUE( rig.feed.heads[9].value( "progress" ).toString().contains( "start this method scan" ) );
   EXPECT_TRUE( rig.feed.heads[9].value( "run" ).toObject().value( "run_id" ).isNull() );

   rig.native.addRun( 77, 41, 2 );
   rig.step( rig.ctx.timing.observationRecordSeconds );
   ASSERT_EQ( rig.store.bindCalls.size(), 1 );
   const QVariantList b = rig.store.bindCalls.first();
   EXPECT_EQ( b[0].toInt(), 201 );
   EXPECT_EQ( b[3].toInt(), 41 );
   EXPECT_EQ( b[4].toInt(), 77 );
   EXPECT_TRUE( b[5].toBool() );
   EXPECT_EQ( rig.obs->followedRuns(), QList<int>{ 9 } );
}

TEST( Observer, SeveralRunsOfOneExperimentAreAllRecordedAndNoneSelected )
{
   ObserverRig rig;
   rig.bindWaiting();
   rig.native.addRun( 77, 41, 5 );
   rig.native.addRun( 78, 41, 2 );
   rig.obs->tick();
   ASSERT_EQ( rig.store.bindCalls.size(), 2 );
   EXPECT_EQ( rig.store.bindCalls[0][4].toInt(), 77 );
   EXPECT_EQ( rig.store.bindCalls[1][4].toInt(), 78 );
   EXPECT_FALSE( rig.store.bindCalls[0][5].toBool() );
   EXPECT_FALSE( rig.store.bindCalls[1][5].toBool() );
   EXPECT_TRUE( rig.feed.heads[9].value( "progress" ).toString().contains( "operator chooses" ) );

   // Recorded once; nothing is selected on later passes either
   rig.step( rig.ctx.timing.observationRecordSeconds );
   EXPECT_EQ( rig.store.bindCalls.size(), 2 );
}

TEST( Observer, LaterRunsAfterTheSelectedOneAreRecordedUnselected )
{
   ObserverRig rig;
   rig.bindWaiting();
   rig.native.addRun( 77, 41, 2 );
   rig.obs->tick();
   ASSERT_EQ( rig.store.bindCalls.size(), 1 );
   EXPECT_TRUE( rig.store.bindCalls[0][5].toBool() );

   // The store now reports run 77 selected; a second run of the experiment starts
   rig.bindSelected( 77 );
   rig.native.addRun( 79, 41, 2 );
   rig.step( rig.ctx.timing.observationRecordSeconds );
   ASSERT_EQ( rig.store.bindCalls.size(), 2 );
   EXPECT_EQ( rig.store.bindCalls[1][4].toInt(), 79 );
   EXPECT_FALSE( rig.store.bindCalls[1][5].toBool() );
   EXPECT_EQ( rig.obs->followedRuns(), QList<int>{ 9 } );
   EXPECT_EQ( rig.feed.heads[9]["run"].toObject().value( "run_id" ).toInt(), 77 );
   EXPECT_TRUE( rig.native.runs.contains( 79 ) );

   rig.step( rig.ctx.timing.observationRecordSeconds );
   EXPECT_EQ( rig.store.bindCalls.size(), 2 );
}

TEST( Observer, TheSelectedRunIsFollowedWhenTheStoreAlsoListsAnUnselectedOne )
{
   // optima_run_bindings returns one row per binding, ordered by binding ID: the selected run, then a later unselected run
   ObserverRig rig;
   rig.bindSelected( 77 );
   Binding later  = rig.store.bindingList[0];
   later.runId    = 79;
   later.selected = false;
   rig.store.bindingList << later;
   rig.native.addRun( 77, 41, 2 );
   rig.native.addRun( 79, 41, 2 );
   rig.obs->tick();
   EXPECT_EQ( rig.obs->followedRuns(), QList<int>{ 9 } );
   EXPECT_EQ( rig.feed.heads[9]["run"].toObject().value( "run_id" ).toInt(), 77 );
   rig.step( rig.ctx.timing.observationRecordSeconds );
   EXPECT_EQ( rig.feed.heads[9]["run"].toObject().value( "run_id" ).toInt(), 77 );
   for ( const QVariantList& c : rig.store.bindCalls )
      EXPECT_FALSE( c[5].toBool() ) << "run " << c[4].toInt() << " was bound selected";
}

TEST( Observer, ScansArePublishedOnceWithSequenceNumbers )
{
   ObserverRig rig;
   rig.native.addRun( 77, 41, 2 );
   rig.bindSelected( 77 );
   rig.scans.make( 3 );
   rig.obs->tick();
   ASSERT_EQ( rig.feed.scans[rig.scanKey()].size(), 3 );
   EXPECT_EQ( rig.feed.scans[rig.scanKey()][2].value( "seq" ).toInt(), 3 );
   EXPECT_EQ( rig.feed.radius[rig.scanKey()].size(), 4 );

   rig.scans.make( 5 );
   rig.step( rig.ctx.timing.scanReadSeconds );
   const QList<QJsonObject> all = rig.feed.scans[rig.scanKey()];
   ASSERT_EQ( all.size(), 5 );
   EXPECT_EQ( all[3].value( "seq" ).toInt(), 4 );
   EXPECT_EQ( all[4].value( "seq" ).toInt(), 5 );
   EXPECT_EQ( rig.feed.epochs.size(), 1 );

   const QJsonObject head    = rig.feed.heads[9];
   const QJsonObject triple  = head["optics"].toArray()[0].toObject()["triples"].toArray()[0].toObject();
   EXPECT_EQ( head.value( "epoch" ).toString(), rig.feed.epochs.last() );
   EXPECT_EQ( triple.value( "key" ).toString(), "2/A/280" );
   EXPECT_EQ( triple.value( "last_seq" ).toInt(), 5 );
   EXPECT_DOUBLE_EQ( triple["extent"].toObject().value( "xmin" ).toDouble(), 5.8 );
   EXPECT_DOUBLE_EQ( triple["extent"].toObject().value( "ymax" ).toDouble(), 3.5 );
}

TEST( Observer, ChangedGridStartsANewEpochAndRepublishes )
{
   ObserverRig rig;
   rig.native.addRun( 77, 41, 2 );
   rig.bindSelected( 77 );
   rig.scans.make( 3 );
   rig.obs->tick();
   const QString first = rig.feed.epochs.last();

   rig.scans.make( 4, 5.85 );
   rig.step( rig.ctx.timing.scanReadSeconds );
   EXPECT_EQ( rig.feed.epochs.size(), 2 );
   EXPECT_NE( rig.feed.epochs.last(), first );
   EXPECT_EQ( rig.feed.scans[rig.scanKey()].size(), 4 );
   EXPECT_EQ( rig.feed.scans[rig.scanKey()][0].value( "seq" ).toInt(), 1 );
   EXPECT_EQ( rig.feed.heads[9].value( "epoch" ).toString(), rig.feed.epochs.last() );
}

TEST( Observer, StatusPointsFollowTheHeartbeatOfTheBoundRun )
{
   ObserverRig rig;
   rig.native.addRun( 77, 41, 2 );
   rig.bindSelected( 77 );
   rig.scans.make( 1 );
   rig.obs->tick();
   rig.step( 1 );
   rig.obs->tick();  // the same heartbeat adds nothing
   const QList<QJsonObject> pts = rig.feed.system[rig.feed.epochs.last()];
   ASSERT_EQ( pts.size(), 2 );
   EXPECT_EQ( pts[1].value( "seq" ).toInt(), 2 );
   EXPECT_EQ( pts[1].value( "source" ).toString(), "tls" );
   EXPECT_DOUBLE_EQ( pts[1].value( "elapsed_s" ).toDouble(), 101.0 );
   EXPECT_EQ( rig.feed.heads[9].value( "system_last_seq" ).toInt(), 2 );
}

TEST( Observer, CompletionIsRecordedAfterAFinalRead )
{
   ObserverRig rig;
   rig.native.addRun( 77, 41, 2 );
   rig.bindSelected( 77 );
   rig.scans.make( 2 );
   rig.obs->tick();
   const int reads = rig.scans.reads;

   rig.native.runs[77].runStatus = 5;
   rig.scans.make( 3 );
   rig.step( rig.ctx.timing.observationRecordSeconds );
   EXPECT_EQ( rig.scans.reads, reads + 1 );
   const QJsonObject completion = rig.feed.heads[9].value( "completion" ).toObject();
   EXPECT_TRUE( completion.value( "ended" ).toBool() );
   EXPECT_EQ( completion.value( "state" ).toString(), "complete" );
   EXPECT_TRUE( completion.value( "final_read" ).toBool() );
   const QJsonObject runDb = rig.store.lastSnapshot["77|db"];
   EXPECT_EQ( runDb.value( "run_status" ).toInt(), 5 );
   EXPECT_TRUE( runDb["completion"].toObject().value( "ended" ).toBool() );
   EXPECT_EQ( rig.feed.scans[rig.scanKey()].size(), 3 );

   rig.step( rig.ctx.timing.scanReadSeconds );
   EXPECT_EQ( rig.scans.reads, reads + 1 );
}

TEST( Observer, AbortIsRecordedAsAborted )
{
   ObserverRig rig;
   rig.native.addRun( 77, 41, 2 );
   rig.bindSelected( 77 );
   rig.scans.make( 2 );
   rig.obs->tick();
   rig.native.runs[77].runStatus = 0;
   rig.step( rig.ctx.timing.observationRecordSeconds );
   EXPECT_EQ( rig.feed.heads[9]["completion"].toObject().value( "state" ).toString(), "aborted" );
}

TEST( Observer, ControlsAreEligibleOnlyForAnAcquiringCurrentRun )
{
   ObserverRig rig;
   rig.native.addRun( 77, 41, 2 );
   rig.bindSelected( 77 );
   rig.scans.make( 1 );
   rig.obs->tick();
   EXPECT_TRUE( rig.feed.heads[9]["controls"].toObject()["stop"].toObject().value( "eligible" ).toBool() );

   rig.clock.advance( rig.ctx.timing.heartbeatStaleSeconds + 1 );
   rig.obs->tick();
   const QJsonObject stop = rig.feed.heads[9]["controls"].toObject()["stop"].toObject();
   EXPECT_FALSE( stop.value( "eligible" ).toBool() );
   EXPECT_TRUE( stop.value( "reason" ).toString().contains( "status message" ) );
}

TEST( Observer, FreshObservationForACommand )
{
   ObserverRig rig;
   rig.native.addRun( 77, 41, 2 );
   const Observation o = rig.obs->observe( 77 );
   EXPECT_TRUE( o.valid() );
   EXPECT_EQ( o.currentRunId, 77 );
   EXPECT_EQ( o.runStatus, 2 );
   EXPECT_EQ( o.stage, 2 );
   EXPECT_EQ( o.stages, 3 );
   EXPECT_EQ( o.source, "db+tls" );

   rig.clock.advance( rig.ctx.timing.heartbeatStaleSeconds + 1 );
   const Observation dbOnly = rig.obs->observe( 77 );
   EXPECT_EQ( dbOnly.source, "db" );
   EXPECT_FALSE( dbOnly.tlsAt.isValid() );
   EXPECT_EQ( dbOnly.stage, -1 );

   rig.native.up = false;
   EXPECT_FALSE( rig.obs->observe( 77 ).valid() );
}

TEST( Observer, BindingThatLeavesLiveUpdateIsNoLongerFollowed )
{
   ObserverRig rig;
   rig.native.addRun( 77, 41, 2 );
   rig.bindSelected( 77 );
   rig.scans.make( 1 );
   rig.obs->tick();
   rig.store.bindingList.clear();
   rig.step( rig.ctx.timing.observationRecordSeconds );
   EXPECT_TRUE( rig.obs->followedRuns().isEmpty() );
}
