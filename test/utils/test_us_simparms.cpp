#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us3_test_io.h"
#include "us_astfem_math.h"
#include "us_settings.h"
#include "us_simparms.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <cstring>
#include <gmock/gmock-matchers.h>

using ::testing::_;
using ::testing::An;
using ::testing::DoAll;
using ::testing::Return;
using ::testing::SetArgReferee;
using ::testing::StrictMock;

class US_SimulationParametersTest : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         simparms = std::make_unique<US_SimulationParameters>();
         tempDir  = std::make_unique<QTemporaryDir>();
         ASSERT_TRUE( tempDir->isValid() );
      }

      void TearDown() override
      {
         simparms.reset();
         tempDir.reset();
         QtTestBase::TearDown();
      }

      std::unique_ptr<US_SimulationParameters> simparms;
      std::unique_ptr<QTemporaryDir>           tempDir;

      // Helper to create test RawData
      US_DataIO::RawData                       createTestRawData()
      {
         US_DataIO::RawData rawData{};
         rawData.type[0]     = '\0'; // Clear the type array by setting first char to null terminator
         rawData.channel     = 'A';
         rawData.cell        = 1;
         rawData.description = "Test data";

         // Add some test scans
         US_DataIO::Scan scan{};
         scan.seconds     = 0.0;
         scan.omega2t     = 0.0;
         scan.rpm         = 3000.0;
         scan.temperature = 20.0;
         rawData.scanData << scan;

         scan.seconds = 3600.0;
         scan.omega2t = 3600.0 * 3000.0 * 3000.0 * 4.0 * M_PI * M_PI / ( 60.0 * 60.0 );
         rawData.scanData << scan;

         return rawData;
      }

      // Helper to create test EditedData
      US_DataIO::EditedData createTestEditedData()
      {
         US_DataIO::EditedData editData{};
         editData.runID    = "test_run";
         editData.dataType = "RA";
         editData.channel  = "A";
         editData.cell     = "1";
         editData.meniscus = 5.8;
         editData.bottom   = 7.2;

         // Add test scans
         US_DataIO::Scan scan{};
         scan.seconds = 0.0;
         scan.omega2t = 0.0;
         scan.rpm     = 3000.0;
         editData.scanData << scan;

         scan.seconds = 3600.0;
         scan.omega2t = 3600.0 * 3000.0 * 3000.0 * 4.0 * M_PI * M_PI / ( 60.0 * 60.0 );
         editData.scanData << scan;

         return editData;
      }

      // Write the run file initFromData reads: rotor calibration 2 (etc/rotors/C0000002.xml) and,
      // for cell 2 channel C, the centerpiece with serial number 4 (etc/abstractCenterpieces.xml).
      ::testing::AssertionResult writeRunFile( const QString& runID, const QString& dataType )
      {
         const QString dir = US_Settings::resultDir() + "/" + runID;
         if ( !QDir().mkpath( dir ) )
         {
            return ::testing::AssertionFailure() << "cannot create " << dir.toStdString();
         }
         return us3WriteTestFile( dir + "/" + runID + "." + dataType + ".xml",
                                  "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                  "<experiment>\n"
                                  "<calibration id=\"2\" coeff1=\"0\" coeff2=\"0\" />\n"
                                  "<dataset cell=\"2\" channel=\"C\">\n"
                                  "<centerpiece id=\"4\" />\n"
                                  "</dataset>\n"
                                  "</experiment>\n" );
      }

      // Helper to create test XML content; every value differs from the constructor default.
      QString createTestSimParmsXml()
      {
         return QString( "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                         "<!DOCTYPE US_SimParams>\n"
                         "<SimParams version=\"1.0\">\n"
                         "<params meshType=\"Claverie\" gridType=\"Fixed\" simpoints=\"350\" "
                         "radialres=\"0.002\" meniscus=\"6.1\" bottom=\"7.05\" "
                         "rnoise=\"0.0\" lrnoise=\"0.0\" tinoise=\"0.0\" rinoise=\"0.0\" "
                         "temperature=\"22.5\" bandform=\"1\" bandvolume=\"0.025\" "
                         "rotorCalID=\"2\" rotorcoeffs=\"1.5e-08 2.5e-12\" "
                         "sector=\"2\" pathlength=\"0.3\" angle=\"0.5\" width=\"0.323\">\n"
                         "<speedstep rotorspeed=\"3000\" scans=\"50\" timefirst=\"0\" timelast=\"3600\" "
                         "w2tfirst=\"0.0\" w2tlast=\"3600000.0\" duration_hrs=\"1\" duration_mins=\"0\" "
                         "delay_hrs=\"0\" delay_mins=\"0\" acceleration=\"400\" accelerflag=\"1\" />\n"
                         "</params>\n"
                         "</SimParams>\n" );
      }
};

// Constructor Tests
TEST_F(US_SimulationParametersTest, Constructor_InitializesCorrectly) {
    EXPECT_TRUE(simparms->mesh_radius.isEmpty());
    EXPECT_EQ(simparms->speed_step.size(), 1);
    EXPECT_EQ(simparms->sim_speed_prof.size(), 1);
    EXPECT_EQ(simparms->simpoints, 200);
    EXPECT_EQ(simparms->meshType, US_SimulationParameters::ASTFEM);
    EXPECT_EQ(simparms->gridType, US_SimulationParameters::MOVING);
    EXPECT_EQ(simparms->radial_resolution, 0.001);
    EXPECT_EQ(simparms->meniscus, 5.8);
    EXPECT_EQ(simparms->bottom, 7.2);
    EXPECT_EQ(simparms->rnoise, 0.0);
    EXPECT_EQ(simparms->lrnoise, 0.0);
    EXPECT_EQ(simparms->tinoise, 0.0);
    EXPECT_EQ(simparms->rinoise, 0.0);
    EXPECT_EQ(simparms->temperature, 20.0);
    EXPECT_EQ(simparms->rotorCalID, "0");
    EXPECT_FALSE(simparms->band_forming);
    EXPECT_EQ(simparms->band_volume, 0.015);
    EXPECT_EQ(simparms->bottom_position, 7.2);
    EXPECT_EQ(simparms->rotorcoeffs[0], 0.0);
    EXPECT_EQ(simparms->rotorcoeffs[1], 0.0);
    EXPECT_EQ(simparms->cp_sector, 0);
    EXPECT_EQ(simparms->cp_pathlen, 1.2);
    EXPECT_EQ(simparms->cp_angle, 2.5);
    EXPECT_EQ(simparms->cp_width, 0.0);
    EXPECT_FALSE(simparms->sim);
    EXPECT_EQ(simparms->tsobj, nullptr);
    EXPECT_FALSE(simparms->firstScanIsConcentration);
}

// SpeedProfile Constructor Tests
TEST_F(US_SimulationParametersTest, SpeedProfile_Constructor_InitializesCorrectly) {
    US_SimulationParameters::SpeedProfile sp;

    EXPECT_EQ(sp.duration_hours, 0);
    EXPECT_EQ(sp.duration_minutes, 0.0);
    EXPECT_EQ(sp.delay_hours, 0);
    EXPECT_EQ(sp.delay_minutes, 0.0);
    EXPECT_EQ(sp.scans, 0);
    EXPECT_EQ(sp.rotorspeed, 0);
    EXPECT_EQ(sp.acceleration, 400);
    EXPECT_TRUE(sp.acceleration_flag);
    EXPECT_EQ(sp.w2t_first, 0.0);
    EXPECT_EQ(sp.w2t_last, 0.0);
    EXPECT_EQ(sp.time_first, 0);
    EXPECT_EQ(sp.time_last, 0);
    EXPECT_EQ(sp.avg_speed, 0.0);
    EXPECT_EQ(sp.speed_stddev, 0.0);
    EXPECT_EQ(sp.set_speed, 0);
}

// SimSpeedProf Constructor Tests
TEST_F(US_SimulationParametersTest, SimSpeedProf_Constructor_InitializesCorrectly) {
    US_SimulationParameters::SimSpeedProf ssp;

    EXPECT_EQ(ssp.acceleration, 400.0);
    EXPECT_TRUE(ssp.rpm_timestate.isEmpty());
    EXPECT_TRUE(ssp.w2t_timestate.isEmpty());
    EXPECT_EQ(ssp.w2t_b_accel, 0.0);
    EXPECT_EQ(ssp.w2t_e_accel, 0.0);
    EXPECT_EQ(ssp.w2t_e_step, 0.0);
    EXPECT_EQ(ssp.avg_speed, 0.0);
    EXPECT_EQ(ssp.rotorspeed, 0);
    EXPECT_EQ(ssp.duration, 0);
    EXPECT_EQ(ssp.time_b_accel, 0);
    EXPECT_EQ(ssp.time_e_accel, 0);
    EXPECT_EQ(ssp.time_f_scan, 0);
    EXPECT_EQ(ssp.time_l_scan, 0);
}

// SetHardware Tests
TEST_F(US_SimulationParametersTest, SetHardware_WithoutDatabase_SetsDefaults) {
    QString testCalID = "test_cal_123";
    int testCp = 1;
    int testCh = 0;

    simparms->setHardware(testCalID, testCp, testCh);

    EXPECT_EQ(simparms->rotorCalID, testCalID);
}

TEST_F( US_SimulationParametersTest, SetHardware_DisconnectedDatabaseUsesLocalHardwareFiles )
{
   US_SimulationParameters local;
   ASSERT_TRUE( local.setHardware( "0", 3, 1 ) );

   StrictMock<US_DB2_Mock> db;
   EXPECT_CALL( db, isConnected() ).Times( ::testing::AtLeast( 1 ) ).WillRepeatedly( Return( false ) );
   EXPECT_TRUE( simparms->setHardware( &db, "0", 3, 1 ) );
   EXPECT_EQ( QString( "0" ), simparms->rotorCalID );
   EXPECT_DOUBLE_EQ( local.bottom_position, simparms->bottom_position );
   EXPECT_DOUBLE_EQ( local.cp_pathlen, simparms->cp_pathlen );
   EXPECT_DOUBLE_EQ( local.cp_width, simparms->cp_width );
   EXPECT_EQ( local.cp_sector, simparms->cp_sector );
}

TEST_F( US_SimulationParametersTest, SetHardware_NegativeCpSelectsTheCenterpieceBySerialNumber )
{
   // Serial number 4 is the fourth entry in etc/abstractCenterpieces.xml: Epon 6-channel rectangular.
   ASSERT_TRUE( simparms->setHardware( "0", -4, 1 ) );
   EXPECT_DOUBLE_EQ( 6.613, simparms->bottom_position );
   EXPECT_DOUBLE_EQ( 0.3, simparms->cp_pathlen );
   EXPECT_DOUBLE_EQ( 0.323, simparms->cp_width );
   EXPECT_EQ( 2, simparms->cp_sector ); // rectangular
   EXPECT_FALSE( simparms->band_forming );
}

TEST_F( US_SimulationParametersTest, SetHardware_RejectsOutOfRangeIndexes )
{
   EXPECT_FALSE( simparms->setHardware( "0", 9999, 0 ) );
   EXPECT_FALSE( simparms->setHardware( "0", 0, 9999 ) );
}

// Load SimParms Tests
TEST_F( US_SimulationParametersTest, LoadSimparms_ValidFile_LoadsCorrectly )
{
   const QString filename = tempDir->filePath( "test_simparms.xml" );
   ASSERT_TRUE( us3WriteTestFile( filename, createTestSimParmsXml().toUtf8() ) );

   EXPECT_EQ( simparms->load_simparms( filename ), 0 );

   EXPECT_EQ( simparms->meshType, US_SimulationParameters::CLAVERIE );
   EXPECT_EQ( simparms->gridType, US_SimulationParameters::FIXED );
   EXPECT_EQ( simparms->simpoints, 350 );
   EXPECT_EQ( simparms->radial_resolution, 0.002 );
   EXPECT_EQ( simparms->meniscus, 6.1 );
   EXPECT_EQ( simparms->bottom, 7.05 );
   EXPECT_EQ( simparms->temperature, 22.5 );
   EXPECT_TRUE( simparms->band_forming );
   EXPECT_EQ( simparms->band_volume, 0.025 );
   EXPECT_EQ( simparms->rotorCalID, QString( "2" ) );
   EXPECT_EQ( simparms->rotorcoeffs[0], 1.5e-08 );
   EXPECT_EQ( simparms->rotorcoeffs[1], 2.5e-12 );
   EXPECT_EQ( simparms->cp_sector, 2 );
   EXPECT_EQ( simparms->cp_pathlen, 0.3 );
   EXPECT_EQ( simparms->cp_angle, 0.5 );
   EXPECT_EQ( simparms->cp_width, 0.323 );
   ASSERT_EQ( simparms->speed_step.size(), 1 );
   EXPECT_EQ( simparms->speed_step[0].rotorspeed, 3000 );
   EXPECT_EQ( simparms->speed_step[0].scans, 50 );
   EXPECT_EQ( simparms->speed_step[0].time_last, 3600 );
}

TEST_F(US_SimulationParametersTest, LoadSimparms_NonExistentFile_ReturnsError) {
    QString nonExistentFile = tempDir->path() + "/non_existent.xml";

    int result = simparms->load_simparms(nonExistentFile);

    EXPECT_EQ(result, -1);
}

// Save SimParms Tests
TEST_F(US_SimulationParametersTest, SaveSimparms_ValidParameters_SavesCorrectly) {
    simparms->meshType = US_SimulationParameters::CLAVERIE;
    simparms->gridType = US_SimulationParameters::FIXED;
    simparms->simpoints = 150;
    simparms->temperature = 25.0;
    simparms->band_forming = true;
    simparms->band_volume = 0.02;

    QString filename = tempDir->path() + "/test_save.xml";

    int result = simparms->save_simparms(filename);

    EXPECT_EQ(result, 0);
    EXPECT_TRUE(QFile::exists(filename));

    // Verify content by loading it back
    US_SimulationParameters loadedParams;
    int loadResult = loadedParams.load_simparms(filename);
    EXPECT_EQ(loadResult, 0);
    EXPECT_EQ(loadedParams.meshType, US_SimulationParameters::CLAVERIE);
    EXPECT_EQ(loadedParams.gridType, US_SimulationParameters::FIXED);
    EXPECT_EQ(loadedParams.simpoints, 150);
    EXPECT_EQ(loadedParams.temperature, 25.0);
    EXPECT_TRUE(loadedParams.band_forming);
    EXPECT_EQ(loadedParams.band_volume, 0.02);
}

// Compute Speed Steps Tests
TEST_F(US_SimulationParametersTest, ComputeSpeedSteps_SingleSpeedScans_CreatesOneStep) {
    QVector<US_DataIO::Scan> scans;

    // Create scans with constant speed
    for (int i = 0; i < 10; ++i) {
       US_DataIO::Scan scan{};
       scan.seconds = i * 360.0; // 6-minute intervals
       scan.rpm     = 3000.0;
       scan.omega2t = scan.seconds * scan.rpm * scan.rpm * 4.0 * M_PI * M_PI / ( 60.0 * 60.0 );
       scans << scan;
    }

    QVector<US_SimulationParameters::SpeedProfile> speedSteps;
    US_SimulationParameters::computeSpeedSteps(&scans, speedSteps);

    EXPECT_EQ(speedSteps.size(), 1);
    EXPECT_EQ(speedSteps[0].rotorspeed, 3000);
    EXPECT_EQ(speedSteps[0].scans, 10);
    EXPECT_GT(speedSteps[0].avg_speed, 2999.0);
    EXPECT_LT(speedSteps[0].avg_speed, 3001.0);
}

// InitFromData Tests
// The run file names calibration 2 and, for cell 2 channel C, centerpiece serial 4. Channel C is
// row 1 of that centerpiece: bottom 6.613, path length 0.3, width 0.323, angle 0, rectangular (2).
// Calibration 2 has coefficients 1.20642e-08 and 5.29077e-12, so at 3000 rpm the bottom is
// 6.613 + 1.20642e-08 * 3000 + 5.29077e-12 * 9e6 = 6.613 + 3.61926e-05 + 4.761693e-05 = 6.61308380953.
TEST_F( US_SimulationParametersTest, InitFromData_RawData_SetsBasicParameters )
{
   US_DataIO::RawData rawData = createTestRawData();
   rawData.channel            = 'C';
   rawData.cell               = 2;
   ASSERT_TRUE( writeRunFile( "initraw_run", "RA" ) );

   simparms->initFromData( nullptr, rawData, true, QString( "initraw_run" ), QString( "RA" ) );

   EXPECT_EQ( simparms->rotorCalID, QString( "2" ) );
   EXPECT_EQ( simparms->rotorcoeffs[0], 1.20642e-08 );
   EXPECT_EQ( simparms->rotorcoeffs[1], 5.29077e-12 );
   EXPECT_EQ( simparms->bottom_position, 6.613 );
   EXPECT_EQ( simparms->cp_pathlen, 0.3 );
   EXPECT_EQ( simparms->cp_width, 0.323 );
   EXPECT_EQ( simparms->cp_angle, 0.0 );
   EXPECT_EQ( simparms->cp_sector, 2 );
   // The sum of three rounded terms near 6.6 is good to a few units in 1e-15.
   EXPECT_NEAR( simparms->bottom, 6.61308380953, 1e-12 );
   ASSERT_EQ( simparms->speed_step.size(), 1 );
   EXPECT_EQ( simparms->speed_step[0].rotorspeed, 3000 );
   EXPECT_EQ( simparms->speed_step[0].scans, 2 );
}

// Edited data gives its own meniscus, and a positive edited bottom replaces the computed one.
TEST_F( US_SimulationParametersTest, InitFromData_EditedData_SetsBasicParameters )
{
   US_DataIO::EditedData editData = createTestEditedData();
   editData.runID                 = "initedit_run";
   editData.channel               = "C";
   editData.cell                  = "2";
   editData.meniscus              = 6.05;
   editData.bottom                = 7.01;
   ASSERT_TRUE( writeRunFile( editData.runID, editData.dataType ) );

   simparms->initFromData( nullptr, editData, true );

   EXPECT_EQ( simparms->meniscus, 6.05 );
   EXPECT_EQ( simparms->bottom, 7.01 );
   EXPECT_EQ( simparms->rotorCalID, QString( "2" ) );
   EXPECT_EQ( simparms->rotorcoeffs[0], 1.20642e-08 );
   EXPECT_EQ( simparms->rotorcoeffs[1], 5.29077e-12 );
   EXPECT_EQ( simparms->bottom_position, 6.613 );
   EXPECT_EQ( simparms->cp_pathlen, 0.3 );
   EXPECT_EQ( simparms->cp_sector, 2 );
}

// With no positive edited bottom, the bottom is computed from the centerpiece and rotor stretch.
TEST_F( US_SimulationParametersTest, InitFromData_EditedDataWithoutBottomComputesIt )
{
   US_DataIO::EditedData editData = createTestEditedData();
   editData.runID                 = "initedit0_run";
   editData.channel               = "C";
   editData.cell                  = "2";
   editData.bottom                = 0.0;
   ASSERT_TRUE( writeRunFile( editData.runID, editData.dataType ) );

   simparms->initFromData( nullptr, editData, true );

   EXPECT_NEAR( simparms->bottom, 6.61308380953, 1e-12 );
}
TEST_F( US_SimulationParametersTest, EditRadiiSpanTheWholeColumn )
{
   US_DataIO::EditValues ev;
   US_SimulationParameters::editRadiiFromCell( ev, 5.8, 7.2, 0.001 );

   EXPECT_DOUBLE_EQ( ev.meniscus, 5.8 );
   EXPECT_DOUBLE_EQ( ev.bottom, 7.2 );
   EXPECT_DOUBLE_EQ( ev.rangeLeft, 5.8 + 0.001 );
   EXPECT_DOUBLE_EQ( ev.baseline, 5.8 + 0.0055 );
   EXPECT_DOUBLE_EQ( ev.rangeRight, 7.2 );
   EXPECT_DOUBLE_EQ( ev.plateau, 7.2 - 0.3 );
}

TEST_F( US_SimulationParametersTest, EditRangeExcludesTheMeniscusSpike )
{
   // The simulators put a spike at the meniscus reading of their grid.
   const double    meniscus   = 5.8;
   const double    resolution = 0.001;
   QVector<double> xvalues;
   for ( int jj = 0; jj < 100; jj++ )
   {
      xvalues << meniscus + jj * resolution;
   }

   US_DataIO::EditValues ev;
   US_SimulationParameters::editRadiiFromCell( ev, meniscus, 5.9, resolution );

   EXPECT_EQ( US_DataIO::index( xvalues, ev.rangeLeft ), 1 );
}

TEST_F( US_SimulationParametersTest, EditRadiiHoldMeniscusInsetsFixedOnAShortColumn )
{
   US_DataIO::EditValues ev;
   US_SimulationParameters::editRadiiFromCell( ev, 5.8, 6.111, 0.001 );

   EXPECT_DOUBLE_EQ( ev.rangeLeft, 5.8 + 0.001 );
   EXPECT_DOUBLE_EQ( ev.baseline, 5.8 + 0.0055 );
}

TEST_F( US_SimulationParametersTest, EditRadiiScaleThePlateauInsetOnAShortColumn )
{
   // A 0.311 cm column cannot use the standard 0.3 cm plateau inset.
   const double          meniscus = 5.8;
   const double          bottom   = 6.111;

   US_DataIO::EditValues ev;
   US_SimulationParameters::editRadiiFromCell( ev, meniscus, bottom, 0.001 );

   EXPECT_GT( ev.plateau, ev.baseline );
   EXPECT_LT( ev.plateau, ev.rangeRight );
   EXPECT_DOUBLE_EQ( ev.rangeRight, bottom );

   double frac = ( ev.plateau - meniscus ) / ( bottom - meniscus );
   EXPECT_GT( frac, 0.5 );
   EXPECT_LT( frac, 1.0 );
}

namespace
{
US_DataIO::EditedData editedWithScanTimes( double first, double last )
{
   US_DataIO::EditedData edata{};
   US_DataIO::Scan       scan{};
   scan.seconds = first;
   edata.scanData << scan;
   scan.seconds = last;
   edata.scanData << scan;
   return edata;
}

US_SimulationParameters::SpeedProfile stepWithTimes( int first, int last )
{
   US_SimulationParameters::SpeedProfile step;
   step.time_first = first;
   step.time_last  = last;
   step.rotorspeed = 45000;
   return step;
}
} // namespace

TEST_F( US_SimulationParametersTest, SpeedStepsCoverData_StepSpanningScans )
{
   const QVector<US_SimulationParameters::SpeedProfile> steps{ stepWithTimes( 100, 5000 ) };

   EXPECT_TRUE( US_SimulationParameters::speedStepsCoverData( steps, editedWithScanTimes( 100, 5000 ) ) );
   EXPECT_TRUE( US_SimulationParameters::speedStepsCoverData( steps, editedWithScanTimes( 200, 4000 ) ) );
}

TEST_F( US_SimulationParametersTest, SpeedStepsCoverData_ScansOutsideStep )
{
   const QVector<US_SimulationParameters::SpeedProfile> steps{ stepWithTimes( 100, 5000 ) };

   EXPECT_FALSE( US_SimulationParameters::speedStepsCoverData( steps, editedWithScanTimes( 99, 4000 ) ) );
   EXPECT_FALSE( US_SimulationParameters::speedStepsCoverData( steps, editedWithScanTimes( 200, 5001 ) ) );
}

// Scan times count in whole seconds, as the cluster fit (us_mpi_analysis) counts them
TEST_F( US_SimulationParametersTest, SpeedStepsCoverData_WholeSeconds )
{
   const QVector<US_SimulationParameters::SpeedProfile> steps{ stepWithTimes( 100, 5000 ) };

   EXPECT_TRUE( US_SimulationParameters::speedStepsCoverData( steps, editedWithScanTimes( 100.0, 5000.4 ) ) );
   EXPECT_TRUE( US_SimulationParameters::speedStepsCoverData( steps, editedWithScanTimes( 100.9, 5000.9 ) ) );
   EXPECT_FALSE( US_SimulationParameters::speedStepsCoverData( steps, editedWithScanTimes( 99.9, 4000.0 ) ) );
   EXPECT_FALSE( US_SimulationParameters::speedStepsCoverData( steps, editedWithScanTimes( 200.0, 5001.0 ) ) );
}

TEST_F( US_SimulationParametersTest, SpeedStepsCoverData_NoStepsOrNoScans )
{
   const QVector<US_SimulationParameters::SpeedProfile> steps{ stepWithTimes( 100, 5000 ) };

   EXPECT_FALSE( US_SimulationParameters::speedStepsCoverData( {}, editedWithScanTimes( 200, 4000 ) ) );
   EXPECT_FALSE( US_SimulationParameters::speedStepsCoverData( steps, US_DataIO::EditedData{} ) );
}

namespace
{
US_SimulationParameters::SpeedProfile stepWithScans( int rotorspeed, int scans )
{
   US_SimulationParameters::SpeedProfile step;
   step.rotorspeed = rotorspeed;
   step.scans      = scans;
   return step;
}
} // namespace

TEST_F( US_SimulationParametersTest, MergeTimeStateSteps_KeepsExperimentScanCounts )
{
   QVector<US_SimulationParameters::SpeedProfile> steps{ stepWithScans( 40000, 30 ), stepWithScans( 50000, 20 ) };
   QVector<US_SimulationParameters::SpeedProfile> tssteps{ stepWithScans( 40100, 7 ),
                                                           stepWithScans( 50100, 8 ),
                                                           stepWithScans( 60100, 9 ) };

   US_SimulationParameters::mergeTimeStateSteps( steps, tssteps );

   ASSERT_EQ( steps.size(), 3 );
   EXPECT_EQ( steps[0].rotorspeed, 40100 );
   EXPECT_EQ( steps[1].rotorspeed, 50100 );
   EXPECT_EQ( steps[2].rotorspeed, 60100 );
   EXPECT_EQ( steps[0].scans, 30 );
   EXPECT_EQ( steps[1].scans, 20 );
   EXPECT_EQ( steps[2].scans, 20 ); // an extra step takes the last experiment step's count
   EXPECT_EQ( tssteps[0].scans, 30 );
   EXPECT_EQ( tssteps[2].scans, 20 );
}

TEST_F( US_SimulationParametersTest, MergeTimeStateSteps_NoExperimentStepsUsesTimeState )
{
   QVector<US_SimulationParameters::SpeedProfile> steps;
   QVector<US_SimulationParameters::SpeedProfile> tssteps{ stepWithScans( 45000, 12 ) };

   US_SimulationParameters::mergeTimeStateSteps( steps, tssteps );

   ASSERT_EQ( steps.size(), 1 );
   EXPECT_EQ( steps[0].rotorspeed, 45000 );
   EXPECT_EQ( steps[0].scans, 12 );
   EXPECT_EQ( tssteps[0].scans, 12 );
}

TEST_F( US_SimulationParametersTest, MergeTimeStateSteps_NoTimeStateStepsKeepsExperimentSteps )
{
   QVector<US_SimulationParameters::SpeedProfile> steps{ stepWithScans( 40000, 30 ) };
   QVector<US_SimulationParameters::SpeedProfile> tssteps;

   US_SimulationParameters::mergeTimeStateSteps( steps, tssteps );

   ASSERT_EQ( steps.size(), 1 );
   EXPECT_EQ( steps[0].rotorspeed, 40000 );
   EXPECT_EQ( steps[0].scans, 30 );
}

// Every field of a new simulation speed profile starts at zero or its
// default, whatever the memory held before.
TEST_F( US_SimulationParametersTest, SimSpeedProfStartsAtKnownValues )
{
   alignas( US_SimulationParameters::SimSpeedProf ) unsigned char storage[sizeof( US_SimulationParameters::SimSpeedProf )];
   std::memset( storage, 0x5a, sizeof storage );
   auto* ssp = new ( storage ) US_SimulationParameters::SimSpeedProf();
   EXPECT_EQ( ssp->time_e_step, 0 );
   EXPECT_EQ( ssp->time_l_scan, 0 );
   EXPECT_EQ( ssp->acceleration, 400.0 );
   ssp->~SimSpeedProf();
}

// The rotor and centerpiece come from the experiment of the investigator
// given, so that a report on another investigator's run finds them.
TEST_F( US_SimulationParametersTest, InitFromEditedDataLooksUpTheGivenInvestigatorsRun )
{
   ::testing::NiceMock<US_DB2_Mock> db;
   QStringList                      lookups;
   ON_CALL( db, query( ::testing::An<const QStringList&>() ) )
      .WillByDefault(
         [&]( const QStringList& q )
         {
            if ( q.value( 0 ) == "get_experiment_info_by_runID" )
            {
               lookups << q.join( "|" );
            }
         } );
   ON_CALL( db, lastErrno() ).WillByDefault( Return( IUS_DB2::NOROWS ) );
   ON_CALL( db, isConnected() ).WillByDefault( Return( false ) );

   US_DataIO::EditedData editData = createTestEditedData();
   const int             saved    = US_Settings::us_inv_ID();
   US_Settings::set_us_inv_ID( 3 );

   simparms->initFromData( &db, editData, true, 7 );
   simparms->initFromData( &db, editData, true );
   US_Settings::set_us_inv_ID( saved );

   EXPECT_EQ( lookups,
              QStringList( { "get_experiment_info_by_runID|" + editData.runID + "|7",
                             "get_experiment_info_by_runID|" + editData.runID + "|3" } ) );
}

// Experiment speed steps cover the data when the scans lie within the run
// they describe, from the first step's start to the last step's end, as the
// cluster analysis that fits the models decides it.
TEST_F( US_SimulationParametersTest, SpeedStepsCoverData_MultiSpeedRun )
{
   const QVector<US_SimulationParameters::SpeedProfile> steps{ stepWithTimes( 100, 3000 ), stepWithTimes( 3100, 8000 ) };

   EXPECT_TRUE( US_SimulationParameters::speedStepsCoverData( steps, editedWithScanTimes( 200, 7900 ) ) );
   EXPECT_TRUE( US_SimulationParameters::speedStepsCoverData( steps, editedWithScanTimes( 3200, 7000 ) ) );
   EXPECT_FALSE( US_SimulationParameters::speedStepsCoverData( steps, editedWithScanTimes( 99, 7900 ) ) );
   EXPECT_FALSE( US_SimulationParameters::speedStepsCoverData( steps, editedWithScanTimes( 200, 8001 ) ) );
}

namespace
{
double omegaSquared( double rpm )
{
   const double omega = rpm * M_PI / 30.0;
   return omega * omega;
}

struct SimStep
{
      int          rpm;
      int          seconds;
      bool         ramp;
      QVector<int> scans;       // Seconds since the start of the run
      int          accel = 250; // rpm/s
};

// Write the steps' time state, read it back and rebuild the speed steps from it
void rebuildFromTimeState( const QVector<SimStep>& steps, const QString& path, US_SimulationParameters& params )
{
   US_DataIO::RawData data;
   params.sim = true;
   params.speed_step.clear();
   for ( const SimStep& step : steps )
   {
      US_SimulationParameters::SpeedProfile profile;
      profile.duration_hours    = 0;
      profile.duration_minutes  = step.seconds / 60.0;
      profile.rotorspeed        = step.rpm;
      profile.set_speed         = step.rpm;
      profile.acceleration      = step.accel;
      profile.acceleration_flag = step.ramp;
      params.speed_step << profile;
      for ( int seconds : step.scans )
      {
         US_DataIO::Scan scan;
         scan.seconds     = seconds;
         scan.temperature = 20.0;
         data.scanData << scan;
      }
   }
   ASSERT_GT( US_AstfemMath::writetimestate( path, params, data ), 0 );
   ASSERT_EQ( steps.size(), params.simSpeedsFromTimeState( path ) );
   ASSERT_EQ( steps.size(), params.speedstepsFromSSprof() );
}

// Omega2T is stored as F4
void expectW2t( double expected, double actual )
{
   EXPECT_NEAR( expected, actual, expected * 1.0e-6 );
}
} // namespace

TEST_F( US_SimulationParametersTest, TimeStateWithoutARampRebuildsAConstantStep )
{
   // A first scan at time zero is possible when nothing ramps
   for ( int first : { 0, 300 } )
   {
      SCOPED_TRACE( first );
      US_SimulationParameters params;
      ASSERT_NO_FATAL_FAILURE( rebuildFromTimeState( { { 30000, 600, false, { first, 600 } } },
                                                     tempDir->filePath( QString( "one%1.time_state.tmst" ).arg( first ) ),
                                                     params ) );
      const auto& step = params.speed_step[0];
      EXPECT_FALSE( step.acceleration_flag );
      EXPECT_EQ( 250, step.acceleration ); // Kept for the parameters dialog
      EXPECT_EQ( first, step.time_first );
      expectW2t( omegaSquared( 30000 ) * first, step.w2t_first );
      EXPECT_EQ( 610, step.time_last ); // The last step extends to the end
      expectW2t( omegaSquared( 30000 ) * 610, step.w2t_last );
      EXPECT_EQ( 0, params.sim_speed_prof[0].time_e_accel );
      EXPECT_EQ( first, params.sim_speed_prof[0].time_f_scan );
   }
}

TEST_F( US_SimulationParametersTest, TimeStateSpeedJumpsRebuildSeparateSteps )
{
   US_SimulationParameters params;
   ASSERT_NO_FATAL_FAILURE( rebuildFromTimeState( { { 30000, 600, false, { 300, 600 } }, { 50000, 900, false, { 900, 1500 } } },
                                                  tempDir->filePath( "two.time_state.tmst" ),
                                                  params ) );
   const double w1 = omegaSquared( 30000 );
   const double w2 = omegaSquared( 50000 );
   for ( const auto& step : params.speed_step )
   {
      EXPECT_FALSE( step.acceleration_flag );
      EXPECT_EQ( 250, step.acceleration );
   }
   const auto& one = params.speed_step[0];
   const auto& two = params.speed_step[1];
   EXPECT_EQ( 30000, one.rotorspeed );
   EXPECT_EQ( 300, one.time_first );
   EXPECT_EQ( 600, one.time_last );
   expectW2t( w1 * 300, one.w2t_first );
   expectW2t( w1 * 600, one.w2t_last );
   EXPECT_EQ( 50000, two.rotorspeed );
   EXPECT_EQ( 900, two.time_first );
   EXPECT_EQ( 1510, two.time_last );
   expectW2t( w1 * 600 + w2 * 300, two.w2t_first );
   expectW2t( w1 * 600 + w2 * 910, two.w2t_last );

   int time = 0;
   for ( const auto& profile : params.sim_speed_prof )
   {
      ASSERT_EQ( profile.duration, profile.rpm_timestate.size() );
      ASSERT_EQ( profile.duration, profile.w2t_timestate.size() );
      for ( int ii = 0; ii < profile.duration; ii++, time++ )
      {
         const bool second = time > 600;
         EXPECT_NEAR( second ? 50000 : 30000, profile.rpm_timestate[ii], 0.01 ) << time;
         expectW2t( second ? w1 * 600 + w2 * ( time - 600 ) : w1 * time, profile.w2t_timestate[ii] );
      }
   }
   EXPECT_EQ( 1510, time );
}

TEST_F( US_SimulationParametersTest, TimeStateRampsRebuildAsRampedSteps )
{
   const QVector<QVector<bool>> ramps = { { true }, { true, true }, { true, false }, { false, true } };
   for ( int ii = 0; ii < ramps.size(); ii++ )
   {
      SCOPED_TRACE( ii );
      QVector<SimStep> steps = { { 30000, 600, ramps[ii][0], { 300, 600 } } };
      if ( ramps[ii].size() > 1 )
      {
         steps << SimStep{ 50000, 900, ramps[ii][1], { 900, 1500 } };
      }
      US_SimulationParameters params;
      ASSERT_NO_FATAL_FAILURE(
         rebuildFromTimeState( steps, tempDir->filePath( QString( "mix%1.time_state.tmst" ).arg( ii ) ), params ) );
      for ( int jj = 0; jj < ramps[ii].size(); jj++ )
      {
         SCOPED_TRACE( jj );
         EXPECT_EQ( ramps[ii][jj], params.speed_step[jj].acceleration_flag );
         EXPECT_EQ( steps[jj].rpm, params.speed_step[jj].rotorspeed );
         EXPECT_EQ( steps[jj].scans.first(), params.speed_step[jj].time_first );
      }
   }
}

TEST_F( US_SimulationParametersTest, TimeStateDecelerationRebuildsAPositiveRate )
{
   US_SimulationParameters params;
   ASSERT_NO_FATAL_FAILURE(
      rebuildFromTimeState( { { 50000, 600, true, { 300, 600 }, 400 }, { 30000, 900, true, { 900, 1500 }, 400 } },
                            tempDir->filePath( "decel.time_state.tmst" ),
                            params ) );
   const auto& two = params.speed_step[1];
   EXPECT_TRUE( two.acceleration_flag );
   EXPECT_EQ( 400, two.acceleration );

   // The rebuilt steps can be written and integrated again
   US_DataIO::RawData data;
   US_DataIO::Scan    scan;
   scan.temperature = 20.0;
   for ( int seconds : { 300, 900 } )
   { // A ramped step needs a scan to be read back
      scan.seconds = seconds;
      data.scanData << scan;
   }
   const QString path = tempDir->filePath( "again.time_state.tmst" );
   ASSERT_GT( US_AstfemMath::writetimestate( path, params, data ), 0 );

   // 125 s up from rest, then a 50 s ramp down
   const double w1       = omegaSquared( 50000 );
   const double w2       = omegaSquared( 30000 );
   const double at_600   = w1 * ( 600 - 2.0 * 125 / 3.0 );
   const double expected = at_600 + ( w1 + std::sqrt( w1 * w2 ) + w2 ) / 3.0 * 50 + w2 * 250;
   const double w2t      = US_AstfemMath::calc_omega2t( at_600, 50000, 600, 30000, two.acceleration, 900 );
   EXPECT_NEAR( expected, w2t, expected * 1.0e-12 );

   US_SimulationParameters again = params;
   ASSERT_EQ( 2, again.simSpeedsFromTimeState( path ) );
   // The file sums whole seconds
   double file_w2t = 0.0;
   for ( const auto& profile : again.sim_speed_prof )
   {
      const int index = 900 - profile.time_b_accel;
      if ( index >= 0 && index < profile.w2t_timestate.size() )
      {
         file_w2t = profile.w2t_timestate[index];
      }
   }
   EXPECT_NEAR( expected, file_w2t, expected * 2.0e-3 );
}

TEST_F( US_SimulationParametersTest, TimeStateSpeedJumpAfterAnUnscannedOrShortStepKeepsBothSteps )
{
   const QVector<SimStep> first_steps = { { 30000, 600, false, {} }, { 30000, 15, false, { 5, 10 } },
                                          { 30000, 15, false, {} } };
   for ( int ii = 0; ii < first_steps.size(); ii++ )
   {
      SCOPED_TRACE( ii );
      const SimStep& first = first_steps[ii];
      const int      end   = first.seconds;
      US_SimulationParameters params;
      ASSERT_NO_FATAL_FAILURE( rebuildFromTimeState( { first, { 50000, 600, false, { end + 300, end + 600 } } },
                                                     tempDir->filePath( QString( "jump%1.time_state.tmst" ).arg( ii ) ),
                                                     params ) );
      const auto& one = params.speed_step[0];
      const auto& two = params.speed_step[1];
      EXPECT_EQ( 30000, one.rotorspeed );
      EXPECT_EQ( 50000, two.rotorspeed );
      EXPECT_FALSE( one.acceleration_flag );
      EXPECT_FALSE( two.acceleration_flag );
      EXPECT_NEAR( 30000.0, one.avg_speed, 0.01 );
      EXPECT_NEAR( 50000.0, two.avg_speed, 0.01 );

      // Without a scan of its own, a step takes its end as its scan times
      const int time_first = first.scans.isEmpty() ? end : first.scans.first();
      const int time_last  = first.scans.isEmpty() ? end : first.scans.last();
      EXPECT_EQ( time_first, one.time_first );
      EXPECT_EQ( time_last, one.time_last );
      EXPECT_EQ( time_first, params.sim_speed_prof[0].time_f_scan );
      EXPECT_EQ( time_last, params.sim_speed_prof[0].time_l_scan );
      expectW2t( omegaSquared( 30000 ) * time_first, one.w2t_first );
      expectW2t( omegaSquared( 30000 ) * end + omegaSquared( 50000 ) * 300, two.w2t_first );
   }
}
