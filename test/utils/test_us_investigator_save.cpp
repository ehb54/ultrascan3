//! \file test_us_investigator_save.cpp
#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_db2.h"
#include "us_investigator_save.h"
#include <QJsonDocument>
#include <QJsonObject>

using ::testing::_;
using ::testing::Return;
using ::testing::StrictMock;

namespace
{
const QString                kGuid    = "00000000-0000-4000-8000-000000000002";
const QString                kOther   = "00000000-0000-4000-8000-000000000003";
const QString                kKey     = "0b0f0e0d-1234-4321-a1b2-c3d4e5f60718";
const QString                kSession = "analyst-pw";

US_InvestigatorSave::Request request()
{
   US_InvestigatorSave::Request r;
   r.personGuid       = kGuid;
   r.fields           = { { "phone", "555-0199" }, { "organization", "New Org" } };
   r.expectedRevision = 41;
   r.requestKey       = kKey;
   r.actorID          = 2;
   r.actorLevel       = 2;
   r.targetID         = 2;
   return r;
}

class InvestigatorSave : public QtTestBase
{
   protected:
      StrictMock<US_DB2_Mock> db;

      void                    expectCall( const QString& procedure, const QStringList& tail )
      {
         QStringList args = { procedure };
         args << tail;
         EXPECT_CALL( db, rawQuery( US_DB2::composeQuery( "CALL", args, kGuid, kSession ) ) );
      }

      void expectOutcome( const QString& outcome, const QVariant& revision = QVariant() )
      {
         EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( outcome ) ) );
         if ( revision.isValid() )
         {
            EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( revision ) );
         }
      }

      US_InvestigatorSave::Result save( const US_InvestigatorSave::Request& r )
      {
         return US_InvestigatorSave::save( &db, kGuid, kSession, r );
      }
};
} // namespace

TEST( InvestigatorAuthority, OnlyThePersonOrAnAdministratorMayChangeAnInvestigator )
{
   EXPECT_TRUE( US_InvestigatorSave::checkAuthority( 2, 2, 2 ).isEmpty() );
   EXPECT_TRUE( US_InvestigatorSave::checkAuthority( 4, 3, 2 ).isEmpty() );
   EXPECT_FALSE( US_InvestigatorSave::checkAuthority( 3, 2, 2 ).isEmpty() );
   EXPECT_FALSE( US_InvestigatorSave::checkAuthority( 0, 3, 2 ).isEmpty() );
   EXPECT_FALSE( US_InvestigatorSave::checkAuthority( -1, 3, 2 ).isEmpty() );
}

TEST( InvestigatorValidate, AcceptsEveryFieldAtItsWidthAndRefusesTheRest )
{
   const QStringList names = { "fname", "lname", "address", "city", "state", "zip", "phone", "email", "organization" };
   for ( const QString& name : names )
   {
      const int width = US_InvestigatorSave::maxLength( name );
      ASSERT_GT( width, 0 ) << name.toStdString();
      EXPECT_TRUE( US_InvestigatorSave::validate( { { name, QString( width, 'a' ) } } ).isEmpty() ) << name.toStdString();
      EXPECT_FALSE( US_InvestigatorSave::validate( { { name, QString( width + 1, 'a' ) } } ).isEmpty() ) << name.toStdString();
      EXPECT_FALSE( US_InvestigatorSave::validate( { { name, "   " } } ).isEmpty() ) << name.toStdString();
   }
   EXPECT_EQ( 20, US_InvestigatorSave::maxLength( "state" ) );
   EXPECT_EQ( 0, US_InvestigatorSave::maxLength( "password" ) );
   EXPECT_FALSE( US_InvestigatorSave::validate( {} ).isEmpty() );
   for ( const QString& name : { "password", "userlevel", "activated", "account_enabled", "authenticatePAM", "gmpReviewerRole" } )
   {
      EXPECT_FALSE( US_InvestigatorSave::validate( { { name, "1" } } ).isEmpty() ) << name.toStdString();
   }
}

TEST( InvestigatorPayload, HoldsExactlyThePersonAndTheFields )
{
   const QString payload = US_InvestigatorSave::payload( kGuid, { { "city", "O'Neil \"Lab\"" }, { "phone", "5" } } );
   const auto    root    = QJsonDocument::fromJson( payload.toUtf8() ).object();
   EXPECT_EQ( 2, root.size() );
   EXPECT_EQ( kGuid, root.value( "person_guid" ).toString() );
   const auto fields = root.value( "fields" ).toObject();
   EXPECT_EQ( 2, fields.size() );
   EXPECT_EQ( QString( "O'Neil \"Lab\"" ), fields.value( "city" ).toString() );
}

TEST( InvestigatorOutcome, NamesMapToStatuses )
{
   using S = US_InvestigatorSave;
   EXPECT_EQ( S::Saved, S::statusFromOutcome( "SAVED" ) );
   EXPECT_EQ( S::Replayed, S::statusFromOutcome( "REPLAYED" ) );
   EXPECT_EQ( S::NotPermitted, S::statusFromOutcome( "NOT_PERMITTED" ) );
   EXPECT_EQ( S::InvalidRequest, S::statusFromOutcome( "INVALID_PAYLOAD" ) );
   EXPECT_EQ( S::NotFound, S::statusFromOutcome( "NOT_FOUND" ) );
   EXPECT_EQ( S::StaleRevision, S::statusFromOutcome( "STALE_REVISION" ) );
   EXPECT_EQ( S::DuplicateEmail, S::statusFromOutcome( "DUPLICATE_EMAIL" ) );
   EXPECT_EQ( S::KeyConflict, S::statusFromOutcome( "KEY_CONFLICT" ) );
   EXPECT_EQ( S::Unsupported, S::statusFromOutcome( "INCOMPATIBLE_CONTRACT" ) );
   EXPECT_EQ( S::TransactionOpen, S::statusFromOutcome( "TRANSACTION_ACTIVE" ) );
   EXPECT_EQ( S::DbFailed, S::statusFromOutcome( "WRITE_FAILED" ) );
   EXPECT_EQ( S::DbFailed, S::statusFromOutcome( "" ) );
}

TEST_F( InvestigatorSave, RefusedRequestsNeverReachTheDatabase )
{
   auto other    = request();
   other.actorID = 3;
   EXPECT_EQ( US_InvestigatorSave::NotPermitted, save( other ).status );

   auto blank           = request();
   blank.fields["city"] = " ";
   EXPECT_EQ( US_InvestigatorSave::InvalidRequest, save( blank ).status );

   auto credential                = request();
   credential.fields["userlevel"] = "3";
   EXPECT_EQ( US_InvestigatorSave::InvalidRequest, save( credential ).status );

   auto badKey       = request();
   badKey.requestKey = "not-a-guid";
   EXPECT_EQ( US_InvestigatorSave::InvalidRequest, save( badKey ).status );

   auto badGuid       = request();
   badGuid.personGuid = "";
   EXPECT_EQ( US_InvestigatorSave::InvalidRequest, save( badGuid ).status );
}

TEST_F( InvestigatorSave, AnAdministratorMaySaveAnotherPerson )
{
   auto r       = request();
   r.actorID    = 4;
   r.actorLevel = 3;
   r.personGuid = kOther;
   r.targetID   = 3;
   expectCall( "save_investigator", { "1", kKey, "41", US_InvestigatorSave::payload( kOther, r.fields ) } );
   expectOutcome( "SAVED", QVariant( "52" ) );
   const auto result = save( r );
   EXPECT_EQ( US_InvestigatorSave::Saved, result.status );
   EXPECT_EQ( 52ULL, result.revision );
}

TEST_F( InvestigatorSave, SavedReturnsTheStoredRevisionAndReplayedDoes )
{
   expectCall( "save_investigator", { "1", kKey, "41", US_InvestigatorSave::payload( kGuid, request().fields ) } );
   expectOutcome( "SAVED", QVariant( "42" ) );
   auto saved = save( request() );
   EXPECT_EQ( US_InvestigatorSave::Saved, saved.status );
   EXPECT_EQ( 42ULL, saved.revision );

   expectCall( "save_investigator", { "1", kKey, "41", US_InvestigatorSave::payload( kGuid, request().fields ) } );
   expectOutcome( "REPLAYED", QVariant( "42" ) );
   saved = save( request() );
   EXPECT_EQ( US_InvestigatorSave::Replayed, saved.status );
   EXPECT_EQ( 42ULL, saved.revision );
}

TEST_F( InvestigatorSave, DatabaseRefusalsAreReportedWithoutARevision )
{
   const QStringList tail = { "1", kKey, "41", US_InvestigatorSave::payload( kGuid, request().fields ) };
   const QList<QPair<QString, US_InvestigatorSave::Status>> cases = {
      { "STALE_REVISION", US_InvestigatorSave::StaleRevision }, { "DUPLICATE_EMAIL", US_InvestigatorSave::DuplicateEmail },
      { "NOT_PERMITTED", US_InvestigatorSave::NotPermitted },   { "NOT_FOUND", US_InvestigatorSave::NotFound },
      { "KEY_CONFLICT", US_InvestigatorSave::KeyConflict },     { "WRITE_FAILED", US_InvestigatorSave::DbFailed },
   };
   for ( const auto& c : cases )
   {
      expectCall( "save_investigator", tail );
      expectOutcome( c.first );
      const auto result = save( request() );
      EXPECT_EQ( c.second, result.status ) << c.first.toStdString();
      EXPECT_EQ( 0ULL, result.revision );
      EXPECT_FALSE( result.error.isEmpty() );
   }
}

TEST_F( InvestigatorSave, ARefusedCallWithNoRowIsADatabaseFailure )
{
   expectCall( "save_investigator", { "1", kKey, "41", US_InvestigatorSave::payload( kGuid, request().fields ) } );
   EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
   EXPECT_EQ( US_InvestigatorSave::DbFailed, save( request() ).status );
}

TEST_F( InvestigatorSave, ReadReturnsTheFieldsRevisionAndEditRight )
{
   expectCall( "get_investigator", { kGuid } );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   const QVariantList row = { "OK", "2",     kGuid, "Ann",           "Lee", "1 Main", "Austin",
                              "TX", "78701", "555", "a@example.org", "Org", "42",     "1" };
   for ( int i = 0; i < row.size(); i++ )
   {
      EXPECT_CALL( db, value( static_cast<unsigned>( i ) ) ).WillRepeatedly( Return( row[i] ) );
   }
   US_InvestigatorSave::Person person;
   EXPECT_EQ( US_InvestigatorSave::Saved, US_InvestigatorSave::read( &db, kGuid, kSession, kGuid, person ) );
   EXPECT_EQ( 2, person.personID );
   EXPECT_EQ( 42ULL, person.revision );
   EXPECT_TRUE( person.editable );
   EXPECT_EQ( QString( "Austin" ), person.fields.value( "city" ) );
   EXPECT_EQ( QString( "Org" ), person.fields.value( "organization" ) );
   EXPECT_EQ( 9, person.fields.size() );
}

TEST_F( InvestigatorSave, ReadReportsAMissingOrForbiddenPerson )
{
   for ( const auto& c : { QPair<QString, US_InvestigatorSave::Status>( "NOT_FOUND", US_InvestigatorSave::NotFound ),
                           QPair<QString, US_InvestigatorSave::Status>( "NOT_PERMITTED", US_InvestigatorSave::NotPermitted ) } )
   {
      expectCall( "get_investigator", { kOther } );
      expectOutcome( c.first );
      US_InvestigatorSave::Person person;
      QString                     error;
      EXPECT_EQ( c.second, US_InvestigatorSave::read( &db, kGuid, kSession, kOther, person, &error ) );
      EXPECT_FALSE( error.isEmpty() );
   }
}
