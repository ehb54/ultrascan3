//! \file test_us_global.cpp
//! US_Global's handling of its segment: when it attaches, locks and checks,
//! how failures are reported, and what it does to the record. The native
//! segment itself is tested in test_us_shared_segment_contract.cpp.
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <QAtomicInt>
#include <QByteArray>
#include <QMutex>
#include <QSharedPointer>
#include <QThread>
#include <cstring>
#include <functional>
#include <vector>

#include "mock_us_shared_segment.h"
#include "us_global.h"
#include "us_session.h"

using ::testing::_;
using ::testing::DoAll;
using ::testing::InSequence;
using ::testing::Invoke;
using ::testing::NiceMock;
using ::testing::Return;
using ::testing::SetArgReferee;
using ::testing::StrictMock;
using Attach = IUS_SharedSegment::Attach;

namespace
{
// The record's fields, read as other programs read them.
QPoint positionIn( const QByteArray& bytes )
{
   qint32 xy[2];
   memcpy( xy, bytes.constData(), sizeof( xy ) );
   return QPoint( xy[0], xy[1] );
}

QString passwordIn( const QByteArray& bytes )
{
   char field[US_Global::PasswdBytes];
   memcpy( field, bytes.constData() + 8, sizeof( field ) );
   return US_Global::decodePasswd( field );
}

void putRecord( QByteArray& bytes, const QPoint& position, const QString& password )
{
   const qint32 xy[2] = { position.x(), position.y() };
   memcpy( bytes.data(), xy, sizeof( xy ) );
   char field[US_Global::PasswdBytes];
   US_Global::encodePasswd( password, field );
   memcpy( bytes.data() + 8, field, sizeof( field ) );
}

// What the system keeps for one segment: its bytes, its lock, who is attached.
struct MemorySystem
{
      QByteArray bytes = QByteArray( US_Global::RecordBytes, '\0' );
      QMutex     lock;
      QAtomicInt attached;
      QAtomicInt attach_calls;
      bool       reports_sessions = false; // as Linux does: the only attacher starts a session
};

// A segment in memory: US_Global objects over one MemorySystem behave as
// processes sharing a segment.
class MemorySegment : public IUS_SharedSegment
{
   public:
      explicit MemorySegment( QSharedPointer<MemorySystem> system ) : system( system )
      {
      }

      Attach attach( QString& ) override
      {
         if ( mapped )
         {
            return Attach::Joined;
         }
         QMutexLocker locked( &system->lock );
         mapped = true;
         system->attach_calls.ref();
         const bool alone = system->attached.fetchAndAddOrdered( 1 ) == 0;
         if ( system->reports_sessions && alone )
         {
            // As the contract says: a new session's bytes are zero before anyone else can use them.
            system->bytes.fill( '\0' );
            return Attach::StartedSession;
         }
         return Attach::Joined;
      }
      bool lock( QString& ) override
      {
         system->lock.lock();
         return true;
      }
      void unlock() override
      {
         system->lock.unlock();
      }
      char* data() override
      {
         return mapped ? system->bytes.data() : nullptr;
      }
      qsizetype size() const override
      {
         return mapped ? system->bytes.size() : 0;
      }
      void detach() override
      {
         if ( mapped )
         {
            mapped = false;
            system->attached.deref();
         }
      }

   private:
      QSharedPointer<MemorySystem> system;
      bool                         mapped = false;
};

QSharedPointer<IUS_SharedSegment> segmentOf( const QSharedPointer<MemorySystem>& system )
{
   return QSharedPointer<IUS_SharedSegment>( new MemorySegment( system ) );
}

// Runs each function on its own thread and waits for all of them.
void together( const std::vector<std::function<void()>>& work )
{
   std::vector<QThread*> threads;
   for ( const auto& function : work )
   {
      threads.push_back( QThread::create( function ) );
   }
   for ( QThread* thread : threads )
   {
      thread->start();
   }
   for ( QThread* thread : threads )
   {
      thread->wait();
      delete thread;
   }
}
} // namespace

// --- The protocol, through a mock segment -------------------------------------

TEST( US_GlobalProtocol, NothingIsAttachedUntilAnOperationNeedsIt )
{
   auto segment = QSharedPointer<StrictMock<MockSharedSegment>>( new StrictMock<MockSharedSegment> );
   EXPECT_CALL( *segment, detach() ).Times( 1 );
   US_Global global( segment );
}

TEST( US_GlobalProtocol, OneAttachmentServesEveryOperation )
{
   QByteArray record( US_Global::RecordBytes, '\0' );
   auto       segment = QSharedPointer<NiceMock<MockSharedSegment>>( new NiceMock<MockSharedSegment> );
   EXPECT_CALL( *segment, attach( _ ) ).WillOnce( Return( Attach::Joined ) );
   EXPECT_CALL( *segment, lock( _ ) ).Times( 5 ).WillRepeatedly( Return( true ) );
   EXPECT_CALL( *segment, unlock() ).Times( 5 );
   ON_CALL( *segment, data() ).WillByDefault( Return( record.data() ) );
   ON_CALL( *segment, size() ).WillByDefault( Return( record.size() ) );

   US_Global global( segment );
   QPoint    point;
   QString   password;
   EXPECT_TRUE( global.acquire().ok() );
   EXPECT_TRUE( global.setPosition( QPoint( 7, 9 ) ).ok() );
   EXPECT_TRUE( global.position( point ).ok() );
   EXPECT_TRUE( global.writePasswd( "synthetic" ).ok() );
   EXPECT_TRUE( global.readPasswd( password ).ok() );
   EXPECT_EQ( point, QPoint( 7, 9 ) );
   EXPECT_EQ( password, QString( "synthetic" ) );
}

TEST( US_GlobalProtocol, AFailedAttachIsReportedAndTriedAgain )
{
   QByteArray record( US_Global::RecordBytes, '\0' );
   auto       segment = QSharedPointer<NiceMock<MockSharedSegment>>( new NiceMock<MockSharedSegment> );
   {
      InSequence order;
      EXPECT_CALL( *segment, attach( _ ) )
         .WillOnce( DoAll( SetArgReferee<0>( QString( "shmat: Too many open files" ) ), Return( Attach::AttachFailed ) ) );
      EXPECT_CALL( *segment, attach( _ ) ).WillOnce( Return( Attach::Joined ) );
      EXPECT_CALL( *segment, lock( _ ) ).WillOnce( Return( true ) );
      EXPECT_CALL( *segment, unlock() );
   }
   ON_CALL( *segment, data() ).WillByDefault( Return( record.data() ) );
   ON_CALL( *segment, size() ).WillByDefault( Return( record.size() ) );

   US_Global             global( segment );
   QPoint                point;
   const US_GlobalStatus failed = global.position( point );
   EXPECT_EQ( failed.operation(), US_GlobalStatus::Operation::Attach );
   EXPECT_EQ( failed.detail(), QString( "shmat: Too many open files" ) );
   EXPECT_TRUE( failed.message().contains( "shmat: Too many open files" ) );

   EXPECT_TRUE( global.position( point ).ok() );
   EXPECT_EQ( point, QPoint( 50, 50 ) );
}

TEST( US_GlobalProtocol, EachAttachOutcomeNamesItsStep )
{
   auto segment = QSharedPointer<NiceMock<MockSharedSegment>>( new NiceMock<MockSharedSegment> );
   EXPECT_CALL( *segment, attach( _ ) )
      .WillOnce( Return( Attach::CreateFailed ) )
      .WillOnce( Return( Attach::TooSmall ) )
      .WillOnce( Return( Attach::TooSmall ) );
   EXPECT_CALL( *segment, lock( _ ) ).Times( 0 );

   US_Global global( segment );
   QString   password;
   EXPECT_EQ( global.readPasswd( password ).operation(), US_GlobalStatus::Operation::Create );
   EXPECT_EQ( global.readPasswd( password ).operation(), US_GlobalStatus::Operation::Validate );
   EXPECT_EQ( global.writePasswd( "synthetic" ).operation(), US_GlobalStatus::Operation::Validate );
}

TEST( US_GlobalProtocol, AFailedLockTouchesNothing )
{
   auto segment = QSharedPointer<StrictMock<MockSharedSegment>>( new StrictMock<MockSharedSegment> );
   EXPECT_CALL( *segment, attach( _ ) ).WillOnce( Return( Attach::Joined ) );
   EXPECT_CALL( *segment, lock( _ ) )
      .WillOnce( DoAll( SetArgReferee<0>( QString( "semop: Invalid argument" ) ), Return( false ) ) );
   EXPECT_CALL( *segment, detach() );

   US_Global             global( segment );
   const US_GlobalStatus status = global.writePasswd( "synthetic-secret" );
   EXPECT_EQ( status.operation(), US_GlobalStatus::Operation::Lock );
   EXPECT_FALSE( status.message().contains( "synthetic-secret" ) );
}

TEST( US_GlobalProtocol, TheLockIsReleasedWhenTheSegmentIsTooSmall )
{
   QByteArray small( 16, '\0' );
   auto       segment = QSharedPointer<NiceMock<MockSharedSegment>>( new NiceMock<MockSharedSegment> );
   EXPECT_CALL( *segment, attach( _ ) ).WillOnce( Return( Attach::Joined ) );
   EXPECT_CALL( *segment, lock( _ ) ).WillOnce( Return( true ) );
   EXPECT_CALL( *segment, unlock() ).Times( 1 );
   ON_CALL( *segment, data() ).WillByDefault( Return( small.data() ) );
   ON_CALL( *segment, size() ).WillByDefault( Return( small.size() ) );

   US_Global global( segment );
   QPoint    point;
   EXPECT_EQ( global.position( point ).operation(), US_GlobalStatus::Operation::Validate );
   EXPECT_EQ( small, QByteArray( 16, '\0' ) );
}

// --- What happens to the record, through segments in memory -------------------

TEST( US_GlobalRecord, StartingASessionClearsAPasswordLeftByAnEndedOne )
{
   auto system              = QSharedPointer<MemorySystem>( new MemorySystem );
   system->reports_sessions = true;
   putRecord( system->bytes, QPoint( 300, 300 ), "left-over" );

   US_Global global( segmentOf( system ) );
   QString   password;
   ASSERT_TRUE( global.readPasswd( password ).ok() );
   EXPECT_TRUE( password.isEmpty() );
   EXPECT_EQ( positionIn( system->bytes ), QPoint( 50, 50 ) );
}

TEST( US_GlobalRecord, AZeroRecordGetsTheFirstPositionWhoeverFindsIt )
{
   // A create whose attach failed leaves a zero segment for the next process.
   auto      system = QSharedPointer<MemorySystem>( new MemorySystem );
   US_Global global( segmentOf( system ) );
   QPoint    point;
   ASSERT_TRUE( global.position( point ).ok() );
   EXPECT_EQ( point, QPoint( 50, 50 ) );
}

TEST( US_GlobalRecord, JoiningKeepsWhatAnotherProcessPublished )
{
   auto      system = QSharedPointer<MemorySystem>( new MemorySystem );
   US_Global first( segmentOf( system ) );
   ASSERT_TRUE( first.writePasswd( "synthetic" ).ok() );
   ASSERT_TRUE( first.setPosition( QPoint( 140, 170 ) ).ok() );

   US_Global later( segmentOf( system ) );
   QString   password;
   QPoint    point;
   ASSERT_TRUE( later.readPasswd( password ).ok() );
   ASSERT_TRUE( later.position( point ).ok() );
   EXPECT_EQ( password, QString( "synthetic" ) );
   EXPECT_EQ( point, QPoint( 140, 170 ) );
}

TEST( US_GlobalRecord, ThreadsShareOneAttachment )
{
   auto                               system = QSharedPointer<MemorySystem>( new MemorySystem );
   US_Global                          global( segmentOf( system ) );
   QAtomicInt                         failures;
   std::vector<std::function<void()>> work;
   for ( int thread = 0; thread < 16; thread++ )
   {
      work.push_back(
         [&global, &failures]
         {
            for ( int step = 0; step < 100; step++ )
            {
               QPoint point;
               if ( !global.position( point ).ok() )
               {
                  failures.ref();
               }
            }
         } );
   }
   together( work );
   EXPECT_EQ( failures.loadRelaxed(), 0 );
   EXPECT_EQ( system->attach_calls.loadRelaxed(), 1 );
   EXPECT_EQ( system->attached.loadRelaxed(), 1 );
}

TEST( US_GlobalRecord, PositionMovesAreNeverLostAndNeverDisturbThePassword )
{
   // Two records on one segment stand for two processes.
   auto      system = QSharedPointer<MemorySystem>( new MemorySystem );
   US_Global one( segmentOf( system ) );
   US_Global two( segmentOf( system ) );
   ASSERT_TRUE( one.setPosition( QPoint( 10, 10 ) ).ok() );

   const int                          moves = 500;
   QAtomicInt                         wrong;
   std::vector<std::function<void()>> work;
   for ( US_Global* global : { &one, &two, &one, &two } )
   {
      work.push_back(
         [global, &wrong]
         {
            for ( int step = 0; step < moves; step++ )
            {
               if ( !global->movePosition( QPoint( 1, 2 ) ).ok() )
               {
                  wrong.ref();
               }
            }
         } );
   }
   // The only writer of the password reads back what it wrote, or a lock.
   work.push_back(
      [&two, &wrong]
      {
         for ( int step = 0; step < moves; step++ )
         {
            const QString written = step % 2 == 0 ? QString( "synthetic-%1" ).arg( step ) : QString();
            QString       read;
            if ( !two.writePasswd( written ).ok() || !two.readPasswd( read ).ok() || read != written )
            {
               wrong.ref();
            }
         }
      } );
   together( work );

   EXPECT_EQ( wrong.loadRelaxed(), 0 );
   EXPECT_EQ( positionIn( system->bytes ), QPoint( 10 + 4 * moves, 10 + 8 * moves ) );
   EXPECT_TRUE( passwordIn( system->bytes ).isEmpty() );
}

TEST( US_GlobalRecord, MovePositionReportsWhereItWas )
{
   auto      system = QSharedPointer<MemorySystem>( new MemorySystem );
   US_Global global( segmentOf( system ) );
   QPoint    before;
   ASSERT_TRUE( global.movePosition( QPoint( 30, 30 ), &before ).ok() );
   EXPECT_EQ( before, QPoint( 50, 50 ) );
   EXPECT_EQ( positionIn( system->bytes ), QPoint( 80, 80 ) );
}

TEST( US_GlobalRecord, DestroyingTheRecordDetaches )
{
   auto system = QSharedPointer<MemorySystem>( new MemorySystem );
   {
      US_Global global( segmentOf( system ) );
      ASSERT_TRUE( global.acquire().ok() );
      EXPECT_EQ( system->attached.loadRelaxed(), 1 );
   }
   EXPECT_EQ( system->attached.loadRelaxed(), 0 );
}

// --- The process's record --------------------------------------------------------

TEST( US_GlobalOverride, ReplacesTheProcessRecordForItsLifetime )
{
   auto system = QSharedPointer<MemorySystem>( new MemorySystem );
   {
      US_GlobalOverride replaced( segmentOf( system ) );
      EXPECT_EQ( &US_Global::instance(), &replaced.global() );
      ASSERT_TRUE( US_Global::instance().writePasswd( "synthetic" ).ok() );
      EXPECT_EQ( passwordIn( system->bytes ), QString( "synthetic" ) );
   }
   EXPECT_EQ( system->attached.loadRelaxed(), 0 );
}

TEST( US_GlobalOverride, TheSessionCacheUsesTheOverride )
{
   auto              system = QSharedPointer<MemorySystem>( new MemorySystem );
   US_GlobalOverride replaced( segmentOf( system ) );
   putRecord( system->bytes, QPoint( 50, 50 ), "synthetic" );

   EXPECT_EQ( US_Session::instance().masterKey(), QString( "synthetic" ) );
   EXPECT_TRUE( US_Session::instance().lock() );
   EXPECT_TRUE( passwordIn( system->bytes ).isEmpty() );
}
