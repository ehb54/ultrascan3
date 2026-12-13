//! \file test_us_gmp_fitmen_request.cpp
#include "us_gmp_fitmen_request.h"

#include <gtest/gtest.h>

namespace
{
const QByteArray kBase = R"("request_id":7001,"actor_person_id":10,"actor_guid":"00000000-0000-4000-8000-000000000010")";
const QByteArray kVersion = "\"version\":\"" + QByteArray( 64, 'a' ) + "\"";
} // namespace

TEST( US_GmpFitmenRequest, PreviewNeedsRequestAndActor )
{
   US_GmpFitmenProgramRequest r;
   QString                    error;
   ASSERT_TRUE( US_GmpFitmenProgramRequest::previewFromJson( "{" + kBase + ",\"settings\":{\"order\":4}}", r, error ) )
      << error.toStdString();
   EXPECT_EQ( r.requestID, 7001 );
   EXPECT_EQ( r.actor.personID, 10 );
   EXPECT_EQ( r.settings.order, 4 );
   EXPECT_FALSE( US_GmpFitmenProgramRequest::previewFromJson( R"({"request_id":7001})", r, error ) );
   EXPECT_FALSE( US_GmpFitmenProgramRequest::previewFromJson( "{" + QByteArray( kBase ).replace( "7001", "1.5" ) + "}", r, error ) );
   EXPECT_FALSE( US_GmpFitmenProgramRequest::previewFromJson( "[]", r, error ) );
}

TEST( US_GmpFitmenRequest, ApplyNeedsOperationVersionAndSelection )
{
   US_GmpFitmenProgramRequest r;
   QString                    error;
   const QByteArray           op = R"("operation_id":"6b1f3c2a-0000-4000-8000-000000000001")";
   ASSERT_TRUE( US_GmpFitmenProgramRequest::applyFromJson(
                   "{" + kBase + "," + op + "," + kVersion + R"(,"selection":{"meniscus":5.86,"bottom":7.2}})", r, error ) )
      << error.toStdString();
   EXPECT_FALSE( r.operationID.isNull() );
   EXPECT_TRUE( r.choice.hasMeniscus );
   EXPECT_TRUE( r.choice.hasBottom );
   EXPECT_DOUBLE_EQ( r.choice.bottom, 7.2 );
   EXPECT_FALSE( US_GmpFitmenProgramRequest::applyFromJson( "{" + kBase + "," + kVersion + R"(,"selection":{"meniscus":5.8}})",
                                                            r, error ) );
   EXPECT_FALSE( US_GmpFitmenProgramRequest::applyFromJson( "{" + kBase + "," + op + R"(,"selection":{"meniscus":5.8}})", r,
                                                            error ) );
   EXPECT_FALSE( US_GmpFitmenProgramRequest::applyFromJson(
      "{" + kBase + "," + op + "," + kVersion + R"(,"selection":{"meniscus":"5.8"}})", r, error ) );
   EXPECT_FALSE( US_GmpFitmenProgramRequest::applyFromJson(
      "{" + kBase + "," + op + "," + kVersion + R"(,"selection":{"meniscus":5.8,"order":3}})", r, error ) );
}
