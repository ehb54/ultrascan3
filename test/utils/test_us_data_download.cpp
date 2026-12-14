//! \file test_us_data_download.cpp
#include "qt_test_base.h"
#include "support/fake_lims_db.h"
#include "us_data_download.h"
#include "us_noise.h"
#include <QTemporaryDir>

namespace
{
typedef US_DataAccess::Actor  Actor;
typedef FakeLimsDb::Result    Result;
typedef US_DataDownload::Item Item;

const QString                 kModelGuid = "44444444-4444-4444-4444-444444444444";
const QString                 kNoiseGuid = "55555555-5555-5555-5555-555555555555";
const QByteArray              kEditBytes = "edit-file-bytes";
const QString                 kModelXml  = "<ModelData>model-xml</ModelData>";

Actor                         person( int id, int level, bool verified = true )
{
   Actor a;
   a.personID  = id;
   a.userLevel = level;
   a.verified  = verified;
   return a;
}

QString noiseXml()
{
   return QString( "<?xml version=\"1.0\"?><!DOCTYPE US_Noise><NoiseData version=\"1.0\">"
                   "<noise type=\"ti\" description=\"d\" modelGUID=\"%1\" noiseGUID=\"%2\">"
                   "<d v=\"0.5\"/><d v=\"-0.25\"/></noise></NoiseData>" )
      .arg( kModelGuid, kNoiseGuid );
}

// Experiment 40 owned by person 7 holds raw 100 and edit 200; model 300 (edit 200) belongs to person 9; noise 400 to model 300.
void load( FakeLimsDb& db )
{
   db.procedures["get_editedData"] = []( const QStringList& a )
   {
      Result r;
      if ( a.value( 1 ) == "200" || a.value( 1 ) == "1" )
      {
         r.rows << QVariantList{ 100 };
      }
      else
      {
         r.status = IUS_DB2::NOROWS;
      }
      return r;
   };
   db.procedures["get_rawData"] = []( const QStringList& )
   {
      Result r;
      r.rows << QVariantList{ "g", "l", "f", "c", 40 };
      return r;
   };
   db.procedures["get_experiment_info"] = []( const QStringList& )
   {
      Result       r;
      QVariantList row;
      for ( int i = 0; i < 14; i++ )
      {
         row << QVariant();
      }
      row << 7;
      r.rows << row;
      return r;
   };
   db.procedures["get_model_info"] = []( const QStringList& a )
   {
      Result r;
      if ( a.value( 1 ) == "300" )
      {
         r.rows << QVariantList{ kModelGuid, "desc", kModelXml, 0, 0, 9, "d", "ck", 10 };
      }
      else
      {
         r.status = IUS_DB2::NOROWS;
      }
      return r;
   };
   db.procedures["get_noise_info"] = []( const QStringList& a )
   {
      Result r;
      if ( a.value( 1 ) == "400" )
      {
         r.rows << QVariantList{ kNoiseGuid, 200, 300, kModelGuid, "ti_noise", noiseXml() };
      }
      else
      {
         r.status = IUS_DB2::NOROWS;
      }
      return r;
   };
   db.blobData["download_editData:200"] = kEditBytes;
   db.blobData["download_editData:1"]   = kEditBytes;
}

QByteArray slurp( const QString& path )
{
   QFile f( path );
   return f.open( QIODevice::ReadOnly ) ? f.readAll() : QByteArray( "<unreadable>" );
}

Item item( int type, int id, const QString& dest )
{
   Item i;
   i.recType  = type;
   i.recordID = id;
   i.destPath = dest;
   return i;
}
}

class US_DataDownloadTest : public QtTestBase
{
   protected:
      QTemporaryDir dir;
      FakeLimsDb    db;

      void          SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         ASSERT_TRUE( dir.isValid() );
         load( db );
      }

      QString path( const QString& name )
      {
         return dir.filePath( name );
      }
};

TEST_F( US_DataDownloadTest, ExperimentOwnerDownloadsAnEditWithNoScratchFileLeft )
{
   QString error;

   ASSERT_TRUE( US_DataDownload::fetch( &db, person( 7, 2 ), item( 2, 200, path( "e.xml" ) ), error ) ) << error.toStdString();
   EXPECT_EQ( kEditBytes, slurp( path( "e.xml" ) ) );
   EXPECT_FALSE( QFile::exists( path( "e.xml.part" ) ) );
}

TEST_F( US_DataDownloadTest, AnotherOrdinaryUserIsRefusedBeforeAnyDataIsRead )
{
   QString error;

   EXPECT_FALSE( US_DataDownload::fetch( &db, person( 8, 2 ), item( 2, 200, path( "e.xml" ) ), error ) );
   EXPECT_TRUE( db.blobCalls.isEmpty() );
   EXPECT_FALSE( QFile::exists( path( "e.xml" ) ) );
   EXPECT_FALSE( QFile::exists( path( "e.xml.part" ) ) );
}

TEST_F( US_DataDownloadTest, RefusedAndMissingRecordsGiveTheSameError )
{
   QString refused;
   QString missing;

   EXPECT_FALSE( US_DataDownload::fetch( &db, person( 8, 2 ), item( 2, 200, path( "a" ) ), refused ) );
   EXPECT_FALSE( US_DataDownload::fetch( &db, person( 8, 2 ), item( 2, 999, path( "b" ) ), missing ) );
   EXPECT_FALSE( refused.isEmpty() );
   EXPECT_EQ( refused, missing );
   EXPECT_FALSE( refused.contains( "200" ) );
}

TEST_F( US_DataDownloadTest, AdministratorDownloadsAnotherUsersEdit )
{
   QString error;

   EXPECT_TRUE( US_DataDownload::fetch( &db, person( 1, 3 ), item( 2, 200, path( "e.xml" ) ), error ) );
}

TEST_F( US_DataDownloadTest, UnverifiedAccountIsRefusedEvenAsOwnerOrAdministrator )
{
   QString error;

   EXPECT_FALSE( US_DataDownload::fetch( &db, person( 7, 2, false ), item( 2, 200, path( "a" ) ), error ) );
   EXPECT_FALSE( US_DataDownload::fetch( &db, person( 1, 3, false ), item( 2, 200, path( "b" ) ), error ) );
   EXPECT_TRUE( db.calls.isEmpty() );
}

TEST_F( US_DataDownloadTest, PlaceholderEditIsOpenToAnyVerifiedPerson )
{
   QString error;

   EXPECT_TRUE( US_DataDownload::fetch( &db, person( 8, 2 ), item( 2, 1, path( "e.xml" ) ), error ) ) << error.toStdString();
}

TEST_F( US_DataDownloadTest, ModelFollowsModelOwnershipNotExperimentOwnership )
{
   QString error;

   ASSERT_TRUE( US_DataDownload::fetch( &db, person( 9, 2 ), item( 3, 300, path( "m.xml" ) ), error ) ) << error.toStdString();
   EXPECT_EQ( kModelXml.toUtf8(), slurp( path( "m.xml" ) ) );

   // Person 7 owns the experiment, not the model.
   EXPECT_FALSE( US_DataDownload::fetch( &db, person( 7, 2 ), item( 3, 300, path( "m7.xml" ) ), error ) );
   EXPECT_FALSE( QFile::exists( path( "m7.xml" ) ) );
   EXPECT_TRUE( US_DataDownload::fetch( &db, person( 1, 3 ), item( 3, 300, path( "m1.xml" ) ), error ) );
}

TEST_F( US_DataDownloadTest, NoiseFollowsItsModelsOwners )
{
   QString error;

   ASSERT_TRUE( US_DataDownload::fetch( &db, person( 9, 2 ), item( 4, 400, path( "n.xml" ) ), error ) ) << error.toStdString();
   US_Noise noise;
   EXPECT_EQ( IUS_DB2::OK, noise.load( path( "n.xml" ) ) );
   EXPECT_EQ( 2, noise.values.size() );

   EXPECT_FALSE( US_DataDownload::fetch( &db, person( 7, 2 ), item( 4, 400, path( "n7.xml" ) ), error ) );
   EXPECT_FALSE( QFile::exists( path( "n7.xml" ) ) );
}

TEST_F( US_DataDownloadTest, RawDataIsNotDownloadable )
{
   QString error;

   EXPECT_FALSE( US_DataDownload::fetch( &db, person( 1, 3 ), item( 1, 100, path( "r.auc" ) ), error ) );
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_TRUE( db.calls.isEmpty() );
}

TEST_F( US_DataDownloadTest, FailedBlobReadLeavesAnExistingFileAndNoPartialFile )
{
   QFile prior( path( "e.xml" ) );
   ASSERT_TRUE( prior.open( QIODevice::WriteOnly ) );
   prior.write( "previous" );
   prior.close();
   db.blobStatus = IUS_DB2::BAD_CHECKSUM;
   QString error;

   EXPECT_FALSE( US_DataDownload::fetch( &db, person( 7, 2 ), item( 2, 200, path( "e.xml" ) ), error ) );
   EXPECT_EQ( QByteArray( "previous" ), slurp( path( "e.xml" ) ) );
   EXPECT_FALSE( QFile::exists( path( "e.xml.part" ) ) );
}

TEST_F( US_DataDownloadTest, SuccessfulDownloadReplacesAnExistingFile )
{
   QFile prior( path( "e.xml" ) );
   ASSERT_TRUE( prior.open( QIODevice::WriteOnly ) );
   prior.write( "previous" );
   prior.close();
   QString error;

   ASSERT_TRUE( US_DataDownload::fetch( &db, person( 7, 2 ), item( 2, 200, path( "e.xml" ) ), error ) );
   EXPECT_EQ( kEditBytes, slurp( path( "e.xml" ) ) );
}

TEST_F( US_DataDownloadTest, SelectionReportsEachItemAlone )
{
   QList<Item> items;
   items << item( 2, 200, path( "e.xml" ) ) << item( 3, 300, path( "m.xml" ) ) << item( 2, 999, path( "x.xml" ) );
   QStringList errors;

   EXPECT_EQ( 2, US_DataDownload::fetchAll( &db, person( 7, 2 ), items, errors ) );
   ASSERT_EQ( 3, errors.size() );
   EXPECT_TRUE( errors[0].isEmpty() );
   EXPECT_FALSE( errors[1].isEmpty() );
   EXPECT_FALSE( errors[2].isEmpty() );
   EXPECT_TRUE( QFile::exists( path( "e.xml" ) ) );
   EXPECT_FALSE( QFile::exists( path( "m.xml" ) ) );
}

TEST_F( US_DataDownloadTest, MissingConnectionIsAnError )
{
   QString error;

   EXPECT_FALSE( US_DataDownload::fetch( nullptr, person( 7, 2 ), item( 2, 200, path( "e.xml" ) ), error ) );
   EXPECT_FALSE( error.isEmpty() );
}
