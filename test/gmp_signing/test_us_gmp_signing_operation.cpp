//! \file test_us_gmp_signing_operation.cpp
// Signing against the in-memory store: the lookup, prepare and commit rules,
// and what each refusal leaves behind (nothing).
#include "gmp_composition_required.h"
#include <gtest/gtest.h>

#include "fake_gmp_signing_store.h"
#include "us_gmp_pdf_composer.h"
#include "us_gmp_renderer.h"
#include "us_gmp_report_archive.h"
#include "us_gmp_report_format.h"
#include "us_gmp_signing_operation.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <QCryptographicHash>
#include <QTemporaryDir>
#include <QTimeZone>

namespace
{
const QString kFixtures = QString( GMP_SIGNING_FIXTURE_DIR ) + "/archives";
const int     kRun      = 345;
const int     kReport   = 12;
const int     kEsign    = 7;

class FixedClock : public IUS_Clock
{
   public:
      QDateTime now = QDateTime( QDate( 2026, 11, 29 ), QTime( 10, 0, 0, 250 ), QTimeZone::utc() );
      QDateTime nowUtc() const override
      {
         return now;
      }
};

QByteArray contents( const QString& path )
{
   QFile f( path );
   return f.open( QIODevice::ReadOnly ) ? f.readAll() : QByteArray();
}

QByteArray sha256( const QByteArray& bytes )
{
   return QCryptographicHash::hash( bytes, QCryptographicHash::Sha256 ).toHex();
}

US_GmpSigner signer( int id )
{
   return { id, QString( "00000000-0000-0000-0000-%1" ).arg( id, 12, 10, QChar( '0' ) ) };
}

class US_GmpSigningOperationTest : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         ASSERT_TRUE( work.isValid() );
         FakeGmpDb::Report r;
         r.id          = kReport;
         r.runID       = kRun;
         r.runName     = "GMP-Run-Alpha";
         r.fileNamePdf = "report_alpha.pdf";
         r.data        = contents( kFixtures + "/standard.tar" );
         ASSERT_FALSE( r.data.isEmpty() );
         r.html                    = "<h1>Report</h1><p>Body</p><img src=\"/home/op/ultrascan/reports/GMP-Run-Alpha/plot.png\">";
         r.version                 = 5;
         store.db.reports[kReport] = r;

         FakeGmpDb::Esign e;
         e.id                  = kEsign;
         e.runID               = kRun;
         e.operators           = R"(["1. Admin_UL4, Admin"])";
         e.reviewers           = R"(["103. Test, Level3"])";
         e.approvers           = R"(["102. Test, Level2"])";
         e.status              = R"({"signed":[],"to_sign":["1. Admin_UL4, Admin","103. Test, Level3","102. Test, Level2"]})";
         e.version             = 6;
         store.db.esigns[kRun] = e;

         store.db.stages[kRun] = FakeGmpDb::Stages();
         for ( int id : { 1, 103, 102, 50 } )
         {
            store.db.people[id] = { signer( id ).personGUID };
         }
         reviewedPdf = sha256( contents( kFixtures + "/expected/standard.pdf" ) );
      }

      US_GmpSignRequest request( const char* operationID = "6f1c1e5e-0000-4000-8000-000000000001" ) const
      {
         US_GmpSignRequest q;
         q.operationID       = QUuid( QString( operationID ) );
         q.reportID          = kReport;
         q.autoflowID        = kRun;
         q.reviewedPdfSha256 = reviewedPdf;
         q.decision          = US_GmpDecision::Approve;
         q.comment           = "Checked";
         q.confirmMethod     = "password";
         q.confirmedAt       = "2026-11-29T09:59:00Z";
         return q;
      }

      //! A request for whoever signs after a signature changed the PDF.
      US_GmpSignRequest requestAfter( const char* operationID ) const
      {
         US_GmpSignRequest q = request( operationID );
         q.reviewedPdfSha256.clear();
         return q;
      }

      US_GmpSignResult sign( int person, const US_GmpSignRequest& q )
      {
         US_GmpSigningOperation op( store, clock, work.path() );
         return op.sign( signer( person ), q );
      }

      //! Nothing changed since SetUp, apart from what reading does.
      void expectUnchanged()
      {
         EXPECT_TRUE( store.db.operations.isEmpty() );
         EXPECT_EQ( store.db.reports[kReport].version, 5 );
         ASSERT_TRUE( store.db.esigns.contains( kRun ) );
         EXPECT_EQ( store.db.esigns[kRun].version, 6 );
         EXPECT_TRUE( store.db.history.isEmpty() );
      }

      QStringList membersOf( const QByteArray& tar )
      {
         const QString path = work.filePath( "check.tar" );
         QFile         f( path );
         EXPECT_TRUE( f.open( QIODevice::WriteOnly ) );
         f.write( tar );
         f.close();
         QStringList members;
         QString     error;
         EXPECT_TRUE( US_GmpReportArchive::list( path, members, error ) ) << error.toStdString();
         return members;
      }

      QTemporaryDir       work;
      FakeGmpSigningStore store;
      FixedClock          clock;
      QByteArray          reviewedPdf;
};

TEST_F( US_GmpSigningOperationTest, FirstSignatureIsWrittenWhole )
{
   const US_GmpSignResult r = sign( 1, request() );
   ASSERT_EQ( r.outcome, US_GmpOutcome::Completed ) << r.reason.toStdString() << " " << r.message.toStdString();
   EXPECT_EQ( r.signedAt, QDateTime( QDate( 2026, 11, 29 ), QTime( 10, 0, 0 ), QTimeZone::utc() ) );
   EXPECT_FALSE( r.allSigned );
   EXPECT_EQ( r.nextSignerID, 103 );

   const FakeGmpDb::Esign& e = store.db.esigns[kRun];
   EXPECT_EQ( e.status,
              QString( R"j({"signed":[{"1. Admin_UL4, Admin":{"Comment":"Checked","Decision":"Approve",)j"
                       R"j("timeDate":"11-29-2026 10:00:00 (UTC)"}}],"to_sign":["103. Test, Level3","102. Test, Level2"]})j" ) );
   EXPECT_EQ( e.all, QString( "NO" ) );
   EXPECT_TRUE( e.data.startsWith( "%PDF-" ) );

   const QStringList members = membersOf( store.db.reports[kReport].data );
   EXPECT_TRUE( members.contains( "GMP-Run-Alpha/eSignatures.pdf" ) ) << members.join( " " ).toStdString();
   EXPECT_TRUE( members.contains( "GMP-Run-Alpha/report_alpha.pdf" ) );
   EXPECT_FALSE( members.contains( "GMP-Run-Alpha/html_string.html" ) );

   const QString key = request().operationID.toString( QUuid::WithoutBraces );
   ASSERT_TRUE( store.db.operations.contains( key ) );
   EXPECT_EQ( store.db.operations[key].requestSha256, request().requestSha256( signer( 1 ) ) );
   EXPECT_EQ( store.db.operations[key].receipt, r.toJson() );
}

TEST_F( US_GmpSigningOperationTest, RetryReturnsTheReceiptWithoutReadingTheReport )
{
   const US_GmpSignResult first = sign( 1, request() );
   ASSERT_EQ( first.outcome, US_GmpOutcome::Completed );
   const qint64 version = store.db.esigns[kRun].version;
   clock.now            = clock.now.addSecs( 3600 );

   const US_GmpSignResult again = sign( 1, request() );
   EXPECT_EQ( again.toJson(), first.toJson() );
   EXPECT_EQ( store.reads, 1 );
   EXPECT_EQ( store.commits, 1 );
   EXPECT_EQ( store.db.esigns[kRun].version, version );
}

TEST_F( US_GmpSigningOperationTest, SameOperationForAnotherRequestIsAMismatch )
{
   ASSERT_EQ( sign( 1, request() ).outcome, US_GmpOutcome::Completed );
   US_GmpSignRequest changed = request();
   changed.comment           = "Changed my mind";
   const US_GmpSignResult r  = sign( 1, changed );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Invalid );
   EXPECT_EQ( r.reason, QString( "request_mismatch" ) );
   EXPECT_EQ( r.exitCode(), 5 );
   EXPECT_EQ( store.commits, 1 );
}

TEST_F( US_GmpSigningOperationTest, FinalSignatureMovesTheRecordToHistory )
{
   ASSERT_EQ( sign( 1, request( "6f1c1e5e-0000-4000-8000-000000000001" ) ).outcome, US_GmpOutcome::Completed );
   ASSERT_EQ( sign( 103, requestAfter( "6f1c1e5e-0000-4000-8000-000000000002" ) ).outcome, US_GmpOutcome::Completed );
   const US_GmpSignResult last = sign( 102, requestAfter( "6f1c1e5e-0000-4000-8000-000000000003" ) );
   ASSERT_EQ( last.outcome, US_GmpOutcome::Completed ) << last.message.toStdString();
   EXPECT_TRUE( last.allSigned );
   EXPECT_EQ( last.nextSignerID, 0 );

   EXPECT_FALSE( store.db.esigns.contains( kRun ) );
   ASSERT_TRUE( store.db.history.contains( kRun ) );
   EXPECT_EQ( store.db.history[kRun].all, QString( "YES" ) );
   EXPECT_EQ( store.db.history[kRun].id, kEsign );
   EXPECT_TRUE( store.db.history[kRun].data.startsWith( "%PDF-" ) );

   // A retry after the record moved still gets its receipt.
   EXPECT_EQ( sign( 102, requestAfter( "6f1c1e5e-0000-4000-8000-000000000003" ) ).toJson(), last.toJson() );
}

TEST_F( US_GmpSigningOperationTest, SigningAgainIsAlreadySigned )
{
   ASSERT_EQ( sign( 1, request() ).outcome, US_GmpOutcome::Completed );
   const US_GmpSignResult r = sign( 1, request( "6f1c1e5e-0000-4000-8000-0000000000aa" ) );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Conflict );
   EXPECT_EQ( r.reason, QString( "already_signed" ) );
   EXPECT_EQ( r.signedAt, QDateTime( QDate( 2026, 11, 29 ), QTime( 10, 0, 0 ), QTimeZone::utc() ) );
   EXPECT_TRUE( r.message.contains( "Approve" ) );
   EXPECT_EQ( store.commits, 1 );
}

TEST_F( US_GmpSigningOperationTest, SigningAfterEveryoneSignedIsAlreadySignedFromHistory )
{
   ASSERT_EQ( sign( 1, request( "6f1c1e5e-0000-4000-8000-000000000001" ) ).outcome, US_GmpOutcome::Completed );
   ASSERT_EQ( sign( 103, requestAfter( "6f1c1e5e-0000-4000-8000-000000000002" ) ).outcome, US_GmpOutcome::Completed );
   ASSERT_EQ( sign( 102, requestAfter( "6f1c1e5e-0000-4000-8000-000000000003" ) ).outcome, US_GmpOutcome::Completed );

   EXPECT_EQ( sign( 103, requestAfter( "6f1c1e5e-0000-4000-8000-0000000000bb" ) ).reason, QString( "already_signed" ) );
   const US_GmpSignResult other = sign( 50, requestAfter( "6f1c1e5e-0000-4000-8000-0000000000cc" ) );
   EXPECT_EQ( other.outcome, US_GmpOutcome::NotEligible );
   EXPECT_EQ( other.reason, QString( "all_signed" ) );
}

TEST_F( US_GmpSigningOperationTest, OutOfOrderAndUnlistedSignersWriteNothing )
{
   const US_GmpSignResult early = sign( 102, request() );
   EXPECT_EQ( early.outcome, US_GmpOutcome::NotEligible );
   EXPECT_EQ( early.reason, QString( "wrong_order" ) );
   EXPECT_TRUE( early.message.contains( "1. Admin_UL4, Admin" ) );

   const US_GmpSignResult stranger = sign( 50, request( "6f1c1e5e-0000-4000-8000-000000000009" ) );
   EXPECT_EQ( stranger.outcome, US_GmpOutcome::NotEligible );
   EXPECT_EQ( stranger.reason, QString( "not_listed" ) );

   EXPECT_EQ( store.commits, 0 );
   expectUnchanged();
}

TEST_F( US_GmpSigningOperationTest, ReplacedPdfIsAConflict )
{
   US_GmpSignRequest q      = request();
   q.reviewedPdfSha256      = sha256( "another pdf" );
   const US_GmpSignResult r = sign( 1, q );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Conflict );
   EXPECT_EQ( r.reason, QString( "pdf_changed" ) );
   EXPECT_EQ( store.commits, 0 );
   expectUnchanged();
}

TEST_F( US_GmpSigningOperationTest, ReassignmentBetweenPrepareAndCommitIsAConflict )
{
   store.beforeCommit = [this]()
   {
      FakeGmpDb::Esign& e = store.db.esigns[kRun];
      e.reviewers         = R"(["50. Other, Person"])";
      e.status            = R"({"signed":[],"to_sign":["1. Admin_UL4, Admin","50. Other, Person","102. Test, Level2"]})";
      e.version           = store.db.next();
   };
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Conflict );
   EXPECT_EQ( r.reason, QString( "report_changed" ) );
   EXPECT_TRUE( store.db.operations.isEmpty() );
   EXPECT_EQ( store.db.reports[kReport].version, 5 );
}

TEST_F( US_GmpSigningOperationTest, HtmlOnlyChangeBetweenPrepareAndCommitIsAConflict )
{
   store.beforeCommit = [this]()
   {
      FakeGmpDb::Report& r = store.db.reports[kReport];
      r.html               = "<h1>Regenerated</h1>";
      r.version            = store.db.next();
   };
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Conflict );
   EXPECT_TRUE( store.db.operations.isEmpty() );
   EXPECT_EQ( store.db.esigns[kRun].version, 6 );
}

TEST_F( US_GmpSigningOperationTest, ConcurrentAttemptsSignOnce )
{
   // A second session's attempt by the same signer lands between this one's
   // prepare and commit.
   bool second        = false;
   store.beforeCommit = [this, &second]()
   {
      if ( second )
      {
         return;
      }
      second = true;
      EXPECT_EQ( sign( 1, request( "6f1c1e5e-0000-4000-8000-0000000000dd" ) ).outcome, US_GmpOutcome::Completed );
   };
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Conflict );
   EXPECT_EQ( store.db.operations.size(), 1 );
   US_GmpEsignStatus status;
   QString           error;
   ASSERT_TRUE( US_GmpEsignStatus::parse( store.db.esigns[kRun].status, status, error ) );
   EXPECT_EQ( status.signatures().size(), 1 );
}

TEST_F( US_GmpSigningOperationTest, ConcurrentRetryOfTheSameOperationGetsTheFirstReceipt )
{
   US_GmpSignResult winner;
   bool             second = false;
   store.beforeCommit      = [this, &second, &winner]()
   {
      if ( second )
      {
         return;
      }
      second = true;
      winner = sign( 1, request() );
   };
   const US_GmpSignResult r = sign( 1, request() );
   ASSERT_EQ( winner.outcome, US_GmpOutcome::Completed );
   EXPECT_EQ( r.toJson(), winner.toJson() );
   EXPECT_EQ( store.db.operations.size(), 1 );
}

TEST_F( US_GmpSigningOperationTest, LockedRunIsBusy )
{
   store.db.stages[kRun].reporting = "STARTED";
   EXPECT_EQ( sign( 1, request() ).outcome, US_GmpOutcome::Busy );
   store.db.stages[kRun]          = FakeGmpDb::Stages();
   store.db.stages[kRun].esigning = "STARTED";
   EXPECT_EQ( sign( 1, request() ).outcome, US_GmpOutcome::Busy );
   store.db.stages[kRun]                  = FakeGmpDb::Stages();
   store.db.stages[kRun].reportingClaimed = true;
   const US_GmpSignResult r               = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Busy );
   EXPECT_EQ( r.exitCode(), 2 );
   expectUnchanged();
}

TEST_F( US_GmpSigningOperationTest, CompletedReportingIsNotALock )
{
   store.db.stages[kRun].reporting = "COMPLETED";
   EXPECT_EQ( sign( 1, request() ).outcome, US_GmpOutcome::Completed );
}

TEST_F( US_GmpSigningOperationTest, LockWaitTimeoutIsBusy )
{
   store.fault = FakeGmpSigningStore::Fault::LockTimeout;
   EXPECT_EQ( sign( 1, request() ).outcome, US_GmpOutcome::Busy );
   expectUnchanged();
}

TEST_F( US_GmpSigningOperationTest, MissingStagesRowFails )
{
   store.db.stages.remove( kRun );
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Failed );
   EXPECT_EQ( r.reason, QString( "run_missing" ) );
   expectUnchanged();
}

TEST_F( US_GmpSigningOperationTest, SignerStateIsCheckedAtCommit )
{
   store.db.people[1].activated = false;
   EXPECT_EQ( sign( 1, request() ).reason, QString( "inactive" ) );
   store.db.people[1].activated = true;
   store.db.people[1].enabled   = false;
   EXPECT_EQ( sign( 1, request() ).reason, QString( "inactive" ) );
   store.db.people[1].enabled   = true;
   store.db.people[1].userlevel = 1;
   EXPECT_EQ( sign( 1, request() ).reason, QString( "below_analyst" ) );
   store.db.people[1].userlevel = 2;
   store.db.people[1].guid      = signer( 2 ).personGUID;
   const US_GmpSignResult r     = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::NotEligible );
   EXPECT_EQ( r.reason, QString( "unknown_signer" ) );
   expectUnchanged();
}

TEST_F( US_GmpSigningOperationTest, ReportFromAnotherRunIsRefusedBeforeAnythingElse )
{
   US_GmpSignRequest q      = request();
   q.autoflowID             = kRun + 1;
   const US_GmpSignResult r = sign( 1, q );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Invalid );
   EXPECT_EQ( r.reason, QString( "unknown_report" ) );
   expectUnchanged();
}

// A report stored without HTML or archive, or with empty HTML, cannot be
// signed until it is generated again, so retrying is pointless.
TEST_F( US_GmpSigningOperationTest, ReportWithoutHtmlOrArchiveIsNotSignable )
{
   const QByteArray html = store.db.reports[kReport].html;
   const QByteArray data = store.db.reports[kReport].data;
   for ( const QByteArray& missing : { QByteArray(), QByteArray( "" ), QByteArray( " \n" ) } )
   {
      store.db.reports[kReport].html = missing;
      const US_GmpSignResult r       = sign( 1, request() );
      EXPECT_EQ( r.outcome, US_GmpOutcome::NotEligible ) << missing.isNull();
      EXPECT_EQ( r.reason, QString( "report_html_missing" ) );
   }
   store.db.reports[kReport].html = html;
   store.db.reports[kReport].data = QByteArray();
   const US_GmpSignResult r       = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::NotEligible );
   EXPECT_EQ( r.reason, QString( "report_archive_missing" ) );
   EXPECT_EQ( store.commits, 0 );
   store.db.reports[kReport].data = data;
   EXPECT_EQ( sign( 1, request() ).outcome, US_GmpOutcome::Completed );
}

TEST_F( US_GmpSigningOperationTest, UnsafeArchiveFails )
{
   store.db.reports[kReport].data = contents( kFixtures + "/symlink.tar" );
   const US_GmpSignResult r       = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Failed );
   EXPECT_EQ( r.reason, QString( "archive_invalid" ) );
   EXPECT_EQ( store.commits, 0 );
}

TEST_F( US_GmpSigningOperationTest, LostConnectionBeforeCommitFails )
{
   store.fault              = FakeGmpSigningStore::Fault::BeforeCommit;
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Failed );
   expectUnchanged();
   EXPECT_EQ( sign( 1, request() ).outcome, US_GmpOutcome::Completed );
}

TEST_F( US_GmpSigningOperationTest, CommitThatTookEffectIsFoundByTheLookup )
{
   store.fault              = FakeGmpSigningStore::Fault::LostAfterCommit;
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Completed );
   EXPECT_EQ( r.nextSignerID, 103 );
   EXPECT_EQ( store.lookups, 2 );
}

TEST_F( US_GmpSigningOperationTest, CommitThatDidNotTakeEffectFails )
{
   store.fault              = FakeGmpSigningStore::Fault::LostBeforeCommit;
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Failed );
   EXPECT_EQ( r.reason, QString( "not_committed" ) );
   expectUnchanged();
}

TEST_F( US_GmpSigningOperationTest, UnresolvedCommitIsOutcomeUnknown )
{
   store.fault              = FakeGmpSigningStore::Fault::LostAfterCommit;
   store.beforeCommit       = [this]() { store.lookupFails = true; };
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::OutcomeUnknown );
   EXPECT_EQ( r.exitCode(), 7 );

   // The retry finds the signature.
   store.lookupFails  = false;
   store.beforeCommit = nullptr;
   EXPECT_EQ( sign( 1, request() ).outcome, US_GmpOutcome::Completed );
   EXPECT_EQ( store.commits, 1 );
}

TEST_F( US_GmpSigningOperationTest, FailedLookupSignsNothing )
{
   store.lookupFails        = true;
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Failed );
   EXPECT_EQ( store.reads, 0 );
}

TEST_F( US_GmpSigningOperationTest, WorkspaceIsRemoved )
{
   ASSERT_EQ( sign( 1, request() ).outcome, US_GmpOutcome::Completed );
   EXPECT_TRUE( QDir( work.path() ).entryList( QDir::NoDotAndDotDot | QDir::AllEntries ).isEmpty() );
}
// A base PDF report: the reviewed pages are a stored base PDF, and each
// signature appends the signature pages to it.
class US_GmpBasePdfSigningTest : public US_GmpSigningOperationTest
{
   protected:
      void SetUp() override
      {
         US_GmpSigningOperationTest::SetUp();
         ASSERT_TRUE( build.isValid() );
         QString html = "<h1>Custom report</h1><p>Interpretation: \u00b1 0.02 S</p>";
         for ( int i = 0; i < 160; ++i )
         {
            html += QString( "<p>Result line %1</p>" ).arg( i );
         }
         base = build.filePath( "reviewed.pdf" );
         QString error;
         ASSERT_TRUE( US_GmpRenderer::writeReport( html, "", US_GmpEsignStatus(), US_GmpRoles(), base, error ) );
         baseBytes = contents( base );
         store.db.reports[kReport].data = archive( [this]( const QString& runPath ) {
recordBasePdf( runPath ); } );
         ASSERT_FALSE( store.db.reports[kReport].data.isEmpty() );
         store.db.reports[kReport].basePdfSha256 = sha256( baseBytes );
         reviewedPdf = sha256( baseBytes );
      }

      //! Makes \a runPath a base PDF report; by hand in a build that cannot compose.
      void recordBasePdf( const QString& runPath )
      {
         QString error;
         if ( US_GmpPdfComposer::available() )
         {
            EXPECT_TRUE( US_GmpReportFormat::writeBasePdfRecord( runPath, base, "report_alpha.pdf", error ) )
               << error.toStdString();
            return;
         }
         for ( const char* name : { US_GmpReportFormat::basePdfFileName, "report_alpha.pdf" } )
         {
            QFile::copy( base, QDir( runPath ).filePath( name ) );
         }
         QFile f( QDir( runPath ).filePath( US_GmpReportFormat::recordFileName ) );
         f.open( QIODevice::WriteOnly );
         f.write( QJsonDocument( QJsonObject{ { "format", "base-pdf-v1" },
                                              { "basePdf", US_GmpReportFormat::basePdfFileName },
                                              { "basePdfSha256", QString( sha256( baseBytes ) ) },
                                              { "bodyPages", 2 } } )
                     .toJson() );
      }

      //! An archive of the run directory as \a fill leaves it.
      QByteArray archive( const std::function< void( const QString& ) >& fill )
      {
         QTemporaryDir dir;
         const QString runPath = QDir( dir.path() ).filePath( "GMP-Run-Alpha" );
         QDir().mkpath( runPath );
         fill( runPath );
         QString error;
         const QString tar = QDir( dir.path() ).filePath( "a.tar" );
         return US_GmpReportArchive::pack( dir.path(), "GMP-Run-Alpha", tar, error ) ? contents( tar ) : QByteArray();
      }

      //! The stored archive's run directory, extracted.
      QString extractStored( QTemporaryDir& into )
      {
         const QString tar = QDir( into.path() ).filePath( "stored.tar" );
         QFile         f( tar );
         EXPECT_TRUE( f.open( QIODevice::WriteOnly ) );
         f.write( store.db.reports[kReport].data );
         f.close();
         const QString dir = QDir( into.path() ).filePath( "x" );
         QDir().mkpath( dir );
         QStringList members;
         QString     error;
         EXPECT_EQ( US_GmpReportArchive::unpack( tar, "GMP-Run-Alpha", dir, members, error ), US_GmpReportArchive::Status::Ok )
            << error.toStdString();
         return QDir( dir ).filePath( "GMP-Run-Alpha" );
      }

      //! The stored report's reviewed pages and signature pages are intact.
      void expectReviewedPagesKept()
      {
         QTemporaryDir into;
         const QString run = extractStored( into );
         EXPECT_EQ( contents( QDir( run ).filePath( US_GmpReportFormat::basePdfFileName ) ), baseBytes );
         const QString primary = QDir( run ).filePath( "report_alpha.pdf" );
         const QString sheet   = QDir( run ).filePath( "eSignatures.pdf" );
         QString       error;
         const int     body   = US_GmpPdfComposer::pageCount( base, error );
         const int     sheets = US_GmpPdfComposer::pageCount( sheet, error );
         ASSERT_GT( body, 1 );
         ASSERT_GE( sheets, 1 );
         EXPECT_EQ( US_GmpPdfComposer::pageCount( primary, error ), body + sheets );
         EXPECT_TRUE( US_GmpPdfComposer::pagesMatch( base, 0, primary, 0, body, error ) ) << error.toStdString();
         EXPECT_TRUE( US_GmpPdfComposer::pagesMatch( sheet, 0, primary, body, sheets, error ) ) << error.toStdString();
         EXPECT_EQ( store.db.esigns.contains( kRun ) ? store.db.esigns[kRun].data : store.db.history[kRun].data,
                    contents( sheet ) );
      }

      QTemporaryDir build;
      QString       base;
      QByteArray    baseBytes;
};

TEST_F( US_GmpBasePdfSigningTest, EachSignatureKeepsTheReviewedPages )
{
   US3_REQUIRE_COMPOSITION();
   QTemporaryDir before;
   const QByteArray record = contents( QDir( extractStored( before ) ).filePath( US_GmpReportFormat::recordFileName ) );
   ASSERT_FALSE( record.isEmpty() );

   const US_GmpSignResult first = sign( 1, request( "6f1c1e5e-0000-4000-8000-000000000001" ) );
   ASSERT_EQ( first.outcome, US_GmpOutcome::Completed ) << first.reason.toStdString() << " " << first.message.toStdString();
   expectReviewedPagesKept();
   ASSERT_EQ( sign( 103, requestAfter( "6f1c1e5e-0000-4000-8000-000000000002" ) ).outcome, US_GmpOutcome::Completed );
   expectReviewedPagesKept();
   const US_GmpSignResult last = sign( 102, requestAfter( "6f1c1e5e-0000-4000-8000-000000000003" ) );
   ASSERT_EQ( last.outcome, US_GmpOutcome::Completed ) << last.message.toStdString();
   EXPECT_TRUE( last.allSigned );
   expectReviewedPagesKept();

   QTemporaryDir after;
   EXPECT_EQ( contents( QDir( extractStored( after ) ).filePath( US_GmpReportFormat::recordFileName ) ), record );
   EXPECT_EQ( store.db.history[kRun].all, QString( "YES" ) );
}

TEST_F( US_GmpBasePdfSigningTest, ReviewedDigestIsThePrimaryPdfsAsForAnyReport )
{
   US3_REQUIRE_COMPOSITION();
   ASSERT_EQ( sign( 1, request( "6f1c1e5e-0000-4000-8000-000000000001" ) ).outcome, US_GmpOutcome::Completed );
   // The next signer reviewed the base alone, not the signed report.
   US_GmpSignRequest stale = request( "6f1c1e5e-0000-4000-8000-000000000002" );
   const US_GmpSignResult r = sign( 103, stale );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Conflict );
   EXPECT_EQ( r.reason, QString( "pdf_changed" ) );
}

TEST_F( US_GmpBasePdfSigningTest, BasePdfReportNeedsNoHtml )
{
   US3_REQUIRE_COMPOSITION();
   store.db.reports[kReport].html = QByteArray( "" );
   const US_GmpSignResult r       = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Completed ) << r.reason.toStdString();
}

TEST_F( US_GmpBasePdfSigningTest, UnsupportedFormatIsRefusedBeforeAnythingIsWritten )
{
   store.db.reports[kReport].data = archive( [this]( const QString& runPath ) {
      recordBasePdf( runPath );
      QFile f( QDir( runPath ).filePath( US_GmpReportFormat::recordFileName ) );
      f.open( QIODevice::ReadOnly );
      QJsonObject o = QJsonDocument::fromJson( f.readAll() ).object();
      f.close();
      o["format"] = "base-pdf-v2";
      f.open( QIODevice::WriteOnly | QIODevice::Truncate );
      f.write( QJsonDocument( o ).toJson() );
   } );
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::NotEligible );
   EXPECT_EQ( r.reason, QString( "unsupported_format" ) );
   EXPECT_TRUE( r.message.contains( "base-pdf-v2" ) ) << r.message.toStdString();
   expectUnchanged();
}

TEST_F( US_GmpBasePdfSigningTest, UnreadableFormatRecordFails )
{
   store.db.reports[kReport].data = archive( [this]( const QString& runPath ) {
      recordBasePdf( runPath );
      QFile f( QDir( runPath ).filePath( US_GmpReportFormat::recordFileName ) );
      f.open( QIODevice::WriteOnly | QIODevice::Truncate );
      f.write( "{" );
   } );
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Failed );
   EXPECT_EQ( r.reason, QString( "format_invalid" ) );
   expectUnchanged();
}

TEST_F( US_GmpBasePdfSigningTest, ChangedBasePdfIsRefused )
{
   US3_REQUIRE_COMPOSITION();
   store.db.reports[kReport].data = archive( [this]( const QString& runPath ) {
      recordBasePdf( runPath );
      QFile f( QDir( runPath ).filePath( US_GmpReportFormat::basePdfFileName ) );
      f.open( QIODevice::Append );
      f.write( "\n% appended\n" );
   } );
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Failed );
   EXPECT_EQ( r.reason, QString( "base_pdf_changed" ) );
   expectUnchanged();
}

TEST_F( US_GmpBasePdfSigningTest, BaseDigestRecordedByTheStoreMustMatch )
{
   US3_REQUIRE_COMPOSITION();
   store.db.reports[kReport].basePdfSha256 = sha256( "another base" );
   const US_GmpSignResult r                = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Failed );
   EXPECT_EQ( r.reason, QString( "base_pdf_changed" ) );
   expectUnchanged();

   store.db.reports[kReport].basePdfSha256 = sha256( baseBytes );
   EXPECT_EQ( sign( 1, request() ).outcome, US_GmpOutcome::Completed );
}

TEST_F( US_GmpBasePdfSigningTest, BasePdfWithoutARecordedDigestIsRefused )
{
   US3_REQUIRE_COMPOSITION();
   store.db.reports[kReport].basePdfSha256.clear();
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::NotEligible );
   EXPECT_EQ( r.reason, QString( "base_pdf_unrecorded" ) );
   expectUnchanged();
}

TEST_F( US_GmpBasePdfSigningTest, BasePdfNamedAsThePrimaryPdfIsRefused )
{
   store.db.reports[kReport].data = archive( [this]( const QString& runPath ) {
      recordBasePdf( runPath );
      QFile f( QDir( runPath ).filePath( US_GmpReportFormat::recordFileName ) );
      f.open( QIODevice::ReadOnly );
      QJsonObject o = QJsonDocument::fromJson( f.readAll() ).object();
      f.close();
      o["basePdf"] = "report_alpha.pdf";
      f.open( QIODevice::WriteOnly | QIODevice::Truncate );
      f.write( QJsonDocument( o ).toJson() );
   } );
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Failed );
   EXPECT_EQ( r.reason, QString( "format_invalid" ) );
   expectUnchanged();
}

TEST_F( US_GmpBasePdfSigningTest, BuildWithoutCompositionRefusesBeforeAnythingIsWritten )
{
   if ( US_GmpPdfComposer::available() )
   {
      GTEST_SKIP() << "built with PDF composition";
   }
   const US_GmpSignResult r = sign( 1, request() );
   EXPECT_EQ( r.outcome, US_GmpOutcome::NotEligible );
   EXPECT_EQ( r.reason, QString( "unsupported_format" ) );
   expectUnchanged();
}

TEST_F( US_GmpSigningOperationTest, IncompleteRequestsAreNotLookedUp )
{
   QList<QPair<US_GmpSigner, US_GmpSignRequest>> bad;
   for ( const int id : { 0, -1 } )
   {
      US_GmpSignRequest q = request();
      q.reportID          = id;
      bad << qMakePair( signer( 1 ), q );
      q            = request();
      q.autoflowID = id;
      bad << qMakePair( signer( 1 ), q );
      bad << qMakePair( US_GmpSigner{ id, "guid" }, request() );
   }
   US_GmpSignRequest q = request();
   q.operationID       = QUuid();
   bad << qMakePair( signer( 1 ), q );
   bad << qMakePair( US_GmpSigner{ 1, "" }, request() );
   for ( const auto& b : bad )
   {
      US_GmpSigningOperation op( store, clock, work.path() );
      const US_GmpSignResult r = op.sign( b.first, b.second );
      EXPECT_EQ( r.outcome, US_GmpOutcome::Invalid );
      EXPECT_TRUE( r.message.contains( "missing" ) ) << r.message.toStdString();
   }
   EXPECT_EQ( store.lookups, 0 );
   expectUnchanged();
}

TEST_F( US_GmpSigningOperationTest, TheFirstReportAndRunCanBeSigned )
{
   FakeGmpDb::Report report = store.db.reports.take( kReport );
   report.id = report.runID = 1;
   store.db.reports[1]      = report;
   FakeGmpDb::Esign esign   = store.db.esigns.take( kRun );
   esign.id = esign.runID = 1;
   store.db.esigns[1]     = esign;
   store.db.stages[1]     = FakeGmpDb::Stages();
   US_GmpSignRequest q    = request();
   q.reportID = q.autoflowID = 1;
   const US_GmpSignResult r  = sign( 1, q );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Completed ) << r.message.toStdString();
}

TEST_F( US_GmpSigningOperationTest, AlreadySignedSaysWhetherOthersStillSign )
{
   ASSERT_EQ( sign( 1, request() ).outcome, US_GmpOutcome::Completed );
   EXPECT_FALSE( sign( 1, request( "6f1c1e5e-0000-4000-8000-0000000000aa" ) ).allSigned );
   ASSERT_EQ( sign( 103, requestAfter( "6f1c1e5e-0000-4000-8000-000000000002" ) ).outcome, US_GmpOutcome::Completed );
   ASSERT_EQ( sign( 102, requestAfter( "6f1c1e5e-0000-4000-8000-000000000003" ) ).outcome, US_GmpOutcome::Completed );
   const US_GmpSignResult r = sign( 1, requestAfter( "6f1c1e5e-0000-4000-8000-0000000000bb" ) );
   EXPECT_EQ( r.reason, QString( "already_signed" ) );
   EXPECT_TRUE( r.allSigned );
}
} // namespace
