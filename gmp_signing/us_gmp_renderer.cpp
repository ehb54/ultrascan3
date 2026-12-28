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
#include <QSaveFile>
#include <QTemporaryFile>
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

bool setUpPrinter( QPrinter& printer, QTemporaryFile& output, const QString& pdfPath, QString& error )
{
   if ( !output.open() )
   {
      error = "could not write " + pdfPath;
      return false;
   }
   output.close();
   printer.setOutputFormat( QPrinter::PdfFormat );
   printer.setPageSize( QPageSize( QPageSize::Letter ) );
   printer.setOutputFileName( output.fileName() );
   printer.setFullPage( true );
   return true;
}

// QPrinter can report success after a short write. Check the fresh output
// before replacing an existing PDF and check every write to its destination.
bool publishPdf( const QString& rendered, const QString& pdfPath, QString& error )
{
   QFile     pdf( rendered );
   QSaveFile destination( pdfPath );
   if ( pdf.open( QIODevice::ReadOnly ) && pdf.read( 5 ) == "%PDF-" && pdf.seek( qMax<qint64>( 0, pdf.size() - 64 ) ) &&
        pdf.readAll().trimmed().endsWith( "%%EOF" ) && pdf.seek( 0 ) && destination.open( QIODevice::WriteOnly ) )
   {
      while ( pdf.pos() < pdf.size() )
      {
         const QByteArray block = pdf.read( 64 * 1024 );
         if ( block.isEmpty() || destination.write( block ) != block.size() )
         {
            error = "could not write " + pdfPath;
            return false;
         }
      }
      if ( destination.commit() )
      {
         return true;
      }
   }
   error = "could not write " + pdfPath;
   return false;
}

void paintPage( int pageNumber, int pageCount, QPainter* painter, QTextDocument* doc,
                const QRectF& textRect, qreal footerHeight, const QStringList& footer )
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
   painter->drawText( footerRect, Qt::AlignVCenter | Qt::AlignRight, QObject::tr( "Page %1/%2" ).arg( pageNumber + 1 ).arg( pageCount ) );

   pfont.setPointSize( original_pfont_size );
   painter->setFont( pfont );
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

   QPrinter       printer( QPrinter::PrinterResolution );
   QTemporaryFile output( pdfPath + ".XXXXXX" );
   if ( !setUpPrinter( printer, output, pdfPath, error ) )
   {
      return false;
   }
   printer.setPageMargins( QMarginsF( 0, 0, 0, 0 ), QPageLayout::Millimeter );
   document.print( &printer );
   return publishPdf( output.fileName(), pdfPath, error );
}

QString US_GmpRenderer::reportHtmlFor( const QString& storedHtml, const QString& runDir )
{
   // Only relocate PNG sources under the first plot's directory. That
   // directory can also occur in the report text, links and other run names.
   static const QRegularExpression image( R"img(<img src="([^"]+\.png)")img" );
   auto                            matches = image.globalMatch( storedHtml );
   if ( !matches.hasNext() )
   {
      return storedHtml;
   }
   const QString first = matches.peekNext().captured( 1 );
   const auto    slash = first.lastIndexOf( '/' );
   if ( slash <= 0 )
   {
      return storedHtml;
   }
   const QString                 prefix = first.left( slash + 1 );
   QString                       report;
   decltype( storedHtml.size() ) copied = 0;
   while ( matches.hasNext() )
   {
      const auto match = matches.next();
      if ( match.captured( 1 ).startsWith( prefix ) )
      {
         report += storedHtml.mid( copied, match.capturedStart( 1 ) - copied );
         report += runDir.toHtmlEscaped();
         copied = match.capturedStart( 1 ) + slash;
      }
   }
   report += storedHtml.mid( copied );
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

bool US_GmpRenderer::writeReport( const QString&           reportHtml,
                                  const QString&           sheetHtml,
                                  const US_GmpEsignStatus& status,
                                  const US_GmpRoles&       roles,
                                  const QString&           pdfPath,
                                  QString&                 error )
{
   QTextDocument textDocument;
   textDocument.setHtml( reportHtml + sheetHtml );
   QFont font = textDocument.defaultFont();
   font.setPointSize( 7 );
   textDocument.setDefaultFont( font );

   QPrinter       printer( QPrinter::PrinterResolution );
   QTemporaryFile output( pdfPath + ".XXXXXX" );
   if ( !setUpPrinter( printer, output, pdfPath, error ) )
   {
      return false;
   }

   const QStringList footer      = footerLines( status, roles );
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
   // Keep the existing layout for a short footer. Reserve additional space
   // before pagination when the signer lines would extend past the page.
   const qreal  footerSpace  = qMax<qreal>( tm + footerHeight, footer.size() * footerHeight );
   const QRectF textRect( tm, tm, pageSize.width() - 2 * tm, pageSize.height() - tm - footerSpace );
   if ( textRect.height() < footerHeight )
   {
      painter.end();
      error = "signature footer leaves no room for the report in " + pdfPath;
      return false;
   }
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
      paintPage( pageIndex, pageCount, &painter, &textDocument, textRect, footerHeight, footer );
   }
   if ( !painter.end() )
   {
      error = "could not finish " + pdfPath;
      return false;
   }
   return publishPdf( output.fileName(), pdfPath, error );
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
