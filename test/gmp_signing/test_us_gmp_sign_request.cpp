//! \file test_us_gmp_sign_request.cpp
// The signing program's input rules, its request hash, and its output.
#include <gtest/gtest.h>

#include "us_gmp_sign_request.h"
#include "us_gmp_sign_result.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTimeZone>

namespace
{
QJsonObject good()
{
   return QJsonDocument::fromJson( R"({
      "operation_id": "6f1c1e5e-1b2a-4c3d-8e9f-0a1b2c3d4e5f",
      "report_id": 12, "autoflow_id": 345,
      "signer_person_id": 7, "signer_guid": "11111111-2222-3333-4444-555555555555",
      "decision": "approve",
      "comment": "Looks right",
      "reviewed_pdf_sha256": "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
      "confirm_method": "password", "confirmed_at": "2026-11-27T15:04:05Z" })" )
      .object();
}

bool parse( const QByteArray& input, US_GmpSignRequest& r, US_GmpSigner& s, QString& error )
{
   return US_GmpSignRequest::fromProgramInput( input, r, s, error );
}

bool parse( const QJsonObject& o, QString& error )
{
   US_GmpSignRequest r;
   US_GmpSigner      s;
   return parse( QJsonDocument( o ).toJson(), r, s, error );
}

TEST( US_GmpSignRequest, ReadsTheProgramInput )
{
   US_GmpSignRequest r;
   US_GmpSigner      s;
   QString           error;
   ASSERT_TRUE( parse( QJsonDocument( good() ).toJson(), r, s, error ) ) << error.toStdString();
   EXPECT_EQ( r.operationID, QUuid( QString( "6f1c1e5e-1b2a-4c3d-8e9f-0a1b2c3d4e5f" ) ) );
   EXPECT_EQ( r.reportID, 12 );
   EXPECT_EQ( r.autoflowID, 345 );
   EXPECT_EQ( s.personID, 7 );
   EXPECT_EQ( s.personGUID, QString( "11111111-2222-3333-4444-555555555555" ) );
   EXPECT_EQ( r.decision, US_GmpDecision::Approve );
   EXPECT_EQ( r.comment, QString( "Looks right" ) );
   EXPECT_EQ( r.reviewedPdfSha256, QByteArray( "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef" ) );
   EXPECT_EQ( r.confirmMethod, QString( "password" ) );
   EXPECT_EQ( r.confirmedAt, QString( "2026-11-27T15:04:05Z" ) );
}

TEST( US_GmpSignRequest, HashIsTheInputWithoutTheOperationIdSortedAndCompact )
{
   US_GmpSignRequest r;
   US_GmpSigner      s;
   QString           error;
   ASSERT_TRUE( parse( QJsonDocument( good() ).toJson(), r, s, error ) );
   QJsonObject expected = good();
   expected.remove( "operation_id" );
   EXPECT_EQ( r.canonicalJson( s ), QJsonDocument( expected ).toJson( QJsonDocument::Compact ) );
   EXPECT_TRUE( r.canonicalJson( s ).startsWith( R"({"autoflow_id":345,"comment":"Looks right",)" ) );

   // The operation ID is not part of it; everything else is.
   QJsonObject other = good();
   other.insert( "operation_id", "00000000-0000-4000-8000-000000000000" );
   US_GmpSignRequest r2;
   US_GmpSigner      s2;
   ASSERT_TRUE( parse( QJsonDocument( other ).toJson(), r2, s2, error ) );
   EXPECT_EQ( r2.requestSha256( s2 ), r.requestSha256( s ) );
   r2.comment += " ";
   EXPECT_NE( r2.requestSha256( s2 ), r.requestSha256( s ) );
   EXPECT_EQ( r.requestSha256( s ).size(), 64 );
}

TEST( US_GmpSignRequest, CommentIsKeptExactly )
{
   QJsonObject   o       = good();
   const QString comment = QString::fromUtf8( "Line one\n  Zweite Zeile: \xC3\xA4\xE6\x97\xA5 \xF0\x9F\x99\x82 <b>&</b> \"q\" \\" );
   o.insert( "comment", comment );
   US_GmpSignRequest r;
   US_GmpSigner      s;
   QString           error;
   ASSERT_TRUE( parse( QJsonDocument( o ).toJson(), r, s, error ) ) << error.toStdString();
   EXPECT_EQ( r.comment, comment );
}

TEST( US_GmpSignRequest, CommentLengthIsCountedInBytes )
{
   QJsonObject o = good();
   QString     error;
   o.insert( "comment", QString( US_GmpSignRequest::maxCommentBytes, 'a' ) );
   EXPECT_TRUE( parse( o, error ) ) << error.toStdString();
   o.insert( "comment", QString( US_GmpSignRequest::maxCommentBytes / 3, QChar( 0x65E5 ) ) + "a" );
   EXPECT_TRUE( parse( o, error ) ) << error.toStdString();
   o.insert( "comment", QString( US_GmpSignRequest::maxCommentBytes / 3 + 1, QChar( 0x65E5 ) ) );
   EXPECT_FALSE( parse( o, error ) );
   EXPECT_FALSE( error.contains( QChar( 0x65E5 ) ) );
}

TEST( US_GmpSignRequest, RefusesMalformedInput )
{
   struct Case
   {
         const char* key;
         QJsonValue  value;
   };
   const Case cases[] = {
      { "operation_id", "not-a-uuid" },
      { "operation_id", 5 },
      { "report_id", 0 },
      { "report_id", -3 },
      { "report_id", 1.5 },
      { "report_id", "12" },
      { "autoflow_id", 3000000000.0 },
      { "signer_person_id", QJsonValue::Null },
      { "signer_guid", "7" },
      { "decision", "Approve" },
      { "decision", "abstain" },
      { "comment", 12 },
      { "comment", QString( "nul" ) + QChar( '\0' ) + "inside" },
      { "reviewed_pdf_sha256", "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF" },
      { "reviewed_pdf_sha256", "" },
      { "confirm_method", "" },
      { "confirm_method", "pass word" },
      { "confirmed_at", "2026-11-27 15:04:05" },
      { "confirmed_at", "2026-13-27T15:04:05Z" },
   };
   for ( const Case& c : cases )
   {
      QJsonObject o = good();
      o.insert( c.key, c.value );
      QString error;
      EXPECT_FALSE( parse( o, error ) ) << c.key << " " << QJsonDocument( o ).toJson().toStdString();
      EXPECT_TRUE( error.contains( c.key ) ) << error.toStdString();
   }

   QString     error;
   QJsonObject missing = good();
   missing.remove( "confirmed_at" );
   EXPECT_FALSE( parse( missing, error ) );
   QJsonObject extra = good();
   extra.insert( "signer_label", "7. A, B" );
   EXPECT_FALSE( parse( extra, error ) );

   US_GmpSignRequest r;
   US_GmpSigner      s;
   EXPECT_FALSE( parse( "[]", r, s, error ) );
   EXPECT_FALSE( parse( "{", r, s, error ) );
   QByteArray badUtf8 = QJsonDocument( good() ).toJson();
   badUtf8.replace( "Looks right", "Looks \xC3 right" );
   EXPECT_FALSE( parse( badUtf8, r, s, error ) );
   EXPECT_EQ( error, QString( "the input is not valid UTF-8" ) );
   QByteArray surrogate = QJsonDocument( good() ).toJson();
   surrogate.replace( "Looks right", "Looks \\ud800 right" );
   EXPECT_FALSE( parse( surrogate, r, s, error ) );
}

TEST( US_GmpSignResult, OutputIsTheProgramContract )
{
   US_GmpSignResult r = US_GmpSignResult::make( US_GmpOutcome::Completed, "", "Signed" );
   r.signedAt         = QDateTime( QDate( 2026, 11, 29 ), QTime( 12, 0, 0 ), QTimeZone::utc() );
   r.nextSignerID     = 962;
   EXPECT_EQ( r.toJson(),
              QByteArray( R"({"all_signed":false,"message":"Signed","next_signer_id":962,"reason":"",)"
                          R"("result":"completed","signed_at":"2026-11-29T12:00:00Z"})" ) );
   EXPECT_EQ( US_GmpSignResult::make( US_GmpOutcome::Busy, "", "run locked" ).toJson(),
              QByteArray( R"({"all_signed":false,"message":"run locked","next_signer_id":null,"reason":"",)"
                          R"("result":"busy","signed_at":null})" ) );

   US_GmpSignResult back;
   ASSERT_TRUE( US_GmpSignResult::fromJson( r.toJson(), back ) );
   EXPECT_EQ( back.toJson(), r.toJson() );
   EXPECT_FALSE( US_GmpSignResult::fromJson( R"({"result":"maybe","reason":"","message":"","all_signed":false})", back ) );
}

TEST( US_GmpSignResult, ExitCodesAreTheProgramContract )
{
   EXPECT_EQ( US_GmpSignResult::exitCode( US_GmpOutcome::Completed ), 0 );
   EXPECT_EQ( US_GmpSignResult::exitCode( US_GmpOutcome::Busy ), 2 );
   EXPECT_EQ( US_GmpSignResult::exitCode( US_GmpOutcome::Conflict ), 3 );
   EXPECT_EQ( US_GmpSignResult::exitCode( US_GmpOutcome::NotEligible ), 4 );
   EXPECT_EQ( US_GmpSignResult::exitCode( US_GmpOutcome::Invalid ), 5 );
   EXPECT_EQ( US_GmpSignResult::exitCode( US_GmpOutcome::Failed ), 6 );
   EXPECT_EQ( US_GmpSignResult::exitCode( US_GmpOutcome::OutcomeUnknown ), 7 );
   EXPECT_EQ( US_GmpSignResult::outcomeText( US_GmpOutcome::NotEligible ), QString( "not_eligible" ) );
   EXPECT_EQ( US_GmpSignResult::outcomeText( US_GmpOutcome::OutcomeUnknown ), QString( "outcome_unknown" ) );
}
} // namespace
