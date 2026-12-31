//! \file us_autoflow_records.cpp
#include "us_autoflow_records.h"
#include "us_util.h"
#include "us_xpn_data.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QObject>
#include <QtDebug>

QList<US_AutoflowRecords::Details> US_AutoflowRecords::readOptimaMachines( IUS_DB2* db )
{
   QList<Details> instruments;

   QStringList q;
   q << QString( "get_instrument_names" ) << QString::number( 1 );
   db->query( q );

   if ( db->lastErrno() != IUS_DB2::OK ) // If not, no instruments defined
      return instruments;

   // Grab all the IDs so we can reuse the db connection
   QList<int> instrumentIDs;
   while ( db->next() )
      instrumentIDs << db->value( 0 ).toString().toInt();

   for ( int ID : instrumentIDs )
   {
      Details instrument;

      q.clear();
      q << QString( "get_instrument_info_new" ) << QString::number( ID );
      db->query( q );
      db->next();

      instrument["ID"]               = QString::number( ID );
      instrument["name"]             = db->value( 0 ).toString();
      instrument["serial"]           = db->value( 1 ).toString();
      instrument["optimaHost"]       = db->value( 5 ).toString();
      instrument["optimaPort"]       = db->value( 6 ).toString();
      instrument["optimaDBname"]     = db->value( 7 ).toString();
      instrument["optimaDBusername"] = db->value( 8 ).toString();
      instrument["optimaDBpassw"]    = db->value( 9 ).toString();
      instrument["selected"]         = db->value( 10 ).toString();
      instrument["opsys1"]           = db->value( 11 ).toString();
      instrument["opsys2"]           = db->value( 12 ).toString();
      instrument["opsys3"]           = db->value( 13 ).toString();
      instrument["radcalwvl"]        = db->value( 14 ).toString();
      instrument["chromoab"]         = db->value( 15 ).toString();
      instrument["msgPort"]          = db->value( 16 ).toString();

      if ( instrument["name"].contains( "Optima" ) || instrument["optimaHost"].contains( "AUC_DATA_DB" ) )
         instruments << instrument;
   }
   return instruments;
}

int US_AutoflowRecords::optimaRunStatus( const Details& instrument, const QString& runID )
{
   int        exp_status = 0;
   US_XpnData xpn_data;
   if ( xpn_data.connect_data( instrument.value( "optimaHost" ), instrument.value( "optimaPort" ).toInt(),
                               instrument.value( "optimaDBname" ), instrument.value( "optimaDBusername" ),
                               instrument.value( "optimaDBpassw" ) ) )
   {
      exp_status = xpn_data.checkExpStatus( runID );
   }
   else
      qDebug() << "CANNOT open Postgres DB!!!!";
   xpn_data.close();
   return exp_status;
}

int US_AutoflowRecords::countRecords( IUS_DB2* db, Source source )
{
   QStringList qry;
   qry << ( source == Gmp ? "count_autoflow_records" : "count_autoflow_dev_records" );
   return db->functionQuery( qry );
}

int US_AutoflowRecords::listRecords( IUS_DB2* db, const ListOptions& options, QList<QStringList>& rows )
{
   int nrecs = 0;
   rows.clear();

   // The signed-in person's ID
   QStringList qry;
   qry << QString( "get_personID_from_GUID" ) << options.userGuid;
   db->query( qry );
   int user_id = 0;
   if ( db->next() )
      user_id = db->value( 0 ).toInt();

   qry.clear();
   if ( options.source == Gmp )
      qry << "get_autoflow_desc";
   else if ( options.source == Dev )
      qry << "get_autoflow_dev_desc";
   else
      qry << "get_autoflow_history_desc";
   db->query( qry );

   if ( db->lastErrno() != IUS_DB2::OK )
      return nrecs;

   // Read every row before a probe or check can use a connection
   struct Row
   {
         QString   id, runname, runID, status, optimaname, invID, gmpRun, full_runname, operatorID, failedID;
         QString   devRecord, dataSource, filenameProtDevDataDisk;
         QDateTime time_started, time_created;
   };
   QList<Row> desc;
   while ( db->next() )
   {
      Row r;
      r.id           = db->value( 0 ).toString();
      r.runname      = db->value( 5 ).toString();
      r.runID        = db->value( 7 ).toString();
      r.status       = db->value( 8 ).toString();
      r.optimaname   = db->value( 10 ).toString();
      r.time_started = db->value( 11 ).toDateTime().toUTC();
      r.invID        = db->value( 12 ).toString();
      r.time_created = db->value( 13 ).toDateTime().toUTC();
      r.gmpRun       = db->value( 14 ).toString();
      r.full_runname = db->value( 15 ).toString();
      r.operatorID   = db->value( 16 ).toString();
      r.failedID     = db->value( 17 ).toString();
      if ( options.source != Gmp )
      {
         r.devRecord               = db->value( 18 ).toString();
         r.dataSource              = db->value( 19 ).toString();
         r.filenameProtDevDataDisk = db->value( 20 ).toString();
      }
      desc << r;
   }

   for ( const Row& r : desc )
   {
      QStringList   autoflowentry;
      QString       status        = r.status;
      const QString ptime_created =
         US_Util::toUTCDatetimeText( r.time_created.toString( Qt::ISODate ), true ).section( ":", 0, 1 ) + " UTC";

      QString runname = r.runname;
      if ( options.source == History )
      {
         if ( r.devRecord == "Processed" )
            continue;

         if ( r.dataSource.contains( "dataDiskAUC" ) && r.filenameProtDevDataDisk.isEmpty() )
            continue;

         // A combined run is shown once
         if ( r.full_runname.contains( "," ) && r.full_runname.contains( "IP" ) && r.full_runname.contains( "RI" ) )
            runname += " (combined RI+IP) ";
      }
      autoflowentry << r.id << runname << r.optimaname << ptime_created;

      // Optima status column
      if ( r.time_started.toString().isEmpty() )
      {
         if ( options.source == Gmp && !r.optimaname.contains( "Optima" ) )
            autoflowentry << QObject::tr( "N/A" );
         else
            autoflowentry << QObject::tr( "NOT STARTED" );
      }
      else
      {
         if ( status == "LIVE_UPDATE" )
         {
            if ( options.source == Gmp )
            {
               const int exp_status = options.probe ? options.probe( r.optimaname, r.runID ) : 0;
               if ( exp_status == 0 )
                  autoflowentry << QObject::tr( "NORUNINFO" );
               else if ( exp_status == 2 )
                  autoflowentry << QObject::tr( "RUNNING" );
               else if ( exp_status == 5 )
                  autoflowentry << QObject::tr( "COMPLETED" );
            }
            else
               autoflowentry << QObject::tr( "RUNNING" );
         }
         if ( status == "EDITING" || status == "EDIT_DATA" || status == "ANALYSIS" || status == "REPORT" ||
              status == "E-SIGNATURES" )
            autoflowentry << QObject::tr( "COMPLETED" );
      }

      if ( status == "EDITING" )
         status = "LIMS_IMPORT";

      autoflowentry << status << r.gmpRun;
      autoflowentry << ( r.failedID.toInt() ? "YES" : "NO" );

      bool visible = false;
      if ( options.source == Gmp && status == "E-SIGNATURES" )
         visible = options.esign && options.esign( user_id, r.id ); // Listed operators, reviewers and approvers
      else if ( options.userLevel < 3 )
      { // The investigator; for development records also the operator
         visible = user_id && ( user_id == r.invID.toInt() || ( options.source != Gmp && user_id == r.operatorID.toInt() ) );
      }
      else
         visible = true;

      if ( visible )
      {
         rows << autoflowentry;
         nrecs++;
      }
   }

   return nrecs;
}

bool US_AutoflowRecords::isOperRev( IUS_DB2* db, int personID, const QString& autoflowID )
{
   QStringList qry;
   qry << "get_gmp_review_info_by_autoflowID" << autoflowID;
   db->query( qry );

   if ( db->lastErrno() != IUS_DB2::OK )
      return false;

   QString operator_list;
   QString reviewers_list;
   QString approvers_list;
   while ( db->next() )
   {
      operator_list  = db->value( 3 ).toString();
      reviewers_list = db->value( 4 ).toString();
      approvers_list = db->value( 8 ).toString();
   }

   const QJsonDocument revs  = QJsonDocument::fromJson( reviewers_list.toUtf8() );
   const QJsonDocument opers = QJsonDocument::fromJson( operator_list.toUtf8() );
   const QJsonDocument apprs = QJsonDocument::fromJson( approvers_list.toUtf8() );
   if ( !revs.isArray() || !opers.isArray() || !apprs.isArray() )
      return false;

   // Entries are "<ID>. <lname>, <fname>"
   for ( const QJsonDocument* list : { &revs, &opers, &apprs } )
   {
      for ( const QJsonValue& entry : list->array() )
      {
         if ( personID == entry.toString().section( ".", 0, 0 ).toInt() )
            return true;
      }
   }
   return false;
}

bool US_AutoflowRecords::readRecord( IUS_DB2* db, int autoflowID, Source source, Details& details, QString& error )
{
   QStringList qry;
   qry << ( source == History ? "read_autoflow_history_record" : "read_autoflow_record" ) << QString::number( autoflowID );
   db->query( qry );

   if ( db->lastErrno() != IUS_DB2::OK )
   {
      error = db->lastError();
      return false;
   }

   while ( db->next() )
   {
      details["protocolName"]            = db->value( 0 ).toString();
      details["CellChNumber"]            = db->value( 1 ).toString();
      details["TripleNumber"]            = db->value( 2 ).toString();
      details["duration"]                = db->value( 3 ).toString();
      details["experimentName"]          = db->value( 4 ).toString();
      details["experimentId"]            = db->value( 5 ).toString();
      details["runID"]                   = db->value( 6 ).toString();
      details["status"]                  = db->value( 7 ).toString();
      details["dataPath"]                = db->value( 8 ).toString();
      details["OptimaName"]              = db->value( 9 ).toString();
      details["runStarted"]              = db->value( 10 ).toString();
      details["invID_passed"]            = db->value( 11 ).toString();
      details["correctRadii"]            = db->value( 13 ).toString();
      details["expAborted"]              = db->value( 14 ).toString();
      details["label"]                   = db->value( 15 ).toString();
      details["gmpRun"]                  = db->value( 16 ).toString();
      details["filename"]                = db->value( 17 ).toString();
      details["aprofileguid"]            = db->value( 18 ).toString();
      details["analysisIDs"]             = db->value( 19 ).toString();
      details["intensityID"]             = db->value( 20 ).toString();
      details["statusID"]                = db->value( 21 ).toString();
      details["failedID"]                = db->value( 22 ).toString();
      details["operatorID"]              = db->value( 23 ).toString();
      details["devRecord"]               = db->value( 24 ).toString();
      details["gmpReviewID"]             = db->value( 25 ).toString();
      details["expType"]                 = db->value( 26 ).toString();
      details["dataSource"]              = db->value( 27 ).toString();
      details["opticsFailedType"]        = db->value( 28 ).toString();
      if ( source != Gmp ) // The run manager never had the key
         details["filenameProtDevDataDisk"] = db->value( 29 ).toString();
   }
   return true;
}

bool US_AutoflowRecords::readFailedRecord( IUS_DB2* db, const QString& failedID, Details& failed, QString& error )
{
   QStringList qry;
   qry << "read_autoflow_failed_record" << failedID;
   db->query( qry );

   if ( db->lastErrno() != IUS_DB2::OK )
   {
      error = db->lastError();
      return false;
   }

   while ( db->next() )
   {
      failed["failedStage"] = db->value( 0 ).toString();
      failed["failedMsg"]   = db->value( 1 ).toString();
      failed["failedTs"]    = db->value( 2 ).toString();
   }
   return true;
}

bool US_AutoflowRecords::readAProfileReports( QXmlStreamReader& xmli, Details& channels_report )
{
   while ( !xmli.atEnd() )
   {
      const QString ename = xmli.name().toString();

      if ( xmli.isStartElement() && ename == "channel_parms" )
      {
         const QXmlStreamAttributes attr = xmli.attributes();

         // The upper-level <channel_parms> has a load volume
         if ( attr.hasAttribute( "load_volume" ) && attr.hasAttribute( "report_id" ) )
            channels_report[attr.value( "channel" ).toString()] = attr.value( "report_id" ).toString();
      }

      const bool was_end = xmli.isEndElement();
      xmli.readNext();

      if ( was_end && ename == "p_2dsa" )
         break;
   }

   return ( !xmli.hasError() );
}

US_AutoflowRecords::ResetOutcome US_AutoflowRecords::resetFailedRun( IUS_DB2* db, const Details& run_details )
{
   ResetOutcome outcome;

   // The report IDs of the run's analysis profile
   QStringList qry;
   qry << "get_aprofile_info" << run_details.value( "aprofileguid" );
   db->query( qry );
   if ( db->lastErrno() != IUS_DB2::OK && db->lastErrno() != IUS_DB2::NOROWS )
   {
      outcome.profileRead = false;
      outcome.error       = db->lastError();
      return outcome;
   }

   QString aprofile_xml;
   while ( db->next() )
      aprofile_xml = db->value( 2 ).toString();

   Details channels_report;
   if ( !aprofile_xml.isEmpty() )
   {
      QXmlStreamReader xmli( aprofile_xml );
      readAProfileReports( xmli, channels_report );
   }

   US_GmpRunSave::ResetRequest request;
   request.autoflowID     = run_details.value( "autoflowID" ).toInt();
   request.intensityID    = run_details.value( "intensityID" ).toInt();
   request.statusID       = run_details.value( "statusID" ).toInt();
   request.failedID       = run_details.value( "failedID" ).toInt();
   request.expectedStatus = run_details.value( "status" );

   // Analysis requests are canceled
   for ( const QString& item : run_details.value( "analysisIDs" ).split( "," ) )
   {
      bool      ok        = false;
      const int requestID = item.trimmed().toInt( &ok );
      if ( ok && requestID > 0 )
         request.analysisIDs << requestID;
   }

   // Reports get tripleDropped 'none' again
   for ( auto chan_rep = channels_report.cbegin(); chan_rep != channels_report.cend(); ++chan_rep )
   {
      for ( const QString& item : chan_rep.value().split( "," ) )
      {
         bool      ok  = false;
         const int rID = item.trimmed().toInt( &ok );
         if ( ok && rID > 0 )
            request.reportIDs << rID;
      }
   }

   // One call, or on a server without it the separate calls, stopping at the first failure
   outcome.result = US_GmpRunSave::reset( db, request, US_Util::new_guid() );
   return outcome;
}

QString US_AutoflowRecords::statusJson( int id, const QString& fname, const QString& lname, const QString& email, int level,
                                        const QString& comment )
{
   QString json;
   json += "{ \"Person\": ";
   json += "[{";
   json += "\"ID\":\"" + QString::number( id ) + "\",";
   json += "\"fname\":\"" + fname + "\",";
   json += "\"lname\":\"" + lname + "\",";
   json += "\"email\":\"" + email + "\",";
   json += "\"level\":\"" + QString::number( level ) + "\"";
   json += "}],";
   json += "\"Comment\": \"" + comment + "\"";
   json += "}";
   return json;
}

US_AutoflowRecords::StatusOutcome US_AutoflowRecords::createStatusForFailedRun( IUS_DB2* db, const QString& autoflowID,
                                                                                const QString& comment )
{
   StatusOutcome outcome;

   QStringList qry;
   qry << QString( "get_user_info" );
   db->query( qry );
   if ( db->lastErrno() != IUS_DB2::OK || !db->next() )
   {
      outcome.step  = StatusOutcome::ReadUser;
      outcome.error = db->lastError();
      return outcome;
   }
   const int     u_ID    = db->value( 0 ).toInt();
   const QString u_fname = db->value( 1 ).toString();
   const QString u_lname = db->value( 2 ).toString();
   const QString u_email = db->value( 4 ).toString();
   const int     u_level = db->value( 5 ).toInt();

   qry.clear();
   qry << "new_autoflowStatusGMPCreate_record" << autoflowID << statusJson( u_ID, u_fname, u_lname, u_email, u_level, comment );
   outcome.statusID = db->functionQuery( qry );
   if ( !outcome.statusID )
   {
      outcome.step  = StatusOutcome::Create;
      outcome.error = db->lastError();
      return outcome;
   }

   qry.clear();
   qry << "update_autoflow_with_statusID" << autoflowID << QString::number( outcome.statusID );
   if ( db->statusQuery( qry ) != IUS_DB2::OK )
   {
      outcome.step  = StatusOutcome::Link;
      outcome.error = db->lastError();
   }
   return outcome;
}

QStringList US_AutoflowRecords::runNames( const QString& filename )
{
   if ( filename.contains( "," ) && filename.contains( "IP" ) && filename.contains( "RI" ) )
      return filename.split( "," );
   return QStringList() << filename;
}

QString US_AutoflowRecords::clearRefusal( IUS_DB2* db, const QString& filename )
{
   for ( const QString& runName : runNames( filename ) )
   {
      if ( db->statusQuery( QStringList( { "check_run_data_clear", runName } ) ) == IUS_DB2::OK )
      {
         continue;
      }

      // An older server has no such procedure: unknown (1305), or not granted to a restricted account (1370)
      const int serverCode = db->lastFailure().serverCode;
      if ( serverCode == 1305 || serverCode == 1370 )
      {
         return QString();
      }

      const QString error = db->lastError();
      return error.isEmpty() ? QObject::tr( "The data of run %1 could not be checked" ).arg( runName ) : error;
   }
   return QString();
}

US_AutoflowRecords::CleanupOutcome US_AutoflowRecords::cleanupRunData( IUS_DB2* db, const QString& filename,
                                                                       const QString& invID, const CleanupObserver& observer )
{
   const auto step = [&observer]() {
      if ( observer.step )
         observer.step();
   };

   // Asked for every run first, since the links below are deleted ahead of the data
   if ( !clearRefusal( db, filename ).isEmpty() )
   {
      return Signed;
   }

   for ( const QString& runName : runNames( filename ) )
   {
      // The experiment of the run
      QStringList qry;
      qry << "get_experiment_info_by_runID" << runName << invID;
      db->query( qry );
      db->next();
      const QString expID = db->value( 1 ).toString();
      step();

      // Not a calibration experiment in use
      qry.clear();
      qry << "count_calibration_experiments" << expID;
      const int count = db->functionQuery( qry );
      step();

      if ( count < 0 )
      {
         qDebug() << "count_calibration_experiments( " << expID << " ) returned a negative count";
         return NegativeCount;
      }
      else if ( count > 0 )
         return Calibration;

      // Links between experiment and solutions, the cells, and any pcsa_modelrecs
      qry.clear();
      qry << "delete_experiment_solutions" << expID;
      db->statusQuery( qry );
      step();

      qry.clear();
      qry << "delete_cell_experiments" << expID;
      db->statusQuery( qry );
      step();

      qry.clear();
      qry << "delete_run_pcsa_recs" << runName;
      db->statusQuery( qry );
      step();

      // Edited data, models, noises and reports
      qry.clear();
      qry << "clear_data_for_experiment" << expID;
      const int status = db->statusQuery( qry );
      step();

      if ( status != IUS_DB2::OK && observer.clearFailed )
         observer.clearFailed( status, expID );
   }
   return Cleaned;
}
