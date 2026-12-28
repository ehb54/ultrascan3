//! \file test_oc_classify.cpp
//! The observed-outcome table of COMMANDS.md.
#include "oc_classify.h"

#include <QTimeZone>
#include <gtest/gtest.h>

using namespace US_OptimaConnector;

namespace
{
   const QDateTime t0( QDate( 2026, 12, 12 ), QTime( 10, 0, 0 ), QTimeZone::UTC );

   CommandWindow window( OpKind kind, int stage = 2, int stages = 3 )
   {
      CommandWindow w;
      w.kind          = kind;
      w.expectedRun   = 77;
      w.expectedStage = stage;
      w.stages        = stages;
      w.dispatchedAt  = t0;
      return w;
   }

   Observation seen( int at, int status, int stage = 2, int run = 77 )
   {
      Observation o;
      o.observedAt    = t0.addSecs( at );
      o.runId         = 77;
      o.runStatus     = status;
      o.currentRunId  = run;
      o.currentStatus = status;
      o.stage         = stage;
      o.stages        = 3;
      return o;
   }

   Classification::Result at( const CommandWindow& w, int now, const Observation& o )
   {
      return classifyCommand( w, t0.addSecs( now ), o ).result;
   }
}

TEST( Classify, StopAbortedIsApplied )
{
   EXPECT_EQ( at( window( OpKind::Stop ), 3, seen( 3, 0 ) ), Classification::Applied );
}

TEST( Classify, StopCompletedIsAppliedWithANote )
{
   const Classification c = classifyCommand( window( OpKind::Stop ), t0.addSecs( 3 ), seen( 3, 5 ) );
   EXPECT_EQ( c.result, Classification::Applied );
   EXPECT_TRUE( c.note.contains( "natural completion" ) );
}

TEST( Classify, StopStillRunningWaitsThenIsNotApplied )
{
   EXPECT_EQ( at( window( OpKind::Stop ), 30, seen( 30, 2 ) ), Classification::Pending );
   EXPECT_EQ( at( window( OpKind::Stop ), 61, seen( 60, 2 ) ), Classification::NotApplied );
}

TEST( Classify, ObservationOlderThanTheDispatchIsNotUsed )
{
   EXPECT_EQ( at( window( OpKind::Stop ), 3, seen( -1, 0 ) ), Classification::Pending );
}

TEST( Classify, NoUsableObservationByTheEndIsIndeterminate )
{
   EXPECT_EQ( at( window( OpKind::Stop ), 61, Observation() ), Classification::Indeterminate );
   EXPECT_EQ( at( window( OpKind::Stop ), 61, seen( 40, 2 ) ), Classification::Indeterminate );
}

TEST( Classify, AnotherRunIsIndeterminate )
{
   EXPECT_EQ( at( window( OpKind::Stop ), 3, seen( 3, 2, 1, 78 ) ), Classification::Indeterminate );
}

TEST( Classify, SkipToTheNextStageIsApplied )
{
   const Classification c = classifyCommand( window( OpKind::Skip ), t0.addSecs( 3 ), seen( 3, 2, 3 ) );
   EXPECT_EQ( c.result, Classification::Applied );
   EXPECT_FALSE( c.note.isEmpty() );
}

TEST( Classify, SkipTwoStagesOnIsIndeterminate )
{
   EXPECT_EQ( at( window( OpKind::Skip, 1, 4 ), 3, seen( 3, 2, 3 ) ), Classification::Indeterminate );
}

TEST( Classify, SkipEarlierStageIsIndeterminate )
{
   EXPECT_EQ( at( window( OpKind::Skip ), 3, seen( 3, 2, 1 ) ), Classification::Indeterminate );
}

TEST( Classify, SkipOfTheLastStageEndingTheRunIsApplied )
{
   EXPECT_EQ( at( window( OpKind::Skip, 3, 3 ), 3, seen( 3, 5, 3 ) ), Classification::Applied );
   EXPECT_EQ( at( window( OpKind::Skip, 2, 3 ), 3, seen( 3, 5, 2 ) ), Classification::Indeterminate );
}

TEST( Classify, SkipSameStageWaitsThenIsNotApplied )
{
   EXPECT_EQ( at( window( OpKind::Skip ), 30, seen( 30, 2, 2 ) ), Classification::Pending );
   EXPECT_EQ( at( window( OpKind::Skip ), 61, seen( 60, 2, 2 ) ), Classification::NotApplied );
}

TEST( Classify, ObservedValues )
{
   Classification c;
   c.result = Classification::Applied;
   EXPECT_EQ( c.observedValue(), "APPLIED" );
   c.result = Classification::NotApplied;
   EXPECT_EQ( c.observedValue(), "NOT_APPLIED" );
   c.result = Classification::Indeterminate;
   EXPECT_EQ( c.observedValue(), "INDETERMINATE" );
   c.result = Classification::Pending;
   EXPECT_TRUE( c.observedValue().isEmpty() );
}
