//! \file us_gmp_autoflow_request.cpp
#include "us_gmp_autoflow_request.h"
#include "us_gmp_analysis_progress.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

QStringList US_GmpAutoflowRequest::commands()
{
   return QStringList{ "import-prepare",  "import-save",  "edit-prepare",    "edit-save",
                       "analysis-status", "analysis-fit", "analysis-cancel", "analysis-complete" };
}

bool US_GmpAutoflowRequest::fromJson( const QString&         command,
                                      const QByteArray&      json,
                                      US_GmpAutoflowRequest& request,
                                      QString&               error )
{
   request = US_GmpAutoflowRequest();
   if ( !commands().contains( command ) )
   {
      error = "unknown command " + command;
      return false;
   }
   request.command = command;
   QJsonParseError     parse;
   const QJsonDocument doc = QJsonDocument::fromJson( json, &parse );
   if ( parse.error != QJsonParseError::NoError || !doc.isObject() )
   {
      error = "the request is not a JSON object";
      return false;
   }
   const QJsonObject o        = doc.object();
   const bool        save     = command.endsWith( "-save" );
   const bool        import   = command.startsWith( "import" );
   const bool        status   = command == "analysis-status";
   const bool        complete = command == "analysis-complete";
   const bool        fit      = command == "analysis-fit";
   const bool        cancel   = command == "analysis-cancel";

   QSet<QString>     known{ "autoflow_id", "actor_person_id", "actor_guid" };
   if ( save )
   {
      known += QSet<QString>{ "operation_id", "version", "comment" };
   }
   else if ( complete )
   {
      known += QSet<QString>{ "operation_id", "analysis_ids", "without", "comment" };
   }
   else if ( cancel )
   {
      known += QSet<QString>{ "operation_id", "request_id", "comment" };
   }
   else if ( fit )
   {
      known += QSet<QString>{ "operation_id", "request_id" };
   }
   else if ( !status )
   {
      known += QSet<QString>{ "scan_view" };
   }
   if ( import )
   {
      known += QSet<QString>{ "reference_center", "drop_channels", "drop_comment" };
   }
   else if ( !status && !complete && !fit && !cancel )
   {
      known += QSet<QString>{ "triples" };
   }
   for ( const QString& key : o.keys() )
   {
      if ( !known.contains( key ) )
      {
         error = "unknown field " + key;
         return false;
      }
   }

   const QJsonValue view = o.value( "scan_view" );
   if ( !view.isUndefined() )
   {
      const QJsonObject v  = view.toObject();
      const auto        in = [&]( const char* key, int& out )
      {
         const QJsonValue n = v.value( key );
         if ( n.isUndefined() )
         {
            return true;
         }
         if ( !n.isDouble() || n.toDouble() != double( n.toInt() ) || n.toInt() < 2 || n.toInt() > 100000 )
         {
            return false;
         }
         out = n.toInt();
         return true;
      };
      bool known_keys = view.isObject();
      for ( const QString& key : v.keys() )
      {
         known_keys = known_keys && ( key == "max_scans" || key == "max_points" );
      }
      if ( !known_keys || !in( "max_scans", request.scanView.maxScans ) || !in( "max_points", request.scanView.maxPoints ) )
      {
         error = "scan_view must be {\"max_scans\", \"max_points\"}, each a whole number from 2 to 100000";
         return false;
      }
   }

   const auto positive = [&]( const char* key, int& out )
   {
      const QJsonValue v = o.value( key );
      if ( !v.isDouble() || v.toDouble() != double( v.toInt() ) || v.toInt() <= 0 )
      {
         error = QString( key ) + " must be a positive integer";
         return false;
      }
      out = v.toInt();
      return true;
   };
   if ( !positive( "autoflow_id", request.autoflowID ) || !positive( "actor_person_id", request.actor.personID ) )
   {
      return false;
   }
   static const QRegularExpression guid( "^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$" );
   request.actor.personGUID = o.value( "actor_guid" ).toString();
   if ( !guid.match( request.actor.personGUID ).hasMatch() )
   {
      error = "actor_guid must be a GUID";
      return false;
   }

   const auto comment = [&]()
   {
      request.comment = o.value( "comment" ).toString();
      if ( request.comment.trimmed().isEmpty() || request.comment.size() > 2000 )
      {
         error = "comment is required, at most 2000 characters";
         return false;
      }
      return true;
   };
   if ( save )
   {
      request.operationID = QUuid( o.value( "operation_id" ).toString() );
      if ( request.operationID.isNull() )
      {
         error = "operation_id must be a UUID";
         return false;
      }
      request.version = o.value( "version" ).toString().toLatin1();
      if ( !QRegularExpression( "^[0-9a-f]{64}$" ).match( QString::fromLatin1( request.version ) ).hasMatch() )
      {
         error = "version must be the version a prepare returned";
         return false;
      }
      if ( !comment() )
      {
         return false;
      }
   }

   if ( fit || cancel )
   {
      request.operationID = QUuid( o.value( "operation_id" ).toString() );
      if ( request.operationID.isNull() )
      {
         error = "operation_id must be a UUID";
         return false;
      }
      return positive( "request_id", request.requestID ) && ( fit || comment() );
   }
   if ( complete )
   {
      request.operationID = QUuid( o.value( "operation_id" ).toString() );
      if ( request.operationID.isNull() )
      {
         error = "operation_id must be a UUID";
         return false;
      }
      request.analysisIDs = o.value( "analysis_ids" ).toString();
      QList<int> ids;
      QString    why;
      if ( !o.value( "analysis_ids" ).isString() || !US_GmpAnalysisProgress::requestIDs( request.analysisIDs, ids, why ) )
      {
         error = "analysis_ids must be the run's request IDs as analysis-status reported them";
         return false;
      }
      const QJsonValue without = o.value( "without" );
      if ( !without.isUndefined() )
      {
         bool listed = without.isArray() && !without.toArray().isEmpty();
         for ( const QJsonValue& v : without.toArray() )
         {
            listed = listed && v.isDouble() && v.toDouble() == double( v.toInt() ) && ids.contains( v.toInt() ) &&
                     !request.without.contains( v.toInt() );
            request.without << v.toInt();
         }
         if ( !listed )
         {
            error = "without must be an array of distinct request IDs from analysis_ids";
            return false;
         }
         if ( !comment() )
         {
            return false;
         }
      }
      else if ( o.contains( "comment" ) )
      {
         error = "comment is the reason for without";
         return false;
      }
   }
   if ( status || complete )
   {
      return true;
   }
   if ( import )
   {
      if ( o.contains( "reference_center" ) )
      {
         const QJsonValue v = o.value( "reference_center" );
         if ( !v.isDouble() || v.toDouble() < 5.0 || v.toDouble() > 7.5 )
         {
            error = "reference_center must be a radius between 5.0 and 7.5 cm";
            return false;
         }
         request.import.hasReferenceCenter = true;
         request.import.referenceCenter    = v.toDouble();
      }
      const QJsonValue drops = o.value( "drop_channels" );
      if ( !drops.isUndefined() && !drops.isArray() )
      {
         error = "drop_channels must be an array of channels such as \"2 / B\" or, in a combined run, \"RI:2 / B\"";
         return false;
      }
      for ( const QJsonValue& v : drops.toArray() )
      {
         if ( !v.isString() || !QRegularExpression( "^((IP|RI):)?\\d+ / [A-H]$" ).match( v.toString() ).hasMatch() )
         {
            error = "drop_channels must be an array of channels such as \"2 / B\" or, in a combined run, \"RI:2 / B\"";
            return false;
         }
         request.import.dropChannels << v.toString();
      }
      request.import.dropComment = o.value( "drop_comment" ).toString();
   }
   else
   {
      const QJsonValue triples = o.value( "triples" );
      if ( !triples.isUndefined() && !triples.isObject() )
      {
         error = "triples must map a triple such as \"2.A.280\" to {\"meniscus\", \"data_left\", \"data_right\", "
                 "\"excluded_scans\", \"reason\"}";
         return false;
      }
      const QJsonObject t = triples.toObject();
      for ( auto it = t.constBegin(); it != t.constEnd(); ++it )
      {
         const QJsonObject e = it.value().toObject();
         for ( const QString& key : e.keys() )
         {
            if ( !QStringList{ "meniscus", "data_left", "data_right", "excluded_scans", "reason" }.contains( key ) )
            {
               error = "unknown field " + it.key() + "." + key;
               return false;
            }
         }
         if ( !e.value( "reason" ).isUndefined() && !e.value( "reason" ).isString() )
         {
            error = "reason must be text";
            return false;
         }
         US_GmpEditCalc::Change c;
         const auto             radius = [&]( const char* key, double low, double high, bool& has, double& out )
         {
            const QJsonValue v = e.value( key );
            has                = !v.isUndefined();
            out                = v.toDouble();
            return !has || ( v.isDouble() && out >= low && out <= high );
         };
         if ( !QRegularExpression( "^\\d+\\.[A-H]\\.\\d+$" ).match( it.key() ).hasMatch() ||
              !radius( "meniscus", 5.0, 7.5, c.hasMeniscus, c.meniscus ) )
         {
            error = "triples must map a triple such as \"2.A.280\" to a meniscus between 5.0 and 7.5 cm";
            return false;
         }
         if ( !radius( "data_left", 5.0, 8.0, c.hasRangeLeft, c.rangeLeft ) ||
              !radius( "data_right", 5.0, 8.0, c.hasRangeRight, c.rangeRight ) )
         {
            error = "data_left and data_right must be radii between 5.0 and 8.0 cm";
            return false;
         }
         const QJsonValue scans = e.value( "excluded_scans" );
         c.hasExcludes          = !scans.isUndefined();
         bool whole             = !c.hasExcludes || ( scans.isArray() && scans.toArray().size() <= 100000 );
         for ( const QJsonValue& v : scans.toArray() )
         {
            whole = whole && v.isDouble() && v.toDouble() == double( v.toInt() ) && v.toInt() >= 0;
            c.excludes << v.toInt();
         }
         if ( !whole )
         {
            error = "excluded_scans must be an array of scan indexes, from 0";
            return false;
         }
         if ( !c.hasMeniscus && !c.hasRangeLeft && !c.hasRangeRight && !c.hasExcludes )
         {
            error = it.key() + " names no change";
            return false;
         }
         request.edit.changes[it.key()] = c;
         request.edit.reasons[it.key()] = e.value( "reason" ).toString();
      }
   }
   return true;
}
