//! \file test_us_gmp_report_format.cpp
// Reading the format recorded in a report archive, and writing a base PDF
// report's run directory.
#include <gtest/gtest.h>

#include "us_gmp_pdf_composer.h"
#include "us_gmp_renderer.h"
#include "us_gmp_report_format.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

namespace
{
const QString kRun = "GMP-Run-Alpha";

QByteArray contents( const QString& path )
{
   QFile f( path );
   return f.open( QIODevice::ReadOnly ) ? f.readAll() : QByteArray();
}

void put( const QString& path, const QByteArray& bytes )
{
   QFile f( path );
   ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
   f.write( bytes );
}

class US_GmpReportFormatTest : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         ASSERT_TRUE( dir.isValid() );
         runPath = QDir( dir.path() ).filePath( kRun );
         ASSERT_TRUE( QDir().mkpath( runPath ) );
      }

      //! The members an archive of the run directory would list.
      QStringList members() const
      {
         QStringList names{ kRun };
         for ( const QString& f : QDir( runPath ).entryList( QDir::Files, QDir::Name ) )
         {
            names << kRun + "/" + f;
         }
         return names;
      }

      void record( const QJsonObject& o )
      {
         put( QDir( runPath ).filePath( US_GmpReportFormat::recordFileName ), QJsonDocument( o ).toJson() );
      }

      QJsonObject validRecord()
      {
         put( QDir( runPath ).filePath( "base_report.pdf" ), "%PDF-1.4 base" );
         return QJsonObject{ { "format", "base-pdf-v1" }, { "basePdf", "base_report.pdf" },
                             { "basePdfSha256", QString( QCryptographicHash::hash( "%PDF-1.4 base", QCryptographicHash::Sha256 ).toHex() ) },
                             { "bodyPages", 3 } };
      }

      US_GmpReportFormat::Status read( US_GmpReportFormat& format )
      {
         return US_GmpReportFormat::read( runPath, members(), kRun, "report_alpha.pdf", format, error );
      }

      QTemporaryDir dir;
      QString       runPath;
      QString       error;
};
} // namespace

TEST_F( US_GmpReportFormatTest, ArchiveWithoutARecordIsReRendered )
{
   put( QDir( runPath ).filePath( "report.pdf" ), "%PDF-1.4" );
   US_GmpReportFormat format;
   format.kind = US_GmpReportFormat::Kind::Unsupported;
   ASSERT_EQ( read( format ), US_GmpReportFormat::Status::Ok ) << error.toStdString();
   EXPECT_EQ( format.kind, US_GmpReportFormat::Kind::Rerender );
   EXPECT_EQ( format.name, QString( "rerender" ) );
}

TEST_F( US_GmpReportFormatTest, BasePdfRecordIsRead )
{
   record( validRecord() );
   US_GmpReportFormat format;
   ASSERT_EQ( read( format ), US_GmpReportFormat::Status::Ok ) << error.toStdString();
   EXPECT_EQ( format.name, QString( "base-pdf-v1" ) );
   EXPECT_EQ( format.kind, US_GmpPdfComposer::available() ? US_GmpReportFormat::Kind::BasePdf
                                                          : US_GmpReportFormat::Kind::Unsupported );
   EXPECT_EQ( format.basePdf, QString( "base_report.pdf" ) );
   EXPECT_EQ( format.basePdfSha256, QCryptographicHash::hash( "%PDF-1.4 base", QCryptographicHash::Sha256 ).toHex() );
   EXPECT_EQ( format.bodyPages, 3 );
}

TEST_F( US_GmpReportFormatTest, UnknownFormatIsUnsupported )
{
   QJsonObject o = validRecord();
   o["format"]   = "base-pdf-v2";
   record( o );
   US_GmpReportFormat format;
   ASSERT_EQ( read( format ), US_GmpReportFormat::Status::Ok ) << error.toStdString();
   EXPECT_EQ( format.kind, US_GmpReportFormat::Kind::Unsupported );
   EXPECT_EQ( format.name, QString( "base-pdf-v2" ) );
}

TEST_F( US_GmpReportFormatTest, UnreadableOrUnsafeRecordsAreInvalid )
{
   US_GmpReportFormat format;
   put( QDir( runPath ).filePath( US_GmpReportFormat::recordFileName ), "not json" );
   EXPECT_EQ( read( format ), US_GmpReportFormat::Status::Invalid );

   for ( const auto& change : QList< QPair< QString, QJsonValue > >{ { "basePdf", "../base_report.pdf" },
                                                                     { "basePdf", "sub/base_report.pdf" },
                                                                     { "basePdf", "missing.pdf" },
                                                                     { "basePdf", US_GmpReportFormat::recordFileName },
                                                                     { "basePdfSha256", "abc" },
                                                                     { "basePdfSha256", QString( 64, 'G' ) },
                                                                     { "bodyPages", 0 },
                                                                     { "format", 7 } } )
   {
      QJsonObject o      = validRecord();
      o[ change.first ] = change.second;
      record( o );
      error.clear();
      EXPECT_EQ( read( format ), US_GmpReportFormat::Status::Invalid ) << change.first.toStdString();
      EXPECT_FALSE( error.isEmpty() );
   }
}

TEST_F( US_GmpReportFormatTest, BasePdfNamedAsAFileSigningWritesIsInvalid )
{
   for ( const QString name : { "eSignatures.pdf", "html_string.html", "report_alpha.pdf" } )
   {
      put( QDir( runPath ).filePath( name ), "%PDF-1.4 base" );
      QJsonObject o = validRecord();
      o["basePdf"]  = name;
      record( o );
      US_GmpReportFormat format;
      error.clear();
      EXPECT_EQ( read( format ), US_GmpReportFormat::Status::Invalid ) << name.toStdString();
      EXPECT_TRUE( error.contains( name ) ) << error.toStdString();
   }
}

TEST_F( US_GmpReportFormatTest, SupportedFormatsFollowTheBuild )
{
   const QStringList formats = US_GmpReportFormat::supported();
   EXPECT_TRUE( formats.contains( "rerender" ) );
   EXPECT_EQ( formats.contains( "base-pdf-v1" ), US_GmpPdfComposer::available() );
}

TEST_F( US_GmpReportFormatTest, BasePdfRecordIsWrittenWithThePrimaryAsTheBase )
{
   if ( !US_GmpPdfComposer::available() )
   {
      GTEST_SKIP() << "built without PDF composition";
   }
   const QString base = dir.filePath( "reviewed.pdf" );
   ASSERT_TRUE( US_GmpRenderer::writeReport( "<h1>Reviewed</h1>", "", US_GmpEsignStatus(), US_GmpRoles(), base, error ) );
   ASSERT_TRUE( US_GmpReportFormat::writeBasePdfRecord( runPath, base, "report_alpha.pdf", error ) ) << error.toStdString();

   EXPECT_EQ( contents( QDir( runPath ).filePath( "report_alpha.pdf" ) ), contents( base ) );
   EXPECT_EQ( contents( QDir( runPath ).filePath( US_GmpReportFormat::basePdfFileName ) ), contents( base ) );
   US_GmpReportFormat format;
   ASSERT_EQ( read( format ), US_GmpReportFormat::Status::Ok ) << error.toStdString();
   EXPECT_EQ( format.kind, US_GmpReportFormat::Kind::BasePdf );
   EXPECT_EQ( format.basePdfSha256, QCryptographicHash::hash( contents( base ), QCryptographicHash::Sha256 ).toHex() );
   EXPECT_EQ( format.bodyPages, 1 );

   // A primary PDF named as the base or a file signing writes is refused.
   for ( const char* name : { US_GmpReportFormat::basePdfFileName, US_GmpReportFormat::recordFileName,
                              "eSignatures.pdf", "html_string.html" } )
   {
      EXPECT_FALSE( US_GmpReportFormat::writeBasePdfRecord( runPath, base, name, error ) ) << name;
   }
}

TEST_F( US_GmpReportFormatTest, BasePdfRecordIsWrittenFromThePrimaryInTheRunDirectory )
{
   if ( !US_GmpPdfComposer::available() )
   {
      GTEST_SKIP() << "built without PDF composition";
   }
   const QString primary = QDir( runPath ).filePath( "report_alpha.pdf" );
   ASSERT_TRUE( US_GmpRenderer::writeReport( "<h1>Reviewed</h1>", "", US_GmpEsignStatus(), US_GmpRoles(), primary, error ) );
   const QByteArray bytes = contents( primary );
   ASSERT_FALSE( bytes.isEmpty() );
   ASSERT_TRUE( US_GmpReportFormat::writeBasePdfRecord( runPath, primary, "report_alpha.pdf", error ) ) << error.toStdString();

   EXPECT_EQ( contents( primary ), bytes );
   EXPECT_EQ( contents( QDir( runPath ).filePath( US_GmpReportFormat::basePdfFileName ) ), bytes );
   US_GmpReportFormat format;
   ASSERT_EQ( read( format ), US_GmpReportFormat::Status::Ok ) << error.toStdString();
   EXPECT_EQ( format.basePdfSha256, QCryptographicHash::hash( bytes, QCryptographicHash::Sha256 ).toHex() );

   // The base PDF in place as the source is kept too.
   const QString inPlace = QDir( runPath ).filePath( US_GmpReportFormat::basePdfFileName );
   ASSERT_TRUE( US_GmpReportFormat::writeBasePdfRecord( runPath, inPlace, "report_alpha.pdf", error ) ) << error.toStdString();
   EXPECT_EQ( contents( inPlace ), bytes );
   EXPECT_EQ( contents( primary ), bytes );
}
