//! \file us3_shared_memory_test.h
//! Helpers for tests of the shared UltraScan record on the real system:
//! private segment names, the kernel's own attachment count, a segment that
//! counts its attach outcomes, and (macOS) holding attachment slots so a
//! test runs with as few free as a stock system has.
#ifndef US3_SHARED_MEMORY_TEST_H
#define US3_SHARED_MEMORY_TEST_H

#include <QAtomicInt>
#include <QCoreApplication>
#include <QDir>
#include <QList>
#include <QSharedPointer>
#include <QString>
#include <QUuid>

#include "us_shared_segment.h"

#include <QFile>

#ifndef Q_OS_WIN
#include <sys/ipc.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <unistd.h>
#endif
#ifdef Q_OS_MACOS
#include <QSharedMemory>
#include <sys/sysctl.h>
#endif

namespace US3SharedMemoryTest
{
//! \brief A segment name no other test or person uses.
inline QString privateName( const QString& tag )
{
   return QString( "us3-test-%1-%2-%3" )
      .arg( tag )
      .arg( QCoreApplication::applicationPid() )
      .arg( QUuid::createUuid().toString( QUuid::Id128 ).left( 12 ) );
}

#ifndef Q_OS_WIN
//! \brief The System V key US_SharedSegment uses for a name other than the personal one.
inline key_t systemKey( const QString& name )
{
#ifdef Q_OS_MACOS
   // Qt's System V backend: ftok of the key file with project id 'Q'.
   QSharedMemory probe;
   probe.setKey( name );
   return ftok( QFile::encodeName( probe.nativeKey() ).constData(), 'Q' );
#else
   quint32 hash = 2166136261u;
   for ( const char byte : name.toUtf8() )
   {
      hash = ( hash ^ static_cast<unsigned char>( byte ) ) * 16777619u;
   }
   return static_cast<key_t>( 0xe2000000 ) + static_cast<key_t>( hash & 0x00ffffffu );
#endif
}

//! \brief The kernel's count of attachments to the named segment, by every
//! process, or -1 when the segment does not exist.
inline int kernelAttachments( const QString& name )
{
   const key_t key = systemKey( name );
   if ( key == -1 )
   {
      return -1;
   }
   const int       shmid = shmget( key, 0, 0 );
   struct shmid_ds info;
   if ( shmid == -1 || shmctl( shmid, IPC_STAT, &info ) == -1 )
   {
      return -1;
   }
   return static_cast<int>( info.shm_nattch );
}

//! \brief Remove a test's segment, and on Linux its lock, once no test process uses them.
//! Linux keeps both after the last detach, and a failed create can leave a
//! segment on macOS.
inline void removeSegment( const QString& name )
{
   const key_t key = systemKey( name );
   if ( key == -1 )
   {
      return;
   }
   const int shmid = shmget( key, 0, 0 );
   if ( shmid != -1 )
   {
      shmctl( shmid, IPC_RMID, nullptr );
   }
#ifndef Q_OS_MACOS
   const int semid = semget( key, 1, 0 );
   if ( semid != -1 )
   {
      semctl( semid, 0, IPC_RMID );
   }
#else
   // US_SharedSegment's process lock, which programs never remove.
   QFile::remove( QDir::tempPath() + "/" + name + ".lock" );
#endif
}
#else
inline void removeSegment( const QString& )
{
}
#endif

//! \brief A native segment that counts what its attach() calls return.
class CountingSegment : public IUS_SharedSegment
{
   public:
      CountingSegment( const QString& name, qsizetype size ) : native( name, size )
      {
      }

      Attach attach( QString& error ) override
      {
         const Attach outcome = native.attach( error );
         calls.ref();
         if ( outcome == Attach::Joined || outcome == Attach::StartedSession )
         {
            successes.ref();
         }
         else
         {
            failures.ref();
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

      QAtomicInt calls;
      QAtomicInt successes;
      QAtomicInt failures;

   private:
      US_SharedSegment native;
};

//! \brief Holds System V attachment slots of this process (macOS only), so
//! that only some stay free, as on a system with the stock limit of 8.
//! The slots are attachments to a private segment of its own; the system's
//! limits are left alone.
class ReservedSlots
{
   public:
      //! \param leave_free How many of the process's slots to leave free
      explicit ReservedSlots( int leave_free )
      {
#ifdef Q_OS_MACOS
         limit = slotLimit();
         id    = shmget( IPC_PRIVATE, 4096, IPC_CREAT | 0600 );
         for ( int slot = 0; id != -1 && slot < limit - leave_free; slot++ )
         {
            void* address = shmat( id, nullptr, SHM_RDONLY );
            if ( address == reinterpret_cast<void*>( -1 ) )
            {
               break;
            }
            held << address;
         }
#else
         Q_UNUSED( leave_free )
#endif
      }

      ~ReservedSlots()
      {
#ifdef Q_OS_MACOS
         releaseAll();
         if ( id != -1 )
         {
            shmctl( id, IPC_RMID, nullptr );
         }
#endif
      }

      ReservedSlots( const ReservedSlots& )            = delete;
      ReservedSlots& operator=( const ReservedSlots& ) = delete;

      //! \brief Give back count slots.
      void           release( int count )
      {
#ifndef Q_OS_WIN
         while ( count-- > 0 && !held.isEmpty() )
         {
            shmdt( held.takeLast() );
         }
#else
         Q_UNUSED( count )
#endif
      }

      void releaseAll()
      {
         release( held.size() );
      }

      //! \brief The slots held now.
      int count() const
      {
         return held.size();
      }

      //! \brief The process's slot limit, kern.sysv.shmseg; 0 elsewhere.
      int limit = 0;

#ifdef Q_OS_MACOS
      static int slotLimit()
      {
         qint64 value  = 0;
         size_t length = sizeof( value );
         if ( sysctlbyname( "kern.sysv.shmseg", &value, &length, nullptr, 0 ) != 0 )
         {
            return 0;
         }
         // The kernel reports a 32- or 64-bit integer.
         return length == sizeof( qint32 ) ? static_cast<int>( *reinterpret_cast<qint32*>( &value ) ) : static_cast<int>( value );
      }
#endif

   private:
      int          id = -1;
      QList<void*> held;
};
} // namespace US3SharedMemoryTest

#endif
