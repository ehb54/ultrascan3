//! \file us_token_file.cpp
#include "us_token_file.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QObject>

#include "us_private_directory.h"

#ifdef Q_OS_UNIX
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dpapi.h>
#endif

namespace
{
const QString FileName     = QStringLiteral( "sessions" );
const QString LockFileName = QStringLiteral( "sessions.lock" );

QString       keyOf( const QString& owner )
{
   return QString::fromLatin1( QCryptographicHash::hash( owner.toUtf8(), QCryptographicHash::Sha256 ).toHex() );
}

QJsonObject toJson( const IUS_TokenStore::Entry& entry )
{
   return QJsonObject{ { QStringLiteral( "token" ), entry.token },
                       { QStringLiteral( "secret" ), entry.secret },
                       { QStringLiteral( "expires" ), QString::number( entry.expires ) } };
}

IUS_TokenStore::Entry fromJson( const QJsonObject& object )
{
   IUS_TokenStore::Entry entry;
   entry.token   = object.value( QStringLiteral( "token" ) ).toString();
   entry.secret  = object.value( QStringLiteral( "secret" ) ).toString();
   entry.expires = object.value( QStringLiteral( "expires" ) ).toString().toLongLong();
   return entry;
}

// Overwrites memory that held a password; volatile so it is not optimized away.
void wipe( void* memory, size_t size )
{
   volatile char* at = static_cast<volatile char*>( memory );
   while ( size-- > 0 )
   {
      *at++ = 0;
   }
}

void wipe( QByteArray& bytes )
{
   wipe( bytes.data(), static_cast<size_t>( bytes.size() ) );
   bytes.clear();
}

#ifdef Q_OS_WIN
std::wstring native( const QString& path )
{
   return QDir::toNativeSeparators( path ).toStdWString();
}

bool protect( const QByteArray& plain, QByteArray& sealed )
{
   DATA_BLOB in{ static_cast<DWORD>( plain.size() ), reinterpret_cast<BYTE*>( const_cast<char*>( plain.constData() ) ) };
   DATA_BLOB out{};
   if ( !CryptProtectData( &in, L"UltraScan sessions", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out ) )
   {
      return false;
   }
   sealed = QByteArray( reinterpret_cast<const char*>( out.pbData ), static_cast<int>( out.cbData ) );
   LocalFree( out.pbData );
   return true;
}

bool unprotect( const QByteArray& sealed, QByteArray& plain )
{
   DATA_BLOB in{ static_cast<DWORD>( sealed.size() ), reinterpret_cast<BYTE*>( const_cast<char*>( sealed.constData() ) ) };
   DATA_BLOB out{};
   if ( !CryptUnprotectData( &in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out ) )
   {
      return false;
   }
   plain = QByteArray( reinterpret_cast<const char*>( out.pbData ), static_cast<int>( out.cbData ) );
   SecureZeroMemory( out.pbData, out.cbData );
   LocalFree( out.pbData );
   return true;
}
#endif
} // namespace

//! Holds the lock file's lock for one read or change. A file lock excludes
//! other programs only, and closing any descriptor of the file releases it,
//! so threads of this program take turns first.
class US_TokenFile::Lock
{
   public:
      explicit Lock( const QString& path )
      {
         threads().lock();
#ifdef Q_OS_UNIX
         fd = ::open( QFile::encodeName( path ).constData(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600 );
         struct stat info
         {
         };
         if ( fd < 0 || fstat( fd, &info ) != 0 || !S_ISREG( info.st_mode ) || info.st_uid != geteuid() ||
              ( info.st_mode & 077 ) != 0 )
         {
            return;
         }
         struct flock lock
         {
         };
         lock.l_type   = F_WRLCK;
         lock.l_whence = SEEK_SET;
         int result;
         do
         {
            result = fcntl( fd, F_SETLKW, &lock );
         } while ( result != 0 && errno == EINTR );
         held = result == 0;
#elif defined( Q_OS_WIN )
         handle = CreateFileW( native( path ).c_str(),
                               GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr,
                               OPEN_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
                               nullptr );
         if ( handle == INVALID_HANDLE_VALUE )
         {
            return;
         }
         OVERLAPPED at{};
         held = LockFileEx( handle, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &at ) != 0;
#else
         Q_UNUSED( path );
#endif
      }
      ~Lock()
      {
#ifdef Q_OS_UNIX
         if ( fd >= 0 )
         {
            ::close( fd ); // also releases the lock
         }
#elif defined( Q_OS_WIN )
         if ( handle != INVALID_HANDLE_VALUE )
         {
            if ( held )
            {
               OVERLAPPED at{};
               UnlockFileEx( handle, 0, 1, 0, &at );
            }
            CloseHandle( handle );
         }
#endif
         threads().unlock();
      }
      Q_DISABLE_COPY( Lock )

      bool held = false;

   private:
      static QMutex& threads()
      {
         static QMutex mutex;
         return mutex;
      }

#ifdef Q_OS_UNIX
      int fd = -1;
#elif defined( Q_OS_WIN )
      HANDLE handle = INVALID_HANDLE_VALUE;
#endif
};

US_TokenFile::US_TokenFile( const QString& directory ) : directory( directory )
{
}

QString US_TokenFile::path() const
{
   const QString where = directory.isEmpty() ? US_PrivateDirectory::signInDirectory() : directory;
   if ( where.isEmpty() || !US_PrivateDirectory::isPrivate( where ) )
   {
      return {};
   }
   return QDir( where ).filePath( FileName );
}

bool US_TokenFile::readAll( QJsonObject& entries, QString& error ) const
{
   entries            = QJsonObject();
   const QString file = path();
   QByteArray    bytes;
#ifdef Q_OS_UNIX
   const int fd = ::open( QFile::encodeName( file ).constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC );
   if ( fd < 0 )
   {
      if ( errno == ENOENT )
      {
         return true;
      }
      error = QObject::tr( "The sign-in file cannot be opened safely." );
      return false;
   }
   struct stat info
   {
   };
   if ( fstat( fd, &info ) != 0 || !S_ISREG( info.st_mode ) || info.st_uid != geteuid() || ( info.st_mode & 077 ) != 0 ||
        info.st_nlink != 1 )
   {
      ::close( fd );
      error = QObject::tr( "The sign-in file is not private to you, so it is not used." );
      return false;
   }
   char buffer[4096];
   for ( ;; )
   {
      const ssize_t got = ::read( fd, buffer, sizeof( buffer ) );
      if ( got < 0 && errno == EINTR )
      {
         continue;
      }
      if ( got <= 0 )
      {
         break;
      }
      bytes.append( buffer, static_cast<int>( got ) );
   }
   wipe( buffer, sizeof( buffer ) );
   ::close( fd );
#elif defined( Q_OS_WIN )
   const DWORD attributes = GetFileAttributesW( native( file ).c_str() );
   if ( attributes == INVALID_FILE_ATTRIBUTES )
   {
      return true;
   }
   if ( ( attributes & FILE_ATTRIBUTE_REPARSE_POINT ) != 0 )
   {
      error = QObject::tr( "The sign-in file is a link, so it is not used." );
      return false;
   }
   QFile in( file );
   if ( !in.open( QIODevice::ReadOnly ) )
   {
      error = QObject::tr( "The sign-in file cannot be read." );
      return false;
   }
   QByteArray sealed = in.readAll();
   if ( !unprotect( sealed, bytes ) )
   {
      error = QObject::tr( "The sign-in file cannot be decrypted for you." );
      return false;
   }
#endif
   if ( bytes.isEmpty() )
   {
      return true;
   }
   const QJsonDocument document = QJsonDocument::fromJson( bytes );
   wipe( bytes );
   // A damaged file holds nothing usable and is replaced on the next change.
   entries = document.object();
   return true;
}

bool US_TokenFile::writeAll( const QJsonObject& entries, QString& error ) const
{
   const QString file = path();
   if ( entries.isEmpty() )
   {
      if ( QFile::exists( file ) && !QFile::remove( file ) )
      {
         error = QObject::tr( "The sign-in file could not be removed." );
         return false;
      }
      return true;
   }
   QByteArray bytes = QJsonDocument( entries ).toJson( QJsonDocument::Compact );
#ifdef Q_OS_UNIX
   QByteArray temp = QFile::encodeName( file + QStringLiteral( ".XXXXXX" ) );
   const int  fd   = mkstemp( temp.data() ); // mode 0600
   if ( fd < 0 )
   {
      wipe( bytes );
      error = QObject::tr( "The sign-in file could not be written." );
      return false;
   }
   bool        written = true;
   const char* at      = bytes.constData();
   qint64      left    = bytes.size();
   while ( left > 0 )
   {
      const ssize_t put = ::write( fd, at, static_cast<size_t>( left ) );
      if ( put < 0 && errno == EINTR )
      {
         continue;
      }
      if ( put <= 0 )
      {
         written = false;
         break;
      }
      at += put;
      left -= put;
   }
   written = written && fsync( fd ) == 0;
   ::close( fd );
   wipe( bytes );
   if ( !written || ::rename( temp.constData(), QFile::encodeName( file ).constData() ) != 0 )
   {
      ::unlink( temp.constData() );
      error = QObject::tr( "The sign-in file could not be written." );
      return false;
   }
   return true;
#elif defined( Q_OS_WIN )
   QByteArray sealed;
   const bool sealedOk = protect( bytes, sealed );
   wipe( bytes );
   if ( !sealedOk )
   {
      error = QObject::tr( "The sign-in file could not be encrypted for you." );
      return false;
   }
   const QString temp = file + QStringLiteral( ".new" );
   QFile         out( temp );
   if ( !out.open( QIODevice::WriteOnly | QIODevice::Truncate ) || out.write( sealed ) != sealed.size() || !out.flush() )
   {
      out.close();
      QFile::remove( temp );
      error = QObject::tr( "The sign-in file could not be written." );
      return false;
   }
   out.close();
   // A program reading the file at that moment makes the rename fail briefly.
   for ( int attempt = 0; attempt < 50; attempt++ )
   {
      if ( MoveFileExW( native( temp ).c_str(), native( file ).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH ) )
      {
         return true;
      }
      const DWORD why = GetLastError();
      if ( why != ERROR_ACCESS_DENIED && why != ERROR_SHARING_VIOLATION )
      {
         break;
      }
      Sleep( 20 );
   }
   QFile::remove( temp );
   error = QObject::tr( "The sign-in file could not be replaced." );
   return false;
#else
   wipe( bytes );
   error = QObject::tr( "Sign-in sessions cannot be kept on this system." );
   return false;
#endif
}

bool US_TokenFile::dropExpired( QJsonObject& entries )
{
   const qint64 now     = QDateTime::currentSecsSinceEpoch();
   bool         dropped = false;
   for ( auto it = entries.begin(); it != entries.end(); )
   {
      if ( fromJson( it.value().toObject() ).expires <= now )
      {
         it      = entries.erase( it );
         dropped = true;
      }
      else
      {
         ++it;
      }
   }
   return dropped;
}

bool US_TokenFile::load( const QString& owner, Entry& entry, QString& error )
{
   entry              = Entry();
   const QString file = path();
   if ( file.isEmpty() )
   {
      error = QObject::tr( "There is no private directory for the sign-in file." );
      return false;
   }
   Lock lock( QFileInfo( file ).dir().filePath( LockFileName ) );
   if ( !lock.held )
   {
      error = QObject::tr( "The sign-in file cannot be locked." );
      return false;
   }
   QJsonObject entries;
   if ( !readAll( entries, error ) )
   {
      return false;
   }
   if ( dropExpired( entries ) && !writeAll( entries, error ) )
   {
      return false;
   }
   entry = fromJson( entries.value( keyOf( owner ) ).toObject() );
   return true;
}

bool US_TokenFile::save( const QString& owner, const Entry& entry, QString& error )
{
   const QString file = path();
   if ( file.isEmpty() )
   {
      error = QObject::tr( "There is no private directory for the sign-in file." );
      return false;
   }
   Lock lock( QFileInfo( file ).dir().filePath( LockFileName ) );
   if ( !lock.held )
   {
      error = QObject::tr( "The sign-in file cannot be locked." );
      return false;
   }
   QJsonObject entries;
   if ( !readAll( entries, error ) )
   {
      return false;
   }
   dropExpired( entries );
   entries.insert( keyOf( owner ), toJson( entry ) );
   return writeAll( entries, error );
}

bool US_TokenFile::clear( const QString& owner, const QString& expected, QString& error )
{
   const QString file = path();
   if ( file.isEmpty() )
   {
      error = QObject::tr( "There is no private directory for the sign-in file." );
      return false;
   }
   Lock lock( QFileInfo( file ).dir().filePath( LockFileName ) );
   if ( !lock.held )
   {
      error = QObject::tr( "The sign-in file cannot be locked." );
      return false;
   }
   QJsonObject entries;
   if ( !readAll( entries, error ) )
   {
      return false;
   }
   bool          changed = dropExpired( entries );
   const QString key     = keyOf( owner );
   if ( entries.contains( key ) && ( expected.isEmpty() || fromJson( entries.value( key ).toObject() ).token == expected ) )
   {
      entries.remove( key );
      changed = true;
   }
   return !changed || writeAll( entries, error );
}

bool US_TokenFile::clearAll( QString& error )
{
   const QString file = path();
   if ( file.isEmpty() )
   {
      return true;
   }
   Lock lock( QFileInfo( file ).dir().filePath( LockFileName ) );
   if ( !lock.held )
   {
      error = QObject::tr( "The sign-in file cannot be locked." );
      return false;
   }
   return writeAll( QJsonObject(), error );
}
