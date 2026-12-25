//! \file test_us_convertio_resave_live.cpp
// A convert save run in one transaction, against the real schema.
//
// US_ConvertGui saves the experiment, its raw data and its time state in one
// US_DB2Transaction and rolls it back on any failure.  These tests check what
// that depends on: that every procedure on the save path runs inside a client
// transaction, and that a re-save failing part way through rolls back to the
// stored run, including the raw-data delete at its start and the experiment
// delete writeRawDataToDB() runs on failure.
//
// They need a MariaDB server with the us3 schema and procedures loaded, and
// skip without one.  Set
//   US3_TEST_SCHEMA_DB_HOST            host or host:port
//   US3_TEST_SCHEMA_DB_NAME            the database holding the schema
//   US3_TEST_SCHEMA_DB_USER            a login with EXECUTE on it
//   US3_TEST_SCHEMA_DB_PASSWORD
//   US3_TEST_SCHEMA_DB_ADMIN_USER      a login that can seed and inspect it
//   US3_TEST_SCHEMA_DB_ADMIN_PASSWORD
// The tests replace person 7, lab and instrument 77, solution 31 and the run
// "resave-run".

#include <gtest/gtest.h>

#include "ius_db2.h"
#include "us_convert.h"
#include "us_convertio.h"
#include "us_db2.h"
#include "us_experiment.h"
#include "us_settings.h"
#include "us_util.h"

#include <QFile>
#include <QStringList>
#include <QTemporaryDir>

namespace
{
#ifndef NO_DB
const int         kPerson       = 7;
const char* const kPersonGuid   = "77777777-0000-4000-8000-000000000007";
const char* const kPassword     = "resave-pw";
const int         kSolution     = 31;
const int         kLab          = 77;
const char* const kSolutionGuid = "31313131-0000-4000-8000-000000000031";
const char* const kRunID        = "resave-run";

class ConvertResaveLive : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         host                    = qEnvironmentVariable( "US3_TEST_SCHEMA_DB_HOST" );
         name                    = qEnvironmentVariable( "US3_TEST_SCHEMA_DB_NAME" );
         const QString user      = qEnvironmentVariable( "US3_TEST_SCHEMA_DB_USER" );
         const QString password  = qEnvironmentVariable( "US3_TEST_SCHEMA_DB_PASSWORD" );
         const QString adminUser = qEnvironmentVariable( "US3_TEST_SCHEMA_DB_ADMIN_USER" );
         const QString adminPw   = qEnvironmentVariable( "US3_TEST_SCHEMA_DB_ADMIN_PASSWORD" );
         if ( host.isEmpty() || name.isEmpty() || user.isEmpty() || adminUser.isEmpty() )
         {
            GTEST_SKIP() << "US3_TEST_SCHEMA_DB_HOST, _NAME, _USER and _ADMIN_USER not set";
         }

         QString error;
         ASSERT_TRUE( admin.connect( host, name, adminUser, adminPw, error ) ) << error.toStdString();
         clean();
         exec( QString(
                  "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, userNamePAM ) "
                  "VALUES ( %1, '%2', 'Re', 'Save', 'resave@test', MD5('%3'), 1, 3, 'resave' )" )
                  .arg( kPerson )
                  .arg( kPersonGuid, kPassword ) );
         // Every raw record is on channel 1, normally loaded with the reference data.
         exec( "INSERT IGNORE INTO channel ( channelID ) VALUES ( 1 )" );
         exec( QString( "INSERT INTO lab ( labID, labGUID ) VALUES ( %1, '77777777-0000-4000-8000-0000000000cc' )" ).arg( kLab ) );
         exec( QString( "INSERT INTO instrument ( instrumentID, labID ) VALUES ( %1, %1 )" ).arg( kLab ) );
         exec( QString( "INSERT INTO permits ( personID, instrumentID ) VALUES ( %1, %2 )" ).arg( kPerson ).arg( kLab ) );
         exec( QString( "INSERT INTO solution ( solutionID, solutionGUID, description ) VALUES ( %1, '%2', 'resave' )" )
                  .arg( kSolution )
                  .arg( kSolutionGuid ) );
         exec( QString( "INSERT INTO solutionPerson ( solutionID, personID ) VALUES ( %1, %2 )" ).arg( kSolution ).arg( kPerson ) );

         ASSERT_TRUE( db.connectAuthenticated( host, name, user, password, kPersonGuid, kPassword, error ) ) << error.toStdString();
         US_Settings::set_us_inv_ID( kPerson );

         ASSERT_TRUE( dir.isValid() );
         path = dir.path() + "/";
         experiment.clear();
         experiment.invID               = kPerson;
         experiment.runID               = kRunID;
         experiment.label               = kRunID;
         experiment.comments            = "";
         experiment.project.projectGUID = "77777777-0000-4000-8000-0000000000aa";
         experiment.project.projectDesc = "resave project";
         experiment.expGUID             = "77777777-0000-4000-8000-0000000000bb";
         experiment.labID               = kLab;
         experiment.instrumentID        = kLab;
         experiment.operatorID          = kPerson;
         experiment.rotorID             = 1;
         experiment.calibrationID       = 1;
         experiment.expType             = "velocity";
         experiment.opticalSystem       = "RA";
         experiment.runTemp             = "20";
         US_SimulationParameters::SpeedProfile step;
         step.rotorspeed = 45000;
         steps << step;
         triples << triple( "1 / A / 280", "aaaaaaaa-0000-4000-8000-000000000001" )
                 << triple( "2 / A / 280", "aaaaaaaa-0000-4000-8000-000000000002" );
      }

      void TearDown() override
      {
         if ( admin.isConnected() )
         {
            clean();
         }
      }

      US_Convert::TripleInfo triple( const QString& desc, const QString& guid )
      {
         US_Convert::TripleInfo t;
         t.clear();
         t.tripleDesc            = desc;
         t.tripleFilename        = QString( "%1.RA.%2.auc" ).arg( kRunID, QString( desc ).remove( ' ' ).replace( '/', '.' ) );
         t.excluded              = false;
         t.centerpiece           = 1;
         t.solution.solutionGUID = kSolutionGuid;
         US_Util::uuid_parse( guid, (unsigned char*) t.tripleGUID );
         QFile f( path + t.tripleFilename );
         EXPECT_TRUE( f.open( QIODevice::WriteOnly ) );
         f.write( QByteArray( "auc data for " ) + desc.toLatin1() );
         return t;
      }

      void clean()
      {
         const QString experiments = QString( "SELECT experimentID FROM experiment WHERE runID = '%1'" ).arg( kRunID );
         admin.rawQuery( experiments );
         QStringList ids;
         while ( admin.next() )
         {
            ids << admin.value( 0 ).toString();
         }
         for ( const QString& id : ids )
         {
            for ( const char* table : { "rawData", "experimentSolutionChannel", "cell", "experimentPerson", "speedstep" } )
            {
               exec( QString( "DELETE FROM %1 WHERE experimentID = %2" ).arg( table, id ) );
            }
            exec( QString( "DELETE FROM experiment WHERE experimentID = %1" ).arg( id ) );
         }
         exec( QString( "DELETE FROM experimentRunReservation WHERE runID = '%1'" ).arg( kRunID ) );
         const QString project = "SELECT projectID FROM project WHERE projectGUID = '77777777-0000-4000-8000-0000000000aa'";
         exec( QString( "DELETE FROM projectPerson WHERE projectID IN ( %1 )" ).arg( project ) );
         exec( QString( "DELETE FROM project WHERE projectID IN ( SELECT * FROM ( %1 ) p )" ).arg( project ) );
         exec( QString( "DELETE FROM solutionPerson WHERE solutionID = %1" ).arg( kSolution ) );
         exec( QString( "DELETE FROM solution WHERE solutionID = %1" ).arg( kSolution ) );
         exec( QString( "DELETE FROM permits WHERE personID = %1" ).arg( kPerson ) );
         exec( QString( "DELETE FROM instrument WHERE instrumentID = %1" ).arg( kLab ) );
         exec( QString( "DELETE FROM lab WHERE labID = %1" ).arg( kLab ) );
         exec( QString( "DELETE FROM people WHERE personID = %1" ).arg( kPerson ) );
      }

      void exec( const QString& sql )
      {
         admin.rawQuery( sql );
         EXPECT_EQ( admin.lastServerErrno(), 0 ) << sql.toStdString() << ": " << admin.lastError().toStdString();
      }

      QString one( const QString& sql )
      {
         admin.rawQuery( sql );
         EXPECT_EQ( admin.lastServerErrno(), 0 ) << sql.toStdString() << ": " << admin.lastError().toStdString();
         return admin.next() ? admin.value( 0 ).toString() : QString();
      }

      //! The stored run: its experiment ID and each raw record's GUID, data and solution.
      QString stored()
      {
         QStringList parts( one( QString( "SELECT experimentID FROM experiment WHERE runID = '%1'" ).arg( kRunID ) ) );
         admin.rawQuery( QString( "SELECT r.rawDataGUID, MD5( r.data ), r.solutionID FROM rawData r JOIN experiment e "
                                  "ON e.experimentID = r.experimentID WHERE e.runID = '%1' ORDER BY r.rawDataGUID" )
                            .arg( kRunID ) );
         EXPECT_EQ( admin.lastServerErrno(), 0 ) << admin.lastError().toStdString();
         while ( admin.next() )
         {
            parts << admin.value( 0 ).toString() + "=" + admin.value( 1 ).toString() + "@" + admin.value( 2 ).toString();
         }
         return parts.join( ' ' );
      }

      int rawCount( const QString& run )
      {
         return run.split( ' ', Qt::SkipEmptyParts ).size() - 1;
      }

      //! First save of the run, committed.
      void saveOnce()
      {
         ASSERT_EQ( experiment.saveToDB( false, &db, steps ), IUS_DB2::OK ) << db.lastError().toStdString();
         const QString error = US_ConvertIO::writeRawDataToDB( experiment, triples, path, &db );
         ASSERT_TRUE( error.isEmpty() ) << error.toStdString();
      }

      QString                                        host, name, path;
      US_DB2                                         admin;
      US_DB2                                         db;
      QTemporaryDir                                  dir;
      US_Experiment                                  experiment;
      QVector<US_SimulationParameters::SpeedProfile> steps;
      QList<US_Convert::TripleInfo>                  triples;
};

TEST_F( ConvertResaveLive, AReSaveInATransactionReplacesTheRunWhenItSucceeds )
{
   ASSERT_NO_FATAL_FAILURE( saveOnce() );
   const QString before = stored();
   ASSERT_EQ( rawCount( before ), 2 ) << before.toStdString();

   QFile f( path + triples[1].tripleFilename );
   ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
   f.write( "changed auc data" );
   f.close();

   US_DB2Transaction transaction( &db );
   QString           error;
   ASSERT_TRUE( transaction.begin( error ) ) << error.toStdString();
   ASSERT_EQ( experiment.saveToDB( true, &db, steps ), IUS_DB2::OK ) << db.lastError().toStdString();
   const QString write = US_ConvertIO::writeRawDataToDB( experiment, triples, path, &db );
   ASSERT_TRUE( write.isEmpty() ) << write.toStdString();
   ASSERT_TRUE( transaction.commit( error ) ) << error.toStdString();

   const QString after = stored();
   EXPECT_EQ( rawCount( after ), 2 ) << after.toStdString();
   EXPECT_NE( after.toStdString(), before.toStdString() );
}

TEST_F( ConvertResaveLive, AFailedReSaveInATransactionLeavesTheStoredRun )
{
   ASSERT_NO_FATAL_FAILURE( saveOnce() );
   const QString before = stored();
   ASSERT_EQ( rawCount( before ), 2 ) << before.toStdString();

   // The second triple's file is gone, so its upload fails after the first
   // triple has been rewritten and writeRawDataToDB() deletes the experiment.
   ASSERT_TRUE( QFile::remove( path + triples[1].tripleFilename ) );

   US_DB2Transaction transaction( &db );
   QString           error;
   ASSERT_TRUE( transaction.begin( error ) ) << error.toStdString();
   ASSERT_EQ( experiment.saveToDB( true, &db, steps ), IUS_DB2::OK ) << db.lastError().toStdString();
   const QString write = US_ConvertIO::writeRawDataToDB( experiment, triples, path, &db );
   ASSERT_FALSE( write.isEmpty() );
   EXPECT_EQ( stored().toStdString(), before.toStdString() ) << "another connection saw the uncommitted re-save";
   ASSERT_TRUE( transaction.rollback( error ) ) << error.toStdString();

   EXPECT_EQ( stored().toStdString(), before.toStdString() );
}
#endif
} // namespace
