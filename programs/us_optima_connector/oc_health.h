//! \file oc_health.h
//! Independent health of the native database, the TLS session, the LIMS connection and the worker.
#ifndef OC_HEALTH_H
#define OC_HEALTH_H

#include "oc_types.h"

#include <QJsonObject>
#include <QMap>

namespace US_OptimaConnector
{
   class HealthTracker
   {
      public:
         //! Records an attempt; true when ok or the reason changed
         bool          update( const QString& channel, bool ok, const QString& reason, const QDateTime& now );
         ChannelHealth channel( const QString& name ) const;
         bool          ok( const QString& name ) const { return channel( name ).ok; }
         //! {channel: {ok, reason, last_attempt, last_success, degraded_since}}
         QJsonObject   toJson() const;

      private:
         QMap<QString, ChannelHealth> channels;
   };
}

#endif
