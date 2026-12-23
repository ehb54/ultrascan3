//! \file oc_service.cpp
#include "oc_service.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QUuid>

namespace US_OptimaConnector
{
   Service::Service( const Config& config ) : config( config )
   {
      workerId  = QUuid::createUuid().toString( QUuid::WithoutBraces );
      startedAt = clock.now();
   }

   Service::~Service() = default;

   bool Service::start( QString& error )
   {
      if ( config.instances.size() != 1 )
      {
         error = "the configuration must name exactly one instance";
         return false;
      }
      const InstanceConfig& inst = config.instances.first();
      store.reset( new LimsStore( inst ) );
      if ( !store->ensureConnected( error ) )
      {
         error = "cannot sign in to the LIMS database: " + error;
         return false;
      }
      feed.reset( new FeedWriter( inst.feedDir ) );
      gate.reset( new PluginGate( inst.pluginStateRoot, inst.name, inst.licenseKeys, &clock ) );

      for ( const InstrumentConfig& configured : inst.instruments )
      {
         std::unique_ptr<InstrumentRuntime> rt( new InstrumentRuntime );
         rt->config = configured;
         if ( !store->instrumentRecord( rt->config, error ) )
            return false;
         const QString missing = rt->config.problemAfterRecord();
         if ( !missing.isEmpty() )
         {
            error = missing;
            return false;
         }

         InstrumentContext ctx;
         ctx.instance       = inst.name;
         ctx.instanceIdFile = QDir( QDir( inst.pluginStateRoot ).filePath( inst.name ) ).filePath( "instance-id" );
         ctx.instrumentId   = rt->config.id;
         ctx.instrumentName = rt->config.name;
         ctx.timing         = config.timing;
         ctx.startedMs      = startedAt.toMSecsSinceEpoch();
         ctx.workerId       = workerId;

         rt->native.reset( new NativePg( rt->config.optima, QString( "oc-native-%1" ).arg( rt->config.id ) ) );
         rt->link.reset( new TlsLink( rt->config.tls, config.timing.connectTimeoutMs ) );
         rt->scans.reset( new XpnScanReader( rt->config.optima ) );
         rt->submitter.reset( new OptimaSubmitter( rt->native.get() ) );
         rt->observer.reset( new Observer( ctx, store.get(), rt->native.get(), rt->link.get(), rt->scans.get(),
                                           feed.get(), &clock ) );
         rt->commands.reset( new CommandExecutor( ctx, store.get(), rt->link.get(), rt->observer.get(), gate.get(), &clock ) );
         rt->submits.reset( new SubmitExecutor( ctx, store.get(), rt->submitter.get(), store.get(), gate.get(), &clock ) );
         rt->worker.reset( new InstrumentWorker( ctx, workerId, store.get(), rt->observer.get(), rt->commands.get(),
                                                 rt->submits.get(), gate.get(), &clock ) );
         qInfo() << "optima connector:" << inst.name << "instrument" << rt->config.id << rt->config.name << "database"
                 << rt->config.optima.host << rt->config.optima.port << "TLS" << rt->config.tls.host << rt->config.tls.port
                 << "peer" << rt->config.tls.peerName;
         instruments.push_back( std::move( rt ) );
      }

      // Leases of an earlier process: a PENDING one is freed, a DISPATCHED one becomes UNCERTAIN
      const StoreResult r = store->recover();
      lastRecover         = clock.now();
      qInfo() << "optima connector: worker" << workerId << "recovered" << r.outcome << "released" << r.count1
              << "uncertain" << r.count2;
      if ( !OptimaSubmitter::available() )
         qWarning() << "optima connector: built without US_OptimaSubmit; submissions are refused";
      return true;
   }

   void Service::tick( bool stopping )
   {
      const QDateTime now = clock.now();
      if ( lastRecover.secsTo( now ) >= config.timing.recoverSeconds )
      {
         lastRecover         = now;
         const StoreResult r = store->recover();
         if ( r.count1 > 0 || r.count2 > 0 )
            qInfo() << "optima connector: recovered expired leases: released" << r.count1 << "uncertain" << r.count2;
      }
      for ( auto& rt : instruments )
         rt->worker->tick( stopping );
      if ( !lastStatus.isValid() || lastStatus.secsTo( clock.now() ) >= 5 )
         writeStatus( stopping );
   }

   void Service::shutdown()
   {
      for ( auto& rt : instruments )
         rt->worker->shutdown();
      for ( auto& rt : instruments )
         rt->link->disconnect();
      writeStatus( true );
   }

   void Service::writeStatus( bool stopping )
   {
      lastStatus = clock.now();
      QJsonObject obj;
      obj["service"]          = "us_optima_connector";
      obj["instance"]         = config.instances.value( 0 ).name;
      obj["pid"]              = qint64( QCoreApplication::applicationPid() );
      obj["worker_id"]        = workerId;
      obj["started_at"]       = isoUtc( startedAt );
      obj["written_at"]       = isoUtc( lastStatus );
      obj["stopping"]         = stopping;
      obj["submit_available"] = OptimaSubmitter::available();
      QString gateReason;
      obj["plugin_available"] = gate ? gate->available( gateReason ) : false;
      obj["plugin_reason"]    = gateReason;
      QJsonArray list;
      for ( auto& rt : instruments )
         list.append( rt->worker->status() );
      obj["instruments"] = list;

      QDir().mkpath( QFileInfo( config.statusFile ).absolutePath() );
      QSaveFile file( config.statusFile );
      if ( file.open( QIODevice::WriteOnly ) )
      {
         file.write( QJsonDocument( obj ).toJson( QJsonDocument::Indented ) );
         if ( file.commit() )
            QFile::setPermissions( config.statusFile, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup );
      }
   }
}
