//! \file us_gmp_report_format.h
//! How a stored GMP report is signed: re-rendered from its HTML, or composed
//! from an immutable base PDF and the signature pages.
#ifndef US_GMP_REPORT_FORMAT_H
#define US_GMP_REPORT_FORMAT_H

#include <QByteArray>
#include <QString>
#include <QStringList>

//! The format recorded in a report archive.
//!
//! An archive without a format record is the original format: each signature
//! renders the stored HTML again with the signature sheet appended.  An
//! archive in the base PDF format holds, beside the primary PDF, a format
//! record (report_format.json) and the base PDF it names: the pages the
//! signers reviewed.  The base PDF and the record never change; each
//! signature writes the primary PDF again as the base PDF's pages followed
//! by the signature pages.
struct US_GmpReportFormat
{
   enum class Kind
   {
      Rerender,    //!< no format record
      BasePdf,     //!< base-pdf-v1
      Unsupported  //!< a format this build cannot sign
   };
   enum class Status
   {
      Ok,
      Invalid      //!< a format record that cannot be read or names an unsafe base PDF
   };

   Kind       kind = Kind::Rerender;
   QString    name;           //!< the recorded format name; "rerender" when there is no record
   QString    basePdf;        //!< the base PDF's file name in the run directory
   QByteArray basePdfSha256;  //!< lowercase hex
   int        bodyPages = 0;  //!< pages in the base PDF

   //! The format record's file name in the run directory.
   static const char* const recordFileName;
   //! The base PDF's file name that writeBasePdfRecord gives it.
   static const char* const basePdfFileName;
   //! The base PDF format's name.
   static const char* const basePdfFormat;

   //! The formats this build signs, by name.
   static QStringList supported();

   //! Reads the format of the run directory \a runPath extracted from an
   //! archive whose normalized members are \a members.  The base PDF may not
   //! be the primary PDF \a pdfName or any file signing writes or removes.
   static Status read( const QString& runPath, const QStringList& members, const QString& runDirectory,
                       const QString& pdfName, US_GmpReportFormat& format, QString& error );

   //! Makes \a runPath a base PDF report: copies \a basePdfPath to the base
   //! PDF and to the primary PDF \a pdfName, and writes the format record.
   static bool writeBasePdfRecord( const QString& runPath, const QString& basePdfPath, const QString& pdfName,
                                   QString& error );
};

#endif
