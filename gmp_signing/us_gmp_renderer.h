//! \file us_gmp_renderer.h
//! The signed report's PDFs: the signature sheet and the primary report.
#ifndef US_GMP_RENDERER_H
#define US_GMP_RENDERER_H

#include "us_gmp_esign_status.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

//! The people assigned to a report, by role, from the e-sign record's
//! operatorListJson, reviewersListJson and approversListJson.
struct US_GmpRoles
{
   QStringList operators;
   QStringList reviewers;
   QStringList approvers;

   //! Parses the three lists.  A list that is not a JSON array of strings
   //! makes it return false with \a error set.
   static bool parse( const QString& operatorsJson, const QString& reviewersJson, const QString& approversJson,
                      US_GmpRoles& roles, QString& error );

   //! "Operator", "Reviewer" or "Approver" for a label listed exactly so, in
   //! that order of preference, or an empty string.
   QString roleOf( const QString& label ) const;
};

//! Renders the PDFs the desktop e-signer renders, with QTextDocument and
//! QPrinter.  It needs a QGuiApplication (the offscreen platform will do).
//!
//! The text is the desktop's, with these differences: comments and names are
//! HTML-escaped and a comment's line breaks are kept, so a comment reaches
//! the page as entered; a signer's name is everything after the first "." of
//! the label, not the text up to a second "."; and a role is found by exact
//! label, not by a substring of the list.
class US_GmpRenderer
{
   public:
      //! The "Electronic Signatures" section, one entry per signature.
      static QString signatureSheetHtml( const US_GmpEsignStatus& status, const US_GmpRoles& roles );

      //! Writes the signature sheet alone as a PDF (eSignatures.pdf).
      static bool writeSignatureSheet( const QString& sheetHtml, const QString& pdfPath, QString& error );

      //! The stored report HTML with its image paths pointed at \a runDir,
      //! where the archive's images were extracted.  The images' directory is
      //! the one the first <img src="...png"> names, as the desktop finds it.
      static QString reportHtmlFor( const QString& storedHtml, const QString& runDir );

      //! Writes the primary report: \a reportHtml followed by \a sheetHtml, on
      //! Letter pages with the signers and the page number in each footer.
      static bool writeReport( const QString& reportHtml, const QString& sheetHtml, const US_GmpEsignStatus& status,
                               const US_GmpRoles& roles, const QString& pdfPath, QString& error );

      //! The footer's signer lines, in signing order.
      static QStringList footerLines( const US_GmpEsignStatus& status, const US_GmpRoles& roles );

      //! The line on each signature page of a base PDF report that names the
      //! report pages the signatures are for.
      static QString signatureReference( const QString& runName, int bodyPages, const QByteArray& basePdfSha256 );

      //! A signature page's number, counted among the signature pages only.
      static QString signaturePageLabel( int page, int pageCount );

      //! The footer of each signature page: the signer lines, then \a reference.
      static QStringList signatureFooterLines( const US_GmpEsignStatus& status, const US_GmpRoles& roles,
                                               const QString& reference );

      //! Writes the signature pages of a base PDF report: \a sheetHtml on
      //! Letter pages with the signers, \a reference and the signature page
      //! number in each footer.
      static bool writeSignaturePages( const QString& sheetHtml, const US_GmpEsignStatus& status, const US_GmpRoles& roles,
                                       const QString& reference, const QString& pdfPath, QString& error );

      //! Pages in a PDF this class wrote: its page objects, counted from the
      //! file's bytes; 0 when it cannot be read.
      static int pageCount( const QString& pdfPath );
};

#endif
