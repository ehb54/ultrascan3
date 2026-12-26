//! \file us_gmp_analysis_progress.cpp
#include "us_gmp_analysis_progress.h"

#include "us_db2.h"
#include "us_gmp_fitmen_sql.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QPair>
#include <QSet>
#include <QStringList>

namespace
{
using Request  = US_GmpAnalysisProgress::Request;
using Snapshot = US_GmpAnalysisProgress::Snapshot;

const char* const requestColumns =
   "requestID, autoflowID, tripleName, status, statusMsg, nextWaitStatus, statusJson, currentGfacID, updateTime";

Request requestFrom( const QVariantList& r )
{
   using US_GmpFitmenSql::text;
   Request q;
   q.requestID      = r[0].toInt();
   q.autoflowID     = r[1].toInt();
   q.triple         = text( r[2] );
   q.status         = text( r[3] );
   q.statusMsg      = text( r[4] );
   q.nextWaitStatus = text( r[5] );
   q.statusJson     = text( r[6] );
   q.gfacID         = text( r[7] );
   q.updateTime     = text( r[8] );
   return q;
}

bool readRequests( IUS_DB2&            db,
                   const QString&      table,
                   const QString&      in,
                   const QString&      lock,
                   QMap<int, Request>& out,
                   QString&            error )
{
   QList<QVariantList> r;
   if ( !US_GmpFitmenSql::rows(
           db, QString( "SELECT %1 FROM %2 WHERE requestID IN (%3)%4" ).arg( requestColumns, table, in, lock ), 9, r, error ) )
   {
      return false;
   }
   for ( const QVariantList& row : r )
   {
      const Request q  = requestFrom( row );
      out[q.requestID] = q;
   }
   return true;
}

//! The parsed statusJson of one request.
struct Stages
{
      bool                           valid = false;
      QStringList                    toProcess;
      QJsonArray                     processed; //!< [{"name", "status", "gfac_id", "status_msg"}]
      QList<QPair<QString, QString>> ended;     //!< processed stages, name and status, as written
      QString                        submitted;
      QSet<QString>                  names;
};

QString jsonText( const QJsonValue& v )
{
   if ( v.isString() )
   {
      return v.toString();
   }
   if ( v.isDouble() )
   {
      return QString::number( v.toVariant().toLongLong() );
   }
   return QString();
}

Stages stagesOf( const QString& statusJson )
{
   Stages              s;
   const QJsonDocument doc = QJsonDocument::fromJson( statusJson.toUtf8() );
   if ( !doc.isObject() )
   {
      return s;
   }
   s.valid             = true;
   const QJsonObject o = doc.object();
   for ( const QJsonValue& v : o.value( "to_process" ).toArray() )
   {
      if ( v.isString() )
      {
         s.toProcess << v.toString();
         s.names.insert( v.toString() );
      }
   }
   for ( const QJsonValue& v : o.value( "processed" ).toArray() )
   {
      const QJsonObject p = v.toObject();
      for ( auto it = p.begin(); it != p.end(); ++it )
      {
         const QJsonObject d = it.value().toObject();
         s.processed.append( QJsonObject{ { "name", it.key() },
                                          { "status", jsonText( d.value( "status" ) ) },
                                          { "gfac_id", jsonText( d.value( "gfacID" ) ) },
                                          { "status_msg", jsonText( d.value( "statusMsg" ) ) } } );
         s.ended << qMakePair( it.key(), jsonText( d.value( "status" ) ) );
         s.names.insert( it.key() );
      }
   }
   s.submitted = jsonText( o.value( "submitted" ) );
   if ( !s.submitted.isEmpty() )
   {
      s.names.insert( s.submitted );
   }
   return s;
}

//! "failed" or "canceled" when the desktop shows a processed stage as failed or canceled, which ends
//! the triple for it (US_Analysis_auto::gui_update): only the stages it draws, the status written as
//! FAILED or failed, CANCELED or canceled, and a canceled FITMEN when the triple has a 2DSA_IT or 2DSA_MC stage.
QString desktopEnded( const Stages& s )
{
   static const QSet<QString> drawn{ "2DSA", "2DSA_FM", "2DSA_IT", "2DSA_MC", "PCSA" };
   const bool                 refined = s.names.contains( "2DSA_IT" ) || s.names.contains( "2DSA_MC" );
   QString                    ended;
   for ( const auto& stage : s.ended )
   {
      const bool canceled = stage.second == "CANCELED" || stage.second == "canceled";
      const bool failed   = stage.second == "FAILED" || stage.second == "failed";
      if ( drawn.contains( stage.first ) && failed )
      {
         return "failed";
      }
      if ( canceled && ( drawn.contains( stage.first ) || ( stage.first.contains( "FITMEN" ) && refined ) ) )
      {
         ended = "canceled";
      }
   }
   return ended;
}

QJsonObject blocker( const QString& reason, const QString& message, int requestID = 0 )
{
   QJsonObject b{ { "reason", reason }, { "message", message } };
   if ( requestID > 0 )
   {
      b.insert( "request_id", requestID );
   }
   return b;
}

//! Why the run is not one the server completes; empty when it is.
QString unsupported( const Snapshot& s )
{
   if ( s.gmpRun != "YES" )
   {
      return "The run is not a GMP run";
   }
   if ( s.devRecord != "NO" )
   {
      return "Protocol development runs are not supported";
   }
   if ( s.expType != "VELOCITY" )
   {
      return "Only velocity runs are supported";
   }
   if ( s.dataSource != "INSTRUMENT" )
   {
      return "Only instrument data is supported";
   }
   if ( !s.opticsFailedType.isEmpty() )
   {
      return "Runs with failed optics are not supported";
   }
   return QString();
}

QJsonObject requestJson( const Request& q )
{
   return QJsonObject{ { "request_id", q.requestID },   { "autoflow_id", q.autoflowID }, { "triple", q.triple },
                       { "status", q.status },          { "status_msg", q.statusMsg },   { "next_wait_status", q.nextWaitStatus },
                       { "status_json", q.statusJson }, { "gfac_id", q.gfacID },         { "update_time", q.updateTime } };
}

bool requestFromJson( const QJsonValue& v, Request& q )
{
   const QJsonObject o = v.toObject();
   if ( !v.isObject() || !o.value( "request_id" ).isDouble() )
   {
      return false;
   }
   q.requestID      = o.value( "request_id" ).toInt();
   q.autoflowID     = o.value( "autoflow_id" ).toInt();
   q.triple         = o.value( "triple" ).toString();
   q.status         = o.value( "status" ).toString();
   q.statusMsg      = o.value( "status_msg" ).toString();
   q.nextWaitStatus = o.value( "next_wait_status" ).toString();
   q.statusJson     = o.value( "status_json" ).toString();
   q.gfacID         = o.value( "gfac_id" ).toString();
   q.updateTime     = o.value( "update_time" ).toString();
   return true;
}
} // namespace

bool US_GmpAnalysisProgress::requestIDs( const QString& analysisIDs, QList<int>& ids, QString& error )
{
   ids.clear();
   if ( analysisIDs.trimmed().isEmpty() )
   {
      error = "The run has no analysis requests";
      return false;
   }
   QSet<int> seen;
   for ( const QString& part : analysisIDs.split( ',' ) )
   {
      bool      ok = false;
      const int id = part.trimmed().toInt( &ok );
      if ( !ok || id <= 0 || seen.contains( id ) )
      {
         error = "The run's analysis request list is not valid: " + analysisIDs;
         ids.clear();
         return false;
      }
      seen.insert( id );
      ids << id;
   }
   return true;
}

bool US_GmpAnalysisProgress::read( IUS_DB2& db, int autoflowID, Snapshot& s, QString& error )
{
   // One consistent view: a request the daemon moves between the reads is never seen in neither table.
   if ( !US_GmpFitmenSql::run( db, "START TRANSACTION WITH CONSISTENT SNAPSHOT, READ ONLY", error ) )
   {
      return false;
   }
   const bool ok = readIn( db, autoflowID, false, s, error );
   QString    ignored;
   US_GmpFitmenSql::run( db, "COMMIT", ignored );
   return ok;
}

bool US_GmpAnalysisProgress::readLocked( IUS_DB2& db, int autoflowID, Snapshot& s, QString& error )
{
   return readIn( db, autoflowID, true, s, error );
}

bool US_GmpAnalysisProgress::readIn( IUS_DB2& db, int autoflowID, bool locking, Snapshot& s, QString& error )
{
   using namespace US_GmpFitmenSql;
   s                        = Snapshot();
   const QString       lock = locking ? " LOCK IN SHARE MODE" : "";
   const auto          done = []( bool ok ) { return ok; };
   QList<QVariantList> r;
   if ( !rows( db,
               QString( "SELECT ID, status, failedID, analysisIDs, gmpRun, devRecord, expType, dataSource, "
                        "opticsFailedType FROM autoflow WHERE ID = %1%2" )
                  .arg( autoflowID )
                  .arg( locking ? " FOR UPDATE" : "" ),
               9,
               r,
               error ) )
   {
      return done( false );
   }
   if ( r.isEmpty() )
   {
      error = QString( "Run %1 does not exist" ).arg( autoflowID );
      return done( false );
   }
   s.autoflowID       = r[0][0].toInt();
   s.status           = text( r[0][1] );
   s.failedID         = text( r[0][2] );
   s.analysisIDs      = text( r[0][3] );
   s.gmpRun           = text( r[0][4] );
   s.devRecord        = text( r[0][5] );
   s.expType          = text( r[0][6] );
   s.dataSource       = text( r[0][7] );
   s.opticsFailedType = text( r[0][8] );

   QList<int> ids;
   QString    ignored;
   if ( !requestIDs( s.analysisIDs, ids, ignored ) )
   {
      return done( true ); // evaluate() reports it
   }
   QStringList in;
   for ( int id : ids )
   {
      in << QString::number( id );
   }
   const QString list = in.join( ',' );
   if ( !readRequests( db, "autoflowAnalysis", list, lock, s.live, error ) ||
        !readRequests( db, "autoflowAnalysisHistory", list, lock, s.history, error ) )
   {
      return done( false );
   }
   r.clear();
   if ( !rows(
           db,
           QString( "SELECT requestID, analysisFitmen FROM autoflowAnalysisStages WHERE requestID IN (%1)%2" ).arg( list, lock ),
           2,
           r,
           error ) )
   {
      return done( false );
   }
   for ( const QVariantList& row : r )
   {
      s.fitmen[row[0].toInt()] = text( row[1] );
   }
   return done( true );
}

QJsonObject US_GmpAnalysisProgress::evaluate( const Snapshot& s )
{
   QJsonArray    blockers;
   const QString why       = unsupported( s );
   const bool    supported = why.isEmpty();
   if ( !supported )
   {
      blockers.append( blocker( "unsupported", why ) );
   }
   if ( s.status != "ANALYSIS" )
   {
      blockers.append( blocker( "not_at_analysis", "The run is at " + s.status + ", not ANALYSIS" ) );
   }
   const QString failed = s.failedID.trimmed();
   if ( !failed.isEmpty() && failed != "0" )
   {
      blockers.append( blocker( "failed", "The run is marked failed (" + failed + ")" ) );
   }

   QList<int> ids;
   QString    idError;
   if ( !requestIDs( s.analysisIDs, ids, idError ) )
   {
      blockers.append( blocker( s.analysisIDs.trimmed().isEmpty() ? "no_requests" : "invalid_requests", idError ) );
   }

   QJsonArray triples;
   bool       desktopComplete = !ids.isEmpty();
   for ( int id : ids )
   {
      const bool    live    = s.live.contains( id );
      const bool    history = s.history.contains( id );
      const Request q       = live ? s.live[id] : s.history.value( id );
      QJsonObject   t{ { "request_id", id } };
      if ( !live && !history )
      {
         t.insert( "location", "missing" );
         t.insert( "state", "missing" );
         triples.append( t );
         blockers.append(
            blocker( "missing", QString( "Request %1 is in neither the analysis table nor its history" ).arg( id ), id ) );
         desktopComplete = false;
         continue;
      }
      const Stages st = stagesOf( q.statusJson );
      t.insert( "location", live ? "live" : "history" );
      t.insert( "triple", q.triple );
      t.insert( "status", q.status );
      t.insert( "status_msg", q.statusMsg );
      t.insert( "next_wait_status", q.nextWaitStatus );
      t.insert( "update_time", q.updateTime );
      t.insert( "stages",
                QJsonObject{ { "valid", st.valid },
                             { "to_process", QJsonArray::fromStringList( st.toProcess ) },
                             { "processed", st.processed },
                             { "submitted", st.submitted } } );

      QString state;
      if ( q.autoflowID != s.autoflowID )
      {
         state = "other_run";
         blockers.append(
            blocker( "other_run", QString( "Request %1 belongs to run %2, not this run" ).arg( id ).arg( q.autoflowID ), id ) );
      }
      else if ( !st.valid )
      {
         state = "invalid";
         blockers.append( blocker( "invalid_status", QString( "Request %1 has an unreadable stage status" ).arg( id ), id ) );
      }
      else if ( !live )
      {
         const QString h     = q.status.toLower();
         const bool    ended = h == "failed" || h == "error" || h == "canceled";
         state               = ended ? h : "complete";
         if ( ended )
         {
            // The desktop goes on with such a triple because a person is there to judge it.
            blockers.append(
               blocker( "request_failed", QString( "Request %1 (%2) ended as %3" ).arg( id ).arg( q.triple, h ), id ) );
         }
      }
      else
      {
         // As the desktop: an automatic fit already decided waits only for the daemon; a manual one waits for a person.
         const QString wait = q.nextWaitStatus.toLower();
         const bool    fit =
            ( st.submitted == "FITMEN" || ( st.submitted == "FITMEN_AUTO" && wait != "complete" && wait != "canceled" ) ) &&
            st.names.contains( "2DSA_FM" );
         const QString ended = desktopEnded( st );
         if ( !ended.isEmpty() )
         {
            state = ended;
         }
         else if ( fit )
         {
            state = "waiting_fit";
            t.insert( "fit",
                      QJsonObject{ { "kind", st.submitted == "FITMEN_AUTO" ? "automatic" : "manual" },
                                   { "claim", s.fitmen.value( id, "unknown" ) } } );
         }
         else
         {
            state = "running";
         }
         blockers.append( blocker( "in_progress", QString( "Request %1 (%2) is not finished" ).arg( id ).arg( q.triple ), id ) );
      }
      t.insert( "state", state );
      triples.append( t );
      // The desktop ends a triple by where its row is and its stages, not by the run it names.
      if ( !st.valid || ( live && desktopEnded( st ).isEmpty() ) )
      {
         desktopComplete = false;
      }
   }

   return QJsonObject{ { "autoflow_id", s.autoflowID }, { "run_status", s.status },
                       { "failed_id", s.failedID },     { "analysis_ids", s.analysisIDs },
                       { "supported", supported },      { "unsupported_reason", why },
                       { "triples", triples },          { "complete", blockers.isEmpty() },
                       { "blockers", blockers },        { "desktop_complete", desktopComplete } };
}

QJsonObject US_GmpAnalysisProgress::blockerWithout( const QJsonObject& progress, const QList<int>& without, QStringList& names )
{
   names.clear();
   QSet<int> left;
   int       complete = 0;
   for ( const QJsonValue& v : progress.value( "triples" ).toArray() )
   {
      const QJsonObject t     = v.toObject();
      const int         id    = t.value( "request_id" ).toInt();
      const QString     state = t.value( "state" ).toString();
      const bool        ended =
         t.value( "location" ).toString() == "history" && ( state == "failed" || state == "error" || state == "canceled" );
      if ( ended && without.contains( id ) )
      {
         left.insert( id );
         names << t.value( "triple" ).toString();
      }
      complete += state == "complete" ? 1 : 0;
   }
   for ( const QJsonValue& v : progress.value( "blockers" ).toArray() )
   {
      const QJsonObject b = v.toObject();
      if ( b.value( "reason" ).toString() != "request_failed" || !left.contains( b.value( "request_id" ).toInt() ) )
      {
         return b;
      }
   }
   for ( int id : without )
   {
      if ( !left.contains( id ) )
      {
         return blocker( "not_ended", QString( "Request %1 did not fail and was not canceled" ).arg( id ), id );
      }
   }
   if ( !left.isEmpty() && complete == 0 )
   {
      return blocker( "no_results", "No triple of the run has results to report" );
   }
   return QJsonObject();
}

QJsonObject US_GmpAnalysisProgress::toJson( const Snapshot& s )
{
   QJsonArray live, history;
   for ( const Request& q : s.live )
   {
      live.append( requestJson( q ) );
   }
   for ( const Request& q : s.history )
   {
      history.append( requestJson( q ) );
   }
   QJsonObject fitmen;
   for ( auto it = s.fitmen.begin(); it != s.fitmen.end(); ++it )
   {
      fitmen.insert( QString::number( it.key() ), it.value() );
   }
   return QJsonObject{ { "autoflow_id", s.autoflowID },
                       { "status", s.status },
                       { "failed_id", s.failedID },
                       { "analysis_ids", s.analysisIDs },
                       { "gmp_run", s.gmpRun },
                       { "dev_record", s.devRecord },
                       { "exp_type", s.expType },
                       { "data_source", s.dataSource },
                       { "optics_failed_type", s.opticsFailedType },
                       { "live", live },
                       { "history", history },
                       { "fitmen", fitmen } };
}

bool US_GmpAnalysisProgress::fromJson( const QJsonObject& o, Snapshot& s, QString& error )
{
   s = Snapshot();
   if ( !o.value( "autoflow_id" ).isDouble() )
   {
      error = "autoflow_id is required";
      return false;
   }
   s.autoflowID       = o.value( "autoflow_id" ).toInt();
   s.status           = o.value( "status" ).toString();
   s.failedID         = o.value( "failed_id" ).toString();
   s.analysisIDs      = o.value( "analysis_ids" ).toString();
   s.gmpRun           = o.value( "gmp_run" ).toString();
   s.devRecord        = o.value( "dev_record" ).toString();
   s.expType          = o.value( "exp_type" ).toString();
   s.dataSource       = o.value( "data_source" ).toString();
   s.opticsFailedType = o.value( "optics_failed_type" ).toString();
   for ( const char* table : { "live", "history" } )
   {
      for ( const QJsonValue& v : o.value( table ).toArray() )
      {
         Request q;
         if ( !requestFromJson( v, q ) )
         {
            error = QString( "a %1 row has no request_id" ).arg( table );
            return false;
         }
         ( QString( table ) == "live" ? s.live : s.history )[q.requestID] = q;
      }
   }
   const QJsonObject fitmen = o.value( "fitmen" ).toObject();
   for ( auto it = fitmen.begin(); it != fitmen.end(); ++it )
   {
      s.fitmen[it.key().toInt()] = it.value().toString();
   }
   return true;
}
