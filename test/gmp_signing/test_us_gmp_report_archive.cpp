//! \file test_us_gmp_report_archive.cpp
// The report archive.  fixtures/archives holds archives made by GNU tar as
// the desktop reporter's "tar -cvf" makes them, with the primary PDF a
// report viewer serves from each, so the viewer and this library select the
// same file.  Archives GNU tar will not write are made here with libarchive.
#include <gtest/gtest.h>

#include "us_gmp_report_archive.h"

#include <archive.h>
#include <archive_entry.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QPair>
#include <QTemporaryDir>

#ifdef Q_OS_UNIX
#include <csignal>
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace
{
const QString kFixtures = QStringLiteral( GMP_SIGNING_FIXTURE_DIR "/archives" );

using Status = US_GmpReportArchive::Status;

QByteArray contents( const QString& path )
{
   QFile f( path );
   return f.open( QIODevice::ReadOnly ) ? f.readAll() : QByteArray();
}

struct Member
{
      QByteArray name;
      unsigned   type     = AE_IFREG;
      QByteArray data     = "%PDF-1.4\n";
      QByteArray hardlink = QByteArray();
};

//! A tar holding exactly these members.
QString writeTar( const QString& path, const QList<Member>& members )
{
   struct archive* a = archive_write_new();
   archive_write_set_format_pax_restricted( a );
   archive_write_open_filename( a, QFile::encodeName( path ).constData() );
   for ( const Member& m : members )
   {
      struct archive_entry* e = archive_entry_new();
      archive_entry_set_pathname( e, m.name.constData() );
      archive_entry_set_filetype( e, m.type );
      archive_entry_set_perm( e, 0644 );
      if ( !m.hardlink.isEmpty() )
      {
         archive_entry_set_hardlink( e, m.hardlink.constData() );
      }
      const bool hasData = m.type == AE_IFREG && m.hardlink.isEmpty();
      archive_entry_set_size( e, hasData ? m.data.size() : 0 );
      archive_write_header( a, e );
      if ( hasData )
      {
         archive_write_data( a, m.data.constData(), size_t( m.data.size() ) );
      }
      archive_entry_free( e );
   }
   archive_write_close( a );
   archive_write_free( a );
   return path;
}

class US_GmpReportArchiveTest : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         ASSERT_TRUE( work.isValid() );
         ASSERT_TRUE( QDir( work.path() ).mkpath( "out" ) );
      }

      QString out() const
      {
         return work.filePath( "out" );
      }

      //! Unpacks a fixture and selects its primary PDF.
      Status select( const QString& archive, const QString& runName, const QString& pdfName, QString& pdf, QString& error )
      {
         QStringList  members;
         const Status unpacked =
            US_GmpReportArchive::unpack( archive, US_GmpReportArchive::runDirectory( runName ), out(), members, error );
         if ( unpacked != Status::Ok )
         {
            return unpacked;
         }
         return US_GmpReportArchive::primaryPdf( out(), members, runName, pdfName, pdf, error );
      }

      Status unpackOnly( const QString& archive, const QString& runDirectory, QString& error )
      {
         QStringList members;
         return US_GmpReportArchive::unpack( archive, runDirectory, out(), members, error );
      }

      QTemporaryDir work;
};

struct Selected
{
      const char* archive;
      const char* runName;
      const char* pdf;
      const char* expected;
};

// The cases whose primary PDF the viewer serves.
TEST_F( US_GmpReportArchiveTest, SelectsThePrimaryPdfTheViewerServes )
{
   const Selected cases[] = {
      { "standard.tar", "GMP-Run-Alpha", "report_alpha.pdf", "standard.pdf" },
      { "combined.tar", "  Beta   Pair  (combined runs)", "combined_report.pdf", "combined.pdf" },
      { "longname.tar",
        "GMP-Run-With-A-Very-Long-Name-That-Exceeds-The-One-Hundred-Byte-Ustar-Name-Field-2026-11-26-Instrument-Optima-1",
        "long_report.pdf",
        "longname.pdf" },
      { "longname-pax.tar",
        "GMP-Run-With-A-Very-Long-Name-That-Exceeds-The-One-Hundred-Byte-Ustar-Name-Field-2026-11-26-Instrument-Optima-1",
        "long_report.pdf",
        "longname.pdf" },
   };
   for ( const Selected& c : cases )
   {
      SetUp();
      QDir( out() ).removeRecursively();
      QDir().mkpath( out() );
      QString pdf, error;
      ASSERT_EQ( select( kFixtures + "/" + c.archive, c.runName, c.pdf, pdf, error ), Status::Ok )
         << c.archive << ": " << error.toStdString();
      EXPECT_EQ( contents( pdf ), contents( kFixtures + "/expected/" + c.expected ) ) << c.archive;
   }
}

TEST_F( US_GmpReportArchiveTest, NamedPdfMissingIsReported )
{
   QString pdf, error;
   EXPECT_EQ( select( kFixtures + "/missing.tar", "GMP-Run-Missing", "named.pdf", pdf, error ), Status::Missing );
   EXPECT_EQ( error, QString( "the report archive has no member GMP-Run-Missing/named.pdf" ) );
}

TEST_F( US_GmpReportArchiveTest, AListedPdfMustStillBeARegularFileAtSelection )
{
   QString           pdf, error;
   const QStringList members{ "Run/report.pdf" };
   EXPECT_EQ( US_GmpReportArchive::primaryPdf( out(), members, "Run", "report.pdf", pdf, error ), Status::Invalid );
   EXPECT_EQ( error, QString( "report archive member Run/report.pdf is not a regular file" ) );
   EXPECT_TRUE( pdf.isEmpty() );
}

// The viewer refuses these PDFs; signing refuses the whole archive.
TEST_F( US_GmpReportArchiveTest, DuplicateAndLinkedMembersAreRefused )
{
   QString error;
   EXPECT_EQ( unpackOnly( kFixtures + "/duplicate.tar", "GMP-Run-Dup", error ), Status::Invalid );
   EXPECT_TRUE( error.contains( "more than once" ) ) << error.toStdString();
   EXPECT_TRUE( QDir( out() ).isEmpty() );

   EXPECT_EQ( unpackOnly( kFixtures + "/symlink.tar", "GMP-Run-Link", error ), Status::Invalid );
   EXPECT_TRUE( QDir( out() ).isEmpty() );
}

// Signing repacks only the run directory, so a member outside it would be
// dropped; the archive is refused instead.  The viewer serves this one.
TEST_F( US_GmpReportArchiveTest, MembersOutsideTheRunDirectoryAreRefused )
{
   QString error;
   EXPECT_EQ( unpackOnly( kFixtures + "/multi.tar", "GMP-Run-Multi", error ), Status::Invalid );
   EXPECT_TRUE( error.contains( "outside the run directory" ) ) << error.toStdString();
   EXPECT_TRUE( QDir( out() ).isEmpty() );
}

TEST_F( US_GmpReportArchiveTest, UnsafeMembersAreRefusedBeforeAnythingIsWritten )
{
   const QList<QPair<QList<Member>, QString>> archives = {
      { { { "Run/", AE_IFDIR }, { "Run/ok.pdf" }, { "/etc/evil.pdf" } }, "has an absolute name" },
      { { { "Run/ok.pdf" }, { "Run/../evil.pdf" } }, "containing \"..\"" },
      { { { "Run/ok.pdf" }, { "../evil.pdf" } }, "containing \"..\"" },
      { { { "Run/ok.pdf" }, { "Run/link.pdf", AE_IFREG, "", "Run/ok.pdf" } }, "is a hard link" },
      { { { "Run/ok.pdf" }, { "Run/dev", AE_IFCHR } }, "is not a regular file or directory" },
      { { { "Run/ok.pdf" }, { "Run/fifo", AE_IFIFO } }, "is not a regular file or directory" },
      { { { "Run/ok.pdf" }, { "Run/link", AE_IFLNK } }, "is not a regular file or directory" },
      { { { "Run/ok.pdf" }, { "./Run//ok.pdf" } }, "appears more than once" },
   };
   int n = 0;
   for ( const auto& c : archives )
   {
      const QString tar = writeTar( work.filePath( QString( "unsafe%1.tar" ).arg( n++ ) ), c.first );
      QString       error;
      EXPECT_EQ( unpackOnly( tar, "Run", error ), Status::Invalid ) << tar.toStdString();
      EXPECT_TRUE( error.contains( c.second ) ) << error.toStdString();
      EXPECT_TRUE( QDir( out() ).isEmpty() ) << tar.toStdString();
      EXPECT_FALSE( QFile::exists( work.filePath( "evil.pdf" ) ) );
   }
}

TEST_F( US_GmpReportArchiveTest, TruncatedArchiveIsRefused )
{
   QByteArray bytes = contents( kFixtures + "/standard.tar" );
   bytes.truncate( 700 );
   const QString tar = work.filePath( "short.tar" );
   QFile         f( tar );
   ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
   f.write( bytes );
   f.close();
   QString error;
   EXPECT_EQ( unpackOnly( tar, "GMP-Run-Alpha", error ), Status::Invalid );
   EXPECT_TRUE( QDir( out() ).isEmpty() );
}

TEST_F( US_GmpReportArchiveTest, AWorkspaceThatIsNotEmptyIsRefused )
{
   QFile stray( out() + "/stray" );
   ASSERT_TRUE( stray.open( QIODevice::WriteOnly ) );
   stray.close();
   QString error;
   EXPECT_EQ( unpackOnly( kFixtures + "/standard.tar", "GMP-Run-Alpha", error ), Status::Invalid );
}

TEST_F( US_GmpReportArchiveTest, PrimaryPdfMustBeAPdf )
{
   const QString tar = writeTar( work.filePath( "notpdf.tar" ), { { "Run/", AE_IFDIR }, { "Run/r.pdf", AE_IFREG, "<html>" } } );
   QString       pdf, error;
   EXPECT_EQ( select( tar, "Run", "r.pdf", pdf, error ), Status::Invalid );
   EXPECT_TRUE( error.contains( "not a PDF" ) ) << error.toStdString();
}

TEST_F( US_GmpReportArchiveTest, UnsafePdfNamesAreRefused )
{
   QString error;
   for ( const char* name : { "../GMP-Run-Alpha/report_alpha.pdf", "", ".", "..", "a/b.pdf" } )
   {
      EXPECT_TRUE( US_GmpReportArchive::memberPath( "GMP-Run-Alpha", name, error ).isEmpty() ) << name;
   }
   for ( const char* run : { "", "a//b", "a/./b", "../x" } )
   {
      EXPECT_TRUE( US_GmpReportArchive::memberPath( run, "r.pdf", error ).isEmpty() ) << run;
   }
   EXPECT_EQ( US_GmpReportArchive::memberPath( "GMP-Run-Alpha", "report_alpha.pdf", error ),
              QString( "GMP-Run-Alpha/report_alpha.pdf" ) );
}

TEST_F( US_GmpReportArchiveTest, RunDirectoryFollowsTheDesktopRule )
{
   EXPECT_EQ( US_GmpReportArchive::runDirectory( "  Beta   Pair  (combined runs)" ), QString( "Beta Pair" ) );
   EXPECT_EQ( US_GmpReportArchive::runDirectory( "  Spaced Run  " ), QString( "  Spaced Run  " ) );
   EXPECT_EQ( US_GmpReportArchive::runDirectory( "Combined (x)" ), QString( "Combined (x)" ) );
   EXPECT_EQ( US_GmpReportArchive::normalize( "./a//b/" ), QString( "a/b" ) );
   EXPECT_EQ( US_GmpReportArchive::normalize( "/a/./b" ), QString( "/a/b" ) );
}

// A signed run directory packs to an archive that unpacks to the same files.
TEST_F( US_GmpReportArchiveTest, PackedRunDirectoryUnpacksToTheSameFiles )
{
   QStringList members;
   QString     error;
   ASSERT_EQ( US_GmpReportArchive::unpack( kFixtures + "/standard.tar", "GMP-Run-Alpha", out(), members, error ), Status::Ok )
      << error.toStdString();
   QFile sheet( out() + "/GMP-Run-Alpha/eSignatures.pdf" );
   ASSERT_TRUE( sheet.open( QIODevice::WriteOnly ) );
   sheet.write( "%PDF-1.4\nsignatures\n" );
   sheet.close();
   ASSERT_TRUE( QDir( out() ).mkpath( "GMP-Run-Alpha/sub" ) );
   QFile nested( out() + "/GMP-Run-Alpha/sub/plot.png" );
   ASSERT_TRUE( nested.open( QIODevice::WriteOnly ) );
   nested.write( QByteArray( 70000, '\x89' ) );
   nested.close();

   const QString packed = work.filePath( "packed.tar" );
   ASSERT_TRUE( US_GmpReportArchive::pack( out(), "GMP-Run-Alpha", packed, error ) ) << error.toStdString();

   QStringList listed;
   ASSERT_TRUE( US_GmpReportArchive::list( packed, listed, error ) ) << error.toStdString();
   EXPECT_EQ( listed,
              QStringList() << "GMP-Run-Alpha" << "GMP-Run-Alpha/eSignatures.pdf" << "GMP-Run-Alpha/html_string.html"
                            << "GMP-Run-Alpha/report_alpha.pdf" << "GMP-Run-Alpha/sub" << "GMP-Run-Alpha/sub/plot.png" );

   ASSERT_TRUE( QDir( work.path() ).mkpath( "again" ) );
   QStringList again;
   ASSERT_EQ( US_GmpReportArchive::unpack( packed, "GMP-Run-Alpha", work.filePath( "again" ), again, error ), Status::Ok )
      << error.toStdString();
   for ( const QString& m : { "GMP-Run-Alpha/eSignatures.pdf",
                              "GMP-Run-Alpha/html_string.html",
                              "GMP-Run-Alpha/report_alpha.pdf",
                              "GMP-Run-Alpha/sub/plot.png" } )
   {
      EXPECT_EQ( contents( work.filePath( "again/" + m ) ), contents( out() + "/" + m ) ) << m.toStdString();
   }
   EXPECT_FALSE( QFile::exists( packed + ".partial" ) );
}
TEST_F( US_GmpReportArchiveTest, ReportNamesAndContentsSurviveRepacking )
{
   const QString name = QString::fromUtf8( "rôle-Δ.pdf" );
   ASSERT_TRUE( QDir( out() ).mkpath( "Run" ) );
   QFile f( out() + "/Run/" + name );
   ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
   const QByteArray bytes( "%PDF-1.4\nexample" );
   ASSERT_EQ( f.write( bytes ), bytes.size() );
   f.close();
   const QString packed = work.filePath( "run.tar" );
   QString       error, pdf;
   ASSERT_TRUE( US_GmpReportArchive::pack( out(), "Run", packed, error ) ) << error.toStdString();
   QTemporaryDir dest;
   ASSERT_TRUE( dest.isValid() );
   QStringList members;
   ASSERT_EQ( US_GmpReportArchive::unpack( packed, "Run", dest.path(), members, error ), Status::Ok ) << error.toStdString();
   ASSERT_EQ( US_GmpReportArchive::primaryPdf( dest.path(), members, "Run", name, pdf, error ), Status::Ok ) << error.toStdString();
   EXPECT_EQ( contents( pdf ), bytes );
}

TEST_F( US_GmpReportArchiveTest, ArchivesThatCannotBeReadSayWhy )
{
   QStringList   members;
   const QString missing = work.filePath( "missing.tar" );
   QString       error;
   EXPECT_FALSE( US_GmpReportArchive::list( missing, members, error ) );
   EXPECT_TRUE( error.startsWith( "cannot read the report archive: " ) ) << error.toStdString();
   error.clear();
   EXPECT_EQ( unpackOnly( missing, "Run", error ), Status::Invalid );
   EXPECT_TRUE( error.startsWith( "cannot read the report archive: " ) ) << error.toStdString();

   // Cut inside a header and inside a member's data.
   const QByteArray whole = contents( kFixtures + "/standard.tar" );
   for ( const int size : { 700, 1100, 1700 } )
   {
      const QString tar = work.filePath( "short.tar" );
      QFile         f( tar );
      ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
      ASSERT_EQ( f.write( whole.left( size ) ), size );
      f.close();
      error.clear();
      EXPECT_FALSE( US_GmpReportArchive::list( tar, members, error ) ) << size;
      EXPECT_TRUE( error.startsWith( "cannot read the report archive: " ) ) << size << error.toStdString();
      error.clear();
      QTemporaryDir dest;
      ASSERT_TRUE( dest.isValid() );
      EXPECT_EQ( US_GmpReportArchive::unpack( tar, "GMP-Run-Alpha", dest.path(), members, error ), Status::Invalid ) << size;
      EXPECT_TRUE( QDir( dest.path() ).isEmpty() ) << size;
      EXPECT_TRUE( error.startsWith( "cannot read the report archive: " ) ) << size << error.toStdString();
   }

   error.clear();
   const QString nowhere = work.filePath( "nowhere" );
   EXPECT_EQ( US_GmpReportArchive::unpack( kFixtures + "/standard.tar", "GMP-Run-Alpha", nowhere, members, error ),
              Status::Invalid );
   EXPECT_EQ( error, "the workspace " + nowhere + " is missing or not empty" );
}

TEST_F( US_GmpReportArchiveTest, NamesTheDiskRefusesAreReported )
{
   const QByteArray                    longName( 300, 'n' );
   const QPair<QList<Member>, QString> archives[] = { { { { "Run/" + longName } }, "cannot write " },
                                                      { { { "Run/" + longName + "/", AE_IFDIR } }, "cannot create " },
                                                      { { { "Run/" + longName + "/a.pdf" } }, "cannot create the directory of " } };
   int                                 n          = 0;
   for ( const auto& a : archives )
   {
      QDir( out() ).removeRecursively();
      ASSERT_TRUE( QDir().mkpath( out() ) );
      const QString tar = writeTar( work.filePath( QString( "long%1.tar" ).arg( n++ ) ), a.first );
      QString       error;
      EXPECT_EQ( unpackOnly( tar, "Run", error ), Status::Invalid );
      EXPECT_TRUE( error.startsWith( a.second + out() ) ) << error.toStdString();
   }
}

TEST_F( US_GmpReportArchiveTest, AWholeBlockOfInvalidInputCannotSupplyReportMembers )
{
   const QString tar = work.filePath( "invalid.tar" );
   QFile         file( tar );
   ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
   ASSERT_EQ( file.write( QByteArray( 1024, 'x' ) ), 1024 );
   file.close();
   QStringList members;
   QString     error;
   EXPECT_FALSE( US_GmpReportArchive::list( tar, members, error ) );
   EXPECT_TRUE( error.startsWith( "cannot read the report archive: " ) );
   error.clear();
   EXPECT_EQ( US_GmpReportArchive::unpack( tar, "Run", out(), members, error ), Status::Invalid );
   EXPECT_TRUE( error.startsWith( "cannot read the report archive: " ) );
   EXPECT_TRUE( members.isEmpty() );
   EXPECT_TRUE( QDir( out() ).isEmpty() );
}

TEST_F( US_GmpReportArchiveTest, HolesInAMemberAreZeros )
{
   // Data at 8192 and nothing before or after it, in a member of 20000 bytes.
   const QString         tar = work.filePath( "sparse.tar" );
   struct archive*       a   = archive_write_new();
   struct archive_entry* e   = archive_entry_new();
   archive_write_set_format_pax( a );
   ASSERT_EQ( archive_write_open_filename( a, QFile::encodeName( tar ).constData() ), ARCHIVE_OK );
   archive_entry_set_pathname( e, "Run/plot.png" );
   archive_entry_set_filetype( e, AE_IFREG );
   archive_entry_set_perm( e, 0644 );
   archive_entry_set_size( e, 20000 );
   archive_entry_sparse_add_entry( e, 8192, 512 );
   ASSERT_EQ( archive_write_header( a, e ), ARCHIVE_OK );
   QByteArray whole( 20000, '\0' );
   whole.replace( 8192, 512, QByteArray( 512, 'x' ) );
   archive_write_data( a, whole.constData(), size_t( whole.size() ) );
   archive_entry_free( e );
   archive_write_close( a );
   archive_write_free( a );

   QString error;
   ASSERT_EQ( unpackOnly( tar, "Run", error ), Status::Ok ) << error.toStdString();
   EXPECT_EQ( contents( out() + "/Run/plot.png" ), whole );
}

TEST_F( US_GmpReportArchiveTest, UnsafeNamesSayWhichPart )
{
   QString error;
   EXPECT_TRUE( US_GmpReportArchive::memberPath( "Run", "a/b.pdf", error ).isEmpty() );
   EXPECT_EQ( error, QString( "unsafe PDF file name" ) );
   for ( const QString& run : { QString(), QString( "a//b" ), QString( "Run" ) + QChar( '\0' ) } )
   {
      error.clear();
      EXPECT_TRUE( US_GmpReportArchive::memberPath( run, "r.pdf", error ).isEmpty() );
      EXPECT_EQ( error, QString( "unsafe run directory" ) );
   }
}

TEST_F( US_GmpReportArchiveTest, PackedMembersKeepTheirTimeAndPlainPermissions )
{
   ASSERT_TRUE( QDir( out() ).mkpath( "Run/sub" ) );
   QFile plot( out() + "/Run/sub/plot.png" );
   ASSERT_TRUE( plot.open( QIODevice::WriteOnly ) );
   plot.write( "plot" );
   ASSERT_TRUE( plot.flush() );
   ASSERT_TRUE( plot.setFileTime( QDateTime::fromSecsSinceEpoch( 1700000000 ), QFileDevice::FileModificationTime ) );
   plot.close();
   ASSERT_TRUE( plot.setPermissions( QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner ) );
   const QString tar = work.filePath( "packed.tar" );
   QString       error;
   ASSERT_TRUE( US_GmpReportArchive::pack( out(), "Run", tar, error ) ) << error.toStdString();

   struct archive* a = archive_read_new();
   archive_read_support_format_tar( a );
   ASSERT_EQ( archive_read_open_filename( a, QFile::encodeName( tar ).constData(), 10240 ), ARCHIVE_OK );
   struct archive_entry* e = nullptr;
   QStringList           seen;
   while ( archive_read_next_header( a, &e ) == ARCHIVE_OK )
   {
      const bool dir = archive_entry_filetype( e ) == AE_IFDIR;
      seen << archive_entry_pathname( e );
      EXPECT_EQ( int( archive_entry_perm( e ) ), dir ? 0755 : 0644 ) << seen.last().toStdString();
      EXPECT_EQ( int( archive_entry_size( e ) ), dir ? 0 : 4 ) << seen.last().toStdString();
      if ( !dir )
      {
         EXPECT_EQ( qint64( archive_entry_mtime( e ) ), 1700000000 );
         EXPECT_EQ( archive_entry_mtime_nsec( e ), 0 );
      }
   }
   archive_read_free( a );
   EXPECT_EQ( seen, QStringList() << "Run/" << "Run/sub/" << "Run/sub/plot.png" );
}

TEST_F( US_GmpReportArchiveTest, PackingReplacesAnArchiveAndLeavesNoPartialFile )
{
   ASSERT_TRUE( QDir( out() ).mkpath( "Run" ) );
   const QString tar = work.filePath( "packed.tar" );
   QString       error;
   ASSERT_TRUE( US_GmpReportArchive::pack( out(), "Run", tar, error ) ) << error.toStdString();
   QFile added( out() + "/Run/r.pdf" );
   ASSERT_TRUE( added.open( QIODevice::WriteOnly ) );
   added.write( "%PDF-" );
   added.close();
   ASSERT_TRUE( US_GmpReportArchive::pack( out(), "Run", tar, error ) ) << error.toStdString();
   QStringList members;
   ASSERT_TRUE( US_GmpReportArchive::list( tar, members, error ) );
   EXPECT_EQ( members, QStringList() << "Run" << "Run/r.pdf" );

   // Nowhere to write it.
   error.clear();
   EXPECT_FALSE( US_GmpReportArchive::pack( out(), "Run", work.filePath( "no/such/packed.tar" ), error ) );
   EXPECT_TRUE( error.startsWith( "cannot write the report archive: " ) ) << error.toStdString();
   // A directory is in the way.
   const QString taken = work.filePath( "taken.tar" );
   ASSERT_TRUE( QDir().mkpath( taken + "/inside" ) );
   EXPECT_FALSE( US_GmpReportArchive::pack( out(), "Run", taken, error ) );
   EXPECT_EQ( error, "cannot write " + taken );
   EXPECT_FALSE( QFile::exists( taken + ".partial" ) );
   EXPECT_FALSE( US_GmpReportArchive::pack( out(), "Other", tar, error ) );
   EXPECT_TRUE( error.startsWith( "no run directory " ) ) << error.toStdString();
}

#ifdef Q_OS_UNIX
#if GTEST_HAS_DEATH_TEST
TEST_F( US_GmpReportArchiveTest, IncompleteExtractedReportsAreNotAccepted )
{
   for ( int bytes : { 128, 65536 } )
   {
      SCOPED_TRACE( bytes );
      QTemporaryDir dest;
      ASSERT_TRUE( dest.isValid() );
      const QByteArray data = "%PDF-" + QByteArray( bytes, 'x' );
      const QString    tar  = writeTar( work.filePath( "input.tar" ), { { "Run/report.pdf", AE_IFREG, data } } );
      const QString    path = dest.filePath( "Run/report.pdf" );
      ASSERT_EXIT(
         {
            struct rlimit limit;
            if ( getrlimit( RLIMIT_FSIZE, &limit ) != 0 )
            {
               _exit( 2 );
            }
            limit.rlim_cur = 64;
            if ( setrlimit( RLIMIT_FSIZE, &limit ) != 0 || signal( SIGXFSZ, SIG_IGN ) == SIG_ERR )
            {
               _exit( 3 );
            }
            QStringList members;
            QString     error;
            if ( US_GmpReportArchive::unpack( tar, "Run", dest.path(), members, error ) != Status::Invalid )
            {
               _exit( 4 );
            }
            if ( !error.startsWith( "cannot write " + path ) )
            {
               _exit( 5 );
            }
            if ( !members.isEmpty() )
            {
               _exit( 6 );
            }
            _exit( 0 );
         },
         ::testing::ExitedWithCode( 0 ),
         "" );
      EXPECT_FALSE( QFile::exists( path ) );
      QTemporaryDir retry;
      ASSERT_TRUE( retry.isValid() );
      QStringList members;
      QString     error;
      ASSERT_EQ( US_GmpReportArchive::unpack( tar, "Run", retry.path(), members, error ), Status::Ok );
      EXPECT_EQ( contents( retry.filePath( "Run/report.pdf" ) ), data );
   }
}

TEST_F( US_GmpReportArchiveTest, HeaderWriteFailureDoesNotReplaceTheSignedArchive )
{
   ASSERT_TRUE( QDir( out() ).mkpath( "Run" ) );
   // Enough empty members to flush multiple tar blocks during header writes.
   for ( int i = 0; i < 100; ++i )
   {
      QFile file( out() + QString( "/Run/plot%1" ).arg( i ) );
      ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
   }
   const QString tar = work.filePath( "signed.tar" );
   QString       error;
   ASSERT_TRUE( US_GmpReportArchive::pack( out(), "Run", tar, error ) );
   const QByteArray previous = contents( tar );
   ASSERT_GT( previous.size(), 51200 );
   const auto files = QDir( work.path() ).entryList( QDir::Files | QDir::Hidden );
   ASSERT_EXIT(
      {
         struct rlimit limit;
         if ( getrlimit( RLIMIT_FSIZE, &limit ) != 0 )
         {
            _exit( 2 );
         }
         limit.rlim_cur = 128;
         if ( setrlimit( RLIMIT_FSIZE, &limit ) != 0 || signal( SIGXFSZ, SIG_IGN ) == SIG_ERR )
         {
            _exit( 3 );
         }
         error.clear();
         if ( US_GmpReportArchive::pack( out(), "Run", tar, error ) )
         {
            _exit( 4 );
         }
         if ( !error.startsWith( "cannot write the report archive: " ) )
         {
            _exit( 5 );
         }
         _exit( 0 );
      },
      ::testing::ExitedWithCode( 0 ),
      "" );
   EXPECT_EQ( contents( tar ), previous );
   EXPECT_EQ( QDir( work.path() ).entryList( QDir::Files | QDir::Hidden ), files );
}

TEST_F( US_GmpReportArchiveTest, ShortWritesKeepTheLastCompleteArchive )
{
   ASSERT_TRUE( QDir( out() ).mkpath( "Run" ) );
   const QString tar = work.filePath( "signed.tar" );
   QFile         file( out() + "/Run/report.pdf" );
   ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
   ASSERT_EQ( file.write( "%PDF-previous" ), 13 );
   file.close();
   QString error;
   ASSERT_TRUE( US_GmpReportArchive::pack( out(), "Run", tar, error ) );
   const auto previous = contents( tar );
   ASSERT_FALSE( previous.isEmpty() );
   const auto files = QDir( work.path() ).entryList( QDir::Files | QDir::Hidden );

   // Fail on the final flush of a short archive and during a larger member.
   for ( int bytes : { 64, 65536 } )
   {
      SCOPED_TRACE( bytes );
      ASSERT_TRUE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
      ASSERT_EQ( file.write( QByteArray( bytes, 'x' ) ), bytes );
      file.close();
      ASSERT_EXIT(
         {
            struct rlimit limit;
            if ( getrlimit( RLIMIT_FSIZE, &limit ) != 0 )
            {
               _exit( 2 );
            }
            limit.rlim_cur = 128;
            if ( setrlimit( RLIMIT_FSIZE, &limit ) != 0 || signal( SIGXFSZ, SIG_IGN ) == SIG_ERR )
            {
               _exit( 3 );
            }
            error.clear();
            if ( US_GmpReportArchive::pack( out(), "Run", tar, error ) )
            {
               _exit( 4 );
            }
            if ( !error.startsWith( "cannot write the report archive: " ) && error != "cannot pack " + file.fileName() )
            {
               _exit( 5 );
            }
            if ( contents( tar ) != previous )
            {
               _exit( 6 );
            }
            if ( QDir( work.path() ).entryList( QDir::Files | QDir::Hidden ) != files )
            {
               _exit( 7 );
            }
            _exit( 0 );
         },
         ::testing::ExitedWithCode( 0 ),
         "" );
   }
}
#endif

TEST_F( US_GmpReportArchiveTest, ALinkSubstitutedAfterExtractionCannotBeSigned )
{
   QStringList members;
   QString     pdf, error;
   ASSERT_EQ( US_GmpReportArchive::unpack( kFixtures + "/standard.tar", "GMP-Run-Alpha", out(), members, error ), Status::Ok );
   ASSERT_EQ( US_GmpReportArchive::primaryPdf( out(), members, "GMP-Run-Alpha", "report_alpha.pdf", pdf, error ), Status::Ok );
   const QString moved = work.filePath( "elsewhere.pdf" );
   ASSERT_TRUE( QFile::rename( pdf, moved ) );
   ASSERT_TRUE( QFile::link( moved, pdf ) );
   pdf.clear();
   EXPECT_EQ( US_GmpReportArchive::primaryPdf( out(), members, "GMP-Run-Alpha", "report_alpha.pdf", pdf, error ), Status::Invalid );
   EXPECT_TRUE( pdf.isEmpty() );
   EXPECT_EQ( error, QString( "report archive member GMP-Run-Alpha/report_alpha.pdf is not a regular file" ) );
}

TEST_F( US_GmpReportArchiveTest, OnlyReadableRegularFilesArePacked )
{
   ASSERT_TRUE( QDir( out() ).mkpath( "Run" ) );
   const QString target = work.filePath( "target.pdf" );
   QFile         f( target );
   ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
   f.write( "%PDF-" );
   f.close();
   const QString tar  = work.filePath( "packed.tar" );
   const QString link = out() + "/Run/link.pdf";
   QString       error;
   ASSERT_TRUE( QFile::link( target, link ) );
   EXPECT_FALSE( US_GmpReportArchive::pack( out(), "Run", tar, error ) );
   EXPECT_EQ( error, QString( "cannot pack Run/link.pdf: not a regular file or directory" ) );
   EXPECT_FALSE( QFile::exists( tar + ".partial" ) );
   ASSERT_TRUE( QFile::remove( link ) );

   // The superuser can read any file.
   if ( geteuid() != 0 )
   {
      const QString closed = out() + "/Run/closed.pdf";
      ASSERT_TRUE( QFile::copy( target, closed ) );
      ASSERT_TRUE( QFile::setPermissions( closed, QFileDevice::Permissions() ) );
      EXPECT_FALSE( US_GmpReportArchive::pack( out(), "Run", tar, error ) );
      EXPECT_TRUE( error.startsWith( "cannot read " + closed ) ) << error.toStdString();
      EXPECT_FALSE( QFile::exists( tar + ".partial" ) );
   }
   EXPECT_FALSE( QFile::exists( tar ) );
}
#endif
} // namespace
