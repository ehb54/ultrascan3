//! \file test_us_gmp_report_archive.cpp
// The report archive.  fixtures/archives holds the LIMS GMP Reports plugin's
// archive fixtures (uslims_stack plugins/gmp-reports/tests/fixtures, made by
// GNU tar as the desktop reporter's "tar -cvf" makes them), with the same
// primary PDFs expected, so the plugin's viewer and this library select the
// same file.  Archives GNU tar will not write are made here with libarchive.
#include <gtest/gtest.h>

#include "us_gmp_report_archive.h"

#include <archive.h>
#include <archive_entry.h>

#include <QDir>
#include <QFile>
#include <QPair>
#include <QTemporaryDir>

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

// The plugin's cases whose primary PDF the viewer serves.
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
} // namespace
