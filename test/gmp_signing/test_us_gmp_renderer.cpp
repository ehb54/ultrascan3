//! \file test_us_gmp_renderer.cpp
// The signed report's PDFs.  The expected HTML is the desktop e-signer's
// template (write_pdf_eSignatures) filled in for the characterization run's
// signers; the differences from the desktop are each tested by name.
#include <gtest/gtest.h>

#include "us_gmp_renderer.h"

#include <QFile>
#include <QTemporaryDir>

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

TEST( US_GmpRenderer, SignatureReferenceNamesTheRunPagesAndBaseDigest )
{
   const QByteArray digest( 64, 'a' );
   EXPECT_EQ( US_GmpRenderer::signatureReference( "GMP-Run-Alpha", 12, digest ),
              QString( "Signatures for report GMP-Run-Alpha, report pages 1-12, base PDF SHA-256 " ) + digest );
}

TEST( US_GmpRenderer, SignaturePagesAreNumberedAmongThemselves )
{
   EXPECT_EQ( US_GmpRenderer::signaturePageLabel( 1, 2 ), QString( "Signature page 1/2" ) );
   EXPECT_EQ( US_GmpRenderer::signaturePageLabel( 2, 2 ), QString( "Signature page 2/2" ) );
}

TEST( US_GmpRenderer, SignaturePageFooterListsSignersThenTheReference )
{
   const QStringList lines = US_GmpRenderer::signatureFooterLines( status( kTwoSigned ), roles(), "REF" );
   ASSERT_EQ( lines.size(), 3 );
   EXPECT_EQ( lines.mid( 0, 2 ), US_GmpRenderer::footerLines( status( kTwoSigned ), roles() ) );
   EXPECT_EQ( lines.last(), QString( "REF" ) );
}

TEST_F( US_GmpRendererPdf, SignaturePagesFollowTheSheetsLength )
{
   const US_GmpEsignStatus s = status( kTwoSigned );
   QString                 error;
   const QString           one = work.filePath( "one.pdf" );
   ASSERT_TRUE( US_GmpRenderer::writeSignaturePages( US_GmpRenderer::signatureSheetHtml( s, roles() ), s, roles(), "REF", one,
                                                     error ) )
      << error.toStdString();
   EXPECT_EQ( US_GmpRenderer::pageCount( one ), 1 );

   QString sheet = US_GmpRenderer::signatureSheetHtml( s, roles() );
   for ( int i = 0; i < 300; ++i )
   {
      sheet += QString( "<p>Comment line %1</p>" ).arg( i );
   }
   const QString many = work.filePath( "many.pdf" );
   ASSERT_TRUE( US_GmpRenderer::writeSignaturePages( sheet, s, roles(), "REF", many, error ) ) << error.toStdString();
   EXPECT_GT( US_GmpRenderer::pageCount( many ), 2 );
   EXPECT_FALSE( US_GmpRenderer::writeSignaturePages( sheet, s, roles(), "REF", work.filePath( "no/such/dir/p.pdf" ), error ) );
}

TEST_F( US_GmpRendererPdf, UnwritablePathFails )
{
   QString error;
   EXPECT_FALSE(
      US_GmpRenderer::writeReport( "<p>x</p>", "", status( kTwoSigned ), roles(), work.filePath( "no/such/dir/r.pdf" ), error ) );
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_FALSE( US_GmpRenderer::writeSignatureSheet( "<p>x</p>", work.filePath( "no/such/dir/s.pdf" ), error ) );
}
} // namespace
