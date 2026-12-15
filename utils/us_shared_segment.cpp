//! \file us_shared_segment.cpp
#include "us_shared_segment.h"

#include <QObject>

#ifndef Q_OS_WIN
#include <unistd.h>
#endif

#if !defined( Q_OS_WIN ) && !defined( Q_OS_MACOS )
// Linux calls System V directly, as every earlier release did.
#define US_SEGMENT_DIRECT_SYSV
#include <QThread>
#include <cerrno>
#include <cstring>
#include <sys/ipc.h>
#include <sys/sem.h>
#include <sys/shm.h>
#else
#include <QDir>
#include <QFile>
#include <QSharedMemory>
#include <QThread>
#ifdef Q_OS_MACOS
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#endif
#endif

QString US_SharedSegment::personalName()
{
#ifndef Q_OS_WIN
   return QString( "UltraScan%1" ).arg( getuid() );
#else
   return QString( "UltraScan" );
#endif
}

#ifdef US_SEGMENT_DIRECT_SYSV

namespace
{
// The personal segment's key in every earlier release.
const key_t PersonalKeyBase = 0xe1000000;
// Other names hash into a range of their own.
const key_t NamedKeyBase    = 0xe2000000;

// The caller defines semun on Linux.
union SemArg
{
      int              val;
      struct semid_ds* buf;
      unsigned short*  array;
};

QString systemError( const char* call )
{
   return QString( "%1: %2" ).arg( QLatin1String( call ), QString::fromLocal8Bit( strerror( errno ) ) );
}

key_t keyOf( const QString& name )
{
   if ( name == US_SharedSegment::personalName() )
   {
      return PersonalKeyBase + static_cast<key_t>( getuid() );
   }
   // FNV-1a: the same key in every process.
   quint32 hash = 2166136261u;
   for ( const char byte : name.toUtf8() )
   {
      hash = ( hash ^ static_cast<unsigned char>( byte ) ) * 16777619u;
   }
   return NamedKeyBase + static_cast<key_t>( hash & 0x00ffffffu );
}
} // namespace

struct US_SharedSegment::Native
{
      key_t     key;
      qsizetype wanted;
      int       semid   = -1;
      char*     address = nullptr;
      qsizetype mapped  = 0;

      bool      openSemaphore( QString& error );
};

bool US_SharedSegment::Native::openSemaphore( QString& error )
{
   if ( semid != -1 )
   {
      return true;
   }
   // The creator raises the new semaphore from 0 to 1, which also sets
   // sem_otime and tells other processes it is ready. A creator that dies
   // in between leaves one that never becomes ready: after waiting for it,
   // that semaphore (by its id, so never a newer one) is removed and made
   // again. A creator whose semaphore was removed that way starts over.
   constexpr int Rounds    = 3;
   constexpr int ReadyWait = 500; // checks 10 ms apart
   for ( int round = 0; round < Rounds; round++ )
   {
      int id = semget( key, 1, IPC_CREAT | IPC_EXCL | 0600 );
      if ( id != -1 )
      {
         struct sembuf up = { 0, 1, 0 };
         if ( semop( id, &up, 1 ) == 0 )
         {
            semid = id;
            return true;
         }
         if ( errno == EIDRM || errno == EINVAL )
         {
            continue;
         }
         error = systemError( "semop" );
         return false;
      }
      if ( errno != EEXIST )
      {
         error = systemError( "semget" );
         return false;
      }
      id = semget( key, 1, 0 );
      if ( id == -1 )
      {
         if ( errno == ENOENT )
         {
            continue;
         }
         error = systemError( "semget" );
         return false;
      }
      bool removed = false;
      for ( int wait = 0; wait < ReadyWait && !removed; wait++ )
      {
         struct semid_ds info;
         SemArg          arg;
         arg.buf = &info;
         if ( semctl( id, 0, IPC_STAT, arg ) == -1 )
         {
            if ( errno != EIDRM && errno != EINVAL )
            {
               error = systemError( "semctl" );
               return false;
            }
            removed = true;
         }
         else if ( info.sem_otime != 0 )
         {
            semid = id;
            return true;
         }
         else
         {
            QThread::msleep( 10 );
         }
      }
      if ( !removed )
      {
         // Its creator did not finish setting it up.
         semctl( id, 0, IPC_RMID );
      }
   }
   error = QObject::tr( "the lock could not be set up: it was removed or abandoned %1 times" ).arg( Rounds );
   return false;
}

US_SharedSegment::US_SharedSegment( const QString& name, qsizetype size ) : native( new Native )
{
   native->key    = keyOf( name );
   native->wanted = size;
}

US_SharedSegment::~US_SharedSegment()
{
   detach();
}

IUS_SharedSegment::Attach US_SharedSegment::attach( QString& error )
{
   if ( native->address != nullptr )
   {
      return Attach::Joined;
   }
   // Attaching under the lock makes the attachment count below reliable.
   if ( !lock( error ) )
   {
      return Attach::AttachFailed;
   }
   const auto fail = [this, &error]( Attach outcome, const char* call )
   {
      error = systemError( call );
      unlock();
      return outcome;
   };

   int shmid = shmget( native->key, 0, 0 );
   if ( shmid == -1 && errno == ENOENT )
   {
      shmid = shmget( native->key, static_cast<size_t>( native->wanted ), IPC_CREAT | IPC_EXCL | 0600 );
      if ( shmid == -1 && errno == EEXIST )
      {
         // A release that does not take the lock created it first.
         shmid = shmget( native->key, 0, 0 );
      }
      if ( shmid == -1 )
      {
         return fail( Attach::CreateFailed, "shmget" );
      }
   }
   if ( shmid == -1 )
   {
      return fail( Attach::AttachFailed, "shmget" );
   }

   struct shmid_ds info;
   if ( shmctl( shmid, IPC_STAT, &info ) == -1 )
   {
      return fail( Attach::AttachFailed, "shmctl" );
   }
   if ( static_cast<qsizetype>( info.shm_segsz ) < native->wanted )
   {
      error = QObject::tr( "the segment holds %1 bytes; %2 are needed" )
                 .arg( static_cast<qulonglong>( info.shm_segsz ) )
                 .arg( native->wanted );
      unlock();
      return Attach::TooSmall;
   }

   void* mapped = shmat( shmid, nullptr, 0 );
   if ( mapped == reinterpret_cast<void*>( -1 ) )
   {
      return fail( Attach::AttachFailed, "shmat" );
   }
   native->address = static_cast<char*>( mapped );
   native->mapped  = static_cast<qsizetype>( info.shm_segsz );

   // Earlier releases treat the only attached process as the start of a
   // session, which begins from a zero record. Clearing it before releasing
   // the lock keeps a process that joins next from reading the ended
   // session's bytes, or writing bytes this one would then clear.
   const bool alone = shmctl( shmid, IPC_STAT, &info ) == 0 && info.shm_nattch == 1;
   if ( alone )
   {
      memset( native->address, 0, static_cast<size_t>( native->mapped ) );
   }
   unlock();
   return alone ? Attach::StartedSession : Attach::Joined;
}

bool US_SharedSegment::lock( QString& error )
{
   if ( !native->openSemaphore( error ) )
   {
      return false;
   }
   // SEM_UNDO gives the lock back if this process dies holding it.
   struct sembuf down = { 0, -1, SEM_UNDO };
   while ( semop( native->semid, &down, 1 ) == -1 )
   {
      if ( errno != EINTR )
      {
         error         = systemError( "semop" );
         // A removed semaphore is made again by the next lock().
         native->semid = -1;
         return false;
      }
   }
   return true;
}

void US_SharedSegment::unlock()
{
   struct sembuf up = { 0, 1, SEM_UNDO };
   while ( semop( native->semid, &up, 1 ) == -1 && errno == EINTR )
   {
   }
}

char* US_SharedSegment::data()
{
   return native->address;
}

qsizetype US_SharedSegment::size() const
{
   return native->mapped;
}

void US_SharedSegment::detach()
{
   if ( native->address != nullptr )
   {
      shmdt( native->address );
      native->address = nullptr;
      native->mapped  = 0;
   }
}

#else // Qt: System V on macOS, a named file mapping on Windows

namespace
{
#ifdef Q_OS_MACOS
//! \brief An exclusive flock() on a file in the temporary directory, next to
//! Qt's key files. Qt's System V backend removes its lock semaphore when the
//! QSharedMemory that created it goes away, even while another program holds
//! it, and creates and removes its key files as programs start and exit; this
//! lock is never removed, so it orders those steps and the record's users.
//! The kernel releases it when its process ends.
class ProcessLock
{
   public:
      explicit ProcessLock( const QString& name ) : path( QFile::encodeName( QDir::tempPath() + "/" + name + ".lock" ) )
      {
      }

      ~ProcessLock()
      {
         if ( fd >= 0 )
         {
            ::close( fd );
         }
      }

      ProcessLock( const ProcessLock& )            = delete;
      ProcessLock& operator=( const ProcessLock& ) = delete;

      bool         acquire( QString& error )
      {
         if ( fd < 0 )
         {
            fd = ::open( path.constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600 );
            if ( fd < 0 )
            {
               error = QObject::tr( "could not open %1 (%2)" ).arg( QFile::decodeName( path ), std::strerror( errno ) );
               return false;
            }
         }
         while ( ::flock( fd, LOCK_EX ) != 0 )
         {
            if ( errno != EINTR )
            {
               error = QObject::tr( "could not lock %1 (%2)" ).arg( QFile::decodeName( path ), std::strerror( errno ) );
               return false;
            }
         }
         return true;
      }

      void release()
      {
         ::flock( fd, LOCK_UN );
      }

   private:
      QByteArray path;
      int        fd = -1;
};
#else
//! \brief Windows keeps a named mutex while any process has it open, so Qt's
//! own lock is enough there.
class ProcessLock
{
   public:
      explicit ProcessLock( const QString& )
      {
      }

      bool acquire( QString& )
      {
         return true;
      }

      void release()
      {
      }
};
#endif

//! \brief Holds a ProcessLock for a scope.
class ProcessLocker
{
   public:
      explicit ProcessLocker( ProcessLock& lock ) : lock( lock )
      {
      }

      ~ProcessLocker()
      {
         if ( held )
         {
            lock.release();
         }
      }

      ProcessLocker( const ProcessLocker& )            = delete;
      ProcessLocker& operator=( const ProcessLocker& ) = delete;

      bool           acquire( QString& error )
      {
         held = lock.acquire( error );
         return held;
      }

   private:
      ProcessLock& lock;
      bool         held = false;
};
} // namespace

struct US_SharedSegment::Native
{
      explicit Native( const QString& name, qsizetype wanted ) : name( name ), wanted( wanted ), process_lock( name )
      {
         renew();
      }

      ~Native()
      {
         // Qt removes its key files and lock semaphore here.
         QString       error;
         ProcessLocker locker( process_lock );
         (void) locker.acquire( error );
         memory.reset();
      }

      std::unique_ptr<QSharedMemory> memory;
      QString                        name;
      qsizetype                      wanted;
      ProcessLock                    process_lock;

      //! \brief A new QSharedMemory for the name. A QSharedMemory keeps the
      //! System V key it derived from its key file, and a lock key that
      //! failed, after another program has replaced those files.
      void                           renew()
      {
         memory.reset( new QSharedMemory );
         // The legacy key form keeps the backend and native key earlier releases use.
         memory->setKey( name );
      }

      bool fits() const
      {
         return memory->isAttached() && memory->size() >= wanted;
      }
};

US_SharedSegment::US_SharedSegment( const QString& name, qsizetype size ) : native( new Native( name, size ) )
{
}

US_SharedSegment::~US_SharedSegment()
{
   detach();
}

IUS_SharedSegment::Attach US_SharedSegment::attach( QString& error )
{
   if ( !native->memory->isAttached() )
   {
      ProcessLocker locker( native->process_lock );
      if ( !locker.acquire( error ) )
      {
         return Attach::AttachFailed;
      }
      // Earlier releases, which do not take the process lock, create and
      // remove the segment and Qt's key files as they start and exit.
      // Meeting one of those moments, attach() finds nothing, create() finds
      // the segment again, or either fails with KeyError; a later try with a
      // new QSharedMemory works.
      constexpr int Attempts = 50;
      bool          attached = false;
      Attach        failure  = Attach::AttachFailed;
      for ( int attempt = 0; attempt < Attempts && !attached; attempt++ )
      {
         if ( attempt > 0 )
         {
            QThread::msleep( qMin( attempt, 20 ) );
            native->renew();
         }
         QSharedMemory& memory = *native->memory;
         if ( memory.attach() )
         {
            attached = true;
            continue;
         }
         failure = Attach::AttachFailed;
         error   = memory.errorString();
         if ( memory.error() == QSharedMemory::KeyError )
         {
            continue;
         }
         if ( memory.error() != QSharedMemory::NotFound )
         {
            return failure;
         }
         if ( memory.create( native->wanted ) )
         {
            attached = true;
            continue;
         }
         failure = Attach::CreateFailed;
         error   = memory.errorString();
         if ( memory.error() != QSharedMemory::KeyError && memory.error() != QSharedMemory::AlreadyExists )
         {
            return failure;
         }
      }
      if ( !attached )
      {
         return failure;
      }
      error.clear();
   }
   if ( !native->fits() )
   {
      // Detached unread and unchanged, so a later attach looks again. Qt
      // removes a segment only when its last process detaches, so one that
      // another program still holds stays; one nobody holds is abandoned, and
      // the next attach can create the segment at the size needed.
      error = QObject::tr( "the segment holds %1 bytes; %2 are needed" ).arg( native->memory->size() ).arg( native->wanted );
      detach();
      return Attach::TooSmall;
   }
   // Qt removes the segment when its last process detaches, so a segment
   // that exists belongs to a running session.
   return Attach::Joined;
}

bool US_SharedSegment::lock( QString& error )
{
   if ( !native->process_lock.acquire( error ) )
   {
      return false;
   }
   // Qt's lock also excludes earlier releases.
   if ( !native->memory->lock() )
   {
      error = native->memory->errorString();
      native->process_lock.release();
      return false;
   }
   return true;
}

void US_SharedSegment::unlock()
{
   native->memory->unlock();
   native->process_lock.release();
}

char* US_SharedSegment::data()
{
   return native->fits() ? static_cast<char*>( native->memory->data() ) : nullptr;
}

qsizetype US_SharedSegment::size() const
{
   return native->memory->isAttached() ? native->memory->size() : 0;
}

void US_SharedSegment::detach()
{
   if ( native->memory->isAttached() )
   {
      QString       error;
      ProcessLocker locker( native->process_lock );
      (void) locker.acquire( error );
      native->memory->detach();
   }
}

#endif
