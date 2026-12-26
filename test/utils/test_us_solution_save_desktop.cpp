//! \file test_us_solution_save_desktop.cpp
// The desktop solution save: the atomic or legacy choice, the messages and the steps around the save.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "support/scripted_db.h"
#include "us_settings.h"
#include "us_solution_save.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using ::testing::_;
using ::testing::Matcher;
using ::testing::NiceMock;
using ::testing::Return;

namespace
{
const QString kSolution = "aaaaaaaa-1111-2222-3333-444444444444";
const QString kBuffer   = "bbbbbbbb-1111-2222-3333-444444444444";
const QString kAnalyte  = "cccccccc-1111-2222-3333-444444444444";

using scripted_db::anyArgs;
using scripted_db::Rows;

struct Script : scripted_db::Script
{
      Script()
      {
         insertID = 9;
      }

      void atomicServer()
      {
         rows["solution_save_capabilities"] = { { "OK", "save_solution", 1 }, { "OK", "save_solution_in_import", 1 } };
      }
};

US_Solution makeSolution()
{
   US_Solution s;
   s.solutionGUID = kSolution;
   s.solutionDesc = "Lysozyme";
   s.commonVbar20 = 0.72;
   s.storageTemp  = 4.0;
   s.notes        = "n";
   s.buffer.GUID  = kBuffer;
   US_Solution::AnalyteInfo info;
   info.analyte.analyteGUID = kAnalyte;
   info.amount              = 0.5;
   s.analyteInfo << info;
   return s;
}

QJsonObject payloadOf( const QStringList& call )
{
   return QJsonDocument::fromJson( call.value( 4 ).toUtf8() ).object();
}

US_SolutionSave::Base baseAt( qulonglong revision )
{
   US_SolutionSave::Base base;
   base.valid    = true;
   base.ownerID  = 5;
   base.revision = revision;
   return base;
}

US_SolutionSave::Report save( Script&                  s,
                              US_Solution&             solution,
                              const US_Solution*       original,
                              US_SolutionSave::Base*   base,
                              US_SolutionSave::Context context = US_SolutionSave::NewSolution,
                              const QString&           key     = QString() )
{
   return US_SolutionSave::saveForDesktop( &s.db, solution, original, base, context, 3, 4, key );
}

class SolutionSaveDesktop : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         US_Settings::set_us_inv_ID( 23 );
      }
};
} // namespace

TEST( SolutionSaveMode, UsesItsCapabilityProcedureAndOperation )
{
   EXPECT_EQ( US_SolutionSave::Atomic, US_SolutionSave::modeFromCapabilities( true, "OK", { { "save_solution", 1 } } ) );
   EXPECT_EQ( US_SolutionSave::Legacy, US_SolutionSave::modeFromCapabilities( false, "OK", { { "save_solution", 1 } } ) );
   EXPECT_EQ( US_SolutionSave::Legacy, US_SolutionSave::modeFromCapabilities( true, "OK", { { "save_solution_in_import", 1 } } ) );

   Script atomic;
   atomic.atomicServer();
   EXPECT_EQ( US_SolutionSave::Atomic, US_SolutionSave::chooseMode( &atomic.db ) );
   EXPECT_TRUE( atomic.called( "solution_save_capabilities" ) );

   Script none;
   EXPECT_EQ( US_SolutionSave::Legacy, US_SolutionSave::chooseMode( &none.db ) );
}

TEST( SolutionSaveBase, IsReadOnlyFromAnAtomicServer )
{
   Script legacy;
   EXPECT_FALSE( US_SolutionSave::readBase( &legacy.db, 12 ).valid );
   EXPECT_FALSE( legacy.called( "get_solution_revision" ) );

   Script atomic;
   atomic.atomicServer();
   atomic.rows["get_solution_revision"] = { { "OK", 77, 5 } };
   const US_SolutionSave::Base base     = US_SolutionSave::readBase( &atomic.db, 12 );
   EXPECT_TRUE( base.valid );
   EXPECT_EQ( 5, base.ownerID );
   EXPECT_EQ( 77u, base.revision );

   Script gone;
   gone.atomicServer();
   gone.rows["get_solution_revision"] = { { "NOT_FOUND", QVariant(), QVariant() } };
   EXPECT_FALSE( US_SolutionSave::readBase( &gone.db, 12 ).valid );

   Script ownerless;
   ownerless.atomicServer();
   ownerless.rows["get_solution_revision"] = { { "OK", 77, QVariant() } };
   EXPECT_FALSE( US_SolutionSave::readBase( &ownerless.db, 12 ).valid );
   EXPECT_FALSE( US_SolutionSave::readBase( &atomic.db, 0 ).valid );
}

TEST( SolutionSaveReport, NewOutcomesGetAClearMessage )
{
   const auto report = []( const QString& outcome )
   {
      US_Solution::SaveResult r;
      r.outcome = outcome;
      r.detail  = "detail";
      return US_SolutionSave::reportForResult( r, US_SolutionSave::NewSolution );
   };

   EXPECT_TRUE( report( "STALE_REVISION" ).text.contains( "changed since" ) );
   EXPECT_TRUE( report( "STALE_REVISION" ).text.contains( "select it again" ) );
   EXPECT_TRUE( report( "DUPLICATE_GUID" ).text.contains( "already exists" ) );
   EXPECT_TRUE( report( "NOT_FOUND" ).text.contains( "no longer exists" ) );
   EXPECT_TRUE( report( "NOT_PERMITTED" ).text.contains( "not permitted" ) );
   EXPECT_TRUE( report( "CONSTITUENT_NOT_FOUND" ).text.contains( "not in the database" ) );
   EXPECT_EQ( IUS_DB2::NOROWS, report( "CONSTITUENT_NOT_FOUND" ).status );
   EXPECT_TRUE( report( "CONSTITUENT_NOT_PERMITTED" ).text.contains( "may not use" ) );
   EXPECT_TRUE( report( "KEY_CONFLICT" ).text.contains( "another" ) );
   EXPECT_TRUE( report( "INCOMPATIBLE_CONTRACT" ).text.contains( "does not support" ) );
   EXPECT_TRUE( report( "INVALID_PAYLOAD" ).text.contains( "detail" ) );
   EXPECT_TRUE( report( "DB_ERROR" ).text.contains( "detail" ) );
   for ( const QString& outcome : { "STALE_REVISION", "NOT_PERMITTED", "WRITE_FAILED", "DB_ERROR" } )
   {
      EXPECT_FALSE( report( outcome ).stored ) << outcome.toStdString();
      EXPECT_NE( IUS_DB2::OK, report( outcome ).status ) << outcome.toStdString();
   }
   EXPECT_TRUE( report( "DB_ERROR" ).keepKey );
   EXPECT_TRUE( report( "NO_RESULT" ).keepKey );
   EXPECT_FALSE( report( "STALE_REVISION" ).keepKey );
   EXPECT_TRUE( report( "REPLAYED" ).stored );
   EXPECT_TRUE( report( "REPLAYED" ).text.isEmpty() );
   EXPECT_TRUE( report( "SAVED" ).text.isEmpty() );
   EXPECT_TRUE( report( "UNCHANGED" ).stored );
}

TEST( SolutionSaveReport, EachPanelKeepsItsOwnWordingForALegacyStatus )
{
   Script     s;
   const auto legacy = [&]( int status, US_SolutionSave::Context context )
   { return US_SolutionSave::reportForLegacyStatus( status, &s.db, context, 3, 4 ); };

   EXPECT_TRUE( legacy( IUS_DB2::OK, US_SolutionSave::NewSolution ).stored );
   EXPECT_TRUE( legacy( IUS_DB2::OK, US_SolutionSave::NewSolution ).text.isEmpty() );

   const auto noBuffer = legacy( IUS_DB2::NO_BUFFER, US_SolutionSave::NewSolution );
   EXPECT_EQ( "Solution DB Save Error", noBuffer.title.toStdString() );
   EXPECT_TRUE( noBuffer.text.contains( "problem saving the buffer" ) );
   EXPECT_TRUE( legacy( IUS_DB2::NOROWS, US_SolutionSave::NewSolution ).text.contains( "component is missing" ) );
   const auto other = legacy( IUS_DB2::DBERROR, US_SolutionSave::NewSolution );
   EXPECT_TRUE( other.text.contains( "solSv2DB: status=" ) );
   EXPECT_TRUE( other.text.contains( "expID,chnID 3 4" ) );

   const auto edit = legacy( IUS_DB2::DBERROR, US_SolutionSave::EditSolution );
   EXPECT_EQ( "Attention", edit.title.toStdString() );
   EXPECT_EQ( "database said no", edit.text.toStdString() );
   EXPECT_EQ( US_SolutionSave::Report::Info, edit.severity );

   const auto upload = legacy( IUS_DB2::DBERROR, US_SolutionSave::Upload );
   EXPECT_EQ( "Solution Upload Error", upload.title.toStdString() );
   EXPECT_TRUE( upload.text.contains( "database said no" ) );
   EXPECT_EQ( US_SolutionSave::Report::Critical, upload.severity );

   EXPECT_EQ( IUS_DB2::NO_ANALYTE, legacy( IUS_DB2::NO_ANALYTE, US_SolutionSave::Import ).status );
   EXPECT_EQ( "database said no", legacy( IUS_DB2::DBERROR, US_SolutionSave::Import ).text.toStdString() );
}

TEST_F( SolutionSaveDesktop, AServerWithoutTheProceduresKeepsTheLegacyPath )
{
   Script s;
   s.failing << "solution_save_capabilities";
   s.noRows << "get_solutionID_from_GUID";

   US_Solution solution = makeSolution();
   solution.buffer.GUID.clear();
   solution.analyteInfo.clear();
   const US_SolutionSave::Report r = save( s, solution, nullptr, nullptr );

   EXPECT_TRUE( s.called( "get_solutionID_from_GUID" ) );
   EXPECT_FALSE( s.called( "save_solution" ) );
   EXPECT_TRUE( s.called( "new_solution" ) );
   EXPECT_TRUE( r.stored );
}

TEST_F( SolutionSaveDesktop, ANewSolutionIsCreatedForTheSettingsInvestigator )
{
   Script s;
   s.atomicServer();
   s.rows["save_solution"] = { { "SAVED", 31, kSolution, 4 } };

   US_Solution solution = makeSolution();
   const auto  r = save( s, solution, nullptr, nullptr, US_SolutionSave::NewSolution, "bbbbbbbb-5555-6666-7777-888888888888" );

   EXPECT_TRUE( r.stored );
   EXPECT_TRUE( r.text.isEmpty() );
   EXPECT_EQ( 31, solution.solutionID );
   EXPECT_EQ( US_Solution::BOTH, solution.saveStatus );
   EXPECT_FALSE( s.called( "new_solution" ) );
   EXPECT_FALSE( s.called( "new_solutionBuffer" ) );
   const QStringList call = s.call( "save_solution" );
   ASSERT_EQ( 5, call.size() );
   EXPECT_EQ( "bbbbbbbb-5555-6666-7777-888888888888", call[2].toStdString() );
   EXPECT_TRUE( IUS_DB2::isNullArgument( call[3] ) );
   const QJsonObject payload = payloadOf( call );
   EXPECT_EQ( "create", payload["intent"].toString().toStdString() );
   EXPECT_EQ( 23, payload["owner_id"].toInt() );
   EXPECT_EQ( kBuffer, payload["constituents"].toObject()["buffer_guid"].toString() );
}

TEST_F( SolutionSaveDesktop, ASolutionWithoutARealNameIsNotSentAsBefore )
{
   Script s;
   s.atomicServer();

   US_Solution blank = makeSolution();
   blank.solutionDesc.clear();
   US_Solution fresh  = makeSolution();
   fresh.solutionDesc = "New Solution";
   for ( US_Solution* solution : { &blank, &fresh } )
   {
      const auto r = save( s, *solution, nullptr, nullptr );
      EXPECT_FALSE( r.stored );
      EXPECT_EQ( IUS_DB2::NOROWS, r.status );
   }
   EXPECT_FALSE( s.called( "save_solution" ) );
}

TEST_F( SolutionSaveDesktop, AnUnsavedBufferThatCannotBeStoredStopsTheSave )
{
   Script s;
   s.atomicServer();
   s.noRows << "get_bufferID";

   US_Solution solution = makeSolution();
   solution.buffer.description.clear();
   const auto r = save( s, solution, nullptr, nullptr );

   EXPECT_FALSE( r.stored );
   EXPECT_EQ( IUS_DB2::NO_BUFFER, r.status );
   EXPECT_FALSE( s.called( "save_solution" ) );
}

TEST_F( SolutionSaveDesktop, AnEditSendsTheLoadedRevisionAndOnlyWhatChanged )
{
   Script s;
   s.atomicServer();
   s.rows["save_solution"] = { { "SAVED", 12, kSolution, 78 } };

   US_Solution original       = makeSolution();
   original.solutionID        = 12;
   US_Solution solution       = original;
   solution.notes             = "changed";
   US_SolutionSave::Base base = baseAt( 77 );

   const auto            r = save( s, solution, &original, &base, US_SolutionSave::EditSolution );

   EXPECT_TRUE( r.stored );
   const QStringList call = s.call( "save_solution" );
   EXPECT_EQ( "77", call[3].toStdString() );
   const QJsonObject payload = payloadOf( call );
   EXPECT_EQ( "edit", payload["intent"].toString().toStdString() );
   EXPECT_EQ( 5, payload["owner_id"].toInt() );
   EXPECT_EQ( QStringList( { "notes" } ), payload["fields"].toObject().keys() );
   EXPECT_EQ( 78u, base.revision );
   EXPECT_EQ( 12, solution.solutionID );
}

TEST_F( SolutionSaveDesktop, AStaleEditIsRefusedWithAClearMessage )
{
   Script s;
   s.atomicServer();
   s.rows["save_solution"] = { { "STALE_REVISION", QVariant(), QVariant(), QVariant() } };

   US_Solution original       = makeSolution();
   original.solutionID        = 12;
   US_Solution solution       = original;
   solution.notes             = "changed";
   US_SolutionSave::Base base = baseAt( 77 );

   const auto            r = save( s, solution, &original, &base, US_SolutionSave::EditSolution );

   EXPECT_FALSE( r.stored );
   EXPECT_TRUE( r.text.contains( "changed since" ) );
   EXPECT_EQ( 77u, base.revision );
}

TEST_F( SolutionSaveDesktop, AnEditThatChangesNothingIsNotSent )
{
   Script s;
   s.atomicServer();

   US_Solution original           = makeSolution();
   original.solutionID            = 12;
   US_Solution           solution = original;
   US_SolutionSave::Base base     = baseAt( 77 );

   const auto            r = save( s, solution, &original, &base, US_SolutionSave::EditSolution );

   EXPECT_TRUE( r.stored );
   EXPECT_TRUE( r.text.isEmpty() );
   EXPECT_FALSE( s.called( "save_solution" ) );
}

TEST_F( SolutionSaveDesktop, AnEditWithoutABaseReadsItAndRefusesWhenItCannot )
{
   Script s;
   s.atomicServer();
   s.rows["get_solution_revision"] = { { "OK", 77, 5 } };
   s.rows["save_solution"]         = { { "SAVED", 12, kSolution, 78 } };

   US_Solution original = makeSolution();
   original.solutionID  = 12;
   US_Solution solution = original;
   solution.notes       = "changed";
   US_SolutionSave::Base none;

   EXPECT_TRUE( save( s, solution, &original, &none, US_SolutionSave::EditSolution ).stored );
   EXPECT_EQ( "77", s.call( "save_solution" )[3].toStdString() );
   EXPECT_EQ( 5, payloadOf( s.call( "save_solution" ) )["owner_id"].toInt() );
   EXPECT_EQ( 78u, none.revision );

   Script broken;
   broken.atomicServer();
   broken.failing << "get_solution_revision";
   US_SolutionSave::Base again;
   const auto            r = save( broken, solution, &original, &again, US_SolutionSave::EditSolution );
   EXPECT_FALSE( r.stored );
   EXPECT_FALSE( broken.called( "save_solution" ) );
   EXPECT_FALSE( r.text.isEmpty() );
}

TEST_F( SolutionSaveDesktop, AnUnknownOutcomeKeepsTheRequestKeyForARetry )
{
   Script s;
   s.atomicServer();
   s.failing << "save_solution";

   US_Solution solution = makeSolution();
   const auto  r        = save( s, solution, nullptr, nullptr );

   EXPECT_FALSE( r.stored );
   EXPECT_TRUE( r.keepKey );
}

namespace
{
void atomicConstituentServer( Script& s )
{
   s.atomicServer();
   s.rows["buffer_save_capabilities"]  = { { "OK", "save_buffer", 1 }, { "OK", "save_buffer_in_import", 1 } };
   s.rows["analyte_save_capabilities"] = { { "OK", "save_analyte", 1 }, { "OK", "save_analyte_in_import", 1 } };
   s.rows["save_solution_in_import"]   = { { "SAVED", 31, kSolution, 4 } };
   s.rows["save_buffer_in_import"]     = { { "SAVED", 8, kBuffer, 4 } };
   s.rows["save_analyte_in_import"]    = { { "SAVED", 9, kAnalyte, 4 } };
   s.noRows << "get_bufferID" << "get_analyteID";
}

US_Solution newConstituentSolution()
{
   US_Solution solution            = makeSolution();
   solution.buffer.description     = "Tris";
   solution.buffer.pH              = 7.4;
   solution.buffer.compressibility = 4.5e-6;
   solution.buffer.density         = 1.0;
   solution.buffer.viscosity       = 1.0;
   US_BufferComponent component;
   component.componentID = "1";
   component.name        = "Tris";
   component.unit        = "mM";
   component.range       = "0-1000 mM";
   solution.buffer.component << component;
   solution.buffer.componentIDs << "1";
   solution.buffer.concentration << 20.0;
   solution.analyteInfo[0].analyte.description = "Lysozyme";
   solution.analyteInfo[0].analyte.sequence    = "ACDEFGHIK";
   solution.analyteInfo[0].analyte.type        = US_Analyte::PROTEIN;
   solution.analyteInfo[0].analyte.vbar20      = 0.72;
   solution.analyteInfo[0].analyte.mw          = 14300.5;
   return solution;
}
} // namespace

TEST_F( SolutionSaveDesktop, AMissingBufferAndAnalyteOfAnImportAreSavedThroughTheInImportEntries )
{
   Script s;
   atomicConstituentServer( s );
   ON_CALL( s.db, transactionActive() ).WillByDefault( Return( true ) );

   US_Solution solution = newConstituentSolution();
   const auto  r        = save( s, solution, nullptr, nullptr, US_SolutionSave::Import );

   EXPECT_TRUE( r.stored ) << r.text.toStdString() << " status " << r.status << " calls " << s.names().join( "," ).toStdString();
   EXPECT_TRUE( s.called( "save_buffer_in_import" ) );
   EXPECT_TRUE( s.called( "save_analyte_in_import" ) );
   EXPECT_TRUE( s.called( "save_solution_in_import" ) );
   for ( const char* standalone : { "save_buffer", "save_analyte", "save_solution", "new_analyte" } )
   {
      EXPECT_FALSE( s.called( standalone ) ) << standalone;
   }
}

TEST_F( SolutionSaveDesktop, AnImportOutsideATransactionKeepsTheLegacyBufferAndAnalyteWriters )
{
   Script s;
   atomicConstituentServer( s );
   s.rows["save_solution"] = { { "SAVED", 31, kSolution, 4 } };
   ON_CALL( s.db, beginTransaction( _ ) ).WillByDefault( Return( true ) );
   ON_CALL( s.db, commitTransaction( _ ) ).WillByDefault( Return( true ) );

   US_Solution solution = newConstituentSolution();
   save( s, solution, nullptr, nullptr, US_SolutionSave::Import );

   EXPECT_FALSE( s.called( "save_buffer_in_import" ) );
   EXPECT_FALSE( s.called( "save_analyte_in_import" ) );
   EXPECT_FALSE( s.called( "save_buffer" ) );
   EXPECT_TRUE( s.called( "new_buffer" ) );
   EXPECT_TRUE( s.called( "new_analyte" ) );
}

TEST_F( SolutionSaveDesktop, AnImportOfAServerWithoutTheConstituentEntriesUsesTheLegacyWritersInTheTransaction )
{
   Script s;
   atomicConstituentServer( s );
   s.rows["buffer_save_capabilities"]  = { { "OK", "save_buffer", 1 } };
   s.rows["analyte_save_capabilities"] = { { "OK", "save_analyte", 1 } };
   ON_CALL( s.db, transactionActive() ).WillByDefault( Return( true ) );
   ON_CALL( s.db, beginTransaction( _ ) ).WillByDefault( Return( true ) );

   US_Solution solution = newConstituentSolution();
   save( s, solution, nullptr, nullptr, US_SolutionSave::Import );

   EXPECT_FALSE( s.called( "save_buffer_in_import" ) );
   EXPECT_FALSE( s.called( "save_analyte_in_import" ) );
   EXPECT_TRUE( s.called( "new_analyte" ) );
}

TEST_F( SolutionSaveDesktop, AnImportBufferThatTheServerRefusesIsReportedAsAMissingBuffer )
{
   Script s;
   atomicConstituentServer( s );
   s.rows["save_buffer_in_import"] = { { "COMPONENT_NOT_FOUND", QVariant(), QVariant(), QVariant() } };
   ON_CALL( s.db, transactionActive() ).WillByDefault( Return( true ) );

   US_Solution solution = newConstituentSolution();
   const auto  r        = save( s, solution, nullptr, nullptr, US_SolutionSave::Import );

   EXPECT_FALSE( r.stored );
   EXPECT_EQ( IUS_DB2::NO_BUFFER, r.status );
   EXPECT_FALSE( s.called( "save_solution_in_import" ) );
}

TEST_F( SolutionSaveDesktop, AnImportAnalyteThatTheServerRefusesIsReportedAsAMissingAnalyte )
{
   Script s;
   atomicConstituentServer( s );
   s.rows["save_analyte_in_import"] = { { "TRANSACTION_LOST", QVariant(), QVariant(), QVariant() } };
   ON_CALL( s.db, transactionActive() ).WillByDefault( Return( true ) );

   US_Solution solution = newConstituentSolution();
   const auto  r        = save( s, solution, nullptr, nullptr, US_SolutionSave::Import );

   EXPECT_FALSE( r.stored );
   EXPECT_EQ( IUS_DB2::NO_ANALYTE, r.status );
   EXPECT_FALSE( s.called( "save_solution_in_import" ) );
}
