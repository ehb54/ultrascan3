//! \file us_gmp_db_signing_store.cpp
#include "us_gmp_db_signing_store.h"

#include "ius_db2.h"
#include "us_gmp_aggregate_version.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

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

US_GmpResult< US_GmpSignResult > US_GmpDbSigningStore::commit( const US_GmpSnapshot& snapshot, const US_GmpPrepared& prepared )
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
   if ( !::run( d,
                QString( "SET @US3_ACTING_ID = %1, @US3_CLIENT = %2, @US3_COORDINATED = 1, "
                         "SESSION innodb_lock_wait_timeout = %3" )
                   .arg( prepared.signer.personID )
                   .arg( literal( d, client.left( 64 ) ) )
                   .arg( lockWaitSeconds ),
                error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }

   US_DB2Transaction transaction( db.get() );
   if ( !transaction.begin( error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }

   // The run lock.  Signing refuses while another holder claims reporting,
   // or while either stage holds a STARTED written before claims existed.
   QList< QStringList > found;
   if ( !rows( d,
               QString( "SELECT reporting, esigning, IF( claim_is_owned( reporting ), NOT claim_is_expired( reporting ), 0 ) "
                        "FROM autoflowStages WHERE autoflowID = %1 FOR UPDATE" )
                  .arg( run ),
               3, found, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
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
   if ( !aggregateVersion( d, run, true, version, reportIDs, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }

   // The signer, as they are now.
   if ( !rows( d,
               QString( "SELECT personGUID, activated, account_enabled, userlevel FROM people WHERE personID = %1 "
                        "LOCK IN SHARE MODE" )
                  .arg( prepared.signer.personID ),
               4, found, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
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
   if ( !::run( d,
                QString( "INSERT INTO operationRecord ( operationID, kind, roots, actingPersonID, authPersonID, client, "
                         "requestSHA256 ) VALUES ( %1, %2, %3, %4, NULLIF( @US3_ID, 0 ), @US3_CLIENT, %5 )" )
                   .arg( op, literal( d, kind ),
                         literal( d, QString( "[{\"aggregate\":\"gmpReport\",\"id\":%1}]" ).arg( run ) ) )
                   .arg( prepared.signer.personID )
                   .arg( literal( d, QString::fromLatin1( prepared.requestSha256 ) ) ),
                error ) )
   {
      if ( d.lastServerErrno() == kDuplicateKey )
      {
         return fail< US_GmpSignResult >( US_GmpStoreStatus::Duplicate, "The operation was already recorded" );
      }
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }

   if ( version != snapshot.aggregateVersion || !reportIDs.contains( QString::number( snapshot.reportID ) ) ||
        snapshot.eSignID == 0 )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Changed, "The report changed after it was read", "report_changed" );
   }

   // The writes, each through its procedure.
   const QString eSignID = QString::number( snapshot.eSignID );
   if ( !procedure( d,
                    QStringList() << "update_gmp_review_record_by_esigner" << eSignID << QString::number( run )
                                  << prepared.eSignStatusJson << prepared.eSignStatusAll,
                    error ) ||
        !upload( d, prepared.sheetPath, "upload_gmpReportEsignData", snapshot.eSignID, error ) ||
        !upload( d, prepared.archivePath, "upload_gmpReportData", snapshot.reportID, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   if ( prepared.isFinal() && ( !procedure( d, QStringList() << "new_gmp_review_history_record" << eSignID, error ) ||
                                !procedure( d, QStringList() << "delete_gmp_review_record_by_id" << eSignID, error ) ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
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
   if ( !rows( d,
               QString( "SELECT eSignStatusJson, eSignStatusAll, SHA2( data, 256 ), "
                        "( SELECT COUNT(*) FROM autoflowGMPReportEsign WHERE ID = %1 ), "
                        "( SELECT SHA2( data, 256 ) FROM autoflowGMPReport WHERE ID = %2 ) "
                        "FROM %3 WHERE ID = %1 AND autoflowID = %4" )
                  .arg( eSignID, QString::number( snapshot.reportID ), table, QString::number( run ) ),
               5, found, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   if ( found.size() != 1 || found[ 0 ][ 0 ] != prepared.eSignStatusJson || found[ 0 ][ 1 ] != prepared.eSignStatusAll ||
        found[ 0 ][ 2 ].toLatin1() != sheetSha || found[ 0 ][ 3 ].toInt() != ( prepared.isFinal() ? 0 : 1 ) ||
        found[ 0 ][ 4 ].toLatin1() != archiveSha )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The signature did not read back as written" );
   }

   if ( !::run( d,
                QString( "UPDATE operationRecord SET receipt = %1 WHERE operationID = %2" )
                   .arg( literal( d, QString::fromUtf8( prepared.receipt.toJson() ) ), op ),
                error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }

   if ( !transaction.commit( error ) )
   {
      const int code = d.lastServerErrno();
      if ( code == kServerLost || code == kServerGone )
      {
         return fail< US_GmpSignResult >( US_GmpStoreStatus::Unknown, error );
      }
      return fail< US_GmpSignResult >( statusOf( d ), error );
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

   if ( !::run( d,
                QString( "SET @US3_ACTING_ID = %1, @US3_CLIENT = %2, @US3_COORDINATED = 1, "
                         "SESSION innodb_lock_wait_timeout = %3" )
                   .arg( r.admin.personID )
                   .arg( literal( d, client.left( 64 ) ) )
                   .arg( lockWaitSeconds ),
                error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }

   US_DB2Transaction transaction( db.get() );
   if ( !transaction.begin( error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }

   // The same locks, in the same order, as a signature.
   QList< QStringList > found;
   if ( !rows( d,
               QString( "SELECT reporting, esigning, IF( claim_is_owned( reporting ), NOT claim_is_expired( reporting ), 0 ) "
                        "FROM autoflowStages WHERE autoflowID = %1 FOR UPDATE" )
                  .arg( run ),
               3, found, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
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
   if ( !aggregateVersion( d, run, true, version, reportIDs, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   if ( !rows( d,
               QString( "SELECT personGUID, activated, account_enabled FROM people WHERE personID = %1 LOCK IN SHARE MODE" )
                  .arg( r.admin.personID ),
               3, found, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   if ( found.isEmpty() || found[ 0 ][ 0 ] != r.admin.personGUID )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The administrator is not this person", "unknown_signer" );
   }
   if ( found[ 0 ][ 1 ].toInt() == 0 || found[ 0 ][ 2 ].toInt() == 0 )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The administrator's account is not active", "inactive" );
   }

   if ( !::run( d,
                QString( "INSERT INTO operationRecord ( operationID, kind, roots, actingPersonID, authPersonID, client, "
                         "requestSHA256 ) VALUES ( %1, %2, %3, %4, NULLIF( @US3_ID, 0 ), @US3_CLIENT, %5 )" )
                   .arg( op, literal( d, reassignKind ),
                         literal( d, QString( "[{\"aggregate\":\"gmpReport\",\"id\":%1}]" ).arg( run ) ) )
                   .arg( r.admin.personID )
                   .arg( literal( d, QString::fromLatin1( r.requestSha256 ) ) ),
                error ) )
   {
      if ( d.lastServerErrno() != kDuplicateKey )
      {
         return fail< US_GmpSignResult >( statusOf( d ), error );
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
   if ( !rows( d,
               QString( "SELECT ID FROM autoflowGMPReportEsign WHERE autoflowID = %1 UNION ALL "
                        "SELECT 0 FROM autoflowGMPReportEsignHistory WHERE autoflowID = %1" )
                  .arg( run ),
               1, found, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   QString eSignID = found.isEmpty() ? QString() : found[ 0 ][ 0 ];
   if ( eSignID == "0" )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "Every signature has been collected", "all_signed" );
   }
   if ( eSignID.isEmpty() )
   {
      // The run has no e-sign row yet: create it and link the run to it.
      if ( !procedure( d,
                       QStringList() << "new_gmp_review_record" << QString::number( run ) << r.autoflowName << r.operatorsJson
                                     << r.reviewersJson << r.approversJson << r.smeJson << r.logJson,
                       error ) )
      {
         return fail< US_GmpSignResult >( statusOf( d ), error );
      }
      const int created = d.lastInsertID();
      if ( created <= 0 )
      {
         return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The e-signature record was not created" );
      }
      eSignID = QString::number( created );
      if ( !procedure( d, QStringList() << "update_autoflow_with_gmpReviewID" << QString::number( run ) << eSignID, error ) )
      {
         return fail< US_GmpSignResult >( statusOf( d ), error );
      }
      if ( !rows( d,
                  QString( "SELECT ( SELECT COUNT(*) FROM autoflow WHERE ID = %1 AND gmpReviewID = %2 ) + "
                           "( SELECT COUNT(*) FROM autoflowHistory WHERE ID = %1 AND gmpReviewID = %2 )" )
                     .arg( QString::number( run ), eSignID ),
                  1, found, error ) )
      {
         return fail< US_GmpSignResult >( statusOf( d ), error );
      }
      if ( found.size() != 1 || found[ 0 ][ 0 ].toInt() != 1 )
      {
         return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The run was not linked to its e-signature record" );
      }
   }

   if ( !procedure( d,
                    QStringList() << "update_gmp_review_record_by_admin" << eSignID << QString::number( run ) << r.operatorsJson
                                  << r.reviewersJson << r.approversJson << r.smeJson << r.eSignStatusJson << r.logJson,
                    error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   if ( !rows( d,
               QString( "SELECT operatorListJson, reviewersListJson, approversListJson, smeListJson, eSignStatusJson, "
                        "createUpdateLogJson FROM autoflowGMPReportEsign WHERE ID = %1 AND autoflowID = %2" )
                  .arg( eSignID, QString::number( run ) ),
               6, found, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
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
   if ( !::run( d,
                QString( "UPDATE operationRecord SET receipt = %1 WHERE operationID = %2" )
                   .arg( literal( d, QString::fromUtf8( receipt.toJson() ) ), op ),
                error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   if ( !transaction.commit( error ) )
   {
      const int code = d.lastServerErrno();
      if ( code == kServerLost || code == kServerGone )
      {
         return fail< US_GmpSignResult >( US_GmpStoreStatus::Unknown, error );
      }
      return fail< US_GmpSignResult >( statusOf( d ), error );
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

   if ( !::run( d,
                QString( "SET @US3_ACTING_ID = %1, @US3_CLIENT = %2, @US3_COORDINATED = 1, "
                         "SESSION innodb_lock_wait_timeout = %3" )
                   .arg( p.reporter.personID )
                   .arg( literal( d, client.left( 64 ) ) )
                   .arg( lockWaitSeconds ),
                error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }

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

   US_DB2Transaction transaction( db.get() );
   if ( !transaction.begin( error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }

   // The run lock.  A report is written once: a reporting stage that is
   // taken, started or done means it is being or has been written.
   QList< QStringList > found;
   if ( !rows( d, QString( "SELECT reporting, esigning FROM autoflowStages WHERE autoflowID = %1 FOR UPDATE" ).arg( run ), 2,
               found, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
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
   QByteArray  version;
   QStringList reportIDs;
   if ( !aggregateVersion( d, run, true, version, reportIDs, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   if ( !rows( d,
               QString( "SELECT personGUID, activated, account_enabled FROM people WHERE personID = %1 LOCK IN SHARE MODE" )
                  .arg( p.reporter.personID ),
               3, found, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   if ( found.isEmpty() || found[ 0 ][ 0 ] != p.reporter.personGUID )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The reporter is not this person", "unknown_signer" );
   }
   if ( found[ 0 ][ 1 ].toInt() == 0 || found[ 0 ][ 2 ].toInt() == 0 )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The reporter's account is not active", "inactive" );
   }

   if ( !::run( d,
                QString( "INSERT INTO operationRecord ( operationID, kind, roots, actingPersonID, authPersonID, client, "
                         "requestSHA256 ) VALUES ( %1, %2, %3, %4, NULLIF( @US3_ID, 0 ), @US3_CLIENT, %5 )" )
                   .arg( op, literal( d, publishKind ),
                         literal( d, QString( "[{\"aggregate\":\"gmpReport\",\"id\":%1}]" ).arg( run ) ) )
                   .arg( p.reporter.personID )
                   .arg( literal( d, QString::fromLatin1( requestSha256 ) ) ),
                error ) )
   {
      if ( d.lastServerErrno() != kDuplicateKey )
      {
         return fail< US_GmpSignResult >( statusOf( d ), error );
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

   // The run moves to E-SIGNATURES from REPORT; one already there stays.
   if ( !rows( d, QString( "SELECT status FROM autoflow WHERE ID = %1 FOR UPDATE" ).arg( run ), 1, found, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   if ( found.isEmpty() )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The run is not in progress", "run_missing" );
   }
   const QString runStatus = found[ 0 ][ 0 ];
   if ( runStatus != "REPORT" && runStatus != "E-SIGNATURES" )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Refused, "The run is at " + runStatus + ", not ready for its report",
                                       "run_not_reportable" );
   }

   // Signing starts from the assigned lists, in order, with nothing signed.
   if ( !rows( d,
               QString( "SELECT ID, operatorListJson, reviewersListJson, approversListJson "
                        "FROM autoflowGMPReportEsign WHERE autoflowID = %1" )
                  .arg( run ),
               4, found, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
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
   if ( !procedure( d,
                    QStringList() << "new_autoflow_gmp_report_record" << QString::number( run ) << p.runName << p.protocolName
                                  << p.fileNamePdf,
                    error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   const int reportID = d.lastInsertID();
   if ( reportID <= 0 )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The report row was not created" );
   }
   if ( !upload( d, p.archivePath, "upload_gmpReportData", reportID, error ) ||
        !upload( d, p.htmlPath, "upload_gmpReportData_html", reportID, error ) ||
        !procedure( d,
                    QStringList() << "update_autoflowStatusReport_record" << QString::number( p.autoflowStatusID )
                                  << QString::number( run ) << p.reportingJson,
                    error ) ||
        ( runStatus == "REPORT" &&
          !procedure( d, QStringList() << "update_autoflow_at_report_from" << QString::number( run ) << "REPORT", error ) ) ||
        !procedure( d,
                    QStringList() << "update_gmp_review_record_by_esigner" << eSignID << QString::number( run ) << eSignStatusJson
                                  << "NO",
                    error ) ||
        !procedure( d, QStringList() << "new_autoflow_history_record" << QString::number( run ), error ) ||
        !procedure( d, QStringList() << "delete_autoflow_record_by_id" << QString::number( run ), error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }

   // The writes landed.
   bool             archiveOk = false, htmlOk = false;
   const QByteArray archive   = fileSha256( p.archivePath, archiveOk );
   const QByteArray html      = fileSha256( p.htmlPath, htmlOk );
   if ( !rows( d,
               QString( "SELECT SHA2( r.data, 256 ), SHA2( r.html_s, 256 ), "
                        "( SELECT eSignStatusJson FROM autoflowGMPReportEsign WHERE ID = %2 ), "
                        "( SELECT COUNT(*) FROM autoflowHistory WHERE ID = %1 ), "
                        "( SELECT COUNT(*) FROM autoflow WHERE ID = %1 ), "
                        "( SELECT reporting FROM autoflowStages WHERE autoflowID = %1 ) "
                        "FROM autoflowGMPReport r WHERE r.ID = %3 AND r.autoflowHistoryID = %1" )
                  .arg( QString::number( run ), eSignID, QString::number( reportID ) ),
               6, found, error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   if ( !archiveOk || !htmlOk || found.size() != 1 ||
        found[ 0 ] != QStringList{ QString::fromLatin1( archive ), QString::fromLatin1( html ), eSignStatusJson, "1", "0",
                                   "COMPLETED" } )
   {
      return fail< US_GmpSignResult >( US_GmpStoreStatus::Failed, "The report did not read back as written" );
   }

   US_GmpSignResult receipt = US_GmpSignResult::make( US_GmpOutcome::Completed, "", "The report was stored" );
   receipt.nextSignerID     = toSign.at( 0 ).toString().section( '.', 0, 0 ).toInt();
   if ( !::run( d,
                QString( "UPDATE operationRecord SET receipt = %1 WHERE operationID = %2" )
                   .arg( literal( d, QString::fromUtf8( receipt.toJson() ) ), op ),
                error ) )
   {
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   if ( !transaction.commit( error ) )
   {
      const int code = d.lastServerErrno();
      if ( code == kServerLost || code == kServerGone )
      {
         return fail< US_GmpSignResult >( US_GmpStoreStatus::Unknown, error );
      }
      return fail< US_GmpSignResult >( statusOf( d ), error );
   }
   return R::ok( receipt );
}
