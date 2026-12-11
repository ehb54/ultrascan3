//! \file us_buffer_save.cpp
#include "us_buffer_save.h"
#include "us_buffer_calc.h"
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
   QString compressibilityText( double v ) { return QString::number( v, 'e', 4 ); }
   QString phText( double v )              { return QString::number( v, 'f', 4 ); }
   QString densityText( double v )         { return QString::number( v, 'f', 6 ); }
   QString viscosityText( double v )       { return QString::number( v, 'f', 5 ); }
   QString concentrationText( double v )   { return QString::number( v, 'f', 5 ); }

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
         map.insert( componentNumber( b.component[ ii ].componentID ), b.concentration[ ii ] );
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
      const double concen = b.concentration[ ii ];
      const int    id     = componentNumber( b.component[ ii ].componentID );
      if ( was.contains( id ) && sameFloat( was.value( id ), concen ) )
      {
         continue;
      }
      if ( !std::isfinite( concen ) || concen <= 0.0 || concen > FLT_MAX ||
           !US_BufferCalc::concentrationInRange( b.component[ ii ], concen ) )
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
   const double density   = b.manual ? b.density : US_BufferCalc::density( b.component, b.concentration );
   const double viscosity = b.manual ? b.viscosity : US_BufferCalc::viscosity( b.component, b.concentration );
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
      const int id = componentNumber( b.component[ ii ].componentID );
      now << id;
      if ( was.contains( id ) && sameFloat( was.value( id ), b.concentration[ ii ] ) )
      {
         continue;
      }
      const QString text = concentrationText( b.concentration[ ii ] );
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
   Result result;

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
   q << "save_buffer"
     << QString::number( contractVersion )
     << ( request.requestKey.isEmpty() ? US_Util::new_guid() : request.requestKey )
     << ( request.stored == nullptr ? IUS_DB2::nullArgument() : QString::number( request.expectedRevision ) )
     << payload;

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
