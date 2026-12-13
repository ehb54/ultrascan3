//! \file oc_command_executor.h
//! Stop and skip (COMMANDS.md): recheck, mark dispatch durably, write the line once, record the
//! transport, write the audit record, then classify the effect from later observations.
#ifndef OC_COMMAND_EXECUTOR_H
#define OC_COMMAND_EXECUTOR_H

#include "oc_classify.h"
#include "oc_interfaces.h"
#include "oc_observer.h"

#include <QJsonArray>

namespace US_OptimaConnector
{
   class CommandExecutor
   {
      public:
         //! How a start ended
         enum class Start
         {
            Refused,     //!< Ended before dispatch; nothing sent
            NotSent,     //!< The dispatch mark could not be confirmed; nothing sent
            Undelivered, //!< Dispatched, but nothing can have reached the instrument
            Observing    //!< Delivered or uncertain; the effect is being observed
         };

         CommandExecutor( const InstrumentContext& context, OperationStore* store, CommandLink* link,
                          ObservationSource* source, PluginAvailability* gate, Clock* clock );

         //! Runs a claimed stop or skip up to the observation
         Start start( const Lease& lease, const Operation& op );
         //! Records pending outcomes and audits, renews leases, classifies, and adopts recovered commands
         void  tick();
         //! Ends the observing commands as UNCERTAIN, still open for observation, before the service stops
         void  shutdown();
         bool  isActive( const QString& operationId ) const;
         int   activeCount() const { return actives.size(); }

         //! The wire line of a command
         static QByteArray line( OpKind kind );

      private:
         struct Active
         {
            Operation     op;
            Lease         lease;
            bool          orphan{ false };   //!< Recovered UNCERTAIN command: no lease needed
            CommandWindow window;
            QString       transport;         //!< DELIVERED, UNCERTAIN or empty (unknown)
            QString       transportNote;
            bool          transportRecorded{ true };
            bool          audited{ false };
            QString       auditProblem;
            QDateTime     lastRenew;
         };

         Start refuse( const Lease& lease, const QString& reason, const Observation& obs );
         bool  settle( Active& a, const QDateTime& now );
         void  adoptOrphans( const QDateTime& now );
         QJsonObject evidence( const Active& a, const QString& note, const Observation& obs ) const;

         InstrumentContext  ctx;
         OperationStore*    store;
         CommandLink*       link;
         ObservationSource* source;
         PluginAvailability* gate;
         Clock*             clock;
         QList<Active>      actives;
         QDateTime          lastOrphanCheck;
   };
}

#endif
