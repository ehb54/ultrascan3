//! \file us_gmp_pdf_composer.cpp
#include "us_gmp_pdf_composer.h"

#include <QFile>

#ifdef US3_HAVE_QPDF
#include <qpdf/Buffer.hh>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFWriter.hh>

#include <cstring>
#include <exception>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{
//! Opens \a path, refusing a file that reads only with repairs.
bool open( QPDF& pdf, const QString& path, QString& error )
{
   pdf.setSuppressWarnings( true );
   pdf.processFile( QFile::encodeName( path ).constData() );
   if ( pdf.anyWarnings() )
   {
      error = path + " is damaged: " + QString::fromUtf8( pdf.getWarnings().front().what() );
      return false;
   }
   return true;
}

//! Compares two objects deeply, following references, streams by their
//! stored bytes.  A page's /Parent is skipped.
class Comparison
{
   public:
      bool same( QPDFObjectHandle a, QPDFObjectHandle b, const std::string& path )
      {
         if ( a.isIndirect() && b.isIndirect() &&
              !seen.insert( { a.getObjGen().unparse(), b.getObjGen().unparse() } ).second )
         {
            return true;
         }
         if ( a.getTypeCode() != b.getTypeCode() )
         {
            return differs( path, "type" );
         }
         if ( a.isStream() )
         {
            const auto ra = a.getRawStreamData();
            const auto rb = b.getRawStreamData();
            if ( ra->getSize() != rb->getSize() || std::memcmp( ra->getBuffer(), rb->getBuffer(), ra->getSize() ) != 0 )
            {
               return differs( path, "stream" );
            }
            return same( a.getDict(), b.getDict(), path );
         }
         if ( a.isDictionary() )
         {
            std::set< std::string > ka = a.getKeys();
            std::set< std::string > kb = b.getKeys();
            ka.erase( "/Parent" );
            kb.erase( "/Parent" );
            if ( ka != kb )
            {
               return differs( path, "keys" );
            }
            for ( const std::string& k : ka )
            {
               if ( !same( a.getKey( k ), b.getKey( k ), path + k ) )
               {
                  return false;
               }
            }
            return true;
         }
         if ( a.isArray() )
         {
            if ( a.getArrayNItems() != b.getArrayNItems() )
            {
               return differs( path, "array length" );
            }
            for ( int i = 0; i < a.getArrayNItems(); ++i )
            {
               if ( !same( a.getArrayItem( i ), b.getArrayItem( i ), path + "[" + std::to_string( i ) + "]" ) )
               {
                  return false;
               }
            }
            return true;
         }
         return a.unparseResolved() == b.unparseResolved() || differs( path, "value" );
      }

      QString difference;

   private:
      bool differs( const std::string& path, const char* what )
      {
         difference = QString( "%1 differs at %2" ).arg( what, QString::fromStdString( path ) );
         return false;
      }

      std::set< std::pair< std::string, std::string > > seen;
};
} // namespace

bool US_GmpPdfComposer::available()
{
   return true;
}

bool US_GmpPdfComposer::compose( const QString& basePath, const QString& appendPath, const QString& outPath, QString& error )
{
   QFile::remove( outPath );
   try
   {
      QPDF base;
      QPDF append;
      if ( !open( base, basePath, error ) || !open( append, appendPath, error ) )
      {
         return false;
      }
      QPDFPageDocumentHelper out( base );
      for ( QPDFPageObjectHelper& page : QPDFPageDocumentHelper( append ).getAllPages() )
      {
         out.addPage( page, false );
      }
      QPDFWriter writer( base, QFile::encodeName( outPath ).constData() );
      // Streams pass through as stored, and the ID follows the content.
      writer.setStreamDataMode( qpdf_s_preserve );
      writer.setDecodeLevel( qpdf_dl_none );
      writer.setDeterministicID( true );
      writer.write();
      if ( base.anyWarnings() || append.anyWarnings() )
      {
         QFile::remove( outPath );
         error = "composing " + outPath + " gave warnings";
         return false;
      }
   }
   catch ( const std::exception& e )
   {
      QFile::remove( outPath );
      error = "could not compose " + outPath + ": " + QString::fromStdString( e.what() );
      return false;
   }
   return true;
}

bool US_GmpPdfComposer::pagesMatch( const QString& aPath, int aFirst, const QString& bPath, int bFirst, int count,
                                    QString& error )
{
   try
   {
      QPDF a;
      QPDF b;
      if ( !open( a, aPath, error ) || !open( b, bPath, error ) )
      {
         return false;
      }
      const std::vector< QPDFPageObjectHelper > pa = QPDFPageDocumentHelper( a ).getAllPages();
      const std::vector< QPDFPageObjectHelper > pb = QPDFPageDocumentHelper( b ).getAllPages();
      if ( aFirst < 0 || bFirst < 0 || count < 0 || aFirst + count > int( pa.size() ) || bFirst + count > int( pb.size() ) )
      {
         error = "the pages to compare are out of range";
         return false;
      }
      for ( int i = 0; i < count; ++i )
      {
         Comparison c;
         QPDFObjectHandle pageA = pa[ aFirst + i ].getObjectHandle();
         QPDFObjectHandle pageB = pb[ bFirst + i ].getObjectHandle();
         if ( !c.same( pageA, pageB, "page" ) )
         {
            error = QString( "page %1 of %2 and page %3 of %4: %5" )
                       .arg( aFirst + i + 1 )
                       .arg( aPath )
                       .arg( bFirst + i + 1 )
                       .arg( bPath, c.difference );
            return false;
         }
      }
   }
   catch ( const std::exception& e )
   {
      error = "could not compare pages: " + QString::fromStdString( e.what() );
      return false;
   }
   return true;
}

int US_GmpPdfComposer::pageCount( const QString& pdfPath, QString& error )
{
   try
   {
      QPDF pdf;
      if ( !open( pdf, pdfPath, error ) )
      {
         return -1;
      }
      return int( QPDFPageDocumentHelper( pdf ).getAllPages().size() );
   }
   catch ( const std::exception& e )
   {
      error = "could not read " + pdfPath + ": " + QString::fromStdString( e.what() );
      return -1;
   }
}

#else

bool US_GmpPdfComposer::available()
{
   return false;
}

bool US_GmpPdfComposer::compose( const QString&, const QString&, const QString&, QString& error )
{
   error = "this build has no PDF composition";
   return false;
}

bool US_GmpPdfComposer::pagesMatch( const QString&, int, const QString&, int, int, QString& error )
{
   error = "this build has no PDF composition";
   return false;
}

int US_GmpPdfComposer::pageCount( const QString&, QString& error )
{
   error = "this build has no PDF composition";
   return -1;
}

#endif
