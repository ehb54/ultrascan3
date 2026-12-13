// Chromatic aberration in the headless export, as the live update applies it
#include "us_optima_export.h"

#include <gtest/gtest.h>

#include <QJsonValue>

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
