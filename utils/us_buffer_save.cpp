//! \file us_buffer_save.cpp
#include "us_buffer_save.h"
#include "us_buffer_calc.h"
#include "us_capability.h"
#include "us_settings.h"
#include "us_util.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <cfloat>
#include <cmath>

namespace
{
// The text the legacy procedures were given, so the stored values match them
QString compressibilityText( double v )
{
   return QString::number( v, 'e', 4 );
}
QString phText( double v )
{
   return QString::number( v, 'f', 4 );
}
QString densityText( double v )
{
   return QString::number( v, 'f', 6 );
}
QString viscosityText( double v )
{
   return QString::number( v, 'f', 5 );
}
QString concentrationText( double v )
{
   return QString::number( v, 'f', 5 );
}

// A FLOAT column stores single precision, so compare at that precision
bool sameFloat( double a, double b )
{
   return static_cast<float>( a ) == static_cast<float>( b );
}

bool fitsFloat( double v )
{
   return std::isfinite( v ) && std::fabs( v ) <= FLT_MAX;
}

// The database takes decimal text of at most 40 characters
bool fitsText( const QString& text )
{
   return text.size() <= 40;
}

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

// The component ID as an integer the database accepts, or 0
int componentNumber( const QString& id )
{
   bool      ok = false;
   const int n  = id.toInt( &ok );
   return ok && n >= 1 ? n : 0;
}

// Component ID to concentration of a buffer's list
QMap<int, double> concentrations( const US_Buffer& b )
{
   QMap<int, double> map;
   for ( int ii = 0; ii < b.component.size() && ii < b.concentration.size(); ii++ )
   {
      map.insert( componentNumber( b.component[ii].componentID ), b.concentration[ii] );
   }
   return map;
}
} // namespace

US_BufferSave::Status US_BufferSave::statusFromOutcome( const QString& outcome )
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
      { "COMPONENT_NOT_FOUND", ComponentNotFound },
      { "INCOMPATIBLE_CONTRACT", Unsupported },
      { "TRANSACTION_ACTIVE", TransactionOpen },
      { "TRANSACTION_REQUIRED", TransactionRequired },
      { "TRANSACTION_LOST", TransactionLost },
   };
   return names.value( outcome, DbFailed );
}

QString US_BufferSave::validate( const Request& request )
{
   const US_Buffer& b    = request.buffer;
   const bool       edit = request.stored != nullptr;

   if ( !US_Util::UUID_REGEX.match( b.GUID ).hasMatch() )
   {
      return QObject::tr( "The buffer GUID is not valid." );
   }
   if ( edit && request.stored->GUID != b.GUID )
   {
      return QObject::tr( "The edit is for another buffer than the stored one." );
   }
   if ( request.ownerID < 1 )
   {
      return QObject::tr( "The buffer needs an owner." );
   }
   if ( b.description.trimmed().isEmpty() )
   {
      return QObject::tr( "The buffer needs a description." );
   }
   if ( b.description.contains( "  [M]" ) )
   {
      return QObject::tr( "The description must not end in the manual marker; use the manual flag." );
   }
   if ( !fitsFloat( b.compressibility ) || !fitsFloat( b.pH ) ||
        ( b.manual && ( !fitsFloat( b.density ) || !fitsFloat( b.viscosity ) ) ) )
   {
      return QObject::tr( "Compressibility, pH, density and viscosity must be numbers in range." );
   }
   if ( b.component.size() != b.concentration.size() )
   {
      return QObject::tr( "Each component needs one concentration." );
   }

   QSet<int> ids;
   for ( const US_BufferComponent& c : b.component )
   {
      const int id = componentNumber( c.componentID );
      if ( id == 0 )
      {
         return QObject::tr( "A component ID is not valid." );
      }
      if ( ids.contains( id ) )
      {
         return QObject::tr( "A component is listed more than once." );
      }
      ids << id;
   }
   if ( b.component.size() > 500 )
   {
      return QObject::tr( "A buffer holds at most 500 components." );
   }

   if ( b.manual )
   {
      if ( !b.component.isEmpty() )
      {
         return QObject::tr( "A manual buffer has no components." );
      }
      if ( b.density <= 0.0 || b.viscosity <= 0.0 )
      {
         return QObject::tr( "Density and viscosity must be positive numbers." );
      }
   }
   else if ( b.component.isEmpty() )
   {
      return QObject::tr( "The buffer needs at least one component." );
   }

   // A stored concentration is kept as it is; only new and changed ones are held to the range
   const QMap<int, double> was = edit ? concentrations( *request.stored ) : QMap<int, double>();
   for ( int ii = 0; ii < b.component.size(); ii++ )
   {
      const double concen = b.concentration[ii];
      const int    id     = componentNumber( b.component[ii].componentID );
      if ( was.contains( id ) && sameFloat( was.value( id ), concen ) )
      {
         continue;
      }
      if ( !std::isfinite( concen ) || concen <= 0.0 || concen > FLT_MAX ||
           !US_BufferCalc::concentrationInRange( b.component[ii], concen ) )
      {
         return QObject::tr( "A concentration is out of range for its component." );
      }
   }
   return QString();
}

QString US_BufferSave::buildPayload( const Request& request, bool& changed, QString& error )
{
   changed = true;
   error.clear();

   const QString refusal = validate( request );
   if ( !refusal.isEmpty() )
   {
      error = refusal;
      return QString();
   }

   const US_Buffer& b      = request.buffer;
   const US_Buffer* stored = request.stored;
   const bool       create = ( stored == nullptr );

   // A recipe's density and viscosity come from its components; a manual buffer keeps the given ones
   const double     density   = b.manual ? b.density : US_BufferCalc::density( b.component, b.concentration );
   const double     viscosity = b.manual ? b.viscosity : US_BufferCalc::viscosity( b.component, b.concentration );
   if ( !fitsFloat( density ) || !fitsFloat( viscosity ) )
   {
      error = "the density or viscosity of the recipe is not a number in range";
      return QString();
   }

   QJsonObject fields;
   if ( create || b.description != stored->description )
   {
      fields.insert( "description", b.description );
   }
   const auto addNumber = [&]( const char* name, double now, double was, const QString& text )
   {
      // The stored value is the rounded text as a FLOAT, so either form of the new value may match it
      if ( !create && ( sameFloat( text.toDouble(), was ) || sameFloat( now, was ) ) )
      {
         return true;
      }
      if ( !fitsText( text ) )
      {
         error = QString( "%1 is too large to send" ).arg( name );
         return false;
      }
      fields.insert( name, text );
      return true;
   };
   const double c0 = create ? 0.0 : stored->compressibility;
   const double p0 = create ? 0.0 : stored->pH;
   const double d0 = create ? 0.0 : stored->density;
   const double v0 = create ? 0.0 : stored->viscosity;
   if ( !addNumber( "compressibility", b.compressibility, c0, compressibilityText( b.compressibility ) ) ||
        !addNumber( "ph", b.pH, p0, phText( b.pH ) ) || !addNumber( "density", density, d0, densityText( density ) ) ||
        !addNumber( "viscosity", viscosity, v0, viscosityText( viscosity ) ) )
   {
      return QString();
   }
   if ( create || b.manual != stored->manual )
   {
      fields.insert( "manual", b.manual ? 1 : 0 );
   }
   if ( create || request.isPrivate != request.storedPrivate )
   {
      fields.insert( "private", request.isPrivate ? 1 : 0 );
   }

   QJsonArray              upsert;
   QJsonArray              remove;
   const QMap<int, double> was = create ? QMap<int, double>() : concentrations( *stored );
   QSet<int>               now;
   for ( int ii = 0; ii < b.component.size(); ii++ )
   {
      const int id = componentNumber( b.component[ii].componentID );
      now << id;
      if ( was.contains( id ) && sameFloat( was.value( id ), b.concentration[ii] ) )
      {
         continue;
      }
      const QString text = concentrationText( b.concentration[ii] );
      if ( !fitsText( text ) )
      {
         error = "a concentration is too large to send";
         return QString();
      }
      QJsonObject entry;
      entry.insert( "component_id", id );
      entry.insert( "concentration", text );
      upsert.append( entry );
   }
   for ( auto it = was.constBegin(); it != was.constEnd(); ++it )
   {
      if ( !now.contains( it.key() ) )
      {
         remove.append( it.key() );
      }
   }
   QJsonObject components;
   if ( !upsert.isEmpty() )
   {
      components.insert( "upsert", upsert );
   }
   if ( !remove.isEmpty() )
   {
      components.insert( "remove", remove );
   }

   if ( !create && fields.isEmpty() && components.isEmpty() )
   {
      changed = false;
      return QString();
   }

   QJsonObject payload;
   payload.insert( "intent", create ? "create" : "edit" );
   payload.insert( "buffer_guid", b.GUID );
   payload.insert( "owner_id", request.ownerID );
   payload.insert( "fields", fields );
   payload.insert( "components", components );
   return asciiJson( QJsonDocument( payload ).toJson( QJsonDocument::Compact ) );
}

US_BufferSave::Result US_BufferSave::save( IUS_DB2* db, const Request& request )
{
   Result        result;

   bool          changed = true;
   QString       error;
   const QString payload = buildPayload( request, changed, error );
   if ( !error.isEmpty() )
   {
      result.status  = InvalidRequest;
      result.outcome = "INVALID_PAYLOAD";
      result.error   = error;
      return result;
   }
   if ( !changed )
   {
      result.status  = Unchanged;
      result.outcome = "UNCHANGED";
      result.error   = QObject::tr( "The edit changes nothing." );
      return result;
   }

   QStringList q;
   q << ( request.inImport ? "save_buffer_in_import" : "save_buffer" ) << QString::number( contractVersion )
     << ( request.requestKey.isEmpty() ? US_Util::new_guid() : request.requestKey )
     << ( request.stored == nullptr ? IUS_DB2::nullArgument() : QString::number( request.expectedRevision ) ) << payload;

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
      result.error   = QObject::tr( "The save returned no outcome." );
      return result;
   }

   result.outcome = db->value( 0 ).toString();
   result.status  = statusFromOutcome( result.outcome );
   if ( result.stored() )
   {
      result.bufferID   = db->value( 1 ).toInt();
      result.bufferGUID = db->value( 2 ).toString();
      result.revision   = db->value( 3 ).toULongLong();
   }
   else
   {
      result.error = QObject::tr( "The buffer was not saved." );
   }
   return result;
}

US_BufferSave::Status US_BufferSave::readRevision( IUS_DB2* db, int bufferID, qulonglong& revision, QString* error )
{
   const auto fail = [&]( const QString& text, Status status )
   {
      if ( error != nullptr )
      {
         *error = text;
      }
      return status;
   };

   QStringList q;
   q << "get_buffer_revision" << QString::number( bufferID );
   db->resultQuery( q );
   if ( db->lastErrno() != IUS_DB2::OK )
   {
      return fail( db->lastError(), DbFailed );
   }
   if ( !db->next() )
   {
      return fail( QObject::tr( "The buffer revision could not be read." ), DbFailed );
   }

   const QString outcome = db->value( 0 ).toString();
   if ( outcome == "OK" )
   {
      revision = db->value( 1 ).toULongLong();
      return Saved;
   }
   if ( outcome == "NOT_FOUND" )
   {
      return fail( QObject::tr( "The buffer does not exist." ), NotFound );
   }
   if ( outcome == "NOT_PERMITTED" )
   {
      return fail( QObject::tr( "The buffer may not be read." ), NotPermitted );
   }
   return fail( QObject::tr( "The buffer revision could not be read." ), DbFailed );
}

US_BufferSave::Mode US_BufferSave::modeFromCapabilities( bool queried, const QString& outcome, const QList<Operation>& operations )
{
   return queried && US_Capability::offers( outcome, operations, { Operation( "save_buffer", contractVersion ) } ) ? Atomic
                                                                                                                   : Legacy;
}

US_BufferSave::Mode US_BufferSave::chooseMode( IUS_DB2* db )
{
   return US_Capability::query( db, "buffer_save_capabilities", { Operation( "save_buffer", contractVersion ) } ) ? Atomic : Legacy;
}

US_BufferSave::Mode US_BufferSave::modeFromImportCapabilities( bool                    queried,
                                                               const QString&          outcome,
                                                               const QList<Operation>& operations )
{
   return queried && US_Capability::offers( outcome, operations, { Operation( "save_buffer_in_import", contractVersion ) } )
             ? Atomic
             : Legacy;
}

US_BufferSave::Mode US_BufferSave::chooseImportMode( IUS_DB2* db )
{
   return US_Capability::query( db, "buffer_save_capabilities", { Operation( "save_buffer_in_import", contractVersion ) } )
             ? Atomic
             : Legacy;
}

namespace
{
US_BufferSave::Base readStored( IUS_DB2* db, int bufferID )
{
   US_BufferSave::Base base;

   db->query( QStringList{ "get_buffer_info", QString::number( bufferID ) } );
   if ( db->lastErrno() != IUS_DB2::OK || !db->next() )
   {
      return base;
   }
   base.ownerID   = db->value( 7 ).toInt();
   base.isPrivate = db->value( 8 ).toInt() != 0;

   base.valid = US_BufferSave::readRevision( db, bufferID, base.revision ) == US_BufferSave::Saved && base.ownerID > 0;
   return base;
}

US_BufferSave::Report failure( const QString& text )
{
   US_BufferSave::Report report;
   report.title = QObject::tr( "DB Buffer Write Error" );
   report.text  = text;
   return report;
}
} // namespace

US_BufferSave::Base US_BufferSave::readBase( IUS_DB2* db, int bufferID )
{
   return chooseMode( db ) == Atomic ? readStored( db, bufferID ) : Base();
}

US_BufferSave::Report US_BufferSave::reportForLegacyCode( int code, const QString& error )
{
   Report report;
   report.stored = code >= 0 || code == -6;
   if ( code == -6 )
   {
      report.warning = true;
      report.title   = QObject::tr( "Local Buffer Copy Error" );
      report.text    = QObject::tr( "The buffer was saved to the database, but its local disk copy could not be written.\n"
                                    "You do not need to save it to the database again.\n\n" ) +
                    error;
   }
   else if ( code < 0 )
   {
      // -8: the commit failed and the rollback was confirmed, so nothing was kept.
      // -10: the rollback could not be confirmed; the error text gives what is known.
      const QString message =
         code == -8    ? QObject::tr( "The database commit failed and the save was rolled back, so the buffer was "
                                      "not stored. You can save it again.\n" )
         : code == -10 ? QObject::tr( "The buffer save failed and its rollback could not be confirmed, so some of it "
                                      "may be stored. Check the stored buffer before retrying.\n" )
                       : QObject::tr( "Error saving the buffer to the database:\n" );
      report.title = QObject::tr( "DB Buffer Write Error" );
      report.text  = message + QObject::tr( "(Return Code = %1) " ).arg( code ) + error;
   }
   return report;
}

US_BufferSave::Report US_BufferSave::reportForResult( const Result& result )
{
   Report report;
   report.stored = result.stored() || result.status == Unchanged;
   if ( report.stored )
   {
      return report;
   }

   report.title = QObject::tr( "DB Buffer Write Error" );
   switch ( result.status )
   {
      case StaleRevision:
         report.text = QObject::tr( "The buffer has changed since it was read, so nothing was saved.\n"
                                    "Cancel, select it again and repeat the change." );
         break;
      case DuplicateGuid:
         report.text = QObject::tr( "A buffer with this GUID already exists, so nothing was saved." );
         break;
      case NotFound:
         report.text = QObject::tr( "The buffer no longer exists, so nothing was saved." );
         break;
      case NotPermitted:
         report.text = QObject::tr( "Saving this buffer is not permitted for your account." );
         break;
      case ComponentNotFound:
         report.text = QObject::tr( "A buffer component is not in the database, so nothing was saved." );
         break;
      case KeyConflict:
         report.text = QObject::tr( "This save was already used for another buffer or by another person.\n"
                                    "Cancel and enter the buffer again." );
         break;
      case Unsupported:
         report.text = QObject::tr( "The database does not support this buffer save." );
         break;
      default:
         report.text = QObject::tr( "Error saving the buffer to the database:\n" ) + result.error;
         break;
   }
   return report;
}

US_BufferSave::Report US_BufferSave::saveForDesktop( IUS_DB2*         db,
                                                     US_Buffer&       buffer,
                                                     const US_Buffer* original,
                                                     Base*            base,
                                                     const QString&   requestKey,
                                                     bool             inImport )
{
   if ( ( inImport ? chooseImportMode( db ) : chooseMode( db ) ) == Legacy )
   {
      QString   error;
      const int code = buffer.saveToDB( db, "1", &error );
      return reportForLegacyCode( code, error );
   }

   Request request;
   request.buffer     = buffer;
   request.isPrivate  = true;
   request.requestKey = requestKey;
   request.stored     = original;
   request.inImport   = inImport;

   // The description is stored without its manual marker
   const int marker = request.buffer.description.indexOf( "  [M]" );
   if ( marker > 0 )
   {
      request.buffer.description = request.buffer.description.left( marker ).simplified();
   }

   Base fresh;
   if ( original == nullptr )
   {
      request.ownerID = US_Settings::us_inv_ID();
   }
   else
   {
      if ( base == nullptr || !base->valid )
      {
         fresh = readStored( db, original->bufferID.toInt() );
         if ( !fresh.valid )
         {
            return failure( QObject::tr( "The buffer could not be read to save the change:\n" ) + db->lastError() );
         }
         if ( base != nullptr )
         {
            *base = fresh;
         }
      }
      const Base& use          = ( base != nullptr ) ? *base : fresh;
      request.ownerID          = use.ownerID;
      request.storedPrivate    = use.isPrivate;
      request.expectedRevision = use.revision;
   }

   const Result result = save( db, request );
   const Report report = reportForResult( result );
   if ( !report.stored )
   {
      return report;
   }
   if ( result.stored() )
   {
      buffer.bufferID = QString::number( result.bufferID );
      if ( base != nullptr )
      {
         base->revision = result.revision;
      }
   }

   if ( !buffer.writeProfile( db ) )
   { // The buffer is stored; a save repeated from the panel retries the spectrum
      return failure( QObject::tr( "The buffer was saved, but its spectrum could not be saved.\n"
                                   "Save again to retry the spectrum." ) );
   }
   if ( !buffer.extinction.isEmpty() && buffer.new_or_changed_spectrum )
   {
      buffer.replace_spectrum        = false;
      buffer.new_or_changed_spectrum = false;
   }

   QString file;
   if ( !buffer.writeLocalCopy( &file ) )
   {
      return reportForLegacyCode( -6, QObject::tr( "Could not write local buffer file: %1" ).arg( file ) );
   }
   return report;
}
