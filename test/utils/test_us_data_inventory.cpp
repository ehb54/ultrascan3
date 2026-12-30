//! \file test_us_data_inventory.cpp
#include "qt_test_base.h"
#include "support/fake_lims_db.h"
#include "us_data_inventory.h"

namespace
{
typedef US_DataAccess::Actor     Actor;
typedef US_DataInventory::Record Record;
typedef FakeLimsDb::Result       Result;

const QString                    kExpGuid   = "11111111-1111-1111-1111-111111111111";
const QString                    kRawGuid1  = "22222222-2222-2222-2222-222222222221";
const QString                    kRawGuid2  = "22222222-2222-2222-2222-222222222222";
const QString                    kEditGuid  = "33333333-3333-3333-3333-333333333333";
const QString                    kModelGuid = "44444444-4444-4444-4444-444444444444";
const QString                    kNoiseGuid = "55555555-5555-5555-5555-555555555555";

Actor                            person( int id, int level, bool verified = true )
{
   Actor a;
   a.personID  = id;
   a.userLevel = level;
   a.verified  = verified;
   return a;
}

QVariantList row( const QVariantList& values )
{
   return values;
}

// One run "runA" of person 7: two raws, one edit and model of the first, one noise of the model.
void loadRun( FakeLimsDb& db )
{
   db.procedures["get_experiment_desc"] = []( const QStringList& )
   {
      Result r;
      r.rows << row( { 40, "runA", "velocity" } ) << row( { 41, "runB", "velocity" } );
      return r;
   };
   db.procedures["get_experiment_info_by_runID"] = []( const QStringList& a )
   {
      Result r;
      if ( a.value( 1 ) == "runA" )
      {
         r.rows << row( { 0, 40, kExpGuid } );
      }
      else
      {
         r.status = IUS_DB2::NOROWS;
      }
      return r;
   };
   db.procedures["get_rawDataIDs"] = []( const QStringList& )
   {
      Result r;
      r.rows << row( { 100, "runA.RI.1.A.260", "runA.RI.1.A.260.auc" } )
             << row( { 101, "runA.RI.1.A.280", "runA.RI.1.A.280.auc" } );
      return r;
   };
   db.procedures["get_rawData"] = []( const QStringList& a )
   {
      Result r;
      bool   first = a.value( 1 ) == "100";
      r.rows << row( { first ? kRawGuid1 : kRawGuid2,
                       first ? "runA.RI.1.A.260" : "runA.RI.1.A.280",
                       first ? "runA.RI.1.A.260.auc" : "runA.RI.1.A.280.auc",
                       "raw comment",
                       40,
                       9,
                       1,
                       "2026-01-02T03:04:05",
                       "cksumraw",
                       1000 } );
      return r;
   };
   db.procedures["get_editedDataIDs"] = []( const QStringList& a )
   {
      Result r;
      if ( a.value( 1 ) == "100" )
      {
         r.rows << row( { 200, "edit1", "runA.e1.RI.1.A.260.xml" } );
      }
      else
      {
         r.status = IUS_DB2::NOROWS;
      }
      return r;
   };
   db.procedures["get_editedData"] = []( const QStringList& )
   {
      Result r;
      r.rows << row(
         { 100, kEditGuid, "edit1", "runA.e1.RI.1.A.260.xml", "edit comment", "2026-01-03T03:04:05", "cksumedit", 500 } );
      return r;
   };
   db.procedures["get_model_desc_by_editID"] = []( const QStringList& )
   {
      Result r;
      r.rows << row( { 300,
                       kModelGuid,
                       "runA.e1.RI.1.A.260.2DSA_IT_i01.model",
                       0,
                       0,
                       kEditGuid,
                       200,
                       "2026-01-04T03:04:05",
                       "cksummodel",
                       2000 } );
      return r;
   };
   db.procedures["get_noise_desc_by_editID"] = []( const QStringList& )
   {
      Result r;
      r.rows << row( { 400,
                       kNoiseGuid,
                       200,
                       300,
                       "ti_noise",
                       kModelGuid,
                       "2026-01-05T03:04:05",
                       "cksumnoise",
                       300,
                       "runA.e1.RI.1.A.260.2DSA_IT_i01.ti_noise" } );
      return r;
   };
}

// The same data through the bulk procedures used when no run is chosen.
void loadBulk( FakeLimsDb& db )
{
   db.counts["count_rawData"]      = 2;
   db.counts["count_editedData"]   = 1;
   db.counts["count_models"]       = 1;
   db.counts["count_noise"]        = 1;
   db.procedures["all_rawDataIDs"] = []( const QStringList& )
   {
      Result r;
      r.rows << row( { 100,
                       "runA.RI.1.A.260",
                       "runA.RI.1.A.260.auc",
                       40,
                       9,
                       "2026-01-02T03:04:05",
                       "cksumraw",
                       1000,
                       7,
                       kRawGuid1,
                       "raw comment",
                       kExpGuid } )
             << row( { 101,
                       "runA.RI.1.A.280",
                       "runA.RI.1.A.280.auc",
                       40,
                       9,
                       "2026-01-02T03:04:05",
                       "cksumraw",
                       1000,
                       7,
                       kRawGuid2,
                       "raw comment",
                       kExpGuid } );
      return r;
   };
   db.procedures["all_editedDataIDs"] = []( const QStringList& )
   {
      Result r;
      r.rows << row( { 200, "edit1", "runA.e1.RI.1.A.260.xml", 100, 40, "2026-01-03T03:04:05", "cksumedit", 500, 7, kEditGuid } );
      return r;
   };
   db.procedures["get_model_desc"] = db.procedures["get_model_desc_by_editID"];
   db.procedures["get_noise_desc"] = db.procedures["get_noise_desc_by_editID"];
}

QVector<Record> scanRun( FakeLimsDb& db, const QString& run, const QString& triple = "ALL" )
{
   QVector<Record> out;
   QString         error;
   EXPECT_TRUE( US_DataInventory::scan( &db, person( 7, 2 ), 7, run, triple, out, error ) ) << error.toStdString();
   return out;
}

QVector<Record> ofType( const QVector<Record>& all, int type )
{
   QVector<Record> r;
   for ( const Record& rec : all )
   {
      if ( rec.recType == type )
      {
         r << rec;
      }
   }
   return r;
}
}

class US_DataInventoryTest : public QtTestBase
{
};

TEST_F( US_DataInventoryTest, RunFilterReadsTheRawEditModelNoiseHierarchy )
{
   FakeLimsDb db;
   loadRun( db );
   QVector<Record> out = scanRun( db, "runA" );

   ASSERT_EQ( 5, out.size() );
   ASSERT_EQ( 2, ofType( out, 1 ).size() );
   Record raw   = ofType( out, 1 ).first();
   Record edit  = ofType( out, 2 ).first();
   Record model = ofType( out, 3 ).first();
   Record noise = ofType( out, 4 ).first();

   EXPECT_EQ( 100, raw.recordID );
   EXPECT_EQ( 40, raw.parentID );
   EXPECT_EQ( kRawGuid1, raw.dataGUID );
   EXPECT_EQ( kExpGuid, raw.parentGUID );
   EXPECT_EQ( "cksumraw 1000", raw.contents );
   EXPECT_EQ( "raw comment", raw.description );

   EXPECT_EQ( 200, edit.recordID );
   EXPECT_EQ( 100, edit.parentID );
   EXPECT_EQ( kRawGuid1, edit.parentGUID );
   EXPECT_EQ( "RI", edit.subType );
   EXPECT_EQ( "edit comment", edit.description );
   EXPECT_EQ( "runA.e1.RI.1.A.260.xml", edit.filename );

   EXPECT_EQ( 300, model.recordID );
   EXPECT_EQ( 200, model.parentID );
   EXPECT_EQ( kEditGuid, model.parentGUID );
   EXPECT_EQ( "i01", model.subType );

   EXPECT_EQ( 400, noise.recordID );
   EXPECT_EQ( 300, noise.parentID );
   EXPECT_EQ( kModelGuid, noise.parentGUID );
   EXPECT_EQ( "TI", noise.subType );
}

TEST_F( US_DataInventoryTest, TripleFilterKeepsOnlyThatTriplesRaw )
{
   FakeLimsDb db;
   loadRun( db );
   QVector<Record> out = scanRun( db, "runA", "1.A.280" );

   EXPECT_EQ( 1, ofType( out, 1 ).size() );
   EXPECT_EQ( 101, ofType( out, 1 ).first().recordID );
   EXPECT_EQ( 0, ofType( out, 2 ).size() );
}

TEST_F( US_DataInventoryTest, UnknownRunGivesAnEmptyInventory )
{
   FakeLimsDb db;
   loadRun( db );
   QVector<Record> out = scanRun( db, "nosuchrun" );

   EXPECT_TRUE( out.isEmpty() );
}

TEST_F( US_DataInventoryTest, AllRunsUseTheBulkProceduresAndReadTheSameHierarchy )
{
   FakeLimsDb db;
   loadRun( db );
   loadBulk( db );
   QVector<Record> out = scanRun( db, "" );

   EXPECT_EQ( 5, out.size() );
   EXPECT_EQ( 1, db.callCount( "all_rawDataIDs" ) );
   EXPECT_EQ( 0, db.callCount( "get_rawData" ) );
   EXPECT_EQ( 300, ofType( out, 3 ).first().recordID );
   EXPECT_EQ( 200, ofType( out, 3 ).first().parentID );
}

// Finding: the bulk path lists an edit by its file name; the per-run path by its comment.
TEST_F( US_DataInventoryTest, BulkAndPerRunScansDescribeAnEditDifferently )
{
   FakeLimsDb db;
   loadRun( db );
   loadBulk( db );

   EXPECT_EQ( "edit comment", ofType( scanRun( db, "runA" ), 2 ).first().description );
   EXPECT_EQ( "runA.e1.RI", ofType( scanRun( db, "" ), 2 ).first().description );
}

TEST_F( US_DataInventoryTest, RefusedInvestigatorReadsNothing )
{
   FakeLimsDb db;
   loadRun( db );
   QVector<Record> out;
   QString         error;

   EXPECT_FALSE( US_DataInventory::scan( &db, person( 8, 2 ), 7, "runA", "ALL", out, error ) );
   EXPECT_TRUE( out.isEmpty() );
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_TRUE( db.calls.isEmpty() );
}

TEST_F( US_DataInventoryTest, UnverifiedAccountReadsNothing )
{
   FakeLimsDb db;
   loadRun( db );
   QVector<Record> out;
   QString         error;

   EXPECT_FALSE( US_DataInventory::scan( &db, person( 7, 2, false ), 7, "runA", "ALL", out, error ) );
   EXPECT_TRUE( db.calls.isEmpty() );
}

TEST_F( US_DataInventoryTest, AdministratorReadsAnotherInvestigator )
{
   FakeLimsDb db;
   loadRun( db );
   QVector<Record> out;
   QString         error;

   EXPECT_TRUE( US_DataInventory::scan( &db, person( 1, 3 ), 7, "runA", "ALL", out, error ) );
   EXPECT_EQ( 5, out.size() );
   EXPECT_EQ( "7", db.calls.first().last() );
}

TEST_F( US_DataInventoryTest, MissingConnectionIsAnError )
{
   QVector<Record> out;
   QString         error;

   EXPECT_FALSE( US_DataInventory::scan( nullptr, person( 7, 2 ), 7, "runA", "ALL", out, error ) );
   EXPECT_FALSE( error.isEmpty() );
}

TEST_F( US_DataInventoryTest, FailedReadReturnsNoRecordsAndNoContents )
{
   FakeLimsDb db;
   loadRun( db );
   db.procedures["get_editedData"] = []( const QStringList& )
   {
      Result r;
      r.status = IUS_DB2::NOTPERMITTED;
      return r;
   };
   QVector<Record> out;
   QString         error;

   EXPECT_FALSE( US_DataInventory::scan( &db, person( 7, 2 ), 7, "runA", "ALL", out, error ) );
   EXPECT_TRUE( out.isEmpty() );
   EXPECT_TRUE( error.contains( QString::number( IUS_DB2::NOTPERMITTED ) ) );
   EXPECT_FALSE( error.contains( "runA" ) );
   EXPECT_FALSE( error.contains( "edit" ) );
}

TEST_F( US_DataInventoryTest, ProgressEndsAtItsMaximum )
{
   FakeLimsDb db;
   loadRun( db );
   int                        lastMax = -1;
   int                        lastVal = -1;
   US_DataInventory::Progress progress;
   progress.step = [&]( int m, int v )
   {
      lastMax = m;
      lastVal = v;
   };
   QVector<Record> out;
   QString         error;

   ASSERT_TRUE( US_DataInventory::scan( &db, person( 7, 2 ), 7, "runA", "ALL", out, error, progress ) );
   EXPECT_GT( lastMax, 0 );
   EXPECT_EQ( lastMax, lastVal );
}

TEST_F( US_DataInventoryTest, RunIDsAreDistinctAndRefusedForAnotherInvestigator )
{
   FakeLimsDb db;
   loadRun( db );
   QStringList runs;
   QString     error;

   EXPECT_TRUE( US_DataInventory::runIDs( &db, person( 7, 2 ), 7, runs, error ) );
   EXPECT_EQ( QStringList( { "runA", "runB" } ), runs );

   db.calls.clear();
   EXPECT_FALSE( US_DataInventory::runIDs( &db, person( 8, 2 ), 7, runs, error ) );
   EXPECT_TRUE( runs.isEmpty() );
   EXPECT_TRUE( db.calls.isEmpty() );
}

TEST_F( US_DataInventoryTest, TriplesOfARunAreSortedAndDistinct )
{
   FakeLimsDb db;
   loadRun( db );
   QStringList triples;
   QString     error;

   EXPECT_TRUE( US_DataInventory::triples( &db, person( 7, 2 ), 7, "runA", triples, error ) );
   EXPECT_EQ( QStringList( { "1.A.260", "1.A.280" } ), triples );
   EXPECT_TRUE( US_DataInventory::triples( &db, person( 7, 2 ), 7, "nosuchrun", triples, error ) );
   EXPECT_TRUE( triples.isEmpty() );
}
