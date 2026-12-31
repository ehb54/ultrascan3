//! \file us_gmp_pdf_composer.h
//! Appends signature pages to a base PDF without changing the base's pages.
#ifndef US_GMP_PDF_COMPOSER_H
#define US_GMP_PDF_COMPOSER_H

#include <QString>

//! PDF composition with qpdf.  The base PDF's objects are copied as stored,
//! streams undecoded, and the file ID is derived from the content, so the
//! same inputs give the same bytes.
class US_GmpPdfComposer
{
   public:
      //! True when this build has PDF composition.
      static bool available();

      //! Writes \a outPath: every page of \a basePath, then every page of
      //! \a appendPath.  A PDF that reads only with repairs is refused.
      static bool compose( const QString& basePath, const QString& appendPath, const QString& outPath, QString& error );

      //! True when \a count pages of \a aPath from page \a aFirst (0-based)
      //! hold the same objects as \a bPath's from \a bFirst: content streams,
      //! resources, fonts and images, streams compared as stored.
      static bool pagesMatch( const QString& aPath, int aFirst, const QString& bPath, int bFirst, int count,
                              QString& error );

      //! The page count of \a pdfPath, or -1 with \a error set.
      static int pageCount( const QString& pdfPath, QString& error );
};

#endif
