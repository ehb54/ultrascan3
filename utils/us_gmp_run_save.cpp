//! \file us_gmp_run_save.cpp
#include "us_gmp_run_save.h"
#include "us_capability.h"
#include "us_settings.h"
#include "us_util.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

US_GmpRunSave::Mode US_GmpRunSave::modeFromCapabilities( bool                    queried,
                                                         const QString&          outcome,
                                                         const QList<Operation>& operations,
                                                         const QString&          operation )
{
   return queried && US_Capability::offers( outcome, operations, { Operation( operation, contractVersion ) } ) ? Atomic : Legacy;
}

US_GmpRunSave::Mode US_GmpRunSave::chooseMode( IUS_DB2* db, const QString& operation )
{
   return US_Capability::query( db, "gmp_run_capabilities", { Operation( operation, contractVersion ) } ) ? Atomic : Legacy;
}

namespace
{
const QString kHistoryID = QStringLiteral( "history_id" );

QJsonValue    textOrNull( const QString& text, bool isNull )
{
   return isNull ? QJsonValue( QJsonValue::Null ) : QJsonValue( text );
}

QString compact( const QJsonObject& object )
{
   return QString::fromUtf8( QJsonDocument( object ).toJson( QJsonDocument::Compact ) );
}

int number( const QMap<QString, QString>& details, const QString& key )
{
   return details.value( key ).toInt();
}

QJsonValue idOrNull( int id )
{
   return id > 0 ? QJsonValue( id ) : QJsonValue( QJsonValue::Null );
}

US_GmpRunSave::Result failed( const QString& step, IUS_DB2* db, int status )
{
   US_GmpRunSave::Result result;
   result.outcome      = "STEP_FAILED";
   result.step         = step;
   const QString error = db->lastError();
   result.detail       = error.isEmpty() ? QObject::tr( "status %1" ).arg( status ) : error;
   return result;
}

// Runs a procedure that answers with a status; false, with the result filled, when it is not OK
bool runStep( IUS_DB2* db, const QStringList& call, US_GmpRunSave::Result& result, const QList<int>& tolerated = QList<int>() )
{
   const int status = db->statusQuery( call );
   if ( status == IUS_DB2::OK || tolerated.contains( status ) )
   {
      return true;
   }
   result = failed( call.value( 0 ), db, status );
   return false;
}

// Runs a function that answers with a new record's ID
bool runFunction( IUS_DB2* db, const QStringList& call, int& id, US_GmpRunSave::Result& result )
{
   id = db->functionQuery( call );
   if ( id > 0 )
   {
      return true;
   }
   result = failed( call.value( 0 ), db, id );
   return false;
}
} // namespace

QString US_GmpRunSave::KeyMemory::keyFor( const QString& payload )
{
   const QByteArray now = QCryptographicHash::hash( payload.toUtf8(), QCryptographicHash::Sha256 );
   if ( key.isEmpty() || now != digest )
   {
      key    = US_Util::new_guid();
      digest = now;
   }
   return key;
}

QString US_GmpRunSave::keyPayload( const CreateRequest& request )
{
   CreateRequest stable = request;
   stable.review.log.clear();
   return createPayload( stable );
}

US_GmpRunSave::CreateRequest US_GmpRunSave::requestFor( Variant variant, const QMap<QString, QString>& details )
{
   CreateRequest request;
   request.variant = variant;
   request.details = details;
   if ( variant == ProtDev )
   {
      request.historyID = details.value( "autoflowID" ).toInt();
   }
   return request;
}

void US_GmpRunSave::recordResult( const Result& result, QMap<QString, QString>& details )
{
   if ( !result.stored() )
   {
      return;
   }
   details["autoflowID"] = QString::number( result.autoflowID );
   if ( result.reviewID > 0 )
   {
      details["gmpReviewID"] = QString::number( result.reviewID );
   }
   if ( result.statusID > 0 )
   {
      details["statusID"] = QString::number( result.statusID );
   }
}

QString US_GmpRunSave::createPayload( const CreateRequest& request )
{
   const QMap<QString, QString>& d = request.details;

   QJsonObject                   run;
   run["protname"]     = d.value( "protocolName" );
   run["cellchnum"]    = d.value( "CellChNumber" );
   run["triplenum"]    = d.value( "TripleNumber" );
   run["duration"]     = number( d, "duration" );
   run["runname"]      = d.value( "experimentName" );
   run["invid"]        = number( d, "invID_passed" );
   run["label"]        = d.value( "label" );
   run["aprofileguid"] = d.value( "aprofileguid" );
   run["operatorid"]   = number( d, "operatorID" );
   run["exptype"]      = d.value( "expType" );
   run["optimaname"]   = d.value( "OptimaName" );

   QString variant = "instrument";
   if ( request.variant == DataDisk )
   {
      variant           = "datadisk";
      run["gmprun"]     = d.value( "gmpRun" );
      run["datapath"]   = d.value( "dataPath" );
      run["datasource"] = d.value( "dataSource" );
   }
   else if ( request.variant == ProtDev )
   {
      variant                = "protdev";
      run["expid"]           = number( d, "experimentId" );
      run["datapath"]        = d.value( "dataPath" );
      run["datasource"]      = d.value( "dataSource" );
      run["status"]          = d.value( "status" );
      run["filenameprotdev"] = d.value( "filenameProtDevDataDisk" );
   }
   else
   {
      run["expid"]  = number( d, "experimentId" );
      run["gmprun"] = d.value( "gmpRun" );
   }

   QJsonObject review;
   review["name"]      = request.review.name;
   review["operators"] = request.review.operators;
   review["reviewers"] = request.review.reviewers;
   review["approvers"] = request.review.approvers;
   review["smes"]      = request.review.smes;
   review["log"]       = request.review.log;

   QJsonObject payload;
   payload["variant"]     = variant;
   payload["run"]         = run;
   payload["review"]      = request.hasReview ? QJsonValue( review ) : QJsonValue( QJsonValue::Null );
   payload["status_json"] = textOrNull( request.statusJson, !request.hasReview );
   payload["abde_etype"]  = textOrNull( request.abdeType, !request.hasReview || request.abdeType.isEmpty() );
   payload[kHistoryID]    = request.variant == ProtDev ? QJsonValue( request.historyID ) : QJsonValue( QJsonValue::Null );
   return compact( payload );
}

QString US_GmpRunSave::resetPayload( const ResetRequest& request )
{
   QJsonArray analyses;
   for ( int id : request.analysisIDs )
   {
      analyses.append( id );
   }
   QJsonArray reports;
   for ( int id : request.reportIDs )
   {
      reports.append( id );
   }

   QJsonObject payload;
   payload["autoflow_id"]     = request.autoflowID;
   payload["intensity_id"]    = idOrNull( request.intensityID );
   payload["status_id"]       = idOrNull( request.statusID );
   payload["failed_id"]       = idOrNull( request.failedID );
   payload["analysis_ids"]    = analyses;
   payload["report_ids"]      = reports;
   payload["expected_status"] = textOrNull( request.expectedStatus, request.expectedStatus.isEmpty() );
   return compact( payload );
}

namespace
{
// Reads the one outcome row of a save procedure into a result; the columns after the outcome are read by the caller
bool readOutcome( IUS_DB2* db, US_GmpRunSave::Result& result )
{
   if ( db->lastErrno() != IUS_DB2::OK )
   {
      result.outcome = "DB_ERROR";
      result.detail  = db->lastError();
      return false;
   }
   if ( !db->next() )
   {
      result.outcome = "NO_RESULT";
      result.detail  = QObject::tr( "the call returned no outcome" );
      return false;
   }
   result.outcome = db->value( 0 ).toString();
   return true;
}
} // namespace

US_GmpRunSave::Result US_GmpRunSave::createAtomic( IUS_DB2* db, const CreateRequest& request, const QString& requestKey )
{
   Result result;
   result.atomic = true;

   QStringList call;
   call << createOperation << QString::number( contractVersion ) << ( requestKey.isEmpty() ? US_Util::new_guid() : requestKey )
        << createPayload( request );
   db->resultQuery( call );

   if ( !readOutcome( db, result ) )
   {
      return result;
   }
   result.autoflowID = db->value( 1 ).toInt();
   result.reviewID   = db->value( 2 ).toInt();
   result.statusID   = db->value( 3 ).toInt();
   return result;
}

US_GmpRunSave::Result US_GmpRunSave::resetAtomic( IUS_DB2* db, const ResetRequest& request, const QString& requestKey )
{
   Result result;
   result.atomic = true;

   QStringList call;
   call << resetOperation << QString::number( contractVersion ) << ( requestKey.isEmpty() ? US_Util::new_guid() : requestKey )
        << resetPayload( request );
   db->resultQuery( call );

   if ( !readOutcome( db, result ) )
   {
      return result;
   }
   result.autoflowID    = db->value( 1 ).toInt();
   result.currentStatus = db->value( 2 ).toString();
   return result;
}

US_GmpRunSave::Result US_GmpRunSave::createLegacy( IUS_DB2* db, const CreateRequest& request )
{
   const QMap<QString, QString>& d = request.details;
   Result                        result;
   QStringList                   qry;

   // Raise the autoflow counter above the history before adding a row
   qry << "set_autoflow_auto_increment" << US_Settings::defaultDB().value( 2 );
   if ( !runStep( db, qry, result ) )
   {
      return result;
   }

   qry.clear();
   if ( request.variant == DataDisk )
   {
      qry << "add_autoflow_record_datadisk" << d.value( "protocolName" ) << d.value( "CellChNumber" ) << d.value( "TripleNumber" )
          << d.value( "duration" ) << d.value( "experimentName" ) << d.value( "invID_passed" ) << d.value( "label" )
          << d.value( "gmpRun" ) << d.value( "aprofileguid" ) << d.value( "operatorID" ) << d.value( "expType" )
          << d.value( "dataPath" ) << d.value( "OptimaName" ) << d.value( "dataSource" );
   }
   else if ( request.variant == ProtDev )
   {
      qry << "add_autoflow_record_dev" << d.value( "protocolName" ) << d.value( "CellChNumber" ) << d.value( "TripleNumber" )
          << d.value( "duration" ) << d.value( "experimentName" ) << d.value( "experimentId" ) << d.value( "OptimaName" )
          << d.value( "invID_passed" ) << d.value( "label" ) << d.value( "aprofileguid" ) << d.value( "operatorID" )
          << d.value( "expType" ) << d.value( "dataPath" ) << d.value( "dataSource" ) << d.value( "status" )
          << d.value( "filenameProtDevDataDisk" );
   }
   else
   {
      qry << "add_autoflow_record" << d.value( "protocolName" ) << d.value( "CellChNumber" ) << d.value( "TripleNumber" )
          << d.value( "duration" ) << d.value( "experimentName" ) << d.value( "experimentId" ) << d.value( "OptimaName" )
          << d.value( "invID_passed" ) << d.value( "label" ) << d.value( "gmpRun" ) << d.value( "aprofileguid" )
          << d.value( "operatorID" ) << d.value( "expType" );
   }
   if ( !runStep( db, qry, result ) )
   {
      return result;
   }

   const int runID = db->lastInsertID();
   if ( runID <= 0 )
   {
      result.outcome = "STEP_FAILED";
      result.step    = qry.value( 0 );
      result.detail  = QObject::tr( "no run ID was returned" );
      return result;
   }

   // From here a failure leaves the run row in place; the result names it
   const auto stop = [&result, runID]( bool ok )
   {
      if ( !ok )
      {
         result.autoflowID = runID;
      }
      return ok;
   };

   if ( !stop( runStep( db, QStringList{ "add_autoflow_stages_record", QString::number( runID ) }, result ) ) )
   {
      return result;
   }

   if ( request.variant == ProtDev &&
        !stop(
           runStep( db, QStringList{ "mark_autoflowHistoryDevRun_Processed", QString::number( request.historyID ) }, result ) ) )
   {
      return result;
   }

   Result done;
   done.autoflowID = runID;

   if ( request.hasReview )
   {
      const Review& r = request.review;
      qry.clear();
      qry << "new_gmp_review_record" << QString::number( runID ) << r.name << r.operators << r.reviewers << r.approvers << r.smes
          << r.log;
      if ( !stop( runStep( db, qry, result ) ) )
      {
         return result;
      }
      done.reviewID = db->lastInsertID();
      if ( done.reviewID <= 0 )
      {
         result.outcome    = "STEP_FAILED";
         result.step       = "new_gmp_review_record";
         result.detail     = QObject::tr( "no record ID was returned" );
         result.autoflowID = runID;
         return result;
      }

      if ( !stop( runStep(
              db,
              QStringList{ "update_autoflow_with_gmpReviewID", QString::number( runID ), QString::number( done.reviewID ) },
              result ) ) )
      {
         return result;
      }

      if ( !stop( runFunction( db,
                               QStringList{ "new_autoflowStatusGMPCreate_record", QString::number( runID ), request.statusJson },
                               done.statusID,
                               result ) ) )
      {
         return result;
      }

      if ( !stop(
              runStep( db,
                       QStringList{ "update_autoflow_with_statusID", QString::number( runID ), QString::number( done.statusID ) },
                       result ) ) )
      {
         return result;
      }

      int unused = 0;
      if ( d.value( "expType" ) == "ABDE" )
      {
         if ( !stop( runFunction( db,
                                  QStringList{ "new_autoflowAnalysisABDE_record", QString::number( runID ), request.abdeType },
                                  unused,
                                  result ) ) ||
              !stop( runStep( db, QStringList{ "new_autoflowAnalyisABDEstages_record", QString::number( runID ) }, result ) ) )
         {
            return result;
         }
      }
      else if ( d.value( "expType" ) == "VELOCITY-MWL" )
      {
         if ( !stop( runFunction(
                 db, QStringList{ "new_autoflowAnalysisVelMwl_record", QString::number( runID ) }, unused, result ) ) ||
              !stop( runStep( db, QStringList{ "new_autoflowAnalyisVelMwlStages_record", QString::number( runID ) }, result ) ) )
         {
            return result;
         }
      }
   }

   done.outcome = "SAVED";
   return done;
}

US_GmpRunSave::Result US_GmpRunSave::resetLegacy( IUS_DB2* db, const ResetRequest& request )
{
   Result           result;
   const QString    run = QString::number( request.autoflowID );

   // A record that is already gone is not a failure, as the separate procedures have always been used
   const QList<int> missingOk{ IUS_DB2::NO_AUTOFLOW_RECORD };

   if ( !runStep( db, QStringList{ "autoflow_stages_revert", run }, result ) )
   {
      return result;
   }
   if ( request.intensityID > 0 &&
        !runStep( db, QStringList{ "delete_autoflow_intensity_record", run, QString::number( request.intensityID ) }, result ) )
   {
      return result;
   }
   if ( request.statusID > 0 &&
        !runStep( db, QStringList{ "delete_autoflow_status_record", run, QString::number( request.statusID ) }, result ) )
   {
      return result;
   }
   if ( request.failedID > 0 &&
        !runStep( db, QStringList{ "delete_autoflow_failed_record", run, QString::number( request.failedID ) }, result ) )
   {
      return result;
   }
   for ( int id : request.analysisIDs )
   {
      if ( !runStep( db,
                     QStringList{ "update_autoflow_analysis_record_at_deletion",
                                  QStringLiteral( "Canceled for Failed run, top-level" ),
                                  QString::number( id ) },
                     result,
                     missingOk ) )
      {
         return result;
      }
   }
   if ( !runStep( db, QStringList{ "delete_autoflow_analysis_history_records_by_autoflowID", run }, result, missingOk ) ||
        !runStep( db, QStringList{ "delete_autoflow_model_links_records_by_autoflowID", run }, result, missingOk ) ||
        !runStep( db, QStringList{ "delete_autoflow_history_record", run }, result, missingOk ) ||
        !runStep( db, QStringList{ "update_autoflow_at_reset_live_update", run }, result ) )
   {
      return result;
   }
   for ( int id : request.reportIDs )
   {
      if ( !runStep( db,
                     QStringList{ "update_autoflow_report_at_import", QString::number( id ), QStringLiteral( "none" ) },
                     result,
                     missingOk ) )
      {
         return result;
      }
   }

   result.outcome       = "SAVED";
   result.autoflowID    = request.autoflowID;
   result.currentStatus = "LIVE_UPDATE";
   return result;
}

US_GmpRunSave::Result US_GmpRunSave::create( IUS_DB2* db, const CreateRequest& request, const QString& requestKey )
{
   return chooseMode( db, createOperation ) == Atomic ? createAtomic( db, request, requestKey ) : createLegacy( db, request );
}

US_GmpRunSave::Result US_GmpRunSave::reset( IUS_DB2* db, const ResetRequest& request, const QString& requestKey )
{
   return chooseMode( db, resetOperation ) == Atomic ? resetAtomic( db, request, requestKey ) : resetLegacy( db, request );
}

US_GmpRunSave::Report US_GmpRunSave::reportForResult( const Result& result, bool isReset )
{
   Report report;
   report.stored = result.stored();
   if ( report.stored )
   {
      return report;
   }

   const QString& o   = result.outcome;
   report.title       = isReset ? QObject::tr( "Failed Run Reset Error" ) : QObject::tr( "New Run Record Problem" );
   const QString what = isReset ? QObject::tr( "The failed run was not reset" ) : QObject::tr( "The run was not created" );

   if ( o == "STEP_FAILED" )
   {
      QString text = QObject::tr( "%1: the step %2 failed:\n%3" ).arg( what, result.step, result.detail );
      if ( result.autoflowID > 0 && !isReset )
      {
         text += QObject::tr( "\nThe run record %1 was already created and is incomplete." ).arg( result.autoflowID );
      }
      report.text = text;
   }
   else if ( o == "NOT_PERMITTED" )
   {
      report.text = QObject::tr( "%1: this is not permitted for your account." ).arg( what );
   }
   else if ( o == "KEY_CONFLICT" )
   {
      report.text =
         QObject::tr( "%1: this request was already used for another run or by another person.\nStart the action again." )
            .arg( what );
   }
   else if ( o == "NOT_FOUND" )
   {
      report.text = isReset ? QObject::tr( "%1: the run no longer exists." ).arg( what )
                            : QObject::tr( "%1: the run it continues no longer exists." ).arg( what );
   }
   else if ( o == "STATUS_CHANGED" )
   {
      report.text = QObject::tr( "%1: the run is now at %2, not where it was read.\nReload the runs and decide again." )
                       .arg( what, result.currentStatus );
   }
   else if ( o == "INCOMPATIBLE_CONTRACT" )
   {
      report.text = QObject::tr( "%1: the database does not support this request." ).arg( what );
   }
   else if ( o == "INVALID_PAYLOAD" )
   {
      report.text = QObject::tr( "%1: the request is not valid." ).arg( what );
   }
   else
   {
      report.text = QObject::tr( "%1: database error %2 %3" ).arg( what, o, result.detail );
   }
   return report;
}
