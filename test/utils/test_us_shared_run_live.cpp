//! \file test_us_shared_run_live.cpp
// The shared-run delete preview, the refusal text and the run discard against a
// server that has the US3 procedures. They skip without one. Set
//   US3_TEST_DB_HOST, US3_TEST_DB_NAME, US3_TEST_DB_USER, US3_TEST_DB_PASSWORD
//   US3_TEST_PERSON_GUID, US3_TEST_PERSON_PASSWORD  a person of user level 2 or more
// The database needs the instrument 1 and no experiments 9001 and 9002. US_DB2
// connects over TLS, so the server needs TLS on.

#include <gtest/gtest.h>

#include "us_db2.h"
#include "us_shared_run.h"

#include <QString>

namespace
{
#ifndef NO_DB
class SharedRunLive : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         const QString host = qEnvironmentVariable( "US3_TEST_DB_HOST" );
         const QString name = qEnvironmentVariable( "US3_TEST_DB_NAME" );
         const QString user = qEnvironmentVariable( "US3_TEST_DB_USER" );
         const QString pw   = qEnvironmentVariable( "US3_TEST_DB_PASSWORD" );
         guid               = qEnvironmentVariable( "US3_TEST_PERSON_GUID" );
         const QString gpw  = qEnvironmentVariable( "US3_TEST_PERSON_PASSWORD" );
         if ( host.isEmpty() || name.isEmpty() || user.isEmpty() || guid.isEmpty() )
         {
            GTEST_SKIP() << "US3_TEST_DB_* and US3_TEST_PERSON_GUID not set";
         }

         QString error;
         ASSERT_TRUE( admin.connect( host, name, user, pw, error ) ) << error.toStdString();
         ASSERT_TRUE( person.connectAuthenticated( host, name, user, pw, guid, gpw, error ) ) << error.toStdString();

         admin.rawQuery( "SELECT COUNT(*) FROM experiment WHERE experimentID IN ( 9001, 9002 )" );
         ASSERT_TRUE( admin.next() );
         if ( admin.value( 0 ).toInt() != 0 )
         {
            GTEST_SKIP() << "experiments 9001 or 9002 exist";
         }

         admin.rawQuery( "SET FOREIGN_KEY_CHECKS = 0" );
         admin.rawQuery( "INSERT INTO experiment ( experimentID, runID, instrumentID, dateBegin ) "
                         "VALUES ( 9001, 'live-9001', 1, NOW() ), ( 9002, 'live-9002', 1, NOW() )" );
         admin.rawQuery( QString( "INSERT INTO experimentPerson ( experimentID, personID ) "
                                  "SELECT 9001, personID FROM people WHERE personGUID = '%1'" )
                            .arg( guid ) );
         admin.rawQuery( "INSERT INTO rawData ( rawDataID, rawDataGUID, experimentID, solutionID, channelID ) "
                         "VALUES ( 9001, UUID(), 9001, 1, 1 ), ( 9002, UUID(), 9001, 1, 1 )" );
         ASSERT_TRUE( admin.lastError().isEmpty() ) << admin.lastError().toStdString();
         created = true;
      }

      void TearDown() override
      {
         if ( created )
         {
            admin.rawQuery( "SET FOREIGN_KEY_CHECKS = 0" );
            admin.rawQuery( "DELETE FROM rawData WHERE rawDataID IN ( 9001, 9002 )" );
            admin.rawQuery( "DELETE FROM experimentPerson WHERE experimentID IN ( 9001, 9002 )" );
            admin.rawQuery( "DELETE FROM experiment WHERE experimentID IN ( 9001, 9002 )" );
         }
      }

      QString guid;
      US_DB2  admin;
      US_DB2  person;
      bool    created = false;
};

TEST_F( SharedRunLive, PreviewListsWhatTheServerCountsAndTheConnectionStaysUsable )
{
   US_SharedRun::DeleteImpact impact;
   QString                    err;
   int                        status = -1;
   ASSERT_TRUE( US_SharedRun::deleteImpact( 9001, &impact, &person, &err, &status ) ) << err.toStdString();
   EXPECT_EQ( 0, status );
   EXPECT_FALSE( impact.bound );
   EXPECT_EQ( 2, impact.count( "rawData" ) );
   EXPECT_EQ( 0, impact.count( "editedData" ) );
   EXPECT_FALSE( impact.items.isEmpty() );

   // A second call on the same connection reads its own result sets
   US_SharedRun::DeleteImpact again;
   ASSERT_TRUE( US_SharedRun::deleteImpact( 9001, &again, &person, &err ) ) << err.toStdString();
   EXPECT_EQ( 2, again.count( "rawData" ) );
}

TEST_F( SharedRunLive, PreviewOfARunTheServerWillNotLetYouDeleteIsRefusedWithItsText )
{
   US_SharedRun::DeleteImpact impact;
   QString                    err;
   int                        status = 0;
   EXPECT_FALSE( US_SharedRun::deleteImpact( 9002, &impact, &person, &err, &status ) );
   EXPECT_EQ( static_cast<int>( IUS_DB2::NOTPERMITTED ), status );
   EXPECT_TRUE( err.contains( "permission" ) );
}

TEST_F( SharedRunLive, DiscardOfAnUnknownAcceptanceIsRefused )
{
   QString err;
   EXPECT_FALSE( US_SharedRun::discardRun( 987654, &person, &err ) );
   EXPECT_TRUE( err.contains( "permission" ) );
}
#endif
} // namespace
