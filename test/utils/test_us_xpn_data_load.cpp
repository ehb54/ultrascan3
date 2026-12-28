//! \file test_us_xpn_data_load.cpp
// US_XpnData without an Optima database:
//  - load_auc() takes RawData already read from .auc files and fills the
//    lists a program then asks for (triples, cell/channels, wavelengths);
//  - build_rawData() turns the scan-data table rows into one RawData per
//    cell / channel / wavelength on a regular radius grid.
//
// US_XpnData fills its scan-data tables only from the Optima PostgreSQL
// server.  The tests below fill the private tables directly through member
// pointers obtained by explicit template instantiation (where access checks
// do not apply), then call the public functions a program calls.

#include "qt_test_base.h"
#include "us3_file_test_base.h"

#include "../../programs/us_xpn_viewer/us_xpn_export.h"
#include "us_dataIO.h"
#include "us_settings.h"
#include "us_time_state.h"
#include "us_util.h"
#include "us_xpn_data.h"

#include <QDir>
#include <QFile>
#include <QtMath>

#include <cstring>
#include <new>

using ::testing::UnorderedElementsAre;

namespace
{
// ---------------------------------------------------------------- table access

template <typename Tag, typename Tag::type Member> struct GrantMember
{
      friend typename Tag::type memberOf( Tag )
      {
         return Member;
      }
};

struct AbsorbanceTable
{
      using type = QVector<US_XpnData::tbAsData> US_XpnData::*;
      friend type                                memberOf( AbsorbanceTable );
};

struct InterferenceTable
{
      using type = QVector<US_XpnData::tbIsData> US_XpnData::*;
      friend type                                memberOf( InterferenceTable );
};

struct SystemStatusTable
{
      using type = QVector<US_XpnData::tbSyData> US_XpnData::*;
      friend type                                memberOf( SystemStatusTable );
};

struct TimeOffset
{
      using type = int US_XpnData::*;
      friend type      memberOf( TimeOffset );
};

struct TripleNodes
{
      using type = QStringList US_XpnData::*;
      friend type              memberOf( TripleNodes );
};

template struct GrantMember<SystemStatusTable, &US_XpnData::tSydata>;
template struct GrantMember<TripleNodes, &US_XpnData::trnodes>;
template struct GrantMember<TimeOffset, &US_XpnData::etimoff>;
template struct GrantMember<AbsorbanceTable, &US_XpnData::tAsdata>;
template struct GrantMember<InterferenceTable, &US_XpnData::tIsdata>;

QVector<US_XpnData::tbAsData>& absorbanceRows( US_XpnData& xpn )
{
   return xpn.*memberOf( AbsorbanceTable() );
}

QVector<US_XpnData::tbIsData>& interferenceRows( US_XpnData& xpn )
{
   return xpn.*memberOf( InterferenceTable() );
}

// ---------------------------------------------------------------- table rows

// Radii 6.0, 6.1, ... 6.4 cm.
QVector<double> fiveRadii()
{
   QVector<double> radii;
   for ( int ii = 0; ii < 5; ii++ )
   {
      radii << 6.0 + 0.1 * ii;
   }
   return radii;
}

// Readings identify the row: cell * 1000 + wavelength + stage * 0.5 +
// scan * 0.25, plus the point index.
double rowBase( int cell, int wavelength, int stage, int scan )
{
   return cell * 1000.0 + wavelength + stage * 0.5 + scan * 0.25;
}

US_XpnData::tbAsData absorbanceRow( int cell, const QString& channel, int wavelength, int stage, int scan, int seconds, double rpm )
{
   US_XpnData::tbAsData row;
   row.dataId   = 0;
   row.runId    = 7;
   row.exptime  = seconds;
   row.stageNum = stage;
   row.scanSeqN = scan;
   row.modPos   = 1;
   row.cellPos  = cell;
   row.replic   = 1;
   row.wavelen  = wavelength;
   row.tempera  = 20.0 + 0.01 * seconds / 100.0;
   row.speed    = rpm;
   row.omgSqT   = 1.0e6 * seconds;
   row.rads     = fiveRadii();
   for ( int ii = 0; ii < 5; ii++ )
   {
      row.vals << rowBase( cell, wavelength, stage, scan ) + ii;
   }
   row.count     = 5;
   row.samplName = QString( "sample %1%2" ).arg( cell ).arg( channel );
   row.scanTypeF = "R";
   row.radPath   = channel;
   return row;
}

US_XpnData::tbIsData interferenceRow( int cell, int scan, int seconds )
{
   US_XpnData::tbIsData row;
   row.dataId   = 0;
   row.runId    = 7;
   row.exptime  = seconds;
   row.stageNum = 1;
   row.scanSeqN = scan;
   row.modPos   = 1;
   row.cellPos  = cell;
   row.replic   = 1;
   row.wavelen  = 660;
   row.tempera  = 20.0;
   row.speed    = 50000.0;
   row.omgSqT   = 2.5e6 * seconds;
   row.startPos = 5.8;
   row.resolu   = 0.1;
   row.rads     = fiveRadii();
   for ( int ii = 0; ii < 5; ii++ )
   {
      row.vals << rowBase( cell, 660, 1, scan ) + ii;
   }
   row.count     = 5;
   row.samplName = QString( "fringes %1" ).arg( cell );
   row.scanTypeF = "I";
   return row;
}

// One radius grid point: the grid is built by repeated addition of 0.1.
void expectFiveRadii( const US_DataIO::RawData& data )
{
   ASSERT_EQ( data.xvalues.size(), 5 );
   for ( int ii = 0; ii < 5; ii++ )
   {
      EXPECT_NEAR( data.xvalues[ii], 6.0 + 0.1 * ii, 1e-12 ) << "point " << ii;
   }
}

// Readings on a grid that matches the row radii are the row readings; the
// interpolation adds rounding of a few ulps.
void expectReadings( const US_DataIO::Scan& scan, double base )
{
   ASSERT_EQ( scan.rvalues.size(), 5 );
   for ( int ii = 0; ii < 5; ii++ )
   {
      EXPECT_NEAR( scan.rvalues[ii], base + ii, 1e-9 ) << "point " << ii;
   }
}

QString guidOf( const US_DataIO::RawData& data )
{
   return US_Util::uuid_unparse( (unsigned char*) data.rawGUID );
}

// ---------------------------------------------------------------- loaded .auc data

US_DataIO::RawData aucData( int cell, char channel, double wavelength, int scans, const QString& description )
{
   US_DataIO::RawData data;
   memcpy( data.type, "RI", 2 );
   data.cell        = cell;
   data.channel     = channel;
   data.description = description;
   data.xvalues     = fiveRadii();
   for ( int ss = 0; ss < scans; ss++ )
   {
      US_DataIO::Scan scan;
      scan.wavelength = wavelength;
      scan.seconds    = 600.0 * ( ss + 1 );
      scan.rvalues    = QVector<double>( 5, 1.0 );
      data.scanData << scan;
   }
   return data;
}
}

// ================================================================ build_rawData

class XpnBuildRawDataTest : public QtTestBase
{
   protected:
      US_XpnData                  xpn;
      QVector<US_DataIO::RawData> built;
};

TEST_F( XpnBuildRawDataTest, BuildsOneAbsorbanceTriplePerCellChannelAndWavelength )
{
   // Rows arrive in table order, not sorted.
   absorbanceRows( xpn ) << absorbanceRow( 2, "A", 280, 1, 1, 300, 45000.0 ) << absorbanceRow( 1, "B", 280, 1, 1, 310, 45000.0 )
                         << absorbanceRow( 2, "A", 260, 1, 1, 320, 45000.0 ) << absorbanceRow( 2, "A", 280, 1, 2, 900, 45010.0 )
                         << absorbanceRow( 1, "B", 280, 1, 2, 910, 45010.0 );
   xpn.set_run_values( "xpn-run", "RI" );

   EXPECT_EQ( xpn.build_rawData( built ), 3 );

   ASSERT_EQ( built.size(), 3 );
   const int  cells[]    = { 1, 2, 2 };
   const char channels[] = { 'B', 'A', 'A' };
   for ( int ii = 0; ii < 3; ii++ )
   {
      EXPECT_EQ( QString::fromLatin1( built[ii].type, 2 ), QString( "RI" ) ) << "triple " << ii;
      EXPECT_EQ( built[ii].cell, cells[ii] ) << "triple " << ii;
      EXPECT_EQ( built[ii].channel, channels[ii] ) << "triple " << ii;
   }
   EXPECT_DOUBLE_EQ( built[1].scanData[0].wavelength, 260.0 );
   EXPECT_DOUBLE_EQ( built[2].scanData[0].wavelength, 280.0 );

   QStringList triples;
   EXPECT_EQ( xpn.data_triples( triples ), 3 );
   EXPECT_EQ( triples, ( QStringList{ "1 / B / 280", "2 / A / 260", "2 / A / 280" } ) );
}

TEST_F( XpnBuildRawDataTest, EachAbsorbanceScanCarriesItsRowsValues )
{
   absorbanceRows( xpn ) << absorbanceRow( 2, "A", 280, 1, 1, 300, 45000.0 ) << absorbanceRow( 1, "B", 280, 1, 1, 310, 45000.0 )
                         << absorbanceRow( 2, "A", 280, 1, 2, 900, 45010.0 ) << absorbanceRow( 1, "B", 280, 1, 2, 910, 45010.0 );
   xpn.set_run_values( "xpn-run", "RI" );

   ASSERT_EQ( xpn.build_rawData( built ), 2 );

   // Triple 0 is 1 / B / 280.
   ASSERT_EQ( built.size(), 2 );
   ASSERT_NO_FATAL_FAILURE( expectFiveRadii( built[0] ) );
   ASSERT_EQ( built[0].scanData.size(), 2 );
   const US_DataIO::Scan& second = built[0].scanData[1];
   EXPECT_DOUBLE_EQ( second.seconds, 910.0 );
   EXPECT_DOUBLE_EQ( second.rpm, 45010.0 );
   EXPECT_DOUBLE_EQ( second.temperature, 20.0 + 0.01 * 910 / 100.0 );
   EXPECT_DOUBLE_EQ( second.omega2t, 1.0e6 * 910 );
   EXPECT_DOUBLE_EQ( second.wavelength, 280.0 );
   ASSERT_NO_FATAL_FAILURE( expectReadings( built[0].scanData[0], rowBase( 1, 280, 1, 1 ) ) );
   ASSERT_NO_FATAL_FAILURE( expectReadings( second, rowBase( 1, 280, 1, 2 ) ) );

   // Triple 1 is 2 / A / 280.
   ASSERT_EQ( built[1].scanData.size(), 2 );
   EXPECT_DOUBLE_EQ( built[1].scanData[0].seconds, 300.0 );
   ASSERT_NO_FATAL_FAILURE( expectReadings( built[1].scanData[0], rowBase( 2, 280, 1, 1 ) ) );
   ASSERT_NO_FATAL_FAILURE( expectReadings( built[1].scanData[1], rowBase( 2, 280, 1, 2 ) ) );
}

TEST_F( XpnBuildRawDataTest, MarksNoReadingInterpolatedAndStoresNoDeviations )
{
   absorbanceRows( xpn ) << absorbanceRow( 1, "A", 280, 1, 1, 300, 45000.0 );
   xpn.set_run_values( "xpn-run", "RI" );

   ASSERT_EQ( xpn.build_rawData( built ), 1 );

   ASSERT_EQ( built[0].scanData.size(), 1 );
   const US_DataIO::Scan& scan = built[0].scanData[0];
   EXPECT_EQ( scan.interpolated.toHex().toStdString(), "00" );
   EXPECT_FALSE( scan.nz_stddev );
   EXPECT_TRUE( scan.stddevs.isEmpty() );
}

// Spike detection fits a line to the neighbours that are not interpolated, so
// it needs the readings of an imported run to count as measured.
TEST_F( XpnBuildRawDataTest, ASpikeInABuiltScanIsFound )
{
   // 31 readings of 1.000 and 1.001 in turn, 0.01 cm apart, with a 5 at point 15
   US_XpnData::tbAsData row = absorbanceRow( 1, "A", 280, 1, 1, 300, 45000.0 );
   row.rads.clear();
   row.vals.clear();
   for ( int ii = 0; ii < 31; ii++ )
   {
      row.rads << 6.0 + 0.01 * ii;
      row.vals << ( ii == 15 ? 5.0 : 1.0 + 0.001 * ( ii % 2 ) );
   }
   row.count = 31;

   for ( const bool rebuild : { false, true } )
   {
      SCOPED_TRACE( rebuild ? "rebuilt" : "built" );
      absorbanceRows( xpn ).clear();
      absorbanceRows( xpn ) << row;
      xpn.set_run_values( "xpn-run", "RI" );
      ASSERT_EQ( xpn.build_rawData( built ), 1 );
      if ( rebuild )
      {
         ASSERT_EQ( xpn.rebuild_rawData( built ), 1 );
      }
      ASSERT_EQ( built[0].xvalues.size(), 31 );
      ASSERT_EQ( built[0].scanData.size(), 1 );
      const US_DataIO::Scan& scan = built[0].scanData[0];

      double                 value = 0.0;
      EXPECT_TRUE( US_DataIO::spike_check( scan, built[0].xvalues, 15, 0, 31, &value ) );
      EXPECT_NEAR( value, 1.0005, 0.001 );
      EXPECT_FALSE( US_DataIO::spike_check( scan, built[0].xvalues, 5, 0, 31, &value ) );
   }
}

// A reload of a run in progress adds the scans read since the build.
TEST_F( XpnBuildRawDataTest, AScanAddedByARebuildFlagsNoReadingAsInterpolated )
{
   US_XpnData::tbAsData row = absorbanceRow( 1, "A", 280, 1, 1, 300, 45000.0 );
   row.rads.clear();
   row.vals.clear();
   for ( int ii = 0; ii < 31; ii++ )
   {
      row.rads << 6.0 + 0.01 * ii;
      row.vals << ( ii == 15 ? 5.0 : 1.0 + 0.001 * ( ii % 2 ) );
   }
   row.count = 31;
   absorbanceRows( xpn ) << row;
   xpn.set_run_values( "xpn-run", "RI" );
   ASSERT_EQ( xpn.build_rawData( built ), 1 );
   ASSERT_EQ( built[0].scanData.size(), 1 );

   row.scanSeqN = 2;
   row.exptime  = 600;
   absorbanceRows( xpn ) << row;
   ASSERT_EQ( xpn.rebuild_rawData( built ), 1 );

   ASSERT_EQ( built[0].scanData.size(), 2 );
   const US_DataIO::Scan& added = built[0].scanData[1];
   EXPECT_EQ( added.interpolated, QByteArray( 4, '\0' ) );
   double value = 0.0;
   EXPECT_TRUE( US_DataIO::spike_check( added, built[0].xvalues, 15, 0, 31, &value ) );
   EXPECT_NEAR( value, 1.0005, 0.001 );
}

TEST_F( XpnBuildRawDataTest, OrdersScansByStageThenScanNumberAndSkipsMissingOnes )
{
   // 2 / A / 280 has stage 1 scans 1 and 2 and stage 2 scan 1;
   // 2 / A / 260 has only stage 1 scan 1.
   absorbanceRows( xpn ) << absorbanceRow( 2, "A", 280, 2, 1, 1500, 50000.0 ) << absorbanceRow( 2, "A", 260, 1, 1, 320, 45000.0 )
                         << absorbanceRow( 2, "A", 280, 1, 2, 900, 45000.0 ) << absorbanceRow( 2, "A", 280, 1, 1, 300, 45000.0 );
   xpn.set_run_values( "xpn-run", "RI" );

   ASSERT_EQ( xpn.build_rawData( built ), 2 );

   ASSERT_EQ( built[0].scanData.size(), 1 );
   EXPECT_DOUBLE_EQ( built[0].scanData[0].seconds, 320.0 );

   ASSERT_EQ( built[1].scanData.size(), 3 );
   EXPECT_DOUBLE_EQ( built[1].scanData[0].seconds, 300.0 );
   EXPECT_DOUBLE_EQ( built[1].scanData[1].seconds, 900.0 );
   EXPECT_DOUBLE_EQ( built[1].scanData[2].seconds, 1500.0 );
   EXPECT_DOUBLE_EQ( built[1].scanData[2].rpm, 50000.0 );
   ASSERT_NO_FATAL_FAILURE( expectReadings( built[1].scanData[2], rowBase( 2, 280, 2, 1 ) ) );
}

TEST_F( XpnBuildRawDataTest, InterpolatesUnevenRowRadiiOntoTheRegularGrid )
{
   // The grid runs from 6.0 to 6.4 cm in 0.1 cm steps, the mean row spacing.
   // Linear interpolation of the row:
   //   6.1 between (6.00, 0.0) and (6.12, 1.2): 0.0 + 0.10 * 1.2 / 0.12 = 1.0
   //   6.2 between (6.18, 3.0) and (6.30, 3.6): 3.0 + 0.02 * 0.6 / 0.12 = 3.1
   US_XpnData::tbAsData row = absorbanceRow( 1, "A", 280, 1, 1, 300, 45000.0 );
   row.rads                 = { 6.00, 6.12, 6.18, 6.30, 6.40 };
   row.vals                 = { 0.0, 1.2, 3.0, 3.6, 5.6 };
   absorbanceRows( xpn ) << row;
   xpn.set_run_values( "xpn-run", "RI" );

   ASSERT_EQ( xpn.build_rawData( built ), 1 );

   ASSERT_NO_FATAL_FAILURE( expectFiveRadii( built[0] ) );
   ASSERT_EQ( built[0].scanData.size(), 1 );
   const QVector<double>& values = built[0].scanData[0].rvalues;
   ASSERT_EQ( values.size(), 5 );
   EXPECT_NEAR( values[0], 0.0, 1e-9 );
   EXPECT_NEAR( values[1], 1.0, 1e-9 );
   EXPECT_NEAR( values[2], 3.1, 1e-9 );
   EXPECT_NEAR( values[3], 3.6, 1e-9 );
   EXPECT_NEAR( values[4], 5.6, 1e-9 );
}

TEST_F( XpnBuildRawDataTest, DescribesEachTripleWithItsChannelsSampleName )
{
   absorbanceRows( xpn ) << absorbanceRow( 2, "A", 280, 1, 1, 300, 45000.0 ) << absorbanceRow( 1, "B", 280, 1, 1, 310, 45000.0 );
   xpn.set_run_values( "xpn-run", "RI" );

   ASSERT_EQ( xpn.build_rawData( built ), 2 );

   EXPECT_EQ( built[0].description, QString( "sample 1B" ) );
   EXPECT_EQ( built[1].description, QString( "sample 2A" ) );
   EXPECT_EQ( xpn.cc_description( "1 / B" ), QString( "sample 1B" ) );
   EXPECT_EQ( xpn.cc_description( "2 / A" ), QString( "sample 2A" ) );
   EXPECT_EQ( xpn.cc_description( "3 / A" ), QString() );
}

TEST_F( XpnBuildRawDataTest, GivesEachTripleItsOwnGuid )
{
   absorbanceRows( xpn ) << absorbanceRow( 2, "A", 280, 1, 1, 300, 45000.0 ) << absorbanceRow( 1, "B", 280, 1, 1, 310, 45000.0 );
   xpn.set_run_values( "xpn-run", "RI" );

   ASSERT_EQ( xpn.build_rawData( built ), 2 );

   EXPECT_NE( guidOf( built[0] ), QString( "00000000-0000-0000-0000-000000000000" ) );
   EXPECT_NE( guidOf( built[0] ), guidOf( built[1] ) );
}

TEST_F( XpnBuildRawDataTest, ReportsTheCellChannelsAndWavelengthsItBuilt )
{
   absorbanceRows( xpn ) << absorbanceRow( 2, "A", 280, 1, 1, 300, 45000.0 ) << absorbanceRow( 1, "B", 280, 1, 1, 310, 45000.0 )
                         << absorbanceRow( 2, "A", 260, 1, 1, 320, 45000.0 );
   xpn.set_run_values( "xpn-run", "RI" );

   ASSERT_EQ( xpn.build_rawData( built ), 3 );

   QStringList cellchans;
   EXPECT_EQ( xpn.cellchannels( cellchans ), 2 );
   EXPECT_EQ( cellchans, ( QStringList{ "1 / B", "2 / A" } ) );

   QVector<int> lambdas;
   EXPECT_EQ( xpn.lambdas_raw( lambdas ), 2 );
   EXPECT_THAT( lambdas, UnorderedElementsAre( 260, 280 ) );

   QString runID;
   QString runType;
   xpn.run_values( runID, runType );
   EXPECT_EQ( runID, QString( "xpn-run" ) );
   EXPECT_EQ( runType, QString( "RI" ) );
}

// A second build (the viewer's reload) rebuilds the cell/channel list from
// the same rows, so the count matches the list again.
TEST_F( XpnBuildRawDataTest, ABuildAfterABuildReportsTheSameCellChannelCount )
{
   absorbanceRows( xpn ) << absorbanceRow( 2, "A", 280, 1, 1, 300, 45000.0 ) << absorbanceRow( 1, "B", 280, 1, 1, 310, 45000.0 );
   xpn.set_run_values( "xpn-run", "RI" );
   ASSERT_EQ( xpn.build_rawData( built ), 2 );

   ASSERT_EQ( xpn.build_rawData( built ), 2 );

   QStringList cellchans;
   EXPECT_EQ( xpn.cellchannels( cellchans ), 2 );
   EXPECT_EQ( cellchans.size(), 2 );
}

TEST_F( XpnBuildRawDataTest, BuildsInterferenceTriplesOnChannelA )
{
   interferenceRows( xpn ) << interferenceRow( 3, 1, 400 ) << interferenceRow( 1, 1, 390 ) << interferenceRow( 3, 2, 1000 )
                           << interferenceRow( 1, 2, 990 );
   xpn.set_run_values( "xpn-run", "IP" );

   EXPECT_EQ( xpn.build_rawData( built ), 2 );

   QStringList triples;
   xpn.data_triples( triples );
   EXPECT_EQ( triples, ( QStringList{ "1 / A / 660", "3 / A / 660" } ) );

   ASSERT_EQ( built.size(), 2 );
   const int cells[] = { 1, 3 };
   for ( int ii = 0; ii < 2; ii++ )
   {
      EXPECT_EQ( QString::fromLatin1( built[ii].type, 2 ), QString( "IP" ) ) << "triple " << ii;
      EXPECT_EQ( built[ii].cell, cells[ii] ) << "triple " << ii;
      EXPECT_EQ( built[ii].channel, 'A' ) << "triple " << ii;
      ASSERT_NO_FATAL_FAILURE( expectFiveRadii( built[ii] ) );
      ASSERT_EQ( built[ii].scanData.size(), 2 ) << "triple " << ii;
      ASSERT_NO_FATAL_FAILURE( expectReadings( built[ii].scanData[1], rowBase( cells[ii], 660, 1, 2 ) ) );
   }
   EXPECT_EQ( built[1].description, QString( "fringes 3" ) );

   const US_DataIO::Scan& scan = built[1].scanData[1];
   EXPECT_DOUBLE_EQ( scan.seconds, 1000.0 );
   EXPECT_DOUBLE_EQ( scan.rpm, 50000.0 );
   EXPECT_DOUBLE_EQ( scan.omega2t, 2.5e9 );
   EXPECT_DOUBLE_EQ( scan.wavelength, 660.0 );
}

// ================================================================ load_auc

class XpnLoadAucTest : public QtTestBase
{
   protected:
      US_XpnData                  xpn;
      QVector<US_DataIO::RawData> data;
      QStringList                 paths;

      void                        add( const US_DataIO::RawData& raw, const QString& file )
      {
         data << raw;
         paths << "/data/imports/xpn-run/" + file;
      }
};

TEST_F( XpnLoadAucTest, ListsTriplesCellChannelsAndWavelengthsInFileOrder )
{
   add( aucData( 1, 'A', 280.0, 3, "first" ), "xpn-run.RI.1.A.280.auc" );
   add( aucData( 1, 'A', 260.0, 3, "first" ), "xpn-run.RI.1.A.260.auc" );
   add( aucData( 2, 'B', 280.0, 2, "second" ), "xpn-run.RI.2.B.280.auc" );

   xpn.load_auc( data, paths );

   QStringList triples;
   EXPECT_EQ( xpn.data_triples( triples ), 3 );
   EXPECT_EQ( triples, ( QStringList{ "1 / A / 280", "1 / A / 260", "2 / B / 280" } ) );

   QStringList cellchans;
   EXPECT_EQ( xpn.cellchannels( cellchans ), 2 );
   EXPECT_EQ( cellchans, ( QStringList{ "1 / A", "2 / B" } ) );

   QVector<int> lambdas;
   EXPECT_EQ( xpn.lambdas_raw( lambdas ), 2 );
   EXPECT_EQ( lambdas, ( QVector<int>{ 280, 260 } ) );
}

TEST_F( XpnLoadAucTest, TakesTheRunIdFromTheDirectoryName )
{
   add( aucData( 1, 'A', 280.0, 1, "first" ), "xpn-run.RI.1.A.280.auc" );

   xpn.load_auc( data, paths );

   QString runID;
   QString runType;
   xpn.run_values( runID, runType );
   EXPECT_EQ( runID, QString( "xpn-run" ) );
}

TEST_F( XpnLoadAucTest, DescribesACellChannelWithItsFirstDatasetsDescription )
{
   add( aucData( 1, 'A', 280.0, 1, "buffer and protein" ), "xpn-run.RI.1.A.280.auc" );
   add( aucData( 1, 'A', 260.0, 1, "ignored" ), "xpn-run.RI.1.A.260.auc" );

   xpn.load_auc( data, paths );

   EXPECT_EQ( xpn.cc_description( "1 / A" ), QString( "buffer and protein" ) );
   EXPECT_EQ( xpn.cc_description( "2 / A" ), QString() );
}

TEST_F( XpnLoadAucTest, NamesARepeatedTripleAfterItsFileName )
{
   // Both datasets say 1 / A / 280; the second file is named for 282 nm.
   add( aucData( 1, 'A', 280.0, 1, "first" ), "xpn-run.RI.1.A.280.auc" );
   add( aucData( 1, 'A', 280.0, 1, "first" ), "xpn-run.RI.1.A.282.auc" );

   xpn.load_auc( data, paths );

   QStringList triples;
   xpn.data_triples( triples );
   EXPECT_EQ( triples, ( QStringList{ "1 / A / 280", "1 / A / 282" } ) );
   QVector<int> lambdas;
   xpn.lambdas_raw( lambdas );
   EXPECT_EQ( lambdas, ( QVector<int>{ 280, 282 } ) );
}

TEST_F( XpnLoadAucTest, FindsTheNearestLoadedWavelength )
{
   add( aucData( 1, 'A', 280.0, 1, "a" ), "xpn-run.RI.1.A.280.auc" );
   add( aucData( 1, 'A', 260.0, 1, "a" ), "xpn-run.RI.1.A.260.auc" );
   add( aucData( 1, 'A', 230.0, 1, "a" ), "xpn-run.RI.1.A.230.auc" );

   xpn.load_auc( data, paths );

   EXPECT_EQ( xpn.indexOfLambda( 260 ), 1 );
   EXPECT_EQ( xpn.indexOfLambda( 236 ), 2 );
   EXPECT_EQ( xpn.indexOfLambda( 275 ), 0 );
   EXPECT_EQ( xpn.indexOfLambda( 900 ), 0 );
}

TEST_F( XpnLoadAucTest, ReplacesTheListsOfAnEarlierLoad )
{
   add( aucData( 1, 'A', 280.0, 1, "a" ), "xpn-run.RI.1.A.280.auc" );
   xpn.load_auc( data, paths );

   data.clear();
   paths.clear();
   add( aucData( 4, 'B', 230.0, 1, "b" ), "xpn-run.RI.4.B.230.auc" );
   xpn.load_auc( data, paths );

   QStringList triples;
   EXPECT_EQ( xpn.data_triples( triples ), 1 );
   EXPECT_EQ( triples, QStringList( "4 / B / 230" ) );
   QStringList cellchans;
   EXPECT_EQ( xpn.cellchannels( cellchans ), 1 );
   EXPECT_EQ( cellchans, QStringList( "4 / B" ) );
}

// The total scan count of a built run does not describe files loaded later.
TEST_F( XpnLoadAucTest, CountsTheScansOfTheLoadedFilesAndClearsTheCount )
{
   absorbanceRows( xpn ) << absorbanceRow( 2, "A", 280, 1, 1, 300, 45000.0 );
   QVector<US_DataIO::RawData> built;
   ASSERT_EQ( xpn.build_rawData( built ), 1 );
   ASSERT_EQ( xpn.countOf( "scan_all" ), 1 );

   xpn.clear();
   EXPECT_EQ( xpn.countOf( "scan_all" ), 0 );

   add( aucData( 1, 'A', 280.0, 3, "first" ), "xpn-run.RI.1.A.280.auc" );
   add( aucData( 1, 'A', 260.0, 2, "first" ), "xpn-run.RI.1.A.260.auc" );
   ASSERT_TRUE( xpn.load_auc( data, paths ) );

   EXPECT_EQ( xpn.countOf( "scan_all" ), 5 );
   EXPECT_TRUE( xpn.runDetails().contains( "    Total Scans Count:        5\n" ) );
}

TEST_F( XpnLoadAucTest, ASecondLoadCountsOnlyItsOwnScans )
{
   add( aucData( 1, 'A', 280.0, 3, "first" ), "xpn-run.RI.1.A.280.auc" );
   add( aucData( 1, 'A', 260.0, 2, "first" ), "xpn-run.RI.1.A.260.auc" );
   ASSERT_TRUE( xpn.load_auc( data, paths ) );
   ASSERT_EQ( xpn.countOf( "scan_all" ), 5 );

   ASSERT_TRUE( xpn.load_auc( data, paths ) );

   EXPECT_EQ( xpn.countOf( "scan_all" ), 5 );
}

// Input it cannot read is refused, and the earlier load is kept.
TEST_F( XpnLoadAucTest, RefusesNoDatasetsMissingPathsOrScanlessDatasetsAndKeepsTheEarlierLoad )
{
   add( aucData( 1, 'A', 280.0, 1, "a" ), "xpn-run.RI.1.A.280.auc" );
   ASSERT_TRUE( xpn.load_auc( data, paths ) );

   QVector<US_DataIO::RawData> none;
   EXPECT_FALSE( xpn.load_auc( none, QStringList() ) );

   QVector<US_DataIO::RawData> two = { aucData( 2, 'B', 230.0, 1, "b" ), aucData( 2, 'B', 260.0, 1, "b" ) };
   EXPECT_FALSE( xpn.load_auc( two, QStringList( "/data/imports/other/other.RI.2.B.230.auc" ) ) );

   QVector<US_DataIO::RawData> scanless = { aucData( 3, 'A', 280.0, 1, "c" ) };
   scanless[0].scanData.clear();
   EXPECT_FALSE( xpn.load_auc( scanless, QStringList( "/data/imports/other/other.RI.3.A.280.auc" ) ) );

   QStringList triples;
   EXPECT_EQ( xpn.data_triples( triples ), 1 );
   EXPECT_EQ( triples, QStringList( "1 / A / 280" ) );
   QString runID;
   QString runType;
   xpn.run_values( runID, runType );
   EXPECT_EQ( runID, QString( "xpn-run" ) );
}

// ================================================================ export_auc after load_auc

// Runs loaded from .auc files have no System Status rows; the time state is
// written from the scans alone.
class XpnExportLoadedAucTest : public Us3FileTestBase
{
   protected:
      US_XpnData                  xpn;
      QVector<US_DataIO::RawData> data;

      // One triple, three scans at 45000 rpm, 600 s apart.
      void                        loadOneTriple( const QString& dir = "/data/imports/xpn-run/" )
      {
         US_DataIO::RawData raw = aucData( 1, 'A', 280.0, 3, "first" );
         const double       w   = 45000.0 * M_PI / 30.0;
         for ( int ss = 0; ss < 3; ss++ )
         {
            US_DataIO::Scan& scan = raw.scanData[ss];
            scan.rpm              = 45000.0;
            scan.temperature      = 20.0;
            scan.omega2t          = w * w * scan.seconds;
         }
         data << raw;
         xpn.load_auc( data, QStringList( dir + "xpn-run.RI.1.A.280.auc" ) );
      }

      QString runDir() const
      {
         return US_Settings::importDir() + "/xpn-run/";
      }

      // Both time state files of a run folder, each holding text plus its type.
      void writeTimeState( const QString& dir, const QString& runID, const QByteArray& text )
      {
         ASSERT_TRUE( QDir().mkpath( dir ) );
         for ( const QString& type : { QString( "tmst" ), QString( "xml" ) } )
         {
            QFile file( dir + runID + ".time_state." + type );
            ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
            ASSERT_GT( file.write( text + " " + type.toLatin1() ), 0 );
         }
      }

      QByteArray timeStateText( const QString& dir, const QString& runID, const QString& type )
      {
         QFile file( dir + runID + ".time_state." + type );
         return file.open( QIODevice::ReadOnly ) ? file.readAll() : QByteArray( "unreadable" );
      }

      int writeAuc( const QString& path, US_DataIO::RawData raw )
      {
         return US_DataIO::writeRawData( path, raw );
      }

      int exportWith( const bool automated )
      {
         bool tmstampOK = false;
         return automated ? xpn.export_auc_auto( data, tmstampOK ) : xpn.export_auc( data );
      }

      // Every .auc file of the run folder, sorted by name, as the viewer loads them.
      bool loadRunFolder( US_XpnData& loaded )
      {
         QStringList paths;
         data.clear();
         for ( const QString& file : QDir( runDir() ).entryList( { "*.auc" }, QDir::Files, QDir::Name ) )
         {
            US_DataIO::RawData raw;
            if ( US_DataIO::readRawData( runDir() + file, raw ) != US_DataIO::OK )
            {
               return false;
            }
            data << raw;
            paths << runDir() + file;
         }
         return loaded.load_auc( data, paths );
      }

      QString descriptionIn( const QString& file )
      {
         US_DataIO::RawData raw;
         return US_DataIO::readRawData( runDir() + file, raw ) == US_DataIO::OK ? raw.description : QString( "unreadable" );
      }
};

TEST_F( XpnExportLoadedAucTest, WritesTheTripleAndATimeStateFromTheScans )
{
   loadOneTriple();

   // One .auc file plus the .tmst file and its .xml definitions.
   EXPECT_EQ( xpn.export_auc( data ), 3 );

   EXPECT_TRUE( xpn.export_errors().isEmpty() );
   EXPECT_TRUE( QFile::exists( runDir() + "xpn-run.RI.1.A.280.auc" ) );
   EXPECT_TRUE( QFile::exists( runDir() + "xpn-run.time_state.xml" ) );
}

TEST_F( XpnExportLoadedAucTest, TimeStateHasOneRecordPerScan )
{
   loadOneTriple();
   ASSERT_EQ( xpn.export_auc( data ), 3 );

   US_TimeState reader;
   ASSERT_EQ( reader.open_read_data( runDir() + "xpn-run.time_state.tmst" ), 0 );
   ASSERT_EQ( reader.time_count(), 3 );
   for ( int ii = 0; ii < 3; ii++ )
   {
      SCOPED_TRACE( ii );
      ASSERT_EQ( reader.read_record(), 0 );
      EXPECT_EQ( reader.time_ivalue( "Time" ), 600 * ( ii + 1 ) );
      EXPECT_DOUBLE_EQ( reader.time_dvalue( "RawSpeed" ), 45000.0 );
      EXPECT_EQ( reader.time_ivalue( "SetSpeed" ), 45000 );
      EXPECT_EQ( reader.time_ivalue( "Step" ), 1 );
      EXPECT_EQ( reader.time_ivalue( "Scan" ), ii + 1 );
   }
   EXPECT_EQ( reader.close_read_data(), 0 );
}

TEST_F( XpnExportLoadedAucTest, AutomatedExportWritesTheSameFiles )
{
   loadOneTriple();

   bool tmstampOK = false;
   EXPECT_EQ( xpn.export_auc_auto( data, tmstampOK ), 3 );

   EXPECT_TRUE( QFile::exists( runDir() + "xpn-run.RI.1.A.280.auc" ) );
   EXPECT_TRUE( QFile::exists( runDir() + "xpn-run.time_state.tmst" ) );
}

// A load from files after a database build names the exported files from
// the loaded triples, not from the nodes of the run built before.
TEST_F( XpnExportLoadedAucTest, ExportAfterADatabaseBuildNamesFilesFromTheLoadedTriples )
{
   absorbanceRows( xpn ) << absorbanceRow( 2, "A", 280, 1, 1, 300, 45000.0 );
   xpn.set_run_values( "xpn-run", "RI" );
   QVector<US_DataIO::RawData> built;
   ASSERT_EQ( xpn.build_rawData( built ), 1 );

   US_DataIO::RawData raw      = aucData( 4, 'B', 230.0, 1, "loaded" );
   const double       w        = 45000.0 * M_PI / 30.0;
   raw.scanData[0].rpm         = 45000.0;
   raw.scanData[0].temperature = 20.0;
   raw.scanData[0].omega2t     = w * w * raw.scanData[0].seconds;
   data << raw;
   xpn.load_auc( data, QStringList( "/data/imports/xpn-run/xpn-run.RI.4.B.230.auc" ) );

   ASSERT_GE( xpn.export_auc( data ), 1 );

   EXPECT_TRUE( QFile::exists( runDir() + "xpn-run.RI.4.B.230.auc" ) );
   EXPECT_FALSE( QFile::exists( runDir() + "xpn-run.RI.2.A.280.auc" ) );
}

// Files of different data types can hold the same cell, channel and
// wavelength.  Each keeps its own type in its name, and none replaces another.
TEST_F( XpnExportLoadedAucTest, EachFileIsNamedByItsOwnDataType )
{
   US_DataIO::RawData intensity = aucData( 1, 'A', 280.0, 1, "intensity" );
   US_DataIO::RawData fringes   = aucData( 1, 'A', 280.0, 1, "fringes" );
   memcpy( fringes.type, "IP", 2 );
   const QStringList names{ "xpn-run.IP.1.A.280.auc", "xpn-run.RI.1.A.280.auc" };
   data << fringes << intensity;
   ASSERT_TRUE( xpn.load_auc( data, { "/data/imports/xpn-run/" + names[0], "/data/imports/xpn-run/" + names[1] } ) );

   bool tmstampOK = false;
   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "automated" : "by hand" );
      QDir( runDir() ).removeRecursively();
      EXPECT_EQ( automated ? xpn.export_auc_auto( data, tmstampOK ) : xpn.export_auc( data ), 4 );

      EXPECT_EQ( QDir( runDir() ).entryList( { "*.auc" }, QDir::Files, QDir::Name ), names );
      US_DataIO::RawData reread;
      ASSERT_EQ( US_DataIO::readRawData( runDir() + names[0], reread ), US_DataIO::OK );
      EXPECT_EQ( reread.description, QString( "fringes" ) );
      ASSERT_EQ( US_DataIO::readRawData( runDir() + names[1], reread ), US_DataIO::OK );
      EXPECT_EQ( reread.description, QString( "intensity" ) );
   }
}

// Two wavelengths that round to 280 nm are saved as "280" and "280b"
TEST_F( XpnExportLoadedAucTest, AWavelengthSuffixInTheFileNameIsKept )
{
   const QStringList names{ "xpn-run.RI.1.A.280.auc", "xpn-run.RI.1.A.280b.auc" };
   data << aucData( 1, 'A', 279.8, 1, "first" ) << aucData( 1, 'A', 280.2, 1, "second" );
   ASSERT_TRUE( xpn.load_auc( data, { "/data/imports/xpn-run/" + names[0], "/data/imports/xpn-run/" + names[1] } ) );

   EXPECT_EQ( xpn.export_auc( data ), 4 );

   EXPECT_EQ( QDir( runDir() ).entryList( { "*.auc" }, QDir::Files, QDir::Name ), names );
}

TEST_F( XpnExportLoadedAucTest, AFileNameWithoutATripleIsReplacedByTheDatas )
{
   data << aucData( 2, 'B', 260.0, 1, "first" );
   ASSERT_TRUE( xpn.load_auc( data, QStringList( "/data/imports/xpn-run/copy.auc" ) ) );

   EXPECT_EQ( xpn.export_auc( data ), 3 );

   EXPECT_TRUE( QFile::exists( runDir() + "xpn-run.RI.2.B.260.auc" ) );
}

TEST_F( XpnExportLoadedAucTest, NoDataWritesNothing )
{
   bool tmstampOK = false;
   EXPECT_EQ( xpn.export_auc( data ), 0 );
   EXPECT_EQ( xpn.export_auc_auto( data, tmstampOK ), 0 );
}

// The time state of the run's first export has a record for every second,
// which the scans of the loaded files cannot restore.
TEST_F( XpnExportLoadedAucTest, AnExistingTimeStateIsKept )
{
   loadOneTriple( runDir() );
   ASSERT_TRUE( QDir().mkpath( runDir() ) );
   const QStringList kept{ runDir() + "xpn-run.time_state.tmst", runDir() + "xpn-run.time_state.xml" };
   for ( const QString& path : kept )
   {
      QFile file( path );
      ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
      ASSERT_EQ( file.write( "every second" ), 12 );
   }

   // Only the .auc file is written and counted
   bool tmstampOK = false;
   EXPECT_EQ( xpn.export_auc( data ), 1 );
   EXPECT_EQ( xpn.export_auc_auto( data, tmstampOK ), 1 );

   for ( const QString& path : kept )
   {
      QFile file( path );
      ASSERT_TRUE( file.open( QIODevice::ReadOnly ) );
      EXPECT_EQ( file.readAll(), QByteArray( "every second" ) ) << qPrintable( path );
   }
}

// Exported under a new run ID, the run keeps the time state it was loaded with.
TEST_F( XpnExportLoadedAucTest, AChangedRunIdCopiesTheLoadedTimeState )
{
   loadOneTriple();
   const QString loaded = caseWorkRoot() + "/source/xpn-run/";
   ASSERT_TRUE( QDir().mkpath( loaded ) );
   ASSERT_TRUE( xpn.load_auc( data, QStringList( loaded + "xpn-run.RI.1.A.280.auc" ) ) );
   for ( const QString& type : { QString( "tmst" ), QString( "xml" ) } )
   {
      QFile file( loaded + "xpn-run.time_state." + type );
      ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
      ASSERT_GT( file.write( "loaded " + type.toLatin1() ), 0 );
   }

   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      const QString runID     = automated ? "renamed-auto" : "renamed";
      bool          tmstampOK = false;
      xpn.set_run_values( runID, "RI" );

      // The .auc file and both time state files are written and counted
      EXPECT_EQ( automated ? xpn.export_auc_auto( data, tmstampOK ) : xpn.export_auc( data ), 3 );

      const QString base = US_Settings::importDir() + "/" + runID + "/" + runID;
      EXPECT_TRUE( QFile::exists( base + ".RI.1.A.280.auc" ) );
      for ( const QString& type : { QString( "tmst" ), QString( "xml" ) } )
      {
         QFile file( base + ".time_state." + type );
         ASSERT_TRUE( file.open( QIODevice::ReadOnly ) ) << qPrintable( file.fileName() );
         EXPECT_EQ( file.readAll(), "loaded " + type.toLatin1() );
      }
   }
}

// A time state already in the folder of the new run ID describes another run.
TEST_F( XpnExportLoadedAucTest, AChangedRunIdReplacesTheTimeStateOfAnotherRun )
{
   const QString loaded = caseWorkRoot() + "/source/xpn-run/";
   loadOneTriple( loaded );
   ASSERT_NO_FATAL_FAILURE( writeTimeState( loaded, "xpn-run", "loaded" ) );

   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      const QString runID = automated ? "other-auto" : "other";
      const QString dir   = US_Settings::importDir() + "/" + runID + "/";
      ASSERT_NO_FATAL_FAILURE( writeTimeState( dir, runID, "another run" ) );
      xpn.set_run_values( runID, "RI" );

      // The .auc file and both copied time state files are counted
      EXPECT_EQ( exportWith( automated ), 3 );

      EXPECT_EQ( timeStateText( dir, runID, "tmst" ), QByteArray( "loaded tmst" ) );
      EXPECT_EQ( timeStateText( dir, runID, "xml" ), QByteArray( "loaded xml" ) );
   }
}

// Without a loaded time state to copy, the scans replace the other run's.
TEST_F( XpnExportLoadedAucTest, AnotherRunsTimeStateIsReplacedFromTheScansWhenNoneWasLoaded )
{
   loadOneTriple( caseWorkRoot() + "/source/xpn-run/" );

   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      const QString runID = automated ? "other-auto" : "other";
      const QString dir   = US_Settings::importDir() + "/" + runID + "/";
      ASSERT_NO_FATAL_FAILURE( writeTimeState( dir, runID, "another run" ) );
      xpn.set_run_values( runID, "RI" );

      EXPECT_EQ( exportWith( automated ), 3 );

      US_TimeState reader;
      ASSERT_EQ( reader.open_read_data( dir + runID + ".time_state.tmst" ), 0 );
      EXPECT_EQ( reader.time_count(), 3 );
      EXPECT_EQ( reader.close_read_data(), 0 );
   }
}

// When the definitions cannot be copied, the copied time state is removed
// and the scans give the time state instead.
TEST_F( XpnExportLoadedAucTest, ATimeStateCopiedWithoutItsDefinitionsIsNotKept )
{
   const QString loaded = caseWorkRoot() + "/source/xpn-run/";
   loadOneTriple( loaded );
   ASSERT_NO_FATAL_FAILURE( writeTimeState( loaded, "xpn-run", "loaded" ) );
   ASSERT_TRUE( QFile::remove( loaded + "xpn-run.time_state.xml" ) );

   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      const QString runID = automated ? "renamed-auto" : "renamed";
      const QString dir   = US_Settings::importDir() + "/" + runID + "/";
      xpn.set_run_values( runID, "RI" );

      EXPECT_EQ( exportWith( automated ), 3 );

      US_TimeState reader;
      ASSERT_EQ( reader.open_read_data( dir + runID + ".time_state.tmst" ), 0 );
      EXPECT_EQ( reader.time_count(), 3 );
      EXPECT_EQ( reader.close_read_data(), 0 );
      EXPECT_NE( timeStateText( dir, runID, "xml" ), QByteArray( "unreadable" ) );
   }
}

// A file name without a triple falls back to the data's triple, which
// another loaded file can already have.
TEST_F( XpnExportLoadedAucTest, ASecondDatasetWithTheSameFileNameIsRefused )
{
   const QString name = "xpn-run.RI.1.A.280.auc";
   data << aucData( 1, 'A', 280.0, 1, "original" ) << aucData( 1, 'A', 280.0, 1, "backup" );
   ASSERT_TRUE( xpn.load_auc( data, { "/data/imports/xpn-run/" + name, "/data/imports/xpn-run/xpn-run.RI.1.A.280_old.auc" } ) );

   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      QDir( runDir() ).removeRecursively();

      // One .auc file and the two time state files
      EXPECT_EQ( exportWith( automated ), 3 );

      const QStringList errors = xpn.export_errors();
      ASSERT_EQ( errors.size(), 1 );
      EXPECT_TRUE( errors[0].startsWith( name + ": " ) ) << qPrintable( errors[0] );
      EXPECT_TRUE( errors[0].contains( "xpn-run.RI.1.A.280_old.auc" ) ) << qPrintable( errors[0] );
      US_DataIO::RawData reread;
      ASSERT_EQ( US_DataIO::readRawData( runDir() + name, reread ), US_DataIO::OK );
      EXPECT_EQ( reread.description, QString( "original" ) );
   }
}

// A copy made by the operating system sorts before the file it was made
// from.  Its name gives no triple, so it falls back to the original's name.
TEST_F( XpnExportLoadedAucTest, ACopySortingBeforeTheOriginalDoesNotReplaceIt )
{
   const QString original = "xpn-run.RI.1.A.280.auc";
   for ( const QString& copy : { QString( "xpn-run.RI.1.A.280 copy.auc" ),
                                 QString( "xpn-run.RI.1.A.280 - Copy.auc" ),
                                 QString( "xpn-run.RI.1.A.280-old.auc" ),
                                 QString( "xpn-run.RI.1.A.280(1).auc" ) } )
   {
      for ( const bool automated : { false, true } )
      {
         SCOPED_TRACE( qPrintable( copy + ( automated ? ", export_auc_auto" : ", export_auc" ) ) );
         QDir( runDir() ).removeRecursively();
         ASSERT_TRUE( QDir().mkpath( runDir() ) );
         ASSERT_EQ( writeAuc( runDir() + original, aucData( 1, 'A', 280.0, 3, "original" ) ), US_DataIO::OK );
         ASSERT_EQ( writeAuc( runDir() + copy, aucData( 1, 'A', 280.0, 2, "backup" ) ), US_DataIO::OK );

         // Every .auc file of the folder, sorted by name, as the viewer loads them
         const QStringList files = QDir( runDir() ).entryList( { "*.auc" }, QDir::Files, QDir::Name );
         ASSERT_EQ( files, QStringList( { copy, original } ) );
         QStringList paths;
         data.clear();
         for ( const QString& file : files )
         {
            US_DataIO::RawData raw;
            ASSERT_EQ( US_DataIO::readRawData( runDir() + file, raw ), US_DataIO::OK );
            data << raw;
            paths << runDir() + file;
         }
         US_XpnData loaded;
         ASSERT_TRUE( loaded.load_auc( data, paths ) );
         bool tmstampOK = false;

         // The original's .auc file and the two time state files
         EXPECT_EQ( automated ? loaded.export_auc_auto( data, tmstampOK ) : loaded.export_auc( data ), 3 );

         const QStringList errors = loaded.export_errors();
         ASSERT_EQ( errors.size(), 1 );
         EXPECT_TRUE( errors[0].startsWith( original + ": " ) ) << qPrintable( errors[0] );
         EXPECT_TRUE( errors[0].contains( copy ) ) << qPrintable( errors[0] );
         US_DataIO::RawData reread;
         ASSERT_EQ( US_DataIO::readRawData( runDir() + original, reread ), US_DataIO::OK );
         EXPECT_EQ( reread.description, QString( "original" ) );
         EXPECT_EQ( reread.scanCount(), 3 );
         ASSERT_EQ( US_DataIO::readRawData( runDir() + copy, reread ), US_DataIO::OK );
         EXPECT_EQ( reread.description, QString( "backup" ) );
      }
   }
}

// Under a new run ID the name still belongs to the file it was loaded from.
TEST_F( XpnExportLoadedAucTest, ACopySortingFirstIsRefusedUnderANewRunIdToo )
{
   const QString loaded = caseWorkRoot() + "/source/xpn-run/";
   data << aucData( 1, 'A', 280.0, 1, "backup" ) << aucData( 1, 'A', 280.0, 1, "original" );
   ASSERT_TRUE( xpn.load_auc( data, { loaded + "xpn-run.RI.1.A.280 copy.auc", loaded + "xpn-run.RI.1.A.280.auc" } ) );
   xpn.set_run_values( "renamed", "RI" );

   EXPECT_EQ( xpn.export_auc( data ), 3 );

   EXPECT_EQ( xpn.export_errors().size(), 1 );
   US_DataIO::RawData reread;
   ASSERT_EQ( US_DataIO::readRawData( US_Settings::importDir() + "/renamed/renamed.RI.1.A.280.auc", reread ), US_DataIO::OK );
   EXPECT_EQ( reread.description, QString( "original" ) );
}

// Two files whose names give no triple share a name neither was loaded from.
TEST_F( XpnExportLoadedAucTest, DatasetsThatShareANameNoneWasLoadedFromAreNotWritten )
{
   const QString name = "xpn-run.RI.1.A.280.auc";
   data << aucData( 1, 'A', 280.0, 1, "first" ) << aucData( 1, 'A', 280.0, 1, "second" ) << aucData( 2, 'B', 260.0, 1, "third" );
   ASSERT_TRUE( xpn.load_auc( data, { runDir() + "copy.auc", runDir() + "old.auc", runDir() + "xpn-run.RI.2.B.260.auc" } ) );

   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      QDir( runDir() ).removeRecursively();
      ASSERT_TRUE( QDir().mkpath( runDir() ) );
      // A file of that name that was not loaded
      ASSERT_EQ( writeAuc( runDir() + name, aucData( 1, 'A', 280.0, 1, "present" ) ), US_DataIO::OK );

      exportWith( automated );

      const QStringList errors = xpn.export_errors();
      ASSERT_EQ( errors.size(), 2 );
      EXPECT_TRUE( errors[0].startsWith( name + ": " ) && errors[0].contains( "copy.auc" ) ) << qPrintable( errors[0] );
      EXPECT_TRUE( errors[1].startsWith( name + ": " ) && errors[1].contains( "old.auc" ) ) << qPrintable( errors[1] );
      US_DataIO::RawData reread;
      ASSERT_EQ( US_DataIO::readRawData( runDir() + name, reread ), US_DataIO::OK );
      EXPECT_EQ( reread.description, QString( "present" ) );
      // The dataset with a name of its own is written
      ASSERT_EQ( US_DataIO::readRawData( runDir() + "xpn-run.RI.2.B.260.auc", reread ), US_DataIO::OK );
      EXPECT_EQ( reread.description, QString( "third" ) );
   }
}

// Data built from a database run have no file to own a name.
TEST_F( XpnExportLoadedAucTest, BuiltDatasetsWithTheSameTripleAreNotWritten )
{
   for ( const bool nodes : { true, false } )
   {
      for ( const bool automated : { false, true } )
      {
         SCOPED_TRACE(
            QString( "%1, %2" ).arg( nodes ? "nodes" : "no nodes", automated ? "export_auc_auto" : "export_auc" ).toStdString() );
         QDir( runDir() ).removeRecursively();
         US_XpnData built;
         built.set_run_values( "xpn-run", "RI" );
         if ( nodes )
         {
            built.*memberOf( TripleNodes() ) = QStringList{ "1.A.280", "1.A.280", "2.B.260" };
         }
         data.clear();
         data << aucData( 1, 'A', 280.0, 1, "first" ) << aucData( 1, 'A', 280.0, 1, "second" )
              << aucData( 2, 'B', 260.0, 1, "third" );
         bool tmstampOK = false;

         automated ? built.export_auc_auto( data, tmstampOK ) : built.export_auc( data );

         const QStringList errors = built.export_errors();
         ASSERT_EQ( errors.size(), 2 );
         EXPECT_TRUE( errors[0].startsWith( "xpn-run.RI.1.A.280.auc: " ) ) << qPrintable( errors[0] );
         EXPECT_TRUE( errors[1].startsWith( "xpn-run.RI.1.A.280.auc: " ) ) << qPrintable( errors[1] );
         EXPECT_EQ( QDir( runDir() ).entryList( { "*.auc" }, QDir::Files ), QStringList( "xpn-run.RI.2.B.260.auc" ) );
      }
   }
}

// A file whose data type differs from the type in its name is exported under
// another name, which leaves its own name to a copy without a triple.
TEST_F( XpnExportLoadedAucTest, ALoadedFileExportedUnderAnotherNameIsNotReplacedByACopy )
{
   const QString original = "xpn-run.RI.1.A.280.auc";
   const QString copy     = "xpn-run.RI.1.A.280 copy.auc";
   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      QDir( runDir() ).removeRecursively();
      ASSERT_TRUE( QDir().mkpath( runDir() ) );
      US_DataIO::RawData fringes = aucData( 1, 'A', 280.0, 3, "fringes" );
      memcpy( fringes.type, "IP", 2 );
      ASSERT_EQ( writeAuc( runDir() + original, fringes ), US_DataIO::OK );
      ASSERT_EQ( writeAuc( runDir() + copy, aucData( 1, 'A', 280.0, 2, "backup" ) ), US_DataIO::OK );
      US_XpnData loaded;
      ASSERT_TRUE( loadRunFolder( loaded ) );
      bool tmstampOK = false;

      // The .auc file under the name of its own type and the two time state files
      EXPECT_EQ( automated ? loaded.export_auc_auto( data, tmstampOK ) : loaded.export_auc( data ), 3 );

      const QStringList errors = loaded.export_errors();
      ASSERT_EQ( errors.size(), 1 );
      EXPECT_TRUE( errors[0].startsWith( original + ": " + copy + " " ) ) << qPrintable( errors[0] );
      EXPECT_TRUE( errors[0].endsWith( "the loaded file " + original ) ) << qPrintable( errors[0] );
      EXPECT_EQ( descriptionIn( original ), QString( "fringes" ) );
      EXPECT_EQ( descriptionIn( copy ), QString( "backup" ) );
      EXPECT_EQ( descriptionIn( "xpn-run.IP.1.A.280.auc" ), QString( "fringes" ) );
   }
}

// Each of two files holds the data type the other is named after.
TEST_F( XpnExportLoadedAucTest, LoadedFilesNamedAfterEachOthersDataTypeAreNotSwapped )
{
   const QStringList files{ "xpn-run.IP.1.A.280.auc", "xpn-run.RI.1.A.280.auc" };
   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      QDir( runDir() ).removeRecursively();
      ASSERT_TRUE( QDir().mkpath( runDir() ) );
      US_DataIO::RawData fringes = aucData( 1, 'A', 280.0, 1, "fringes" );
      memcpy( fringes.type, "IP", 2 );
      ASSERT_EQ( writeAuc( runDir() + files[0], aucData( 1, 'A', 280.0, 1, "intensity" ) ), US_DataIO::OK );
      ASSERT_EQ( writeAuc( runDir() + files[1], fringes ), US_DataIO::OK );
      US_XpnData loaded;
      ASSERT_TRUE( loadRunFolder( loaded ) );
      bool tmstampOK = false;

      EXPECT_EQ( automated ? loaded.export_auc_auto( data, tmstampOK ) : loaded.export_auc( data ), 0 );

      const QStringList errors = loaded.export_errors();
      ASSERT_EQ( errors.size(), 2 );
      EXPECT_TRUE( errors[0].startsWith( files[1] + ": " + files[0] + " " ) ) << qPrintable( errors[0] );
      EXPECT_TRUE( errors[1].startsWith( files[0] + ": " + files[1] + " " ) ) << qPrintable( errors[1] );
      EXPECT_EQ( descriptionIn( files[0] ), QString( "intensity" ) );
      EXPECT_EQ( descriptionIn( files[1] ), QString( "fringes" ) );
   }
}

// A lowercase channel in the data gives a name that is the same file as the
// original's where the file system does not tell case apart.
TEST_F( XpnExportLoadedAucTest, ANameDifferingOnlyInCaseFromALoadedFileIsRefused )
{
   const QString original = "xpn-run.RI.1.A.280.auc";
   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      QDir( runDir() ).removeRecursively();
      ASSERT_TRUE( QDir().mkpath( runDir() ) );
      ASSERT_EQ( writeAuc( runDir() + original, aucData( 1, 'A', 280.0, 3, "original" ) ), US_DataIO::OK );
      ASSERT_EQ( writeAuc( runDir() + "zzz.auc", aucData( 1, 'a', 280.0, 2, "lowercase" ) ), US_DataIO::OK );
      US_XpnData loaded;
      ASSERT_TRUE( loadRunFolder( loaded ) );
      bool tmstampOK = false;

      EXPECT_EQ( automated ? loaded.export_auc_auto( data, tmstampOK ) : loaded.export_auc( data ), 3 );

      const QStringList errors = loaded.export_errors();
      ASSERT_EQ( errors.size(), 1 );
      EXPECT_TRUE( errors[0].startsWith( "xpn-run.RI.1.a.280.auc: zzz.auc " ) ) << qPrintable( errors[0] );
      EXPECT_TRUE( errors[0].endsWith( "the loaded file " + original ) ) << qPrintable( errors[0] );
      EXPECT_EQ( descriptionIn( original ), QString( "original" ) );
      EXPECT_EQ( QDir( runDir() ).entryList( { "*.auc" }, QDir::Files, QDir::Name ), QStringList( { original, "zzz.auc" } ) );
   }
}

// On every platform, so that the files of a run folder can be copied to any.
TEST_F( XpnExportLoadedAucTest, BuiltDatasetsWhoseNamesDifferOnlyInCaseAreNotWritten )
{
   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      QDir( runDir() ).removeRecursively();
      US_XpnData built;
      built.set_run_values( "xpn-run", "RI" );
      data.clear();
      data << aucData( 1, 'A', 280.0, 1, "upper" ) << aucData( 1, 'a', 280.0, 1, "lower" ) << aucData( 2, 'B', 260.0, 1, "third" );
      bool tmstampOK = false;

      automated ? built.export_auc_auto( data, tmstampOK ) : built.export_auc( data );

      const QStringList errors = built.export_errors();
      ASSERT_EQ( errors.size(), 2 );
      EXPECT_TRUE( errors[0].startsWith( "xpn-run.RI.1.A.280.auc: " ) && errors[0].contains( "upper and lower case" ) )
         << qPrintable( errors[0] );
      EXPECT_TRUE( errors[1].startsWith( "xpn-run.RI.1.a.280.auc: " ) && errors[1].contains( "upper and lower case" ) )
         << qPrintable( errors[1] );
      EXPECT_EQ( QDir( runDir() ).entryList( { "*.auc" }, QDir::Files ), QStringList( "xpn-run.RI.2.B.260.auc" ) );
   }
}

// Two such files can be in one folder only where the file system tells case apart.
TEST_F( XpnExportLoadedAucTest, LoadedFilesWhoseNamesDifferOnlyInCaseAreNotWritten )
{
   const QString loaded = caseWorkRoot() + "/source/xpn-run/";
   data << aucData( 1, 'A', 280.0, 1, "first" ) << aucData( 1, 'A', 280.0, 1, "second" ) << aucData( 2, 'B', 260.0, 1, "third" );
   ASSERT_TRUE( xpn.load_auc(
      data, { loaded + "XPN-RUN.RI.1.A.280.AUC", loaded + "xpn-run.RI.1.A.280.auc", loaded + "xpn-run.RI.2.B.260.auc" } ) );

   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      QDir( runDir() ).removeRecursively();

      exportWith( automated );

      const QStringList errors = xpn.export_errors();
      ASSERT_EQ( errors.size(), 2 );
      EXPECT_TRUE( errors[0].startsWith( "xpn-run.RI.1.A.280.auc: XPN-RUN.RI.1.A.280.AUC " ) ) << qPrintable( errors[0] );
      EXPECT_TRUE( errors[0].contains( "the loaded file xpn-run.RI.1.A.280.auc has the same name in another case" ) )
         << qPrintable( errors[0] );
      EXPECT_TRUE( errors[1].contains( "the loaded file XPN-RUN.RI.1.A.280.AUC has the same name in another case" ) )
         << qPrintable( errors[1] );
      EXPECT_EQ( QDir( runDir() ).entryList( { "*.auc" }, QDir::Files ), QStringList( "xpn-run.RI.2.B.260.auc" ) );
   }
}

// Triples built after a load have no file to own a name, although the file
// names of the load are still held.
TEST_F( XpnExportLoadedAucTest, BuiltTriplesOfOneNodeAfterALoadOfAsManyFilesAreNotWritten )
{
   data << aucData( 1, 'A', 280.0, 1, "first" ) << aucData( 2, 'B', 260.0, 1, "second" );
   ASSERT_TRUE( xpn.load_auc( data, { runDir() + "xpn-run.RI.1.A.280.auc", runDir() + "xpn-run.RI.2.B.260.auc" } ) );
   xpn.*memberOf( TripleNodes() ) = QStringList{ "1.A.280", "1.A.280" };

   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      QDir( runDir() ).removeRecursively();

      EXPECT_EQ( exportWith( automated ), 0 );

      const QStringList errors = xpn.export_errors();
      ASSERT_EQ( errors.size(), 2 );
      EXPECT_EQ( errors[0], QString( "xpn-run.RI.1.A.280.auc: more than one dataset has this file name" ) );
      EXPECT_EQ( errors[1], errors[0] );
      EXPECT_FALSE( QFile::exists( runDir() + "xpn-run.RI.1.A.280.auc" ) );
   }
}

// A run folder is made for the files written into it.
TEST_F( XpnExportLoadedAucTest, NoRunFolderIsMadeWhenEveryDatasetIsRefused )
{
   data << aucData( 1, 'A', 280.0, 1, "first" ) << aucData( 1, 'A', 280.0, 1, "second" );
   ASSERT_TRUE( xpn.load_auc( data, { runDir() + "copy.auc", runDir() + "old.auc" } ) );

   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      const QString runID = automated ? "fresh-auto" : "fresh";
      xpn.set_run_values( runID, "RI" );

      EXPECT_EQ( exportWith( automated ), 0 );

      EXPECT_EQ( xpn.export_errors().size(), 2 );
      EXPECT_FALSE( QDir( US_Settings::importDir() + "/" + runID ).exists() );
   }
}

// A dataset with one radius is refused by the writer.
TEST_F( XpnExportLoadedAucTest, NoRunFolderIsLeftWhenTheWriterRefusesEveryDataset )
{
   loadOneTriple( caseWorkRoot() + "/source/xpn-run/" );
   data[0].xvalues = QVector<double>{ 6.0 };

   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      const QString runID = automated ? "fresh-auto" : "fresh";
      xpn.set_run_values( runID, "RI" );

      EXPECT_EQ( exportWith( automated ), 0 );

      EXPECT_EQ( xpn.export_errors().size(), 1 );
      EXPECT_FALSE( QDir( US_Settings::importDir() + "/" + runID ).exists() );
   }
}

// The automated export reports an export without files by its count and its
// errors; the flag of the zero start check is left as it was given.
TEST_F( XpnExportLoadedAucTest, AnAutomatedExportWithoutFilesReturnsZeroAndItsErrors )
{
   US_XpnData built;
   built.set_run_values( "xpn-run", "RI" );
   built.*memberOf( TripleNodes() ) = QStringList{ "1.A.280", "1.A.280" };
   data << aucData( 1, 'A', 280.0, 1, "first" ) << aucData( 1, 'A', 280.0, 1, "second" );

   for ( const bool given : { true, false } )
   {
      bool tmstampOK = given;

      EXPECT_EQ( built.export_auc_auto( data, tmstampOK ), 0 );

      EXPECT_EQ( built.export_errors().size(), 2 );
      EXPECT_EQ( tmstampOK, given );
   }
}

// A dataset with one radius is refused by the writer.
TEST_F( XpnExportLoadedAucTest, WithoutAWrittenAucFileTheTimeStateOfAnotherRunIsLeftAlone )
{
   const QString loaded = caseWorkRoot() + "/source/xpn-run/";
   loadOneTriple( loaded );
   ASSERT_NO_FATAL_FAILURE( writeTimeState( loaded, "xpn-run", "loaded" ) );
   data[0].xvalues = QVector<double>{ 6.0 };

   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      const QString runID = automated ? "other-auto" : "other";
      const QString dir   = US_Settings::importDir() + "/" + runID + "/";
      ASSERT_NO_FATAL_FAILURE( writeTimeState( dir, runID, "another run" ) );
      xpn.set_run_values( runID, "RI" );

      EXPECT_EQ( exportWith( automated ), 0 );

      EXPECT_EQ( xpn.export_errors().size(), 1 );
      EXPECT_EQ( timeStateText( dir, runID, "tmst" ), QByteArray( "another run tmst" ) );
      EXPECT_EQ( timeStateText( dir, runID, "xml" ), QByteArray( "another run xml" ) );
   }
}

// Without a loaded time state the scans would give one, also to a folder
// that received no .auc file.
TEST_F( XpnExportLoadedAucTest, WithoutAWrittenAucFileNoTimeStateIsWritten )
{
   loadOneTriple( caseWorkRoot() + "/source/xpn-run/" );
   data[0].xvalues = QVector<double>{ 6.0 };

   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      const QString runID = automated ? "other-auto" : "other";
      xpn.set_run_values( runID, "RI" );

      EXPECT_EQ( exportWith( automated ), 0 );

      EXPECT_EQ( xpn.export_errors().size(), 1 );
      EXPECT_FALSE( QFile::exists( US_Settings::importDir() + "/" + runID + "/" + runID + ".time_state.tmst" ) );
   }
}

// A connection attempt reads no run, so the loaded files stay what is exported.
TEST_F( XpnExportLoadedAucTest, AFailedConnectionAfterALoadKeepsTheLoadedTimeState )
{
   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      data.clear();
      loadOneTriple( runDir() );
      ASSERT_NO_FATAL_FAILURE( writeTimeState( runDir(), "xpn-run", "every second" ) );
      ASSERT_FALSE( xpn.connect_data( "127.0.0.1", 1, "nodb", "nouser", "nopw" ) );

      // Only the .auc file is written and counted
      EXPECT_EQ( exportWith( automated ), 1 );

      EXPECT_EQ( timeStateText( runDir(), "xpn-run", "tmst" ), QByteArray( "every second tmst" ) );
   }
}

// A run picked after the load can leave its System Status rows and no scans.
TEST_F( XpnExportLoadedAucTest, StatusRowsOfAnotherRunDoNotReplaceTheLoadedTimeState )
{
   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      data.clear();
      loadOneTriple( runDir() );
      ASSERT_NO_FATAL_FAILURE( writeTimeState( runDir(), "xpn-run", "every second" ) );
      QVector<US_XpnData::tbSyData>& rows = xpn.*memberOf( SystemStatusTable() );
      for ( int ii = 0; ii < 30; ii++ )
      {
         US_XpnData::tbSyData row;
         row.runId    = 99;
         row.exptime  = 100 * ii;
         row.stageNum = 1;
         row.tempera  = 4.0;
         row.speed    = ii == 0 ? 0.0 : 3000.0;
         row.omgSqT   = 1.0e5 * row.exptime;
         rows << row;
      }

      EXPECT_EQ( exportWith( automated ), 1 );

      EXPECT_EQ( timeStateText( runDir(), "xpn-run", "tmst" ), QByteArray( "every second tmst" ) );
   }
}

// The folder of files loaded earlier says nothing about a run built later.
TEST_F( XpnExportLoadedAucTest, ARunBuiltAfterALoadDoesNotTakeTheLoadedTimeState )
{
   const QString loaded = caseWorkRoot() + "/source/xpn-run/";
   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      data.clear();
      loadOneTriple( loaded );
      ASSERT_NO_FATAL_FAILURE( writeTimeState( loaded, "xpn-run", "loaded" ) );
      absorbanceRows( xpn ).clear();
      absorbanceRows( xpn ) << absorbanceRow( 2, "A", 280, 1, 1, 300, 45000.0 ) << absorbanceRow( 2, "A", 280, 1, 2, 600, 45000.0 );
      const QString runID = automated ? "built-auto" : "built";
      xpn.set_run_values( runID, "RI" );
      QVector<US_DataIO::RawData> built;
      ASSERT_EQ( xpn.build_rawData( built ), 1 );
      bool tmstampOK = false;

      EXPECT_EQ( automated ? xpn.export_auc_auto( built, tmstampOK ) : xpn.export_auc( built ), 3 );

      const QString dir = US_Settings::importDir() + "/" + runID + "/";
      EXPECT_NE( timeStateText( dir, runID, "tmst" ), QByteArray( "loaded tmst" ) );
      US_TimeState reader;
      ASSERT_EQ( reader.open_read_data( dir + runID + ".time_state.tmst" ), 0 );
      EXPECT_EQ( reader.time_count(), 2 );
      EXPECT_EQ( reader.close_read_data(), 0 );
   }
}

// A System Status reload that returns no rows, as without a database
// connection, leaves the rows already read in place.
TEST_F( XpnExportLoadedAucTest, AStatusReloadWithoutRowsKeepsTheRowsAlreadyRead )
{
   US_DataIO::RawData raw = aucData( 1, 'A', 280.0, 3, "first" );
   for ( US_DataIO::Scan& scan : raw.scanData )
   {
      scan.rpm         = 45000.0;
      scan.temperature = 20.0;
      scan.omega2t     = 2.2e7 * scan.seconds;
   }
   data << raw;
   xpn.set_run_values( "xpn-run", "RI" );

   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      // Six rows that end at 500 s, before the last scan at 1800 s
      QVector<US_XpnData::tbSyData>& rows = xpn.*memberOf( SystemStatusTable() );
      rows.clear();
      for ( int ii = 0; ii < 6; ii++ )
      {
         US_XpnData::tbSyData row;
         row.runId    = 7;
         row.exptime  = 100 * ii;
         row.stageNum = 1;
         row.tempera  = 20.0;
         row.speed    = ii == 0 ? 0.0 : 45000.0;
         row.omgSqT   = 2.2e7 * row.exptime;
         rows << row;
      }

      EXPECT_EQ( exportWith( automated ), 3 );

      EXPECT_EQ( rows.size(), 6 );
      // The rows give a record for each second, the scans only three
      US_TimeState reader;
      ASSERT_EQ( reader.open_read_data( runDir() + "xpn-run.time_state.tmst" ), 0 );
      EXPECT_GT( reader.time_count(), 3 );
      EXPECT_EQ( reader.close_read_data(), 0 );
   }
}

// System Status rows describe the database run they were read with.
TEST_F( XpnExportLoadedAucTest, ALoadOrAClearDropsTheStatusRowsOfTheRunBefore )
{
   for ( const bool load : { true, false } )
   {
      SCOPED_TRACE( load ? "load" : "clear" );
      US_XpnData::tbSyData row;
      row.runId    = 7;
      row.exptime  = 5000;
      row.stageNum = 1;
      row.tempera  = 4.0;
      row.speed    = 3000.0;
      row.omgSqT   = 1.0;
      ( xpn.*memberOf( SystemStatusTable() ) ) << row << row << row << row;
      xpn.*memberOf( TimeOffset() ) = -120;

      if ( load )
      {
         loadOneTriple();
      }
      else
      {
         xpn.clear();
      }

      EXPECT_TRUE( ( xpn.*memberOf( SystemStatusTable() ) ).isEmpty() );
      EXPECT_EQ( xpn.*memberOf( TimeOffset() ), 0 );
   }
}

// ================================================================ viewer overwrite warning

TEST( XpnOverwriteWarning, OkContinuesTheExport )
{
   EXPECT_TRUE( us_xpn_overwrite_confirmed( QMessageBox::Ok ) );
}

TEST( XpnOverwriteWarning, CancelStopsTheExport )
{
   EXPECT_FALSE( us_xpn_overwrite_confirmed( QMessageBox::Cancel ) );
}

// A closed dialog (Escape) answers with its escape button, Cancel; any other
// value, including 0, is not a confirmation.
TEST( XpnOverwriteWarning, NoOtherAnswerContinuesTheExport )
{
   EXPECT_FALSE( us_xpn_overwrite_confirmed( 0 ) );
   EXPECT_FALSE( us_xpn_overwrite_confirmed( QMessageBox::NoButton ) );
}

// ================================================================ viewer run ID

TEST( XpnExportRunId, AnEmptyRunIdIsNotGiven )
{
   EXPECT_FALSE( us_xpn_run_id_given( QString() ) );
   EXPECT_FALSE( us_xpn_run_id_given( "" ) );
   EXPECT_TRUE( us_xpn_run_id_given( "xpn-run" ) );
}

// The data keep their run ID when given an empty one, so the files of an
// export with an empty run ID would go to the folder of the run ID before.
TEST_F( XpnExportLoadedAucTest, AnEmptyRunIdLeavesTheRunIdOfTheDataInPlace )
{
   loadOneTriple();
   xpn.set_run_values( "", "RI" );

   EXPECT_EQ( xpn.export_auc( data ), 3 );

   EXPECT_TRUE( QFile::exists( runDir() + "xpn-run.RI.1.A.280.auc" ) );
}

// ================================================================ viewer file count

// A further optical system counts its datasets less those that failed,
// whether or not its export wrote or kept a time state.
TEST( XpnExportFileCount, AFurtherOpticalSystemCountsItsWrittenDatasets )
{
   EXPECT_EQ( us_xpn_auc_files( 3, 0 ), 3 );
   EXPECT_EQ( us_xpn_auc_files( 3, 1 ), 2 );
}

TEST( XpnExportFileCount, AnOpticalSystemThatWroteNothingCountsNoFiles )
{
   EXPECT_EQ( us_xpn_auc_files( 3, 3 ), 0 );
   EXPECT_EQ( us_xpn_auc_files( 0, 0 ), 0 );
}

// The count of a further optical system relies on one error for each dataset
// that was not written.
TEST_F( XpnExportLoadedAucTest, EachDatasetIsWrittenOrGivesOneError )
{
   data << aucData( 1, 'A', 280.0, 1, "first" ) << aucData( 1, 'A', 280.0, 1, "second" ) << aucData( 2, 'B', 260.0, 1, "third" )
        << aucData( 3, 'A', 260.0, 1, "fourth" );
   ASSERT_TRUE( xpn.load_auc( data,
                              { runDir() + "xpn-run.RI.1.A.280.auc",
                                runDir() + "copy.auc",
                                runDir() + "xpn-run.RI.2.B.260.auc",
                                runDir() + "xpn-run.RI.3.A.260.auc" } ) );
   data[3].xvalues = QVector<double>{ 6.0 }; // Refused by the writer

   for ( const bool automated : { false, true } )
   {
      SCOPED_TRACE( automated ? "export_auc_auto" : "export_auc" );
      QDir( runDir() ).removeRecursively();

      exportWith( automated );

      const int written = QDir( runDir() ).entryList( { "*.auc" }, QDir::Files ).count();
      EXPECT_EQ( written, 2 );
      EXPECT_EQ( us_xpn_auc_files( data.count(), xpn.export_errors().count() ), written );
   }
}

// ================================================================ counts before any data

// The object is built in memory filled with 0xA5 bytes, so a count the
// constructor does not set reads as 0xA5A5A5A5 rather than a lucky zero.
class XpnFreshObjectTest : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         std::memset( storage, 0xA5, sizeof( storage ) );
         xpn = new ( storage ) US_XpnData();
      }

      void TearDown() override
      {
         xpn->~US_XpnData();
         QtTestBase::TearDown();
      }

      alignas( US_XpnData ) unsigned char storage[sizeof( US_XpnData )];
      US_XpnData* xpn = nullptr;
};

TEST_F( XpnFreshObjectTest, ScanRowCountsStartAtZero )
{
   EXPECT_EQ( xpn->countOf( "scan_rows" ), 0 );
   EXPECT_EQ( xpn->countOf( "ascn_rows" ), 0 );
   EXPECT_EQ( xpn->countOf( "fscn_rows" ), 0 );
   EXPECT_EQ( xpn->countOf( "iscn_rows" ), 0 );
   EXPECT_EQ( xpn->countOf( "wscn_rows" ), 0 );
   EXPECT_EQ( xpn->countOf( "scan_all" ), 0 );
   EXPECT_EQ( xpn->countOf( "etim_off" ), 0 );
}

TEST_F( XpnFreshObjectTest, RunDetailsOfLoadedFilesReportZeroStatusIntervals )
{
   QVector<US_DataIO::RawData> data;
   data << aucData( 1, 'A', 280.0, 2, "first" );
   xpn->load_auc( data, QStringList( "/data/imports/xpn-run/xpn-run.RI.1.A.280.auc" ) );

   const QString details = xpn->runDetails();

   EXPECT_TRUE( details.contains( "    System Status Interval:   0\n" ) ) << qPrintable( details );
   EXPECT_TRUE( details.contains( "    Instant SysStat Interval: 0\n" ) ) << qPrintable( details );
   EXPECT_TRUE( details.contains( "    Cell/Channel Count:       1\n" ) ) << qPrintable( details );
}

// A fresh object has loaded no files; the report says so without naming a
// file range.
TEST_F( XpnFreshObjectTest, RunDetailsBeforeAnyLoadReportsNoFiles )
{
   const QString details = xpn->runDetails();

   EXPECT_FALSE( details.contains( "using files from" ) ) << qPrintable( details );
   EXPECT_TRUE( details.contains( "    AUC Files Count:          0\n" ) ) << qPrintable( details );
   EXPECT_TRUE( details.contains( "    Triples Count:            0\n" ) ) << qPrintable( details );
}

TEST_F( XpnFreshObjectTest, RunDetailsOfLoadedFilesNamesTheFirstAndLastFile )
{
   QVector<US_DataIO::RawData> data;
   data << aucData( 1, 'A', 280.0, 1, "first" ) << aucData( 1, 'A', 260.0, 1, "first" );
   xpn->load_auc( data,
                  QStringList{ "/data/imports/xpn-run/xpn-run.RI.1.A.280.auc", "/data/imports/xpn-run/xpn-run.RI.1.A.260.auc" } );

   const QString details = xpn->runDetails();

   EXPECT_TRUE( details.contains( " using files from \"xpn-run.RI.1.A.280.auc\"\n"
                                  "               to \"xpn-run.RI.1.A.260.auc\".\n" ) )
      << qPrintable( details );
}
