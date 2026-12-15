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
