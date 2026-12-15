//! \file us_gmp_report_printer.h
//! Prints a GMP report's HTML to a PDF: the shipped font, Letter pages,
//! 12 mm margins and a footer with the page number.  Needs a QGuiApplication
//! (the offscreen platform will do).
#ifndef US_GMP_REPORT_PRINTER_H
#define US_GMP_REPORT_PRINTER_H

#include <QString>

#include <functional>

class US_GmpReportPrinter
{
   public:
      //! Called before each page with its index and the page count.
      using Progress = std::function< void( int page, int pageCount ) >;

      //! The family of the shipped DejaVu font, loaded on first use; the
      //! family name alone when the file cannot be found.
      static QString fontFamily( bool monospace );
      //! The font file fontFamily() loaded; empty when it used the family name alone.
      static QString fontFile( bool monospace );
      //! Prints \a html to \a pdfPath with \a footer at the left of each page.
      static bool print( const QString& html, const QString& pdfPath, const QString& footer, QString& error,
                         const Progress& progress = Progress() );
};

#endif
