//! \file oc_adapters_native.cpp
//! The instrument-side adapters: TLS over US_LinkSsl, PostgreSQL reads, scans over US_XpnData.
#include "oc_adapters.h"

#include "us_dataIO.h"
#include "us_link_ssl.h"
#include "us_xpn_data.h"

#include <QSqlError>
#include <QSqlQuery>

namespace US_OptimaConnector
{
   // ---- TlsLink ----

   TlsLink::TlsLink( const TlsEndpoint& endpoint, int connectTimeoutMs ) : endpoint( endpoint ), timeoutMs( connectTimeoutMs )
   {
      Link::Trust trust;
      trust.caFile   = endpoint.caFile;
      trust.certFile = endpoint.certFile;
      trust.keyFile  = endpoint.keyFile;
      trust.peerName = endpoint.peerName;
      link.reset( new Link( trust ) );
   }

   TlsLink::~TlsLink() = default;

   bool TlsLink::ensureConnected( QString& reason )
   {
      return link->connectVerified( endpoint.host, endpoint.port, timeoutMs, reason );
   }

   bool TlsLink::isVerified() const
   {
      return link->isVerifiedSession();
   }

   Heartbeat TlsLink::heartbeat() const
   {
      Heartbeat hb;
      if ( !link->lastStatusAt.isValid() )
         return hb;
      hb.receivedAt  = link->lastStatusAt;
      hb.elapsed     = link->elapsedTime;
      hb.omega2t     = link->omega2T;
      hb.rpm         = link->rpm;
      hb.temperature = link->temperature;
      hb.vacuum      = link->vacuum;
      bool ok        = false;
      hb.stage       = link->current_stage.trimmed().toInt( &ok );
      if ( !ok )
         hb.stage = -1;
      hb.stages = link->tot_stages.trimmed().toInt( &ok );
      if ( !ok )
         hb.stages = -1;
      hb.runningScan = link->running_scans;
      hb.totalScans  = link->tot_scans;
      return hb;
   }

   WriteResult TlsLink::writeLine( const QByteArray& line, int timeout )
   {
      WriteResult       r;
      const Link::WriteStatus s = link->writeCommand( line, timeout, r.note );
      r.status = s == Link::Delivered ? WriteResult::Delivered
                                      : ( s == Link::Uncertain ? WriteResult::Uncertain : WriteResult::NotSent );
      return r;
   }

   void TlsLink::disconnect()
   {
      link->disconnectFromServer();
   }

   // ---- NativePg ----

   namespace
   {
      const char* const kRunTable = "\"AUC_schema\".\"ExperimentRun\"";
   }

   NativePg::NativePg( const DbEndpoint& endpoint, const QString& connectionName )
      : endpoint( endpoint ), name( connectionName )
   {
   }

   NativePg::~NativePg()
   {
      {
         QSqlDatabase db = QSqlDatabase::database( name, false );
         if ( db.isValid() )
            db.close();
      }
      QSqlDatabase::removeDatabase( name );
   }

   QSqlDatabase NativePg::database() const
   {
      return QSqlDatabase::database( name, false );
   }

   bool NativePg::ensureConnected( QString& error )
   {
      QSqlDatabase db = QSqlDatabase::database( name, false );
      if ( !db.isValid() )
      {
         db = QSqlDatabase::addDatabase( "QPSQL", name );
         db.setHostName( endpoint.host );
         db.setPort( endpoint.port > 0 ? endpoint.port : 5432 );
         db.setDatabaseName( endpoint.database );
         db.setUserName( endpoint.user );
         db.setConnectOptions( "connect_timeout=5" );
      }
      if ( db.isOpen() )
      {
         QSqlQuery q( db );
         if ( q.exec( "SELECT 1" ) )
            return true;
         db.close();
      }
      db.setPassword( endpoint.currentPassword() );
      if ( !db.open() )
      {
         error = db.lastError().text().trimmed();
         if ( error.isEmpty() )
            error = "cannot connect";
         return false;
      }
      return true;
   }

   bool NativePg::select( const QString& tail, const QVariantList& args, QList<NativeRun>& runs, QString& error )
   {
      runs.clear();
      QSqlDatabase db = QSqlDatabase::database( name, false );
      QSqlQuery    q( db );
      q.prepare( QString( "SELECT \"RunId\", \"ExperimentId\", \"RunStatus\", \"ExperimentName\" FROM %1 %2" )
                    .arg( kRunTable, tail ) );
      for ( int ii = 0; ii < args.size(); ii++ )
         q.bindValue( ii, args[ii] );
      if ( !q.exec() )
      {
         error = q.lastError().text().trimmed();
         db.close();
         return false;
      }
      while ( q.next() )
      {
         NativeRun r;
         r.runId          = q.value( 0 ).toInt();
         r.experimentId   = q.value( 1 ).toInt();
         r.runStatus      = q.value( 2 ).isNull() ? -1 : q.value( 2 ).toInt();
         r.experimentName = q.value( 3 ).toString();
         runs << r;
      }
      return true;
   }

   bool NativePg::runsForExperiment( int experimentId, QList<NativeRun>& runs, QString& error )
   {
      return select( "WHERE \"ExperimentId\" = ? ORDER BY \"RunId\"", QVariantList() << experimentId, runs, error );
   }

   bool NativePg::run( int runId, NativeRun& run, bool& found, QString& error )
   {
      QList<NativeRun> runs;
      if ( !select( "WHERE \"RunId\" = ?", QVariantList() << runId, runs, error ) )
         return false;
      found = !runs.isEmpty();
      if ( found )
         run = runs.first();
      return true;
   }

   bool NativePg::currentRun( NativeRun& run, QString& error )
   {
      QList<NativeRun> runs;
      if ( !select( "ORDER BY \"RunId\" DESC LIMIT 1", QVariantList(), runs, error ) )
         return false;
      run = runs.isEmpty() ? NativeRun() : runs.first();
      return true;
   }

   // ---- XpnScanReader ----

   namespace
   {
      struct OpticsTable
      {
         const char* runType;
         const char* name;
         const char* table;
         int         mask;
      };

      const OpticsTable kOptics[] = {
         { "RI", "Absorbance", "AbsorbanceScanData", 1 },
         { "FI", "Fluorescence", "FluorescenceScanData", 2 },
         { "IP", "Interference", "InterferenceScanData", 4 },
         { "WI", "Wavelength", "WavelengthScanData", 8 },
      };
   }

   XpnScanReader::XpnScanReader( const DbEndpoint& endpoint ) : endpoint( endpoint )
   {
   }

   bool XpnScanReader::read( int runId, ScanSet& set, QString& error )
   {
      set = ScanSet();

      // The (stage, scan) order of each optics table: stage, then scan number in order of first appearance
      const QString conn = QString( "oc-scan-order-%1-%2" ).arg( endpoint.host ).arg( endpoint.port );
      QHash<QString, QList<QPair<int, int>>> order;
      int                                    mask = 0;
      {
         QSqlDatabase db = QSqlDatabase::contains( conn ) ? QSqlDatabase::database( conn, false )
                                                          : QSqlDatabase::addDatabase( "QPSQL", conn );
         db.setHostName( endpoint.host );
         db.setPort( endpoint.port > 0 ? endpoint.port : 5432 );
         db.setDatabaseName( endpoint.database );
         db.setUserName( endpoint.user );
         db.setConnectOptions( "connect_timeout=5" );
         if ( !db.isOpen() )
         {
            password = endpoint.currentPassword();
            db.setPassword( password );
         }
         if ( !db.isOpen() && !db.open() )
         {
            error = db.lastError().text().trimmed();
            return false;
         }
         for ( const OpticsTable& t : kOptics )
         {
            QSqlQuery q( db );
            q.prepare( QString( "SELECT \"StageNum\", \"ScanSeqNum\", MIN(\"DataId\") AS first FROM \"AUC_schema\".\"%1\" "
                                "WHERE \"RunId\" = ? GROUP BY \"StageNum\", \"ScanSeqNum\" ORDER BY \"StageNum\", first" )
                          .arg( t.table ) );
            q.bindValue( 0, runId );
            if ( !q.exec() )
            {
               error = q.lastError().text().trimmed();
               db.close();
               return false;
            }
            QList<QPair<int, int>>& keys = order[t.runType];
            while ( q.next() )
               keys << qMakePair( q.value( 0 ).toInt(), q.value( 1 ).toInt() );
            if ( !keys.isEmpty() )
               mask |= t.mask;
         }
      }
      if ( mask == 0 )
         return true;

      US_XpnData xpn;
      if ( !xpn.connect_data( endpoint.host, endpoint.port > 0 ? endpoint.port : 5432, endpoint.database, endpoint.user,
                              password.isNull() ? endpoint.currentPassword() : password ) )
      {
         error = "US_XpnData cannot connect: " + xpn.lastError();
         return false;
      }
      if ( !xpn.import_data( runId, mask ) )
      {
         error = "US_XpnData import failed: " + xpn.lastError();
         xpn.close();
         return false;
      }

      for ( const OpticsTable& t : kOptics )
      {
         if ( !( mask & t.mask ) )
            continue;
         xpn.set_run_values( QString( "run%1" ).arg( runId ), t.runType );
         QVector<US_DataIO::RawData> all;
         if ( xpn.build_rawData( all ) <= 0 )
            continue;

         const QList<QPair<int, int>>& keys = order.value( t.runType );
         OpticsScans                   optics;
         optics.name    = t.name;
         optics.runType = t.runType;
         for ( const US_DataIO::RawData& rd : all )
         {
            TripleScans triple;
            triple.cell    = rd.cell;
            triple.channel = QString( QChar( rd.channel ) );
            triple.radius  = rd.xvalues;
            if ( !rd.scanData.isEmpty() )
               triple.wavelength = qRound( rd.scanData.first().wavelength );
            for ( int ii = 0; ii < rd.scanData.size(); ii++ )
            {
               const US_DataIO::Scan& s = rd.scanData[ii];
               ScanRecord             rec;
               rec.stage       = ii < keys.size() && keys.size() == rd.scanData.size() ? keys[ii].first : 0;
               rec.scan        = ii < keys.size() && keys.size() == rd.scanData.size() ? keys[ii].second : ii + 1;
               rec.timeS       = s.seconds;
               rec.rpm         = s.rpm;
               rec.temperature = s.temperature;
               rec.omega2t     = s.omega2t;
               rec.wavelength  = s.wavelength;
               rec.values      = s.rvalues;
               triple.scans << rec;
               set.rows++;
            }
            optics.triples << triple;
         }
         set.optics << optics;
      }
      xpn.close();
      return true;
   }
}
