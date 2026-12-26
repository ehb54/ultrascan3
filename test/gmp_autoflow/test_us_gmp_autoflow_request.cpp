//! \file test_us_gmp_autoflow_request.cpp
#include "us_gmp_autoflow_request.h"

#include <gtest/gtest.h>

namespace
{
const QByteArray kActor = R"("autoflow_id":501,"actor_person_id":107,"actor_guid":"00000000-0000-4000-8000-000000000107")";
const QByteArray kSave =
   R"(,"operation_id":"5a1e0000-0000-4000-8000-000000000001","version":")" + QByteArray( 64, 'a' ) + R"(","comment":"Reviewed")";

bool parse( const QString& command, const QByteArray& body, US_GmpAutoflowRequest& r )
{
   QString error;
   return US_GmpAutoflowRequest::fromJson( command, "{" + body + "}", r, error );
}
} // namespace

TEST( US_GmpAutoflowRequest, KnowsItsCommands )
{
   EXPECT_EQ( US_GmpAutoflowRequest::commands(),
              QStringList( { "import-prepare",
                             "import-save",
                             "edit-prepare",
                             "edit-save",
                             "analysis-status",
                             "analysis-fit",
                             "analysis-cancel",
                             "analysis-complete" } ) );
   US_GmpAutoflowRequest r;
   EXPECT_FALSE( parse( "import", kActor, r ) );
}

TEST( US_GmpAutoflowRequest, PrepareNeedsRunAndActor )
{
   US_GmpAutoflowRequest r;
   ASSERT_TRUE( parse( "import-prepare", kActor, r ) );
   EXPECT_EQ( r.autoflowID, 501 );
   EXPECT_EQ( r.actor.personID, 107 );
   EXPECT_FALSE( r.import.hasReferenceCenter );
   EXPECT_FALSE( parse( "import-prepare", R"("autoflow_id":501)", r ) );
   EXPECT_FALSE( parse( "import-prepare", QByteArray( kActor ).replace( "501", "0" ), r ) );
   EXPECT_FALSE( parse( "import-prepare", QByteArray( kActor ).replace( "501", "\"501\"" ), r ) );
   EXPECT_FALSE( parse( "import-prepare", QByteArray( kActor ).replace( "-000000000107\"", "\"" ), r ) );
   EXPECT_FALSE( parse( "import-prepare", kActor + R"(,"extra":1)", r ) );
}

TEST( US_GmpAutoflowRequest, SaveNeedsOperationVersionAndComment )
{
   US_GmpAutoflowRequest r;
   ASSERT_TRUE( parse( "import-save", kActor + kSave, r ) );
   EXPECT_FALSE( r.operationID.isNull() );
   EXPECT_EQ( r.version, QByteArray( 64, 'a' ) );
   EXPECT_EQ( r.comment, "Reviewed" );
   EXPECT_FALSE( parse( "import-save", kActor, r ) );
   EXPECT_FALSE( parse( "import-save", kActor + QByteArray( kSave ).replace( "Reviewed", "" ), r ) );
   EXPECT_FALSE( parse( "import-save", kActor + QByteArray( kSave ).replace( QByteArray( 64, 'a' ), "abc" ), r ) );
   EXPECT_FALSE( parse( "import-save", kActor + QByteArray( kSave ).replace( "Reviewed", QByteArray( 2001, 'x' ) ), r ) );
   // A prepare carries no save fields
   EXPECT_FALSE( parse( "import-prepare", kActor + kSave, r ) );
}

TEST( US_GmpAutoflowRequest, ImportDecisions )
{
   US_GmpAutoflowRequest r;
   ASSERT_TRUE(
      parse( "import-prepare", kActor + R"(,"reference_center":5.875,"drop_channels":["2 / B"],"drop_comment":"Leaked")", r ) );
   EXPECT_TRUE( r.import.hasReferenceCenter );
   EXPECT_DOUBLE_EQ( r.import.referenceCenter, 5.875 );
   EXPECT_EQ( r.import.dropChannels, QStringList( "2 / B" ) );
   EXPECT_EQ( r.import.dropComment, "Leaked" );
   EXPECT_FALSE( parse( "import-prepare", kActor + R"(,"reference_center":7.6)", r ) );
   EXPECT_FALSE( parse( "import-prepare", kActor + R"(,"drop_channels":["2/B"])", r ) );
   EXPECT_FALSE( parse( "import-prepare", kActor + R"(,"triples":{})", r ) );
   // One optics type of a combined run
   ASSERT_TRUE( parse( "import-prepare", kActor + R"(,"drop_channels":["RI:2 / B","IP:2 / A"],"drop_comment":"Leaked")", r ) );
   EXPECT_EQ( r.import.dropChannels, QStringList( { "RI:2 / B", "IP:2 / A" } ) );
   EXPECT_FALSE( parse( "import-prepare", kActor + R"(,"drop_channels":["WA:2 / B"])", r ) );
}

TEST( US_GmpAutoflowRequest, EditDecisions )
{
   US_GmpAutoflowRequest r;
   ASSERT_TRUE( parse( "edit-save", kActor + kSave + R"(,"triples":{"2.A.280":{"meniscus":5.9,"reason":"From the plot"}})", r ) );
   EXPECT_TRUE( r.edit.changes.value( "2.A.280" ).hasMeniscus );
   EXPECT_DOUBLE_EQ( r.edit.changes.value( "2.A.280" ).meniscus, 5.9 );
   EXPECT_FALSE( r.edit.changes.value( "2.A.280" ).hasRangeLeft );
   EXPECT_EQ( r.edit.reasons.value( "2.A.280" ), "From the plot" );
   EXPECT_FALSE( parse( "edit-prepare", kActor + R"(,"triples":{"2.A.280":{"meniscus":4.9,"reason":"x"}})", r ) );
   EXPECT_FALSE( parse( "edit-prepare", kActor + R"(,"triples":{"2.A.280":{"meniscus":5.9,"bottom":7.2}})", r ) );
   EXPECT_FALSE( parse( "edit-prepare", kActor + R"(,"reference_center":5.87)", r ) );
   ASSERT_TRUE(
      parse( "edit-prepare",
             kActor + R"(,"triples":{"2.A.280":{"data_left":5.96,"data_right":7.05,"excluded_scans":[0,3],"reason":"x"}})",
             r ) );
   const US_GmpEditCalc::Change c = r.edit.changes.value( "2.A.280" );
   EXPECT_FALSE( c.hasMeniscus );
   EXPECT_DOUBLE_EQ( c.rangeLeft, 5.96 );
   EXPECT_DOUBLE_EQ( c.rangeRight, 7.05 );
   EXPECT_EQ( c.excludes, QList<int>( { 0, 3 } ) );
   for ( const char* bad : { R"({"reason":"x"})",
                             R"({"data_left":4.9,"reason":"x"})",
                             R"({"data_right":"7","reason":"x"})",
                             R"({"excluded_scans":[1.5],"reason":"x"})",
                             R"({"excluded_scans":[-1],"reason":"x"})",
                             R"({"excluded_scans":3,"reason":"x"})" } )
   {
      EXPECT_FALSE( parse( "edit-prepare", kActor + R"(,"triples":{"2.A.280":)" + bad + "}", r ) ) << bad;
   }
}

TEST( US_GmpAutoflowRequest, AnalysisFitNamesOneRequest )
{
   const QByteArray      op = R"(,"operation_id":"5a1e0000-0000-4000-8000-000000000001")";
   US_GmpAutoflowRequest r;
   ASSERT_TRUE( parse( "analysis-fit", kActor + op + R"(,"request_id":7001)", r ) );
   EXPECT_EQ( r.requestID, 7001 );
   EXPECT_FALSE( r.operationID.isNull() );
   EXPECT_FALSE( parse( "analysis-fit", kActor + op, r ) );
   EXPECT_FALSE( parse( "analysis-fit", kActor + R"(,"request_id":7001)", r ) );
   EXPECT_FALSE( parse( "analysis-fit", kActor + op + R"(,"request_id":0)", r ) );
   // The value is the program's to compute, not the caller's to give
   EXPECT_FALSE( parse( "analysis-fit", kActor + op + R"(,"request_id":7001,"meniscus":5.9)", r ) );
   EXPECT_FALSE( parse( "analysis-status", kActor + R"(,"request_id":7001)", r ) );
}

TEST( US_GmpAutoflowRequest, CancelAndLeavingOutNeedAReason )
{
   US_GmpAutoflowRequest r;
   const QByteArray      op = R"(,"operation_id":"5a1e0000-0000-4000-8000-000000000001")";
   ASSERT_TRUE( parse( "analysis-cancel", kActor + op + R"(,"request_id":7001,"comment":"Leaking cell")", r ) );
   EXPECT_EQ( r.requestID, 7001 );
   EXPECT_EQ( r.comment, "Leaking cell" );
   EXPECT_FALSE( parse( "analysis-cancel", kActor + op + R"(,"request_id":7001)", r ) );
   EXPECT_FALSE( parse( "analysis-cancel", kActor + op + R"(,"request_id":7001,"comment":" ")", r ) );
   EXPECT_FALSE( parse( "analysis-cancel", kActor + op + R"(,"comment":"Leaking cell")", r ) );

   const QByteArray ids = R"(,"analysis_ids":"7,8,9")";
   ASSERT_TRUE( parse( "analysis-complete", kActor + op + ids + R"(,"without":[8],"comment":"Leaking cell")", r ) );
   EXPECT_EQ( r.without, QList<int>( { 8 } ) );
   EXPECT_FALSE( parse( "analysis-complete", kActor + op + ids + R"(,"without":[8])", r ) );
   EXPECT_FALSE( parse( "analysis-complete", kActor + op + ids + R"(,"comment":"x")", r ) );
   for ( const char* bad : { "[]", "[8,8]", "[5]", "8", "[\"8\"]" } )
   {
      EXPECT_FALSE( parse( "analysis-complete", kActor + op + ids + R"(,"comment":"x","without":)" + bad, r ) ) << bad;
   }
}

TEST( US_GmpAutoflowRequest, ScanViewOnPreparesOnly )
{
   US_GmpAutoflowRequest r;
   ASSERT_TRUE( parse( "edit-prepare", kActor + R"(,"scan_view":{"max_scans":50,"max_points":1000})", r ) );
   EXPECT_EQ( r.scanView.maxScans, 50 );
   EXPECT_EQ( r.scanView.maxPoints, 1000 );
   ASSERT_TRUE( parse( "import-prepare", kActor, r ) );
   EXPECT_EQ( r.scanView.maxScans, 200 );
   EXPECT_EQ( r.scanView.maxPoints, 500 );
   EXPECT_FALSE( parse( "import-prepare", kActor + R"(,"scan_view":{"max_scans":1})", r ) );
   EXPECT_FALSE( parse( "import-prepare", kActor + R"(,"scan_view":{"max_lines":10})", r ) );
   EXPECT_FALSE( parse( "import-prepare", kActor + R"(,"scan_view":10)", r ) );
   EXPECT_FALSE( parse( "edit-save",
                        kActor + R"(,"operation_id":"5a1e0000-0000-4000-8000-000000000001","version":")" + QByteArray( 64, 'a' ) +
                           R"(","comment":"c","scan_view":{"max_scans":10})",
                        r ) );
}
