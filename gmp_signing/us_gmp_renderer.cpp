//! \file us_gmp_renderer.cpp
#include "us_gmp_renderer.h"

#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPrinter>
#include <QRegularExpression>
#include <QTextDocument>

namespace
{
bool parseList( const QString& json, const char* what, QStringList& list, QString& error )
{
   const QJsonDocument doc = QJsonDocument::fromJson( json.toUtf8() );
   list.clear();
   if ( json.trimmed().isEmpty() || json.trimmed() == "null" )
   {
      return true;
   }
   if ( !doc.isArray() )
   {
      error = QString( what ) + " is not a JSON array";
      return false;
   }
   for ( const QJsonValue& v : doc.array() )
   {
      if ( !v.isString() )
      {
         error = QString( what ) + " holds a value that is not a name";
         return false;
      }
      list << v.toString();
   }
   return true;
}

//! The name a label shows: everything after its first ".".
QString shownName( const QString& label )
{
   return label.section( '.', 1 ).trimmed();
}

//! Text for HTML, with line breaks kept.
QString html( const QString& text )
{
   return text.toHtmlEscaped().replace( "\r\n", "\n" ).replace( '\n', "<br>" );
}

double mmToPixels( const QPrinter& printer, int mm )
{
   return mm * 0.039370147 * printer.resolution();
}

void setUpPrinter( QPrinter& printer, const QString& pdfPath )
{
   printer.setOutputFormat( QPrinter::PdfFormat );
   printer.setPageSize( QPageSize( QPageSize::Letter ) );
   printer.setOutputFileName( pdfPath );
   printer.setFullPage( true );
}

bool written( const QString& pdfPath, QString& error )
{
   QFile pdf( pdfPath );
   if ( !pdf.open( QIODevice::ReadOnly ) || pdf.read( 5 ) != "%PDF-" )
   {
      error = "could not write " + pdfPath;
      return false;
   }
   return true;
}

void paintPage( int pageNumber, int pageCount, QPainter* painter, QTextDocument* doc,
                const QRectF& textRect, qreal footerHeight, const QStringList& footer, QString ( *label )( int, int ) )
{
   painter->save();
   // textPageRect is the rectangle in the coordinate system of the QTextDocument, in pixels,
   // and starting at (0,0) for the first page. Second page is at y=doc->pageSize().height().
   const QRectF textPageRect( 0, pageNumber * doc->pageSize().height(), doc->pageSize().width(), doc->pageSize().height() );
   // Clip the drawing so that the text of the other pages doesn't appear in the margins
   painter->setClipRect( textRect );
   // Translate so that 0,0 is now the page corner
   painter->translate( 0, -textPageRect.top() );
   // Translate so that 0,0 is the text rect corner
   painter->translate( textRect.left(), textRect.top() );
   doc->drawContents( painter, textPageRect );
   painter->restore();

   // Footer: the signers and the page number
   QRectF footerRect = textRect;
   footerRect.setTop( textRect.bottom() );
   footerRect.setHeight( footer.size() * footerHeight );

   painter->setPen( Qt::blue );
   QFont     pfont               = painter->font();
   const int original_pfont_size = pfont.pointSize();
   pfont.setPointSize( int( original_pfont_size * 0.8 ) );
   painter->setFont( pfont );

   painter->drawText( footerRect, Qt::AlignLeft, footer.join( "\n" ) );
   painter->drawText( footerRect, Qt::AlignVCenter | Qt::AlignRight, label( pageNumber + 1, pageCount ) );

   pfont.setPointSize( original_pfont_size );
   painter->setFont( pfont );
}

//! The page number in a report's footer.
QString reportPageLabel( int page, int pageCount )
{
   return QObject::tr( "Page %1/%2" ).arg( page ).arg( pageCount );
}

//! Writes \a html on Letter pages with \a footer and the page label in each
//! footer.
bool printPages( const QString& html, const QStringList& footer, QString ( *label )( int, int ), const QString& pdfPath,
                 QString& error )
{
   QTextDocument textDocument;
   textDocument.setHtml( html );
   QFont font = textDocument.defaultFont();
   font.setPointSize( 7 );
   textDocument.setDefaultFont( font );

   QPrinter printer( QPrinter::PrinterResolution );
   setUpPrinter( printer, pdfPath );

   const int         textMargins = 12; // in millimeters
   QPainter          painter;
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
      if ( pageIndex > 0 && !printer.newPage() )
      {
         painter.end();
         error = "could not add a page to " + pdfPath;
         return false;
      }
      paintPage( pageIndex, pageCount, &painter, &textDocument, textRect, footerHeight, footer, label );
   }
   if ( !painter.end() )
   {
      error = "could not finish " + pdfPath;
      return false;
   }
   return written( pdfPath, error );
}
} // namespace

bool US_GmpRoles::parse( const QString& operatorsJson, const QString& reviewersJson, const QString& approversJson,
                         US_GmpRoles& roles, QString& error )
{
   US_GmpRoles parsed;
   if ( !parseList( operatorsJson, "operatorListJson", parsed.operators, error ) ||
        !parseList( reviewersJson, "reviewersListJson", parsed.reviewers, error ) ||
        !parseList( approversJson, "approversListJson", parsed.approvers, error ) )
   {
      return false;
   }
   roles = parsed;
   return true;
}

QString US_GmpRoles::roleOf( const QString& label ) const
{
   if ( operators.contains( label ) )
   {
      return "Operator";
   }
   if ( reviewers.contains( label ) )
   {
      return "Reviewer";
   }
   if ( approvers.contains( label ) )
   {
      return "Approver";
   }
   return QString();
}

QString US_GmpRenderer::signatureSheetHtml( const US_GmpEsignStatus& status, const US_GmpRoles& roles )
{
   QString sheet = QObject::tr( "<p class=\"pagebreak \">\n" );
   sheet += QObject::tr( "<h2 align=left>Electronic Signatures:</h2>" );

   int counter = 0;
   for ( const US_GmpSignature& s : status.signatures() )
   {
      ++counter;
      sheet += QObject::tr( "<h3 style=\"margin-left:10px\">%1. %2</h3>" ).arg( QString::number( counter ), html( shownName( s.label ) ) );

      QString eStatus;
      if ( s.decision.contains( "NOT SIGNED" ) )
      {
         eStatus = "<td style=\"color:rgb(139, 128, 0);\"><b><i>" + html( s.decision ) + "</i></b></td>";
      }
      else if ( s.decision.contains( "Approve" ) )
      {
         eStatus = "<td style=\"color:green;\"><b><i>" + html( s.decision ) + "</i></b></td>";
      }
      else if ( s.decision.contains( "Reject" ) )
      {
         eStatus = "<td style=\"color:red;\"><b><i>" + html( s.decision ) + "</i></b></td>";
      }

      sheet += QObject::tr( "<table style=\"margin-left:30px\">"
                            "<tr><td>Role:        </td> <td> %1 </td></tr>"
                            "<tr><td>Status:      </td>      %2      </tr>"
                            "<tr><td>Comment:     </td> <td> %3 </td></tr>"
                            "<tr><td>e-Signed at: </td> <td> %4 </td></tr>"
                            "</table>" )
                     .arg( roles.roleOf( s.label ), eStatus, html( s.comment ), html( s.timeDate ) );
   }
   return sheet;
}

bool US_GmpRenderer::writeSignatureSheet( const QString& sheetHtml, const QString& pdfPath, QString& error )
{
   QTextDocument document;
   document.setHtml( sheetHtml );

   QPrinter printer( QPrinter::PrinterResolution );
   setUpPrinter( printer, pdfPath );
   printer.setPageMargins( QMarginsF( 0, 0, 0, 0 ), QPageLayout::Millimeter );
   document.print( &printer );
   return written( pdfPath, error );
}

QString US_GmpRenderer::reportHtmlFor( const QString& storedHtml, const QString& runDir )
{
   QString                       report = storedHtml;
   static const QRegularExpression image( "<img src=\"(.*)png\"" );
   const QRegularExpressionMatch match = image.match( report );
   if ( !match.hasMatch() )
   {
      return report;
   }
   // The directory part of the matched src, as the desktop takes it.
   QString path = match.captured( 0 ).split( ".png\"" )[ 0 ];
   path.replace( path.section( '/', -1 ), "" );
   const QStringList afterSrc = path.split( "src=\"" );
   if ( afterSrc.size() < 2 )
   {
      return report;
   }
   QString old_path = afterSrc[ 1 ];
   old_path.chop( 1 );
   if ( !old_path.isEmpty() )
   {
      report.replace( old_path, runDir );
   }
   return report;
}

QStringList US_GmpRenderer::footerLines( const US_GmpEsignStatus& status, const US_GmpRoles& roles )
{
   QStringList lines;
   for ( const US_GmpSignature& s : status.signatures() )
   {
      lines << shownName( s.label ) + "; Role: " + roles.roleOf( s.label ) + "; e-Signed (" + s.decision + ") on: " + s.timeDate;
   }
   return lines;
}

bool US_GmpRenderer::writeReport( const QString& reportHtml, const QString& sheetHtml, const US_GmpEsignStatus& status,
                                  const US_GmpRoles& roles, const QString& pdfPath, QString& error )
{
   return printPages( reportHtml + sheetHtml, footerLines( status, roles ), &reportPageLabel, pdfPath, error );
}

int US_GmpRenderer::pageCount( const QString& pdfPath )
{
   QFile pdf( pdfPath );
   if ( !pdf.open( QIODevice::ReadOnly ) )
   {
      return 0;
   }
   const QByteArray bytes = pdf.readAll();
   int              pages = 0;
   for ( int at = bytes.indexOf( "/Type /Page" ); at >= 0; at = bytes.indexOf( "/Type /Page", at + 1 ) )
   {
      if ( bytes.mid( at + 11, 1 ) != "s" )
      {
         ++pages;
      }
   }
   return pages;
}

QString US_GmpRenderer::signatureReference( const QString& runName, int bodyPages, const QByteArray& basePdfSha256 )
{
   return QString( "Signatures for report %1, report pages 1-%2, base PDF SHA-256 %3" )
      .arg( runName )
      .arg( bodyPages )
      .arg( QString::fromLatin1( basePdfSha256 ) );
}

QString US_GmpRenderer::signaturePageLabel( int page, int pageCount )
{
   return QString( "Signature page %1/%2" ).arg( page ).arg( pageCount );
}

QStringList US_GmpRenderer::signatureFooterLines( const US_GmpEsignStatus& status, const US_GmpRoles& roles,
                                                  const QString& reference )
{
   return footerLines( status, roles ) << reference;
}

bool US_GmpRenderer::writeSignaturePages( const QString& sheetHtml, const US_GmpEsignStatus& status,
                                          const US_GmpRoles& roles, const QString& reference, const QString& pdfPath,
                                          QString& error )
{
   return printPages( sheetHtml, signatureFooterLines( status, roles, reference ), &signaturePageLabel, pdfPath, error );
}
