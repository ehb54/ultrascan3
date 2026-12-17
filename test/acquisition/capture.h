// Snapshots of Optima PostgreSQL rows, LIMS rows and files, for the baseline record.
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

class US_DB2;

namespace Capture
{
   // Optima PostgreSQL (separate read connection, not the desktop's)
   bool        openOptima( const QString& host, int port, const QString& db,
                           const QString& user, const QString& pass, QString& err );
   QJsonObject optimaMaxIds();
   QJsonArray  optimaRows( const QString& sql );
   QJsonObject optimaRowsSince( const QJsonObject& maxIds );
   QJsonObject optimaRunDigest( qint64 runId );
   qint64      optimaScanCount( qint64 runId );

   // LIMS MariaDB, through the desktop's own client
   QJsonArray  limsRows( US_DB2* db, const QString& table, const QString& where );
   qint64      limsMax( US_DB2* db, const QString& table, const QString& pk );

   // Files
   QJsonArray  fileManifest( const QString& dir, const QString& copyTo );
   bool        writeJson( const QString& path, const QJsonValue& value );
   QJsonValue  readJson( const QString& path );
   QString     sha256File( const QString& path );
}
