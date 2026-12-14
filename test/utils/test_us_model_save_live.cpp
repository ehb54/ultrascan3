//! \file test_us_model_save_live.cpp
// The atomic save and delete of a model and a noise file against a scratch database.
// The environment is described in support/scratch_db_fixture.h.

#include <gtest/gtest.h>

#include "support/scratch_db_fixture.h"

#include "us_db2.h"
#include "us_model.h"
#include "us_model_save.h"
#include "us_noise.h"
#include "us_record_delete.h"
#include "us_settings.h"

#include <QUuid>

namespace
{
#ifndef NO_DB
const QString kOwnerGuid = "00000000-0000-4000-8000-000000000002";
const QString kOtherGuid = "00000000-0000-4000-8000-000000000003";
const QString kPw        = "analyst-pw";
const QString kModelGuid = "bbbbbbbb-1111-2222-3333-444444444441";
const QString kNoiseGuid = "cccccccc-1111-2222-3333-444444444441";

class UsModelSaveLive : public ScratchDbFixture
{
   protected:
      QString prefix() const override
      {
         return "us3_mdls_";
      }

      void seed() override
      {
         ASSERT_TRUE( run( dbName,
                           "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, userlevel, "
                           "gmpReviewerRole, userNamePAM ) "
                           "VALUES ( 2, '" +
                              kOwnerGuid + "', 'a', 'b', 'a@example.org', MD5( '" + kPw +
                              "' ), 1, 2, 'NONE', 'a' ),"
                              "( 3, '" +
                              kOtherGuid + "', 'c', 'd', 'c@example.org', MD5( '" + kPw + "' ), 1, 2, 'NONE', 'c' );" ) );
      }

      void connect() override
      {
         QString error;
         ASSERT_TRUE( db.connectAuthenticated( host, dbName, "root", rootPw, kOwnerGuid, kPw, error ) ) << error.toStdString();
         ASSERT_TRUE( other.connectAuthenticated( host, dbName, "root", rootPw, kOtherGuid, kPw, error ) ) << error.toStdString();
         US_Settings::set_us_inv_ID( 2 );
      }

      int count( const QString& sql )
      {
         return scalar( sql ).toInt();
      }

      US_ModelSave::ModelRequest modelRequest( bool create = true )
      {
         US_ModelSave::ModelRequest r;
         r.guid        = kModelGuid;
         r.ownerID     = 2;
         r.description = "run.2DSA";
         r.xml         = "<ModelData/>";
         r.variance    = 0.25;
         r.meniscus    = 5.9;
         r.create      = create;
         return r;
      }

      US_ModelSave::NoiseRequest noiseRequest( int modelID, bool create = true )
      {
         US_ModelSave::NoiseRequest r;
         r.guid        = kNoiseGuid;
         r.modelID     = modelID;
         r.modelGUID   = kModelGuid;
         r.noiseType   = "ti_noise";
         r.description = "run.ti_noise";
         r.xml         = "<NoiseData/>";
         r.create      = create;
         return r;
      }

      qulonglong revisionOf( int modelID )
      {
         qulonglong revision = 0;
         EXPECT_EQ( US_ModelSave::Saved, US_ModelSave::readRevision( &db, US_ModelSave::Model, modelID, revision ) );
         return revision;
      }

      US_DB2 other;
};

TEST_F( UsModelSaveLive, TheServerOffersTheModelAndNoiseSaves )
{
   EXPECT_EQ( US_ModelSave::Atomic, US_ModelSave::chooseMode( &db, US_ModelSave::Model ) );
   EXPECT_EQ( US_ModelSave::Atomic, US_ModelSave::chooseMode( &db, US_ModelSave::Noise ) );
   EXPECT_EQ( US_RecordDelete::Atomic, US_RecordDelete::chooseMode( &db, US_RecordDelete::Model ) );
   EXPECT_EQ( US_RecordDelete::Atomic, US_RecordDelete::chooseMode( &db, US_RecordDelete::Noise ) );
}

TEST_F( UsModelSaveLive, ACreateAnEditAndANoiseFileStoreTheirRows )
{
   const auto created = US_ModelSave::save( &db, modelRequest() );
   ASSERT_EQ( US_ModelSave::Saved, created.status ) << created.error.toStdString();
   EXPECT_EQ( kModelGuid, created.guid );
   EXPECT_EQ( 1,
              count( "SELECT COUNT(*) FROM modelPerson WHERE modelID = " + QString::number( created.id ) + " AND personID = 2" ) );

   auto edit             = modelRequest( false );
   edit.description      = "renamed";
   edit.expectedRevision = revisionOf( created.id );
   const auto edited     = US_ModelSave::save( &db, edit );
   ASSERT_EQ( US_ModelSave::Saved, edited.status ) << edited.error.toStdString();
   EXPECT_EQ( created.id, edited.id );
   EXPECT_GT( edited.revision, created.revision );
   EXPECT_EQ( "renamed", scalar( "SELECT description FROM model WHERE modelID = " + QString::number( created.id ) ).toStdString() );

   auto       noise        = noiseRequest( created.id );
   const auto noiseCreated = US_ModelSave::save( &db, noise );
   ASSERT_EQ( US_ModelSave::Saved, noiseCreated.status ) << noiseCreated.error.toStdString();
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM noise WHERE modelID = " + QString::number( created.id ) ) );
   EXPECT_GT( noiseCreated.revision, edited.revision );

   noise.create           = false;
   noise.description      = "changed";
   noise.expectedRevision = revisionOf( created.id );
   EXPECT_EQ( US_ModelSave::Saved, US_ModelSave::save( &db, noise ).status );
   EXPECT_EQ( "changed", scalar( "SELECT description FROM noise WHERE modelID = " + QString::number( created.id ) ).toStdString() );
}

TEST_F( UsModelSaveLive, AStaleEditAReplayAndAnotherPersonAreAnswered )
{
   auto request       = modelRequest();
   request.requestKey = QUuid::createUuid().toString( QUuid::WithoutBraces );
   const auto first   = US_ModelSave::save( &db, request );
   ASSERT_EQ( US_ModelSave::Saved, first.status );
   const auto again = US_ModelSave::save( &db, request );
   EXPECT_EQ( US_ModelSave::Replayed, again.status );
   EXPECT_EQ( first.id, again.id );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM model" ) );

   auto edit             = modelRequest( false );
   edit.expectedRevision = first.revision;
   ASSERT_EQ( US_ModelSave::Saved, US_ModelSave::save( &db, edit ).status );
   EXPECT_EQ( US_ModelSave::StaleRevision, US_ModelSave::save( &db, edit ).status );

   edit.expectedRevision = revisionOf( first.id );
   EXPECT_EQ( US_ModelSave::NotPermitted, US_ModelSave::save( &other, edit ).status );

   auto dup = modelRequest();
   EXPECT_EQ( US_ModelSave::DuplicateGuid, US_ModelSave::save( &db, dup ).status );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM model" ) );
}

TEST_F( UsModelSaveLive, TheDesktopWritesGoThroughTheAtomicSave )
{
   US_Model model;
   model.modelGUID   = kModelGuid;
   model.description = "desktop.model";
   model.variance    = 0.5;
   US_Model::SimulationComponent sc;
   sc.name = "solute";
   sc.mw   = 50000;
   model.components << sc;
   ASSERT_EQ( IUS_DB2::OK, model.write( true, QString(), &db ) ) << model.message.toStdString();
   EXPECT_EQ( "created", model.message.toStdString() );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM operationRecord" ) );
   ASSERT_EQ( IUS_DB2::OK, model.write( true, QString(), &db ) ) << model.message.toStdString();
   EXPECT_EQ( "updated", model.message.toStdString() );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM model" ) );
   EXPECT_EQ( 2, count( "SELECT COUNT(*) FROM operationRecord" ) );
}

TEST_F( UsModelSaveLive, ADeleteRemovesTheModelWithItsNoiseAndANoiseDeleteLeavesTheModel )
{
   const auto model = US_ModelSave::save( &db, modelRequest() );
   ASSERT_EQ( US_ModelSave::Saved, model.status );
   ASSERT_EQ( US_ModelSave::Saved, US_ModelSave::save( &db, noiseRequest( model.id ) ).status );
   const QString id = QString::number( model.id );

   auto          base = US_RecordDelete::readBase( &db, US_RecordDelete::Noise, count( "SELECT noiseID FROM noise" ) );
   ASSERT_TRUE( base.valid );
   auto report = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Noise, base.id, &base );
   EXPECT_TRUE( report.deleted ) << report.text.toStdString();
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM noise" ) );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM model WHERE modelID = " + id ) );

   ASSERT_EQ( US_ModelSave::Saved, US_ModelSave::save( &db, noiseRequest( model.id ) ).status );
   auto modelBase = US_RecordDelete::readBase( &db, US_RecordDelete::Model, model.id );
   ASSERT_TRUE( modelBase.valid );
   report = US_RecordDelete::deleteForDesktop( &other, US_RecordDelete::Model, model.id, &modelBase );
   EXPECT_FALSE( report.deleted );
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM model" ) );

   report = US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Model, model.id, &modelBase );
   EXPECT_TRUE( report.deleted ) << report.text.toStdString();
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM model" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM noise" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM modelPerson" ) );
}

TEST_F( UsModelSaveLive, ALegacyServerFallsBackToTheOldProcedures )
{
   ASSERT_TRUE( run( dbName, "DROP PROCEDURE model_save_capabilities; DROP PROCEDURE delete_atomic_capabilities" ) );
   EXPECT_EQ( US_ModelSave::Legacy, US_ModelSave::chooseMode( &db, US_ModelSave::Model ) );
   EXPECT_EQ( US_RecordDelete::Legacy, US_RecordDelete::chooseMode( &db, US_RecordDelete::Model ) );

   US_Model model;
   model.modelGUID   = kModelGuid;
   model.description = "legacy.model";
   US_Model::SimulationComponent sc;
   sc.name = "solute";
   model.components << sc;
   ASSERT_EQ( IUS_DB2::OK, model.write( true, QString(), &db ) ) << model.message.toStdString();
   EXPECT_EQ( 1, count( "SELECT COUNT(*) FROM model" ) );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM operationRecord" ) );
   EXPECT_TRUE( US_RecordDelete::deleteForDesktop( &db, US_RecordDelete::Model, count( "SELECT modelID FROM model" ) ).deleted );
   EXPECT_EQ( 0, count( "SELECT COUNT(*) FROM model" ) );
}
#endif
} // namespace
