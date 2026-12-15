//! \file us_gmp_report_document.cpp
#include "us_gmp_report_document.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QUrl>

const QString US_GmpReportBundle::assetToken = "{{gmp-report-assets}}/";

namespace
{
const QRegularExpression kMarker( "<!--gmp-section id=\"([a-z0-9_]+)\" instance=\"([^\"]*)\"-->" );
const QRegularExpression kSectionId( "^[a-z0-9_]+$" );
const QRegularExpression kAssetName( "^[A-Za-z0-9][A-Za-z0-9._ ()\\[\\]+,=-]*$" );

QString escaped( const QString& text )
{
   return text.toHtmlEscaped().replace( "\n", "<br>\n" );
}

bool readFile( const QString& path, QByteArray& bytes, QString& error )
{
   QFile f( path );
   if ( !f.open( QIODevice::ReadOnly ) )
   {
      error = "could not read " + path;
      return false;
   }
   bytes = f.readAll();
   return true;
}
} // namespace

QString US_GmpReportMarkers::start( const QString& id, const QString& instance )
{
   return QString( "<!--gmp-section id=\"%1\" instance=\"%2\"-->" )
      .arg( id, QString::fromLatin1( QUrl::toPercentEncoding( instance, "/|. " ) ) );
}

QString US_GmpReportMarkers::strip( const QString& html )
{
   QString out = html;
   return out.remove( kMarker );
}

QList< US_GmpReportSection > US_GmpReportMarkers::split( const QString& html )
{
   QList< US_GmpReportSection > sections;
   US_GmpReportSection          current{ "document_head", QString(), QString() };
   int                          at = 0;
   for ( auto it = kMarker.globalMatch( html ); it.hasNext(); )
   {
      const QRegularExpressionMatch m = it.next();
      current.html += html.mid( at, m.capturedStart() - at );
      if ( !current.html.isEmpty() || current.id != "document_head" )
      {
         sections << current;
      }
      current = { m.captured( 1 ), QUrl::fromPercentEncoding( m.captured( 2 ).toLatin1() ), QString() };
      at      = m.capturedEnd();
   }
   current.html += html.mid( at );
   sections << current;
   return sections;
}

US_GmpReportBundle US_GmpReportBundle::capture( const QString& markedHtml, const QString& runDir, const QByteArray& results,
                                                const QJsonObject& metadata )
{
   US_GmpReportBundle b;
   b.results            = results;
   b.metadata           = metadata;
   const QString prefix = QDir( runDir ).absolutePath() + "/";
   const QRegularExpression ref( QRegularExpression::escape( assetToken ) + "([^\"'<>]+)" );
   QSet< QString > seen;
   for ( US_GmpReportSection s : US_GmpReportMarkers::split( markedHtml ) )
   {
      s.html.replace( prefix, assetToken );
      for ( auto it = ref.globalMatch( s.html ); it.hasNext(); )
      {
         const QString name = it.next().captured( 1 );
         if ( !seen.contains( name ) )
         {
            seen << name;
            b.assets << name;
         }
      }
      b.sections << s;
   }
   return b;
}

bool US_GmpReportBundle::write( const QString& dir, const QString& runDir, QString& error ) const
{
   QDir out( dir );
   if ( !out.mkpath( "assets" ) )
   {
      error = "could not create " + dir + "/assets";
      return false;
   }
   QJsonArray sectionsJson;
   for ( const US_GmpReportSection& s : sections )
   {
      sectionsJson.append( QJsonObject{ { "id", s.id }, { "instance", s.instance }, { "html", s.html } } );
   }
   QJsonArray assetsJson;
   for ( const QString& a : assets )
   {
      if ( !kAssetName.match( a ).hasMatch() )
      {
         error = "an image name the bundle cannot hold: " + a;
         return false;
      }
      const QString to = out.filePath( "assets/" + a );
      QFile::remove( to );
      if ( !QFile::copy( QDir( runDir ).filePath( a ), to ) )
      {
         error = "could not copy the image " + a;
         return false;
      }
      assetsJson.append( a );
   }
   const QJsonObject doc{ { "format", formatVersion },
                          { "metadata", metadata },
                          { "results", QString::fromUtf8( results ) },
                          { "assets", assetsJson },
                          { "sections", sectionsJson } };
   QFile f( out.filePath( "bundle.json" ) );
   const QByteArray bytes = QJsonDocument( doc ).toJson( QJsonDocument::Indented );
   if ( !f.open( QIODevice::WriteOnly ) || f.write( bytes ) != bytes.size() )
   {
      error = "could not write " + f.fileName();
      return false;
   }
   return true;
}

bool US_GmpReportBundle::read( const QString& dir, US_GmpReportBundle& bundle, QString& error )
{
   QByteArray bytes;
   if ( !readFile( QDir( dir ).filePath( "bundle.json" ), bytes, error ) )
   {
      return false;
   }
   QJsonParseError parse;
   const QJsonObject doc = QJsonDocument::fromJson( bytes, &parse ).object();
   if ( parse.error != QJsonParseError::NoError )
   {
      error = "bundle.json is not JSON: " + parse.errorString();
      return false;
   }
   if ( doc.value( "format" ).toInt() != formatVersion )
   {
      error = QString( "bundle format %1 is not supported" ).arg( doc.value( "format" ).toVariant().toString() );
      return false;
   }
   US_GmpReportBundle b;
   b.metadata = doc.value( "metadata" ).toObject();
   b.results  = doc.value( "results" ).toString().toUtf8();
   for ( const QJsonValue& v : doc.value( "assets" ).toArray() )
   {
      const QString a = v.toString();
      if ( !kAssetName.match( a ).hasMatch() || !QFileInfo( QDir( dir ).filePath( "assets/" + a ) ).isFile() )
      {
         error = "the bundle's image is missing or misnamed: " + a;
         return false;
      }
      b.assets << a;
   }
   for ( const QJsonValue& v : doc.value( "sections" ).toArray() )
   {
      const QJsonObject s = v.toObject();
      if ( !kSectionId.match( s.value( "id" ).toString() ).hasMatch() )
      {
         error = "a section without a valid ID";
         return false;
      }
      b.sections << US_GmpReportSection{ s.value( "id" ).toString(), s.value( "instance" ).toString(),
                                         s.value( "html" ).toString() };
   }
   if ( b.sections.isEmpty() )
   {
      error = "the bundle has no sections";
      return false;
   }
   bundle = b;
   return true;
}

QByteArray US_GmpReportBundle::digest( const QString& dir, QString& error )
{
   US_GmpReportBundle b;
   if ( !read( dir, b, error ) )
   {
      return QByteArray();
   }
   QCryptographicHash hash( QCryptographicHash::Sha256 );
   QByteArray         bytes;
   if ( !readFile( QDir( dir ).filePath( "bundle.json" ), bytes, error ) )
   {
      return QByteArray();
   }
   hash.addData( QCryptographicHash::hash( bytes, QCryptographicHash::Sha256 ) );
   for ( const QString& a : b.assets )
   {
      if ( !readFile( QDir( dir ).filePath( "assets/" + a ), bytes, error ) )
      {
         return QByteArray();
      }
      hash.addData( a.toUtf8() + '\0' );
      hash.addData( QCryptographicHash::hash( bytes, QCryptographicHash::Sha256 ) );
   }
   return hash.result().toHex();
}

bool US_GmpReportBundle::pack( const QString& dir, QByteArray& archive, QString& error )
{
   QTemporaryDir work;
   if ( !work.isValid() )
   {
      error = "no temporary directory: " + work.errorString();
      return false;
   }
   const QString path = work.filePath( "bundle.tar" );
   QProcess      tar;
   tar.start( "tar", QStringList() << "-cf" << path << "-C" << dir << "." );
   QFile packed( path );
   if ( !tar.waitForFinished( 300000 ) || tar.exitStatus() != QProcess::NormalExit || tar.exitCode() != 0 )
   {
      error = "tar failed: " + QString::fromUtf8( tar.readAllStandardError() ) + tar.errorString();
      return false;
   }
   if ( !packed.open( QIODevice::ReadOnly ) )
   {
      error = path + ": " + packed.errorString();
      return false;
   }
   archive = packed.readAll();
   return true;
}

QStringList US_GmpReportBundle::sectionIds() const
{
   QStringList ids;
   for ( const US_GmpReportSection& s : sections )
   {
      if ( !ids.contains( s.id ) )
      {
         ids << s.id;
      }
   }
   return ids;
}

US_GmpReportLayout US_GmpReportLayout::standard()
{
   US_GmpReportLayout l;
   l.name    = "standard";
   l.version = "1";
   return l;
}

bool US_GmpReportLayout::parse( const QByteArray& json, US_GmpReportLayout& layout, QString& error )
{
   QJsonParseError   parseError;
   const QJsonObject doc = QJsonDocument::fromJson( json, &parseError ).object();
   if ( parseError.error != QJsonParseError::NoError )
   {
      error = "the layout is not JSON: " + parseError.errorString();
      return false;
   }
   static const QStringList kTypes{ "section", "remaining_sections", "heading", "text", "image", "page_break", "interpretation" };
   US_GmpReportLayout       l;
   l.name    = doc.value( "name" ).toString();
   l.version = doc.value( "version" ).toVariant().toString();
   QSet< QString > named, fieldIds;
   for ( const QJsonValue& v : doc.value( "items" ).toArray() )
   {
      const QJsonObject o = v.toObject();
      Item              item;
      item.type     = o.value( "type" ).toString();
      item.id       = o.value( "id" ).toString();
      item.text     = o.value( "text" ).toString();
      item.asset    = o.value( "asset" ).toString();
      item.caption  = o.value( "caption" ).toString();
      item.required = o.value( "required" ).toBool();
      if ( !kTypes.contains( item.type ) )
      {
         error = "unknown layout item type: " + item.type;
         return false;
      }
      if ( ( item.type == "section" || item.type == "interpretation" ) && !kSectionId.match( item.id ).hasMatch() )
      {
         error = "a " + item.type + " item needs an ID of lowercase letters, digits and underscores";
         return false;
      }
      if ( item.type == "section" && ( named.contains( item.id ) ) )
      {
         error = "the section " + item.id + " is placed twice";
         return false;
      }
      if ( item.type == "interpretation" && fieldIds.contains( item.id ) )
      {
         error = "the field " + item.id + " is placed twice";
         return false;
      }
      if ( item.type == "image" && !kAssetName.match( item.asset ).hasMatch() )
      {
         error = "an image item needs a plain file name";
         return false;
      }
      if ( item.type == "section" )
      {
         named << item.id;
      }
      else if ( item.type == "interpretation" )
      {
         fieldIds << item.id;
      }
      l.items << item;
   }
   if ( l.items.isEmpty() )
   {
      error = "the layout has no items";
      return false;
   }
   layout = l;
   return true;
}

bool US_GmpReportBuilder::html( const US_GmpReportBundle& bundle, const US_GmpReportLayout& layout,
                                const QMap< QString, QString >& fields, const QString& assetsDir,
                                const QString& templateAssetsDir, QString& html, QString& error )
{
   const QString assets = QDir( assetsDir ).absolutePath() + "/";
   QString       out;
   if ( layout.isStandard() )
   {
      for ( const US_GmpReportSection& s : bundle.sections )
      {
         out += s.html;
      }
      html = out.replace( US_GmpReportBundle::assetToken, assets );
      return true;
   }

   QSet< QString > named;
   bool            remaining = false;
   for ( const US_GmpReportLayout::Item& item : layout.items )
   {
      if ( item.type == "section" )
      {
         named << item.id;
      }
      remaining = remaining || item.type == "remaining_sections";
   }
   if ( !remaining )
   {
      for ( const QString& id : bundle.sectionIds() )
      {
         if ( !named.contains( id ) )
         {
            error = "the layout leaves out the section " + id;
            return false;
         }
      }
   }

   bool breakNext = false;
   auto place     = [&]( const QString& part )
   {
      out += breakNext ? "<div style=\"page-break-before: always\">" + part + "</div>\n" : part;
      breakNext = false;
   };
   for ( const US_GmpReportLayout::Item& item : layout.items )
   {
      if ( item.type == "section" )
      {
         QString part;
         for ( const US_GmpReportSection& s : bundle.sections )
         {
            if ( s.id == item.id )
            {
               part += s.html;
            }
         }
         if ( part.isEmpty() && item.required )
         {
            error = "the report has no " + item.id + " section, which the layout requires";
            return false;
         }
         if ( !part.isEmpty() )
         {
            place( part );
         }
      }
      else if ( item.type == "remaining_sections" )
      {
         QString part;
         for ( const US_GmpReportSection& s : bundle.sections )
         {
            if ( !named.contains( s.id ) )
            {
               part += s.html;
            }
         }
         if ( !part.isEmpty() )
         {
            place( part );
         }
      }
      else if ( item.type == "heading" )
      {
         place( "<h3>" + escaped( item.text ) + "</h3>\n" );
      }
      else if ( item.type == "text" )
      {
         place( "<p>" + escaped( item.text ) + "</p>\n" );
      }
      else if ( item.type == "image" )
      {
         const QString path = QDir( templateAssetsDir ).absoluteFilePath( item.asset );
         if ( templateAssetsDir.isEmpty() || !QFileInfo( path ).isFile() )
         {
            error = "the layout's image is missing: " + item.asset;
            return false;
         }
         QString part = "<div align=center><img src=\"" + path.toHtmlEscaped() + "\">";
         if ( !item.caption.isEmpty() )
         {
            part += "<br><i>" + escaped( item.caption ) + "</i>";
         }
         place( part + "</div>\n" );
      }
      else if ( item.type == "page_break" )
      {
         breakNext = true;
      }
      else if ( item.type == "interpretation" )
      {
         const QString text = fields.value( item.id ).trimmed();
         if ( text.isEmpty() && item.required )
         {
            error = "the field " + item.id + " is required";
            return false;
         }
         QString part = item.text.isEmpty() ? QString() : "<h3>" + escaped( item.text ) + "</h3>\n";
         place( part + "<p>" + escaped( text ) + "</p>\n" );
      }
   }
   html = out.replace( US_GmpReportBundle::assetToken, assets );
   return true;
}
