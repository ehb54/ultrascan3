//! \file us_archive.cpp
#include "us_archive.h"
#include "archive_entry.h"
#include "archive.h"

#include <QSaveFile>
#include <QScopeGuard>
#include <cerrno>

namespace
{
//! libarchive write callback; client_data is the open QSaveFile
la_ssize_t write_to_file( struct archive* archive, void* client_data, const void* buffer, size_t length )
{
   auto*        file    = static_cast<QSaveFile*>( client_data );
   const qint64 written = file->write( static_cast<const char*>( buffer ), static_cast<qint64>( length ) );
   if ( written < 0 )
   {
      archive_set_error( archive, EIO, "%s", file->errorString().toUtf8().constData() );
      return -1;
   }
   return static_cast<la_ssize_t>( written );
}
} // namespace

bool US_Archive::extract(const QString& filename, const QString& path, QStringList* file_list) {
   error.clear();
   if ( file_list != nullptr )
   {
      file_list->clear();
   }
    QStringList file_list_in;
    QDir dir;
    QFileInfo fino(filename);
    QString outpath = path.trimmed();
    if (outpath.isEmpty() || outpath.compare(".") == 0) {
        dir.setPath(fino.absolutePath());
    } else if (outpath.startsWith("..")) {
        dir.setPath(fino.absolutePath());
        QString p = dir.absoluteFilePath(outpath);
        dir.setPath(p);
    } else {
        dir.setPath(outpath);
    }
    dir.makeAbsolute();
    if (! dir.mkpath(dir.path())) {
        error = "US_Archive: Error: Could not make the directory: " + dir.path();
        return false;
    }

    struct archive *archive;
    struct archive_entry *entry;

    // Initialize archive object to read
    archive = archive_read_new();
    archive_read_support_format_all(archive);    // Enable support for all formats
    archive_read_support_filter_all(archive);    // Enable support for all compression filters

    // Every entry must resolve to the target folder or a path inside it
    const QString root   = QDir::cleanPath( dir.absolutePath() );
    const QString prefix = root.endsWith( '/' ) ? root : root + '/';

    int result;
    // Open archive file
    result = archive_read_open_filename(archive, filename.toUtf8().constData(), 10240);
    if (result != ARCHIVE_OK) {
        error = QObject::tr("US_Archive: Error: %1: %2").
                arg(archive_error_string(archive), filename);
        archive_read_close(archive);
        archive_read_free(archive);
        return false;
    }

    // An entry that cannot be written completely leaves the target as it was
    auto fail_write = [&]( QSaveFile& file )
    {
       error = QObject::tr( "US_Archive: Error: Failed to write file: %1: %2" ).arg( file.fileName(), file.errorString() );
       file.cancelWriting();
       archive_read_close( archive );
       archive_read_free( archive );
       return false;
    };

    // Loop into the archive file as far as it has files.  ARCHIVE_EOF ends a
    // complete archive; any other stop is an error such as a truncated file.
    while ( ( result = archive_read_next_header( archive, &entry ) ) == ARCHIVE_OK || result == ARCHIVE_WARN )
    {
       // Get the relative path of entry
       QString       entry_path  = QObject::tr( "%1" ).arg( archive_entry_pathname( entry ) );
       const QString target_path = QDir::cleanPath( dir.absoluteFilePath( entry_path ) );
       // An absolute name or one that climbs out with ".." is refused, so
       // nothing is written outside the target folder
       if ( target_path != root && !target_path.startsWith( prefix ) )
       {
          error = "US_Archive: Error: Entry is outside the target folder: " + entry_path;
          archive_read_close( archive );
          archive_read_free( archive );
          return false;
       }
       QFileInfo target( target_path );

       // mode_t entry_type = archive_entry_mode(entry);
       // entry_type = entry_type & AE_IFMT;
       auto      entry_type = archive_entry_filetype( entry );
       //If the entry is a directory, make its absolute path
       //If the entry is a file, make its parent's absolute path
       if ( entry_type == AE_IFDIR )
       {
          if ( !dir.mkpath( target.absoluteFilePath() ) )
          {
             error = "US_Archive: Error: Failed to make path: " + target.absoluteFilePath();
             archive_read_close( archive );
             archive_read_free( archive );
             return false;
          }
          // emit itemExtracted(entry_path, target.absoluteFilePath());
       }
       else if ( entry_type == AE_IFREG )
       {
          if ( !dir.mkpath( target.absolutePath() ) )
          {
             error = "US_Archive: Error: Failed to make path: " + target.absolutePath();
             archive_read_close( archive );
             archive_read_free( archive );
             return false;
          }

          // The entry is written to a temporary file that replaces the target on commit
          QSaveFile                      file( target.absoluteFilePath() );
          const bool                     existed  = target.exists();
          // The user flags say what this process may do, which for root is more than the owner's rights
          const QFileDevice::Permissions previous = ( existed ? target.permissions() : QFileDevice::Permissions() ) &
                                                    ~( QFileDevice::ReadUser | QFileDevice::WriteUser | QFileDevice::ExeUser );
          // QSaveFile refuses to open, and Windows to replace, an existing file the owner cannot write
          const bool relaxed = existed && !previous.testFlag( QFileDevice::WriteOwner );
          if ( relaxed )
          {
             QFile::setPermissions( target.absoluteFilePath(), previous | QFileDevice::WriteOwner );
          }
          // A target that is not replaced gets its permissions back
          auto restore = qScopeGuard(
             [&]
             {
                if ( relaxed )
                {
                   QFile::setPermissions( target.absoluteFilePath(), previous );
                }
             } );
          const bool opened = file.open( QIODevice::WriteOnly );
          if ( opened )
          {
             // A replaced file keeps its permissions and is readable and writable afterwards
             if ( existed )
             {
                file.setPermissions( previous | QFileDevice::ReadOwner | QFileDevice::WriteOwner );
             }
             const void* buff;
             size_t      size;
             int64_t     offset;
             //Read data blocks with a buffer to write them in a file
             while ( ( result = archive_read_data_block( archive, &buff, &size, &offset ) ) == ARCHIVE_OK ||
                     result == ARCHIVE_WARN )
             {
                if ( file.write( static_cast<const char*>( buff ), static_cast<qint64>( size ) ) != static_cast<qint64>( size ) )
                {
                   return fail_write( file );
                }
             }
             // Small entries are written only here, so a full disk shows only here
             if ( !file.flush() )
             {
                return fail_write( file );
             }
             // Any result other than ARCHIVE_EOF leaves the target as it was
             if ( result != ARCHIVE_EOF )
             {
                error = QObject::tr( "US_Archive: Error: Failed to read %1 from %2: %3" )
                           .arg( entry_path, filename, QString::fromUtf8( archive_error_string( archive ) ) );
                file.cancelWriting();
                archive_read_close( archive );
                archive_read_free( archive );
                return false;
             }
             if ( !file.commit() )
             {
                return fail_write( file );
             }
             restore.dismiss();
             emit itemExtracted( entry_path, target.absoluteFilePath() );
             file_list_in << target.absoluteFilePath();
          }
          else
          {
             error = QObject::tr( "US_Archive: Error: Failed to open file: %1: %2" )
                        .arg( target.absoluteFilePath(), file.errorString() );
             archive_read_close( archive );
             archive_read_free( archive );
             return false;
          }
       }
       // Skip the current entry data blocks
       archive_read_data_skip( archive );
    }

    if ( result != ARCHIVE_EOF )
    {
       error = QObject::tr( "US_Archive: Error: Failed to read %1: %2" )
                  .arg( filename, QString::fromUtf8( archive_error_string( archive ) ) );
       archive_read_close( archive );
       archive_read_free( archive );
       return false;
    }

    // libarchive reads a zero-byte file as a complete archive without entries
    if ( archive_format( archive ) == ARCHIVE_FORMAT_EMPTY )
    {
       error = QObject::tr( "US_Archive: Error: The archive is an empty file: %1" ).arg( filename );
       archive_read_close( archive );
       archive_read_free( archive );
       return false;
    }

    archive_read_close(archive);
    archive_read_free(archive);
    if ( file_list != nullptr) {
        file_list->append(file_list_in);
    }
    return true;
}

bool US_Archive::compress(const QStringList& list, QString& filename) {
    absolute_paths.clear();
    relative_paths.clear();
    if (list.isEmpty()) {
        error = "US_Archive: Error: Empty list";
        return false;
    }

    struct archive *archive;
    archive = archive_write_new();

    error.clear();
    QFileInfo finfo;
    finfo.setFile(filename);
    QString extention = finfo.completeSuffix();
    QDir dir;
    if (finfo.path().compare(".") == 0 || finfo.path().startsWith("..")) {
        finfo.setFile(list.first());
        finfo.makeAbsolute();
        dir.setPath(finfo.absolutePath());
    } else {
        dir.setPath(finfo.absolutePath());
    }
    dir.makeAbsolute();
    filename = dir.absoluteFilePath(filename);

    // Check archive format
    int result;
    bool flag = true;
    if (extention.compare("tar", Qt::CaseInsensitive) == 0) {
        result = archive_write_set_format_pax_restricted(archive);
    }
    else if (extention.compare("tgz", Qt::CaseInsensitive) == 0) {
        result = archive_write_set_format_pax_restricted(archive);
        if (result == ARCHIVE_OK) result = archive_write_add_filter_gzip(archive);
    }
    else if (extention.compare("tar.gz", Qt::CaseInsensitive) == 0) {
        result = archive_write_set_format_pax_restricted(archive);
        if (result == ARCHIVE_OK) result = archive_write_add_filter_gzip(archive);
    }
    else if (extention.compare("tar.xz", Qt::CaseInsensitive) == 0) {
        result = archive_write_set_format_pax_restricted(archive);
        if (result == ARCHIVE_OK) result = archive_write_add_filter_xz(archive);
    }
    else if (extention.compare("tar.bz2", Qt::CaseInsensitive) == 0) {
        result = archive_write_set_format_pax_restricted(archive);
        if (result == ARCHIVE_OK) result = archive_write_add_filter_bzip2(archive);
    }
    else if (extention.compare("zip", Qt::CaseInsensitive) == 0) {
        result = archive_write_set_format_zip(archive);
    } else {
        error = "US_Archive: Error: File format not supported: " + filename;
        flag = false;
    }

    if (flag && result != ARCHIVE_OK) {
        error = QObject::tr("US_Archive: Error: Failed to initialize archive data structure: %1").arg(archive_error_string(archive));
        flag = false;
    }

    if (! flag) {
        archive_write_free(archive);
        return false;
    }

    // List all files and directories
    for (int ii = 0; ii < list.size(); ii++) {
        finfo.setFile(list.at(ii));
        finfo.makeAbsolute();
        QString absolute = finfo.absoluteFilePath();
        QString relative = finfo.fileName();
        if (! finfo.exists()) {
            error = "US_Archive: Error: item not exist: " + absolute;
            archive_write_free(archive);
            return false;
        }
        if (finfo.isFile()) {
            absolute_paths << absolute;
            relative_paths << relative;
        } else if (finfo.isDir()) {
            list_files(absolute, relative);
        }
    }
    if (absolute_paths.size() == 0) {
        error = "US_Archive: Error: Empty file list";
        archive_write_free(archive);
        return false;
    }

    // Create archive file
    result = archive_write_open_filename(archive, filename.toUtf8().constData());
    if (result != ARCHIVE_OK) {
       error = QObject::tr( "US_Archive: Error: Failed to create archive file: %1: %2" )
                  .arg( filename, QString::fromUtf8( archive_error_string( archive ) ) );
       archive_write_free( archive );
       return false;
    }

    // A failed write leaves an incomplete archive: report it by name and remove it.
    // Only a regular file is removed, so a device target such as /dev/null stays.
    auto fail_write = [&]( const QString& what )
    {
       error = QObject::tr( "US_Archive: Error: Failed to write archive file: %1: %2: %3" )
                  .arg( filename, what, QString::fromUtf8( archive_error_string( archive ) ) );
       archive_write_free( archive );
       if ( QFileInfo( filename ).isFile() )
       {
          QFile::remove( filename );
       }
       return false;
    };

    // Loop to add all files to the archive file
    for (int ii = 0; ii < absolute_paths.size(); ii++) {
        QString absolute = absolute_paths.at(ii);
        QString relative = relative_paths.at(ii);
        struct archive_entry *entry;
        QFile file(absolute);

        if ( !file.open( QIODevice::ReadOnly ) )
        {
           archive_write_close( archive );
           archive_write_free( archive );
           if ( QFileInfo( filename ).isFile() )
           {
              QFile::remove( filename );
           }
           error = "US_Archive: Error: Failed to open file: " + absolute;
           return false;
        }

        // Write the file header
        const qint64 file_size    = file.size();
        QByteArray   file_content = file.readAll();
        // readAll() returns what it got before an error, so check that it got
        // everything: callers delete the originals once they are archived
        if ( file.error() != QFileDevice::NoError || file_content.size() < file_size )
        {
           const QString reason = file.errorString();
           archive_write_close( archive );
           archive_write_free( archive );
           if ( QFileInfo( filename ).isFile() )
           {
              QFile::remove( filename );
           }
           error = QObject::tr( "US_Archive: Error: Failed to read file: %1: %2" ).arg( absolute, reason );
           return false;
        }
        file.close();
        entry = archive_entry_new();
        archive_entry_set_pathname(entry, relative.toUtf8().constData());
        archive_entry_set_size( entry, file_content.size() );
        archive_entry_set_filetype(entry, AE_IFREG);
        archive_entry_set_perm(entry, 0644);
        result = archive_write_header( archive, entry );
        archive_entry_free( entry );
        // ARCHIVE_WARN still writes the entry; anything lower does not.
        if ( result < ARCHIVE_WARN )
        {
           return fail_write( relative );
        }

        // Write the file content
        if ( archive_write_data( archive, file_content.constData(), file_content.size() ) != file_content.size() )
        {
           return fail_write( relative );
        }

        // emit signal
        emit itemAdded(relative, absolute);
    }

    // Closing flushes the buffered last blocks, so a full disk often shows only here.
    result = archive_write_close( archive );
    if ( result < ARCHIVE_WARN )
    {
       return fail_write( QObject::tr( "close" ) );
    }
    archive_write_free(archive);
    return true;
}

bool US_Archive::gzip( const QString& source, const QString& target, int level )
{
   error.clear();

   QFile input( source );
   if ( !input.open( QIODevice::ReadOnly ) )
   {
      error = QObject::tr( "US_Archive: Error: Failed to open file: %1: %2" ).arg( source, input.errorString() );
      return false;
   }

   QSaveFile output( target );
   if ( !output.open( QIODevice::WriteOnly ) )
   {
      error = QObject::tr( "US_Archive: Error: Failed to create file: %1: %2" ).arg( target, output.errorString() );
      return false;
   }

   struct archive*       archive = archive_write_new();
   struct archive_entry* entry   = archive_entry_new();
   archive_entry_set_pathname( entry, "data" );
   archive_entry_set_filetype( entry, AE_IFREG );

   // The raw format has no container.  A last-block size of 1 stops libarchive
   // from padding the output with zeros after the gzip trailer.  Without a
   // timestamp, the same input always gives the same bytes.  libarchive must be
   // built with zlib: otherwise add_filter_gzip returns ARCHIVE_WARN and this fails.
   const QByteArray level_text = QByteArray::number( level );
   bool ok = archive_write_set_format_raw( archive ) == ARCHIVE_OK && archive_write_add_filter_gzip( archive ) == ARCHIVE_OK &&
             archive_write_set_filter_option( archive, "gzip", "compression-level", level_text.constData() ) == ARCHIVE_OK &&
             archive_write_set_filter_option( archive, "gzip", "timestamp", nullptr ) == ARCHIVE_OK &&
             archive_write_set_bytes_in_last_block( archive, 1 ) == ARCHIVE_OK &&
             archive_write_open( archive, &output, nullptr, write_to_file, nullptr ) == ARCHIVE_OK &&
             archive_write_header( archive, entry ) == ARCHIVE_OK;

   QByteArray buffer( 65536, Qt::Uninitialized );
   qint64     count = ok ? input.read( buffer.data(), buffer.size() ) : 0;
   while ( ok && count > 0 )
   {
      ok = archive_write_data( archive, buffer.constData(), static_cast<size_t>( count ) ) == count;
      if ( ok )
      {
         count = input.read( buffer.data(), buffer.size() );
      }
   }
   const bool read_failed = ok && count < 0;

   ok = ok && !read_failed && archive_write_close( archive ) == ARCHIVE_OK;
   if ( read_failed )
   {
      error = QObject::tr( "US_Archive: Error: Failed to read file: %1: %2" ).arg( source, input.errorString() );
   }
   else if ( !ok )
   {
      error = QObject::tr( "US_Archive: Error: Failed to compress file: %1: %2" )
                 .arg( source, QString::fromUtf8( archive_error_string( archive ) ) );
   }

   archive_entry_free( entry );
   archive_write_free( archive );

   // Without a commit, QSaveFile discards what was written
   if ( ok && !output.commit() )
   {
      error = QObject::tr( "US_Archive: Error: Failed to write file: %1: %2" ).arg( target, output.errorString() );
      ok    = false;
   }
   return ok;
}

void US_Archive::list_files(const QString& abs_path, const QString& base_dir) {

    // Loop folders recursively to list all files
    QDir dir(abs_path);
    QDir::Filters filter = QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks;
    QFileInfoList list = dir.entryInfoList(filter);
    foreach (const QFileInfo item, list) {
        QString rel_dir = base_dir + "/" + item.fileName();

        if (item.isDir()) {
            list_files(item.absoluteFilePath(), rel_dir);
        } else {
            absolute_paths << item.absoluteFilePath();
            relative_paths << rel_dir;
        }
    }
}

QString US_Archive::getError() {
    return error;
}
