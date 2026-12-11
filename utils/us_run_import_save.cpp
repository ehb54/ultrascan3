//! \file us_run_import_save.cpp
#include "us_run_import_save.h"
#include "us_convertio.h"

US_RunImportSave::Mode US_RunImportSave::modeFromCapabilities( bool queried, const QString& outcome, const QList<Operation>& operations )
{
   if ( queried && outcome == "OK" && operations.contains( Operation( "replace_run_data_in_import", contractVersion ) ) )
   {
      return Atomic;
   }
   return Legacy;
}

US_RunImportSave::Mode US_RunImportSave::chooseMode( IUS_DB2* db )
{
   db->resultQuery( QStringList( "import_run_capabilities" ) );
   if ( db->lastErrno() != IUS_DB2::OK )
   {
      return Legacy;
   }

   QString          outcome;
   QList<Operation> operations;
   while ( db->next() )
   {
      outcome = db->value( 0 ).toString();
      if ( outcome == "OK" )
      {
         operations << Operation( db->value( 1 ).toString(), db->value( 2 ).toInt() );
      }
   }
   return modeFromCapabilities( true, outcome, operations );
}

US_RunImportSave::ReplaceResult US_RunImportSave::replaceRunData( IUS_DB2* db, int experimentID, qlonglong expectedRevision )
{
   ReplaceResult result;

   QStringList q;
   q << "replace_run_data_in_import" << QString::number( contractVersion ) << QString::number( experimentID )
     << ( expectedRevision < 0 ? IUS_DB2::nullArgument() : QString::number( expectedRevision ) );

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
      result.detail  = QObject::tr( "the replace returned no outcome" );
      return result;
   }

   result.outcome      = db->value( 0 ).toString();
   result.revision     = db->value( 2 ).toULongLong();
   result.rawRemoved   = db->value( 3 ).toInt();
   result.editsRemoved = db->value( 4 ).toInt();

   if ( !result.replaced() )
   {
      // The procedure leaves its reason in the session, not in the result row
      db->rawQuery( "SELECT last_error()" );
      if ( db->next() )
      {
         result.detail = db->value( 0 ).toString();
      }
   }
   return result;
}

QString US_RunImportSave::messageForResult( const ReplaceResult& result )
{
   const QString& o = result.outcome;
   QString        reason;
   if ( o == "NOT_PERMITTED" )
   {
      reason = QObject::tr( "You may not replace the data of this run." );
   }
   else if ( o == "NOT_FOUND" )
   {
      reason = QObject::tr( "The run is no longer in the database." );
   }
   else if ( o == "STALE_REVISION" )
   {
      reason = QObject::tr( "The run was changed by someone else after it was read." );
   }
   else if ( o == "TRANSACTION_LOST" )
   {
      reason = QObject::tr( "The database ended the whole import, which can happen when two imports meet. Import again." );
   }
   else if ( o == "TRANSACTION_REQUIRED" )
   {
      reason = QObject::tr( "The import has no open transaction." );
   }
   else if ( o == "INCOMPATIBLE_CONTRACT" )
   {
      reason = QObject::tr( "The database does not support this import." );
   }
   else
   {
      reason = result.detail;
   }
   return QObject::tr( replaceFailedMessage ).arg( reason );
}

QString US_RunImportSave::writeRun( US_Experiment& experiment, QList<US_Convert::TripleInfo>& triples, const QString& dir, IUS_DB2* db )
{
   US_DB2Transaction transaction( db );
   QString           transactionError;
   if ( !transaction.begin( transactionError ) )
   {
      return QObject::tr( beginFailedMessage ).arg( transactionError );
   }
   const bool owned = transaction.owns();

   // An owned transaction ends here; a joined one is ended by its owner, who sees the returned text
   const auto fail = [&]( QString text ) -> QString
   {
      if ( owned )
      {
         QString rollbackError;
         if ( transaction.rollback( rollbackError ) )
         {
            text += QObject::tr( previousKeptMessage );
         }
         else
         {
            text += QObject::tr( rollbackUnconfirmedMessage ).arg( rollbackError );
         }
      }
      return text;
   };

   const ReplaceResult replaced = replaceRunData( db, experiment.expID );
   if ( !replaced.replaced() )
   {
      return fail( messageForResult( replaced ) );
   }

   const QString error = US_ConvertIO::writeTriples( experiment, triples, dir, db, true );
   if ( !error.isEmpty() )
   {
      return fail( error );
   }

   QString commitError;
   if ( !transaction.commit( commitError ) )
   {
      // Whether the commit took effect can be unknown, so the text does not promise the previous data
      QString text = QObject::tr( commitFailedMessage ).arg( commitError );
      QString rollbackError;
      if ( !transaction.rollback( rollbackError ) )
      {
         text += QObject::tr( rollbackUnconfirmedMessage ).arg( rollbackError );
      }
      return text;
   }
   return QString();
}

US_RunImportSave::Scope::Scope( IUS_DB2* db ) : db( db ), transaction( db )
{
}

US_RunImportSave::Scope::~Scope() = default;

bool US_RunImportSave::Scope::begin( QString& error )
{
   error.clear();
   if ( db == nullptr || chooseMode( db ) != Atomic )
   {
      return true;
   }
   if ( !transaction.begin( error ) )
   {
      return false;
   }
   active = true;
   return true;
}

bool US_RunImportSave::Scope::atomic() const
{
   return active;
}

bool US_RunImportSave::Scope::commit( QString& error )
{
   error.clear();
   return !active || transaction.commit( error );
}

bool US_RunImportSave::Scope::rollback( QString& error )
{
   error.clear();
   return !active || transaction.rollback( error );
}
