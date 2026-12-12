//! \file us_model_save.cpp
#include "us_model_save.h"
#include "us_capability.h"
#include "us_util.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <cmath>

namespace
{
// Non-ASCII as \u escapes, so the connection charset cannot change the text
QString asciiJson( const QByteArray& json )
{
   const QString text = QString::fromUtf8( json );
   QString       out;
   out.reserve( text.size() );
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

QString toText( const QByteArray& xml )
{
   return QString::fromUtf8( xml );
}

QString problemWith( const QString& description, const QString& guidName, const QString& guid )
{
   if ( !US_Util::UUID_REGEX.match( guid ).hasMatch() )
   {
      return QObject::tr( "The %1 GUID is not valid." ).arg( guidName );
   }
   if ( description.toUcs4().size() > 160 )
   {
      return QObject::tr( "The description is longer than 160 characters." );
   }
   return QString();
}
} // namespace

QString US_ModelSave::operationName( Kind kind )
{
   return kind == Model ? "save_model" : "save_noise";
}

US_ModelSave::Mode US_ModelSave::modeFromCapabilities( bool                    queried,
                                                       const QString&          outcome,
                                                       const QList<Operation>& operations,
                                                       Kind                    kind )
{
   return queried && US_Capability::offers( outcome, operations, { Operation( operationName( kind ), contractVersion ) } ) ? Atomic
                                                                                                                           : Legacy;
}

US_ModelSave::Mode US_ModelSave::chooseMode( IUS_DB2* db, Kind kind )
{
   return US_Capability::query( db, "model_save_capabilities", { Operation( operationName( kind ), contractVersion ) } ) ? Atomic
                                                                                                                         : Legacy;
}

US_ModelSave::Status US_ModelSave::statusFromOutcome( const QString& outcome )
{
   static const QMap<QString, Status> names = {
      { "SAVED", Saved },
      { "REPLAYED", Replayed },
      { "NOT_PERMITTED", NotPermitted },
      { "INVALID_PAYLOAD", InvalidRequest },
      { "NOT_FOUND", NotFound },
      { "DUPLICATE_GUID", DuplicateGuid },
      { "STALE_REVISION", StaleRevision },
      { "KEY_CONFLICT", KeyConflict },
      { "INCOMPATIBLE_CONTRACT", Unsupported },
      { "TRANSACTION_LOST", TransactionLost },
   };
   return names.value( outcome, DbFailed );
}

QString US_ModelSave::validate( const ModelRequest& request )
{
   const QString problem = problemWith( request.description, "model", request.guid );
   if ( !problem.isEmpty() )
   {
      return problem;
   }
   if ( !std::isfinite( request.variance ) || !std::isfinite( request.meniscus ) )
   {
      return QObject::tr( "The variance or meniscus is not a number." );
   }
   if ( request.editGUID.size() > 36 )
   {
      return QObject::tr( "The edit GUID is longer than 36 characters." );
   }
   if ( request.create && request.ownerID < 1 )
   {
      return QObject::tr( "The model has no owner." );
   }
   return QString();
}

QString US_ModelSave::validate( const NoiseRequest& request )
{
   const QString problem = problemWith( request.description, "noise", request.guid );
   if ( !problem.isEmpty() )
   {
      return problem;
   }
   if ( request.noiseType != "ri_noise" && request.noiseType != "ti_noise" )
   {
      return QObject::tr( "The noise type is not ri_noise or ti_noise." );
   }
   if ( request.modelID < 0 || request.editID < 0 )
   {
      return QObject::tr( "The model or edit ID is not valid." );
   }
   if ( request.modelGUID.size() > 36 )
   {
      return QObject::tr( "The model GUID is longer than 36 characters." );
   }
   return QString();
}

QString US_ModelSave::buildPayload( const ModelRequest& request )
{
   if ( !validate( request ).isEmpty() )
   {
      return QString();
   }
   QJsonObject payload;
   payload.insert( "intent", request.create ? "create" : "edit" );
   payload.insert( "model_guid", request.guid );
   if ( request.create )
   {
      payload.insert( "owner_id", request.ownerID );
   }
   payload.insert( "edit_guid", request.editGUID );
   payload.insert( "description", request.description );
   payload.insert( "xml", toText( request.xml ) );
   payload.insert( "variance", request.variance );
   payload.insert( "meniscus", request.meniscus );
   return asciiJson( QJsonDocument( payload ).toJson( QJsonDocument::Compact ) );
}

QString US_ModelSave::buildPayload( const NoiseRequest& request )
{
   if ( !validate( request ).isEmpty() )
   {
      return QString();
   }
   QJsonObject payload;
   payload.insert( "intent", request.create ? "create" : "edit" );
   payload.insert( "noise_guid", request.guid );
   payload.insert( "model_id", request.modelID );
   payload.insert( "model_guid", request.modelGUID );
   payload.insert( "edit_id", request.editID );
   payload.insert( "noise_type", request.noiseType );
   payload.insert( "description", request.description );
   payload.insert( "xml", toText( request.xml ) );
   return asciiJson( QJsonDocument( payload ).toJson( QJsonDocument::Compact ) );
}

namespace
{
US_ModelSave::Result send( IUS_DB2*           db,
                           US_ModelSave::Kind kind,
                           bool               create,
                           qulonglong         expectedRevision,
                           const QString&     requestKey,
                           const QString&     payload,
                           const QString&     problem )
{
   US_ModelSave::Result result;
   if ( !problem.isEmpty() )
   {
      result.status  = US_ModelSave::InvalidRequest;
      result.outcome = "INVALID_PAYLOAD";
      result.error   = problem;
      return result;
   }
   if ( !requestKey.isEmpty() && !US_Util::UUID_REGEX.match( requestKey ).hasMatch() )
   {
      result.outcome = "INVALID_REQUEST";
      result.error   = QObject::tr( "The request key is not a GUID." );
      return result;
   }

   QStringList q;
   q << US_ModelSave::operationName( kind ) << QString::number( US_ModelSave::contractVersion )
     << ( requestKey.isEmpty() ? US_Util::new_guid() : requestKey )
     << ( create ? IUS_DB2::nullArgument() : QString::number( expectedRevision ) ) << payload;

   db->resultQuery( q );

   if ( db->lastErrno() != IUS_DB2::OK )
   {
      result.status  = US_ModelSave::DbFailed;
      result.outcome = "DB_ERROR";
      result.error   = db->lastError();
      return result;
   }
   if ( !db->next() )
   {
      result.status  = US_ModelSave::DbFailed;
      result.outcome = "NO_RESULT";
      result.error   = QObject::tr( "The save returned no outcome." );
      return result;
   }

   result.outcome = db->value( 0 ).toString();
   result.status  = US_ModelSave::statusFromOutcome( result.outcome );
   if ( result.stored() )
   {
      result.id       = db->value( 1 ).toInt();
      result.guid     = db->value( 2 ).toString();
      result.revision = db->value( 3 ).toULongLong();
   }
   else
   {
      result.error = QObject::tr( "The record was not saved." );
   }
   return result;
}
} // namespace

US_ModelSave::Result US_ModelSave::save( IUS_DB2* db, const ModelRequest& request )
{
   return send(
      db, Model, request.create, request.expectedRevision, request.requestKey, buildPayload( request ), validate( request ) );
}

US_ModelSave::Result US_ModelSave::save( IUS_DB2* db, const NoiseRequest& request )
{
   return send(
      db, Noise, request.create, request.expectedRevision, request.requestKey, buildPayload( request ), validate( request ) );
}

US_ModelSave::Status US_ModelSave::readRevision( IUS_DB2* db, Kind kind, int id, qulonglong& revision, QString* error )
{
   const auto fail = [&]( const QString& text, Status status )
   {
      if ( error != nullptr )
      {
         *error = text;
      }
      return status;
   };

   db->resultQuery( QStringList{ kind == Model ? "get_model_revision" : "get_noise_revision", QString::number( id ) } );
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
      return Saved;
   }
   if ( outcome == "NOT_FOUND" )
   {
      return fail( QObject::tr( "The record does not exist." ), NotFound );
   }
   if ( outcome == "NOT_PERMITTED" )
   {
      return fail( QObject::tr( "The revision may not be read." ), NotPermitted );
   }
   return fail( QObject::tr( "The revision could not be read." ), DbFailed );
}

int US_ModelSave::legacyStatus( const Result& result )
{
   switch ( result.status )
   {
      case Saved:
      case Replayed:
         return IUS_DB2::OK;
      case NotPermitted:
         return IUS_DB2::NOTPERMITTED;
      case NotFound:
         return IUS_DB2::NO_MODEL;
      case DuplicateGuid:
         return IUS_DB2::INSERTDUP;
      default:
         return IUS_DB2::DBERROR;
   }
}

QString US_ModelSave::reasonFor( Kind kind, const Result& result )
{
   const QString noun = kind == Model ? QObject::tr( "model" ) : QObject::tr( "noise file" );
   switch ( result.status )
   {
      case Saved:
      case Replayed:
         return QString();
      case StaleRevision:
         return QObject::tr( "the %1 changed since it was read" ).arg( noun );
      case NotPermitted:
         return QObject::tr( "saving this %1 is not permitted for your account" ).arg( noun );
      case NotFound:
         return QObject::tr( "the %1 no longer exists" ).arg( noun );
      case DuplicateGuid:
         return QObject::tr( "a %1 with this GUID already exists" ).arg( noun );
      case KeyConflict:
         return QObject::tr( "this save was already used for other contents" );
      case Unsupported:
         return QObject::tr( "the database does not support this save" );
      default:
         return result.error;
   }
}
