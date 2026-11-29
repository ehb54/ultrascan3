//! \file us_gmp_report_archive.h
//! The stored GMP report archive: a tar of the run directory.
#ifndef US_GMP_REPORT_ARCHIVE_H
#define US_GMP_REPORT_ARCHIVE_H

#include <QString>
#include <QStringList>

//! Reads, checks and rewrites the report archive (autoflowGMPReport.data).
//!
//! The archive holds one directory named after the run, with the primary
//! PDF, its images and, once signing has started, eSignatures.pdf.  The
//! primary PDF is chosen as the LIMS report viewer chooses it
//! (plugins/gmp-reports RunArchive.php), so both sign and show the same file.
class US_GmpReportArchive
{
   public:
      enum class Status
      {
         Ok,
         Invalid,   //!< unreadable, or a member that is unsafe or outside the run directory
         Missing    //!< no member at the primary PDF's path
      };

      //! The directory the desktop names a run's folder: a run name containing
      //! "combined" uses the text before the first "(", simplified; any other
      //! name is used as it is.
      static QString runDirectory( const QString& runName );

      //! "./a//b/" and "a/b" name the same member.
      static QString normalize( const QString& name );

      //! <run directory>/<pdfName>, or an empty string with \a error set when
      //! either is not a plain relative name.
      static QString memberPath( const QString& runName, const QString& pdfName, QString& error );

      //! Extracts \a archivePath into \a dir, which must exist and be empty.
      //!
      //! Nothing is extracted, and Invalid is returned, unless the whole
      //! archive reads cleanly and every member is a directory or a regular
      //! file, under \a runDirectory, with a relative name free of "..", and
      //! no two members have the same normalized name.  \a members receives
      //! the normalized names in archive order.
      static Status unpack( const QString& archivePath, const QString& runDirectory, const QString& dir,
                            QStringList& members, QString& error );

      //! The extracted primary PDF: the regular file at memberPath(), which
      //! must start with "%PDF-".
      static Status primaryPdf( const QString& dir, const QStringList& members, const QString& runName,
                                const QString& pdfName, QString& path, QString& error );

      //! Writes \a runDirectory under \a dir as a tar at \a archivePath: GNU
      //! format, members in name order, directories before their contents.
      static bool pack( const QString& dir, const QString& runDirectory, const QString& archivePath, QString& error );

      //! The normalized member names of a tar, in archive order, without
      //! extracting; false with \a error set when it cannot be read.
      static bool list( const QString& archivePath, QStringList& members, QString& error );
};

#endif
