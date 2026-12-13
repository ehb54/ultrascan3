//! \file test_oc_submit_executor.cpp
//! Submission reconciled by the job's marker (SUBMISSION.md): search first, insert only when no
//! experiment carries it, adopt exactly one, never choose among several, and never by Name.
#include "oc_fakes.h"
#include "oc_submit_executor.h"

#include <QCryptographicHash>
#include <gtest/gtest.h>
#include <memory>

using namespace US_OptimaConnector;

namespace
{
   const QString kMarker = "lims:7f9ba219a636061dda67c22c8727ce4e";
   using Step            = FakeSubmitter::Step;

   struct SubmitRig
   {
      FakeClock                       clock;
      FakeStore                       store{ &clock };
      FakeSubmitter                   submitter;
      FakeGate                        gate;
      InstrumentContext               ctx;
      QString                         worker{ QUuid::createUuid().toString( QUuid::WithoutBraces ) };
      std::unique_ptr<SubmitExecutor> ex;
      QString                         id;

      explicit SubmitRig( const QString& marker = kMarker )
      {
         ctx.instrumentId = 1;
         ctx.workerId     = worker;
         ex.reset( new SubmitExecutor( ctx, &store, &submitter, &store, &gate, &clock ) );
         id = store.add( OpKind::Submit, 1 );
         setInput( QString( "{\"contract\":1,\"operation_id\":\"%1\",\"marker\":\"%2\",\"protocol_xml\":\"<p/>\","
                            "\"rotor_holes\":8}" ).arg( id, marker ).toUtf8() );
      }

      void setInput( const QByteArray& json )
      {
         ReviewedInput in;
         in.input         = json;
         in.inputSha256   = QString::fromLatin1( QCryptographicHash::hash( in.input, QCryptographicHash::Sha256 ).toHex() );
         store.inputs[id] = in;
      }

      SubmitExecutor::Result run()
      {
         const StoreResult r = store.claim( worker, id, ctx.timing.leaseSeconds );
         Lease             l;
         l.operationId = id;
         l.worker      = worker;
         l.generation  = r.generation;
         Operation op;
         QString   err;
         store.operation( id, op, err );
         return ex->run( l, op );
      }

      FakeStore::Row& row() { return store.row( id ); }
      QJsonObject     ev() { return row().op.evidence; }
   };
}

TEST( SubmitExecutor, NoMarkedExperimentIsCreatedWithTheJobsMarker )
{
   SubmitRig rig;
   QString   stateAtSubmit;
   rig.submitter.onSubmit = [&]() { stateAtSubmit = rig.row().op.state; };

   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Done );
   EXPECT_EQ( stateAtSubmit, "DISPATCHED" );
   EXPECT_EQ( rig.submitter.markers, QStringList{ kMarker } );
   ASSERT_EQ( rig.submitter.table.size(), 1 );
   EXPECT_TRUE( rig.submitter.table.first().comments.endsWith( " [" + kMarker + "]" ) );
   EXPECT_EQ( rig.row().op.state, "DONE" );
   EXPECT_EQ( rig.ev().value( "submit_outcome" ).toString(), "CREATED" );
   EXPECT_EQ( rig.ev().value( "experiment_id" ).toInt(), 41 );
   EXPECT_EQ( rig.ev().value( "autoflow_id" ).toInt(), 900 );
   ASSERT_EQ( rig.store.bindCalls.size(), 1 );
   const QVariantList b = rig.store.bindCalls.first();
   EXPECT_EQ( b[0].toInt(), 201 );       // acting for the operator
   EXPECT_EQ( b[2].toInt(), 900 );
   EXPECT_EQ( b[3].toInt(), 41 );
   EXPECT_EQ( b[4].toInt(), 0 );         // waiting for the instrument: no run yet
   EXPECT_FALSE( b[5].toBool() );
}

TEST( SubmitExecutor, ExistingMarkedExperimentIsFoundNotInsertedAgain )
{
   SubmitRig rig;
   rig.submitter.nextId = 60;
   rig.submitter.addMarked( kMarker );
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Done );
   EXPECT_EQ( rig.submitter.inserts, 0 );
   EXPECT_EQ( rig.ev().value( "submit_outcome" ).toString(), "FOUND" );
   EXPECT_EQ( rig.store.createdFor, QList<int>{ 60 } );
}

TEST( SubmitExecutor, SameNameWithoutTheMarkerIsNeverChosen )
{
   SubmitRig rig;
   // Experiments of the same run name, one of them newer, but none with this job's marker
   rig.submitter.table << FakeSubmitter::Experiment{ 39, "Run by Op: bl-run2 based on project P" }
                       << FakeSubmitter::Experiment{ 40, "Run by Op: bl-run2 based on project P [lims:00000000000000000000000000000000]" };
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Done );
   EXPECT_EQ( rig.submitter.inserts, 1 );
   EXPECT_EQ( rig.store.createdFor, QList<int>{ 41 } );
}

TEST( SubmitExecutor, SeveralMarkedExperimentsAreAmbiguousForAPerson )
{
   SubmitRig rig;
   rig.submitter.addMarked( kMarker );
   rig.submitter.addMarked( kMarker );
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Uncertain );
   EXPECT_EQ( rig.row().op.state, "UNCERTAIN" );
   EXPECT_EQ( rig.ev().value( "candidates" ).toArray().size(), 2 );
   EXPECT_EQ( rig.submitter.inserts, 0 );
   EXPECT_TRUE( rig.store.createdFor.isEmpty() );
}

TEST( SubmitExecutor, MissingOrMalformedMarkerIsRefusedBeforeDispatch )
{
   SubmitRig rig( "lims:XYZ" );
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Refused );
   EXPECT_FALSE( rig.store.calls.contains( "dispatch" ) );
   EXPECT_EQ( rig.submitter.submits, 0 );

   SubmitRig bare;
   bare.setInput( "{\"contract\":1,\"protocol_xml\":\"<p/>\",\"rotor_holes\":8}" );
   EXPECT_EQ( bare.run(), SubmitExecutor::Result::Refused );
   EXPECT_EQ( bare.submitter.submits, 0 );
}

TEST( SubmitExecutor, InputThatDoesNotMatchItsDigestIsRefused )
{
   SubmitRig rig;
   rig.store.inputs[rig.id].input += ' ';
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Refused );
   EXPECT_EQ( rig.row().op.state, "FAILED" );
   EXPECT_EQ( rig.submitter.submits, 0 );
}

TEST( SubmitExecutor, UnreachableInstrumentDatabaseLeavesItPending )
{
   SubmitRig rig;
   rig.submitter.reachable = false;
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Released );
   EXPECT_EQ( rig.row().op.state, "PENDING" );
   EXPECT_TRUE( rig.row().leaseOwner.isEmpty() );
   EXPECT_EQ( rig.submitter.submits, 0 );
}

TEST( SubmitExecutor, UnavailablePluginIsRefusedBeforeTheDispatchMark )
{
   SubmitRig rig;
   rig.gate.ok = false;
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Refused );
   EXPECT_FALSE( rig.store.calls.contains( "dispatch" ) );
   EXPECT_EQ( rig.row().op.state, "FAILED" );
}

TEST( SubmitExecutor, RejectedSubmissionFailsWithNothingWritten )
{
   SubmitRig rig;
   rig.submitter.steps << Step::Reject;
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Failed );
   EXPECT_EQ( rig.row().op.state, "FAILED" );
   EXPECT_FALSE( rig.ev().value( "written" ).toBool( true ) );
   EXPECT_TRUE( rig.submitter.table.isEmpty() );
}

TEST( SubmitExecutor, LostAnswerAfterTheCommitIsFoundByTheMarker )
{
   SubmitRig rig;
   rig.submitter.steps << Step::LoseAfterCommit;
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Done );
   EXPECT_EQ( rig.submitter.inserts, 1 );
   EXPECT_EQ( rig.submitter.submits, 1 );
   EXPECT_EQ( rig.submitter.searches, 1 );
   EXPECT_EQ( rig.ev().value( "submit_outcome" ).toString(), "FOUND" );
   EXPECT_EQ( rig.store.createdFor, QList<int>{ 41 } );
}

TEST( SubmitExecutor, LostAnswerBeforeTheCommitIsSentAgainOnce )
{
   SubmitRig rig;
   rig.submitter.steps << Step::LoseBeforeCommit;
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Done );
   EXPECT_EQ( rig.submitter.submits, 2 );
   EXPECT_EQ( rig.submitter.inserts, 1 );
   EXPECT_EQ( rig.ev().value( "submit_outcome" ).toString(), "CREATED" );
   EXPECT_EQ( rig.submitter.table.size(), 1 );
}

TEST( SubmitExecutor, RepeatedLostAnswersWithNothingCommittedFailAfterTheRetryLimit )
{
   SubmitRig rig;
   rig.submitter.steps << Step::LoseBeforeCommit << Step::LoseBeforeCommit;
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Failed );
   EXPECT_EQ( rig.submitter.submits, 2 );
   EXPECT_TRUE( rig.submitter.table.isEmpty() );
   EXPECT_FALSE( rig.ev().value( "written" ).toBool( true ) );
}

TEST( SubmitExecutor, FailedSearchAfterALostAnswerIsUncertainNotRetried )
{
   SubmitRig rig;
   rig.submitter.steps << Step::LoseAfterCommit;
   rig.submitter.searchFails = true;
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Uncertain );
   EXPECT_EQ( rig.submitter.submits, 1 );
   EXPECT_EQ( rig.ev().value( "marker" ).toString(), kMarker );
}

TEST( SubmitExecutor, RunNotCreatedIsUncertainWithTheExperiment )
{
   SubmitRig rig;
   rig.store.createRunFails = true;
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Uncertain );
   EXPECT_EQ( rig.ev().value( "experiment_id" ).toInt(), 41 );
   EXPECT_TRUE( rig.store.bindCalls.isEmpty() );
}

TEST( SubmitExecutor, BindingRefusedIsUncertain )
{
   SubmitRig rig;
   rig.store.bindOutcome = "KEY_CONFLICT";
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Uncertain );
   EXPECT_EQ( rig.row().op.state, "UNCERTAIN" );
}

TEST( SubmitExecutor, LeaseLostAfterTheCommitIsTakenBackAndFindsItsExperimentByMarker )
{
   SubmitRig rig;
   rig.submitter.onSubmit = [&]() { rig.store.failOnce << "renew"; };
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Lost );
   EXPECT_EQ( rig.row().op.state, "DISPATCHED" );
   rig.submitter.onSubmit = nullptr;

   rig.clock.advance( rig.ctx.timing.leaseSeconds + 1 );
   rig.store.recover();
   EXPECT_EQ( rig.row().op.state, "UNCERTAIN" );
   QStringList queued;
   QString     err;
   rig.store.queue( 1, queued, err );
   EXPECT_EQ( queued, QStringList{ rig.id } );

   // Taken back: no new dispatch mark, the marker search finds the committed experiment
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Done );
   EXPECT_EQ( rig.submitter.inserts, 1 );
   EXPECT_EQ( rig.store.calls.count( "dispatch" ), 1 );
   EXPECT_EQ( rig.ev().value( "submit_outcome" ).toString(), "FOUND" );
   EXPECT_TRUE( rig.ev().value( "taken_back" ).toBool() );
   EXPECT_EQ( rig.store.createdFor, QList<int>{ 41 } );
}

TEST( SubmitExecutor, TakenBackWithNothingCommittedInsertsOnce )
{
   SubmitRig rig;
   // The answer is lost before any commit, then the lease is lost before the search
   rig.submitter.steps << Step::LoseBeforeCommit;
   rig.store.failOnce << "renew";
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Lost );
   EXPECT_TRUE( rig.submitter.table.isEmpty() );

   rig.clock.advance( rig.ctx.timing.leaseSeconds + 1 );
   rig.store.recover();
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Done );
   EXPECT_EQ( rig.submitter.inserts, 1 );
   EXPECT_EQ( rig.submitter.table.size(), 1 );
   EXPECT_EQ( rig.ev().value( "submit_outcome" ).toString(), "CREATED" );
}

TEST( SubmitExecutor, RunCreationReportsTheMarkerAndInstrument )
{
   SubmitRig rig;
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Done );
   ASSERT_EQ( rig.store.createdDetails.size(), 1 );
   EXPECT_EQ( rig.store.createdDetails.first().value( "marker" ), kMarker );
   EXPECT_EQ( rig.store.createdDetails.first().value( "instrument_id" ), "1" );
}

TEST( SubmitExecutor, InterruptedBeforeTheDispatchMarkIsSafeToRunAgain )
{
   SubmitRig rig;
   rig.store.failOnce << "dispatch";
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Lost );
   EXPECT_EQ( rig.row().op.state, "PENDING" );
   EXPECT_EQ( rig.submitter.submits, 0 );

   rig.clock.advance( rig.ctx.timing.leaseSeconds + 1 );
   rig.store.recover();
   EXPECT_EQ( rig.run(), SubmitExecutor::Result::Done );
   EXPECT_EQ( rig.submitter.inserts, 1 );
}

TEST( SubmitOutcomeNames, MatchTheSubmissionDoc )
{
   EXPECT_EQ( SubmitOutcome::name( SubmitOutcome::Created ), "CREATED" );
   EXPECT_EQ( SubmitOutcome::name( SubmitOutcome::Found ), "FOUND" );
   EXPECT_EQ( SubmitOutcome::name( SubmitOutcome::NotFound ), "NOT_FOUND" );
   EXPECT_EQ( SubmitOutcome::name( SubmitOutcome::Ambiguous ), "AMBIGUOUS" );
   EXPECT_EQ( SubmitOutcome::name( SubmitOutcome::Rejected ), "REJECTED" );
   EXPECT_EQ( SubmitOutcome::name( SubmitOutcome::Unknown ), "UNKNOWN" );
   EXPECT_TRUE( validMarker( kMarker ) );
   EXPECT_FALSE( validMarker( "lims:7F9BA219A636061DDA67C22C8727CE4E" ) );
   EXPECT_FALSE( validMarker( "lims:7f9ba219" ) );
   EXPECT_EQ( markerSuffix( kMarker ), " [" + kMarker + "]" );
}
