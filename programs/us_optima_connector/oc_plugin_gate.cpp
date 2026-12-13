//! \file oc_plugin_gate.cpp
#include "oc_plugin_gate.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>

#include <openssl/evp.h>

namespace US_OptimaConnector
{
   namespace
   {
      bool readFile( const QString& path, QByteArray& bytes, bool& exists )
      {
         QFile file( path );
         exists = file.exists();
         if ( !exists )
            return false;
         if ( !file.open( QIODevice::ReadOnly ) )
            return false;
         bytes = file.readAll();
         return true;
      }

      bool isInstanceId( const QString& id )
      {
         static const QRegularExpression rx( "^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$" );
         return rx.match( id ).hasMatch();
      }
   }

   PluginGate::PluginGate( const QString& stateRoot, const QString& instance, const QStringList& publicKeys,
                           Clock* clock, const QString& pluginId )
      : dir( QDir( stateRoot ).filePath( instance ) ), plugin( pluginId ), clock( clock )
   {
      QStringList all = publicKeys;
      const QString test = qEnvironmentVariable( "LIMS_PLUGIN_TEST_PUBLIC_KEY" );
      if ( !test.isEmpty() )
         all << test;
      for ( const QString& k : all )
      {
         const QByteArray raw = base64Url( k );
         if ( raw.size() == 32 )
            keys << raw;
      }
   }

   QByteArray PluginGate::base64Url( const QString& text )
   {
      static const QRegularExpression rx( "^[A-Za-z0-9_-]*$" );
      const QString t = text.trimmed();
      if ( !rx.match( t ).hasMatch() || t.size() % 4 == 1 )
         return QByteArray();
      const auto r = QByteArray::fromBase64Encoding( t.toLatin1(), QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals
                                                                     | QByteArray::AbortOnBase64DecodingErrors );
      return r ? *r : QByteArray();
   }

   bool PluginGate::verifyEd25519( const QByteArray& publicKey, const QByteArray& message, const QByteArray& signature )
   {
      if ( publicKey.size() != 32 || signature.size() != 64 )
         return false;
      EVP_PKEY* key = EVP_PKEY_new_raw_public_key( EVP_PKEY_ED25519, nullptr,
                                                   reinterpret_cast<const unsigned char*>( publicKey.constData() ), 32 );
      if ( key == nullptr )
         return false;
      EVP_MD_CTX* ctx = EVP_MD_CTX_new();
      bool        ok  = false;
      if ( ctx != nullptr && EVP_DigestVerifyInit( ctx, nullptr, nullptr, nullptr, key ) == 1 )
      {
         ok = EVP_DigestVerify( ctx, reinterpret_cast<const unsigned char*>( signature.constData() ), signature.size(),
                                reinterpret_cast<const unsigned char*>( message.constData() ), message.size() ) == 1;
      }
      EVP_MD_CTX_free( ctx );
      EVP_PKEY_free( key );
      return ok;
   }

   QString PluginGate::licenseProblem( const QString& tokenIn, const QString& instanceId, const QString& pluginId,
                                       const QList<QByteArray>& keys, const QDateTime& now )
   {
      if ( keys.isEmpty() )
         return "no license verification key is configured";
      const QString token = tokenIn.trimmed();
      if ( token.size() > 4096 || token.count( '.' ) != 1 )
         return "the license key is not in license key format";
      const QByteArray payload   = base64Url( token.section( '.', 0, 0 ) );
      const QByteArray signature = base64Url( token.section( '.', 1, 1 ) );
      if ( payload.isEmpty() || signature.size() != 64 )
         return "the license key is not in license key format";
      bool signedOk = false;
      for ( const QByteArray& k : keys )
      {
         if ( verifyEd25519( k, payload, signature ) )
         {
            signedOk = true;
            break;
         }
      }
      if ( !signedOk )
         return "the license key signature is not valid";

      QJsonParseError     perr;
      const QJsonDocument doc = QJsonDocument::fromJson( payload, &perr );
      if ( perr.error != QJsonParseError::NoError || !doc.isObject() )
         return "the license key payload is not a JSON object";
      const QJsonObject p    = doc.object();
      QStringList       have = p.keys();
      have.sort();
      if ( have != QStringList( { "expires_at", "instance_id", "plugins", "version" } ) )
         return "the license key payload fields are not version 1 fields";
      const QJsonValue version = p.value( "version" );
      if ( !version.isDouble() || version.toDouble() != 1.0 )
         return "unsupported license format version";
      if ( p.value( "instance_id" ).toString() != instanceId )
         return "the license key is for another instance";
      const QJsonValue plugins = p.value( "plugins" );
      if ( !( plugins.isString() && plugins.toString() == "*" ) )
      {
         bool covered = false;
         for ( const QJsonValue& v : plugins.toArray() )
            covered = covered || v.toString() == pluginId;
         if ( !covered )
            return QString( "the license does not cover the %1 plugin" ).arg( pluginId );
      }
      static const QRegularExpression utc( "^\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}Z$" );
      const QString expiresText = p.value( "expires_at" ).toString();
      QDateTime     expires     = QDateTime::fromString( expiresText, "yyyy-MM-ddTHH:mm:ssZ" );
      expires.setTimeZone( QTimeZone::UTC );
      if ( !utc.match( expiresText ).hasMatch() || !expires.isValid() )
         return "the license key has an invalid expiry";
      if ( now >= expires )
         return "the license has expired";
      return QString();
   }

   bool PluginGate::available( QString& reason )
   {
      const QDateTime now = clock->now();
      if ( checkedAt.isValid() && checkedAt.secsTo( now ) < 5 && checkedAt <= now )
      {
         reason = lastReason;
         return lastOk;
      }
      checkedAt = now;

      QByteArray bytes;
      bool       exists = false;
      reason.clear();

      if ( !readFile( dir + "/deployment.json", bytes, exists ) )
         reason = QString( "the plugin host's deployment record %1 is %2" ).arg( dir + "/deployment.json", exists ? "unreadable" : "missing" );
      else if ( !QJsonDocument::fromJson( bytes ).object().value( "plugins" ).toObject().contains( plugin ) )
         reason = QString( "the %1 plugin is not installed for this instance" ).arg( plugin );

      if ( reason.isEmpty() )
      {
         if ( !readFile( dir + "/enabled.json", bytes, exists ) )
            reason = QString( "the %1 plugin is not enabled for this instance" ).arg( plugin );
         else
         {
            bool enabled = false;
            for ( const QJsonValue& v : QJsonDocument::fromJson( bytes ).object().value( "enabled" ).toArray() )
               enabled = enabled || v.toString() == plugin;
            if ( !enabled )
               reason = QString( "the %1 plugin is not enabled for this instance" ).arg( plugin );
         }
      }

      QString instanceId;
      if ( reason.isEmpty() )
      {
         if ( !readFile( dir + "/instance-id", bytes, exists ) || !isInstanceId( QString::fromLatin1( bytes ).trimmed() ) )
            reason = "the instance ID is missing or invalid";
         else
            instanceId = QString::fromLatin1( bytes ).trimmed();
      }
      if ( reason.isEmpty() )
      {
         if ( !readFile( dir + "/license.key", bytes, exists ) )
            reason = exists ? "the license key is unreadable" : "no license key is installed";
         else
            reason = licenseProblem( QString::fromLatin1( bytes ), instanceId, plugin, keys, now );
      }

      lastOk     = reason.isEmpty();
      lastReason = reason;
      return lastOk;
   }
}
