//! \file oc_submit_executor.h
//! Submission: the frozen reviewed input to Optima rows in one PostgreSQL transaction, the LIMS
//! run record, and the binding of the run to the native experiment.
#ifndef OC_SUBMIT_EXECUTOR_H
#define OC_SUBMIT_EXECUTOR_H

#include "oc_interfaces.h"
#include "oc_observer.h"

#include <functional>

namespace US_OptimaConnector
{
   class SubmitExecutor
   {
      public:
         enum class Result
         {
            Released,   //!< Not started (instrument database unavailable); left PENDING
            Refused,    //!< Ended FAILED before anything was written
            Failed,     //!< Ended FAILED: nothing was written to the instrument
            Uncertain,  //!< Ended UNCERTAIN: needs reconciliation
            Done,       //!< Bound and DONE
            Lost        //!< The lease or the LIMS connection was lost; recovery decides
         };

         SubmitExecutor( const InstrumentContext& context, OperationStore* store, Submitter* submitter,
                         RunRecordWriter* runs, PluginAvailability* gate, Clock* clock, int maxRetries = 1 );

         //! Runs a claimed submission to its end
         Result run( const Lease& lease, const Operation& op );

      private:
         bool   keep( Lease& lease );
         Result end( const Lease& lease, const QString& state, const QJsonObject& evidence, Result result );

         InstrumentContext ctx;
         OperationStore*   store;
         Submitter*        submitter;
         RunRecordWriter*  runs;
         PluginAvailability* gate;
         Clock*            clock;
         int               maxRetries;
   };
}

#endif
