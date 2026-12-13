//! \file oc_worker.h
//! The worker of one instrument: observe, settle commands, then claim and run queued operations.
#ifndef OC_WORKER_H
#define OC_WORKER_H

#include "oc_command_executor.h"
#include "oc_observer.h"
#include "oc_submit_executor.h"

#include <QJsonObject>

namespace US_OptimaConnector
{
   class InstrumentWorker
   {
      public:
         InstrumentWorker( const InstrumentContext& context, const QString& workerId, OperationStore* store,
                           Observer* observer, CommandExecutor* commands, SubmitExecutor* submits,
                           PluginAvailability* gate, Clock* clock );

         //! One pass; no new operation is claimed while stopping
         void        tick( bool stopping );
         //! Ends observing commands and gives up leases before the service stops
         void        shutdown();
         //! Worker progress and connection health for the status file
         QJsonObject status() const;
         const HealthTracker& workerHealth() const { return health; }

      private:
         void claimQueued( const QDateTime& now, bool stopping );

         InstrumentContext ctx;
         QString           worker;
         OperationStore*   store;
         Observer*         observer;
         CommandExecutor*  commands;
         SubmitExecutor*   submits;
         PluginAvailability* gate;
         Clock*            clock;
         HealthTracker     health;
         QDateTime         lastQueue;
         QDateTime         lastTick;
         QDateTime         lastProgress;
         QString           lastOperation;
         QString           lastResult;
         int               handled{ 0 };
   };
}

#endif
