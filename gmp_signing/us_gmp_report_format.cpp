//! \file us_gmp_report_format.cpp
#include "us_gmp_report_format.h"

#include "us_gmp_pdf_composer.h"
#include "us_gmp_signing_operation.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

const char* const US_GmpReportFormat::recordFileName  = "report_format.json";
const char* const US_GmpReportFormat::basePdfFileName = "base_report.pdf";
const char* const US_GmpReportFormat::basePdfFormat   = "base-pdf-v1";

namespace
{
const char* const kRerender = "rerender";

//! A plain file name: no directory part, not "." or "..".
bool plainName( const QString& name )
{
   return !name.isEmpty() && !name.contains( '/' ) && !name.contains( '\\' ) && name != "." && name != "..";
}

//! A name signing writes or removes in the run directory, or the primary PDF \a pdfName.
bool reservedName( const QString& name, const QString& pdfName )
{
   return name == US_GmpReportFormat::recordFileName || name == US_GmpSigningOperation::sheetFileName ||
          name == US_GmpSigningOperation::htmlFileName || name == pdfName;
}

QByteArray sha256Of( const QString& path, bool& ok )
{
   QFile              file( path );
   QCryptographicHash hash( QCryptographicHash::Sha256 );
   ok = file.open( QIODevice::ReadOnly ) && hash.addData( &file );
   return hash.result().toHex();
}

US_GmpReportFormat::Status invalid( QString& error, const QString& why )
{
   error = QString( "%1: %2" ).arg( US_GmpReportFormat::recordFileName, why );
   return US_GmpReportFormat::Status::Invalid;
}
} // namespace

QStringList US_GmpReportFormat::supported()
{
   QStringList formats{ kRerender };
   if ( US_GmpPdfComposer::available() )
   {
      formats << basePdfFormat;
   }
   return formats;
}

US_GmpReportFormat::Status US_GmpReportFormat::read( const QString& runPath, const QStringList& members,
                                                     const QString& runDirectory, const QString& pdfName,
                                                     US_GmpReportFormat& format, QString& error )
{
   format      = US_GmpReportFormat();
   format.name = kRerender;
   if ( !members.contains( runDirectory + "/" + recordFileName ) )
   {
      return Status::Ok;
   }

   QFile file( QDir( runPath ).filePath( recordFileName ) );
   if ( !file.open( QIODevice::ReadOnly ) )
   {
      return invalid( error, "cannot be read" );
   }
   QJsonParseError     parse;
   const QJsonDocument doc = QJsonDocument::fromJson( file.readAll(), &parse );
   if ( parse.error != QJsonParseError::NoError || !doc.isObject() || !doc.object().value( "format" ).isString() )
   {
      return invalid( error, "not a format record" );
   }
   const QJsonObject o = doc.object();
   format.name         = o.value( "format" ).toString();
   if ( format.name != basePdfFormat )
   {
      format.kind = Kind::Unsupported;
      return Status::Ok;
   }

   format.basePdf       = o.value( "basePdf" ).toString();
   format.basePdfSha256 = o.value( "basePdfSha256" ).toString().toLatin1();
   format.bodyPages     = o.value( "bodyPages" ).toInt( 0 );
   static const QRegularExpression hex64( "^[0-9a-f]{64}$" );
   if ( !plainName( format.basePdf ) || !members.contains( runDirectory + "/" + format.basePdf ) )
   {
      return invalid( error, "the base PDF is not a file of the run directory" );
   }
   if ( reservedName( format.basePdf, pdfName ) )
   {
      return invalid( error, "the base PDF is named as a file signing writes: " + format.basePdf );
   }
   if ( !hex64.match( QString::fromLatin1( format.basePdfSha256 ) ).hasMatch() )
   {
      return invalid( error, "the base PDF digest is not a SHA-256" );
   }
   if ( format.bodyPages < 1 )
   {
      return invalid( error, "the base PDF has no pages" );
   }
   format.kind = US_GmpPdfComposer::available() ? Kind::BasePdf : Kind::Unsupported;
   return Status::Ok;
}

bool US_GmpReportFormat::writeBasePdfRecord( const QString& runPath, const QString& basePdfPath, const QString& pdfName,
                                             QString& error )
{
   if ( !plainName( pdfName ) || reservedName( pdfName, basePdfFileName ) )
   {
      error = "the primary PDF cannot be named " + pdfName;
      return false;
   }
   const int pages = US_GmpPdfComposer::pageCount( basePdfPath, error );
   if ( pages < 1 )
   {
      error = "the base PDF has no pages: " + error;
      return false;
   }
   bool             ok     = false;
   const QByteArray digest = sha256Of( basePdfPath, ok );
   const QDir       run( runPath );
   if ( !ok )
   {
      error = "cannot read " + basePdfPath;
      return false;
   }
   const QString source = QFileInfo( basePdfPath ).canonicalFilePath();
   for ( const QString& name : { QString( basePdfFileName ), pdfName } )
   {
      // The source already in place is kept, not removed and copied onto itself.
      if ( QFileInfo( run.filePath( name ) ).canonicalFilePath() == source )
      {
         continue;
      }
      QFile::remove( run.filePath( name ) );
      if ( !QFile::copy( basePdfPath, run.filePath( name ) ) )
      {
         error = "cannot write " + run.filePath( name );
         return false;
      }
   }
   const QJsonObject o{ { "format", basePdfFormat },
                        { "basePdf", basePdfFileName },
                        { "basePdfSha256", QString::fromLatin1( digest ) },
                        { "bodyPages", pages } };
   QFile record( run.filePath( recordFileName ) );
   if ( !record.open( QIODevice::WriteOnly | QIODevice::Truncate ) ||
        record.write( QJsonDocument( o ).toJson( QJsonDocument::Indented ) ) < 0 || !record.flush() )
   {
      error = "cannot write " + record.fileName();
      return false;
   }
   return true;
}
