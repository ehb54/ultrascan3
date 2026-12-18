//! \file oc_classify.cpp
#include "oc_classify.h"

namespace US_OptimaConnector
{
   QString Classification::observedValue() const
   {
      switch ( result )
      {
         case Applied:
            return "APPLIED";
         case NotApplied:
            return "NOT_APPLIED";
         case Indeterminate:
            return "INDETERMINATE";
         default:
            return QString();
      }
   }

   namespace
   {
      Classification make( Classification::Result result, const QString& note = QString() )
      {
         Classification c;
         c.result = result;
         c.note   = note;
         return c;
      }
   }

   Classification classifyCommand( const CommandWindow& w, const QDateTime& now, const Observation& obs )
   {
      const QDateTime windowEnd = w.dispatchedAt.addSecs( w.observeSeconds );
      const bool      ended     = now >= windowEnd;
      const bool      usable    = obs.valid() && w.dispatchedAt.isValid() && obs.observedAt > w.dispatchedAt
                          && obs.observedAt.secsTo( now ) <= w.freshSeconds && obs.runStatus >= 0;

      if ( !usable )
      {
         if ( ended )
            return make( Classification::Indeterminate, "no fresh observation by the end of the observation window" );
         return make( Classification::Pending );
      }

      if ( obs.currentRunId != 0 && obs.currentRunId != w.expectedRun )
         return make( Classification::Indeterminate,
                      QString( "native run %1 is current, not run %2" ).arg( obs.currentRunId ).arg( w.expectedRun ) );

      const int status = obs.runStatus;

      if ( w.kind == OpKind::Stop )
      {
         if ( status == 0 )
            return make( Classification::Applied, "the run is aborted" );
         if ( status == 5 )
            return make( Classification::Applied, "the run is complete; a natural completion is not excluded" );
         if ( ended )
            return make( Classification::NotApplied, "the run was still acquiring at the end of the observation window" );
         return make( Classification::Pending );
      }

      if ( w.kind == OpKind::Skip )
      {
         const int stages = w.stages > 0 ? w.stages : obs.stages;
         if ( status == 0 || status == 5 )
         {
            if ( stages > 0 && w.expectedStage >= stages )
               return make( Classification::Applied, "the last stage ended with the run; a natural stage end is not excluded" );
            return make( Classification::Indeterminate, "the run ended before reaching the next stage" );
         }
         if ( obs.stage < 0 )
         {
            if ( ended )
               return make( Classification::Indeterminate, "no stage was reported by the end of the observation window" );
            return make( Classification::Pending );
         }
         if ( obs.stage == w.expectedStage + 1 )
            return make( Classification::Applied, "the next stage is running; a natural stage end is not excluded" );
         if ( obs.stage >= w.expectedStage + 2 )
            return make( Classification::Indeterminate, QString( "the run jumped to stage %1" ).arg( obs.stage ) );
         if ( obs.stage < w.expectedStage )
            return make( Classification::Indeterminate, QString( "the run reports an earlier stage %1" ).arg( obs.stage ) );
         if ( ended )
            return make( Classification::NotApplied, "the same stage was running at the end of the observation window" );
         return make( Classification::Pending );
      }

      return make( Classification::Indeterminate, "not a stop or skip" );
   }
}
