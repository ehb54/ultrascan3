//! \file test_us_db2_transactions.cpp
// US_DB2 transaction outcomes that only a live server can produce.
//
// InnoDB answers a deadlock by rolling back the victim's whole transaction,
// which ends it just as an implicit commit does.  These tests force a real
// deadlock between two connections and check that the victim's commit and
// rollback name the deadlock instead of claiming its rows were kept, and that
// a transaction ended without any error to the client is never committed.
//
// They need a MariaDB or MySQL server and skip without one.  Set
//   US3_TEST_DB_HOST      host or host:port
//   US3_TEST_DB_NAME      a scratch database; the tests create their own
//                         table and procedures
//   US3_TEST_DB_USER      needs CREATE ROUTINE on that database, and PROCESS
//                         to read INNODB_TRX while setting up the deadlock
//   US3_TEST_DB_PASSWORD
//
// US_DB2 always connects over TLS, with etc/mysql/ca-cert.pem as its CA and
// no client certificate, so the server must have TLS on.  Some client
// libraries also check that the server certificate chains to that CA.
// Without that the connect fails and the tests fail rather than skip.

#include <gtest/gtest.h>

#include "us_db2.h"

#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <chrono>
#include <memory>
#include <thread>

namespace
{
#ifndef NO_DB
const char* const table = "us3_test_txn";

// Rolls back the caller's transaction without returning an error, as a
// procedure that catches a deadlock in a handler leaves it.
const char* const rollbackProcedure = "us3_test_txn_rollback";

// Returns a status row, then fails producing its data set.
const char* const failingProcedure = "us3_test_txn_fail";

// Records the status it is given in @US3_LAST_ERRNO and returns no status set,
// as US3 procedures do on an empty GUID or a failed verify_user.
const char* const silentProcedure = "us3_test_txn_silent";

// Commits on its own: START TRANSACTION commits whatever the caller had open.
const char* const committingProcedure = "us3_test_txn_commits";

// The shape of the autoflow procedures that commit: a status set, then their
// own COMMIT, so the transaction is seen to end only after the set is read.
const char* const committingAfterSetProcedure = "us3_test_txn_commits_after_set";

// A status set then a data set, as most US3 read procedures return.
const char* const dataProcedure = "us3_test_txn_data";

struct LiveDb
{
      QString host;
      QString name;
      QString user;
      QString password;

      bool    configured() const
      {
         return !host.isEmpty() && !name.isEmpty() && !user.isEmpty();
      }
};

LiveDb liveDb()
{
   return { qEnvironmentVariable( "US3_TEST_DB_HOST" ),
            qEnvironmentVariable( "US3_TEST_DB_NAME" ),
            qEnvironmentVariable( "US3_TEST_DB_USER" ),
            qEnvironmentVariable( "US3_TEST_DB_PASSWORD" ) };
}

// Runs a statement and returns the first column of its first row.
QString scalar( US_DB2& db, const QString& sql )
{
   db.rawQuery( sql );
   return db.next() ? db.value( 0 ).toString() : QString();
}

class US_DB2_LiveTransaction : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         const LiveDb live = liveDb();
         if ( !live.configured() )
         {
            GTEST_SKIP() << "US3_TEST_DB_HOST, US3_TEST_DB_NAME and US3_TEST_DB_USER not set";
         }

         first  = std::make_unique<US_DB2>();
         second = std::make_unique<US_DB2>();

         QString error;
         ASSERT_TRUE( first->connect( live.host, live.name, live.user, live.password, error ) ) << error.toStdString();
         ASSERT_TRUE( second->connect( live.host, live.name, live.user, live.password, error ) ) << error.toStdString();

         first->rawQuery( QString( "CREATE TABLE IF NOT EXISTS %1 ( id INT PRIMARY KEY, v INT ) ENGINE=InnoDB" ).arg( table ) );
         first->rawQuery( QString( "DELETE FROM %1" ).arg( table ) );
         first->rawQuery( QString( "INSERT INTO %1 VALUES ( 1, 0 ), ( 2, 0 )" ).arg( table ) );
         ASSERT_EQ( scalar( *first, QString( "SELECT COUNT(*) FROM %1" ).arg( table ) ), "2" );

         first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( rollbackProcedure ) );
         first->rawQuery( QString( "CREATE PROCEDURE %1() BEGIN ROLLBACK; END" ).arg( rollbackProcedure ) );
         first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( failingProcedure ) );
         first->rawQuery(
            QString( "CREATE PROCEDURE %1() BEGIN SELECT 0; SELECT * FROM us3_test_no_such_table; END" ).arg( failingProcedure ) );
         first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( committingProcedure ) );
         first->rawQuery( QString( "CREATE PROCEDURE %1() BEGIN START TRANSACTION; COMMIT; END" ).arg( committingProcedure ) );
         first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( committingAfterSetProcedure ) );
         first->rawQuery( QString( "CREATE PROCEDURE %1() BEGIN START TRANSACTION; SELECT 0 AS status; COMMIT; END" )
                             .arg( committingAfterSetProcedure ) );
         first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( dataProcedure ) );
         first->rawQuery( QString( "CREATE PROCEDURE %1() BEGIN SELECT 0 AS status; SELECT 42 AS answer, 'forty-two' AS name; END" )
                             .arg( dataProcedure ) );
         first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( silentProcedure ) );
         first->rawQuery( QString( "CREATE PROCEDURE %1( p INT ) BEGIN SET @US3_LAST_ERRNO = p; "
                                   "SET @US3_LAST_ERROR = CONCAT( 'silent status ', p ); END" )
                             .arg( silentProcedure ) );

         // The US3 schema's status functions, created only where they are missing.
         createdStatusFunctions = scalar( *first,
                                          "SELECT COUNT(*) FROM information_schema.ROUTINES WHERE "
                                          "ROUTINE_SCHEMA = DATABASE() AND ROUTINE_NAME = 'last_errno'" ) == "0";
         if ( createdStatusFunctions )
         {
            first->rawQuery( "CREATE FUNCTION last_errno() RETURNS INT NO SQL RETURN @US3_LAST_ERRNO" );
            first->rawQuery( "CREATE FUNCTION last_error() RETURNS TEXT NO SQL RETURN @US3_LAST_ERROR" );
         }

         ASSERT_EQ( scalar( *first,
                            QString( "SELECT COUNT(*) FROM information_schema.ROUTINES WHERE ROUTINE_SCHEMA = DATABASE() "
                                     "AND ROUTINE_NAME IN ( '%1', '%2', '%3', '%4', '%5', '%6', 'last_errno', 'last_error' )" )
                               .arg( rollbackProcedure,
                                     failingProcedure,
                                     silentProcedure,
                                     committingProcedure,
                                     committingAfterSetProcedure,
                                     dataProcedure ) ),
                    "8" )
            << "the test user needs CREATE ROUTINE";
      }

      void TearDown() override
      {
         if ( first )
         {
            // An open transaction would keep the table from being dropped
            QString ignored;
            first->rollbackTransaction( ignored );
            second->rollbackTransaction( ignored );
            first->rawQuery( QString( "DROP TABLE IF EXISTS %1" ).arg( table ) );
            first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( rollbackProcedure ) );
            first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( failingProcedure ) );
            first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( silentProcedure ) );
            first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( committingProcedure ) );
            first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( committingAfterSetProcedure ) );
            first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( dataProcedure ) );
            if ( createdStatusFunctions )
            {
               first->rawQuery( "DROP FUNCTION IF EXISTS last_errno" );
               first->rawQuery( "DROP FUNCTION IF EXISTS last_error" );
            }
         }
      }

      // Each connection locks one row, then asks for the other's.  The server
      // breaks the cycle by rolling one of them back; that one is returned.
      US_DB2* deadlock()
      {
         QString error;
         EXPECT_TRUE( first->beginTransaction( error ) ) << error.toStdString();
         EXPECT_TRUE( second->beginTransaction( error ) ) << error.toStdString();

         first->rawQuery( QString( "UPDATE %1 SET v = 1 WHERE id = 1" ).arg( table ) );
         second->rawQuery( QString( "UPDATE %1 SET v = 2 WHERE id = 2" ).arg( table ) );

         // This one blocks on the second connection's lock, so it runs aside.
         std::thread blocked( [this] { first->rawQuery( QString( "UPDATE %1 SET v = 1 WHERE id = 2" ).arg( table ) ); } );

         // Wait until the server shows it waiting, so the next update closes the
         // cycle rather than racing it.
         for ( int tries = 0; tries < 100; ++tries )
         {
            if ( scalar( *second, "SELECT COUNT(*) FROM information_schema.INNODB_TRX WHERE trx_state = 'LOCK WAIT'" ) != "0" )
            {
               break;
            }
            std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );
         }

         second->rawQuery( QString( "UPDATE %1 SET v = 2 WHERE id = 1" ).arg( table ) );
         blocked.join();

         const bool first_lost  = first->lastError().contains( "Deadlock" );
         const bool second_lost = second->lastError().contains( "Deadlock" );
         EXPECT_NE( first_lost, second_lost ) << "exactly one connection should be the deadlock victim";

         return first_lost ? first.get() : second.get();
      }

      US_DB2* survivor( US_DB2* victim )
      {
         return victim == first.get() ? second.get() : first.get();
      }

      std::unique_ptr<US_DB2> first;
      std::unique_ptr<US_DB2> second;
      bool                    createdStatusFunctions = false;
};

// Any statement a caller runs after a failed query, such as an error lookup,
// refreshes the server status, which no longer shows a transaction.  The
// rollback must not read that as an implicit commit.
TEST_F( US_DB2_LiveTransaction, RollbackAfterDeadlockNamesTheDeadlock )
{
   US_DB2* victim = deadlock();

   QString error;
   EXPECT_FALSE( victim->rollbackTransaction( error ) );
   EXPECT_TRUE( error.contains( "deadlock" ) ) << error.toStdString();
   EXPECT_FALSE( error.contains( "may have been kept" ) ) << error.toStdString();

   EXPECT_TRUE( survivor( victim )->commitTransaction( error ) ) << error.toStdString();
}

// With nothing run after the deadlock, the status still predates it, and a
// COMMIT would succeed as a no-op.  The commit must be refused all the same.
TEST_F( US_DB2_LiveTransaction, CommitAfterDeadlockIsRefused )
{
   US_DB2* victim = deadlock();

   QString error;
   EXPECT_FALSE( victim->commitTransaction( error ) );
   EXPECT_TRUE( error.contains( "deadlock" ) ) << error.toStdString();

   // The caller rolls back after a failed commit, as the contract asks.
   EXPECT_FALSE( victim->rollbackTransaction( error ) );
   EXPECT_TRUE( error.contains( "deadlock" ) ) << error.toStdString();

   US_DB2* winner = survivor( victim );
   EXPECT_TRUE( winner->commitTransaction( error ) ) << error.toStdString();

   // Only the survivor's writes are in the table.
   const QString expected = winner == first.get() ? "1" : "2";
   EXPECT_EQ( scalar( *winner, QString( "SELECT v FROM %1 WHERE id = 1" ).arg( table ) ), expected );
   EXPECT_EQ( scalar( *winner, QString( "SELECT v FROM %1 WHERE id = 2" ).arg( table ) ), expected );
}

// The server rolled the victim back, but the status the client holds still
// shows the transaction open. A write now would commit on its own, so it is
// refused until the caller rolls back.
TEST_F( US_DB2_LiveTransaction, AWriteAfterADeadlockIsRefused )
{
   US_DB2* victim = deadlock();

   victim->query( QString( "INSERT INTO %1 VALUES ( 3, 9 )" ).arg( table ) );
   EXPECT_EQ( victim->lastErrno(), IUS_DB2::DBERROR );
   EXPECT_TRUE( victim->lastError().contains( "deadlock" ) ) << victim->lastError().toStdString();

   QString error;
   EXPECT_FALSE( victim->rollbackTransaction( error ) );
   EXPECT_TRUE( error.contains( "deadlock" ) ) << error.toStdString();

   US_DB2* winner = survivor( victim );
   EXPECT_TRUE( winner->commitTransaction( error ) ) << error.toStdString();
   EXPECT_EQ( scalar( *winner, QString( "SELECT COUNT(*) FROM %1 WHERE id = 3" ).arg( table ) ), "0" );
}

// A transaction ended by a statement that commits implicitly, with no error
// to say so, is reported without guessing which way it ended.
TEST_F( US_DB2_LiveTransaction, RollbackAfterImplicitCommitDoesNotClaimACause )
{
   QString error;
   ASSERT_TRUE( first->beginTransaction( error ) ) << error.toStdString();
   first->rawQuery( QString( "UPDATE %1 SET v = 1 WHERE id = 1" ).arg( table ) );
   first->rawQuery( QString( "ANALYZE TABLE %1" ).arg( table ) );

   EXPECT_FALSE( first->rollbackTransaction( error ) );
   EXPECT_TRUE( error.contains( "may have been kept" ) ) << error.toStdString();
   EXPECT_FALSE( error.contains( "deadlock" ) ) << error.toStdString();
   EXPECT_EQ( scalar( *first, QString( "SELECT v FROM %1 WHERE id = 1" ).arg( table ) ), "1" );
}

// A procedure that commits on its own ends the caller's transaction. The call
// says so by name, nothing after it runs on the connection, and the commit is
// refused. The write before the call was committed by it and stays.
TEST_F( US_DB2_LiveTransaction, AProcedureThatCommitsStopsTheTransactionThere )
{
   QString error;
   ASSERT_TRUE( first->beginTransaction( error ) ) << error.toStdString();
   first->rawQuery( QString( "UPDATE %1 SET v = 1 WHERE id = 1" ).arg( table ) );

   EXPECT_NE( first->statusQuery( QString( "CALL %1()" ).arg( committingProcedure ) ), IUS_DB2::OK );
   EXPECT_TRUE( first->lastError().contains( QString( "CALL %1" ).arg( committingProcedure ) ) )
      << first->lastError().toStdString();

   first->query( QString( "UPDATE %1 SET v = 1 WHERE id = 2" ).arg( table ) );
   EXPECT_EQ( first->lastErrno(), IUS_DB2::DBERROR );
   EXPECT_TRUE( first->lastError().contains( "were not run" ) ) << first->lastError().toStdString();

   EXPECT_FALSE( first->commitTransaction( error ) );
   EXPECT_FALSE( first->rollbackTransaction( error ) );

   EXPECT_EQ( scalar( *second, QString( "SELECT v FROM %1 WHERE id = 1" ).arg( table ) ), "1" );
   EXPECT_EQ( scalar( *second, QString( "SELECT v FROM %1 WHERE id = 2" ).arg( table ) ), "0" );
}

// query() reads a procedure's results to the end at once; the data set it
// keeps stays readable, column by column, inside a transaction and out.
TEST_F( US_DB2_LiveTransaction, QueryKeepsTheDataSetReadable )
{
   for ( const bool in_transaction : { false, true } )
   {
      QString error;
      if ( in_transaction )
      {
         ASSERT_TRUE( first->beginTransaction( error ) ) << error.toStdString();
      }
      first->query( QString( "CALL %1()" ).arg( dataProcedure ) );
      EXPECT_EQ( first->lastErrno(), IUS_DB2::OK ) << first->lastError().toStdString();
      ASSERT_TRUE( first->next() );
      EXPECT_EQ( first->value( 0 ).toString(), QString( "42" ) );
      EXPECT_EQ( first->value( 1 ).toString(), QString( "forty-two" ) );
      EXPECT_FALSE( first->value( 2 ).isValid() );
      EXPECT_FALSE( first->next() );
      if ( in_transaction )
      {
         EXPECT_TRUE( first->commitTransaction( error ) ) << error.toStdString();
      }
   }
}

// The autoflow shape: the procedure's status set comes before its COMMIT.
// query() reads every set, so the call itself is reported, and nothing after
// it runs outside the transaction.
TEST_F( US_DB2_LiveTransaction, AProcedureThatCommitsAfterItsStatusSetStopsTheTransactionThere )
{
   QString error;
   ASSERT_TRUE( first->beginTransaction( error ) ) << error.toStdString();
   first->rawQuery( QString( "UPDATE %1 SET v = 1 WHERE id = 1" ).arg( table ) );

   first->query( QString( "CALL %1()" ).arg( committingAfterSetProcedure ) );
   EXPECT_EQ( first->lastErrno(), IUS_DB2::DBERROR );
   EXPECT_TRUE( first->lastError().contains( QString( "CALL %1" ).arg( committingAfterSetProcedure ) ) )
      << first->lastError().toStdString();

   first->query( QString( "UPDATE %1 SET v = 1 WHERE id = 2" ).arg( table ) );
   EXPECT_EQ( first->lastErrno(), IUS_DB2::DBERROR );
   EXPECT_TRUE( first->lastError().contains( "were not run" ) ) << first->lastError().toStdString();

   EXPECT_FALSE( first->commitTransaction( error ) );
   EXPECT_TRUE( error.contains( QString( "CALL %1" ).arg( committingAfterSetProcedure ) ) ) << error.toStdString();
   EXPECT_FALSE( first->rollbackTransaction( error ) );

   EXPECT_EQ( scalar( *second, QString( "SELECT v FROM %1 WHERE id = 2" ).arg( table ) ), "0" );
}

// Called with rawQuery(), the procedure's results are left for the caller to
// read. Draining them before the next statement shows the transaction ended,
// so that statement is refused and the call is named.
TEST_F( US_DB2_LiveTransaction, AStatementAfterAProcedureThatCommittedLaterIsRefused )
{
   QString error;
   ASSERT_TRUE( first->beginTransaction( error ) ) << error.toStdString();
   first->rawQuery( QString( "CALL %1()" ).arg( committingAfterSetProcedure ) );

   first->query( QString( "UPDATE %1 SET v = 1 WHERE id = 2" ).arg( table ) );
   EXPECT_EQ( first->lastErrno(), IUS_DB2::DBERROR );
   EXPECT_TRUE( first->lastError().contains( QString( "CALL %1" ).arg( committingAfterSetProcedure ) ) )
      << first->lastError().toStdString();
   EXPECT_TRUE( first->lastError().contains( "were not run" ) ) << first->lastError().toStdString();

   EXPECT_FALSE( first->rollbackTransaction( error ) );
   EXPECT_EQ( scalar( *second, QString( "SELECT v FROM %1 WHERE id = 2" ).arg( table ) ), "0" );
}

// The commit itself drains the results rawQuery() left, and names the call.
TEST_F( US_DB2_LiveTransaction, ACommitAfterARawCallThatCommittedLaterNamesIt )
{
   for ( const bool commit : { true, false } )
   {
      QString error;
      ASSERT_TRUE( first->beginTransaction( error ) ) << error.toStdString();
      first->rawQuery( QString( "CALL %1()" ).arg( committingAfterSetProcedure ) );

      EXPECT_FALSE( commit ? first->commitTransaction( error ) : first->rollbackTransaction( error ) );
      EXPECT_TRUE( error.contains( QString( "CALL %1" ).arg( committingAfterSetProcedure ) ) ) << error.toStdString();
      if ( commit )
      {
         first->rollbackTransaction( error );
      }
   }
}

// The transaction ends with no error the client could record, so only the
// server status shows it.  A COMMIT now would succeed as a no-op.
TEST_F( US_DB2_LiveTransaction, CommitAfterSilentRollbackIsRefused )
{
   QString error;
   ASSERT_TRUE( first->beginTransaction( error ) ) << error.toStdString();
   first->rawQuery( QString( "UPDATE %1 SET v = 1 WHERE id = 1" ).arg( table ) );
   first->rawQuery( QString( "CALL %1()" ).arg( rollbackProcedure ) );

   EXPECT_FALSE( first->commitTransaction( error ) );
   EXPECT_TRUE( error.contains( "may have been kept" ) ) << error.toStdString();

   // Until the caller rolls back, a write would commit on its own
   first->query( QString( "UPDATE %1 SET v = 1 WHERE id = 2" ).arg( table ) );
   EXPECT_EQ( first->lastErrno(), IUS_DB2::DBERROR );

   EXPECT_FALSE( first->rollbackTransaction( error ) );
   EXPECT_EQ( scalar( *first, QString( "SELECT v FROM %1 WHERE id = 1" ).arg( table ) ), "0" );
   EXPECT_EQ( scalar( *first, QString( "SELECT v FROM %1 WHERE id = 2" ).arg( table ) ), "0" );
}

// With innodb_rollback_on_timeout off, the default, a timeout undoes only the
// statement; the transaction and the writes before it are still there.
TEST_F( US_DB2_LiveTransaction, CommitAfterLockWaitTimeoutKeepsEarlierWrites )
{
   if ( scalar( *first, "SELECT @@innodb_rollback_on_timeout" ) != "0" )
   {
      GTEST_SKIP() << "innodb_rollback_on_timeout is set on this server";
   }

   QString error;
   ASSERT_TRUE( first->beginTransaction( error ) ) << error.toStdString();
   ASSERT_TRUE( second->beginTransaction( error ) ) << error.toStdString();
   second->rawQuery( QString( "UPDATE %1 SET v = 2 WHERE id = 2" ).arg( table ) );

   first->rawQuery( "SET SESSION innodb_lock_wait_timeout = 1" );
   first->rawQuery( QString( "UPDATE %1 SET v = 1 WHERE id = 1" ).arg( table ) );
   first->rawQuery( QString( "UPDATE %1 SET v = 1 WHERE id = 2" ).arg( table ) );
   ASSERT_TRUE( first->lastError().contains( "Lock wait timeout" ) ) << first->lastError().toStdString();

   EXPECT_TRUE( first->commitTransaction( error ) ) << error.toStdString();
   EXPECT_TRUE( second->rollbackTransaction( error ) ) << error.toStdString();
   EXPECT_EQ( scalar( *first, QString( "SELECT v FROM %1 WHERE id = 1" ).arg( table ) ), "1" );
   EXPECT_EQ( scalar( *first, QString( "SELECT v FROM %1 WHERE id = 2" ).arg( table ) ), "0" );
}

TEST_F( US_DB2_LiveTransaction, UnmatchedTransactionCallsAreRefused )
{
   QString error;
   EXPECT_FALSE( first->commitTransaction( error ) );
   EXPECT_EQ( error, QObject::tr( US_DB2::noTransactionMessage ).arg( "commitTransaction" ) );
   EXPECT_FALSE( first->rollbackTransaction( error ) );
   EXPECT_EQ( error, QObject::tr( US_DB2::noTransactionMessage ).arg( "rollbackTransaction" ) );

   ASSERT_TRUE( first->beginTransaction( error ) ) << error.toStdString();
   EXPECT_FALSE( first->beginTransaction( error ) );
   EXPECT_EQ( error, QObject::tr( US_DB2::transactionOpenMessage ).arg( "beginTransaction" ) );

   // The refused begin left the first transaction open.
   EXPECT_TRUE( first->commitTransaction( error ) ) << error.toStdString();
}

// query() reads a CALL as a status set followed by a data set.  A failure on
// the data set is the query's result, not the status row's OK.
TEST_F( US_DB2_LiveTransaction, QueryReportsAFailureAfterTheStatusRow )
{
   first->query( QString( "CALL %1()" ).arg( failingProcedure ) );

   EXPECT_EQ( first->lastErrno(), IUS_DB2::DBERROR );
   EXPECT_TRUE( first->lastError().contains( "us3_test_no_such_table" ) ) << first->lastError().toStdString();
   EXPECT_FALSE( first->next() );
}

// A procedure that returns without its status set reports the status it
// recorded, not the previous query's (ultrascan-tickets#1018).
TEST_F( US_DB2_LiveTransaction, QueryReadsTheStatusOfAProcedureThatReturnsNoSet )
{
   first->query( "SELECT 0" );
   ASSERT_EQ( first->lastErrno(), IUS_DB2::OK );

   first->query( QString( "CALL %1( %2 )" ).arg( silentProcedure ).arg( IUS_DB2::EMPTY ) );
   EXPECT_EQ( first->lastErrno(), IUS_DB2::EMPTY );
   EXPECT_EQ( first->lastError(), QString( "silent status %1" ).arg( IUS_DB2::EMPTY ) );
   EXPECT_FALSE( first->next() );

   first->query( QString( "CALL %1( 0 )" ).arg( silentProcedure ) );
   EXPECT_EQ( first->lastErrno(), IUS_DB2::OK );
   EXPECT_TRUE( first->lastError().isEmpty() ) << first->lastError().toStdString();
}

// A CALL the server refuses itself reports the server's reason, not what
// last_error() still holds from an earlier procedure.
TEST_F( US_DB2_LiveTransaction, StatusQueryKeepsTheServersReasonForARefusedCall )
{
   const QString earlier = QString( "silent status %1" ).arg( IUS_DB2::EMPTY );
   first->query( QString( "CALL %1( %2 )" ).arg( silentProcedure ).arg( IUS_DB2::EMPTY ) );
   ASSERT_EQ( scalar( *first, "SELECT last_error()" ), earlier );

   // The procedure takes one argument.
   EXPECT_EQ( first->statusQuery( QString( "CALL %1()" ).arg( silentProcedure ) ), IUS_DB2::DBERROR );
   EXPECT_EQ( first->lastErrno(), IUS_DB2::DBERROR );
   EXPECT_TRUE( first->lastError().contains( silentProcedure ) ) << first->lastError().toStdString();
   EXPECT_NE( first->lastError(), earlier );
}
#endif
} // namespace

// A statement that fails after a procedure's status set fails the call, with
// the server's reason, however the call was made.
TEST_F( US_DB2_LiveTransaction, AFailureAfterTheStatusSetFailsTheCall )
{
   const QString after_status = "us3_test_fails_after_status";
   const QString after_data   = "us3_test_fails_after_data";
   first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( after_status ) );
   first->rawQuery(
      QString( "CREATE PROCEDURE %1() BEGIN SELECT 0; INSERT INTO %2 VALUES ( 1, 0 ); END" ).arg( after_status, table ) );
   first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( after_data ) );
   first->rawQuery(
      QString( "CREATE PROCEDURE %1() BEGIN SELECT 0; SELECT 7; INSERT INTO %2 VALUES ( 1, 0 ); END" ).arg( after_data, table ) );

   EXPECT_EQ( first->statusQuery( QString( "CALL %1()" ).arg( after_status ) ), IUS_DB2::DBERROR );
   EXPECT_TRUE( first->lastError().contains( "Duplicate" ) ) << first->lastError().toStdString();

   first->query( QString( "CALL %1()" ).arg( after_data ) );
   EXPECT_EQ( first->lastErrno(), IUS_DB2::DBERROR );
   EXPECT_TRUE( first->lastError().contains( "Duplicate" ) ) << first->lastError().toStdString();
   EXPECT_FALSE( first->next() );

   first->rawQuery( QString( "DROP PROCEDURE %1" ).arg( after_status ) );
   first->rawQuery( QString( "DROP PROCEDURE %1" ).arg( after_data ) );
}

// A deadlock after the status set rolls the transaction back: the call says
// so, and nothing after it runs.
TEST_F( US_DB2_LiveTransaction, ADeadlockAfterTheStatusSetStopsTheTransactionThere )
{
   const QString procedure = "us3_test_deadlocks_after_status";
   first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( procedure ) );
   first->rawQuery( QString( "CREATE PROCEDURE %1() BEGIN SELECT 0; "
                             "SIGNAL SQLSTATE '40001' SET MYSQL_ERRNO = 1213; END" )
                       .arg( procedure ) );

   QString error;
   ASSERT_TRUE( first->beginTransaction( error ) ) << error.toStdString();
   EXPECT_EQ( first->statusQuery( QString( "CALL %1()" ).arg( procedure ) ), IUS_DB2::DBERROR );
   EXPECT_TRUE( first->lastError().contains( "deadlock" ) ) << first->lastError().toStdString();

   first->query( QString( "INSERT INTO %1 VALUES ( 3, 9 )" ).arg( table ) );
   EXPECT_TRUE( first->lastError().contains( "deadlock" ) ) << first->lastError().toStdString();
   EXPECT_FALSE( first->commitTransaction( error ) );
   first->rollbackTransaction( error );
   EXPECT_EQ( scalar( *second, QString( "SELECT COUNT(*) FROM %1 WHERE id = 3" ).arg( table ) ), "0" );

   first->rawQuery( QString( "DROP PROCEDURE %1" ).arg( procedure ) );
}

// A blob is written to its file only when the whole call succeeded
TEST_F( US_DB2_LiveTransaction, AFailedBlobReadWritesNoFile )
{
   const QString whole  = "us3_test_blob";
   const QString failed = "us3_test_blob_then_fails";
   for ( const QString& name : { whole, failed } )
   {
      first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( name ) );
   }
   first->rawQuery(
      QString( "CREATE PROCEDURE %1( g TEXT, p TEXT, i INT ) BEGIN SELECT 0; SELECT 'abc', MD5( 'abc' ); END" ).arg( whole ) );
   first->rawQuery( QString( "CREATE PROCEDURE %1( g TEXT, p TEXT, i INT ) BEGIN SELECT 0; SELECT 'abc', MD5( 'abc' ); "
                             "INSERT INTO %2 VALUES ( 1, 0 ); END" )
                       .arg( failed, table ) );

   QTemporaryDir dir;
   EXPECT_EQ( first->readBlobFromDB( dir.filePath( "whole" ), whole, 1 ), IUS_DB2::OK ) << first->lastError().toStdString();
   EXPECT_TRUE( QFile::exists( dir.filePath( "whole" ) ) );
   EXPECT_EQ( first->readBlobFromDB( dir.filePath( "failed" ), failed, 1 ), IUS_DB2::DBERROR );
   EXPECT_TRUE( first->lastError().contains( "Duplicate" ) ) << first->lastError().toStdString();
   EXPECT_FALSE( QFile::exists( dir.filePath( "failed" ) ) );

   for ( const QString& name : { whole, failed } )
   {
      first->rawQuery( QString( "DROP PROCEDURE %1" ).arg( name ) );
   }
}

// Every way of calling the database is refused once the transaction is lost,
// and the scope object that owns it rolls it back on leaving.
TEST_F( US_DB2_LiveTransaction, EveryCallIsRefusedUntilTheOwningScopeRollsBack )
{
   QTemporaryDir dir;
   const QString file = dir.filePath( "blob" );
   QFile         blob( file );
   ASSERT_TRUE( blob.open( QIODevice::WriteOnly ) );
   blob.write( "abc" );
   blob.close();

   QString error;
   {
      US_DB2Transaction scope( first.get() );
      ASSERT_TRUE( scope.begin( error ) ) << error.toStdString();
      first->statusQuery( QString( "CALL %1()" ).arg( committingProcedure ) );

      EXPECT_EQ( first->statusQuery( QStringList{ silentProcedure } ), IUS_DB2::DBERROR );
      EXPECT_TRUE( first->lastError().contains( "were not run" ) ) << first->lastError().toStdString();
      EXPECT_EQ( first->functionQuery( QStringList{ "last_errno" } ), IUS_DB2::DBERROR );
      EXPECT_EQ( first->writeBlobToDB( file, "us3_test_no_such_procedure", 1 ), IUS_DB2::DBERROR );
      EXPECT_TRUE( first->lastError().contains( "were not run" ) ) << first->lastError().toStdString();
      EXPECT_EQ( first->readBlobFromDB( dir.filePath( "out" ), "us3_test_no_such_procedure", 1 ), IUS_DB2::DBERROR );
      EXPECT_TRUE( first->lastError().contains( "were not run" ) ) << first->lastError().toStdString();
   }
   EXPECT_FALSE( first->transactionActive() );
   EXPECT_EQ( scalar( *first, "SELECT 1" ), "1" );
}

// A failed statement carries no server status, so when it rolled back first,
// only the commit finds out. A write after that would commit on its own.
TEST_F( US_DB2_LiveTransaction, NothingRunsAfterACommitFindsTheTransactionGone )
{
   const QString procedure = "us3_test_rolls_back_then_fails";
   first->rawQuery( QString( "DROP PROCEDURE IF EXISTS %1" ).arg( procedure ) );
   first->rawQuery( QString( "CREATE PROCEDURE %1() BEGIN ROLLBACK; SIGNAL SQLSTATE '45000'; END" ).arg( procedure ) );

   QString error;
   ASSERT_TRUE( first->beginTransaction( error ) ) << error.toStdString();
   first->rawQuery( QString( "UPDATE %1 SET v = 1 WHERE id = 1" ).arg( table ) );
   first->rawQuery( QString( "CALL %1()" ).arg( procedure ) );
   EXPECT_FALSE( first->commitTransaction( error ) );

   first->query( QString( "UPDATE %1 SET v = 1 WHERE id = 2" ).arg( table ) );
   EXPECT_EQ( first->lastErrno(), IUS_DB2::DBERROR );
   first->rollbackTransaction( error );
   EXPECT_EQ( scalar( *second, QString( "SELECT v FROM %1 WHERE id = 2" ).arg( table ) ), "0" );

   first->rawQuery( QString( "DROP PROCEDURE %1" ).arg( procedure ) );
}
