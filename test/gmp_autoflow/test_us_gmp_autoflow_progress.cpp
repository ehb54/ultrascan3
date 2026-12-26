//! \file test_us_gmp_autoflow_progress.cpp
//! US_GmpAnalysisProgress against the fixtures in fixtures/analysis (make-analysis-fixtures.py).
#include "us_gmp_analysis_progress.h"
#include "us_gmp_autoflow_request.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

namespace
{
QJsonObject fixture( const QString& path )
{
   QFile f( path );
   EXPECT_TRUE( f.open( QIODevice::ReadOnly ) ) << path.toStdString();
   return QJsonDocument::fromJson( f.readAll() ).object();
}

std::string text( const QJsonObject& o )
{
   return QJsonDocument( o ).toJson( QJsonDocument::Compact ).toStdString();
}

QStringList fixtures()
{
   return QDir( GMP_AUTOFLOW_FIXTURES "/analysis" ).entryList( { "*.json" }, QDir::Files, QDir::Name );
}
} // namespace

TEST( GmpAnalysisProgress, FixturesGiveTheirExpectedProgress )
{
   ASSERT_GE( fixtures().size(), 15 );
   for ( const QString& name : fixtures() )
   {
      SCOPED_TRACE( name.toStdString() );
      const QJsonObject f = fixture( GMP_AUTOFLOW_FIXTURES "/analysis/" + name );
      ASSERT_TRUE( f.contains( "expect" ) );
      US_GmpAnalysisProgress::Snapshot s;
      QString                          error;
      ASSERT_TRUE( US_GmpAnalysisProgress::fromJson( f.value( "snapshot" ).toObject(), s, error ) ) << error.toStdString();
      const QJsonObject p      = US_GmpAnalysisProgress::evaluate( s );
      const QJsonObject expect = f.value( "expect" ).toObject();

      EXPECT_EQ( p.value( "complete" ).toBool(), expect.value( "complete" ).toBool() );
      EXPECT_EQ( p.value( "desktop_complete" ).toBool(), expect.value( "desktop_complete" ).toBool() );
      // The IDs analysis-complete must repeat
      EXPECT_EQ( p.value( "analysis_ids" ).toString(), s.analysisIDs );

      QSet<QString> reasons, expected;
      for ( const QJsonValue& b : p.value( "blockers" ).toArray() )
      {
         reasons.insert( b.toObject().value( "reason" ).toString() );
      }
      for ( const QJsonValue& b : expect.value( "blockers" ).toArray() )
      {
         expected.insert( b.toString() );
      }
      EXPECT_EQ( reasons, expected );

      QJsonObject states, fits;
      for ( const QJsonValue& v : p.value( "triples" ).toArray() )
      {
         const QJsonObject t  = v.toObject();
         const QString     id = QString::number( t.value( "request_id" ).toInt() );
         states.insert( id, t.value( "state" ) );
         if ( t.contains( "fit" ) )
         {
            fits.insert( id, t.value( "fit" ) );
         }
      }
      EXPECT_EQ( text( states ), text( expect.value( "states" ).toObject() ) );
      EXPECT_EQ( text( fits ), text( expect.value( "fit" ).toObject() ) );
   }
}

TEST( GmpAnalysisProgress, SnapshotRoundTrips )
{
   for ( const QString& name : fixtures() )
   {
      SCOPED_TRACE( name.toStdString() );
      const QJsonObject original = fixture( GMP_AUTOFLOW_FIXTURES "/analysis/" + name ).value( "snapshot" ).toObject();
      US_GmpAnalysisProgress::Snapshot s;
      QString                          error;
      ASSERT_TRUE( US_GmpAnalysisProgress::fromJson( original, s, error ) );
      EXPECT_EQ( text( US_GmpAnalysisProgress::toJson( s ) ), text( original ) );
   }
}

TEST( GmpAnalysisProgress, RequestIDsMustBePositiveAndDistinct )
{
   QList<int> ids;
   QString    error;
   EXPECT_TRUE( US_GmpAnalysisProgress::requestIDs( "3, 1,2", ids, error ) );
   EXPECT_EQ( ids, ( QList<int>{ 3, 1, 2 } ) );
   for ( const char* bad : { "", " ", "1,,2", "1,1", "0", "-4", "1,x", "1;2" } )
   {
      EXPECT_FALSE( US_GmpAnalysisProgress::requestIDs( bad, ids, error ) ) << bad;
      EXPECT_TRUE( ids.isEmpty() );
   }
}

TEST( GmpAnalysisProgress, StatusRequestTakesOnlyTheRunAndActor )
{
   const QByteArray base = R"("autoflow_id": 501, "actor_person_id": 107, "actor_guid": "00000000-0000-4000-8000-000000000107")";
   US_GmpAutoflowRequest request;
   QString               error;
   ASSERT_TRUE( US_GmpAutoflowRequest::fromJson( "analysis-status", "{" + base + "}", request, error ) ) << error.toStdString();
   EXPECT_EQ( request.autoflowID, 501 );
   EXPECT_EQ( request.actor.personID, 107 );
   for ( const char* extra : { R"("scan_view": {"max_scans": 3})", R"("triples": {})", R"("operation_id": "x")" } )
   {
      EXPECT_FALSE( US_GmpAutoflowRequest::fromJson( "analysis-status", "{" + base + ", " + extra + "}", request, error ) )
         << extra;
   }
}

TEST( GmpAnalysisProgress, CompleteRequestNamesTheObservedRequests )
{
   const QByteArray base = R"("autoflow_id": 501, "actor_person_id": 107, "actor_guid": "00000000-0000-4000-8000-000000000107", )"
                           R"("operation_id": "6f1c1a52-0d55-4e8e-9a3b-2f4f8f3c7d10")";
   US_GmpAutoflowRequest request;
   QString               error;
   ASSERT_TRUE( US_GmpAutoflowRequest::fromJson( "analysis-complete", "{" + base + R"(, "analysis_ids": "1,2"})", request, error ) )
      << error.toStdString();
   EXPECT_EQ( request.analysisIDs, "1,2" );
   EXPECT_FALSE( request.operationID.isNull() );
   for ( const char* ids :
         { R"("analysis_ids": "")", R"("analysis_ids": "1,1")", R"("analysis_ids": "1,x")", R"("analysis_ids": 1)" } )
   {
      EXPECT_FALSE( US_GmpAutoflowRequest::fromJson( "analysis-complete", "{" + base + ", " + ids + "}", request, error ) ) << ids;
   }
   EXPECT_FALSE( US_GmpAutoflowRequest::fromJson( "analysis-complete", "{" + base + "}", request, error ) );
   const QByteArray noOp = R"("autoflow_id": 501, "actor_person_id": 107, "actor_guid": "00000000-0000-4000-8000-000000000107", )"
                           R"("analysis_ids": "1,2")";
   EXPECT_FALSE( US_GmpAutoflowRequest::fromJson( "analysis-complete", "{" + noOp + "}", request, error ) );
   EXPECT_FALSE( US_GmpAutoflowRequest::fromJson(
      "analysis-complete", "{" + base + R"(, "analysis_ids": "1,2", "version": "x"})", request, error ) );
}

TEST( GmpAnalysisProgress, APersonMayGoOnWithoutAnEndedTriple )
{
   US_GmpAnalysisProgress::Snapshot s;
   QString                          error;
   const QJsonObject                f = fixture( GMP_AUTOFLOW_FIXTURES "/analysis/history-error-and-canceled.json" );
   ASSERT_TRUE( US_GmpAnalysisProgress::fromJson( f.value( "snapshot" ).toObject(), s, error ) );
   QStringList names;
   const auto  reason = [&]( const QList<int>& without )
   {
      return US_GmpAnalysisProgress::blockerWithout( US_GmpAnalysisProgress::evaluate( s ), without, names )
         .value( "reason" )
         .toString();
   };
   // Both ended: nothing is left to report
   EXPECT_EQ( reason( {} ), "request_failed" );
   EXPECT_EQ( reason( { 2 } ), "request_failed" );
   EXPECT_EQ( reason( { 1, 2 } ), "no_results" );
   s.history[1].status = "FINISHED";
   EXPECT_EQ( reason( { 2 } ), "" );
   EXPECT_EQ( names, QStringList( s.history[2].triple ) );
   // A triple with results is not left out
   EXPECT_EQ( reason( { 1, 2 } ), "not_ended" );
   // One the daemon has not archived yet still blocks
   s.live[2] = s.history.take( 2 );
   EXPECT_EQ( reason( { 2 } ), "in_progress" );
}

TEST( GmpAnalysisProgress, CancelRecordHasTheThreePartsTheDesktopReportSplits )
{
   // The report splits the value at "CANCELED, by", then at ";": person, reason and the time the procedure adds
   const QString record = US_GmpAutoflowStore::cancelAction( "Ann", "O;Neil", "Leak;\nsee \"notes\"" ) + "; 2026-12-25 10:00:00";
   EXPECT_EQ( record, "CANCELED, by Ann, O,Neil; COMMENT, Leak, see \"notes\"; 2026-12-25 10:00:00" );
   EXPECT_EQ( record.split( "CANCELED, by" )[1].split( ";" ).size(), 3 );
}
