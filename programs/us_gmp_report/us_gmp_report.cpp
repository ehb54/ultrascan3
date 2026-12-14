//! \file us_gmp_report.cpp
//! Renders a GMP report from its captured bundle, for a caller that runs it as
//! a separate process.  It renders only: it reads no database and publishes
//! nothing.
//!
//!   us_gmp_report render   --bundle DIR [--layout FILE] [--template-assets DIR]
//!                          [--fields FILE] --output PDF [--html-output FILE]
//!                          [--archive TAR --run-name NAME --pdf-name FILE]
//!   us_gmp_report sections --bundle DIR
//!   us_gmp_report --version
//!
//! --layout is a layout's JSON (the standard layout when absent); --fields is
//! a JSON object of interpretation text by field ID.  Each command writes one
//! JSON result on stdout, with exit code 0 (done), 5 (invalid input) or 6
//! (failed).  A render result holds the SHA-256 of the bundle, layout, fields,
//! HTML and PDF, and the page count.  --archive also writes the report
//! archive in the signing library's base PDF format, with its SHA-256.
#include "us_defines.h"
#include "us_gmp_renderer.h"
#include "us_gmp_report_archive.h"
#include "us_gmp_report_format.h"
#include "us_gmp_report_document.h"
#include "us_gmp_report_printer.h"

#include <QCommandLineParser>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <cstdio>

namespace
{
//! The api version of the program contract.
const int kApi = 1;

int answer( QJsonObject result, int code )
{
   result.insert( "api", kApi );
   const QByteArray json = QJsonDocument( result ).toJson( QJsonDocument::Compact ) + "\n";
   std::fwrite( json.constData(), 1, static_cast< size_t >( json.size() ), stdout );
   std::fflush( stdout );
   return code;
}

int invalid( const QString& error )
{
   return answer( { { "status", "invalid" }, { "error", error } }, 5 );
}

int failed( const QString& error )
{
   return answer( { { "status", "failed" }, { "error", error } }, 6 );
}

QString sha256( const QByteArray& bytes )
{
   return QString::fromLatin1( QCryptographicHash::hash( bytes, QCryptographicHash::Sha256 ).toHex() );
}

bool readFile( const QString& path, QByteArray& bytes )
{
   QFile f( path );
   if ( !f.open( QIODevice::ReadOnly ) )
   {
      return false;
   }
   bytes = f.readAll();
   return true;
}

//! The bundle directory: the parent of the directory holding the program.
QString bundleRoot( const char* argv0 )
{
   QFileInfo     self( "/proc/self/exe" );
   const QString exe = self.exists() ? self.canonicalFilePath() : QFileInfo( QString::fromLocal8Bit( argv0 ) ).absoluteFilePath();
   return QFileInfo( exe ).dir().absolutePath().remove( QRegularExpression( "/bin$" ) );
}

//! Points Qt at the bundle's plugins and fonts, when it has them.
void useBundle( const QString& root )
{
   if ( qEnvironmentVariableIsEmpty( "QT_QPA_PLATFORM" ) )
   {
      qputenv( "QT_QPA_PLATFORM", "offscreen" );
   }
   if ( QDir( root + "/plugins" ).exists() )
   {
      qputenv( "QT_PLUGIN_PATH", QFile::encodeName( root + "/plugins" ) );
   }
   if ( QDir( root + "/fonts" ).exists() )
   {
      qputenv( "QT_QPA_FONTDIR", QFile::encodeName( root + "/fonts" ) );
   }
   if ( QFile::exists( root + "/fonts/fonts.conf" ) )
   {
      qputenv( "FONTCONFIG_FILE", QFile::encodeName( root + "/fonts/fonts.conf" ) );
   }
}

int sections( const QString& bundleDir )
{
   US_GmpReportBundle bundle;
   QString            error;
   if ( !US_GmpReportBundle::read( bundleDir, bundle, error ) )
   {
      return invalid( error );
   }
   QJsonArray list;
   for ( const US_GmpReportSection& s : bundle.sections )
   {
      list.append( QJsonObject{ { "id", s.id }, { "instance", s.instance } } );
   }
   return answer( { { "status", "ok" }, { "sections", list } }, 0 );
}

//! The report archive the signing library signs: the run directory with the
//! PDF as its base PDF, the HTML and the results.
bool writeArchive( const QCommandLineParser& parser, const US_GmpReportBundle& bundle, const QString& html,
                   const QString& pdfPath, QString& digest, QString& error )
{
   QTemporaryDir work;
   const QString runDirectory = US_GmpReportArchive::runDirectory( parser.value( "run-name" ) );
   const QString runPath      = QDir( work.path() ).filePath( runDirectory );
   if ( !work.isValid() || !QDir().mkpath( runPath ) )
   {
      error = "could not make the archive's run directory";
      return false;
   }
   if ( !US_GmpReportFormat::writeBasePdfRecord( runPath, pdfPath, parser.value( "pdf-name" ), error ) )
   {
      return false;
   }
   for ( const auto& file : { qMakePair( QString( "html_string.html" ), html.toUtf8() ),
                              qMakePair( QString( "results.json" ), bundle.results ) } )
   {
      if ( file.second.isEmpty() )
      {
         continue;
      }
      QFile f( QDir( runPath ).filePath( file.first ) );
      if ( !f.open( QIODevice::WriteOnly ) || f.write( file.second ) != file.second.size() )
      {
         error = "could not write " + file.first;
         return false;
      }
   }
   const QString archive = parser.value( "archive" );
   QFile::remove( archive );
   if ( !US_GmpReportArchive::pack( work.path(), runDirectory, archive, error ) )
   {
      return false;
   }
   QByteArray bytes;
   if ( !readFile( archive, bytes ) )
   {
      error = "could not read the archive back";
      return false;
   }
   digest = sha256( bytes );
   return true;
}

int render( const QCommandLineParser& parser )
{
   const QString bundleDir = parser.value( "bundle" );
   const QString output    = parser.value( "output" );
   if ( bundleDir.isEmpty() || output.isEmpty() )
   {
      return invalid( "render needs --bundle and --output" );
   }
   if ( parser.isSet( "archive" ) && ( parser.value( "run-name" ).isEmpty() || parser.value( "pdf-name" ).isEmpty() ) )
   {
      return invalid( "--archive needs --run-name and --pdf-name" );
   }
   US_GmpReportBundle bundle;
   QString            error;
   if ( !US_GmpReportBundle::read( bundleDir, bundle, error ) )
   {
      return invalid( error );
   }
   const QByteArray bundleDigest = US_GmpReportBundle::digest( bundleDir, error );
   if ( bundleDigest.isEmpty() )
   {
      return invalid( error );
   }

   US_GmpReportLayout layout = US_GmpReportLayout::standard();
   QByteArray         layoutBytes;
   if ( parser.isSet( "layout" ) )
   {
      if ( !readFile( parser.value( "layout" ), layoutBytes ) )
      {
         return invalid( "could not read the layout" );
      }
      if ( !US_GmpReportLayout::parse( layoutBytes, layout, error ) )
      {
         return invalid( error );
      }
   }

   QMap< QString, QString > fields;
   QByteArray               fieldBytes;
   if ( parser.isSet( "fields" ) )
   {
      QJsonParseError parse;
      if ( !readFile( parser.value( "fields" ), fieldBytes ) )
      {
         return invalid( "could not read the fields" );
      }
      const QJsonDocument doc = QJsonDocument::fromJson( fieldBytes, &parse );
      if ( parse.error != QJsonParseError::NoError || !doc.isObject() )
      {
         return invalid( "the fields are not a JSON object" );
      }
      const QJsonObject o = doc.object();
      for ( auto it = o.begin(); it != o.end(); ++it )
      {
         if ( !it.value().isString() )
         {
            return invalid( "the field " + it.key() + " is not text" );
         }
         fields.insert( it.key(), it.value().toString() );
      }
   }

   QString html;
   if ( !US_GmpReportBuilder::html( bundle, layout, fields, QDir( bundleDir ).filePath( "assets" ),
                                    parser.value( "template-assets" ), html, error ) )
   {
      return invalid( error );
   }
   const QString footer = bundle.metadata.value( "footer" ).toString( "Not e-Signed/Not Reviewed..." );
   if ( !US_GmpReportPrinter::print( html, output, footer, error ) )
   {
      return failed( error );
   }
   if ( parser.isSet( "html-output" ) )
   {
      QFile            f( parser.value( "html-output" ) );
      const QByteArray bytes = html.toUtf8();
      if ( !f.open( QIODevice::WriteOnly ) || f.write( bytes ) != bytes.size() )
      {
         return failed( "could not write the HTML" );
      }
   }
   QByteArray pdf;
   if ( !readFile( output, pdf ) )
   {
      return failed( "could not read the PDF back" );
   }
   QString archiveDigest;
   if ( parser.isSet( "archive" ) )
   {
      if ( !writeArchive( parser, bundle, html, output, archiveDigest, error ) )
      {
         return failed( error );
      }
   }
   return answer( { { "status", "ok" },
                    { "archive_sha256", archiveDigest },
                    { "layout", layout.name },
                    { "layout_version", layout.version },
                    { "bundle_sha256", QString::fromLatin1( bundleDigest ) },
                    { "layout_sha256", layoutBytes.isEmpty() ? QString() : sha256( layoutBytes ) },
                    { "fields_sha256", fieldBytes.isEmpty() ? QString() : sha256( fieldBytes ) },
                    { "html_sha256", sha256( html.toUtf8() ) },
                    { "pdf_sha256", sha256( pdf ) },
                    { "pages", US_GmpRenderer::pageCount( output ) } },
                  0 );
}
} // namespace

int main( int argc, char* argv[] )
{
   useBundle( bundleRoot( argv[ 0 ] ) );
   // fontconfig's cache goes in a directory removed on exit, never under HOME.
   QTemporaryDir cache;
   if ( cache.isValid() )
   {
      qputenv( "XDG_CACHE_HOME", QFile::encodeName( cache.path() ) );
   }

   QGuiApplication application( argc, argv );
   QCoreApplication::setApplicationName( "us_gmp_report" );
   QCoreApplication::setApplicationVersion( US_Version );

   QCommandLineParser parser;
   parser.setApplicationDescription( "Render a GMP report from its bundle." );
   parser.addOptions( { { "version", "Print the version and api as JSON" },
                        { "bundle", "The report bundle directory", "dir" },
                        { "layout", "The layout's JSON; standard when absent", "file" },
                        { "template-assets", "Directory of the layout's images", "dir" },
                        { "fields", "JSON object of interpretation text by field ID", "file" },
                        { "output", "The PDF to write", "file" },
                        { "html-output", "Also write the HTML rendered", "file" },
                        { "archive", "Also write the report archive", "file" },
                        { "run-name", "The run's name, for the archive", "name" },
                        { "pdf-name", "The report PDF's file name in the archive", "file" } } );
   parser.addPositionalArgument( "command", "render or sections" );
   if ( !parser.parse( QCoreApplication::arguments() ) )
   {
      return invalid( parser.errorText() );
   }
   if ( parser.isSet( "version" ) )
   {
      return answer( { { "status", "ok" }, { "version", QString( US_Version ) }, { "bundle_format", US_GmpReportBundle::formatVersion } },
                     0 );
   }
   const QStringList args = parser.positionalArguments();
   if ( args.size() != 1 )
   {
      return invalid( "one command: render or sections" );
   }
   if ( args[ 0 ] == "render" )
   {
      return render( parser );
   }
   if ( args[ 0 ] == "sections" )
   {
      return sections( parser.value( "bundle" ) );
   }
   return invalid( "unknown command: " + args[ 0 ] );
}
