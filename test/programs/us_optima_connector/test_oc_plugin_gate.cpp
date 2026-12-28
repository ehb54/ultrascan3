//! \file test_oc_plugin_gate.cpp
//! The plugin gate reads the plugin host's state for the instance: installed, enabled and a
//! license key signed with Ed25519 that names the instance and the plugin.
#include "oc_fakes.h"
#include "oc_plugin_gate.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <openssl/evp.h>

using namespace US_OptimaConnector;

namespace
{
   const QString kInstanceId = "0b3f6b1e-4c2d-4a8e-9f10-2a3b4c5d6e7f";

   QString b64u( const QByteArray& bytes )
   {
      return QString::fromLatin1( bytes.toBase64( QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals ) );
   }

   struct Signer
   {
      EVP_PKEY* key{ nullptr };
      Signer()
      {
         EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new_id( EVP_PKEY_ED25519, nullptr );
         EVP_PKEY_keygen_init( ctx );
         EVP_PKEY_keygen( ctx, &key );
         EVP_PKEY_CTX_free( ctx );
      }
      ~Signer() { EVP_PKEY_free( key ); }
      QString publicKey() const
      {
         QByteArray raw( 32, '\0' );
         size_t     len = 32;
         EVP_PKEY_get_raw_public_key( key, reinterpret_cast<unsigned char*>( raw.data() ), &len );
         return b64u( raw );
      }
      QString token( const QJsonObject& payload ) const
      {
         const QByteArray body = QJsonDocument( payload ).toJson( QJsonDocument::Compact );
         QByteArray       sig( 64, '\0' );
         size_t           len = 64;
         EVP_MD_CTX*      md  = EVP_MD_CTX_new();
         EVP_DigestSignInit( md, nullptr, nullptr, nullptr, key );
         EVP_DigestSign( md, reinterpret_cast<unsigned char*>( sig.data() ), &len,
                         reinterpret_cast<const unsigned char*>( body.constData() ), body.size() );
         EVP_MD_CTX_free( md );
         return b64u( body ) + "." + b64u( sig );
      }
   };

   QJsonObject payload( const QJsonValue& plugins = QJsonValue( "*" ), const QString& expires = "2027-12-31T00:00:00Z",
                        const QString& instance = kInstanceId )
   {
      return QJsonObject{ { "version", 1 }, { "instance_id", instance }, { "plugins", plugins }, { "expires_at", expires } };
   }

   struct GateRig
   {
      QTemporaryDir dir;
      FakeClock     clock;
      Signer        signer;

      void put( const QString& name, const QByteArray& text )
      {
         QDir().mkpath( dir.filePath( "uslims3_test" ) );
         QFile f( dir.filePath( "uslims3_test/" + name ) );
         if ( f.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
            f.write( text );
      }

      void ready()
      {
         put( "deployment.json", "{\"plugins\":{\"acquisition\":\"1.0.0\"}}" );
         put( "enabled.json", "{\"enabled\":[\"acquisition\"]}" );
         put( "instance-id", kInstanceId.toLatin1() + "\n" );
         put( "license.key", signer.token( payload() ).toLatin1() );
      }

      bool check( QString& reason )
      {
         PluginGate gate( dir.path(), "uslims3_test", { signer.publicKey() }, &clock );
         return gate.available( reason );
      }
   };
}

TEST( PluginGate, EnabledAndLicensedIsAvailable )
{
   GateRig rig;
   rig.ready();
   QString reason;
   EXPECT_TRUE( rig.check( reason ) ) << reason.toStdString();
}

TEST( PluginGate, NotInstalledIsRefused )
{
   GateRig rig;
   rig.ready();
   rig.put( "deployment.json", "{\"plugins\":{}}" );
   QString reason;
   EXPECT_FALSE( rig.check( reason ) );
   EXPECT_TRUE( reason.contains( "not installed" ) );
}

TEST( PluginGate, NotEnabledIsRefused )
{
   GateRig rig;
   rig.ready();
   rig.put( "enabled.json", "{\"enabled\":[\"run-compare\"]}" );
   QString reason;
   EXPECT_FALSE( rig.check( reason ) );
   EXPECT_TRUE( reason.contains( "not enabled" ) );
}

TEST( PluginGate, MissingLicenseIsRefused )
{
   GateRig rig;
   rig.ready();
   QFile::remove( rig.dir.filePath( "uslims3_test/license.key" ) );
   QString reason;
   EXPECT_FALSE( rig.check( reason ) );
   EXPECT_TRUE( reason.contains( "no license key" ) );
}

TEST( PluginGate, LicenseSignedByAnotherKeyIsRefused )
{
   GateRig rig;
   rig.ready();
   Signer other;
   rig.put( "license.key", other.token( payload() ).toLatin1() );
   QString reason;
   EXPECT_FALSE( rig.check( reason ) );
   EXPECT_TRUE( reason.contains( "signature" ) );
}

TEST( PluginGate, ExpiredLicenseIsRefused )
{
   GateRig rig;
   rig.ready();
   rig.put( "license.key", rig.signer.token( payload( "*", "2026-01-01T00:00:00Z" ) ).toLatin1() );
   QString reason;
   EXPECT_FALSE( rig.check( reason ) );
   EXPECT_TRUE( reason.contains( "expire" ) );
}

TEST( PluginGate, LicenseForAnotherInstanceOrPluginIsRefused )
{
   GateRig rig;
   rig.ready();
   rig.put( "license.key",
            rig.signer.token( payload( "*", "2027-12-31T00:00:00Z", "1b3f6b1e-4c2d-4a8e-9f10-2a3b4c5d6e7f" ) ).toLatin1() );
   QString reason;
   EXPECT_FALSE( rig.check( reason ) );
   EXPECT_TRUE( reason.contains( "another instance" ) );

   rig.put( "license.key", rig.signer.token( payload( QJsonArray{ "run-compare" } ) ).toLatin1() );
   EXPECT_FALSE( rig.check( reason ) );
   EXPECT_TRUE( reason.contains( "does not cover" ) );

   rig.put( "license.key", rig.signer.token( payload( QJsonArray{ "acquisition" } ) ).toLatin1() );
   EXPECT_TRUE( rig.check( reason ) ) << reason.toStdString();
}

TEST( PluginGate, ExtraPayloadFieldsAreRefused )
{
   GateRig     rig;
   rig.ready();
   QJsonObject p = payload();
   p["seats"]    = 5;
   rig.put( "license.key", rig.signer.token( p ).toLatin1() );
   QString reason;
   EXPECT_FALSE( rig.check( reason ) );
}

TEST( PluginGate, ResultIsRecheckedAfterAFewSeconds )
{
   GateRig rig;
   rig.ready();
   PluginGate gate( rig.dir.path(), "uslims3_test", { rig.signer.publicKey() }, &rig.clock );
   QString    reason;
   EXPECT_TRUE( gate.available( reason ) );
   rig.put( "enabled.json", "{\"enabled\":[]}" );
   EXPECT_TRUE( gate.available( reason ) );
   rig.clock.advance( 6 );
   EXPECT_FALSE( gate.available( reason ) );
}
