//! \file us_gmp_signing_operation.cpp
#include "us_gmp_signing_operation.h"

#include "us_gmp_esign_status.h"
#include "us_gmp_pdf_composer.h"
#include "us_gmp_renderer.h"
#include "us_gmp_report_archive.h"
#include "us_gmp_report_format.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTimeZone>

const char* const US_GmpSigningOperation::sheetFileName = "eSignatures.pdf";
const char* const US_GmpSigningOperation::htmlFileName  = "html_string.html";

namespace
{
US_GmpSignResult result( US_GmpOutcome outcome, const QString& reason, const QString& message )
{
   return US_GmpSignResult::make( outcome, reason, message );
}

QByteArray sha256Of( const QString& path, bool& ok )
{
   QFile              file( path );
   QCryptographicHash hash( QCryptographicHash::Sha256 );
   ok = file.open( QIODevice::ReadOnly ) && hash.addData( &file );
   return hash.result().toHex();
}

//! The recorded signature of \a personID in \a status, as already_signed.
bool alreadySigned( const US_GmpEsignStatus& status, int personID, US_GmpSignResult& out )
{
   for ( const US_GmpSignature& s : status.signatures() )
   {
      if ( US_GmpEsignStatus::personIdOf( s.label ) == personID )
      {
         out = result( US_GmpOutcome::Conflict, "already_signed",
                       QString( "Already signed: %1 at %2" ).arg( s.decision, s.timeDate ) );
         QString when = s.timeDate;
         when.remove( " (UTC)" );
         out.signedAt = QDateTime::fromString( when, "MM-dd-yyyy hh:mm:ss" );
         out.signedAt.setTimeZone( QTimeZone::utc() );
         out.allSigned = status.toSign().isEmpty();
         return true;
      }
   }
   return false;
}

US_GmpSignResult fromStore( US_GmpStoreStatus status, const QString& reason, const QString& error )
{
   switch ( status )
   {
      case US_GmpStoreStatus::Busy: return result( US_GmpOutcome::Busy, reason, error );
      case US_GmpStoreStatus::Changed:
         return result( US_GmpOutcome::Conflict, reason.isEmpty() ? "report_changed" : reason, error );
      case US_GmpStoreStatus::Refused: return result( US_GmpOutcome::NotEligible, reason, error );
      case US_GmpStoreStatus::Unknown: return result( US_GmpOutcome::OutcomeUnknown, reason, error );
      default: return result( US_GmpOutcome::Failed, reason, error );
   }
}
} // namespace

US_GmpSigningOperation::US_GmpSigningOperation( IUS_GmpSigningStore& store, const IUS_Clock& clock,
                                                const QString& workspaceDir )
   : store( store ), clock( clock ), workspace( workspaceDir )
{
}

US_GmpSignResult US_GmpSigningOperation::fromRecord( const US_GmpResult< US_GmpOperation >& found,
                                                     const QByteArray& requestSha256 ) const
{
   if ( found.value.requestSha256 != requestSha256 )
   {
      return result( US_GmpOutcome::Invalid, "request_mismatch",
                     "This operation ID was already used for a different request" );
   }
   return found.value.receipt;
}

US_GmpSignResult US_GmpSigningOperation::sign( const US_GmpSigner& signer, const US_GmpSignRequest& request )
{
   if ( request.operationID.isNull() || request.reportID <= 0 || request.autoflowID <= 0 || signer.personID <= 0 ||
        signer.personGUID.isEmpty() )
   {
      return result( US_GmpOutcome::Invalid, "", "The request is missing its operation, report, run or signer" );
   }
   const QByteArray requestSha256 = request.requestSha256( signer );

   // A recorded operation answers before anything else is read, so a retry
   // after a final signature still gets its receipt.
   const US_GmpResult< US_GmpOperation > found = store.findOperation( request.operationID );
   if ( found.status == US_GmpStoreStatus::Ok )
   {
      return fromRecord( found, requestSha256 );
   }
   if ( found.status != US_GmpStoreStatus::NotFound )
   {
      return fromStore( found.status == US_GmpStoreStatus::Busy ? found.status : US_GmpStoreStatus::Failed,
                        found.reason, "Could not look up the operation: " + found.error );
   }

   QTemporaryDir dir( QDir( workspace ).filePath( "sign-XXXXXX" ) );
   if ( !dir.isValid() )
   {
      return result( US_GmpOutcome::Failed, "workspace", "Could not create a work directory in " + workspace );
   }
   return prepareAndCommit( signer, request, requestSha256, dir.path() );
}

US_GmpSignResult US_GmpSigningOperation::prepareAndCommit( const US_GmpSigner& signer, const US_GmpSignRequest& request,
                                                           const QByteArray& requestSha256, const QString& dir )
{
   const QString downloads = QDir( dir ).filePath( "download" );
   const QString extracted = QDir( dir ).filePath( "run" );
   if ( !QDir().mkpath( downloads ) || !QDir().mkpath( extracted ) )
   {
      return result( US_GmpOutcome::Failed, "workspace", "Could not create a work directory in " + dir );
   }

   // Prepare: holding no lock, writing nothing.
   const US_GmpResult< US_GmpSnapshot > read = store.read( request.reportID, request.autoflowID, downloads );
   if ( read.status == US_GmpStoreStatus::NotFound )
   {
      return result( US_GmpOutcome::Invalid, "unknown_report", "No such report for this run" );
   }
   if ( read.status != US_GmpStoreStatus::Ok )
   {
      return fromStore( read.status, read.reason, "Could not read the report: " + read.error );
   }
   const US_GmpSnapshot& snap = read.value;
   QString               error;

   // Already signed answers before the PDF is compared: after a final
   // signature the PDF has changed, but the signature stands.
   US_GmpSignResult already;
   if ( snap.eSignID == 0 )
   {
      US_GmpEsignStatus history;
      if ( snap.hasHistory && US_GmpEsignStatus::parse( snap.historyStatusJson, history, error ) &&
           alreadySigned( history, signer.personID, already ) )
      {
         return already;
      }
      return snap.hasHistory ? result( US_GmpOutcome::NotEligible, "all_signed", "Every signature has been collected" )
                             : result( US_GmpOutcome::NotEligible, "not_listed", "Nobody is assigned to sign this report" );
   }

   US_GmpEsignStatus status;
   US_GmpRoles       roles;
   if ( !US_GmpEsignStatus::parse( snap.eSignStatusJson, status, error ) ||
        !US_GmpRoles::parse( snap.operatorsJson, snap.reviewersJson, snap.approversJson, roles, error ) )
   {
      return result( US_GmpOutcome::Failed, "esign_record_invalid", "The e-signature record cannot be read: " + error );
   }
   if ( alreadySigned( status, signer.personID, already ) )
   {
      return already;
   }

   // The archive and the PDF the signer reviewed.
   const QString runDir = US_GmpReportArchive::runDirectory( snap.runName );
   QStringList   members;
   if ( US_GmpReportArchive::unpack( snap.archivePath, runDir, extracted, members, error ) != US_GmpReportArchive::Status::Ok )
   {
      return result( US_GmpOutcome::Failed, "archive_invalid", "The report archive cannot be signed: " + error );
   }
   QString pdfPath;
   if ( US_GmpReportArchive::primaryPdf( extracted, members, snap.runName, snap.fileNamePdf, pdfPath, error ) !=
        US_GmpReportArchive::Status::Ok )
   {
      return result( US_GmpOutcome::Failed, "pdf_missing", "The report PDF cannot be found: " + error );
   }
   // The format decides how the signature is written; one this build cannot
   // write, or a base PDF that is not the recorded one, is refused here.
   const QString      runPath = QDir( extracted ).filePath( runDir );
   US_GmpReportFormat format;
   if ( US_GmpReportFormat::read( runPath, members, runDir, snap.fileNamePdf, format, error ) != US_GmpReportFormat::Status::Ok )
   {
      return result( US_GmpOutcome::Failed, "format_invalid", "The report's format record cannot be read: " + error );
   }
   if ( format.kind == US_GmpReportFormat::Kind::Unsupported )
   {
      return result( US_GmpOutcome::NotEligible, "unsupported_format",
                     QString( "This signer cannot sign reports in the format %1; it signs %2" )
                        .arg( format.name, US_GmpReportFormat::supported().join( ", " ) ) );
   }
   const QString basePath = QDir( runPath ).filePath( format.basePdf );
   if ( format.kind == US_GmpReportFormat::Kind::BasePdf )
   {
      // The archive's own record is not trusted alone; the store's digest decides.
      if ( snap.basePdfSha256.isEmpty() )
      {
         return result( US_GmpOutcome::NotEligible, "base_pdf_unrecorded",
                        "No published digest is recorded for the report's base PDF" );
      }
      bool             ok     = false;
      const QByteArray actual = sha256Of( basePath, ok );
      if ( !ok || actual != format.basePdfSha256 || actual != snap.basePdfSha256 )
      {
         return result( US_GmpOutcome::Failed, "base_pdf_changed", "The report's base PDF is not the one recorded" );
      }
   }

   if ( !request.reviewedPdfSha256.isEmpty() )
   {
      bool             ok     = false;
      const QByteArray actual = sha256Of( pdfPath, ok );
      if ( !ok )
      {
         return result( US_GmpOutcome::Failed, "pdf_unreadable", "The report PDF cannot be read" );
      }
      if ( actual != request.reviewedPdfSha256 )
      {
         return result( US_GmpOutcome::Conflict, "pdf_changed", "The report changed after it was reviewed" );
      }
   }

   switch ( status.eligibility( signer.personID ) )
   {
      case US_GmpEligibility::Eligible: break;
      case US_GmpEligibility::AllSigned:
         return result( US_GmpOutcome::NotEligible, "all_signed", "Every signature has been collected" );
      case US_GmpEligibility::NotListed:
         return result( US_GmpOutcome::NotEligible, "not_listed", "The signer is not assigned to this report" );
      case US_GmpEligibility::WrongOrder:
         return result( US_GmpOutcome::NotEligible, "wrong_order",
                        "Waiting for: " + status.waitingFor( signer.personID ).join( "; " ) );
      case US_GmpEligibility::AlreadySigned: return already;
   }

   // The new state, at the clock's time to the second.
   QDateTime signedAt = clock.nowUtc().toUTC();
   signedAt           = signedAt.addMSecs( -signedAt.time().msec() );
   const US_GmpEsignStatus updated = status.withSignature( signer.personID, request.decision, request.comment, signedAt );

   const QString sheetPath = QFileInfo( pdfPath ).dir().filePath( sheetFileName );
   const QString sheetHtml = US_GmpRenderer::signatureSheetHtml( updated, roles );
   if ( format.kind == US_GmpReportFormat::Kind::BasePdf )
   {
      // The base PDF's pages as stored, then the signature pages.
      const QString reference = US_GmpRenderer::signatureReference( snap.runName, format.bodyPages, format.basePdfSha256 );
      int           sheetPages = 0;
      if ( !US_GmpRenderer::writeSignaturePages( sheetHtml, updated, roles, reference, sheetPath, error ) ||
           ( sheetPages = US_GmpPdfComposer::pageCount( sheetPath, error ) ) < 1 ||
           !US_GmpPdfComposer::compose( basePath, sheetPath, pdfPath, error ) )
      {
         return result( US_GmpOutcome::Failed, "render_failed", "The signed report could not be rendered: " + error );
      }
      if ( US_GmpPdfComposer::pageCount( pdfPath, error ) != format.bodyPages + sheetPages ||
           !US_GmpPdfComposer::pagesMatch( basePath, 0, pdfPath, 0, format.bodyPages, error ) ||
           !US_GmpPdfComposer::pagesMatch( sheetPath, 0, pdfPath, format.bodyPages, sheetPages, error ) )
      {
         return result( US_GmpOutcome::Failed, "render_failed", "The signed report does not keep the report pages: " + error );
      }
   }
   else
   {
      // Render: the signature sheet beside the primary PDF, and the primary
      // PDF itself with the signatures appended and in each page's footer.
      QFile html( snap.htmlPath );
      if ( !html.open( QIODevice::ReadOnly ) )
      {
         return result( US_GmpOutcome::Failed, "report_html_unreadable", "The report HTML cannot be read" );
      }
      const QString storedHtml = QString::fromUtf8( html.readAll() );
      html.close();
      if ( storedHtml.trimmed().isEmpty() )
      {
         // Stored empty, it stays empty until the report is generated again.
         return result( US_GmpOutcome::NotEligible, "report_html_missing", "The report has no stored HTML" );
      }
      if ( !US_GmpRenderer::writeSignatureSheet( sheetHtml, sheetPath, error ) ||
           !US_GmpRenderer::writeReport( US_GmpRenderer::reportHtmlFor( storedHtml, runPath ), sheetHtml, updated, roles,
                                         pdfPath, error ) )
      {
         return result( US_GmpOutcome::Failed, "render_failed", "The signed report could not be rendered: " + error );
      }
   }
   QFile::remove( QDir( runPath ).filePath( htmlFileName ) );

   const QString archivePath = QDir( dir ).filePath( "signed.tar" );
   if ( !US_GmpReportArchive::pack( extracted, runDir, archivePath, error ) )
   {
      return result( US_GmpOutcome::Failed, "archive_write_failed", "The signed archive could not be written: " + error );
   }

   US_GmpPrepared prepared;
   prepared.operationID     = request.operationID;
   prepared.requestSha256   = requestSha256;
   prepared.signer          = signer;
   prepared.eSignStatusJson = updated.toJson();
   prepared.eSignStatusAll  = updated.statusAll();
   prepared.archivePath     = archivePath;
   prepared.sheetPath       = sheetPath;
   prepared.receipt         = result( US_GmpOutcome::Completed, "", "Signed" );
   prepared.receipt.signedAt     = signedAt;
   prepared.receipt.allSigned    = updated.toSign().isEmpty();
   prepared.receipt.nextSignerID = updated.toSign().isEmpty() ? 0 : US_GmpEsignStatus::personIdOf( updated.toSign().first() );

   // Commit, and resolve a duplicate or an unknown outcome from the record.
   const US_GmpResult< US_GmpSignResult > committed = store.commit( snap, prepared );
   if ( committed.status == US_GmpStoreStatus::Ok )
   {
      return committed.value;
   }
   if ( committed.status == US_GmpStoreStatus::Duplicate || committed.status == US_GmpStoreStatus::Unknown )
   {
      const US_GmpResult< US_GmpOperation > again = store.findOperation( request.operationID );
      if ( again.status == US_GmpStoreStatus::Ok )
      {
         return fromRecord( again, requestSha256 );
      }
      if ( again.status == US_GmpStoreStatus::NotFound && committed.status == US_GmpStoreStatus::Unknown )
      {
         return result( US_GmpOutcome::Failed, "not_committed", "The signature was not recorded: " + committed.error );
      }
      return result( US_GmpOutcome::OutcomeUnknown, "",
                     "Whether the signature was recorded is unknown: " + committed.error + "; " + again.error );
   }
   return fromStore( committed.status, committed.reason, committed.error );
}
