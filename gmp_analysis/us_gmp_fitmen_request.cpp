//! \file us_gmp_fitmen_request.cpp
#include "us_gmp_fitmen_request.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <cmath>

namespace
{
bool positiveInt( const QJsonValue& v, int& out )
{
   if ( !v.isDouble() )
   {
      return false;
   }
   const double d = v.toDouble();
   if ( d < 1 || d > 2147483647.0 || std::floor( d ) != d )
   {
      return false;
   }
   out = static_cast<int>( d );
   return true;
}

bool common( const QJsonObject& o, US_GmpFitmenProgramRequest& r, QString& error )
{
   static const QRegularExpression guid( "\\A[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\\z" );
   if ( !positiveInt( o.value( "request_id" ), r.requestID ) )
   {
      error = "request_id must be a positive integer";
      return false;
   }
   if ( !positiveInt( o.value( "actor_person_id" ), r.actor.personID ) )
   {
      error = "actor_person_id must be a positive integer";
      return false;
   }
   r.actor.personGUID = o.value( "actor_guid" ).toString();
   if ( !guid.match( r.actor.personGUID ).hasMatch() )
   {
      error = "actor_guid must be a GUID";
      return false;
   }
   const QJsonValue settings = o.value( "settings" );
   if ( !settings.isUndefined() && !settings.isNull() )
   {
      if ( !settings.isObject() )
      {
         error = "settings must be an object";
         return false;
      }
      const QJsonValue order = settings.toObject().value( "order" );
      if ( !order.isUndefined() && !positiveInt( order, r.settings.order ) )
      {
         error = "settings.order must be a positive integer";
         return false;
      }
   }
   return true;
}

QJsonObject object( const QByteArray& json, bool& ok )
{
   QJsonParseError     e;
   const QJsonDocument doc = QJsonDocument::fromJson( json, &e );
   ok                      = e.error == QJsonParseError::NoError && doc.isObject();
   return doc.object();
}
} // namespace

bool US_GmpFitmenProgramRequest::previewFromJson( const QByteArray& json, US_GmpFitmenProgramRequest& r,
                                                  QString& error )
{
   r = US_GmpFitmenProgramRequest();
   bool              ok;
   const QJsonObject o = object( json, ok );
   if ( !ok )
   {
      error = "the request is not a JSON object";
      return false;
   }
   return common( o, r, error );
}

bool US_GmpFitmenProgramRequest::applyFromJson( const QByteArray& json, US_GmpFitmenProgramRequest& r, QString& error )
{
   r = US_GmpFitmenProgramRequest();
   bool              ok;
   const QJsonObject o = object( json, ok );
   if ( !ok )
   {
      error = "the request is not a JSON object";
      return false;
   }
   if ( !common( o, r, error ) )
   {
      return false;
   }
   r.operationID = QUuid( o.value( "operation_id" ).toString() );
   if ( r.operationID.isNull() )
   {
      error = "operation_id must be a UUID";
      return false;
   }
   r.version = o.value( "version" ).toString().toLatin1();
   if ( !QRegularExpression( "\\A[0-9a-f]{64}\\z" ).match( QString::fromLatin1( r.version ) ).hasMatch() )
   {
      error = "version must be the preview's version";
      return false;
   }
   const QJsonValue selection = o.value( "selection" );
   if ( !selection.isObject() )
   {
      error = "selection must be an object";
      return false;
   }
   const QJsonObject s = selection.toObject();
   for ( const QString& key : s.keys() )
   {
      if ( key != "meniscus" && key != "bottom" )
      {
         error = "selection has an unknown field: " + key;
         return false;
      }
   }
   const QJsonValue m = s.value( "meniscus" );
   const QJsonValue b = s.value( "bottom" );
   if ( !m.isDouble() || ( !b.isUndefined() && !b.isNull() && !b.isDouble() ) )
   {
      error = "selection.meniscus and selection.bottom must be numbers";
      return false;
   }
   r.choice.hasMeniscus = true;
   r.choice.meniscus    = m.toDouble();
   r.choice.hasBottom   = b.isDouble();
   r.choice.bottom      = b.toDouble();
   return true;
}
