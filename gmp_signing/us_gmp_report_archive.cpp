//! \file us_gmp_report_archive.cpp
#include "us_gmp_report_archive.h"

#include <archive.h>
#include <archive_entry.h>

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QSaveFile>
#include <cerrno>

#include <algorithm>
#include <memory>

namespace
{
using ReadArchive  = std::unique_ptr<struct archive, int ( * )( struct archive* )>;
using WriteArchive = std::unique_ptr<struct archive, int ( * )( struct archive* )>;

// Some libarchive versions lose a short write during the final flush.
// QSaveFile also checks pending writes at commit and preserves the old file.
la_ssize_t writeBlock( struct archive* writer, void* context, const void* data, size_t size )
{
   auto& file = *static_cast<QSaveFile*>( context );
   if ( file.write( static_cast<const char*>( data ), qint64( size ) ) != qint64( size ) )
   {
      archive_set_error( writer, EIO, "cannot write archive block" );
      return -1;
   }
   return la_ssize_t( size );
}

ReadArchive openTar( const QString& path, QString& error )
{
   // Reports are uncompressed tar files. Older readers can treat a partial
   // final header as EOF and return success after extracting earlier entries.
   if ( QFileInfo( path ).size() % 512 != 0 )
   {
      error = "cannot read the report archive: incomplete tar block";
      return ReadArchive( nullptr, archive_read_free );
   }
   ReadArchive a( archive_read_new(), archive_read_free );
   archive_read_support_format_tar( a.get() );
   if ( archive_read_open_filename( a.get(), QFile::encodeName( path ).constData(), 64 * 1024 ) != ARCHIVE_OK )
   {
      error = QString( "cannot read the report archive: " ) + archive_error_string( a.get() );
      a.reset();
   }
   return a;
}

QString entryName( struct archive_entry* entry )
{
   const char* utf8 = archive_entry_pathname_utf8( entry );
   return utf8 ? QString::fromUtf8( utf8 ) : QString::fromLocal8Bit( archive_entry_pathname( entry ) );
}

//! Why a member may not be extracted, or an empty string.
QString unsafe( struct archive_entry* entry, const QString& name, const QString& runDirectory )
{
   if ( name.isEmpty() || name.contains( QChar( '\0' ) ) )
   {
      return "has no name";
   }
   if ( name.startsWith( '/' ) )
   {
      return "has an absolute name";
   }
   if ( name.split( '/' ).contains( ".." ) )
   {
      return "has a name containing \"..\"";
   }
   if ( archive_entry_hardlink( entry ) )
   {
      return "is a hard link";
   }
   const auto type = archive_entry_filetype( entry );
   if ( type != AE_IFREG && type != AE_IFDIR )
   {
      return "is not a regular file or directory";
   }
   const QString normalized = US_GmpReportArchive::normalize( name );
   if ( normalized != runDirectory && !normalized.startsWith( runDirectory + '/' ) )
   {
      return "is outside the run directory " + runDirectory;
   }
   return QString();
}
} // namespace

QString US_GmpReportArchive::runDirectory( const QString& runName )
{
   if ( runName.contains( "combined" ) )
   {
      return runName.section( '(', 0, 0 ).simplified();
   }
   return runName;
}

QString US_GmpReportArchive::normalize( const QString& name )
{
   QStringList parts;
   for ( const QString& segment : name.split( '/' ) )
   {
      if ( !segment.isEmpty() && segment != "." )
      {
         parts << segment;
      }
   }
   return ( name.startsWith( '/' ) ? QStringLiteral( "/" ) : QString() ) + parts.join( '/' );
}

QString US_GmpReportArchive::memberPath( const QString& runName, const QString& pdfName, QString& error )
{
   const QString dir = runDirectory( runName );
   if ( pdfName.isEmpty() || pdfName.contains( '/' ) || pdfName.contains( QChar( '\0' ) ) || pdfName == "." || pdfName == ".." )
   {
      error = "unsafe PDF file name";
      return QString();
   }
   if ( dir.isEmpty() || dir.contains( QChar( '\0' ) ) )
   {
      error = "unsafe run directory";
      return QString();
   }
   for ( const QString& segment : dir.split( '/' ) )
   {
      if ( segment.isEmpty() || segment == "." || segment == ".." )
      {
         error = "unsafe run directory";
         return QString();
      }
   }
   return dir + '/' + pdfName;
}

bool US_GmpReportArchive::list( const QString& archivePath, QStringList& members, QString& error )
{
   ReadArchive a = openTar( archivePath, error );
   if ( !a )
   {
      return false;
   }
   QStringList          names;
   struct archive_entry* entry = nullptr;
   int                   r;
   while ( ( r = archive_read_next_header( a.get(), &entry ) ) == ARCHIVE_OK )
   {
      names << normalize( entryName( entry ) );
      if ( archive_read_data_skip( a.get() ) != ARCHIVE_OK )
      {
         error = QString( "cannot read the report archive: " ) + archive_error_string( a.get() );
         return false;
      }
   }
   if ( r != ARCHIVE_EOF )
   {
      error = QString( "cannot read the report archive: " ) + archive_error_string( a.get() );
      return false;
   }
   members = names;
   return true;
}

US_GmpReportArchive::Status US_GmpReportArchive::unpack( const QString& archivePath, const QString& runDirectory,
                                                         const QString& dir, QStringList& members, QString& error )
{
   const QDir target( dir );
   if ( !target.exists() || !target.entryList( QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System ).isEmpty() )
   {
      error = "the workspace " + dir + " is missing or not empty";
      return Status::Invalid;
   }

   // Every member is checked before anything is written.
   QStringList names;
   {
      ReadArchive a = openTar( archivePath, error );
      if ( !a )
      {
         return Status::Invalid;
      }
      QSet< QString >       seen;
      struct archive_entry* entry = nullptr;
      int                   r;
      while ( ( r = archive_read_next_header( a.get(), &entry ) ) == ARCHIVE_OK )
      {
         const QString name   = entryName( entry );
         const QString reason = unsafe( entry, name, runDirectory );
         if ( !reason.isEmpty() )
         {
            error = "report archive member \"" + name + "\" " + reason;
            return Status::Invalid;
         }
         const QString normalized = normalize( name );
         if ( seen.contains( normalized ) )
         {
            error = "report archive member \"" + normalized + "\" appears more than once";
            return Status::Invalid;
         }
         seen.insert( normalized );
         names << normalized;
         if ( archive_read_data_skip( a.get() ) != ARCHIVE_OK )
         {
            error = QString( "cannot read the report archive: " ) + archive_error_string( a.get() );
            return Status::Invalid;
         }
      }
      if ( r != ARCHIVE_EOF )
      {
         error = QString( "cannot read the report archive: " ) + archive_error_string( a.get() );
         return Status::Invalid;
      }
   }

   ReadArchive a = openTar( archivePath, error );
   if ( !a )
   {
      return Status::Invalid;
   }
   struct archive_entry* entry = nullptr;
   while ( archive_read_next_header( a.get(), &entry ) == ARCHIVE_OK )
   {
      const QString normalized = normalize( entryName( entry ) );
      const QString path       = target.filePath( normalized );
      if ( archive_entry_filetype( entry ) == AE_IFDIR )
      {
         if ( !target.mkpath( normalized ) )
         {
            error = "cannot create " + path;
            return Status::Invalid;
         }
         continue;
      }
      if ( !target.mkpath( QFileInfo( normalized ).path() ) )
      {
         error = "cannot create the directory of " + path;
         return Status::Invalid;
      }
      // A failed extraction must not leave a partial report at its final name.
      QSaveFile out( path );
      if ( !out.open( QIODevice::WriteOnly ) )
      {
         error = "cannot write " + path + ": " + out.errorString();
         return Status::Invalid;
      }
      const void* block  = nullptr;
      size_t      size   = 0;
      la_int64_t  offset = 0;
      qint64      total  = 0;
      int         r;
      while ( ( r = archive_read_data_block( a.get(), &block, &size, &offset ) ) == ARCHIVE_OK )
      {
         // Sparse members leave holes; write from the block's offset.
         if ( offset != total && !out.seek( offset ) )
         {
            error = "cannot write " + path;
            return Status::Invalid;
         }
         if ( out.write( static_cast< const char* >( block ), qint64( size ) ) != qint64( size ) )
         {
            error = "cannot write " + path + ": " + out.errorString();
            return Status::Invalid;
         }
         total = offset + qint64( size );
      }
      if ( r != ARCHIVE_EOF )
      {
         error = QString( "cannot read the report archive: " ) + archive_error_string( a.get() );
         return Status::Invalid;
      }
      if ( archive_entry_size_is_set( entry ) && out.size() < archive_entry_size( entry ) && !out.resize( archive_entry_size( entry ) ) )
      {
         error = "cannot write " + path;
         return Status::Invalid;
      }
      if ( !out.commit() )
      {
         error = "cannot write " + path + ": " + out.errorString();
         return Status::Invalid;
      }
   }

   members = names;
   return Status::Ok;
}

US_GmpReportArchive::Status US_GmpReportArchive::primaryPdf( const QString& dir, const QStringList& members, const QString& runName,
                                                             const QString& pdfName, QString& path, QString& error )
{
   const QString member = memberPath( runName, pdfName, error );
   if ( member.isEmpty() )
   {
      return Status::Invalid;
   }
   if ( !members.contains( member ) )
   {
      error = "the report archive has no member " + member;
      return Status::Missing;
   }
   const QString   file = QDir( dir ).filePath( member );
   const QFileInfo info( file );
   if ( !info.isFile() || info.isSymLink() )
   {
      error = "report archive member " + member + " is not a regular file";
      return Status::Invalid;
   }
   QFile pdf( file );
   if ( !pdf.open( QIODevice::ReadOnly ) || pdf.read( 5 ) != "%PDF-" )
   {
      error = "report archive member " + member + " is not a PDF";
      return Status::Invalid;
   }
   path = file;
   return Status::Ok;
}

bool US_GmpReportArchive::pack( const QString& dir, const QString& runDirectory, const QString& archivePath, QString& error )
{
   const QDir      base( dir );
   const QFileInfo root( base.filePath( runDirectory ) );
   if ( !root.isDir() )
   {
      error = "no run directory " + root.filePath() + " to pack";
      return false;
   }

   // Members in name order, each directory before what it holds.
   QStringList  names{ runDirectory };
   QDirIterator walk( root.filePath(), QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                      QDirIterator::Subdirectories );
   while ( walk.hasNext() )
   {
      names << base.relativeFilePath( walk.next() );
   }
   std::sort( names.begin() + 1, names.end() );

   QSaveFile destination( archivePath );
   if ( !destination.open( QIODevice::WriteOnly ) )
   {
      error = QFileInfo( archivePath ).isDir() ? "cannot write " + archivePath
                                               : "cannot write the report archive: " + destination.errorString();
      return false;
   }
   WriteArchive a( archive_write_new(), archive_write_free );
   archive_write_set_format_gnutar( a.get() );
   archive_write_add_filter_none( a.get() );
   if ( archive_write_open( a.get(), &destination, nullptr, writeBlock, nullptr ) != ARCHIVE_OK )
   {
      error = QString( "cannot write the report archive: " ) + archive_error_string( a.get() );
      return false;
   }

   std::unique_ptr<struct archive_entry, void ( * )( struct archive_entry* )> entry( archive_entry_new(), archive_entry_free );
   for ( const QString& name : names )
   {
      const QFileInfo info( base.filePath( name ) );
      if ( info.isSymLink() || ( !info.isDir() && !info.isFile() ) )
      {
         error = "cannot pack " + name + ": not a regular file or directory";
         return false;
      }
      archive_entry_clear( entry.get() );
      const QByteArray utf8 = ( info.isDir() ? name + '/' : name ).toUtf8();
      // GNU tar writes raw pathname bytes. The UTF-8-only setter can leave
      // the native pathname empty with older libarchive writers.
      archive_entry_copy_pathname( entry.get(), utf8.constData() );
      archive_entry_set_filetype( entry.get(), info.isDir() ? AE_IFDIR : AE_IFREG );
      archive_entry_set_perm( entry.get(), info.isDir() ? 0755 : 0644 );
      archive_entry_set_mtime( entry.get(), info.lastModified().toSecsSinceEpoch(), 0 );
      archive_entry_set_size( entry.get(), info.isDir() ? 0 : info.size() );
      if ( archive_write_header( a.get(), entry.get() ) != ARCHIVE_OK )
      {
         error = QString( "cannot write the report archive: " ) + archive_error_string( a.get() );
         return false;
      }
      if ( info.isFile() )
      {
         QFile in( info.filePath() );
         if ( !in.open( QIODevice::ReadOnly ) )
         {
            error = "cannot read " + info.filePath() + ": " + in.errorString();
            return false;
         }
         const QByteArray bytes = in.readAll();
         if ( bytes.size() != info.size() ||
              archive_write_data( a.get(), bytes.constData(), size_t( bytes.size() ) ) != la_ssize_t( bytes.size() ) )
         {
            error = "cannot pack " + info.filePath();
            return false;
         }
      }
   }
   if ( archive_write_close( a.get() ) != ARCHIVE_OK )
   {
      error = QString( "cannot write the report archive: " ) + archive_error_string( a.get() );
      return false;
   }
   if ( !destination.commit() )
   {
      error = "cannot write the report archive: " + destination.errorString();
      return false;
   }
   return true;
}
