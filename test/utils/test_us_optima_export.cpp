// Chromatic aberration in the headless export, as the live update applies it
#include "us_optima_export.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QJsonValue>
#include <QTemporaryDir>

namespace
{
US_DataIO::RawData triple( double wavelength )
{
   US_DataIO::RawData d;
   d.type[0] = 'R';
   d.type[1] = 'I';
   d.xvalues = { 6.0, 6.5, 7.0 };
   US_DataIO::Scan s;
   s.wavelength = wavelength;
   d.scanData << s;
   return d;
}
} // namespace

TEST( US_OptimaExport, ChromaticTableComesFromTheRequestBeforeTheConfig )
{
   const QJsonObject inst{ { "chromatic_aberration", "(280,0.5)" } };
   EXPECT_EQ( US_OptimaExport::chromaticFor( QJsonObject{ { "chromatic_aberration", "(279,0) (280,0.002)" } }, inst ),
              "(279,0) (280,0.002)" );
   // Null: the instrument has none, so the config is not used
   EXPECT_EQ( US_OptimaExport::chromaticFor( QJsonObject{ { "chromatic_aberration", QJsonValue::Null } }, inst ), "" );
   EXPECT_EQ( US_OptimaExport::chromaticFor( QJsonObject(), inst ), "(280,0.5)" );
}

TEST( US_OptimaExport, ARequestTableCorrectsTheRadiiAsTheLiveUpdate )
{
   QVector<double> lambda, correction;
   US_OptimaExport::parseChromatic(
      US_OptimaExport::chromaticFor( QJsonObject{ { "chromatic_aberration", "(279,0) (280,0.002)" } }, QJsonObject() ),
      lambda, correction );
   ASSERT_EQ( correction.size(), 2 );
   QVector<US_DataIO::RawData> all{ triple( 280 ) };
   const QVector<double>       radii = all[0].xvalues;
   US_OptimaExport::applyCorrection( all, radii, lambda, correction );
   EXPECT_NEAR( all[0].xvalues[0], 5.998, 1e-9 );
   EXPECT_NEAR( all[0].xvalues[2], 6.998, 1e-9 );
}

TEST( US_OptimaExport, ANullRequestTableLeavesTheRadiiAndGivesNoCorrection )
{
   QVector<double> lambda, correction;
   US_OptimaExport::parseChromatic(
      US_OptimaExport::chromaticFor( QJsonObject{ { "chromatic_aberration", QJsonValue::Null } },
                                     QJsonObject{ { "chromatic_aberration", "(280,0.5)" } } ),
      lambda, correction );
   // No table: run() records correct_radii NO, as the live update sets correctRadii
   EXPECT_TRUE( correction.isEmpty() );
   QVector<US_DataIO::RawData> all{ triple( 280 ) };
   US_OptimaExport::applyCorrection( all, all[0].xvalues, lambda, correction );
   EXPECT_EQ( all[0].xvalues, QVector<double>( { 6.0, 6.5, 7.0 } ) );
}

TEST( US_OptimaExport, TheRequestNamesThePluginHostsInstanceId )
{
   // The handoff worker sends the instance ID of the plugin host; the connector file names the database
   QTemporaryDir root;
   ASSERT_TRUE( QDir( root.path() ).mkpath( "uslims3_val" ) );
   QFile f( root.filePath( "uslims3_val/instance-id" ) );
   ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
   f.write( "bb3493d4-d1ba-4da6-a3e8-df0d34ca2f78\n" );
   f.close();
   const QJsonObject config{ { "instance", "uslims3_val" }, { "plugin_state_root", root.path() } };
   QString           problem;
   EXPECT_TRUE( US_OptimaExport::sameInstance( config, "bb3493d4-d1ba-4da6-a3e8-df0d34ca2f78", problem ) ) << problem.toStdString();
   EXPECT_FALSE( US_OptimaExport::sameInstance( config, "5dfb0b53-e423-4901-be64-424b9a9efd93", problem ) );
   EXPECT_FALSE( US_OptimaExport::sameInstance( config, "uslims3_val", problem ) );
   EXPECT_FALSE( US_OptimaExport::sameInstance( QJsonObject{ { "instance", "uslims3_test" }, { "plugin_state_root", root.path() } },
                                                "bb3493d4-d1ba-4da6-a3e8-df0d34ca2f78", problem ) );
   EXPECT_TRUE( problem.contains( "instance-id" ) ) << problem.toStdString();
}

TEST( US_OptimaExport, TheHandoffRequestCarriesTheOptimaPassword )
{
   // The password is the instrument record's, sent by the handoff worker; the connector file names no secret file
   const QJsonObject inst{ { "instrument_id", 1 },
                           { "optima_db", QJsonObject{ { "host", "optima1" }, { "port", 5433 }, { "user", "aucuser" } } } };
   const QJsonObject request{ { "native_run_id", 9 }, { "staging_dir", "/tmp" }, { "optima_password", "pw-from-record" } };
   US_OptimaExport::Options o;
   QString                  problem;
   ASSERT_TRUE( US_OptimaExport::handoffOptions( request, inst, o, problem ) ) << problem.toStdString();
   EXPECT_EQ( o.host, "optima1" );
   EXPECT_EQ( o.port, 5433 );
   EXPECT_EQ( o.dbname, "AUC_DATA_DB" );
   EXPECT_EQ( o.user, "aucuser" );
   EXPECT_EQ( o.password, "pw-from-record" );
   EXPECT_EQ( o.runId, 9 );

   QJsonObject without = request;
   without.remove( "optima_password" );
   EXPECT_FALSE( US_OptimaExport::handoffOptions( without, inst, o, problem ) );
   EXPECT_TRUE( problem.contains( "optima_password" ) ) << problem.toStdString();

   // A refusal never repeats the password
   QJsonObject noHost{ { "instrument_id", 1 } };
   EXPECT_FALSE( US_OptimaExport::handoffOptions( request, noHost, o, problem ) );
   EXPECT_FALSE( problem.contains( "pw-from-record" ) ) << problem.toStdString();
}
