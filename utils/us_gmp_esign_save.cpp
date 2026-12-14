//! \file us_gmp_esign_save.cpp
#include "us_gmp_esign_save.h"
#include "us_capability.h"
#include "us_util.h"

#include <QJsonDocument>
#include <QJsonObject>

US_GmpEsignSave::Mode US_GmpEsignSave::modeFromCapabilities( bool                    queried,
                                                             const QString&          outcome,
                                                             const QList<Operation>& operations )
{
   return queried && US_Capability::offers( outcome,
                                            operations,
                                            { Operation( "sign_gmp_review_record", contractVersion ),
                                              Operation( "archive_gmp_review_record", contractVersion ) } )
             ? Atomic
             : Legacy;
}

US_GmpEsignSave::Mode US_GmpEsignSave::chooseMode( IUS_DB2* db )
{
   return US_Capability::query(
             db,
             "gmp_review_capabilities",
             { Operation( "sign_gmp_review_record", contractVersion ), Operation( "archive_gmp_review_record", contractVersion ) } )
             ? Atomic
             : Legacy;
}

US_GmpEsignSave::Base US_GmpEsignSave::readBase( IUS_DB2* db, int autoflowID )
{
   Base base;
   if ( chooseMode( db ) != Atomic )
   {
      return base;
   }

   db->resultQuery( QStringList{ "get_gmp_review_revision", QString::number( autoflowID ) } );
   if ( db->lastErrno() != IUS_DB2::OK || !db->next() || db->value( 0 ).toString() != "OK" )
   {
      return base;
   }
   base.esignID  = db->value( 1 ).toInt();
   base.revision = db->value( 2 ).toULongLong();
   base.valid    = base.esignID > 0;
   return base;
}

namespace
{
QString jsonText( const QJsonObject& o )
{
   return QString::fromUtf8( QJsonDocument( o ).toJson( QJsonDocument::Compact ) );
}

// Sends one call and reads its single row: outcome, esign_id, revision [, complete]
US_GmpEsignSave::Result call( IUS_DB2*       db,
                              const QString& procedure,
                              qulonglong     expectedRevision,
                              const QString& requestKey,
                              const QString& payload,
                              bool           hasComplete )
{
   US_GmpEsignSave::Result result;

   QStringList             q;
   q << procedure << QString::number( US_GmpEsignSave::contractVersion )
     << ( requestKey.isEmpty() ? US_Util::new_guid() : requestKey ) << QString::number( expectedRevision ) << payload;
   db->resultQuery( q );

   if ( db->lastErrno() != IUS_DB2::OK )
   {
      result.outcome = "DB_ERROR";
      result.detail  = db->lastError();
      return result;
   }
   if ( !db->next() )
   {
      result.outcome = "NO_RESULT";
      result.detail  = "the call returned no outcome";
      return result;
   }

   result.outcome  = db->value( 0 ).toString();
   result.esignID  = db->value( 1 ).toInt();
   result.revision = db->value( 2 ).toULongLong();
   if ( hasComplete )
   {
      result.complete = db->value( 3 ).toInt() == 1;
   }
   if ( !result.stored() )
   {
      result.detail = db->lastError();
   }
   return result;
}
} // namespace

US_GmpEsignSave::Result US_GmpEsignSave::sign( IUS_DB2*       db,
                                               int            esignID,
                                               int            autoflowID,
                                               const QString& comment,
                                               const QString& decision,
                                               const QString& timeDate,
                                               qulonglong     expectedRevision,
                                               const QString& requestKey )
{
   QJsonObject payload;
   payload["esign_id"]    = esignID;
   payload["autoflow_id"] = autoflowID;
   payload["comment"]     = comment;
   payload["decision"]    = decision;
   payload["time_date"]   = timeDate;
   return call( db, "sign_gmp_review_record", expectedRevision, requestKey, jsonText( payload ), true );
}

US_GmpEsignSave::Result US_GmpEsignSave::archive( IUS_DB2*       db,
                                                  int            esignID,
                                                  int            autoflowID,
                                                  qulonglong     expectedRevision,
                                                  const QString& requestKey )
{
   QJsonObject payload;
   payload["esign_id"]    = esignID;
   payload["autoflow_id"] = autoflowID;
   return call( db, "archive_gmp_review_record", expectedRevision, requestKey, jsonText( payload ), false );
}

US_GmpEsignSave::Report US_GmpEsignSave::reportForSign( const Result& result )
{
   Report report;
   report.done = result.stored();
   if ( report.done )
   {
      return report;
   }

   report.title     = QObject::tr( "The e-Signature record can NOT be updated" );
   const QString& o = result.outcome;
   if ( o == "STALE_REVISION" )
   {
      report.text = QObject::tr( "The e-Signature record changed since it was read, so nothing was signed.\n"
                                 "Reopen the report and e-Sign again." );
   }
   else if ( o == "NOT_PERMITTED" )
   {
      report.text = QObject::tr( "You are not the next person to e-Sign this report, so nothing was signed." );
   }
   else if ( o == "ALREADY_COMPLETE" )
   {
      report.text = QObject::tr( "All parties have already e-Signed this report." );
   }
   else if ( o == "NOT_FOUND" )
   {
      report.text = QObject::tr( "The e-Signature record no longer exists, so nothing was signed." );
   }
   else if ( o == "KEY_CONFLICT" )
   {
      report.text = QObject::tr( "This signature was already used for another record or by another person.\n"
                                 "Reopen the report and e-Sign again." );
   }
   else if ( o == "INCOMPATIBLE_CONTRACT" )
   {
      report.text = QObject::tr( "The database does not support this e-Signature." );
   }
   else if ( o == "INVALID_PAYLOAD" )
   {
      report.text = QObject::tr( "The signature cannot be saved:\n" ) + result.detail;
   }
   else
   {
      report.text = QObject::tr( "Error saving the e-Signature to the database:\n" ) + result.detail;
   }
   return report;
}

US_GmpEsignSave::Report US_GmpEsignSave::reportForArchive( const Result& result )
{
   Report report;
   report.done = result.stored() || result.outcome == "ALREADY_ARCHIVED";
   if ( report.done )
   {
      return report;
   }

   report.title     = QObject::tr( "e-Signature Record Not Moved to History" );
   const QString& o = result.outcome;
   if ( o == "NOT_PERMITTED" )
   {
      report.text = QObject::tr( "Moving this e-Signature record to history is not permitted for your account.\n"
                                 "The record was kept." );
   }
   else if ( o == "NOT_COMPLETE" )
   {
      report.text = QObject::tr( "Not all parties have e-Signed, so the record was kept." );
   }
   else if ( o == "STALE_REVISION" )
   {
      report.text = QObject::tr( "The e-Signature record changed, so it was not moved to history. The record was kept." );
   }
   else if ( o == "NOT_FOUND" )
   {
      report.text = QObject::tr( "The e-Signature record no longer exists." );
   }
   else
   {
      report.text = QObject::tr( "The e-Signature record could not be moved to history and was kept:\n" ) + result.detail;
   }
   return report;
}

US_GmpEsignSave::Report US_GmpEsignSave::reportForLegacyStatus( int status, const QString& error, const QString& what )
{
   Report report;
   report.done = status == IUS_DB2::OK;
   if ( report.done )
   {
      return report;
   }

   report.title = QObject::tr( "e-Signature Record Problem" );
   if ( status == IUS_DB2::NOTPERMITTED )
   {
      report.text = QObject::tr( "Not permitted for your account: %1.\nThe e-Signature record was not changed." ).arg( what );
   }
   else
   {
      report.text = QObject::tr( "Database returned the following error while trying to %1:\n" ).arg( what ) + error;
   }
   return report;
}

US_GmpEsignSave::Report US_GmpEsignSave::archiveLegacy( IUS_DB2* db, int esignID )
{
   const int copied = db->statusQuery( QStringList{ "new_gmp_review_history_record", QString::number( esignID ) } );
   if ( copied != IUS_DB2::OK )
   {
      Report r = reportForLegacyStatus( copied, db->lastError(), QObject::tr( "copy the e-Signature record to history" ) );
      r.text += QObject::tr( "\nThe record was kept." );
      return r;
   }

   const int removed = db->statusQuery( QStringList{ "delete_gmp_review_record_by_id", QString::number( esignID ) } );
   return reportForLegacyStatus( removed, db->lastError(), QObject::tr( "remove the e-Signature record" ) );
}
