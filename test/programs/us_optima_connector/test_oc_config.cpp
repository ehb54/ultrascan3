//! \file test_oc_config.cpp
//! Configuration: the packaging's instance.json format, secret files and their permissions.
#include "oc_config.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <gtest/gtest.h>

using namespace US_OptimaConnector;

namespace
{
   const QFileDevice::Permissions ownerOnly = QFile::ReadOwner | QFile::WriteOwner;

   struct ConfigDir
   {
      QTemporaryDir dir;

      QString write( const QString& name, const QByteArray& text, QFileDevice::Permissions perms = ownerOnly )
      {
         const QString path = dir.filePath( name );
         QFile         f( path );
         if ( f.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
         {
            f.write( text );
            f.close();
         }
         QFile::setPermissions( path, perms );
         return path;
      }

      QJsonObject base()
      {
         QJsonObject lims{ { "host", "127.0.0.1" }, { "port", 3306 }, { "user", "us_optima" },
                           { "secret_file", write( "lims.secret", "loginpw\nservicepw\n" ) } };
         QJsonObject tls{ { "client_cert", write( "client.crt", "cert", ownerOnly | QFile::ReadGroup | QFile::ReadOther ) },
                          { "client_key", write( "client.key", "key" ) },
                          { "server_ca", write( "ca.crt", "ca", ownerOnly | QFile::ReadOther ) } };
         QJsonObject ins{ { "instrument_id", 1 }, { "tls", tls } };
         return QJsonObject{ { "instance", "uslims3_test" },
                             { "lims", lims },
                             { "service_guid", "11111111-2222-4333-8444-555555555555" },
                             { "plugin_state_root", dir.filePath( "state" ) },
                             { "state_dir", dir.filePath( "var" ) },
                             { "instruments", QJsonArray{ ins } } };
      }

      bool load( const QJsonObject& obj, Config& config, QStringList& problems )
      {
         const QString path = write( "instance.json", QJsonDocument( obj ).toJson() );
         return ConfigLoader::load( path, config, problems );
      }
   };

   bool mentions( const QStringList& problems, const QString& text )
   {
      for ( const QString& p : problems )
         if ( p.contains( text ) )
            return true;
      return false;
   }
}

TEST( Config, PackagingFormatLoads )
{
   ConfigDir   d;
   Config      c;
   QStringList problems;
   ASSERT_TRUE( d.load( d.base(), c, problems ) ) << problems.join( "; " ).toStdString();
   ASSERT_EQ( c.instances.size(), 1 );
   const InstanceConfig& i = c.instances.first();
   EXPECT_EQ( i.name, "uslims3_test" );
   EXPECT_EQ( i.lims.database, "uslims3_test" );
   EXPECT_EQ( i.lims.password, "loginpw" );
   EXPECT_EQ( i.servicePassword, "servicepw" );
   EXPECT_TRUE( i.instruments.first().optima.password.isEmpty() );
   EXPECT_FALSE( i.instruments.first().optimaFromConfig );
   EXPECT_FALSE( i.instruments.first().tlsFromConfig );
   EXPECT_EQ( i.feedDir, QDir( d.dir.filePath( "var" ) ).filePath( "feed" ) );
   EXPECT_EQ( c.statusFile, QDir( d.dir.filePath( "var" ) ).filePath( "status.json" ) );
   EXPECT_EQ( c.timing.leaseSeconds, 30 );
   EXPECT_EQ( c.timing.freshSeconds, 10 );
   EXPECT_EQ( c.timing.maxQueueSeconds, 15 );
   EXPECT_EQ( c.timing.observeSeconds, 60 );
}

TEST( Config, WorldReadableSecretIsRefused )
{
   ConfigDir   d;
   QJsonObject obj = d.base();
   d.write( "lims.secret", "loginpw\nservicepw\n", ownerOnly | QFile::ReadOther );
   Config      c;
   QStringList problems;
   EXPECT_FALSE( d.load( obj, c, problems ) );
   EXPECT_TRUE( mentions( problems, "secret_file" ) );
}

TEST( Config, APostgresSecretFileIsRefused )
{
   ConfigDir   d;
   QJsonObject obj = d.base();
   QJsonArray  instruments = obj["instruments"].toArray();
   QJsonObject ins         = instruments[0].toObject();
   ins["postgres_secret_file"] = d.write( "pg.secret", "pgpw\n" );
   instruments[0]              = ins;
   obj["instruments"]          = instruments;
   Config      c;
   QStringList problems;
   EXPECT_FALSE( d.load( obj, c, problems ) );
   EXPECT_TRUE( mentions( problems, "postgres_secret_file" ) );
   EXPECT_TRUE( mentions( problems, "instrument record" ) );
}

TEST( Config, TheOptimaPasswordComesFromItsSourceAtEachConnection )
{
   DbEndpoint e;
   e.password = "at-start";
   EXPECT_EQ( e.currentPassword(), "at-start" );
   QString recorded = "changed-in-the-record";
   e.passwordSource = [&recorded]() { return recorded; };
   EXPECT_EQ( e.currentPassword(), "changed-in-the-record" );
   recorded = QString();
   EXPECT_EQ( e.currentPassword(), "at-start" );
}

TEST( Config, GroupWritableKeyIsRefused )
{
   ConfigDir   d;
   QJsonObject obj = d.base();
   d.write( "client.key", "key", ownerOnly | QFile::ReadGroup | QFile::WriteGroup );
   Config      c;
   QStringList problems;
   EXPECT_FALSE( d.load( obj, c, problems ) );
   EXPECT_TRUE( mentions( problems, "client_key" ) );
}

TEST( Config, MissingSecretIsRefused )
{
   ConfigDir   d;
   QJsonObject obj  = d.base();
   QJsonObject lims = obj["lims"].toObject();
   lims["secret_file"] = d.dir.filePath( "absent.secret" );
   obj["lims"]         = lims;
   Config      c;
   QStringList problems;
   EXPECT_FALSE( d.load( obj, c, problems ) );
   EXPECT_TRUE( mentions( problems, "secret_file" ) );
}

TEST( Config, LimsSecretNeedsBothPasswords )
{
   ConfigDir   d;
   QJsonObject obj = d.base();
   d.write( "lims.secret", "loginpw\n" );
   Config      c;
   QStringList problems;
   EXPECT_FALSE( d.load( obj, c, problems ) );
}

TEST( Config, InlinePasswordIsRefused )
{
   ConfigDir   d;
   QJsonObject obj  = d.base();
   QJsonObject lims = obj["lims"].toObject();
   lims["password"] = "secret";
   obj["lims"]      = lims;
   Config      c;
   QStringList problems;
   EXPECT_FALSE( d.load( obj, c, problems ) );
   EXPECT_TRUE( mentions( problems, "password" ) );
}

TEST( Config, WorldWritableConfigurationIsRefused )
{
   ConfigDir   d;
   const QString path = d.write( "instance.json", QJsonDocument( d.base() ).toJson(),
                                 ownerOnly | QFile::ReadOther | QFile::WriteOther );
   Config      c;
   QStringList problems;
   EXPECT_FALSE( ConfigLoader::load( path, c, problems ) );
}

TEST( Config, InstrumentOverridesAndTiming )
{
   ConfigDir   d;
   QJsonObject obj = d.base();
   QJsonArray  ins = obj["instruments"].toArray();
   QJsonObject i0  = ins[0].toObject();
   i0["optima_db"] = QJsonObject{ { "host", "10.0.0.5" }, { "port", 5432 }, { "database", "AUC_DATA_DB" }, { "user", "aucuser" } };
   QJsonObject tls = i0["tls"].toObject();
   tls["host"]      = "10.0.0.5";
   tls["port"]      = 9443;
   tls["peer_name"] = "optima-1.lab";
   i0["tls"]        = tls;
   ins[0]           = i0;
   obj["instruments"] = ins;
   obj["timing"]      = QJsonObject{ { "lease_seconds", 45 }, { "observe_seconds", 90 } };
   Config      c;
   QStringList problems;
   ASSERT_TRUE( d.load( obj, c, problems ) ) << problems.join( "; " ).toStdString();
   const InstrumentConfig& ic = c.instances.first().instruments.first();
   EXPECT_TRUE( ic.optimaFromConfig );
   EXPECT_TRUE( ic.tlsFromConfig );
   EXPECT_EQ( ic.tls.peerName, "optima-1.lab" );
   EXPECT_EQ( c.timing.leaseSeconds, 45 );
   EXPECT_EQ( c.timing.observeSeconds, 90 );
   EXPECT_TRUE( ic.problemAfterRecord().contains( "name" ) );
}

TEST( Config, BadGuidAndDuplicateInstrumentAreRefused )
{
   ConfigDir   d;
   QJsonObject obj = d.base();
   obj["service_guid"] = "not-a-guid";
   QJsonArray ins      = obj["instruments"].toArray();
   ins.append( ins[0] );
   obj["instruments"] = ins;
   Config      c;
   QStringList problems;
   EXPECT_FALSE( d.load( obj, c, problems ) );
   EXPECT_TRUE( mentions( problems, "service_guid" ) );
   EXPECT_TRUE( mentions( problems, "listed twice" ) );
}

TEST( Config, SecretProblemNamesTheCause )
{
   ConfigDir d;
   EXPECT_TRUE( ConfigLoader::secretProblem( d.write( "ok.secret", "x" ) ).isEmpty() );
   EXPECT_FALSE( ConfigLoader::secretProblem( d.write( "r.secret", "x", ownerOnly | QFile::ReadOther ) ).isEmpty() );
   EXPECT_FALSE( ConfigLoader::secretProblem( d.dir.filePath( "none" ) ).isEmpty() );
   EXPECT_FALSE( ConfigLoader::secretProblem( d.dir.path() ).isEmpty() );
}
