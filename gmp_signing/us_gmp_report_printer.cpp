//! \file us_gmp_report_printer.cpp
#include "us_gmp_report_printer.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QPainter>
#include <QPrinter>
#include <QTextDocument>

namespace
{
//! The font files fontFamily() loaded, regular and monospace.
QString& loadedFontFile( bool monospace )
{
   static QString regular;
   static QString mono;
   return monospace ? mono : regular;
}

double mmToPixels( QPrinter& printer, int mm )
{
   return mm * 0.039370147 * printer.resolution();
}

void paintPage( int pageNumber, int pageCount, QPainter* painter, QTextDocument* doc, const QRectF& textRect,
                qreal footerHeight, const QString& footer )
{
   painter->save();
   const QRectF textPageRect( 0, pageNumber * doc->pageSize().height(), doc->pageSize().width(), doc->pageSize().height() );
   painter->translate( 0, -textPageRect.top() );
   painter->translate( textRect.left(), textRect.top() );
   doc->drawContents( painter, textPageRect );
   painter->restore();

   QRectF footerRect = textRect;
   footerRect.setTop( textRect.bottom() );
   footerRect.setHeight( footerHeight );
   painter->setPen( Qt::blue );
   QFont     pfont               = painter->font();
   const int original_pfont_size = pfont.pointSize();
   pfont.setPointSize( int( original_pfont_size * 0.8 ) );
   painter->setFont( pfont );
   painter->drawText( footerRect, Qt::AlignLeft, footer );
   painter->drawText( footerRect, Qt::AlignVCenter | Qt::AlignRight, QObject::tr( "Page %1/%2" ).arg( pageNumber + 1 ).arg( pageCount ) );
   pfont.setPointSize( original_pfont_size );
   painter->setFont( pfont );
}
} // namespace

QString US_GmpReportPrinter::fontFamily( bool monospace )
{
   static QString regularFamily;
   static QString monoFamily;
   QString&       cached = monospace ? monoFamily : regularFamily;
   if ( !cached.isEmpty() )
   {
      return cached;
   }
   const QString fname          = monospace ? "DejaVuSansMono.ttf" : "DejaVuSans.ttf";
   const QString fallbackFamily = monospace ? "DejaVu Sans Mono" : "DejaVu Sans";
   QStringList   candidatePaths;
   candidatePaths << QCoreApplication::applicationDirPath() + "/fonts/" + fname
                  << QCoreApplication::applicationDirPath() + "/../fonts/" + fname
                  << qEnvironmentVariable( "ULTRASCAN3" ) + "/fonts/" + fname
                  << qEnvironmentVariable( "ULTRASCAN" ) + "/etc/fonts/" + fname;
   for ( const QString& path : candidatePaths )
   {
      if ( path.isEmpty() || !QFileInfo::exists( path ) )
      {
         continue;
      }
      const int fontId = QFontDatabase::addApplicationFont( path );
      if ( fontId == -1 )
      {
         continue;
      }
      const QStringList families = QFontDatabase::applicationFontFamilies( fontId );
      if ( !families.isEmpty() )
      {
         loadedFontFile( monospace ) = path;
         cached                      = families.at( 0 );
         return cached;
      }
   }
   qWarning() << "GMP report font file not found in" << candidatePaths << "; using the family name" << fallbackFamily;
   cached = fallbackFamily;
   return cached;
}

QString US_GmpReportPrinter::fontFile( bool monospace )
{
   fontFamily( monospace );
   return loadedFontFile( monospace );
}

bool US_GmpReportPrinter::print( const QString& html, const QString& pdfPath, const QString& footer, QString& error,
                                 const Progress& progress )
{
   QTextDocument textDocument;
   textDocument.setHtml( html );
   // The shipped font, so the same HTML paginates the same on every system.
   QFont font = textDocument.defaultFont();
   font.setFamily( fontFamily( false ) );
   font.setPointSize( 7 );
   textDocument.setDefaultFont( font );

   QPrinter printer( QPrinter::PrinterResolution );
   printer.setOutputFormat( QPrinter::PdfFormat );
   printer.setPageSize( QPageSize( QPageSize::Letter ) );
   printer.setOutputFileName( pdfPath );
   printer.setFullPage( true );

   const int textMargins = 12; // in millimeters
   QPainter  painter;
   if ( !painter.begin( &printer ) )
   {
      error = "could not start writing " + pdfPath;
      return false;
   }
   const QSizeF pageSize     = printer.pageLayout().paintRectPixels( printer.resolution() ).size();
   const double tm           = mmToPixels( printer, textMargins );
   const qreal  footerHeight = painter.fontMetrics().height();
   const QRectF textRect( tm, tm, pageSize.width() - 2 * tm, pageSize.height() - 2 * tm - footerHeight );
   textDocument.setPageSize( textRect.size() );

   const int pageCount = textDocument.pageCount();
   for ( int pageIndex = 0; pageIndex < pageCount; ++pageIndex )
   {
      if ( progress )
      {
         progress( pageIndex, pageCount );
      }
      if ( pageIndex > 0 && !printer.newPage() )
      {
         painter.end();
         error = "could not add a page to " + pdfPath;
         return false;
      }
      paintPage( pageIndex, pageCount, &painter, &textDocument, textRect, footerHeight, footer );
   }
   if ( !painter.end() )
   {
      error = "could not finish " + pdfPath;
      return false;
   }
   QFile pdf( pdfPath );
   if ( !pdf.open( QIODevice::ReadOnly ) || pdf.read( 5 ) != "%PDF-" )
   {
      error = "could not write " + pdfPath;
      return false;
   }
   return true;
}
