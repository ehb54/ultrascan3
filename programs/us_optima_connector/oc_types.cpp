//! \file oc_types.cpp
#include "oc_types.h"

#include <QRegularExpression>

namespace US_OptimaConnector
{
   OpKind kindFromString( const QString& kind )
   {
      if ( kind == "submit" )
         return OpKind::Submit;
      if ( kind == "stop" )
         return OpKind::Stop;
      if ( kind == "skip" )
         return OpKind::Skip;
      if ( kind == "handoff" )
         return OpKind::Handoff;
      return OpKind::Unknown;
   }

   QString kindToString( OpKind kind )
   {
      switch ( kind )
      {
         case OpKind::Submit:
            return "submit";
         case OpKind::Stop:
            return "stop";
         case OpKind::Skip:
            return "skip";
         case OpKind::Handoff:
            return "handoff";
         default:
            return "unknown";
      }
   }

   QString isoUtc( const QDateTime& when )
   {
      if ( !when.isValid() )
         return QString();
      return when.toUTC().toString( "yyyy-MM-ddTHH:mm:ssZ" );
   }

   QJsonObject Observation::toJson() const
   {
      QJsonObject obj;
      obj["observedAt"] = isoUtc( observedAt );
      obj["runId"]      = runId;
      obj["runStatus"]  = runStatus;
      obj["currentRun"] = currentRunId;
      obj["stage"]      = stage;
      obj["stages"]     = stages;
      obj["source"]     = source;
      return obj;
   }

   QString TripleScans::key() const
   {
      return QString( "%1/%2/%3" ).arg( cell ).arg( channel ).arg( wavelength );
   }

   QString TripleScans::sortKey() const
   {
      return QString( "%1 / %2 / %3" ).arg( cell ).arg( channel ).arg( wavelength );
   }

   QString SubmitOutcome::name( Status status )
   {
      switch ( status )
      {
         case Created: return "CREATED";
         case Found: return "FOUND";
         case NotFound: return "NOT_FOUND";
         case Ambiguous: return "AMBIGUOUS";
         case Rejected: return "REJECTED";
         case Unknown: break;
      }
      return "UNKNOWN";
   }

   bool validMarker( const QString& marker )
   {
      static const QRegularExpression rx( "^lims:[0-9a-f]{32}$" );
      return rx.match( marker ).hasMatch();
   }

   QString markerSuffix( const QString& marker )
   {
      return " [" + marker + "]";
   }
}
