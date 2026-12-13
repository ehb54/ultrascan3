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
