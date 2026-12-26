//! \file test_us_shared_segment_contract.cpp
//! What IUS_SharedSegment promises, checked against the operating system's
//! shared memory through US_SharedSegment on each platform (Linux System V,
//! macOS through Qt's System V backend, Windows named file mappings). Every
//! case uses a private segment name.
#include <gtest/gtest.h>

#include <QAtomicInt>
#include <QByteArray>
#include <QThread>
#include <cstring>
#include <memory>

#include "us3_shared_memory_test.h"
#include "us_shared_segment.h"

using Attach = IUS_SharedSegment::Attach;
using namespace US3SharedMemoryTest;

namespace
{
const qsizetype RecordSize = 72;

bool            attached( Attach outcome )
{
   return outcome == Attach::Joined || outcome == Attach::StartedSession;
}

bool allZero( const char* bytes, qsizetype size )
{
   for ( qsizetype index = 0; index < size; index++ )
   {
      if ( bytes[index] != 0 )
      {
         return false;
      }
   }
   return true;
}
} // namespace

class US_SharedSegmentContract : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         name = privateName( "contract" );
      }

      void TearDown() override
      {
         removeSegment( name );
      }

      QString name;
      QString error;
};

TEST_F( US_SharedSegmentContract, TheFirstAttachGivesAZeroSegmentOfTheRequestedSize )
{
   US_SharedSegment segment( name, RecordSize );
   ASSERT_TRUE( attached( segment.attach( error ) ) ) << error.toStdString();
   ASSERT_NE( segment.data(), nullptr );
   EXPECT_GE( segment.size(), RecordSize );
   EXPECT_TRUE( allZero( segment.data(), RecordSize ) );
}

TEST_F( US_SharedSegmentContract, ASecondObjectJoinsAndSeesTheFirstOnesWrites )
{
   US_SharedSegment first( name, RecordSize );
   ASSERT_TRUE( attached( first.attach( error ) ) ) << error.toStdString();
   memset( first.data(), 0x5a, RecordSize );

   US_SharedSegment second( name, RecordSize );
   ASSERT_EQ( second.attach( error ), Attach::Joined ) << error.toStdString();
   EXPECT_EQ( QByteArray( second.data(), RecordSize ), QByteArray( RecordSize, 0x5a ) );
   second.data()[0] = 0x11;
   EXPECT_EQ( first.data()[0], 0x11 );
}

TEST_F( US_SharedSegmentContract, AttachingAgainAddsNoAttachment )
{
   US_SharedSegment segment( name, RecordSize );
   ASSERT_TRUE( attached( segment.attach( error ) ) ) << error.toStdString();
   EXPECT_EQ( segment.attach( error ), Attach::Joined );
   EXPECT_EQ( segment.attach( error ), Attach::Joined );
#ifndef Q_OS_WIN
   EXPECT_EQ( kernelAttachments( name ), 1 );
#endif
}

TEST_F( US_SharedSegmentContract, TheLockExcludesAnotherObjectUntilUnlocked )
{
   US_SharedSegment holder( name, RecordSize );
   US_SharedSegment waiter( name, RecordSize );
   ASSERT_TRUE( attached( holder.attach( error ) ) ) << error.toStdString();
   ASSERT_TRUE( attached( waiter.attach( error ) ) ) << error.toStdString();
   ASSERT_TRUE( holder.lock( error ) ) << error.toStdString();

   QAtomicInt got_lock;
   QThread*   thread = QThread::create(
      [&waiter, &got_lock]
      {
         QString thread_error;
         if ( waiter.lock( thread_error ) )
         {
            got_lock.storeRelease( 1 );
            waiter.unlock();
         }
      } );
   thread->start();
   QThread::msleep( 200 );
   EXPECT_EQ( got_lock.loadAcquire(), 0 ) << "the lock was taken while another object held it";

   holder.unlock();
   ASSERT_TRUE( thread->wait( 10000 ) );
   delete thread;
   EXPECT_EQ( got_lock.loadAcquire(), 1 );
}

// The program that created the segment detaches and exits while another
// holds the lock; the lock must keep excluding the rest.
TEST_F( US_SharedSegmentContract, TheLockStillExcludesAfterTheCreatorIsGone )
{
   auto             creator = std::make_unique<US_SharedSegment>( name, RecordSize );
   US_SharedSegment holder( name, RecordSize );
   US_SharedSegment waiter( name, RecordSize );
   ASSERT_TRUE( attached( creator->attach( error ) ) ) << error.toStdString();
   ASSERT_TRUE( attached( holder.attach( error ) ) ) << error.toStdString();
   ASSERT_TRUE( attached( waiter.attach( error ) ) ) << error.toStdString();
   creator->detach();
   ASSERT_TRUE( holder.lock( error ) ) << error.toStdString();
   // Waiting for the holder is as good as leaving the lock working.
   QThread* exiting = QThread::create( [&creator] { creator.reset(); } );
   exiting->start();
   QThread::msleep( 100 );

   QAtomicInt got_lock;
   QThread*   thread = QThread::create(
      [&waiter, &got_lock]
      {
         QString thread_error;
         if ( waiter.lock( thread_error ) )
         {
            got_lock.storeRelease( 1 );
            waiter.unlock();
         }
      } );
   thread->start();
   QThread::msleep( 200 );
   EXPECT_EQ( got_lock.loadAcquire(), 0 ) << "the lock was taken while another object held it";

   holder.unlock();
   ASSERT_TRUE( thread->wait( 10000 ) );
   ASSERT_TRUE( exiting->wait( 10000 ) );
   delete thread;
   delete exiting;
   EXPECT_EQ( got_lock.loadAcquire(), 1 );
}

TEST_F( US_SharedSegmentContract, ASmallerExistingSegmentIsTooSmallAndLeftAlone )
{
#ifdef Q_OS_WIN
   GTEST_SKIP() << "Windows maps whole pages, so a mapping is never smaller than the record";
#endif
   US_SharedSegment small( name, 16 );
   ASSERT_TRUE( attached( small.attach( error ) ) ) << error.toStdString();
   memset( small.data(), 0x3c, 16 );

   US_SharedSegment record( name, RecordSize );
   EXPECT_EQ( record.attach( error ), Attach::TooSmall );
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_EQ( record.data(), nullptr );
   EXPECT_EQ( record.attach( error ), Attach::TooSmall );
   EXPECT_EQ( QByteArray( small.data(), 16 ), QByteArray( 16, 0x3c ) );

   // Once its owner is gone, the same object attaches.
   small.detach();
#if !defined( Q_OS_WIN ) && !defined( Q_OS_MACOS )
   // Linux keeps a segment until it is removed.
   shmctl( shmget( systemKey( name ), 0, 0 ), IPC_RMID, nullptr );
#endif
   EXPECT_TRUE( attached( record.attach( error ) ) ) << error.toStdString();
   EXPECT_GE( record.size(), RecordSize );
}

TEST_F( US_SharedSegmentContract, OneObjectDetachingLeavesTheDataForTheOther )
{
   US_SharedSegment staying( name, RecordSize );
   ASSERT_TRUE( attached( staying.attach( error ) ) ) << error.toStdString();
   {
      US_SharedSegment leaving( name, RecordSize );
      ASSERT_EQ( leaving.attach( error ), Attach::Joined );
      memset( leaving.data(), 0x2d, RecordSize );
      leaving.detach();
      EXPECT_EQ( leaving.data(), nullptr );
      EXPECT_EQ( leaving.size(), 0 );
   }
   EXPECT_EQ( QByteArray( staying.data(), RecordSize ), QByteArray( RecordSize, 0x2d ) );

   US_SharedSegment later( name, RecordSize );
   ASSERT_EQ( later.attach( error ), Attach::Joined );
   EXPECT_EQ( QByteArray( later.data(), RecordSize ), QByteArray( RecordSize, 0x2d ) );
}

TEST_F( US_SharedSegmentContract, AfterTheLastDetachTheNextAttacherStartsANewSession )
{
   {
      US_SharedSegment ended( name, RecordSize );
      ASSERT_TRUE( attached( ended.attach( error ) ) ) << error.toStdString();
      memset( ended.data(), 0x77, RecordSize );
   }
   US_SharedSegment next( name, RecordSize );
   const Attach     outcome = next.attach( error );
   ASSERT_TRUE( attached( outcome ) ) << error.toStdString();
   // Linux keeps the segment and clears it for the new session; Qt's backends
   // removed it, so it is new. Either way nothing of the ended session is left.
   EXPECT_TRUE( allZero( next.data(), RecordSize ) );
#if !defined( Q_OS_WIN ) && !defined( Q_OS_MACOS )
   EXPECT_EQ( outcome, Attach::StartedSession );
#endif
}

#if !defined( Q_OS_WIN ) && !defined( Q_OS_MACOS )
// A process that died between creating the lock and making it ready.
TEST_F( US_SharedSegmentContract, AnAbandonedLockSetupDoesNotStopTheNextProcess )
{
   ASSERT_NE( semget( systemKey( name ), 1, IPC_CREAT | IPC_EXCL | 0600 ), -1 );

   US_SharedSegment next( name, RecordSize );
   ASSERT_TRUE( attached( next.attach( error ) ) ) << error.toStdString();
   ASSERT_TRUE( next.lock( error ) ) << error.toStdString();
   next.unlock();
   US_SharedSegment another( name, RecordSize );
   EXPECT_TRUE( attached( another.attach( error ) ) ) << error.toStdString();
}
#endif

TEST_F( US_SharedSegmentContract, DetachIsSafeInEveryState )
{
   US_SharedSegment never( name, RecordSize );
   never.detach();
   never.detach();
   EXPECT_EQ( never.data(), nullptr );

   US_SharedSegment twice( name, RecordSize );
   ASSERT_TRUE( attached( twice.attach( error ) ) ) << error.toStdString();
   twice.detach();
   twice.detach();
   EXPECT_EQ( twice.data(), nullptr );
   EXPECT_TRUE( attached( twice.attach( error ) ) ) << error.toStdString();
}
