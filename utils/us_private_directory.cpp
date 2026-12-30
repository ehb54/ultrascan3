//! \file us_private_directory.cpp
#include "us_private_directory.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringList>
#include <QSysInfo>

#ifdef Q_OS_UNIX
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace
{
#ifdef Q_OS_UNIX
// Creates each missing part of a path under an existing base, for this user
// alone. An existing directory keeps its mode; only the last must be private.
QString makeUnder( const QString& base, const QStringList& parts )
{
   QString path = base;
   for ( const QString& part : parts )
   {
      path += '/' + part;
      if ( mkdir( QFile::encodeName( path ).constData(), 0700 ) != 0 && errno != EEXIST )
      {
         return {};
      }
   }
   return US_PrivateDirectory::isPrivate( path ) ? path : QString();
}

// A host name usable as one path part.
QString hostPart()
{
   QString host = QSysInfo::machineHostName();
   host.replace( QRegularExpression( QStringLiteral( "[^A-Za-z0-9._-]" ) ), QStringLiteral( "_" ) );
   return host.isEmpty() || host.startsWith( '.' ) ? QStringLiteral( "localhost" ) : host;
}
#endif
} // namespace

bool US_PrivateDirectory::isPrivate( const QString& path )
{
#ifdef Q_OS_UNIX
   struct stat info
   {
   };
   return lstat( QFile::encodeName( path ).constData(), &info ) == 0 && S_ISDIR( info.st_mode ) && info.st_uid == geteuid() &&
          ( info.st_mode & 077 ) == 0;
#elif defined( Q_OS_WIN )
   const DWORD attributes = GetFileAttributesW( reinterpret_cast<const wchar_t*>( QDir::toNativeSeparators( path ).utf16() ) );
   return attributes != INVALID_FILE_ATTRIBUTES && ( attributes & FILE_ATTRIBUTE_DIRECTORY ) != 0 &&
          ( attributes & FILE_ATTRIBUTE_REPARSE_POINT ) == 0;
#else
   Q_UNUSED( path );
   return false;
#endif
}

QString US_PrivateDirectory::signInDirectory()
{
#if defined( Q_OS_MACOS )
   // Per user, under /var/folders, and entered by this user alone.
   const QString temp = QDir::tempPath();
   return QDir::isAbsolutePath( temp ) ? makeUnder( temp, { QStringLiteral( "ultrascan" ) } ) : QString();
#elif defined( Q_OS_UNIX )
   const QString runtime = qEnvironmentVariable( "XDG_RUNTIME_DIR" );
   if ( QDir::isAbsolutePath( runtime ) && isPrivate( runtime ) )
   {
      return makeUnder( runtime, { QStringLiteral( "ultrascan" ) } );
   }
   const QString home = QDir::homePath();
   if ( !QDir::isAbsolutePath( home ) )
   {
      return {};
   }
   return makeUnder( home, { QStringLiteral( ".ultrascan" ), QStringLiteral( "run" ), hostPart() } );
#elif defined( Q_OS_WIN )
   const QString local = QStandardPaths::writableLocation( QStandardPaths::GenericDataLocation );
   if ( local.isEmpty() || !QDir().mkpath( QDir( local ).filePath( QStringLiteral( "UltraScan/run" ) ) ) )
   {
      return {};
   }
   const QString path = QDir( local ).filePath( QStringLiteral( "UltraScan/run" ) );
   return isPrivate( path ) ? path : QString();
#else
   return {};
#endif
}
