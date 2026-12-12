//! \file us_data_download.cpp
#include "us_data_download.h"
#include "us_noise.h"
#include <QSaveFile>

namespace
{
bool refuse( QString& error )
{
   error = QObject::tr( "The requested data are not available." );
   return false;
}

// Read one query's rows; false if the procedure reported anything but rows
bool readRows( IUS_DB2* db, const QStringList& query, QList<QVariantList>& rows, int columns )
{
   rows.clear();
   db->query( query );

   if ( db->lastErrno() != IUS_DB2::OK )
   {
      return false;
   }

   while ( db->next() )
   {
      QVariantList values;

      for ( int ii = 0; ii < columns; ii++ )
      {
         values << db->value( ii );
      }

      rows << values;
   }

   return !rows.isEmpty();
}

QList<int> column( const QList<QVariantList>& rows, int index )
{
   QList<int> ids;

   for ( const QVariantList& row : rows )
   {
      ids << row.value( index ).toInt();
   }

   return ids;
}

// Owners of an experiment, as the experiment procedures report them
bool experimentOwners( IUS_DB2* db, int experimentID, QList<int>& owners )
{
   QList<QVariantList> rows;

   if ( !readRows( db, QStringList() << "get_experiment_info" << QString::number( experimentID ), rows, 15 ) )
   {
      return false;
   }

   owners = column( rows, 14 );
   return true;
}

// Owners of a model; the rows also carry the model XML in column 2
bool modelRows( IUS_DB2* db, int modelID, QList<QVariantList>& rows )
{
   return readRows( db, QStringList() << "get_model_info" << QString::number( modelID ), rows, 9 );
}

// Replace dest with the finished file at tmpPath
bool publish( const QString& tmpPath, const QString& dest, QString& error )
{
   QFile in( tmpPath );
   QSaveFile out( dest );

   if ( !in.open( QIODevice::ReadOnly )  ||  !out.open( QIODevice::WriteOnly ) )
   {
      error = QObject::tr( "The download could not be written." );
      return false;
   }

   while ( !in.atEnd() )
   {
      if ( out.write( in.read( 1 << 20 ) ) < 0 )
      {
         out.cancelWriting();
         error = QObject::tr( "The download could not be written." );
         return false;
      }
   }

   if ( !out.commit() )
   {
      error = QObject::tr( "The download could not be written." );
      return false;
   }

   return true;
}

// A scratch name beside the destination, so the final step is a replace on one volume
QString scratchPath( const QString& dest )
{
   return dest + ".part";
}
}

bool US_DataDownload::fetch( IUS_DB2* db, const US_DataAccess::Actor& actor, const Item& item, QString& error )
{
   error.clear();

   if ( !IUS_DB2::requireConnected( db, "download", error ) )
   {
      return false;
   }

   if ( item.destPath.isEmpty() )
   {
      error = QObject::tr( "No download destination was given." );
      return false;
   }

   if ( item.recType == US_DataInventory::Raw )
   {
      error = QObject::tr( "Raw data cannot be downloaded here." );
      return false;
   }

   if ( !actor.verified )
   {
      return refuse( error );
   }

   QDir().mkpath( QFileInfo( item.destPath ).absolutePath() );
   QString             tmp = scratchPath( item.destPath );
   QList<QVariantList> rows;
   QFile::remove( tmp );

   if ( item.recType == US_DataInventory::Edit )
   {
      if ( !readRows( db, QStringList() << "get_editedData" << QString::number( item.recordID ), rows, 1 ) )
      {
         return refuse( error );
      }

      int rawID = rows.first().value( 0 ).toInt();

      if ( !readRows( db, QStringList() << "get_rawData" << QString::number( rawID ), rows, 5 ) )
      {
         return refuse( error );
      }

      int        experimentID = rows.first().value( 4 ).toInt();
      QList<int> owners;

      if ( !experimentOwners( db, experimentID, owners )  ||
           !US_DataAccess::mayReadEdit( actor, item.recordID, experimentID, owners ) )
      {
         return refuse( error );
      }

      int status = db->readBlobFromDB( tmp, "download_editData", item.recordID );

      if ( status != IUS_DB2::OK )
      {
         QFile::remove( tmp );
         error = QObject::tr( "Edited data download failed (status %1)." ).arg( status );
         return false;
      }
   }

   else if ( item.recType == US_DataInventory::Model )
   {
      if ( !modelRows( db, item.recordID, rows )  ||
           !US_DataAccess::mayReadModel( actor, column( rows, 5 ) ) )
      {
         return refuse( error );
      }

      QFile file( tmp );

      if ( !file.open( QIODevice::WriteOnly | QIODevice::Text ) )
      {
         error = QObject::tr( "The download could not be written." );
         return false;
      }

      file.write( rows.first().value( 2 ).toString().toUtf8() );
      file.close();
   }

   else if ( item.recType == US_DataInventory::Noise )
   {
      if ( !readRows( db, QStringList() << "get_noise_info" << QString::number( item.recordID ), rows, 3 ) )
      {
         return refuse( error );
      }

      int                 modelID = rows.first().value( 2 ).toInt();
      QList<QVariantList> modelInfo;

      if ( !modelRows( db, modelID, modelInfo )  ||
           !US_DataAccess::mayReadModel( actor, column( modelInfo, 5 ) ) )
      {
         return refuse( error );
      }

      US_Noise noise;
      int      status = noise.load( QString::number( item.recordID ), db );

      if ( status == IUS_DB2::OK )
      {
         status = noise.write( tmp );
      }

      if ( status != IUS_DB2::OK )
      {
         QFile::remove( tmp );
         error = QObject::tr( "Noise download failed (status %1)." ).arg( status );
         return false;
      }
   }

   else
   {
      error = QObject::tr( "Unknown record type %1." ).arg( item.recType );
      return false;
   }

   bool ok = publish( tmp, item.destPath, error );
   QFile::remove( tmp );
   return ok;
}

int US_DataDownload::fetchAll( IUS_DB2* db, const US_DataAccess::Actor& actor, const QList<Item>& items,
                               QStringList& errors )
{
   errors.clear();
   int failed = 0;

   for ( const Item& item : items )
   {
      QString error;

      if ( !fetch( db, actor, item, error ) )
      {
         failed++;
      }

      errors << error;
   }

   return failed;
}
