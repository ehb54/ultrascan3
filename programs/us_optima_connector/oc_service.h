//! \file oc_service.h
//! The connector process for one LIMS instance: its instruments' workers, lease recovery and the
//! status file.
#ifndef OC_SERVICE_H
#define OC_SERVICE_H

#include "oc_adapters.h"
#include "oc_feed_writer.h"
#include "oc_plugin_gate.h"
#include "oc_submit_adapter.h"
#include "oc_worker.h"

#include <memory>
#include <vector>

namespace US_OptimaConnector
{
   class Service
   {
      public:
         explicit Service( const Config& config );
         ~Service();

         //! Signs in, reads the instrument records and builds each instrument's worker
         bool start( QString& error );
         //! One pass over every instrument
         void tick( bool stopping );
         //! Ends observing commands before the process exits
         void shutdown();
         void writeStatus( bool stopping );

      private:
         struct InstrumentRuntime
         {
            InstrumentConfig                  config;
            std::unique_ptr<NativePg>         native;
            std::unique_ptr<TlsLink>          link;
            std::unique_ptr<XpnScanReader>    scans;
            std::unique_ptr<OptimaSubmitter>  submitter;
            std::unique_ptr<Observer>         observer;
            std::unique_ptr<CommandExecutor>  commands;
            std::unique_ptr<SubmitExecutor>   submits;
            std::unique_ptr<InstrumentWorker> worker;
         };

         Config                                          config;
         SystemClock                                     clock;
         QString                                         workerId;
         QDateTime                                       startedAt;
         QDateTime                                       lastRecover;
         QDateTime                                       lastStatus;
         std::unique_ptr<LimsStore>                      store;
         std::unique_ptr<FeedWriter>                     feed;
         std::unique_ptr<PluginGate>                     gate;
         std::vector<std::unique_ptr<InstrumentRuntime>> instruments;
   };
}

#endif
