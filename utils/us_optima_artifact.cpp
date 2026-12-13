//! \file us_optima_artifact.cpp
#include "us_optima_artifact.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>

namespace
{
const QString SCHEME = QStringLiteral( "optima-artifact://" );

QString sha256( const QByteArray& bytes )
{
   return QString::fromLatin1( QCryptographicHash::hash( bytes, QCryptographicHash::Sha256 ).toHex() );
}

bool safeName( const QString& name )
{
   static const QRegularExpression rx( "^[A-Za-z0-9_-][A-Za-z0-9._-]{0,199}$" );
   return rx.match( name ).hasMatch() && !name.contains( ".." );
}

// Whether dir holds exactly the listed files with their sizes and digests
bool matches( const QString& dir, const QList<US_OptimaArtifact::FileEntry>& files )
{
   const QStringList present = QDir( dir ).entryList( QDir::Files | QDir::NoDotAndDotDot );
   if ( present.size() != files.size() )
      return false;
   for ( const auto& entry : files )
   {
      QFile file( dir + "/" + entry.name );
      if ( file.size() != entry.bytes || !file.open( QIODevice::ReadOnly ) || sha256( file.readAll() ) != entry.sha256 )
         return false;
   }
   return true;
}
} // namespace

bool US_OptimaArtifact::isReference( const QString& dataPath )
{
   return dataPath.startsWith( SCHEME );
}

bool US_OptimaArtifact::parse( const QString& dataPath, Reference& ref )
{
   static const QRegularExpression rx( "^optima-artifact://([1-9][0-9]{0,9})/([1-9][0-9]{0,9})/([1-9][0-9]{0,9})/"
                                       "([0-9a-f]{64})/([A-Za-z0-9_-]{1,60})$" );
   if ( dataPath.size() > 300 )
      return false;
   const QRegularExpressionMatch m = rx.match( dataPath );
   if ( !m.hasMatch() )
      return false;

   qint64 ids[3];
   for ( int i = 0; i < 3; ++i )
   {
      ids[i] = m.captured( i + 1 ).toLongLong();
      if ( ids[i] > 2147483647LL )
         return false;
   }
   ref.instrumentID   = int( ids[0] );
   ref.experimentID   = int( ids[1] );
   ref.nativeRunID    = int( ids[2] );
   ref.manifestSha256 = m.captured( 4 );
   ref.runID          = m.captured( 5 );
   return true;
}

QString US_OptimaArtifact::identity( const Reference& ref )
{
   return QString( "optima:%1:%2:%3" ).arg( ref.instrumentID ).arg( ref.experimentID ).arg( ref.nativeRunID );
}

bool US_OptimaArtifact::manifestFiles( const QByteArray& manifest, const Reference& ref, QList<FileEntry>& files,
                                       QString& error )
{
   files.clear();
   QJsonParseError     perr;
   const QJsonDocument doc = QJsonDocument::fromJson( manifest, &perr );
   const QJsonObject   obj = doc.object();
   if ( perr.error != QJsonParseError::NoError || !doc.isObject() || obj.value( "format" ).toString() != "uslims-optima-artifact" ||
        obj.value( "version" ).toInt() != 1 )
   {
      error = QObject::tr( "The manifest is not a version 1 Optima artifact manifest." );
      return false;
   }
   if ( obj.value( "run_name" ).toString() != ref.runID )
   {
      error = QObject::tr( "The manifest names run %1, not %2." ).arg( obj.value( "run_name" ).toString(), ref.runID );
      return false;
   }

   static const QRegularExpression hexrx( "^[0-9a-f]{64}$" );
   QSet<QString>                   seen;
   for ( const QJsonValue& value : obj.value( "files" ).toArray() )
   {
      const QJsonObject file  = value.toObject();
      const double      bytes = file.value( "bytes" ).toDouble( -1 );
      const FileEntry   entry{ file.value( "name" ).toString(), qint64( bytes ), file.value( "sha256" ).toString() };
      if ( !safeName( entry.name ) || seen.contains( entry.name ) || !hexrx.match( entry.sha256 ).hasMatch() || bytes < 0 ||
           bytes != double( qint64( bytes ) ) )
      {
         error = QObject::tr( "The manifest lists an invalid file entry: %1" ).arg( entry.name );
         return false;
      }
      seen.insert( entry.name );
      files << entry;
   }
   if ( files.isEmpty() )
   {
      error = QObject::tr( "The manifest lists no files." );
      return false;
   }
   return true;
}

US_OptimaArtifact::Result US_OptimaArtifact::fetch( const QString& reference, int autoflowID, Source& source,
                                                   const QString& importRoot )
{
   Result    result;
   Reference ref;
   if ( !parse( reference, ref ) )
   {
      result.error = QObject::tr( "Not a valid Optima artifact reference: %1" ).arg( reference );
      return result;
   }
   result.directory = QDir( importRoot ).absoluteFilePath( ref.runID );

   // The stored artifact must be this run's and match the reference digest
   const QString ident = identity( ref );
   Record        record;
   if ( !source.artifact( ident, record, result.error ) )
      return result;
   if ( record.outcome != "OK" )
   {
      result.error = QObject::tr( "The LIMS refused the artifact (%1): %2" ).arg( record.outcome, record.error );
      return result;
   }
   if ( record.autoflowID != autoflowID )
   {
      result.error = QObject::tr( "The artifact belongs to run %1, not %2." ).arg( record.autoflowID ).arg( autoflowID );
      return result;
   }
   if ( record.manifestSha256 != ref.manifestSha256 || sha256( record.manifest ) != ref.manifestSha256 )
   {
      result.error = QObject::tr( "The stored manifest does not match the reference digest." );
      return result;
   }

   QList<FileEntry> files;
   if ( !manifestFiles( record.manifest, ref, files, result.error ) )
      return result;

   // The stored files are exactly the manifest's
   QList<FileEntry> stored;
   QString          storedSha;
   if ( !source.list( autoflowID, stored, storedSha, result.error ) )
      return result;
   if ( storedSha != ref.manifestSha256 )
   {
      result.error = QObject::tr( "The stored files belong to another manifest." );
      return result;
   }
   QStringList want;
   QStringList have;
   for ( const FileEntry& entry : files )
      want << entry.name;
   for ( const FileEntry& entry : stored )
      have << entry.name;
   want.sort();
   have.sort();
   if ( want != have )
   {
      result.error = QObject::tr( "The stored files are not the manifest's files." );
      return result;
   }

   // Already fetched
   if ( QDir( result.directory ).exists() && matches( result.directory, files ) )
   {
      result.ok = true;
      return result;
   }

   // Files go to a staging directory that becomes the run directory once all are checked
   QDir root( importRoot );
   if ( !root.mkpath( "." ) )
   {
      result.error = QObject::tr( "The import directory %1 cannot be created." ).arg( importRoot );
      return result;
   }
   const QString staging = root.absoluteFilePath( "." + ref.runID + ".fetch-" + QUuid::createUuid().toString( QUuid::Id128 ) );
   if ( !QDir().mkdir( staging ) )
   {
      result.error = QObject::tr( "The staging directory %1 cannot be created." ).arg( staging );
      return result;
   }
   const auto fail = [&]( const QString& error ) {
      QDir( staging ).removeRecursively();
      result.error = error;
      return result;
   };

   for ( const FileEntry& entry : files )
   {
      QByteArray body;
      QString    error;
      if ( !source.content( autoflowID, entry.name, body, error ) )
         return fail( QObject::tr( "%1: %2" ).arg( entry.name, error ) );
      if ( body.size() != entry.bytes || sha256( body ) != entry.sha256 )
         return fail( QObject::tr( "%1 does not match its manifest size and SHA-256." ).arg( entry.name ) );

      QFile file( staging + "/" + entry.name );
      if ( !file.open( QIODevice::WriteOnly ) || file.write( body ) != body.size() || !file.flush() )
         return fail( QObject::tr( "%1 cannot be written to %2." ).arg( entry.name, staging ) );
      file.close();
   }

   // An earlier copy with other content is kept beside it
   if ( QDir( result.directory ).exists() )
   {
      const QString kept = result.directory + ".replaced-" + QDateTime::currentDateTimeUtc().toString( "yyyyMMddHHmmss" );
      if ( !root.rename( result.directory, kept ) )
         return fail( QObject::tr( "%1 exists and cannot be moved aside." ).arg( result.directory ) );
   }
   if ( !root.rename( staging, result.directory ) )
      return fail( QObject::tr( "%1 cannot be renamed to %2." ).arg( staging, result.directory ) );

   result.ok = true;
   return result;
}

const char* const US_OptimaArtifact::DbSource::kListProcedure = "optima_artifact_files";
const char* const US_OptimaArtifact::DbSource::kFileProcedure = "optima_artifact_file_read";

US_OptimaArtifact::DbSource::DbSource( IUS_DB2* db ) : db( db )
{
}

bool US_OptimaArtifact::DbSource::artifact( const QString& identity, Record& record, QString& error )
{
   QStringList qry;
   qry << "optima_artifact_get" << identity << IUS_DB2::nullArgument();
   db->query( qry );
   if ( db->lastErrno() != IUS_DB2::OK || !db->next() )
   {
      error = QObject::tr( "The artifact could not be read (%1): %2" ).arg( db->lastErrno() ).arg( db->lastError() );
      return false;
   }
   record.outcome        = db->value( 0 ).toString();
   record.error          = db->value( 1 ).toString();
   record.autoflowID     = db->value( 7 ).toInt();
   record.manifest       = db->value( 13 ).toByteArray();
   record.manifestSha256 = db->value( 14 ).toString();
   return true;
}

bool US_OptimaArtifact::DbSource::list( int autoflowID, QList<FileEntry>& files, QString& manifestSha256, QString& error )
{
   files.clear();
   QStringList qry;
   qry << kListProcedure << QString::number( autoflowID );
   db->query( qry );
   if ( db->lastErrno() != IUS_DB2::OK )
   {
      error = QObject::tr( "The file list could not be read (%1): %2" ).arg( db->lastErrno() ).arg( db->lastError() );
      return false;
   }
   // outcome, error, artifact_id, manifest_sha256, ord, file_name, bytes, sha256, chunks
   while ( db->next() )
   {
      const QString outcome = db->value( 0 ).toString();
      if ( outcome != "OK" )
      {
         error = QObject::tr( "The LIMS refused the file list (%1): %2" ).arg( outcome, db->value( 1 ).toString() );
         return false;
      }
      bool      ok = false;
      FileEntry entry;
      manifestSha256 = db->value( 3 ).toString();
      entry.name     = db->value( 5 ).toString();
      entry.bytes    = db->value( 6 ).toLongLong( &ok );
      entry.sha256   = db->value( 7 ).toString();
      if ( !ok )
         entry.bytes = -1;
      files << entry;
   }
   return true;
}

bool US_OptimaArtifact::DbSource::content( int autoflowID, const QString& name, QByteArray& body, QString& error )
{
   body.clear();
   int chunks = 1;
   for ( int seq = 0; seq < chunks; ++seq )
   {
      QStringList qry;
      qry << kFileProcedure << QString::number( autoflowID ) << name << QString::number( seq );
      db->query( qry );
      if ( db->lastErrno() != IUS_DB2::OK || !db->next() )
      {
         error = QObject::tr( "The file could not be read (%1): %2" ).arg( db->lastErrno() ).arg( db->lastError() );
         return false;
      }
      // outcome, error, file_name, seq, chunks, bytes, sha256, chunk
      const QString outcome = db->value( 0 ).toString();
      if ( outcome != "OK" )
      {
         error = QObject::tr( "The LIMS refused the file (%1): %2" ).arg( outcome, db->value( 1 ).toString() );
         return false;
      }
      chunks = db->value( 4 ).toInt();
      body += db->value( 7 ).toByteArray();
   }
   return true;
}
