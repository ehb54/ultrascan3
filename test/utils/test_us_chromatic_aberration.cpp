//! \file test_us_chromatic_aberration.cpp
#include "us_chromatic_aberration.h"
#include <gtest/gtest.h>

namespace
{
QStringList calibration()
{
   QStringList lines;
   for ( int nm = 190; nm <= 800; ++nm )
   {
      lines << QString::number( nm ) + ",0";
   }
   lines[0]   = "\"190\",\"0.001\"";
   lines[59]  = "249 0.002";
   lines[610] = "800,-0.003";
   return lines;
}

US_DataIO::RawData scanAt( double wavelength )
{
   US_DataIO::RawData data{};
   data.type[0] = 'R';
   data.type[1] = 'I';
   data.xvalues = { 6.0, 6.500003 };
   US_DataIO::Scan scan{};
   scan.wavelength = wavelength;
   data.scanData << scan;
   return data;
}
}

TEST( ChromaticAberration, UsesOnlyMatchingValueIncludingEndpointsAndExactZero )
{
   US_ChromaticAberration profile;
   QString                error, stored;
   ASSERT_TRUE( profile.loadFile( "# nm,cm\r\n\n" + calibration().join( "\r\n" ), error ) );
   ASSERT_TRUE( profile.normalized( 250, stored, error ) );
   ASSERT_TRUE( profile.loadStored( stored, error ) );
   QVector<US_DataIO::RawData> data{ scanAt( 190 ), scanAt( 249 ), scanAt( 250 ), scanAt( 800 ), scanAt( 660 ) };
   data[4].type[0]                     = 'I';
   data[4].type[1]                     = 'P';
   data[4].scanData.first().wavelength = 249;
   const auto original                 = data;
   ASSERT_TRUE( profile.apply( data, error ) );
   EXPECT_NEAR( data[0].xvalues[0], 5.999, 1e-10 );
   EXPECT_NEAR( data[1].xvalues[0], 5.998, 1e-10 );
   EXPECT_EQ( data[2].xvalues, original[2].xvalues );
   EXPECT_NEAR( data[3].xvalues[0], 6.003, 1e-10 );
   EXPECT_EQ( data[4].xvalues, original[4].xvalues );
}

TEST( ChromaticAberration, InvalidReplacementPreservesProfile )
{
   QString                error, stored, after;
   US_ChromaticAberration profile;
   ASSERT_TRUE( profile.loadFile( calibration().join( "\n" ), error ) );
   ASSERT_TRUE( profile.normalized( 249, stored, error ) );
   EXPECT_TRUE( stored.contains( "(249,0)" ) );
   EXPECT_TRUE( stored.contains( "(250,-0.002)" ) );
   for ( const auto& bad : { "249 0", "251 0", "250.01 0", "250 NaN", "250 inf", "250 1e50", "250", "250 0 0" } )
   {
      auto lines = calibration();
      lines[60]  = bad;
      EXPECT_FALSE( profile.loadFile( lines.join( "\n" ), error ) );
      EXPECT_TRUE( error.contains( "250 nm" ) );
   }
   EXPECT_FALSE( profile.loadFile( QString( "190 0\n" ).repeated( 611 ), error ) );
   EXPECT_FALSE( profile.loadFile( calibration().mid( 0, 610 ).join( "\n" ), error ) );
   EXPECT_FALSE( profile.loadFile( calibration().join( "\n" ) + "\n801 0", error ) );
   EXPECT_FALSE( profile.loadStored( QString( "(190,0) " ).repeated( 611 ), error ) );
   EXPECT_FALSE( profile.loadStored( "(190,0) (191)", error ) );
   EXPECT_FALSE( profile.normalized( 249.5, after, error ) );
   ASSERT_TRUE( profile.normalized( 249, after, error ) );
   EXPECT_EQ( after, stored );
}

TEST( ChromaticAberration, InvalidTripleDoesNotPartiallyCorrectData )
{
   US_ChromaticAberration profile;
   QString                error;
   ASSERT_TRUE( profile.loadFile( calibration().join( "\n" ), error ) );
   QVector<US_DataIO::RawData> data{ scanAt( 249 ), scanAt( 801 ) };
   EXPECT_FALSE( profile.apply( data, error ) );
   EXPECT_EQ( data[0].xvalues[0], 6.0 );
   data[1].scanData.clear();
   EXPECT_FALSE( profile.apply( data, error ) );
   EXPECT_EQ( data[0].xvalues[0], 6.0 );
}

TEST( ChromaticAberration, BlankAndStarterProfilesPreserveOriginalPrecision )
{
   US_ChromaticAberration profile;
   QString                error, stored;
   for ( int nm = 190; nm <= 800; ++nm )
   {
      stored += QString( " (%1,0) " ).arg( nm );
   }
   for ( const QString& table : { stored, QString() } )
   {
      ASSERT_TRUE( profile.loadStored( table, error ) );
      EXPECT_EQ( profile.isEmpty(), table.isEmpty() );
      QVector<US_DataIO::RawData> data{ scanAt( 250 ) };
      ASSERT_TRUE( profile.apply( data, error ) );
      EXPECT_EQ( data[0].xvalues[1], 6.500003 );
   }
}

TEST( ChromaticAberration, WavelengthScansKeepTheirWavelengthAxis )
{
   US_ChromaticAberration profile;
   QString                error;
   ASSERT_TRUE( profile.loadFile( calibration().join( "\n" ), error ) );
   for ( double position : { 6000.0, 249.0 } )
   {
      auto wi    = scanAt( position );
      wi.type[0] = 'W';
      wi.xvalues = { 240.0, 250.0, 260.0 };
      QVector<US_DataIO::RawData> data{ wi, scanAt( 249 ) };
      EXPECT_TRUE( profile.apply( data, error ) );
      EXPECT_EQ( data[0].xvalues, wi.xvalues );
      EXPECT_NEAR( data[1].xvalues[0], 5.998, 1e-10 );
   }
}
