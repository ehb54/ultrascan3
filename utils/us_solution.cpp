//! \file us_solution.cpp
#include "us_solution.h"
#include "ius_db2.h"
#include "us_analyte.h"
#include "us_analyte_save.h"
#include "us_buffer.h"
#include "us_buffer_save.h"
#include "us_datafiles.h"
#include "us_eprofile.h"
#include "us_settings.h"
#include "us_util.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>

constexpr int US_Solution::descriptionLimit;

// The constructor clears out the data structure
US_Solution::US_Solution()
{
   clear();
}

// Function to load a solution from the disk
int US_Solution::readFromDisk( QString& guid )
{
   // Load into a fresh solution and publish it only when the file, its buffer and its
   // analytes all load. A failed read leaves the solution cleared, never partly loaded.
   US_Solution loaded;
   const int   status = loaded.loadFromDisk( guid );
   if ( status == IUS_DB2::OK )
   {
      *this = loaded;
   }
   else
   {
      clear();
   }
   return status;
}

int US_Solution::loadFromDisk( QString& guid )
{
   QString filename;
   bool found = diskFilename( guid, filename );

   if ( ! found )
   {
      qDebug() << "Error: solution file not found - guid "
               << guid;
      return IUS_DB2::NO_SOLUTION;
   }
   
   QFile file( filename );
   if ( !file.open( QIODevice::ReadOnly | QIODevice::Text) )
   {
      qDebug() << "Error: can't open file for reading"
               << filename;
      return IUS_DB2::NO_SOLUTION;
   }

   QXmlStreamReader xml( &file );

   clear();

   while ( ! xml.atEnd() )
   {
      xml.readNext();

      if ( xml.isStartElement() )
      {
         if ( xml.name() == "solution" )
         {
            QXmlStreamAttributes a = xml.attributes();
            solutionID   = a.value( "id" ).toString().toInt();
            solutionGUID = a.value( "guid" ).toString();
            commonVbar20 = a.value( "commonVbar20" ).toString().toDouble();
            storageTemp  = a.value( "storageTemp" ).toString().toDouble();

            readSolutionInfo( xml );
         }
      }
   }

   file.close();

   if ( xml.hasError() ) 
   {
      qDebug() << "Error: xml error: \n"
               << xml.errorString();
      return IUS_DB2::DBERROR;
   }

   // Load actual buffer and analyte files if we can find them
   US_Buffer newBuffer;
   int status = readBufferDiskGUID( newBuffer, buffer.GUID );

   if ( status != IUS_DB2::OK )      // Probably IUS_DB2::NO_BUFFER
      return status;

   // Then we found the actual buffer.xml file
   buffer = newBuffer;

   for (auto & i : analyteInfo)
   {
      AnalyteInfo newInfo;
      status = newInfo.analyte.load( false, i.analyte.analyteGUID );

      if ( status != IUS_DB2::OK )  // Probably IUS_DB2::NO_ANALYTE
         return status;       

      // Found the analyte.xml file
      newInfo.amount = i.amount;
      i = newInfo;
   }

   saveStatus = HD_ONLY;

   return IUS_DB2::OK;
}

void US_Solution::readSolutionInfo( QXmlStreamReader& xml )
{
   buffer.GUID = "";

   while ( ! xml.atEnd() )
   {
      xml.readNext();

      if ( xml.isEndElement()  &&  xml.name() == "solution" ) return;

      if ( xml.isStartElement() )
      {
         if ( xml.name() == "description" )
         {
            xml.readNext();
            solutionDesc = xml.text().toString();
         }

         else if ( xml.name() == "notes" )
         {
            xml.readNext();
            notes = xml.text().toString();
         }

         else if ( xml.name() == "buffer" )
         {
            QXmlStreamAttributes a = xml.attributes();
            buffer.bufferID    = a.value( "id" )  .toString();
            buffer.GUID        = a.value( "guid" ).toString();
            buffer.description = a.value( "desc" ).toString();
         }
   
         else if ( xml.name() == "analyte" )
         {
            AnalyteInfo ai;

            QXmlStreamAttributes a     = xml.attributes();
            ai.analyte.analyteID       = a.value( "id" ).toString();
            ai.analyte.analyteGUID     = a.value( "guid" ).toString();
            ai.analyte.description     = a.value( "desc" ).toString();
            ai.amount                  = a.value( "amount" ).toString().toDouble();
            ai.analyte.mw              = a.value( "mw" ).toString().toDouble();
            ai.analyte.vbar20          = a.value( "vbar20" ).toString().toDouble();
            QString typetext           = a.value( "type" ).toString();
            ai.analyte.type            = (US_Analyte::analyte_t)
                                         analyte_type( typetext );

            analyteInfo << ai;
      
         }
      }
   }
}

// Function to load a solution from the db
int US_Solution::readFromDB  ( int solutionID, IUS_DB2* db )
{
   // Load into a fresh solution and publish it only when every query succeeds. A failed
   // read leaves the solution cleared, never partly loaded: callers that ignore the status
   // must not keep using the previously loaded solution.
   US_Solution loaded;
   loaded.clear();

   const auto load = [&]() -> int
   {
      // Get solution info
      QStringList q( "get_solution" );
      q << QString::number( solutionID );
      db->query( q );

      int status = db->lastErrno();
      if ( status == IUS_DB2::NOROWS )
      {
         return IUS_DB2::NO_SOLUTION;
      }
      if ( status != IUS_DB2::OK )
      {
         return status;
      }
      if ( !db->next() )
      {
         return IUS_DB2::NO_SOLUTION;
      }

      loaded.solutionID   = solutionID;
      loaded.solutionGUID = db->value( 0 ).toString();
      loaded.solutionDesc = db->value( 1 ).toString();
      loaded.commonVbar20 = db->value( 2 ).toDouble();
      loaded.storageTemp  = db->value( 3 ).toDouble();
      loaded.notes        = db->value( 4 ).toString();

      q.clear();
      q << "get_solutionBuffer" << QString::number( solutionID );
      db->query( q );

      status = db->lastErrno();
      if ( status == IUS_DB2::NOROWS )
      {
         return IUS_DB2::NO_BUFFER;
      }
      if ( status != IUS_DB2::OK )
      {
         return status;
      }
      if ( !db->next() )
      {
         return IUS_DB2::NO_BUFFER;
      }

      loaded.buffer.bufferID    = db->value( 0 ).toString();
      loaded.buffer.GUID        = db->value( 1 ).toString();
      loaded.buffer.description = db->value( 2 ).toString();

      if ( !loaded.buffer.readFromDB( db, loaded.buffer.bufferID ) )
      {
         return IUS_DB2::NO_BUFFER;
      }

      // We need to get a list of analyteGUID's and amounts first
      q.clear();
      q << "get_solutionAnalyte" << QString::number( solutionID );
      db->query( q );

      // get_solutionAnalyte reports a solution with no analytes as NO_ANALYTE.
      status = db->lastErrno();
      if ( status != IUS_DB2::OK && status != IUS_DB2::NOROWS && status != IUS_DB2::NO_ANALYTE )
      {
         return status;
      }

      QList<QString> GUIDs;
      QList<double>  amounts;
      while ( db->next() )
      {
         GUIDs << db->value( 1 ).toString();
         amounts << db->value( 3 ).toDouble();
      }

      // Now get the rest of the analyte info
      for ( int i = 0; i < GUIDs.size(); i++ )
      {
         AnalyteInfo newInfo;

         int         astatus = newInfo.analyte.load( true, GUIDs[i], db );
         if ( astatus != IUS_DB2::OK )
         {
            return IUS_DB2::NO_ANALYTE;
         }

         newInfo.amount = amounts[i];
         loaded.analyteInfo << newInfo;
      }

      // A solution without a stored profile has no extinction values (clear() emptied them).
      QString compType( "Sample" );
      QString valType( "molarExtinction" );
      US_ExtProfile::fetch_eprofile( db, solutionID, compType, valType, loaded.extinction );

      loaded.saveStatus = DB_ONLY;
      return IUS_DB2::OK;
   };

   const int status = load();
   if ( status == IUS_DB2::OK )
   {
      *this = loaded;
   }
   else
   {
      clear();
   }

   return status;
}

QString US_Solution::readErrorText( int status, const QString& dbError )
{
   switch ( status )
   {
      case IUS_DB2::NO_SOLUTION:
         return QObject::tr( "the solution was not found" );
      case IUS_DB2::NO_BUFFER:
         return QObject::tr( "its buffer could not be read" );
      case IUS_DB2::NO_ANALYTE:
         return QObject::tr( "one of its analytes could not be read" );
      default:
         return dbError.isEmpty() ? QObject::tr( "database error %1" ).arg( status ) : dbError;
   }
}

// Function to save solution information to disk
bool US_Solution::saveToDisk( void )
{
   // Check that we have a solution with valid values
   if ( solutionDesc.isEmpty()     ||
        buffer.GUID.isEmpty()      ||
        buffer.bufferID.isEmpty()  ||
        buffer.bufferID.toInt() < 0 )
   {
      qDebug() << "Error: Solution cannot be written to disk,"
               << " due to invalid values:";
      qDebug() << "  commonVbar20" << commonVbar20;
      qDebug() << "  solutionDesc" << solutionDesc;
      qDebug() << "  bufferGUID" << buffer.GUID;
      qDebug() << "  bufferID" << buffer.bufferID;
      return false;
   }

   if ( ! US_Util::UUID_REGEX.match( solutionGUID ).hasMatch() )
      solutionGUID = US_Util::new_guid();

   // Get a path and file name for solution
   QString path;
   if ( !diskPath( path ) )
   {
      return false;
   }

   bool    newFile;
   QString filename = US_DataFiles::get_filename( path, solutionGUID,
                         "S", "solution", "guid", newFile );

   QFile file( filename );
   if ( !file.open( QIODevice::WriteOnly | QIODevice::Text) )
   {
      qDebug() << "Error: can't open file for writing"
               << filename;
      return false;
   }

   // Generate xml
   QXmlStreamWriter xml;
   xml.setDevice( &file );
   xml.setAutoFormatting( true );

   xml.writeStartDocument();
   xml.writeDTD("<!DOCTYPE US_Solution>");
   xml.writeStartElement("SolutionData");
   xml.writeAttribute("version", "1.0");

   // elements
   xml.writeStartElement( "solution" );
   xml.writeAttribute   ( "id", QString::number( solutionID ) );
   xml.writeAttribute   ( "guid", solutionGUID );
   xml.writeAttribute   ( "commonVbar20", QString::number( commonVbar20 ) );
   xml.writeAttribute   ( "storageTemp", QString::number( storageTemp ) );
   xml.writeTextElement ( "description", solutionDesc );
   xml.writeTextElement ( "notes", notes );

      xml.writeStartElement( "buffer" );
      xml.writeAttribute   ( "id",   buffer.bufferID    );
      xml.writeAttribute   ( "guid", buffer.GUID        );
      xml.writeAttribute   ( "desc", buffer.description );
      xml.writeEndElement  ();
   
      // Loop through all the analytes
      for (const auto& ai : analyteInfo)
      {
         xml.writeStartElement( "analyte" );
         xml.writeAttribute   ( "id",   ai.analyte.analyteID   );
         xml.writeAttribute   ( "guid", ai.analyte.analyteGUID );
         xml.writeAttribute   ( "desc", ai.analyte.description );
         xml.writeAttribute   ( "amount", QString::number( ai.amount  ) );
         xml.writeAttribute   ( "mw", QString::number( ai.analyte.mw  ) );
         xml.writeAttribute   ( "vbar20", QString::number( ai.analyte.vbar20  ) );
         xml.writeAttribute   ( "type", analyte_typetext( (int)ai.analyte.type ) );
         xml.writeEndElement  ();
      }

   xml.writeEndElement  ();        // solution
   xml.writeEndDocument ();

   const bool written = !xml.hasError() && file.flush() && file.error() == QFileDevice::NoError;
   file.close();
   if ( !written )
   {
      qDebug() << "Error: can't write solution file" << filename << file.errorString();
      return false;
   }

   // Save the buffer and analytes to disk
   const bool bufferSaved   = saveBufferDisk();
   const bool analytesSaved = saveAnalytesDisk();
   if ( !bufferSaved || !analytesSaved )
   {
      return false;
   }

   saveStatus = ( saveStatus == DB_ONLY ) ? BOTH : HD_ONLY;
   return true;
}

// Stores the buffer and analytes the database does not hold yet
int US_Solution::saveConstituents( IUS_DB2* db, bool inImport )
{
   QStringList q;
   int status;

   if ( ! buffer.GUID.isEmpty() )
   {
      // Let's see if the buffer is in the db already
      q  <<  "get_bufferID";
      q  << buffer.GUID;
      db->query( q );

      status = db->lastErrno();
qDebug() << "SolSvDB: bufID stat" << status;

      if ( status == IUS_DB2::NOROWS )
      {
         // -6: the buffer is committed and only its local disk copy failed,
         // so the solution can still link to it.
         if ( inImport )
         {
            if ( !US_BufferSave::saveForDesktop( db, buffer, nullptr, nullptr, QString(), true ).stored )
            {
               return IUS_DB2::NO_BUFFER;
            }
         }
         else
         {
            const int bufferResult = buffer.saveToDB( db, QString::number( 1 ) ); // 1 = private
            if ( bufferResult < 0 && bufferResult != -6 )
            {
               return IUS_DB2::NO_BUFFER;
            }
         }
      }

      else if ( status != IUS_DB2::OK )
         return status;
   }

   // Now let's see if the analytes are in the db already
   foreach( AnalyteInfo newInfo, analyteInfo )
   {
      q.clear();
      q  << "get_analyteID"
         << newInfo.analyte.analyteGUID;
      db->query( q );

      status = db->lastErrno();
qDebug() << "SolSvDB: anaID stat" << status;
      if ( status == IUS_DB2::NOROWS )
      {
         const bool written = inImport
                                 ? US_AnalyteSave::saveForDesktop( db, newInfo.analyte, nullptr, nullptr, QString(), true ).stored
                                 : newInfo.analyte.write( true, "", db ) == IUS_DB2::OK;
         if ( !written )
         {
            return IUS_DB2::NO_ANALYTE;
         }
      }

      else if ( status != IUS_DB2::OK )
         return status;
   }

   return IUS_DB2::OK;
}

// Stores a new or changed spectrum of the stored solution
int US_Solution::saveSpectrum( IUS_DB2* db )
{
   QString compType( "Sample" );
   QString valType( "molarExtinction" );
   qDebug() << "SampleID for extProfile: " << solutionID;

   //if ( !extinction.isEmpty() )
   if ( !extinction.isEmpty() && new_or_changed_spectrum )
   {
      // Create the profile, or replace a stored one (whose old values are discarded).
      QMap<double, double> stored;
      int profileID = replace_spectrum ? US_ExtProfile::fetch_eprofile( db, solutionID, compType, valType, stored ) : -1;

      // A failed create returns -1; update reports success directly.
      if ( profileID == -1 ? US_ExtProfile::create_eprofile( db, solutionID, compType, valType, extinction ) < 1
                           : !US_ExtProfile::update_eprofile( db, profileID, solutionID, compType, valType, extinction ) )
      { // The spectrum is still new or changed; a later save retries it
         qDebug() << "extinction profile write failed for solution" << solutionID;
         return IUS_DB2::DBERROR;
      }

      replace_spectrum        = false;
      new_or_changed_spectrum = false;
   }

   return IUS_DB2::OK;
}

// Function to save solution information to db
int US_Solution::saveToDB( int expID, int channelID, IUS_DB2* db )
{
   QStringList q;
   int         status;

   // Save to disk too
   saveToDisk();
   qDebug() << "SolSvDB: ToDisk complete" << "expID,chnID" << expID << channelID;

   const int constituents = saveConstituents( db );
   if ( constituents != IUS_DB2::OK )
   {
      return constituents;
   }

   // Make sure we have a solutionGUID
   if ( ! US_Util::UUID_REGEX.match( solutionGUID ).hasMatch() )
      solutionGUID = US_Util::new_guid();

   // Check for solutionGUID in database
   solutionID = 0;
   q.clear();
   q  << "get_solutionID_from_GUID"
      << solutionGUID;
   db->query( q );

   status = db->lastErrno();
   qDebug() << "SolSvDB: soGID stat" << status;
   // A lookup that succeeds without a row finds no stored solution.
   if ( status == IUS_DB2::OK && !db->next() )
   {
      status = IUS_DB2::NOROWS;
   }

   if ( status == IUS_DB2::OK )
   {
      // Edit existing solution entry
      solutionID = db->value( 0 ).toInt();
      q.clear();
      q  << "update_solution"
         << QString::number( solutionID )
         << solutionGUID
         << solutionDesc
         << QString::number( commonVbar20 )
         << QString::number( storageTemp )
         << notes;

      status = db->statusQuery( q );
      qDebug() << "SolSvDB: updSO solID" << solutionID << "status" << status;
      if ( status != IUS_DB2::OK )
      {
         return status;
      }
   }

   else if ( status == IUS_DB2::NOROWS  &&
             !solutionDesc.isEmpty()  &&
             !solutionDesc.startsWith( "New Sol" ) )
   {
      // Create new solution entry
      q.clear();
      q  << "new_solution"
         << solutionGUID
         << solutionDesc
         << QString::number( commonVbar20 )
         << QString::number( storageTemp )
         << notes
         << QString::number( expID )
         << QString::number( channelID )
         << QString::number( US_Settings::us_inv_ID() );

      status = db->statusQuery( q );
      if ( status != IUS_DB2::OK )
      {
         return status;
      }
      solutionID = db->lastInsertID();
      qDebug() << "SolSvDB: newSO newID" << solutionID << "expID" << expID << "chnID" << channelID;
      qDebug() << "SolSvDB: newSO q" << q;
   }

   else   // unspecified error
   {
      qDebug() << "MySQL error: " << db->lastError();
      return status;
   }

   if ( solutionID == 0 )        // double check
      return IUS_DB2::NO_SOLUTION;

   if ( ! buffer.GUID.isEmpty() )
   {
      // new_solutionBuffer will Remove existing buffer associations,
      //   and associate the solution with this buffer
      q.clear();
      q  << "new_solutionBuffer"
         << QString::number( solutionID )
         << QString( "0" )        // skip bufferID and use GUID instead
         << buffer.GUID;

      status = db->statusQuery( q );
qDebug() << "SolSvDB: soBuf stat" << status << db->lastError() << "bGID" << buffer.GUID
 << "solID" << solutionID;
qDebug() << "SolSvDB: soBuf q=" << q;
      if ( status != IUS_DB2::OK )
      {
         qDebug() << "MySQL error associating buffer with solution in database:"
                  << db->lastError() << status;
         return status;
      }
   }

   // Remove analyte associations; we'll create new ones
   q.clear();
   q  << "delete_solutionAnalytes"
      << QString::number( solutionID );

   // NOROWS: the solution had no analytes to remove.
   status = db->statusQuery( q );
   if ( status != IUS_DB2::OK && status != IUS_DB2::NOROWS )
   {
      qDebug() << "MySQL error removing solution analytes:" << status;
      return status;
   }

   // Now add zero or more analyte associations
   for (const auto& newInfo : analyteInfo)
   {
      q.clear();
      q  << "new_solutionAnalyte"
         << QString::number( solutionID )
         << QString( "0" )          // skip analyteID and use GUID instead
         << newInfo.analyte.analyteGUID
         << QString::number( newInfo.amount );
   
      status = db->statusQuery( q );
qDebug() << "SolSvDB: soAna stat" << status << db->lastError();
      if ( status != IUS_DB2::OK )
      {
         qDebug() << "MySQL error associating analyte "
                  << newInfo.analyte.analyteGUID
                  << " with solution "
                  << solutionGUID
                  << " in database: " 
                  << db->lastError();
         return status;
      }
   }

   const int spectrum = saveSpectrum( db );
   if ( spectrum != IUS_DB2::OK )
   {
      return spectrum;
   }

   saveStatus = BOTH;
qDebug() << "SolSvDB: END: svstat" << saveStatus;

   return IUS_DB2::OK;
}

int US_Solution::readBufferDiskGUID( US_Buffer& buffer, QString& GUID )
{
   // Find the buffer directory on disk
   QDir dir;
   QString path = US_Settings::dataDir() + "/buffers";

   if ( ! dir.exists( path ) )
      return IUS_DB2::NO_BUFFER;            // So we have some idea of what happened

   // Try to find the buffer file
   bool    newFile;
   QString filename = US_Buffer::get_filename( path, GUID, newFile );

   if ( newFile ) 
      return IUS_DB2::NO_BUFFER;

   // Then we can add it
   bool diskStatus = buffer.readFromDisk( filename );   // load it from disk

   return ( diskStatus ) ? IUS_DB2::OK : IUS_DB2::NO_BUFFER;
}

bool US_Solution::saveBufferDisk( void ) const
{
   if ( buffer.GUID.isEmpty() )
   {
      return true;
   }

   // Find the buffer directory on disk
   QDir dir;
   QString path = US_Settings::dataDir() + "/buffers";

   if ( ! dir.exists( path ) )
   {
      if ( ! dir.mkpath( path ) )
      {
         qDebug() << "Error: Could not create default directory for buffers\n" 
                  << path;
         return false;
      }
   }

   // Find the buffer file, or create a new one
   bool    newFile;
   QString filename = US_Buffer::get_filename( path, buffer.GUID, newFile );

   if ( newFile )
   {
      bool diskStatus = buffer.writeToDisk( filename );
      
      if ( diskStatus == false )
      {
         qDebug() << "Buffer write to disk error";
         return false;
      }
   }
   return true;
}

bool US_Solution::saveAnalytesDisk( void )
{
   // Find the analyte directory on disk
   QDir dir;
   QString path = US_Settings::dataDir() + "/analytes";

   if ( ! dir.exists( path ) )
   {
      if ( ! dir.mkpath( path ) )
      {
         qDebug() << "Error: Could not create default directory for analytes\n" 
                  << path;
         return false;
      }
   }


   bool saved = true;
   foreach ( AnalyteInfo ai, analyteInfo )
   {
      // Find the analyte file, or create a new one
      QString filename = US_Analyte::get_filename( path, ai.analyte.analyteGUID );
      int status = ai.analyte.write( false, filename );
      
      if ( status != IUS_DB2::OK )
      {
         qDebug() << "Analyte " << ai.analyte.analyteGUID
                  << " write to disk error " << status;
         saved = false;
      }
   }
   return saved;
}

// Function to delete a solution from disk
int US_Solution::deleteFromDisk( void )
{
   int status = IUS_DB2::OK;
   QString filename;
   bool found = diskFilename( solutionGUID, filename );

   if ( ! found )
   {
      // No file to delete
      return IUS_DB2::NO_SOLUTION;
   }
   
   if ( solutionInUse( solutionGUID ) )
      return IUS_DB2::SOLUT_IN_USE;

   // Delete it
   QFile file( filename );
   if ( file.exists() )
      file.remove();

   saveStatus = ( saveStatus == BOTH ) ? DB_ONLY : NOT_SAVED;
   return status;
}

namespace
{
// The database ID of a stored solution: 0 when it is not in the database. Returns a database error code.
int storedSolutionID( IUS_DB2* db, const QString& guid, int& solutionID )
{
   if ( solutionID != 0 )
   {
      return IUS_DB2::OK;
   }

   // Then probably user selected from disk but is trying to delete from db,
   // so let's try to get the db solutionID from the GUID
   QStringList q;
   q << "get_solutionID_from_GUID" << guid;
   db->query( q );

   // NOROWS: the solution is not in the DB, so there is nothing to delete.
   const int lookup = db->lastErrno();
   if ( lookup != IUS_DB2::OK && lookup != IUS_DB2::NOROWS )
   {
      return lookup;
   }

   if ( lookup == IUS_DB2::OK && db->next() )
   {
      solutionID = db->value( 0 ).toInt();
   }
   return IUS_DB2::OK;
}
} // namespace

// Function to delete a solution from db
int US_Solution::deleteFromDB( IUS_DB2* db )
{
   int status = storedSolutionID( db, solutionGUID, solutionID );
   if ( status != IUS_DB2::OK )
   {
      return status;
   }

   if ( solutionID > 0 ) // otherwise it's not there to delete
   {
      QStringList q;
      q << "delete_solution"
        << QString::number( solutionID );

      status = db->statusQuery( q );

      if ( status != IUS_DB2::OK )
      { // In use or failed: still saved as before
         qDebug() << "delete_solution status:" << status;
         return status;
      }
   }

   saveStatus = ( saveStatus == BOTH ) ? HD_ONLY : NOT_SAVED;
   return status;
}

// The same delete with the atomic procedure where the server has it
int US_Solution::deleteFromDB( IUS_DB2* db, US_RecordDelete::Report* report, const US_RecordDelete::Base* base )
{
   int status = storedSolutionID( db, solutionGUID, solutionID );
   if ( status != IUS_DB2::OK )
   {
      return status;
   }

   US_RecordDelete::Report result;
   result.deleted    = true;
   result.outcome    = US_RecordDelete::Report::Removed;
   result.legacyCode = IUS_DB2::OK;
   if ( solutionID > 0 ) // otherwise it's not there to delete
   {
      result = US_RecordDelete::deleteForDesktop( db, US_RecordDelete::Solution, solutionID, base );
      status = result.legacyCode;
   }
   if ( report != nullptr )
   {
      *report = result;
   }
   if ( !result.deleted )
   { // Refused or failed: still saved as before
      qDebug() << "delete solution status:" << status;
      return status == IUS_DB2::OK ? static_cast<int>( IUS_DB2::DBERROR ) : status;
   }

   saveStatus = ( saveStatus == BOTH ) ? HD_ONLY : NOT_SAVED;
   return IUS_DB2::OK;
}

// Function to find the file name of a solution on disk, if it exists
bool US_Solution::diskFilename( const QString& guid, QString& filename )
{
   // Get a path and file name for solution
   QString path;
   if ( ! diskPath( path ) )
   {
      qDebug() << "Error: could not create the solutions directory";
      return false;
   }

   bool newFile = true;
   filename =
      US_DataFiles::get_filename( path, guid, "S", "solution", "guid",
                                  newFile );
//qDebug() << "SOL: dkFn: path" << path << "guid" << guid << "newFile" << newFile;

   return ( ! newFile );
}

// Get the path to the solutions.  Create it if necessary.
bool US_Solution::diskPath( QString& path )
{
   QDir dir;
   path = US_Settings::dataDir() + "/solutions";

   if ( ! dir.exists( path ) )
   {
      if ( ! dir.mkpath( path ) )
      {
         qDebug() << "Error: Could not create default directory for solutions\n" 
                  << path;
         return false;
      }
   }

   return true;
}

// Function to check if filename already exists, and perhaps generate a new one
QString US_Solution::get_filename(
      const QString& path, bool& newFile ) const
{
   QString filename = US_DataFiles::get_filename( path, solutionGUID,
                         "S", "solution", "guid", newFile );
   return filename;
}

US_Solution::AnalyteInfo::AnalyteInfo()
{
   amount     = 1;
}

bool US_Solution::AnalyteInfo::operator==( const AnalyteInfo& rhs ) const
{
   if (! ( analyte == rhs.analyte ) ) return false;
   if ( amount  != rhs.amount       ) return false;

   return true;
}

US_Solution& US_Solution::operator=( const US_Solution& rhs )
{
   if ( this != &rhs )            // guard against self assignment
   {
      clear();

      solutionID    = rhs.solutionID;
      solutionGUID  = rhs.solutionGUID;
      solutionDesc  = rhs.solutionDesc;
      buffer        = rhs.buffer;
      commonVbar20  = rhs.commonVbar20;
      storageTemp   = rhs.storageTemp;
      notes         = rhs.notes;
      saveStatus    = rhs.saveStatus;
      extinction              = rhs.extinction;
      replace_spectrum        = rhs.replace_spectrum;
      new_or_changed_spectrum = rhs.new_or_changed_spectrum;

      for (const auto & i : rhs.analyteInfo)
         analyteInfo      << i;
   }

   return *this;
}

void US_Solution::clear( void )
{
   replace_spectrum = false;
   new_or_changed_spectrum = false;

   solutionID   = 0;
   solutionGUID = QString( "" );
   solutionDesc = QString( "" );
   buffer.bufferID    = QString( "-1" );
   buffer.GUID        = QString( ""  );
   buffer.description = QString( "" );
   buffer.density     = 0.0;
   buffer.viscosity   = 0.0;
   commonVbar20 = 0.0;
   storageTemp  = 20.0;
   notes        = QString( "" );
   saveStatus   = NOT_SAVED;
   analyteInfo.clear();

   extinction.clear();
}

void US_Solution::show( void )
{
   qDebug() << "solutionID   = " << solutionID   << '\n'
            << "solutionGUID = " << solutionGUID << '\n'
            << "solutionDesc = " << solutionDesc << '\n'
            << "bufferID     = " << buffer.bufferID << '\n'
            << "buffer GUID  = " << buffer.GUID     << '\n'
            << "buffer Desc  = " << buffer.description << '\n'
            << "buffer density = " << buffer.density << '\n'
            << "buffer viscosity = " << buffer.viscosity << '\n'
            << "commonVbar20 = " << commonVbar20 << '\n'
            << "storageTemp  = " << storageTemp  << '\n'
            << "notes        = " << notes        << '\n'
            << "saveStatus   = " << saveStatus   << '\n';

   qDebug() << "Analytes...";
   qDebug() << "Analytes size = " << QString::number( analyteInfo.size() );
   for (const auto& ai : analyteInfo)
   {
      QString typetext = analyte_typetext( (int)ai.analyte.type );

      qDebug() << "analyteID   = " << ai.analyte.analyteID   << '\n'
               << "analyteGUID = " << ai.analyte.analyteGUID << '\n'
               << "description = " << ai.analyte.description << '\n'
               << "vbar20      = " << ai.analyte.vbar20      << '\n'
               << "type        = " << typetext               << '\n'
               << "mw          = " << ai.analyte.mw          << '\n'
               << "amount      = " << ai.amount              << '\n';
   }
}

int US_Solution::analyte_type( const QString& antype )
{
   US_Analyte::analyte_t type = US_Analyte::PROTEIN;

   if ( antype == "Protein" )
      type = US_Analyte::PROTEIN;
   else if ( antype == "DNA" )
      type = US_Analyte::DNA;
   else if ( antype == "RNA" )
      type = US_Analyte::RNA;
   else if ( antype == "Other" )
      type = US_Analyte::CARBOHYDRATE;
   
   return (int)type;
}

QString US_Solution::analyte_typetext( int type )
{
   QString antype = "Protein";

   if ( type == (int)US_Analyte::PROTEIN )
      antype = "Protein";
   else if ( type == (int)US_Analyte::DNA )
      antype = "DNA";
   else if ( type == (int)US_Analyte::RNA )
      antype = "RNA";
   else if ( type == (int)US_Analyte::CARBOHYDRATE )
      antype = "Other";

   return antype;
}

// Function to determine if a solution is used by any experiment
bool US_Solution::solutionInUse( QString& solutionGUID )
{
   bool in_use = false;

   QString     resdir  = US_Settings::resultDir();
   QStringList expdirs = QDir( resdir )
      .entryList( QDir::AllDirs | QDir::NoDotAndDotDot, QDir::Name );
   resdir = resdir + "/";

   for (const auto & expdir : expdirs)
   {
      QString     subdir  = resdir + expdir;
      QStringList expfilt;
      expfilt << expdir + ".*.xml";
      QStringList expfiles = QDir( subdir )
         .entryList( QDir::Files, QDir::Name );
      subdir = subdir + "/";

      for (const auto & expfile : expfiles)
      {
         QString fname      = subdir + expfile;
         QFile xfile( fname  );
         if ( !  xfile.open( QIODevice::ReadOnly ) )
            continue;

         QXmlStreamReader xml( &xfile );

         while ( ! xml.atEnd() )
         {
            xml.readNext();

            if ( xml.isStartElement()  &&  xml.name() == "solution" )
            {
               QXmlStreamAttributes atts = xml.attributes();
               QString guid = atts.value( "guid" ).toString();

               if ( guid == solutionGUID )
               {
                  in_use = true;
                  break;
               }
            }
         }

         xfile.close();

         if ( in_use ) break;
      }

      if ( in_use ) break;
   }

   return in_use;
}

// Function to count solution occurrences in protocols
int US_Solution::countInProtocols( IUS_DB2* dbP )
{
   int kntSols      = 0;

   if ( dbP != NULL )
   {  // Get and search XML from each DB protocol record
      QStringList qry;
      qry << "get_protocol_desc" << QString::number( US_Settings::us_inv_ID() );
      dbP->query( qry );

      const int status = dbP->lastErrno();
      if ( status == IUS_DB2::NOROWS )
      {
         return 0; // No protocols
      }
      if ( status != IUS_DB2::OK )
      {
         return -1; // Unable to read: the caller must not treat this as "not in use"
      }

      while ( dbP->next() )
      {
         QString xmlStr   = dbP->value( 3 ).toString();
         if ( solutionInProtocol( xmlStr, false ) )
            kntSols++;
qDebug() << "kntInPro:  DB: kntSols" << kntSols << dbP->value(2).toString();
      }
   }

   else
   {  // Get and search XML from each local protocol file
      QString datdir      = US_Settings::dataDir() + "/projects/";
      datdir.replace( "\\", "/" );        // Possible Windows fix
      QStringList rfilt( "R*.xml" );      // "~/ultrascan/data/projects/R*.xml"
      QStringList pfiles  = QDir( datdir ).entryList(
                                              rfilt, QDir::Files, QDir::Name );
      int nfiles          = pfiles.count();

      for ( int ii = 0; ii < nfiles; ii++ )
      {  // Examine each "R000*.xml" file in the directory
         QString pfpath      = datdir + pfiles[ ii ];
         QFile filei( pfpath );
         if ( ! filei.open( QIODevice::ReadOnly | QIODevice::Text) )
         {
            continue;
         }

         QTextStream tsi( &filei );
         QString xmlStr  = tsi.readAll();
         filei.close();
         if ( solutionInProtocol( xmlStr, true ) )
            kntSols++;
qDebug() << "kntInPro:  Disk: kntSols" << kntSols << pfiles[ii];
      }
   }

   return kntSols;
}

// Function to determine if a solution is found in a protocol definition (XML)
bool US_Solution::solutionInProtocol( const QString protoXml, const bool useName )
{
   bool solFound    = false;
   QString solMatch = useName ? solutionDesc :
                      QString::number( solutionID );
   QXmlStreamReader xmli( protoXml );

   while( ! xmli.atEnd() )
   {
      xmli.readNext();

      if ( xmli.isStartElement()  &&  xmli.name() == "solution" )
      {
         QXmlStreamAttributes atts = xmli.attributes();
         QString name = atts.value( "name" ).toString();
         QString soid = atts.value( "id"   ).toString();
         QString test = useName ? name : soid;

         if ( test == solMatch )
         {  // Solution match found:  flag and break
            solFound     = true;
qDebug() << "solInPro: MATCH" << name << soid << test;
            break;
         }
      }
   }

   return solFound;
}


// Amounts are decimal text, formatted only here
QString US_Solution::formatAmount( double amount )
{
   if ( !std::isfinite( amount ) || amount < 0 )
   {
      return QString();
   }
   if ( amount == 0 )
   {
      return "0";
   }

   QString text = QString::number( amount, 'f', QLocale::FloatingPointShortest );
   if ( text.size() > 40 )
   {
      text = QString::number( amount, 'e', QLocale::FloatingPointShortest );
   }
   return text;
}

namespace
{
// Non-ASCII as \u escapes, so the connection charset cannot change the text
QString asciiJson( const QByteArray& json )
{
   const QString text = QString::fromUtf8( json );
   QString       out;
   for ( const QChar c : text )
   {
      if ( c.unicode() < 0x80 )
      {
         out += c;
      }
      else
      {
         out += QString( "\\u%1" ).arg( static_cast<uint>( c.unicode() ), 4, 16, QLatin1Char( '0' ) );
      }
   }
   return out;
}

// A FLOAT column stores single precision, so compare at that precision
bool sameFloat( double a, double b )
{
   return static_cast<float>( a ) == static_cast<float>( b );
}
}

QString US_Solution::buildSavePayload( int ownerID, const US_Solution* stored, bool& changed, QString& error ) const
{
   changed = true;
   error.clear();

   if ( !US_Util::UUID_REGEX.match( solutionGUID ).hasMatch() )
   {
      error = "the solution has no GUID";
      return QString();
   }

   const bool  create = ( stored == nullptr );

   QJsonObject fields;
   if ( create || solutionDesc != stored->solutionDesc )
   {
      fields.insert( "description", solutionDesc );
   }
   if ( create || commonVbar20 != stored->commonVbar20 )
   {
      fields.insert( "common_vbar20", commonVbar20 );
   }
   if ( create || !sameFloat( storageTemp, stored->storageTemp ) )
   {
      fields.insert( "storage_temp", storageTemp );
   }
   if ( create || notes != stored->notes )
   {
      fields.insert( "notes", notes );
   }

   QJsonObject constituents;
   if ( !buffer.GUID.isEmpty() && ( create || buffer.GUID.compare( stored->buffer.GUID, Qt::CaseInsensitive ) != 0 ) )
   {
      constituents.insert( "buffer_guid", buffer.GUID );
   }

   QJsonArray upsert;
   for ( const AnalyteInfo& info : analyteInfo )
   {
      bool untouched = false;
      if ( !create )
      {
         for ( const AnalyteInfo& old : stored->analyteInfo )
         {
            if ( old.analyte.analyteGUID.compare( info.analyte.analyteGUID, Qt::CaseInsensitive ) == 0 )
            {
               untouched = sameFloat( old.amount, info.amount );
               break;
            }
         }
      }
      if ( untouched )
      {
         continue;
      }

      const QString amount = formatAmount( info.amount );
      if ( amount.isEmpty() )
      {
         error = "an analyte amount is negative or not a number";
         return QString();
      }
      QJsonObject entry;
      entry.insert( "analyte_guid", info.analyte.analyteGUID );
      entry.insert( "amount", amount );
      upsert.append( entry );
   }
   if ( create || !upsert.isEmpty() )
   {
      constituents.insert( "upsert", upsert );
   }

   QJsonArray remove;
   if ( !create )
   {
      for ( const AnalyteInfo& old : stored->analyteInfo )
      {
         bool kept = false;
         for ( const AnalyteInfo& info : analyteInfo )
         {
            kept = kept || old.analyte.analyteGUID.compare( info.analyte.analyteGUID, Qt::CaseInsensitive ) == 0;
         }
         if ( !kept )
         {
            remove.append( old.analyte.analyteGUID );
         }
      }
      if ( !remove.isEmpty() )
      {
         constituents.insert( "remove", remove );
      }
   }

   if ( !create && fields.isEmpty() && constituents.isEmpty() )
   {
      changed = false;
      return QString();
   }

   QJsonObject payload;
   payload.insert( "intent", create ? "create" : "edit" );
   payload.insert( "solution_guid", solutionGUID );
   payload.insert( "owner_id", ownerID );
   payload.insert( "fields", fields );
   payload.insert( "constituents", constituents );

   return asciiJson( QJsonDocument( payload ).toJson( QJsonDocument::Compact ) );
}

US_Solution::SaveResult US_Solution::saveAtomic( IUS_DB2*           db,
                                                 int                ownerID,
                                                 const US_Solution* stored,
                                                 qulonglong         expectedRevision,
                                                 const QString&     requestKey,
                                                 bool               inImport )
{
   SaveResult result;

   if ( stored == nullptr && !US_Util::UUID_REGEX.match( solutionGUID ).hasMatch() )
   {
      solutionGUID = US_Util::new_guid();
   }

   bool          changed = true;
   QString       error;
   const QString payload = buildSavePayload( ownerID, stored, changed, error );
   if ( !error.isEmpty() )
   {
      result.outcome = "INVALID_PAYLOAD";
      result.detail  = error;
      return result;
   }
   if ( !changed )
   {
      result.outcome = "UNCHANGED";
      result.detail  = "the edit changes nothing";
      return result;
   }

   QStringList q;
   q << ( inImport ? "save_solution_in_import" : "save_solution" ) << "1"
     << ( requestKey.isEmpty() ? US_Util::new_guid() : requestKey )
     << ( stored == nullptr ? IUS_DB2::nullArgument() : QString::number( expectedRevision ) ) << payload;

   db->resultQuery( q );

   if ( db->lastErrno() != IUS_DB2::OK )
   {
      result.outcome = "DB_ERROR";
      result.detail  = db->lastError();
      return result;
   }
   if ( !db->next() )
   {
      result.outcome = "NO_RESULT";
      result.detail  = "the save returned no outcome";
      return result;
   }

   result.outcome      = db->value( 0 ).toString();
   result.solutionID   = db->value( 1 ).toInt();
   result.solutionGUID = db->value( 2 ).toString();
   result.revision     = db->value( 3 ).toULongLong();
   if ( result.outcome == "INVALID_PAYLOAD" )
   {
      // The procedure leaves its reason in the session, not in the result row
      db->rawQuery( "SELECT last_error()" );
      if ( db->next() )
      {
         result.detail = db->value( 0 ).toString();
      }
   }
   return result;
}
