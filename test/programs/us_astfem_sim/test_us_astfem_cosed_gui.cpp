//! \file test_us_astfem_cosed_gui.cpp
// Verify US_Astfem_Sim ASTFVM, co-sedimenting/band-forming buffers, rotor stretch, and progress UI.

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLCDNumber>
#include <QLabel>
#include <QProgressBar>
#include <QTemporaryDir>
#include <QTextEdit>

#include <cmath>

#include "us3_gui_test_main.h"
#include "us_astfem_sim.h"
#include "us_buffer.h"
#include "us_constants.h"
#include "us_dataIO.h"
#include "us_db2.h"
#include "us_hardware.h"
#include "us_model.h"
#include "us_notify.h"
#include "us_settings.h"
#include "us_sim_cli.h"
#include "us_simparms.h"

namespace
{
void copyDirFiles( const QString& srcDirPath, const QString& dstDirPath )
{
   QDir srcDir( srcDirPath );
   if ( !srcDir.exists() )
   {
      return;
   }
   QDir().mkpath( dstDirPath );
   const QFileInfoList entries = srcDir.entryInfoList( QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot );
   for ( const QFileInfo& info : entries )
   {
      const QString dstPath = dstDirPath + "/" + info.fileName();
      if ( info.isDir() )
      {
         copyDirFiles( info.absoluteFilePath(), dstPath );
      }
      else
      {
         QFile::remove( dstPath );
         QFile::copy( info.absoluteFilePath(), dstPath );
      }
   }
}

US_Model makeTestModel()
{
   US_Model model;
   model.description = QStringLiteral( "Astfem Cosed Regression Model" );
   model.wavelength  = 280.0;
   model.components.resize( 1 );
   US_Model::SimulationComponent& sc = model.components[0];
   sc.name                           = QStringLiteral( "Analyte1" );
   sc.analyteGUID                    = QStringLiteral( "00000000-0000-0000-0000-000000000011" );
   sc.s                              = 4.0e-13;
   sc.D                              = 5.0e-7;
   sc.vbar20                         = TYPICAL_VBAR;
   sc.signal_concentration           = 1.0;
   sc.molar_concentration            = 1.0e-5;
   return model;
}

US_Model makeBoundaryModel()
{
   US_Model model        = makeTestModel();
   model.components[0].s = 8.0e-13;
   return model;
}

US_Buffer makeNonWaterBuffer( double compressibility = 0.0, bool withZeroIncCosed = false )
{
   US_Buffer buf;
   buf.description     = QStringLiteral( "Dense Viscous Buffer" );
   buf.GUID            = QStringLiteral( "00000000-0000-0000-0000-000000000023" );
   buf.density         = 1.03;
   buf.viscosity       = 1.30;
   buf.compressibility = compressibility;
   buf.manual          = true;
   if ( withZeroIncCosed )
   {
      US_CosedComponent cc;
      cc.name          = QStringLiteral( "ZeroIncSolute" );
      cc.GUID          = QStringLiteral( "00000000-0000-0000-0000-000000000034" );
      cc.s_coeff       = 0.0;
      cc.d_coeff       = 1.2e-5;
      cc.vbar          = 0.30;
      cc.conc          = 0.5;
      cc.overlaying    = false;
      cc.dens_coeff[0] = 1.03;
      cc.visc_coeff[0] = 1.30;
      buf.cosed_component << cc;
   }
   return buf;
}

double boundaryMidpoint( const US_DataIO::RawData& raw, int scanIdx )
{
   const int nscans = static_cast<int>( raw.scanData.size() );
   const int npts   = static_cast<int>( raw.xvalues.size() );
   if ( scanIdx < 0 || scanIdx >= nscans || npts <= 35 )
   {
      return -1.0;
   }
   // Skip the 30 pre-meniscus air points and the meniscus spike at index 30.
   // Use an interior plateau average well before bottom back-diffusion.
   const int p0   = 31;
   double    plat = 0.0;
   int       cnt  = 0;
   for ( int p = p0; p < npts; p++ )
   {
      const double r = raw.xvalues[p];
      if ( r >= 6.6 && r <= 6.85 )
      {
         plat += raw.value( scanIdx, p );
         cnt++;
      }
   }
   if ( cnt == 0 || plat <= 0.0 )
   {
      return -1.0;
   }
   plat /= static_cast<double>( cnt );
   const double half = 0.5 * plat;

   for ( int p = p0 + 1; p < npts; p++ )
   {
      const double v0 = raw.value( scanIdx, p - 1 );
      const double v1 = raw.value( scanIdx, p );
      if ( v0 < half && v1 >= half )
      {
         const double frac = ( half - v0 ) / ( v1 - v0 );
         return raw.xvalues[p - 1] + frac * ( raw.xvalues[p] - raw.xvalues[p - 1] );
      }
   }
   return -1.0;
}

double maxAbsProfileDiff( const US_DataIO::RawData& a, const US_DataIO::RawData& b, int scanIdx )
{
   const int npts = static_cast<int>( a.xvalues.size() );
   if ( a.xvalues.size() != b.xvalues.size() || scanIdx >= static_cast<int>( a.scanData.size() ) ||
        scanIdx >= static_cast<int>( b.scanData.size() ) )
   {
      return 1.0e9;
   }
   double maxDiff = 0.0;
   // Compare the sedimentation boundary and plateau region (skipping meniscus spike and bottom pileup).
   for ( int p = 32; p < npts; p++ )
   {
      if ( a.xvalues[p] > 7.0 )
      {
         break;
      }
      maxDiff = qMax( maxDiff, std::abs( a.value( scanIdx, p ) - b.value( scanIdx, p ) ) );
   }
   return maxDiff;
}

US_Buffer makeCosedBuffer()
{
   US_Buffer buf;
   buf.description = QStringLiteral( "Sucrose Cosed Buffer" );
   buf.GUID        = QStringLiteral( "00000000-0000-0000-0000-000000000022" );
   buf.density     = DENS_20W;
   buf.viscosity   = VISC_20W;
   buf.manual      = true;

   US_CosedComponent cc;
   cc.name          = QStringLiteral( "Sucrose" );
   cc.GUID          = QStringLiteral( "00000000-0000-0000-0000-000000000033" );
   cc.s_coeff       = 0.0;
   cc.d_coeff       = 1.2e-5;
   cc.vbar          = 0.30;
   cc.conc          = 0.5;
   cc.overlaying    = true;
   cc.dens_coeff[0] = DENS_20W;
   cc.dens_coeff[2] = 0.04;
   cc.visc_coeff[0] = VISC_20W;
   cc.visc_coeff[2] = 0.08;
   buf.cosed_component << cc;
   return buf;
}

US_Buffer makeIdealBuffer()
{
   US_Buffer buf;
   buf.description = QStringLiteral( "Water Ideal Buffer" );
   buf.GUID        = QStringLiteral( "00000000-0000-0000-0000-000000000021" );
   buf.density     = DENS_20W;
   buf.viscosity   = VISC_20W;
   buf.manual      = false;
   return buf;
}

US_SimulationParameters makeParams( US_SimulationParameters::MeshType mesh, const QVector<QPair<int, int>>& speedScans )
{
   US_SimulationParameters sp;
   sp.simpoints         = 100;
   sp.radial_resolution = 0.005;
   sp.meniscus          = 5.8;
   sp.bottom            = 7.2;
   sp.bottom_position   = 7.2;
   sp.meshType          = mesh;
   sp.gridType          = US_SimulationParameters::MOVING;
   sp.band_forming      = false;
   sp.band_volume       = 0.0;
   sp.speed_step.resize( speedScans.size() );
   for ( int ii = 0; ii < speedScans.size(); ii++ )
   {
      US_SimulationParameters::SpeedProfile& step = sp.speed_step[ii];
      step.rotorspeed                             = speedScans[ii].first;
      step.set_speed                              = speedScans[ii].first;
      step.avg_speed                              = static_cast<double>( speedScans[ii].first );
      step.scans                                  = speedScans[ii].second;
      step.duration_hours                         = 0;
      step.duration_minutes                       = 25.0;
      step.delay_hours                            = 0;
      step.delay_minutes                          = 2.0;
      step.acceleration                           = 400;
      step.acceleration_flag                      = true;
   }
   return sp;
}

QString firstAucFile( const QString& dirPath )
{
   QDir              dir( dirPath );
   const QStringList aucs = dir.entryList( QStringList{ QStringLiteral( "*.auc" ) }, QDir::Files );
   return aucs.isEmpty() ? QString() : dir.filePath( aucs.first() );
}

QLCDNumber* findScanLcd( const US_Astfem_Sim& sim )
{
   // time=7 digits, speed=6 digits, scan=5 digits, component=7 digits
   for ( QLCDNumber* lcd : sim.findChildren<QLCDNumber*>() )
   {
      if ( lcd->digitCount() == 5 )
      {
         return lcd;
      }
   }
   return nullptr;
}
} // namespace

class US_AstfemCosedGuiTest : public QObject
{
      Q_OBJECT

      QTemporaryDir scratch;
      QString       modelPath;
      QString       cosedBufferPath;
      QString       idealBufferPath;

   private slots:
      void initTestCase()
      {
         QVERIFY( scratch.isValid() );
         US_Settings::set_default_data_location_override( 2 );
         qApp->setProperty( US_Notify::HeadlessProperty, true );

#ifdef US3_SOURCE_ETC_DIR
         copyDirFiles( QStringLiteral( US3_SOURCE_ETC_DIR ), US_Settings::etcDir() );
#endif
         QVERIFY2( QFile::exists( US_Settings::etcDir() + "/abstractCenterpieces.xml" ),
                   "abstractCenterpieces.xml must exist in test etcDir" );

         modelPath       = scratch.filePath( "model.xml" );
         cosedBufferPath = scratch.filePath( "cosed_buffer.xml" );
         idealBufferPath = scratch.filePath( "ideal_buffer.xml" );

         QCOMPARE( makeTestModel().write( modelPath ), static_cast<int>( IUS_DB2::OK ) );
         QVERIFY( makeCosedBuffer().writeToDisk( cosedBufferPath ) );
         QVERIFY( makeIdealBuffer().writeToDisk( idealBufferPath ) );
      }

      void cosedBufferSelectsAstfvmAndPreservesAtRestStretch()
      {
         // Save simparams with ASTFEM to verify cosed buffer promotes ASTFVM,
         // plus rotor calibration 1 and band-forming centerpiece index 6.
         const QString spPath = scratch.filePath( "sp_single.xml" );
         QVERIFY( makeParams( US_SimulationParameters::ASTFEM, { { 40000, 4 } } ).save_simparms( spPath ) == 0 );

         const QString outDir1 = scratch.filePath( "run1" );
         const QString outDir2 = scratch.filePath( "run2" );
         QVERIFY( QDir().mkpath( outDir1 ) );
         QVERIFY( QDir().mkpath( outDir2 ) );

         US_SimCliArgs args;
         args.given       = true;
         args.no_db       = true;
         args.errors_cl   = true;
         args.close       = true;
         args.start       = true;
         args.movie       = true;
         args.model       = modelPath;
         args.buffer      = cosedBufferPath;
         args.simparams   = spPath;
         args.rotor       = QStringLiteral( "1" );
         args.centerpiece = 6; // Epon 2-channel band forming (bottom 7.2)
         args.guid_seed   = QStringLiteral( "cosed-gui-test-1" );
         args.edit_stamp  = QStringLiteral( "2401010000" );
         args.save        = outDir1;

         US_Astfem_Sim sim;
         QCOMPARE( sim.init_from_args( args ), 0 );

         auto* statusBox = sim.findChild<QTextEdit*>();
         QVERIFY( statusBox != nullptr );
         QVERIFY2( statusBox->toPlainText().contains( QStringLiteral( "ASTFVM" ) ), qPrintable( statusBox->toPlainText() ) );

         auto* bar = sim.findChild<QProgressBar*>();
         QVERIFY( bar != nullptr );
         QVERIFY( bar->maximum() >= 4 );
         QCOMPARE( bar->value(), bar->maximum() );

         QLCDNumber* scanLcd = findScanLcd( sim );
         QVERIFY( scanLcd != nullptr );
         QCOMPARE( scanLcd->intValue(), 4 );

         const QString auc1 = firstAucFile( outDir1 );
         QVERIFY( !auc1.isEmpty() );
         US_DataIO::RawData raw1;
         QCOMPARE( US_DataIO::readRawData( auc1, raw1 ), US_DataIO::OK );
         QCOMPARE( raw1.scanCount(), 4 );
         QVERIFY( raw1.pointCount() > 30 );

         // Verify rotor stretch applied once from rotor calibration "1".
         QMap<QString, QString> rotorMap;
         QVERIFY( US_Hardware::readRotorMap( nullptr, rotorMap ) );
         double coeffs[2] = { 0.0, 0.0 };
         QVERIFY( US_Hardware::rotorValues( QStringLiteral( "1" ), rotorMap, coeffs ) );
         const double expectedStretch = coeffs[0] * 40000.0 + coeffs[1] * 40000.0 * 40000.0;
         QVERIFY( expectedStretch > 0.005 );

         // save_xla prepends 30 points ahead of the stretched meniscus.
         QVERIFY( std::abs( raw1.xvalues[30] - ( 5.8 + expectedStretch ) ) < 1.0e-5 );
         QVERIFY( std::abs( raw1.xvalues.last() - ( 7.2 + expectedStretch ) ) < 0.006 );

         for ( int s = 0; s < raw1.scanCount(); s++ )
         {
            for ( int p = 0; p < raw1.pointCount(); p++ )
            {
               QVERIFY( std::isfinite( raw1.value( s, p ) ) );
            }
         }

         // Running a second simulation on the same instance must apply stretch identically
         // (no double-stretch corruption of stored at-rest meniscus/bottom).
         args.save = outDir2;
         QCOMPARE( sim.init_from_args( args ), 0 );
         QCOMPARE( scanLcd->intValue(), 4 );

         const QString auc2 = firstAucFile( outDir2 );
         QVERIFY( !auc2.isEmpty() );
         US_DataIO::RawData raw2;
         QCOMPARE( US_DataIO::readRawData( auc2, raw2 ), US_DataIO::OK );
         QCOMPARE( raw2.xvalues.size(), raw1.xvalues.size() );
         QVERIFY( std::abs( raw2.xvalues[30] - raw1.xvalues[30] ) < 1.0e-12 );
         QVERIFY( std::abs( raw2.xvalues.last() - raw1.xvalues.last() ) < 1.0e-12 );
         for ( int p = 30; p < raw1.pointCount(); p++ )
         {
            QVERIFY( std::abs( raw2.value( 2, p ) - raw1.value( 2, p ) ) < 1.0e-5 );
         }
      }

      void multiSpeedAstfvmSimulatesAllSpeeds()
      {
         const QString spPath = scratch.filePath( "sp_multi.xml" );
         QVERIFY( makeParams( US_SimulationParameters::ASTFVM, { { 30000, 2 }, { 45000, 2 } } ).save_simparms( spPath ) == 0 );

         const QString outBase = scratch.filePath( "multi" );
         QVERIFY( QDir().mkpath( outBase ) );

         US_SimCliArgs args;
         args.given     = true;
         args.no_db     = true;
         args.errors_cl = true;
         args.close     = true;
         args.start     = true;
         args.model     = modelPath;
         args.buffer    = cosedBufferPath;
         args.simparams = spPath;
         args.guid_seed = QStringLiteral( "cosed-gui-test-multi" );
         args.save      = outBase;

         US_Astfem_Sim sim;
         QCOMPARE( sim.init_from_args( args ), 0 );

         const QString dir1 = outBase + QStringLiteral( "-030000" );
         const QString dir2 = outBase + QStringLiteral( "-045000" );
         const QString auc1 = firstAucFile( dir1 );
         const QString auc2 = firstAucFile( dir2 );
         QVERIFY( !auc1.isEmpty() );
         QVERIFY( !auc2.isEmpty() );

         US_DataIO::RawData raw1;
         US_DataIO::RawData raw2;
         QCOMPARE( US_DataIO::readRawData( auc1, raw1 ), US_DataIO::OK );
         QCOMPARE( US_DataIO::readRawData( auc2, raw2 ), US_DataIO::OK );
         QCOMPARE( raw1.scanCount(), 2 );
         QCOMPARE( raw2.scanCount(), 2 );
         QVERIFY( raw2.scanData[1].seconds > raw1.scanData[0].seconds );

         auto maxInteriorVal = []( const US_DataIO::RawData& raw, int scanIdx )
         {
            const int npts = static_cast<int>( raw.xvalues.size() );
            double    mx   = 0.0;
            for ( int p = 31; p < npts; p++ )
            {
               const double v = raw.value( scanIdx, p );
               if ( !std::isfinite( v ) )
               {
                  return -1.0;
               }
               mx = qMax( mx, v );
            }
            return mx;
         };

         const double max1 = maxInteriorVal( raw1, 0 );
         const double max2 = maxInteriorVal( raw2, 1 );
         QVERIFY( max1 > 0.1 );
         QVERIFY( max2 > 0.1 );

         // Verify boundary sedimentation progresses from speed 1 to speed 2
         // (concentration near the meniscus depletes while the boundary advances).
         auto meanBand = []( const US_DataIO::RawData& raw, int scanIdx, double rLo, double rHi )
         {
            const int npts = static_cast<int>( raw.xvalues.size() );
            double    sum  = 0.0;
            int       n    = 0;
            for ( int p = 31; p < npts; p++ )
            {
               const double r = raw.xvalues[p];
               if ( r >= rLo && r <= rHi )
               {
                  sum += raw.value( scanIdx, p );
                  n++;
               }
            }
            return n > 0 ? ( sum / n ) : -1.0;
         };
         const double menConc1 = meanBand( raw1, 0, 5.82, 5.90 );
         const double menConc2 = meanBand( raw2, 1, 5.82, 5.90 );
         QVERIFY( menConc1 > 0.0 );
         QVERIFY( menConc2 >= 0.0 );
         QVERIFY2(
            menConc2 < menConc1,
            qPrintable(
               QStringLiteral( "Expected meniscus depletion across speeds: s1=%1 s2=%2" ).arg( menConc1 ).arg( menConc2 ) ) );
      }

      void nonWaterBufferAstfvmMatchesAstfem()
      {
         const QString bModelPath      = scratch.filePath( "model_boundary.xml" );
         const QString nonWaterBufPath = scratch.filePath( "buf_nonwater.xml" );
         const QString compBufPath     = scratch.filePath( "buf_comp.xml" );
         const QString zeroCosedPath   = scratch.filePath( "buf_zero_cosed.xml" );
         const QString spFemPath       = scratch.filePath( "sp_nonwater_fem.xml" );
         const QString spFvmPath       = scratch.filePath( "sp_nonwater_fvm.xml" );

         QCOMPARE( makeBoundaryModel().write( bModelPath ), static_cast<int>( IUS_DB2::OK ) );
         QVERIFY( makeNonWaterBuffer( 0.0, false ).writeToDisk( nonWaterBufPath ) );
         QVERIFY( makeNonWaterBuffer( 1.0e-10, false ).writeToDisk( compBufPath ) );
         QVERIFY( makeNonWaterBuffer( 0.0, true ).writeToDisk( zeroCosedPath ) );

         US_SimulationParameters spFem        = makeParams( US_SimulationParameters::ASTFEM, { { 45000, 4 } } );
         spFem.radial_resolution              = 0.002;
         spFem.speed_step[0].duration_minutes = 60.0;
         QVERIFY( spFem.save_simparms( spFemPath ) == 0 );

         US_SimulationParameters spFvm = spFem;
         spFvm.meshType                = US_SimulationParameters::ASTFVM;
         QVERIFY( spFvm.save_simparms( spFvmPath ) == 0 );

         auto runCase = [&]( const QString& tag, const QString& bufPath, const QString& spPath, US_DataIO::RawData& outRaw )
         {
            const QString outDir = scratch.filePath( tag );
            QVERIFY( QDir().mkpath( outDir ) );
            US_SimCliArgs args;
            args.given     = true;
            args.no_db     = true;
            args.errors_cl = true;
            args.close     = true;
            args.start     = true;
            args.model     = bModelPath;
            args.buffer    = bufPath;
            args.simparams = spPath;
            args.guid_seed = QStringLiteral( "nonwater-" ) + tag;
            args.save      = outDir;

            US_Astfem_Sim sim;
            QCOMPARE( sim.init_from_args( args ), 0 );
            const QString auc = firstAucFile( outDir );
            QVERIFY( !auc.isEmpty() );
            QCOMPARE( US_DataIO::readRawData( auc, outRaw ), US_DataIO::OK );
         };

         US_DataIO::RawData rawFem;
         US_DataIO::RawData rawFvmIdeal;
         US_DataIO::RawData rawFvmComp;
         US_DataIO::RawData rawFvmZeroCosed;

         runCase( QStringLiteral( "fem" ), nonWaterBufPath, spFemPath, rawFem );
         runCase( QStringLiteral( "fvm_ideal" ), nonWaterBufPath, spFvmPath, rawFvmIdeal );
         runCase( QStringLiteral( "fvm_comp" ), compBufPath, spFemPath, rawFvmComp );
         runCase( QStringLiteral( "fvm_zero_cosed" ), zeroCosedPath, spFemPath, rawFvmZeroCosed );

         const int    lastScan = rawFem.scanCount() - 1;
         const double midFem   = boundaryMidpoint( rawFem, lastScan );
         const double midIdeal = boundaryMidpoint( rawFvmIdeal, lastScan );
         const double midComp  = boundaryMidpoint( rawFvmComp, lastScan );
         const double midCosed = boundaryMidpoint( rawFvmZeroCosed, lastScan );

         QVERIFY( midFem > 5.9 );
         QVERIFY2( std::abs( midIdeal - midFem ) < 0.003,
                   qPrintable(
                      QStringLiteral( "Explicit ASTFVM midpoint mismatch: astfvm=%1 astfem=%2" ).arg( midIdeal ).arg( midFem ) ) );
         QVERIFY2(
            std::abs( midComp - midFem ) < 0.003,
            qPrintable(
               QStringLiteral( "Compressible ASTFVM midpoint mismatch: astfvm=%1 astfem=%2" ).arg( midComp ).arg( midFem ) ) );
         QVERIFY2(
            std::abs( midCosed - midFem ) < 0.003,
            qPrintable(
               QStringLiteral( "Zero-inc cosed ASTFVM midpoint mismatch: astfvm=%1 astfem=%2" ).arg( midCosed ).arg( midFem ) ) );

         const double diffIdeal = maxAbsProfileDiff( rawFvmIdeal, rawFem, lastScan );
         const double diffComp  = maxAbsProfileDiff( rawFvmComp, rawFem, lastScan );
         const double diffCosed = maxAbsProfileDiff( rawFvmZeroCosed, rawFem, lastScan );
         QVERIFY2( diffIdeal < 0.03, qPrintable( QStringLiteral( "Explicit ASTFVM max diff: %1" ).arg( diffIdeal ) ) );
         QVERIFY2( diffComp < 0.03, qPrintable( QStringLiteral( "Compressible ASTFVM max diff: %1" ).arg( diffComp ) ) );
         QVERIFY2( diffCosed < 0.03, qPrintable( QStringLiteral( "Zero-inc cosed ASTFVM max diff: %1" ).arg( diffCosed ) ) );
      }

      void stretchedRotorAstfvmMatchesAstfem()
      {
         const QString bModelPath = scratch.filePath( "model_stretch.xml" );
         const QString spFemPath  = scratch.filePath( "sp_stretch_fem.xml" );
         const QString spFvmPath  = scratch.filePath( "sp_stretch_fvm.xml" );
         QCOMPARE( makeBoundaryModel().write( bModelPath ), static_cast<int>( IUS_DB2::OK ) );

         US_SimulationParameters spFem        = makeParams( US_SimulationParameters::ASTFEM, { { 45000, 4 } } );
         spFem.radial_resolution              = 0.002;
         spFem.speed_step[0].duration_minutes = 60.0;
         QVERIFY( spFem.save_simparms( spFemPath ) == 0 );

         US_SimulationParameters spFvm = spFem;
         spFvm.meshType                = US_SimulationParameters::ASTFVM;
         QVERIFY( spFvm.save_simparms( spFvmPath ) == 0 );

         QMap<QString, QString> rotorMap;
         QVERIFY( US_Hardware::readRotorMap( nullptr, rotorMap ) );
         double coeffs[2] = { 0.0, 0.0 };
         QVERIFY( US_Hardware::rotorValues( QStringLiteral( "1" ), rotorMap, coeffs ) );
         const double expectedStretch = coeffs[0] * 45000.0 + coeffs[1] * 45000.0 * 45000.0;
         QVERIFY( std::abs( expectedStretch - 0.017 ) < 0.001 );

         auto runStretched = [&]( const QString& tag, const QString& spPath, US_DataIO::RawData& outRaw )
         {
            const QString outDir = scratch.filePath( tag );
            QVERIFY( QDir().mkpath( outDir ) );
            US_SimCliArgs args;
            args.given     = true;
            args.no_db     = true;
            args.errors_cl = true;
            args.close     = true;
            args.start     = true;
            args.model     = bModelPath;
            args.buffer    = idealBufferPath;
            args.simparams = spPath;
            args.rotor     = QStringLiteral( "1" );
            args.guid_seed = QStringLiteral( "stretch-" ) + tag;
            args.save      = outDir;

            US_Astfem_Sim sim;
            QCOMPARE( sim.init_from_args( args ), 0 );
            const QString auc = firstAucFile( outDir );
            QVERIFY( !auc.isEmpty() );
            QCOMPARE( US_DataIO::readRawData( auc, outRaw ), US_DataIO::OK );
         };

         US_DataIO::RawData rawFem;
         US_DataIO::RawData rawFvm;
         runStretched( QStringLiteral( "stretch_fem" ), spFemPath, rawFem );
         runStretched( QStringLiteral( "stretch_fvm" ), spFvmPath, rawFvm );

         QVERIFY( std::abs( rawFvm.xvalues[30] - ( 5.8 + expectedStretch ) ) < 1.0e-5 );
         QVERIFY( std::abs( rawFem.xvalues[30] - rawFvm.xvalues[30] ) < 1.0e-6 );

         const int    lastScan = rawFem.scanCount() - 1;
         const double midFem   = boundaryMidpoint( rawFem, lastScan );
         const double midFvm   = boundaryMidpoint( rawFvm, lastScan );
         QVERIFY( midFem > 5.9 );
         QVERIFY2(
            std::abs( midFvm - midFem ) < 0.002,
            qPrintable( QStringLiteral( "Stretched rotor midpoint mismatch: astfvm=%1 astfem=%2" ).arg( midFvm ).arg( midFem ) ) );
      }

      void replacingCosedBufferResetsAutoSelectedAstfvm()
      {
         const QString spFemPath = scratch.filePath( "sp_reset_fem.xml" );
         const QString spFvmPath = scratch.filePath( "sp_reset_fvm.xml" );
         QVERIFY( makeParams( US_SimulationParameters::ASTFEM, { { 45000, 2 } } ).save_simparms( spFemPath ) == 0 );
         QVERIFY( makeParams( US_SimulationParameters::ASTFVM, { { 45000, 2 } } ).save_simparms( spFvmPath ) == 0 );

         // Auto-selected ASTFVM from cosed buffer reverts to ASTFEM when replaced by an ideal buffer.
         {
            US_Astfem_Sim sim;
            US_SimCliArgs args;
            args.given     = true;
            args.no_db     = true;
            args.errors_cl = true;
            args.close     = true;
            args.start     = false;
            args.model     = modelPath;
            args.buffer    = cosedBufferPath;
            args.simparams = spFemPath;
            QCOMPARE( sim.init_from_args( args ), 0 );

            auto* statusBox = sim.findChild<QTextEdit*>();
            QVERIFY( statusBox != nullptr );
            QVERIFY( statusBox->toPlainText().contains( QStringLiteral( "ASTFVM" ) ) );

            US_SimCliArgs bufOnly;
            bufOnly.given     = true;
            bufOnly.no_db     = true;
            bufOnly.errors_cl = true;
            bufOnly.close     = true;
            bufOnly.start     = false;
            bufOnly.buffer    = idealBufferPath;
            QCOMPARE( sim.init_from_args( bufOnly ), 0 );
            QVERIFY2( statusBox->toPlainText().contains( QStringLiteral( "ASTFEM" ) ), qPrintable( statusBox->toPlainText() ) );
         }

         // Explicit ASTFVM from simparams is preserved when replacing cosed buffer with an ideal buffer.
         {
            US_Astfem_Sim sim;
            US_SimCliArgs args;
            args.given     = true;
            args.no_db     = true;
            args.errors_cl = true;
            args.close     = true;
            args.start     = false;
            args.model     = modelPath;
            args.buffer    = cosedBufferPath;
            args.simparams = spFvmPath;
            QCOMPARE( sim.init_from_args( args ), 0 );

            auto* statusBox = sim.findChild<QTextEdit*>();
            QVERIFY( statusBox != nullptr );
            QVERIFY( statusBox->toPlainText().contains( QStringLiteral( "ASTFVM" ) ) );

            US_SimCliArgs bufOnly;
            bufOnly.given     = true;
            bufOnly.no_db     = true;
            bufOnly.errors_cl = true;
            bufOnly.close     = true;
            bufOnly.start     = false;
            bufOnly.buffer    = idealBufferPath;
            QCOMPARE( sim.init_from_args( bufOnly ), 0 );
            QVERIFY2( statusBox->toPlainText().contains( QStringLiteral( "ASTFVM" ) ), qPrintable( statusBox->toPlainText() ) );
         }
      }

      void astfemRestoresProgressAndDoesNotIncrementScanInUpdateTime()
      {
         const QString spPath = scratch.filePath( "sp_astfem.xml" );
         QVERIFY( makeParams( US_SimulationParameters::ASTFEM, { { 45000, 4 } } ).save_simparms( spPath ) == 0 );

         US_SimCliArgs args;
         args.given     = true;
         args.no_db     = true;
         args.errors_cl = true;
         args.close     = true;
         args.start     = true;
         args.movie     = false;
         args.model     = modelPath;
         args.buffer    = idealBufferPath;
         args.simparams = spPath;

         US_Astfem_Sim sim;
         QCOMPARE( sim.init_from_args( args ), 0 );

         auto* statusBox = sim.findChild<QTextEdit*>();
         QVERIFY( statusBox != nullptr );
         QVERIFY2( statusBox->toPlainText().contains( QStringLiteral( "ASTFEM" ) ), qPrintable( statusBox->toPlainText() ) );

         auto* bar = sim.findChild<QProgressBar*>();
         QVERIFY( bar != nullptr );
         QCOMPARE( bar->maximum(), 100 );
         QCOMPARE( bar->value(), 100 );

         QLCDNumber* scanLcd = findScanLcd( sim );
         QVERIFY( scanLcd != nullptr );
         QCOMPARE( scanLcd->intValue(), 0 );

         // With movie enabled, lcd_scan must only reflect actual movie frames, not update_time().
         args.movie = true;
         QCOMPARE( sim.init_from_args( args ), 0 );
         QCOMPARE( bar->value(), 100 );
         QVERIFY( scanLcd->intValue() > 0 );
      }
};

US3_GUI_TEST_MAIN( US_AstfemCosedGuiTest )

#include "test_us_astfem_cosed_gui.moc"
