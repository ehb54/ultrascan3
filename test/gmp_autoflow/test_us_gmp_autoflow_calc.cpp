//! \file test_us_gmp_autoflow_calc.cpp
// The import and edit calculations us_gmp_autoflow shares with us_convert and us_edit.
#include "us_gmp_edit_calc.h"
#include "us_gmp_import_calc.h"

#include <gtest/gtest.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtMath>

namespace
{
// Radii 5.75 to 7.25 cm in 0.001 cm steps; each scan peaks at \p peak with \p level elsewhere.
US_DataIO::RawData synthetic( int scans, double peak, double level = 1000.0 )
{
   US_DataIO::RawData d;
   d.cell    = 2;
   d.channel = 'A';
   memcpy( d.type, "RI", 2 );
   for ( int i = 0; i <= 1500; i++ )
   {
      d.xvalues << 5.75 + i * 0.001;
   }
   for ( int s = 0; s < scans; s++ )
   {
      US_DataIO::Scan scan;
      scan.wavelength  = 280.0;
      scan.seconds     = 100.0 + 16.0 * s;
      scan.rpm         = 30000.0;
      scan.temperature = 20.0;
      for ( double x : d.xvalues )
      {
         scan.rvalues << ( qAbs( x - peak ) < 0.0005 ? level * 3.0 : level );
      }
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
   data[0].xvalues[200]                            = 5.95000001; // a float-stored radius
   double                                  plateau = 0.0;
   const QList<US_GmpEditCalc::TripleEdit> edits =
      US_GmpEditCalc::automaticEdits( data, QStringList( "2 / A / 280" ), QList<double>( { 7.0 } ), {}, false, plateau );
   ASSERT_EQ( edits.size(), 1 );
   const US_GmpEditCalc::TripleEdit& e = edits[0];
   EXPECT_EQ( e.meniscus, 5.95 ); // QString::number( 5.95000001 ) is "5.95"
   EXPECT_EQ( e.rangeLeft, 5.98 );
   EXPECT_EQ( e.rangeRight, 7.0 );
   EXPECT_EQ( e.plateau, 6.9 );
   EXPECT_EQ( e.scanExclusion, QStringList( { "0", "0", "1" } ) );
   EXPECT_TRUE( US_GmpEditCalc::checkEdit( e ).isEmpty() );

   US_GmpEditCalc::TripleEdit bad = e;
   bad.meniscus                   = 6.0;
   EXPECT_FALSE( US_GmpEditCalc::checkEdit( bad ).isEmpty() );
}

TEST( US_GmpEditCalc, APersonsLimitsFollowTheDesktopsRules )
{
   QVector<US_DataIO::RawData>      data{ synthetic( 20, 5.95 ) };
   double                           plateau = 0.0;
   const US_GmpEditCalc::TripleEdit proposed =
      US_GmpEditCalc::automaticEdits( data, QStringList( "2 / A / 280" ), QList<double>( { 7.0 } ), {}, false, plateau )[0];
   const auto apply = [&]( const US_GmpEditCalc::Change& c, US_GmpEditCalc::TripleEdit& e, QString& field )
   {
      e = proposed;
      field.clear();
      return US_GmpEditCalc::applyChange( data[0], c, e, field );
   };
   US_GmpEditCalc::TripleEdit e;
   QString                    field;

   // A limit takes the nearest data point; the right one moves the plateau, the left one the baseline
   US_GmpEditCalc::Change     c;
   c.hasRangeLeft  = true;
   c.rangeLeft     = 6.0004;
   c.hasRangeRight = true;
   c.rangeRight    = 6.8;
   EXPECT_EQ( apply( c, e, field ), "" );
   EXPECT_DOUBLE_EQ( e.meniscus, 5.95 );
   EXPECT_DOUBLE_EQ( e.rangeLeft, 6.0 );
   EXPECT_DOUBLE_EQ( e.rangeRight, 6.8 );
   EXPECT_DOUBLE_EQ( e.plateau, 6.7 );
   EXPECT_DOUBLE_EQ( e.baseline, 6.005 );
   EXPECT_FALSE( e.automatic );
   EXPECT_EQ( US_GmpEditCalc::checkEdit( e ), "" );
   EXPECT_EQ( US_GmpEditCalc::describeChange( c, e ), "data range 6 to 6.8 cm" );

   // A chosen left limit stays when the meniscus is changed with it
   c             = US_GmpEditCalc::Change();
   c.hasMeniscus = true;
   c.meniscus    = 5.9;
   EXPECT_EQ( apply( c, e, field ), "" );
   EXPECT_DOUBLE_EQ( e.rangeLeft, 5.93 );
   EXPECT_EQ( US_GmpEditCalc::describeChange( c, e ), "" );
   c.hasRangeLeft = true;
   c.rangeLeft    = 6.0;
   EXPECT_EQ( apply( c, e, field ), "" );
   EXPECT_DOUBLE_EQ( e.rangeLeft, 6.0 );

   const auto refused = [&]( const char* limit, double radius )
   {
      US_GmpEditCalc::Change b;
      ( QString( limit ) == "data_left" ? b.hasRangeLeft : b.hasRangeRight ) = true;
      ( QString( limit ) == "data_left" ? b.rangeLeft : b.rangeRight )       = radius;
      EXPECT_NE( apply( b, e, field ), "" ) << limit << " " << radius;
      EXPECT_EQ( field, limit ) << radius;
   };
   refused( "data_left", 5.95 );      // at the meniscus
   data[0].xvalues[200] = 5.95000001; // a float-stored radius
   refused( "data_left", 5.95 );
   refused( "data_left", 5.0 );   // outside the data
   refused( "data_left", 6.985 ); // 15 points from the end
   refused( "data_right", 7.3 );  // outside the data
   refused( "data_right", 6.3 );  // under 0.4 cm past the meniscus
}

TEST( US_GmpEditCalc, APersonsScansReplaceTheProfiles )
{
   US_DataIO::RawData         data = synthetic( 5, 5.95 );
   US_GmpEditCalc::TripleEdit e;
   QString                    field;
   US_GmpEditCalc::Change     c;
   c.hasExcludes = true;
   c.excludes    = { 0, 4, 4 };
   EXPECT_EQ( US_GmpEditCalc::applyChange( data, c, e, field ), "" );
   EXPECT_EQ( US_GmpEditCalc::describeChange( c, e ), "2 scans excluded" );
   c.excludes = { 5 };
   EXPECT_NE( US_GmpEditCalc::applyChange( data, c, e, field ), "" );
   EXPECT_EQ( field, "excluded_scans" );
   c.excludes = { 0, 1, 2, 3, 4 };
   EXPECT_NE( US_GmpEditCalc::applyChange( data, c, e, field ), "" );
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
   EXPECT_EQ( r[0].triple, "2.A.280" );
   EXPECT_EQ( r[1].triple, "2.B.280" );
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

TEST( US_GmpEditCalc, EditStatusIsJsonWhateverThePersonTypes )
{
   const US_GmpEditCalc::Person person{ 107, "GMP", "O\"Neil", "p107@fixture.test", 2 };
   const QString                reason = "Peak at \"5.9\" \\ noisy";
   const QString                json =
      US_GmpEditCalc::editStatusJson( person, "Said \"ok\"", { { "2 / A / 280", false } }, { { "2 / A / 280", reason } } );
   const QJsonObject o = QJsonDocument::fromJson( json.toUtf8() ).object();
   EXPECT_EQ( o.value( "Comment when SAVED" ).toString(), "Said \"ok\"" ) << json.toStdString();
   EXPECT_EQ( o.value( "Meniscus" ).toArray()[0].toObject().value( "2 / A / 280" ).toString(), "manual, Comment: " + reason );
}

TEST( US_GmpImportCalc, ReferenceProfileAndPseudoAbsorbance )
{
   US_DataIO::RawData ref = synthetic( 4, 9.0, 1000.0 );
   ref.scanData[2].rvalues.fill( 10.0 );
   // Scan 2 is excluded, so it takes the mean of its neighbours
   const QVector<double> profile = US_GmpImportCalc::referenceProfile( ref, 5.86, 5.88, QList<int>( { 2 } ) );
   ASSERT_EQ( profile.size(), 4 );
   for ( double v : profile )
   {
      EXPECT_NEAR( v, 1000.0, 1e-9 );
   }
   EXPECT_EQ( US_GmpImportCalc::intensityJson( profile ), "{ \"Intensity\": \"1000\"}" );

   US_DataIO::RawData data     = synthetic( 4, 9.0, 100.0 );
   data.scanData[0].rvalues[0] = 0.5; // read as 1
   US_GmpImportCalc::applyPseudoAbsorbance( QVector<US_DataIO::RawData*>( { &data } ), profile );
   EXPECT_NEAR( data.scanData[1].rvalues[10], 1.0, 1e-12 );
   EXPECT_NEAR( data.scanData[0].rvalues[0], 3.0, 1e-12 );
}

TEST( US_GmpImportCalc, ImportStatusIsTheDesktopRecord )
{
   const US_GmpEditCalc::Person person{ 107, "GMP", "Operator_UL2", "p107@fixture.test", 2 };
   EXPECT_EQ( US_GmpImportCalc::importStatusJson( person, true, "Fixture import", {}, {}, {} ),
              "{ \"Person\": [{\"ID\":\"107\",\"fname\":\"GMP\",\"lname\":\"Operator_UL2\",\"email\":\"p107@fixture.test\","
              "\"level\":\"2\"}],\"RefScan\": \"automated\", \"Comment when SAVED\": \"Fixture import\"}" );
   const QString dropped = US_GmpImportCalc::importStatusJson(
      person, false, "c", { { "Selected Channel", "Leaked" } }, { { "Selected Channel", QStringList( "2 / B" ) } }, {} );
   EXPECT_TRUE( dropped.contains( "\"RefScan\": \"manual\"" ) ) << dropped.toStdString();
   EXPECT_TRUE( dropped.contains( "\"Dropped\": [{\"Selected Channel\": \"Leaked\"}]" ) ) << dropped.toStdString();
   EXPECT_TRUE( dropped.contains( "\"DroppedItems\": [{\"Selected Channel\": \"2 / B\"}]" ) ) << dropped.toStdString();
}

TEST( US_GmpImportCalc, ProtocolSolutionsAndHoles )
{
   // Indented, as protocols are stored: the readers, like the desktop's, rely on the whitespace between elements
   const QString xml = "<?xml version=\"1.0\"?>\n<ProtocolData version=\"1.0\">\n    <protocol description=\"P\">\n"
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
   const QList<US_GmpEditCalc::Request> r =
      US_GmpEditCalc::analysisRequests( QStringList( { "1.A.280", "1.A.Interference" } ), QString(), p, "INSTRUMENT" );
   ASSERT_EQ( r.size(), 2 );
   EXPECT_EQ( r[0].triple, "1.A.280" );
   EXPECT_EQ( r[1].triple, "1.A.Interference" );
   EXPECT_TRUE( r[0].stages );
   EXPECT_TRUE( r[1].stages );
   EXPECT_EQ( r[1].json, "{\"to_process\":[\"2DSA\",\"2DSA_FM\"]}" );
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

namespace
{
// Interference scans: fringes rising linearly outside \p meniscus, flat at 0 in the air inside it.
US_DataIO::RawData interference( int scans, double meniscus )
{
   US_DataIO::RawData d = synthetic( scans, 0.0 );
   memcpy( d.type, "IP", 2 );
   for ( US_DataIO::Scan& s : d.scanData )
   {
      s.wavelength = 660.0;
      for ( int i = 0; i < d.xvalues.size(); i++ )
      {
         s.rvalues[i] = d.xvalues[i] < meniscus - 0.0005 ? 0.0 : 2.0 + 4.0 * ( d.xvalues[i] - meniscus );
      }
   }
   return d;
}
} // namespace

TEST( US_GmpEditCalc, InterferenceMeniscusStartsFromTheLoadVolume )
{
   // 460 uL in a 1.2 cm, 2.5 degree sector with its bottom at 7.2 cm
   US_GmpEditCalc::Geometry g{ 7.2, 1.2, 2.5, 460.0 };
   EXPECT_NEAR( US_GmpEditCalc::meniscusFromVolume( g ), qSqrt( 7.2 * 7.2 - 460.0 * 360 / ( 1000 * 1.2 * 2.5 * M_PI ) ), 1e-12 );
}

TEST( US_GmpEditCalc, AChannelsGeometryIsOfItsOwnRowAndShape )
{
   const QString                  epon6 = "6.111:6.613:7.104";
   const auto                     six   = [&]( const QString& channel )
   { return US_GmpEditCalc::channelGeometry( epon6, 0.3, 0.0, 0.323, "rectangular", channel ); };
   EXPECT_EQ( six( "A" ).bottom, 6.111 );
   EXPECT_EQ( six( "B" ).bottom, 6.111 );
   EXPECT_EQ( six( "C" ).bottom, 6.613 );
   EXPECT_EQ( six( "F" ).bottom, 7.104 );
   EXPECT_FALSE( six( "G" ).usable() );
   EXPECT_FALSE( six( "" ).usable() );
   EXPECT_FALSE( US_GmpEditCalc::channelGeometry( "7.2", 1.2, 2.5, 0.3, "circular", "A" ).usable() );
   EXPECT_FALSE( US_GmpEditCalc::channelGeometry( "7.2", 1.2, 0.0, 0.0, "standard", "A" ).usable() );
   EXPECT_EQ( US_GmpEditCalc::channelGeometry( "7.2", 1.2, 2.5, 0.0, "standard", "S" ).bottom, 7.2 );

   // 30 uL in a channel 0.3 cm by 0.323 cm fills 0.31 cm
   US_GmpEditCalc::Geometry g = six( "C" );
   g.volume                   = 30.0;
   EXPECT_TRUE( g.usable() );
   EXPECT_NEAR( US_GmpEditCalc::meniscusFromVolume( g ), 6.613 - 30.0 / 96.9, 1e-12 );
   EXPECT_NEAR( US_GmpEditCalc::volumeFromMeniscus( g, 0.0, US_GmpEditCalc::meniscusFromVolume( g ) ), 30.0, 1e-9 );
   US_GmpEditCalc::Geometry sector{ 7.2, 1.2, 2.5, 460.0 };
   EXPECT_NEAR( US_GmpEditCalc::volumeFromMeniscus( sector, 0.0, US_GmpEditCalc::meniscusFromVolume( sector ) ), 460.0, 1e-9 );
}

TEST( US_GmpEditCalc, InterferenceMeniscusIsWhereTheFringesLeaveTheLine )
{
   US_DataIO::RawData d = interference( 20, 6.1 );
   // The first reading inside the meniscus, the last scans averaged
   EXPECT_NEAR( US_GmpEditCalc::findMeniscusInterference( d, 7.0, 1.0, 5.9 ), 6.099, 1e-9 );
   // Scans that never leave the line give no meniscus instead of an undefined one
   US_DataIO::RawData flat = interference( 20, 5.0 );
   EXPECT_EQ( US_GmpEditCalc::findMeniscusInterference( flat, 7.0, 1.0, 5.9 ), 0.0 );
}

TEST( US_GmpEditCalc, InterferenceEditsSetTheAirGapAndTheFringeAdjustedBaseline )
{
   QVector<US_DataIO::RawData>             data{ interference( 20, 6.1 ) };
   double                                  plateau = 0.0;
   const US_GmpEditCalc::Geometry          g{ 7.2, 1.2, 2.5, 460.0 };
   const QList<US_GmpEditCalc::TripleEdit> edits = US_GmpEditCalc::automaticInterferenceEdits(
      data, QStringList( "2 / A / 660" ), QList<double>( { 7.0 } ), {}, QList<US_GmpEditCalc::Geometry>( { g } ), plateau );
   ASSERT_EQ( edits.size(), 1 );
   const US_GmpEditCalc::TripleEdit& e = edits[0];
   EXPECT_TRUE( e.interference );
   EXPECT_DOUBLE_EQ( e.airGapLeft, 5.85 );
   EXPECT_DOUBLE_EQ( e.airGapRight, 5.9 );
   EXPECT_DOUBLE_EQ( e.meniscus, 6.099 );
   EXPECT_DOUBLE_EQ( e.rangeLeft, 6.129 );
   EXPECT_DOUBLE_EQ( e.plateau, 6.9 );
   EXPECT_DOUBLE_EQ( plateau, 6.9 );
   EXPECT_TRUE( US_GmpEditCalc::checkEdit( e ).isEmpty() );

   // The same steps the desktop takes on its copy of the data
   US_DataIO::RawData    d = data[0];
   US_DataIO::EditValues ev;
   ev.airGapLeft  = 5.85;
   ev.airGapRight = 5.9;
   US_DataIO::adjust_interference( d, ev );
   ev.rangeLeft    = 6.129;
   ev.rangeRight   = 7.0;
   ev.gapTolerance = 0.4;
   US_DataIO::calc_integral( d, ev );
   const US_GmpEditCalc::Finish f = US_GmpEditCalc::finish( d, 6.129, 7.0, 0.0, false );
   EXPECT_DOUBLE_EQ( e.baseline, QString::number( f.baseline ).toDouble() );
   EXPECT_DOUBLE_EQ( e.baselineOd, QString::number( f.baselineOd ).toDouble() );
}

TEST( US_GmpEditCalc, InterferenceEditFileHasTheAirGap )
{
   US_GmpEditCalc::EditFile f;
   f.runID              = "run-IP";
   f.editGUID           = "e";
   f.rawGUID            = "r";
   f.triple             = "2 / A / 660";
   f.meniscus           = 6.099;
   f.bottom             = 7.2;
   f.rangeLeft          = 6.129;
   f.rangeRight         = 7.0;
   f.plateau            = 6.9;
   f.baseline           = 6.134;
   f.interference       = true;
   f.airGapLeft         = 5.85;
   f.airGapRight        = 5.9;
   const QByteArray xml = US_GmpEditCalc::editXml( f );
   const int        gap = xml.indexOf( "<air_gap left=\"5.85000000\" right=\"5.90000000\" tolerance=\"0.40000000\"/>" );
   ASSERT_GT( gap, 0 );
   EXPECT_GT( gap, xml.indexOf( "<bottom" ) );
   EXPECT_LT( gap, xml.indexOf( "<data_range" ) );
   f.interference = false;
   EXPECT_EQ( US_GmpEditCalc::editXml( f ).indexOf( "air_gap" ), -1 );
}

TEST( US_GmpEditCalc, CenterpieceOfEachTripleFromTheProtocolCells )
{
   const QString xml = "<protocol>\n <cells>\n  <cell id=\"2\" centerpiece=\"Epon 2-channel standard\" windows=\"quartz\"/>\n"
                       "  <cell id=\"4\" counterbalance=\"Beckman counterbalance\"/>\n </cells>\n</protocol>";
   EXPECT_EQ( US_GmpEditCalc::centerpieceNames( xml, QStringList( { "2 / A / 660", "4 / A / 660" } ) ),
              QStringList( { "Epon 2-channel standard", "" } ) );
}

TEST( US_GmpEditCalc, DatasetReportHasTheEditAndEachScanAtThePlateau )
{
   US_DataIO::RawData d = interference( 3, 6.1 );
   d.description        = "Sample in buffer";
   for ( int s = 0; s < d.scanData.size(); s++ )
   {
      d.scanData[s].omega2t = 1.0e9 * ( s + 1 );
   }
   US_GmpEditCalc::DatasetReport r;
   r.runID            = "Run-IP";
   r.triple           = "2 / A / 660";
   r.editLabel        = "26121314330";
   r.description      = d.description;
   r.dataDirectory    = "/work/edit/";
   r.edit.meniscus    = 6.1;
   r.edit.rangeLeft   = 6.13;
   r.edit.rangeRight  = 7.0;
   r.edit.plateau     = 6.9;
   r.edit.baselineOd  = 0.982239;
   const QString html = US_GmpEditCalc::datasetInfoHtml( r, d, QVector<US_DataIO::RawData>{ d } );
   EXPECT_TRUE( html.startsWith( "<?xml version=\"1.0\"?>\n<!DOCTYPE html" ) );
   EXPECT_TRUE( html.contains( "    <h2>Data Report for Run \"Run-IP\",<br/>\n    &nbsp; Cell 2, Channel A, Wavelength 660,"
                               "<br/>\n    &nbsp; Edited Dataset 26121314330</h2>\n" ) );
   EXPECT_TRUE( html.contains( "      <tr><td>Data Directory:</td><td>/work/edit/</td></tr>\n" ) );
   EXPECT_TRUE( html.contains( "      <tr><td>Average Temperature:</td><td>20.0 &deg;C</td></tr>\n" ) );
   EXPECT_TRUE( html.contains( "      <tr><td>Run Duration:</td><td>0 hours 2 minutes 12 seconds</td></tr>\n" ) );
   EXPECT_TRUE( html.contains( "      <tr><td>Baseline Interference:</td><td>0.982239 OD</td></tr>\n" ) );
   EXPECT_TRUE( html.contains( "      <tr><td>Edited Data stops at:</td><td>7 cm </td></tr>\n" ) );
   // The fringes at 6.9 cm: 2 + 4 * 0.8
   EXPECT_EQ( html.count( "<td>5.200000 OD</td>" ), 3 );
   EXPECT_TRUE( html.contains( "<td>1.00000e+09</td><td>30000.0</td></tr>" ) );
   EXPECT_TRUE( html.endsWith( "    </table>\n  </body>\n</html>\n" ) );
   EXPECT_EQ( US_GmpEditCalc::datasetInfoFileName( "Run-IP.26121314330.IP.2.A.660.xml" ), "dsinfo.2A660.dataset_info.html" );
}
