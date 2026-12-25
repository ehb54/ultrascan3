//! \file us_data_delete.cpp
#include "us_data_delete.h"
#include "us_capability.h"
#include "us_shared_run.h"

US_DataDelete::Capabilities US_DataDelete::capabilitiesFrom( bool                    queried,
                                                             const QString&          outcome,
                                                             const QList<Operation>& operations )
{
   Capabilities caps;
   if ( !queried || outcome != "OK" )
   {
      return caps;
   }
   caps.atomicDeletes = operations.contains( Operation( "atomic_deletes", contractVersion ) );
   caps.rawRecord     = operations.contains( Operation( "delete_rawData_record", contractVersion ) );
   caps.editChecked   = operations.contains( Operation( "delete_editedData_checked", contractVersion ) );
   return caps;
}

US_DataDelete::Capabilities US_DataDelete::readCapabilities( IUS_DB2* db )
{
   QString          outcome;
   QList<Operation> operations;
   if ( !US_Capability::read( db, "data_delete_capabilities", outcome, operations ) )
   {
      return Capabilities();
   }
   return capabilitiesFrom( true, outcome, operations );
}

US_DataDelete::Report US_DataDelete::reportForStatus( int                 status,
                                                      const QString&      error,
                                                      const Capabilities& caps,
                                                      const QString&      what )
{
   Report report;
   report.status  = status;
   report.deleted = status == IUS_DB2::OK;
   if ( report.deleted )
   {
      return report;
   }

   report.title = QObject::tr( "Error / Warning" );
   switch ( status )
   {
      case IUS_DB2::CALIB_IN_USE:
         report.text =
            QObject::tr( "Cannot delete an experiment that is associated with a rotor calibration.\nNothing was deleted." );
         break;
      case DataInUse:
         report.text = QObject::tr( "The %1 cannot be deleted: %2.\nNothing was deleted." ).arg( what, error );
         break;
      case StaleRevision:
         report.text =
            QObject::tr( "The %1 changed since it was read, so nothing was deleted.\nReload the list and repeat the delete." )
               .arg( what );
         break;
      case IUS_DB2::NO_EXPERIMENT:
      case IUS_DB2::NO_RAWDATA:
      case IUS_DB2::NO_EDITDATA:
         report.text = QObject::tr( "The %1 no longer exists, so nothing was deleted." ).arg( what );
         break;
      case IUS_DB2::NOTPERMITTED:
         report.text = QObject::tr( "Deleting this %1 is not permitted for your account." ).arg( what );
         if ( !error.isEmpty() )
         {
            report.text += "\n" + error;
         }
         break;
      default:
         report.text =
            caps.atomicDeletes
               ? QObject::tr( "The database could not delete the %1 and undid the delete, so nothing was deleted:\n%2 (error=%3)" )
                    .arg( what, error )
                    .arg( status )
               : QObject::tr(
                    "The database reported an error while deleting the %1; the delete may be only partly done:\n%2 (error=%3)" )
                    .arg( what, error )
                    .arg( status );
         break;
   }
   return report;
}

US_DataDelete::Report US_DataDelete::reportForFailedCall( IUS_DB2* db, int status, const QString& what )
{
   const QString error = db->lastError();
   return reportForStatus( status, error, readCapabilities( db ), what );
}

US_DataDelete::Report US_DataDelete::deleteRawRecord( IUS_DB2* db, int rawDataID, int experimentID, const Capabilities& caps )
{
   QStringList query;
   if ( caps.rawRecord )
   {
      query << "delete_rawData_record" << QString::number( rawDataID ) << IUS_DB2::nullArgument();
   }
   else
   {
      query << "delete_rawData" << QString::number( experimentID );
   }
   const int status = db->statusQuery( query );
   return reportForStatus( status, db->lastError(), caps, QObject::tr( "raw data" ) );
}

US_DataDelete::Report US_DataDelete::deleteEdit( IUS_DB2* db, int editedDataID, const Capabilities& caps )
{
   QStringList query;
   query << ( caps.editChecked ? "delete_editedData_checked" : "delete_editedData" ) << QString::number( editedDataID );
   if ( caps.editChecked )
   {
      query << IUS_DB2::nullArgument();
   }
   const int status = db->statusQuery( query );
   return reportForStatus( status, db->lastError(), caps, QObject::tr( "edit profile" ) );
}

bool US_DataDelete::offersPreview( IUS_DB2* db )
{
   return US_Capability::query( db, "delete_impact_capabilities", { Operation( "delete_impact", contractVersion ) } );
}

US_DataDelete::Report US_DataDelete::previewRawDelete( IUS_DB2* db, int experimentID )
{
   Report report;
   if ( !offersPreview( db ) )
   {
      return report;
   }

   US_SharedRun::DeleteImpact impact;
   QString                    error;
   int                        status = 0;
   if ( !US_SharedRun::deleteImpact( experimentID, &impact, db, &error, &status ) )
   {
      report.status = status;
      report.title  = QObject::tr( "Error / Warning" );
      report.text   = error;
      return report;
   }

   report.text = US_SharedRun::impactText( impact );
   if ( impact.bound )
   { // the server never deletes a bound run
      report.status = IUS_DB2::NOTPERMITTED;
      report.title  = QObject::tr( "Error / Warning" );
   }
   return report;
}
