//! \file us_solution_save.cpp
#include "us_solution_save.h"
#include "us_capability.h"
#include "us_settings.h"
#include "us_util.h"

US_SolutionSave::Mode US_SolutionSave::modeFromCapabilities( bool                    queried,
                                                             const QString&          outcome,
                                                             const QList<Operation>& operations )
{
   return queried && US_Capability::offers( outcome, operations, { Operation( "save_solution", contractVersion ) } ) ? Atomic
                                                                                                                     : Legacy;
}

US_SolutionSave::Mode US_SolutionSave::chooseMode( IUS_DB2* db )
{
   return US_Capability::query( db, "solution_save_capabilities", { Operation( "save_solution", contractVersion ) } ) ? Atomic
                                                                                                                      : Legacy;
}

namespace
{
// The revision and owner of a stored solution, or false with the reason in the connection's error text
bool readRevision( IUS_DB2* db, int solutionID, qulonglong& revision, int& ownerID )
{
   db->resultQuery( QStringList{ "get_solution_revision", QString::number( solutionID ) } );
   if ( db->lastErrno() != IUS_DB2::OK || !db->next() )
   {
      return false;
   }
   if ( db->value( 0 ).toString() != "OK" )
   {
      return false;
   }
   revision = db->value( 1 ).toULongLong();
   ownerID  = db->value( 2 ).toInt();
   return ownerID > 0;
}

US_SolutionSave::Base readStored( IUS_DB2* db, int solutionID )
{
   US_SolutionSave::Base base;
   qulonglong            revision = 0;
   int                   ownerID  = 0;
   if ( solutionID > 0 && readRevision( db, solutionID, revision, ownerID ) )
   {
      base.valid    = true;
      base.ownerID  = ownerID;
      base.revision = revision;
   }
   return base;
}

US_SolutionSave::Report failure( const QString& title, const QString& text, int status = IUS_DB2::DBERROR )
{
   US_SolutionSave::Report report;
   report.title  = title;
   report.text   = text;
   report.status = status;
   return report;
}

// The wording each panel used for a failed save
QString titleFor( US_SolutionSave::Context context )
{
   switch ( context )
   {
      case US_SolutionSave::EditSolution:
         return QObject::tr( "Attention" );
      case US_SolutionSave::Upload:
         return QObject::tr( "Solution Upload Error" );
      default:
         return QObject::tr( "Solution DB Save Error" );
   }
}

US_SolutionSave::Report::Severity severityFor( US_SolutionSave::Context context )
{
   switch ( context )
   {
      case US_SolutionSave::EditSolution:
         return US_SolutionSave::Report::Info;
      case US_SolutionSave::Upload:
         return US_SolutionSave::Report::Critical;
      default:
         return US_SolutionSave::Report::Warning;
   }
}
} // namespace

US_SolutionSave::Base US_SolutionSave::readBase( IUS_DB2* db, int solutionID )
{
   return chooseMode( db ) == Atomic ? readStored( db, solutionID ) : Base();
}

US_SolutionSave::Report US_SolutionSave::reportForLegacyStatus( int      status,
                                                                IUS_DB2* db,
                                                                Context  context,
                                                                int      experimentID,
                                                                int      channelID )
{
   Report report;
   report.status = status;
   if ( status == IUS_DB2::OK )
   {
      report.stored = true;
      return report;
   }

   report.title    = titleFor( context );
   report.severity = severityFor( context );
   if ( context == Import )
   {
      report.text = db->lastError();
   }
   else if ( context == Upload )
   {
      report.text =
         QObject::tr( "The solution upload encountered an error:\n" ) + db->lastError() + " " + QString::number( status );
   }
   else if ( context == EditSolution )
   {
      report.text = db->lastError();
   }
   else if ( status == IUS_DB2::NO_BUFFER )
   {
      report.text = QObject::tr( "There was a problem saving the buffer to the database.\n" );
   }
   else if ( status == IUS_DB2::NOROWS )
   {
      report.text = QObject::tr( "A solution component is missing from the database, and the attempt to save it failed.\n" );
   }
   else
   {
      report.text = "solSv2DB: status=" + QString::number( status ) + " " + QString::number( db->lastErrno() ) + " LErr=\"" +
                    db->lastError() + "\"\n" + "expID,chnID " + QString::number( experimentID ) + " " +
                    QString::number( channelID );
   }
   return report;
}

US_SolutionSave::Report US_SolutionSave::reportForResult( const US_Solution::SaveResult& result, Context context )
{
   Report report;
   if ( result.stored() || result.outcome == "UNCHANGED" )
   {
      report.stored = true;
      return report;
   }

   report.title    = titleFor( context );
   report.severity = severityFor( context );
   report.status   = IUS_DB2::DBERROR;

   const QString& o = result.outcome;
   if ( o == "STALE_REVISION" )
   {
      report.text = QObject::tr( "The solution has changed since it was read, so nothing was saved.\n"
                                 "Cancel, select it again and repeat the change." );
   }
   else if ( o == "DUPLICATE_GUID" )
   {
      report.text = QObject::tr( "A solution with this GUID already exists, so nothing was saved." );
   }
   else if ( o == "NOT_FOUND" )
   {
      report.text = QObject::tr( "The solution no longer exists, so nothing was saved." );
   }
   else if ( o == "NOT_PERMITTED" )
   {
      report.text = QObject::tr( "Saving this solution is not permitted for your account." );
   }
   else if ( o == "CONSTITUENT_NOT_FOUND" )
   {
      report.status = IUS_DB2::NOROWS;
      report.text   = QObject::tr( "The buffer or an analyte of the solution is not in the database, so nothing was saved." );
   }
   else if ( o == "CONSTITUENT_NOT_PERMITTED" )
   {
      report.text = QObject::tr( "You may not use the buffer or an analyte of this solution, so nothing was saved." );
   }
   else if ( o == "KEY_CONFLICT" )
   {
      report.text = QObject::tr( "This save was already used for another solution or by another person.\n"
                                 "Cancel and enter the solution again." );
   }
   else if ( o == "INCOMPATIBLE_CONTRACT" )
   {
      report.text = QObject::tr( "The database does not support this solution save." );
   }
   else
   {
      // A failed call or an unknown outcome may have been stored, so a retry keeps its request key
      report.keepKey = ( o == "DB_ERROR" || o == "NO_RESULT" );
      report.text    = QObject::tr( "Error saving the solution to the database:\n" ) + result.detail;
   }
   return report;
}

US_SolutionSave::Report US_SolutionSave::saveForDesktop( IUS_DB2*           db,
                                                         US_Solution&       solution,
                                                         const US_Solution* original,
                                                         Base*              base,
                                                         Context            context,
                                                         int                experimentID,
                                                         int                channelID,
                                                         const QString&     requestKey )
{
   if ( chooseMode( db ) == Legacy )
   {
      const int status = solution.saveToDB( experimentID, channelID, db );
      return reportForLegacyStatus( status, db, context, experimentID, channelID );
   }

   const bool edit = original != nullptr && original->solutionID > 0;

   // A solution needs a name
   if ( !edit && ( solution.solutionDesc.isEmpty() || solution.solutionDesc.startsWith( "New Sol" ) ) )
   {
      return reportForLegacyStatus( IUS_DB2::NOROWS, db, context, experimentID, channelID );
   }

   // The legacy save also wrote the local copy first, and ignored a failure
   solution.saveToDisk();

   const int constituents = solution.saveConstituents( db, context == Import && db->transactionActive() );
   if ( constituents != IUS_DB2::OK )
   {
      return reportForLegacyStatus( constituents, db, context, experimentID, channelID );
   }

   Base fresh;
   int  ownerID = US_Settings::us_inv_ID();
   if ( edit )
   {
      if ( base == nullptr || !base->valid )
      {
         fresh = readStored( db, original->solutionID );
         if ( !fresh.valid )
         {
            return failure( titleFor( context ),
                            QObject::tr( "The solution could not be read to save the change:\n" ) + db->lastError() );
         }
         if ( base != nullptr )
         {
            *base = fresh;
         }
      }
      const Base& use = ( base != nullptr ) ? *base : fresh;
      ownerID         = use.ownerID;
   }

   const qulonglong              expected = edit ? ( ( base != nullptr && base->valid ) ? base->revision : fresh.revision ) : 0;
   const US_Solution::SaveResult result   = solution.saveAtomic(
      db, ownerID, edit ? original : nullptr, expected, requestKey, context == Import && db->transactionActive() );
   Report report = reportForResult( result, context );
   if ( !report.stored )
   {
      return report;
   }

   if ( result.stored() )
   {
      solution.solutionID   = result.solutionID;
      solution.solutionGUID = result.solutionGUID;
      if ( base != nullptr )
      {
         base->revision = result.revision;
      }
   }
   else
   {
      solution.solutionID = original->solutionID;
   }
   solution.saveStatus = US_Solution::BOTH;

   if ( solution.saveSpectrum( db ) != IUS_DB2::OK )
   { // The solution is stored; a save repeated from the panel retries the spectrum
      return failure(
         titleFor( context ),
         QObject::tr( "The solution was saved, but its spectrum could not be saved.\nSave again to retry the spectrum." ) );
   }
   return report;
}
