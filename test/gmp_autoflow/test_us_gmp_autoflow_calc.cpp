//! \file test_us_gmp_autoflow_calc.cpp
// The import and edit calculations us_gmp_autoflow shares with us_convert and us_edit.
#include "us_gmp_edit_calc.h"
#include "us_gmp_import_calc.h"

#include <gtest/gtest.h>

#include <QtMath>

namespace
{
// Radii 5.75 to 7.25 cm in 0.001 cm steps; each scan peaks at \p peak with \p level elsewhere.
US_DataIO::RawData synthetic( int scans, double peak, double level = 1000.0 )
{
   US_DataIO::RawData d;
   d.cell       = 2;
   d.channel    = 'A';
   memcpy( d.type, "RI", 2 );
   for ( int i = 0; i <= 1500; i++ )
      d.xvalues << 5.75 + i * 0.001;
   for ( int s = 0; s < scans; s++ )
   {
      US_DataIO::Scan scan;
      scan.wavelength = 280.0;
      scan.seconds    = 100.0 + 16.0 * s;
      scan.rpm        = 30000.0;
      scan.temperature = 20.0;
      for ( double x : d.xvalues )
         scan.rvalues << ( qAbs( x - peak ) < 0.0005 ? level * 3.0 : level );
      d.scanData << scan;
   }
   return d;
}
} // namespace

TEST( US_GmpEditCalc, ScanExclusionMatchesTheDesktop )
{
   // "after count - end": an end of 3 drops 2 scans
   EXPECT_EQ( US_GmpEditCalc::excludedScans( 10, 2, 3, 1 ), QList<int>( { 0, 1, 8, 9 } ) );
   EXPECT_EQ( US_GmpEditCalc::excludedScans( 6, 0, 0, 2 ), QList<int>( { 1, 3, 5 } ) );
   EXPECT_TRUE( US_GmpEditCalc::excludedScans( 4, 0, 0, 0 ).isEmpty() );
}

TEST( US_GmpEditCalc, MeniscusIsThePeakOfTheLastFifthOfScans )
{
   US_DataIO::RawData d = synthetic( 20, 5.95 );
   EXPECT_NEAR( US_GmpEditCalc::findMeniscus( d, 7.0, 1.0, false ), 5.95, 1e-9 );
   US_DataIO::RawData empty;
   EXPECT_EQ( US_GmpEditCalc::findMeniscus( empty, 7.0, 1.0, false ), 0.0 );
}

TEST( US_GmpEditCalc, AutomaticEditsHoldTheValuesAsTheDesktopStoresThem )
{
   QVector<US_DataIO::RawData> data{ synthetic( 20, 5.95 ) };
   data[ 0 ].xvalues[ 200 ] = 5.95000001;   // a float-stored radius
   double plateau = 0.0;
   const QList<US_GmpEditCalc::TripleEdit> edits =
      US_GmpEditCalc::automaticEdits( data, QStringList( "2 / A / 280" ), QList<double>( { 7.0 } ), {}, false, plateau );
   ASSERT_EQ( edits.size(), 1 );
   const US_GmpEditCalc::TripleEdit& e = edits[ 0 ];
   EXPECT_EQ( e.meniscus, 5.95 );          // QString::number( 5.95000001 ) is "5.95"
   EXPECT_EQ( e.rangeLeft, 5.98 );
   EXPECT_EQ( e.rangeRight, 7.0 );
   EXPECT_EQ( e.plateau, 6.9 );
   EXPECT_EQ( e.scanExclusion, QStringList( { "0", "0", "1" } ) );
   EXPECT_TRUE( US_GmpEditCalc::checkEdit( e ).isEmpty() );

   US_GmpEditCalc::TripleEdit bad = e;
   bad.meniscus                   = 6.0;
   EXPECT_FALSE( US_GmpEditCalc::checkEdit( bad ).isEmpty() );
}

TEST( US_GmpEditCalc, EditFileIsTheDesktopFormat )
{
   US_GmpEditCalc::EditFile f;
   f.runID      = "Mock-Respond-T01-LNP-UV1-12121432-run10";
   f.editGUID   = "00000000-0000-4000-8000-000000000001";
   f.rawGUID    = "00000000-0000-4000-8000-000000000002";
   f.triple     = "2 / A / 280";
   f.meniscus   = 5.87;
   f.bottom     = 7.2;
   f.rangeLeft  = 5.9;
   f.rangeRight = 7.0;
   f.plateau    = 6.9;
   f.baseline   = 5.905;
   // As the desktop wrote it for the parity run
   EXPECT_EQ( US_GmpEditCalc::editXml( f ),
              QByteArray( "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE UltraScanEdits>\n<experiment type=\"Velocity\">\n"
                          "    <identification>\n        <runid value=\"Mock-Respond-T01-LNP-UV1-12121432-run10\"/>\n"
                          "        <editGUID value=\"00000000-0000-4000-8000-000000000001\"/>\n"
                          "        <rawDataGUID value=\"00000000-0000-4000-8000-000000000002\"/>\n    </identification>\n"
                          "    <run cell=\"2\" channel=\"A\" wavelength=\"280\">\n        <excludes/>\n        <parameters>\n"
                          "            <meniscus radius=\"5.87000000\"/>\n            <bottom radius=\"7.20000000\"/>\n"
                          "            <data_range left=\"5.90000000\" right=\"7.00000000\"/>\n"
                          "            <plateau radius=\"6.90000000\"/>\n            <baseline radius=\"5.90500000\"/>\n"
                          "            <od_limit value=\"1.80000000\"/>\n        </parameters>\n    </run>\n</experiment>\n" ) );
   EXPECT_EQ( US_GmpEditCalc::editLabel( "2612130826", 1 ), "26121308261" );
   EXPECT_EQ( US_GmpEditCalc::editFileName( "Run-10.RI.2.B.280.auc", "26121308261" ), "Run-10.26121308261.RI.2.B.280.xml" );
}

TEST( US_GmpEditCalc, OneRequestPerTripleInMethodOrder )
{
   US_GmpEditCalc::Profile p;
   p.jobs.twoDsa   = true;
   p.jobs.twoDsaFm = true;
   p.jobs.fitmen   = true;
   p.jobs.twoDsaIt = true;
   p.jobs.twoDsaMc = true;
   p.jobs.pcsa     = true;
   const QList<US_GmpEditCalc::Request> r =
      US_GmpEditCalc::analysisRequests( QStringList( { "2.A.280", "2.B.280", "2.A.280" } ), "RI", p, "INSTRUMENT" );
   ASSERT_EQ( r.size(), 2 );
   EXPECT_EQ( r[ 0 ].triple, "2.A.280" );
   EXPECT_EQ( r[ 1 ].triple, "2.B.280" );
   for ( const auto& q : r )
   {
      EXPECT_EQ( q.json, "{\"to_process\":[\"2DSA\",\"2DSA_FM\",\"FITMEN\",\"2DSA_IT\",\"2DSA_MC\",\"PCSA\"]}" );
      EXPECT_TRUE( q.stages );
   }
   p.jobs.fitmenAuto = true;
   EXPECT_EQ( US_GmpEditCalc::analysisJson( p.jobs, false ),
              "{\"to_process\":[\"2DSA\",\"FITMEN_AUTO\",\"2DSA_IT\",\"2DSA_MC\",\"PCSA\"]}" );
}

TEST( US_GmpEditCalc, EditStatusNamesThePersonAndEachMeniscus )
{
   const US_GmpEditCalc::Person person{ 107, "GMP", "Operator_UL2", "p107@fixture.test", 2 };
   QMap<QString, bool>          automatic{ { "2 / A / 280", true }, { "2 / B / 280", true } };
   EXPECT_EQ( US_GmpEditCalc::editStatusJson( person, "Fixture edit", automatic, {} ),
              "{ \"Person\": [{\"ID\":\"107\",\"fname\":\"GMP\",\"lname\":\"Operator_UL2\",\"email\":\"p107@fixture.test\","
              "\"level\":\"2\"}],\"Comment when SAVED\": \"Fixture edit\",\"Meniscus\": "
              "[{\"2 / A / 280\":\"automated\",\"2 / B / 280\":\"automated\"}]}" );
}

TEST( US_GmpImportCalc, ReferenceProfileAndPseudoAbsorbance )
{
   US_DataIO::RawData ref = synthetic( 4, 9.0, 1000.0 );
   ref.scanData[ 2 ].rvalues.fill( 10.0 );
   // Scan 2 is excluded, so it takes the mean of its neighbours
   const QVector<double> profile = US_GmpImportCalc::referenceProfile( ref, 5.86, 5.88, QList<int>( { 2 } ) );
   ASSERT_EQ( profile.size(), 4 );
   for ( double v : profile )
      EXPECT_NEAR( v, 1000.0, 1e-9 );
   EXPECT_EQ( US_GmpImportCalc::intensityJson( profile ), "{ \"Intensity\": \"1000\"}" );

   US_DataIO::RawData data = synthetic( 4, 9.0, 100.0 );
   data.scanData[ 0 ].rvalues[ 0 ] = 0.5;   // read as 1
   US_GmpImportCalc::applyPseudoAbsorbance( QVector<US_DataIO::RawData*>( { &data } ), profile );
   EXPECT_NEAR( data.scanData[ 1 ].rvalues[ 10 ], 1.0, 1e-12 );
   EXPECT_NEAR( data.scanData[ 0 ].rvalues[ 0 ], 3.0, 1e-12 );
}

TEST( US_GmpImportCalc, ImportStatusIsTheDesktopRecord )
{
   const US_GmpEditCalc::Person person{ 107, "GMP", "Operator_UL2", "p107@fixture.test", 2 };
   EXPECT_EQ( US_GmpImportCalc::importStatusJson( person, true, "Fixture import", {}, {}, {} ),
              "{ \"Person\": [{\"ID\":\"107\",\"fname\":\"GMP\",\"lname\":\"Operator_UL2\",\"email\":\"p107@fixture.test\","
              "\"level\":\"2\"}],\"RefScan\": \"automated\", \"Comment when SAVED\": \"Fixture import\"}" );
   const QString dropped = US_GmpImportCalc::importStatusJson( person, false, "c", { { "Selected Channel", "Leaked" } },
                                                               { { "Selected Channel", QStringList( "2 / B" ) } }, {} );
   EXPECT_TRUE( dropped.contains( "\"RefScan\": \"manual\"" ) ) << dropped.toStdString();
   EXPECT_TRUE( dropped.contains( "\"Dropped\": [{\"Selected Channel\": \"Leaked\"}]" ) ) << dropped.toStdString();
   EXPECT_TRUE( dropped.contains( "\"DroppedItems\": [{\"Selected Channel\": \"2 / B\"}]" ) ) << dropped.toStdString();
}

TEST( US_GmpImportCalc, ProtocolSolutionsAndHoles )
{
   // Indented, as protocols are stored: the readers, like the desktop's, rely on the whitespace between elements
   const QString xml =
      "<?xml version=\"1.0\"?>\n<ProtocolData version=\"1.0\">\n    <protocol description=\"P\">\n"
      "        <cells total_holes=\"4\" used_holes=\"2\">\n"
      "            <cell id=\"2\" centerpiece=\"Epon 2-channel standard\" windows=\"quartz\"/>\n"
      "            <cell id=\"4\" counterbalance=\"Beckman counterbalance\"/>\n        </cells>\n"
      "        <solutions>\n"
      "            <solution channel=\"2 / A, sample [right]\" name=\"S1\" id=\"11\" chan_comment=\"one\"/>\n"
      "            <solution channel=\"2 / B, reference [left]\" name=\"S2\" id=\"12\" chan_comment=\"two\"/>\n"
      "        </solutions>\n    </protocol>\n</ProtocolData>\n";
   US_GmpImportCalc::ProtocolInfo info;
   US_GmpImportCalc::readProtocol( xml, info );
   EXPECT_EQ( US_GmpImportCalc::solutionIndex( info, "2 / B / 280" ), 1 );
   EXPECT_EQ( US_GmpImportCalc::solutionIndex( info, "5 / A / 280" ), 0 );
   const int holes = US_GmpImportCalc::holesPerCell( info, false );
   EXPECT_EQ( holes, 2 );
   const auto t = US_GmpImportCalc::tripleProtocol( info, QStringList( { "2 / A / 280", "2 / B / 280" } ), 1, holes );
   EXPECT_EQ( t.solutionID, 12 );
   EXPECT_EQ( t.comment, "two" );
   EXPECT_EQ( t.centerpieceName, "Epon 2-channel standard" );
}

TEST( US_GmpEditCalc, CombinedOpticsGetRequestsForEveryPass )
{
   // The desktop passes the triples of every optics pass, named as requests are
   US_GmpEditCalc::Profile p;
   p.jobs.twoDsa   = true;
   p.jobs.twoDsaFm = true;
   const QList<US_GmpEditCalc::Request> r = US_GmpEditCalc::analysisRequests(
      QStringList( { "1.A.280", "1.A.Interference" } ), QString(), p, "INSTRUMENT" );
   ASSERT_EQ( r.size(), 2 );
   EXPECT_EQ( r[ 0 ].triple, "1.A.280" );
   EXPECT_EQ( r[ 1 ].triple, "1.A.Interference" );
   EXPECT_TRUE( r[ 0 ].stages );
   EXPECT_TRUE( r[ 1 ].stages );
   EXPECT_EQ( r[ 1 ].json, "{\"to_process\":[\"2DSA\",\"2DSA_FM\"]}" );
}

TEST( US_GmpEditCalc, EmptyOperationsWhenTheDesktopShowsTheSpikeIcon )
{
   US_GmpEditCalc::EditFile f;
   f.triple = "2 / A / 280";
   EXPECT_FALSE( US_GmpEditCalc::editXml( f ).contains( "operations" ) );
   f.operations = true;
   EXPECT_TRUE( US_GmpEditCalc::editXml( f ).contains( "        <operations/>\n    </run>" ) );
   f.removeSpikes = true;
   EXPECT_TRUE( US_GmpEditCalc::editXml( f ).contains( "<operations>\n            <remove_spikes/>\n        </operations>" ) );
}
