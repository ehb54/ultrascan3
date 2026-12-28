//! \file test_us_gmp_assignment.cpp
// The rules for changing who signs: the desktop e-signer's reassignment rules,
// on person IDs.
#include <gtest/gtest.h>

#include "us_gmp_assignment.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace
{
const QString kOp1  = "1. Admin_UL4, Admin";
const QString kOp7  = "7. Seven, Op";
const QString kRev3 = "103. Test, Level3";
const QString kRev5 = "105. Five, Rev";
const QString kApp2 = "102. Test, Level2";
} // namespace

TEST( US_GmpAssignmentTest, NothingRequestedKeepsTheRole )
{
   const US_GmpRoleMerge r = US_GmpAssignment::mergeRole( { kOp1, kOp7 }, { 1 }, std::nullopt );
   EXPECT_EQ( r.names, QStringList( { kOp1, kOp7 } ) );
   EXPECT_EQ( r.toSign, QStringList( { kOp7 } ) );
   EXPECT_FALSE( r.complete );
}

TEST( US_GmpAssignmentTest, RequestedReplacesOnlyThoseWhoHaveNotSigned )
{
   // 7 has not signed and is replaced; 1 signed and stays, even when left out
   // of the request or requested again under another spelling.
   const US_GmpRoleMerge r = US_GmpAssignment::mergeRole( { kOp7, kOp1 }, { 1 }, QStringList{ "1. Renamed, Admin", kRev5 } );
   EXPECT_EQ( r.names, QStringList( { kOp1, kRev5 } ) );
   EXPECT_EQ( r.toSign, QStringList( { kRev5 } ) );
}

TEST( US_GmpAssignmentTest, APersonIsListedOnce )
{
   const US_GmpRoleMerge r = US_GmpAssignment::mergeRole( {}, {}, QStringList{ kRev5, " 105. Other, Spelling ", "", kRev3 } );
   EXPECT_EQ( r.names, QStringList( { kRev5, kRev3 } ) );
   EXPECT_EQ( r.toSign, QStringList( { kRev5, kRev3 } ) );
}

TEST( US_GmpAssignmentTest, ACompleteRoleIgnoresTheRequest )
{
   const US_GmpRoleMerge r = US_GmpAssignment::mergeRole( { kRev3 }, { 103 }, QStringList{ kRev5 } );
   EXPECT_TRUE( r.complete );
   EXPECT_EQ( r.names, QStringList( { kRev3 } ) );
   EXPECT_TRUE( r.toSign.isEmpty() );
   // An empty role is not complete: it can be given parties.
   EXPECT_FALSE( US_GmpAssignment::mergeRole( {}, {}, std::nullopt ).complete );
}

TEST( US_GmpAssignmentTest, SigningOrderIsOperatorsReviewersApproversEachOnce )
{
   const QList<US_GmpRoleMerge> roles = { US_GmpAssignment::mergeRole( { kOp1, kOp7 }, { 1 }, std::nullopt ),
                                          US_GmpAssignment::mergeRole( { kRev3 }, { 1 }, std::nullopt ),
                                          US_GmpAssignment::mergeRole( { kApp2, "7. Seven, Op" }, { 1 }, std::nullopt ) };
   EXPECT_EQ( US_GmpAssignment::toSign( roles ), QStringList( { kOp7, kRev3, kApp2 } ) );
}

TEST( US_GmpAssignmentTest, MultipleRolesAreFoundByPersonID )
{
   EXPECT_EQ( US_GmpAssignment::multipleRoles( { { kOp1, kOp7 }, { "7. Other, Spelling" }, { kApp2, kApp2 } } ), QList<int>{ 7 } );
   EXPECT_TRUE( US_GmpAssignment::multipleRoles( { { kOp1 }, { kRev3 }, { kApp2 } } ).isEmpty() );
}

TEST( US_GmpAssignmentTest, ConflictingPeopleAreReportedOnceInNumericOrder )
{
   const auto conflicts =
      US_GmpAssignment::multipleRoles( { { kRev3, kOp7, kOp1 }, { kRev3, kOp7, kApp2 }, { kOp1, kRev3, kApp2 } } );
   EXPECT_EQ( conflicts, ( QList<int>{ 1, 7, 102, 103 } ) );
}

TEST( US_GmpAssignmentTest, ChangeCommentNamesOnlyChangedRoles )
{
   const QString c =
      US_GmpAssignment::changeComment( { { kOp1 }, { kRev3 }, { kApp2 } }, { { kOp1 }, { kRev5, kRev3 }, { kApp2 } } );
   EXPECT_EQ( c,
              "Operator(s) replacement:NONE;Reviewer(s) replacement:(103. Test, Level3) to (105. Five, Rev, 103. Test, "
              "Level3);Approver(s) replacement:NONE" );
   // The same people in another order is no change.
   EXPECT_TRUE(
      US_GmpAssignment::changeComment( { { kOp1, kOp7 } }, { { kOp7, kOp1 } } ).startsWith( "Operator(s) replacement:NONE;" ) );
}

TEST( US_GmpAssignmentTest, UpdateIsAppendedToTheLog )
{
   const QString                        earlier = R"json({"Created by":[{"Person":"1. A, B"}],"Updated by (0)":[{}]})json";
   const QList<QPair<QString, QString>> extra   = { { "ConfirmMethod", "pam" } };
   QString                              out;
   const bool appended = US_GmpAssignment::withUpdate( earlier, kOp1, "11-30-2026 10:00:00", "c", extra, out );
   ASSERT_TRUE( appended );
   const QJsonObject log = QJsonDocument::fromJson( out.toUtf8() ).object();
   EXPECT_TRUE( log.contains( "Created by" ) );
   const QJsonObject entry = log.value( "Updated by (1)" ).toArray().at( 0 ).toObject();
   EXPECT_EQ( entry.value( "Person" ).toString(), kOp1 );
   EXPECT_EQ( entry.value( "timeDate" ).toString(), QString( "11-30-2026 10:00:00" ) );
   EXPECT_EQ( entry.value( "Comment" ).toString(), QString( "c" ) );
   EXPECT_EQ( entry.value( "ConfirmMethod" ).toString(), QString( "pam" ) );

   ASSERT_TRUE( US_GmpAssignment::withUpdate( "", kOp1, "t", "c", {}, out ) );
   EXPECT_TRUE( QJsonDocument::fromJson( out.toUtf8() ).object().contains( "Updated by (0)" ) );
   EXPECT_FALSE( US_GmpAssignment::withUpdate( "not json", kOp1, "t", "c", {}, out ) );
}

TEST( US_GmpAssignmentTest, NamesWithoutAnIDAreComparedAsText )
{
   const US_GmpRoleMerge r = US_GmpAssignment::mergeRole( {}, {}, QStringList{ "A, B", "C, D", "A, B", kOp1, kOp1 } );
   EXPECT_EQ( r.names, QStringList( { "A, B", "C, D", kOp1 } ) );
   EXPECT_TRUE( US_GmpAssignment::multipleRoles( { { "A, B" }, { "C, D" }, { "A, B" } } ).isEmpty() );
   EXPECT_EQ( US_GmpAssignment::multipleRoles( { { kRev3, kOp1 }, { kOp1 }, { kRev3 } } ), QList<int>( { 1, 103 } ) );
}

TEST( US_GmpAssignmentTest, BlankStoredNamesAreSkipped )
{
   const US_GmpRoleMerge r = US_GmpAssignment::mergeRole( { "", kOp1, "  ", kOp7 }, { 1 }, std::nullopt );
   EXPECT_EQ( r.names, QStringList( { kOp1, kOp7 } ) );
   EXPECT_EQ( r.toSign, QStringList{ kOp7 } );
}

TEST( US_GmpAssignmentTest, LogEntriesAreNumberedByEarlierUpdatesOnly )
{
   QString log = R"json({"Created by":[{}],"Note":"x"})json";
   for ( int i = 0; i < 3; ++i )
   {
      ASSERT_TRUE( US_GmpAssignment::withUpdate( log, kOp1, "t", QString::number( i ), {}, log ) );
   }
   const QJsonObject entries = QJsonDocument::fromJson( log.toUtf8() ).object();
   EXPECT_EQ( entries.keys(), QStringList() << "Created by" << "Note" << "Updated by (0)" << "Updated by (1)" << "Updated by (2)" );
   EXPECT_EQ( entries.value( "Updated by (2)" ).toArray().at( 0 ).toObject().value( "Comment" ).toString(), QString( "2" ) );
   EXPECT_FALSE( US_GmpAssignment::withUpdate( "[]", kOp1, "t", "c", {}, log ) );
}
