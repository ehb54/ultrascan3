//! \file test_us_data_delete_live.cpp
// The desktop data deletes through the real US_DB2 builder, against a scratch database.
//
// It needs a MariaDB server with TLS and the us3_sql checkout that holds the delete procedures; it skips without them.
//   US3_TEST_DB_HOST           host:port
//   US3_TEST_DB_ROOT_PASSWORD  root password; root creates and drops a uniquely named scratch database
//   US3_TEST_SQL_DIR           the us3_sql directory (us3.sql, us3_procedures.sql, ...)
//   US3_TEST_MYSQL             the mysql client command (default: mysql)

#include <gtest/gtest.h>

#include "support/scratch_db_fixture.h"

#include "us_db2.h"
#include "us_data_delete.h"
#include "us_settings.h"

#include <QDir>
#include <QProcess>
#include <QUuid>

namespace
{
#ifndef NO_DB
const QString kPersonGuid = "00000000-0000-4000-8000-000000000002";
const QString kPersonPw   = "analyst-pw";
const QString kOtherGuid  = "00000000-0000-4000-8000-000000000003";

class UsDataDeleteLive : public ScratchDbFixture
{
   protected:
      QString prefix() const override { return "us3_ddel_"; }

      void seed() override
      {
         ASSERT_TRUE( run( dbName,
            "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, userNamePAM ) "
            "VALUES ( 2, '" + kPersonGuid + "', 'a', 'b', 'a@example.org', MD5( '" + kPersonPw + "' ), 1, 2, 'NONE', 'a' );"
            "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, gmpReviewerRole, userNamePAM ) "
            "VALUES ( 3, '" + kOtherGuid + "', 'c', 'd', 'c@example.org', MD5( '" + kPersonPw + "' ), 1, 2, 'NONE', 'c' )" ) );

         ASSERT_TRUE( run( dbName, seedSql() ) );
      }

      void connect() override
      {
         QString error;
         ASSERT_TRUE( db.connectAuthenticated( host, dbName, "root", rootPw, kPersonGuid, kPersonPw, error ) ) << error.toStdString();
      }

      //! Two runs of Alice: RUNA with raw 101 and 102 (edits 201, 203; models 301, 302), RUNG named by an autoflow row
      static QString seedSql()
      {
         return
            "SET FOREIGN_KEY_CHECKS = 0;"
            "INSERT INTO experiment ( experimentID, runID, instrumentID, dateBegin ) VALUES ( 10, 'RUNA', 1, '2026-01-01' ), ( 30, 'RUNG', 1, '2026-01-01' );"
            "INSERT INTO experimentPerson ( experimentID, personID ) VALUES ( 10, 2 ), ( 30, 2 );"
            "INSERT INTO rawData ( rawDataID, rawDataGUID, experimentID, solutionID, channelID ) VALUES "
            "( 101, UUID(), 10, 1, 1 ), ( 102, UUID(), 10, 1, 1 ), ( 121, UUID(), 30, 1, 1 );"
            "INSERT INTO editedData ( editedDataID, rawDataID, editGUID ) VALUES ( 201, 101, UUID() ), ( 203, 102, UUID() ), ( 221, 121, UUID() );"
            "INSERT INTO model ( modelID, editedDataID, modelGUID ) VALUES ( 301, 201, UUID() ), ( 302, 203, UUID() ), ( 321, 221, UUID() );"
            "INSERT INTO modelPerson ( modelID, personID ) VALUES ( 301, 2 ), ( 302, 2 ), ( 321, 2 );"
            "INSERT INTO autoflow ( ID, filename, runName ) VALUES ( 1, 'RUNG-extra', 'g' );"
            "SET FOREIGN_KEY_CHECKS = 1";
      }
};

TEST_F( UsDataDeleteLive, ACurrentServerOffersEveryOperation )
{
   const US_DataDelete::Capabilities caps = US_DataDelete::readCapabilities( &db );
   EXPECT_TRUE( caps.atomicDeletes );
   EXPECT_TRUE( caps.rawRecord );
   EXPECT_TRUE( caps.editChecked );
}

TEST_F( UsDataDeleteLive, ARawRecordDeleteTakesOneRecordAndItsEditsNotTheWholeRun )
{
   const US_DataDelete::Capabilities caps = US_DataDelete::readCapabilities( &db );
   const US_DataDelete::Report       rep  = US_DataDelete::deleteRawRecord( &db, 101, 10, caps );
   ASSERT_TRUE( rep.deleted ) << rep.text.toStdString();
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM rawData WHERE rawDataID = 101" ).toInt(), 0 );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM editedData WHERE rawDataID = 101" ).toInt(), 0 );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM model WHERE modelID = 301" ).toInt(), 0 );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM rawData WHERE rawDataID = 102" ).toInt(), 1 );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM model WHERE modelID = 302" ).toInt(), 1 );
}

TEST_F( UsDataDeleteLive, AServerWithoutTheNewEntriesDeletesTheWholeRunsRawData )
{
   for ( const char* name : { "delete_rawData_record", "delete_editedData_checked", "data_delete_capabilities" } )
   {
      ASSERT_TRUE( run( dbName, QString( "DROP PROCEDURE `%1`" ).arg( name ) ) );
   }
   const US_DataDelete::Capabilities caps = US_DataDelete::readCapabilities( &db );
   EXPECT_FALSE( caps.rawRecord );
   EXPECT_TRUE( US_DataDelete::rawDeleteRemovesWholeRun( caps ) );

   const US_DataDelete::Report rep = US_DataDelete::deleteRawRecord( &db, 101, 10, caps );
   ASSERT_TRUE( rep.deleted ) << rep.text.toStdString();
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM rawData WHERE experimentID = 10" ).toInt(), 0 );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM rawData WHERE experimentID = 30" ).toInt(), 1 );
}

TEST_F( UsDataDeleteLive, DataAGmpRunNeedsIsRefusedAndNothingChanges )
{
   const US_DataDelete::Capabilities caps = US_DataDelete::readCapabilities( &db );

   const US_DataDelete::Report edit = US_DataDelete::deleteEdit( &db, 221, caps );
   EXPECT_FALSE( edit.deleted );
   EXPECT_EQ( edit.status, US_DataDelete::DataInUse );
   EXPECT_TRUE( edit.text.contains( "GMP" ) ) << edit.text.toStdString();

   const US_DataDelete::Report raw = US_DataDelete::deleteRawRecord( &db, 121, 30, caps );
   EXPECT_EQ( raw.status, US_DataDelete::DataInUse );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM editedData WHERE editedDataID = 221" ).toInt(), 1 );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM rawData WHERE rawDataID = 121" ).toInt(), 1 );
}

TEST_F( UsDataDeleteLive, AFailureInTheMiddleOfAnExperimentDeleteLeavesEverythingInPlace )
{
   ASSERT_TRUE( run( dbName, "CREATE TRIGGER dd_stop BEFORE DELETE ON experiment FOR EACH ROW "
                             "SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = 'injected'" ) );
   QStringList q;
   q << "delete_experiment" << "10";
   const int status = db.statusQuery( q );
   EXPECT_NE( status, (int) IUS_DB2::OK );

   const US_DataDelete::Report rep = US_DataDelete::reportForFailedCall( &db, status, "experiment" );
   EXPECT_TRUE( rep.text.contains( "nothing was deleted" ) ) << rep.text.toStdString();
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM rawData WHERE experimentID = 10" ).toInt(), 2 );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM editedData WHERE editedDataID IN ( 201, 203 )" ).toInt(), 2 );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM model WHERE modelID IN ( 301, 302 )" ).toInt(), 2 );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM experimentPerson WHERE experimentID = 10" ).toInt(), 1 );
}

TEST_F( UsDataDeleteLive, ADeleteInsideACallersTransactionIsUndoneWithIt )
{
   QString error;
   ASSERT_TRUE( db.beginTransaction( error ) ) << error.toStdString();
   QStringList q;
   q << "delete_rawData" << "10";
   ASSERT_EQ( db.statusQuery( q ), (int) IUS_DB2::OK );
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM rawData WHERE experimentID = 10" ).toInt(), 0 );
   ASSERT_TRUE( db.rollbackTransaction( error ) ) << error.toStdString();
   EXPECT_EQ( scalar( "SELECT COUNT(*) FROM rawData WHERE experimentID = 10" ).toInt(), 2 );
}
#endif
} // namespace
