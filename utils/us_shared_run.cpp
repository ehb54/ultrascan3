//! \file us_shared_run.cpp
#include "us_shared_run.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QObject>
#include <QUuid>

int US_SharedRun::listShared( QList<QStringList>& protdata, IUS_DB2* dbP, QString* error )
{
   protdata.clear();
   if ( error != nullptr )
   {
      error->clear();
   }

   QStringList qry;
   qry << "get_shared_protocol_desc";
   dbP->query( qry );

   if ( dbP->lastErrno() != IUS_DB2::OK )
   {
      if ( error != nullptr )
      {
         *error = dbP->lastError();
      }
      return -1;
   }

   while ( dbP->next() )
   {
      QString   pdbid = dbP->value( 0 ).toString();
      QString   pname = dbP->value( 1 ).toString();
      QDateTime date  = QDateTime::fromSecsSinceEpoch( dbP->value( 2 ).toLongLong() ).toUTC();
      QString   owner = dbP->value( 3 ).toString();

      protdata << ( QStringList() << pname << date.toString( "yyyy-MM-dd HH:mm" ) + " UTC" << pdbid
                                  << QObject::tr( "person %1" ).arg( owner ) );
   }

   return protdata.count();
}

bool US_SharedRun::readShared( int protocolID, QString* xml, QString* ownerID, IUS_DB2* dbP, QString* error )
{
   if ( xml != nullptr )
   {
      xml->clear();
   }
   if ( error != nullptr )
   {
      error->clear();
   }

   QStringList qry;
   qry << "get_protocol_info" << QString::number( protocolID );
   dbP->query( qry );

   if ( dbP->lastErrno() != IUS_DB2::OK || !dbP->next() )
   {
      if ( error != nullptr )
      {
         *error = dbP->lastError();
      }
      return false;
   }

   if ( xml != nullptr )
   {
      *xml = dbP->value( 3 ).toString();
   }
   if ( ownerID != nullptr )
   {
      *ownerID = dbP->value( 14 ).toString();
   }

   return true;
}

QString US_SharedRun::xmlDigest( const QString& xml )
{
   return QString::fromLatin1( QCryptographicHash::hash( xml.toUtf8(), QCryptographicHash::Sha256 ).toHex() );
}

QString US_SharedRun::newSubmissionId()
{
   return QUuid::createUuid().toString( QUuid::WithoutBraces );
}

bool US_SharedRun::needsAcceptance( bool sharedProtocol, int investigatorID, int signedInID )
{
   return sharedProtocol || investigatorID != signedInID;
}

QString US_SharedRun::statusText( int status )
{
   switch ( status )
   {
      case IUS_DB2::NOTPERMITTED:
         return QObject::tr( "You do not have permission to run this protocol for this investigator." );
      case IUS_DB2::INSERTDUP:
         return QObject::tr( "This submission was already accepted with different contents." );
      case IUS_DB2::CONSTRAINT_FAILED:
         return QObject::tr( "The submission request was incomplete." );
      case 526:
         return QObject::tr( "The protocol no longer exists." );
      case 561:
         return QObject::tr( "The protocol has changed since it was loaded. Load it again and review it." );
      default:
         return QObject::tr( "The run was not accepted (status %1)." ).arg( status );
   }
}

bool US_SharedRun::accept( int            protocolID,
                           int            investigatorID,
                           const QString& submissionID,
                           const QString& xml,
                           int*           acceptID,
                           IUS_DB2*       dbP,
                           QString*       error )
{
   if ( acceptID != nullptr )
   {
      *acceptID = 0;
   }
   if ( error != nullptr )
   {
      error->clear();
   }

   QStringList qry;
   qry << "access_run_accept" << QString::number( protocolID ) << QString::number( investigatorID ) << submissionID
       << xmlDigest( xml );

   QStringList row;
   int         status = dbP->statusQueryRow( qry, row );

   if ( status != IUS_DB2::OK )
   {
      if ( error != nullptr )
      {
         QString detail = dbP->lastError();
         *error         = statusText( status );
         if ( !detail.isEmpty() )
         {
            *error += "\n" + detail;
         }
      }
      return false;
   }

   if ( acceptID != nullptr && row.size() > 1 )
   {
      *acceptID = row[1].toInt();
   }

   return true;
}

int US_SharedRun::DeleteImpact::count( const QString& item ) const
{
   for ( const auto& entry : items )
   {
      if ( entry.first == item )
      {
         return entry.second;
      }
   }
   return 0;
}

QString US_SharedRun::refusalText( int status, const QString& detail )
{
   QString text = ( status == IUS_DB2::NOTPERMITTED )
                     ? QObject::tr( "The server refused this action: you do not have permission for it." )
                     : QObject::tr( "The server could not perform this action (status %1)." ).arg( status );
   if ( !detail.isEmpty() )
   {
      text += "\n" + detail;
   }
   return text;
}

bool US_SharedRun::deleteImpact( int experimentID, DeleteImpact* impact, IUS_DB2* dbP, QString* error, int* status )
{
   if ( impact != nullptr )
   {
      *impact = DeleteImpact();
   }
   if ( error != nullptr )
   {
      error->clear();
   }

   QStringList        qry;
   QStringList        first;
   QList<QStringList> rows;
   qry << "experiment_delete_impact" << QString::number( experimentID );
   int stat = dbP->statusQueryRows( qry, first, rows );
   if ( status != nullptr )
   {
      *status = stat;
   }

   if ( stat != IUS_DB2::OK )
   {
      if ( error != nullptr )
      {
         *error = refusalText( stat, dbP->lastError() );
      }
      return false;
   }

   if ( impact != nullptr )
   {
      impact->bound = first.size() > 1 && first[1].toInt() != 0;
      for ( const QStringList& row : rows )
      {
         if ( row.size() > 1 )
         {
            impact->items << qMakePair( row[0], row[1].toInt() );
         }
      }
   }

   return true;
}

QString US_SharedRun::impactText( const DeleteImpact& impact )
{
   // What goes with the raw data, in the server's order, with the label shown to the person
   static const QList<QPair<QString, QString>> labels = { { "editedData", QObject::tr( "edited data" ) },
                                                          { "model", QObject::tr( "models" ) },
                                                          { "noise", QObject::tr( "noise records" ) },
                                                          { "pcsa_modelrecs", QObject::tr( "PCSA model records" ) },
                                                          { "report", QObject::tr( "reports" ) },
                                                          { "reportDocument", QObject::tr( "report documents" ) },
                                                          { "HPCAnalysisRequest", QObject::tr( "analysis requests" ) },
                                                          { "autoflow", QObject::tr( "autoflow records" ) } };

   QStringList                                 lines;
   for ( const auto& label : labels )
   {
      int n = impact.count( label.first );
      if ( n > 0 )
      {
         lines << QObject::tr( "%1 %2" ).arg( n ).arg( label.second );
      }
   }

   QString text;
   if ( !lines.isEmpty() )
   {
      text = QObject::tr( "Deleting the raw data of this run also removes:\n" ) + lines.join( "\n" );
   }
   if ( impact.bound )
   {
      text = QObject::tr( "This run is bound to an accepted run. The server will not delete it.\n" ) + text;
   }
   return text;
}

bool US_SharedRun::discardRun( int acceptID, IUS_DB2* dbP, QString* error )
{
   if ( error != nullptr )
   {
      error->clear();
   }

   QStringList qry;
   qry << "access_run_discard" << QString::number( acceptID );
   int stat = dbP->statusQuery( qry );
   if ( stat != IUS_DB2::OK )
   {
      if ( error != nullptr )
      {
         *error = refusalText( stat, dbP->lastError() );
      }
      return false;
   }

   return true;
}
