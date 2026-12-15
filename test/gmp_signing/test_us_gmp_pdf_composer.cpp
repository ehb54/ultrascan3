//! \file test_us_gmp_pdf_composer.cpp
// Appending signature pages to a base PDF: the base's pages stay as stored,
// in order, and the same inputs give the same bytes.
#include "gmp_composition_required.h"
#include <gtest/gtest.h>

#include "us_gmp_pdf_composer.h"
#include "us_gmp_renderer.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>

namespace
{
QByteArray contents( const QString& path )
{
   QFile f( path );
   return f.open( QIODevice::ReadOnly ) ? f.readAll() : QByteArray();
}

//! A report PDF with \a sections sections, each with a table and an image.
QString writeBody( const QTemporaryDir& dir, const QString& name, int sections, const QString& text = "Body" )
{
   const QString png = dir.filePath( "plot.png" );
   QImage        image( 300, 160, QImage::Format_RGB32 );
   image.fill( Qt::white );
   QPainter p( &image );
   p.setPen( QPen( Qt::darkBlue, 4 ) );
   p.drawLine( 10, 150, 290, 10 );
   p.end();
   image.save( png );

   QString html = "<h1>GMP report</h1><p>s<sub>20,w</sub> = 4.31 ± 0.02 S, λ = 280 nm</p>";
   for ( int s = 0; s < sections; ++s )
   {
      html += QString( "<h2>Section %1</h2><table border=1>" ).arg( s + 1 );
      for ( int r = 0; r < 20; ++r )
      {
         html += QString( "<tr><td>%1 %2</td><td>%3</td></tr>" ).arg( text ).arg( r ).arg( 3.1 + r * 0.01 );
      }
      html += "</table><p><img src=\"" + png + "\"></p>";
   }
   const QString pdf = dir.filePath( name );
   QString       error;
   EXPECT_TRUE( US_GmpRenderer::writeReport( html, "", US_GmpEsignStatus(), US_GmpRoles(), pdf, error ) )
      << error.toStdString();
   return pdf;
}

class US_GmpPdfComposerTest : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         US3_REQUIRE_COMPOSITION();
         ASSERT_TRUE( dir.isValid() );
         base  = writeBody( dir, "base.pdf", 6 );
         sheet = writeBody( dir, "sheet.pdf", 1, "Signature" );
      }

      QTemporaryDir dir;
      QString       base;
      QString       sheet;
};
} // namespace

TEST_F( US_GmpPdfComposerTest, AppendsPagesAndKeepsTheBasePagesAsStored )
{
   QString   error;
   const int basePages  = US_GmpPdfComposer::pageCount( base, error );
   const int sheetPages = US_GmpPdfComposer::pageCount( sheet, error );
   ASSERT_GT( basePages, 1 ) << error.toStdString();
   ASSERT_GE( sheetPages, 1 );

   const QString out = dir.filePath( "out.pdf" );
   ASSERT_TRUE( US_GmpPdfComposer::compose( base, sheet, out, error ) ) << error.toStdString();
   EXPECT_EQ( US_GmpPdfComposer::pageCount( out, error ), basePages + sheetPages );
   EXPECT_TRUE( US_GmpPdfComposer::pagesMatch( base, 0, out, 0, basePages, error ) ) << error.toStdString();
   EXPECT_TRUE( US_GmpPdfComposer::pagesMatch( sheet, 0, out, basePages, sheetPages, error ) ) << error.toStdString();
}

TEST_F( US_GmpPdfComposerTest, SameInputsGiveTheSameBytes )
{
   QString error;
   ASSERT_TRUE( US_GmpPdfComposer::compose( base, sheet, dir.filePath( "a.pdf" ), error ) ) << error.toStdString();
   ASSERT_TRUE( US_GmpPdfComposer::compose( base, sheet, dir.filePath( "b.pdf" ), error ) ) << error.toStdString();
   EXPECT_EQ( contents( dir.filePath( "a.pdf" ) ), contents( dir.filePath( "b.pdf" ) ) );
}

TEST_F( US_GmpPdfComposerTest, ComposingAgainFromTheBaseDoesNotAccumulatePages )
{
   QString   error;
   const int basePages = US_GmpPdfComposer::pageCount( base, error );
   const QString once  = dir.filePath( "once.pdf" );
   const QString twice = dir.filePath( "twice.pdf" );
   ASSERT_TRUE( US_GmpPdfComposer::compose( base, sheet, once, error ) );
   ASSERT_TRUE( US_GmpPdfComposer::compose( base, sheet, twice, error ) );
   EXPECT_EQ( US_GmpPdfComposer::pageCount( twice, error ), US_GmpPdfComposer::pageCount( once, error ) );
   EXPECT_TRUE( US_GmpPdfComposer::pagesMatch( base, 0, twice, 0, basePages, error ) );
}

TEST_F( US_GmpPdfComposerTest, PagesMatchSeesAChangedPage )
{
   QString       error;
   const QString other = writeBody( dir, "other.pdf", 6, "Edited" );
   EXPECT_FALSE( US_GmpPdfComposer::pagesMatch( base, 0, other, 0, 1, error ) );
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_FALSE( US_GmpPdfComposer::pagesMatch( base, 0, base, 0, 1000, error ) );
}

TEST_F( US_GmpPdfComposerTest, AFileThatIsNotAPdfIsRefused )
{
   const QString junk = dir.filePath( "junk.pdf" );
   QFile         f( junk );
   ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
   f.write( "%PDF-1.4\nnot really a pdf\n" );
   f.close();
   QString error;
   EXPECT_FALSE( US_GmpPdfComposer::compose( junk, sheet, dir.filePath( "out.pdf" ), error ) );
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_FALSE( QFile::exists( dir.filePath( "out.pdf" ) ) );
   EXPECT_EQ( US_GmpPdfComposer::pageCount( dir.filePath( "missing.pdf" ), error ), -1 );
}

TEST( US_GmpPdfComposerBuild, ComposesExactlyWhenBuiltWithQpdf )
{
#ifdef US3_EXPECT_BASE_PDF
   EXPECT_TRUE( US_GmpPdfComposer::available() );
#else
   EXPECT_FALSE( US_GmpPdfComposer::available() );
#endif
}
