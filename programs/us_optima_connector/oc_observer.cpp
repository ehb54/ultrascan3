//! \file oc_observer.cpp
#include "oc_observer.h"

#include <QFile>

#include <algorithm>
#include <cmath>

namespace US_OptimaConnector
{
   namespace
   {
      QString opticsName( const QString& runType )
      {
         if ( runType == "RI" )
            return "Absorbance";
         if ( runType == "IP" )
            return "Interference";
         if ( runType == "FI" )
            return "Fluorescence";
         if ( runType == "WI" )
            return "Wavelength";
         return runType;
      }

      QJsonValue intOrNull( int value, int nullValue )
      {
         return value == nullValue ? QJsonValue( QJsonValue::Null ) : QJsonValue( value );
      }

      QJsonObject observationJson( const ChannelHealth& ch )
      {
         QJsonObject obj;
         obj["observed_at"] = ch.lastSuccess.isValid() ? QJsonValue( isoUtc( ch.lastSuccess ) ) : QJsonValue();
         obj["ok"]          = ch.ok;
         obj["reason"]      = ch.reason;
         return obj;
      }
   }

   Observer::Observer( const InstrumentContext& context, OperationStore* store, NativeDb* native, CommandLink* link,
                       ScanReader* scans, FeedSink* feed, Clock* clock )
      : ctx( context ), store( store ), native( native ), link( link ), scanReader( scans ), feedSink( feed ),
        clock( clock )
   {
   }

   QJsonValue Observer::number( const QString& text )
   {
      bool         ok    = false;
      const double value = text.trimmed().toDouble( &ok );
      if ( !ok || !std::isfinite( value ) )
         return QJsonValue();
      return value;
   }

   QJsonObject Observer::dbSnapshot( const NativeRun& run, const QDateTime& at, int scanRows )
   {
      QJsonObject obj;
      obj["run_id"]          = intOrNull( run.runId, 0 );
      obj["run_status"]      = run.runId == 0 ? QJsonValue() : intOrNull( run.runStatus, -1 );
      obj["experiment_id"]   = intOrNull( run.experimentId, 0 );
      obj["experiment_name"] = run.runId == 0 ? QJsonValue() : QJsonValue( run.experimentName );
      obj["observed_at"]     = isoUtc( at );
      if ( scanRows >= 0 )
         obj["scan_rows"] = scanRows;
      return obj;
   }

   QJsonObject Observer::tlsSnapshot( const Heartbeat& hb )
   {
      QJsonObject obj;
      obj["stage"]         = intOrNull( hb.stage, -1 );
      obj["stages"]        = intOrNull( hb.stages, -1 );
      obj["elapsed"]       = number( hb.elapsed );
      obj["instrument_s"]  = number( hb.elapsed );
      obj["omega2t"]       = number( hb.omega2t );
      obj["rpm"]           = number( hb.rpm );
      obj["temperature_c"] = number( hb.temperature );
      obj["vacuum_um"]     = number( hb.vacuum );
      obj["running_scan"]  = number( hb.runningScan );
      obj["total_scans"]   = number( hb.totalScans );
      obj["received_at"]   = isoUtc( hb.receivedAt );
      return obj;
   }

   Heartbeat Observer::heartbeat() const
   {
      return link->heartbeat();
   }

   QJsonObject Observer::lastInstrumentSnapshot( const QString& channel ) const
   {
      return channel == "db" ? lastDb : lastTls;
   }

   bool Observer::heartbeatFresh( const QDateTime& now ) const
   {
      const Heartbeat hb = link->heartbeat();
      return link->isVerified() && hb.valid() && hb.receivedAt.secsTo( now ) <= ctx.timing.heartbeatStaleSeconds;
   }

   void Observer::tick()
   {
      const QDateTime now = clock->now();
      checkDb( now );
      checkTls( now );
      recordInstrument( now, false );
      followBindings( now );
      for ( auto it = feeds.begin(); it != feeds.end(); ++it )
         followRun( it.value(), now );
   }

   void Observer::checkDb( const QDateTime& now )
   {
      QString   err;
      NativeRun run;
      const bool ok = native->ensureConnected( err ) && native->currentRun( run, err );
      if ( ok )
      {
         current   = run;
         currentAt = now;
      }
      const bool changed = healthState.update( "db", ok, ok ? QString() : "Optima database: " + err, now );
      if ( changed )
         recordInstrument( now, true );
   }

   void Observer::checkTls( const QDateTime& now )
   {
      QString reason;
      if ( !link->isVerified() )
      {
         if ( !lastConnectTry.isValid() || lastConnectTry.secsTo( now ) >= ctx.timing.reconnectSeconds )
         {
            lastConnectTry = now;
            link->ensureConnected( reason );
         }
         else
         {
            // The stored reason already carries the channel prefix added below
            reason = healthState.channel( "tls" ).reason;
            if ( reason.startsWith( "TLS: " ) )
               reason = reason.mid( 5 );
         }
      }

      bool ok = false;
      if ( !link->isVerified() )
      {
         if ( reason.isEmpty() )
            reason = "no verified TLS session";
      }
      else
      {
         const Heartbeat hb = link->heartbeat();
         if ( !hb.valid() )
            reason = "connected, but no status message has arrived";
         else if ( hb.receivedAt.secsTo( now ) > ctx.timing.heartbeatStaleSeconds )
            reason = QString( "no status message for %1 s" ).arg( hb.receivedAt.secsTo( now ) );
         else
            ok = true;
      }
      const bool changed = healthState.update( "tls", ok, ok ? QString() : "TLS: " + reason, now );
      if ( changed )
         recordInstrument( now, true );
   }

   void Observer::recordInstrument( const QDateTime& now, bool force )
   {
      if ( !force && lastInstrumentRecord.isValid()
           && lastInstrumentRecord.secsTo( now ) < ctx.timing.observationRecordSeconds )
         return;
      lastInstrumentRecord = now;

      const ChannelHealth db  = healthState.channel( "db" );
      const ChannelHealth tls = healthState.channel( "tls" );
      if ( db.ok )
         lastDb = dbSnapshot( current, currentAt );
      if ( tls.ok )
         lastTls = tlsSnapshot( link->heartbeat() );

      const StoreResult r1 = store->observation( ctx.instrumentId, 0, "db", db.ok, db.reason, db.ok ? lastDb : QJsonObject() );
      const StoreResult r2 = store->observation( ctx.instrumentId, 0, "tls", tls.ok, tls.reason, tls.ok ? lastTls : QJsonObject() );
      const bool        ok = r1.accepted() && r2.accepted();
      healthState.update( "lims", ok, ok ? QString() : "LIMS observation record failed: " + ( r1.accepted() ? r2.error : r1.error ), now );
   }

   void Observer::followBindings( const QDateTime& now )
   {
      if ( lastBindings.isValid() && lastBindings.secsTo( now ) < ctx.timing.observationRecordSeconds )
         return;
      lastBindings = now;

      QList<Binding> list;
      QString        err;
      if ( !store->bindings( ctx.instrumentId, list, err ) )
      {
         healthState.update( "lims", false, "LIMS run bindings: " + err, now );
         return;
      }

      // One row per binding: follow each run through its selected binding, else its first
      QMap<int, Binding> chosen;
      QList<int>         present;
      for ( const Binding& b : list )
      {
         if ( b.instrumentId != 0 && b.instrumentId != ctx.instrumentId )
            continue;
         if ( !chosen.contains( b.autoflowId ) )
            present << b.autoflowId;
         if ( !chosen.contains( b.autoflowId ) || ( b.selected && !chosen[b.autoflowId].selected ) )
            chosen[b.autoflowId] = b;
      }
      for ( const int id : present )
      {
         const Binding& b = chosen[id];
         if ( !feeds.contains( b.autoflowId ) )
         {
            RunFeed feed;
            feed.binding        = b;
            feeds[b.autoflowId] = feed;
         }
         RunFeed& feed = feeds[b.autoflowId];
         feed.binding  = b;
         discoverRun( b, now );
      }
      for ( const int id : feeds.keys() )
      {
         if ( !present.contains( id ) )
         {
            feeds.remove( id );
            boundRuns.remove( id );
         }
      }
   }

   void Observer::discoverRun( const Binding& b, const QDateTime& now )
   {
      RunFeed& feed = feeds[b.autoflowId];
      if ( !healthState.ok( "db" ) )
         return;

      QList<NativeRun> runs;
      QString          err;
      if ( !native->runsForExperiment( b.experimentId, runs, err ) )
      {
         healthState.update( "db", false, "Optima database: " + err, now );
         return;
      }
      const bool selected = b.selected && b.runId != 0;
      if ( runs.isEmpty() )
      {
         if ( !selected )
            feed.progress = QString( "Run named %1 was submitted to: %2. Please start this method scan from the instrument panel." )
                               .arg( b.runName, ctx.instrumentName );
         return;
      }

      // Exactly one run and none selected yet: it is the submission's run
      if ( !selected && runs.size() == 1 )
      {
         const NativeRun   run = runs.first();
         const StoreResult r   = store->bind( b.actorId, b.operationId, b.autoflowId, b.experimentId, run.runId, true );
         if ( r.accepted() )
         {
            bindProblems.remove( b.autoflowId );
            boundRuns[b.autoflowId].insert( run.runId );
            feed.binding.runId    = run.runId;
            feed.binding.selected = true;
            if ( !feed.binding.runStarted.isValid() )
               feed.binding.runStarted = now;
            feed.progress.clear();
         }
         else
         {
            bindProblems[b.autoflowId] = QString( "binding native run %1 failed: %2 %3" ).arg( run.runId ).arg( r.outcome, r.error );
            feed.progress              = bindProblems[b.autoflowId];
         }
         return;
      }

      // Every other run is recorded unselected; the connector never chooses between runs or removes any
      QSet<int>&  bound = boundRuns[b.autoflowId];
      QStringList others;
      QString     failure;
      for ( const NativeRun& run : runs )
      {
         if ( selected && run.runId == b.runId )
            continue;
         others << QString::number( run.runId );
         if ( bound.contains( run.runId ) )
            continue;
         const StoreResult r = store->bind( b.actorId, b.operationId, b.autoflowId, b.experimentId, run.runId, false );
         if ( r.accepted() )
            bound.insert( run.runId );
         else
            failure = QString( "binding native run %1 failed: %2 %3" ).arg( run.runId ).arg( r.outcome, r.error );
      }
      if ( selected && others.isEmpty() )
      {
         bindProblems.remove( b.autoflowId );
      }
      else if ( selected )
      {
         bindProblems[b.autoflowId] = failure.isEmpty()
                                         ? QString( "native experiment %1 also has runs %2; they are recorded, not followed" )
                                              .arg( b.experimentId ).arg( others.join( ", " ) )
                                         : failure;
         if ( !failure.isEmpty() )
            feed.progress = failure;
      }
      else
      {
         bindProblems[b.autoflowId] = failure.isEmpty()
                                         ? QString( "native experiment %1 has runs %2; the operator chooses one" )
                                              .arg( b.experimentId ).arg( others.join( ", " ) )
                                         : failure;
         feed.progress = bindProblems[b.autoflowId];
      }
   }

   void Observer::newEpoch( RunFeed& feed )
   {
      feed.epochCounter++;
      feed.epoch = QString( "%1-%2-%3-%4" ).arg( feed.binding.autoflowId ).arg( feed.run.runId ).arg( ctx.startedMs ).arg( feed.epochCounter );
      feed.triples.clear();
      QString err;
      if ( !feedSink->startEpoch( feed.binding.autoflowId, feed.epoch, err ) )
         feed.readError = "feed: " + err;
      if ( !feed.system.isEmpty() && !feedSink->appendSystem( feed.binding.autoflowId, feed.epoch, feed.system, err ) )
         feed.readError = "feed: " + err;
   }

   void Observer::followRun( RunFeed& feed, const QDateTime& now )
   {
      const int runId = feed.binding.selected ? feed.binding.runId : 0;
      if ( feed.epoch.isEmpty() || feed.run.runId != runId )
      {
         feed.run        = NativeRun();
         feed.run.runId  = runId;
         feed.system.clear();
         feed.layout.clear();
         feed.scanRows   = 0;
         feed.ended      = false;
         feed.finalRead  = false;
         feed.lastScanRead = QDateTime();
         feed.lastRecord   = QDateTime();
         newEpoch( feed );
         writeHead( feed, now );
      }
      if ( runId == 0 )
      {
         if ( !feed.lastRecord.isValid() || feed.lastRecord.secsTo( now ) >= ctx.timing.observationRecordSeconds )
         {
            feed.lastRecord = now;
            writeHead( feed, now );
         }
         return;
      }

      // A new status point rewrites the head so readers see its sequence number
      bool            headDue = false;
      const Heartbeat hb      = link->heartbeat();
      if ( !feed.ended && hb.valid() && hb.receivedAt > feed.lastPointHb && current.runId == runId
           && heartbeatFresh( now ) )
      {
         appendPoint( feed, hb, now );
         headDue = true;
      }

      if ( !feed.lastRecord.isValid() || feed.lastRecord.secsTo( now ) >= ctx.timing.observationRecordSeconds )
      {
         NativeRun nr;
         bool      found = false;
         QString   err;
         if ( healthState.ok( "db" ) && native->run( runId, nr, found, err ) )
         {
            if ( found )
            {
               feed.run   = nr;
               feed.ended = ( nr.runStatus == 0 || nr.runStatus == 5 );
            }
            else
            {
               feed.readError = QString( "native run %1 is not found" ).arg( runId );
            }
         }
         else if ( !err.isEmpty() )
         {
            healthState.update( "db", false, "Optima database: " + err, now );
         }
         recordRun( feed, now, false );
         headDue = true;
      }

      const bool scanDue = !feed.lastScanRead.isValid() || feed.lastScanRead.secsTo( now ) >= ctx.timing.scanReadSeconds
                           || ( feed.ended && !feed.finalRead );
      if ( scanDue && !feed.finalRead && healthState.ok( "db" ) )
      {
         feed.lastScanRead = now;
         if ( readScans( feed, now ) && feed.ended )
         {
            feed.finalRead = true;
            recordRun( feed, now, true );
         }
         headDue = true;
      }
      if ( headDue )
         writeHead( feed, now );
   }

   QJsonObject Observer::scanJson( const ScanRecord& s, int seq ) const
   {
      QJsonObject obj;
      obj["seq"]           = seq;
      obj["stage"]         = s.stage;
      obj["scan"]          = s.scan;
      obj["time_s"]        = s.timeS;
      obj["rpm"]           = s.rpm;
      obj["temperature_c"] = s.temperature;
      obj["omega2t"]       = s.omega2t;
      obj["wavelength"]    = s.wavelength;
      double     ymin = 0.0, ymax = 0.0;
      QJsonArray values;
      for ( int ii = 0; ii < s.values.size(); ii++ )
      {
         const double v = s.values[ii];
         if ( ii == 0 || v < ymin )
            ymin = v;
         if ( ii == 0 || v > ymax )
            ymax = v;
         values.append( v );
      }
      obj["ymin"]   = ymin;
      obj["ymax"]   = ymax;
      obj["values"] = values;
      return obj;
   }

   bool Observer::readScans( RunFeed& feed, const QDateTime& now )
   {
      Q_UNUSED( now );
      ScanSet set;
      QString err;
      if ( !scanReader->read( feed.run.runId, set, err ) )
      {
         feed.readError = "scans: " + err;
         return false;
      }
      feed.readError.clear();

      for ( OpticsScans& optics : set.optics )
      {
         std::sort( optics.triples.begin(), optics.triples.end(),
                    []( const TripleScans& a, const TripleScans& b ) { return a.sortKey() < b.sortKey(); } );
      }

      // A changed grid, a shorter series or a changed earlier scan starts a new epoch
      bool reset = false;
      for ( const OpticsScans& optics : set.optics )
      {
         for ( const TripleScans& t : optics.triples )
         {
            const QString id = optics.runType + "|" + t.key();
            if ( !feed.triples.contains( id ) )
               continue;
            const TripleState& st = feed.triples[id];
            if ( st.radius != t.radius || t.scans.size() < st.keys.size() )
               reset = true;
            for ( int ii = 0; !reset && ii < st.keys.size(); ii++ )
            {
               if ( st.keys[ii] != qMakePair( t.scans[ii].stage, t.scans[ii].scan ) )
                  reset = true;
            }
         }
      }
      if ( reset )
         newEpoch( feed );

      const int af = feed.binding.autoflowId;
      for ( const OpticsScans& optics : set.optics )
      {
         for ( const TripleScans& t : optics.triples )
         {
            const QString id    = optics.runType + "|" + t.key();
            const bool    isNew = !feed.triples.contains( id );
            TripleState&  st    = feed.triples[id];
            if ( isNew )
            {
               st.runType = optics.runType;
               st.key     = t.key();
               st.radius  = t.radius;
               if ( !feedSink->writeRadius( af, feed.epoch, optics.runType, t.key(), t.radius, err ) )
               {
                  feed.readError = "feed: " + err;
                  feed.triples.remove( id );
                  return false;
               }
            }
            QList<QJsonObject> added;
            for ( int ii = st.keys.size(); ii < t.scans.size(); ii++ )
            {
               const QJsonObject js = scanJson( t.scans[ii], ii + 1 );
               added << js;
               const double ymin = js["ymin"].toDouble();
               const double ymax = js["ymax"].toDouble();
               if ( !st.hasExtent || ymin < st.ymin )
                  st.ymin = ymin;
               if ( !st.hasExtent || ymax > st.ymax )
                  st.ymax = ymax;
               st.hasExtent = true;
            }
            if ( !added.isEmpty() )
            {
               if ( !feedSink->appendScans( af, feed.epoch, optics.runType, t.key(), added, err ) )
               {
                  feed.readError = "feed: " + err;
                  return false;
               }
               for ( int ii = st.keys.size(); ii < t.scans.size(); ii++ )
                  st.keys << qMakePair( t.scans[ii].stage, t.scans[ii].scan );
            }
         }
      }

      feed.layout = set.optics;
      for ( OpticsScans& optics : feed.layout )
      {
         for ( TripleScans& t : optics.triples )
         {
            t.scans.clear();
            t.radius.clear();
         }
      }
      feed.scanRows = set.rows;
      return true;
   }

   void Observer::appendPoint( RunFeed& feed, const Heartbeat& hb, const QDateTime& now )
   {
      feed.lastPointHb  = hb.receivedAt;
      const QJsonValue instrumentS = number( hb.elapsed );
      QJsonObject      p;
      p["seq"]           = feed.system.size() + 1;
      p["observed_at"]   = isoUtc( hb.receivedAt );
      p["elapsed_s"]     = feed.binding.runStarted.isValid() ? QJsonValue( double( feed.binding.runStarted.secsTo( now ) ) )
                                                             : instrumentS;
      p["instrument_s"]  = instrumentS;
      p["rpm"]           = number( hb.rpm );
      p["temperature_c"] = number( hb.temperature );
      p["vacuum_um"]     = number( hb.vacuum );
      p["source"]        = "tls";
      feed.system << p;
      QString err;
      if ( !feedSink->appendSystem( feed.binding.autoflowId, feed.epoch, QList<QJsonObject>() << p, err ) )
         feed.readError = "feed: " + err;
   }

   QJsonObject Observer::controls( const RunFeed& feed, const QDateTime& now ) const
   {
      QString reason;
      if ( feed.run.runId == 0 )
         reason = "no native run is bound";
      else if ( !healthState.ok( "db" ) )
         reason = "the Optima database is not reachable";
      else if ( !heartbeatFresh( now ) )
         reason = "no fresh status message from the instrument";
      else if ( feed.run.runStatus != 2 )
         reason = "the run is not acquiring";
      else if ( current.runId != feed.run.runId )
         reason = QString( "native run %1 is current on the instrument" ).arg( current.runId );
      else if ( link->heartbeat().stage < 1 )
         reason = "the instrument reports no stage";
      QJsonObject one;
      one["eligible"] = reason.isEmpty();
      one["reason"]   = reason;
      QJsonObject out;
      out["stop"] = one;
      out["skip"] = one;
      return out;
   }

   QString Observer::instanceId()
   {
      if ( instanceIdCache.isEmpty() && !ctx.instanceIdFile.isEmpty() )
      {
         QFile f( ctx.instanceIdFile );
         if ( f.open( QIODevice::ReadOnly ) )
            instanceIdCache = QString::fromLatin1( f.read( 200 ) ).trimmed();
      }
      return instanceIdCache.isEmpty() ? ctx.instance : instanceIdCache;
   }

   void Observer::writeHead( RunFeed& feed, const QDateTime& now )
   {
      const Binding& b = feed.binding;
      QJsonObject    head;
      head["contract"]     = "optima-live-feed";
      head["version"]      = "1.0";
      head["epoch"]        = feed.epoch;
      head["generated_at"] = isoUtc( now );

      QJsonObject run;
      run["instance"]              = instanceId();
      run["instrument"]            = ctx.instrumentName;
      run["instrument_id"]         = ctx.instrumentId;
      run["experiment_id"]         = b.experimentId;
      run["run_id"]                = intOrNull( feed.run.runId, 0 );
      run["run_name"]              = b.runName;
      run["native_name"]           = feed.run.runId == 0 || feed.run.experimentName.isEmpty() ? QJsonValue() : QJsonValue( feed.run.experimentName );
      run["autoflow_id"]           = b.autoflowId;
      run["protocol"]              = b.protocolName;
      run["gmp"]                   = b.gmp;
      run["duration_s"]            = b.durationS;
      run["expected_cellchannels"] = number( b.expectedCellChannels );
      run["expected_triples"]      = number( b.expectedTriples );
      head["run"]                  = run;

      QJsonObject nat;
      nat["run_status"] = feed.run.runId == 0 ? QJsonValue() : intOrNull( feed.run.runStatus, -1 );
      nat["scan_rows"]  = feed.scanRows;
      head["native"]    = nat;

      const Heartbeat hb = link->heartbeat();
      if ( hb.valid() && feed.run.runId != 0 && current.runId == feed.run.runId )
      {
         QJsonObject h;
         h["elapsed_s"]     = b.runStarted.isValid() ? QJsonValue( double( b.runStarted.secsTo( now ) ) ) : QJsonValue();
         h["instrument_s"]  = number( hb.elapsed );
         h["omega2t"]       = number( hb.omega2t );
         h["rpm"]           = number( hb.rpm );
         h["temperature_c"] = number( hb.temperature );
         h["vacuum_um"]     = number( hb.vacuum );
         h["stage"]         = intOrNull( hb.stage, -1 );
         h["stages"]        = intOrNull( hb.stages, -1 );
         h["running_scan"]  = number( hb.runningScan );
         h["total_scans"]   = number( hb.totalScans );
         h["received_at"]   = isoUtc( hb.receivedAt );
         head["heartbeat"]  = h;
      }
      else
      {
         head["heartbeat"] = QJsonValue();
      }

      QString progress = feed.progress;
      if ( progress.isEmpty() && !feed.readError.isEmpty() )
         progress = feed.readError;
      head["progress"] = progress;

      QJsonArray optics;
      for ( const OpticsScans& o : feed.layout )
      {
         QJsonObject jo;
         jo["name"]     = o.name.isEmpty() ? opticsName( o.runType ) : o.name;
         jo["run_type"] = o.runType;
         QJsonArray triples;
         for ( const TripleScans& t : o.triples )
         {
            const QString      id = o.runType + "|" + t.key();
            const TripleState st = feed.triples.value( id );
            QJsonObject        jt;
            jt["key"]        = t.key();
            jt["cell"]       = t.cell;
            jt["channel"]    = t.channel;
            jt["wavelength"] = t.wavelength;
            jt["scans"]      = st.keys.size();
            jt["last_seq"]   = st.keys.size();
            QJsonObject ext;
            ext["xmin"]   = st.radius.isEmpty() ? QJsonValue() : QJsonValue( st.radius.first() );
            ext["xmax"]   = st.radius.isEmpty() ? QJsonValue() : QJsonValue( st.radius.last() );
            ext["ymin"]   = st.hasExtent ? QJsonValue( st.ymin ) : QJsonValue();
            ext["ymax"]   = st.hasExtent ? QJsonValue( st.ymax ) : QJsonValue();
            ext["count"]  = st.keys.size();
            jt["extent"]  = ext;
            triples.append( jt );
         }
         jo["triples"] = triples;
         optics.append( jo );
      }
      head["optics"] = optics;

      head["system_origin_s"] = feed.system.isEmpty() ? QJsonValue() : feed.system.first()["elapsed_s"];
      head["system_last_seq"] = feed.system.size();

      QJsonObject obs;
      obs["db"]          = observationJson( healthState.channel( "db" ) );
      obs["tls"]         = observationJson( healthState.channel( "tls" ) );
      head["observation"] = obs;
      head["controls"]    = controls( feed, now );

      QJsonObject completion;
      completion["ended"]      = feed.ended;
      completion["run_status"] = feed.ended ? QJsonValue( feed.run.runStatus ) : QJsonValue();
      completion["state"]      = !feed.ended ? QString() : ( feed.run.runStatus == 5 ? "complete" : "aborted" );
      completion["final_read"] = feed.finalRead;
      head["completion"]       = completion;

      QString err;
      if ( !feedSink->writeHead( b.autoflowId, head, err ) )
         feed.readError = "feed: " + err;
   }

   void Observer::recordRun( RunFeed& feed, const QDateTime& now, bool force )
   {
      if ( !force && feed.lastRecord.isValid() && feed.lastRecord.secsTo( now ) < ctx.timing.observationRecordSeconds )
         return;
      feed.lastRecord = now;
      if ( feed.run.runId == 0 )
         return;

      const ChannelHealth db = healthState.channel( "db" );
      QJsonObject         snap;
      if ( db.ok )
      {
         snap                  = dbSnapshot( feed.run, now, feed.scanRows );
         snap["autoflow_id"]   = feed.binding.autoflowId;
         QJsonObject completion;
         completion["ended"]      = feed.ended;
         completion["state"]      = !feed.ended ? QString() : ( feed.run.runStatus == 5 ? "complete" : "aborted" );
         completion["final_read"] = feed.finalRead;
         snap["completion"]       = completion;
      }
      store->observation( ctx.instrumentId, feed.run.runId, "db", db.ok, db.reason, snap );

      const ChannelHealth tls = healthState.channel( "tls" );
      if ( current.runId == feed.run.runId || !tls.ok )
         store->observation( ctx.instrumentId, feed.run.runId, "tls", tls.ok, tls.reason,
                             tls.ok ? tlsSnapshot( link->heartbeat() ) : QJsonObject() );
   }

   Observation Observer::observe( int runId )
   {
      const QDateTime now = clock->now();
      Observation     obs;
      obs.runId = runId;

      QString   err;
      NativeRun cur;
      if ( !native->ensureConnected( err ) || !native->currentRun( cur, err ) )
      {
         healthState.update( "db", false, "Optima database: " + err, now );
         return obs;
      }
      current   = cur;
      currentAt = now;
      healthState.update( "db", true, QString(), now );
      obs.dbAt          = now;
      obs.currentRunId  = cur.runId;
      obs.currentStatus = cur.runStatus;
      if ( cur.runId == runId )
      {
         obs.runStatus = cur.runStatus;
      }
      else
      {
         NativeRun nr;
         bool      found = false;
         if ( native->run( runId, nr, found, err ) && found )
            obs.runStatus = nr.runStatus;
      }

      const Heartbeat hb = link->heartbeat();
      if ( heartbeatFresh( now ) )
      {
         obs.tlsAt      = hb.receivedAt;
         obs.stage      = hb.stage;
         obs.stages     = hb.stages;
         obs.observedAt = std::min( obs.dbAt, obs.tlsAt );
         obs.source     = "db+tls";
      }
      else
      {
         obs.observedAt = obs.dbAt;
         obs.source     = "db";
      }
      return obs;
   }
}
