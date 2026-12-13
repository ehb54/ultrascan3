//! \file oc_config.cpp
#include "oc_config.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace US_OptimaConnector
{
   namespace
   {
      const QStringList kInlineSecretKeys = { "password", "service_password", "service_credential", "secret" };

      QString str( const QJsonObject& obj, const QString& key )
      {
         return obj.value( key ).toString().trimmed();
      }

      void requireText( const QJsonObject& obj, const QString& key, const QString& where, QString& value,
                        QStringList& problems )
      {
         value = str( obj, key );
         if ( value.isEmpty() )
            problems << QString( "%1: %2 is required" ).arg( where, key );
      }

      void optionalPort( const QJsonObject& obj, const QString& key, const QString& where, int& value,
                         QStringList& problems )
      {
         if ( !obj.contains( key ) )
            return;
         value = obj.value( key ).toInt( 0 );
         if ( value < 1 || value > 65535 )
            problems << QString( "%1: %2 must be a port number" ).arg( where, key );
      }

      void refuseInlineSecrets( const QJsonObject& obj, const QString& where, QStringList& problems )
      {
         for ( const QString& key : kInlineSecretKeys )
         {
            if ( obj.contains( key ) )
               problems << QString( "%1: %2 must not be written in the configuration; name a secret file" ).arg( where, key );
         }
      }

      void requireReadable( const QString& path, const QString& where, const QString& key, QStringList& problems )
      {
         QFileInfo info( path );
         if ( !info.exists() || !info.isFile() || !info.isReadable() )
            problems << QString( "%1: %2 %3 is missing or unreadable" ).arg( where, key, path );
      }

      void loadTiming( const QJsonObject& obj, Timing& t, QStringList& problems )
      {
         auto num = [&]( const char* key, int& value, int low, int high ) {
            if ( !obj.contains( key ) )
               return;
            const int v = obj.value( key ).toInt( low - 1 );
            if ( v < low || v > high )
               problems << QString( "timing: %1 must be %2 to %3" ).arg( key ).arg( low ).arg( high );
            else
               value = v;
         };
         num( "tick_ms", t.tickMs, 100, 60000 );
         num( "lease_seconds", t.leaseSeconds, 5, 3600 );
         num( "fresh_seconds", t.freshSeconds, 1, 600 );
         num( "max_queue_seconds", t.maxQueueSeconds, 1, 3600 );
         num( "observe_seconds", t.observeSeconds, 5, 3600 );
         num( "heartbeat_stale_seconds", t.heartbeatStaleSeconds, 1, 600 );
         num( "observation_record_seconds", t.observationRecordSeconds, 1, 600 );
         num( "scan_read_seconds", t.scanReadSeconds, 1, 600 );
         num( "recover_seconds", t.recoverSeconds, 5, 3600 );
         num( "queue_seconds", t.queueSeconds, 1, 600 );
         num( "write_timeout_ms", t.writeTimeoutMs, 100, 60000 );
         num( "connect_timeout_ms", t.connectTimeoutMs, 100, 60000 );
         num( "reconnect_seconds", t.reconnectSeconds, 1, 3600 );
      }
   }

   QString ConfigLoader::secretProblem( const QString& path )
   {
      QFileInfo info( path );
      if ( !info.exists() )
         return QString( "%1 does not exist" ).arg( path );
      if ( info.isSymLink() )
         info = QFileInfo( info.symLinkTarget() );
      if ( !info.isFile() )
         return QString( "%1 is not a regular file" ).arg( path );
      if ( !info.isReadable() )
         return QString( "%1 is not readable by this service" ).arg( path );
      const QFile::Permissions perms = info.permissions();
      if ( perms & ( QFileDevice::ReadOther | QFileDevice::WriteOther ) )
         return QString( "%1 is readable or writable by every user; restrict it (chmod 600 or 640)" ).arg( path );
      if ( perms & QFileDevice::WriteGroup )
         return QString( "%1 is writable by its group" ).arg( path );
      return QString();
   }

   bool ConfigLoader::readSecret( const QString& path, QString& value, QString& problem )
   {
      problem = secretProblem( path );
      if ( !problem.isEmpty() )
         return false;
      QFile file( path );
      if ( !file.open( QIODevice::ReadOnly ) )
      {
         problem = QString( "%1 cannot be opened" ).arg( path );
         return false;
      }
      value = QString::fromUtf8( file.readLine() );
      while ( value.endsWith( '\n' ) || value.endsWith( '\r' ) )
         value.chop( 1 );
      if ( value.isEmpty() )
      {
         problem = QString( "%1 is empty" ).arg( path );
         return false;
      }
      return true;
   }

   bool ConfigLoader::readSecretLines( const QString& path, int count, QStringList& lines, QString& problem )
   {
      lines.clear();
      problem = secretProblem( path );
      if ( !problem.isEmpty() )
         return false;
      QFile file( path );
      if ( !file.open( QIODevice::ReadOnly ) )
      {
         problem = QString( "%1 cannot be opened" ).arg( path );
         return false;
      }
      while ( lines.size() < count && !file.atEnd() )
      {
         QString line = QString::fromUtf8( file.readLine() );
         while ( line.endsWith( '\n' ) || line.endsWith( '\r' ) )
            line.chop( 1 );
         lines << line;
      }
      if ( lines.size() < count || lines.contains( QString() ) )
      {
         problem = QString( "%1 must hold %2 non-empty line(s)" ).arg( path ).arg( count );
         return false;
      }
      return true;
   }

   bool ConfigLoader::load( const QString& path, Config& config, QStringList& problems )
   {
      problems.clear();
      config      = Config();
      config.path = path;

      QFileInfo info( path );
      if ( !info.exists() || !info.isReadable() )
      {
         problems << QString( "the configuration %1 is missing or unreadable" ).arg( path );
         return false;
      }
      if ( info.permissions() & QFileDevice::WriteOther )
         problems << QString( "the configuration %1 is writable by every user" ).arg( path );

      QFile file( path );
      if ( !file.open( QIODevice::ReadOnly ) )
      {
         problems << QString( "the configuration %1 cannot be opened" ).arg( path );
         return false;
      }
      QJsonParseError perr;
      const QJsonDocument doc = QJsonDocument::fromJson( file.readAll(), &perr );
      if ( perr.error != QJsonParseError::NoError || !doc.isObject() )
      {
         problems << QString( "the configuration is not a JSON object: %1" ).arg( perr.errorString() );
         return false;
      }
      const QJsonObject root = doc.object();
      refuseInlineSecrets( root, "configuration", problems );

      static const QRegularExpression guidRx( "^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$" );
      static const QRegularExpression nameRx( "^[A-Za-z0-9_]{1,64}$" );

      InstanceConfig inst;
      requireText( root, "instance", "configuration", inst.name, problems );
      if ( !inst.name.isEmpty() && !nameRx.match( inst.name ).hasMatch() )
         problems << "configuration: instance must be an instance database name";
      const QString where = QString( "instance %1" ).arg( inst.name );

      // LIMS: the connector login's password, then the service person's password
      const QJsonObject jl = root.value( "lims" ).toObject();
      refuseInlineSecrets( jl, where + " lims", problems );
      inst.lims.port = 3306;
      requireText( jl, "host", where + " lims", inst.lims.host, problems );
      optionalPort( jl, "port", where + " lims", inst.lims.port, problems );
      inst.lims.database = str( jl, "database" );
      if ( inst.lims.database.isEmpty() )
         inst.lims.database = inst.name;
      requireText( jl, "user", where + " lims", inst.lims.user, problems );
      requireText( jl, "secret_file", where + " lims", inst.lims.passwordFile, problems );
      if ( !inst.lims.passwordFile.isEmpty() )
      {
         QStringList lines;
         QString     problem;
         if ( readSecretLines( inst.lims.passwordFile, 2, lines, problem ) )
         {
            inst.lims.password       = lines[0];
            inst.servicePassword     = lines[1];
            inst.servicePasswordFile = inst.lims.passwordFile;
         }
         else
         {
            problems << QString( "%1 lims: secret_file: %2" ).arg( where, problem );
         }
      }

      requireText( root, "service_guid", where, inst.serviceGuid, problems );
      if ( !inst.serviceGuid.isEmpty() && !guidRx.match( inst.serviceGuid ).hasMatch() )
         problems << QString( "%1: service_guid must be a GUID" ).arg( where );
      requireText( root, "plugin_state_root", where, inst.pluginStateRoot, problems );
      for ( const QJsonValue& v : root.value( "license_public_keys" ).toArray() )
      {
         if ( !v.toString().trimmed().isEmpty() )
            inst.licenseKeys << v.toString().trimmed();
      }

      // Working state: systemd's StateDirectory unless configured
      config.stateDir = str( root, "state_dir" );
      if ( config.stateDir.isEmpty() )
         config.stateDir = qEnvironmentVariable( "STATE_DIRECTORY" ).split( ':' ).value( 0 );
      if ( config.stateDir.isEmpty() && !inst.name.isEmpty() )
         config.stateDir = "/var/lib/us-optima-connector/" + inst.name;
      inst.feedDir = str( root, "feed_dir" );
      if ( inst.feedDir.isEmpty() )
         inst.feedDir = QDir( config.stateDir ).filePath( "feed" );
      config.statusFile = str( root, "status_file" );
      if ( config.statusFile.isEmpty() )
         config.statusFile = QDir( config.stateDir ).filePath( "status.json" );

      loadTiming( root.value( "timing" ).toObject(), config.timing, problems );

      const QJsonArray instruments = root.value( "instruments" ).toArray();
      if ( instruments.isEmpty() )
         problems << QString( "%1: instruments must list at least one instrument" ).arg( where );
      QList<int> seenIds;
      for ( int jj = 0; jj < instruments.size(); jj++ )
      {
         const QJsonObject jins = instruments[jj].toObject();
         InstrumentConfig  ic;
         const QString     iwhere = QString( "%1 instruments[%2]" ).arg( where ).arg( jj );
         refuseInlineSecrets( jins, iwhere, problems );
         ic.id = jins.value( "instrument_id" ).toInt( 0 );
         if ( ic.id < 1 )
            problems << QString( "%1: instrument_id must be the instrument ID" ).arg( iwhere );
         else if ( seenIds.contains( ic.id ) )
            problems << QString( "%1: instrument %2 is listed twice" ).arg( iwhere ).arg( ic.id );
         seenIds << ic.id;
         ic.name = str( jins, "name" );

         // The Optima PostgreSQL password is the instrument record's, as for the desktop
         if ( jins.contains( "postgres_secret_file" ) )
            problems << QString( "%1: postgres_secret_file is not used; the Optima password comes from the LIMS instrument "
                                 "record; remove the key" ).arg( iwhere );
         const QJsonObject jdb = jins.value( "optima_db" ).toObject();
         refuseInlineSecrets( jdb, iwhere + " optima_db", problems );
         ic.optima.host     = str( jdb, "host" );
         ic.optima.database = str( jdb, "database" );
         ic.optima.user     = str( jdb, "user" );
         optionalPort( jdb, "port", iwhere + " optima_db", ic.optima.port, problems );
         ic.optimaFromConfig = !ic.optima.host.isEmpty();

         const QJsonObject jt = jins.value( "tls" ).toObject();
         refuseInlineSecrets( jt, iwhere + " tls", problems );
         requireText( jt, "server_ca", iwhere + " tls", ic.tls.caFile, problems );
         requireText( jt, "client_cert", iwhere + " tls", ic.tls.certFile, problems );
         requireText( jt, "client_key", iwhere + " tls", ic.tls.keyFile, problems );
         ic.tls.peerName = str( jt, "peer_name" );
         ic.tls.host     = str( jt, "host" );
         optionalPort( jt, "port", iwhere + " tls", ic.tls.port, problems );
         ic.tlsFromConfig = !ic.tls.host.isEmpty();
         if ( !ic.tls.caFile.isEmpty() )
            requireReadable( ic.tls.caFile, iwhere + " tls", "server_ca", problems );
         if ( !ic.tls.certFile.isEmpty() )
            requireReadable( ic.tls.certFile, iwhere + " tls", "client_cert", problems );
         if ( !ic.tls.keyFile.isEmpty() )
         {
            const QString problem = secretProblem( ic.tls.keyFile );
            if ( !problem.isEmpty() )
               problems << QString( "%1 tls: client_key: %2" ).arg( iwhere, problem );
         }
         inst.instruments << ic;
      }
      config.instances << inst;
      return problems.isEmpty();
   }

   QString DbEndpoint::currentPassword() const
   {
      if ( passwordSource )
      {
         const QString p = passwordSource();
         if ( !p.isNull() )
            return p;
      }
      return password;
   }

   QString InstrumentConfig::problemAfterRecord() const
   {
      QStringList missing;
      if ( name.isEmpty() )
         missing << "name";
      if ( optima.host.isEmpty() )
         missing << "Optima database host";
      if ( optima.port < 1 )
         missing << "Optima database port";
      if ( optima.database.isEmpty() )
         missing << "Optima database name";
      if ( optima.user.isEmpty() )
         missing << "Optima database login";
      if ( tls.host.isEmpty() )
         missing << "TLS host";
      if ( tls.port < 1 )
         missing << "TLS port";
      if ( tls.peerName.isEmpty() )
         missing << "TLS peer name";
      if ( missing.isEmpty() )
         return QString();
      return QString( "instrument %1 lacks: %2" ).arg( id ).arg( missing.join( ", " ) );
   }
}
