//! \file test_us_db_unit_of_work.cpp
// US_DbUnitOfWork against a scripted connection: what it sends, in what
// order, and how each failure is classified.  The live behavior (rollback,
// lock waits, the operation record) is covered by the GMP signing database
// suite, whose store is built on it.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "mock_us_db2.h"
#include "us_db_unit_of_work.h"

#include <QMap>
#include <QStringList>

using ::testing::_;
using ::testing::An;
using ::testing::Invoke;
using ::testing::NiceMock;
using ::testing::Return;

namespace
{
// A connection that records each statement and transaction call, and fails
// the statement containing a given text with a given server error.
class ScriptedConnection
{
   public:
      ScriptedConnection()
      {
         ON_CALL( db, rawQuery( _ ) )
            .WillByDefault( Invoke(
               [this]( const QString& sql )
               {
                  sent << sql;
                  pending = rowsFor.value( sql );
                  errno_  = 0;
                  for ( auto it = failures.constBegin(); it != failures.constEnd(); ++it )
                  {
                     if ( sql.contains( it.key() ) )
                     {
                        errno_ = it.value();
                     }
                  }
               } ) );
         ON_CALL( db, lastServerErrno() ).WillByDefault( Invoke( [this] { return errno_; } ) );
         ON_CALL( db, lastError() ).WillByDefault( Return( QString( "scripted error" ) ) );
         ON_CALL( db, next() )
            .WillByDefault( Invoke(
               [this]
               {
                  if ( pending.isEmpty() )
                  {
                     return false;
                  }
                  current = pending.takeFirst();
                  return true;
               } ) );
         ON_CALL( db, value( _ ) ).WillByDefault( Invoke( [this]( unsigned i ) { return QVariant( current.value( i ) ); } ) );
         ON_CALL( db, transactionActive() ).WillByDefault( Invoke( [this] { return open; } ) );
         ON_CALL( db, beginTransaction( _ ) )
            .WillByDefault( Invoke(
               [this]( QString& )
               {
                  sent << "BEGIN";
                  open = true;
                  return true;
               } ) );
         ON_CALL( db, commitTransaction( _ ) )
            .WillByDefault( Invoke(
               [this]( QString& error )
               {
                  sent << "COMMIT";
                  errno_ = commitErrno;
                  if ( commitErrno != 0 )
                  {
                     error = "commit failed";
                     return false;
                  }
                  open = false;
                  return true;
               } ) );
         ON_CALL( db, rollbackTransaction( _ ) )
            .WillByDefault( Invoke(
               [this]( QString& error )
               {
                  sent << "ROLLBACK";
                  open = false;
                  if ( rollbackFails )
                  {
                     error = "rollback failed";
                     return false;
                  }
                  return true;
               } ) );
         ON_CALL( db, statusQuery( An<const QStringList&>() ) )
            .WillByDefault( Invoke(
               [this]( const QStringList& call )
               {
                  sent << "CALL " + call.value( 0 );
                  errno_ = failures.value( call.value( 0 ), 0 );
                  return errno_ == 0 ? IUS_DB2::OK : IUS_DB2::DBERROR;
               } ) );
         ON_CALL( db, writeBlobToDB( _, _, _ ) )
            .WillByDefault( Invoke(
               [this]( const QString&, const QString& procedure, int )
               {
                  sent << "BLOB " + procedure;
                  return IUS_DB2::OK;
               } ) );
         ON_CALL( db, mysqlEscapeString( _, _, _ ) )
            .WillByDefault( Invoke(
               []( QByteArray& to, QByteArray& from, unsigned long n )
               {
                  to = from;
                  return n;
               } ) );
      }

      NiceMock<US_DB2_Mock>             db;
      QStringList                       sent;
      QMap<QString, int>                failures; //!< text in a statement, or a procedure name -> server error
      QMap<QString, QList<QStringList>> rowsFor;
      int                               commitErrno   = 0;
      bool                              rollbackFails = false;

   private:
      QList<QStringList> pending;
      QStringList        current;
      int                errno_ = 0;
      bool               open   = false;
};

US_DbUnitOfWork::Operation operation()
{
   US_DbUnitOfWork::Operation op;
   op.id              = QUuid( "{11111111-2222-4333-8444-555555555555}" );
   op.kind            = "test.write";
   op.roots           = "[{\"aggregate\":\"gmpReport\",\"id\":5}]";
   op.actingPersonID  = 12;
   op.requestSha256   = QByteArray( 64, 'a' );
   op.client          = "test 1";
   op.lockWaitSeconds = 7;
   op.procedures      = { "allowed_proc", "upload_x" };
   return op;
}

//! The warnings \a body logs.
template <typename F> QStringList warningsOf( F body )
{
   static QStringList seen;
   seen.clear();
   const auto earlier = qInstallMessageHandler( []( QtMsgType, const QMessageLogContext&, const QString& text ) { seen << text; } );
   body();
   qInstallMessageHandler( earlier );
   return seen;
}

int indexOf( const QStringList& sent, const QString& text )
{
   for ( int i = 0; i < sent.size(); ++i )
   {
      if ( sent[i].contains( text ) )
      {
         return i;
      }
   }
   return -1;
}
} // namespace

TEST( US_DbUnitOfWork, BeginAttributesThenOpensAndEndingClearsAfterRollingBack )
{
   ScriptedConnection c;
   {
      US_DbUnitOfWork w( c.db, operation() );
      ASSERT_TRUE( w.begin() );
   }
   ASSERT_EQ( c.sent.size(), 4 ) << c.sent.join( " | " ).toStdString();
   EXPECT_TRUE( c.sent[0].contains( "@US3_ACTING_ID = 12" ) ) << c.sent[0].toStdString();
   EXPECT_TRUE( c.sent[0].contains( "@US3_CLIENT = 'test 1'" ) );
   EXPECT_TRUE( c.sent[0].contains( "@US3_COORDINATED = 1" ) );
   EXPECT_TRUE( c.sent[0].contains( "innodb_lock_wait_timeout = 7" ) );
   EXPECT_EQ( c.sent[1], "BEGIN" );
   EXPECT_EQ( c.sent[2], "ROLLBACK" );
   EXPECT_TRUE( c.sent[3].contains( "@US3_ACTING_ID = NULL" ) && c.sent[3].contains( "@US3_COORDINATED = NULL" ) );
}

TEST( US_DbUnitOfWork, ACommittedUnitIsNotRolledBackButIsStillCleared )
{
   ScriptedConnection c;
   {
      US_DbUnitOfWork w( c.db, operation() );
      ASSERT_TRUE( w.begin() );
      ASSERT_TRUE( w.commit() );
   }
   EXPECT_EQ( indexOf( c.sent, "ROLLBACK" ), -1 ) << c.sent.join( " | " ).toStdString();
   EXPECT_EQ( c.sent.last().left( 23 ), QString( "SET @US3_ACTING_ID = NU" ) );
}

TEST( US_DbUnitOfWork, NoPersonIsRecordedAsNoneNotZero )
{
   ScriptedConnection         c;
   US_DbUnitOfWork::Operation op = operation();
   op.actingPersonID             = 0;
   US_DbUnitOfWork w( c.db, op );
   ASSERT_TRUE( w.begin() );
   ASSERT_TRUE( w.record() );
   EXPECT_TRUE( c.sent[0].contains( "@US3_ACTING_ID = 0" ) );
   const int insert = indexOf( c.sent, "INSERT INTO operationRecord" );
   ASSERT_GE( insert, 0 );
   EXPECT_TRUE( c.sent[insert].contains( "'test.write', '[{\"aggregate\":\"gmpReport\",\"id\":5}]', NULL," ) )
      << c.sent[insert].toStdString();
}

TEST( US_DbUnitOfWork, ClientAttributionKeepsExactlyTheFirst64Characters )
{
   ScriptedConnection c;
   auto               op = operation();
   const QString      name( 64, 'X' );
   op.client = name + "suffix";
   US_DbUnitOfWork w( c.db, op );
   ASSERT_TRUE( w.begin() );
   ASSERT_FALSE( c.sent.isEmpty() );
   EXPECT_TRUE( c.sent.first().contains( "@US3_CLIENT = '" + name + "'" ) );
}

TEST( US_DbUnitOfWork, ARefusedLockClearsThePreviousReportRows )
{
   ScriptedConnection c;
   US_DbUnitOfWork    w( c.db, operation() );
   ASSERT_TRUE( w.begin() );
   const QString            query = "SELECT ID, status FROM report_a FOR UPDATE";
   const QList<QStringList> expected{ { "7", "signed" }, { "8", "pending" } };
   c.rowsFor[query] = expected;
   QList<QStringList> rows;
   ASSERT_TRUE( w.lock( US_DbUnitOfWork::Lock::Report, query, 2, rows ) );
   ASSERT_EQ( rows, expected );
   ASSERT_FALSE( w.lock( US_DbUnitOfWork::Lock::Run, "SELECT ID FROM autoflow FOR UPDATE", 1, rows ) );
   EXPECT_TRUE( rows.isEmpty() );
}

TEST( US_DbUnitOfWork, LocksAreTakenInTheGlobalOrderOnly )
{
   ScriptedConnection c;
   US_DbUnitOfWork    w( c.db, operation() );
   ASSERT_TRUE( w.begin() );
   QList<QStringList> rows;
   EXPECT_TRUE( w.lock( US_DbUnitOfWork::Lock::RunLock, "SELECT 1 FROM autoflowStages FOR UPDATE", 1, rows ) );
   EXPECT_TRUE( w.lock( US_DbUnitOfWork::Lock::Report, "SELECT 2 FROM report_a FOR UPDATE", 1, rows ) );
   EXPECT_TRUE( w.lock( US_DbUnitOfWork::Lock::Report, "SELECT 3 FROM report_b FOR UPDATE", 1, rows ) );
   const int before = c.sent.size();
   EXPECT_FALSE( w.lock( US_DbUnitOfWork::Lock::Run, "SELECT 4 FROM autoflow FOR UPDATE", 1, rows ) );
   EXPECT_EQ( w.failure(), US_DbUnitOfWork::Failure::Refused );
   EXPECT_EQ( c.sent.size(), before ) << "an out-of-order lock must not be sent";
   EXPECT_TRUE( w.lock( US_DbUnitOfWork::Lock::Person, "SELECT 5 FROM people LOCK IN SHARE MODE", 1, rows ) );
}

TEST( US_DbUnitOfWork, OnlyDeclaredProceduresRun )
{
   ScriptedConnection c;
   US_DbUnitOfWork    w( c.db, operation() );
   ASSERT_TRUE( w.begin() );
   EXPECT_TRUE( w.call( { "allowed_proc", "1" } ) );
   EXPECT_FALSE( w.call( { "other_proc", "1" } ) );
   EXPECT_EQ( w.failure(), US_DbUnitOfWork::Failure::Refused );
   EXPECT_FALSE( w.upload( "/f", "upload_other", 3 ) );
   EXPECT_TRUE( w.upload( "/f", "upload_x", 3 ) );
   EXPECT_EQ( indexOf( c.sent, "other_proc" ), -1 );
   EXPECT_EQ( indexOf( c.sent, "upload_other" ), -1 );
   EXPECT_GE( indexOf( c.sent, "CALL allowed_proc" ), 0 );
   EXPECT_GE( indexOf( c.sent, "BLOB upload_x" ), 0 );
}

TEST( US_DbUnitOfWork, FailuresAreClassified )
{
   {
      ScriptedConnection c;
      c.failures["allowed_proc"] = 1213; // deadlock
      US_DbUnitOfWork w( c.db, operation() );
      ASSERT_TRUE( w.begin() );
      EXPECT_FALSE( w.call( { "allowed_proc" } ) );
      EXPECT_EQ( w.failure(), US_DbUnitOfWork::Failure::Busy );
   }
   {
      ScriptedConnection c;
      c.failures["FOR UPDATE"] = 1205; // lock wait timeout
      US_DbUnitOfWork    w( c.db, operation() );
      QList<QStringList> rows;
      ASSERT_TRUE( w.begin() );
      EXPECT_FALSE( w.lock( US_DbUnitOfWork::Lock::RunLock, "SELECT 1 FOR UPDATE", 1, rows ) );
      EXPECT_EQ( w.failure(), US_DbUnitOfWork::Failure::Busy );
   }
   {
      ScriptedConnection c;
      c.failures["INSERT INTO operationRecord"] = 1062;
      US_DbUnitOfWork w( c.db, operation() );
      ASSERT_TRUE( w.begin() );
      EXPECT_FALSE( w.record() );
      EXPECT_EQ( w.failure(), US_DbUnitOfWork::Failure::Duplicate );
   }
   {
      ScriptedConnection c;
      c.failures["UPDATE operationRecord"] = 1146;
      US_DbUnitOfWork w( c.db, operation() );
      ASSERT_TRUE( w.begin() );
      EXPECT_FALSE( w.setReceipt( "{}" ) );
      EXPECT_EQ( w.failure(), US_DbUnitOfWork::Failure::Failed );
   }
   {
      ScriptedConnection c;
      c.commitErrno = 2013; // the reply to COMMIT was lost
      US_DbUnitOfWork w( c.db, operation() );
      ASSERT_TRUE( w.begin() );
      EXPECT_FALSE( w.commit() );
      EXPECT_EQ( w.failure(), US_DbUnitOfWork::Failure::Unknown );
   }
}

TEST( US_DbUnitOfWork, ItDoesNotJoinAnOpenTransaction )
{
   ScriptedConnection c;
   QString            error;
   c.db.beginTransaction( error );
   {
      US_DbUnitOfWork w( c.db, operation() );
      EXPECT_FALSE( w.begin() );
      EXPECT_EQ( w.failure(), US_DbUnitOfWork::Failure::Refused );
   }
   EXPECT_EQ( indexOf( c.sent, "ROLLBACK" ), -1 ) << "the caller's transaction is left to the caller";
}

TEST( US_DbUnitOfWork, RerunStopsAtTheFirstResultThatIsNotBusy )
{
   int  runs = 0;
   auto busy = []( int r ) { return r == 0; };
   EXPECT_EQ( US_DbUnitOfWork::rerun( [&] { return ++runs < 2 ? 0 : 7; }, busy ), 7 );
   EXPECT_EQ( runs, 2 );

   runs = 0;
   EXPECT_EQ( US_DbUnitOfWork::rerun( [&] { return ++runs * 0; }, busy ), 0 );
   EXPECT_EQ( runs, US_DbUnitOfWork::attempts );
}

TEST( US_DbUnitOfWork, OnlyLockWaitsAndDeadlocksAreBusy )
{
   for ( const int code : { 1146, 1204, 1205, 1206, 1212, 1213, 1214 } )
   {
      const auto expected = code == 1205 || code == 1213 ? US_DbUnitOfWork::Failure::Busy : US_DbUnitOfWork::Failure::Failed;
      ScriptedConnection c;
      c.failures["SELECT 1"] = code;
      US_DbUnitOfWork    w( c.db, operation() );
      QList<QStringList> rows;
      ASSERT_TRUE( w.begin() );
      EXPECT_FALSE( w.read( "SELECT 1", 1, rows ) );
      EXPECT_EQ( w.failure(), expected ) << code;
      EXPECT_EQ( w.error(), QString( "scripted error" ) );
   }
}

TEST( US_DbUnitOfWork, OnlyALostConnectionLeavesACommitUnknown )
{
   for ( const int code : { 1205, 1213, 1146, 2005, 2006, 2007, 2012, 2013, 2014 } )
   {
      ScriptedConnection c;
      c.commitErrno = code;
      US_DbUnitOfWork w( c.db, operation() );
      ASSERT_TRUE( w.begin() );
      EXPECT_FALSE( w.commit() );
      EXPECT_EQ( w.failure(),
                 code == 2006 || code == 2013   ? US_DbUnitOfWork::Failure::Unknown
                 : code == 1205 || code == 1213 ? US_DbUnitOfWork::Failure::Busy
                                                : US_DbUnitOfWork::Failure::Failed )
         << code;
      EXPECT_EQ( w.error(), QString( "commit failed" ) );
   }
}

TEST( US_DbUnitOfWork, TheFirstPersonIsRecorded )
{
   ScriptedConnection         c;
   US_DbUnitOfWork::Operation op = operation();
   op.actingPersonID             = 1;
   US_DbUnitOfWork w( c.db, op );
   ASSERT_TRUE( w.begin() );
   ASSERT_TRUE( w.record() );
   EXPECT_TRUE( c.sent[0].contains( "@US3_ACTING_ID = 1," ) ) << c.sent[0].toStdString();
   EXPECT_TRUE( c.sent.last().contains( "]', 1, NULLIF( @US3_ID, 0 )" ) ) << c.sent.last().toStdString();
}

TEST( US_DbUnitOfWork, RollingBackHappensOnceAndBeforeClearing )
{
   ScriptedConnection c;
   {
      US_DbUnitOfWork w( c.db, operation() );
      ASSERT_TRUE( w.begin() );
      w.rollback();
      EXPECT_EQ( c.sent.last(), QString( "ROLLBACK" ) );
      w.rollback();
   }
   EXPECT_EQ( c.sent.count( "ROLLBACK" ), 1 );
   EXPECT_TRUE( c.sent.last().contains( "@US3_ACTING_ID = NULL" ) );

   ScriptedConnection unused;
   {
      US_DbUnitOfWork w( unused.db, operation() );
   }
   EXPECT_EQ( indexOf( unused.sent, "@US3_ACTING_ID" ), -1 ) << "nothing was set, so nothing is cleared";
}

TEST( US_DbUnitOfWork, CleanupThatFailsIsLogged )
{
   const auto end = []( int clearing, bool rollbackFails )
   {
      return warningsOf(
         [=]
         {
            ScriptedConnection c;
            c.failures["@US3_ACTING_ID = NULL"] = clearing;
            c.rollbackFails                     = rollbackFails;
            US_DbUnitOfWork w( c.db, operation() );
            EXPECT_TRUE( w.begin() );
         } );
   };
   // A connection that is gone keeps no variables.
   for ( const int code : { 0, 2006, 2013 } )
   {
      EXPECT_EQ( end( code, false ), QStringList() ) << code;
   }
   const QStringList cleared = end( 1146, false );
   ASSERT_EQ( cleared.size(), 1 );
   EXPECT_TRUE( cleared[0].contains( "attribution not cleared" ) ) << cleared[0].toStdString();
   const QStringList rolledBack = end( 0, true );
   ASSERT_EQ( rolledBack.size(), 1 ) << rolledBack.join( " | " ).toStdString();
   EXPECT_TRUE( rolledBack[0].contains( "rollback not confirmed" ) ) << rolledBack[0].toStdString();
}
