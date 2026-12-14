//! \file test_us_record_delete.cpp
// The atomic delete of a solution, buffer, analyte or project: the capability choice, the request, the messages and the desktop fallback.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "support/scripted_db.h"
#include "us_project.h"
#include "us_record_delete.h"
#include "us_solution.h"

using ::testing::_;
using ::testing::Matcher;
using ::testing::NiceMock;

namespace
{
const QString kKey = "aaaaaaaa-1111-2222-3333-444444444444";

using Kind = US_RecordDelete::Kind;

using scripted_db::anyArgs;
using scripted_db::Rows;

struct Script : scripted_db::Script
{
      void atomicServer()
      {
         rows["delete_atomic_capabilities"]  = { { "OK", "delete_solution_atomic", 1 }, { "OK", "delete_buffer_atomic", 1 },
                                                 { "OK", "delete_analyte_atomic", 1 },  { "OK", "delete_model_atomic", 1 },
                                                 { "OK", "delete_noise_atomic", 1 },    { "OK", "delete_project_atomic", 1 } };
         rows["protocol_write_capabilities"] = { { "OK", "delete_protocol_atomic", 1 }, { "OK", "delete_aprofile_atomic", 1 } };
      }
};

const QList<Kind> kKinds = { US_RecordDelete::Solution, US_RecordDelete::Buffer, US_RecordDelete::Analyte,
                             US_RecordDelete::Model,    US_RecordDelete::Noise,  US_RecordDelete::Protocol,
                             US_RecordDelete::Aprofile, US_RecordDelete::Project };
} // namespace

TEST( RecordDeleteNames, EachKindHasItsOperationsAndItsLegacyProcedure )
{
   EXPECT_EQ( "delete_solution_atomic", US_RecordDelete::operationName( US_RecordDelete::Solution ).toStdString() );
   EXPECT_EQ( "delete_buffer_atomic", US_RecordDelete::operationName( US_RecordDelete::Buffer ).toStdString() );
   EXPECT_EQ( "delete_analyte_atomic", US_RecordDelete::operationName( US_RecordDelete::Analyte ).toStdString() );
   EXPECT_EQ( "delete_project_atomic", US_RecordDelete::operationName( US_RecordDelete::Project ).toStdString() );
   EXPECT_EQ( "delete_project", US_RecordDelete::legacyName( US_RecordDelete::Project ).toStdString() );
   EXPECT_EQ( "delete_solution", US_RecordDelete::legacyName( US_RecordDelete::Solution ).toStdString() );
   EXPECT_EQ( "delete_buffer", US_RecordDelete::legacyName( US_RecordDelete::Buffer ).toStdString() );
   EXPECT_EQ( "delete_analyte", US_RecordDelete::legacyName( US_RecordDelete::Analyte ).toStdString() );
   EXPECT_EQ( "delete_model_atomic", US_RecordDelete::operationName( US_RecordDelete::Model ).toStdString() );
   EXPECT_EQ( "delete_noise_atomic", US_RecordDelete::operationName( US_RecordDelete::Noise ).toStdString() );
   EXPECT_EQ( "delete_model", US_RecordDelete::legacyName( US_RecordDelete::Model ).toStdString() );
   EXPECT_EQ( "delete_noise", US_RecordDelete::legacyName( US_RecordDelete::Noise ).toStdString() );
   EXPECT_EQ( "delete_protocol_atomic", US_RecordDelete::operationName( US_RecordDelete::Protocol ).toStdString() );
   EXPECT_EQ( "delete_aprofile_atomic", US_RecordDelete::operationName( US_RecordDelete::Aprofile ).toStdString() );
   EXPECT_EQ( "delete_protocol", US_RecordDelete::legacyName( US_RecordDelete::Protocol ).toStdString() );
   EXPECT_EQ( "delete_aprofile", US_RecordDelete::legacyName( US_RecordDelete::Aprofile ).toStdString() );
}

TEST( RecordDeleteStatus, EveryOutcomeNameMapsAndAnUnknownOneIsAFailure )
{
   using S = US_RecordDelete;
   EXPECT_EQ( S::Deleted, S::statusFromOutcome( "DELETED" ) );
   EXPECT_EQ( S::Replayed, S::statusFromOutcome( "REPLAYED" ) );
   EXPECT_EQ( S::NotPermitted, S::statusFromOutcome( "NOT_PERMITTED" ) );
   EXPECT_EQ( S::InvalidRequest, S::statusFromOutcome( "INVALID_PAYLOAD" ) );
   EXPECT_EQ( S::NotFound, S::statusFromOutcome( "NOT_FOUND" ) );
   EXPECT_EQ( S::InUse, S::statusFromOutcome( "IN_USE" ) );
   EXPECT_EQ( S::StaleRevision, S::statusFromOutcome( "STALE_REVISION" ) );
   EXPECT_EQ( S::KeyConflict, S::statusFromOutcome( "KEY_CONFLICT" ) );
   EXPECT_EQ( S::Unsupported, S::statusFromOutcome( "INCOMPATIBLE_CONTRACT" ) );
   EXPECT_EQ( S::TransactionLost, S::statusFromOutcome( "TRANSACTION_LOST" ) );
   EXPECT_EQ( S::DbFailed, S::statusFromOutcome( "WRITE_FAILED" ) );
   EXPECT_EQ( S::DbFailed, S::statusFromOutcome( "SOMETHING_NEW" ) );
}

TEST( RecordDeleteMode, NeedsTheOperationOfItsKindFromItsCapabilityProcedure )
{
   for ( Kind kind : kKinds )
   {
      Script atomic;
      atomic.atomicServer();
      EXPECT_EQ( US_RecordDelete::Atomic, US_RecordDelete::chooseMode( &atomic.db, kind ) );
      EXPECT_TRUE( atomic.called( US_RecordDelete::capabilityProcedure( kind ) ) );

      Script none;
      EXPECT_EQ( US_RecordDelete::Legacy, US_RecordDelete::chooseMode( &none.db, kind ) );
   }
   EXPECT_EQ( US_RecordDelete::Atomic,
              US_RecordDelete::modeFromCapabilities( true, "OK", { { "delete_buffer_atomic", 1 } }, US_RecordDelete::Buffer ) );
   EXPECT_EQ( US_RecordDelete::Legacy,
              US_RecordDelete::modeFromCapabilities( false, "OK", { { "delete_buffer_atomic", 1 } }, US_RecordDelete::Buffer ) );
   EXPECT_EQ( US_RecordDelete::Legacy,
              US_RecordDelete::modeFromCapabilities( true, "OK", { { "delete_buffer_atomic", 1 } }, US_RecordDelete::Solution ) );
}

TEST( RecordDeleteBase, IsReadOnlyFromAnAtomicServer )
{
   Script legacy;
   EXPECT_FALSE( US_RecordDelete::readBase( &legacy.db, US_RecordDelete::Solution, 12 ).valid );
   EXPECT_FALSE( legacy.called( "get_solution_revision" ) );

   const QMap<Kind, QString> procedures = {
      { US_RecordDelete::Solution, "get_solution_revision" }, { US_RecordDelete::Buffer, "get_buffer_revision" },
      { US_RecordDelete::Analyte, "get_analyte_revision" },   { US_RecordDelete::Model, "get_model_revision" },
      { US_RecordDelete::Noise, "get_noise_revision" },       { US_RecordDelete::Protocol, "get_protocol_revision" },
      { US_RecordDelete::Aprofile, "get_aprofile_revision" }, { US_RecordDelete::Project, "get_project_revision" }
   };
   for ( Kind kind : kKinds )
   {
      Script atomic;
      atomic.atomicServer();
      atomic.rows[procedures[kind]]    = { { "OK", 77, 5 } };
      const US_RecordDelete::Base base = US_RecordDelete::readBase( &atomic.db, kind, 12 );
      EXPECT_TRUE( base.valid );
      EXPECT_EQ( kind, base.kind );
      EXPECT_EQ( 12, base.id );
      EXPECT_EQ( 77u, base.revision );
      EXPECT_EQ( QStringList( { procedures[kind], "12" } ), atomic.call( procedures[kind] ) );

      Script gone;
      gone.atomicServer();
      gone.rows[procedures[kind]] = { { "NOT_FOUND", QVariant() } };
      EXPECT_FALSE( US_RecordDelete::readBase( &gone.db, kind, 12 ).valid );

      Script denied;
      denied.atomicServer();
      denied.rows[procedures[kind]] = { { "NOT_PERMITTED", QVariant() } };
      EXPECT_FALSE( US_RecordDelete::readBase( &denied.db, kind, 12 ).valid );

      Script failed;
      failed.atomicServer();
      failed.failing << procedures[kind];
      EXPECT_FALSE( US_RecordDelete::readBase( &failed.db, kind, 12 ).valid );
   }

   Script bad;
   bad.atomicServer();
   EXPECT_FALSE( US_RecordDelete::readBase( &bad.db, US_RecordDelete::Buffer, 0 ).valid );
}

TEST( RecordDeleteRemove, SendsTheContractVersionKeyRevisionAndIdAndReadsTheResult )
{
   for ( Kind kind : kKinds )
   {
      Script s;
      s.rows[US_RecordDelete::operationName( kind )] = { { "DELETED", 12, 99 } };
      US_RecordDelete::Request request;
      request.kind                         = kind;
      request.id                           = 12;
      request.expectedRevision             = 98;
      request.requestKey                   = kKey;
      const US_RecordDelete::Result result = US_RecordDelete::remove( &s.db, request );
      EXPECT_EQ( US_RecordDelete::Deleted, result.status );
      EXPECT_TRUE( result.deleted() );
      EXPECT_EQ( 12, result.id );
      EXPECT_EQ( 99u, result.revision );
      EXPECT_EQ( QStringList( { US_RecordDelete::operationName( kind ), "1", kKey, "98", "12" } ),
                 s.call( US_RecordDelete::operationName( kind ) ) );
   }
}

TEST( RecordDeleteRemove, AFreshKeyIsMadeWhenNoneIsGivenAndEachRefusalIsMapped )
{
   Script s;
   s.rows["delete_buffer_atomic"] = { { "STALE_REVISION", QVariant(), QVariant() } };
   US_RecordDelete::Request request;
   request.kind                         = US_RecordDelete::Buffer;
   request.id                           = 4;
   request.expectedRevision             = 5;
   const US_RecordDelete::Result result = US_RecordDelete::remove( &s.db, request );
   EXPECT_EQ( US_RecordDelete::StaleRevision, result.status );
   EXPECT_FALSE( result.deleted() );
   EXPECT_EQ( 0, result.id );
   const QStringList sent = s.call( "delete_buffer_atomic" );
   EXPECT_TRUE(
      sent.value( 2 ).contains( QRegularExpression( "^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$" ) ) );

   for ( const auto& pair :
         QList<QPair<QString, US_RecordDelete::Status>>{ { "IN_USE", US_RecordDelete::InUse },
                                                         { "NOT_FOUND", US_RecordDelete::NotFound },
                                                         { "NOT_PERMITTED", US_RecordDelete::NotPermitted },
                                                         { "KEY_CONFLICT", US_RecordDelete::KeyConflict },
                                                         { "REPLAYED", US_RecordDelete::Replayed },
                                                         { "INCOMPATIBLE_CONTRACT", US_RecordDelete::Unsupported },
                                                         { "WRITE_FAILED", US_RecordDelete::DbFailed } } )
   {
      Script t;
      t.rows["delete_analyte_atomic"] = { { pair.first, 3, 4 } };
      request.kind                    = US_RecordDelete::Analyte;
      EXPECT_EQ( pair.second, US_RecordDelete::remove( &t.db, request ).status ) << pair.first.toStdString();
   }
}

TEST( RecordDeleteRemove, ARequestThatFailsValidationIsNotSentAndADatabaseFailureIsReported )
{
   Script                   s;
   US_RecordDelete::Request request;
   request.kind = US_RecordDelete::Solution;
   request.id   = 0;
   EXPECT_EQ( US_RecordDelete::InvalidRequest, US_RecordDelete::remove( &s.db, request ).status );
   request.id         = 3;
   request.requestKey = "not-a-guid";
   EXPECT_EQ( US_RecordDelete::InvalidRequest, US_RecordDelete::remove( &s.db, request ).status );
   EXPECT_TRUE( s.sent.isEmpty() );

   request.requestKey = QString();
   s.failing << "delete_solution_atomic";
   const US_RecordDelete::Result failed = US_RecordDelete::remove( &s.db, request );
   EXPECT_EQ( US_RecordDelete::DbFailed, failed.status );
   EXPECT_EQ( "DB_ERROR", failed.outcome.toStdString() );
   EXPECT_EQ( "database said no", failed.error.toStdString() );

   Script empty;
   EXPECT_EQ( "NO_RESULT", US_RecordDelete::remove( &empty.db, request ).outcome.toStdString() );
}

TEST( RecordDeleteReport, EachOutcomeHasItsMessageForEveryKind )
{
   for ( Kind kind : kKinds )
   {
      SCOPED_TRACE( static_cast<int>( kind ) );
      US_RecordDelete::Result result;

      result.status = US_RecordDelete::Deleted;
      EXPECT_TRUE( US_RecordDelete::reportForResult( kind, result ).deleted );
      EXPECT_TRUE( US_RecordDelete::reportForResult( kind, result ).text.isEmpty() );
      result.status = US_RecordDelete::Replayed;
      EXPECT_TRUE( US_RecordDelete::reportForResult( kind, result ).deleted );

      result.status                       = US_RecordDelete::InUse;
      const US_RecordDelete::Report inUse = US_RecordDelete::reportForResult( kind, result );
      EXPECT_FALSE( inUse.deleted );
      EXPECT_TRUE( inUse.inUse );
      EXPECT_FALSE( inUse.text.isEmpty() );

      result.status                       = US_RecordDelete::StaleRevision;
      const US_RecordDelete::Report stale = US_RecordDelete::reportForResult( kind, result );
      EXPECT_FALSE( stale.deleted );
      EXPECT_FALSE( stale.inUse );
      EXPECT_TRUE( stale.text.contains( "changed" ) ) << stale.text.toStdString();

      result.status = US_RecordDelete::NotFound;
      EXPECT_TRUE( US_RecordDelete::reportForResult( kind, result ).text.contains( "no longer exists" ) );
      result.status = US_RecordDelete::NotPermitted;
      EXPECT_TRUE( US_RecordDelete::reportForResult( kind, result ).text.contains( "not permitted" ) );
      result.status = US_RecordDelete::KeyConflict;
      EXPECT_FALSE( US_RecordDelete::reportForResult( kind, result ).text.isEmpty() );
      result.status = US_RecordDelete::DbFailed;
      result.error  = "boom";
      EXPECT_TRUE( US_RecordDelete::reportForResult( kind, result ).text.contains( "boom" ) );
   }
}

TEST( RecordDeleteReport, AModelRefusedAsInUseIsSaidToBeAGmpModel )
{
   US_RecordDelete::Result result;
   result.status                       = US_RecordDelete::InUse;
   const US_RecordDelete::Report model = US_RecordDelete::reportForResult( US_RecordDelete::Model, result );
   EXPECT_TRUE( model.inUse );
   EXPECT_TRUE( model.text.contains( "GMP" ) ) << model.text.toStdString();
   EXPECT_FALSE( US_RecordDelete::reportForResult( US_RecordDelete::Noise, result ).text.contains( "GMP" ) );
}

TEST( RecordDeleteReport, AnAnalysisProfileRefusedAsInUseIsSaidToBeInAGmpRun )
{
   US_RecordDelete::Result result;
   result.status                         = US_RecordDelete::InUse;
   const US_RecordDelete::Report profile = US_RecordDelete::reportForResult( US_RecordDelete::Aprofile, result );
   EXPECT_TRUE( profile.inUse );
   EXPECT_TRUE( profile.text.contains( "GMP run" ) ) << profile.text.toStdString();
   EXPECT_EQ( IUS_DB2::PROTOCOL_IN_USE, profile.legacyCode );
}

TEST( RecordDeleteReport, LegacyCodesKeepTheirMessages )
{
   const US_RecordDelete::Report ok = US_RecordDelete::reportForLegacyCode( US_RecordDelete::Buffer, IUS_DB2::OK, QString() );
   EXPECT_TRUE( ok.deleted );

   const US_RecordDelete::Report buffer =
      US_RecordDelete::reportForLegacyCode( US_RecordDelete::Buffer, IUS_DB2::BUFFR_IN_USE, QString() );
   EXPECT_TRUE( buffer.inUse );
   EXPECT_EQ( "Buffer Not Deleted", buffer.title.toStdString() );
   EXPECT_EQ( "This buffer could not be deleted since\nit is in use in one or more solutions.", buffer.text.toStdString() );
   EXPECT_EQ( static_cast<int>( IUS_DB2::BUFFR_IN_USE ), buffer.legacyCode );

   const US_RecordDelete::Report analyte =
      US_RecordDelete::reportForLegacyCode( US_RecordDelete::Analyte, IUS_DB2::ANALY_IN_USE, QString() );
   EXPECT_EQ( "Analyte Not Deleted", analyte.title.toStdString() );
   EXPECT_EQ( "This analyte could not be deleted since\nit is in use in one or more solutions.", analyte.text.toStdString() );

   const US_RecordDelete::Report project =
      US_RecordDelete::reportForLegacyCode( US_RecordDelete::Project, IUS_DB2::PROJECT_IN_USE, QString() );
   EXPECT_TRUE( project.inUse );
   EXPECT_EQ( "Project Not Deleted", project.title.toStdString() );
   EXPECT_EQ( "This project could not be deleted since\nit is in use by one or more experiments.", project.text.toStdString() );
   EXPECT_EQ( static_cast<int>( IUS_DB2::PROJECT_IN_USE ), project.legacyCode );

   const US_RecordDelete::Report projectOther =
      US_RecordDelete::reportForLegacyCode( US_RecordDelete::Project, IUS_DB2::NO_PROJECT, "gone" );
   EXPECT_FALSE( projectOther.deleted );
   EXPECT_EQ( "Delete failed.\n\ngone", projectOther.text.toStdString() );

   const US_RecordDelete::Report solution =
      US_RecordDelete::reportForLegacyCode( US_RecordDelete::Solution, IUS_DB2::SOLUT_IN_USE, QString() );
   EXPECT_EQ( "Delete aborted", solution.title.toStdString() );
   EXPECT_EQ( "Solution NOT Deleted, since it is in use\nby one or more experiments or protocols", solution.text.toStdString() );

   const US_RecordDelete::Report other =
      US_RecordDelete::reportForLegacyCode( US_RecordDelete::Buffer, IUS_DB2::NO_BUFFER, "gone" );
   EXPECT_FALSE( other.deleted );
   EXPECT_EQ( "Attention", other.title.toStdString() );
   EXPECT_EQ( "Delete failed.\n\ngone", other.text.toStdString() );

   const US_RecordDelete::Report failed = US_RecordDelete::reportForLegacyCode( US_RecordDelete::Solution, IUS_DB2::DBERROR, "x" );
   EXPECT_EQ( "Delete aborted (status=-1)", failed.title.toStdString() );
   EXPECT_EQ( "Solution NOT Deleted, since the delete\nattempt got a non-zero status.", failed.text.toStdString() );
}

TEST( RecordDeleteDesktop, ALegacyServerGetsTheLegacyProcedureAndItsOldMessages )
{
   for ( Kind kind : kKinds )
   {
      Script                        s;
      const US_RecordDelete::Report ok = US_RecordDelete::deleteForDesktop( &s.db, kind, 12 );
      EXPECT_TRUE( ok.deleted );
      EXPECT_EQ( QStringList( { US_RecordDelete::legacyName( kind ), "12" } ), s.call( US_RecordDelete::legacyName( kind ) ) );
      EXPECT_FALSE( s.called( US_RecordDelete::operationName( kind ) ) );

      if ( kind == US_RecordDelete::Model || kind == US_RecordDelete::Noise )
      {
         // These are deleted whatever names them, so the legacy delete has no in-use status
         Script failed;
         failed.statuses[US_RecordDelete::legacyName( kind )] = IUS_DB2::NOTPERMITTED;
         const US_RecordDelete::Report refused                = US_RecordDelete::deleteForDesktop( &failed.db, kind, 12 );
         EXPECT_FALSE( refused.deleted );
         EXPECT_FALSE( refused.inUse );
         continue;
      }

      Script used;
      used.statuses[US_RecordDelete::legacyName( kind )] = kind == US_RecordDelete::Solution ? IUS_DB2::SOLUT_IN_USE
                                                           : kind == US_RecordDelete::Buffer ? IUS_DB2::BUFFR_IN_USE
                                                           : kind == US_RecordDelete::Protocol || kind == US_RecordDelete::Aprofile
                                                              ? IUS_DB2::PROTOCOL_IN_USE
                                                           : kind == US_RecordDelete::Project ? IUS_DB2::PROJECT_IN_USE
                                                                                              : IUS_DB2::ANALY_IN_USE;
      EXPECT_TRUE( US_RecordDelete::deleteForDesktop( &used.db, kind, 12 ).inUse );
   }
}

TEST( RecordDeleteDesktop, AnAtomicServerGetsTheRevisionTheRecordWasSelectedWith )
{
   for ( Kind kind : kKinds )
   {
      Script s;
      s.atomicServer();
      s.rows[US_RecordDelete::operationName( kind )] = { { "DELETED", 12, 41 } };
      US_RecordDelete::Base base;
      base.valid    = true;
      base.kind     = kind;
      base.id       = 12;
      base.revision = 40;
      EXPECT_TRUE( US_RecordDelete::deleteForDesktop( &s.db, kind, 12, &base, kKey ).deleted );
      EXPECT_EQ( QStringList( { US_RecordDelete::operationName( kind ), "1", kKey, "40", "12" } ),
                 s.call( US_RecordDelete::operationName( kind ) ) );
      EXPECT_FALSE( s.called( US_RecordDelete::legacyName( kind ) ) );
   }
}

TEST( RecordDeleteDesktop, ABaseForAnotherRecordOrNoBaseIsReadAgainFirst )
{
   Script s;
   s.atomicServer();
   s.rows["get_buffer_revision"]  = { { "OK", 55 } };
   s.rows["delete_buffer_atomic"] = { { "DELETED", 12, 55 } };
   US_RecordDelete::Base other;
   other.valid    = true;
   other.kind     = US_RecordDelete::Buffer;
   other.id       = 13;
   other.revision = 40;
   EXPECT_TRUE( US_RecordDelete::deleteForDesktop( &s.db, US_RecordDelete::Buffer, 12, &other, kKey ).deleted );
   EXPECT_EQ( "55", s.call( "delete_buffer_atomic" ).value( 3 ).toStdString() );

   Script none;
   none.atomicServer();
   none.rows["get_buffer_revision"]  = { { "OK", 56 } };
   none.rows["delete_buffer_atomic"] = { { "DELETED", 12, 56 } };
   EXPECT_TRUE( US_RecordDelete::deleteForDesktop( &none.db, US_RecordDelete::Buffer, 12, nullptr, kKey ).deleted );
   EXPECT_EQ( "56", none.call( "delete_buffer_atomic" ).value( 3 ).toStdString() );

   US_RecordDelete::Base invalid;
   invalid.kind = US_RecordDelete::Buffer;
   invalid.id   = 12;
   Script again;
   again.atomicServer();
   again.rows["get_buffer_revision"]  = { { "OK", 57 } };
   again.rows["delete_buffer_atomic"] = { { "DELETED", 12, 57 } };
   EXPECT_TRUE( US_RecordDelete::deleteForDesktop( &again.db, US_RecordDelete::Buffer, 12, &invalid, kKey ).deleted );
   EXPECT_EQ( "57", again.call( "delete_buffer_atomic" ).value( 3 ).toStdString() );
}

TEST( RecordDeleteDesktop, ARevisionThatCannotBeReadSendsNoDelete )
{
   Script s;
   s.atomicServer();
   s.rows["get_analyte_revision"]       = { { "NOT_FOUND", QVariant() } };
   const US_RecordDelete::Report report = US_RecordDelete::deleteForDesktop( &s.db, US_RecordDelete::Analyte, 12 );
   EXPECT_FALSE( report.deleted );
   EXPECT_TRUE( report.text.contains( "no longer exists" ) );
   EXPECT_FALSE( s.called( "delete_analyte_atomic" ) );

   Script denied;
   denied.atomicServer();
   denied.rows["get_analyte_revision"] = { { "NOT_PERMITTED", QVariant() } };
   EXPECT_TRUE( US_RecordDelete::deleteForDesktop( &denied.db, US_RecordDelete::Analyte, 12 ).text.contains( "not permitted" ) );
   EXPECT_FALSE( denied.called( "delete_analyte_atomic" ) );
}

TEST( RecordDeleteDesktop, RefusalsOfTheAtomicDeleteAreReportedWithoutALegacyRetry )
{
   const QList<QPair<QString, QString>> cases = { { "STALE_REVISION", "changed" },
                                                  { "IN_USE", "in use" },
                                                  { "NOT_FOUND", "no longer exists" },
                                                  { "NOT_PERMITTED", "not permitted" },
                                                  { "KEY_CONFLICT", "already used" } };
   for ( const auto& c : cases )
   {
      Script s;
      s.atomicServer();
      s.rows["delete_buffer_atomic"] = { { c.first, QVariant(), QVariant() } };
      US_RecordDelete::Base base;
      base.valid                           = true;
      base.kind                            = US_RecordDelete::Buffer;
      base.id                              = 12;
      const US_RecordDelete::Report report = US_RecordDelete::deleteForDesktop( &s.db, US_RecordDelete::Buffer, 12, &base );
      EXPECT_FALSE( report.deleted ) << c.first.toStdString();
      EXPECT_TRUE( report.text.contains( c.second ) ) << c.first.toStdString() << ": " << report.text.toStdString();
      EXPECT_FALSE( s.called( "delete_buffer" ) ) << c.first.toStdString();
   }
}

namespace
{
class SolutionDeleteDesktop : public QtTestBase
{
};
} // namespace

TEST_F( SolutionDeleteDesktop, TheSolutionDeleteUsesTheAtomicProcedureWhenTheServerHasIt )
{
   Script s;
   s.atomicServer();
   s.rows["delete_solution_atomic"] = { { "DELETED", 55, 8 } };
   US_Solution solution;
   solution.solutionID = 55;
   solution.saveStatus = US_Solution::BOTH;
   US_RecordDelete::Base base;
   base.valid    = true;
   base.kind     = US_RecordDelete::Solution;
   base.id       = 55;
   base.revision = 7;
   US_RecordDelete::Report report;
   EXPECT_EQ( IUS_DB2::OK, solution.deleteFromDB( &s.db, &report, &base ) );
   EXPECT_TRUE( report.deleted );
   EXPECT_EQ( US_Solution::HD_ONLY, solution.saveStatus );
   EXPECT_EQ( "7", s.call( "delete_solution_atomic" ).value( 3 ).toStdString() );
   EXPECT_EQ( "55", s.call( "delete_solution_atomic" ).value( 4 ).toStdString() );
   EXPECT_FALSE( s.called( "delete_solution" ) );
}

TEST_F( SolutionDeleteDesktop, ARefusedSolutionDeleteKeepsItsSaveStatusAndReportsWhy )
{
   const QList<QPair<QString, bool>> cases = { { "IN_USE", true }, { "STALE_REVISION", false }, { "NOT_PERMITTED", false } };
   for ( const auto& c : cases )
   {
      Script s;
      s.atomicServer();
      s.rows["delete_solution_atomic"] = { { c.first, QVariant(), QVariant() } };
      US_Solution solution;
      solution.solutionID = 55;
      solution.saveStatus = US_Solution::BOTH;
      US_RecordDelete::Base base;
      base.valid = true;
      base.kind  = US_RecordDelete::Solution;
      base.id    = 55;
      US_RecordDelete::Report report;
      const int               status = solution.deleteFromDB( &s.db, &report, &base );
      EXPECT_NE( static_cast<int>( IUS_DB2::OK ), status ) << c.first.toStdString();
      EXPECT_EQ( c.second, report.inUse ) << c.first.toStdString();
      EXPECT_EQ( c.second ? static_cast<int>( IUS_DB2::SOLUT_IN_USE ) : status, status ) << c.first.toStdString();
      EXPECT_FALSE( report.deleted );
      EXPECT_EQ( US_Solution::BOTH, solution.saveStatus );
   }
}

TEST_F( SolutionDeleteDesktop, ALegacyServerAndAnUnstoredSolutionBehaveAsBefore )
{
   Script      legacy;
   US_Solution solution;
   solution.solutionID = 55;
   solution.saveStatus = US_Solution::BOTH;
   US_RecordDelete::Report report;
   EXPECT_EQ( IUS_DB2::OK, solution.deleteFromDB( &legacy.db, &report, nullptr ) );
   EXPECT_TRUE( report.deleted );
   EXPECT_EQ( QStringList( { "delete_solution", "55" } ), legacy.call( "delete_solution" ) );
   EXPECT_EQ( US_Solution::HD_ONLY, solution.saveStatus );

   Script unstored;
   unstored.atomicServer();
   US_Solution fromDisk;
   fromDisk.solutionGUID = kKey;
   fromDisk.saveStatus   = US_Solution::HD_ONLY;
   EXPECT_EQ( IUS_DB2::OK, fromDisk.deleteFromDB( &unstored.db, &report, nullptr ) );
   EXPECT_TRUE( report.deleted );
   EXPECT_EQ( 0, fromDisk.solutionID );
   EXPECT_FALSE( unstored.called( "delete_solution_atomic" ) );
   EXPECT_FALSE( unstored.called( "delete_solution" ) );
}

namespace
{
class ProjectDeleteDesktop : public QtTestBase
{
};
} // namespace

TEST_F( ProjectDeleteDesktop, TheProjectDeleteUsesTheAtomicProcedureWhenTheServerHasIt )
{
   Script s;
   s.atomicServer();
   s.rows["delete_project_atomic"] = { { "DELETED", 42, 8 } };
   US_Project project;
   project.projectID  = 42;
   project.saveStatus = US_Project::BOTH;
   US_RecordDelete::Base base;
   base.valid    = true;
   base.kind     = US_RecordDelete::Project;
   base.id       = 42;
   base.revision = 7;
   US_RecordDelete::Report report;
   EXPECT_EQ( IUS_DB2::OK, project.deleteFromDB( &s.db, &report, &base ) );
   EXPECT_TRUE( report.deleted );
   EXPECT_EQ( 0, project.projectID );
   EXPECT_EQ( US_Project::NOT_SAVED, project.saveStatus );
   EXPECT_EQ( "7", s.call( "delete_project_atomic" ).value( 3 ).toStdString() );
   EXPECT_EQ( "42", s.call( "delete_project_atomic" ).value( 4 ).toStdString() );
   EXPECT_FALSE( s.called( "delete_project" ) );
}

TEST_F( ProjectDeleteDesktop, ARefusedProjectDeleteKeepsTheProjectAndReportsWhy )
{
   const QList<QPair<QString, bool>> cases = { { "IN_USE", true }, { "STALE_REVISION", false }, { "NOT_PERMITTED", false } };
   for ( const auto& c : cases )
   {
      Script s;
      s.atomicServer();
      s.rows["delete_project_atomic"] = { { c.first, QVariant(), QVariant() } };
      US_Project project;
      project.projectID   = 42;
      project.projectDesc = "kept";
      project.saveStatus  = US_Project::BOTH;
      US_RecordDelete::Base base;
      base.valid = true;
      base.kind  = US_RecordDelete::Project;
      base.id    = 42;
      US_RecordDelete::Report report;
      const int               status = project.deleteFromDB( &s.db, &report, &base );
      EXPECT_NE( static_cast<int>( IUS_DB2::OK ), status ) << c.first.toStdString();
      EXPECT_EQ( c.second, report.inUse ) << c.first.toStdString();
      EXPECT_EQ( c.second ? static_cast<int>( IUS_DB2::PROJECT_IN_USE ) : status, status ) << c.first.toStdString();
      EXPECT_FALSE( report.deleted );
      EXPECT_FALSE( report.text.isEmpty() );
      EXPECT_EQ( 42, project.projectID );
      EXPECT_EQ( "kept", project.projectDesc.toStdString() );
      EXPECT_EQ( US_Project::BOTH, project.saveStatus );
   }
}

TEST_F( ProjectDeleteDesktop, TheLegacyDeleteProjectStatus556IsReportedInUse )
{
   Script legacy;
   legacy.statuses["delete_project"] = 556; // what the legacy delete_project returns for a project with experiments
   US_Project project;
   project.projectID  = 42;
   project.saveStatus = US_Project::BOTH;
   US_RecordDelete::Report report;
   EXPECT_EQ( 556, project.deleteFromDB( &legacy.db, &report, nullptr ) );
   EXPECT_TRUE( report.inUse );
   EXPECT_EQ( 556, static_cast<int>( IUS_DB2::PROJECT_IN_USE ) );
   EXPECT_EQ( 42, project.projectID );
}

TEST_F( ProjectDeleteDesktop, ALegacyServerAndAnUnstoredProjectBehaveAsBefore )
{
   Script     legacy;
   US_Project project;
   project.projectID  = 42;
   project.saveStatus = US_Project::BOTH;
   US_RecordDelete::Report report;
   EXPECT_EQ( IUS_DB2::OK, project.deleteFromDB( &legacy.db, &report, nullptr ) );
   EXPECT_TRUE( report.deleted );
   EXPECT_EQ( QStringList( { "delete_project", "42" } ), legacy.call( "delete_project" ) );
   EXPECT_EQ( US_Project::NOT_SAVED, project.saveStatus );

   Script refused;
   refused.statuses["delete_project"] = IUS_DB2::PROJECT_IN_USE;
   US_Project used;
   used.projectID  = 42;
   used.saveStatus = US_Project::BOTH;
   EXPECT_EQ( static_cast<int>( IUS_DB2::PROJECT_IN_USE ), used.deleteFromDB( &refused.db, &report, nullptr ) );
   EXPECT_TRUE( report.inUse );
   EXPECT_EQ( 42, used.projectID );

   Script unstored;
   unstored.atomicServer();
   unstored.noRows << "get_projectID_from_GUID";
   US_Project fromDisk;
   fromDisk.projectGUID = kKey;
   fromDisk.saveStatus  = US_Project::HD_ONLY;
   EXPECT_EQ( IUS_DB2::OK, fromDisk.deleteFromDB( &unstored.db, &report, nullptr ) );
   EXPECT_TRUE( report.deleted );
   EXPECT_FALSE( unstored.called( "delete_project_atomic" ) );
   EXPECT_FALSE( unstored.called( "delete_project" ) );

   // A lookup that answers OK without a row is NO_PROJECT, as in the legacy delete
   Script odd;
   odd.atomicServer();
   US_Project oddProject;
   oddProject.projectGUID = kKey;
   EXPECT_EQ( static_cast<int>( IUS_DB2::NO_PROJECT ), oddProject.deleteFromDB( &odd.db, &report, nullptr ) );
   EXPECT_FALSE( odd.called( "delete_project_atomic" ) );

   US_Project none;
   EXPECT_EQ( static_cast<int>( IUS_DB2::NOT_CONNECTED ), none.deleteFromDB( nullptr, &report, nullptr ) );
}
