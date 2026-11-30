//! \file us_gmp_assign_request.cpp
#include "us_gmp_assign_request.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include <climits>

namespace
{
const char* const kKeys[] = { "operation_id", "autoflow_id", "admin_person_id", "admin_guid",     "expected_version",
                              "operators",    "reviewers",   "approvers",       "confirm_method", "confirmed_at" };

bool isUuid( const QString& text )
{
   static const QRegularExpression uuid( "\\A[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}\\z" );
   return uuid.match( text ).hasMatch();
}

bool positive( const QJsonValue& v, int& id )
{
   const double d = v.toDouble( -1 );
   if ( !v.isDouble() || d < 1 || d > INT_MAX || d != static_cast< double >( static_cast< int >( d ) ) )
   {
      return false;
   }
   id = static_cast< int >( d );
   return true;
}

bool positiveId( const QJsonObject& in, const char* key, int& id, QString& error )
{
   if ( !positive( in.value( key ), id ) )
   {
      error = QString( "%1 is not a positive integer" ).arg( key );
      return false;
   }
   return true;
}

bool text( const QJsonObject& in, const char* key, QString& value, QString& error )
{
   const QJsonValue v = in.value( key );
   if ( !v.isString() )
   {
      error = QString( "%1 is not a string" ).arg( key );
      return false;
   }
   value = v.toString();
   return true;
}

bool role( const QJsonObject& in, const char* key, std::optional< QList< int > >& out, QString& error )
{
   const QJsonValue v = in.value( key );
   if ( v.isNull() )
   {
      out.reset();
      return true;
   }
   if ( !v.isArray() || v.toArray().isEmpty() )
   {
      error = QString( "%1 is neither null nor a non-empty array" ).arg( key );
      return false;
   }
   QList< int > ids;
   for ( const QJsonValue& e : v.toArray() )
   {
      int id = 0;
      if ( !positive( e, id ) )
      {
         error = QString( "%1 holds something other than a positive person ID" ).arg( key );
         return false;
      }
      ids << id;
   }
   out = ids;
   return true;
}

QJsonValue roleJson( const std::optional< QList< int > >& ids )
{
   if ( !ids )
   {
      return QJsonValue( QJsonValue::Null );
   }
   QJsonArray a;
   for ( int id : *ids )
   {
      a.append( id );
   }
   return a;
}

bool oneObject( const QByteArray& input, QJsonObject& out, QString& error )
{
   // Qt replaces malformed UTF-8 as it decodes, so a decode that does not
   // encode back to the same bytes was not valid UTF-8.
   if ( QString::fromUtf8( input ).toUtf8() != input )
   {
      error = "the input is not valid UTF-8";
      return false;
   }
   QJsonParseError     parseError;
   const QJsonDocument doc = QJsonDocument::fromJson( input, &parseError );
   if ( parseError.error != QJsonParseError::NoError || !doc.isObject() )
   {
      error = "the input is not one JSON object";
      return false;
   }
   out = doc.object();
   return true;
}

bool exactKeys( const QJsonObject& in, const QSet< QString >& expected, QString& error )
{
   for ( const QString& key : expected )
   {
      if ( !in.contains( key ) )
      {
         error = QString( "%1 is missing" ).arg( key );
         return false;
      }
   }
   for ( const QString& key : in.keys() )
   {
      if ( !expected.contains( key ) )
      {
         error = QString( "%1 is not a request field" ).arg( key );
         return false;
      }
   }
   return true;
}
} // namespace

QByteArray US_GmpAssignRequest::canonicalJson() const
{
   QJsonObject o;
   o.insert( "autoflow_id", autoflowID );
   o.insert( "admin_person_id", admin.personID );
   o.insert( "admin_guid", admin.personGUID );
   o.insert( "expected_version", QString::fromLatin1( expectedVersion ) );
   o.insert( "operators", roleJson( operators ) );
   o.insert( "reviewers", roleJson( reviewers ) );
   o.insert( "approvers", roleJson( approvers ) );
   o.insert( "confirm_method", confirmMethod );
   o.insert( "confirmed_at", confirmedAt );
   return QJsonDocument( o ).toJson( QJsonDocument::Compact );
}

QByteArray US_GmpAssignRequest::requestSha256() const
{
   return QCryptographicHash::hash( canonicalJson(), QCryptographicHash::Sha256 ).toHex();
}

bool US_GmpAssignRequest::fromProgramInput( const QByteArray& input, US_GmpAssignRequest& request, QString& error )
{
   QJsonObject in;
   if ( !oneObject( input, in, error ) )
   {
      return false;
   }
   QSet< QString > expected;
   for ( const char* key : kKeys )
   {
      expected.insert( key );
   }
   if ( !exactKeys( in, expected, error ) )
   {
      return false;
   }

   US_GmpAssignRequest r;
   QString             operationID, version;
   if ( !text( in, "operation_id", operationID, error ) || !positiveId( in, "autoflow_id", r.autoflowID, error ) ||
        !positiveId( in, "admin_person_id", r.admin.personID, error ) || !text( in, "admin_guid", r.admin.personGUID, error ) ||
        !text( in, "expected_version", version, error ) || !role( in, "operators", r.operators, error ) ||
        !role( in, "reviewers", r.reviewers, error ) || !role( in, "approvers", r.approvers, error ) ||
        !text( in, "confirm_method", r.confirmMethod, error ) || !text( in, "confirmed_at", r.confirmedAt, error ) )
   {
      return false;
   }
   if ( !isUuid( operationID ) )
   {
      error = "operation_id is not a UUID";
      return false;
   }
   r.operationID = QUuid( operationID );
   if ( !isUuid( r.admin.personGUID ) )
   {
      error = "admin_guid is not a GUID";
      return false;
   }
   static const QRegularExpression sha256( "\\A[0-9a-f]{64}\\z" );
   if ( !sha256.match( version ).hasMatch() )
   {
      error = "expected_version is not 64 lowercase hex characters";
      return false;
   }
   r.expectedVersion = version.toLatin1();
   static const QRegularExpression method( "\\A[a-z][a-z0-9_-]{0,31}\\z" );
   if ( !method.match( r.confirmMethod ).hasMatch() )
   {
      error = "confirm_method is not a method name";
      return false;
   }
   static const QRegularExpression utc( "\\A\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}Z\\z" );
   if ( !utc.match( r.confirmedAt ).hasMatch() || !QDateTime::fromString( r.confirmedAt, Qt::ISODate ).isValid() )
   {
      error = "confirmed_at is not a UTC time such as 2026-11-27T15:04:05Z";
      return false;
   }
   request = r;
   return true;
}

bool US_GmpAssignRequest::autoflowFromProgramInput( const QByteArray& input, int& autoflowID, QString& error )
{
   QJsonObject in;
   return oneObject( input, in, error ) && exactKeys( in, { "autoflow_id" }, error ) &&
          positiveId( in, "autoflow_id", autoflowID, error );
}
