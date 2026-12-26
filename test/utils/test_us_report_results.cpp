//! \file test_us_report_results.cpp
#include "qt_test_base.h"
#include "us_report_results.h"

#include <QJsonDocument>
#include <limits>

class TestUSReportResults : public QtTestBase
{
};

TEST_F( TestUSReportResults, EmptyResultsHaveVersionAndRunOnly )
{
   US_ReportResults results;
   EXPECT_EQ( results.to_json(), QByteArray( "{\"run\":{},\"version\":1}" ) );
}

TEST_F( TestUSReportResults, SectionsWithoutEntriesAreLeftOut )
{
   US_ReportResults results;
   results.set_run( "run_id", "325" );
   results.add( "integration", QJsonObject{ { "type", "s" } } );
   const QJsonObject root = QJsonDocument::fromJson( results.to_json() ).object();
   EXPECT_EQ( root.keys(), ( QStringList{ "integration", "run", "version" } ) );
   EXPECT_EQ( root["run"].toObject()["run_id"].toString(), "325" );
   EXPECT_EQ( root["integration"].toArray().size(), 1 );
}

TEST_F( TestUSReportResults, SameResultsGiveSameBytes )
{
   // Keys are written sorted, whatever order they were added in
   US_ReportResults a;
   a.set_run( "b", 2 );
   a.set_run( "a", 1 );
   a.add( "rmsd", QJsonObject{ { "z", 1 }, { "y", 2 } } );
   US_ReportResults b;
   b.set_run( "a", 1 );
   b.set_run( "b", 2 );
   b.add( "rmsd", QJsonObject{ { "y", 2 }, { "z", 1 } } );
   EXPECT_EQ( a.to_json(), b.to_json() );
   EXPECT_EQ( US_ReportResults::sha256( a.to_json() ), US_ReportResults::sha256( b.to_json() ) );
}

TEST_F( TestUSReportResults, EntriesKeepTheirOrder )
{
   US_ReportResults results;
   for ( int i = 0; i < 5; ++i )
   {
      results.add( "velmwl", QJsonObject{ { "i", i } } );
   }
   const QJsonArray entries = results.entries( "velmwl" );
   ASSERT_EQ( entries.size(), 5 );
   for ( int i = 0; i < 5; ++i )
   {
      EXPECT_EQ( entries[i].toObject()["i"].toInt(), i );
   }
   EXPECT_TRUE( results.entries( "abde" ).isEmpty() );
}

TEST_F( TestUSReportResults, ClearRemovesEverything )
{
   US_ReportResults results;
   results.set_run( "run_id", "1" );
   results.add( "abde", QJsonObject{ { "x", 1 } } );
   results.clear();
   EXPECT_EQ( results.to_json(), QByteArray( "{\"run\":{},\"version\":1}" ) );
}

TEST_F( TestUSReportResults, NumbersKeepFullPrecision )
{
   // What the report rounds for display, the JSON keeps
   const double values[] = { 57.231734981234567, 1.0 / 3.0, 6.4123456789012345e-13, 1e300, -0.0 };
   for ( double v : values )
   {
      US_ReportResults results;
      results.add( "integration", QJsonObject{ { "v", US_ReportResults::number( v ) } } );
      const QJsonObject root = QJsonDocument::fromJson( results.to_json() ).object();
      EXPECT_EQ( root["integration"].toArray()[0].toObject()["v"].toDouble(), v ) << v;
   }
}

TEST_F( TestUSReportResults, NonFiniteNumbersAreNull )
{
   EXPECT_TRUE( US_ReportResults::number( std::numeric_limits<double>::quiet_NaN() ).isNull() );
   EXPECT_TRUE( US_ReportResults::number( std::numeric_limits<double>::infinity() ).isNull() );
   EXPECT_TRUE( US_ReportResults::number( -std::numeric_limits<double>::infinity() ).isNull() );
   EXPECT_EQ( US_ReportResults::number( 2.5 ).toDouble(), 2.5 );

   US_ReportResults results;
   results.add( "integration", QJsonObject{ { "v", US_ReportResults::number( std::numeric_limits<double>::quiet_NaN() ) } } );
   EXPECT_TRUE( QJsonDocument::fromJson( results.to_json() ).isObject() );
}

TEST_F( TestUSReportResults, NonAsciiNamesAreUtf8 )
{
   US_ReportResults results;
   results.add( "abde", QJsonObject{ { "signal", QString::fromUtf8( "\xc3\x85\xce\xb2" ) } } );
   EXPECT_TRUE( results.to_json().contains( QByteArray( "\xc3\x85\xce\xb2" ) ) );
}

TEST_F( TestUSReportResults, ChecksumLineCanBeFilledInAndReplaced )
{
   const QString sum    = US_ReportResults::sha256( QByteArray( "abc" ) );
   QString       header = "<div>" + US_ReportResults::checksum_line( US_ReportResults::checksum_placeholder ) + "</div>";
   ASSERT_TRUE( header.contains( US_ReportResults::checksum_placeholder ) );

   header.replace( US_ReportResults::checksum_placeholder, sum );
   EXPECT_EQ( header, "<div>" + US_ReportResults::checksum_line( sum ) + "</div>" );

   header.replace( US_ReportResults::checksum_line( sum ), US_ReportResults::checksum_line( "not stored" ) );
   EXPECT_FALSE( header.contains( sum ) );
   EXPECT_TRUE( header.contains( "not stored" ) );
}

TEST_F( TestUSReportResults, Sha256IsLowercaseHex )
{
   EXPECT_EQ( US_ReportResults::sha256( QByteArray( "abc" ) ),
              QString( "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" ) );
}

TEST_F( TestUSReportResults, TripleNamesSplit )
{
   const QJsonObject a = US_ReportResults::triple( "2A280" );
   EXPECT_EQ( a["cell"].toString(), "2" );
   EXPECT_EQ( a["channel"].toString(), "A" );
   EXPECT_EQ( a["wavelength"].toString(), "280" );
   EXPECT_EQ( US_ReportResults::triple( "2A.280" ), a );
   EXPECT_EQ( US_ReportResults::triple( "6B.660" )["wavelength"].toString(), "660" );
}

TEST_F( TestUSReportResults, ChecksCarryTheirRule )
{
   US_Calc::Gmp::RunCheckResult percent;
   percent.value           = 3600.0;
   percent.check.rule      = US_Calc::ToleranceRule::RelativePercentOfTarget;
   percent.check.target    = 3500.0;
   percent.check.tolerance = 10.0;
   percent.passed          = true;
   const QJsonObject p     = US_ReportResults::check( "duration", "s", percent );
   EXPECT_EQ( p["check"].toString(), "duration" );
   EXPECT_EQ( p["unit"].toString(), "s" );
   EXPECT_EQ( p["measured"].toDouble(), 3600.0 );
   EXPECT_EQ( p["target"].toDouble(), 3500.0 );
   EXPECT_EQ( p["tolerance"].toDouble(), 10.0 );
   EXPECT_EQ( p["rule"].toString(), "relative_percent" );
   EXPECT_TRUE( p["passed"].toBool() );

   // A limit has no tolerance
   US_Calc::Gmp::RunCheckResult limit;
   limit.value         = 0.02;
   limit.check.rule    = US_Calc::ToleranceRule::UpperLimit;
   limit.check.target  = 0.01;
   limit.passed        = false;
   const QJsonObject l = US_ReportResults::check( "rmsd", "", limit );
   EXPECT_TRUE( l["tolerance"].isNull() );
   EXPECT_EQ( l["rule"].toString(), "upper_limit" );
   EXPECT_FALSE( l["passed"].toBool() );

   // Every rule has a name
   for ( auto rule : { US_Calc::ToleranceRule::RelativePercentOfTarget,
                       US_Calc::ToleranceRule::AbsolutePercentagePoints,
                       US_Calc::ToleranceRule::AbsoluteUnits,
                       US_Calc::ToleranceRule::UpperLimit,
                       US_Calc::ToleranceRule::ExclusiveMinimum } )
   {
      EXPECT_FALSE( US_ReportResults::rule_name( rule ).isEmpty() );
   }
}

TEST_F( TestUSReportResults, PlaceholderIsNotAChecksum )
{
   // The header's placeholder can never be mistaken for a filled-in checksum
   EXPECT_NE( US_ReportResults::checksum_placeholder.size(), 64 );
   EXPECT_TRUE( US_ReportResults::checksum_placeholder.contains( '@' ) );
}
