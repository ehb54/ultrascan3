//! \file test_us_cfa_data.cpp
// Unit tests for US_CfaData: importing a CFA .sqlite run, building its
// triples and exporting them as .auc and time state files
#include "qt_test_base.h"
#include "us3_file_test_base.h"
#include "us_cfa_data.h"
#include "us_dataIO.h"
#include "us_time_state.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <gtest/gtest.h>

#include <vector>

namespace
{

//! One ScanMeta row: a scan of one cell/channel/wavelength and its readings.
struct ScanRow
{
      int                 scanId;
      int                 cell;
      int                 channel; // 0 -> 'A', 1 -> 'B', ...
      int                 wavelength;
      int                 scanNumber;
      int                 scanType; // 1 data, 2 reference, 3 no-light
      std::vector<double> readings;
};

//! One CFAMeta row: the rotor values recorded with a scan ID.
struct SpeedRow
{
      int    scanId;
      int    rpm;
      int    desiredRpm;
      int    temperature;
      double pressure;
      double time;
      double omega2t;
};

//! One DIOMeta row.
struct DioRow
{
      int    scanId;
      double period;
      double jitter;
};

//! One Samples row: the description of a cell/channel.
struct SampleRow
{
      int     cell;
      int     channel;
      QString description;
};

//! The content of a test CFA database.
struct CfaSpec
{
      int                    npixel     = 4;
      int                    cenpixel   = 2;
      double                 magnif     = 0.125;
      double                 coef[4]    = { 5.0, 2.0, 0.0, 0.0 };
      bool                   instrument = true;
      bool                   absAngles  = true; // AbsMeta and Angles rows
      std::vector<ScanRow>   scans;
      std::vector<SpeedRow>  speeds;
      std::vector<DioRow>    dios;
      std::vector<SampleRow> samples;
};

// The readings of a scan ID. Every scan spans 0 to 65535, so the 16-bit
// readings of an .auc file store each value exactly (one count per unit).
std::vector<double> readingsOf( const int scanId )
{
   return { 0.0, 100.0 * scanId, 1000.0 + scanId, 65535.0 };
}

// Two cells/channels (1/A and 2/B) at 280 and 350 nm, two data scans each,
// written in instrument order (all triples of scan 1, then of scan 2), plus a
// reference scan that a data import must leave out.
CfaSpec standardSpec()
{
   CfaSpec   spec;
   const int cells[4][3] = { { 1, 0, 280 }, { 1, 0, 350 }, { 2, 1, 280 }, { 2, 1, 350 } };

   for ( int scanNumber = 1; scanNumber <= 2; scanNumber++ )
   {
      for ( int tx = 0; tx < 4; tx++ )
      {
         const int scanId = ( scanNumber - 1 ) * 4 + tx + 1;
         spec.scans.push_back( { scanId, cells[tx][0], cells[tx][1], cells[tx][2], scanNumber, 1, readingsOf( scanId ) } );
         spec.speeds.push_back( { scanId, 39990 + scanId, 40000, 19 + scanNumber, 0.5, 10.0 * scanId, 1048576.0 * scanId } );
      }
   }

   spec.scans.push_back( { 9, 1, 0, 280, 1, 2, { 7.0, 7.0, 7.0, 7.0 } } );
   spec.speeds.push_back( { 9, 40000, 40000, 20, 0.5, 5.0, 1.0 } );
   spec.dios    = { { 1, 0.25, 0.125 }, { 5, 0.375, 0.0625 } };
   spec.samples = { { 1, 0, "Sample one" }, { 2, 1, "Sample two" } };
   return spec;
}

bool exec( QSqlQuery& query, const QString& sql )
{
   if ( query.exec( sql ) )
   {
      return true;
   }
   ADD_FAILURE() << "SQL failed: " << sql.toStdString() << " : " << query.lastError().text().toStdString();
   return false;
}

// Write a CFA database with the tables and columns the importer reads.
void writeCfaDb( const QString& path, const CfaSpec& spec )
{
   const QString connection = "test_us_cfa_data_writer";
   {
      QSqlDatabase db = QSqlDatabase::addDatabase( "QSQLITE", connection );
      db.setDatabaseName( path );
      ASSERT_TRUE( db.open() ) << db.lastError().text().toStdString();
      QSqlQuery q( db );

      exec( q,
            "CREATE TABLE AbsMeta (ID INTEGER PRIMARY KEY, ScanID INTEGER, BlankID INTEGER,"
            " DataID INTEGER, NoLightID INTEGER)" );
      exec( q,
            "CREATE TABLE ScanMeta (ID INTEGER PRIMARY KEY, ScanID INTEGER, ScanType INTEGER,"
            " StartTime REAL, EndTime REAL, Cell INTEGER, Channel INTEGER, Averaging INTEGER,"
            " FirstRecord INTEGER, LastRecord INTEGER, Wavelength INTEGER, ScanNumber INTEGER)" );
      exec( q,
            "CREATE TABLE CFAMeta (ID INTEGER PRIMARY KEY, ScanID INTEGER, Rpm INTEGER,"
            " DesiredRpm INTEGER, ActualTemperature INTEGER, DesiredTemperature INTEGER,"
            " Pressure REAL, Time REAL, OmegaSqT REAL, Acceleration INTEGER, Deceleration INTEGER)" );
      exec( q,
            "CREATE TABLE DIOMeta (ID INTEGER PRIMARY KEY, ScanID INTEGER, Rpm INTEGER,"
            " \"Count\" INTEGER, HiClock INTEGER, Period REAL, Jitter REAL, JitterStd REAL)" );
      exec( q,
            "CREATE TABLE Angles (ID INTEGER PRIMARY KEY, Cell INTEGER, Channel INTEGER,"
            " Offset REAL, Delay REAL, Duration REAL)" );
      if ( spec.instrument )
      {
         exec( q,
               "CREATE TABLE Instrument (ID INTEGER PRIMARY KEY, Type INTEGER, Magnification REAL,"
               " NumberOfPixels INTEGER, TopPixel INTEGER, BottomPixel INTEGER, CenterPixel INTEGER,"
               " MachineID INTEGER, Description TEXT)" );
      }
      exec( q, "CREATE TABLE Radius (ID INTEGER PRIMARY KEY, Coef1 REAL, Coef2 REAL, Coef3 REAL, Coef4 REAL)" );
      exec( q,
            "CREATE TABLE Samples (ID INTEGER PRIMARY KEY, Cell INTEGER, Channel INTEGER,"
            " ComponentID INTEGER, SolventID INTEGER, UnitsID INTEGER, Concentration REAL,"
            " Description TEXT, UnitsString TEXT)" );
      exec( q, "CREATE TABLE Scans (ID INTEGER PRIMARY KEY, ScanID INTEGER, Intensity REAL, Std REAL)" );

      if ( spec.absAngles )
      {
         exec( q, "INSERT INTO AbsMeta VALUES (1, 1, 2, 1, 3)" );
         exec( q, "INSERT INTO Angles VALUES (1, 1, 0, 0.5, 0.25, 0.125)" );
      }
      if ( spec.instrument )
      {
         exec( q,
               QString( "INSERT INTO Instrument VALUES (1, 1, %1, %2, 1, %2, %3, 7, 'CFA test')" )
                  .arg( spec.magnif, 0, 'g', 17 )
                  .arg( spec.npixel )
                  .arg( spec.cenpixel ) );
      }
      exec( q,
            QString( "INSERT INTO Radius VALUES (1, %1, %2, %3, %4)" )
               .arg( spec.coef[0], 0, 'g', 17 )
               .arg( spec.coef[1], 0, 'g', 17 )
               .arg( spec.coef[2], 0, 'g', 17 )
               .arg( spec.coef[3], 0, 'g', 17 ) );

      for ( const SampleRow& sample : spec.samples )
      {
         q.prepare( "INSERT INTO Samples (Cell, Channel, ComponentID, SolventID, UnitsID, Concentration,"
                    " Description, UnitsString) VALUES (?, ?, 1, 1, 1, 0.5, ?, 'OD')" );
         q.addBindValue( sample.cell );
         q.addBindValue( sample.channel );
         q.addBindValue( sample.description );
         EXPECT_TRUE( q.exec() ) << q.lastError().text().toStdString();
      }

      int record = 1;
      for ( const ScanRow& scan : spec.scans )
      {
         const int first = record;
         for ( const double reading : scan.readings )
         {
            exec( q,
                  QString( "INSERT INTO Scans VALUES (%1, %2, %3, 0.0)" )
                     .arg( record++ )
                     .arg( scan.scanId )
                     .arg( reading, 0, 'g', 17 ) );
         }
         exec( q,
               QString( "INSERT INTO ScanMeta (ScanID, ScanType, StartTime, EndTime, Cell, Channel,"
                        " Averaging, FirstRecord, LastRecord, Wavelength, ScanNumber)"
                        " VALUES (%1, %2, 0.0, 1.0, %3, %4, 1, %5, %6, %7, %8)" )
                  .arg( scan.scanId )
                  .arg( scan.scanType )
                  .arg( scan.cell )
                  .arg( scan.channel )
                  .arg( first )
                  .arg( record - 1 )
                  .arg( scan.wavelength )
                  .arg( scan.scanNumber ) );
      }

      for ( const SpeedRow& speed : spec.speeds )
      {
         exec( q,
               QString( "INSERT INTO CFAMeta (ScanID, Rpm, DesiredRpm, ActualTemperature,"
                        " DesiredTemperature, Pressure, Time, OmegaSqT, Acceleration, Deceleration)"
                        " VALUES (%1, %2, %3, %4, 200, %5, %6, %7, 0, 0)" )
                  .arg( speed.scanId )
                  .arg( speed.rpm )
                  .arg( speed.desiredRpm )
                  .arg( speed.temperature )
                  .arg( speed.pressure, 0, 'g', 17 )
                  .arg( speed.time, 0, 'g', 17 )
                  .arg( speed.omega2t, 0, 'g', 17 ) );
      }

      for ( const DioRow& dio : spec.dios )
      {
         exec( q,
               QString( "INSERT INTO DIOMeta (ScanID, Rpm, \"Count\", HiClock, Period, Jitter, JitterStd)"
                        " VALUES (%1, 40000, 1, 0, %2, %3, 0.0)" )
                  .arg( dio.scanId )
                  .arg( dio.period, 0, 'g', 17 )
                  .arg( dio.jitter, 0, 'g', 17 ) );
      }
      db.close();
   }
   QSqlDatabase::removeDatabase( connection );
}

std::vector<double> toStd( const QVector<double>& values )
{
   return std::vector<double>( values.begin(), values.end() );
}

QString typeOf( const US_DataIO::RawData& data )
{
   return QString( QChar( data.type[0] ) ) + QChar( data.type[1] );
}

// The speed lists have no reader; a member pointer obtained by explicit
// template instantiation, where access checks do not apply, reads them.
template <typename Tag, typename Tag::type Member> struct GrantMember
{
      friend typename Tag::type memberOf( Tag )
      {
         return Member;
      }
};

struct SetSpeeds
{
      using type = QVector<double> US_CfaData::*;
      friend type                  memberOf( SetSpeeds );
};

struct AverageSpeeds
{
      using type = QVector<double> US_CfaData::*;
      friend type                  memberOf( AverageSpeeds );
};

template struct GrantMember<SetSpeeds, &US_CfaData::s_rpms>;
template struct GrantMember<AverageSpeeds, &US_CfaData::a_rpms>;

} // namespace

class US_CfaDataTest : public Us3FileTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( Us3FileTestBase::SetUp() );
         ASSERT_TRUE( QSqlDatabase::isDriverAvailable( "QSQLITE" ) ) << "The Qt SQLite driver is required to read CFA files";
         cfa = std::make_unique<US_CfaData>();
      }

      void TearDown() override
      {
         cfa.reset();
         // The importer opens its file on the default connection
         QSqlDatabase::removeDatabase( QSqlDatabase::defaultConnection );
         Us3FileTestBase::TearDown();
      }

      // A run directory named runId holding one CFA database built from spec.
      QString makeRun( const QString& runId, const CfaSpec& spec, const QString& fileName = "run.sqlite" )
      {
         const QString dir = caseWorkRoot() + "/" + runId;
         EXPECT_TRUE( QDir().mkpath( dir ) );
         writeCfaDb( dir + "/" + fileName, spec );
         return dir;
      }

      // Import and build the standard run.
      void importStandard( QVector<US_DataIO::RawData>& allData, const QString& runId = "RUN7" )
      {
         QString dir = makeRun( runId, standardSpec() );
         ASSERT_TRUE( cfa->import_data( dir, 1 ) );
         ASSERT_EQ( cfa->build_rawData( allData ), 4 );
         ASSERT_EQ( allData.size(), 4 );
      }

      std::unique_ptr<US_CfaData> cfa;
};

// -----------------------------------------------------------------------------
// Import: summaries of the data scans in the file
// -----------------------------------------------------------------------------

// The triples of the data scans give the cell/channels, wavelengths and counts.
TEST_F( US_CfaDataTest, ImportListsTheCellChannelsAndWavelengthsOfTheDataScans )
{
   QString dir = makeRun( "RUN7", standardSpec() );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );

   QStringList cellChannels;
   EXPECT_EQ( cfa->cellchannels( cellChannels ), 2 );
   EXPECT_EQ( cellChannels, QStringList( { "1 / A", "2 / B" } ) );

   QVector<int> lambdas;
   EXPECT_EQ( cfa->lambdas_raw( lambdas ), 2 );
   EXPECT_EQ( lambdas, QVector<int>( { 280, 350 } ) );

   EXPECT_EQ( cfa->countOf( "triple" ), 4 );
   EXPECT_EQ( cfa->countOf( "cellchann" ), 2 );
   EXPECT_EQ( cfa->countOf( "lambda" ), 2 );
   EXPECT_EQ( cfa->countOf( "point" ), 4 );
}

// Descriptions come from the Samples row of the same cell and channel index.
TEST_F( US_CfaDataTest, ImportTakesEachCellChannelDescriptionFromSamples )
{
   QString dir = makeRun( "RUN7", standardSpec() );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );

   EXPECT_EQ( cfa->cc_description( "1 / A" ), QString( "Sample one" ) );
   EXPECT_EQ( cfa->cc_description( "2 / B" ), QString( "Sample two" ) );
   EXPECT_EQ( cfa->cc_description( "3 / A" ), QString() );
}

// The run ID is the name of the directory holding the file; the import is intensity data.
TEST_F( US_CfaDataTest, ImportNamesTheRunAfterItsDirectory )
{
   QString dir = makeRun( "RUN7", standardSpec() );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );

   QString runId;
   QString runType;
   cfa->run_values( runId, runType );
   EXPECT_EQ( runId, QString( "RUN7" ) );
   EXPECT_EQ( runType, QString( "RI" ) );
}

// Giving the .sqlite file itself imports from the directory holding it.
TEST_F( US_CfaDataTest, ImportAcceptsThePathOfTheSqliteFile )
{
   QString file = makeRun( "RUN7", standardSpec() ) + "/run.sqlite";
   ASSERT_TRUE( cfa->import_data( file, 1 ) );

   QString runId;
   QString runType;
   cfa->run_values( runId, runType );
   EXPECT_EQ( runId, QString( "RUN7" ) );
   EXPECT_EQ( cfa->countOf( "triple" ), 4 );
}

// With several .sqlite files in the directory the largest one is the run.
TEST_F( US_CfaDataTest, ImportUsesTheLargestSqliteFileInTheDirectory )
{
   QString dir = makeRun( "RUN7", standardSpec(), "b.sqlite" );
   QFile   small( dir + "/a.sqlite" );
   ASSERT_TRUE( small.open( QIODevice::WriteOnly ) );
   ASSERT_EQ( small.write( "not a database" ), 14 );
   small.close();

   ASSERT_TRUE( cfa->import_data( dir, 1 ) );
   EXPECT_EQ( cfa->countOf( "triple" ), 4 );
}

// Characters other than letters, digits, '_' and '-' become '_', and the change is reported.
TEST_F( US_CfaDataTest, ImportReplacesCharactersARunIdCannotHold )
{
   QString    dir = makeRun( "run 1.x", standardSpec() );
   QSignalSpy status( cfa.get(), &US_CfaData::status_text );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );

   QString runId;
   QString runType;
   cfa->run_values( runId, runType );
   EXPECT_EQ( runId, QString( "run_1_x" ) );
   ASSERT_GE( status.count(), 1 );
   EXPECT_TRUE( status.last().at( 0 ).toString().endsWith( "New runID: run_1_x" ) );
}

// A second import into the same object describes only the second file.
TEST_F( US_CfaDataTest, ASecondImportDoesNotAddToTheCountsOfTheFirst )
{
   QString dir = makeRun( "RUN7", standardSpec() );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );

   EXPECT_EQ( cfa->countOf( "triple" ), 4 );
   EXPECT_EQ( cfa->countOf( "cellchann" ), 2 );
   EXPECT_EQ( cfa->countOf( "lambda" ), 2 );
   QVector<US_DataIO::RawData> allData;
   EXPECT_EQ( cfa->build_rawData( allData ), 4 );
}

// -----------------------------------------------------------------------------
// Import: malformed input
// -----------------------------------------------------------------------------

TEST_F( US_CfaDataTest, ImportFromADirectoryWithoutASqliteFileFails )
{
   QString dir = caseWorkRoot() + "/EMPTY";
   ASSERT_TRUE( QDir().mkpath( dir ) );
   QSignalSpy status( cfa.get(), &US_CfaData::status_text );

   EXPECT_FALSE( cfa->import_data( dir, 1 ) );
   ASSERT_GE( status.count(), 1 );
   EXPECT_TRUE( status.last().at( 0 ).toString().startsWith( "No proper CFA .sqlite file was found" ) );
   EXPECT_EQ( cfa->countOf( "triple" ), 0 );
}

TEST_F( US_CfaDataTest, ImportOfAFileWithoutAnInstrumentTableFails )
{
   CfaSpec spec    = standardSpec();
   spec.instrument = false;
   QString dir     = makeRun( "RUN7", spec );

   EXPECT_FALSE( cfa->import_data( dir, 1 ) );
   EXPECT_EQ( cfa->countOf( "triple" ), 0 );
}

// The standard file holds data and reference scans, but no no-light scans.
TEST_F( US_CfaDataTest, ImportOfAScanTypeTheFileDoesNotHoldFails )
{
   QString dir = makeRun( "RUN7", standardSpec() );

   EXPECT_FALSE( cfa->import_data( dir, 3 ) );
   EXPECT_EQ( cfa->countOf( "triple" ), 0 );
}

// Only the scans of the requested type are imported.
TEST_F( US_CfaDataTest, ImportOfReferenceScansKeepsOnlyThoseScans )
{
   QString dir = makeRun( "RUN7", standardSpec() );
   ASSERT_TRUE( cfa->import_data( dir, 2 ) );
   EXPECT_EQ( cfa->countOf( "triple" ), 1 );

   QVector<US_DataIO::RawData> allData;
   ASSERT_EQ( cfa->build_rawData( allData ), 1 );
   ASSERT_EQ( allData[0].scanCount(), 1 );
   EXPECT_EQ( toStd( allData[0].scanData[0].rvalues ), std::vector<double>( { 7.0, 7.0, 7.0, 7.0 } ) );
}

TEST_F( US_CfaDataTest, BuildBeforeAnyImportReturnsNoTriples )
{
   QVector<US_DataIO::RawData> allData;
   EXPECT_EQ( cfa->build_rawData( allData ), 0 );
   EXPECT_TRUE( allData.isEmpty() );
}

// -----------------------------------------------------------------------------
// Building raw data
// -----------------------------------------------------------------------------

// Triples come out sorted, each labelled with its own cell, channel and description.
TEST_F( US_CfaDataTest, BuildMakesOneIntensityDataSetPerTriple )
{
   QVector<US_DataIO::RawData> allData;
   ASSERT_NO_FATAL_FAILURE( importStandard( allData ) );

   const int     cells[4]    = { 1, 1, 2, 2 };
   const char    channels[4] = { 'A', 'A', 'B', 'B' };
   const double  lambdas[4]  = { 280.0, 350.0, 280.0, 350.0 };
   const QString descs[4]    = { "Sample one", "Sample one", "Sample two", "Sample two" };
   for ( int tx = 0; tx < 4; tx++ )
   {
      SCOPED_TRACE( tx );
      EXPECT_EQ( typeOf( allData[tx] ), QString( "RI" ) );
      EXPECT_EQ( allData[tx].cell, cells[tx] );
      EXPECT_EQ( allData[tx].channel, channels[tx] );
      EXPECT_EQ( allData[tx].description, descs[tx] );
      ASSERT_EQ( allData[tx].scanCount(), 2 );
      EXPECT_EQ( allData[tx].scanData[0].wavelength, lambdas[tx] );
      EXPECT_EQ( allData[tx].scanData[1].wavelength, lambdas[tx] );
   }
}

// radius = 6.5 + ( P(pixel) - P(center) ) * magnification with P(p) = 5 + 2p, center 2 and
// magnification 0.125, so pixels 1..4 lie at 6.25, 6.5, 6.75 and 7.0 cm, 0.25 cm apart.
TEST_F( US_CfaDataTest, BuildPlacesPixelsAtRadiiFromTheCalibrationPolynomial )
{
   QVector<US_DataIO::RawData> allData;
   ASSERT_NO_FATAL_FAILURE( importStandard( allData ) );

   EXPECT_EQ( toStd( allData[0].xvalues ), std::vector<double>( { 6.25, 6.5, 6.75, 7.0 } ) );
   EXPECT_EQ( allData[0].scanData[0].delta_r, 0.25 );
}

// With P(p) = p + 0.5 p^2 + 0.25 p^3, P(2) = 6 and magnification 0.125:
// P(1) = 1.75 -> 5.96875, P(3) = 14.25 -> 7.53125, P(4) = 28 -> 9.25.
// The step stored with each scan is the mean spacing (9.25 - 5.96875) / 3 = 1.09375.
TEST_F( US_CfaDataTest, BuildEvaluatesEveryCalibrationCoefficient )
{
   CfaSpec spec = standardSpec();
   spec.coef[0] = 0.0;
   spec.coef[1] = 1.0;
   spec.coef[2] = 0.5;
   spec.coef[3] = 0.25;
   QString dir  = makeRun( "RUN7", spec );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );

   QVector<US_DataIO::RawData> allData;
   ASSERT_EQ( cfa->build_rawData( allData ), 4 );
   EXPECT_EQ( toStd( allData[0].xvalues ), std::vector<double>( { 5.96875, 6.5, 7.53125, 9.25 } ) );
   EXPECT_EQ( allData[0].scanData[0].delta_r, 1.09375 );
}

// Each scan carries the time, omega2t and temperature of its own scan ID, the
// set speed, and the Scans records from its first to its last record.
TEST_F( US_CfaDataTest, BuildCopiesTheValuesRecordedWithEachScan )
{
   QVector<US_DataIO::RawData> allData;
   ASSERT_NO_FATAL_FAILURE( importStandard( allData ) );

   // Triple 2 / B / 350 holds scan IDs 4 (scan 1) and 8 (scan 2)
   const US_DataIO::Scan& first  = allData[3].scanData[0];
   const US_DataIO::Scan& second = allData[3].scanData[1];
   EXPECT_EQ( first.seconds, 40.0 );
   EXPECT_EQ( first.omega2t, 4.0 * 1048576.0 );
   EXPECT_EQ( first.temperature, 20.0 );
   EXPECT_EQ( first.rpm, 40000.0 );
   EXPECT_EQ( toStd( first.rvalues ), readingsOf( 4 ) );
   EXPECT_EQ( second.seconds, 80.0 );
   EXPECT_EQ( second.omega2t, 8.0 * 1048576.0 );
   EXPECT_EQ( second.temperature, 21.0 );
   EXPECT_EQ( second.rpm, 40000.0 );
   EXPECT_EQ( toStd( second.rvalues ), readingsOf( 8 ) );
   EXPECT_EQ( first.interpolated, QByteArray( 1, '\0' ) );
}

// A run with two set speeds keeps each scan at the speed of its own step.
TEST_F( US_CfaDataTest, BuildGivesEachSpeedStepItsOwnSpeed )
{
   CfaSpec   spec;
   const int setSpeeds[4] = { 20000, 20000, 40000, 40000 };
   for ( int scanId = 1; scanId <= 4; scanId++ )
   {
      spec.scans.push_back( { scanId, 1, 0, 280, scanId, 1, readingsOf( scanId ) } );
      spec.speeds.push_back( { scanId, setSpeeds[scanId - 1] - 5, setSpeeds[scanId - 1], 20, 0.5, 10.0 * scanId, 1.0 * scanId } );
   }
   spec.samples = { { 1, 0, "Two speeds" } };
   QString dir  = makeRun( "RUN7", spec );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );

   QVector<US_DataIO::RawData> allData;
   ASSERT_EQ( cfa->build_rawData( allData ), 1 );
   ASSERT_EQ( allData[0].scanCount(), 4 );
   for ( int sx = 0; sx < 4; sx++ )
   {
      SCOPED_TRACE( sx );
      EXPECT_EQ( allData[0].scanData[sx].rpm, double( setSpeeds[sx] ) );
   }
}

// A cell/channel scanned at fewer wavelengths than another still gets its own
// cell, channel, wavelength and scans.
TEST_F( US_CfaDataTest, BuildLabelsTriplesOfACellChannelMissingAWavelength )
{
   CfaSpec   spec;
   const int rows[3][3] = { { 1, 0, 280 }, { 2, 1, 280 }, { 2, 1, 350 } };
   for ( int tx = 0; tx < 3; tx++ )
   {
      const int scanId = tx + 1;
      spec.scans.push_back( { scanId, rows[tx][0], rows[tx][1], rows[tx][2], 1, 1, readingsOf( scanId ) } );
      spec.speeds.push_back( { scanId, 40000, 40000, 20, 0.5, 10.0 * scanId, 1.0 * scanId } );
   }
   spec.samples = { { 1, 0, "Sample one" }, { 2, 1, "Sample two" } };
   QString dir  = makeRun( "RUN7", spec );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );

   QVector<US_DataIO::RawData> allData;
   ASSERT_EQ( cfa->build_rawData( allData ), 3 );
   for ( int tx = 0; tx < 3; tx++ )
   {
      SCOPED_TRACE( tx );
      EXPECT_EQ( allData[tx].cell, rows[tx][0] );
      EXPECT_EQ( allData[tx].channel, char( 'A' + rows[tx][1] ) );
      EXPECT_EQ( allData[tx].description, QString( tx == 0 ? "Sample one" : "Sample two" ) );
      ASSERT_EQ( allData[tx].scanCount(), 1 );
      EXPECT_EQ( allData[tx].scanData[0].wavelength, double( rows[tx][2] ) );
      EXPECT_EQ( toStd( allData[tx].scanData[0].rvalues ), readingsOf( tx + 1 ) );
   }
}

// A triple that lacks a scan number present in others simply has fewer scans.
TEST_F( US_CfaDataTest, BuildSkipsScanNumbersATripleDoesNotHave )
{
   CfaSpec spec;
   spec.scans = { { 1, 1, 0, 280, 1, 1, readingsOf( 1 ) },
                  { 2, 1, 0, 350, 1, 1, readingsOf( 2 ) },
                  { 3, 1, 0, 350, 2, 1, readingsOf( 3 ) } };
   for ( int scanId = 1; scanId <= 3; scanId++ )
   {
      spec.speeds.push_back( { scanId, 40000, 40000, 20, 0.5, 10.0 * scanId, 1.0 * scanId } );
   }
   QString dir = makeRun( "RUN7", spec );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );

   QVector<US_DataIO::RawData> allData;
   ASSERT_EQ( cfa->build_rawData( allData ), 2 );
   ASSERT_EQ( allData[0].scanCount(), 1 );
   ASSERT_EQ( allData[1].scanCount(), 2 );
   EXPECT_EQ( toStd( allData[1].scanData[1].rvalues ), readingsOf( 3 ) );
   EXPECT_EQ( cfa->countOf( "scan" ), 2 );
}

// A scan number missing before a speed change leaves the triple fewer scans
// than scan numbers; each scan it has keeps the speed of its own step.
TEST_F( US_CfaDataTest, BuildGivesEachSpeedStepItsOwnSpeedWhenATripleMissesAScanNumber )
{
   CfaSpec   spec;
   const int setSpeeds[4] = { 20000, 20000, 40000, 40000 };
   int       scanId       = 0;
   for ( int scanNumber = 1; scanNumber <= 4; scanNumber++ )
   {
      for ( const int wavelength : { 280, 350 } )
      {
         if ( wavelength == 350 && scanNumber == 2 )
         {
            continue; // 350 nm has no scan 2, in the first speed step
         }
         scanId++;
         spec.scans.push_back( { scanId, 1, 0, wavelength, scanNumber, 1, readingsOf( scanId ) } );
         const int setSpeed = setSpeeds[scanNumber - 1];
         spec.speeds.push_back( { scanId, setSpeed - 5, setSpeed, 20, 0.5, 10.0 * scanId, 1.0 * scanId } );
      }
   }
   QString dir = makeRun( "RUN7", spec );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );

   QVector<US_DataIO::RawData> allData;
   ASSERT_EQ( cfa->build_rawData( allData ), 2 );
   ASSERT_EQ( allData[0].scanCount(), 4 );
   ASSERT_EQ( allData[1].scanCount(), 3 );
   const double missing[3] = { 20000.0, 40000.0, 40000.0 };
   for ( int sx = 0; sx < 3; sx++ )
   {
      SCOPED_TRACE( sx );
      EXPECT_EQ( allData[1].scanData[sx].rpm, missing[sx] );
   }
   for ( int sx = 0; sx < 4; sx++ )
   {
      SCOPED_TRACE( sx );
      EXPECT_EQ( allData[0].scanData[sx].rpm, double( setSpeeds[sx] ) );
   }
}

// A triple first scanned after a speed change has no scans in the step
// before, so its first scan starts no new step.
TEST_F( US_CfaDataTest, BuildGivesATripleWithoutScansInTheFirstSpeedStepTheSpeedOfItsOwnStep )
{
   CfaSpec   spec;
   const int setSpeeds[4] = { 20000, 20000, 40000, 40000 };
   int       scanId       = 0;
   for ( int scanNumber = 1; scanNumber <= 4; scanNumber++ )
   {
      for ( const int wavelength : { 350, 280 } )
      {
         if ( wavelength == 280 && scanNumber < 3 )
         {
            continue; // 280 nm has no scan at the first speed
         }
         scanId++;
         spec.scans.push_back( { scanId, 1, 0, wavelength, scanNumber, 1, readingsOf( scanId ) } );
         const int setSpeed = setSpeeds[scanNumber - 1];
         spec.speeds.push_back( { scanId, setSpeed - 5, setSpeed, 20, 0.5, 10.0 * scanId, 1.0 * scanId } );
      }
   }
   QString dir = makeRun( "RUN7", spec );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );

   QVector<US_DataIO::RawData> allData;
   ASSERT_EQ( cfa->build_rawData( allData ), 2 );
   // The first triple gives the speed steps of the run
   ASSERT_EQ( allData[0].scanData[0].wavelength, 280.0 );
   EXPECT_EQ( ( *cfa ).*memberOf( SetSpeeds() ), QVector<double>{ 40000.0 } );
   EXPECT_EQ( ( *cfa ).*memberOf( AverageSpeeds() ), QVector<double>{ 40000.0 } );
   for ( int tx = 0; tx < 2; tx++ )
   {
      SCOPED_TRACE( tx );
      const bool late = ( allData[tx].scanData[0].wavelength == 280.0 );
      ASSERT_EQ( allData[tx].scanCount(), late ? 2 : 4 );
      for ( int sx = 0; sx < allData[tx].scanCount(); sx++ )
      {
         SCOPED_TRACE( sx );
         EXPECT_EQ( allData[tx].scanData[sx].rpm, double( setSpeeds[late ? sx + 2 : sx] ) );
      }
   }
}

// -----------------------------------------------------------------------------
// Export
// -----------------------------------------------------------------------------

// Four .auc files plus the time state data and definitions files.
TEST_F( US_CfaDataTest, ExportWritesAnAucFilePerTripleAndTheTimeState )
{
   QVector<US_DataIO::RawData> allData;
   ASSERT_NO_FATAL_FAILURE( importStandard( allData ) );

   EXPECT_EQ( cfa->export_auc( allData ), 6 );
   QDir dir( caseWorkRoot() + "/RUN7" );
   EXPECT_EQ( dir.entryList( QStringList( "*.auc" ), QDir::Files, QDir::Name ),
              QStringList( { "RUN7.RI.1.A.280.auc", "RUN7.RI.1.A.350.auc", "RUN7.RI.2.B.280.auc", "RUN7.RI.2.B.350.auc" } ) );
   EXPECT_TRUE( dir.exists( "RUN7.time_state.tmst" ) );
   EXPECT_TRUE( dir.exists( "RUN7.time_state.xml" ) );
}

// An exported triple reads back with the same labels, radii, scans and readings.
TEST_F( US_CfaDataTest, ExportedAucFileReadsBackTheBuiltTriple )
{
   QVector<US_DataIO::RawData> allData;
   ASSERT_NO_FATAL_FAILURE( importStandard( allData ) );
   ASSERT_EQ( cfa->export_auc( allData ), 6 );

   US_DataIO::RawData read;
   ASSERT_EQ( US_DataIO::readRawData( caseWorkRoot() + "/RUN7/RUN7.RI.2.B.280.auc", read ), US_DataIO::OK );
   EXPECT_EQ( typeOf( read ), QString( "RI" ) );
   EXPECT_EQ( read.cell, 2 );
   EXPECT_EQ( read.channel, 'B' );
   EXPECT_EQ( read.description, QString( "Sample two" ) );
   EXPECT_EQ( toStd( read.xvalues ), std::vector<double>( { 6.25, 6.5, 6.75, 7.0 } ) );
   ASSERT_EQ( read.scanCount(), 2 );

   // Triple 2 / B / 280 holds scan IDs 3 (scan 1) and 7 (scan 2)
   const int scanIds[2] = { 3, 7 };
   for ( int sx = 0; sx < 2; sx++ )
   {
      SCOPED_TRACE( sx );
      const US_DataIO::Scan& scan = read.scanData[sx];
      EXPECT_EQ( scan.seconds, 10.0 * scanIds[sx] );
      EXPECT_EQ( scan.omega2t, 1048576.0 * scanIds[sx] );
      EXPECT_EQ( scan.temperature, 20.0 + sx );
      EXPECT_EQ( scan.rpm, 40000.0 );
      EXPECT_EQ( scan.wavelength, 280.0 );
      EXPECT_EQ( toStd( scan.rvalues ), readingsOf( scanIds[sx] ) );
   }
}

// One time record per scan number, taken from the first scan ID with that number
// (scan IDs 1 and 5), with the CFAMeta and DIOMeta values of that scan ID.
TEST_F( US_CfaDataTest, ExportedTimeStateHoldsOneRecordPerScanNumber )
{
   QVector<US_DataIO::RawData> allData;
   ASSERT_NO_FATAL_FAILURE( importStandard( allData ) );
   ASSERT_EQ( cfa->export_auc( allData ), 6 );

   US_TimeState ts;
   ASSERT_EQ( ts.open_read_data( caseWorkRoot() + "/RUN7/RUN7.time_state.tmst" ), 0 );
   QStringList keys;
   QStringList formats;
   EXPECT_EQ( ts.field_keys( &keys, &formats ), 9 );
   EXPECT_EQ( keys,
              QStringList( { "Scan", "Time", "RawSpeed", "SetSpeed", "Omega2T", "Temperature", "Pressure", "Period", "Jitter" } ) );
   EXPECT_EQ( formats, QStringList( { "I2", "F4", "I4", "I4", "F4", "I4", "F4", "F4", "F4" } ) );
   ASSERT_EQ( ts.time_count(), 2 );

   const int    scanIds[2] = { 1, 5 };
   const double periods[2] = { 0.25, 0.375 };
   const double jitters[2] = { 0.125, 0.0625 };
   for ( int rx = 0; rx < 2; rx++ )
   {
      SCOPED_TRACE( rx );
      ASSERT_EQ( ts.read_record( rx ), 0 );
      EXPECT_EQ( ts.time_ivalue( "Scan" ), rx + 1 );
      EXPECT_EQ( ts.time_dvalue( "Time" ), 10.0 * scanIds[rx] );
      EXPECT_EQ( ts.time_ivalue( "RawSpeed" ), 39990 + scanIds[rx] );
      EXPECT_EQ( ts.time_ivalue( "SetSpeed" ), 40000 );
      EXPECT_EQ( ts.time_dvalue( "Omega2T" ), 1048576.0 * scanIds[rx] );
      EXPECT_EQ( ts.time_ivalue( "Temperature" ), 20 + rx );
      EXPECT_EQ( ts.time_dvalue( "Pressure" ), 0.5 );
      EXPECT_EQ( ts.time_dvalue( "Period" ), periods[rx] );
      EXPECT_EQ( ts.time_dvalue( "Jitter" ), jitters[rx] );
   }
   EXPECT_EQ( ts.close_read_data(), 0 );
}

// CFA scans are not evenly spaced in time, so the definitions give no constant increment.
TEST_F( US_CfaDataTest, ExportedTimeStateHasNoConstantIncrementAndACfaOrigin )
{
   QVector<US_DataIO::RawData> allData;
   ASSERT_NO_FATAL_FAILURE( importStandard( allData ) );
   ASSERT_EQ( cfa->export_auc( allData ), 6 );

   US_TimeState ts;
   ASSERT_EQ( ts.open_read_data( caseWorkRoot() + "/RUN7/RUN7.time_state.tmst" ), 0 );
   bool   constTi   = true;
   double timeInc   = -1.0;
   double firstTime = -1.0;
   EXPECT_EQ( ts.time_range( &constTi, &timeInc, &firstTime ), 2 );
   EXPECT_FALSE( constTi );
   EXPECT_EQ( timeInc, 0.0 );
   EXPECT_EQ( firstTime, 0.0 );

   QString version;
   QString importType;
   EXPECT_TRUE( ts.origin( &version, &importType ) );
   EXPECT_EQ( importType, QString( "CFA" ) );
   EXPECT_EQ( ts.getTimeStateType(), US_TimeState::TIMESTATE_TYPE::UNKNOWN );
   EXPECT_EQ( ts.close_read_data(), 0 );
}

// A file without DIOMeta values exports zero period and jitter.
TEST_F( US_CfaDataTest, ExportWithoutDioMetaWritesZeroPeriodAndJitter )
{
   CfaSpec spec = standardSpec();
   spec.dios.clear();
   QString dir = makeRun( "RUN7", spec );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );
   QVector<US_DataIO::RawData> allData;
   ASSERT_EQ( cfa->build_rawData( allData ), 4 );
   ASSERT_EQ( cfa->export_auc( allData ), 6 );

   US_TimeState ts;
   ASSERT_EQ( ts.open_read_data( dir + "/RUN7.time_state.tmst" ), 0 );
   ASSERT_EQ( ts.read_record( 1 ), 0 );
   EXPECT_EQ( ts.time_dvalue( "Time" ), 50.0 );
   EXPECT_EQ( ts.time_dvalue( "Period" ), 0.0 );
   EXPECT_EQ( ts.time_dvalue( "Jitter" ), 0.0 );
   EXPECT_EQ( ts.close_read_data(), 0 );
}

// -----------------------------------------------------------------------------
// Loading existing .auc data
// -----------------------------------------------------------------------------

namespace
{

US_DataIO::RawData aucTriple( const int cell, const char channel, const double lambda, const int scans, const QString& description )
{
   US_DataIO::RawData data;
   data.type[0]     = 'R';
   data.type[1]     = 'I';
   data.cell        = cell;
   data.channel     = channel;
   data.description = description;
   data.xvalues     = { 6.0, 6.5, 7.0 };
   for ( int sx = 0; sx < scans; sx++ )
   {
      US_DataIO::Scan scan;
      scan.wavelength = lambda;
      scan.rvalues    = { 1.0, 2.0, 3.0 };
      data.scanData << scan;
   }
   return data;
}

} // namespace

// Loaded triples give the run, cell/channel, wavelength and scan counts.
TEST_F( US_CfaDataTest, LoadAucSummarisesTheLoadedTriples )
{
   QVector<US_DataIO::RawData> allData = { aucTriple( 1, 'A', 280.0, 2, "First" ),
                                           aucTriple( 1, 'A', 350.0, 3, "First" ),
                                           aucTriple( 2, 'B', 280.0, 2, "Second" ) };
   const QString               dir     = "/data/LOADED";
   QStringList paths = { dir + "/LOADED.RI.1.A.280.auc", dir + "/LOADED.RI.1.A.350.auc", dir + "/LOADED.RI.2.B.280.auc" };
   cfa->load_auc( allData, paths );

   EXPECT_EQ( cfa->countOf( "file" ), 3 );
   EXPECT_EQ( cfa->countOf( "triple" ), 3 );
   EXPECT_EQ( cfa->countOf( "cell" ), 2 );
   EXPECT_EQ( cfa->countOf( "channel" ), 2 );
   EXPECT_EQ( cfa->countOf( "cellchann" ), 2 );
   EXPECT_EQ( cfa->countOf( "lambda" ), 2 );
   EXPECT_EQ( cfa->countOf( "scan" ), 3 );
   EXPECT_EQ( cfa->countOf( "point" ), 3 );
   EXPECT_EQ( cfa->countOf( "slambda" ), 280 );
   EXPECT_EQ( cfa->countOf( "elambda" ), 350 );

   QStringList cellChannels;
   EXPECT_EQ( cfa->cellchannels( cellChannels ), 2 );
   EXPECT_EQ( cellChannels, QStringList( { "1 / A", "2 / B" } ) );
   EXPECT_EQ( cfa->cc_description( "2 / B" ), QString( "Second" ) );

   QString runId;
   QString runType;
   cfa->run_values( runId, runType );
   EXPECT_EQ( runId, QString( "LOADED" ) );
   EXPECT_EQ( runType, QString( "RI" ) );
}

// Two files labelled with the same triple are told apart by their file names.
TEST_F( US_CfaDataTest, LoadAucTakesADuplicateTripleFromTheFileName )
{
   QVector<US_DataIO::RawData> allData = { aucTriple( 1, 'A', 280.0, 1, "First" ), aucTriple( 1, 'A', 280.0, 1, "Copy" ) };
   QStringList                 paths   = { "/data/R.x/R.x.RI.1.A.280.auc", "/data/R.x/R.x.RI.1.B.280.auc" };
   cfa->load_auc( allData, paths );

   QStringList cellChannels;
   EXPECT_EQ( cfa->cellchannels( cellChannels ), 2 );
   EXPECT_EQ( cellChannels, QStringList( { "1 / A", "1 / B" } ) );
   EXPECT_EQ( cfa->cc_description( "1 / B" ), QString( "Copy" ) );
}

// Input it cannot read is refused, and the earlier load is kept.
TEST_F( US_CfaDataTest, LoadAucRefusesNoDatasetsMissingPathsOrScanlessDatasets )
{
   QVector<US_DataIO::RawData> allData = { aucTriple( 1, 'A', 280.0, 2, "First" ) };
   ASSERT_TRUE( cfa->load_auc( allData, QStringList( "/data/LOADED/LOADED.RI.1.A.280.auc" ) ) );

   QVector<US_DataIO::RawData> none;
   EXPECT_FALSE( cfa->load_auc( none, QStringList() ) );

   QVector<US_DataIO::RawData> two = { aucTriple( 2, 'B', 230.0, 1, "Other" ), aucTriple( 2, 'B', 260.0, 1, "Other" ) };
   EXPECT_FALSE( cfa->load_auc( two, QStringList( "/data/OTHER/OTHER.RI.2.B.230.auc" ) ) );

   QVector<US_DataIO::RawData> scanless = { aucTriple( 3, 'A', 280.0, 1, "Other" ) };
   scanless[0].scanData.clear();
   EXPECT_FALSE( cfa->load_auc( scanless, QStringList( "/data/OTHER/OTHER.RI.3.A.280.auc" ) ) );

   EXPECT_EQ( cfa->countOf( "triple" ), 1 );
   EXPECT_EQ( cfa->countOf( "scan" ), 2 );
   QString runId;
   QString runType;
   cfa->run_values( runId, runType );
   EXPECT_EQ( runId, QString( "LOADED" ) );
}

// Loaded .auc data is not raw CFA data, so there is nothing to export.
TEST_F( US_CfaDataTest, ExportAfterLoadingAucFilesWritesNothing )
{
   QVector<US_DataIO::RawData> allData = { aucTriple( 1, 'A', 280.0, 1, "First" ) };
   const QString               dir     = caseWorkRoot() + "/LOADED";
   ASSERT_TRUE( QDir().mkpath( dir ) );
   cfa->load_auc( allData, QStringList( dir + "/LOADED.RI.1.A.280.auc" ) );

   EXPECT_EQ( cfa->export_auc( allData ), 0 );
   EXPECT_TRUE( QDir( dir ).entryList( QDir::Files ).isEmpty() );
}

// Loaded .auc data replaces an import's summaries but not its tables, so
// there is no raw run left to build.
TEST_F( US_CfaDataTest, BuildAfterLoadingAucFilesBuildsNothing )
{
   QVector<US_DataIO::RawData> built;
   ASSERT_NO_FATAL_FAILURE( importStandard( built ) );
   QVector<US_DataIO::RawData> loaded = { aucTriple( 1, 'A', 280.0, 1, "First" ) };
   ASSERT_TRUE( cfa->load_auc( loaded, QStringList( caseWorkRoot() + "/LOADED/LOADED.RI.1.A.280.auc" ) ) );

   EXPECT_EQ( cfa->build_rawData( built ), 0 );
   EXPECT_TRUE( built.isEmpty() );
}

// -----------------------------------------------------------------------------
// Lookups and details
// -----------------------------------------------------------------------------

// An exact wavelength gives its index; others give the nearest, the first on a tie.
TEST_F( US_CfaDataTest, IndexOfLambdaFindsTheExactOrNearestWavelength )
{
   QString dir = makeRun( "RUN7", standardSpec() );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );

   EXPECT_EQ( cfa->indexOfLambda( 280 ), 0 );
   EXPECT_EQ( cfa->indexOfLambda( 350 ), 1 );
   EXPECT_EQ( cfa->indexOfLambda( 300 ), 0 );
   EXPECT_EQ( cfa->indexOfLambda( 340 ), 1 );
   EXPECT_EQ( cfa->indexOfLambda( 315 ), 0 );
   EXPECT_EQ( cfa->indexOfLambda( 900 ), 1 );
}

// A file without DIOMeta rows can be imported and exported, so it can be described too.
TEST_F( US_CfaDataTest, RunDetailsWithoutDioMetaReportACountOfZero )
{
   CfaSpec spec = standardSpec();
   spec.dios.clear();
   QString dir = makeRun( "RUN7", spec );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );

   const QString details = cfa->runDetails();
   EXPECT_TRUE( details.contains( "  Table Name:  'DIOMeta'\n    Count:                    0\n"
                                  "  Table Name:  'Angles'\n" ) )
      << details.toStdString();
}

// Samples, AbsMeta and Angles rows are not needed to import a file either.
TEST_F( US_CfaDataTest, RunDetailsWithoutSamplesAbsMetaOrAnglesReportCountsOfZero )
{
   CfaSpec spec   = standardSpec();
   spec.absAngles = false;
   spec.samples.clear();
   QString dir = makeRun( "RUN7", spec );
   ASSERT_TRUE( cfa->import_data( dir, 1 ) );

   const QString details = cfa->runDetails();
   EXPECT_TRUE( details.contains( "  Table Name:  'AbsMeta'\n    Count:                    0\n"
                                  "  Table Name:  'ScanMeta'\n" ) )
      << details.toStdString();
   EXPECT_TRUE( details.contains( "  Table Name:  'Angles'\n    Count:                    0\n"
                                  "  Table Name:  'Instrument'\n" ) )
      << details.toStdString();
   EXPECT_TRUE( details.contains( "  Table Name:  'Samples'\n    Count:                    0\n"
                                  "  Table Name:  'Scans'\n" ) )
      << details.toStdString();
}

// A failed import leaves no table rows to describe.
TEST_F( US_CfaDataTest, RunDetailsAfterAFailedImportListNoTables )
{
   QString dir = makeRun( "RUN7", standardSpec() );
   ASSERT_FALSE( cfa->import_data( dir, 3 ) );

   const QString details = cfa->runDetails();
   EXPECT_TRUE( details.contains( " using file \"run.sqlite\" .\n" ) ) << details.toStdString();
   EXPECT_TRUE( details.contains( "    Triples Count:            0\n" ) ) << details.toStdString();
   EXPECT_FALSE( details.contains( "Database Tables." ) ) << details.toStdString();
}

// A refused load leaves a new object without files to name.
TEST_F( US_CfaDataTest, RunDetailsAfterARefusedFirstLoadReportNoFiles )
{
   QVector<US_DataIO::RawData> none;
   ASSERT_FALSE( cfa->load_auc( none, QStringList() ) );

   const QString details = cfa->runDetails();
   EXPECT_FALSE( details.contains( "using file" ) ) << details.toStdString();
   EXPECT_TRUE( details.contains( "    AUC Files Count:          0\n" ) ) << details.toStdString();
}

TEST_F( US_CfaDataTest, RunDetailsOfARawImportReportTheFileAndCounts )
{
   QVector<US_DataIO::RawData> allData;
   ASSERT_NO_FATAL_FAILURE( importStandard( allData ) );

   const QString details = cfa->runDetails();
   EXPECT_TRUE( details.startsWith( "CFA Data Statistics for RunID \"RUN7\",\n" ) ) << details.toStdString();
   EXPECT_TRUE( details.contains( " using file \"run.sqlite\" .\n" ) );
   EXPECT_TRUE( details.contains( "    Triples Count:            4\n" ) );
   EXPECT_TRUE( details.contains( "    Cell/Channel Count:       2\n" ) );
   EXPECT_TRUE( details.contains( "    Radius Points:            4\n" ) );
   EXPECT_TRUE( details.contains( "    Scan Count (max.):        2\n" ) );
   EXPECT_TRUE( details.contains( "    Wavelengths Count:        2\n" ) );
   // 9 scans of 4 readings each
   EXPECT_TRUE( details.contains( "    Total Table Rows:         36\n" ) );
   EXPECT_TRUE( details.contains( "    Coef2:                    2\n" ) );
}
