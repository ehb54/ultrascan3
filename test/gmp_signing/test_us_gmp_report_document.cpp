//! \file test_us_gmp_report_document.cpp
// A GMP report's sections, its bundle and its layouts.
#include <gtest/gtest.h>

#include "us_gmp_renderer.h"
#include "us_gmp_report_document.h"
#include "us_gmp_report_printer.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

namespace
{
using M = US_GmpReportMarkers;

void writeFile( const QString& path, const QByteArray& bytes )
{
   QFile f( path );
   ASSERT_TRUE( f.open( QIODevice::WriteOnly ) ) << path.toStdString();
   f.write( bytes );
}

void writeImage( const QString& path, QColor color )
{
   QImage image( 40, 20, QImage::Format_RGB32 );
   image.fill( color );
   ASSERT_TRUE( image.save( path ) );
}

QStringList ids( const QList< US_GmpReportSection >& sections )
{
   QStringList out;
   for ( const US_GmpReportSection& s : sections )
   {
      out << s.id + ( s.instance.isEmpty() ? QString() : "@" + s.instance );
   }
   return out;
}

//! A report's marked HTML whose plot is in \a runDir.
QString markedReport( const QString& runDir )
{
   return "<html><head></head><body>" + M::start( "report_header" ) + "Created, today<br>" + M::start( "report_title" ) +
          "<h1>Report for Run</h1><p align=justify>" + M::start( "general_settings" ) + "<table><tr><td>Run</td></tr></table></p>" +
          M::start( "triple_model_summary", "1/A/260|2DSA-IT" ) + "<p class=\"pagebreak \">Summary 1A" +
          M::start( "triple_model_integration", "1/A/260|2DSA-IT" ) + "<h3>Integration Results</h3><table></table></p>" +
          M::start( "triple_model_fit_plots", "1/A/260|2DSA-IT" ) + "<div><img src=\"" + runDir + "/fit.1A.png\"></div>" +
          M::start( "triple_model_summary", "2/A/260|2DSA-IT" ) + "<p class=\"pagebreak \">Summary 2A" +
          M::start( "triple_model_integration", "2/A/260|2DSA-IT" ) + "<h3>Integration Results</h3><table></table></p>" +
          M::start( "report_footer" ) + "<div align=right>End of report</div>";
}

class US_GmpReportDocument : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         ASSERT_TRUE( work.isValid() );
         runDir = QDir( work.path() ).absoluteFilePath( "run" );
         QDir().mkpath( runDir );
         writeImage( runDir + "/fit.1A.png", Qt::red );
         bundleDir = work.filePath( "bundle" );
         marked    = markedReport( runDir );
         const US_GmpReportBundle b =
            US_GmpReportBundle::capture( marked, runDir, R"({"run":{}})", QJsonObject{ { "footer", "Not e-Signed/Not Reviewed..." } } );
         QString error;
         ASSERT_TRUE( b.write( bundleDir, runDir, error ) ) << error.toStdString();
         ASSERT_TRUE( US_GmpReportBundle::read( bundleDir, bundle, error ) ) << error.toStdString();
      }

      bool build( const QByteArray& layoutJson, QString& html, QString& error, const QMap< QString, QString >& fields = {},
                  const QString& templateAssets = QString() )
      {
         US_GmpReportLayout layout;
         if ( !US_GmpReportLayout::parse( layoutJson, layout, error ) )
         {
            return false;
         }
         return US_GmpReportBuilder::html( bundle, layout, fields, bundleDir + "/assets", templateAssets, html, error );
      }

      QTemporaryDir      work;
      QString            runDir, bundleDir, marked;
      US_GmpReportBundle bundle;
};
} // namespace

// Taken by reference, as Qt's templates and the release build's link take it
TEST( US_GmpReportBundle, FormatVersionHasADefinition )
{
   const int& version = US_GmpReportBundle::formatVersion;
   EXPECT_EQ( version, 1 );
}

TEST( US_GmpReportMarkers, SplitAndStripAgree )
{
   const QString                      html     = markedReport( "/r" );
   const QList< US_GmpReportSection > sections = M::split( html );
   EXPECT_EQ( ids( sections ),
              QStringList() << "document_head" << "report_header" << "report_title" << "general_settings"
                            << "triple_model_summary@1/A/260|2DSA-IT" << "triple_model_integration@1/A/260|2DSA-IT"
                            << "triple_model_fit_plots@1/A/260|2DSA-IT" << "triple_model_summary@2/A/260|2DSA-IT"
                            << "triple_model_integration@2/A/260|2DSA-IT" << "report_footer" );
   QString joined;
   for ( const US_GmpReportSection& s : sections )
   {
      joined += s.html;
   }
   EXPECT_EQ( joined, M::strip( html ) );
   EXPECT_FALSE( joined.contains( "gmp-section" ) );
}

TEST( US_GmpReportMarkers, InstanceKeysSurviveCharactersThatEndAComment )
{
   const QString                      instance = "run \"x\" --> 1A";
   const QList< US_GmpReportSection > sections = M::split( M::start( "combined_plots", instance ) + "<p>plots</p>" );
   ASSERT_EQ( sections.size(), 1 );
   EXPECT_EQ( sections[ 0 ].instance, instance );
   EXPECT_EQ( sections[ 0 ].html, "<p>plots</p>" );
}

TEST_F( US_GmpReportDocument, StandardLayoutPrintsTheReportsOwnHtml )
{
   QString html, error;
   ASSERT_TRUE( US_GmpReportBuilder::html( bundle, US_GmpReportLayout::standard(), {}, runDir, QString(), html, error ) );
   EXPECT_EQ( html, M::strip( marked ) );

   ASSERT_TRUE( US_GmpReportBuilder::html( bundle, US_GmpReportLayout::standard(), {}, bundleDir + "/assets", QString(), html, error ) );
   EXPECT_TRUE( html.contains( "src=\"" + QDir( bundleDir ).absolutePath() + "/assets/fit.1A.png\"" ) ) << html.toStdString();
   EXPECT_EQ( bundle.assets, QStringList{ "fit.1A.png" } );
   EXPECT_EQ( bundle.results, QByteArray( R"({"run":{}})" ) );
}

TEST_F( US_GmpReportDocument, DigestCoversTheImages )
{
   QString          error;
   const QByteArray before = US_GmpReportBundle::digest( bundleDir, error );
   ASSERT_EQ( before.size(), 64 ) << error.toStdString();
   writeImage( bundleDir + "/assets/fit.1A.png", Qt::blue );
   EXPECT_NE( US_GmpReportBundle::digest( bundleDir, error ), before );
}

TEST_F( US_GmpReportDocument, ReadRefusesAnotherFormatOrAMissingImage )
{
   QFile f( bundleDir + "/bundle.json" );
   ASSERT_TRUE( f.open( QIODevice::ReadOnly ) );
   QJsonObject doc = QJsonDocument::fromJson( f.readAll() ).object();
   f.close();
   QFile::remove( bundleDir + "/assets/fit.1A.png" );
   US_GmpReportBundle b;
   QString            error;
   EXPECT_FALSE( US_GmpReportBundle::read( bundleDir, b, error ) );
   EXPECT_TRUE( error.contains( "fit.1A.png" ) ) << error.toStdString();
   doc.insert( "format", 2 );
   writeFile( bundleDir + "/bundle.json", QJsonDocument( doc ).toJson() );
   EXPECT_FALSE( US_GmpReportBundle::read( bundleDir, b, error ) );
   EXPECT_TRUE( error.contains( "format 2" ) ) << error.toStdString();
}

TEST_F( US_GmpReportDocument, CustomLayoutMovesTheIntegrationTablesAndAddsAnInterpretation )
{
   QString html, error;
   ASSERT_TRUE( build( R"({"name":"Closing summary","version":"3","items":[
      {"type":"section","id":"document_head"},{"type":"section","id":"report_header"},{"type":"section","id":"report_title"},
      {"type":"heading","text":"Integration results first"},
      {"type":"section","id":"triple_model_integration","required":true},
      {"type":"remaining_sections"},
      {"type":"interpretation","id":"closing","text":"Analyst interpretation","required":true}]})",
                       html, error, { { "closing", "Ω within range <ok>\nsecond line" } } ) )
      << error.toStdString();
   const int integration1 = html.indexOf( "Integration Results" );
   const int summary1     = html.indexOf( "Summary 1A" );
   const int general      = html.indexOf( "<table><tr><td>Run</td>" );
   const int footer       = html.indexOf( "End of report" );
   const int closing      = html.indexOf( "Ω within range &lt;ok&gt;<br>\nsecond line" );
   EXPECT_LT( integration1, general );
   EXPECT_LT( general, summary1 );
   EXPECT_LT( footer, closing );
   EXPECT_EQ( html.count( "Integration Results" ), 2 );
   EXPECT_EQ( html.count( "End of report" ), 1 );
   EXPECT_FALSE( html.contains( "<ok>" ) );
}

TEST_F( US_GmpReportDocument, LayoutCannotDropASection )
{
   QString html, error;
   EXPECT_FALSE( build( R"({"items":[{"type":"section","id":"report_header"},{"type":"section","id":"report_title"}]})", html, error ) );
   EXPECT_TRUE( error.contains( "leaves out the section" ) ) << error.toStdString();
}

TEST_F( US_GmpReportDocument, AbsentSectionIsSkippedUnlessRequired )
{
   QString html, error;
   EXPECT_TRUE( build( R"({"items":[{"type":"section","id":"abde_channel"},{"type":"remaining_sections"}]})", html, error ) )
      << error.toStdString();
   EXPECT_EQ( html, M::strip( marked ).replace( runDir + "/", QDir( bundleDir ).absolutePath() + "/assets/" ) );
   EXPECT_FALSE(
      build( R"({"items":[{"type":"section","id":"abde_channel","required":true},{"type":"remaining_sections"}]})", html, error ) );
   EXPECT_TRUE( error.contains( "abde_channel" ) ) << error.toStdString();
}

TEST_F( US_GmpReportDocument, RequiredFieldMustBeFilled )
{
   QString html, error;
   EXPECT_FALSE( build( R"({"items":[{"type":"remaining_sections"},{"type":"interpretation","id":"closing","required":true}]})", html,
                        error, { { "closing", "  \n " } } ) );
   EXPECT_TRUE( error.contains( "closing" ) ) << error.toStdString();
}

TEST_F( US_GmpReportDocument, TemplateImagesComeOnlyFromTheTemplatesDirectory )
{
   QString html, error;
   EXPECT_FALSE( build( R"({"items":[{"type":"remaining_sections"},{"type":"image","asset":"../run/fit.1A.png"}]})", html, error ) );
   EXPECT_FALSE( build( R"({"items":[{"type":"remaining_sections"},{"type":"image","asset":"logo.png"}]})", html, error,
                        {}, work.filePath( "template" ) ) );
   QDir().mkpath( work.filePath( "template" ) );
   writeImage( work.filePath( "template/logo.png" ), Qt::green );
   ASSERT_TRUE( build( R"({"items":[{"type":"image","asset":"logo.png","caption":"Site & logo"},{"type":"remaining_sections"}]})",
                       html, error, {}, work.filePath( "template" ) ) )
      << error.toStdString();
   EXPECT_TRUE( html.contains( "<i>Site &amp; logo</i>" ) );
}

TEST_F( US_GmpReportDocument, LayoutParseRefusesWhatItCannotPlace )
{
   US_GmpReportLayout l;
   QString            error;
   EXPECT_FALSE( US_GmpReportLayout::parse( R"({"items":[{"type":"script"}]})", l, error ) );
   EXPECT_FALSE( US_GmpReportLayout::parse( R"({"items":[{"type":"section","id":"a"},{"type":"section","id":"a"}]})", l, error ) );
   EXPECT_FALSE( US_GmpReportLayout::parse( R"({"items":[{"type":"section","id":"Bad Id"}]})", l, error ) );
   EXPECT_FALSE( US_GmpReportLayout::parse( R"({"items":[]})", l, error ) );
   EXPECT_FALSE( US_GmpReportLayout::parse( "not json", l, error ) );
}

TEST_F( US_GmpReportDocument, PageBreakStartsANewPage )
{
   QString standard, broken, error;
   ASSERT_TRUE( US_GmpReportBuilder::html( bundle, US_GmpReportLayout::standard(), {}, bundleDir + "/assets", QString(), standard,
                                           error ) );
   ASSERT_TRUE( build( R"({"items":[{"type":"section","id":"document_head"},{"type":"section","id":"report_header"},
      {"type":"page_break"},{"type":"remaining_sections"}]})",
                       broken, error ) )
      << error.toStdString();
   const QString a = work.filePath( "a.pdf" ), b = work.filePath( "b.pdf" );
   ASSERT_TRUE( US_GmpReportPrinter::print( standard, a, "footer", error ) ) << error.toStdString();
   ASSERT_TRUE( US_GmpReportPrinter::print( broken, b, "footer", error ) ) << error.toStdString();
   EXPECT_EQ( US_GmpRenderer::pageCount( b ), US_GmpRenderer::pageCount( a ) + 1 );
}

TEST_F( US_GmpReportDocument, PrintingIsRepeatable )
{
   QString html, error;
   ASSERT_TRUE( US_GmpReportBuilder::html( bundle, US_GmpReportLayout::standard(), {}, bundleDir + "/assets", QString(), html, error ) );
   const QString a = work.filePath( "a.pdf" ), b = work.filePath( "b.pdf" );
   ASSERT_TRUE( US_GmpReportPrinter::print( html, a, "footer", error ) );
   ASSERT_TRUE( US_GmpReportPrinter::print( html, b, "footer", error ) );
   EXPECT_EQ( US_GmpRenderer::pageCount( a ), US_GmpRenderer::pageCount( b ) );
   EXPECT_GE( US_GmpRenderer::pageCount( a ), 1 );
}
