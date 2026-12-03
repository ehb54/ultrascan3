//! \file us_db2.cpp
#include "us_db2.h"
#ifndef NO_DB
#include "errmsg.h"
#include "mysqld_error.h"
#endif
#include "us_crypto.h"
#include "us_settings.h"
#include "us_util.h"

#include <QRegularExpression>

#define CIPHER \
/* TLS 1.2 (Prioritize Galois/Counter Mode) */ \
"ECDHE-ECDSA-AES256-GCM-SHA384:" \
"ECDHE-RSA-AES256-GCM-SHA384:" \
"ECDHE-ECDSA-AES128-GCM-SHA256:" \
"ECDHE-RSA-AES128-GCM-SHA256:" \
/* TLS 1.2 (CCM) */ \
"AES256-CCM:" \
"AES128-CCM:" \
/* TLS 1.2 (CBC + Forward Secrecy) */ \
"ECDHE-ECDSA-AES256-SHA384:" \
"ECDHE-RSA-AES256-SHA384:" \
"ECDHE-ECDSA-AES128-SHA256:" \
"ECDHE-RSA-AES128-SHA256:" \
/* LEGACY FALLBACKS (For very old servers/SHA1) */ \
"ECDHE-ECDSA-AES256-SHA:" \
"ECDHE-RSA-AES256-SHA:" \
"ECDHE-ECDSA-AES128-SHA:" \
"ECDHE-RSA-AES128-SHA:" \
"AES256-GCM-SHA384:" \
"AES128-GCM-SHA256:" \
"AES256-SHA256:" \
"AES128-SHA256:" \
"AES256-SHA:" \
"AES128-SHA"

// Historical report worker: one process-wide connection under one REPEATABLE READ snapshot.
// One job at a time, from one thread; the connection is published only after its login succeeds.
#ifndef NO_DB
static MYSQL* sharedDb = nullptr;
static QMutex sharedLock;
static bool   sharedWanted() { return qEnvironmentVariableIsSet( "US3_DB_SHARED_SNAPSHOT" ); }

void US_DB2::endSharedSnapshot()
{
   QMutexLocker lock( &sharedLock );
   if ( sharedDb != nullptr )
   {
      mysql_query( sharedDb, "ROLLBACK" );
      mysql_close( sharedDb );
      sharedDb = nullptr;
   }
}

int US_DB2::sharedSessionWrites( QString& problem )
{
   QMutexLocker lock( &sharedLock );
   if ( sharedDb == nullptr )
   {
      problem = "no shared connection";
      return -1;
   }
   int writes = 0;
   // A procedure's trailing result sets may still be unread
   while ( mysql_more_results( sharedDb ) )
   {
      if ( mysql_next_result( sharedDb ) > 0 )
      {
         break;
      }
      MYSQL_RES* leftover = mysql_store_result( sharedDb );
      if ( leftover != NULL )
      {
         mysql_free_result( leftover );
      }
   }
   if ( mysql_query( sharedDb, "SHOW SESSION STATUS WHERE Variable_name IN ('Handler_update','Handler_delete')" ) != 0 )
   {
      problem = mysql_error( sharedDb );
      return -1;
   }
   MYSQL_RES* res = mysql_store_result( sharedDb );
   if ( res == NULL )
   {
      problem = mysql_error( sharedDb );
      return -1;
   }
   MYSQL_ROW r;
   while ( ( r = mysql_fetch_row( res ) ) != NULL )
   {
      writes += r[ 1 ] != NULL ? atoi( r[ 1 ] ) : 0;
   }
   mysql_free_result( res );
   return writes;
}
#else
static bool sharedWanted() { return false; }
void US_DB2::endSharedSnapshot() {}
int  US_DB2::sharedSessionWrites( QString& problem ) { problem = "no database"; return -1; }
#endif

// Reads recorded for the historical report's manifest
static QMutex                    readLogLock;
static bool                      readLogOn = false;
static QList<US_DB2::ReadRecord> readLogList;

void US_DB2::setReadLog( bool on )
{
   QMutexLocker lock( &readLogLock );
   readLogOn = on;
   readLogList.clear();
}

QList<US_DB2::ReadRecord> US_DB2::readLog()
{
   QMutexLocker lock( &readLogLock );
   return readLogList;
}

static void noteRead( const QString& call, int status, int rows, const QString& sha256 )
{
   QMutexLocker lock( &readLogLock );
   if ( readLogOn )
   {
      readLogList.append( { call, status, rows, sha256 } );
   }
}

US_DB2::US_DB2()
{
#ifndef NO_DB
   caFile = US_Settings::appBaseDir() + QString( "/etc/mysql/ca-cert.pem" );

   connected  = false;
   result     = NULL;
   db         = mysql_init( NULL );
#endif
}

#ifdef NO_DB
US_DB2::US_DB2( const QString& ){}
#else
US_DB2::US_DB2( const QString& masterPW )
{
   caFile = US_Settings::appBaseDir() + QString( "/etc/mysql/ca-cert.pem" );

   connected  = false;
   result     = NULL;
   db         = mysql_init( NULL );

   QString err;
   if ( ! connect( masterPW, err ) )
   {
      db_errno = NOT_CONNECTED;
      error = "US_DB2 error: could not connect\n" + err;
      return;
   }

   db_errno  = OK;
   error     = "";
   connected = true;
}
#endif

US_DB2::~US_DB2()
{
#ifndef NO_DB
   // Closing would end the transaction anyway; roll it back explicitly so a
   // dangling one is undone by us, not by however the server treats the close.
   if ( inTransaction && connected )
   {
      drainResults();
      mysql_rollback( db );
   }

  mysql_free_result( result );
  if ( db != sharedDb ) mysql_close(db);

  result      = NULL;
  connected   = false;
#endif
}

QString US_DB2::lastError() {
    return error;
}

int US_DB2::lastErrno() {
    return db_errno;
}

#ifdef NO_DB
bool US_DB2::test_db_connection( const QString&, const QString&,
      const QString&, const QString&, QString& ) { return false; }
#else
bool US_DB2::test_db_connection( 
        const QString& host, const QString& dbname, 
        const QString& user, const QString& password, 
        QString& error )
{
   error = "";

   MYSQL* conn = mysql_init( NULL );
   if ( ! conn )
   {
      error = QString( "Test connection allocation error" );
      return false;
   }

   QString uhost  = host.section( ":", 0, 0 ).simplified();
   int     uport  = host.section( ":", 1, 1 ).simplified().toInt();

   bool status = mysql_real_connect(
                 conn,
                 uhost   .toLatin1().constData(),
                 user    .toLatin1().constData(),
                 password.toLatin1().constData(),
                 dbname  .toLatin1().constData(),
                 uport, NULL, CLIENT_MULTI_STATEMENTS );
 
   if ( ! status )
      error = QString( "Test connection open error\n" ) + mysql_error( conn );

   mysql_close( conn );

   return status;
}
#endif

#ifdef NO_DB
bool US_DB2::test_secure_connection( 
      const QString&, const QString&,
      const QString&, const QString&, 
      const QString&,  const QString&, 
      QString& ) { return false; }
#else
bool US_DB2::test_secure_connection( 
        const QString& host,  const QString& dbname, 
        const QString& user,  const QString& password, 
        const QString& email, const QString& pw, 
        QString&       err )
{
   error = "";

   if ( ! db )
   {
      error = QString( "Test secure connection allocation error" );
      err   = error;
      return false;
   }

   const bool config_status = configure_ssl( err );
   if ( ! config_status ) {
      err = error;
      return false;
   }

   QString uhost  = host.section( ":", 0, 0 ).simplified();
   int     uport  = host.section( ":", 1, 1 ).simplified().toInt();

   bool status = mysql_real_connect(
                 db,
                 uhost   .toLatin1().constData(),
                 user    .toLatin1().constData(),
                 password.toLatin1().constData(),
                 dbname  .toLatin1().constData(),
                 uport, NULL, CLIENT_MULTI_STATEMENTS );
 
   if ( ! status )
   {
      error = QString( "Test secure connection open error\n" ) +
              mysql_error( db );
      err   = mysql_error( db );
      return false;
   }

   // Let's see if the user can log in
   status    = false;
   // validate_user takes (guid, email, password): no guid yet, and the email
   // goes in the slot composeQuery reserves for the password.
   QString q = composeQuery( "CALL", QStringList() << "validate_user" << pw, QString(), email );

   this->query( q );

   if ( db_errno != OK )
   {
      error = mysql_error( db );
      err   = error;
      return false;
   }
   
   next();  // Setup for calling routine to just use value()

   return true;
}
#endif

#ifdef NO_DB
bool US_DB2::connect( const QString&, QString& ){ return false; }
#else
bool US_DB2::connect( const QString& masterPW, QString& err )
{
   if ( connected ) return true;

   QStringList defaultDB = US_Settings::defaultDB();
   if ( defaultDB.size() < 6 )
   {
       db_errno = NOT_CONNECTED;
       error = "US_DB2 error: DB not configured";
       err = error;
       return false;
   }

   // Without the master password the stored passwords cannot be decrypted,
   // and an empty login would only be refused by the server -- or, for an
   // account that authenticates through PAM, be asked for again on the
   // terminal, which a headless run never answers.
   if ( masterPW.isEmpty() )
   {
      db_errno = NOT_CONNECTED;
      error    = QObject::tr( "US_DB2 error: the master password was not entered" );
      err      = error;
      return false;
   }

   QString user     = defaultDB.at( 1 );
   QString dbname   = defaultDB.at( 2 );
   QString host     = defaultDB.at( 3 );
   QString cipher   = defaultDB.at( 4 );
   QString iv       = defaultDB.at( 5 );  // Initialization vector

   QString password = US_Crypto::decrypt( cipher, masterPW, iv );
   QMutexLocker sharedGuard( sharedWanted() ? &sharedLock : nullptr );
   const bool reuse = sharedWanted() && sharedDb != nullptr;
   if ( reuse )
   {
      mysql_close( db );
      db        = sharedDb;
      connected = true;
   }
   const bool config_status = reuse ? true : configure_ssl( err );
   if ( ! config_status ) {
      db_errno = NOT_CONNECTED;
      error = QString( "Connect open error:\n" ) + err;
      err = error;
      return false;
   }
   if ( ! reuse ) try
   {
      // The CLIENT_MULTI_STATEMENTS flag allows for multiple queries and
      //   multiple result sets from a single stored procedure. It is required
      //   for any stored procedure that returns result sets.
      QString uhost  = host.section( ":", 0, 0 ).simplified();
      int     uport  = host.section( ":", 1, 1 ).simplified().toInt();
//qDebug() << "DB: connect uport" << uport << "uhost" << uhost;

      connected = mysql_real_connect(
                  db,
                  uhost   .toLatin1().constData(),
                  user    .toLatin1().constData(),
                  password.toLatin1().constData(),
                  dbname  .toLatin1().constData(),
                  uport, NULL, CLIENT_MULTI_STATEMENTS );
 
   }

   catch ( std::exception &e )
   {
      db_errno = NOT_CONNECTED;
      error = e.what();
      err = "US_DB2: uncaught exception " + error;
      return false;
   }

   db_errno = OK;
   error = "";
   inTransaction        = false;
   rolledBackByDeadlock = false;

   if ( ! connected )
   {
      db_errno = NOT_CONNECTED;
      error = QString( "Connect open error: " ) + mysql_error( db );
      err = error;
      return false;
   }

   if ( ! reuse && sharedWanted() )
   {
      // The worker's reads must not record a login, and must not hold a row lock that blocks one.
      // Any failure to establish the snapshot aborts the connection.
      const char* setup[] = { "SET @US3_NO_LOGIN_UPDATE = 1",
                              "SET SESSION TRANSACTION ISOLATION LEVEL REPEATABLE READ",
                              qgetenv( "US3_DB_SHARED_SNAPSHOT" ) == "ro" ? "START TRANSACTION WITH CONSISTENT SNAPSHOT, READ ONLY"
                                                                          : "START TRANSACTION WITH CONSISTENT SNAPSHOT" };
      for ( const char* statement : setup )
      {
         if ( mysql_query( db, statement ) != 0 )
         {
            db_errno = NOT_CONNECTED;
            error     = QString( "Snapshot setup failed: " ) + QString( statement ) + ": " + mysql_error( db );
            err       = error;
            connected = false;
            return false;
         }
      }
   }

   email  = defaultDB.at( 6 );  // Save for later

   // DB Internal PW
   cipher = defaultDB.at( 7 );
   iv     = defaultDB.at( 8 );
   userPW = US_Crypto::decrypt( cipher, masterPW, iv );
   guid   = defaultDB.at( 9 );

   // validate_user takes (guid, email, password), so the password goes in the
   // first caller-argument slot and the empty email in the password slot.
   QString q = composeQuery( "CALL", QStringList() << "validate_user" << userPW, guid, QString() );

   this->query( q );

   if ( db_errno != OK )
   {
      err       = error;
      connected = false;
      return false;
   }

   // The shared connection is published only once its login has succeeded
   if ( ! reuse && sharedWanted() )
   {
      sharedDb = db;
   }
   
   next();  // Setup for calling routine to just use value()

   // See if email was changed in the database; a worker does not write the host's settings
   if ( ! sharedWanted() && email != this->value( 1 ).toString() )
   {
      QList< QStringList > dbinfo = US_Settings::databases();

      for ( int i = 0; i < dbinfo.size(); i++ )
      {
         QStringList info = dbinfo.at( i );
         
         if ( info.at( 9 ) == guid )  // Found it
         {
            email = this->value( 1 ).toString();
            info.replace( 6, email );
            US_Settings::set_defaultDB( info );  // Update the current DB 
            dbinfo.replace( i, info );
            break;
         }
      }

      US_Settings::set_databases( dbinfo );  // Update the full DB list
   }

   return connected;
}
#endif

#ifdef NO_DB
bool US_DB2::connect( const QString&, const QString&, const QString&,
                      const QString&, QString& ){ return false; }
#else
bool US_DB2::connect( 
        const QString& host,  const QString& dbname, 
        const QString& user,  const QString& password, 
        QString& err )
{
  if ( connected ) return true;

  const bool config_status = configure_ssl( err );
  if ( ! config_status ) {
     db_errno = NOT_CONNECTED;
     error = QString( "Connect open error:\n" ) + err;
     err = error;
     return false;
  }
   try
   {
      // The CLIENT_MULTI_STATEMENTS flag allows for multiple queries and
      //   multiple result sets from a single stored procedure. It is required
      //   for any stored procedure that returns result sets.
      QString uhost  = host.section( ":", 0, 0 ).simplified();
      int     uport  = host.section( ":", 1, 1 ).simplified().toInt();

      connected = mysql_real_connect(
                  db,
                  uhost   .toLatin1().constData(),
                  user    .toLatin1().constData(),
                  password.toLatin1().constData(),
                  dbname  .toLatin1().constData(),
                  uport, NULL, CLIENT_MULTI_STATEMENTS );
   }

   catch ( std::exception &e )
   {
      db_errno = NOT_CONNECTED;
      error = e.what();
      err = "US_DB2: uncaught exception " + error;
      return false;
   }

   db_errno = OK;
   error = "";
   inTransaction        = false;
   rolledBackByDeadlock = false;
   if ( ! connected )
   {
      db_errno = NOT_CONNECTED;
      error = QString( "Connect open error: " ) + mysql_error( db );
      err = error;
      return false;
   }

  return connected;
}
#endif

#ifdef NO_DB
bool US_DB2::connectAuthenticated( const QString&,
                                   const QString&,
                                   const QString&,
                                   const QString&,
                                   const QString&,
                                   const QString&,
                                   QString& err )
{
   err = "Database support is disabled";
   return false;
}
#else
bool US_DB2::connectAuthenticated( const QString& host,
                                   const QString& dbname,
                                   const QString& user,
                                   const QString& password,
                                   const QString& personGUID,
                                   const QString& personPassword,
                                   QString&       err )
{
   if ( !connect( host, dbname, user, password, err ) )
   {
      return false;
   }

   guid   = personGUID;
   userPW = personPassword;

   // validate_user takes (guid, email, password), so the password goes in the
   // first caller-argument slot and the empty email in the password slot.
   query( composeQuery( "CALL", QStringList() << "validate_user" << userPW, guid, QString() ) );

   if ( db_errno != OK )
   {
      err = error;
      return false;
   }

   // Leave the row where the profile connect leaves it, so callers that read
   // value() straight after connecting behave the same either way.
   next();
   email = value( 1 ).toString();

   return connected;
}
#endif

#ifdef NO_DB
bool US_DB2::beginTransaction( QString& transaction_error )
{
   transaction_error = QObject::tr( notConnectedMessage ).arg( "beginTransaction" );
   return false;
}
bool US_DB2::commitTransaction( QString& transaction_error )
{
   transaction_error = QObject::tr( notConnectedMessage ).arg( "commitTransaction" );
   return false;
}
bool US_DB2::rollbackTransaction( QString& transaction_error )
{
   transaction_error = QObject::tr( notConnectedMessage ).arg( "rollbackTransaction" );
   return false;
}
#else
bool US_DB2::beginTransaction( QString& transaction_error )
{
   if ( !connected )
   {
      transaction_error = QObject::tr( notConnectedMessage ).arg( "beginTransaction" );
      return false;
   }

   if ( inTransaction )
   {
      transaction_error = QObject::tr( transactionOpenMessage ).arg( "beginTransaction" );
      return false;
   }

   // Whatever ran before this call may have left results pending.
   drainResults();

   // START TRANSACTION rather than turning autocommit off: the server restores
   // autocommit itself at the COMMIT or ROLLBACK, so there is no second step
   // that can fail after the transaction has already ended.
   if ( mysql_query( db, "START TRANSACTION" ) != 0 )
   {
      transaction_error = mysql_error( db );
      return false;
   }

   inTransaction        = true;
   rolledBackByDeadlock = false;
   transaction_error.clear();
   return true;
}

bool US_DB2::commitTransaction( QString& transaction_error )
{
   if ( !connected )
   {
      transaction_error = QObject::tr( notConnectedMessage ).arg( "commitTransaction" );
      return false;
   }

   if ( !inTransaction )
   {
      transaction_error = QObject::tr( noTransactionMessage ).arg( "commitTransaction" );
      return false;
   }

   // The last query of the transaction left its results on the connection, and
   // a CALL left a status set behind them.  mysql_commit() talks to the server
   // directly rather than through rawQuery(), so without this it is answered
   // with "Commands out of sync" and the whole transaction is lost at the last
   // step -- with the rollback that follows failing for the same reason.
   drainResults();

   // A COMMIT after the transaction has ended succeeds as a no-op, so check
   // first or lost writes would be reported as committed.  The client does
   // not always see what ended it: a procedure can catch a deadlock itself,
   // or roll back on its own.
   if ( transactionEndedEarly() )
   {
      transaction_error = transactionEndedText();
      return false;
   }

   if ( mysql_commit( db ) != 0 )
   {
      // The server may have committed before the connection dropped; only a
      // lost connection leaves that open, so only then is the outcome unknown.
      const unsigned int code = mysql_errno( db );
      if ( code == CR_SERVER_LOST || code == CR_SERVER_GONE_ERROR )
      {
         transaction_error = QObject::tr( commitUnknownMessage ).arg( mysql_error( db ) );
      }
      else
      {
         transaction_error = mysql_error( db );
      }

      // Still open as far as the caller is concerned: it rolls back next.
      return false;
   }

   inTransaction = false;
   transaction_error.clear();
   return true;
}

bool US_DB2::rollbackTransaction( QString& transaction_error )
{
   if ( !connected )
   {
      inTransaction     = false;
      transaction_error = QObject::tr( notConnectedMessage ).arg( "rollbackTransaction" );
      return false;
   }

   if ( !inTransaction )
   {
      transaction_error = QObject::tr( noTransactionMessage ).arg( "rollbackTransaction" );
      return false;
   }

   // Same reason as commitTransaction(), and it matters more here: a rollback
   // that cannot run is a partial load left in place.
   drainResults();

   inTransaction = false;

   // If the server no longer has the transaction open, something ended it
   // before this call and the rollback below undoes nothing, so a quiet
   // success here would be a lie.
   const bool ended_early = transactionEndedEarly();

   if ( mysql_rollback( db ) != 0 )
   {
      transaction_error = mysql_error( db );
      return false;
   }

   if ( ended_early )
   {
      transaction_error = transactionEndedText();
      return false;
   }

   transaction_error.clear();
   return true;
}
#endif

#ifndef NO_DB
bool US_DB2::transactionEndedEarly()
{
   // The status comes from the last statement that succeeded; an error packet
   // does not carry one, so it may predate a rollback by the server.  One
   // empty statement brings it up to date.  A connection that cannot run even
   // that has lost the transaction with it.
   if ( mysql_query( db, "DO 0" ) != 0 )
   {
      return true;
   }

   // The C API has no accessor for the status flags; MYSQL documents the field.
   return ( db->server_status & SERVER_STATUS_IN_TRANS ) == 0;
}

void US_DB2::noteStatementError()
{
   // InnoDB always answers a deadlock by rolling back the whole transaction,
   // so that error alone says what ended it.  A lock wait timeout does so only
   // when innodb_rollback_on_timeout is set, and is not recorded.  Remember
   // the error while it is still on the connection; the next statement
   // replaces it.
   if ( inTransaction && mysql_errno( db ) == ER_LOCK_DEADLOCK )
   {
      rolledBackByDeadlock = true;
   }
}

QString US_DB2::transactionEndedText() const
{
   return QObject::tr( rolledBackByDeadlock ? serverRollbackMessage : transactionEndedMessage );
}
#endif

#ifdef NO_DB
void US_DB2::drainResults()
{
}
#else
void US_DB2::drainResults()
{
   if ( result )
      mysql_free_result( result );

   while ( mysql_next_result( db ) == 0 )
   {
      result = mysql_store_result( db );
      mysql_free_result( result );
   }

   // A procedure that failed part way reports it on the result set after the
   // last good one, which ends the loop above.
   noteStatementError();

   result = NULL;
}
#endif

#ifdef NO_DB
void US_DB2::rawQuery( const QString& )
{
}
#else
void US_DB2::rawQuery( const QString& sqlQuery )
{
   // Make sure that we clear out any unused
   //   result sets
   drainResults();

   if ( mysql_query( db, sqlQuery.toLatin1() ) != 0 )
   {
      error = QString( "MySQL error: " ) + mysql_error( db );
      noteStatementError();
   }

   else
   {
      result = mysql_store_result( db );

      // A statement without a result set gives NULL too; only an error code
      // says that reading the result failed.
      if ( result == NULL && mysql_errno( db ) != 0 )
      {
         error = QString( "MySQL error: " ) + mysql_error( db );
         noteStatementError();
      }
   }
}
#endif

#ifdef NO_DB
int US_DB2::statusQuery( const QString& ){ return 0; }
#else
int US_DB2::statusQuery( const QString& sqlQuery )
{
   db_errno = DBERROR;

   this->rawQuery( sqlQuery );

   // A statement the server refused itself -- a duplicate key, a wrong
   // argument count -- has its reason in the MySQL error rawQuery() kept.
   // last_error() holds only what a procedure recorded, possibly for an
   // earlier call, so it is asked only when the statement ran.
   if ( mysql_errno( db ) != 0 )
   {
      return db_errno;
   }

   if ( result )
   {
      row       = mysql_fetch_row( result );
      db_errno     = atoi( row[ 0 ] );
      mysql_free_result( result );
      result = NULL;
   }

   if ( db_errno != 0 )
   {
      this->rawQuery( "SELECT last_error()" );
      if ( result )
      {
         row       = mysql_fetch_row( result );
         error     = row[ 0 ];
         mysql_free_result( result );
         result = NULL;
      }
   }

   return db_errno;
}
#endif

int US_DB2::statusQuery( const QStringList& arguments )
{
   const QString composed = buildQuery( arguments );
   if ( composed.isEmpty() )
   {
      return refuseArguments( arguments );
   }

   return statusQuery( composed );
}

int US_DB2::functionQuery( const QStringList& arguments )
{
   const QString composed = buildQuerySelect( arguments );
   if ( composed.isEmpty() )
   {
      return refuseArguments( arguments );
   }

   return statusQuery( composed );
}

int US_DB2::refuseArguments( const QStringList& arguments )
{
   // Nothing is sent, so clear what the last query left for next() to read.
   drainResults();
   db_errno = DBERROR;
   error    = QObject::tr( invalidProcedureMessage ).arg( arguments.value( 0 ) );
   return db_errno;
}

#ifdef NO_DB
void US_DB2::query( const QString& ) {}
#else
void US_DB2::query( const QString& sqlQuery )
{
   this->rawQuery( sqlQuery );

   // A statement the server refused outright leaves no result set, and
   // rawQuery() reports that only through `error`.  Without this, db_errno
   // still holds whatever the previous query returned, so lastErrno() answers
   // OK for a query that never ran -- a lost connection, a deadlock, a
   // lock-wait timeout.  statusQuery() has always defaulted to DBERROR for the
   // same reason; this brings query() in line with it.
   if ( mysql_errno( db ) != 0 )
   {
      db_errno = DBERROR;
      return;
   }

   if ( result )
   {
      // This is a 2-set result: status, then data
      row    = mysql_fetch_row( result );
      db_errno  = atoi( row[ 0 ] );        // status
      mysql_free_result( result );
      result = NULL;

      const int next = mysql_next_result( db );

      // The procedure failed after its status row, while producing its data.
      if ( next > 0 )
      {
         error    = QString( "MySQL error: " ) + mysql_error( db );
         db_errno = DBERROR;
         noteStatementError();
         return;
      }

      else if ( next == 0 ) // get the result data
      {
         result = mysql_store_result( db );
         if ( ! result )
         {
            if ( mysql_field_count( db ) == 0 )
            {} // We are here as the result of an INSERT, UPDATE or DELETE

            else
            {} // Error retrieving result set
         }
      }
   }

   // A procedure that returns before its status set -- an empty GUID, a
   // failed verify_user -- still records its status in @US3_LAST_ERRNO.  Read
   // it, or db_errno keeps the previous query's status, usually OK.
   else if ( sqlQuery.trimmed().startsWith( "CALL", Qt::CaseInsensitive ) )
   {
      db_errno = DBERROR;
      this->rawQuery( "SELECT last_errno()" );

      if ( result )
      {
         row = mysql_fetch_row( result );
         if ( row != NULL && row[0] != NULL )
         {
            db_errno = atoi( row[0] );
         }
         mysql_free_result( result );
         result = NULL;
      }
   }

   if ( db_errno != 0 )
   {
      this->rawQuery( "SELECT last_error()" );

      if ( result )
      {
         row       = mysql_fetch_row( result );
         error     = row[ 0 ];
         mysql_free_result( result );
         result = NULL;
      }
   }

   else
      error     = "";
}
#endif

void US_DB2::query( const QStringList& arguments )
{
   const QString composed = buildQuery( arguments );
   if ( composed.isEmpty() )
   {
      refuseArguments( arguments );
      return;
   }

   query( composed );

#ifndef NO_DB
   // The password and GUID are not in \a arguments; logins are not recorded
   if ( readLogOn && arguments.value( 0 ) != "validate_user" )
   {
      QCryptographicHash hash( QCryptographicHash::Sha256 );
      int                rows = 0;
      if ( result != NULL )
      {
         const unsigned int fields = mysql_num_fields( result );
         while ( ( row = mysql_fetch_row( result ) ) != NULL )
         {
            const unsigned long* lengths = mysql_fetch_lengths( result );
            for ( unsigned int ii = 0; ii < fields; ii++ )
            {
               const qint64 length = row[ ii ] == NULL ? -1 : (qint64) lengths[ ii ];
               hash.addData( QByteArray::number( length ) + ":" );
               if ( length > 0 )
               {
                  hash.addData( row[ ii ], (int) length );
               }
            }
            rows++;
         }
         mysql_data_seek( result, 0 );
      }
      noteRead( arguments.join( " " ), db_errno, rows, QString( hash.result().toHex() ) );
   }
#endif
}

QString US_DB2::escapeLiteral( QString value )
{
   // Backslash first:  escaping the quotes first would then double the
   // backslashes this step inserts.  A NUL would end the query string early.
   // This assumes the server's default sql_mode, without NO_BACKSLASH_ESCAPES.
   value.replace( "\\", "\\\\" );
   value.replace( "'", "\\'" );
   value.replace( QChar( '\0' ), "\\0" );
   return value;
}

bool US_DB2::isProcedureName( const QString& name )
{
   // The name is a SQL identifier, not a quoted literal, so escaping cannot
   // make it safe -- it is interpolated as written.  Accept only a plain
   // identifier so anything else is refused rather than emitted.
   static const QRegularExpression procName( "\\A[A-Za-z_][A-Za-z0-9_]*\\z" );
   return procName.match( name ).hasMatch();
}

QString US_DB2::composeQuery( const QString& keyword, const QStringList& arguments, const QString& guid, const QString& password )
{
   // The procedure name is arguments[ 0 ], so an empty list has nothing to call.
   if ( arguments.isEmpty() )
   {
      return QString();
   }

   if ( !isProcedureName( arguments[0] ) )
   {
      return QString();
   }

   // The guid and password are quoted literals like every other argument and
   // are escaped the same way.
   QString newquery = keyword + " " + arguments[0] + "('" + escapeLiteral( guid ) + "', '" + escapeLiteral( password ) + "'";

   for ( int i = 1; i < arguments.size(); i++ )
   {
      newquery += ", '" + escapeLiteral( arguments[i] ) + "'";
   }

   newquery += ")";

   return newquery;
}

QString US_DB2::buildQuery( const QStringList& arguments )
{
   return composeQuery( "CALL", arguments, guid, userPW );
}

QString US_DB2::buildQuerySelect( const QStringList& arguments )
{
   return composeQuery( "SELECT", arguments, guid, userPW );
}

#ifdef NO_DB
bool US_DB2::next( void ){ return false; }
#else
bool US_DB2::next( void )
{ 
   row = NULL;
   if ( result )
   {
      if ( ( row = mysql_fetch_row( result ) ) != NULL )
         return true;
   }

   return false;
}
#endif

#ifdef NO_DB
QVariant US_DB2::value( unsigned ){ return QVariant(); }
#else
QVariant US_DB2::value( unsigned index )
{
   if ( row && ( index < mysql_field_count( db ) ) )
      return QVariant( QString( row[ index ] ) );

   return QVariant();
}
#endif

bool US_DB2::isConnected ( void )
{
   return connected;
}

#ifdef NO_DB
int US_DB2::numRows( void ){ return 0; }
#else
int US_DB2::numRows( void )
{ 
   return ( result )? ( (int) mysql_num_rows( result ) ) : -1;
}
#endif

#ifdef NO_DB
int US_DB2::writeBlobToDB( const QString& , const QString& , const int ) { return 0; }
#else
int US_DB2::writeBlobToDB( const QString& filename, 
    const QString& procedure, const int tableID )
{
   // The procedure name is pasted into the query below, so refuse it before
   // reading the file.
   if ( !isProcedureName( procedure ) )
   {
      return refuseArguments( QStringList() << procedure );
   }

   // First let's read the file
   QFile fin( filename );

   if ( ! fin.open( QIODevice::ReadOnly ) )
   {
      error = QString( "writeBlob: cannot open file " ) + filename;
      db_errno = DBERROR;
      return DBERROR;
   }

   QByteArray blobData = fin.readAll();
   fin.close();

   if ( blobData.size() < 1 )
   {
      error = QString( "writeBlob: no data in file " ) + filename;
      db_errno = DBERROR;
      return DBERROR;
   }

   if ( tableID == 0 )
   {
      error = QString( "writeBlob: don't know which record data belongs to in " ) + filename;
      db_errno = DBERROR;
      return DBERROR;
   }

   // Create an escaped version of the data
   QByteArray blobData_escaped;
   ulong escaped_length = mysqlEscapeString( blobData_escaped, blobData, blobData.size() );

   // Calculate a checksum
   QByteArray checksum = 
        QCryptographicHash::hash( blobData, QCryptographicHash::Md5 ).toHex();

   // Now let's start building the query
   QString queryPart1 = "CALL " + procedure + "('" + escapeLiteral( guid ) + "', '" + escapeLiteral( userPW ) + "', " +
                        QString::number( tableID ) + ", '";
   QByteArray sqlQuery( escaped_length 
                      + queryPart1.size()
                      + checksum.size() + 7, '\0' );
   strcpy( sqlQuery.data(), queryPart1.toLatin1().constData() );
   char* queryPtr = sqlQuery.data() + queryPart1.size();
   memcpy( queryPtr, blobData_escaped.data(), escaped_length );
   queryPtr += escaped_length;
   strcpy( queryPtr, "', '" );
   queryPtr += 4;
   memcpy( queryPtr, checksum.data(), checksum.size() );
   queryPtr += checksum.size();
   strcpy( queryPtr, "')\0" );

   /*
   QByteArray sqlQuery2( escaped_length 
                       + queryPart1.size()
                       + checksum.size() + 7, '\0' );
   sqlQuery2 = queryPart1.toLatin1()
             + blobData_escaped + "', '"
             + checksum + "')\0";

   ulong checkSize = escaped_length + queryPart1.size() + checksum.size() + 7;
   qDebug() << ( ( sqlQuery == sqlQuery2 ) ? "check equal" : "check not equal" );
   qDebug() << "check2 " << memcmp( sqlQuery.data(), sqlQuery2.data(), checkSize );
*/

   // We can't use rawQuery() since it takes a QString
   drainResults();

   if ( mysql_query( db, sqlQuery.data() ) != 0 )
   {
     error = QString( "MySQL error: " ) + mysql_error( db ); // ALEXEY: writing huge blob, MySql server has gone away...
     noteStatementError();

     db_errno = DBERROR;
     return DBERROR;
   }

   result   = mysql_store_result( db );
   row      = mysql_fetch_row( result );
   db_errno = atoi( row[ 0 ] );

//qDebug() << "Debug " << lastDebug();
   mysql_free_result( result );
   result = NULL;

   if ( db_errno == BAD_CHECKSUM )
   {
      error = QString( "writeBlob: data transmission error (MD5 checksum)" ) ;

      return BAD_CHECKSUM;
   }

   else if ( db_errno != OK )
   {
      error = QString( "MySQL error: " ) + lastError();

      return db_errno;
   }

   return db_errno;
}
#endif

int US_DB2::writeBlobFile( const QString& filename, const QByteArray& data, QString& error )
{
   QFile fout( filename );
   if ( !fout.open( QIODevice::WriteOnly ) )
   {
      error = QString( "readBlob: could not write file " ) + filename;
      return DBERROR;
   }

   const qint64  written = fout.write( data );
   const bool    flushed = fout.flush();
   const bool    failed  = written != data.size() || !flushed || fout.error() != QFileDevice::NoError;
   const QString reason  = fout.errorString();
   fout.close();

   if ( failed )
   {
      error = QString( "readBlob: could not write all %1 bytes to %2: %3" ).arg( data.size() ).arg( filename, reason );
      QFile::remove( filename );
      return DBERROR;
   }
   return OK;
}

#ifdef NO_DB
int US_DB2::readBlobFromDB( const QString& , const QString& , const int ) { return 0; }
#else
int US_DB2::readBlobFromDB( const QString& filename, 
    const QString& procedure, const int tableID )
{
   // First let's build the query
   const QString sqlQuery = composeQuery( "CALL", QStringList() << procedure << QString::number( tableID ), guid, userPW );
   if ( sqlQuery.isEmpty() )
   {
      return refuseArguments( QStringList() << procedure );
   }

   // We can't use standard methods because the
   // binary data doesn't all transfer

   // Make sure that we clear out any unused
   //   result sets
   drainResults();

   if ( mysql_query( db, sqlQuery.toLatin1() ) != OK )
   {
      error = QString( "MySQL error: " ) + mysql_error( db );
      noteStatementError();
      db_errno = DBERROR;
      return DBERROR;
   }

   // First result set is status
   result   = mysql_store_result( db );
   row      = result != NULL ? mysql_fetch_row( result ) : NULL;
   if ( row == NULL || row[ 0 ] == NULL )
   {
      if ( result != NULL )
      {
         mysql_free_result( result );
         result = NULL;
      }
      error    = QString( "readBlob: no status returned by " ) + procedure;
      db_errno = DBERROR;
      return db_errno;
   }
   db_errno = atoi( row[ 0 ] );

   mysql_free_result( result );
   result = NULL;

   // A failed status has no data to read
   if ( db_errno != OK )
   {
      drainResults();
      noteRead( procedure + " " + QString::number( tableID ), db_errno, 0, QString() );
      return db_errno;
   }

   // Now get the result data
   if ( mysql_next_result( db ) == 0 )
   {
      result = mysql_store_result( db );

      // Make sure we get the data and the right number of bytes
      row    = result != NULL ? mysql_fetch_row( result ) : NULL;
      if ( row == NULL || row[ 0 ] == NULL || row[ 1 ] == NULL )
      {
         if ( result != NULL )
         {
            mysql_free_result( result );
            result = NULL;
         }
         error    = QString( "readBlob: " ) + procedure + " returned no data for ID " + QString::number( tableID );
         db_errno = NOROWS;
         return db_errno;
      }
      ulong* lengths = mysql_fetch_lengths( result );

      // Now convert
      QByteArray aucData( row[ 0 ], lengths[ 0 ] );
      QByteArray checksum = row[ 1 ];
      QByteArray calculated = 
           QCryptographicHash::hash( aucData, QCryptographicHash::Md5 ).toHex();

      mysql_free_result( result );
      result = NULL;

      noteRead( procedure + " " + QString::number( tableID ), db_errno, aucData.size(),
                QString( QCryptographicHash::hash( aucData, QCryptographicHash::Sha256 ).toHex() ) );

      // Since we got data, let's write it out
      if ( checksum != calculated )
      {
         error = QString( "readBlob: data transmission error (MD5 checksum)" ) ;

         db_errno = BAD_CHECKSUM;
      }

      else
      {
         const int written = writeBlobFile( filename, aucData, error );
         if ( written != OK )
         {
            db_errno = written;
         }
      }
if(!error.isEmpty()) qDebug() << error;
   }

   return db_errno;
}
#endif

#ifdef NO_DB
int US_DB2::lastInsertID( void ){ return 0; }
#else
int US_DB2::lastInsertID( void )
{
   int ID = -1;

   this->rawQuery( "SELECT last_insertID()" );
   
   if ( result )
   {
      row = mysql_fetch_row( result );
      ID = atoi( row[ 0 ] );
      mysql_free_result( result );
      result = NULL;
   }

   return ID;
}
#endif

#ifdef NO_DB
QString US_DB2::lastDebug( void ){ return ""; }
#else
QString US_DB2::lastDebug( void )
{
   QString debug = "";

   // Let's see if there is a debug message available
   this->rawQuery( "SELECT last_debug()" );
   if ( result )
   {
      row       = mysql_fetch_row( result );
      debug     = row[ 0 ];
      mysql_free_result( result );
      result = NULL;
   }

   return ( debug );
}
#endif

#ifdef NO_DB
unsigned long US_DB2::mysqlEscapeString( QByteArray& , QByteArray& , unsigned long  ) { return 0; }
#else
unsigned long US_DB2::mysqlEscapeString( QByteArray& to, QByteArray& from, unsigned long length )
{
   // Size the QByteArray properly
   // worst case every character has to be escaped plus a trailing \0
   to.resize( length * 2 + 1 );

   const char* fromPtr = from.constData();
   char* toPtr         = to.data();

   // to_length is the length of the QByteArray without the \0, but according to the docs
   // the trailing \0 is still written for the mariadb-/mysql-connector
   ulong to_length = mysql_real_escape_string( db, toPtr, fromPtr, length );

   // Size string appropriately and return new length
   // The trailing '\0' shouldn't be included in the size
   to.resize( to_length );
   return to_length;
}
#endif

#ifdef NO_DB
bool US_DB2::configure_ssl( QString& err )
{
   error = "";
   err = error;
   return true;
}
#else
bool US_DB2::configure_ssl( QString& err )
{
   int success = -1;
   error = "";
   err = error;
   // Set connection to use ssl encryption.
   // No client certificate is sent.  No database account requires one, and a
   // server whose TLS library refuses SHA-1 certificate signatures rejected the
   // handshake when the shared one formerly in etc/mysql was sent.  TLS stays
   // on: libmariadb enables it when a CA file is set, libmysql through
   // MYSQL_OPT_SSL_MODE below.
   success = mysql_options( db, MYSQL_OPT_SSL_CA, caFile.toLatin1().constData() );
   if ( success != 0 ) {
      error = QString( "Error setting SSL CA file: " ) + caFile;
      err = error;
      return false;
   }
   success = mysql_options( db, MYSQL_OPT_SSL_CAPATH, nullptr );
   if ( success != 0 ) {
      error = QString( "Error setting SSL CA path " );
      err = error;
      return false;
   }
   // Due to legacy certs and ciphers, security policies must be relaxed
   if ( US_Settings::debug_match( "DB_ENFORCE_DEFAULT_SSL_SECURITY" ) ) {
#if !defined(__MINGW64__)
         // set default SSL ciphers
         success = mysql_options( db, MYSQL_OPT_SSL_CIPHER, CIPHER );
         if ( success != 0 ) {
            error = QString( "Error setting SSL cipher: " ) + CIPHER;
            err = error;
            return false;
         }
#endif
      // the user enforces default security
      return true;
   }
#if !defined(__MINGW64__)
   // apply :@SECLEVEL=0 to the cipher
   const QString cipher = QString::asprintf( "%s:@SECLEVEL=0", CIPHER );
   success = mysql_options( db, MYSQL_OPT_SSL_CIPHER, cipher.toLatin1().constData() );
   if ( success != 0 ) {
      error = QString( "Error setting SSL cipher: " ) + cipher;
      err = error;
      return false;
   }
#else
   // MSYS2/64 (MINGW64) Windows builds link a Schannel-backed libmariadb,
   // which fails to match any suite from the OpenSSL-style CIPHER list
   // above (TLS SEC_E_ALGORITHM_MISMATCH, "no cipher match"). Skip setting
   // MYSQL_OPT_SSL_CIPHER here and let the backend negotiate its own
   // default suite set instead. Does not affect MSVC/vcpkg builds
   // (__MINGW64__ is not defined under MSVC). See ultrascan-tickets#940.
#endif
   // force a minimum of TLS 1.2
   const QString tls_versions ("TLSv1.2,TLSv1.3");
#if defined(LIBMARIADB)
   // for libmariadb it is MARIADB_OPT_TLS_VERSION
   success = mysql_options( db, MARIADB_OPT_TLS_VERSION, tls_versions.toLatin1().constData() );
#else
   // for libmysql it is MYSQL_OPT_TLS_VERSION
   success = mysql_options( db, MYSQL_OPT_TLS_VERSION, tls_versions.toLatin1().constData() );
#endif
   if ( success != 0 ) {
      error = QString( "Error setting TLS version: " ) + tls_versions;
      err = error;
      return false;
   }
   // disable verification of ssl server cert (hostname)
#if defined(LIBMARIADB)
   // for libmariadb disable MYSQL_OPT_SSL_VERIFY_SERVER_CERT
   unsigned long verify = 0; // 0 = disable, 1 = enable
   success = mysql_options( db, MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &verify );
#else
   // for libmysql set MYSQL_OPT_SSL_MODE to SSL_MODE_REQUIRED
   unsigned int ssl_mode = SSL_MODE_REQUIRED; // SSL on, but no CA/hostname verification
   success = mysql_options( db, MYSQL_OPT_SSL_MODE, &ssl_mode );
#endif
   if ( success != 0 ) {
      error = QString( "Error disabling SSL verify server cert." );
      err = error;
      return false;
   }
   return true;
}
#endif
