//! \file us_buffer_create.cpp
#include "us_buffer_create.h"
#include "us_buffer_calc.h"
#include "us_util.h"
#include <QSet>
#include <QUuid>
#include <cmath>

QString US_BufferCreate::checkAuthority( int actorID, int ownerID, bool isPrivate )
{
   if ( actorID <= 0 )
   {
      return QObject::tr( "No signed-in person." );
   }
   if ( ownerID != actorID )
   {
      return QObject::tr( "A buffer can be created only for the signed-in person." );
   }
   if ( !isPrivate )
   {
      return QObject::tr( "A new buffer is created as private." );
   }
   return QString();
}

US_BufferCreate::Result US_BufferCreate::prepare( const Request&                   request,
                                                  const QList<US_BufferComponent>& comps,
                                                  US_Buffer&                       buffer )
{
   Result result;
   const auto invalid = [&]( const QString& text )
   {
      result.status = InvalidRequest;
      result.error  = text;
      return result;
   };

   if ( QUuid( request.guid ).isNull() || request.guid.size() != 36 )
   {
      return invalid( QObject::tr( "The buffer GUID is not valid." ) );
   }
   if ( request.description.trimmed().isEmpty() )
   {
      return invalid( QObject::tr( "The buffer needs a description." ) );
   }
   if ( !std::isfinite( request.compressibility ) || !std::isfinite( request.pH ) )
   {
      return invalid( QObject::tr( "Compressibility and pH must be numbers." ) );
   }
   if ( request.concentrations.size() != request.componentIDs.size() || comps.size() != request.componentIDs.size() )
   {
      return invalid( QObject::tr( "Each component needs one concentration." ) );
   }
   if ( QSet<QString>( request.componentIDs.begin(), request.componentIDs.end() ).size() != request.componentIDs.size() )
   {
      return invalid( QObject::tr( "A component is listed more than once." ) );
   }

   double density   = request.density;
   double viscosity = request.viscosity;

   if ( request.manual )
   {
      if ( !request.componentIDs.isEmpty() )
      {
         return invalid( QObject::tr( "A manual buffer has no components." ) );
      }
      if ( !std::isfinite( density ) || !std::isfinite( viscosity ) || density <= 0.0 || viscosity <= 0.0 )
      {
         return invalid( QObject::tr( "Density and viscosity must be positive numbers." ) );
      }
   }
   else
   {
      if ( request.componentIDs.isEmpty() )
      {
         return invalid( QObject::tr( "The buffer needs at least one component." ) );
      }
      for ( int ii = 0; ii < comps.size(); ii++ )
      {
         const double concen = request.concentrations[ ii ];
         if ( !std::isfinite( concen ) || concen <= 0.0 || !US_BufferCalc::concentrationInRange( comps[ ii ], concen ) )
         {
            return invalid( QObject::tr( "A concentration is out of range for its component." ) );
         }
      }
      density   = US_BufferCalc::density( comps, request.concentrations );
      viscosity = US_BufferCalc::viscosity( comps, request.concentrations );
   }

   buffer                 = US_Buffer();
   buffer.GUID            = request.guid;
   buffer.description     = request.description;
   buffer.compressibility = request.compressibility;
   buffer.pH              = request.pH;
   buffer.density         = density;
   buffer.viscosity       = viscosity;
   buffer.manual          = request.manual;
   buffer.component       = comps;
   buffer.componentIDs    = request.componentIDs;
   buffer.concentration   = request.concentrations;
   for ( int ii = 0; ii < buffer.component.size(); ii++ )
   {
      buffer.component[ ii ].componentID = request.componentIDs[ ii ];
   }

   result.status    = Created;
   result.density   = density;
   result.viscosity = viscosity;
   return result;
}

US_BufferCreate::Result US_BufferCreate::create( IUS_DB2* db, const Request& request )
{
   Result result;

   const QString refusal = checkAuthority( request.actorID, request.ownerID, request.isPrivate );
   if ( !refusal.isEmpty() )
   {
      result.status = NotPermitted;
      result.error  = refusal;
      return result;
   }

   QList<US_BufferComponent> comps;
   for ( const QString& id : request.componentIDs )
   {
      US_BufferComponent comp;
      comp.componentID = id;
      if ( !comp.getInfoFromDB( db ) )
      {
         result.status = ComponentNotFound;
         result.error  = QObject::tr( "A buffer component could not be read." );
         return result;
      }
      comps << comp;
   }

   US_Buffer buffer;
   result = prepare( request, comps, buffer );
   if ( result.status != Created )
   {
      return result;
   }

   int     bufferID = 0;
   QString error;
   result.status = insertBuffer( db, buffer, request.ownerID, request.isPrivate, bufferID, &error );
   if ( result.status != Created )
   {
      result.error = error;
      return result;
   }
   result.bufferID = bufferID;
   return result;
}

US_BufferCreate::Status US_BufferCreate::insertBuffer( IUS_DB2* db, const US_Buffer& buffer, int ownerID,
                                                       bool isPrivate, int& bufferID, QString* error )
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
   q << "get_bufferID" << buffer.GUID;
   db->query( q );
   int status = db->lastErrno();
   if ( status == IUS_DB2::OK )
   {
      return fail( QObject::tr( "A buffer with this GUID already exists." ), DuplicateGuid );
   }
   if ( status != IUS_DB2::NOROWS )
   {
      return fail( QObject::tr( "The buffer lookup failed." ), DbFailed );
   }

   US_DB2Transaction transaction( db );
   QString           transactionError;
   if ( !transaction.begin( transactionError ) )
   {
      return fail( QObject::tr( "The database transaction could not be started." ), DbFailed );
   }

   const auto abort = [&]( const QString& text )
   {
      QString rollbackError;
      QString message = text;
      if ( !transaction.rollback( rollbackError ) )
      {
         message += QObject::tr( " Rollback could not be confirmed." );
      }
      return fail( message, DbFailed );
   };

   q.clear();
   q << "new_buffer"
     << buffer.GUID
     << buffer.description
     << QString::number( buffer.compressibility, 'e', 4 )
     << QString::number( buffer.pH, 'f', 4 )
     << QString::number( buffer.density, 'f', 6 )
     << QString::number( buffer.viscosity, 'f', 5 )
     << US_Util::bool_string( buffer.manual )
     << ( isPrivate ? "1" : "0" )
     << QString::number( ownerID );
   db->statusQuery( q );
   if ( db->lastErrno() != IUS_DB2::OK )
   {
      return abort( QObject::tr( "The buffer could not be stored." ) );
   }

   const int newID = db->lastInsertID();
   for ( int ii = 0; ii < buffer.component.size(); ii++ )
   {
      q.clear();
      q << "add_buffer_component"
        << QString::number( newID )
        << buffer.component[ ii ].componentID
        << QString::number( buffer.concentration[ ii ], 'f', 5 );
      db->statusQuery( q );
      if ( db->lastErrno() != IUS_DB2::OK )
      {
         return abort( QObject::tr( "A buffer component could not be stored." ) );
      }
   }

   if ( !transaction.commit( transactionError ) )
   {
      return abort( QObject::tr( "The database commit failed." ) );
   }

   bufferID = newID;
   return Created;
}
