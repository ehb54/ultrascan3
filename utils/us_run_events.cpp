//! \file us_run_events.cpp
#include "us_run_events.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>

QString US_RunEvents::html( const QString& text )
{
   return text.toHtmlEscaped().replace( '%', "&#37;" );
}

US_RunEvents::Person US_RunEvents::person( const QString& entry )
{
   Person person;
   person.id   = entry.section( '.', 0, 0 ).simplified();
   person.name = entry.section( '.', 1 ).simplified();
   return person;
}

// "<action>, by <person>[; <reason>][; <time>]". The reason is free text and
// may hold semicolons, so the time is only taken from the end.
US_RunEvents::Event US_RunEvents::event( const QString& subject, const QString& entry )
{
   static const QRegularExpression time( "^(.*);\\s*(\\d{4}-\\d{2}-\\d{2} \\d{2}:\\d{2}:\\d{2})\\s*$",
                                         QRegularExpression::DotMatchesEverythingOption );
   Event                           event;
   event.subject = subject;
   event.reason  = "N/A";
   event.time    = "N/A";

   QString                       rest  = entry;
   const QRegularExpressionMatch match = time.match( entry );
   if ( match.hasMatch() )
   {
      rest       = match.captured( 1 );
      event.time = match.captured( 2 );
   }

   const QString by   = ", by";
   const int     name = int( rest.indexOf( by ) );
   if ( name < 0 )
   {
      event.action = rest.trimmed();
      return event;
   }
   event.action = rest.left( name ).trimmed();
   rest         = rest.mid( name + by.size() );

   const int reason = int( rest.indexOf( ';' ) );
   if ( reason < 0 )
   {
      event.person = rest.trimmed();
      return event;
   }
   event.person = rest.left( reason ).trimmed();
   event.reason = rest.mid( reason + 1 ).trimmed();
   return event;
}

QList<US_RunEvents::Event> US_RunEvents::events( const QString& json )
{
   const QJsonDocument document = QJsonDocument::fromJson( json.toUtf8() );
   const QJsonArray    entries  = document.isArray() ? document.array() : QJsonArray{ document.object() };
   QList<Event>        events;

   for ( const QJsonValue& value : entries )
   {
      const QJsonObject entry = value.toObject();
      for ( auto it = entry.constBegin(); it != entry.constEnd(); ++it )
      {
         events << event( it.key(), it.value().toString() );
      }
   }

   std::stable_sort( events.begin(), events.end(), []( const Event& a, const Event& b ) { return a.subject < b.subject; } );
   return events;
}

bool US_RunEvents::numberedLess( const QString& a, const QString& b )
{
   const auto isDigit = []( QChar c ) { return c >= QChar( '0' ) && c <= QChar( '9' ); };
   // The digits from position i without leading zeros; i moves past them
   const auto number  = [&isDigit]( const QString& text, int& i )
   {
      const int start = i;
      while ( i < text.size() && isDigit( text[i] ) )
      {
         ++i;
      }
      int first = start;
      while ( first < i - 1 && text[first] == QChar( '0' ) )
      {
         ++first;
      }
      return text.mid( first, i - first );
   };

   int i = 0;
   int j = 0;
   while ( i < a.size() && j < b.size() )
   {
      if ( isDigit( a[i] ) && isDigit( b[j] ) )
      {
         const QString x = number( a, i );
         const QString y = number( b, j );
         if ( x != y )
         {
            return x.size() != y.size() ? x.size() < y.size() : x < y;
         }
         continue;
      }
      const QChar x = a[i++].toCaseFolded();
      const QChar y = b[j++].toCaseFolded();
      if ( x != y )
      {
         return x < y;
      }
   }
   if ( i < a.size() || j < b.size() )
   {
      return j < b.size();
   }
   return a < b;
}
