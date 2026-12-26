//! \file test_us_rotor_view_live.cpp
// US_RotorView against a disposable database that has the real US3 schema and
// procedures. It adds and removes its own rows.
//
// Set US3_TEST_ROTOR_VIEW_DB=1 to say the database may be written, and
//   US3_TEST_DB_HOST      host or host:port
//   US3_TEST_DB_NAME      the disposable database
//   US3_TEST_DB_USER      may insert into people, lab, rotor and rotorCalibration
//   US3_TEST_DB_PASSWORD
// US_DB2 connects over TLS, so the server needs TLS on.

#include <gtest/gtest.h>

#include "us_db2.h"
#include "us_rotor_view.h"

#include <QString>
#include <QStringList>

namespace
{
#ifndef NO_DB
struct Person
{
      QString guid;
      QString name;
      int     level;
      int     activated;
      int     enabled;
};

const QString       kPassword = "view-test-pw";

// Owner, another user, an administrator and the three refused kinds. No rotor record has an owner.
const QList<Person> kPeople{
   { "e0e00000-0000-0000-0000-000000000001", "owner", 2, 1, 1 },    { "e0e00000-0000-0000-0000-000000000002", "other", 2, 1, 1 },
   { "e0e00000-0000-0000-0000-000000000003", "admin", 4, 1, 1 },    { "e0e00000-0000-0000-0000-000000000004", "disabled", 3, 1, 0 },
   { "e0e00000-0000-0000-0000-000000000005", "inactive", 3, 0, 1 }, { "e0e00000-0000-0000-0000-000000000006", "level1", 1, 1, 1 }
};

class RotorViewLive : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         host     = qEnvironmentVariable( "US3_TEST_DB_HOST" );
         name     = qEnvironmentVariable( "US3_TEST_DB_NAME" );
         user     = qEnvironmentVariable( "US3_TEST_DB_USER" );
         password = qEnvironmentVariable( "US3_TEST_DB_PASSWORD" );
         if ( qEnvironmentVariableIntValue( "US3_TEST_ROTOR_VIEW_DB" ) != 1 || host.isEmpty() || name.isEmpty() || user.isEmpty() )
         {
            GTEST_SKIP() << "US3_TEST_ROTOR_VIEW_DB, US3_TEST_DB_HOST, _NAME and _USER not set";
         }
         QString error;
         ASSERT_TRUE( admin.connect( host, name, user, password, error ) ) << error.toStdString();
         admin.rawQuery( "SELECT COUNT(*) FROM information_schema.ROUTINES WHERE ROUTINE_SCHEMA = DATABASE() "
                         "AND ROUTINE_NAME IN ( 'get_rotor_info', 'check_user' )" );
         ASSERT_TRUE( admin.next() );
         if ( admin.value( 0 ).toInt() != 2 )
         {
            GTEST_SKIP() << "the US3 procedures are not installed in " << name.toStdString();
         }
         cleanup();
         for ( const Person& p : kPeople )
         {
            run( QString( "INSERT INTO people SET personGUID='%1', fname='%2', lname='Test', email='%2@rotor.test', "
                          "password=MD5('%3'), activated=%4, account_enabled=%5, userlevel=%6, gmpReviewerRole='NONE', "
                          "userNamePAM='rv-%2'" )
                    .arg( p.guid, p.name, kPassword )
                    .arg( p.activated )
                    .arg( p.enabled )
                    .arg( p.level ) );
         }
         run(
            "INSERT IGNORE INTO abstractRotor SET abstractRotorID=9001, abstractRotorGUID='e0e0a000-0000-0000-0000-000000000001', "
            "name='AN50', materialName='Titanium', numHoles=8, maxRPM=50000, magnetOffset=0, cellCenter=6.5, "
            "manufacturer='Beckman'" );
         run( "INSERT INTO lab SET labID=9001, labGUID='e0e01ab0-0000-0000-0000-000000000001', name='Zeta lab', building='B1', "
              "room='R1'" );
         run( "INSERT INTO lab SET labID=9002, labGUID='e0e01ab0-0000-0000-0000-000000000002', name='Alpha lab', building='B2', "
              "room='R2'" );
         run( "INSERT INTO lab SET labID=9003, labGUID='e0e01ab0-0000-0000-0000-000000000003', name='Empty lab', building='B3', "
              "room='R3'" );
         // Rotor 9003 loses its abstract rotor, as ON DELETE SET NULL can leave it.
         run( "INSERT INTO rotor SET rotorID=9001, abstractRotorID=9001, labID=9001, "
              "rotorGUID='e0e0a0b0-0000-0000-0000-000000000001', name='beta', serialNumber='SN1'" );
         run( "INSERT INTO rotor SET rotorID=9002, abstractRotorID=9001, labID=9001, "
              "rotorGUID='e0e0a0b0-0000-0000-0000-000000000002', name='Alpha', serialNumber='SN2'" );
         run( "INSERT INTO rotor SET rotorID=9003, abstractRotorID=9001, labID=9002, "
              "rotorGUID='e0e0a0b0-0000-0000-0000-000000000003', name='Gamma', serialNumber='SN3'" );
         run( "INSERT INTO rotorCalibration SET rotorCalibrationID=9001, rotorID=9001, "
              "rotorCalibrationGUID='e0e0ca10-0000-0000-0000-000000000001', "
              "label='Old', report='r1', coeff1=0.25, coeff2=-1.5, omega2_t=0.5, dateUpdated='2026-01-02 03:04:05', "
              "calibrationExperimentID=44" );
         run( "INSERT INTO rotorCalibration SET rotorCalibrationID=9002, rotorID=9001, "
              "rotorCalibrationGUID='e0e0ca10-0000-0000-0000-000000000002', "
              "label='New', report='r2', coeff1=0.125, coeff2=-2.5, omega2_t=1.5, dateUpdated='2026-11-14 10:00:00', "
              "calibrationExperimentID=45" );
         run(
            "INSERT INTO rotorCalibration SET rotorCalibrationID=9003, rotorID=9002, "
            "rotorCalibrationGUID='e0e0ca10-0000-0000-0000-000000000003', "
            "label='Dummy Calibration', report='This is a dummy calibration --- please replace.', coeff1=0, coeff2=0, omega2_t=0, "
            "dateUpdated='2026-02-03 00:00:00', calibrationExperimentID=-1" );
      }

      void TearDown() override
      {
         if ( admin.isConnected() )
         {
            cleanup();
         }
      }

      void run( const QString& sql )
      {
         admin.rawQuery( sql );
         ASSERT_TRUE( admin.lastError().isEmpty() ) << admin.lastError().toStdString() << " in " << sql.toStdString();
      }

      void cleanup()
      {
         admin.rawQuery( "DELETE FROM rotorCalibration WHERE rotorCalibrationID >= 9001" );
         admin.rawQuery( "DELETE FROM rotor WHERE rotorID >= 9001" );
         admin.rawQuery( "DELETE FROM lab WHERE labID >= 9001" );
         admin.rawQuery( "DELETE FROM abstractRotor WHERE abstractRotorID = 9001" );
         admin.rawQuery( "DELETE FROM people WHERE personGUID LIKE 'e0e00000-%'" );
      }

      // Connect as the person; false when the procedures refuse them.
      bool connectAs( const Person& p, US_DB2& db )
      {
         QString error;
         return db.connectAuthenticated( host, name, user, password, p.guid, kPassword, error );
      }

      static US_RotorView::Actor actorFor( const Person& p )
      {
         US_RotorView::Actor a;
         a.personGUID     = p.guid;
         a.userLevel      = p.level;
         a.activated      = p.activated == 1;
         a.accountEnabled = p.enabled == 1;
         return a;
      }

      // What the procedures let this person list, or -1 when refused.
      int proceduresLabCount( US_DB2& db )
      {
         db.query( QStringList( "get_lab_names" ) );
         if ( db.lastErrno() != US_DB2::OK )
         {
            return -1;
         }
         int count = 0;
         while ( db.next() )
         {
            ++count;
         }
         return count;
      }

      QString host, name, user, password;
      US_DB2  admin;
};

// The access check agrees with the procedures for every kind of person.
TEST_F( RotorViewLive, TheAccessCheckAgreesWithTheProceduresForEveryPerson )
{
   for ( const Person& p : kPeople )
   {
      SCOPED_TRACE( p.name.toStdString() );
      US_DB2     db;
      const bool connected = connectAs( p, db );
      const bool permitted = connected && proceduresLabCount( db ) >= 3;
      EXPECT_EQ( permitted, US_RotorView::mayView( actorFor( p ) ) );
      if ( connected )
      {
         const US_RotorView::Result result = US_RotorView::read( &db, actorFor( p ) );
         EXPECT_EQ( permitted ? US_RotorView::Ok : US_RotorView::Denied, result.status );
         EXPECT_EQ( permitted, !result.labs.isEmpty() );
      }
   }
}

// Every permitted person, owner, other and administrator alike, sees the same records; a request for any lab ID succeeds.
TEST_F( RotorViewLive, PermittedPeopleSeeTheSameRecordsByListAndByDirectId )
{
   US_DB2 db;
   ASSERT_TRUE( connectAs( kPeople[0], db ) );
   const US_RotorView::Result owner = US_RotorView::read( &db, actorFor( kPeople[0] ) );
   ASSERT_EQ( US_RotorView::Ok, owner.status );
   for ( int index : { 1, 2 } )
   {
      US_DB2 other;
      ASSERT_TRUE( connectAs( kPeople[index], other ) );
      const US_RotorView::Result seen = US_RotorView::read( &other, actorFor( kPeople[index] ) );
      ASSERT_EQ( owner.labs.size(), seen.labs.size() );
      for ( int i = 0; i < owner.labs.size(); ++i )
      {
         EXPECT_EQ( owner.labs[i].ID, seen.labs[i].ID );
         EXPECT_EQ( owner.labs[i].rotors.size(), seen.labs[i].rotors.size() );
      }
      EXPECT_EQ( US_RotorView::Ok, US_RotorView::read( &other, actorFor( kPeople[index] ), 9001 ).status );
   }
   EXPECT_EQ( US_RotorView::NotFound, US_RotorView::read( &db, actorFor( kPeople[0] ), 987654 ).status );
}

// The result equals what the window showed: lab order, rotor order and the calibration lines.
TEST_F( RotorViewLive, TheViewMatchesTheListsTheWindowBuilt )
{
   US_DB2 db;
   ASSERT_TRUE( connectAs( kPeople[0], db ) );
   const US_RotorView::Result result = US_RotorView::read( &db, actorFor( kPeople[0] ) );
   ASSERT_EQ( US_RotorView::Ok, result.status );

   // The previous window code, kept here as the reference.
   QStringList windowLabs;
   db.query( QStringList( "get_lab_names" ) );
   while ( db.next() )
   {
      windowLabs << db.value( 0 ).toString() + ": " + db.value( 1 ).toString();
   }
   QStringList viewLabs;
   for ( const US_RotorView::Lab& lab : result.labs )
   {
      viewLabs << QString::number( lab.ID ) + ": " + lab.name;
   }
   EXPECT_EQ( windowLabs, viewLabs );

   for ( const US_RotorView::Lab& lab : result.labs )
   {
      QStringList windowRotors;
      db.query( QStringList() << "get_rotor_names" << QString::number( lab.ID ) );
      while ( db.lastErrno() == US_DB2::OK && db.next() )
      {
         windowRotors << db.value( 0 ).toString() + ": " + db.value( 1 ).toString();
      }
      QStringList viewRotors;
      for ( const US_RotorView::Rotor& rotor : lab.rotors )
      {
         viewRotors << QString::number( rotor.ID ) + ": " + rotor.name;

         QStringList windowCalibrations;
         db.query( QStringList() << "get_rotor_calibration_profiles" << QString::number( rotor.ID ) );
         while ( db.lastErrno() == US_DB2::OK && db.next() )
         {
            const QStringList dateParts = db.value( 1 ).toString().split( " " );
            const QDate       date      = QDate::fromString( dateParts[0], "yyyy-MM-dd" );
            windowCalibrations << db.value( 0 ).toString() + ": " + db.value( 2 ).toString() + date.toString( " (d MMMM yyyy)" );
         }
         QStringList viewCalibrations;
         for ( const US_RotorView::Calibration& c : rotor.calibrations )
         {
            viewCalibrations << QString::number( c.ID ) + ": " + c.label + c.dateUpdated.toString( " (d MMMM yyyy)" );
         }
         EXPECT_EQ( windowCalibrations, viewCalibrations ) << rotor.name.toStdString();
      }
      EXPECT_EQ( windowRotors, viewRotors ) << lab.name.toStdString();
   }

   // Values and dependency information for the seeded rotor.
   const US_RotorView::Lab* zeta = nullptr;
   for ( const US_RotorView::Lab& lab : result.labs )
   {
      if ( lab.ID == 9001 )
      {
         zeta = &lab;
      }
   }
   ASSERT_NE( nullptr, zeta );
   ASSERT_EQ( 2, zeta->rotors.size() );
   EXPECT_EQ( QString( "Alpha" ), zeta->rotors[0].name ); // ordered by upper( name )
   EXPECT_TRUE( zeta->rotors[0].calibrations[0].isDummy );
   EXPECT_EQ( 1, zeta->rotors[0].dependencies.dummyCalibrationCount );
   const US_RotorView::Rotor& beta = zeta->rotors[1];
   ASSERT_EQ( 2, beta.calibrations.size() );
   EXPECT_EQ( 9002, beta.calibrations[0].ID ); // newest first
   EXPECT_EQ( QDate( 2026, 11, 14 ), beta.calibrations[0].dateUpdated );
   EXPECT_DOUBLE_EQ( 0.125, beta.calibrations[0].coeff1 );
   EXPECT_DOUBLE_EQ( -2.5, beta.calibrations[0].coeff2 );
   EXPECT_DOUBLE_EQ( 1.5, beta.calibrations[0].omega2t );
   EXPECT_EQ( 45, beta.calibrations[0].calibrationExperimentID );
   EXPECT_EQ( 2, beta.dependencies.calibrationCount );
   EXPECT_EQ( -1, beta.dependencies.experimentCount );
}

// Finding: a rotor whose abstract rotor is gone has no row in get_rotor_info, so a read of its lab fails.
TEST_F( RotorViewLive, ARotorWithoutAnAbstractRotorFailsItsWholeLab )
{
   run( "UPDATE rotor SET abstractRotorID = NULL WHERE rotorID = 9002" );
   US_DB2 db;
   ASSERT_TRUE( connectAs( kPeople[0], db ) );
   db.query( QStringList() << "get_rotor_names" << "9001" );
   ASSERT_EQ( US_DB2::OK, db.lastErrno() );
   int listed = 0;
   while ( db.next() )
   {
      ++listed;
   }
   EXPECT_EQ( 2, listed ); // the old window listed both rotors
   const US_RotorView::Result result = US_RotorView::read( &db, actorFor( kPeople[0] ), 9001 );
   EXPECT_EQ( US_RotorView::ReadFailed, result.status );
   EXPECT_TRUE( result.labs.isEmpty() );
}

// A person who is refused sees no records, so a refusal and a missing lab are not told apart by the data.
TEST_F( RotorViewLive, ARefusedPersonGetsNoRecordsAndNoRecordContents )
{
   US_DB2 db;
   ASSERT_TRUE( connectAs( kPeople[0], db ) );
   const US_RotorView::Result refused = US_RotorView::read( &db, actorFor( kPeople[5] ), 9001 );
   EXPECT_EQ( US_RotorView::Denied, refused.status );
   EXPECT_TRUE( refused.labs.isEmpty() );
   EXPECT_FALSE( refused.message.contains( "Zeta" ) );
}
#endif
} // namespace
