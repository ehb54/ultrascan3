//! \file test_us_global_ipc.cpp
//! The shared record between real processes on this system: concurrent
//! startup, racing writes, a module that outlives the launcher, earlier
//! releases' processes, and failures followed by recovery. The other
//! processes are us_global_peer; every case uses a private segment name
//! and synthetic passwords.
#include <gtest/gtest.h>

#include <QProcess>
#include <QSharedMemory>
#include <QSharedPointer>
#include <QStringList>
#include <cstring>
#include <functional>
#include <memory>
#include <vector>

#include "us3_shared_memory_test.h"
#include "us_global.h"
#include "us_shared_segment.h"

#ifndef Q_OS_WIN
#include <sys/ipc.h>
#include <sys/shm.h>
#endif

using namespace US3SharedMemoryTest;

namespace
{
const int Timeout = 60000;

// A us_global_peer process.
class Peer
{
   public:
      Peer( const QString& name, const QStringList& command )
      {
         process.setProgram( QStringLiteral( US3_GLOBAL_PEER ) );
         process.setArguments( QStringList( name ) + command );
         process.setProcessChannelMode( QProcess::ForwardedErrorChannel );
         process.start();
      }

      ~Peer()
      {
         if ( process.state() != QProcess::NotRunning )
         {
            process.kill();
            process.waitForFinished( Timeout );
         }
      }

      //! The next line the peer prints.
      QString line()
      {
         while ( !process.canReadLine() )
         {
            if ( !process.waitForReadyRead( Timeout ) )
            {
               return QString();
            }
         }
         return QString::fromUtf8( process.readLine() ).trimmed();
      }

      //! Send a command to a holding peer and collect its output up to "done".
      QStringList ask( const QString& command )
      {
         process.write( ( command + "\n" ).toUtf8() );
         QStringList lines;
         for ( QString next = line(); !next.isEmpty() && next != "done"; next = line() )
         {
            lines << next;
         }
         return lines;
      }

      //! Wait for the peer to end; its exit code, or -1 when it did not end normally.
      int finish()
      {
         if ( !process.waitForFinished( Timeout ) || process.exitStatus() != QProcess::NormalExit )
         {
            return -1;
         }
         return process.exitCode();
      }

      //! Ask the peer to quit once it has done what it is doing, without waiting.
      void askToQuit()
      {
         process.write( "quit\n" );
      }

      int quit()
      {
         askToQuit();
         return finish();
      }

      QStringList output()
      {
         finish();
         QStringList lines;
         for ( const QString& next : QString::fromUtf8( process.readAllStandardOutput() ).split( '\n', Qt::SkipEmptyParts ) )
         {
            lines << next.trimmed();
         }
         return lines;
      }

   private:
      QProcess process;
};

// The native segment, with another participant acting the moment attach()
// returns and before the record is first used: the window in which a process
// that has just started a session must not be overtaken.
class ActsAfterAttach : public IUS_SharedSegment
{
   public:
      ActsAfterAttach( const QString& name, std::function<void()> act ) :
          native( name, US_Global::RecordBytes ),
          act( std::move( act ) )
      {
      }

      Attach attach( QString& error ) override
      {
         const Attach outcome = native.attach( error );
         if ( act )
         {
            std::function<void()> once = std::move( act );
            act                        = nullptr;
            once();
         }
         return outcome;
      }
      bool lock( QString& error ) override
      {
         return native.lock( error );
      }
      void unlock() override
      {
         native.unlock();
      }
      char* data() override
      {
         return native.data();
      }
      qsizetype size() const override
      {
         return native.size();
      }
      void detach() override
      {
         native.detach();
      }

   private:
      US_SharedSegment      native;
      std::function<void()> act;
};

// What a read printed, trimmed as Peer reads every line: "position X Y" and "password PW".
QStringList record( const QPoint& position, const QString& password )
{
   return { QString( "position %1 %2" ).arg( position.x() ).arg( position.y() ),
            QString( "password %1" ).arg( password ).trimmed() };
}
} // namespace

class US_GlobalBetweenProcesses : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         name = privateName( "ipc" );
      }

      void TearDown() override
      {
         removeSegment( name );
      }

      QString name;
};

TEST_F( US_GlobalBetweenProcesses, ProcessesStartingTogetherEachAttachOnce )
{
   const int                          count = 8;
   std::vector<std::unique_ptr<Peer>> peers;
   for ( int index = 0; index < count; index++ )
   {
      peers.emplace_back( new Peer( name, { "hold" } ) );
   }
   for ( auto& peer : peers )
   {
      const QString ready = peer->line();
      ASSERT_EQ( ready, QString( "ready ok" ) ) << qPrintable( ready );
   }
#ifndef Q_OS_WIN
   EXPECT_EQ( kernelAttachments( name ), count );
#endif
   ASSERT_EQ( peers.front()->ask( "setpos 140 170" ), QStringList() );
   for ( auto& peer : peers )
   {
      EXPECT_EQ( peer->ask( "read" ), record( QPoint( 140, 170 ), QString() ) );
      EXPECT_EQ( peer->quit(), 0 );
   }
#ifndef Q_OS_WIN
   const int left = kernelAttachments( name );
   EXPECT_TRUE( left == -1 || left == 0 ) << left;
#endif
}

// Each round starts with no segment. Half the processes exit as soon as they
// have attached, removing the segment and Qt's key files while the others
// are still attaching or creating them.
TEST_F( US_GlobalBetweenProcesses, ProcessesStartingWhileOthersExitEachAttach )
{
   const int rounds = 20;
   const int count  = 8;
   for ( int round = 0; round < rounds; round++ )
   {
      std::vector<std::unique_ptr<Peer>> peers;
      for ( int index = 0; index < count; index++ )
      {
         peers.emplace_back( new Peer( name, { "hold" } ) );
         if ( index % 2 == 0 )
         {
            peers.back()->askToQuit();
         }
      }
      for ( auto& peer : peers )
      {
         const QString ready = peer->line();
         EXPECT_EQ( ready, QString( "ready ok" ) ) << "round " << round << ": " << qPrintable( ready );
         EXPECT_EQ( peer->quit(), 0 ) << "round " << round;
      }
   }
}

TEST_F( US_GlobalBetweenProcesses, PositionMovesRacingPasswordsAndLocksLoseNothing )
{
   Peer holder( name, { "hold" } );
   ASSERT_EQ( holder.line(), QString( "ready ok" ) );
   ASSERT_EQ( holder.ask( "setpos 10 10" ), QStringList() );

   const int moves = 1000;
   Peer      mover1( name, { "move", QString::number( moves ) } );
   Peer      mover2( name, { "move", QString::number( moves ) } );
   Peer      writer( name, { "passwords", "300" } );
   EXPECT_EQ( mover1.finish(), 0 );
   EXPECT_EQ( mover2.finish(), 0 );
   EXPECT_EQ( writer.finish(), 0 ) << "a password or lock read back differently";

   EXPECT_EQ( holder.ask( "read" ), record( QPoint( 10 + 2 * moves, 10 + 2 * moves ), QString() ) );
   EXPECT_EQ( holder.quit(), 0 );
}

TEST_F( US_GlobalBetweenProcesses, TheRecordOutlivesTheLauncherWhileAModuleRuns )
{
   Peer module( name, { "hold" } );
   ASSERT_EQ( module.line(), QString( "ready ok" ) );
   {
      Peer launcher( name, { "hold" } );
      ASSERT_EQ( launcher.line(), QString( "ready ok" ) );
      ASSERT_EQ( launcher.ask( "write synthetic-unlock" ), QStringList() );
      EXPECT_EQ( launcher.quit(), 0 );
   }
   EXPECT_EQ( module.ask( "read" ), record( QPoint( 50, 50 ), "synthetic-unlock" ) );

   // Another program started while the module runs still finds the unlock.
   Peer opened( name, { "read" } );
   EXPECT_EQ( opened.output(), record( QPoint( 50, 50 ), "synthetic-unlock" ) );
   EXPECT_EQ( module.quit(), 0 );

   // After every program has ended, a new session starts without it.
   Peer next( name, { "read" } );
   EXPECT_EQ( next.output(), record( QPoint( 50, 50 ), QString() ) );
}

TEST_F( US_GlobalBetweenProcesses, AnEarlierReleaseStartedFirstSharesTheRecord )
{
   Peer earlier( name, { "legacy-hold" } );
   ASSERT_EQ( earlier.line(), QString( "ready ok" ) );
   Peer writer( name, { "legacy-write", "123", "456", "synthetic-old" } );
   ASSERT_EQ( writer.finish(), 0 );

   Peer reader( name, { "read" } );
   EXPECT_EQ( reader.output(), record( QPoint( 123, 456 ), "synthetic-old" ) );

   Peer current( name, { "write", "synthetic-new" } );
   ASSERT_EQ( current.finish(), 0 );
   EXPECT_EQ( earlier.ask( "read" ), record( QPoint( 123, 456 ), "synthetic-new" ) );
   EXPECT_EQ( earlier.quit(), 0 );
}

TEST_F( US_GlobalBetweenProcesses, AnEarlierReleaseStartedLaterSharesTheRecord )
{
   Peer current( name, { "hold" } );
   ASSERT_EQ( current.line(), QString( "ready ok" ) );
   ASSERT_EQ( current.ask( "setpos 77 88" ), QStringList() );
   ASSERT_EQ( current.ask( "write synthetic-new" ), QStringList() );

   Peer earlier( name, { "legacy-read" } );
   EXPECT_EQ( earlier.output(), record( QPoint( 77, 88 ), "synthetic-new" ) );

   Peer writer( name, { "legacy-write", "123", "456", "synthetic-old" } );
   ASSERT_EQ( writer.finish(), 0 );
   EXPECT_EQ( current.ask( "read" ), record( QPoint( 123, 456 ), "synthetic-old" ) );
   EXPECT_EQ( current.quit(), 0 );
}

#ifdef Q_OS_MACOS

// macOS allows each process a fixed number of System V attachments
// (kern.sysv.shmseg). These cases take every slot, then free one.
class US_GlobalWithoutFreeSlots : public US_GlobalBetweenProcesses
{
   protected:
      void SetUp() override
      {
         US_GlobalBetweenProcesses::SetUp();
         if ( ReservedSlots::slotLimit() <= 0 )
         {
            GTEST_SKIP() << "kern.sysv.shmseg is not readable";
         }
      }
};

TEST_F( US_GlobalWithoutFreeSlots, CreatingWithNoFreeSlotFailsAndARetrySucceeds )
{
   auto      segment = QSharedPointer<CountingSegment>( new CountingSegment( name, US_Global::RecordBytes ) );
   US_Global global( segment );
   QPoint    point;
   {
      ReservedSlots         reserved( 0 );
      const US_GlobalStatus failed = global.position( point );
      ASSERT_FALSE( failed.ok() );
      EXPECT_TRUE( failed.operation() == US_GlobalStatus::Operation::Create ||
                   failed.operation() == US_GlobalStatus::Operation::Attach )
         << failed.message().toStdString();
      EXPECT_FALSE( failed.detail().isEmpty() );

      reserved.release( 1 );
      ASSERT_TRUE( global.position( point ).ok() );
   }
   EXPECT_EQ( point, QPoint( 50, 50 ) );
   EXPECT_EQ( segment->failures.loadRelaxed(), 1 );
   EXPECT_EQ( segment->successes.loadRelaxed(), 1 );
   EXPECT_EQ( kernelAttachments( name ), 1 );
}

TEST_F( US_GlobalWithoutFreeSlots, AttachingWithNoFreeSlotFailsAndARetrySucceeds )
{
   Peer holder( name, { "hold" } );
   ASSERT_EQ( holder.line(), QString( "ready ok" ) );
   ASSERT_EQ( holder.ask( "write synthetic-unlock" ), QStringList() );

   auto      segment = QSharedPointer<CountingSegment>( new CountingSegment( name, US_Global::RecordBytes ) );
   US_Global global( segment );
   QString   password;
   {
      ReservedSlots         reserved( 0 );
      const US_GlobalStatus failed = global.readPasswd( password );
      EXPECT_EQ( failed.operation(), US_GlobalStatus::Operation::Attach ) << failed.message().toStdString();

      reserved.release( 1 );
      ASSERT_TRUE( global.readPasswd( password ).ok() );
   }
   EXPECT_EQ( password, QString( "synthetic-unlock" ) );
   EXPECT_EQ( segment->failures.loadRelaxed(), 1 );
   EXPECT_EQ( segment->successes.loadRelaxed(), 1 );
   EXPECT_EQ( kernelAttachments( name ), 2 );
   EXPECT_EQ( holder.quit(), 0 );
}

#endif

// On Linux the segment, and the ended session's password, outlive its last
// process; the next process starts a session over them.
TEST_F( US_GlobalBetweenProcesses, AProcessJoiningANewSessionNeitherSeesTheEndedOneNorLosesItsWrite )
{
   {
      US_Global ended( QSharedPointer<IUS_SharedSegment>( new US_SharedSegment( name, US_Global::RecordBytes ) ) );
      ASSERT_TRUE( ended.writePasswd( "ended-session" ).ok() );
   }

   std::unique_ptr<US_Global> joiner;
   QString                    seen = "unread";
   US_Global                  starter( QSharedPointer<IUS_SharedSegment>( new ActsAfterAttach(
      name,
      [&]
      {
         joiner.reset( new US_Global( QSharedPointer<IUS_SharedSegment>( new US_SharedSegment( name, US_Global::RecordBytes ) ) ) );
         EXPECT_TRUE( joiner->readPasswd( seen ).ok() );
         EXPECT_TRUE( joiner->writePasswd( "joined" ).ok() );
      } ) ) );

   QString                    password;
   ASSERT_TRUE( starter.readPasswd( password ).ok() );
   EXPECT_EQ( seen, QString() ) << "the joining process read the ended session's password";
   EXPECT_EQ( password, QString( "joined" ) ) << "the process that started the session cleared a later write";
}

#ifdef Q_OS_MACOS

// An earlier or different program holds a smaller segment under the key; once
// it has gone, the same record attaches.
TEST_F( US_GlobalBetweenProcesses, AnUndersizedSegmentIsReportedLeftAloneAndRetried )
{
   QSharedMemory small;
   small.setKey( name );
   ASSERT_TRUE( small.create( 16 ) ) << small.errorString().toStdString();
   memset( small.data(), 0x3c, 16 );

   US_Global global( QSharedPointer<IUS_SharedSegment>( new US_SharedSegment( name, US_Global::RecordBytes ) ) );
   QPoint    point;
   EXPECT_EQ( global.position( point ).operation(), US_GlobalStatus::Operation::Validate );
   EXPECT_EQ( QByteArray( static_cast<const char*>( small.constData() ), 16 ), QByteArray( 16, 0x3c ) );

   small.detach();
   EXPECT_TRUE( global.position( point ).ok() );
}

#endif

#if !defined( Q_OS_WIN ) && !defined( Q_OS_MACOS )

TEST_F( US_GlobalBetweenProcesses, AnUndersizedSegmentIsReportedLeftAloneAndRetried )
{
   const int shmid = shmget( systemKey( name ), 16, IPC_CREAT | IPC_EXCL | 0600 );
   ASSERT_NE( shmid, -1 );
   char* bytes = static_cast<char*>( shmat( shmid, nullptr, 0 ) );
   memset( bytes, 0x3c, 16 );

   US_Global global( QSharedPointer<IUS_SharedSegment>( new US_SharedSegment( name, US_Global::RecordBytes ) ) );
   QPoint    point;
   EXPECT_EQ( global.position( point ).operation(), US_GlobalStatus::Operation::Validate );
   EXPECT_EQ( QByteArray( bytes, 16 ), QByteArray( 16, 0x3c ) );

   shmdt( bytes );
   shmctl( shmid, IPC_RMID, nullptr );
   EXPECT_TRUE( global.position( point ).ok() );
}

TEST_F( US_GlobalBetweenProcesses, ADeniedSegmentIsReportedAndRetried )
{
   const int shmid = shmget( systemKey( name ), US_Global::RecordBytes, IPC_CREAT | IPC_EXCL | 0400 );
   ASSERT_NE( shmid, -1 );

   US_Global       global( QSharedPointer<IUS_SharedSegment>( new US_SharedSegment( name, US_Global::RecordBytes ) ) );
   QString         password;
   US_GlobalStatus denied = global.readPasswd( password );
   EXPECT_EQ( denied.operation(), US_GlobalStatus::Operation::Attach );
   EXPECT_TRUE( denied.detail().contains( "shmat" ) ) << denied.detail().toStdString();

   struct shmid_ds info;
   ASSERT_EQ( shmctl( shmid, IPC_STAT, &info ), 0 );
   info.shm_perm.mode = 0600;
   ASSERT_EQ( shmctl( shmid, IPC_SET, &info ), 0 );
   EXPECT_TRUE( global.readPasswd( password ).ok() );
}

#endif
