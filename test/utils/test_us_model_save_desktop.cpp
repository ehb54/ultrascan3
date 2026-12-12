//! \file test_us_model_save_desktop.cpp
// The desktop model and noise writes: the atomic or legacy choice, the request and the messages.

#include "mock_us_db2.h"
#include "support/scripted_db.h"
#include "qt_test_base.h"
#include "us_model.h"
#include "us_model_save.h"
#include "us_noise.h"
#include "us_settings.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace
{
const QString kModelGuid = "11111111-2222-3333-4444-555555555555";
const QString kEditGuid  = "66666666-7777-8888-9999-000000000000";
const QString kNoiseGuid = "dddddddd-1111-2222-3333-444444444444";

struct Script : scripted_db::Script
{
   void atomicServer()
   {
      rows[ "model_save_capabilities" ] = { { "OK", "save_model", 1 }, { "OK", "save_noise", 1 } };
   }
};

QJsonObject payloadOf( const QStringList& call )
{
   return QJsonDocument::fromJson( call.value( 4 ).toUtf8() ).object();
}

class ModelSaveDesktop : public QtTestBase
{
   protected:
      Script    s;
      US_Model  model;
      US_Noise  noise;

      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         US_Settings::set_us_inv_ID( 23 );
         model.modelGUID   = kModelGuid;
         model.editGUID    = kEditGuid;
         model.description = "test-CustomGrid.model";
         model.analysis    = US_Model::CUSTOMGRID;
         model.subGrids    = 3;
         model.variance    = 0.25;
         model.meniscus    = 5.9;
         US_Model::SimulationComponent sc;
         sc.name   = "solute";
         sc.vbar20 = 0.72;
         sc.mw     = 50000;
         sc.s      = 4.5e-13;
         model.components << sc;

         noise.type        = US_Noise::TI;
         noise.description = "run.ti_noise";
         noise.noiseGUID   = kNoiseGuid;
         noise.modelGUID   = kModelGuid;
         noise.minradius   = 5.9;
         noise.maxradius   = 7.1;
         noise.values      = { 0.5, -0.25 };
         noise.count       = 2;
      }

      void noiseLookups()
      {
         s.rows[ "get_modelID" ]   = { { 42 } };
         s.rows[ "get_model_desc" ] = { { 42, kModelGuid, "d", 0.1, 5.9, kEditGuid, 77 } };
      }
};

TEST_F( ModelSaveDesktop, ANewModelIsCreatedThroughTheAtomicSave )
{
   s.atomicServer();
   s.noRows << "get_modelID";
   s.rows[ "save_model" ] = { { "SAVED", 42, kModelGuid, 901 } };

   EXPECT_EQ( IUS_DB2::OK, model.write( true, QString(), &s.db ) );
   EXPECT_EQ( QString( "created" ), model.message );
   EXPECT_FALSE( s.called( "new_model" ) );
   EXPECT_FALSE( s.called( "get_model_revision" ) );

   const QStringList call = s.call( "save_model" );
   EXPECT_TRUE( IUS_DB2::isNullArgument( call.value( 3 ) ) );
   const QJsonObject p = payloadOf( call );
   EXPECT_EQ( QString( "create" ), p.value( "intent" ).toString() );
   EXPECT_EQ( kModelGuid, p.value( "model_guid" ).toString() );
   EXPECT_EQ( 23, p.value( "owner_id" ).toInt() );
   EXPECT_EQ( kEditGuid, p.value( "edit_guid" ).toString() );
   EXPECT_EQ( 0.25, p.value( "variance" ).toDouble() );
   EXPECT_TRUE( p.value( "xml" ).toString().contains( "<ModelData" ) );
}

TEST_F( ModelSaveDesktop, AStoredModelIsEditedWithItsCurrentRevision )
{
   s.atomicServer();
   s.rows[ "get_modelID" ]        = { { 42 } };
   s.rows[ "get_model_revision" ] = { { "OK", 555 } };
   s.rows[ "save_model" ]         = { { "SAVED", 42, kModelGuid, 556 } };

   EXPECT_EQ( IUS_DB2::OK, model.write( true, QString(), &s.db ) );
   EXPECT_EQ( QString( "updated" ), model.message );
   EXPECT_FALSE( s.called( "update_model" ) );
   EXPECT_EQ( QStringList( { "get_model_revision", "42" } ), s.call( "get_model_revision" ) );
   const QStringList call = s.call( "save_model" );
   EXPECT_EQ( QString( "555" ), call.value( 3 ) );
   const QJsonObject p = payloadOf( call );
   EXPECT_EQ( QString( "edit" ), p.value( "intent" ).toString() );
   EXPECT_FALSE( p.contains( "owner_id" ) );
}

TEST_F( ModelSaveDesktop, ARefusedModelSaveReturnsAStatusAndSaysWhy )
{
   s.atomicServer();
   s.rows[ "get_modelID" ]        = { { 42 } };
   s.rows[ "get_model_revision" ] = { { "OK", 555 } };
   s.rows[ "save_model" ]         = { { "STALE_REVISION", QVariant(), QVariant(), QVariant() } };

   EXPECT_EQ( IUS_DB2::DBERROR, model.write( true, QString(), &s.db ) );
   EXPECT_TRUE( model.message.startsWith( "could not be written: the model changed since it was read" ) ) << model.message.toStdString();

   s.rows[ "save_model" ] = { { "NOT_PERMITTED", QVariant(), QVariant(), QVariant() } };
   EXPECT_EQ( IUS_DB2::NOTPERMITTED, model.write( true, QString(), &s.db ) );
}

TEST_F( ModelSaveDesktop, AModelWhoseRevisionCannotBeReadSendsNoSave )
{
   s.atomicServer();
   s.rows[ "get_modelID" ]        = { { 42 } };
   s.rows[ "get_model_revision" ] = { { "NOT_PERMITTED", QVariant() } };

   EXPECT_EQ( IUS_DB2::DBERROR, model.write( true, QString(), &s.db ) );
   EXPECT_FALSE( s.called( "save_model" ) );
   EXPECT_TRUE( model.message.startsWith( "could not be written" ) );
}

TEST_F( ModelSaveDesktop, ALegacyServerGetsTheLegacyProcedures )
{
   s.noRows << "get_modelID";
   EXPECT_EQ( IUS_DB2::OK, model.write( true, QString(), &s.db ) );
   EXPECT_EQ( QString( "created" ), model.message );
   EXPECT_TRUE( s.called( "new_model" ) );
   EXPECT_FALSE( s.called( "save_model" ) );

   Script legacy;
   legacy.rows[ "get_modelID" ] = { { 42 } };
   US_Model second              = model;
   EXPECT_EQ( IUS_DB2::OK, second.write( true, QString(), &legacy.db ) );
   EXPECT_TRUE( legacy.called( "update_model" ) );
   EXPECT_FALSE( legacy.called( "save_model" ) );
}

TEST_F( ModelSaveDesktop, ANewNoiseFileIsCreatedUnderItsModelAndEdit )
{
   s.atomicServer();
   noiseLookups();
   s.noRows << "get_noiseID";
   s.rows[ "save_noise" ] = { { "SAVED", 7, kNoiseGuid, 901 } };

   EXPECT_EQ( IUS_DB2::OK, noise.write( true, QString(), &s.db ) );
   EXPECT_EQ( QString( "created" ), noise.message );
   EXPECT_FALSE( s.called( "new_noise" ) );
   const QStringList call = s.call( "save_noise" );
   EXPECT_TRUE( IUS_DB2::isNullArgument( call.value( 3 ) ) );
   const QJsonObject p = payloadOf( call );
   EXPECT_EQ( QString( "create" ), p.value( "intent" ).toString() );
   EXPECT_EQ( 42, p.value( "model_id" ).toInt() );
   EXPECT_EQ( kModelGuid, p.value( "model_guid" ).toString() );
   EXPECT_EQ( 77, p.value( "edit_id" ).toInt() );
   EXPECT_EQ( QString( "ti_noise" ), p.value( "noise_type" ).toString() );
   EXPECT_TRUE( p.value( "xml" ).toString().contains( "<NoiseData" ) );
}

TEST_F( ModelSaveDesktop, AStoredNoiseFileIsEditedWithItsModelsRevision )
{
   s.atomicServer();
   noiseLookups();
   s.rows[ "get_noiseID" ]        = { { 12 } };
   s.rows[ "get_noise_revision" ] = { { "OK", 600 } };
   s.rows[ "save_noise" ]         = { { "SAVED", 12, kNoiseGuid, 601 } };

   EXPECT_EQ( IUS_DB2::OK, noise.write( true, QString(), &s.db ) );
   EXPECT_EQ( QString( "updated" ), noise.message );
   EXPECT_EQ( QStringList( { "get_noise_revision", "12" } ), s.call( "get_noise_revision" ) );
   EXPECT_EQ( QString( "600" ), s.call( "save_noise" ).value( 3 ) );
   EXPECT_EQ( QString( "edit" ), payloadOf( s.call( "save_noise" ) ).value( "intent" ).toString() );
}

TEST_F( ModelSaveDesktop, ARefusedNoiseSaveReturnsItsStatusAndSaysWhy )
{
   s.atomicServer();
   noiseLookups();
   s.noRows << "get_noiseID";
   s.rows[ "save_noise" ] = { { "NOT_FOUND", QVariant(), QVariant(), QVariant() } };

   EXPECT_EQ( IUS_DB2::NO_MODEL, noise.write( true, QString(), &s.db ) );
   EXPECT_TRUE( noise.message.startsWith( "could not be written: the noise file no longer exists" ) ) << noise.message.toStdString();

   s.rows[ "save_noise" ] = { { "STALE_REVISION", QVariant(), QVariant(), QVariant() } };
   EXPECT_EQ( IUS_DB2::DBERROR, noise.write( true, QString(), &s.db ) );
}

TEST_F( ModelSaveDesktop, ALegacyServerGetsTheLegacyNoiseProcedures )
{
   noiseLookups();
   s.noRows << "get_noiseID";
   EXPECT_EQ( IUS_DB2::OK, noise.write( true, QString(), &s.db ) );
   EXPECT_TRUE( s.called( "new_noise" ) );
   EXPECT_FALSE( s.called( "save_noise" ) );

   Script legacy;
   legacy.rows[ "get_modelID" ]    = { { 42 } };
   legacy.rows[ "get_model_desc" ] = { { 42, kModelGuid, "d", 0.1, 5.9, kEditGuid, 77 } };
   legacy.rows[ "get_noiseID" ]    = { { 12 } };
   EXPECT_EQ( IUS_DB2::OK, noise.write( true, QString(), &legacy.db ) );
   EXPECT_EQ( QString( "updated" ), noise.message );
   EXPECT_TRUE( legacy.called( "update_noise" ) );
}
} // namespace
