//! \file us_gmp_signing_operation.h
//! Signs a GMP report: look up the operation, prepare, commit.
#ifndef US_GMP_SIGNING_OPERATION_H
#define US_GMP_SIGNING_OPERATION_H

#include "us_gmp_clock.h"
#include "us_gmp_sign_request.h"
#include "us_gmp_sign_result.h"
#include "us_gmp_signing_store.h"

#include <QString>

//! One signature, from the request to its receipt.
//!
//! A request whose operation ID is already recorded returns that record's
//! receipt, or request_mismatch if it was a different request, without
//! reading the report.  Otherwise the report is read, checked and rendered
//! holding no lock, and the store commits it only if nothing it read has
//! changed.  A commit whose outcome is unknown is resolved by looking the
//! operation up again.
//!
//! The archive's recorded format (US_GmpReportFormat) decides the signed PDF:
//! the stored HTML rendered again, or the immutable base PDF followed by the
//! signature pages.  A format this build cannot sign is refused before
//! anything is written.
//!
//! Rendering needs a QGuiApplication (the offscreen platform will do).
class US_GmpSigningOperation
{
   public:
      //! Each request works in a new private directory under \a workspaceDir,
      //! removed when it ends.
      US_GmpSigningOperation( IUS_GmpSigningStore& store, const IUS_Clock& clock, const QString& workspaceDir );

      US_GmpSignResult sign( const US_GmpSigner& signer, const US_GmpSignRequest& request );

      //! The name signing gives the signature sheet, beside the primary PDF.
      static const char* const sheetFileName;
      //! The report HTML, which the desktop removes before packing.
      static const char* const htmlFileName;

   private:
      US_GmpSignResult fromRecord( const US_GmpResult< US_GmpOperation >& found, const QByteArray& requestSha256 ) const;
      US_GmpSignResult prepareAndCommit( const US_GmpSigner& signer, const US_GmpSignRequest& request,
                                         const QByteArray& requestSha256, const QString& dir );

      IUS_GmpSigningStore& store;
      const IUS_Clock&     clock;
      QString              workspace;
};

#endif
