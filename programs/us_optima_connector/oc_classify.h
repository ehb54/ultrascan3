//! \file oc_classify.h
//! Classification of a dispatched stop or skip from later independent observations (COMMANDS.md).
#ifndef OC_CLASSIFY_H
#define OC_CLASSIFY_H

#include "oc_types.h"

namespace US_OptimaConnector
{
   struct Classification
   {
      enum Result
      {
         Pending,       //!< Keep observing
         Applied,       //!< APPLIED
         NotApplied,    //!< NOT_APPLIED
         Indeterminate  //!< INDETERMINATE
      };
      Result  result{ Pending };
      QString note;

      //! The optima_command_outcome value, empty while pending
      QString observedValue() const;
   };

   //! Inputs that stay fixed while a command is observed
   struct CommandWindow
   {
      OpKind    kind{ OpKind::Unknown };
      int       expectedRun{ 0 };
      int       expectedStage{ -1 };
      int       stages{ -1 };          //!< Stage count seen at dispatch, -1 unknown
      QDateTime dispatchedAt;
      int       observeSeconds{ 60 };
      int       freshSeconds{ 10 };
   };

   //! Uses only an observation newer than the dispatch and no older than the freshness limit
   Classification classifyCommand( const CommandWindow& window, const QDateTime& now, const Observation& latest );
}

#endif
