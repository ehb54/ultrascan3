//! \file test_us_rotor_view.cpp
#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_rotor_view.h"

using ::testing::Eq;
using ::testing::InSequence;
using ::testing::Matcher;
using ::testing::Return;
using ::testing::StrictMock;

namespace
{
Matcher<const QStringList&> args( const QStringList& expected )
{
   return Matcher<const QStringList&>( Eq( expected ) );
}

US_RotorView::Actor actor( int level = 2, bool activated = true, bool enabled = true )
{
   US_RotorView::Actor a;
   a.personGUID     = "person-guid";
   a.userLevel      = level;
   a.activated      = activated;
   a.accountEnabled = enabled;
   return a;
}

class RotorView : public QtTestBase
{
   protected:
      StrictMock<US_DB2_Mock> db;

      void                    expectQuery( const QStringList& query, int status, bool row )
      {
         EXPECT_CALL( db, query( args( query ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( status ) );
         if ( status == IUS_DB2::OK )
         {
            EXPECT_CALL( db, next() ).WillOnce( Return( row ) );
         }
      }

      void expectIds( const QStringList& query, const QStringList& ids )
      {
         EXPECT_CALL( db, query( args( query ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( ids.isEmpty() ? IUS_DB2::NOROWS : IUS_DB2::OK ) );
         for ( const QString& id : ids )
         {
            EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
            EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( id ) ) );
         }
         if ( !ids.isEmpty() )
         {
            EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
         }
      }

      // Lab row and an empty instrument list.
      void expectLab( const QString& id, const QString& name )
      {
         expectQuery( { "get_lab_info", id }, IUS_DB2::OK, true );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "lab-guid-" + id ) ) );
         EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( name ) ) );
         EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( "Building" ) ) );
         EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( "Room" ) ) );
         expectIds( { "get_instrument_names", id }, {} );
      }

      void expectRotor( const QString& id, const QString& name )
      {
         expectQuery( { "get_rotor_info", id }, IUS_DB2::OK, true );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "rotor-guid-" + id ) ) );
         EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( 2 ) ) );
         EXPECT_CALL( db, value( 5 ) ).WillOnce( Return( QVariant( "ar-guid" ) ) );
         EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( name ) ) );
         EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( "SN-" + id ) ) );
      }

      void expectCalibration( const QString& id, const QString& label, const QString& report, const QString& date )
      {
         expectQuery( { "get_rotor_calibration_info", id }, IUS_DB2::OK, true );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "cal-guid-" + id ) ) );
         EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "6" ) ) );
         EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( "rotor-guid-6" ) ) );
         EXPECT_CALL( db, value( 8 ) ).WillOnce( Return( QVariant( "44" ) ) );
         EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( "0.25" ) ) );
         EXPECT_CALL( db, value( 5 ) ).WillOnce( Return( QVariant( "-1.5" ) ) );
         EXPECT_CALL( db, value( 9 ) ).WillOnce( Return( QVariant( label ) ) );
         EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( report ) ) );
         EXPECT_CALL( db, value( 7 ) ).WillOnce( Return( QVariant( date ) ) );
         EXPECT_CALL( db, value( 6 ) ).WillOnce( Return( QVariant( "0.5" ) ) );
      }
};

// Access: the actor may read exactly when check_user would accept them.

TEST_F( RotorView, OnlyAVerifiedActorMayView )
{
   EXPECT_TRUE( US_RotorView::mayView( actor( 2 ) ) );               // ordinary user
   EXPECT_TRUE( US_RotorView::mayView( actor( 3 ) ) );               // another ordinary user
   EXPECT_TRUE( US_RotorView::mayView( actor( 4 ) ) );               // administrator
   EXPECT_FALSE( US_RotorView::mayView( actor( 1 ) ) );              // below userlevel 2
   EXPECT_FALSE( US_RotorView::mayView( actor( 2, false ) ) );       // not activated
   EXPECT_FALSE( US_RotorView::mayView( actor( 2, true, false ) ) ); // disabled
   US_RotorView::Actor unnamed = actor();
   unnamed.personGUID          = " ";
   EXPECT_FALSE( US_RotorView::mayView( unnamed ) );
}

TEST_F( RotorView, ARefusedActorReachesNoQuery )
{
   // A StrictMock fails on any call.
   for ( const US_RotorView::Actor& refused : { actor( 1 ), actor( 2, false ), actor( 2, true, false ) } )
   {
      const US_RotorView::Result result = US_RotorView::read( &db, refused );
      EXPECT_EQ( US_RotorView::Denied, result.status );
      EXPECT_TRUE( result.labs.isEmpty() );
   }
}

TEST_F( RotorView, NoConnectionIsAnError )
{
   EXPECT_EQ( US_RotorView::ConnectionFailed, US_RotorView::read( nullptr, actor() ).status );
}

// Content

TEST_F( RotorView, ReadsLabsRotorsAndCalibrationsInProcedureOrder )
{
   {
      InSequence sequence;
      expectIds( { "get_lab_names" }, { "3" } );
      expectLab( "3", "AUC Lab" );
      expectIds( { "get_rotor_names", "3" }, { "6" } );
      expectRotor( "6", "Rotor A" );
      expectIds( { "get_rotor_calibration_profiles", "6" }, { "11", "10" } );
      expectCalibration( "11", "Calibration 2", "report two", "2026-11-14 10:00:00" );
      expectCalibration( "10", "Dummy Calibration", "This is a dummy calibration --- please replace.", "2026-01-02 00:00:00" );
   }
   const US_RotorView::Result result = US_RotorView::read( &db, actor() );
   ASSERT_EQ( US_RotorView::Ok, result.status );
   ASSERT_EQ( 1, result.labs.size() );
   const US_RotorView::Lab& lab = result.labs[0];
   EXPECT_EQ( 3, lab.ID );
   EXPECT_EQ( QString( "AUC Lab" ), lab.name );
   EXPECT_EQ( QString( "Room" ), lab.room );
   ASSERT_EQ( 1, lab.rotors.size() );
   const US_RotorView::Rotor& rotor = lab.rotors[0];
   EXPECT_EQ( 6, rotor.ID );
   EXPECT_EQ( 3, rotor.labID );
   EXPECT_EQ( QString( "Rotor A" ), rotor.name );
   EXPECT_EQ( QString( "SN-6" ), rotor.serialNumber );
   ASSERT_EQ( 2, rotor.calibrations.size() );
   EXPECT_EQ( 11, rotor.calibrations[0].ID );
   EXPECT_EQ( QDate( 2026, 11, 14 ), rotor.calibrations[0].dateUpdated );
   EXPECT_DOUBLE_EQ( 0.25, rotor.calibrations[0].coeff1 );
   EXPECT_DOUBLE_EQ( -1.5, rotor.calibrations[0].coeff2 );
   EXPECT_DOUBLE_EQ( 0.5, rotor.calibrations[0].omega2t );
   EXPECT_EQ( 44, rotor.calibrations[0].calibrationExperimentID );
   EXPECT_FALSE( rotor.calibrations[0].isDummy );
   EXPECT_TRUE( rotor.calibrations[1].isDummy );
   EXPECT_EQ( 2, rotor.dependencies.calibrationCount );
   EXPECT_EQ( 1, rotor.dependencies.dummyCalibrationCount );
   EXPECT_EQ( -1, rotor.dependencies.experimentCount );
   EXPECT_STREQ( "cm/rpm", US_RotorView::coeff1Units );
   EXPECT_STREQ( "cm/rpm^2", US_RotorView::coeff2Units );
}

TEST_F( RotorView, ALabWithoutRotorsAndARotorWithoutCalibrationsAreEmptyNotErrors )
{
   {
      InSequence sequence;
      expectIds( { "get_lab_names" }, { "3", "4" } );
      expectLab( "3", "Empty Lab" );
      expectIds( { "get_rotor_names", "3" }, {} );
      expectLab( "4", "Lab" );
      expectIds( { "get_rotor_names", "4" }, { "6" } );
      expectRotor( "6", "Rotor A" );
      expectIds( { "get_rotor_calibration_profiles", "6" }, {} );
   }
   const US_RotorView::Result result = US_RotorView::read( &db, actor() );
   ASSERT_EQ( US_RotorView::Ok, result.status );
   ASSERT_EQ( 2, result.labs.size() );
   EXPECT_TRUE( result.labs[0].rotors.isEmpty() );
   ASSERT_EQ( 1, result.labs[1].rotors.size() );
   EXPECT_TRUE( result.labs[1].rotors[0].calibrations.isEmpty() );
   EXPECT_EQ( 0, result.labs[1].rotors[0].dependencies.calibrationCount );
}

TEST_F( RotorView, NoLabsIsAnEmptyListWhereTheWindowWarns )
{
   expectIds( { "get_lab_names" }, {} );
   const US_RotorView::Result result = US_RotorView::read( &db, actor() );
   EXPECT_EQ( US_RotorView::Ok, result.status );
   EXPECT_TRUE( result.labs.isEmpty() );
}

TEST_F( RotorView, OneLabByIdAndAMissingLabLooksLikeAnyOther )
{
   {
      InSequence sequence;
      expectIds( { "get_lab_names" }, { "3", "4" } );
      expectLab( "4", "Lab" );
      expectIds( { "get_rotor_names", "4" }, {} );
   }
   const US_RotorView::Result one = US_RotorView::read( &db, actor(), 4 );
   ASSERT_EQ( US_RotorView::Ok, one.status );
   ASSERT_EQ( 1, one.labs.size() );
   EXPECT_EQ( 4, one.labs[0].ID );
   ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );

   {
      InSequence sequence;
      expectIds( { "get_lab_names" }, { "3", "4" } );
   }
   const US_RotorView::Result missing = US_RotorView::read( &db, actor(), 99 );
   EXPECT_EQ( US_RotorView::NotFound, missing.status );
   EXPECT_TRUE( missing.labs.isEmpty() );
   EXPECT_FALSE( missing.message.contains( "99" ) );
}

TEST_F( RotorView, RotorsWithoutCalibrationsSkipThemAndReportNoCount )
{
   {
      InSequence sequence;
      expectIds( { "get_lab_names" }, { "3" } );
      expectLab( "3", "Lab" );
      expectIds( { "get_rotor_names", "3" }, { "6" } );
      expectRotor( "6", "Rotor A" );
   }
   const US_RotorView::Result result = US_RotorView::read( &db, actor(), 3, false );
   ASSERT_EQ( US_RotorView::Ok, result.status );
   ASSERT_EQ( 1, result.labs[0].rotors.size() );
   EXPECT_TRUE( result.labs[0].rotors[0].calibrations.isEmpty() );
   EXPECT_EQ( -1, result.labs[0].rotors[0].dependencies.calibrationCount );
}

TEST_F( RotorView, CalibrationsOfOneRotorFollowTheSameAccessRule )
{
   EXPECT_EQ( US_RotorView::Denied, US_RotorView::readCalibrations( &db, actor( 1 ), 6 ).status );
   {
      InSequence sequence;
      expectIds( { "get_rotor_calibration_profiles", "6" }, { "10" } );
      expectCalibration( "10", "Calibration 1", "report", "2026-11-14 10:00:00" );
   }
   const US_RotorView::CalibrationResult ok = US_RotorView::readCalibrations( &db, actor(), 6 );
   ASSERT_EQ( US_RotorView::Ok, ok.status );
   ASSERT_EQ( 1, ok.calibrations.size() );
   EXPECT_EQ( QString( "Calibration 1" ), ok.calibrations[0].label );
   ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );

   expectQuery( { "get_rotor_calibration_profiles", "6" }, IUS_DB2::DBERROR, false );
   const US_RotorView::CalibrationResult failed = US_RotorView::readCalibrations( &db, actor(), 6 );
   EXPECT_EQ( US_RotorView::ReadFailed, failed.status );
   EXPECT_TRUE( failed.calibrations.isEmpty() );
}

// Failures return nothing

TEST_F( RotorView, AFailureAtAnyStepReturnsNoData )
{
   for ( int step = 0; step < 6; ++step )
   {
      SCOPED_TRACE( step );
      {
         InSequence sequence;
         if ( step == 0 )
         {
            expectQuery( { "get_lab_names" }, IUS_DB2::DBERROR, false );
         }
         else
         {
            expectIds( { "get_lab_names" }, { "3" } );
            if ( step == 1 )
            {
               expectQuery( { "get_lab_info", "3" }, IUS_DB2::DBERROR, false );
            }
            else
            {
               expectLab( "3", "Lab" );
               if ( step == 2 )
               {
                  expectQuery( { "get_rotor_names", "3" }, IUS_DB2::DBERROR, false );
               }
               else
               {
                  expectIds( { "get_rotor_names", "3" }, { "6" } );
                  if ( step == 3 )
                  {
                     expectQuery( { "get_rotor_info", "6" }, IUS_DB2::OK, false );
                  }
                  else
                  {
                     expectRotor( "6", "Rotor A" );
                     if ( step == 4 )
                     {
                        expectQuery( { "get_rotor_calibration_profiles", "6" }, IUS_DB2::DBERROR, false );
                     }
                     else
                     {
                        expectIds( { "get_rotor_calibration_profiles", "6" }, { "10" } );
                        expectQuery( { "get_rotor_calibration_info", "10" }, IUS_DB2::OK, false );
                     }
                  }
               }
            }
         }
      }
      const US_RotorView::Result result = US_RotorView::read( &db, actor() );
      EXPECT_EQ( US_RotorView::ReadFailed, result.status );
      EXPECT_TRUE( result.labs.isEmpty() );
      ASSERT_TRUE( ::testing::Mock::VerifyAndClearExpectations( &db ) );
   }
}
} // namespace
