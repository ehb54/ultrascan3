#include "capture.h"

#include "us_db2.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>

namespace
{
const char* kConn = "baseline-capture";

// Tables a submission writes, with their keys
const QList<QPair<QString, QString>> kOptimaTables = {
   { "ExperimentDefinition",       "ExperimentId" },
   { "CentrifugeRunProfile",       "FugeRunProfileId" },
   { "CellParameters",             "CellParamId" },
   { "AbsorbanceScanParameters",   "ScanId" },
   { "InterferenceScanParameters", "ScanId" },
   { "FluorescenceScanParameters", "ScanId" },
   { "WavelengthScanParameters",   "ScanId" },
   { "ExperimentRun",              "RunId" },
};

// Data tables read by run, with the per-scan columns kept in full (arrays only digested)
const QStringList kDataTables = {
   "AbsorbanceScanData", "InterferenceScanData", "FluorescenceScanData",
   "WavelengthScanData", "SystemStatusData"
};

QJsonValue toJson( const QVariant& v )
{
   if ( v.isNull() )
      return QJsonValue::Null;
   switch ( v.typeId() )
   {
      case QMetaType::Int:
      case QMetaType::LongLong:
      case QMetaType::UInt:
      case QMetaType::ULongLong:
         return QJsonValue( v.toLongLong() );
      case QMetaType::Double:
      case QMetaType::Float:
         return QJsonValue( v.toDouble() );
      case QMetaType::Bool:
         return QJsonValue( v.toBool() );
      case QMetaType::QDateTime:
         return QJsonValue( v.toDateTime().toUTC().toString( Qt::ISODateWithMs ) );
      default:
         return QJsonValue( v.toString() );
   }
}
}

namespace Capture
{

bool openOptima( const QString& host, int port, const QString& db,
                 const QString& user, const QString& pass, QString& err )
{
   QSqlDatabase c = QSqlDatabase::contains( kConn ) ? QSqlDatabase::database( kConn, false )
                                                    : QSqlDatabase::addDatabase( "QPSQL", kConn );
   c.setHostName( host );
   c.setPort( port );
   c.setDatabaseName( db );
   c.setUserName( user );
   c.setPassword( pass );
   if ( !c.open() )
   {
      err = c.lastError().text();
      return false;
   }
   return true;
}

QJsonArray optimaRows( const QString& sql )
{
   QJsonArray rows;
   QSqlQuery q( QSqlDatabase::database( kConn ) );
   if ( !q.exec( sql ) )
   {
      QJsonObject e;
      e["error"] = q.lastError().text();
      e["sql"]   = sql;
      rows.append( e );
      return rows;
   }
   while ( q.next() )
   {
      QJsonObject r;
      const QSqlRecord rec = q.record();
      for ( int i = 0; i < rec.count(); ++i )
         r[ rec.fieldName( i ) ] = toJson( q.value( i ) );
      rows.append( r );
   }
   return rows;
}

QJsonObject optimaMaxIds()
{
   QJsonObject ids;
   for ( const auto& t : kOptimaTables )
   {
      QJsonArray r = optimaRows( QString( "SELECT COALESCE(MAX(\"%2\"),0) AS m FROM \"AUC_schema\".\"%1\"" )
                                 .arg( t.first, t.second ) );
      ids[ t.first ] = r.isEmpty() ? 0 : r[ 0 ].toObject()[ "m" ].toVariant().toLongLong();
   }
   return ids;
}

QJsonObject optimaRowsSince( const QJsonObject& maxIds )
{
   QJsonObject out;
   for ( const auto& t : kOptimaTables )
      out[ t.first ] = optimaRows(
         QString( "SELECT * FROM \"AUC_schema\".\"%1\" WHERE \"%2\" > %3 ORDER BY \"%2\"" )
            .arg( t.first, t.second )
            .arg( maxIds[ t.first ].toVariant().toLongLong() ) );
   return out;
}

QJsonObject optimaRunDigest( qint64 runId )
{
   QJsonObject out;
   for ( const QString& t : kDataTables )
   {
      QJsonObject d;
      const QJsonArray agg = optimaRows( QString(
         "SELECT count(*) AS n, md5(string_agg(row_to_json(t)::text, E'\\n' ORDER BY \"DataId\")) AS md5 "
         "FROM \"AUC_schema\".\"%1\" t WHERE \"RunId\" = %2" ).arg( t ).arg( runId ) );
      d["summary"] = agg.isEmpty() ? QJsonValue() : agg[ 0 ];
      const bool scan = t != "SystemStatusData";
      const QString cols = scan
         ? "\"DataId\",\"ScanSeqNum\",\"ScanTypeFlag\",\"ModulePosition\",\"CellPosition\","
           "\"Wavelength\",\"RadialPath\",\"Count\",\"ExperimentTime\",\"RPM\",\"Temperature\","
           "\"OmegaSquaredT\",\"StageNum\",\"ExperimentStart\","
           "md5(row_to_json(t)::text) AS row_md5"
         : "*";
      d["rows"] = optimaRows( QString( "SELECT %1 FROM \"AUC_schema\".\"%2\" t WHERE \"RunId\" = %3 ORDER BY \"DataId\"" )
                              .arg( cols, t ).arg( runId ) );
      out[ t ] = d;
   }
   out["ExperimentRun"] = optimaRows( QString( "SELECT * FROM \"AUC_schema\".\"ExperimentRun\" WHERE \"RunId\" = %1" ).arg( runId ) );
   return out;
}

qint64 optimaScanCount( qint64 runId )
{
   const QJsonArray r = optimaRows( QString(
      "SELECT (SELECT count(*) FROM \"AUC_schema\".\"AbsorbanceScanData\" WHERE \"RunId\"=%1)"
      " + (SELECT count(*) FROM \"AUC_schema\".\"InterferenceScanData\" WHERE \"RunId\"=%1)"
      " + (SELECT count(*) FROM \"AUC_schema\".\"FluorescenceScanData\" WHERE \"RunId\"=%1) AS n" ).arg( runId ) );
   return r.isEmpty() ? -1 : r[ 0 ].toObject()[ "n" ].toVariant().toLongLong();
}

QJsonArray limsRows( US_DB2* db, const QString& table, const QString& where )
{
   QJsonArray rows;
   QStringList names, exprs;
   // rawQuery: US_DB2::query( QString ) expects a stored-procedure status set first.
   db->rawQuery( QString( "SELECT COLUMN_NAME, DATA_TYPE FROM information_schema.COLUMNS "
                       "WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = '%1' "
                       "ORDER BY ORDINAL_POSITION" ).arg( table ) );
   while ( db->next() )
   {
      const QString col  = db->value( 0 ).toString();
      const QString type = db->value( 1 ).toString().toLower();
      names << col;
      if ( type.contains( "blob" ) || type == "binary" || type == "varbinary" )
         // An AUC blob holds its row GUID (bytes 11 to 26) and a trailing CRC; body_md5 digests the rest
         exprs << QString( "CONCAT('len=', LENGTH(`%1`), ' md5=', MD5(`%1`), IF(LEFT(`%1`, 4) = 'UCDA' AND LENGTH(`%1`) > 30, "
                           "CONCAT(' body_md5=', MD5(CONCAT(LEFT(`%1`, 10), SUBSTRING(`%1`, 27, LENGTH(`%1`) - 30)))), ''))" ).arg( col );
      else
         exprs << QString( "`%1`" ).arg( col );
   }
   if ( names.isEmpty() )
   {
      QJsonObject e;
      e["error"] = db->lastErrno() != US_DB2::OK && db->lastErrno() != US_DB2::NOROWS
                   ? "column query failed: " + db->lastError() : "no such table: " + table;
      rows.append( e );
      return rows;
   }
   const QString before = db->lastError();
   db->rawQuery( QString( "SELECT %1 FROM `%2` WHERE %3" ).arg( exprs.join( "," ), table, where ) );
   if ( db->lastError() != before )
   {
      QJsonObject e;
      e["error"] = db->lastError();
      rows.append( e );
      return rows;
   }
   while ( db->next() )
   {
      QJsonObject r;
      for ( int i = 0; i < names.size(); ++i )
         r[ names[ i ] ] = toJson( db->value( i ) );
      rows.append( r );
   }
   return rows;
}

qint64 limsMax( US_DB2* db, const QString& table, const QString& pk )
{
   db->rawQuery( QString( "SELECT COALESCE(MAX(`%1`),0) FROM `%2`" ).arg( pk, table ) );
   return db->next() ? db->value( 0 ).toLongLong() : -1;
}

QString sha256File( const QString& path )
{
   QFile f( path );
   if ( !f.open( QIODevice::ReadOnly ) )
      return QString();
   QCryptographicHash h( QCryptographicHash::Sha256 );
   h.addData( &f );
   return h.result().toHex();
}

QJsonArray fileManifest( const QString& dir, const QString& copyTo )
{
   QJsonArray out;
   QDir d( dir );
   if ( !copyTo.isEmpty() )
      QDir().mkpath( copyTo );
   for ( const QFileInfo& fi : d.entryInfoList( QDir::Files, QDir::Name ) )
   {
      QJsonObject e;
      e["name"]   = fi.fileName();
      e["bytes"]  = fi.size();
      e["sha256"] = sha256File( fi.absoluteFilePath() );
      out.append( e );
      if ( !copyTo.isEmpty() )
         QFile::copy( fi.absoluteFilePath(), copyTo + "/" + fi.fileName() );
   }
   return out;
}

bool writeJson( const QString& path, const QJsonValue& value )
{
   QDir().mkpath( QFileInfo( path ).absolutePath() );
   QFile f( path );
   if ( !f.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
      return false;
   const QJsonDocument doc = value.isArray() ? QJsonDocument( value.toArray() )
                                             : QJsonDocument( value.toObject() );
   f.write( doc.toJson( QJsonDocument::Indented ) );
   return true;
}

QJsonValue readJson( const QString& path )
{
   QFile f( path );
   if ( !f.open( QIODevice::ReadOnly ) )
      return QJsonValue();
   const QJsonDocument doc = QJsonDocument::fromJson( f.readAll() );
   return doc.isArray() ? QJsonValue( doc.array() ) : QJsonValue( doc.object() );
}

}
