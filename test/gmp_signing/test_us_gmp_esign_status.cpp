//! \file test_us_gmp_esign_status.cpp
// The e-sign record's signing state.  The labels, comments and decisions are
// those the desktop e-signer stored for the three signers of the GMP
// characterization run (operator 1, reviewer 103, approver 102), and the
// expected JSON is the compact, key-sorted form it writes.
#include <gtest/gtest.h>

#include <QTimeZone>

#include "us_gmp_esign_status.h"

namespace
{
const QString kOperator = "1. Admin_UL4, Admin";
const QString kReviewer = "103. Test, Level3";
const QString kApprover = "102. Test, Level2";

const QString kAssigned = R"({"to_sign":["1. Admin_UL4, Admin","103. Test, Level3","102. Test, Level2"]})";

QDateTime     at( const char* iso )
{
   return QDateTime::fromString( iso, Qt::ISODate );
}

US_GmpEsignStatus parsed( const QString& json )
{
   US_GmpEsignStatus status;
   QString           error;
   EXPECT_TRUE( US_GmpEsignStatus::parse( json, status, error ) ) << error.toStdString();
   return status;
}

TEST( US_GmpEsignStatus, FirstListedPersonIsEligibleAndTheOthersWait )
{
   const US_GmpEsignStatus s = parsed( kAssigned );
   EXPECT_EQ( s.eligibility( 1 ), US_GmpEligibility::Eligible );
   EXPECT_EQ( s.eligibility( 103 ), US_GmpEligibility::WrongOrder );
   EXPECT_EQ( s.eligibility( 102 ), US_GmpEligibility::WrongOrder );
   EXPECT_EQ( s.eligibility( 105 ), US_GmpEligibility::NotListed );
   EXPECT_TRUE( s.waitingFor( 1 ).isEmpty() );
   EXPECT_EQ( s.waitingFor( 103 ), QStringList{ kOperator } );
   EXPECT_EQ( s.waitingFor( 102 ), QStringList() << kOperator << kReviewer );
   EXPECT_EQ( s.statusAll(), QString( "NO" ) );
}

TEST( US_GmpEsignStatus, SigningMovesThePersonAndAppendsOneEntry )
{
   const US_GmpEsignStatus first =
      parsed( kAssigned ).withSignature( 1, US_GmpDecision::Approve, "Operator check complete", at( "2026-11-29T10:00:00Z" ) );
   const QString expected = R"j({"signed":[{"1. Admin_UL4, Admin":{"Comment":"Operator check complete",)j"
                            R"j("Decision":"Approve","timeDate":"11-29-2026 10:00:00 (UTC)"}}],)j"
                            R"j("to_sign":["103. Test, Level3","102. Test, Level2"]})j";
   EXPECT_EQ( first.toJson(), expected );
   EXPECT_EQ( first.statusAll(), QString( "NO" ) );
   EXPECT_EQ( first.eligibility( 1 ), US_GmpEligibility::AlreadySigned );
   EXPECT_EQ( first.eligibility( 103 ), US_GmpEligibility::Eligible );

   const US_GmpEsignStatus second =
      parsed( first.toJson() ).withSignature( 103, US_GmpDecision::Reject, "Deviation noted", at( "2026-11-29T10:05:30Z" ) );
   const US_GmpEsignStatus last =
      parsed( second.toJson() ).withSignature( 102, US_GmpDecision::Approve, "Approved for release", at( "2026-11-29T10:09:59Z" ) );
   EXPECT_EQ( last.toSign(), QStringList() );
   EXPECT_EQ( last.statusAll(), QString( "YES" ) );
   EXPECT_EQ( last.eligibility( 102 ), US_GmpEligibility::AlreadySigned );

   const QList<US_GmpSignature> signatures = last.signatures();
   ASSERT_EQ( signatures.size(), 3 );
   EXPECT_EQ( signatures[0].label, kOperator );
   EXPECT_EQ( signatures[1].label, kReviewer );
   EXPECT_EQ( signatures[1].decision, QString( "Reject" ) );
   EXPECT_EQ( signatures[1].comment, QString( "Deviation noted" ) );
   EXPECT_EQ( signatures[1].timeDate, QString( "11-29-2026 10:05:30 (UTC)" ) );
   EXPECT_EQ( signatures[2].label, kApprover );
}

TEST( US_GmpEsignStatus, NobodyLeftMeansAllSigned )
{
   const US_GmpEsignStatus s =
      parsed( R"({"signed":[{"1. A, B":{"Comment":"","Decision":"Approve","timeDate":"x"}}],"to_sign":[]})" );
   EXPECT_EQ( s.eligibility( 2 ), US_GmpEligibility::AllSigned );
   EXPECT_EQ( s.eligibility( 1 ), US_GmpEligibility::AlreadySigned );
   EXPECT_EQ( s.statusAll(), QString( "YES" ) );
}

// A person a record lists again after signing has still signed once.
TEST( US_GmpEsignStatus, SigningAgainIsRefusedEvenWhenListedAgain )
{
   const US_GmpEsignStatus s =
      parsed( R"({"signed":[{"1. A, B":{"Comment":"","Decision":"Approve","timeDate":"x"}}],"to_sign":["1. A, B","2. C, D"]})" );
   EXPECT_EQ( s.eligibility( 1 ), US_GmpEligibility::AlreadySigned );
}

// Earlier entries are not touched by a signature, including the
// smeNotifiedDateTime stamps gridctl's notifier adds to them.
TEST( US_GmpEsignStatus, EarlierEntriesAreKeptExactly )
{
   const QString before =
      R"({"signed":[{"1. A, B":{"Comment":"x","Decision":"Approve","smeNotifiedDateTime":"2026-11-29 10:02:00","timeDate":"t"}}],)"
      R"("to_sign":["2. C, D"]})";
   const US_GmpEsignStatus s = parsed( before ).withSignature( 2, US_GmpDecision::Approve, "ok", at( "2026-01-02T03:04:05Z" ) );
   EXPECT_TRUE( s.toJson().startsWith(
      R"({"signed":[{"1. A, B":{"Comment":"x","Decision":"Approve","smeNotifiedDateTime":"2026-11-29 10:02:00","timeDate":"t"}},)" ) )
      << s.toJson().toStdString();
}

TEST( US_GmpEsignStatus, CommentIsStoredUnchanged )
{
   const QString           comment = QString::fromUtf8( "\xc3\x9c"
                                                        "berpr\xc3\xbc"
                                                        "ft\nline 2 \"quoted\" \\ \xe6\x97\xa5\xe6\x9c\xac \xf0\x9f\x98\x80" );
   const US_GmpEsignStatus s =
      parsed( kAssigned ).withSignature( 1, US_GmpDecision::Approve, comment, at( "2026-11-29T10:00:00Z" ) );
   const US_GmpEsignStatus round = parsed( s.toJson() );
   ASSERT_EQ( round.signatures().size(), 1 );
   EXPECT_EQ( round.signatures()[0].comment, comment );
}

TEST( US_GmpEsignStatus, SigningTimeIsStoredInUtcToTheSecond )
{
   const QDateTime local = QDateTime( QDate( 2026, 11, 29 ), QTime( 4, 0, 0, 999 ), QTimeZone( -6 * 3600 ) );
   EXPECT_EQ( US_GmpEsignStatus::timeDateText( local ), QString( "11-29-2026 10:00:00 (UTC)" ) );
}

TEST( US_GmpEsignStatus, PersonIdIsTheNumberBeforeTheFirstDot )
{
   EXPECT_EQ( US_GmpEsignStatus::personIdOf( "103. Test, Level3" ), 103 );
   EXPECT_EQ( US_GmpEsignStatus::personIdOf( "12. St. John, A" ), 12 );
   EXPECT_EQ( US_GmpEsignStatus::personIdOf( "Test, Level3" ), 0 );
   EXPECT_EQ( US_GmpEsignStatus::personIdOf( "-4. X, Y" ), 0 );
}

TEST( US_GmpEsignStatus, MalformedStateIsRefused )
{
   const QStringList bad = {
      "",
      "[]",
      "{not json",
      R"({"to_sign":"1. A, B"})",
      R"({"to_sign":[1]})",
      R"({"signed":{}})",
      R"({"signed":["1. A, B"]})",
      R"({"signed":[{"1. A, B":{},"2. C, D":{}}]})",
      R"({"signed":[{"1. A, B":"Approve"}]})",
   };
   for ( const QString& json : bad )
   {
      US_GmpEsignStatus status;
      QString           error;
      EXPECT_FALSE( US_GmpEsignStatus::parse( json, status, error ) ) << json.toStdString();
      EXPECT_FALSE( error.isEmpty() ) << json.toStdString();
   }
}

TEST( US_GmpEsignStatus, InvalidJsonAndWrongRecordTypeAreDistinguished )
{
   US_GmpEsignStatus status;
   QString           error;
   EXPECT_FALSE( US_GmpEsignStatus::parse( "{", status, error ) );
   EXPECT_TRUE( error.startsWith( "eSignStatusJson is not JSON:" ) );
   EXPECT_FALSE( US_GmpEsignStatus::parse( "[]", status, error ) );
   EXPECT_EQ( error, QString( "eSignStatusJson is not an object" ) );
}

TEST( US_GmpEsignStatus, MissingListsAreEmpty )
{
   const US_GmpEsignStatus s = parsed( "{}" );
   EXPECT_TRUE( s.toSign().isEmpty() );
   EXPECT_TRUE( s.signatures().isEmpty() );
   EXPECT_EQ( s.eligibility( 1 ), US_GmpEligibility::AllSigned );
}
TEST( US_GmpEsignStatus, OnlyTheSignersOwnFirstEntryIsMoved )
{
   const QDateTime         when = at( "2026-11-29T10:00:00Z" );
   const US_GmpEsignStatus s    = parsed( kAssigned ).withSignature( 103, US_GmpDecision::Approve, "", when );
   EXPECT_EQ( s.toSign(), QStringList() << kOperator << kApprover );
   ASSERT_EQ( s.signatures().size(), 1 );
   EXPECT_EQ( s.signatures().first().label, kReviewer );

   const US_GmpEsignStatus twice =
      parsed( R"({"to_sign":["1. A, B","2. C, D","1. A, B"]})" ).withSignature( 1, US_GmpDecision::Approve, "", when );
   EXPECT_EQ( twice.toSign(), QStringList() << "2. C, D" << "1. A, B" );
   EXPECT_EQ( twice.signatures().size(), 1 );
}

} // namespace
