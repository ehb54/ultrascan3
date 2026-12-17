//! \file test_us_data_access_live.cpp
// US_DataAccess rules against a disposable database that has the real US3
// procedures. It adds and removes its own rows (IDs from 9000, people by GUID).
//
// Set US3_TEST_DATA_ACCESS_DB=1 to say the database may be written, and
//   US3_TEST_DB_HOST      host or host:port
//   US3_TEST_DB_NAME      the disposable database
//   US3_TEST_DB_USER      may insert into people, experiment, rawData, editedData, model and noise
//   US3_TEST_DB_PASSWORD
// US_DB2 connects over TLS, so the server needs TLS on.

#include <gtest/gtest.h>

#include "us_data_access.h"
#include "us_data_download.h"
#include "us_db2.h"

#include <QDir>
#include <QString>
#include <QTemporaryDir>

namespace
{
#ifndef NO_DB
struct Person
{
      QString guid;
      QString name;
      int     id;
      int     level;
};

const QString       kPassword = "access-test-pw";

// Owner of every seeded record, another investigator and an administrator
const QList<Person> kPeople{ { "e1e10000-0000-0000-0000-000000000001", "owner", 9701, 2 },
                             { "e1e10000-0000-0000-0000-000000000002", "other", 9702, 2 },
                             { "e1e10000-0000-0000-0000-000000000003", "admin", 9703, 3 } };

enum Kind
{
   Experiment,
   Edit,
   Model,
   Noise
};

struct Record
{
      Kind    kind;
      QString what;
      int     id;
};

// Seeded records: edit 1 is the open placeholder, the others are owned by "owner".
const QList<Record> kRecords{ { Experiment, "experiment", 9201 },
                              { Edit, "edit", 9401 },
                              { Edit, "placeholder edit", 1 },
                              { Model, "model", 9501 },
                              { Noise, "noise", 9601 } };

// Records that do not exist, or whose chain is broken: the procedures refuse every person.
const QList<Record> kMissing{ { Experiment, "missing experiment", 987601 },
                              { Edit, "missing edit", 987602 },
                              { Edit, "edit without raw data", 9402 },
                              { Model, "missing model", 987603 },
                              { Noise, "missing noise", 987604 } };

class DataAccessLive : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         host     = qEnvironmentVariable( "US3_TEST_DB_HOST" );
         name     = qEnvironmentVariable( "US3_TEST_DB_NAME" );
         user     = qEnvironmentVariable( "US3_TEST_DB_USER" );
         password = qEnvironmentVariable( "US3_TEST_DB_PASSWORD" );
         if ( qEnvironmentVariableIntValue( "US3_TEST_DATA_ACCESS_DB" ) != 1 || host.isEmpty() || name.isEmpty() || user.isEmpty() )
         {
            GTEST_SKIP() << "US3_TEST_DATA_ACCESS_DB, US3_TEST_DB_HOST, _NAME and _USER not set";
         }
         QString error;
         ASSERT_TRUE( admin.connect( host, name, user, password, error ) ) << error.toStdString();
         admin.rawQuery( "SELECT COUNT(*) FROM information_schema.ROUTINES WHERE ROUTINE_SCHEMA = DATABASE() "
                         "AND ROUTINE_NAME IN ( 'verify_experiment_permission', 'verify_editData_permission', "
                         "'verify_model_permission', 'verify_noise_permission' )" );
         ASSERT_TRUE( admin.next() );
         if ( admin.value( 0 ).toInt() != 4 )
         {
            GTEST_SKIP() << "the US3 procedures are not installed in " << name.toStdString();
         }
         cleanup();
         run( "SET FOREIGN_KEY_CHECKS = 0" );
         for ( const Person& p : kPeople )
         {
            run( QString( "INSERT INTO people SET personID=%1, personGUID='%2', fname='%3', lname='Test', "
                          "email='%3@access.test', password=MD5('%4'), activated=1, account_enabled=1, userlevel=%5, "
                          "gmpReviewerRole='NONE', userNamePAM='da-%3'" )
                    .arg( p.id )
                    .arg( p.guid, p.name, kPassword )
                    .arg( p.level ) );
         }
         run( "INSERT INTO experiment SET experimentID=9201, runID='access-run', instrumentID=1, dateBegin='2026-01-01', "
              "experimentGUID='e1e1e000-0000-0000-0000-000000009201'" );
         run( "INSERT INTO experimentPerson SET experimentID=9201, personID=9701" );
         run( "INSERT INTO rawData SET rawDataID=9301, rawDataGUID='e1e1ea00-0000-0000-0000-000000009301', "
              "experimentID=9201, solutionID=1, channelID=1" );
         run( "INSERT INTO editedData SET editedDataID=9401, rawDataID=9301, editGUID='e1e1eb00-0000-0000-0000-000000009401', "
              "label='edit', filename='edit.xml', data='<edit/>'" );
         // Edit 9402 points at a raw record that does not exist
         run( "INSERT INTO editedData SET editedDataID=9402, rawDataID=987699, editGUID='e1e1eb00-0000-0000-0000-000000009402', "
              "label='orphan', filename='orphan.xml', data='<edit/>'" );
         run( "INSERT INTO model SET modelID=9501, editedDataID=9401, modelGUID='e1e1ec00-0000-0000-0000-000000009501', "
              "description='model', xml='<model/>'" );
         run( "INSERT INTO modelPerson SET modelID=9501, personID=9701" );
         run( "INSERT INTO noise SET noiseID=9601, noiseGUID='e1e1ed00-0000-0000-0000-000000009601', editedDataID=9401, "
              "modelID=9501, modelGUID='e1e1ec00-0000-0000-0000-000000009501', noiseType='ti_noise', description='noise', "
              "xml='<noise/>'" );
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
         admin.rawQuery( "SET FOREIGN_KEY_CHECKS = 0" );
         admin.rawQuery( "DELETE FROM noise WHERE noiseID >= 9000 AND noiseID < 10000" );
         admin.rawQuery( "DELETE FROM modelPerson WHERE modelID >= 9000 AND modelID < 10000" );
         admin.rawQuery( "DELETE FROM model WHERE modelID >= 9000 AND modelID < 10000" );
         admin.rawQuery( "DELETE FROM editedData WHERE editedDataID >= 9000 AND editedDataID < 10000" );
         admin.rawQuery( "DELETE FROM rawData WHERE rawDataID >= 9000 AND rawDataID < 10000" );
         admin.rawQuery( "DELETE FROM experimentPerson WHERE experimentID >= 9000 AND experimentID < 10000" );
         admin.rawQuery( "DELETE FROM experiment WHERE experimentID >= 9000 AND experimentID < 10000" );
         admin.rawQuery( "DELETE FROM people WHERE personGUID LIKE 'e1e10000-%'" );
         admin.rawQuery( "SET FOREIGN_KEY_CHECKS = 1" );
      }

      static US_DataAccess::Actor actorFor( const Person& p )
      {
         US_DataAccess::Actor a;
         a.personID  = p.id;
         a.userLevel = p.level;
         a.verified  = true;
         return a;
      }

      // The procedure's verdict: true when it answers OK for this person and record.
      bool procedureAllows( const Person& p, const Record& r )
      {
         static const char* const functions[] = {
            "verify_experiment_permission", "verify_editData_permission", "verify_model_permission", "verify_noise_permission"
         };
         admin.rawQuery( QString( "SELECT %1( '%2', '%3', %4 )" ).arg( functions[r.kind], p.guid, kPassword ).arg( r.id ) );
         return admin.next() && admin.value( 0 ).toInt() == IUS_DB2::OK;
      }

      // The owner IDs the procedures consult for this record.
      QList<int> owners( const Record& r )
      {
         QString sql;
         switch ( r.kind )
         {
            case Experiment:
               sql = QString( "SELECT personID FROM experimentPerson WHERE experimentID = %1" ).arg( r.id );
               break;
            case Edit:
               sql = QString( "SELECT ep.personID FROM editedData e JOIN rawData r ON r.rawDataID = e.rawDataID "
                              "JOIN experimentPerson ep ON ep.experimentID = r.experimentID WHERE e.editedDataID = %1" )
                        .arg( r.id );
               break;
            case Model:
               sql = QString( "SELECT personID FROM modelPerson WHERE modelID = %1" ).arg( r.id );
               break;
            case Noise:
               sql = QString( "SELECT mp.personID FROM noise n JOIN modelPerson mp ON mp.modelID = n.modelID "
                              "WHERE n.noiseID = %1" )
                        .arg( r.id );
               break;
         }
         QList<int> ids;
         admin.rawQuery( sql );
         while ( admin.next() )
         {
            ids << admin.value( 0 ).toInt();
         }
         return ids;
      }

      // The client rule under test, for one record.
      bool clientAllows( const Person& p, const Record& r )
      {
         const US_DataAccess::Actor actor = actorFor( p );
         const QList<int>           ids   = owners( r );
         switch ( r.kind )
         {
            case Experiment:
               return US_DataAccess::mayReadExperiment( actor, r.id, ids );
            case Edit:
               return US_DataAccess::mayReadEdit( actor, r.id, 9201, ids );
            case Model:
            case Noise:
               return US_DataAccess::mayReadModel( actor, ids );
         }
         return false;
      }

      QString host, name, user, password;
      US_DB2  admin;
};

// The copied rules give the procedures' verdict for owner, other investigator and administrator.
TEST_F( DataAccessLive, TheRulesAgreeWithTheProceduresForEveryPersonAndRecord )
{
   int compared = 0;
   for ( const Person& p : kPeople )
   {
      for ( const Record& r : kRecords )
      {
         SCOPED_TRACE( ( p.name + " on " + r.what ).toStdString() );
         EXPECT_EQ( procedureAllows( p, r ), clientAllows( p, r ) );
         ++compared;
      }
   }
   EXPECT_EQ( kPeople.size() * kRecords.size(), compared );
}

// The owner and the administrator read; the other investigator does not, except for the placeholder edit.
TEST_F( DataAccessLive, TheProceduresGiveTheVerdictsTheRulesAssume )
{
   for ( const Record& r : kRecords )
   {
      SCOPED_TRACE( r.what.toStdString() );
      EXPECT_TRUE( procedureAllows( kPeople[0], r ) );
      EXPECT_TRUE( procedureAllows( kPeople[2], r ) );
      EXPECT_EQ( r.id == 1, procedureAllows( kPeople[1], r ) );
   }
}

// A missing record or a broken chain is refused for everyone, administrator included; the download refuses it too.
TEST_F( DataAccessLive, AMissingRecordIsRefusedByTheProceduresAndTheDownload )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );
   for ( const Person& p : kPeople )
   {
      US_DB2  db;
      QString error;
      ASSERT_TRUE( db.connectAuthenticated( host, name, user, password, p.guid, kPassword, error ) ) << error.toStdString();
      for ( const Record& r : kMissing )
      {
         SCOPED_TRACE( ( p.name + " on " + r.what ).toStdString() );
         EXPECT_FALSE( procedureAllows( p, r ) );
         if ( r.kind != Experiment )
         {
            US_DataDownload::Item item;
            item.recType  = r.kind == Edit    ? US_DataInventory::Edit
                            : r.kind == Model ? US_DataInventory::Model
                                              : US_DataInventory::Noise;
            item.recordID = r.id;
            item.destPath = dir.filePath( "missing.out" );
            QString message;
            EXPECT_FALSE( US_DataDownload::fetch( &db, actorFor( p ), item, message ) );
            EXPECT_FALSE( QFile::exists( item.destPath ) );
         }
      }
   }
}

// The download lets through whoever the procedures allow: owner and administrator read, the other investigator does not.
TEST_F( DataAccessLive, TheDownloadFollowsTheProceduresForEditAndModel )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );
   for ( const Person& p : kPeople )
   {
      US_DB2  db;
      QString error;
      ASSERT_TRUE( db.connectAuthenticated( host, name, user, password, p.guid, kPassword, error ) ) << error.toStdString();
      for ( const Record& r : kRecords )
      {
         if ( ( r.kind != Edit && r.kind != Model ) || r.id == 1 )
         {
            continue;
         }
         SCOPED_TRACE( ( p.name + " on " + r.what ).toStdString() );
         US_DataDownload::Item item;
         item.recType  = r.kind == Edit ? US_DataInventory::Edit : US_DataInventory::Model;
         item.recordID = r.id;
         item.destPath = dir.filePath( QString( "%1-%2-%3.out" ).arg( p.name ).arg( r.kind ).arg( r.id ) );
         QString    message;
         const bool fetched = US_DataDownload::fetch( &db, actorFor( p ), item, message );
         EXPECT_EQ( procedureAllows( p, r ), fetched ) << message.toStdString();
         EXPECT_EQ( fetched, QFile::exists( item.destPath ) );
      }
   }
}
#endif
} // namespace

#ifdef NO_DB
TEST( DataAccessLive, NeedsADatabaseBuild )
{
   GTEST_SKIP() << "built without database support";
}
#endif
