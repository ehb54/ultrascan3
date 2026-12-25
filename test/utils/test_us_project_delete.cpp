//! \file test_us_project_delete.cpp
// Deleting a project from the database reports the server's refusal and keeps the project.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_project.h"

using ::testing::_;
using ::testing::Matcher;
using ::testing::Return;
using ::testing::StrictMock;

namespace
{
Matcher<const QStringList&> anyArgs()
{
   return Matcher<const QStringList&>( _ );
}

class ProjectDelete : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         project.projectID   = 42;
         project.projectGUID = "12345678-1234-1234-1234-123456789012";
         project.projectDesc = "description";
         project.saveStatus  = US_Project::BOTH;
      }

      StrictMock<US_DB2_Mock> db;
      US_Project              project;
};
} // namespace

TEST_F( ProjectDelete, ADeletedProjectIsClearedAndReportedOk )
{
   QStringList sent;
   EXPECT_CALL( db, statusQuery( anyArgs() ) )
      .WillOnce(
         [&]( const QStringList& a )
         {
            sent = a;
            return static_cast<int>( IUS_DB2::OK );
         } );

   QString error = "left over";
   EXPECT_EQ( IUS_DB2::OK, project.deleteFromDB( &db, &error ) );

   EXPECT_EQ( ( QStringList{ "delete_project", "42" } ), sent );
   EXPECT_TRUE( error.isEmpty() );
   EXPECT_EQ( 0, project.projectID );
   EXPECT_EQ( US_Project::NOT_SAVED, project.saveStatus );
}

TEST_F( ProjectDelete, ARefusalReturnsTheServersTextAndKeepsTheProject )
{
   EXPECT_CALL( db, statusQuery( anyArgs() ) ).WillOnce( Return( 520 ) );
   EXPECT_CALL( db, lastError() ).WillRepeatedly( Return( QString( "The project is in use by 2 experiment(s)" ) ) );

   QString error;
   EXPECT_EQ( 520, project.deleteFromDB( &db, &error ) );

   EXPECT_EQ( "The project is in use by 2 experiment(s)", error.toStdString() );
   EXPECT_EQ( 42, project.projectID );
   EXPECT_EQ( "description", project.projectDesc.toStdString() );
   EXPECT_EQ( US_Project::BOTH, project.saveStatus );
}

TEST_F( ProjectDelete, AProjectNotInTheDatabaseIsReportedAsMissing )
{
   project.projectID = 0;
   EXPECT_CALL( db, query( Matcher<const QStringList&>( _ ) ) );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( false ) );

   QString error;
   EXPECT_EQ( IUS_DB2::NO_PROJECT, project.deleteFromDB( &db, &error ) );
   EXPECT_TRUE( error.isEmpty() );
}
