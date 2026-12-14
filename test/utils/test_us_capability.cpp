//! \file test_us_capability.cpp
// The shared capability decision: which answers of a *_capabilities procedure count as offering an operation.

#include "qt_test_base.h"
#include "support/scripted_db.h"
#include "us_capability.h"

using scripted_db::Script;
using Op  = US_Capability::Operation;
using Ops = QList<Op>;

namespace
{
struct OfferCase
{
      const char* name;
      QString     outcome;
      Ops         operations;
      Ops         required;
      bool        expected;
};

class CapabilityOffers : public ::testing::TestWithParam<OfferCase>
{
};
} // namespace

TEST_P( CapabilityOffers, OnlyAnOkAnswerListingEveryRequiredOperationOffersIt )
{
   const OfferCase& c = GetParam();
   EXPECT_EQ( c.expected, US_Capability::offers( c.outcome, c.operations, c.required ) );
}

INSTANTIATE_TEST_SUITE_P(
   Answers,
   CapabilityOffers,
   ::testing::Values(
      OfferCase{ "listed", "OK", { { "save_x", 1 } }, { { "save_x", 1 } }, true },
      OfferCase{ "extra operations", "OK", { { "other", 1 }, { "save_x", 1 } }, { { "save_x", 1 } }, true },
      OfferCase{ "older and newer versions", "OK", { { "save_x", 2 }, { "save_x", 1 } }, { { "save_x", 1 } }, true },
      OfferCase{ "all of two", "OK", { { "a", 1 }, { "b", 1 } }, { { "a", 1 }, { "b", 1 } }, true },
      OfferCase{ "one of two", "OK", { { "a", 1 } }, { { "a", 1 }, { "b", 1 } }, false },
      OfferCase{ "wrong version", "OK", { { "save_x", 2 } }, { { "save_x", 1 } }, false },
      OfferCase{ "no operations", "OK", {}, { { "save_x", 1 } }, false },
      OfferCase{ "denied", "NOT_PERMITTED", { { "save_x", 1 } }, { { "save_x", 1 } }, false },
      OfferCase{ "no outcome", "", { { "save_x", 1 } }, { { "save_x", 1 } }, false } ),
   []( const ::testing::TestParamInfo<OfferCase>& info )
   {
      QString name = info.param.name;
      name.replace( ' ', '_' );
      return name.toStdString();
   } );

TEST( CapabilityQuery, ReadsTheProcedureAndDecidesFromItsRows )
{
   const Ops required = { { "save_x", 1 } };

   Script    atomic;
   atomic.rows["x_capabilities"] = { { "OK", "save_x", 1 } };
   EXPECT_TRUE( US_Capability::query( &atomic.db, "x_capabilities", required ) );
   EXPECT_TRUE( atomic.called( "x_capabilities" ) );

   Script absent;
   absent.failing << "x_capabilities";
   EXPECT_FALSE( US_Capability::query( &absent.db, "x_capabilities", required ) );
   EXPECT_TRUE( absent.called( "x_capabilities" ) );

   Script denied;
   denied.rows["x_capabilities"] = { { "NOT_PERMITTED", QVariant(), QVariant() } };
   EXPECT_FALSE( US_Capability::query( &denied.db, "x_capabilities", required ) );

   Script none;
   EXPECT_FALSE( US_Capability::query( &none.db, "x_capabilities", required ) );

   Script lastWins;
   lastWins.rows["x_capabilities"] = { { "OK", "save_x", 1 }, { "NOT_PERMITTED", QVariant(), QVariant() } };
   EXPECT_FALSE( US_Capability::query( &lastWins.db, "x_capabilities", required ) );
}

TEST( CapabilityRead, ListsOnlyTheOperationsOfOkRows )
{
   Script s;
   s.rows["x_capabilities"] = { { "OK", "a", 1 }, { "OK", "b", 2 } };
   QString outcome;
   Ops     operations;
   ASSERT_TRUE( US_Capability::read( &s.db, "x_capabilities", outcome, operations ) );
   EXPECT_EQ( "OK", outcome.toStdString() );
   EXPECT_EQ( ( Ops{ { "a", 1 }, { "b", 2 } } ), operations );

   Script failing;
   failing.failing << "x_capabilities";
   EXPECT_FALSE( US_Capability::read( &failing.db, "x_capabilities", outcome, operations ) );
   EXPECT_TRUE( operations.isEmpty() );
}
