//! \file test_us_gmp_fitmen_inputs.cpp
#include "us_gmp_fitmen_inputs.h"

#include <gtest/gtest.h>

using namespace US_GmpFitmenInputsReader;

namespace
{
US_GmpFitmenModel model( const QString& description, double meniscus = 6.0, double variance = 1e-4, double bottom = 0.0 )
{
   US_GmpFitmenModel m;
   EXPECT_TRUE( describe( description, m ) ) << description.toStdString();
   m.meniscus = meniscus;
   m.variance = variance;
   m.bottom   = bottom;
   return m;
}

QString fm( const QString& time, int iteration, const QString& type = "2DSA-FM", const QString& triple = "1A260" )
{
   return QString( "demo-run.%1.ee1_a%2_%3_01234_i%4-m59%5.model" )
      .arg( triple, time, type )
      .arg( iteration, 2, 10, QChar( '0' ) )
      .arg( iteration, 3, 10, QChar( '0' ) );
}

//! The truncated-description branch of scan_dbase_auto before the fix:
//! whether a bottom lookup was queued.
bool oldTruncatedBranchQueuesBottom( const QString& description )
{
   const QString ansysID = description.section( '.', -2, -2 );
   const QString iterID  = ansysID.section( '_', -1, -1 );
   const QString fitVals = iterID.section( '-', 1, 1 );
   int           fittype = 0;
   if ( fitVals.length() > 6 )
   {
      fittype = 3;
   }
   else if ( fitVals.startsWith( "b" ) )
   {
      fittype = 2;
   }
   else if ( fitVals.startsWith( "f" ) )
   {
      fittype = 1;
   }
   return fittype != 1;
}
} // namespace

TEST( US_GmpFitmenInputs, DescribesAMeniscusModel )
{
   US_GmpFitmenModel m;
   ASSERT_TRUE( describe( "demo-run.1A260.ee1_a2612010101_2DSA-FM_01234_i03-m59100.model", m ) );
   EXPECT_EQ( m.runID, "demo-run" );
   EXPECT_EQ( m.tripleID, "1A260" );
   EXPECT_EQ( m.editLabel, "ee1" );
   EXPECT_EQ( m.anType, "2DSA-FM" );
   EXPECT_EQ( m.antime, "2612010101" );
   EXPECT_EQ( m.fitType, 1 );
   EXPECT_FALSE( m.needsBottom() );
   EXPECT_EQ( m.fitFile, "2DSA-FM.ee1.1A260.fitmen.dat" );
   EXPECT_EQ( m.iterationIndex(), 2 );
}

TEST( US_GmpFitmenInputs, DescribesBottomAndCombinedModels )
{
   US_GmpFitmenModel b, mb, it;
   ASSERT_TRUE( describe( "demo-run.1A260.ee1_a2612010101_2DSA-FB_01234_i02-b72000.model", b ) );
   EXPECT_EQ( b.fitType, 2 );
   EXPECT_EQ( b.fitFile, "2DSA-FB.ee1.1A260.fitbot.dat" );
   EXPECT_DOUBLE_EQ( bottomOf( b, "" ), 7.2 );
   ASSERT_TRUE( describe( "demo-run.1A260.ee1_a2612010101_2DSA-FMB_01234_i05-m59100b72150.model", mb ) );
   EXPECT_EQ( mb.fitType, 3 );
   // As scan_dbase_auto reads it: characters 6-10 of "m59100b72150" are not a number.
   EXPECT_DOUBLE_EQ( bottomOf( mb, "" ), 0.0 );
   EXPECT_DOUBLE_EQ( bottomOf( mb, "<model description=\"x\" bottom=\"7.3\" meniscus=\"5.9\">" ), 7.3 );
   EXPECT_FALSE( describe( "demo-run.1A260.ee1_a2612010101_2DSA-IT_01234_i01.model", it ) );
}

// ehb54/ultrascan-tickets#1421 is the desktop defect reproduced here.
TEST( US_GmpFitmenInputs, ATruncatedMeniscusOnlyDescriptionIsNotGivenABottom )
{
   const QString full = "a-run-name-long-enough-to-truncate.1A260.ee1_a2612010101_2DSA-FM_01234_i03-m59100.model";
   EXPECT_TRUE( oldTruncatedBranchQueuesBottom( full ) );
   US_GmpFitmenModel m;
   ASSERT_TRUE( describe( full, m ) );
   EXPECT_EQ( m.fitType, 1 );
   EXPECT_FALSE( m.needsBottom() );
}

TEST( US_GmpFitmenInputs, ReadsTheDescriptionInsideModelXml )
{
   EXPECT_EQ( xmlDescription( "<?xml?>\n<model description=\"demo.1A260.x.model\" bottom=\"7.2\">" ), "demo.1A260.x.model" );
   EXPECT_TRUE( xmlDescription( "description=\"at the start\"" ).isEmpty() );
}

TEST( US_GmpFitmenInputs, SetsSkipSingleModelsAndKeepTheNewestTime )
{
   QList<US_GmpFitmenModel> models;
   models << model( fm( "2612010101", 1 ), 5.91 ) << model( fm( "2612010101", 2 ), 5.92 );
   models << model( fm( "2612020202", 2 ), 5.82 ) << model( fm( "2612020202", 1 ), 5.81 ) << model( fm( "2612020202", 3 ), 5.83 );
   models << model( fm( "2612020202", 1, "2DSA-FM", "1A280" ) );
   const auto s = sets( models );
   ASSERT_EQ( s.size(), 1 );
   EXPECT_EQ( s[0].first, "2DSA-FM.ee1.1A260.fitmen.dat" );
   ASSERT_EQ( s[0].second.size(), 3 );
   EXPECT_DOUBLE_EQ( s[0].second[0].meniscus, 5.81 );
   EXPECT_DOUBLE_EQ( s[0].second[2].meniscus, 5.83 );
}

TEST( US_GmpFitmenInputs, ChoosesTheFirstMeniscusFitFileForTheTriple )
{
   const QStringList files{ "2DSA-FMB.ee1.1A260.fitmen.dat",
                            "2DSA-FM.ee1.1A260.fitmen.dat",
                            "2DSA-FM.ee1.1A280.fitmen.dat",
                            "2DSA-FB.ee1.1A260.fitbot.dat" };
   EXPECT_EQ( chooseFitFile( files, "1A260" ), "2DSA-FM.ee1.1A260.fitmen.dat" );
   EXPECT_EQ( chooseFitFile( files, "1A280" ), "2DSA-FM.ee1.1A280.fitmen.dat" );
   EXPECT_TRUE( chooseFitFile( files, "2A260" ).isEmpty() );
   EXPECT_TRUE( chooseFitFile( { "2DSA-FB.ee1.1A260.fitbot.dat" }, "1A260" ).isEmpty() );
}

TEST( US_GmpFitmenInputs, CutsTriplesAsTheDialogDoes )
{
   EXPECT_EQ( cutTriple( "1.A.260" ), "1A260" );
   EXPECT_EQ( cutTriple( "1 / A / 260" ), "1A260" );
   EXPECT_EQ( cutTriple( "2.B.Interference" ), "2B660" );
}

TEST( US_GmpFitmenInputs, ReadsTheSubmittedStage )
{
   EXPECT_EQ( submittedStage( "{\"to_process\":[\"2DSA_IT\"],\"submitted\":\"FITMEN\"}" ), "FITMEN" );
   EXPECT_TRUE( submittedStage( "not json" ).isEmpty() );
}
