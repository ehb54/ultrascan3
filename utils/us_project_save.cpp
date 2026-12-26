//! \file us_project_save.cpp
#include "us_project_save.h"
#include "us_capability.h"
#include "us_settings.h"

US_ProjectSave::Mode US_ProjectSave::modeFromCapabilities( bool                    queried,
                                                           const QString&          outcome,
                                                           const QList<Operation>& operations )
{
   return queried && US_Capability::offers( outcome, operations, { Operation( "save_project", contractVersion ) } ) ? Atomic
                                                                                                                    : Legacy;
}

US_ProjectSave::Mode US_ProjectSave::chooseMode( IUS_DB2* db )
{
   return US_Capability::query( db, "project_save_capabilities", { Operation( "save_project", contractVersion ) } ) ? Atomic
                                                                                                                    : Legacy;
}

US_ProjectSave::Mode US_ProjectSave::modeFromImportCapabilities( bool                    queried,
                                                                 const QString&          outcome,
                                                                 const QList<Operation>& operations )
{
   return queried && US_Capability::offers( outcome, operations, { Operation( "save_project_in_import", contractVersion ) } )
             ? Atomic
             : Legacy;
}

US_ProjectSave::Mode US_ProjectSave::chooseImportMode( IUS_DB2* db )
{
   return US_Capability::query( db, "project_save_capabilities", { Operation( "save_project_in_import", contractVersion ) } )
             ? Atomic
             : Legacy;
}

namespace
{
US_ProjectSave::Base readStored( IUS_DB2* db, int projectID )
{
   US_ProjectSave::Base base;

   db->query( QStringList{ "get_project_info", QString::number( projectID ) } );
   if ( db->lastErrno() != IUS_DB2::OK || !db->next() )
   {
      return base;
   }
   base.ownerID = db->value( 12 ).toInt();

   db->resultQuery( QStringList{ "get_project_revision", QString::number( projectID ) } );
   if ( db->lastErrno() != IUS_DB2::OK || !db->next() || db->value( 0 ).toString() != "OK" )
   {
      return base;
   }
   base.revision = db->value( 1 ).toULongLong();
   base.valid    = base.ownerID > 0;
   return base;
}

US_ProjectSave::Report failure( const QString& text )
{
   US_ProjectSave::Report report;
   report.title = QObject::tr( "Project Save Error" );
   report.text  = text;
   return report;
}
} // namespace

US_ProjectSave::Base US_ProjectSave::readBase( IUS_DB2* db, int projectID )
{
   return chooseMode( db ) == Atomic ? readStored( db, projectID ) : Base();
}

US_ProjectSave::Report US_ProjectSave::reportForLegacyStatus( int status, const QString& error )
{
   Report report;
   report.stored = status == IUS_DB2::OK;
   if ( status == IUS_DB2::NO_PROJECT )
   {
      report.title = QObject::tr( "Attention" );
      report.text  = QObject::tr( "There was a problem saving the project to the database.\n" );
   }
   else if ( status != IUS_DB2::OK )
   {
      report.title = QObject::tr( "Database Problem" );
      report.text  = QObject::tr( "Database returned the following error: \n" ) + error;
   }
   return report;
}

US_ProjectSave::Report US_ProjectSave::reportForResult( const US_Project::SaveResult& result )
{
   Report report;
   report.stored = result.stored() || result.outcome == "UNCHANGED";
   if ( report.stored )
   {
      return report;
   }

   report.title     = QObject::tr( "Project Save Error" );
   const QString& o = result.outcome;
   if ( o == "STALE_REVISION" )
   {
      report.text = QObject::tr( "The project has changed since it was read, so nothing was saved.\n"
                                 "Select it again and repeat the change." );
   }
   else if ( o == "DUPLICATE_GUID" )
   {
      report.text = QObject::tr( "A project with this GUID already exists, so nothing was saved." );
   }
   else if ( o == "NOT_FOUND" )
   {
      report.text = QObject::tr( "The project no longer exists, so nothing was saved." );
   }
   else if ( o == "NOT_PERMITTED" )
   {
      report.text = QObject::tr( "Saving this project is not permitted for your account." );
   }
   else if ( o == "KEY_CONFLICT" )
   {
      report.text = QObject::tr( "This save was already used for another project or by another person.\n"
                                 "Select the project again and repeat the change." );
   }
   else if ( o == "INCOMPATIBLE_CONTRACT" )
   {
      report.text = QObject::tr( "The database does not support this project save." );
   }
   else if ( o == "INVALID_PAYLOAD" )
   {
      report.text = QObject::tr( "The project cannot be saved:\n" ) + result.detail;
   }
   else
   {
      report.text = QObject::tr( "Error saving the project to the database:\n" ) + result.detail;
   }
   return report;
}

namespace
{
// The atomic save from the lookup on; a project without a valid base is looked up by GUID.
US_ProjectSave::Report saveAtomically( IUS_DB2*              db,
                                       US_Project&           project,
                                       const US_Project*     original,
                                       US_ProjectSave::Base* base,
                                       int                   newOwnerID,
                                       bool                  inImport )
{
   using Base = US_ProjectSave::Base;
   // The legacy save writes the disk copy first and does not count it as a database save
   project.saveToDisk();
   if ( project.saveStatus == US_Project::BOTH )
   {
      project.saveStatus = US_Project::HD_ONLY;
   }

   US_Project        fresh;
   const US_Project* stored = original;
   Base              use;
   if ( original != nullptr && base != nullptr && base->valid && original->projectGUID == project.projectGUID )
   {
      use = *base;
   }
   else
   {
      stored = nullptr;
      db->query( QStringList{ "get_projectID_from_GUID", project.projectGUID } );
      const int lookup = db->lastErrno();
      if ( lookup == IUS_DB2::OK )
      {
         int  id = 0;
         bool ok = false;
         if ( db->next() )
         {
            id = db->value( 0 ).toInt( &ok );
         }
         if ( !ok || id <= 0 )
         {
            return US_ProjectSave::reportForLegacyStatus( IUS_DB2::NO_PROJECT, QString() );
         }
         use = readStored( db, id );
         if ( fresh.readFromDB( id, db ) != IUS_DB2::OK || !use.valid )
         {
            return failure( QObject::tr( "The project could not be read to save the change:\n" ) + db->lastError() );
         }
         stored = &fresh;
         if ( base != nullptr )
         {
            *base = use;
         }
      }
      else if ( lookup != IUS_DB2::NOROWS )
      {
         return US_ProjectSave::reportForLegacyStatus( lookup, db->lastError() );
      }
   }

   const int                    ownerID = stored == nullptr ? newOwnerID : use.ownerID;

   const US_Project::SaveResult result = project.saveAtomic( db, ownerID, stored, use.revision, QString(), inImport );
   const US_ProjectSave::Report report = US_ProjectSave::reportForResult( result );
   if ( result.stored() )
   {
      project.saveStatus = US_Project::BOTH;
      if ( base != nullptr )
      {
         base->valid    = true;
         base->ownerID  = ownerID;
         base->revision = result.revision;
      }
   }
   return report;
}
} // namespace

US_ProjectSave::Report US_ProjectSave::saveForDesktop( IUS_DB2* db, US_Project& project, const US_Project* original, Base* base )
{
   if ( chooseMode( db ) == Legacy )
   {
      const int status = project.saveToDB( db );
      return reportForLegacyStatus( status, db->lastError() );
   }
   return saveAtomically( db, project, original, base, US_Settings::us_inv_ID(), false );
}

int US_ProjectSave::saveForImport( IUS_DB2* db, US_Project& project, int ownerID, QString* error )
{
   if ( error != nullptr )
   {
      error->clear();
   }
   if ( chooseImportMode( db ) == Legacy )
   {
      return project.saveToDB_auto( ownerID, db );
   }

   const Report report = saveAtomically( db, project, nullptr, nullptr, ownerID, true );
   if ( report.stored )
   {
      return IUS_DB2::OK;
   }
   if ( error != nullptr )
   {
      *error = report.text;
   }
   const int dbStatus = db->lastErrno();
   return dbStatus != IUS_DB2::OK && dbStatus != IUS_DB2::NOROWS ? dbStatus : IUS_DB2::NO_PROJECT;
}
