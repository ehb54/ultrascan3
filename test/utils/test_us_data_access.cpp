//! \file test_us_data_access.cpp
#include "qt_test_base.h"
#include "us_data_access.h"

namespace
{
typedef US_DataAccess::Actor Actor;

Actor                        person( int id, int level, bool verified = true )
{
   Actor a;
   a.personID  = id;
   a.userLevel = level;
   a.verified  = verified;
   return a;
}
}

class US_DataAccessTest : public QtTestBase
{
};

TEST_F( US_DataAccessTest, OrdinaryUserListsOnlyOwnData )
{
   EXPECT_TRUE( US_DataAccess::mayList( person( 7, 2 ), 7 ) );
   EXPECT_TRUE( US_DataAccess::mayList( person( 7, 2 ), 0 ) );
   EXPECT_FALSE( US_DataAccess::mayList( person( 7, 2 ), 8 ) );
}

TEST_F( US_DataAccessTest, AdministratorListsAnyNamedInvestigator )
{
   EXPECT_TRUE( US_DataAccess::mayList( person( 1, 3 ), 8 ) );
   EXPECT_TRUE( US_DataAccess::mayList( person( 1, 3 ), 1 ) );
}

TEST_F( US_DataAccessTest, AdministratorMustNameAnInvestigator )
{
   // get_experiment_info_by_runID refuses person 0 even for an administrator.
   EXPECT_FALSE( US_DataAccess::mayList( person( 1, 3 ), 0 ) );
}

TEST_F( US_DataAccessTest, UnverifiedAccountListsNothing )
{
   EXPECT_FALSE( US_DataAccess::mayList( person( 7, 2, false ), 7 ) );
   EXPECT_FALSE( US_DataAccess::mayList( person( 1, 3, false ), 7 ) );
}

TEST_F( US_DataAccessTest, ExperimentReadIsOwnerOrAdministrator )
{
   QList<int> owners;
   owners << 7;

   EXPECT_TRUE( US_DataAccess::mayReadExperiment( person( 7, 2 ), 40, owners ) );
   EXPECT_TRUE( US_DataAccess::mayReadExperiment( person( 1, 3 ), 40, owners ) );
   EXPECT_FALSE( US_DataAccess::mayReadExperiment( person( 8, 2 ), 40, owners ) );
}

TEST_F( US_DataAccessTest, ExperimentReadRefusesUnverifiedOwnerAndAdministrator )
{
   QList<int> owners;
   owners << 7;

   EXPECT_FALSE( US_DataAccess::mayReadExperiment( person( 7, 2, false ), 40, owners ) );
   EXPECT_FALSE( US_DataAccess::mayReadExperiment( person( 1, 3, false ), 40, owners ) );
}

TEST_F( US_DataAccessTest, SharedPlaceholderExperimentIsOpenToAnyVerifiedPerson )
{
   // verify_experiment_permission treats experiment 1 as usable by anyone.
   EXPECT_TRUE( US_DataAccess::mayReadExperiment( person( 8, 2 ), 1, QList<int>() ) );
   EXPECT_FALSE( US_DataAccess::mayReadExperiment( person( 8, 2, false ), 1, QList<int>() ) );
}

TEST_F( US_DataAccessTest, PlaceholderEditIsOpenToAnyVerifiedPerson )
{
   EXPECT_TRUE( US_DataAccess::mayReadEdit( person( 8, 2 ), 1, 40, QList<int>() ) );
   EXPECT_FALSE( US_DataAccess::mayReadEdit( person( 8, 2 ), 2, 40, QList<int>() ) );
}

TEST_F( US_DataAccessTest, ModelReadFollowsModelOwnersNotExperimentOwners )
{
   QList<int> modelOwners;
   modelOwners << 9;

   EXPECT_TRUE( US_DataAccess::mayReadModel( person( 9, 2 ), modelOwners ) );
   EXPECT_TRUE( US_DataAccess::mayReadModel( person( 1, 3 ), modelOwners ) );
   EXPECT_FALSE( US_DataAccess::mayReadModel( person( 7, 2 ), modelOwners ) );
   EXPECT_FALSE( US_DataAccess::mayReadModel( person( 9, 2, false ), modelOwners ) );
}

TEST_F( US_DataAccessTest, NoOwnersMeansOnlyAdministratorReads )
{
   EXPECT_FALSE( US_DataAccess::mayReadModel( person( 7, 2 ), QList<int>() ) );
   EXPECT_TRUE( US_DataAccess::mayReadModel( person( 1, 3 ), QList<int>() ) );
}
