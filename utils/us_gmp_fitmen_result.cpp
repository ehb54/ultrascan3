//! \file us_gmp_fitmen_result.cpp
#include "us_gmp_fitmen_result.h"

#include <QJsonDocument>

namespace
{
struct Entry
{
      US_GmpFitmenOutcome outcome;
      const char*         text;
      int                 code;
};

const Entry entries[] = { { US_GmpFitmenOutcome::Completed, "completed", 0 },
                          { US_GmpFitmenOutcome::Busy, "busy", 2 },
                          { US_GmpFitmenOutcome::Conflict, "conflict", 3 },
                          { US_GmpFitmenOutcome::NotEligible, "not_eligible", 4 },
                          { US_GmpFitmenOutcome::Invalid, "invalid", 5 },
                          { US_GmpFitmenOutcome::Failed, "failed", 6 },
                          { US_GmpFitmenOutcome::OutcomeUnknown, "outcome_unknown", 7 } };
} // namespace

US_GmpFitmenResult US_GmpFitmenResult::make( US_GmpFitmenOutcome outcome,
                                             const QString&      reason,
                                             const QString&      message,
                                             const QJsonObject&  data )
{
   US_GmpFitmenResult r;
   r.outcome = outcome;
   r.reason  = reason;
   r.message = message;
   r.data    = data;
   return r;
}

QString US_GmpFitmenResult::outcomeText( US_GmpFitmenOutcome outcome )
{
   for ( const Entry& e : entries )
   {
      if ( e.outcome == outcome )
      {
         return e.text;
      }
   }
   return "failed";
}

int US_GmpFitmenResult::exitCode( US_GmpFitmenOutcome outcome )
{
   for ( const Entry& e : entries )
   {
      if ( e.outcome == outcome )
      {
         return e.code;
      }
   }
   return 6;
}

QByteArray US_GmpFitmenResult::toJson() const
{
   QJsonObject o = data;
   o.insert( "result", outcomeText( outcome ) );
   o.insert( "reason", reason );
   o.insert( "message", message );
   return QJsonDocument( o ).toJson( QJsonDocument::Compact );
}

bool US_GmpFitmenResult::fromJson( const QByteArray& json, US_GmpFitmenResult& result )
{
   const QJsonDocument doc = QJsonDocument::fromJson( json );
   if ( !doc.isObject() )
   {
      return false;
   }
   QJsonObject   o    = doc.object();
   const QString text = o.take( "result" ).toString();
   for ( const Entry& e : entries )
   {
      if ( text == e.text )
      {
         result.outcome = e.outcome;
         result.reason  = o.take( "reason" ).toString();
         result.message = o.take( "message" ).toString();
         result.data    = o;
         return true;
      }
   }
   return false;
}
