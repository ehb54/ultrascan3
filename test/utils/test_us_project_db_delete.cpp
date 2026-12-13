//! \file test_us_project_db_delete.cpp
// Deleting a project from the db (ultrascan-tickets#1143): a project with
// linked experiments must be kept, and its experiments listed for the user
#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_project.h"

using ::testing::_;
using ::testing::Eq;
using ::testing::InSequence;
using ::testing::Matcher;
using ::testing::Return;
using ::testing::StrictMock;

namespace
{
const QStringList lookupQuery{ "get_projectID_from_GUID", "12345678-1234-1234-1234-123456789012" };
const QStringList linkedQuery{ "get_project_experiments", "42" };
const QStringList deleteQuery{ "delete_project", "42" };

class ProjectDbDelete : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         project.projectID   = 42;
         project.projectGUID = lookupQuery[1];
         project.projectDesc = "description";
         project.saveStatus  = US_Project::BOTH;
      }

      void expectProjectKept()
      {
         EXPECT_EQ( 42, project.projectID );
         EXPECT_EQ( lookupQuery[1], project.projectGUID );
         EXPECT_EQ( QString( "description" ), project.projectDesc );
         EXPECT_EQ( US_Project::BOTH, project.saveStatus );
      }

      US_Project              project;
      StrictMock<US_DB2_Mock> db;
};

TEST_F( ProjectDbDelete, LinkedExperimentsListsTheLinkedRunIDs )
{
   {
      InSequence sequence;
      EXPECT_CALL( db, query( Matcher<const QStringList&>( Eq( linkedQuery ) ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "run-A" ) ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "run-B" ) ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
   }

   QStringList runIDs{ "stale" };
   EXPECT_EQ( IUS_DB2::OK, project.linkedExperiments( &db, runIDs ) );
   EXPECT_EQ( QStringList( { "run-A", "run-B" } ), runIDs );
   expectProjectKept();
}

TEST_F( ProjectDbDelete, LinkedExperimentsNoRowsMeansNoneLinked )
{
   {
      InSequence sequence;
      EXPECT_CALL( db, query( Matcher<const QStringList&>( Eq( linkedQuery ) ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
   }
   EXPECT_CALL( db, next() ).Times( 0 );

   QStringList runIDs{ "stale" };
   EXPECT_EQ( IUS_DB2::OK, project.linkedExperiments( &db, runIDs ) );
   EXPECT_TRUE( runIDs.isEmpty() );
}

TEST_F( ProjectDbDelete, LinkedExperimentsReportsQueryFailures )
{
   // DBERROR is also what a db without get_project_experiments reports
   for ( int error : { IUS_DB2::DBERROR, IUS_DB2::NOT_CONNECTED, IUS_DB2::NOTPERMITTED } )
   {
      SCOPED_TRACE( error );
      {
         InSequence sequence;
         EXPECT_CALL( db, query( Matcher<const QStringList&>( Eq( linkedQuery ) ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( error ) );
      }
      EXPECT_CALL( db, next() ).Times( 0 );

      QStringList runIDs{ "stale" };
      EXPECT_EQ( error, project.linkedExperiments( &db, runIDs ) );
      EXPECT_TRUE( runIDs.isEmpty() );
      ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );
   }
}

TEST_F( ProjectDbDelete, LinkedExperimentsWithLostRowsIsAnError )
{
   {
      InSequence sequence;
      EXPECT_CALL( db, query( Matcher<const QStringList&>( Eq( linkedQuery ) ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
   }

   QStringList runIDs;
   EXPECT_EQ( IUS_DB2::DBERROR, project.linkedExperiments( &db, runIDs ) );
   EXPECT_TRUE( runIDs.isEmpty() );
}

TEST_F( ProjectDbDelete, LinkedExperimentsLooksUpTheProjectIDFromTheGUID )
{
   project.projectID = 0; // selected from disk
   {
      InSequence sequence;
      EXPECT_CALL( db, query( Matcher<const QStringList&>( Eq( lookupQuery ) ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( 42 ) ) );
      EXPECT_CALL( db, query( Matcher<const QStringList&>( Eq( linkedQuery ) ) ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
   }

   QStringList runIDs;
   EXPECT_EQ( IUS_DB2::OK, project.linkedExperiments( &db, runIDs ) );
   EXPECT_EQ( 42, project.projectID );
}

TEST_F( ProjectDbDelete, ProjectNotInTheDbHasNoneLinkedAndNothingToDelete )
{
   project.projectID = 0;
   EXPECT_CALL( db, query( Matcher<const QStringList&>( Eq( lookupQuery ) ) ) ).Times( 2 );
   EXPECT_CALL( db, lastErrno() ).Times( 2 ).WillRepeatedly( Return( IUS_DB2::NOROWS ) );
   EXPECT_CALL( db, next() ).Times( 0 );
   EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) ).Times( 0 );

   QStringList runIDs{ "stale" };
   EXPECT_EQ( IUS_DB2::OK, project.linkedExperiments( &db, runIDs ) );
   EXPECT_TRUE( runIDs.isEmpty() );
   EXPECT_EQ( IUS_DB2::OK, project.deleteFromDB( &db ) );
   EXPECT_EQ( 0, project.projectID );
}

TEST_F( ProjectDbDelete, LookupFailureStopsBeforeListingOrDeleting )
{
   for ( int error : { IUS_DB2::DBERROR, IUS_DB2::NOT_CONNECTED, IUS_DB2::NOTPERMITTED } )
   {
      SCOPED_TRACE( error );
      project.projectID = 0;
      EXPECT_CALL( db, query( Matcher<const QStringList&>( Eq( lookupQuery ) ) ) ).Times( 2 );
      EXPECT_CALL( db, lastErrno() ).Times( 2 ).WillRepeatedly( Return( error ) );
      EXPECT_CALL( db, next() ).Times( 0 );
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) ).Times( 0 );

      QStringList runIDs{ "stale" };
      EXPECT_EQ( error, project.linkedExperiments( &db, runIDs ) );
      EXPECT_TRUE( runIDs.isEmpty() );
      EXPECT_EQ( error, project.deleteFromDB( &db ) );
      EXPECT_EQ( 0, project.projectID );
      EXPECT_EQ( QString( "description" ), project.projectDesc );
      ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );
   }
}

TEST_F( ProjectDbDelete, LookupWithoutAUsableIDIsNoProject )
{
   for ( const QVariant& id : { QVariant( 0 ), QVariant( -3 ), QVariant( "x" ) } )
   {
      SCOPED_TRACE( id.toString().toStdString() );
      project.projectID = 0;
      {
         InSequence sequence;
         EXPECT_CALL( db, query( Matcher<const QStringList&>( Eq( lookupQuery ) ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
         EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( id ) );
      }
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) ).Times( 0 );

      EXPECT_EQ( IUS_DB2::NO_PROJECT, project.deleteFromDB( &db ) );
      EXPECT_EQ( 0, project.projectID );
      ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );
   }
}

TEST_F( ProjectDbDelete, NullDbIsNotConnected )
{
   QStringList runIDs{ "stale" };
   EXPECT_EQ( IUS_DB2::NOT_CONNECTED, project.linkedExperiments( nullptr, runIDs ) );
   EXPECT_TRUE( runIDs.isEmpty() );
   EXPECT_EQ( IUS_DB2::NOT_CONNECTED, project.deleteFromDB( nullptr ) );
   expectProjectKept();
}

TEST_F( ProjectDbDelete, DeleteRefusedOrFailedKeepsTheProject )
{
   for ( int error : { IUS_DB2::PROJECT_IN_USE, IUS_DB2::NOTPERMITTED, IUS_DB2::DBERROR } )
   {
      SCOPED_TRACE( error );
      EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( Eq( deleteQuery ) ) ) ).WillOnce( Return( error ) );
      EXPECT_CALL( db, lastError() ).WillOnce( Return( QString( "refused" ) ) );

      EXPECT_EQ( error, project.deleteFromDB( &db ) );
      expectProjectKept();
      ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );
   }
}

TEST_F( ProjectDbDelete, DeleteSuccessClearsTheProject )
{
   EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( Eq( deleteQuery ) ) ) ).WillOnce( Return( IUS_DB2::OK ) );

   EXPECT_EQ( IUS_DB2::OK, project.deleteFromDB( &db ) );
   EXPECT_EQ( 0, project.projectID );
   EXPECT_TRUE( project.projectGUID.isEmpty() );
   EXPECT_TRUE( project.projectDesc.isEmpty() );
   EXPECT_EQ( US_Project::NOT_SAVED, project.saveStatus );
}
} // namespace
