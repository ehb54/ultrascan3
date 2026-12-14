//! \file oc_plugin_gate.h
//! Whether the acquisition plugin is installed, enabled and licensed for the instance, read from the
//! plugin host's state files (<state root>/<instance>/deployment.json, enabled.json, instance-id,
//! license.key) with the host's license rules.
#ifndef OC_PLUGIN_GATE_H
#define OC_PLUGIN_GATE_H

#include "oc_interfaces.h"

namespace US_OptimaConnector
{
   class PluginGate : public PluginAvailability
   {
      public:
         PluginGate( const QString& stateRoot, const QString& instance, const QStringList& publicKeys, Clock* clock,
                     const QString& pluginId = "acquisition" );

         bool available( QString& reason ) override;

         //! Decodes unpadded base64url; empty on a malformed value
         static QByteArray base64Url( const QString& text );
         //! Ed25519 signature check
         static bool       verifyEd25519( const QByteArray& publicKey, const QByteArray& message,
                                          const QByteArray& signature );
         //! The reason a license token does not cover the plugin for this instance now, or empty
         static QString    licenseProblem( const QString& token, const QString& instanceId, const QString& pluginId,
                                           const QList<QByteArray>& keys, const QDateTime& now );

      private:
         QString           dir;
         QString           plugin;
         QList<QByteArray> keys;
         Clock*            clock;
         QDateTime         checkedAt;
         bool              lastOk{ false };
         QString           lastReason;
   };
}

#endif
