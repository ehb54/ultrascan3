//! \file us_record_delete.cpp
#include "us_record_delete.h"
#include "us_capability.h"
#include "us_util.h"

#include <QMap>

QString US_RecordDelete::operationName( Kind kind )
{
   switch ( kind )
   {
      case Solution:
         return "delete_solution_atomic";
      case Buffer:
         return "delete_buffer_atomic";
      case Model:
         return "delete_model_atomic";
      case Noise:
         return "delete_noise_atomic";
      case Protocol:
         return "delete_protocol_atomic";
      case Aprofile:
         return "delete_aprofile_atomic";
      case Project:
         return "delete_project_atomic";
      default:
         return "delete_analyte_atomic";
   }
}

QString US_RecordDelete::legacyName( Kind kind )
{
   switch ( kind )
   {
      case Solution:
         return "delete_solution";
      case Buffer:
         return "delete_buffer";
      case Model:
         return "delete_model";
      case Noise:
         return "delete_noise";
      case Protocol:
         return "delete_protocol";
      case Aprofile:
         return "delete_aprofile";
      case Project:
         return "delete_project";
      default:
         return "delete_analyte";
   }
}

QString US_RecordDelete::capabilityProcedure( Kind kind )
{
   return kind == Protocol || kind == Aprofile ? "protocol_write_capabilities" : "delete_atomic_capabilities";
}

namespace
{
QString revisionProcedure( US_RecordDelete::Kind kind )
{
   switch ( kind )
   {
      case US_RecordDelete::Solution:
         return "get_solution_revision";
      case US_RecordDelete::Buffer:
         return "get_buffer_revision";
      case US_RecordDelete::Model:
         return "get_model_revision";
      case US_RecordDelete::Noise:
         return "get_noise_revision";
      case US_RecordDelete::Protocol:
         return "get_protocol_revision";
      case US_RecordDelete::Aprofile:
         return "get_aprofile_revision";
      case US_RecordDelete::Project:
         return "get_project_revision";
      default:
         return "get_analyte_revision";
   }
}

QString noun( US_RecordDelete::Kind kind )
{
   switch ( kind )
   {
      case US_RecordDelete::Solution:
         return QObject::tr( "solution" );
      case US_RecordDelete::Buffer:
         return QObject::tr( "buffer" );
      case US_RecordDelete::Model:
         return QObject::tr( "model" );
      case US_RecordDelete::Noise:
         return QObject::tr( "noise file" );
      case US_RecordDelete::Protocol:
         return QObject::tr( "protocol" );
      case US_RecordDelete::Aprofile:
         return QObject::tr( "analysis profile" );
      case US_RecordDelete::Project:
         return QObject::tr( "project" );
      default:
         return QObject::tr( "analyte" );
   }
}

int inUseCode( US_RecordDelete::Kind kind )
{
   switch ( kind )
   {
      case US_RecordDelete::Solution:
         return IUS_DB2::SOLUT_IN_USE;
      case US_RecordDelete::Buffer:
         return IUS_DB2::BUFFR_IN_USE;
      case US_RecordDelete::Model:
      case US_RecordDelete::Noise:
         return 0; // the legacy delete has no in-use status for these
      case US_RecordDelete::Protocol:
      case US_RecordDelete::Aprofile:
         return IUS_DB2::PROTOCOL_IN_USE;
      case US_RecordDelete::Project:
         return IUS_DB2::PROJECT_IN_USE;
      default:
         return IUS_DB2::ANALY_IN_USE;
   }
}

int missingCode( US_RecordDelete::Kind kind )
{
   switch ( kind )
   {
      case US_RecordDelete::Solution:
         return IUS_DB2::NO_SOLUTION;
      case US_RecordDelete::Buffer:
         return IUS_DB2::NO_BUFFER;
      case US_RecordDelete::Model:
         return IUS_DB2::NO_MODEL;
      case US_RecordDelete::Noise:
         return IUS_DB2::NO_NOISE;
      case US_RecordDelete::Protocol:
         return IUS_DB2::NO_PROTOCOL;
      case US_RecordDelete::Aprofile:
         return IUS_DB2::NOROWS;
      case US_RecordDelete::Project:
         return IUS_DB2::NO_PROJECT;
      default:
         return IUS_DB2::NO_ANALYTE;
   }
}

// The in-use message each panel showed before
US_RecordDelete::Report inUseReport( US_RecordDelete::Kind kind )
{
   US_RecordDelete::Report report;
   report.outcome    = US_RecordDelete::Report::Refused;
   report.inUse      = true;
   report.legacyCode = inUseCode( kind );
   switch ( kind )
   {
      case US_RecordDelete::Solution:
         report.title = QObject::tr( "Delete aborted" );
         report.text  = QObject::tr( "Solution NOT Deleted, since it is in use\nby one or more experiments or protocols" );
         break;
      case US_RecordDelete::Protocol:
         report.title = QObject::tr( "Protocol Not Deleted" );
         report.text  = QObject::tr( "This protocol could not be deleted since\nit is in use in one or more experiments." );
         break;
      case US_RecordDelete::Aprofile:
         report.title = QObject::tr( "Analysis Profile Not Deleted" );
         report.text  = QObject::tr( "This analysis profile could not be deleted since\nit is in use in a GMP run." );
         break;
      case US_RecordDelete::Buffer:
         report.title = QObject::tr( "Buffer Not Deleted" );
         report.text  = QObject::tr( "This buffer could not be deleted since\nit is in use in one or more solutions." );
         break;
      case US_RecordDelete::Model:
         report.title = QObject::tr( "Not Deleted" );
         report.text  = QObject::tr( "This model could not be deleted since it\nwas produced within the GMP framework." );
         break;
      case US_RecordDelete::Noise:
         report.title = QObject::tr( "Not Deleted" );
         report.text  = QObject::tr( "This %1 could not be deleted since\nit is in use." ).arg( noun( kind ) );
         break;
      case US_RecordDelete::Project:
         report.title = QObject::tr( "Project Not Deleted" );
         report.text  = QObject::tr( "This project could not be deleted since\nit is in use by one or more experiments." );
         break;
      default:
         report.title = QObject::tr( "Analyte Not Deleted" );
         report.text  = QObject::tr( "This analyte could not be deleted since\nit is in use in one or more solutions." );
         break;
   }
   return report;
}

// The message of any other refusal or failure; the solution panel showed the status, the others the database error
US_RecordDelete::Report failureReport( US_RecordDelete::Kind kind, int code, const QString& text )
{
   US_RecordDelete::Report report;
   report.legacyCode = code;
   if ( kind == US_RecordDelete::Solution )
   {
      report.title = QObject::tr( "Delete aborted (status=%1)" ).arg( code );
      report.text  = QObject::tr( "Solution NOT Deleted, since the delete\nattempt got a non-zero status." );
   }
   else
   {
      report.title = QObject::tr( "Attention" );
      report.text  = QObject::tr( "Delete failed.\n\n" ) + text;
   }
   return report;
}
} // namespace

US_RecordDelete::Status US_RecordDelete::statusFromOutcome( const QString& outcome )
{
   static const QMap<QString, Status> names = {
      { "DELETED", Deleted },
      { "REPLAYED", Replayed },
      { "NOT_PERMITTED", NotPermitted },
      { "INVALID_PAYLOAD", InvalidRequest },
      { "NOT_FOUND", NotFound },
      { "IN_USE", InUse },
      { "STALE_REVISION", StaleRevision },
      { "KEY_CONFLICT", KeyConflict },
      { "INCOMPATIBLE_CONTRACT", Unsupported },
      { "TRANSACTION_LOST", TransactionLost },
   };
   return names.value( outcome, DbFailed );
}

US_RecordDelete::Result US_RecordDelete::remove( IUS_DB2* db, const Request& request )
{
   Result result;
   if ( request.id < 1 )
   {
      result.outcome = "INVALID_REQUEST";
      result.error   = QObject::tr( "The record ID is not valid." );
      return result;
   }
   if ( !request.requestKey.isEmpty() && !US_Util::UUID_REGEX.match( request.requestKey ).hasMatch() )
   {
      result.outcome = "INVALID_REQUEST";
      result.error   = QObject::tr( "The request key is not a GUID." );
      return result;
   }

   QStringList q;
   q << operationName( request.kind ) << QString::number( contractVersion )
     << ( request.requestKey.isEmpty() ? US_Util::new_guid() : request.requestKey ) << QString::number( request.expectedRevision )
     << QString::number( request.id );

   db->resultQuery( q );

   if ( db->lastErrno() != IUS_DB2::OK )
   {
      result.status  = DbFailed;
      result.outcome = "DB_ERROR";
      result.error   = db->lastError();
      return result;
   }
   if ( !db->next() )
   {
      result.status  = DbFailed;
      result.outcome = "NO_RESULT";
      result.error   = QObject::tr( "The delete returned no outcome." );
      return result;
   }

   result.outcome = db->value( 0 ).toString();
   result.status  = statusFromOutcome( result.outcome );
   if ( result.deleted() )
   {
      result.id       = db->value( 1 ).toInt();
      result.revision = db->value( 2 ).toULongLong();
   }
   else
   {
      result.error = QObject::tr( "The %1 was not deleted." ).arg( noun( request.kind ) );
   }
   return result;
}

US_RecordDelete::Status US_RecordDelete::readRevision( IUS_DB2* db, Kind kind, int id, qulonglong& revision, QString* error )
{
   const auto fail = [&]( const QString& text, Status status )
   {
      if ( error != nullptr )
      {
         *error = text;
      }
      return status;
   };

   db->resultQuery( QStringList{ revisionProcedure( kind ), QString::number( id ) } );
   if ( db->lastErrno() != IUS_DB2::OK )
   {
      return fail( db->lastError(), DbFailed );
   }
   if ( !db->next() )
   {
      return fail( QObject::tr( "The revision could not be read." ), DbFailed );
   }

   const QString outcome = db->value( 0 ).toString();
   if ( outcome == "OK" )
   {
      revision = db->value( 1 ).toULongLong();
      return Deleted;
   }
   if ( outcome == "NOT_FOUND" )
   {
      return fail( QObject::tr( "The %1 does not exist." ).arg( noun( kind ) ), NotFound );
   }
   if ( outcome == "NOT_PERMITTED" )
   {
      return fail( QObject::tr( "The %1 may not be read." ).arg( noun( kind ) ), NotPermitted );
   }
   return fail( QObject::tr( "The revision could not be read." ), DbFailed );
}

US_RecordDelete::Mode US_RecordDelete::modeFromCapabilities( bool                    queried,
                                                             const QString&          outcome,
                                                             const QList<Operation>& operations,
                                                             Kind                    kind )
{
   return queried && US_Capability::offers( outcome, operations, { Operation( operationName( kind ), contractVersion ) } ) ? Atomic
                                                                                                                           : Legacy;
}

US_RecordDelete::Mode US_RecordDelete::chooseMode( IUS_DB2* db, Kind kind )
{
   return US_Capability::query( db, capabilityProcedure( kind ), { Operation( operationName( kind ), contractVersion ) } ) ? Atomic
                                                                                                                           : Legacy;
}

US_RecordDelete::Base US_RecordDelete::readBase( IUS_DB2* db, Kind kind, int id )
{
   Base base;
   if ( id < 1 || chooseMode( db, kind ) != Atomic )
   {
      return base;
   }
   base.kind  = kind;
   base.id    = id;
   base.valid = readRevision( db, kind, id, base.revision ) == Deleted;
   return base;
}

US_RecordDelete::Report US_RecordDelete::reportForLegacyCode( Kind kind, int code, const QString& error )
{
   Report report;
   if ( code == IUS_DB2::OK )
   {
      report.outcome    = Report::Removed;
      report.deleted    = true;
      report.legacyCode = IUS_DB2::OK;
      return report;
   }
   if ( code == inUseCode( kind ) )
   {
      return inUseReport( kind );
   }
   report         = failureReport( kind, code, error );
   report.outcome = Report::Failed;
   return report;
}

US_RecordDelete::Report US_RecordDelete::reportForResult( Kind kind, const Result& result )
{
   Report report;
   if ( result.deleted() )
   {
      report.outcome    = Report::Removed;
      report.deleted    = true;
      report.legacyCode = IUS_DB2::OK;
      return report;
   }

   report.outcome = Report::Refused;
   report.title   = QObject::tr( "%1 Not Deleted" ).arg( noun( kind ).left( 1 ).toUpper() + noun( kind ).mid( 1 ) );
   switch ( result.status )
   {
      case InUse:
         return inUseReport( kind );
      case StaleRevision:
         report.legacyCode = IUS_DB2::DBERROR;
         report.text       = QObject::tr( "This %1 has changed since it was selected, so it was not deleted.\n"
                                          "Select it again and repeat the delete." )
                          .arg( noun( kind ) );
         break;
      case NotFound:
         report.legacyCode = missingCode( kind );
         report.text       = QObject::tr( "This %1 no longer exists, so there is nothing to delete." ).arg( noun( kind ) );
         break;
      case NotPermitted:
         report.legacyCode = IUS_DB2::NOTPERMITTED;
         report.text       = QObject::tr( "Deleting this %1 is not permitted for your account." ).arg( noun( kind ) );
         break;
      case KeyConflict:
         report.legacyCode = IUS_DB2::DBERROR;
         report.text       = QObject::tr( "This delete was already used for another record or by another person.\n"
                                          "Select the %1 again and repeat the delete." )
                          .arg( noun( kind ) );
         break;
      case Unsupported:
         report.outcome    = Report::Failed;
         report.legacyCode = IUS_DB2::DBERROR;
         report.text       = QObject::tr( "The database does not support this delete." );
         break;
      default:
         report.outcome    = Report::Failed;
         report.legacyCode = IUS_DB2::DBERROR;
         report.text       = QObject::tr( "Delete failed.\n\n" ) + result.error;
         break;
   }
   return report;
}

US_RecordDelete::Report US_RecordDelete::deleteForDesktop( IUS_DB2*       db,
                                                           Kind           kind,
                                                           int            id,
                                                           const Base*    base,
                                                           const QString& requestKey )
{
   if ( chooseMode( db, kind ) == Legacy )
   {
      const int status = db->statusQuery( QStringList{ legacyName( kind ), QString::number( id ) } );
      return reportForLegacyCode( kind, status, db->lastError() );
   }

   Request request;
   request.kind       = kind;
   request.id         = id;
   request.requestKey = requestKey;

   if ( base != nullptr && base->valid && base->kind == kind && base->id == id )
   {
      request.expectedRevision = base->revision;
   }
   else
   {
      QString      error;
      const Status read = readRevision( db, kind, id, request.expectedRevision, &error );
      if ( read != Deleted )
      {
         Result result;
         result.status  = read;
         result.outcome = "READ_FAILED";
         result.error   = error;
         return reportForResult( kind, result );
      }
   }
   return reportForResult( kind, remove( db, request ) );
}
