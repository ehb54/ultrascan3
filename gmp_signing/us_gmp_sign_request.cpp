//! \file us_gmp_sign_request.cpp
#include "us_gmp_sign_request.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include <climits>

namespace
{
const char* const kKeys[] = { "operation_id", "report_id",           "autoflow_id",    "signer_person_id", "signer_guid",
                              "decision",     "comment",             "confirm_method", "confirmed_at",     "reviewed_pdf_sha256" };

bool isUuid( const QString& text )
{
   static const QRegularExpression uuid( "\\A[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}\\z" );
   return uuid.match( text ).hasMatch();
}

bool positiveId( const QJsonObject& in, const char* key, int& id, QString& error )
{
   const QJsonValue v = in.value( key );
   const double     d = v.toDouble( -1 );
   if ( !v.isDouble() || d < 1 || d > INT_MAX || d != static_cast< double >( static_cast< int >( d ) ) )
   {
      error = QString( "%1 is not a positive integer" ).arg( key );
      return false;
   }
   id = static_cast< int >( d );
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
} // namespace

QByteArray US_GmpSignRequest::canonicalJson( const US_GmpSigner& signer ) const
{
   QJsonObject o;
   o.insert( "report_id", reportID );
   o.insert( "autoflow_id", autoflowID );
   o.insert( "signer_person_id", signer.personID );
   o.insert( "signer_guid", signer.personGUID );
   o.insert( "decision", decision == US_GmpDecision::Approve ? "approve" : "reject" );
   o.insert( "comment", comment );
   o.insert( "reviewed_pdf_sha256", QString::fromLatin1( reviewedPdfSha256 ) );
   o.insert( "confirm_method", confirmMethod );
   o.insert( "confirmed_at", confirmedAt );
   // QJsonObject keeps its keys sorted, and Compact writes no whitespace.
   return QJsonDocument( o ).toJson( QJsonDocument::Compact );
}

QByteArray US_GmpSignRequest::requestSha256( const US_GmpSigner& signer ) const
{
   return QCryptographicHash::hash( canonicalJson( signer ), QCryptographicHash::Sha256 ).toHex();
}

bool US_GmpSignRequest::fromProgramInput( const QByteArray& input, US_GmpSignRequest& request, US_GmpSigner& signer,
                                          QString& error )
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
   const QJsonObject in = doc.object();

   QSet< QString > expected;
   for ( const char* key : kKeys )
   {
      expected.insert( key );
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

   US_GmpSignRequest r;
   US_GmpSigner      s;
   QString           operationID, decision, digest;
   if ( !text( in, "operation_id", operationID, error ) || !positiveId( in, "report_id", r.reportID, error ) ||
        !positiveId( in, "autoflow_id", r.autoflowID, error ) || !positiveId( in, "signer_person_id", s.personID, error ) ||
        !text( in, "signer_guid", s.personGUID, error ) || !text( in, "decision", decision, error ) ||
        !text( in, "comment", r.comment, error ) || !text( in, "reviewed_pdf_sha256", digest, error ) ||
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

   if ( !isUuid( s.personGUID ) )
   {
      error = "signer_guid is not a GUID";
      return false;
   }

   if ( decision == "approve" )
   {
      r.decision = US_GmpDecision::Approve;
   }
   else if ( decision == "reject" )
   {
      r.decision = US_GmpDecision::Reject;
   }
   else
   {
      error = "decision is neither approve nor reject";
      return false;
   }

   // A JSON escape can name a lone surrogate, which has no UTF-8 form.
   const QByteArray commentUtf8 = r.comment.toUtf8();
   if ( QString::fromUtf8( commentUtf8 ) != r.comment )
   {
      error = "comment is not valid Unicode text";
      return false;
   }
   if ( r.comment.contains( QChar( '\0' ) ) )
   {
      error = "comment contains a NUL character";
      return false;
   }
   if ( commentUtf8.size() > maxCommentBytes )
   {
      error = QString( "comment is longer than %1 bytes" ).arg( maxCommentBytes );
      return false;
   }

   static const QRegularExpression sha256( "\\A[0-9a-f]{64}\\z" );
   if ( !sha256.match( digest ).hasMatch() )
   {
      error = "reviewed_pdf_sha256 is not 64 lowercase hex characters";
      return false;
   }
   r.reviewedPdfSha256 = digest.toLatin1();

   static const QRegularExpression method( "\\A[a-z][a-z0-9_-]{0,31}\\z" );
   if ( !method.match( r.confirmMethod ).hasMatch() )
   {
      error = "confirm_method is not a method name";
      return false;
   }

   static const QRegularExpression utc( "\\A\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}Z\\z" );
   if ( !utc.match( r.confirmedAt ).hasMatch() ||
        !QDateTime::fromString( r.confirmedAt, Qt::ISODate ).isValid() )
   {
      error = "confirmed_at is not a UTC time such as 2026-11-27T15:04:05Z";
      return false;
   }

   request = r;
   signer  = s;
   return true;
}
