//! \file oc_health.cpp
#include "oc_health.h"

namespace US_OptimaConnector
{
   bool HealthTracker::update( const QString& name, bool ok, const QString& reason, const QDateTime& now )
   {
      ChannelHealth& ch      = channels[name];
      const bool     changed = ( ch.ok != ok ) || ( !ok && ch.reason != reason ) || !ch.lastAttempt.isValid();
      ch.lastAttempt         = now;
      if ( ok )
      {
         ch.ok            = true;
         ch.reason.clear();
         ch.lastSuccess   = now;
         ch.degradedSince = QDateTime();
      }
      else
      {
         if ( ch.ok || !ch.degradedSince.isValid() )
            ch.degradedSince = now;
         ch.ok     = false;
         ch.reason = reason;
      }
      return changed;
   }

   ChannelHealth HealthTracker::channel( const QString& name ) const
   {
      return channels.value( name );
   }

   QJsonObject HealthTracker::toJson() const
   {
      QJsonObject out;
      for ( auto it = channels.constBegin(); it != channels.constEnd(); ++it )
      {
         QJsonObject ch;
         ch["ok"]             = it->ok;
         ch["reason"]         = it->reason;
         ch["last_attempt"]   = isoUtc( it->lastAttempt );
         ch["last_success"]   = isoUtc( it->lastSuccess );
         ch["degraded_since"] = isoUtc( it->degradedSince );
         out[it.key()]        = ch;
      }
      return out;
   }
}
