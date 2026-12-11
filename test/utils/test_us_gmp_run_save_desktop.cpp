//! \file test_us_gmp_run_save_desktop.cpp
// GMP run creation and the failed-run reset: the atomic or legacy choice, the requests, and the legacy
// sequence stopping at its first failure.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_gmp_run_save.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using ::testing::_;
using ::testing::Matcher;
using ::testing::NiceMock;
using ::testing::Return;

namespace
{
Matcher<const QStringList&> anyArgs()
{
   return Matcher<const QStringList&>( _ );
}

using Rows = QList<QVariantList>;

// A database that answers each procedure with canned rows or statuses and records the calls in order
class Script
{
   public:
      NiceMock<US_DB2_Mock> db;
      QMap<QString, Rows>   rows;
      QMap<QString, int>    statuses;  //!< A status other than OK for a status procedure
      QMap<QString, int>    functions; //!< The ID a function returns; default 5
      QSet<QString>         failing;   //!< Procedures whose call fails outright
      QList<QStringList>    sent;
      int                   insertID{ 41 };

      Script()
      {
         const auto run = [this]( const QStringList& a )
         {
            sent << a;
            current = a.value( 0 );
            pos     = -1;
         };
         ON_CALL( db, resultQuery( anyArgs() ) ).WillByDefault( run );
         ON_CALL( db, query( anyArgs() ) ).WillByDefault( run );
         ON_CALL( db, statusQuery( anyArgs() ) ).WillByDefault( [this]( const QStringList& a )
         {
            sent << a;
            current = a.value( 0 );
            return statuses.value( current, static_cast<int>( IUS_DB2::OK ) );
         } );
         ON_CALL( db, functionQuery( anyArgs() ) ).WillByDefault( [this]( const QStringList& a )
         {
            sent << a;
            current = a.value( 0 );
            return functions.value( current, 5 );
         } );
         ON_CALL( db, lastInsertID() ).WillByDefault( [this]() { return insertID; } );
         ON_CALL( db, lastErrno() ).WillByDefault( [this]()
         {
            return failing.contains( current ) ? static_cast<int>( IUS_DB2::DBERROR ) : static_cast<int>( IUS_DB2::OK );
         } );
         ON_CALL( db, lastError() ).WillByDefault( Return( QString( "database said no" ) ) );
         ON_CALL( db, next() ).WillByDefault( [this]() { return ++pos < rows.value( current ).size(); } );
         ON_CALL( db, value( _ ) ).WillByDefault( [this]( unsigned i ) { return rows.value( current ).value( pos ).value( static_cast<int>( i ) ); } );
      }

      QStringList names() const
      {
         QStringList out;
         for ( const QStringList& a : sent )
         {
            out << a.value( 0 );
         }
         return out;
      }

      QStringList call( const QString& name ) const
      {
         for ( const QStringList& a : sent )
         {
            if ( a.value( 0 ) == name )
            {
               return a;
            }
         }
         return QStringList();
      }

      bool called( const QString& name ) const { return !call( name ).isEmpty(); }

      void atomicServer()
      {
         rows[ "gmp_run_capabilities" ] = { { "OK", "save_gmp_run", 1 }, { "OK", "reset_gmp_run", 1 } };
      }

   private:
      QString current;
      int     pos{ -1 };
};

US_GmpRunSave::CreateRequest request( US_GmpRunSave::Variant variant, const QString& expType = "VELOCITY", bool review = true )
{
   US_GmpRunSave::CreateRequest r;
   r.variant = variant;
   r.details = { { "protocolName", "Prot" }, { "CellChNumber", "2" }, { "TripleNumber", "1/A" }, { "duration", "3600" },
                 { "experimentName", "run1" }, { "experimentId", "7" }, { "OptimaName", "Optima 1" }, { "invID_passed", "2" },
                 { "label", "Lbl" }, { "gmpRun", "YES" }, { "aprofileguid", "g" }, { "operatorID", "3" }, { "expType", expType },
                 { "dataPath", "/d" }, { "dataSource", "INSTRUMENT" }, { "status", "EDITING" }, { "filenameProtDevDataDisk", "f.auc" } };
   r.hasReview = review;
   if ( review )
   {
      r.review     = { "Prot", "[\"o\"]", "[\"r\"]", "[\"a\"]", "[\"s\"]", "{\"Created by\":[]}" };
      r.statusJson = "{\"Comment\":\"c\"}";
      r.abdeType   = expType == "ABDE" ? "SWL" : "";
   }
   r.historyID = variant == US_GmpRunSave::ProtDev ? 100 : 0;
   return r;
}

US_GmpRunSave::ResetRequest resetRequest()
{
   US_GmpRunSave::ResetRequest r;
   r.autoflowID     = 12;
   r.intensityID    = 3;
   r.statusID       = 4;
   r.failedID       = 5;
   r.analysisIDs    = { 21, 22 };
   r.reportIDs      = { 31, 32 };
   r.expectedStatus = "REPORT";
   return r;
}

QJsonObject payloadOf( const QStringList& call )
{
   return QJsonDocument::fromJson( call.value( 4 ).toUtf8() ).object();
}

QStringList keysOf( const QJsonObject& o )
{
   QStringList k = o.keys();
   k.sort();
   return k;
}
} // namespace

TEST( GmpRunSaveMode, OnlyAnOkAnswerWithTheOperationAtThisVersionIsAtomic )
{
   const QList<US_GmpRunSave::Operation> good = { { "save_gmp_run", 1 }, { "reset_gmp_run", 1 } };

   EXPECT_EQ( US_GmpRunSave::Atomic, US_GmpRunSave::modeFromCapabilities( true, "OK", good, "save_gmp_run" ) );
   EXPECT_EQ( US_GmpRunSave::Atomic, US_GmpRunSave::modeFromCapabilities( true, "OK", good, "reset_gmp_run" ) );
   EXPECT_EQ( US_GmpRunSave::Legacy, US_GmpRunSave::modeFromCapabilities( false, "OK", good, "save_gmp_run" ) );
   EXPECT_EQ( US_GmpRunSave::Legacy, US_GmpRunSave::modeFromCapabilities( true, "NOT_PERMITTED", good, "save_gmp_run" ) );
   EXPECT_EQ( US_GmpRunSave::Legacy, US_GmpRunSave::modeFromCapabilities( true, "OK", {}, "save_gmp_run" ) );
   EXPECT_EQ( US_GmpRunSave::Legacy, US_GmpRunSave::modeFromCapabilities( true, "OK", { { "save_gmp_run", 2 } }, "save_gmp_run" ) );
   EXPECT_EQ( US_GmpRunSave::Legacy, US_GmpRunSave::modeFromCapabilities( true, "OK", { { "save_gmp_run", 1 } }, "reset_gmp_run" ) );
}

TEST( GmpRunSaveMode, AMissingProcedureOrADeniedCallIsLegacy )
{
   Script absent;
   absent.failing << "gmp_run_capabilities";
   EXPECT_EQ( US_GmpRunSave::Legacy, US_GmpRunSave::chooseMode( &absent.db, "save_gmp_run" ) );
   EXPECT_TRUE( absent.called( "gmp_run_capabilities" ) );

   Script denied;
   denied.rows[ "gmp_run_capabilities" ] = { { "NOT_PERMITTED", QVariant(), QVariant() } };
   EXPECT_EQ( US_GmpRunSave::Legacy, US_GmpRunSave::chooseMode( &denied.db, "save_gmp_run" ) );

   Script atomic;
   atomic.atomicServer();
   EXPECT_EQ( US_GmpRunSave::Atomic, US_GmpRunSave::chooseMode( &atomic.db, "reset_gmp_run" ) );
}

TEST( GmpRunSavePayload, HoldsExactlyTheMembersEachVariantNeeds )
{
   const QStringList common = { "aprofileguid", "cellchnum", "duration", "exptype", "invid", "label", "operatorid", "optimaname", "protname", "runname", "triplenum" };
   const auto        with   = [&common]( QStringList extra ) { QStringList l = common; l << extra; l.sort(); return l; };

   const QJsonObject instrument = QJsonDocument::fromJson( US_GmpRunSave::createPayload( request( US_GmpRunSave::Instrument ) ).toUtf8() ).object();
   EXPECT_EQ( "instrument", instrument[ "variant" ].toString().toStdString() );
   EXPECT_EQ( with( { "expid", "gmprun" } ), keysOf( instrument[ "run" ].toObject() ) );
   EXPECT_TRUE( instrument[ "history_id" ].isNull() );

   const QJsonObject disk = QJsonDocument::fromJson( US_GmpRunSave::createPayload( request( US_GmpRunSave::DataDisk ) ).toUtf8() ).object();
   EXPECT_EQ( "datadisk", disk[ "variant" ].toString().toStdString() );
   EXPECT_EQ( with( { "datapath", "datasource", "gmprun" } ), keysOf( disk[ "run" ].toObject() ) );

   const QJsonObject dev = QJsonDocument::fromJson( US_GmpRunSave::createPayload( request( US_GmpRunSave::ProtDev ) ).toUtf8() ).object();
   EXPECT_EQ( "protdev", dev[ "variant" ].toString().toStdString() );
   EXPECT_EQ( with( { "datapath", "datasource", "expid", "filenameprotdev", "status" } ), keysOf( dev[ "run" ].toObject() ) );
   EXPECT_EQ( 100, dev[ "history_id" ].toInt() );

   // Integers go as integers, text as text
   const QJsonObject run = instrument[ "run" ].toObject();
   EXPECT_TRUE( run[ "duration" ].isDouble() );
   EXPECT_EQ( 3600, run[ "duration" ].toInt() );
   EXPECT_EQ( 7, run[ "expid" ].toInt() );
   EXPECT_EQ( "Prot", run[ "protname" ].toString().toStdString() );
}

TEST( GmpRunSavePayload, ReviewStatusAndTypeFollowTheRequest )
{
   const QJsonObject with = QJsonDocument::fromJson( US_GmpRunSave::createPayload( request( US_GmpRunSave::Instrument, "ABDE" ) ).toUtf8() ).object();
   EXPECT_EQ( "SWL", with[ "abde_etype" ].toString().toStdString() );
   EXPECT_EQ( "{\"Comment\":\"c\"}", with[ "status_json" ].toString().toStdString() );
   EXPECT_EQ( QStringList( { "approvers", "log", "name", "operators", "reviewers", "smes" } ), keysOf( with[ "review" ].toObject() ) );

   const QJsonObject without = QJsonDocument::fromJson( US_GmpRunSave::createPayload( request( US_GmpRunSave::Instrument, "ABDE", false ) ).toUtf8() ).object();
   EXPECT_TRUE( without[ "review" ].isNull() );
   EXPECT_TRUE( without[ "status_json" ].isNull() );
   EXPECT_TRUE( without[ "abde_etype" ].isNull() );

   const QJsonObject velocity = QJsonDocument::fromJson( US_GmpRunSave::createPayload( request( US_GmpRunSave::Instrument ) ).toUtf8() ).object();
   EXPECT_TRUE( velocity[ "abde_etype" ].isNull() );
}

TEST( GmpRunSaveKey, AFixedRequestKeepsItsKeyWhateverTheLogTimestampIs )
{
   US_GmpRunSave::KeyMemory keys;
   US_GmpRunSave::CreateRequest first = request( US_GmpRunSave::Instrument );
   first.review.log = "{\"Created by\":[{\"timeDate\":\"12-01-2026 10:00:01\"}]}";
   US_GmpRunSave::CreateRequest again = first;
   again.review.log = "{\"Created by\":[{\"timeDate\":\"12-01-2026 10:00:09\"}]}";

   const QString key = keys.keyFor( US_GmpRunSave::keyPayload( first ) );
   EXPECT_EQ( key, keys.keyFor( US_GmpRunSave::keyPayload( again ) ) );

   US_GmpRunSave::CreateRequest other = again;
   other.details[ "experimentName" ] = "run2";
   EXPECT_NE( key, keys.keyFor( US_GmpRunSave::keyPayload( other ) ) );
}

TEST( GmpRunSaveKey, AFailedCreateLeavesTheDetailsAndARetryStartsFromThem )
{
   QMap<QString, QString> details = request( US_GmpRunSave::ProtDev ).details;
   details[ "autoflowID" ] = "100";
   const QMap<QString, QString> before = details;

   Script failing;
   failing.rows[ "save_gmp_run" ] = { { "INVALID_PAYLOAD", 55, QVariant(), QVariant() } };
   const US_GmpRunSave::Result bad = US_GmpRunSave::createAtomic( &failing.db, US_GmpRunSave::requestFor( US_GmpRunSave::ProtDev, details ), "k" );
   US_GmpRunSave::recordResult( bad, details );
   EXPECT_FALSE( bad.stored() );
   EXPECT_EQ( before, details );

   const US_GmpRunSave::CreateRequest retry = US_GmpRunSave::requestFor( US_GmpRunSave::ProtDev, details );
   EXPECT_EQ( 100, retry.historyID );

   Script ok;
   ok.rows[ "save_gmp_run" ] = { { "SAVED", 200, 13, 14 } };
   US_GmpRunSave::recordResult( US_GmpRunSave::createAtomic( &ok.db, retry, "k" ), details );
   EXPECT_EQ( "200", details[ "autoflowID" ].toStdString() );
   EXPECT_EQ( "13", details[ "gmpReviewID" ].toStdString() );
   EXPECT_EQ( "14", details[ "statusID" ].toStdString() );
}

TEST( GmpRunSavePayload, ResetHoldsTheIdsAndNullsForMissingOnes )
{
   const QJsonObject p = QJsonDocument::fromJson( US_GmpRunSave::resetPayload( resetRequest() ).toUtf8() ).object();
   EXPECT_EQ( QStringList( { "analysis_ids", "autoflow_id", "expected_status", "failed_id", "intensity_id", "report_ids", "status_id" } ), keysOf( p ) );
   EXPECT_EQ( 12, p[ "autoflow_id" ].toInt() );
   EXPECT_EQ( 3, p[ "intensity_id" ].toInt() );
   EXPECT_EQ( 2, p[ "analysis_ids" ].toArray().size() );
   EXPECT_EQ( 32, p[ "report_ids" ].toArray().at( 1 ).toInt() );
   EXPECT_EQ( "REPORT", p[ "expected_status" ].toString().toStdString() );

   US_GmpRunSave::ResetRequest bare;
   bare.autoflowID = 9;
   const QJsonObject b = QJsonDocument::fromJson( US_GmpRunSave::resetPayload( bare ).toUtf8() ).object();
   EXPECT_TRUE( b[ "intensity_id" ].isNull() );
   EXPECT_TRUE( b[ "status_id" ].isNull() );
   EXPECT_TRUE( b[ "failed_id" ].isNull() );
   EXPECT_TRUE( b[ "expected_status" ].isNull() );
   EXPECT_TRUE( b[ "analysis_ids" ].toArray().isEmpty() );
}

TEST( GmpRunSaveAtomic, CreateSendsOneCallWithTheKeyAndReadsTheIds )
{
   Script s;
   s.rows[ "save_gmp_run" ] = { { "SAVED", 12, 13, 14 } };
   const US_GmpRunSave::Result r = US_GmpRunSave::createAtomic( &s.db, request( US_GmpRunSave::Instrument ), "k-1" );

   EXPECT_TRUE( r.stored() );
   EXPECT_TRUE( r.atomic );
   EXPECT_EQ( 12, r.autoflowID );
   EXPECT_EQ( 13, r.reviewID );
   EXPECT_EQ( 14, r.statusID );
   EXPECT_EQ( QStringList( { "save_gmp_run" } ), s.names() );
   const QStringList call = s.call( "save_gmp_run" );
   EXPECT_EQ( "1", call.value( 1 ).toStdString() );
   EXPECT_EQ( "k-1", call.value( 2 ).toStdString() );

   Script fresh;
   fresh.rows[ "save_gmp_run" ] = { { "SAVED", 12, QVariant(), QVariant() } };
   US_GmpRunSave::createAtomic( &fresh.db, request( US_GmpRunSave::Instrument, "VELOCITY", false ), QString() );
   EXPECT_FALSE( fresh.call( "save_gmp_run" ).value( 2 ).isEmpty() );
   EXPECT_NE( "k-1", fresh.call( "save_gmp_run" ).value( 2 ).toStdString() );
}

TEST( GmpRunSaveAtomic, ReplayCountsAsStoredAndOtherOutcomesDoNot )
{
   Script replay;
   replay.rows[ "save_gmp_run" ] = { { "REPLAYED", 12, 13, 14 } };
   EXPECT_TRUE( US_GmpRunSave::createAtomic( &replay.db, request( US_GmpRunSave::Instrument ), "k" ).stored() );

   for ( const QString& outcome : { "KEY_CONFLICT", "NOT_PERMITTED", "INVALID_PAYLOAD", "NOT_FOUND", "WRITE_FAILED", "TRANSACTION_ACTIVE" } )
   {
      Script s;
      s.rows[ "save_gmp_run" ] = { { outcome, QVariant(), QVariant(), QVariant() } };
      const US_GmpRunSave::Result r = US_GmpRunSave::createAtomic( &s.db, request( US_GmpRunSave::Instrument ), "k" );
      EXPECT_FALSE( r.stored() ) << outcome.toStdString();
      EXPECT_EQ( outcome, r.outcome );
      EXPECT_FALSE( US_GmpRunSave::reportForResult( r, false ).text.isEmpty() ) << outcome.toStdString();
   }

   Script failing;
   failing.failing << "save_gmp_run";
   const US_GmpRunSave::Result f = US_GmpRunSave::createAtomic( &failing.db, request( US_GmpRunSave::Instrument ), "k" );
   EXPECT_EQ( "DB_ERROR", f.outcome.toStdString() );

   Script none;
   EXPECT_EQ( "NO_RESULT", US_GmpRunSave::createAtomic( &none.db, request( US_GmpRunSave::Instrument ), "k" ).outcome.toStdString() );
}

TEST( GmpRunSaveAtomic, ResetReadsTheOutcomeAndTheStatus )
{
   Script s;
   s.rows[ "reset_gmp_run" ] = { { "SAVED", 12, "LIVE_UPDATE" } };
   const US_GmpRunSave::Result r = US_GmpRunSave::resetAtomic( &s.db, resetRequest(), "k-2" );
   EXPECT_TRUE( r.stored() );
   EXPECT_EQ( 12, r.autoflowID );
   EXPECT_EQ( "LIVE_UPDATE", r.currentStatus.toStdString() );
   EXPECT_EQ( QStringList( { "reset_gmp_run" } ), s.names() );
   EXPECT_EQ( "k-2", s.call( "reset_gmp_run" ).value( 2 ).toStdString() );

   Script changed;
   changed.rows[ "reset_gmp_run" ] = { { "STATUS_CHANGED", 12, "ANALYSIS" } };
   const US_GmpRunSave::Result c = US_GmpRunSave::resetAtomic( &changed.db, resetRequest(), "k" );
   EXPECT_FALSE( c.stored() );
   const US_GmpRunSave::Report report = US_GmpRunSave::reportForResult( c, true );
   EXPECT_TRUE( report.text.contains( "ANALYSIS" ) );
}

// ---- The legacy sequence ----

namespace
{
QStringList expectedCreateSequence( US_GmpRunSave::Variant variant, const QString& expType, bool review )
{
   QStringList s = { "set_autoflow_auto_increment" };
   s << ( variant == US_GmpRunSave::DataDisk ? "add_autoflow_record_datadisk" : variant == US_GmpRunSave::ProtDev ? "add_autoflow_record_dev" : "add_autoflow_record" );
   s << "add_autoflow_stages_record";
   if ( variant == US_GmpRunSave::ProtDev )
   {
      s << "mark_autoflowHistoryDevRun_Processed";
   }
   if ( review )
   {
      s << "new_gmp_review_record" << "update_autoflow_with_gmpReviewID" << "new_autoflowStatusGMPCreate_record" << "update_autoflow_with_statusID";
      if ( expType == "ABDE" )
      {
         s << "new_autoflowAnalysisABDE_record" << "new_autoflowAnalyisABDEstages_record";
      }
      else if ( expType == "VELOCITY-MWL" )
      {
         s << "new_autoflowAnalysisVelMwl_record" << "new_autoflowAnalyisVelMwlStages_record";
      }
   }
   return s;
}

struct Shape
{
      US_GmpRunSave::Variant variant;
      QString                expType;
      bool                   review;
};

QList<Shape> shapes()
{
   return { { US_GmpRunSave::Instrument, "VELOCITY", false }, { US_GmpRunSave::Instrument, "VELOCITY", true },
            { US_GmpRunSave::Instrument, "ABDE", true },       { US_GmpRunSave::Instrument, "VELOCITY-MWL", true },
            { US_GmpRunSave::DataDisk, "VELOCITY", true },     { US_GmpRunSave::DataDisk, "ABDE", false },
            { US_GmpRunSave::ProtDev, "VELOCITY", true },      { US_GmpRunSave::ProtDev, "VELOCITY-MWL", true },
            { US_GmpRunSave::ProtDev, "ABDE", true } };
}
} // namespace

TEST( GmpRunSaveLegacy, CreateRunsTheExistingProceduresInTheExistingOrder )
{
   for ( const Shape& sh : shapes() )
   {
      Script s;
      s.insertID = 41;
      const US_GmpRunSave::Result r = US_GmpRunSave::createLegacy( &s.db, request( sh.variant, sh.expType, sh.review ) );
      SCOPED_TRACE( sh.expType.toStdString() + ( sh.review ? " review" : " plain" ) );
      EXPECT_TRUE( r.stored() );
      EXPECT_FALSE( r.atomic );
      EXPECT_EQ( expectedCreateSequence( sh.variant, sh.expType, sh.review ), s.names() );
      EXPECT_EQ( 41, r.autoflowID );
      EXPECT_EQ( sh.review ? 41 : 0, r.reviewID );
      EXPECT_EQ( sh.review ? 5 : 0, r.statusID );
   }
}

TEST( GmpRunSaveLegacy, CreatePassesTheArgumentsTheExistingProceduresTake )
{
   Script s;
   US_GmpRunSave::createLegacy( &s.db, request( US_GmpRunSave::Instrument, "ABDE" ) );
   EXPECT_EQ( QStringList( { "add_autoflow_record", "Prot", "2", "1/A", "3600", "run1", "7", "Optima 1", "2", "Lbl", "YES", "g", "3", "ABDE" } ),
              s.call( "add_autoflow_record" ) );
   EXPECT_EQ( QStringList( { "add_autoflow_stages_record", "41" } ), s.call( "add_autoflow_stages_record" ) );
   EXPECT_EQ( QStringList( { "new_gmp_review_record", "41", "Prot", "[\"o\"]", "[\"r\"]", "[\"a\"]", "[\"s\"]", "{\"Created by\":[]}" } ),
              s.call( "new_gmp_review_record" ) );
   EXPECT_EQ( QStringList( { "update_autoflow_with_statusID", "41", "5" } ), s.call( "update_autoflow_with_statusID" ) );
   EXPECT_EQ( QStringList( { "new_autoflowAnalysisABDE_record", "41", "SWL" } ), s.call( "new_autoflowAnalysisABDE_record" ) );

   Script disk;
   US_GmpRunSave::createLegacy( &disk.db, request( US_GmpRunSave::DataDisk ) );
   EXPECT_EQ( QStringList( { "add_autoflow_record_datadisk", "Prot", "2", "1/A", "3600", "run1", "2", "Lbl", "YES", "g", "3", "VELOCITY", "/d", "Optima 1", "INSTRUMENT" } ),
              disk.call( "add_autoflow_record_datadisk" ) );

   Script dev;
   US_GmpRunSave::createLegacy( &dev.db, request( US_GmpRunSave::ProtDev ) );
   EXPECT_EQ( QStringList( { "add_autoflow_record_dev", "Prot", "2", "1/A", "3600", "run1", "7", "Optima 1", "2", "Lbl", "g", "3", "VELOCITY", "/d", "INSTRUMENT", "EDITING", "f.auc" } ),
              dev.call( "add_autoflow_record_dev" ) );
   EXPECT_EQ( QStringList( { "mark_autoflowHistoryDevRun_Processed", "100" } ), dev.call( "mark_autoflowHistoryDevRun_Processed" ) );
}

TEST( GmpRunSaveLegacy, CreateStopsAtTheFirstFailureAndNamesIt )
{
   for ( const Shape& sh : shapes() )
   {
      const QStringList sequence = expectedCreateSequence( sh.variant, sh.expType, sh.review );
      for ( int i = 0; i < sequence.size(); ++i )
      {
         Script s;
         const QString failing = sequence.at( i );
         if ( failing == "new_autoflowStatusGMPCreate_record" || failing == "new_autoflowAnalysisABDE_record" || failing == "new_autoflowAnalysisVelMwl_record" )
         {
            s.functions[ failing ] = 0;
         }
         else
         {
            s.statuses[ failing ] = IUS_DB2::DBERROR;
         }
         SCOPED_TRACE( sh.expType.toStdString() + " fails at " + failing.toStdString() );
         const US_GmpRunSave::Result r = US_GmpRunSave::createLegacy( &s.db, request( sh.variant, sh.expType, sh.review ) );
         EXPECT_FALSE( r.stored() );
         EXPECT_EQ( "STEP_FAILED", r.outcome.toStdString() );
         EXPECT_EQ( failing, r.step );
         EXPECT_EQ( sequence.mid( 0, i + 1 ), s.names() ) << "nothing after the failed step is called";
         EXPECT_EQ( i >= 2 ? 41 : 0, r.autoflowID ) << "the run row is named once it exists";
         const US_GmpRunSave::Report report = US_GmpRunSave::reportForResult( r, false );
         EXPECT_TRUE( report.text.contains( failing ) );
         EXPECT_EQ( i >= 2, report.text.contains( "41" ) );
      }
   }
}

TEST( GmpRunSaveLegacy, CreateStopsWhenNoRunIDComesBack )
{
   Script s;
   s.insertID = 0;
   const US_GmpRunSave::Result r = US_GmpRunSave::createLegacy( &s.db, request( US_GmpRunSave::Instrument ) );
   EXPECT_EQ( "STEP_FAILED", r.outcome.toStdString() );
   EXPECT_EQ( "add_autoflow_record", r.step.toStdString() );
   EXPECT_FALSE( s.called( "add_autoflow_stages_record" ) );

   Script noReview;
   noReview.insertID = 41;
   noReview.statuses.clear();
   // The review record ID is read right after the review call; a zero stops there
   Script z;
   int calls = 0;
   ON_CALL( z.db, lastInsertID() ).WillByDefault( [&calls]() { return ++calls == 1 ? 41 : 0; } );
   const US_GmpRunSave::Result rz = US_GmpRunSave::createLegacy( &z.db, request( US_GmpRunSave::Instrument ) );
   EXPECT_EQ( "new_gmp_review_record", rz.step.toStdString() );
   EXPECT_EQ( 41, rz.autoflowID );
   EXPECT_FALSE( z.called( "update_autoflow_with_gmpReviewID" ) );
}

namespace
{
QStringList expectedResetSequence()
{
   return { "autoflow_stages_revert", "delete_autoflow_intensity_record", "delete_autoflow_status_record", "delete_autoflow_failed_record",
            "update_autoflow_analysis_record_at_deletion", "update_autoflow_analysis_record_at_deletion",
            "delete_autoflow_analysis_history_records_by_autoflowID", "delete_autoflow_model_links_records_by_autoflowID",
            "delete_autoflow_history_record", "update_autoflow_at_reset_live_update", "update_autoflow_report_at_import",
            "update_autoflow_report_at_import" };
}
} // namespace

TEST( GmpRunSaveLegacy, ResetRunsTheExistingProceduresInTheExistingOrder )
{
   Script s;
   const US_GmpRunSave::Result r = US_GmpRunSave::resetLegacy( &s.db, resetRequest() );
   EXPECT_TRUE( r.stored() );
   EXPECT_EQ( "LIVE_UPDATE", r.currentStatus.toStdString() );
   EXPECT_EQ( expectedResetSequence(), s.names() );
   EXPECT_EQ( QStringList( { "delete_autoflow_intensity_record", "12", "3" } ), s.call( "delete_autoflow_intensity_record" ) );
   EXPECT_EQ( QStringList( { "update_autoflow_analysis_record_at_deletion", "Canceled for Failed run, top-level", "21" } ),
              s.call( "update_autoflow_analysis_record_at_deletion" ) );
   EXPECT_EQ( QStringList( { "update_autoflow_report_at_import", "31", "none" } ), s.call( "update_autoflow_report_at_import" ) );
}

TEST( GmpRunSaveLegacy, ResetSkipsCallsForRecordsTheRunNeverHad )
{
   Script s;
   US_GmpRunSave::ResetRequest bare;
   bare.autoflowID = 12;
   EXPECT_TRUE( US_GmpRunSave::resetLegacy( &s.db, bare ).stored() );
   EXPECT_EQ( QStringList( { "autoflow_stages_revert", "delete_autoflow_analysis_history_records_by_autoflowID", "delete_autoflow_model_links_records_by_autoflowID",
                             "delete_autoflow_history_record", "update_autoflow_at_reset_live_update" } ), s.names() );
}

TEST( GmpRunSaveLegacy, ResetToleratesMissingChildRecordsButNotAMissingRun )
{
   // Records that are normally absent report no record; that is not a failure
   Script s;
   for ( const QString& name : { "update_autoflow_analysis_record_at_deletion", "delete_autoflow_analysis_history_records_by_autoflowID",
                                 "delete_autoflow_model_links_records_by_autoflowID", "delete_autoflow_history_record", "update_autoflow_report_at_import" } )
   {
      s.statuses[ name ] = IUS_DB2::NO_AUTOFLOW_RECORD;
   }
   EXPECT_TRUE( US_GmpRunSave::resetLegacy( &s.db, resetRequest() ).stored() );
   EXPECT_EQ( expectedResetSequence(), s.names() );

   Script run;
   run.statuses[ "update_autoflow_at_reset_live_update" ] = IUS_DB2::NO_AUTOFLOW_RECORD;
   const US_GmpRunSave::Result r = US_GmpRunSave::resetLegacy( &run.db, resetRequest() );
   EXPECT_FALSE( r.stored() );
   EXPECT_EQ( "update_autoflow_at_reset_live_update", r.step.toStdString() );
}

TEST( GmpRunSaveLegacy, ResetStopsAtTheFirstFailureAndNamesIt )
{
   const QStringList sequence = expectedResetSequence();
   for ( int i = 0; i < sequence.size(); ++i )
   {
      Script s;
      // The second call of a repeated procedure is the one that fails when i points at it
      const QString failing = sequence.at( i );
      int           seen    = 0;
      const int     which   = sequence.mid( 0, i + 1 ).count( failing );
      ON_CALL( s.db, statusQuery( anyArgs() ) ).WillByDefault( [&]( const QStringList& a )
      {
         s.sent << a;
         if ( a.value( 0 ) == failing && ++seen == which )
         {
            return static_cast<int>( IUS_DB2::DBERROR );
         }
         return static_cast<int>( IUS_DB2::OK );
      } );
      SCOPED_TRACE( "fails at " + failing.toStdString() + " #" + std::to_string( which ) );
      const US_GmpRunSave::Result r = US_GmpRunSave::resetLegacy( &s.db, resetRequest() );
      EXPECT_FALSE( r.stored() );
      EXPECT_EQ( "STEP_FAILED", r.outcome.toStdString() );
      EXPECT_EQ( failing, r.step );
      EXPECT_EQ( sequence.mid( 0, i + 1 ), s.names() );
      EXPECT_TRUE( US_GmpRunSave::reportForResult( r, true ).text.contains( failing ) );
   }
}

TEST( GmpRunSaveChoice, TheAtomicCallIsUsedWhenOfferedAndTheSequenceWhenNot )
{
   Script atomic;
   atomic.atomicServer();
   atomic.rows[ "save_gmp_run" ]  = { { "SAVED", 12, 13, 14 } };
   atomic.rows[ "reset_gmp_run" ] = { { "SAVED", 12, "LIVE_UPDATE" } };
   EXPECT_TRUE( US_GmpRunSave::create( &atomic.db, request( US_GmpRunSave::Instrument ), "k" ).atomic );
   EXPECT_TRUE( US_GmpRunSave::reset( &atomic.db, resetRequest(), "k" ).atomic );
   EXPECT_FALSE( atomic.called( "add_autoflow_record" ) );
   EXPECT_FALSE( atomic.called( "autoflow_stages_revert" ) );

   Script legacy;
   legacy.failing << "gmp_run_capabilities";
   EXPECT_FALSE( US_GmpRunSave::create( &legacy.db, request( US_GmpRunSave::Instrument ), "k" ).atomic );
   EXPECT_FALSE( US_GmpRunSave::reset( &legacy.db, resetRequest(), "k" ).atomic );
   EXPECT_FALSE( legacy.called( "save_gmp_run" ) );
   EXPECT_FALSE( legacy.called( "reset_gmp_run" ) );
   EXPECT_TRUE( legacy.called( "add_autoflow_record" ) );
   EXPECT_TRUE( legacy.called( "autoflow_stages_revert" ) );

   // A server that offers only creation uses the sequence for the reset
   Script half;
   half.rows[ "gmp_run_capabilities" ] = { { "OK", "save_gmp_run", 1 } };
   half.rows[ "save_gmp_run" ]         = { { "SAVED", 12, 13, 14 } };
   EXPECT_TRUE( US_GmpRunSave::create( &half.db, request( US_GmpRunSave::Instrument ), "k" ).atomic );
   EXPECT_FALSE( US_GmpRunSave::reset( &half.db, resetRequest(), "k" ).atomic );
}

TEST( GmpRunSaveReport, EveryRefusalHasAMessageAndASuccessHasNone )
{
   US_GmpRunSave::Result ok;
   ok.outcome = "SAVED";
   EXPECT_TRUE( US_GmpRunSave::reportForResult( ok, false ).stored );
   EXPECT_TRUE( US_GmpRunSave::reportForResult( ok, false ).text.isEmpty() );
   ok.outcome = "REPLAYED";
   EXPECT_TRUE( US_GmpRunSave::reportForResult( ok, true ).stored );

   for ( const QString& outcome : { "NOT_PERMITTED", "KEY_CONFLICT", "NOT_FOUND", "STATUS_CHANGED", "INCOMPATIBLE_CONTRACT", "INVALID_PAYLOAD", "WRITE_FAILED", "DB_ERROR" } )
   {
      US_GmpRunSave::Result r;
      r.outcome = outcome;
      for ( bool isReset : { false, true } )
      {
         const US_GmpRunSave::Report report = US_GmpRunSave::reportForResult( r, isReset );
         EXPECT_FALSE( report.stored );
         EXPECT_FALSE( report.title.isEmpty() ) << outcome.toStdString();
         EXPECT_FALSE( report.text.isEmpty() ) << outcome.toStdString();
      }
   }
}
