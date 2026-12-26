//! \file us_gmp_db_signing_store.cpp
#include "us_gmp_db_signing_store.h"
#include "us_db_unit_of_work.h"

#include "ius_db2.h"
#include "us_gmp_aggregate_version.h"
#include "us_gmp_assignment.h"
#include "us_gmp_esign_status.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDateTime>
#include <QSet>
#include <QXmlStreamReader>

#include <algorithm>

const char* const US_GmpDbSigningStore::kind         = "gmp.sign";
const char* const US_GmpDbSigningStore::reassignKind = "gmp.reassign";
const char* const US_GmpDbSigningStore::publishKind  = "gmp.publish";

namespace
{
// Server and client library error codes (mysqld_error.h, errmsg.h).
const int kLockWaitTimeout = 1205;
const int kDeadlock        = 1213;
const int kDuplicateKey    = 1062;
const int kServerGone      = 2006;
const int kServerLost      = 2013;

template< typename T >
US_GmpResult< T > fail( US_GmpStoreStatus status, const QString& error, const QString& reason = QString() )
{
   return US_GmpResult< T >::fail( status, error, reason );
}

//! A statement's failure: a lock wait timeout or a deadlock is Busy, any
//! other error Failed.
US_GmpStoreStatus statusOf( IUS_DB2& db )
{
   const int code = db.lastServerErrno();
   return code == kLockWaitTimeout || code == kDeadlock ? US_GmpStoreStatus::Busy : US_GmpStoreStatus::Failed;
}

QString literal( IUS_DB2& db, const QString& text )
{
   QByteArray       from = text.toUtf8();
   QByteArray       to;
   const unsigned long n = db.mysqlEscapeString( to, from, static_cast< unsigned long >( from.size() ) );
   return "'" + QString::fromUtf8( to.left( static_cast< int >( n ) ) ) + "'";
}

//! Runs \a sql, which returns no rows.
bool run( IUS_DB2& db, const QString& sql, QString& error )
{
   db.rawQuery( sql );
   if ( db.lastServerErrno() != 0 )
   {
      error = db.lastError();
      return false;
   }
   return true;
}

//! Runs \a sql and reads its rows, \a columns values each.  A null value is a
//! null QString.
bool rows( IUS_DB2& db, const QString& sql, int columns, QList< QStringList >& out, QString& error )
{
   out.clear();
   db.rawQuery( sql );
   if ( db.lastServerErrno() != 0 )
   {
      error = db.lastError();
      return false;
   }
   while ( db.next() )
   {
      QStringList row;
      for ( int i = 0; i < columns; ++i )
      {
         row << db.value( static_cast< unsigned >( i ) ).toString();
      }
      out << row;
   }
   return true;
}

//! The gmpReport aggregate's version, its rows read FOR UPDATE when \a lock.
//! \a reportIDs receives the run's report row IDs.
bool aggregateVersion( IUS_DB2& db, int run, bool lock, QByteArray& version, QStringList& reportIDs, QString& error )
{
   QList< US_GmpAggregateTable > tables;
   reportIDs.clear();
   for ( const US_GmpAggregateVersion::TableSpec& t : US_GmpAggregateVersion::gmpReportTables() )
   {
      US_GmpAggregateTable table{ t.table, {} };
      const QString        sql = QString( "SELECT %1, rowVersion FROM %2 WHERE %3 = %4 ORDER BY %1%5" )
                              .arg( t.key, t.table, t.runColumn, QString::number( run ), lock ? " FOR UPDATE" : "" );
      if ( !rows( db, sql, 2, table.rows, error ) )
      {
         return false;
      }
      if ( reportIDs.isEmpty() && QString( t.table ) == "autoflowGMPReport" )
      {
         for ( const QStringList& r : table.rows )
         {
            reportIDs << r.value( 0 );
         }
      }
      tables << table;
   }
   version = US_GmpAggregateVersion::version( US_GmpAggregateVersion::gmpReport, tables, error );
   return !version.isEmpty();
}

//! The store status for a unit of work's failure.  A lock wait timeout or
//! deadlock is Busy with no reason, which rerun() runs again.
template< typename T >
US_GmpResult< T > failed( const US_DbUnitOfWork& w )
{
   switch ( w.failure() )
   {
      case US_DbUnitOfWork::Failure::Busy: return fail< T >( US_GmpStoreStatus::Busy, w.error() );
      case US_DbUnitOfWork::Failure::Duplicate: return fail< T >( US_GmpStoreStatus::Duplicate, w.error() );
      case US_DbUnitOfWork::Failure::Unknown: return fail< T >( US_GmpStoreStatus::Unknown, w.error() );
      case US_DbUnitOfWork::Failure::NotPermitted: return fail< T >( US_GmpStoreStatus::Refused, w.error(), "not_permitted" );
      default: return fail< T >( US_GmpStoreStatus::Failed, w.error() );
   }
}

//! Whether \a r ended in a lock wait timeout or deadlock, and is run again.
template< typename T >
bool lockBusy( const US_GmpResult< T >& r )
{
   return r.status == US_GmpStoreStatus::Busy && r.reason.isEmpty();
}

//! The gmpReport aggregate's version, its rows locked by \a w.
bool aggregateVersion( US_DbUnitOfWork& w, int run, QByteArray& version, QStringList& reportIDs )
{
   QList< US_GmpAggregateTable > tables;
   reportIDs.clear();
   for ( const US_GmpAggregateVersion::TableSpec& t : US_GmpAggregateVersion::gmpReportTables() )
   {
      US_GmpAggregateTable table{ t.table, {} };
      const QString        sql = QString( "SELECT %1, rowVersion FROM %2 WHERE %3 = %4 ORDER BY %1 FOR UPDATE" )
                              .arg( t.key, t.table, t.runColumn, QString::number( run ) );
      if ( !w.lock( US_DbUnitOfWork::Lock::Report, sql, 2, table.rows ) )
      {
         return false;
      }
      if ( reportIDs.isEmpty() && QString( t.table ) == "autoflowGMPReport" )
      {
         for ( const QStringList& r : table.rows )
         {
            reportIDs << r.value( 0 );
         }
      }
      tables << table;
   }
   QString error;
   version = US_GmpAggregateVersion::version( US_GmpAggregateVersion::gmpReport, tables, error );
   return !version.isEmpty();
}

QByteArray fileSha256( const QString& path, bool& ok )
{
   QFile              f( path );
   QCryptographicHash hash( QCryptographicHash::Sha256 );
   ok = f.open( QIODevice::ReadOnly ) && hash.addData( &f );
   return hash.result().toHex();
}

//! A procedure's status row; anything but 0 is a failure.
bool procedure( IUS_DB2& db, const QStringList& call, QString& error )
{
   const int status = db.statusQuery( call );
   if ( status != IUS_DB2::OK )
   {
      error = QString( "%1 returned %2: %3" ).arg( call.value( 0 ) ).arg( status ).arg( db.lastError() );
      return false;
   }
   return true;
}

bool upload( IUS_DB2& db, const QString& path, const char* name, int id, QString& error )
{
   const int status = db.writeBlobToDB( path, name, id );
   if ( status != IUS_DB2::OK )
   {
      error = QString( "%1 returned %2: %3" ).arg( name ).arg( status ).arg( db.lastError() );
      return false;
   }
   return true;
}

bool download( IUS_DB2& db, const QString& path, const char* name, int id, QString& error )
{
   const int status = db.readBlobFromDB( path, name, id );
   if ( status != IUS_DB2::OK )
   {
      error = QString( "%1 returned %2: %3" ).arg( name ).arg( status ).arg( db.lastError() );
      return false;
   }
   return true;
}
} // namespace

US_GmpDbSigningStore::US_GmpDbSigningStore( Connect connect, const QString& client, int lockWaitSeconds )
   : connect( std::move( connect ) ), client( client ), lockWaitSeconds( lockWaitSeconds )
{
}

US_GmpResult< US_GmpSnapshot > US_GmpDbSigningStore::read( int reportID, int autoflowID, const QString& dir )
{
   using R = US_GmpResult< US_GmpSnapshot >;
   QString                          error;
   const std::unique_ptr< IUS_DB2 > db = connect( error );
   if ( !db )
   {
      return fail< US_GmpSnapshot >( US_GmpStoreStatus::Failed, "Could not connect: " + error );
   }
   IUS_DB2& d = *db;
   if ( !run( d, QString( "SET @US3_COORDINATED = 1, SESSION innodb_lock_wait_timeout = %1" ).arg( lockWaitSeconds ), error ) )
   {
      return fail< US_GmpSnapshot >( statusOf( d ), error );
   }

   // The version before and after every read: if it moved, what was read
   // may be from two versions.
   QByteArray  before, after;
   QStringList reportIDs;
   if ( !aggregateVersion( d, autoflowID, false, before, reportIDs, error ) )
   {
      return fail< US_GmpSnapshot >( statusOf( d ), error );
   }

   US_GmpSnapshot       s;
   QList< QStringList > found;
   if ( !rows( d,
               QString( "SELECT autoflowHistoryID, autoflowHistoryName, fileNamePdf, data IS NULL, html_s IS NULL "
                        "FROM autoflowGMPReport WHERE ID = %1" )
                  .arg( reportID ),
               5, found, error ) )
   {
      return fail< US_GmpSnapshot >( statusOf( d ), error );
   }
   if ( found.isEmpty() || found[ 0 ][ 0 ].toInt() != autoflowID )
   {
      return fail< US_GmpSnapshot >( US_GmpStoreStatus::NotFound, "No such report for the run" );
   }
   // A report stored without its archive or HTML cannot be signed until it is
   // generated again; downloading a NULL blob would fail as if it were retryable.
   if ( found[ 0 ][ 3 ] == "1" )
   {
      return fail< US_GmpSnapshot >( US_GmpStoreStatus::Refused, "The report has no stored archive", "report_archive_missing" );
   }
   if ( found[ 0 ][ 4 ] == "1" )
   {
      return fail< US_GmpSnapshot >( US_GmpStoreStatus::Refused, "The report has no stored HTML", "report_html_missing" );
   }
   s.reportID    = reportID;
   s.autoflowID  = autoflowID;
   s.runName     = found[ 0 ][ 1 ];
   s.fileNamePdf = found[ 0 ][ 2 ];
   s.archivePath = QDir( dir ).filePath( "GMP_Report_from_DB.tar" );
   s.htmlPath    = QDir( dir ).filePath( "html_string.html" );
   if ( !download( d, s.archivePath, "download_gmpReportData", reportID, error ) ||
        !download( d, s.htmlPath, "download_gmpReportData_html", reportID, error ) )
   {
      return fail< US_GmpSnapshot >( statusOf( d ), error );
   }

   if ( !rows( d,
               QString( "SELECT ID, operatorListJson, reviewersListJson, approversListJson, eSignStatusJson, eSignStatusAll "
                        "FROM autoflowGMPReportEsign WHERE autoflowID = %1" )
                  .arg( autoflowID ),
               6, found, error ) )
   {
      return fail< US_GmpSnapshot >( statusOf( d ), error );
   }
   if ( !found.isEmpty() )
   {
      s.eSignID         = found[ 0 ][ 0 ].toInt();
      s.operatorsJson   = found[ 0 ][ 1 ];
      s.reviewersJson   = found[ 0 ][ 2 ];
      s.approversJson   = found[ 0 ][ 3 ];
      s.eSignStatusJson = found[ 0 ][ 4 ];
      s.eSignStatusAll  = found[ 0 ][ 5 ];
   }
   if ( !rows( d, QString( "SELECT eSignStatusJson FROM autoflowGMPReportEsignHistory WHERE autoflowID = %1" ).arg( autoflowID ),
               1, found, error ) )
   {
      return fail< US_GmpSnapshot >( statusOf( d ), error );
   }
   if ( !found.isEmpty() )
   {
      s.hasHistory        = true;
      s.historyStatusJson = found[ 0 ][ 0 ];
   }

   // The trusted base PDF digest: the published custom revision's, where the custom tables exist.
   if ( !rows( d,
               "SELECT COUNT(*) FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() "
               "AND TABLE_NAME IN ( 'gmpCustomReportRun', 'gmpCustomReportRevision' )",
               1, found, error ) )
   {
      return fail< US_GmpSnapshot >( statusOf( d ), error );
   }
   if ( !found.isEmpty() && found[ 0 ][ 0 ] == "2" )
   {
      if ( !rows( d,
                  QString( "SELECT v.pdfSHA256 FROM gmpCustomReportRun r JOIN gmpCustomReportRevision v "
                           "ON v.autoflowID = r.autoflowID AND v.revision = r.publishedRevision "
                           "WHERE r.autoflowID = %1 AND r.reportID = %2 AND r.state = 'PUBLISHED'" )
                     .arg( autoflowID )
                     .arg( reportID ),
                  1, found, error ) )
      {
         return fail< US_GmpSnapshot >( statusOf( d ), error );
      }
      if ( !found.isEmpty() )
      {
         s.basePdfSha256 = found[ 0 ][ 0 ].toLower().toLatin1();
      }
   }

   if ( !aggregateVersion( d, autoflowID, false, after, reportIDs, error ) )
   {
      return fail< US_GmpSnapshot >( statusOf( d ), error );
   }
   if ( after != before )
   {
      return fail< US_GmpSnapshot >( US_GmpStoreStatus::Busy, "The report changed while it was read", "report_changing" );
   }
   s.aggregateVersion = before;
   return R::ok( s );
}

US_GmpResult< US_GmpOperation > US_GmpDbSigningStore::findOperation( const QUuid& operationID )
{
   using R = US_GmpResult< US_GmpOperation >;
   QString                          error;
   const std::unique_ptr< IUS_DB2 > db = connect( error );
   if ( !db )
   {
      return fail< US_GmpOperation >( US_GmpStoreStatus::Failed, "Could not connect: " + error );
   }
   IUS_DB2& d = *db;
   if ( !run( d, QString( "SET SESSION innodb_lock_wait_timeout = %1" ).arg( lockWaitSeconds ), error ) )
   {
      return fail< US_GmpOperation >( statusOf( d ), error );
   }

   // A locking read waits for a commit of this operation still in progress,
   // so a record about to be committed is not reported missing.
   QList< QStringList > found;
   if ( !rows( d,
               QString( "SELECT requestSHA256, receipt, kind FROM operationRecord WHERE operationID = %1 LOCK IN SHARE MODE" )
                  .arg( literal( d, operationID.toString( QUuid::WithoutBraces ) ) ),
               3, found, error ) )
   {
      return fail< US_GmpOperation >( statusOf( d ), error );
   }
   if ( found.isEmpty() )
   {
      return fail< US_GmpOperation >( US_GmpStoreStatus::NotFound, "" );
   }
   US_GmpOperation op;
   op.requestSha256 = found[ 0 ][ 0 ].toLatin1();
   if ( found[ 0 ][ 2 ] != kind )
   {
      // Another kind of operation under this ID is a different request.
      op.requestSha256.clear();
      return R::ok( op );
   }
   if ( !US_GmpSignResult::fromJson( found[ 0 ][ 1 ].toUtf8(), op.receipt ) )
   {
      return fail< US_GmpOperation >( US_GmpStoreStatus::Failed, "The operation record's receipt cannot be read" );
   }
   return R::ok( op );
}

US_DbUnitOfWork::Operation US_GmpDbSigningStore::operation( const QUuid& id, const QString& kind, int run, int acting,
                                                           const QByteArray& requestSha256, const QStringList& procedures ) const
{
   US_DbUnitOfWork::Operation op;
   op.id              = id;
   op.kind            = kind;
   op.roots           = QString( "[{\"aggregate\":\"gmpReport\",\"id\":%1}]" ).arg( run );
   op.actingPersonID  = acting;
   op.requestSha256   = requestSha256;
   op.client          = client;
   op.lockWaitSeconds = lockWaitSeconds;
   op.procedures      = QSet< QString >( procedures.begin(), procedures.end() );
   return op;
}

US_GmpResult< US_GmpSignResult > US_GmpDbSigningStore::commit( const US_GmpSnapshot& snapshot, const US_GmpPrepared& prepared )
{
   return US_DbUnitOfWork::rerun( [ & ] { return commitOnce( snapshot, prepared ); }, lockBusy< US_GmpSignResult > );
}

US_GmpResult< US_GmpSignResult > US_GmpDbSigningStore::commitOnce( const US_GmpSnapshot& snapshot, const US_GmpPrepared& prepared )
{
   using R = US_GmpResult< US_GmpSignResult >;
   QString                          error;
   const std::unique_ptr< IUS_DB2 > db = connect( error );
   if ( !db )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "Could not connect: " + error );
   }
   IUS_DB2&      d   = *db;
   const int     run = snapshot.autoflowID;
   const QString op  = literal( d, prepared.operationID.toString( QUuid::WithoutBraces ) );

   // Attribution: the signer, not the service person, through this client.

   US_DbUnitOfWork w( d, operation( prepared.operationID, kind, run, prepared.signer.personID, prepared.requestSha256,
                                  { "update_gmp_review_record_by_esigner", "upload_gmpReportEsignData", "upload_gmpReportData", "new_gmp_review_history_record", "delete_gmp_review_record_by_id" } ) );
   if ( !w.begin() )
   {
      return failed< US_GmpSignResult >( w );
   }

   // The run lock.  Signing refuses while another holder claims reporting,
   // or while either stage holds a STARTED written before claims existed.
   QList< QStringList > found;
   if ( !w.lock( US_DbUnitOfWork::Lock::RunLock,
               QString( "SELECT reporting, esigning, IF( claim_is_owned( reporting ), NOT claim_is_expired( reporting ), 0 ) "
                        "FROM autoflowStages WHERE autoflowID = %1 FOR UPDATE" )
                  .arg( run ), 3, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( found.isEmpty() )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The run has no stages row", "run_missing" );
   }
   if ( found[ 0 ][ 0 ] == "STARTED" || found[ 0 ][ 1 ] == "STARTED" || found[ 0 ][ 2 ] == "1" )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Busy, "The run is being reported or signed", "run_locked" );
   }

   // The report, e-sign and e-sign history rows.
   QByteArray  version;
   QStringList reportIDs;
   if ( !aggregateVersion( w, run, version, reportIDs ) )
   {
      return failed< US_GmpSignResult >( w );
   }

   // The signer, as they are now.
   if ( !w.lock( US_DbUnitOfWork::Lock::Person,
               QString( "SELECT personGUID, activated, account_enabled, userlevel FROM people WHERE personID = %1 "
                        "LOCK IN SHARE MODE" )
                  .arg( prepared.signer.personID ), 4, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( found.isEmpty() || found[ 0 ][ 0 ] != prepared.signer.personGUID )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The signer is not this person", "unknown_signer" );
   }
   if ( found[ 0 ][ 1 ].toInt() == 0 || found[ 0 ][ 2 ].toInt() == 0 )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The signer's account is not active", "inactive" );
   }
   if ( found[ 0 ][ 3 ].toInt() < 2 )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The signer is below analyst level", "below_analyst" );
   }

   // The operation record, after the locks: a concurrent attempt with this
   // ID waits here, then finds the key taken.
   if ( !w.record() )
   {
      if ( w.failure() == US_DbUnitOfWork::Failure::Duplicate )
      {
         return fail< US_GmpSignResult >( US_GmpStoreStatus::Duplicate, "The operation was already recorded" );
      }
      return failed< US_GmpSignResult >( w );
   }

   if ( version != snapshot.aggregateVersion || !reportIDs.contains( QString::number( snapshot.reportID ) ) ||
        snapshot.eSignID == 0 )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Changed, "The report changed after it was read", "report_changed" );
   }

   // The writes, each through its procedure.
   const QString eSignID = QString::number( snapshot.eSignID );
   if ( !w.call( QStringList() << "update_gmp_review_record_by_esigner" << eSignID << QString::number( run )
                                  << prepared.eSignStatusJson << prepared.eSignStatusAll ) ||
        !w.upload( prepared.sheetPath, "upload_gmpReportEsignData", snapshot.eSignID ) ||
        !w.upload( prepared.archivePath, "upload_gmpReportData", snapshot.reportID ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( prepared.isFinal() && ( !w.call( QStringList() << "new_gmp_review_history_record" << eSignID ) ||
                                !w.call( QStringList() << "delete_gmp_review_record_by_id" << eSignID ) ) )
   {
      return failed< US_GmpSignResult >( w );
   }

   // The writes landed: the state, the sheet and the archive read back.
   bool             ok         = false;
   const QByteArray sheetSha   = fileSha256( prepared.sheetPath, ok );
   bool             archiveOk  = false;
   const QByteArray archiveSha = fileSha256( prepared.archivePath, archiveOk );
   if ( !ok || !archiveOk )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "Could not read the files written" );
   }
   const QString table = prepared.isFinal() ? "autoflowGMPReportEsignHistory" : "autoflowGMPReportEsign";
   if ( !w.read(
               QString( "SELECT eSignStatusJson, eSignStatusAll, SHA2( data, 256 ), "
                        "( SELECT COUNT(*) FROM autoflowGMPReportEsign WHERE ID = %1 ), "
                        "( SELECT SHA2( data, 256 ) FROM autoflowGMPReport WHERE ID = %2 ) "
                        "FROM %3 WHERE ID = %1 AND autoflowID = %4" )
                  .arg( eSignID, QString::number( snapshot.reportID ), table, QString::number( run ) ), 5, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( found.size() != 1 || found[ 0 ][ 0 ] != prepared.eSignStatusJson || found[ 0 ][ 1 ] != prepared.eSignStatusAll ||
        found[ 0 ][ 2 ].toLatin1() != sheetSha || found[ 0 ][ 3 ].toInt() != ( prepared.isFinal() ? 0 : 1 ) ||
        found[ 0 ][ 4 ].toLatin1() != archiveSha )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The signature did not read back as written" );
   }

   if ( !w.setReceipt( prepared.receipt.toJson() ) )
   {
      return failed< US_GmpSignResult >( w );
   }

   if ( !w.commit() )
   {
      return failed< US_GmpSignResult >( w );
   }
   return R::ok( prepared.receipt );
}

US_GmpResult< QByteArray > US_GmpDbSigningStore::version( int autoflowID )
{
   using R = US_GmpResult< QByteArray >;
   QString                          error;
   const std::unique_ptr< IUS_DB2 > db = connect( error );
   if ( !db )
   {
      return fail< QByteArray >( US_GmpStoreStatus::Failed, "Could not connect: " + error );
   }
   QByteArray  version;
   QStringList reportIDs;
   if ( !aggregateVersion( *db, autoflowID, false, version, reportIDs, error ) )
   {
      return fail< QByteArray >( statusOf( *db ), error );
   }
   return R::ok( version );
}

US_GmpResult< US_GmpSignResult > US_GmpDbSigningStore::reassign( const US_GmpReassignment& r )
{
   return US_DbUnitOfWork::rerun( [ & ] { return reassignOnce( r ); }, lockBusy< US_GmpSignResult > );
}

US_GmpResult< US_GmpSignResult > US_GmpDbSigningStore::reassignOnce( const US_GmpReassignment& r )
{
   using R = US_GmpResult< US_GmpSignResult >;
   QString                          error;
   const std::unique_ptr< IUS_DB2 > db = connect( error );
   if ( !db )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "Could not connect: " + error );
   }
   IUS_DB2&      d   = *db;
   const int     run = r.autoflowID;
   const QString op  = literal( d, r.operationID.toString( QUuid::WithoutBraces ) );


   US_DbUnitOfWork w( d, operation( r.operationID, reassignKind, run, r.admin.personID, r.requestSha256,
                                  { "new_gmp_review_record", "update_autoflow_with_gmpReviewID", "update_gmp_review_record_by_admin" } ) );
   if ( !w.begin() )
   {
      return failed< US_GmpSignResult >( w );
   }

   // The same locks, in the same order, as a signature.
   QList< QStringList > found;
   if ( !w.lock( US_DbUnitOfWork::Lock::RunLock,
               QString( "SELECT reporting, esigning, IF( claim_is_owned( reporting ), NOT claim_is_expired( reporting ), 0 ) "
                        "FROM autoflowStages WHERE autoflowID = %1 FOR UPDATE" )
                  .arg( run ), 3, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( found.isEmpty() )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The run has no stages row", "run_missing" );
   }
   if ( found[ 0 ][ 0 ] == "STARTED" || found[ 0 ][ 1 ] == "STARTED" || found[ 0 ][ 2 ] == "1" )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Busy, "The run is being reported or signed", "run_locked" );
   }
   QByteArray  version;
   QStringList reportIDs;
   if ( !aggregateVersion( w, run, version, reportIDs ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( !w.lock( US_DbUnitOfWork::Lock::Person,
               QString( "SELECT personGUID, activated, account_enabled FROM people WHERE personID = %1 LOCK IN SHARE MODE" )
                  .arg( r.admin.personID ), 3, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( found.isEmpty() || found[ 0 ][ 0 ] != r.admin.personGUID )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The administrator is not this person", "unknown_signer" );
   }
   if ( found[ 0 ][ 1 ].toInt() == 0 || found[ 0 ][ 2 ].toInt() == 0 )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The administrator's account is not active", "inactive" );
   }

   if ( !w.record() )
   {
      if ( w.failure() != US_DbUnitOfWork::Failure::Duplicate )
      {
         return failed< US_GmpSignResult >( w );
      }
      // Another attempt recorded this ID first, and has committed: the insert
      // waited for its lock.  The same reassignment gets its receipt.
      if ( !rows( d,
                  QString( "SELECT requestSHA256, receipt, kind FROM operationRecord WHERE operationID = %1 LOCK IN SHARE MODE" )
                     .arg( op ),
                  3, found, error ) )
      {
         return fail< US_GmpSignResult >( statusOf( d ), error );
      }
      US_GmpSignResult receipt;
      if ( found.isEmpty() || found[ 0 ][ 2 ] != reassignKind || found[ 0 ][ 0 ].toLatin1() != r.requestSha256 ||
           !US_GmpSignResult::fromJson( found[ 0 ][ 1 ].toUtf8(), receipt ) )
      {
         return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The operation ID belongs to a different request",
                                          "request_mismatch" );
      }
      return R::ok( receipt );
   }

   if ( version != r.expectedVersion )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Changed, "The report changed after it was read", "report_changed" );
   }
   if ( !w.read(
               QString( "SELECT ID FROM autoflowGMPReportEsign WHERE autoflowID = %1 UNION ALL "
                        "SELECT 0 FROM autoflowGMPReportEsignHistory WHERE autoflowID = %1" )
                  .arg( run ), 1, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   QString eSignID = found.isEmpty() ? QString() : found[ 0 ][ 0 ];
   if ( eSignID == "0" )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "Every signature has been collected", "all_signed" );
   }
   US_GmpEsignStatus proposed;
   US_GmpEsignStatus stored;
   QString           parseError;
   if ( !eSignID.isEmpty() )
   {
      if ( !w.read(
              QString( "SELECT eSignStatusJson FROM autoflowGMPReportEsign WHERE ID = %1 FOR UPDATE" ).arg( eSignID ), 1, found ) )
      {
         return failed<US_GmpSignResult>( w );
      }
      if ( found.size() != 1 || !US_GmpEsignStatus::parse( found[0][0], stored, parseError ) )
      {
         return fail<US_GmpSignResult>( US_GmpStoreStatus::Failed, "Cannot read existing signatures" );
      }
   }
   if ( !US_GmpEsignStatus::parse( r.eSignStatusJson, proposed, parseError ) || !stored.sameSignatures( proposed ) )
   {
      return fail<US_GmpSignResult>(
         US_GmpStoreStatus::Refused, "Reassignment must preserve every signature", "signatures_changed" );
   }
   if ( eSignID.isEmpty() )
   {
      // The run has no e-sign row yet: create it and link the run to it.
      if ( !w.call( QStringList() << "new_gmp_review_record" << QString::number( run ) << r.autoflowName << r.operatorsJson
                                     << r.reviewersJson << r.approversJson << r.smeJson << r.logJson ) )
      {
         return failed< US_GmpSignResult >( w );
      }
      const int created = d.lastInsertID();
      if ( created <= 0 )
      {
         return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The e-signature record was not created" );
      }
      eSignID = QString::number( created );
      if ( !w.call( QStringList() << "update_autoflow_with_gmpReviewID" << QString::number( run ) << eSignID ) )
      {
         return failed< US_GmpSignResult >( w );
      }
      if ( !w.read(
                  QString( "SELECT ( SELECT COUNT(*) FROM autoflow WHERE ID = %1 AND gmpReviewID = %2 ) + "
                           "( SELECT COUNT(*) FROM autoflowHistory WHERE ID = %1 AND gmpReviewID = %2 )" )
                     .arg( QString::number( run ), eSignID ), 1, found ) )
      {
         return failed< US_GmpSignResult >( w );
      }
      if ( found.size() != 1 || found[ 0 ][ 0 ].toInt() != 1 )
      {
         return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The run was not linked to its e-signature record" );
      }
   }

   if ( !w.call( QStringList() << "update_gmp_review_record_by_admin" << eSignID << QString::number( run ) << r.operatorsJson
                                  << r.reviewersJson << r.approversJson << r.smeJson << r.eSignStatusJson << r.logJson ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( !w.read(
               QString( "SELECT operatorListJson, reviewersListJson, approversListJson, smeListJson, eSignStatusJson, "
                        "createUpdateLogJson FROM autoflowGMPReportEsign WHERE ID = %1 AND autoflowID = %2" )
                  .arg( eSignID, QString::number( run ) ), 6, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( found.size() != 1 ||
        found[ 0 ] != QStringList{ r.operatorsJson, r.reviewersJson, r.approversJson, r.smeJson, r.eSignStatusJson, r.logJson } )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The reassignment did not read back as written" );
   }

   // The receipt names who signs next.
   US_GmpSignResult receipt = US_GmpSignResult::make( US_GmpOutcome::Completed, "", "The signers were reassigned" );
   const QJsonArray toSign  = QJsonDocument::fromJson( r.eSignStatusJson.toUtf8() ).object().value( "to_sign" ).toArray();
   receipt.nextSignerID     = toSign.isEmpty() ? 0 : toSign.at( 0 ).toString().section( '.', 0, 0 ).toInt();
   if ( !w.setReceipt( receipt.toJson() ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( !w.commit() )
   {
      return failed< US_GmpSignResult >( w );
   }
   return R::ok( receipt );
}

QByteArray US_GmpPublication::requestSha256() const
{
   bool             archiveOk = false, htmlOk = false;
   const QByteArray archive   = fileSha256( archivePath, archiveOk );
   const QByteArray html      = fileSha256( htmlPath, htmlOk );
   if ( !archiveOk || !htmlOk )
   {
      return QByteArray();
   }
   QJsonObject o;
   if ( !resultsPath.isEmpty() )
   {
      bool             resultsOk = false;
      const QByteArray results   = fileSha256( resultsPath, resultsOk );
      if ( !resultsOk )
      {
         return QByteArray();
      }
      o.insert( "results_sha256", QString::fromLatin1( results ) );
   }
   o.insert( "reporter_person_id", reporter.personID );
   o.insert( "reporter_guid", reporter.personGUID );
   o.insert( "autoflow_id", autoflowID );
   o.insert( "autoflow_status_id", autoflowStatusID );
   o.insert( "run_name", runName );
   o.insert( "protocol_name", protocolName );
   o.insert( "file_name_pdf", fileNamePdf );
   o.insert( "archive_sha256", QString::fromLatin1( archive ) );
   o.insert( "html_sha256", QString::fromLatin1( html ) );
   o.insert( "reporting", reportingJson );
   return QCryptographicHash::hash( QJsonDocument( o ).toJson( QJsonDocument::Compact ), QCryptographicHash::Sha256 ).toHex();
}

US_GmpResult< US_GmpSignResult > US_GmpDbSigningStore::publish( const US_GmpPublication& p )
{
   return US_DbUnitOfWork::rerun( [ & ] { return publishOnce( p ); }, lockBusy< US_GmpSignResult > );
}

US_GmpResult< US_GmpSignResult > US_GmpDbSigningStore::publishOnce( const US_GmpPublication& p )
{
   using R                        = US_GmpResult< US_GmpSignResult >;
   const QByteArray requestSha256 = p.requestSha256();
   if ( requestSha256.isEmpty() )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "Could not read the report files" );
   }
   QString                          error;
   const std::unique_ptr< IUS_DB2 > db = connect( error );
   if ( !db )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "Could not connect: " + error );
   }
   IUS_DB2&      d   = *db;
   const int     run = p.autoflowID;
   const QString op  = literal( d, p.operationID.toString( QUuid::WithoutBraces ) );


   // A retry of a committed write gets its receipt, though the run has since
   // moved on.  A locking read waits for a commit of it still in progress.
   const auto recorded = [&]( US_GmpResult< US_GmpSignResult >& out ) -> bool
   {
      QList< QStringList > record;
      if ( !rows( d,
                  QString( "SELECT requestSHA256, receipt, kind FROM operationRecord WHERE operationID = %1 LOCK IN SHARE MODE" )
                     .arg( op ),
                  3, record, error ) )
      {
         out = fail< US_GmpSignResult >( statusOf( d ), error );
         return true;
      }
      if ( record.isEmpty() )
      {
         return false;
      }
      US_GmpSignResult receipt;
      if ( record[ 0 ][ 2 ] != publishKind || record[ 0 ][ 0 ].toLatin1() != requestSha256 ||
           !US_GmpSignResult::fromJson( record[ 0 ][ 1 ].toUtf8(), receipt ) )
      {
         out = fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The operation ID belongs to a different request",
                                         "request_mismatch" );
         return true;
      }
      out = R::ok( receipt );
      return true;
   };
   US_GmpResult< US_GmpSignResult > earlier;
   if ( recorded( earlier ) )
   {
      return earlier;
   }

   US_DbUnitOfWork w( d, operation( p.operationID, publishKind, run, p.reporter.personID, requestSha256,
                                  { "delete_autoflow_record_by_id", "new_autoflow_gmp_report_record", "new_autoflow_history_record", "update_autoflowStatusReport_record", "update_autoflow_at_report_from", "update_gmp_review_record_by_esigner", "upload_gmpReportData", "upload_gmpReportData_html", "upload_gmpReportData_results" } ) );
   if ( !w.begin() )
   {
      return failed< US_GmpSignResult >( w );
   }

   // The run lock.  A report is written once: a reporting stage that is
   // taken, started or done means it is being or has been written.
   QList< QStringList > found;
   if ( !w.lock( US_DbUnitOfWork::Lock::RunLock, QString( "SELECT reporting, esigning FROM autoflowStages WHERE autoflowID = %1 FOR UPDATE" ).arg( run ), 2, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( found.isEmpty() )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The run has no stages row", "run_missing" );
   }
   if ( found[ 0 ][ 0 ] != "unknown" )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The run's report is being or has been written",
                                       "report_exists" );
   }
   if ( found[ 0 ][ 1 ] == "STARTED" )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Busy, "The run is being signed", "run_locked" );
   }

   // The run moves to E-SIGNATURES from REPORT; one already there stays.
   // The run row comes next in the lock order, before the report rows.
   if ( !w.lock( US_DbUnitOfWork::Lock::Run,
                 QString( "SELECT status, COALESCE( failedID, 0 ) FROM autoflow WHERE ID = %1 FOR UPDATE" ).arg( run ), 2, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( found.isEmpty() )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The run is not in progress", "run_missing" );
   }
   const QString runStatus = found[ 0 ][ 0 ];
   // Someone may have marked the run failed while its report was generated.
   if ( found[ 0 ][ 1 ] != "0" )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The run is marked failed; no report is published for it",
                                       "run_failed" );
   }
   if ( runStatus != "REPORT" && runStatus != "E-SIGNATURES" )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The run is at " + runStatus + ", not ready for its report",
                                       "run_not_reportable" );
   }

   QByteArray  version;
   QStringList reportIDs;
   if ( !aggregateVersion( w, run, version, reportIDs ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( !w.lock( US_DbUnitOfWork::Lock::Person,
               QString( "SELECT personGUID, activated, account_enabled FROM people WHERE personID = %1 LOCK IN SHARE MODE" )
                  .arg( p.reporter.personID ), 3, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( found.isEmpty() || found[ 0 ][ 0 ] != p.reporter.personGUID )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The reporter is not this person", "unknown_signer" );
   }
   if ( found[ 0 ][ 1 ].toInt() == 0 || found[ 0 ][ 2 ].toInt() == 0 )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The reporter's account is not active", "inactive" );
   }

   if ( !w.record() )
   {
      if ( w.failure() != US_DbUnitOfWork::Failure::Duplicate )
      {
         return failed< US_GmpSignResult >( w );
      }
      // Another attempt with this ID committed first.
      US_GmpResult< US_GmpSignResult > other;
      if ( recorded( other ) )
      {
         return other;
      }
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The operation was recorded but cannot be read" );
   }
   if ( !reportIDs.isEmpty() )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The run already has a report", "report_exists" );
   }

   // Signing starts from the assigned lists, in order, with nothing signed.
   if ( !w.read(
               QString( "SELECT ID, operatorListJson, reviewersListJson, approversListJson "
                        "FROM autoflowGMPReportEsign WHERE autoflowID = %1" )
                  .arg( run ), 4, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( found.isEmpty() )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The run has no e-signature record", "esign_record_missing" );
   }
   const QString eSignID = found[ 0 ][ 0 ];
   QJsonArray    toSign;
   for ( int list = 1; list <= 3; ++list )
   {
      for ( const QJsonValue& v : QJsonDocument::fromJson( found[ 0 ][ list ].toUtf8() ).array() )
      {
         toSign.append( v.toString() );
      }
   }
   if ( toSign.isEmpty() )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "No one is assigned to sign the report", "no_signers" );
   }
   QJsonObject start;
   start.insert( "to_sign", toSign );
   const QString eSignStatusJson = QString::fromUtf8( QJsonDocument( start ).toJson( QJsonDocument::Compact ) );

   // The writes, each through its procedure.
   if ( !w.call( QStringList() << "new_autoflow_gmp_report_record" << QString::number( run ) << p.runName << p.protocolName
                                  << p.fileNamePdf ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   const int reportID = d.lastInsertID();
   if ( reportID <= 0 )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The report row was not created" );
   }
   if ( !w.upload( p.archivePath, "upload_gmpReportData", reportID ) ||
        !w.upload( p.htmlPath, "upload_gmpReportData_html", reportID ) ||
        ( !p.resultsPath.isEmpty() && !w.upload( p.resultsPath, "upload_gmpReportData_results", reportID ) ) ||
        !w.call( QStringList() << "update_autoflowStatusReport_record" << QString::number( p.autoflowStatusID )
                                  << QString::number( run ) << p.reportingJson ) ||
        ( runStatus == "REPORT" &&
          !w.call( QStringList() << "update_autoflow_at_report_from" << QString::number( run ) << "REPORT" ) ) ||
        !w.call( QStringList() << "update_gmp_review_record_by_esigner" << eSignID << QString::number( run ) << eSignStatusJson
                                  << "NO" ) ||
        !w.call( QStringList() << "new_autoflow_history_record" << QString::number( run ) ) ||
        !w.call( QStringList() << "delete_autoflow_record_by_id" << QString::number( run ) ) )
   {
      return failed< US_GmpSignResult >( w );
   }

   // The writes landed.
   bool             archiveOk = false, htmlOk = false;
   const QByteArray archive   = fileSha256( p.archivePath, archiveOk );
   const QByteArray html      = fileSha256( p.htmlPath, htmlOk );
   // The results column is named only when there are results, for schemas without it.
   const bool       withResults = !p.resultsPath.isEmpty();
   bool             resultsOk   = !withResults;
   const QByteArray results     = withResults ? fileSha256( p.resultsPath, resultsOk ) : QByteArray( "none" );
   if ( !w.read(
               QString( "SELECT SHA2( r.data, 256 ), SHA2( r.html_s, 256 ), %4, "
                        "( SELECT eSignStatusJson FROM autoflowGMPReportEsign WHERE ID = %2 ), "
                        "( SELECT COUNT(*) FROM autoflowHistory WHERE ID = %1 ), "
                        "( SELECT COUNT(*) FROM autoflow WHERE ID = %1 ), "
                        "( SELECT reporting FROM autoflowStages WHERE autoflowID = %1 ) "
                        "FROM autoflowGMPReport r WHERE r.ID = %3 AND r.autoflowHistoryID = %1" )
                  .arg( QString::number( run ), eSignID, QString::number( reportID ),
                        withResults ? "SHA2( r.results, 256 )" : "'none'" ),
               7, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( !archiveOk || !htmlOk || !resultsOk || found.size() != 1 ||
        found[ 0 ] != QStringList{ QString::fromLatin1( archive ), QString::fromLatin1( html ), QString::fromLatin1( results ),
                                   eSignStatusJson, "1", "0", "COMPLETED" } )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The report did not read back as written" );
   }

   US_GmpSignResult receipt = US_GmpSignResult::make( US_GmpOutcome::Completed, "", "The report was stored" );
   receipt.nextSignerID     = toSign.at( 0 ).toString().section( '.', 0, 0 ).toInt();
   if ( !w.setReceipt( receipt.toJson() ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( !w.commit() )
   {
      return failed< US_GmpSignResult >( w );
   }
   return R::ok( receipt );
}

namespace
{
const char* const kRoleNames[] = { "operators", "reviewers", "approvers" };

//! The run's owner and protocol name, from autoflow or, once its report is
//! written, autoflowHistory.  False with an empty \a error when there is no run.
bool runOf( IUS_DB2& d, int run, int& invID, QString& protocol, QString& error )
{
   QList< QStringList > found;
   if ( !rows( d,
               QString( "SELECT invID, protName FROM autoflow WHERE ID = %1 UNION ALL "
                        "SELECT invID, protName FROM autoflowHistory WHERE ID = %1" )
                  .arg( run ),
               2, found, error ) )
   {
      return false;
   }
   if ( found.isEmpty() )
   {
      error.clear();
      return false;
   }
   invID    = found[ 0 ][ 0 ].toInt();
   protocol = found[ 0 ][ 1 ];
   return true;
}

//! The instrument the run's protocol names (its rotor's instid), or 0.
bool instrumentOf( IUS_DB2& d, const QString& protocol, int& instrument, QString& error )
{
   instrument = 0;
   QList< QStringList > found;
   if ( !rows( d, QString( "SELECT xml FROM protocol WHERE description = %1" ).arg( literal( d, protocol ) ), 1, found, error ) )
   {
      return false;
   }
   if ( found.isEmpty() )
   {
      return true;
   }
   QXmlStreamReader xml( found[ 0 ][ 0 ] );
   while ( !xml.atEnd() )
   {
      if ( xml.readNext() == QXmlStreamReader::StartElement && xml.name() == QLatin1String( "rotor" ) )
      {
         instrument = xml.attributes().value( "instid" ).toString().toInt();
         break;
      }
   }
   return true;
}

//! The people who may take role \a role (0 operators, 1 reviewers, 2
//! approvers), by ID ascending, as [ID, label]; only \a only when it is not
//! empty, their rows locked in share mode when \a lock.
bool eligible( IUS_DB2& d, int role, int instrument, const QList< int >& only, bool lock, QList< US_GmpCandidate >& out,
               QString& error )
{
   out.clear();
   const QString rule = role == 0 ? QString( "EXISTS ( SELECT 1 FROM permits m WHERE m.personID = p.personID AND "
                                             "m.instrumentID = %1 )" )
                                       .arg( instrument )
                                  : QString( "p.gmpReviewerRole = '%1'" ).arg( role == 1 ? "REVIEWER" : "APPROVER" );
   QStringList ids;
   for ( int id : only )
   {
      ids << QString::number( id );
   }
   QList< QStringList > found;
   if ( !rows( d,
               QString( "SELECT p.personID, p.lname, p.fname FROM people p WHERE p.activated = 1 AND p.account_enabled = 1 "
                        "AND p.userlevel >= 2 AND %1%2 ORDER BY p.personID%3" )
                  .arg( rule,
                        ids.isEmpty() ? QString() : " AND p.personID IN ( " + ids.join( ", " ) + " )",
                        lock ? " LOCK IN SHARE MODE" : "" ),
               3, found, error ) )
   {
      return false;
   }
   for ( const QStringList& r : found )
   {
      out << US_GmpCandidate{ r[ 0 ].toInt(), US_GmpAssignment::label( r[ 0 ].toInt(), r[ 1 ], r[ 2 ] ) };
   }
   return true;
}

QStringList labelsOf( const QString& jsonArray )
{
   QStringList out;
   for ( const QJsonValue& v : QJsonDocument::fromJson( jsonArray.toUtf8() ).array() )
   {
      const QString l = v.toString().trimmed();
      if ( !l.isEmpty() )
      {
         out << l;
      }
   }
   return out;
}

QSet< int > signedIDs( const US_GmpEsignStatus& status )
{
   QSet< int > ids;
   for ( const US_GmpSignature& s : status.signatures() )
   {
      ids.insert( US_GmpEsignStatus::personIdOf( s.label ) );
   }
   return ids;
}

QString jsonArrayOf( const QStringList& labels )
{
   return QString::fromUtf8( QJsonDocument( QJsonArray::fromStringList( labels ) ).toJson( QJsonDocument::Compact ) );
}
} // namespace

US_GmpResult< US_GmpAssignmentView > US_GmpDbSigningStore::candidates( int autoflowID )
{
   using R = US_GmpResult< US_GmpAssignmentView >;
   QString                          error;
   const std::unique_ptr< IUS_DB2 > db = connect( error );
   if ( !db )
   {
      return fail< US_GmpAssignmentView >( US_GmpStoreStatus::Failed, "Could not connect: " + error );
   }
   IUS_DB2&             d = *db;
   US_GmpAssignmentView view;
   QStringList          reportIDs;
   if ( !aggregateVersion( d, autoflowID, false, view.version, reportIDs, error ) )
   {
      return fail< US_GmpAssignmentView >( statusOf( d ), error );
   }
   int     invID = 0, instrument = 0;
   QString protocol;
   if ( !runOf( d, autoflowID, invID, protocol, error ) )
   {
      return error.isEmpty() ? fail< US_GmpAssignmentView >( US_GmpStoreStatus::Refused, "There is no such run", "run_missing" )
                             : fail< US_GmpAssignmentView >( statusOf( d ), error );
   }
   if ( !instrumentOf( d, protocol, instrument, error ) )
   {
      return fail< US_GmpAssignmentView >( statusOf( d ), error );
   }

   // Who signed, and in which role: they stay where they are.
   QList< QStringList > found;
   if ( !rows( d,
               QString( "SELECT operatorListJson, reviewersListJson, approversListJson, eSignStatusJson "
                        "FROM autoflowGMPReportEsign WHERE autoflowID = %1" )
                  .arg( autoflowID ),
               4, found, error ) )
   {
      return fail< US_GmpAssignmentView >( statusOf( d ), error );
   }
   QList< QSet< int > > signedIn = { {}, {}, {} };
   if ( !found.isEmpty() )
   {
      US_GmpEsignStatus status;
      QString           ignored;
      if ( US_GmpEsignStatus::parse( found[ 0 ][ 3 ], status, ignored ) )
      {
         const QSet< int > done = signedIDs( status );
         for ( int role = 0; role < 3; ++role )
         {
            for ( const QString& l : labelsOf( found[ 0 ][ role ] ) )
            {
               const int id = US_GmpEsignStatus::personIdOf( l );
               if ( done.contains( id ) )
               {
                  signedIn[ role ].insert( id );
               }
            }
         }
      }
   }

   QList< US_GmpCandidate >* lists[] = { &view.operators, &view.reviewers, &view.approvers };
   for ( int role = 0; role < 3; ++role )
   {
      QList< US_GmpCandidate > all;
      if ( !eligible( d, role, instrument, {}, false, all, error ) )
      {
         return fail< US_GmpAssignmentView >( statusOf( d ), error );
      }
      for ( const US_GmpCandidate& c : all )
      {
         bool elsewhere = false;
         for ( int other = 0; other < 3; ++other )
         {
            elsewhere = elsewhere || ( other != role && signedIn[ other ].contains( c.personID ) );
         }
         if ( !elsewhere )
         {
            *lists[ role ] << c;
         }
      }
   }
   return R::ok( view );
}

US_GmpResult< US_GmpSignResult > US_GmpDbSigningStore::assign( const US_GmpAssignRequest& q )
{
   return US_DbUnitOfWork::rerun( [ & ] { return assignOnce( q ); }, lockBusy< US_GmpSignResult > );
}

US_GmpResult< US_GmpSignResult > US_GmpDbSigningStore::assignOnce( const US_GmpAssignRequest& q )
{
   using R = US_GmpResult< US_GmpSignResult >;
   auto refuse = []( const QString& message, const QString& reason )
   { return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, message, reason ); };

   QString                          error;
   const std::unique_ptr< IUS_DB2 > db = connect( error );
   if ( !db )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "Could not connect: " + error );
   }
   IUS_DB2&         d          = *db;
   const int        run        = q.autoflowID;
   const QString    op         = literal( d, q.operationID.toString( QUuid::WithoutBraces ) );
   const QByteArray requestSha = q.requestSha256();

   US_DbUnitOfWork w( d, operation( q.operationID, reassignKind, run, q.admin.personID, requestSha,
                                  { "update_gmp_review_record_by_admin" } ) );
   if ( !w.begin() )
   {
      return failed< US_GmpSignResult >( w );
   }

   // The same locks, in the same order, as a signature.
   QList< QStringList > found;
   if ( !w.lock( US_DbUnitOfWork::Lock::RunLock,
               QString( "SELECT reporting, esigning, IF( claim_is_owned( reporting ), NOT claim_is_expired( reporting ), 0 ) "
                        "FROM autoflowStages WHERE autoflowID = %1 FOR UPDATE" )
                  .arg( run ), 3, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( found.isEmpty() )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The run has no stages row", "run_missing" );
   }
   if ( found[ 0 ][ 0 ] == "STARTED" || found[ 0 ][ 1 ] == "STARTED" || found[ 0 ][ 2 ] == "1" )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Busy, "The run is being reported or signed", "run_locked" );
   }
   QByteArray  version;
   QStringList reportIDs;
   if ( !aggregateVersion( w, run, version, reportIDs ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( !w.lock( US_DbUnitOfWork::Lock::Person,
               QString( "SELECT personGUID, activated, account_enabled, userlevel, lname, fname FROM people "
                        "WHERE personID = %1 LOCK IN SHARE MODE" )
                  .arg( q.admin.personID ), 6, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( found.isEmpty() || found[ 0 ][ 0 ] != q.admin.personGUID )
   {
      return refuse( "The administrator is not this person", "unknown_signer" );
   }
   const bool    adminActive = found[ 0 ][ 1 ].toInt() != 0 && found[ 0 ][ 2 ].toInt() != 0;
   const int     adminLevel  = found[ 0 ][ 3 ].toInt();
   const QString adminLabel  = US_GmpAssignment::label( q.admin.personID, found[ 0 ][ 4 ], found[ 0 ][ 5 ] );

   // The operation record, after the locks: a concurrent attempt with this
   // ID waits here, then finds the key taken.
   if ( !w.record() )
   {
      if ( w.failure() != US_DbUnitOfWork::Failure::Duplicate )
      {
         return failed< US_GmpSignResult >( w );
      }
      if ( !rows( d,
                  QString( "SELECT requestSHA256, receipt, kind FROM operationRecord WHERE operationID = %1 LOCK IN SHARE MODE" )
                     .arg( op ),
                  3, found, error ) )
      {
         return fail< US_GmpSignResult >( statusOf( d ), error );
      }
      US_GmpSignResult receipt;
      if ( found.isEmpty() || found[ 0 ][ 2 ] != reassignKind || found[ 0 ][ 0 ].toLatin1() != requestSha ||
           !US_GmpSignResult::fromJson( found[ 0 ][ 1 ].toUtf8(), receipt ) )
      {
         return refuse( "The operation ID belongs to a different request", "request_mismatch" );
      }
      return R::ok( receipt );
   }

   // Who may change this run's signers.
   int     invID = 0, instrument = 0;
   QString protocol;
   if ( !runOf( d, run, invID, protocol, error ) )
   {
      return error.isEmpty() ? fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "There is no such run", "run_missing" )
                             : fail< US_GmpSignResult >( statusOf( d ), error );
   }
   if ( !adminActive || !( adminLevel >= 3 || ( adminLevel == 2 && invID == q.admin.personID ) ) )
   {
      return refuse( "The administrator may not change this run's signers", "not_permitted" );
   }

   if ( version != q.expectedVersion )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Changed, "The signers changed after they were read",
                                       "assignment_changed" );
   }

   // The record, already locked with the aggregate.
   if ( !w.read(
               QString( "SELECT ID, operatorListJson, reviewersListJson, approversListJson, smeListJson, eSignStatusJson, "
                        "createUpdateLogJson FROM autoflowGMPReportEsign WHERE autoflowID = %1" )
                  .arg( run ), 7, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( found.isEmpty() )
   {
      QList< QStringList > history;
      if ( !w.read( QString( "SELECT ID FROM autoflowGMPReportEsignHistory WHERE autoflowID = %1" ).arg( run ), 1, history ) )
      {
         return failed< US_GmpSignResult >( w );
      }
      return history.isEmpty() ? refuse( "The run has no e-signature record", "esign_record_missing" )
                               : refuse( "Every signature has been collected", "esign_complete" );
   }
   const QStringList record = found[ 0 ];
   // Until the report is published no status is stored, and everyone listed has still to sign.
   const bool        beforeReport = reportIDs.isEmpty() && record[5].trimmed().isEmpty();
   US_GmpEsignStatus status;
   if ( !beforeReport && !US_GmpEsignStatus::parse( record[5], status, error ) )
   {
      return refuse( "The e-signature record's state cannot be read: " + error, "record_inconsistent" );
   }
   if ( !beforeReport && status.toSign().isEmpty() )
   {
      return refuse( "Every signature has been collected", "esign_complete" );
   }
   const QList< QStringList > before = { labelsOf( record[ 1 ] ), labelsOf( record[ 2 ] ), labelsOf( record[ 3 ] ) };
   if ( !US_GmpAssignment::multipleRoles( before ).isEmpty() )
   {
      return refuse( "The e-signature record lists a person in more than one role", "record_inconsistent" );
   }
   const QSet< int > done = signedIDs( status );

   // The requested people, each eligible for the role, their rows locked.
   if ( !instrumentOf( d, protocol, instrument, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   const std::optional< QList< int > >* requested[] = { &q.operators, &q.reviewers, &q.approvers };
   QList< US_GmpRoleMerge >             merged;
   QList< QStringList >                 after;
   for ( int role = 0; role < 3; ++role )
   {
      std::optional< QStringList > labels;
      const US_GmpRoleMerge        current = US_GmpAssignment::mergeRole( before[ role ], done, std::nullopt );
      if ( *requested[ role ] )
      {
         if ( current.complete )
         {
            return refuse( QString( "Everyone in %1 has signed" ).arg( kRoleNames[ role ] ), "role_complete" );
         }
         // Someone who signed in this role stays in it, eligible or not.
         QSet< int > signedHere;
         for ( const QString& l : before[ role ] )
         {
            const int id = US_GmpEsignStatus::personIdOf( l );
            if ( done.contains( id ) )
            {
               signedHere.insert( id );
            }
         }
         QList< US_GmpCandidate > people;
         if ( !eligible( d, role, instrument, **requested[ role ], true, people, error ) )
         {
            return fail< US_GmpSignResult >( statusOf( d ), error );
         }
         labels = QStringList();
         for ( int id : **requested[ role ] )
         {
            const auto person = std::find_if( people.begin(), people.end(),
                                              [ id ]( const US_GmpCandidate& c ) { return c.personID == id; } );
            if ( person != people.end() )
            {
               *labels << person->label;
            }
            else if ( !signedHere.contains( id ) )
            {
               return refuse( QString( "Person %1 may not be one of the %2" ).arg( id ).arg( kRoleNames[ role ] ),
                              "person_not_eligible" );
            }
         }
      }
      merged << US_GmpAssignment::mergeRole( before[ role ], done, labels );
      after << merged.last().names;
   }
   const QList< int > twice = US_GmpAssignment::multipleRoles( after );
   if ( !twice.isEmpty() )
   {
      return refuse( QString( "Person %1 would hold more than one role" ).arg( twice.first() ), "multiple_roles" );
   }
   bool changed = false;
   for ( int role = 0; role < 3; ++role )
   {
      changed = changed || !US_GmpAssignment::sameParties( before[ role ], after[ role ] );
   }
   if ( !changed )
   {
      return refuse( "The signers would not change", "no_change" );
   }

   // The new state keeps every signature; the log records the change.
   const QStringList toSign = US_GmpAssignment::toSign( merged );
   QJsonObject       state  = QJsonDocument::fromJson( record[ 5 ].toUtf8() ).object();
   state[ "to_sign" ]       = QJsonArray::fromStringList( toSign );
   if ( !state.contains( "signed" ) )
   {
      state[ "signed" ] = QJsonArray();
   }
   const QString stateJson = QString::fromUtf8( QJsonDocument( state ).toJson( QJsonDocument::Compact ) );
   QString       logJson;
   if ( !US_GmpAssignment::withUpdate( record[ 6 ],
                                       adminLabel,
                                       QDateTime::currentDateTime().toString( "MM-dd-yyyy hh:mm:ss" ),
                                       US_GmpAssignment::changeComment( before, after ),
                                       { { "ConfirmMethod", q.confirmMethod }, { "ConfirmedAt", q.confirmedAt } },
                                       logJson ) )
   {
      return refuse( "The e-signature record's log cannot be read", "record_inconsistent" );
   }
   const QString     eSignID = record[ 0 ];
   // The SME list is not changed; one never set is written as the empty list
   // the desktop writes for new records.
   const QString     sme    = record[ 4 ].trimmed().isEmpty() ? QString( "[]" ) : record[ 4 ];
   const QStringList values = {
      jsonArrayOf( after[ 0 ] ), jsonArrayOf( after[ 1 ] ), jsonArrayOf( after[ 2 ] ), sme, stateJson, logJson };
   if ( !w.call( QStringList() << "update_gmp_review_record_by_admin" << eSignID << QString::number( run ) << values ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( !w.read(
               QString( "SELECT operatorListJson, reviewersListJson, approversListJson, smeListJson, eSignStatusJson, "
                        "createUpdateLogJson FROM autoflowGMPReportEsign WHERE ID = %1 AND autoflowID = %2" )
                  .arg( eSignID, QString::number( run ) ), 6, found ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( found.size() != 1 || found[ 0 ] != values )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The reassignment did not read back as written" );
   }

   US_GmpSignResult receipt = US_GmpSignResult::make( US_GmpOutcome::Completed, "", "The signers were reassigned" );
   receipt.toSign           = toSign;
   receipt.nextSignerID     = US_GmpEsignStatus::personIdOf( toSign.value( 0 ) );
   if ( !w.setReceipt( receipt.toJson() ) )
   {
      return failed< US_GmpSignResult >( w );
   }
   if ( !w.commit() )
   {
      return failed< US_GmpSignResult >( w );
   }
   return R::ok( receipt );
}
