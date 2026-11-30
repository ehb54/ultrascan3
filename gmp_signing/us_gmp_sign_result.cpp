//! \file us_gmp_sign_result.cpp
#include "us_gmp_sign_result.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace
{
const US_GmpOutcome kOutcomes[] = { US_GmpOutcome::Completed, US_GmpOutcome::Busy,    US_GmpOutcome::Conflict,
                                    US_GmpOutcome::NotEligible, US_GmpOutcome::Invalid, US_GmpOutcome::Failed,
                                    US_GmpOutcome::OutcomeUnknown };
}

US_GmpSignResult US_GmpSignResult::make( US_GmpOutcome outcome, const QString& reason, const QString& message )
{
   US_GmpSignResult r;
   r.outcome = outcome;
   r.reason  = reason;
   r.message = message;
   return r;
}

QString US_GmpSignResult::outcomeText( US_GmpOutcome outcome )
{
   switch ( outcome )
   {
      case US_GmpOutcome::Completed: return "completed";
      case US_GmpOutcome::Busy: return "busy";
      case US_GmpOutcome::Conflict: return "conflict";
      case US_GmpOutcome::NotEligible: return "not_eligible";
      case US_GmpOutcome::Invalid: return "invalid";
      case US_GmpOutcome::Failed: return "failed";
      case US_GmpOutcome::OutcomeUnknown: return "outcome_unknown";
   }
   return "failed";
}

int US_GmpSignResult::exitCode( US_GmpOutcome outcome )
{
   switch ( outcome )
   {
      case US_GmpOutcome::Completed: return 0;
      case US_GmpOutcome::Busy: return 2;
      case US_GmpOutcome::Conflict: return 3;
      case US_GmpOutcome::NotEligible: return 4;
      case US_GmpOutcome::Invalid: return 5;
      case US_GmpOutcome::Failed: return 6;
      case US_GmpOutcome::OutcomeUnknown: return 7;
   }
   return 6;
}

QByteArray US_GmpSignResult::toJson() const
{
   QJsonObject o;
   o.insert( "result", outcomeText( outcome ) );
   o.insert( "reason", reason );
   o.insert( "message", message );
   o.insert( "signed_at", signedAt.isValid() ? QJsonValue( signedAt.toUTC().toString( "yyyy-MM-ddTHH:mm:ssZ" ) )
                                             : QJsonValue( QJsonValue::Null ) );
   o.insert( "all_signed", allSigned );
   o.insert( "next_signer_id", nextSignerID > 0 ? QJsonValue( nextSignerID ) : QJsonValue( QJsonValue::Null ) );
   if ( !toSign.isEmpty() )
   {
      o.insert( "to_sign", QJsonArray::fromStringList( toSign ) );
   }
   return QJsonDocument( o ).toJson( QJsonDocument::Compact );
}

bool US_GmpSignResult::fromJson( const QByteArray& json, US_GmpSignResult& result )
{
   const QJsonDocument doc = QJsonDocument::fromJson( json );
   if ( !doc.isObject() )
   {
      return false;
   }
   const QJsonObject o = doc.object();

   US_GmpSignResult r;
   bool             known = false;
   for ( US_GmpOutcome outcome : kOutcomes )
   {
      if ( o.value( "result" ).toString() == outcomeText( outcome ) )
      {
         r.outcome = outcome;
         known     = true;
      }
   }
   if ( !known || !o.value( "reason" ).isString() || !o.value( "message" ).isString() ||
        !o.value( "all_signed" ).isBool() )
   {
      return false;
   }
   r.reason    = o.value( "reason" ).toString();
   r.message   = o.value( "message" ).toString();
   r.allSigned = o.value( "all_signed" ).toBool();
   if ( o.value( "signed_at" ).isString() )
   {
      r.signedAt = QDateTime::fromString( o.value( "signed_at" ).toString(), Qt::ISODate ).toUTC();
      if ( !r.signedAt.isValid() )
      {
         return false;
      }
   }
   if ( o.value( "next_signer_id" ).isDouble() )
   {
      r.nextSignerID = o.value( "next_signer_id" ).toInt();
   }
   for ( const QJsonValue& v : o.value( "to_sign" ).toArray() )
   {
      r.toSign << v.toString();
   }
   result = r;
   return true;
}
