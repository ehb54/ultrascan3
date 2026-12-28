//! \file test_us_gmp_renderer.cpp
// The signed report's PDFs.  The expected HTML is the desktop e-signer's
// template (write_pdf_eSignatures) filled in for the characterization run's
// signers; the differences from the desktop are each tested by name.
#include <gtest/gtest.h>

#include "us_gmp_renderer.h"

#include <QFile>
#include <QGuiApplication>
#include <QPainter>
#include <QPolygonF>
#include <QPrinter>
#include <QRectF>
#include <QScreen>
#include <QStack>
#include <QTemporaryDir>
#include <QTransform>

#ifdef Q_OS_UNIX
#include <csignal>
#include <sys/resource.h>
#endif

namespace
{
const QString kOperators = R"(["1. Admin_UL4, Admin"])";
const QString kReviewers = R"(["103. Test, Level3"])";
const QString kApprovers = R"(["102. Test, Level2"])";

US_GmpRoles   roles( const QString& ops = kOperators, const QString& revs = kReviewers, const QString& apps = kApprovers )
{
   US_GmpRoles r;
   QString     error;
   EXPECT_TRUE( US_GmpRoles::parse( ops, revs, apps, r, error ) ) << error.toStdString();
   return r;
}

US_GmpEsignStatus status( const QString& json )
{
   US_GmpEsignStatus s;
   QString           error;
   EXPECT_TRUE( US_GmpEsignStatus::parse( json, s, error ) ) << error.toStdString();
   return s;
}

const QString kTwoSigned =
   R"j({"signed":[{"1. Admin_UL4, Admin":{"Comment":"Operator check complete","Decision":"Approve","timeDate":"11-29-2026 10:00:00 (UTC)"}},)j"
   R"j({"103. Test, Level3":{"Comment":"Deviation noted","Decision":"Reject","timeDate":"11-29-2026 10:05:30 (UTC)"}}],)j"
   R"j("to_sign":["102. Test, Level2"]})j";

QString entry( int            n,
               const QString& name,
               const QString& role,
               const QString& statusCell,
               const QString& comment,
               const QString& at )
{
   return QString( "<h3 style=\"margin-left:10px\">%1. %2</h3>" ).arg( n ).arg( name ) +
          QString( "<table style=\"margin-left:30px\">"
                   "<tr><td>Role:        </td> <td> %1 </td></tr>"
                   "<tr><td>Status:      </td>      %2      </tr>"
                   "<tr><td>Comment:     </td> <td> %3 </td></tr>"
                   "<tr><td>e-Signed at: </td> <td> %4 </td></tr>"
                   "</table>" )
             .arg( role, statusCell, comment, at );
}

const QString kHeader = "<p class=\"pagebreak \">\n<h2 align=left>Electronic Signatures:</h2>";

TEST( US_GmpRenderer, SignatureSheetIsTheDesktopsForOrdinaryText )
{
   const QString expected = kHeader +
                            entry( 1,
                                   "Admin_UL4, Admin",
                                   "Operator",
                                   "<td style=\"color:green;\"><b><i>Approve</i></b></td>",
                                   "Operator check complete",
                                   "11-29-2026 10:00:00 (UTC)" ) +
                            entry( 2,
                                   "Test, Level3",
                                   "Reviewer",
                                   "<td style=\"color:red;\"><b><i>Reject</i></b></td>",
                                   "Deviation noted",
                                   "11-29-2026 10:05:30 (UTC)" );
   EXPECT_EQ( US_GmpRenderer::signatureSheetHtml( status( kTwoSigned ), roles() ), expected );
}

TEST( US_GmpRenderer, AnUnsignedDecisionRemainsVisibleOnTheSignatureSheet )
{
   const auto record = status( R"({"signed":[{"103. Test, Level3":{"Decision":"NOT SIGNED","Comment":"Awaiting review"}}]})" );
   const auto sheet  = US_GmpRenderer::signatureSheetHtml( record, roles() );
   EXPECT_TRUE( sheet.contains( "NOT SIGNED" ) );
   EXPECT_TRUE( sheet.contains( "Awaiting review" ) );
   EXPECT_TRUE( sheet.contains( "Reviewer" ) );
   EXPECT_FALSE( sheet.contains( ">Approve<" ) );
   EXPECT_FALSE( sheet.contains( ">Reject<" ) );
}

TEST( US_GmpRenderer, FooterListsSignersInSigningOrder )
{
   EXPECT_EQ( US_GmpRenderer::footerLines( status( kTwoSigned ), roles() ),
              QStringList() << "Admin_UL4, Admin; Role: Operator; e-Signed (Approve) on: 11-29-2026 10:00:00 (UTC)"
                            << "Test, Level3; Role: Reviewer; e-Signed (Reject) on: 11-29-2026 10:05:30 (UTC)" );
}

// The desktop places the comment in the HTML as it is, so markup in it is
// rendered and its line breaks are lost.
TEST( US_GmpRenderer, CommentReachesTheSheetAsEntered )
{
   const QString json =
      R"j({"signed":[{"1. A, B":{"Comment":"<b>bold</b> & \"q\"\nsecond line %2","Decision":"Approve","timeDate":"t"}}],"to_sign":[]})j";
   const QString sheet = US_GmpRenderer::signatureSheetHtml( status( json ), roles( R"(["1. A, B"])", "[]", "[]" ) );
   EXPECT_TRUE( sheet.contains( "<td> &lt;b&gt;bold&lt;/b&gt; &amp; &quot;q&quot;<br>second line %2 </td>" ) )
      << sheet.toStdString();
}

// The desktop shows the text up to a second ".", so "St. John" became "St".
TEST( US_GmpRenderer, NameIsEverythingAfterTheFirstDot )
{
   const QString json  = R"j({"signed":[{"12. St. John, Ann":{"Comment":"","Decision":"Approve","timeDate":"t"}}],"to_sign":[]})j";
   const auto    r     = roles( R"(["12. St. John, Ann"])", "[]", "[]" );
   const QString sheet = US_GmpRenderer::signatureSheetHtml( status( json ), r );
   EXPECT_TRUE( sheet.contains( "<h3 style=\"margin-left:10px\">1. St. John, Ann</h3>" ) ) << sheet.toStdString();
   EXPECT_TRUE( US_GmpRenderer::footerLines( status( json ), r ).first().startsWith( "St. John, Ann; Role: Operator;" ) );
}

// The desktop finds a role by substring of the stored list, so "1. A, B"
// matched an operator list naming "11. A, B".
TEST( US_GmpRenderer, RoleIsFoundByExactLabel )
{
   const US_GmpRoles r = roles( R"(["11. A, B"])", R"(["1. A, B"])", "[]" );
   EXPECT_EQ( r.roleOf( "1. A, B" ), QString( "Reviewer" ) );
   EXPECT_EQ( r.roleOf( "11. A, B" ), QString( "Operator" ) );
   EXPECT_EQ( r.roleOf( "2. C, D" ), QString() );
}

TEST( US_GmpRenderer, MalformedRoleListsAreRefused )
{
   US_GmpRoles r;
   QString     error;
   EXPECT_FALSE( US_GmpRoles::parse( "{}", "[]", "[]", r, error ) );
   EXPECT_FALSE( US_GmpRoles::parse( "[]", "[1]", "[]", r, error ) );
   EXPECT_TRUE( US_GmpRoles::parse( "", "null", "[]", r, error ) ) << error.toStdString();
}

TEST( US_GmpRenderer, ImagePathsPointAtTheExtractedRun )
{
   const QString stored = "<p>a</p><img src=\"/home/op/ultrascan/reports/GMP-Run/plot_1A.png\" width=200>"
                          "<img src=\"/home/op/ultrascan/reports/GMP-Run/plot_2B.png\">";
   EXPECT_EQ(
      US_GmpRenderer::reportHtmlFor( stored, "/work/req/GMP-Run" ),
      QString( "<p>a</p><img src=\"/work/req/GMP-Run/plot_1A.png\" width=200><img src=\"/work/req/GMP-Run/plot_2B.png\">" ) );
}

TEST( US_GmpRenderer, RelocatingPlotsPreservesReportTextAndUnrelatedPaths )
{
   const QString context  = R"(<p>Source: /old/Run</p><a href="/old/Run/raw.auc">Data</a>)";
   const QString others   = R"(<img src="/old/Run2/other.png"><img src="/other/name.png">)";
   const QString images   = R"(<img src="/old/Run/a.png"><img src="/old/Run/sub/b.png">)";
   const QString expected = R"(<img src="/work/Run/a.png"><img src="/work/Run/sub/b.png">)";
   EXPECT_EQ( US_GmpRenderer::reportHtmlFor( context + images + others, "/work/Run" ), context + expected + others );
   EXPECT_EQ( US_GmpRenderer::reportHtmlFor( images, "/work/A&B" ), QString( expected ).replace( "Run/", "A&amp;B/" ) );
   EXPECT_EQ( US_GmpRenderer::reportHtmlFor( R"(<img src="/old/Run/a.png"><p>/old/Run/a.png</p>)", "/work/Run" ),
              QString( R"(<img src="/work/Run/a.png"><p>/old/Run/a.png</p>)" ) );
}

// The desktop indexes the match's captures without checking for one and
// crashes on a report without images.
TEST( US_GmpRenderer, ReportWithoutImagesIsUnchanged )
{
   EXPECT_EQ( US_GmpRenderer::reportHtmlFor( "<p>no images</p>", "/work" ), QString( "<p>no images</p>" ) );
   EXPECT_EQ( US_GmpRenderer::reportHtmlFor( "<img src=\"plot.png\">", "/work" ), QString( "<img src=\"plot.png\">" ) );
}

class US_GmpRendererPdf : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         ASSERT_TRUE( work.isValid() );
      }
      QTemporaryDir work;
};

TEST_F( US_GmpRendererPdf, SignatureSheetIsOnePagePdf )
{
   const QString pdf = work.filePath( "eSignatures.pdf" );
   QString       error;
   ASSERT_TRUE(
      US_GmpRenderer::writeSignatureSheet( US_GmpRenderer::signatureSheetHtml( status( kTwoSigned ), roles() ), pdf, error ) )
      << error.toStdString();
   EXPECT_EQ( US_GmpRenderer::pageCount( pdf ), 1 );
}

TEST_F( US_GmpRendererPdf, ReportPagesFollowItsLength )
{
   const US_GmpEsignStatus s     = status( kTwoSigned );
   const QString           sheet = US_GmpRenderer::signatureSheetHtml( s, roles() );
   QString                 error;

   const QString           shortPdf = work.filePath( "short.pdf" );
   ASSERT_TRUE( US_GmpRenderer::writeReport( "<h1>Report</h1><p>Body</p>", sheet, s, roles(), shortPdf, error ) )
      << error.toStdString();
   EXPECT_EQ( US_GmpRenderer::pageCount( shortPdf ), 1 );

   QString longHtml = "<h1>Report</h1>";
   for ( int i = 0; i < 600; ++i )
   {
      longHtml += QString( "<p>Line %1 of a long report</p>" ).arg( i );
   }
   const QString longPdf = work.filePath( "long.pdf" );
   ASSERT_TRUE( US_GmpRenderer::writeReport( longHtml, sheet, s, roles(), longPdf, error ) ) << error.toStdString();
   EXPECT_GT( US_GmpRenderer::pageCount( longPdf ), 3 );
}

#ifdef Q_OS_UNIX
TEST_F( US_GmpRendererPdf, APartialPdfIsNotASuccessfulSignature )
{
   const auto    signers  = status( kTwoSigned );
   const auto    assigned = roles();
   const QString sheet    = US_GmpRenderer::signatureSheetHtml( signers, assigned );
   for ( bool sheetOnly : { true, false } )
   {
      SCOPED_TRACE( sheetOnly );
      const QString file = work.filePath( sheetOnly ? "sheet.pdf" : "report.pdf" );
      QString       error;
      QFile         previous( file );
      ASSERT_TRUE( previous.open( QIODevice::WriteOnly ) );
      const QByteArray original( "%PDF-previous\n%%EOF\n" );
      ASSERT_EQ( previous.write( original ), original.size() );
      previous.close();
      struct rlimit saved;
      ASSERT_EQ( getrlimit( RLIMIT_FSIZE, &saved ), 0 );
      struct rlimit limit = saved;
      limit.rlim_cur      = 512;
      auto handler        = signal( SIGXFSZ, SIG_IGN );
      ASSERT_NE( handler, SIG_ERR );
      const int  limited  = setrlimit( RLIMIT_FSIZE, &limit );
      const bool ok       = sheetOnly ? US_GmpRenderer::writeSignatureSheet( sheet, file, error )
                                      : US_GmpRenderer::writeReport( "<p>Body</p>", sheet, signers, assigned, file, error );
      const int  restored = setrlimit( RLIMIT_FSIZE, &saved );
      signal( SIGXFSZ, handler );
      ASSERT_EQ( limited, 0 );
      ASSERT_EQ( restored, 0 );
      EXPECT_FALSE( ok );
      EXPECT_TRUE( error.contains( file ) ) << error.toStdString();
      ASSERT_TRUE( previous.open( QIODevice::ReadOnly ) );
      EXPECT_EQ( previous.readAll(), original );
   }
}
#endif

TEST_F( US_GmpRendererPdf, UnwritablePathFails )
{
   QString error;
   EXPECT_FALSE(
      US_GmpRenderer::writeReport( "<p>x</p>", "", status( kTwoSigned ), roles(), work.filePath( "no/such/dir/r.pdf" ), error ) );
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_FALSE( US_GmpRenderer::writeSignatureSheet( "<p>x</p>", work.filePath( "no/such/dir/s.pdf" ), error ) );
}

//! One run of text on a page, in points from the page's top left corner.
struct PageText
{
      QPointF     at;
      double      size = 0;
      QRectF      clip;
      QStringList glyphs;
      bool        blue = false;
};

//! The text drawn by a page's content stream.
QList<PageText> textOf( const QByteArray& stream )
{
   struct State
   {
         QTransform matrix;
         QRectF     clip = QRectF( 0, 0, 612, 792 );
         bool       blue = false;
   };
   const auto onPage = []( const QTransform& m, double x, double y )
   {
      const QPointF p = m.map( QPointF( x, y ) );
      return QPointF( p.x(), 792 - p.y() );
   };
   QList<PageText>   found;
   QStack<State>     saved;
   State             now;
   QPolygonF         path;
   QTransform        text;
   PageText          run;
   QStringList       operands;
   const QStringList tokens = QString::fromLatin1( stream ).simplified().split( ' ' );
   for ( const QString& t : tokens )
   {
      const auto n = [&]( int fromEnd ) { return operands.value( operands.size() - fromEnd ).toDouble(); };
      if ( t == "q" )
      {
         saved.push( now );
      }
      else if ( t == "Q" && !saved.isEmpty() )
      {
         now = saved.pop();
      }
      else if ( t == "cm" )
      {
         now.matrix = QTransform( n( 6 ), n( 5 ), n( 4 ), n( 3 ), n( 2 ), n( 1 ) ) * now.matrix;
      }
      else if ( t == "scn" )
      {
         now.blue = n( 3 ) == 0 && n( 2 ) == 0 && n( 1 ) == 1;
      }
      else if ( t == "m" || t == "l" )
      {
         path << onPage( now.matrix, n( 2 ), n( 1 ) );
      }
      else if ( t == "W*" || t == "W" )
      {
         now.clip = now.clip.intersected( path.boundingRect() );
      }
      else if ( t == "n" )
      {
         path.clear();
      }
      else if ( t == "BT" )
      {
         run      = PageText();
         run.clip = now.clip;
         run.blue = now.blue;
      }
      else if ( t == "Tf" )
      {
         run.size = n( 1 );
      }
      else if ( t == "Tm" )
      {
         text = QTransform( n( 6 ), n( 5 ), n( 4 ), n( 3 ), n( 2 ), n( 1 ) );
      }
      else if ( t == "Td" )
      {
         text = QTransform::fromTranslate( n( 2 ), n( 1 ) ) * text;
         if ( run.glyphs.isEmpty() )
         {
            run.at = onPage( text * now.matrix, 0, 0 );
         }
      }
      else if ( t == "Tj" )
      {
         run.glyphs << operands.value( operands.size() - 1 );
      }
      else if ( t == "ET" )
      {
         found << run;
      }
      else
      {
         operands << t;
         continue;
      }
      operands.clear();
   }
   return found;
}

//! The text of each page of a PDF.
QList<QList<PageText>> pagesOf( const QString& path )
{
   QFile f( path );
   EXPECT_TRUE( f.open( QIODevice::ReadOnly ) );
   const QByteArray       pdf = f.readAll();
   QList<QList<PageText>> pages;
   for ( int at = pdf.indexOf( "\nstream" ); at >= 0; at = pdf.indexOf( "\nstream", at + 1 ) )
   {
      const int  from = pdf.indexOf( '\n', at + 1 ) + 1;
      QByteArray data = pdf.mid( from, pdf.indexOf( "endstream", from ) - from );
      // qUncompress wants the length before the zlib data; 0 lets it find out.
      if ( data.startsWith( '\x78' ) )
      {
         data = qUncompress( QByteArray( 4, '\0' ) + data );
      }
      if ( data.contains( " Tf " ) && data.contains( "BT" ) )
      {
         pages << textOf( data );
      }
   }
   return pages;
}

const double kMargin = 12 / 25.4 * 72;

//! The height of a line of the default font on a PDF page.
double       printedLineHeight( const QString& path )
{
   QPrinter printer( QPrinter::PrinterResolution );
   printer.setOutputFormat( QPrinter::PdfFormat );
   printer.setOutputFileName( path );
   QPainter painter( &printer );
   return painter.fontMetrics().height();
}

TEST_F( US_GmpRendererPdf, EveryReportPageHasItsTextInTheMarginsAndTheSignersBelow )
{
   const US_GmpEsignStatus s     = status( kTwoSigned );
   const QString           sheet = US_GmpRenderer::signatureSheetHtml( s, roles() );
   QString                 longHtml, error;
   for ( int i = 0; i < 200; ++i )
   {
      longHtml += QString( "<p>Line %1 of a long report</p>" ).arg( i );
   }
   const double footerLine = printedLineHeight( work.filePath( "line.pdf" ) );
   const int    size       = QGuiApplication::font().pointSize();
   const double dpi        = QGuiApplication::primaryScreen()->logicalDotsPerInchY();

   for ( const QString& html : { QString( "<p>Body</p>" ), longHtml } )
   {
      const QString pdf = work.filePath( "report.pdf" );
      ASSERT_TRUE( US_GmpRenderer::writeReport( html, sheet, s, roles(), pdf, error ) ) << error.toStdString();
      const QList<QList<PageText>> pages = pagesOf( pdf );
      ASSERT_EQ( pages.size(), US_GmpRenderer::pageCount( pdf ) );
      ASSERT_EQ( pages.size() > 2, html == longHtml );
      ASSERT_LT( pages.size(), 10 );

      QList<QStringList> labels, before;
      for ( int i = 0; i < pages.size(); ++i )
      {
         SCOPED_TRACE( i );
         QList<PageText>    footer;
         int                lines = 0;
         QList<QStringList> drawn;
         for ( const PageText& t : pages[i] )
         {
            if ( t.blue )
            {
               footer << t;
               continue;
            }
            // The report's 7 point text, laid out at the screen's resolution.
            EXPECT_NEAR( t.clip.left(), kMargin, 0.01 );
            EXPECT_NEAR( t.clip.top(), kMargin, 0.01 );
            EXPECT_NEAR( t.clip.right(), 612 - kMargin, 0.01 );
            EXPECT_NEAR( t.clip.bottom(), 792 - kMargin - footerLine, 0.01 );
            if ( t.clip.contains( t.at ) )
            {
               ++lines;
               drawn << t.glyphs;
               if ( html == longHtml && i == 0 )
               {
                  EXPECT_EQ( t.size, qRound( 7 * dpi / 72 ) );
                  EXPECT_NEAR( t.at.x(), kMargin + 4, 0.5 );
               }
            }
         }
         EXPECT_GT( lines, html == longHtml && i + 1 < pages.size() ? 20 : 3 );

         EXPECT_NE( drawn, before ) << "each page continues the report";
         before = drawn;

         // Two signers and the page number, small, unclipped, on the page.
         ASSERT_EQ( footer.size(), 3 );
         const double textBottom = 792 - kMargin - footerLine;
         for ( const PageText& t : footer )
         {
            EXPECT_EQ( t.size, int( size * 0.8 ) );
            EXPECT_EQ( t.clip, QRectF( 0, 0, 612, 792 ) );
            EXPECT_GT( t.at.y(), textBottom );
            EXPECT_LT( t.at.y(), textBottom + 2 * footerLine );
         }
         EXPECT_NEAR( footer[0].at.x(), kMargin, 0.5 );
         EXPECT_NEAR( footer[1].at.x(), kMargin, 0.5 );
         EXPECT_GT( footer[1].at.y(), footer[0].at.y() );
         EXPECT_NE( footer[0].glyphs, footer[1].glyphs );
         EXPECT_GT( footer[2].at.x(), 500 );
         EXPECT_LT( footer[2].at.x(), 612 - kMargin );
         // Between the two signers' lines.
         EXPECT_GT( footer[2].at.y(), footer[0].at.y() );
         EXPECT_LT( footer[2].at.y(), footer[1].at.y() );
         labels << footer[2].glyphs;
      }

      // "Page 1/3": the number changes, the total does not, and the last is the total.
      for ( int i = 0; i < labels.size(); ++i )
      {
         ASSERT_EQ( labels[i].size(), QString( "Page 1/3" ).size() );
         EXPECT_EQ( labels[i][7], labels[0][7] );
         EXPECT_EQ( labels[i][5] == labels[i][7], i + 1 == labels.size() );
         EXPECT_EQ( i > 0 && labels[i][5] == labels[i - 1][5], false );
      }
   }
}

TEST_F( US_GmpRendererPdf, EverySignerAndPageNumberFitsOnThePage )
{
   QStringList signedEntries;
   US_GmpRoles people;
   for ( int i = 1; i <= 8; ++i )
   {
      const QString label = QString( "%1. Reviewer %1" ).arg( i );
      people.reviewers << label;
      signedEntries << QString( R"json({"%1":{"Decision":"Approve","timeDate":"11-29-2026 10:00:00 (UTC)"}})json" ).arg( label );
   }
   const auto    record = status( "{\"signed\":[" + signedEntries.join( "," ) + "]}" );
   const QString pdf    = work.filePath( "review.pdf" );
   QString       error;
   ASSERT_TRUE( US_GmpRenderer::writeReport(
      "<p>Analysis</p>", US_GmpRenderer::signatureSheetHtml( record, people ), record, people, pdf, error ) )
      << error.toStdString();
   const auto pages = pagesOf( pdf );
   ASSERT_GE( pages.size(), 2 );
   for ( const auto& page : pages )
   {
      int count = 0;
      for ( const auto& run : page )
      {
         if ( !run.blue )
         {
            continue;
         }
         ++count;
         EXPECT_TRUE( run.clip.contains( run.at ) );
         EXPECT_LT( run.at.y(), 792 );
      }
      EXPECT_EQ( count, 9 );
   }
}

TEST_F( US_GmpRendererPdf, FooterTextScalesWithTheApplicationFont )
{
   struct RestoreFont
   {
         QFont original = QGuiApplication::font();
         ~RestoreFont()
         {
            QGuiApplication::setFont( original );
         }
   } restore;
   const auto signedRecord = status( kTwoSigned );
   // Check the printed point sizes at ordinary and enlarged display settings.
   for ( int points : { 10, 26 } )
   {
      SCOPED_TRACE( points );
      QFont font = restore.original;
      font.setPointSize( points );
      QGuiApplication::setFont( font );
      QString    error;
      const auto path = work.filePath( QString( "font-%1.pdf" ).arg( points ) );
      ASSERT_TRUE( US_GmpRenderer::writeReport( "<p>Result</p>", "", signedRecord, roles(), path, error ) ) << error.toStdString();
      const auto pages = pagesOf( path );
      ASSERT_EQ( pages.size(), 1 );
      int footerRuns = 0;
      for ( const auto& run : pages.first() )
      {
         if ( run.blue )
         {
            ++footerRuns;
            EXPECT_EQ( run.size, points * 4 / 5 );
            EXPECT_FALSE( run.glyphs.isEmpty() );
         }
      }
      EXPECT_EQ( footerRuns, 3 );
   }
}

TEST_F( US_GmpRendererPdf, SignatureSheetKeepsAllLinesAcrossAPageBreak )
{
   const QString pdf = work.filePath( "many-signers.pdf" );
   QString       sheet, error;
   // One text run per record. Identical records must still appear individually.
   for ( int i = 0; i < 150; ++i )
   {
      sheet += "<p>Approved by reviewer</p>";
   }
   ASSERT_TRUE( US_GmpRenderer::writeSignatureSheet( sheet, pdf, error ) ) << error.toStdString();
   const auto pages = pagesOf( pdf );
   ASSERT_GT( pages.size(), 1 );
   EXPECT_EQ( US_GmpRenderer::pageCount( pdf ), pages.size() );
   ASSERT_FALSE( pages.first().isEmpty() );
   const auto expected = pages.first().first().glyphs;
   ASSERT_FALSE( expected.isEmpty() );
   int lines = 0;
   for ( const auto& page : pages )
   {
      ASSERT_FALSE( page.isEmpty() );
      double previous = 0;
      int    labels   = 0;
      for ( const auto& run : page )
      {
         if ( !run.clip.contains( run.at ) )
         {
            continue;
         }
         // Qt adds a right-aligned page number to a multipage document.
         if ( run.at.x() > 500 )
         {
            EXPECT_GT( run.at.y(), previous );
            EXPECT_FALSE( run.glyphs.isEmpty() );
            EXPECT_LT( run.at.x(), 612 );
            ++labels;
            continue;
         }
         EXPECT_EQ( run.glyphs, expected );
         EXPECT_GT( run.at.y(), previous );
         EXPECT_NEAR( run.at.x(), 2 / 2.54 * 72, 1 );
         EXPECT_LT( run.at.y(), 792 );
         previous = run.at.y();
         ++lines;
      }
      EXPECT_EQ( labels, 1 );
      EXPECT_GT( previous, 0 );
   }
   EXPECT_EQ( lines, 150 );
}

TEST_F( US_GmpRendererPdf, AFailedPublishLeavesTheDestinationAndNoTemporaryPdf )
{
   const QString path = work.filePath( "existing.pdf" );
   ASSERT_TRUE( QDir().mkpath( path ) );
   const auto    before = QDir( work.path() ).entryList( QDir::AllEntries | QDir::Hidden );
   const auto    record = status( kTwoSigned );
   const QString sheet  = US_GmpRenderer::signatureSheetHtml( record, roles() );
   for ( bool sheetOnly : { true, false } )
   {
      QString    error;
      const bool written = sheetOnly ? US_GmpRenderer::writeSignatureSheet( sheet, path, error )
                                     : US_GmpRenderer::writeReport( "<p>report</p>", sheet, record, roles(), path, error );
      EXPECT_FALSE( written );
      EXPECT_EQ( error, "could not write " + path );
      EXPECT_TRUE( QFileInfo( path ).isDir() );
      EXPECT_EQ( QDir( work.path() ).entryList( QDir::AllEntries | QDir::Hidden ), before );
   }
}

TEST_F( US_GmpRendererPdf, TheSheetUsesTheWholePage )
{
   const QString pdf = work.filePath( "eSignatures.pdf" );
   QString       error;
   ASSERT_TRUE(
      US_GmpRenderer::writeSignatureSheet( US_GmpRenderer::signatureSheetHtml( status( kTwoSigned ), roles() ), pdf, error ) );
   const QList<QList<PageText>> pages = pagesOf( pdf );
   ASSERT_EQ( pages.size(), 1 );
   ASSERT_GT( pages[0].size(), 10 );
   // Qt prints a document 2 cm from the edges of the paper.
   EXPECT_NEAR( pages[0][0].at.x(), 2 / 2.54 * 72, 1 );
   EXPECT_EQ( pages[0][0].clip, QRectF( 0, 0, 612, 792 ) );
}

TEST_F( US_GmpRendererPdf, FilesThatAreNotWrittenAreNamed )
{
   const QString missing = work.filePath( "no/such/dir/r.pdf" );
   QString       error;
   EXPECT_FALSE( US_GmpRenderer::writeReport( "<p>x</p>", "", status( kTwoSigned ), roles(), missing, error ) );
   EXPECT_TRUE( error.endsWith( missing ) ) << error.toStdString();
   error.clear();
   EXPECT_FALSE( US_GmpRenderer::writeSignatureSheet( "<p>x</p>", missing, error ) );
   EXPECT_EQ( error, "could not write " + missing );
   EXPECT_EQ( US_GmpRenderer::pageCount( missing ), 0 );
}

TEST( US_GmpRenderer, ParsingRolesReplacesTheEarlierNames )
{
   US_GmpRoles   r;
   QString       error;
   const QString names = R"(["1. A, B"])";
   ASSERT_TRUE( US_GmpRoles::parse( names, names, names, r, error ) );
   ASSERT_TRUE( US_GmpRoles::parse( names, names, names, r, error ) );
   EXPECT_EQ( r.operators, QStringList{ "1. A, B" } );
   EXPECT_EQ( r.reviewers, QStringList{ "1. A, B" } );
   EXPECT_EQ( r.approvers, QStringList{ "1. A, B" } );
   ASSERT_TRUE( US_GmpRoles::parse( "", "null", "[]", r, error ) );
   EXPECT_TRUE( r.operators.isEmpty() && r.reviewers.isEmpty() && r.approvers.isEmpty() );
}

TEST( US_GmpRenderer, RoleListErrorsNameTheList )
{
   const QStringList names = { "operatorListJson", "reviewersListJson", "approversListJson" };
   for ( int i = 0; i < names.size(); ++i )
   {
      US_GmpRoles r;
      QString     error;
      QStringList lists = { "[]", "[]", "[]" };
      lists[i]          = "{}";
      EXPECT_FALSE( US_GmpRoles::parse( lists[0], lists[1], lists[2], r, error ) );
      EXPECT_EQ( error, names[i] + " is not a JSON array" );
      lists[i] = "[1]";
      EXPECT_FALSE( US_GmpRoles::parse( lists[0], lists[1], lists[2], r, error ) );
      EXPECT_EQ( error, names[i] + " holds a value that is not a name" );
   }
}
} // namespace
