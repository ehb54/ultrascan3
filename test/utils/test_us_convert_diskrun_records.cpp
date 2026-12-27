//! \file test_us_convert_diskrun_records.cpp
// The record-reading steps of a disk run: the experiment XML, the project it
// names, the per-triple solutions, and an RI run's intensity profile,
// including where they are permissive.

#include <gtest/gtest.h>

#include "support/disk_run_fixture.h"
#include "us3_file_test_base.h"

#include "ius_db2.h"
#include "us_convert.h"
#include "us_convertio.h"
#include "us_experiment.h"
#include "us_project.h"
#include "us_simparms.h"
#include "us_solution.h"
#include "us_util.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QXmlStreamReader>

using us3test::DatasetSpec;
using us3test::DiskRun;

namespace
{
// Two steps, as US_SimulationParameters serializes them.
QVector<SP_SPEEDPROFILE> twoSpeedSteps()
{
   QVector<SP_SPEEDPROFILE> steps( 2 );
   steps[0].rotorspeed = 40000;
   steps[0].scans      = 5;
   steps[1].rotorspeed = 50000;
   steps[1].scans      = 5;

   return steps;
}

QString guidOf( const US_Convert::TripleInfo& triple )
{
   return US_Util::uuid_unparse( (unsigned char*) const_cast<char*>( triple.tripleGUID ) );
}
}

class DiskRunRecordsTest : public Us3FileTestBase
{
   protected:
      QString parentDir() const
      {
         return caseWorkRoot();
      }

      // The raw-data step, which every record step builds on.
      int readRaw( const DiskRun& run )
      {
         return US_Convert::readUS3Disk( run.dir, allData, triples, runType );
      }

      QVector<US_DataIO::RawData>   allData;
      QList<US_Convert::TripleInfo> triples;
      QString                       runType;
      US_Experiment                 experiment;
};

TEST_F( DiskRunRecordsTest, ReadsTheExperimentAndMatchesItToTheTriples )
{
   const DiskRun run =
      us3test::writeDiskRun( parentDir(), "records-run", "RA", { DatasetSpec{ 1, 'A', "280" }, DatasetSpec{ 1, 'A', "410" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );

   EXPECT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::OK );

   EXPECT_EQ( experiment.runID.toStdString(), run.runID.toStdString() );
   EXPECT_EQ( experiment.expType.toStdString(), "velocity" );

   ASSERT_EQ( triples.size(), 2 );

   for ( int ii = 0; ii < triples.size(); ii++ )
   {
      // The experiment supplies what the filename scan could not.
      EXPECT_EQ( guidOf( triples[ii] ).toStdString(), run.rawGUIDs[ii].toStdString() );
      EXPECT_EQ( triples[ii].tripleFilename.toStdString(), run.aucFiles[ii].toStdString() );
      EXPECT_EQ( triples[ii].tripleID, ii + 1 );
      EXPECT_FALSE( triples[ii].excluded );
      EXPECT_EQ( triples[ii].solution.solutionGUID.toStdString(), run.solutionGUID.toStdString() );
   }
}

TEST_F( DiskRunRecordsTest, ReadsEachHardwareAndCalibrationFieldFromItsOwnAttribute )
{
   // The record is rewritten through saveToDisk() with every hardware ID and
   // both calibration coefficients distinct, so a field read from a
   // neighbouring attribute shows.  The coefficients are dyadic fractions,
   // exact as a float and as QString::number() text, so they compare exactly.
   const DiskRun run = us3test::writeDiskRun( parentDir(), "hardware-run", "RA", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );
   ASSERT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::OK );

   experiment.labID         = 3;
   experiment.instrumentID  = 5;
   experiment.operatorID    = 8;
   experiment.rotorID       = 6;
   experiment.calibrationID = 10;
   experiment.rotorCoeff1   = 0.5;
   experiment.rotorCoeff2   = 0.0625;
   QVector<SP_SPEEDPROFILE> noSteps;
   ASSERT_EQ( experiment.saveToDisk( triples, runType, run.runID, run.dir, noSteps ), US_Convert::OK );

   US_Experiment reread;
   ASSERT_EQ( reread.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::OK );

   EXPECT_EQ( reread.labID, 3 );
   EXPECT_EQ( reread.instrumentID, 5 );
   EXPECT_EQ( reread.operatorID, 8 );
   EXPECT_EQ( reread.rotorID, 6 );
   EXPECT_EQ( reread.calibrationID, 10 );
   EXPECT_EQ( reread.rotorCoeff1, 0.5 );
   EXPECT_EQ( reread.rotorCoeff2, 0.0625 );
}

TEST_F( DiskRunRecordsTest, NamesTheProjectButDoesNotLoadIt )
{
   // readFromDisk() copies the project id, GUID and description straight out
   // of the experiment XML.  Everything else about the project comes from the
   // separate P record, which the caller reads next.
   const DiskRun run = us3test::writeDiskRun( parentDir(), "project-named-run", "RA", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );

   ASSERT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::OK );

   EXPECT_EQ( experiment.project.projectGUID.toStdString(), run.projectGUID.toStdString() );
   EXPECT_EQ( experiment.project.projectDesc.toStdString(), "disk-run fixture project" );
}

TEST_F( DiskRunRecordsTest, ReportsCantOpenWhenTheExperimentXmlIsMissing )
{
   const DiskRun run = us3test::writeDiskRun( parentDir(), "no-xml-run", "RA", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );

   ASSERT_TRUE( QFile::remove( run.dir + run.runID + ".RA.xml" ) );

   EXPECT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::CANTOPEN );
}

TEST_F( DiskRunRecordsTest, ReportsBadXmlForAMalformedExperiment )
{
   const DiskRun run = us3test::writeDiskRun( parentDir(), "bad-xml-run", "RA", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );

   // One explicit corruption of this test's own copy: truncate mid-document.
   QFile xml( run.dir + run.runID + ".RA.xml" );
   ASSERT_TRUE( xml.open( QIODevice::ReadWrite ) );
   ASSERT_TRUE( xml.resize( xml.size() / 2 ) );
   xml.close();

   EXPECT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::BADXML );
}

TEST_F( DiskRunRecordsTest, IgnoresAnExperimentDatasetWithNoMatchingTriple )
{
   // The experiment describes two datasets but only one .auc is present.  The
   // reader reports OK and leaves the unmatched dataset out; readDiskRun() is
   // where this is reported.
   const DiskRun run = us3test::writeDiskRun(
      parentDir(), "extra-dataset-run", "RA", { DatasetSpec{ 1, 'A', "280" }, DatasetSpec{ 1, 'A', "410" } } );
   ASSERT_FALSE( run.dir.isEmpty() );

   ASSERT_TRUE( QFile::remove( run.dir + run.aucFiles[1] ) );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );
   ASSERT_EQ( triples.size(), 1 );

   EXPECT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::OK );

   ASSERT_EQ( triples.size(), 1 );
   EXPECT_EQ( guidOf( triples[0] ).toStdString(), run.rawGUIDs[0].toStdString() );
}

TEST_F( DiskRunRecordsTest, LeavesATripleWithNoExperimentDatasetUnfilled )
{
   // The mirror case: an .auc the experiment says nothing about.  Its triple
   // survives with no GUID and no filename rather than being rejected.
   const DiskRun run   = us3test::writeDiskRun( parentDir(), "extra-auc-run", "RA", { DatasetSpec{ 1, 'A', "280" } } );
   const DiskRun donor = us3test::writeDiskRun( parentDir(), "donor-run", "RA", { DatasetSpec{ 2, 'B', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_FALSE( donor.dir.isEmpty() );

   ASSERT_TRUE( QFile::copy( donor.dir + donor.aucFiles[0], run.dir + run.runID + ".RA.2.B.280.auc" ) );

   ASSERT_EQ( readRaw( run ), US_Convert::OK );
   ASSERT_EQ( triples.size(), 2 );

   EXPECT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::OK );

   ASSERT_EQ( triples.size(), 2 );
   EXPECT_EQ( triples[1].tripleDesc.toStdString(), "2 / B / 280" );
   EXPECT_TRUE( triples[1].tripleFilename.isEmpty() );
   EXPECT_EQ( triples[1].tripleID, 0 );
}

TEST_F( DiskRunRecordsTest, DoesNotReturnTheSerializedSpeedSteps )
{
   // saveToDisk() writes <speedstep> elements and this readFromDisk() overload walks
   // past them: it has no out parameter for them. The experiment and triple records
   // it does return are read in full around them.
   const DiskRun run =
      us3test::writeDiskRun( parentDir(), "speedstep-run", "RA", { DatasetSpec{ 1, 'A', "280" } }, twoSpeedSteps() );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );

   ASSERT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::OK );

   EXPECT_EQ( experiment.runID.toStdString(), run.runID.toStdString() );
   EXPECT_EQ( experiment.expType.toStdString(), "velocity" );
   ASSERT_EQ( triples.size(), 1 );
   EXPECT_EQ( guidOf( triples[0] ).toStdString(), run.rawGUIDs[0].toStdString() );
   EXPECT_EQ( triples[0].tripleFilename.toStdString(), run.aucFiles[0].toStdString() );
   EXPECT_EQ( triples[0].tripleID, 1 );
   EXPECT_EQ( triples[0].solution.solutionGUID.toStdString(), run.solutionGUID.toStdString() );

   // The steps are in the file, as written: read them back with the speed-step reader.
   QFile xml( run.dir + run.runID + ".RA.xml" );
   ASSERT_TRUE( xml.open( QIODevice::ReadOnly ) );
   QXmlStreamReader         reader( &xml );
   QVector<SP_SPEEDPROFILE> steps;
   while ( !reader.atEnd() )
   {
      reader.readNext();
      if ( reader.isStartElement() && reader.name() == QString( "speedstep" ) )
      {
         SP_SPEEDPROFILE step;
         US_SimulationParameters::speedstepFromXml( reader, step );
         steps << step;
      }
   }
   ASSERT_FALSE( reader.hasError() ) << reader.errorString().toStdString();
   ASSERT_EQ( steps.size(), 2 );
   EXPECT_EQ( steps[0].rotorspeed, 40000 );
   EXPECT_EQ( steps[0].scans, 5 );
   EXPECT_EQ( steps[1].rotorspeed, 50000 );
   EXPECT_EQ( steps[1].scans, 5 );
}

TEST_F( DiskRunRecordsTest, LoadsTheProjectRecordTheExperimentNames )
{
   const DiskRun run = us3test::writeDiskRun( parentDir(), "project-run", "RA", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );
   ASSERT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::OK );

   // saveToDisk() archived the P record alongside the experiment XML.
   US_Project project;
   QString    guid = experiment.project.projectGUID;

   EXPECT_EQ( project.readFromDisk( guid ), (int) IUS_DB2::OK );
   EXPECT_EQ( project.projectGUID.toStdString(), guid.toStdString() );
   EXPECT_EQ( project.projectDesc.toStdString(), "disk-run fixture project" );
}

TEST_F( DiskRunRecordsTest, ReportsNoProjectForAGuidWithNoRecord )
{
   US_Project project;
   QString    absent = "11111111-2222-3333-4444-555555555555";

   EXPECT_EQ( project.readFromDisk( absent ), (int) IUS_DB2::NO_PROJECT );
}

TEST_F( DiskRunRecordsTest, ReportsNoProjectForAnEmptyGuid )
{
   // An experiment with no project GUID.  The GUI reports it and clears the
   // project rather than refusing the run.
   US_Project project;
   QString    empty;

   EXPECT_EQ( project.readFromDisk( empty ), (int) IUS_DB2::NO_PROJECT );
}

TEST_F( DiskRunRecordsTest, ReportsNoSolutionForAGuidWithNoRecord )
{
   US_Solution solution;
   QString     absent = "66666666-7777-8888-9999-aaaaaaaaaaaa";

   EXPECT_EQ( solution.readFromDisk( absent ), (int) IUS_DB2::NO_SOLUTION );
}

TEST_F( DiskRunRecordsTest, FillsASolutionGapFromThePrecedingTriple )
{
   const DiskRun run =
      us3test::writeDiskRun( parentDir(),
                             "solution-gap-run",
                             "RA",
                             { DatasetSpec{ 1, 'A', "280" }, DatasetSpec{ 1, 'A', "410" }, DatasetSpec{ 2, 'B', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );
   ASSERT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::OK );
   ASSERT_EQ( triples.size(), 3 );

   triples[1].solution.solutionGUID.clear();
   triples[2].solution.solutionGUID.clear();

   US_ConvertIO::fillSolutionGaps( triples );

   EXPECT_EQ( triples[1].solution.solutionGUID.toStdString(), run.solutionGUID.toStdString() );
   EXPECT_EQ( triples[2].solution.solutionGUID.toStdString(), run.solutionGUID.toStdString() );
}

TEST_F( DiskRunRecordsTest, LeavesLeadingSolutionGapsEmpty )
{
   // The case that crashed US_ConvertGui::loadUS3Disk(): the first triple has
   // no solution GUID, so there is nothing to take one from.
   const DiskRun run =
      us3test::writeDiskRun( parentDir(),
                             "leading-gap-run",
                             "RA",
                             { DatasetSpec{ 1, 'A', "280" }, DatasetSpec{ 1, 'A', "410" }, DatasetSpec{ 2, 'B', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );
   ASSERT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::OK );
   ASSERT_EQ( triples.size(), 3 );

   triples[0].solution.solutionGUID.clear();
   triples[1].solution.solutionGUID.clear();

   US_ConvertIO::fillSolutionGaps( triples );

   EXPECT_TRUE( triples[0].solution.solutionGUID.isEmpty() );
   EXPECT_TRUE( triples[1].solution.solutionGUID.isEmpty() );
   EXPECT_EQ( triples[2].solution.solutionGUID.toStdString(), run.solutionGUID.toStdString() );
}

TEST_F( DiskRunRecordsTest, RoundTripsAnRiIntensityProfile )
{
   const DiskRun run = us3test::writeDiskRun( parentDir(), "ri-run", "RI", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );
   ASSERT_EQ( runType.toStdString(), "RI" );

   US_Experiment written;
   written.clear();
   written.opticalSystem = "RI";
   written.RIProfile << 1.5 << 2.5 << 3.5;

   ASSERT_EQ( written.saveRIDisk( run.runID, run.dir ), US_Convert::OK );

   EXPECT_EQ( experiment.readRIDisk( run.runID, run.dir ), US_Convert::OK );
   ASSERT_EQ( experiment.RIProfile.size(), 3 );
   EXPECT_DOUBLE_EQ( experiment.RIProfile[0], 1.5 );
   EXPECT_DOUBLE_EQ( experiment.RIProfile[2], 3.5 );
}

TEST_F( DiskRunRecordsTest, WritesAnEmptyProfileWhenTheOpticalSystemIsNotRi )
{
   // createRIXml() produces nothing unless opticalSystem is "RI", and
   // saveRIDisk() reports OK after writing that nothing.  The empty file then
   // reads back as BADXML, so the failure surfaces one step away from its
   // cause.  Pinned as current behavior, not endorsed.
   const DiskRun run = us3test::writeDiskRun( parentDir(), "ri-mislabelled-run", "RI", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );

   US_Experiment written;
   written.clear();
   written.opticalSystem = "RA";
   written.RIProfile << 1.5 << 2.5;

   EXPECT_EQ( written.saveRIDisk( run.runID, run.dir ), US_Convert::OK );

   const QFileInfo profile( run.dir + run.runID + ".RIProfile.xml" );
   EXPECT_TRUE( profile.exists() );
   EXPECT_EQ( profile.size(), 0 );

   EXPECT_EQ( experiment.readRIDisk( run.runID, run.dir ), US_Convert::BADXML );
}

namespace
{
// Save the triples over the run, then read the run back as the converter does.
QList<US_Convert::TripleInfo> saveAndReread( const DiskRun& run, QList<US_Convert::TripleInfo>& triples )
{
   US_Experiment            experiment;
   QVector<SP_SPEEDPROFILE> none;
   if ( experiment.saveToDisk( triples, "RA", run.runID, run.dir, none ) != US_Convert::OK )
   {
      ADD_FAILURE() << "saveToDisk failed";
      return {};
   }

   QList<US_Convert::TripleInfo> reread;
   QVector<US_DataIO::RawData>   raw;
   QString                       type;
   US_Experiment                 again;
   if ( US_Convert::readUS3Disk( run.dir, raw, reread, type ) != US_Convert::OK ||
        again.readFromDisk( reread, type, run.runID, run.dir ) != US_Convert::OK )
   {
      ADD_FAILURE() << "the saved run could not be read back";
      return {};
   }

   return reread;
}

const QString kFirstSolution  = "11111111-1111-4111-8111-111111111111";
const QString kSecondSolution = "22222222-2222-4222-8222-222222222222";
}

TEST_F( DiskRunRecordsTest, SolutionsNotYetInTheDatabaseKeepTheirOwnGuids )
{
   // A solution saved only to disk has ID 0, so two different ones share an
   // ID and differ only in GUID.
   const DiskRun run = us3test::writeDiskRun(
      parentDir(), "disk-solutions-run", "RA", { DatasetSpec{ 1, 'A', "280" }, DatasetSpec{ 2, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );
   ASSERT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::OK );
   ASSERT_EQ( triples.size(), 2 );

   const QString guids[] = { kFirstSolution, kSecondSolution };
   const QString descs[] = { "first solution", "second solution" };
   for ( int ii = 0; ii < 2; ii++ )
   {
      triples[ii].solution.solutionID   = 0;
      triples[ii].solution.solutionGUID = guids[ii];
      triples[ii].solution.solutionDesc = descs[ii];
   }

   const QList<US_Convert::TripleInfo> reread = saveAndReread( run, triples );
   ASSERT_EQ( reread.size(), 2 );
   for ( int ii = 0; ii < 2; ii++ )
   {
      EXPECT_EQ( reread[ii].solution.solutionID, 0 ) << ii;
      EXPECT_EQ( reread[ii].solution.solutionGUID.toStdString(), guids[ii].toStdString() ) << ii;
      EXPECT_EQ( reread[ii].solution.solutionDesc.toStdString(), descs[ii].toStdString() ) << ii;
   }
}

TEST_F( DiskRunRecordsTest, ASolutionWithAnUnsetIdKeepsItsGuid )
{
   const DiskRun run = us3test::writeDiskRun(
      parentDir(), "unset-solution-run", "RA", { DatasetSpec{ 1, 'A', "280" }, DatasetSpec{ 1, 'A', "410" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );
   ASSERT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::OK );
   ASSERT_EQ( triples.size(), 2 );

   for ( int ii = 0; ii < triples.size(); ii++ )
   {
      triples[ii].solution.solutionID = -1;
   }

   const QList<US_Convert::TripleInfo> reread = saveAndReread( run, triples );
   ASSERT_EQ( reread.size(), 2 );
   EXPECT_EQ( reread[0].solution.solutionGUID.toStdString(), run.solutionGUID.toStdString() );
   EXPECT_EQ( reread[1].solution.solutionGUID.toStdString(), run.solutionGUID.toStdString() );
}

TEST_F( DiskRunRecordsTest, ADatasetSharingADatabaseSolutionTakesTheFirstDatasetsDetails )
{
   // A database solution is identified by its ID, so a later dataset with the
   // same ID is written with the details of the first.
   const DiskRun run = us3test::writeDiskRun(
      parentDir(), "shared-solution-run", "RA", { DatasetSpec{ 1, 'A', "280" }, DatasetSpec{ 2, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );
   ASSERT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::OK );
   ASSERT_EQ( triples.size(), 2 );

   triples[0].solution.solutionID   = 42;
   triples[0].solution.solutionGUID = kFirstSolution;
   triples[0].solution.solutionDesc = "shared solution";
   triples[1].solution.solutionID   = 42;
   triples[1].solution.solutionGUID.clear();
   triples[1].solution.solutionDesc.clear();

   const QList<US_Convert::TripleInfo> reread = saveAndReread( run, triples );
   ASSERT_EQ( reread.size(), 2 );
   EXPECT_EQ( reread[1].solution.solutionID, 42 );
   EXPECT_EQ( reread[1].solution.solutionGUID.toStdString(), kFirstSolution.toStdString() );
   EXPECT_EQ( reread[1].solution.solutionDesc.toStdString(), "shared solution" );
}

TEST_F( DiskRunRecordsTest, DatasetsWithoutASolutionKeepTheirOwnIdAndDescription )
{
   const DiskRun run =
      us3test::writeDiskRun( parentDir(), "no-solution-run", "RA", { DatasetSpec{ 1, 'A', "280" }, DatasetSpec{ 2, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );
   ASSERT_EQ( readRaw( run ), US_Convert::OK );
   ASSERT_EQ( experiment.readFromDisk( triples, runType, run.runID, run.dir ), US_Convert::OK );
   ASSERT_EQ( triples.size(), 2 );

   const QStringList descs{ "first note", "second note" };
   for ( int ii = 0; ii < 2; ii++ )
   {
      triples[ii].solution.solutionID = 0;
      triples[ii].solution.solutionGUID.clear();
      triples[ii].solution.solutionDesc = descs[ii];
   }

   const QList<US_Convert::TripleInfo> reread = saveAndReread( run, triples );
   ASSERT_EQ( reread.size(), 2 );
   for ( int ii = 0; ii < 2; ii++ )
   {
      EXPECT_EQ( reread[ii].solution.solutionID, 0 ) << ii;
      EXPECT_EQ( reread[ii].solution.solutionGUID.toStdString(), "" ) << ii;
      EXPECT_EQ( reread[ii].solution.solutionDesc.toStdString(), descs[ii].toStdString() ) << ii;
   }
}

TEST( UsExperimentSameSolution, ComparesDatabaseSolutionsByIdAndOthersByGuid )
{
   EXPECT_TRUE( US_Experiment::sameSolution( 42, kFirstSolution, 42, "" ) );
   EXPECT_FALSE( US_Experiment::sameSolution( 42, kFirstSolution, 43, kFirstSolution ) );
   EXPECT_FALSE( US_Experiment::sameSolution( 0, kFirstSolution, 0, kSecondSolution ) );
   EXPECT_TRUE( US_Experiment::sameSolution( 0, kFirstSolution, 0, kFirstSolution ) );
   EXPECT_FALSE( US_Experiment::sameSolution( -1, "", -1, kFirstSolution ) );
   EXPECT_TRUE( US_Experiment::sameSolution( 42, kFirstSolution, -1, kFirstSolution ) );
   // Neither dataset has a solution, so there is none to share
   EXPECT_FALSE( US_Experiment::sameSolution( -1, "", 0, "" ) );
   EXPECT_FALSE( US_Experiment::sameSolution( 0, "", 0, "" ) );
}

TEST_F( DiskRunRecordsTest, ReportsCantOpenWhenAnRiRunHasNoProfile )
{
   // An RI run without a profile is a case the GUI reports and carries on
   // from; the run still loads.
   const DiskRun run = us3test::writeDiskRun( parentDir(), "ri-no-profile-run", "RI", { DatasetSpec{ 1, 'A', "280" } } );
   ASSERT_FALSE( run.dir.isEmpty() );

   EXPECT_EQ( experiment.readRIDisk( run.runID, run.dir ), US_Convert::CANTOPEN );
   EXPECT_TRUE( experiment.RIProfile.isEmpty() );
}
