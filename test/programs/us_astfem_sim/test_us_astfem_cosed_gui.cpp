//! \file test_us_astfem_cosed_gui.cpp
// Verify US_Astfem_Sim ASTFVM, co-sedimenting/band-forming buffers, rotor stretch, and progress UI.

#include <QApplication>
#include <QComboBox>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLCDNumber>
#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QTimer>
#include <QXmlStreamReader>

#include <cmath>

#include "qwt_counter.h"
#include "us3_gui_test_main.h"
#include "us_astfem_sim.h"
#include "us_buffer.h"
#include "us_clipdata.h"
#include "us_constants.h"
#include "us_dataIO.h"
#include "us_db2.h"
#include "us_hardware.h"
#include "us_model.h"
#include "us_model_gui.h"
#include "us_notify.h"
#include "us_settings.h"
#include "us_sim_cli.h"
#include "us_sim_params_gui.h"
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

class RecordingNotifier : public US_Notifier
{
   public:
      void notify( Kind, QWidget*, const QString& title, const QString& text ) override
      {
         messages << title + ": " + text;
      }

      QStringList messages;
};

QPushButton* findButtonByText( QWidget& root, const QString& text )
{
   for ( QPushButton* button : root.findChildren<QPushButton*>() )
   {
      if ( button->text() == text )
      {
         return button;
      }
   }
   return nullptr;
}

US_Model makeReactingModel()
{
   US_Model model;
   model.description = QStringLiteral( "Monomer-Dimer Reacting Model" );
   model.wavelength  = 280.0;
   model.components.resize( 2 );

   US_Model::SimulationComponent& c0 = model.components[0];
   c0.name                           = QStringLiteral( "Monomer" );
   c0.analyteGUID                    = QStringLiteral( "00000000-0000-0000-0000-000000000101" );
   c0.s                              = 2.0e-13;
   c0.D                              = 7.0e-7;
   c0.vbar20                         = TYPICAL_VBAR;
   c0.signal_concentration           = 0.6;
   c0.molar_concentration            = 1.0e-5;
   c0.extinction                     = 6.0e4;

   US_Model::SimulationComponent& c1 = model.components[1];
   c1.name                           = QStringLiteral( "Dimer" );
   c1.analyteGUID                    = QStringLiteral( "00000000-0000-0000-0000-000000000102" );
   c1.s                              = 3.2e-13;
   c1.D                              = 5.5e-7;
   c1.vbar20                         = TYPICAL_VBAR;
   c1.signal_concentration           = 0.4;
   c1.molar_concentration            = 3.33e-6;
   c1.extinction                     = 1.2e5;

   US_Model::Association assoc;
   assoc.k_d   = 1.0e-5;
   assoc.k_off = 1.0e-4;
   assoc.rcomps << 0 << 1;
   assoc.stoichs << 2 << -1;
   model.associations << assoc;
   return model;
}

// Collects qWarning() messages for its lifetime.
class WarningCapture
{
   public:
      WarningCapture()
      {
         messages().clear();
         previous = qInstallMessageHandler( &WarningCapture::record );
      }
      ~WarningCapture()
      {
         qInstallMessageHandler( previous );
      }

      static QStringList& messages()
      {
         static QStringList list;
         return list;
      }

   private:
      static void record( QtMsgType type, const QMessageLogContext&, const QString& msg )
      {
         if ( type == QtWarningMsg )
         {
            messages() << msg;
         }
      }

      QtMessageHandler previous;
};

// Run action(), letting handler() work the modal dialogs it opens until it reports success.
// Dialogs still open after 30 s are closed, so a missing control fails instead of hanging.
template <typename Action, typename Handler> bool driveModal( Action action, Handler handler )
{
   bool           handled = false;
   QDeadlineTimer deadline( 30000 );
   QTimer         timer;
   timer.setInterval( 20 );
   QObject::connect( &timer,
                     &QTimer::timeout,
                     &timer,
                     [&]()
                     {
                        QWidget* active = QApplication::activeModalWidget();
                        if ( active != nullptr && deadline.hasExpired() )
                        {
                           active->close();
                        }
                        else if ( active != nullptr && !handled )
                        {
                           handled = handler( active );
                        }
                     } );
   timer.start();
   action();
   timer.stop();
   return handled;
}

// In the simulation parameters dialog, click the radio button with this text and accept.
bool acceptCenterpiece( QWidget* active, const QString& radioText )
{
   auto* dialog = qobject_cast<US_SimParamsGui*>( active );
   if ( dialog == nullptr )
   {
      return false;
   }
   QPushButton* accept = findButtonByText( *dialog, QStringLiteral( "Accept" ) );
   for ( QRadioButton* radio : dialog->findChildren<QRadioButton*>() )
   {
      if ( accept != nullptr && radio->text() == radioText )
      {
         radio->click();
         accept->click();
         return true;
      }
   }
   return false;
}

// In the simulation parameters dialog, select the ASTFEM mesh type and accept.
bool acceptAstfemMesh( QWidget* active )
{
   auto* dialog = qobject_cast<US_SimParamsGui*>( active );
   if ( dialog == nullptr )
   {
      return false;
   }
   QPushButton* accept = findButtonByText( *dialog, QStringLiteral( "Accept" ) );
   for ( QComboBox* combo : dialog->findChildren<QComboBox*>() )
   {
      if ( accept != nullptr && combo->count() == 5 )
      {
         combo->setCurrentIndex( static_cast<int>( US_SimulationParameters::ASTFEM ) );
         emit combo->activated( static_cast<int>( US_SimulationParameters::ASTFEM ) );
         accept->click();
         return true;
      }
   }
   return false;
}

// Centerpiece ID written to the run's experiment record; -1 if there is none.
int recordedCenterpiece( const QString& dirPath, const QString& runID )
{
   QFile file( dirPath + "/" + runID + ".RA.xml" );
   if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
   {
      return -1;
   }
   QXmlStreamReader xml( &file );
   while ( !xml.atEnd() )
   {
      xml.readNext();
      if ( xml.isStartElement() && xml.name() == QStringLiteral( "centerpiece" ) )
      {
         return xml.attributes().value( QStringLiteral( "id" ) ).toInt();
      }
   }
   return -1;
}

// Simulation parameters as the analysis programs load them from a saved run.
bool reloadParams( const QString& dirPath, const QString& runID, US_SimulationParameters& params )
{
   US_DataIO::RawData raw;
   if ( US_DataIO::readRawData( firstAucFile( dirPath ), raw ) != US_DataIO::OK )
   {
      return false;
   }
   params.initFromData( nullptr, raw, true, runID, QStringLiteral( "RA" ) );
   return true;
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
         US3_QVERIFY( statusBox != nullptr );
         QVERIFY2( statusBox->toPlainText().contains( QStringLiteral( "ASTFVM" ) ), qPrintable( statusBox->toPlainText() ) );

         auto* bar = sim.findChild<QProgressBar*>();
         US3_QVERIFY( bar != nullptr );
         QVERIFY( bar->maximum() >= 4 );
         QCOMPARE( bar->value(), bar->maximum() );

         QLCDNumber* scanLcd = findScanLcd( sim );
         US3_QVERIFY( scanLcd != nullptr );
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
            US3_QVERIFY( statusBox != nullptr );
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
            US3_QVERIFY( statusBox != nullptr );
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

      void defaultBufferSavesEditRecords()
      {
         const QString spPath = scratch.filePath( "sp_default_buffer.xml" );
         QVERIFY( makeParams( US_SimulationParameters::ASTFEM, { { 45000, 3 } } ).save_simparms( spPath ) == 0 );

         const QString outDir = scratch.filePath( "default_buffer_out" );
         QVERIFY( QDir().mkpath( outDir ) );

         // No --buffer: the simulator keeps its default water buffer
         US_SimCliArgs args;
         args.given     = true;
         args.no_db     = true;
         args.errors_cl = true;
         args.close     = true;
         args.start     = true;
         args.model     = modelPath;
         args.simparams = spPath;
         args.guid_seed = QStringLiteral( "default-buffer" );
         args.save      = outDir;

         US_Astfem_Sim sim;
         QCOMPARE( sim.init_from_args( args ), 0 );

         QVERIFY( !firstAucFile( outDir ).isEmpty() );
         QDir              dir( outDir );
         const QStringList edits = dir.entryList( QStringList{ QStringLiteral( "*.xml" ) }, QDir::Files );
         QVERIFY2( !edits.isEmpty(), "edit/experiment records must be written beside the data" );
      }

      void zeroBuoyancyBufferStopsSedimentation()
      {
         // vbar 0.5 in a manual buffer of density 2.0 is exactly isopycnic
         US_Model model             = makeTestModel();
         model.components[0].vbar20 = 0.5;
         model.components[0].s      = 8.0e-13;
         const QString isoModelPath = scratch.filePath( "model_isopycnic.xml" );
         const QString isoBufPath   = scratch.filePath( "buf_isopycnic.xml" );
         const QString spPath       = scratch.filePath( "sp_isopycnic.xml" );
         const QString outDir       = scratch.filePath( "isopycnic_out" );
         QCOMPARE( model.write( isoModelPath ), static_cast<int>( IUS_DB2::OK ) );
         US_Buffer buf = makeNonWaterBuffer();
         buf.density   = 2.0;
         buf.viscosity = VISC_20W;
         QVERIFY( buf.writeToDisk( isoBufPath ) );

         US_SimulationParameters sp        = makeParams( US_SimulationParameters::ASTFEM, { { 45000, 4 } } );
         sp.speed_step[0].duration_minutes = 60.0;
         QVERIFY( sp.save_simparms( spPath ) == 0 );
         QVERIFY( QDir().mkpath( outDir ) );

         US_SimCliArgs args;
         args.given     = true;
         args.no_db     = true;
         args.errors_cl = true;
         args.close     = true;
         args.start     = true;
         args.model     = isoModelPath;
         args.buffer    = isoBufPath;
         args.simparams = spPath;
         args.guid_seed = QStringLiteral( "isopycnic" );
         args.save      = outDir;

         US_Astfem_Sim sim;
         QCOMPARE( sim.init_from_args( args ), 0 );

         US_DataIO::RawData raw;
         QCOMPARE( US_DataIO::readRawData( firstAucFile( outDir ), raw ), US_DataIO::OK );

         // Nothing sediments, so the region next to the meniscus is not depleted
         const int lastScan = raw.scanCount() - 1;
         double    minConc  = 1.0e9;
         for ( int p = 0; p < raw.xvalues.size(); p++ )
         {
            if ( raw.xvalues[p] >= 5.9 && raw.xvalues[p] <= 6.0 )
            {
               minConc = qMin( minConc, raw.value( lastScan, p ) );
            }
         }
         QVERIFY2( minConc > 0.9, qPrintable( QStringLiteral( "Isopycnic solute sedimented: %1" ).arg( minConc ) ) );
      }

      void solverRefusalReportsAndSavesNothing()
      {
         // The same co-sedimenting component twice in one layer cannot form gradients
         US_Buffer buf = makeCosedBuffer();
         buf.cosed_component << buf.cosed_component.first();
         const QString dupBufPath = scratch.filePath( "buf_duplicate_cosed.xml" );
         const QString spPath     = scratch.filePath( "sp_refused.xml" );
         const QString outDir     = scratch.filePath( "refused_out" );
         QVERIFY( buf.writeToDisk( dupBufPath ) );
         QVERIFY( makeParams( US_SimulationParameters::ASTFEM, { { 45000, 3 } } ).save_simparms( spPath ) == 0 );
         QVERIFY( QDir().mkpath( outDir ) );

         US_SimCliArgs args;
         args.given     = true;
         args.no_db     = true;
         args.errors_cl = true;
         args.close     = true;
         args.start     = true;
         args.model     = modelPath;
         args.buffer    = dupBufPath;
         args.simparams = spPath;
         args.save      = outDir;

         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         US_Astfem_Sim sim;
         const int     rc = sim.init_from_args( args );
         US_Notify::setNotifierForTests( {} );

         QCOMPARE( rc, 2 );
         QVERIFY( firstAucFile( outDir ).isEmpty() );
         QVERIFY2( !notifier->messages.isEmpty(), "the user must be told the solver refused the run" );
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
         US3_QVERIFY( statusBox != nullptr );
         QVERIFY2( statusBox->toPlainText().contains( QStringLiteral( "ASTFEM" ) ), qPrintable( statusBox->toPlainText() ) );

         auto* bar = sim.findChild<QProgressBar*>();
         US3_QVERIFY( bar != nullptr );
         QCOMPARE( bar->maximum(), 100 );
         QCOMPARE( bar->value(), 100 );

         QLCDNumber* scanLcd = findScanLcd( sim );
         US3_QVERIFY( scanLcd != nullptr );
         QCOMPARE( scanLcd->intValue(), 0 );

         // With movie enabled, lcd_scan must only reflect actual movie frames, not update_time().
         args.movie = true;
         QCOMPARE( sim.init_from_args( args ), 0 );
         QCOMPARE( bar->value(), 100 );
         QVERIFY( scanLcd->intValue() > 0 );
      }

      void multiSpeedSedimentingCosedBufferFailsCleanly()
      {
         US_Buffer buf                  = makeCosedBuffer();
         buf.cosed_component[0].s_coeff = 2.0e-13;
         const QString sedBufPath       = scratch.filePath( "buf_sed_cosed.xml" );
         const QString spPath           = scratch.filePath( "sp_multi_sed.xml" );
         const QString outBase          = scratch.filePath( "multi_sed" );
         QVERIFY( buf.writeToDisk( sedBufPath ) );
         QVERIFY( makeParams( US_SimulationParameters::ASTFVM, { { 30000, 2 }, { 45000, 2 } } ).save_simparms( spPath ) == 0 );
         QVERIFY( QDir().mkpath( outBase ) );

         US_SimCliArgs args;
         args.given     = true;
         args.no_db     = true;
         args.errors_cl = true;
         args.close     = true;
         args.start     = true;
         args.model     = modelPath;
         args.buffer    = sedBufPath;
         args.simparams = spPath;
         args.save      = outBase;

         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         US_Astfem_Sim sim;
         const int     rc = sim.init_from_args( args );
         US_Notify::setNotifierForTests( {} );

         QCOMPARE( rc, 2 );
         QVERIFY( sim.sim_failed );
         QVERIFY( firstAucFile( outBase + QStringLiteral( "-030000" ) ).isEmpty() );
         QVERIFY( firstAucFile( outBase + QStringLiteral( "-045000" ) ).isEmpty() );
         const QString joined = notifier->messages.join( "\n" );
         QVERIFY2( joined.contains( QStringLiteral( "The solver could not simulate this model and buffer." ) ),
                   qPrintable( joined ) );
      }

      void reactingModelSucceedsWithAstfemAndFailsWithCosedBuffer()
      {
         const QString reactModelPath = scratch.filePath( "model_reacting.xml" );
         const QString spPath         = scratch.filePath( "sp_reacting.xml" );
         const QString okOutDir       = scratch.filePath( "react_ok" );
         const QString failOutDir     = scratch.filePath( "react_fail" );

         QCOMPARE( makeReactingModel().write( reactModelPath ), static_cast<int>( IUS_DB2::OK ) );
         QVERIFY( makeParams( US_SimulationParameters::ASTFEM, { { 45000, 3 } } ).save_simparms( spPath ) == 0 );
         QVERIFY( QDir().mkpath( okOutDir ) );
         QVERIFY( QDir().mkpath( failOutDir ) );

         // Ideal buffer + ASTFEM succeeds.
         {
            US_SimCliArgs args;
            args.given     = true;
            args.no_db     = true;
            args.errors_cl = true;
            args.close     = true;
            args.start     = true;
            args.model     = reactModelPath;
            args.buffer    = idealBufferPath;
            args.simparams = spPath;
            args.save      = okOutDir;

            US_Astfem_Sim sim;
            QCOMPARE( sim.init_from_args( args ), 0 );
            QVERIFY( !sim.sim_failed );
            QVERIFY( !firstAucFile( okOutDir ).isEmpty() );
         }

         // Co-sedimenting buffer (auto-promoted to ASTFVM) fails cleanly before saving.
         {
            US_SimCliArgs args;
            args.given     = true;
            args.no_db     = true;
            args.errors_cl = true;
            args.close     = true;
            args.start     = true;
            args.model     = reactModelPath;
            args.buffer    = cosedBufferPath;
            args.simparams = spPath;
            args.save      = failOutDir;

            QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
            US_Notify::setNotifierForTests( notifier );
            US_Astfem_Sim sim;
            const int     rc = sim.init_from_args( args );
            US_Notify::setNotifierForTests( {} );

            QCOMPARE( rc, 2 );
            QVERIFY( sim.sim_failed );
            QVERIFY( sim.pb_start->isEnabled() );
            QVERIFY( !sim.pb_stop->isEnabled() );
            QVERIFY( !sim.pb_saveSim->isEnabled() );
            QVERIFY( firstAucFile( failOutDir ).isEmpty() );
            const QString joined = notifier->messages.join( "\n" );
            QVERIFY2( joined.contains( QStringLiteral( "reacting/associating" ), Qt::CaseInsensitive ), qPrintable( joined ) );
         }
      }

      void clippedGuiSavePreservesOdLimitAndMaxRadius()
      {
         US_Model model                           = makeBoundaryModel();
         model.components[0].signal_concentration = 1.0;
         const QString highModelPath              = scratch.filePath( "model_high_od.xml" );
         const QString spPath                     = scratch.filePath( "sp_clip_gui.xml" );
         const QString outDir                     = scratch.filePath( "clip_gui_out" );
         QCOMPARE( model.write( highModelPath ), static_cast<int>( IUS_DB2::OK ) );

         US_SimulationParameters sp        = makeParams( US_SimulationParameters::ASTFEM, { { 45000, 4 } } );
         sp.radial_resolution              = 0.002;
         sp.speed_step[0].duration_minutes = 60.0;
         QVERIFY( sp.save_simparms( spPath ) == 0 );
         QVERIFY( QDir().mkpath( outDir ) );

         US_SimCliArgs args;
         args.given      = true;
         args.no_db      = true;
         args.errors_cl  = true;
         args.close      = true;
         args.start      = true;
         args.model      = highModelPath;
         args.buffer     = idealBufferPath;
         args.simparams  = spPath;
         args.rotor      = QStringLiteral( "1" );
         args.guid_seed  = QStringLiteral( "clip-gui-test" );
         args.edit_stamp = QStringLiteral( "2401020000" );

         US_Astfem_Sim sim;
         QCOMPARE( sim.init_from_args( args ), 0 );

         bool   dialogHandled = false;
         QTimer timer;
         timer.setInterval( 20 );
         QObject::connect( &timer,
                           &QTimer::timeout,
                           &sim,
                           [&]()
                           {
                              QWidget* active = QApplication::activeModalWidget();
                              if ( auto* cd = qobject_cast<US_ClipData*>( active ) )
                              {
                                 const QList<QwtCounter*> counters = cd->findChildren<QwtCounter*>();
                                 if ( counters.size() >= 2 )
                                 {
                                    counters.at( 0 )->setValue( 1.2 );
                                    counters.at( 1 )->setValue( 6.8 );
                                 }
                                 if ( QPushButton* ok = findButtonByText( *cd, QStringLiteral( "OK" ) ) )
                                 {
                                    dialogHandled = true;
                                    ok->click();
                                 }
                              }
                           } );
         timer.start();

         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         const bool saved = sim.save_simulation( outDir, false, true );
         US_Notify::setNotifierForTests( {} );
         timer.stop();

         QVERIFY( dialogHandled );
         QVERIFY( saved );

         const QString aucPath = firstAucFile( outDir );
         QVERIFY( !aucPath.isEmpty() );
         US_DataIO::RawData raw;
         QCOMPARE( US_DataIO::readRawData( aucPath, raw ), US_DataIO::OK );

         QDir              dir( outDir );
         const QStringList edits = dir.entryList( QStringList{ QStringLiteral( "*.2401020000.RA.*.xml" ) }, QDir::Files );
         QCOMPARE( edits.size(), 1 );
         US_DataIO::EditValues ev;
         QCOMPARE( US_DataIO::readEdits( dir.filePath( edits.first() ), ev ), US_DataIO::OK );

         QVERIFY2( raw.xvalues.last() <= 6.8 + 1.0e-5,
                   qPrintable( QStringLiteral( "Expected cropped max radius <= 6.8, got %1" ).arg( raw.xvalues.last() ) ) );
         QVERIFY2( ev.rangeRight <= raw.xvalues.last(),
                   qPrintable( QStringLiteral( "Edit rangeRight %1 exceeds saved max radius %2" )
                                  .arg( ev.rangeRight, 0, 'f', 10 )
                                  .arg( raw.xvalues.last(), 0, 'f', 10 ) ) );
         QVERIFY2( std::abs( ev.bottom - sim.af_params.current_bottom ) < 1.0e-5,
                   qPrintable( QStringLiteral( "Expected physical cell bottom %1, got %2" )
                                  .arg( sim.af_params.current_bottom, 0, 'f', 8 )
                                  .arg( ev.bottom, 0, 'f', 8 ) ) );
         QVERIFY2(
            ev.bottom > 7.2,
            qPrintable(
               QStringLiteral( "Expected stretched cell bottom > 7.2 (not cropped 6.8), got %1" ).arg( ev.bottom, 0, 'f', 8 ) ) );

         double peak = 0.0;
         for ( const US_DataIO::Scan& scan : raw.scanData )
         {
            for ( double v : scan.rvalues )
            {
               peak = qMax( peak, v );
            }
         }
         QVERIFY2( peak <= 1.2 + 1.0e-4, qPrintable( QStringLiteral( "Expected clipped peak <= 1.2, got %1" ).arg( peak ) ) );
         QVERIFY2( ev.ODlimit < 1.25 && ev.ODlimit > 1.19,
                   qPrintable( QStringLiteral( "Expected clipped ODlimit near 1.2, got %1" ).arg( ev.ODlimit ) ) );

         int clippedCount  = 0;
         int excludedCount = 0;
         for ( const US_DataIO::Scan& scan : raw.scanData )
         {
            for ( double v : scan.rvalues )
            {
               if ( v == peak )
               {
                  clippedCount++;
               }
               if ( v >= ev.ODlimit )
               {
                  excludedCount++;
               }
            }
         }
         QVERIFY( clippedCount > 0 );
         QCOMPARE( excludedCount, clippedCount );
      }

      void headlessOdLimitAboveRawMaxPreservesLimitAndPlateau()
      {
         US_Buffer absBuf         = makeIdealBuffer();
         absBuf.description       = QStringLiteral( "Absorbing Ideal Buffer" );
         absBuf.GUID              = QStringLiteral( "00000000-0000-0000-0000-000000000024" );
         absBuf.extinction[270.0] = 0.5;
         absBuf.extinction[290.0] = 0.5;
         const QString absBufPath = scratch.filePath( "buf_absorbing.xml" );
         QVERIFY( absBuf.writeToDisk( absBufPath ) );

         // Windowed headless run: buffer extinction lifts written plateau above raw maxc while staying below --od-limit.
         {
            US_SimulationParameters sp        = makeParams( US_SimulationParameters::ASTFEM, { { 10000, 2 } } );
            sp.cp_pathlen                     = 1.2;
            sp.speed_step[0].duration_minutes = 10.0;
            sp.speed_step[0].delay_minutes    = 1.0;
            sp.window.given                   = true;
            sp.window.start                   = 5.75;
            sp.window.end                     = 7.25;
            sp.window.resolution              = 0.005;
            sp.window.meniscus_artifact       = 0.0;
            const QString spPath              = scratch.filePath( "sp_od_limit_window.xml" );
            const QString outDir              = scratch.filePath( "od_limit_window_out" );
            QVERIFY( sp.save_simparms( spPath ) == 0 );
            QVERIFY( QDir().mkpath( outDir ) );

            US_SimCliArgs args;
            args.given      = true;
            args.no_db      = true;
            args.errors_cl  = true;
            args.close      = true;
            args.start      = true;
            args.model      = modelPath;
            args.buffer     = absBufPath;
            args.simparams  = spPath;
            args.od_limit   = 3.0;
            args.guid_seed  = QStringLiteral( "od-limit-window-test" );
            args.edit_stamp = QStringLiteral( "2401030000" );
            args.save       = outDir;

            US_Astfem_Sim sim;
            QCOMPARE( sim.init_from_args( args ), 0 );

            double rawMax = 0.0;
            for ( const US_DataIO::Scan& scan : sim.sim_datas.first().scanData )
            {
               for ( double v : scan.rvalues )
               {
                  rawMax = qMax( rawMax, v );
               }
            }
            QVERIFY2( rawMax < 1.5, qPrintable( QStringLiteral( "Expected raw max < 1.5, got %1" ).arg( rawMax ) ) );

            US_DataIO::RawData raw;
            QCOMPARE( US_DataIO::readRawData( firstAucFile( outDir ), raw ), US_DataIO::OK );

            QDir              dir( outDir );
            const QStringList edits = dir.entryList( QStringList{ QStringLiteral( "*.2401030000.RA.*.xml" ) }, QDir::Files );
            QCOMPARE( edits.size(), 1 );
            US_DataIO::EditValues ev;
            QCOMPARE( US_DataIO::readEdits( dir.filePath( edits.first() ), ev ), US_DataIO::OK );

            double peak = 0.0;
            double plat = 0.0;
            int    nplt = 0;
            for ( const US_DataIO::Scan& scan : raw.scanData )
            {
               for ( int p = 0; p < raw.xvalues.size(); p++ )
               {
                  const double v = scan.rvalues[p];
                  peak           = qMax( peak, v );
                  if ( raw.xvalues[p] >= 6.2 && raw.xvalues[p] <= 6.8 )
                  {
                     plat += v;
                     nplt++;
                  }
               }
            }
            QVERIFY( nplt > 0 );
            plat /= static_cast<double>( nplt );
            QVERIFY2( plat > rawMax && plat < 3.0,
                      qPrintable( QStringLiteral( "Expected written plateau %1 in (%2, 3.0)" ).arg( plat ).arg( rawMax ) ) );
            // toWindow writes past_bottom = od_limit (3.0), so the half-bin branch places ODlimit just below 3.0.
            QVERIFY2( std::abs( ev.ODlimit - 3.0 ) < 1.0e-4,
                      qPrintable( QStringLiteral( "Expected ODlimit near 3.0, got %1" ).arg( ev.ODlimit, 0, 'f', 8 ) ) );
            QVERIFY2(
               ev.ODlimit > plat,
               qPrintable( QStringLiteral( "ODlimit %1 must remain above written plateau %2" ).arg( ev.ODlimit ).arg( plat ) ) );

            int clippedCount  = 0;
            int excludedCount = 0;
            for ( const US_DataIO::Scan& scan : raw.scanData )
            {
               for ( double v : scan.rvalues )
               {
                  if ( v == peak )
                  {
                     clippedCount++;
                  }
                  if ( v >= ev.ODlimit )
                  {
                     excludedCount++;
                  }
               }
            }
            QVERIFY( clippedCount > 0 );
            QCOMPARE( excludedCount, clippedCount );
         }

         // Unwindowed headless run with maxc < --od-limit keeps the exact --od-limit (3.0).
         {
            US_SimulationParameters sp        = makeParams( US_SimulationParameters::ASTFEM, { { 10000, 2 } } );
            sp.speed_step[0].duration_minutes = 10.0;
            sp.speed_step[0].delay_minutes    = 1.0;
            const QString spPath              = scratch.filePath( "sp_od_limit_plain.xml" );
            const QString outDir              = scratch.filePath( "od_limit_plain_out" );
            QVERIFY( sp.save_simparms( spPath ) == 0 );
            QVERIFY( QDir().mkpath( outDir ) );

            US_SimCliArgs args;
            args.given      = true;
            args.no_db      = true;
            args.errors_cl  = true;
            args.close      = true;
            args.start      = true;
            args.model      = modelPath;
            args.buffer     = absBufPath;
            args.simparams  = spPath;
            args.od_limit   = 3.0;
            args.guid_seed  = QStringLiteral( "od-limit-plain-test" );
            args.edit_stamp = QStringLiteral( "2401030000" );
            args.save       = outDir;

            US_Astfem_Sim sim;
            QCOMPARE( sim.init_from_args( args ), 0 );

            QDir              dir( outDir );
            const QStringList edits = dir.entryList( QStringList{ QStringLiteral( "*.2401030000.RA.*.xml" ) }, QDir::Files );
            QCOMPARE( edits.size(), 1 );
            US_DataIO::EditValues ev;
            QCOMPARE( US_DataIO::readEdits( dir.filePath( edits.first() ), ev ), US_DataIO::OK );
            QVERIFY2( std::abs( ev.ODlimit - 3.0 ) < 1.0e-8,
                      qPrintable( QStringLiteral( "Expected exact ODlimit 3.0, got %1" ).arg( ev.ODlimit, 0, 'f', 8 ) ) );
         }
      }

      void saveButtonDisabledOnInputChangesAndStoppedRun()
      {
         const QString spPath = scratch.filePath( "sp_save_btn.xml" );
         QVERIFY( makeParams( US_SimulationParameters::ASTFEM, { { 45000, 2 } } ).save_simparms( spPath ) == 0 );

         US_SimCliArgs args;
         args.given     = true;
         args.no_db     = true;
         args.errors_cl = true;
         args.close     = true;
         args.start     = true;
         args.model     = modelPath;
         args.buffer    = idealBufferPath;
         args.simparams = spPath;

         US_Astfem_Sim sim;
         QCOMPARE( sim.init_from_args( args ), 0 );
         QVERIFY( sim.pb_saveSim->isEnabled() );

         sim.change_buffer( makeIdealBuffer() );
         QVERIFY( !sim.pb_saveSim->isEnabled() );

         sim.pb_saveSim->setEnabled( true );
         sim.change_model( makeTestModel() );
         QVERIFY( !sim.pb_saveSim->isEnabled() );

         sim.pb_saveSim->setEnabled( true );
         US_Rotor::Rotor            rotor;
         US_Rotor::RotorCalibration cal;
         sim.assignRotor( rotor, cal );
         QVERIFY( !sim.pb_saveSim->isEnabled() );

         sim.pb_saveSim->setEnabled( true );
         sim.set_parameters();
         QVERIFY( !sim.pb_saveSim->isEnabled() );

         sim.pb_saveSim->setEnabled( true );
         sim.stop_simulation();
         sim.finish();
         QVERIFY( !sim.pb_saveSim->isEnabled() );
         QVERIFY( sim.pb_start->isEnabled() );
         QVERIFY( !sim.pb_stop->isEnabled() );
      }

      void explicitAstfemWithCosedBufferAndAutoSelectPreservation()
      {
         const QString spFemPath = scratch.filePath( "sp_cosed_guard.xml" );
         QVERIFY( makeParams( US_SimulationParameters::ASTFEM, { { 45000, 2 } } ).save_simparms( spFemPath ) == 0 );

         // 1) CLI auto-promotion with cosed buffer logs an explicit warning.
         static QStringList capturedWarnings;
         capturedWarnings.clear();
         QtMessageHandler prevHandler = qInstallMessageHandler(
            []( QtMsgType type, const QMessageLogContext&, const QString& msg )
            {
               if ( type == QtWarningMsg )
               {
                  capturedWarnings << msg;
               }
            } );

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
         const int rc   = sim.init_from_args( args );
         qInstallMessageHandler( prevHandler );

         QCOMPARE( rc, 0 );
         QCOMPARE( sim.simparams.meshType, US_SimulationParameters::ASTFVM );
         QVERIFY( sim.astfvm_auto_selected );
         QVERIFY2( capturedWarnings.join( "\n" ).contains( QStringLiteral( "ASTFVM" ) ),
                   qPrintable( capturedWarnings.join( "\n" ) ) );

         // 2) Accepting sim_parameters() without changing mesh preserves astfvm_auto_selected.
         {
            bool   handled = false;
            QTimer timer;
            timer.setInterval( 20 );
            QObject::connect( &timer,
                              &QTimer::timeout,
                              &sim,
                              [&]()
                              {
                                 if ( auto* dlg = qobject_cast<US_SimParamsGui*>( QApplication::activeModalWidget() ) )
                                 {
                                    if ( QPushButton* accept = findButtonByText( *dlg, QStringLiteral( "Accept" ) ) )
                                    {
                                       handled = true;
                                       accept->click();
                                    }
                                 }
                              } );
            timer.start();
            sim.sim_parameters();
            timer.stop();

            QVERIFY( handled );
            QCOMPARE( sim.simparams.meshType, US_SimulationParameters::ASTFVM );
            QVERIFY( sim.astfvm_auto_selected );

            // Switching back to an ideal buffer reverts to ASTFEM.
            sim.change_buffer( makeIdealBuffer() );
            QCOMPARE( sim.simparams.meshType, US_SimulationParameters::ASTFEM );
            QVERIFY( !sim.astfvm_auto_selected );
         }

         // 3) Selecting ASTFEM in GUI sim_parameters() with cosed buffer warns and restores ASTFVM.
         sim.change_buffer( makeCosedBuffer() );
         QCOMPARE( sim.simparams.meshType, US_SimulationParameters::ASTFVM );
         QVERIFY( sim.astfvm_auto_selected );
         {
            bool   handled = false;
            QTimer timer;
            timer.setInterval( 20 );
            QObject::connect( &timer,
                              &QTimer::timeout,
                              &sim,
                              [&]()
                              {
                                 if ( auto* dlg = qobject_cast<US_SimParamsGui*>( QApplication::activeModalWidget() ) )
                                 {
                                    for ( QComboBox* cmb : dlg->findChildren<QComboBox*>() )
                                    {
                                       if ( cmb->count() == 5 )
                                       {
                                          cmb->setCurrentIndex( static_cast<int>( US_SimulationParameters::ASTFEM ) );
                                          emit cmb->activated( static_cast<int>( US_SimulationParameters::ASTFEM ) );
                                          break;
                                       }
                                    }
                                    if ( QPushButton* accept = findButtonByText( *dlg, QStringLiteral( "Accept" ) ) )
                                    {
                                       handled = true;
                                       accept->click();
                                    }
                                 }
                              } );
            QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
            US_Notify::setNotifierForTests( notifier );
            timer.start();
            sim.sim_parameters();
            timer.stop();
            US_Notify::setNotifierForTests( {} );

            QVERIFY( handled );
            QCOMPARE( sim.simparams.meshType, US_SimulationParameters::ASTFVM );
            QVERIFY( sim.astfvm_auto_selected );
            QVERIFY2( notifier->messages.join( "\n" ).contains( QStringLiteral( "ASTFVM" ) ),
                      qPrintable( notifier->messages.join( "\n" ) ) );
         }

         // 4) Defense in depth: start_simulation() refuses ASTFEM with cosed buffer.
         {
            sim.simparams.meshType = US_SimulationParameters::ASTFEM;
            QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
            US_Notify::setNotifierForTests( notifier );
            sim.start_simulation();
            US_Notify::setNotifierForTests( {} );

            QVERIFY( sim.sim_failed );
            QVERIFY( sim.pb_start->isEnabled() );
            QVERIFY( !sim.pb_stop->isEnabled() );
            QVERIFY( !sim.pb_saveSim->isEnabled() );
            QVERIFY2( notifier->messages.join( "\n" ).contains( QStringLiteral( "ASTFVM" ) ),
                      qPrintable( notifier->messages.join( "\n" ) ) );
         }
      }

      void guiCenterpieceChoiceIsRecorded_data()
      {
         QTest::addColumn<QString>( "radioText" );
         QTest::addColumn<int>( "centerpieceId" );
         QTest::addColumn<bool>( "bandForming" );

         // At 45000 rpm, ID 7 (42000 rpm limit) is too slow a band-forming centerpiece.
         QTest::newRow( "band forming" ) << QStringLiteral( "Band-forming Centerpiece" ) << 8 << true;
         QTest::newRow( "standard" ) << QStringLiteral( "Standard Centerpiece" ) << 1 << false;
      }

      void guiCenterpieceChoiceIsRecorded()
      {
         QFETCH( QString, radioText );
         QFETCH( int, centerpieceId );
         QFETCH( bool, bandForming );

         const QString tag    = bandForming ? QStringLiteral( "gui_cp_band" ) : QStringLiteral( "gui_cp_std" );
         const QString spPath = scratch.filePath( tag + ".xml" );
         const QString outDir = US_Settings::resultDir() + "/" + tag;
         QVERIFY( makeParams( US_SimulationParameters::ASTFEM, { { 45000, 3 } } ).save_simparms( spPath ) == 0 );
         QVERIFY( QDir().mkpath( outDir ) );

         US_SimCliArgs args;
         args.given     = true;
         args.no_db     = true;
         args.errors_cl = true;
         args.close     = true;
         args.model     = modelPath;
         args.buffer    = idealBufferPath;
         args.simparams = spPath;

         US_Astfem_Sim sim;
         QCOMPARE( sim.init_from_args( args ), 0 );
         QVERIFY( driveModal( [&]() { sim.sim_parameters(); },
                              [&]( QWidget* active ) { return acceptCenterpiece( active, radioText ); } ) );
         QCOMPARE( sim.simparams.band_forming, bandForming );
         sim.start_simulation();
         QVERIFY( !sim.sim_failed );
         QVERIFY( sim.save_simulation( outDir, true, true ) );

         QCOMPARE( recordedCenterpiece( outDir, tag ), centerpieceId );
         US_SimulationParameters reloaded;
         reloaded.band_forming = !bandForming;
         QVERIFY( reloadParams( outDir, tag, reloaded ) );
         QCOMPARE( reloaded.band_forming, bandForming );
      }

      void explicitCenterpieceIsKeptUntilDialogChangesType()
      {
         const QString spPath  = scratch.filePath( "sp_cli_cp.xml" );
         const QString bandTag = QStringLiteral( "cli_cp_band" );
         const QString stdTag  = QStringLiteral( "cli_cp_std" );
         const QString bandDir = US_Settings::resultDir() + "/" + bandTag;
         const QString stdDir  = US_Settings::resultDir() + "/" + stdTag;
         QVERIFY( makeParams( US_SimulationParameters::ASTFEM, { { 40000, 3 } } ).save_simparms( spPath ) == 0 );
         QVERIFY( QDir().mkpath( bandDir ) );
         QVERIFY( QDir().mkpath( stdDir ) );

         US_SimCliArgs args;
         args.given       = true;
         args.no_db       = true;
         args.errors_cl   = true;
         args.close       = true;
         args.start       = true;
         args.model       = modelPath;
         args.buffer      = idealBufferPath;
         args.simparams   = spPath;
         args.centerpiece = 6; // Epon 2-channel band forming, ID 7
         args.save        = bandDir;

         US_Astfem_Sim sim;
         QCOMPARE( sim.init_from_args( args ), 0 );
         QCOMPARE( recordedCenterpiece( bandDir, bandTag ), 7 );
         US_SimulationParameters reloaded;
         QVERIFY( reloadParams( bandDir, bandTag, reloaded ) );
         QVERIFY( reloaded.band_forming );

         QVERIFY( driveModal( [&]() { sim.sim_parameters(); },
                              []( QWidget* active )
                              { return acceptCenterpiece( active, QStringLiteral( "Standard Centerpiece" ) ); } ) );
         QVERIFY( !sim.simparams.band_forming );
         sim.start_simulation();
         QVERIFY( !sim.sim_failed );
         QVERIFY( sim.save_simulation( stdDir, true, true ) );

         QCOMPARE( recordedCenterpiece( stdDir, stdTag ), 1 );
         QVERIFY( reloadParams( stdDir, stdTag, reloaded ) );
         QVERIFY( !reloaded.band_forming );
      }

      void compressibleBufferCliPromotionWarns_data()
      {
         QTest::addColumn<bool>( "withSimparams" );
         QTest::newRow( "with simparams" ) << true;
         QTest::newRow( "without simparams" ) << false;
      }

      void compressibleBufferCliPromotionWarns()
      {
         QFETCH( bool, withSimparams );

         const QString bufPath = scratch.filePath( "buf_compressible_cli.xml" );
         const QString spPath  = scratch.filePath( "sp_compressible_cli.xml" );
         QVERIFY( makeNonWaterBuffer( 4.5e-5 ).writeToDisk( bufPath ) );
         QVERIFY( makeParams( US_SimulationParameters::ASTFEM, { { 45000, 2 } } ).save_simparms( spPath ) == 0 );

         US_SimCliArgs args;
         args.given     = true;
         args.no_db     = true;
         args.errors_cl = true;
         args.close     = true;
         args.model     = modelPath;
         args.buffer    = bufPath;
         if ( withSimparams )
         {
            args.simparams = spPath;
         }

         US_Astfem_Sim sim;
         QStringList   promotions;
         {
            WarningCapture capture;
            QCOMPARE( sim.init_from_args( args ), 0 );
            promotions = capture.messages().filter( QStringLiteral( "ASTFVM" ) );
         }

         QCOMPARE( sim.simparams.meshType, US_SimulationParameters::ASTFVM );
         QCOMPARE( promotions.size(), 1 );
         QVERIFY2( promotions.first().contains( QStringLiteral( "compressible" ) ), qPrintable( promotions.first() ) );
      }

      void compressibleBufferRestoresAstfvmFromDialog()
      {
         const QString spPath = scratch.filePath( "sp_compressible_gui.xml" );
         QVERIFY( makeParams( US_SimulationParameters::ASTFEM, { { 45000, 2 } } ).save_simparms( spPath ) == 0 );

         US_SimCliArgs args;
         args.given     = true;
         args.no_db     = true;
         args.errors_cl = true;
         args.close     = true;
         args.model     = modelPath;
         args.simparams = spPath;

         US_Astfem_Sim sim;
         QCOMPARE( sim.init_from_args( args ), 0 );
         sim.change_buffer( makeNonWaterBuffer( 4.5e-5 ) );
         QCOMPARE( sim.simparams.meshType, US_SimulationParameters::ASTFVM );

         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         const bool handled = driveModal( [&]() { sim.sim_parameters(); }, acceptAstfemMesh );
         US_Notify::setNotifierForTests( {} );

         QVERIFY( handled );
         QCOMPARE( sim.simparams.meshType, US_SimulationParameters::ASTFVM );
         QVERIFY( sim.astfvm_auto_selected );
         const QString joined = notifier->messages.join( "\n" );
         QVERIFY2( joined.contains( QStringLiteral( "Compressible buffers require the ASTFVM solver" ) ), qPrintable( joined ) );
      }

      void compressibleBufferRefusesAstfemAtStart()
      {
         const QString spPath = scratch.filePath( "sp_compressible_start.xml" );
         QVERIFY( makeParams( US_SimulationParameters::ASTFEM, { { 45000, 2 } } ).save_simparms( spPath ) == 0 );

         US_SimCliArgs args;
         args.given     = true;
         args.no_db     = true;
         args.errors_cl = true;
         args.close     = true;
         args.model     = modelPath;
         args.simparams = spPath;

         US_Astfem_Sim sim;
         QCOMPARE( sim.init_from_args( args ), 0 );
         sim.change_buffer( makeNonWaterBuffer( 4.5e-5 ) );
         sim.simparams.meshType = US_SimulationParameters::ASTFEM;

         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
         sim.start_simulation();
         US_Notify::setNotifierForTests( {} );

         QVERIFY( sim.sim_failed );
         QVERIFY( sim.pb_start->isEnabled() );
         QVERIFY( !sim.pb_stop->isEnabled() );
         QVERIFY( !sim.pb_saveSim->isEnabled() );
         const QString joined = notifier->messages.join( "\n" );
         QVERIFY2( joined.contains( QStringLiteral( "Compressible buffers require the ASTFVM solver" ) ), qPrintable( joined ) );
      }

      void modelDialogChangesModelOnlyOnAccept()
      {
         const QString spPath = scratch.filePath( "sp_model_cancel.xml" );
         const QString outDir = US_Settings::resultDir() + "/model_cancel";
         QVERIFY( makeParams( US_SimulationParameters::ASTFEM, { { 45000, 2 } } ).save_simparms( spPath ) == 0 );
         QVERIFY( QDir().mkpath( outDir ) );

         US_SimCliArgs args;
         args.given     = true;
         args.no_db     = true;
         args.errors_cl = true;
         args.close     = true;
         args.start     = true;
         args.model     = modelPath;
         args.buffer    = idealBufferPath;
         args.simparams = spPath;

         US_Astfem_Sim sim;
         QCOMPARE( sim.init_from_args( args ), 0 );
         QVERIFY( sim.pb_saveSim->isEnabled() );

         const bool cancelled = driveModal( [&]() { sim.new_model(); },
                                            []( QWidget* active )
                                            {
                                               if ( qobject_cast<US_ModelGui*>( active ) == nullptr )
                                               {
                                                  return false;
                                               }
                                               QPushButton* cancel = findButtonByText( *active, QStringLiteral( "Cancel" ) );
                                               if ( cancel != nullptr )
                                               {
                                                  cancel->click();
                                               }
                                               return cancel != nullptr;
                                            } );
         QVERIFY( cancelled );
         QCOMPARE( sim.system.components.size(), makeTestModel().components.size() );
         QCOMPARE( sim.system.description, makeTestModel().description );
         QVERIFY( sim.pb_saveSim->isEnabled() );
         QVERIFY( sim.save_simulation( outDir, true, true ) );

         // A second model on disk, where "List Available Models" looks in Disk mode.
         US_Model other          = makeBoundaryModel();
         other.description       = QStringLiteral( "Astfem Second Disk Model" );
         other.modelGUID         = QStringLiteral( "00000000-0000-0000-0000-000000000045" );
         const QString modelsDir = US_Settings::dataDir() + "/models";
         QVERIFY( QDir().mkpath( modelsDir ) );
         QCOMPARE( other.write( modelsDir + "/M0000001.xml" ), static_cast<int>( IUS_DB2::OK ) );

         // Accepting it reaches change_model(), which disables saving the finished run.
         QVERIFY( sim.pb_saveSim->isEnabled() );
         bool       listed = false;
         const bool handled =
            driveModal( [&]() { sim.new_model(); },
                        [&]( QWidget* active )
                        {
                           if ( qobject_cast<US_ModelGui*>( active ) == nullptr )
                           {
                              return false;
                           }
                           QPushButton* list   = findButtonByText( *active, QStringLiteral( "List Available Models" ) );
                           QPushButton* accept = findButtonByText( *active, QStringLiteral( "Accept" ) );
                           QPushButton* cancel = findButtonByText( *active, QStringLiteral( "Cancel" ) );
                           auto*        models = active->findChild<QListWidget*>();
                           if ( list == nullptr || accept == nullptr || cancel == nullptr || models == nullptr )
                           {
                              return false;
                           }
                           list->click();
                           const QList<QListWidgetItem*> found = models->findItems( other.description, Qt::MatchExactly );
                           listed                              = !found.isEmpty();
                           if ( listed )
                           {
                              models->setCurrentItem( found.first() );
                              emit models->itemClicked( found.first() );
                           }
                           // Queued, so the watchdog can still close a box this click opens.
                           QMetaObject::invokeMethod( listed ? accept : cancel, "click", Qt::QueuedConnection );
                           return true;
                        } );
         QVERIFY( handled );
         QVERIFY2( listed, "the model dialog did not list the models on disk" );
         QCOMPARE( sim.system.description, other.description );
         QCOMPARE( sim.system.modelGUID, other.modelGUID );
         QCOMPARE( sim.system.components[0].s, other.components[0].s );
         QVERIFY( !sim.pb_saveSim->isEnabled() );
      }
};

US3_GUI_TEST_MAIN( US_AstfemCosedGuiTest )

#include "test_us_astfem_cosed_gui.moc"
