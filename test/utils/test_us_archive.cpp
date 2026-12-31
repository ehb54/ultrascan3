//! \file test_us_archive.cpp
// US_Archive::gzip() writes one complete gzip member and nothing after it;
// the output is decoded here without libarchive.
// US_Archive::compress() fails, names the archive and leaves no partial archive
// when the archive cannot be written completely.
// It also fails on a source file it cannot read completely.
// US_Archive::extract() leaves the files it writes readable, fails on a damaged
// archive or a file it cannot write completely, and refuses entries that would
// land outside the target folder.

#include "qt_test_base.h"
#include "us_archive.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtEndian>

#ifdef Q_OS_UNIX
#include <csignal>
#include <sys/resource.h>
#endif

namespace
{
// CRC-32 of the gzip trailer (RFC 1952)
quint32 crc32( const QByteArray& data )
{
   quint32 crc = 0xFFFFFFFFu;
   for ( const char byte : data )
   {
      crc ^= static_cast<quint8>( byte );
      for ( int bit = 0; bit < 8; ++bit )
      {
         crc = ( crc >> 1 ) ^ ( ( crc & 1u ) ? 0xEDB88320u : 0u );
      }
   }
   return ~crc;
}

// Adler-32 of the zlib trailer (RFC 1950)
quint32 adler32( const QByteArray& data )
{
   quint32 low  = 1;
   quint32 high = 0;
   for ( const char byte : data )
   {
      low  = ( low + static_cast<quint8>( byte ) ) % 65521u;
      high = ( high + low ) % 65521u;
   }
   return ( high << 16 ) | low;
}

QByteArray bigEndian( quint32 value )
{
   QByteArray bytes( 4, '\0' );
   qToBigEndian( value, bytes.data() );
   return bytes;
}

quint32 littleEndianAt( const QByteArray& bytes, int offset )
{
   return qFromLittleEndian<quint32>( bytes.constData() + offset );
}

//! Checks that gz is exactly one gzip member holding expected.
//! The trailer is read from the end of the file, so any bytes after the member fail.
void expectGzipOf( const QByteArray& gz, const QByteArray& expected )
{
   ASSERT_GE( gz.size(), 18 );
   EXPECT_EQ( gz.left( 3 ).toHex().toStdString(), "1f8b08" );
   ASSERT_EQ( gz.at( 3 ), '\0' ) << "header has optional fields";
   EXPECT_EQ( littleEndianAt( gz, 4 ), 0u ) << "header has a timestamp";

   const int trailer = static_cast<int>( gz.size() ) - 8;
   EXPECT_EQ( littleEndianAt( gz, trailer ), crc32( expected ) );
   EXPECT_EQ( littleEndianAt( gz, trailer + 4 ), static_cast<quint32>( expected.size() ) );

   // qUncompress reads a length and a zlib stream, so wrap the deflate data as one
   const QByteArray deflated = gz.mid( 10, trailer - 10 );
   const QByteArray zlib     = bigEndian( static_cast<quint32>( expected.size() ) ) + QByteArray::fromHex( "789c" ) + deflated +
                           bigEndian( adler32( expected ) );
   EXPECT_EQ( qUncompress( zlib ), expected );
}

QByteArray svgLike( int lines )
{
   // The SVG namespace is an identifier defined with http
   QByteArray data( "<svg xmlns=\"http://www.w3.org/2000/svg\">\n" );
   for ( int ii = 0; ii < lines; ++ii )
   {
      data += "<path d=\"M" + QByteArray::number( ii * 7919 % 10007 ) + " " + QByteArray::number( ii ) + "\"/>\n";
   }
   return data + "</svg>\n";
}

//! One ustar entry (POSIX.1-1988): a 512-byte header, then the data padded to 512 bytes.
//! Names over 100 bytes are split at a '/' into the 155-byte prefix field.
QByteArray ustarEntry( const QByteArray& name, const QByteArray& data, char type = '0' )
{
   QByteArray header( 512, '\0' );
   auto       put = [&header]( int offset, const QByteArray& value ) { header.replace( offset, value.size(), value ); };
   if ( name.size() <= 100 )
   {
      put( 0, name );
   }
   else
   {
      const int split = name.lastIndexOf( '/', 155 );
      put( 345, name.left( split ) );
      put( 0, name.mid( split + 1 ) );
   }
   put( 100, "0000644" );
   put( 108, "0000000" );
   put( 116, "0000000" );
   put( 124, QByteArray::number( data.size(), 8 ).rightJustified( 11, '0' ) );
   put( 136, "00000000000" );
   put( 156, QByteArray( 1, type ) );
   put( 257, QByteArray( "ustar", 6 ) );
   put( 263, "00" );
   // The checksum is the byte sum of the header with its own field read as spaces
   put( 148, "        " );
   int sum = 0;
   for ( const char byte : header )
   {
      sum += static_cast<quint8>( byte );
   }
   put( 148, QByteArray::number( sum, 8 ).rightJustified( 6, '0' ) + QByteArray( 1, '\0' ) + " " );
   return header + data + QByteArray( ( 512 - data.size() % 512 ) % 512, '\0' );
}

//! A complete tar file: the entries, then two zero blocks marking the end
QByteArray tarOf( const QByteArray& entries )
{
   return entries + QByteArray( 1024, '\0' );
}

//! Bytes that deflate cannot shrink much, so a cut gzip stream ends inside them
QByteArray noisy( int size )
{
   QByteArray data( size, '\0' );
   quint32    state = 12345u;
   for ( char& byte : data )
   {
      state = state * 1103515245u + 12345u;
      byte  = static_cast<char>( state >> 24 );
   }
   return data;
}
} // namespace

class TestUSArchive : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_TRUE( dir.isValid() );
      }

      QString path( const QString& name ) const
      {
         return dir.filePath( name );
      }

      static void write( const QString& name, const QByteArray& data )
      {
         QFile file( name );
         ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
         ASSERT_EQ( file.write( data ), data.size() );
      }

      static QByteArray read( const QString& name )
      {
         QFile file( name );
         return file.open( QIODevice::ReadOnly ) ? file.readAll() : QByteArray();
      }

      QTemporaryDir dir;
      US_Archive    archive;
};

class TestUSArchiveGzip : public TestUSArchive
{
};

class TestUSArchiveExtract : public TestUSArchive
{
   protected:
      //! Archives job.xml holding data and returns the archive's path
      QString archiveOf( const QByteArray& data )
      {
         QDir().mkpath( path( "source" ) );
         write( path( "source/job.xml" ), data );
         QString tar = path( "job.tar" );
         EXPECT_TRUE( archive.compress( { path( "source/job.xml" ) }, tar ) ) << qPrintable( archive.getError() );
         return tar;
      }

      static bool ownerCanReadAndWrite( const QString& name )
      {
         const QFileDevice::Permissions needed = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
         return ( QFile::permissions( name ) & needed ) == needed;
      }
};

class TestUSArchiveCompress : public TestUSArchive
{
   protected:
      void SetUp() override
      {
         TestUSArchive::SetUp();
         QDir().mkpath( path( "source" ) );
         write( path( "source/job.bin" ), noisy( 1 << 16 ) );
      }
};

#ifdef Q_OS_UNIX
// The process's file size limit stops the archive partway through the data,
// as a full disk would. The 64 KiB of noise cannot fit under the 16 KiB limit.
TEST_F( TestUSArchiveCompress, ShortWriteFailsAndRemovesThePartialArchive )
{
   QString       tar = path( "job.tar" );

   struct rlimit saved;
   ASSERT_EQ( getrlimit( RLIMIT_FSIZE, &saved ), 0 );
   void ( *savedHandler )( int ) = signal( SIGXFSZ, SIG_IGN ); // EFBIG instead of the signal
   struct rlimit limited         = saved;
   limited.rlim_cur              = 16384;
   ASSERT_EQ( setrlimit( RLIMIT_FSIZE, &limited ), 0 );
   const bool ok = archive.compress( { path( "source/job.bin" ) }, tar );
   setrlimit( RLIMIT_FSIZE, &saved );
   signal( SIGXFSZ, savedHandler );

   EXPECT_FALSE( ok );
   EXPECT_TRUE( archive.getError().contains( tar ) ) << qPrintable( archive.getError() );
   EXPECT_FALSE( QFile::exists( tar ) );
}

// The same archive, compressed, also fails: the gzip filter passes on the write error
TEST_F( TestUSArchiveCompress, ShortWriteOfACompressedArchiveFails )
{
   QString       tgz = path( "job.tar.gz" );

   struct rlimit saved;
   ASSERT_EQ( getrlimit( RLIMIT_FSIZE, &saved ), 0 );
   void ( *savedHandler )( int ) = signal( SIGXFSZ, SIG_IGN );
   struct rlimit limited         = saved;
   limited.rlim_cur              = 16384;
   ASSERT_EQ( setrlimit( RLIMIT_FSIZE, &limited ), 0 );
   const bool ok = archive.compress( { path( "source/job.bin" ) }, tgz );
   setrlimit( RLIMIT_FSIZE, &saved );
   signal( SIGXFSZ, savedHandler );

   EXPECT_FALSE( ok );
   EXPECT_TRUE( archive.getError().contains( tgz ) ) << qPrintable( archive.getError() );
   EXPECT_FALSE( QFile::exists( tgz ) );
}
#endif

// A link named job.tar leads to /dev/full, where every write fails with ENOSPC.
// The small archive is buffered until close, so the failure shows only there.
// The device is not a regular file, so it is left in place.
TEST_F( TestUSArchiveCompress, WriteToAFullDeviceFails )
{
   if ( !QFileInfo::exists( "/dev/full" ) )
   {
      GTEST_SKIP() << "no /dev/full on this system";
   }
   write( path( "source/small.txt" ), "small" );
   QString tar = path( "job.tar" );
   ASSERT_TRUE( QFile::link( "/dev/full", tar ) );

   EXPECT_FALSE( archive.compress( { path( "source/small.txt" ) }, tar ) );

   EXPECT_TRUE( archive.getError().contains( tar ) ) << qPrintable( archive.getError() );
   EXPECT_TRUE( QFileInfo::exists( "/dev/full" ) );
}

// The process's own memory opens as a regular file, but reading it from the
// start fails with an I/O error, as a damaged disk would.
TEST_F( TestUSArchiveCompress, ASourceThatCannotBeReadFailsAndRemovesTheArchive )
{
   const QString unreadable = "/proc/self/mem";
   if ( !QFileInfo( unreadable ).isFile() )
   {
      GTEST_SKIP() << "no /proc/self/mem on this system";
   }
   QString tar = path( "job.tar" );

   EXPECT_FALSE( archive.compress( { path( "source/job.bin" ), unreadable }, tar ) );

   EXPECT_TRUE( archive.getError().contains( unreadable ) ) << qPrintable( archive.getError() );
   EXPECT_FALSE( QFile::exists( tar ) );
}

TEST_F( TestUSArchiveCompress, TargetInAMissingFolderFails )
{
   QString tar = path( "no-such-folder/job.tar" );

   EXPECT_FALSE( archive.compress( { path( "source/job.bin" ) }, tar ) );

   EXPECT_TRUE( archive.getError().contains( tar ) ) << qPrintable( archive.getError() );
   EXPECT_FALSE( QFile::exists( tar ) );
}

TEST_F( TestUSArchiveCompress, TargetInAReadOnlyFolderFails )
{
   QDir().mkpath( path( "locked" ) );
   ASSERT_TRUE( QFile::setPermissions( path( "locked" ), QFileDevice::ReadOwner | QFileDevice::ExeOwner ) );
   {
      // An administrator writes through the permissions; then there is nothing to test
      QFile probe( path( "locked/probe" ) );
      if ( probe.open( QIODevice::WriteOnly ) )
      {
         probe.close();
         probe.remove();
         QFile::setPermissions( path( "locked" ), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner );
         GTEST_SKIP() << "folder permissions are not enforced for this user";
      }
   }
   QString    tar = path( "locked/job.tar" );

   const bool ok = archive.compress( { path( "source/job.bin" ) }, tar );
   QFile::setPermissions( path( "locked" ), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner );

   EXPECT_FALSE( ok );
   EXPECT_TRUE( archive.getError().contains( tar ) ) << qPrintable( archive.getError() );
   EXPECT_FALSE( QFile::exists( tar ) );
}

// The archive written under no limit holds the whole file, so the failures above come from the limit alone
TEST_F( TestUSArchiveCompress, CompleteWriteSucceeds )
{
   QString tar = path( "job.tar" );

   ASSERT_TRUE( archive.compress( { path( "source/job.bin" ) }, tar ) ) << qPrintable( archive.getError() );
   ASSERT_TRUE( archive.extract( tar, path( "out" ) ) ) << qPrintable( archive.getError() );

   EXPECT_TRUE( archive.getError().isEmpty() );
   EXPECT_EQ( read( path( "out/job.bin" ) ), noisy( 1 << 16 ) );
}

TEST_F( TestUSArchiveGzip, CompressesAndKeepsTheSource )
{
   const QByteArray data = svgLike( 50 );
   write( path( "plot.svg" ), data );

   ASSERT_TRUE( archive.gzip( path( "plot.svg" ), path( "plot.svgz" ) ) ) << qPrintable( archive.getError() );

   expectGzipOf( read( path( "plot.svgz" ) ), data );
   EXPECT_EQ( read( path( "plot.svg" ) ), data );
   EXPECT_TRUE( archive.getError().isEmpty() );
}

TEST_F( TestUSArchiveGzip, CompressesDataLargerThanTheReadBuffer )
{
   const QByteArray data = svgLike( 20000 );
   ASSERT_GT( data.size(), 4 * 65536 );
   write( path( "plot.svg" ), data );

   ASSERT_TRUE( archive.gzip( path( "plot.svg" ), path( "plot.svgz" ) ) ) << qPrintable( archive.getError() );

   const QByteArray gz = read( path( "plot.svgz" ) );
   expectGzipOf( gz, data );
   EXPECT_LT( gz.size(), data.size() / 2 );
}

TEST_F( TestUSArchiveGzip, CompressesAnEmptyFile )
{
   write( path( "empty.svg" ), QByteArray() );

   ASSERT_TRUE( archive.gzip( path( "empty.svg" ), path( "empty.svgz" ) ) ) << qPrintable( archive.getError() );

   expectGzipOf( read( path( "empty.svgz" ) ), QByteArray() );
}

TEST_F( TestUSArchiveGzip, ReplacesALongerExistingFile )
{
   const QByteArray data = svgLike( 5 );
   write( path( "plot.svg" ), data );
   write( path( "plot.svgz" ), QByteArray( 100000, 'x' ) );

   ASSERT_TRUE( archive.gzip( path( "plot.svg" ), path( "plot.svgz" ) ) ) << qPrintable( archive.getError() );

   expectGzipOf( read( path( "plot.svgz" ) ), data );
}

TEST_F( TestUSArchiveGzip, HandlesPathsOutsideLatin1 )
{
   const QString    folder = path( QString::fromUtf8( "\xce\xb1\xce\xb2 \xe6\xbc\xa2" ) );
   const QByteArray data   = svgLike( 5 );
   ASSERT_TRUE( QDir().mkpath( folder ) );
   write( folder + "/plot.svg", data );

   ASSERT_TRUE( archive.gzip( folder + "/plot.svg", folder + "/plot.svgz" ) ) << qPrintable( archive.getError() );

   expectGzipOf( read( folder + "/plot.svgz" ), data );
}

TEST_F( TestUSArchiveGzip, MissingSourceLeavesTheTargetAlone )
{
   write( path( "plot.svgz" ), "existing" );

   EXPECT_FALSE( archive.gzip( path( "missing.svg" ), path( "plot.svgz" ) ) );

   EXPECT_TRUE( archive.getError().contains( "missing.svg" ) ) << qPrintable( archive.getError() );
   EXPECT_EQ( read( path( "plot.svgz" ) ), QByteArray( "existing" ) );
}

TEST_F( TestUSArchiveGzip, UnwritableTargetFails )
{
   write( path( "plot.svg" ), svgLike( 5 ) );
   const QString target = path( "no-such-folder/plot.svgz" );

   EXPECT_FALSE( archive.gzip( path( "plot.svg" ), target ) );

   EXPECT_TRUE( archive.getError().contains( "no-such-folder" ) ) << qPrintable( archive.getError() );
   EXPECT_FALSE( QFile::exists( target ) );
}

TEST_F( TestUSArchiveGzip, ErrorIsClearedByTheNextSuccess )
{
   write( path( "plot.svg" ), svgLike( 5 ) );
   ASSERT_FALSE( archive.gzip( path( "missing.svg" ), path( "plot.svgz" ) ) );

   ASSERT_TRUE( archive.gzip( path( "plot.svg" ), path( "plot.svgz" ) ) );

   EXPECT_TRUE( archive.getError().isEmpty() );
}

TEST_F( TestUSArchiveGzip, LevelSetsTheCompression )
{
   const QByteArray data = svgLike( 2000 );
   write( path( "plot.svg" ), data );

   ASSERT_TRUE( archive.gzip( path( "plot.svg" ), path( "stored.svgz" ), 0 ) ) << qPrintable( archive.getError() );
   ASSERT_TRUE( archive.gzip( path( "plot.svg" ), path( "fast.svgz" ), 1 ) ) << qPrintable( archive.getError() );
   ASSERT_TRUE( archive.gzip( path( "plot.svg" ), path( "best.svgz" ), 9 ) ) << qPrintable( archive.getError() );
   ASSERT_TRUE( archive.gzip( path( "plot.svg" ), path( "plot.svgz" ) ) ) << qPrintable( archive.getError() );

   const QByteArray stored = read( path( "stored.svgz" ) );
   const QByteArray best   = read( path( "best.svgz" ) );
   expectGzipOf( stored, data );
   expectGzipOf( read( path( "fast.svgz" ) ), data );
   expectGzipOf( best, data );
   EXPECT_GT( stored.size(), data.size() );
   EXPECT_LT( best.size(), read( path( "fast.svgz" ) ).size() );
   EXPECT_EQ( read( path( "plot.svgz" ) ), best );
}

TEST_F( TestUSArchiveGzip, LevelOutOfRangeFails )
{
   write( path( "plot.svg" ), svgLike( 5 ) );

   for ( const int level : { -1, 10 } )
   {
      EXPECT_FALSE( archive.gzip( path( "plot.svg" ), path( "plot.svgz" ), level ) ) << level;
      EXPECT_FALSE( archive.getError().isEmpty() ) << level;
      EXPECT_FALSE( QFile::exists( path( "plot.svgz" ) ) ) << level;
   }
}

TEST_F( TestUSArchiveExtract, FirstExtractionIsReadable )
{
   const QString tar = archiveOf( "new" );

   ASSERT_TRUE( archive.extract( tar, path( "out" ) ) ) << qPrintable( archive.getError() );

   EXPECT_EQ( read( path( "out/job.xml" ) ), QByteArray( "new" ) );
   EXPECT_TRUE( ownerCanReadAndWrite( path( "out/job.xml" ) ) );
}

TEST_F( TestUSArchiveExtract, RepeatedExtractionIsReadable )
{
   const QString tar = archiveOf( "new" );
   ASSERT_TRUE( archive.extract( tar, path( "out" ) ) ) << qPrintable( archive.getError() );
   const QFileDevice::Permissions first = QFile::permissions( path( "out/job.xml" ) );

   ASSERT_TRUE( archive.extract( tar, path( "out" ) ) ) << qPrintable( archive.getError() );

   EXPECT_EQ( read( path( "out/job.xml" ) ), QByteArray( "new" ) );
   EXPECT_EQ( QFile::permissions( path( "out/job.xml" ) ), first );
}

TEST_F( TestUSArchiveExtract, ReplacesFilesTheOwnerCannotReadOrWrite )
{
   const QString tar = archiveOf( "new" );
   QDir().mkpath( path( "out" ) );

   for ( const QFileDevice::Permission only : { QFileDevice::ReadOwner, QFileDevice::WriteOwner } )
   {
      const QString name = path( "out/job.xml" );
      write( name, "something longer" );
      ASSERT_TRUE( QFile::setPermissions( name, only ) );

      ASSERT_TRUE( archive.extract( tar, path( "out" ) ) ) << qPrintable( archive.getError() );

      EXPECT_TRUE( ownerCanReadAndWrite( name ) ) << only;
      EXPECT_EQ( read( name ), QByteArray( "new" ) ) << only;
   }
}

// A folder is stored with its own name and every nested folder in each entry path, so
// extraction rebuilds the same tree.
TEST_F( TestUSArchiveExtract, CompressedFolderKeepsNestedRelativePaths )
{
   ASSERT_TRUE( QDir().mkpath( path( "source/a/b" ) ) );
   write( path( "source/a/b/c.txt" ), "deep" );
   write( path( "source/a/top.txt" ), "top" );
   QString tar = path( "tree.tar" );
   ASSERT_TRUE( archive.compress( { path( "source/a" ) }, tar ) ) << qPrintable( archive.getError() );

   QStringList extracted;
   ASSERT_TRUE( archive.extract( tar, path( "out" ), &extracted ) ) << qPrintable( archive.getError() );

   EXPECT_EQ( read( path( "out/a/b/c.txt" ) ), QByteArray( "deep" ) );
   EXPECT_EQ( read( path( "out/a/top.txt" ) ), QByteArray( "top" ) );
   EXPECT_FALSE( QFile::exists( path( "out/c.txt" ) ) );
   EXPECT_FALSE( QFile::exists( path( "out/a/c.txt" ) ) );
   for ( QString& name : extracted )
   {
      name = QDir::cleanPath( name );
   }
   extracted.sort();
   QStringList expected = { QDir::cleanPath( path( "out/a/b/c.txt" ) ), QDir::cleanPath( path( "out/a/top.txt" ) ) };
   expected.sort();
   EXPECT_EQ( expected, extracted );
}

// A tar file cut short inside an entry's data fails, names the entry, and leaves no partial file
TEST_F( TestUSArchiveExtract, TruncatedTarFails )
{
   write( path( "cut.tar" ), tarOf( ustarEntry( "a.txt", QByteArray( 4096, 'x' ) ) ).left( 512 + 1000 ) );

   EXPECT_FALSE( archive.extract( path( "cut.tar" ), path( "out" ) ) );

   EXPECT_TRUE( archive.getError().contains( "a.txt" ) ) << qPrintable( archive.getError() );
   EXPECT_FALSE( QFile::exists( path( "out/a.txt" ) ) );
}

// A file already at the target keeps its content and permissions when the archive is cut
// inside the entry that would replace it, and nothing else is left in the folder
TEST_F( TestUSArchiveExtract, TarCutInsideAnEntryKeepsTheExistingFile )
{
   write( path( "cut.tar" ), tarOf( ustarEntry( "a.txt", QByteArray( 4096, 'x' ) ) ).left( 512 + 1000 ) );
   QDir().mkpath( path( "out" ) );
   const QString name = path( "out/a.txt" );

   for ( const QFileDevice::Permissions permissions :
         { QFileDevice::ReadOwner | QFileDevice::WriteOwner, QFileDevice::Permissions( QFileDevice::ReadOwner ) } )
   {
      SCOPED_TRACE( static_cast<int>( permissions ) );
      QFile::remove( name );
      write( name, "old good content" );
      ASSERT_TRUE( QFile::setPermissions( name, permissions ) );
      const QFileDevice::Permissions before = QFile::permissions( name );

      EXPECT_FALSE( archive.extract( path( "cut.tar" ), path( "out" ) ) );

      EXPECT_TRUE( archive.getError().contains( "a.txt" ) ) << qPrintable( archive.getError() );
      EXPECT_EQ( read( name ), QByteArray( "old good content" ) );
      EXPECT_EQ( QFile::permissions( name ), before );
      EXPECT_EQ( QDir( path( "out" ) ).entryList( QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot ),
                 QStringList( "a.txt" ) );
   }
}

// A complete archive replaces a file already at the target and leaves nothing else in the folder
TEST_F( TestUSArchiveExtract, CompleteTarReplacesTheExistingFile )
{
   write( path( "ok.tar" ), tarOf( ustarEntry( "a.txt", QByteArray( 4096, 'x' ) ) ) );
   QDir().mkpath( path( "out" ) );
   const QString name = path( "out/a.txt" );

   // A read-only target is replaced too, and is readable and writable afterwards
   for ( const QFileDevice::Permissions permissions :
         { QFileDevice::ReadOwner | QFileDevice::WriteOwner, QFileDevice::Permissions( QFileDevice::ReadOwner ) } )
   {
      SCOPED_TRACE( static_cast<int>( permissions ) );
      QFile::remove( name );
      write( name, "old good content" );
      ASSERT_TRUE( QFile::setPermissions( name, permissions ) );

      ASSERT_TRUE( archive.extract( path( "ok.tar" ), path( "out" ) ) ) << qPrintable( archive.getError() );

      EXPECT_EQ( read( name ), QByteArray( 4096, 'x' ) );
      EXPECT_TRUE( QFile::permissions( name ).testFlag( QFileDevice::ReadOwner ) );
      EXPECT_TRUE( QFile::permissions( name ).testFlag( QFileDevice::WriteOwner ) );
      EXPECT_EQ( QDir( path( "out" ) ).entryList( QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot ),
                 QStringList( "a.txt" ) );
   }
}

// A tar file cut inside the second entry's header fails after extracting the first
TEST_F( TestUSArchiveExtract, TarCutInsideAHeaderFails )
{
   const QByteArray first = ustarEntry( "a.txt", "complete" );
   write( path( "cut.tar" ), tarOf( first + ustarEntry( "b.txt", "lost" ) ).left( first.size() + 100 ) );

   EXPECT_FALSE( archive.extract( path( "cut.tar" ), path( "out" ) ) );

   EXPECT_FALSE( archive.getError().isEmpty() );
   EXPECT_FALSE( QFile::exists( path( "out/b.txt" ) ) );
}

TEST_F( TestUSArchiveExtract, TruncatedTarGzFails )
{
   QDir().mkpath( path( "source" ) );
   write( path( "source/job.bin" ), noisy( 64 * 1024 ) );
   QString tgz = path( "job.tar.gz" );
   ASSERT_TRUE( archive.compress( { path( "source/job.bin" ) }, tgz ) ) << qPrintable( archive.getError() );
   const QByteArray whole = read( tgz );
   ASSERT_GT( whole.size(), 32 * 1024 );
   write( tgz, whole.left( whole.size() / 2 ) );

   EXPECT_FALSE( archive.extract( tgz, path( "out" ) ) );

   EXPECT_FALSE( archive.getError().isEmpty() );
   EXPECT_FALSE( QFile::exists( path( "out/job.bin" ) ) );
}

TEST_F( TestUSArchiveExtract, EntryClimbingOutOfTheTargetIsRefused )
{
   write( path( "evil.tar" ), tarOf( ustarEntry( "../escaped.txt", "outside" ) ) );

   EXPECT_FALSE( archive.extract( path( "evil.tar" ), path( "out" ) ) );

   EXPECT_TRUE( archive.getError().contains( "../escaped.txt" ) ) << qPrintable( archive.getError() );
   EXPECT_FALSE( QFile::exists( path( "escaped.txt" ) ) );
}

TEST_F( TestUSArchiveExtract, NestedEntryClimbingOutOfTheTargetIsRefused )
{
   write( path( "evil.tar" ), tarOf( ustarEntry( "a/../../escaped.txt", "outside" ) ) );

   EXPECT_FALSE( archive.extract( path( "evil.tar" ), path( "out" ) ) );

   EXPECT_FALSE( QFile::exists( path( "escaped.txt" ) ) );
}

TEST_F( TestUSArchiveExtract, FolderEntryClimbingOutOfTheTargetIsRefused )
{
   write( path( "evil.tar" ), tarOf( ustarEntry( "../made/", QByteArray(), '5' ) ) );

   EXPECT_FALSE( archive.extract( path( "evil.tar" ), path( "out" ) ) );

   EXPECT_FALSE( QFileInfo::exists( path( "made" ) ) );
}

TEST_F( TestUSArchiveExtract, AbsoluteEntryIsRefused )
{
   const QString outside = QDir::cleanPath( path( "absolute.txt" ) );
   ASSERT_TRUE( QDir::isAbsolutePath( outside ) );
   ASSERT_LE( outside.toUtf8().size(), 255 ) << "too long for a ustar name";
   write( path( "evil.tar" ), tarOf( ustarEntry( outside.toUtf8(), "outside" ) ) );

   EXPECT_FALSE( archive.extract( path( "evil.tar" ), path( "out" ) ) );

   EXPECT_FALSE( QFile::exists( outside ) );
}

// ".." that stays inside the target is an ordinary path
TEST_F( TestUSArchiveExtract, EntryWithDotDotInsideTheTargetIsExtracted )
{
   write( path( "ok.tar" ), tarOf( ustarEntry( "a/../b.txt", "inside" ) ) );

   ASSERT_TRUE( archive.extract( path( "ok.tar" ), path( "out" ) ) ) << qPrintable( archive.getError() );

   EXPECT_EQ( read( path( "out/b.txt" ) ), QByteArray( "inside" ) );
}

#ifdef Q_OS_UNIX
// The process's file size limit stops each file partway, as a full disk would.
// The small file fits the write buffer, so its failure shows only when the
// buffer is flushed; the large one fails while its data is written.
TEST_F( TestUSArchiveExtract, AFileThatCannotBeWrittenFailsAndIsRemoved )
{
   write( path( "small.tar" ), tarOf( ustarEntry( "small.txt", QByteArray( 4096, 's' ) ) ) );
   write( path( "large.tar" ), tarOf( ustarEntry( "large.txt", noisy( 1 << 18 ) ) ) );

   for ( const QString& name : { QString( "small" ), QString( "large" ) } )
   {
      SCOPED_TRACE( qPrintable( name ) );
      struct rlimit saved;
      ASSERT_EQ( getrlimit( RLIMIT_FSIZE, &saved ), 0 );
      void ( *savedHandler )( int ) = signal( SIGXFSZ, SIG_IGN ); // EFBIG instead of the signal
      struct rlimit limited         = saved;
      limited.rlim_cur              = 1000;
      ASSERT_EQ( setrlimit( RLIMIT_FSIZE, &limited ), 0 );
      const bool ok = archive.extract( path( name + ".tar" ), path( "out" ) );
      setrlimit( RLIMIT_FSIZE, &saved );
      signal( SIGXFSZ, savedHandler );

      EXPECT_FALSE( ok );
      EXPECT_TRUE( archive.getError().contains( name + ".txt" ) ) << qPrintable( archive.getError() );
      EXPECT_FALSE( QFile::exists( path( "out/" + name + ".txt" ) ) );
   }
}

// A file already at the target keeps its content when its replacement cannot be written
TEST_F( TestUSArchiveExtract, AFileThatCannotBeWrittenKeepsTheExistingFile )
{
   write( path( "large.tar" ), tarOf( ustarEntry( "large.txt", noisy( 1 << 18 ) ) ) );
   QDir().mkpath( path( "out" ) );
   write( path( "out/large.txt" ), "old good content" );

   struct rlimit saved;
   ASSERT_EQ( getrlimit( RLIMIT_FSIZE, &saved ), 0 );
   void ( *savedHandler )( int ) = signal( SIGXFSZ, SIG_IGN ); // EFBIG instead of the signal
   struct rlimit limited         = saved;
   limited.rlim_cur              = 1000;
   ASSERT_EQ( setrlimit( RLIMIT_FSIZE, &limited ), 0 );
   const bool ok = archive.extract( path( "large.tar" ), path( "out" ) );
   setrlimit( RLIMIT_FSIZE, &saved );
   signal( SIGXFSZ, savedHandler );

   EXPECT_FALSE( ok );
   EXPECT_TRUE( archive.getError().contains( "large.txt" ) ) << qPrintable( archive.getError() );
   EXPECT_EQ( read( path( "out/large.txt" ) ), QByteArray( "old good content" ) );
   EXPECT_EQ( QDir( path( "out" ) ).entryList( QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot ),
              QStringList( "large.txt" ) );
}
#endif

TEST_F( TestUSArchiveExtract, ZeroByteArchiveFails )
{
   write( path( "empty.tar" ), QByteArray() );

   EXPECT_FALSE( archive.extract( path( "empty.tar" ), path( "out" ) ) );

   EXPECT_TRUE( archive.getError().contains( "empty.tar" ) ) << qPrintable( archive.getError() );
}

// The hand-built tar format is read as expected, so the failures above come from the damage alone
TEST_F( TestUSArchiveExtract, HandBuiltTarIsExtracted )
{
   write( path( "ok.tar" ), tarOf( ustarEntry( "a.txt", QByteArray( 4096, 'x' ) ) + ustarEntry( "b.txt", "second" ) ) );

   ASSERT_TRUE( archive.extract( path( "ok.tar" ), path( "out" ) ) ) << qPrintable( archive.getError() );

   EXPECT_EQ( read( path( "out/a.txt" ) ), QByteArray( 4096, 'x' ) );
   EXPECT_EQ( read( path( "out/b.txt" ) ), QByteArray( "second" ) );
}
