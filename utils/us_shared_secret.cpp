//! \file us_shared_secret.cpp
#include "us_shared_secret.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <cstring>

#ifdef Q_OS_UNIX
#include <QDir>
#include <QFile>
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace
{
QByteArray digest( const QString& owner )
{
   return QCryptographicHash::hash( owner.toUtf8(), QCryptographicHash::Sha256 ).toHex();
}
} // namespace

US_SharedSecret::US_SharedSecret( const QString& segment )
{
#ifdef Q_OS_UNIX
   keyName = QDir::temp().filePath(
      QStringLiteral( "ultrascan-secret-%1-%2.lock" ).arg( geteuid() ).arg( QString::fromLatin1( digest( segment ) ) ) );
#else
   memory.setKey( segment );
#endif
}

QString US_SharedSecret::userSegment( const QString& purpose )
{
#ifndef Q_OS_WIN
   return QString( "UltraScan%1%2" ).arg( purpose ).arg( getuid() );
#else
   return "UltraScan" + purpose;
#endif
}

void US_SharedSecret::holdForProcess()
{
   static US_SharedSecret session( userSegment( QStringLiteral( "Session" ) ) );
   static US_SharedSecret network( userSegment( QStringLiteral( "Network" ) ) );
   static QMutex          mutex;
   QMutexLocker           lock( &mutex );
   if ( session.lockSlot() )
   {
      session.unlockSlot();
   }
   if ( network.lockSlot() )
   {
      network.unlockSlot();
   }
}

#ifdef Q_OS_UNIX
namespace
{
bool exclusiveLock( int fd )
{
   int result;
   do
   {
      result = flock( fd, LOCK_EX );
   } while ( result < 0 && errno == EINTR );
   return result == 0;
}
} // namespace

US_SharedSecret::Slot* US_SharedSecret::lockSlot()
{
   const QByteArray path = QFile::encodeName( keyName );
   if ( lockFd < 0 )
   {
      const int fd = open( path.constData(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600 );
      if ( fd < 0 )
      {
         return nullptr;
      }
      struct stat info
      {
      };
      if ( fstat( fd, &info ) != 0 || !S_ISREG( info.st_mode ) || info.st_uid != geteuid() || ( info.st_mode & 077 ) != 0 ||
           info.st_nlink != 1 )
      {
         close( fd );
         return nullptr;
      }
      lockFd = fd;
   }
   if ( !exclusiveLock( lockFd ) )
   {
      return nullptr;
   }

   // Validate and map the same kernel object by ID. A second lookup of the
   // key after checking ownership could select a different segment.
   int  id      = segmentId;
   bool created = false;
   if ( id < 0 )
   {
      const key_t key = ftok( path.constData(), 'U' );
      if ( key != static_cast<key_t>( -1 ) && key != IPC_PRIVATE )
      {
         id      = shmget( key, sizeof( Slot ), IPC_CREAT | IPC_EXCL | 0600 );
         created = id >= 0;
         if ( id < 0 && errno == EEXIST )
         {
            id = shmget( key, 0, 0 );
         }
      }
   }
   struct shmid_ds info
   {
   };
   if ( id >= 0 && shmctl( id, IPC_STAT, &info ) == 0 && info.shm_perm.uid == geteuid() && info.shm_perm.cuid == geteuid() &&
        ( info.shm_perm.mode & 077 ) == 0 && info.shm_segsz == sizeof( Slot ) )
   {
      if ( !mapping )
      {
         void* address = shmat( id, nullptr, 0 );
         if ( address != reinterpret_cast<void*>( -1 ) )
         {
            mapping   = static_cast<Slot*>( address );
            segmentId = id;
            // A crashed last holder may have left an unattached segment.
            if ( info.shm_nattch == 0 )
            {
               std::memset( mapping, 0, sizeof( Slot ) );
            }
         }
      }
      if ( mapping )
      {
         return mapping;
      }
   }
   // A failed first attachment leaves no mapping for the destructor to release.
   if ( created )
   {
      shmctl( id, IPC_RMID, nullptr );
   }
   unlockSlot();
   return nullptr;
}

void US_SharedSecret::unlockSlot()
{
   flock( lockFd, LOCK_UN );
}

US_SharedSecret::~US_SharedSecret()
{
   if ( lockFd < 0 )
   {
      return;
   }
   if ( mapping )
   {
      if ( exclusiveLock( lockFd ) )
      {
         struct shmid_ds info
         {
         };
         if ( shmctl( segmentId, IPC_STAT, &info ) == 0 && info.shm_nattch == 1 )
         {
            shmctl( segmentId, IPC_RMID, nullptr );
         }
         shmdt( mapping );
         unlockSlot();
      }
      else
      {
         shmdt( mapping );
      }
   }
   // Keep the lock file so concurrent openers always lock the same inode.
   close( lockFd );
}
#else
US_SharedSecret::~US_SharedSecret() = default;

US_SharedSecret::Slot* US_SharedSecret::lockSlot()
{
   if ( !memory.isAttached() && !memory.attach() && !memory.create( sizeof( Slot ) ) && !memory.attach() )
   {
      return nullptr;
   }
   if ( memory.size() < static_cast<int>( sizeof( Slot ) ) || !memory.lock() )
   {
      return nullptr;
   }
   return static_cast<Slot*>( memory.data() );
}

void US_SharedSecret::unlockSlot()
{
   memory.unlock();
}
#endif

QString US_SharedSecret::load( const QString& owner, bool* available )
{
   Slot* shared = lockSlot();
   if ( available ) *available = shared != nullptr;
   if ( !shared )
   {
      return {};
   }
   Slot slot;
   std::memcpy( &slot, shared, sizeof( Slot ) );
   // An expired secret is wiped by whoever finds it.
   if ( slot.expires <= QDateTime::currentSecsSinceEpoch() )
   {
      std::memset( shared, 0, sizeof( Slot ) );
      std::memset( &slot, 0, sizeof( Slot ) );
   }
   unlockSlot();
   slot.owner[sizeof( slot.owner ) - 1]   = '\0';
   slot.secret[sizeof( slot.secret ) - 1] = '\0';
   return digest( owner ) == slot.owner ? QString::fromUtf8( slot.secret ) : QString();
}

bool US_SharedSecret::save( const QString& owner, const QString& secret, int seconds )
{
   const QByteArray bytes = secret.toUtf8();
   if ( bytes.size() > Capacity )
   {
      return false;
   }
   Slot* shared = lockSlot();
   if ( !shared )
   {
      return false;
   }
   Slot             slot  = {};
   const QByteArray whose = digest( owner );
   std::memcpy( slot.owner, whose.constData(), static_cast<size_t>( whose.size() ) );
   std::memcpy( slot.secret, bytes.constData(), static_cast<size_t>( bytes.size() ) );
   slot.expires = QDateTime::currentSecsSinceEpoch() + seconds;
   std::memcpy( shared, &slot, sizeof( Slot ) );
   unlockSlot();
   return true;
}

bool US_SharedSecret::clear( const QString& owner, const QString& expected )
{
   // Checked and wiped under one lock, so another program's secret saved in
   // between is not lost.
   Slot* shared = lockSlot();
   if ( !shared )
   {
      return false;
   }
   const QByteArray ownerHash = QByteArray::fromRawData( shared->owner, strnlen( shared->owner, sizeof( shared->owner ) ) );
   const QByteArray password  = QByteArray::fromRawData( shared->secret, strnlen( shared->secret, sizeof( shared->secret ) ) );
   const bool       matches   = digest( owner ) == ownerHash;
   const bool       replaced  = matches && !expected.isNull() && expected.toUtf8() != password;
   if ( matches && !replaced )
   {
      std::memset( shared, 0, sizeof( Slot ) );
   }
   unlockSlot();
   return !replaced;
}
