//! \file test_us_rotor_calibration_run.cpp
// The rotor calibration of an experiment in the database, for a caller without a window.
#include <gtest/gtest.h>

#include "ius_db2.h"
#include "support/rotor_calibration_data.h"
#include "support/scripted_db.h"
#include "us_rotor_calibration_run.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QTemporaryDir>

using Request  = US_RotorCalibrationRequest;
using Run      = US_RotorCalibrationRun;
using O        = US_GmpFitmenOutcome;
namespace data = rotor_calibration_data;

namespace
{
//! An experiment whose data the mock connection serves from files.
class RotorCalibrationRun : public ::testing::Test
{
   protected:
      void serve( const data::Run& run )
      {
         ASSERT_TRUE( dir.isValid() );
         scripted_db::Rows rows;
         // Listed backwards: the order of the rows must not matter
         for ( int i = run.data.size() - 1; i >= 0; i-- )
         {
            US_DataIO::RawData d    = run.data[i];
            const QString      name = QString( "Cal-run.RI.%1.%2.260.auc" ).arg( d.cell ).arg( QChar( d.channel ) );
            ASSERT_EQ( US_DataIO::writeRawData( dir.filePath( QString::number( 100 + i ) ), d ), US_DataIO::OK );
            rows << QVariantList{ 100 + i, "label", name };
         }
         script.rows["get_rawDataIDs"] = rows;
         ON_CALL( script.db, readBlobFromDB( ::testing::_, ::testing::_, ::testing::_ ) )
            .WillByDefault(
               [this]( const QString& to, const QString& procedure, const int id )
               {
                  procedures << procedure;
                  return QFile::copy( dir.filePath( QString::number( id ) ), to ) ? static_cast<int>( IUS_DB2::OK )
                                                                                  : static_cast<int>( IUS_DB2::DBERROR );
               } );
      }

      US_GmpFitmenResult run( const QString& command, const QJsonObject& body )
      {
         Request request;
         QString error;
         EXPECT_TRUE( Request::fromJson( command, QJsonDocument( body ).toJson(), request, error ) ) << qPrintable( error );
         return Run::run( script.db, request, work.path() );
      }

      static QJsonArray region( const QRectF& r )
      {
         return { r.left(), r.right(), r.top(), r.bottom() };
      }

      static QJsonObject regions( const data::Run& run )
      {
         QJsonObject all;
         for ( int i = 0; i < run.data.size(); i++ )
         {
            QJsonObject edges{ { "top", region( run.limits[i].rect[0] ) } };
            if ( run.limits[i].used[1] )
            {
               edges.insert( "bottom", region( run.limits[i].rect[1] ) );
            }
            all.insert( QString( "%1.%2.260" ).arg( run.data[i].cell ).arg( QChar( run.data[i].channel ) ), edges );
         }
         return { { "experiment_id", 7 }, { "rotor", "An50 (12)" }, { "regions", all } };
      }

      scripted_db::Script script;
      QTemporaryDir       dir;
      QTemporaryDir       work;
      QStringList         procedures;
};

QString refusal( const QString& command, const QByteArray& json )
{
   Request request;
   QString error;
   return Request::fromJson( command, json, request, error ) ? QString( "accepted" ) : error;
}
} // namespace

TEST_F( RotorCalibrationRun, ScansListTheTriplesInOrderWithOneScanOfEachSpeed )
{
   serve( data::usable() );
   const US_GmpFitmenResult r = run( "scans", { { "experiment_id", 7 }, { "max_points", 100 } } );
   ASSERT_EQ( r.outcome, O::Completed ) << qPrintable( r.message );
   EXPECT_EQ( script.call( "get_rawDataIDs" ), ( QStringList{ "get_rawDataIDs", "7" } ) );
   EXPECT_EQ( r.data["run_id"].toString(), "Cal-run" );
   EXPECT_EQ( r.data["speeds"].toArray(), ( QJsonArray{ 10000, 20000, 30000, 40000 } ) );
   const QJsonArray triples = r.data["triples"].toArray();
   ASSERT_EQ( triples.size(), 8 );
   EXPECT_EQ( triples[0].toObject()["triple"].toString(), "1.A.260" );
   EXPECT_EQ( triples[7].toObject()["triple"].toString(), "4.B.260" );
   EXPECT_EQ( triples[0].toObject()["scans"].toInt(), 8 );
   const QJsonObject view = triples[0].toObject()["scan_view"].toObject();
   EXPECT_EQ( view["radius"].toArray().size(), 100 );
   ASSERT_EQ( view["scans"].toArray().size(), 4 );
   EXPECT_EQ( view["scans"].toArray()[3].toObject()["rpm"].toInt(), 40000 );
   EXPECT_EQ( view["scans"].toArray()[3].toObject()["index"].toInt(), 7 );
   EXPECT_EQ( view["scans"].toArray()[3].toObject()["values"].toArray().size(), 100 );
   // The downloads are removed again
   EXPECT_TRUE( QDir( work.path() ).isEmpty() );
}

TEST_F( RotorCalibrationRun, CalculateGivesTheCalculationOfTheStoredData )
{
   const data::Run source = data::usable();
   serve( source );
   const US_GmpFitmenResult r = run( "calculate", regions( source ) );
   ASSERT_EQ( r.outcome, O::Completed ) << qPrintable( r.message );
   const US_RotorCalibrationCalc::Result want = source.calculate();
   for ( int i = 1; i < 3; i++ )
   {
      EXPECT_NEAR( r.data["coefficients"].toArray()[i].toDouble() / want.coef[i], 1.0, 1.0e-3 );
   }
   EXPECT_EQ( r.data["stretches"].toArray().size(), 3 );
   EXPECT_EQ( r.data["channels"].toArray().size(), 8 );
   EXPECT_TRUE( r.data["channels"].toArray()[3].toObject()["bottom"].isNull() );
   EXPECT_NEAR( r.data["largest_misfit"].toDouble(), want.largestMisfit(), 1.0e-5 );
   EXPECT_TRUE( r.data["report"].toString().startsWith( "CALIBRATION REPORT FOR ROTOR: An50 (12)\nPERFORMED ON: " ) );
   EXPECT_TRUE( r.data["report"].toString().contains( "data from run: Cal-run\n" ) );
   EXPECT_EQ( QSet<QString>( procedures.begin(), procedures.end() ), QSet<QString>{ "download_aucData" } );
   // Nothing but the listing is called
   EXPECT_EQ( script.names(), QStringList{ "get_rawDataIDs" } );
}

TEST_F( RotorCalibrationRun, TheVersionCoversTheDataAndTheRegions )
{
   const data::Run source = data::usable();
   serve( source );
   const QString version = run( "calculate", regions( source ) ).data["version"].toString();
   EXPECT_EQ( version.size(), 64 );
   EXPECT_EQ( run( "calculate", regions( source ) ).data["version"].toString(), version );
   data::Run moved = source;
   moved.limits[0].rect[0].setTop( 201 );
   EXPECT_NE( run( "calculate", regions( moved ) ).data["version"].toString(), version );
   QJsonObject renamed = regions( source );
   renamed["rotor"]    = "Another";
   EXPECT_NE( run( "calculate", renamed ).data["version"].toString(), version );
}

TEST_F( RotorCalibrationRun, AMaskIsCalculatedFromItsRegionAndDividers )
{
   const data::Run source = data::mask( "mask", { 3000, 10000, 20000, 30000, 40000 }, 10000, 0 );
   serve( source );
   QJsonArray dividers;
   for ( int i = 0; i + 1 < source.boundaries.size(); i++ )
   {
      dividers.append( source.boundaries[i] );
   }
   const QJsonObject        mask{ { "region", region( source.mask ) }, { "dividers", dividers }, { "min_rpm", 10000 } };
   const US_GmpFitmenResult r = run( "calculate", { { "experiment_id", 7 }, { "rotor", "An50" }, { "mask", mask } } );
   ASSERT_EQ( r.outcome, O::Completed ) << qPrintable( r.message );
   EXPECT_EQ( r.data["edges"].toArray().size(), 13 );
   EXPECT_EQ( r.data["stretches"].toArray()[0].toObject()["rpm"].toInt(), 10000 );
   EXPECT_TRUE( r.data["report"].toString().contains( "Cal-run at 260 nm" ) );
   EXPECT_NEAR( r.data["coefficients"].toArray()[1].toDouble(), 1.18423e-07, 3.0e-8 );
}

TEST_F( RotorCalibrationRun, RefusesDataAndRegionsThatCannotBeUsed )
{
   const data::Run source = data::usable();
   serve( source );
   QJsonObject other    = regions( source );
   other["regions"]     = QJsonObject{ { "5.A.260", QJsonObject{ { "top", QJsonArray{ 5, 6, 1, 2 } } } } };
   US_GmpFitmenResult r = run( "calculate", other );
   EXPECT_EQ( r.outcome, O::Invalid );
   EXPECT_EQ( r.message, "The run has no triple 5.A.260." );
   EXPECT_FALSE( r.data.contains( "coefficients" ) );

   const QJsonObject scans{ { "experiment_id", 7 } };
   const auto        listed = [&]( const QString& filename )
   {
      script.rows["get_rawDataIDs"] = { { 100, "label", filename } };
      return run( "scans", scans );
   };
   EXPECT_EQ( listed( "Cal-run.RA.1.A.260.auc" ).reason, "data_type" );
   EXPECT_EQ( listed( "../../x.auc" ).reason, "data" );
   // The file holds cell 1
   EXPECT_EQ( listed( "Cal-run.RI.2.A.260.auc" ).reason, "data" );
   script.rows["get_rawDataIDs"] = { { 100, "", "r.RI.1.A.260.auc" }, { 101, "", "r.RI.1.A.260.auc" } };
   EXPECT_EQ( run( "scans", scans ).reason, "data" );
   script.rows["get_rawDataIDs"].clear();
   for ( int i = 1; i <= 65; i++ )
   {
      script.rows["get_rawDataIDs"] << QVariantList{ i, "", QString( "r.RI.1.A.%1.auc" ).arg( 200 + i ) };
   }
   EXPECT_EQ( run( "scans", scans ).reason, "too_large" );

   script.rows["get_rawDataIDs"] = { { 999, "", "r.RI.1.A.260.auc" } };
   EXPECT_EQ( run( "scans", scans ).outcome, O::Failed );
   QFile broken( dir.filePath( "998" ) );
   ASSERT_TRUE( broken.open( QIODevice::WriteOnly ) );
   broken.write( "not raw data" );
   broken.close();
   script.rows["get_rawDataIDs"] = { { 998, "", "r.RI.1.A.260.auc" } };
   EXPECT_EQ( run( "scans", scans ).outcome, O::Failed );
   EXPECT_TRUE( QDir( work.path() ).isEmpty() );
   script.noRows << "get_rawDataIDs";
   EXPECT_EQ( run( "scans", scans ).reason, "no_data" );
   script.noRows.clear();
   script.failing << "get_rawDataIDs";
   EXPECT_EQ( run( "scans", scans ).outcome, O::Failed );
   ON_CALL( script.db, lastErrno() ).WillByDefault( ::testing::Return( static_cast<int>( IUS_DB2::NOTPERMITTED ) ) );
   EXPECT_EQ( run( "scans", scans ).reason, "not_permitted" );
}

TEST( RotorCalibrationRequest, RefusesMalformedRequests )
{
   const QByteArray start = "{\"experiment_id\":1,\"rotor\":\"R\",";
   EXPECT_TRUE( refusal( "save", "{}" ).startsWith( "unknown command" ) );
   EXPECT_TRUE( refusal( "scans", "[]" ).contains( "not a JSON object" ) );
   EXPECT_TRUE( refusal( "scans", "{\"experiment_id\":1,\"rotor\":\"R\"}" ).startsWith( "unknown field" ) );
   for ( const char* id : { "0", "-1", "1.5", "\"1\"", "null" } )
   {
      EXPECT_TRUE( refusal( "scans", QByteArray( "{\"experiment_id\":" ) + id + "}" ).startsWith( "experiment_id" ) );
   }
   EXPECT_EQ( refusal( "scans", "{\"experiment_id\":1}" ), "accepted" );
   EXPECT_TRUE( refusal( "scans", "{\"experiment_id\":1,\"max_points\":100000}" ).startsWith( "max_points" ) );
   EXPECT_TRUE( refusal( "scans", "{\"experiment_id\":1,\"scans_per_speed\":0}" ).startsWith( "scans_per_speed" ) );
   EXPECT_TRUE( refusal( "calculate", "{\"experiment_id\":1,\"rotor\":\"a\\nb\",\"regions\":{}}" ).startsWith( "rotor" ) );
   EXPECT_TRUE( refusal( "calculate", start + "\"regions\":{},\"mask\":{}}" ).startsWith( "give either" ) );
   EXPECT_TRUE( refusal( "calculate", start + "\"regions\":{}}" ).startsWith( "regions must name" ) );
   EXPECT_TRUE( refusal( "calculate", start + "\"regions\":{\"1/A\":{\"top\":[5,6,1,2]}}}" ).startsWith( "regions must be" ) );
   EXPECT_TRUE( refusal( "calculate", start + "\"regions\":{\"1.A.260\":{}}}" ).startsWith( "regions must be" ) );
   for ( const char* bad : { "[5,6,1]", "[6,5,1,2]", "[5,6,2,1]", "[5,6,1,\"2\"]", "[5,6,1,1e99]", "5" } )
   {
      EXPECT_TRUE(
         refusal( "calculate", start + "\"regions\":{\"1.A.260\":{\"top\":" + bad + "}}}" ).startsWith( "the top region" ) )
         << bad;
   }
   EXPECT_EQ( refusal( "calculate", start + "\"regions\":{\"1.A.260\":{\"top\":[5,6,1,2]}}}" ), "accepted" );
   const QByteArray mask = start + "\"mask\":{\"region\":[5,6,1,2],\"min_rpm\":0,\"dividers\":";
   EXPECT_EQ( refusal( "calculate", mask + "[5.5]}}" ), "accepted" );
   EXPECT_TRUE( refusal( "calculate", mask + "[]}}" ).startsWith( "dividers" ) );
   EXPECT_TRUE( refusal( "calculate", mask + "[1,2,3,4,5,6,7,8,9,10,11,12,13]}}" ).startsWith( "dividers" ) );
}
