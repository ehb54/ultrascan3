//! \file oc_feed_writer.cpp
#include "oc_feed_writer.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

namespace US_OptimaConnector
{
   namespace
   {
      const QFile::Permissions kDirPerms  = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup
                                           | QFile::ExeGroup;
      const QFile::Permissions kFilePerms = QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup;

      bool safeName( const QString& name )
      {
         static const QRegularExpression rx( "^[A-Za-z0-9_.-]{1,128}$" );
         return rx.match( name ).hasMatch() && name != "." && name != "..";
      }
   }

   FeedWriter::FeedWriter( const QString& root ) : root( root )
   {
   }

   QString FeedWriter::tripleFile( const QString& triple )
   {
      QString stem = triple;
      stem.replace( '/', '.' );
      stem.remove( ' ' );
      return stem;
   }

   QString FeedWriter::runDir( int autoflowId ) const
   {
      return QDir( root ).filePath( QString::number( autoflowId ) );
   }

   QString FeedWriter::epochDir( int autoflowId, const QString& epoch ) const
   {
      return QDir( runDir( autoflowId ) ).filePath( epoch );
   }

   bool FeedWriter::ensureDir( const QString& path, QString& error )
   {
      QDir dir;
      if ( !dir.mkpath( path ) )
      {
         error = QString( "cannot create %1" ).arg( path );
         return false;
      }
      QFile::setPermissions( path, kDirPerms );
      return true;
   }

   bool FeedWriter::startEpoch( int autoflowId, const QString& epoch, QString& error )
   {
      if ( !safeName( epoch ) )
      {
         error = "invalid epoch " + epoch;
         return false;
      }
      if ( !ensureDir( root, error ) || !ensureDir( runDir( autoflowId ), error ) )
         return false;
      const QString dir = epochDir( autoflowId, epoch );
      QDir( dir ).removeRecursively();
      return ensureDir( dir, error ) && ensureDir( dir + "/scans", error ) && ensureDir( dir + "/radius", error );
   }

   bool FeedWriter::writeRadius( int autoflowId, const QString& epoch, const QString& runType, const QString& triple,
                                 const QVector<double>& radius, QString& error )
   {
      const QString stem = tripleFile( triple );
      if ( !safeName( runType ) || !safeName( stem ) || !safeName( epoch ) )
      {
         error = "invalid feed name";
         return false;
      }
      const QString dir = epochDir( autoflowId, epoch ) + "/radius/" + runType;
      if ( !ensureDir( dir, error ) )
         return false;
      QJsonArray values;
      for ( const double r : radius )
         values.append( r );
      QJsonObject obj;
      obj["triple"] = triple;
      obj["radius"] = values;
      QSaveFile file( dir + "/" + stem + ".json" );
      if ( !file.open( QIODevice::WriteOnly ) )
      {
         error = "cannot write " + file.fileName();
         return false;
      }
      file.write( QJsonDocument( obj ).toJson( QJsonDocument::Compact ) );
      if ( !file.commit() )
      {
         error = "cannot write " + file.fileName();
         return false;
      }
      QFile::setPermissions( file.fileName(), kFilePerms );
      return true;
   }

   bool FeedWriter::appendLines( const QString& path, const QList<QJsonObject>& lines, QString& error )
   {
      QByteArray bytes;
      for ( const QJsonObject& line : lines )
      {
         bytes += QJsonDocument( line ).toJson( QJsonDocument::Compact );
         bytes += '\n';
      }
      QFile      file( path );
      const bool fresh = !file.exists();
      if ( !file.open( QIODevice::WriteOnly | QIODevice::Append ) )
      {
         error = "cannot append to " + path;
         return false;
      }
      if ( file.write( bytes ) != bytes.size() || !file.flush() )
      {
         error = "short write to " + path;
         return false;
      }
      file.close();
      if ( fresh )
         QFile::setPermissions( path, kFilePerms );
      return true;
   }

   bool FeedWriter::appendScans( int autoflowId, const QString& epoch, const QString& runType, const QString& triple,
                                 const QList<QJsonObject>& scans, QString& error )
   {
      const QString stem = tripleFile( triple );
      if ( !safeName( runType ) || !safeName( stem ) || !safeName( epoch ) )
      {
         error = "invalid feed name";
         return false;
      }
      const QString dir = epochDir( autoflowId, epoch ) + "/scans/" + runType;
      if ( !ensureDir( dir, error ) )
         return false;
      return appendLines( dir + "/" + stem + ".jsonl", scans, error );
   }

   bool FeedWriter::appendSystem( int autoflowId, const QString& epoch, const QList<QJsonObject>& points, QString& error )
   {
      if ( !safeName( epoch ) )
      {
         error = "invalid epoch";
         return false;
      }
      return appendLines( epochDir( autoflowId, epoch ) + "/system.jsonl", points, error );
   }

   bool FeedWriter::writeHead( int autoflowId, const QJsonObject& head, QString& error )
   {
      if ( !ensureDir( runDir( autoflowId ), error ) )
         return false;
      QSaveFile file( runDir( autoflowId ) + "/head.json" );
      if ( !file.open( QIODevice::WriteOnly ) )
      {
         error = "cannot write " + file.fileName();
         return false;
      }
      file.write( QJsonDocument( head ).toJson( QJsonDocument::Compact ) );
      if ( !file.commit() )
      {
         error = "cannot write " + file.fileName();
         return false;
      }
      QFile::setPermissions( file.fileName(), kFilePerms );

      // Earlier epochs no longer apply once the head names the new one
      const QString epoch = head.value( "epoch" ).toString();
      QDir          dir( runDir( autoflowId ) );
      for ( const QString& name : dir.entryList( QDir::Dirs | QDir::NoDotAndDotDot ) )
      {
         if ( name != epoch )
            QDir( dir.filePath( name ) ).removeRecursively();
      }
      return true;
   }
}
