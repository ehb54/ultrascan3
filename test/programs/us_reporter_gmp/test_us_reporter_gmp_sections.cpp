//! \file test_us_reporter_gmp_sections.cpp
// What the GMP report shows: its options, scan exclusions, dropped triples,
// simulation ranges and the run each triple is read from.

#include "us3_gui_test_main.h"

#include <QSharedPointer>
#include <QTextDocument>

#include "scripted_db.h"
#include "us_reporter_gmp.h"
#include "us_session.h"

namespace
{
using Texts  = QMap<QString, QString>;
using Nested = QMap<QString, Texts>;
using Ranges = QMap<QString, QStringList>;
using R      = US_ReporterGMP;

// Private members, through explicit instantiation, for which access is not checked.
template <typename Tag, typename Tag::type Member> struct Reach
{
      friend typename Tag::type reach( Tag )
      {
         return Member;
      }
};

#define REACH( Name, Member, ... )                                                                                                 \
   struct Name                                                                                                                     \
   {                                                                                                                               \
         using type = __VA_ARGS__;                                                                                                 \
         friend type reach( Name );                                                                                                \
   };                                                                                                                              \
   template struct Reach<Name, &US_ReporterGMP::Member>

REACH( Excluded, display_scan_excls, QString ( R::* )( QList<int>, QList<int>, QList<int>, int, bool&, QString ) );
REACH( Status, parse_autoflowStatus_json, Nested ( R::* )( const QString, QString ) );
REACH( Lists, readReportLists, bool ( R::* )( QXmlStreamReader&, Texts&, Texts& ) );
REACH( Dropped, buildDroppedTriplesList, QStringList ( R::* )( IUS_DB2*, Texts ) );
REACH( Combined, parse_comb_plots_json, Nested ( R::* )( const QString ) );
REACH( Described, parse_models_desc_json, Texts ( R::* )( const QString, const QString ) );
REACH( GenMask, parse_edited_gen_mask_json, void ( R::* )( const QString, R::GenReportMaskStructure& ) );
REACH( TripleMask, parse_edited_perChan_mask_json, void ( R::* )( const QString, R::PerChanReportMaskStructure& ) );
REACH( ChannelMask, parse_edited_perChan_mask_json_abde, void ( R::* )( const QString, R::PerChanReportMaskStructureABDE& ) );
REACH( MwlMask, parse_edited_perChan_mask_json_velmwl, void ( R::* )( const QString, R::PerChanReportMaskStructureVelMwl& ) );
REACH( PlotMask, parse_edited_combPlots_mask_json, void ( R::* )( const QString, R::CombPlotsReportMaskStructure& ) );
REACH( MiscMask, parse_edited_misc_mask_json, void ( R::* )( const QString, R::MiscReportMaskStructure& ) );
REACH( File, FileName, QString R::* );
REACH( FileFor, get_filename, QString ( R::* )( QString ) );
REACH( Header, html_header, QString ( R::* )( QString, QString, US_DataIO::EditedData* ) );
REACH( Group, get_replicate_group_number, QString ( R::* )( QString ) );
REACH( SimRanges, find_sim_ranges, Ranges ( R::* )( QString, QString ) );
REACH( CustomGrid, isCustomGidModel, bool ( R::* )( QString ) );
REACH( Convert, convert_ranges, QString ( R::* )( QStringList, double ) );
REACH( ConvertAll, convert_ranges_global, void ( R::* )( Texts&, double ) );

QString text( const QString& html )
{
   QTextDocument document;
   document.setHtml( html );
   return document.toPlainText().simplified();
}
} // namespace

class TestReporterGmpSections : public QObject
{
      Q_OBJECT

   private:
      Script script;

   private slots:
      void init()
      {
         script = Script();
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>( new ScriptedProvider( script ) ) );
      }

      void cleanup()
      {
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>() );
      }

      void the_report_counts_the_scans_that_were_used()
      {
         US_ReporterGMP window;
         window.chndescs_alt = QStringList{ "2A:UV/vis.:s1", "2A:Interf.:s1", "3B:UV/vis.:s2", "4A:UV/vis.:s3" };
         const QList<int> begin{ 0, 1, 4, 5 }, nth{ 1, 1, 3, 0 }, end{ 0, 0, 2, 10 };
         bool             any = false;
         const QString    uv  = text( ( window.*reach( Excluded() ) )( begin, nth, end, 20, any, "UV/vis" ) );
         QVERIFY( any );
         // Scans 6, 9, 12, 15 and 18 of 3B; an every-Nth of 0 is an old profile's "every scan".
         QVERIFY2( uv.endsWith( "# Remaining Scans: 2A 0 1 0 20 3B 4 3 2 5 4A 5 1 10 5" ), qPrintable( uv ) );

         any                        = false;
         const QString interference = text( ( window.*reach( Excluded() ) )( begin, nth, end, 20, any, "Interf" ) );
         QVERIFY( any );
         QVERIFY2( interference.endsWith( "# Remaining Scans: 2A 1 1 0 19" ), qPrintable( interference ) );
      }

      void no_exclusion_is_reported_when_every_scan_is_used()
      {
         US_ReporterGMP window;
         window.chndescs_alt = QStringList{ "2A:UV/vis.:s1", "2A:Interf.:s1" };
         bool any            = false;
         // The other optics have an exclusion, which is not this section's.
         ( window.*reach( Excluded() ) )( { 0, 3 }, { 1, 1 }, { 0, 0 }, 20, any, "UV/vis" );
         QVERIFY( !any );
      }

      void sections_are_shown_as_chosen()
      {
         US_ReporterGMP                         window;
         US_ReporterGMP::GenReportMaskStructure mask;
         const auto parse = [&]( const QString& json ) { ( window.*reach( GenMask() ) )( json, mask ); };
         parse( R"({"Protocol":"2","Cells":"0","Solutions Info":[{"Buffer":"0","Analyte":"2"}],)"
                R"("Analysis Profile":[{"General":{"Job":"2","Wait":"0"},"2DSA":{"s min":"2","s max":"2"},"PCSA":{"x":"0"}}]})" );
         const QMap<QString, bool> parts{
            { "Protocol", true }, { "Cells", false }, { "Solutions Info", true }, { "Analysis Profile", true }
         };
         QCOMPARE( mask.ShowReportParts, parts );
         QCOMPARE( mask.ShowSolutionParts, ( Texts{ { "Buffer", "0" }, { "Analyte", "2" } } ) );
         QCOMPARE( mask.ShowAnalysisGenParts, ( Texts{ { "Job", "2" }, { "Wait", "0" } } ) );
         QCOMPARE( mask.ShowAnalysis2DSAParts, ( Texts{ { "s min", "2" }, { "s max", "2" } } ) );
         QCOMPARE( mask.ShowAnalysisPCSAParts, ( Texts{ { "x", "0" } } ) );
         QCOMPARE( mask.has_anagen_items, 1 );
         QCOMPARE( mask.has_ana2dsa_items, 2 );
         QCOMPARE( mask.has_anapcsa_items, 0 );

         // Nothing chosen inside a section hides it, and nothing of the earlier choice is left.
         parse( R"({"Solutions Info":[{"Buffer":"0"}],"Analysis Profile":[{"PCSA":{"x":"0"}}]})" );
         QCOMPARE( mask.ShowReportParts, ( QMap<QString, bool>{ { "Solutions Info", false }, { "Analysis Profile", false } } ) );
         QCOMPARE( mask.ShowSolutionParts, ( Texts{ { "Buffer", "0" } } ) );
         QVERIFY( mask.ShowAnalysisGenParts.isEmpty() && mask.ShowAnalysis2DSAParts.isEmpty() );
         QCOMPARE( mask.has_anagen_items + mask.has_ana2dsa_items + mask.has_anapcsa_items, 0 );
      }

      void miscellaneous_parts_are_shown_as_chosen()
      {
         US_ReporterGMP                          window;
         US_ReporterGMP::MiscReportMaskStructure mask;
         ( window.*reach( MiscMask() ) )( R"({"Old":"2"})", mask );
         ( window.*reach( MiscMask() ) )( R"({"User Interactions":"2","Averages":"0","Other":["2"]})", mask );
         QCOMPARE( mask.ShowMiscParts, ( QMap<QString, bool>{ { "User Interactions", true }, { "Averages", false } } ) );
      }

      void a_triples_parts_are_shown_as_chosen()
      {
         US_ReporterGMP                             window;
         US_ReporterGMP::PerChanReportMaskStructure mask;
         const QString                              model =
            R"({"RMSD":"2","Intensity":"0","Plots":{"Residuals":"2","Noise":"0"},)"
            R"("Pseudo3d Distributions":{"s-ff0":"2","s-D":"2"},"Individual Combined Distributions":{"s,1:3":"2","D,1:3":"0"}})";
         ( window.*reach( TripleMask() ) )( QString( R"({"Channel 2A-UV":[{"280 nm":{"2DSA-IT x":%1}}],)"
                                                     R"("Channel 3B-Interf.":[{"660 nm":{"PCSA y":{"RMSD":"0"}}}]})" )
                                               .arg( model ),
                                            mask );
         QCOMPARE( mask.ShowChannelParts, ( QMap<QString, bool>{ { "Channel 2A-UV", true }, { "Channel 3B-Interf.", false } } ) );
         QCOMPARE( mask.ShowTripleModelParts.keys(), ( QStringList{ "2A280", "3BInterference" } ) );
         QCOMPARE( mask.ShowTripleModelParts["2A280"]["2DSA-IT"], ( Texts{ { "RMSD", "2" }, { "Intensity", "0" } } ) );
         QCOMPARE( mask.ShowTripleModelParts["3BInterference"]["PCSA"], ( Texts{ { "RMSD", "0" } } ) );
         QCOMPARE( mask.ShowTripleModelPlotParts["2A280"]["2DSA-IT"], ( Texts{ { "Residuals", "2" }, { "Noise", "0" } } ) );
         QCOMPARE( mask.ShowTripleModelPseudo3dParts["2A280"]["2DSA-IT"], ( Texts{ { "s-ff0", "2" }, { "s-D", "2" } } ) );
         QCOMPARE( mask.ShowTripleTypeModelRangeIndividualCombo["2A280"]["2DSA-IT"],
                   ( Texts{ { "s,1:3", "2" }, { "D,1:3", "0" } } ) );
         QCOMPARE( mask.has_tripleModel_items["2A280"]["2DSA-IT"], 1 );
         QCOMPARE( mask.has_tripleModelPlot_items["2A280"]["2DSA-IT"], 1 );
         QCOMPARE( mask.has_tripleModelPseudo3d_items["2A280"]["2DSA-IT"], 2 );
         QCOMPARE( mask.has_tripleModelIndCombo_items["2A280"]["2DSA-IT"], 1 );
         QVERIFY( !mask.has_tripleModel_items.contains( "3BInterference" ) );

         ( window.*reach( TripleMask() ) )( "{}", mask );
         QVERIFY( mask.ShowChannelParts.isEmpty() && mask.ShowTripleModelParts.isEmpty() && mask.has_tripleModel_items.isEmpty() );
         QVERIFY( mask.ShowTripleModelPlotParts.isEmpty() && mask.has_tripleModelPlot_items.isEmpty() );
         QVERIFY( mask.ShowTripleModelPseudo3dParts.isEmpty() && mask.has_tripleModelPseudo3d_items.isEmpty() );
         QVERIFY( mask.ShowTripleTypeModelRangeIndividualCombo.isEmpty() && mask.has_tripleModelIndCombo_items.isEmpty() );
      }

      void a_channel_is_shown_when_any_of_its_parts_is()
      {
         US_ReporterGMP                                 window;
         US_ReporterGMP::PerChanReportMaskStructureABDE mask;
         const QString                                  json  = R"({"2A":[{"Table":"0","Plot":"2"}],"3A":[{"Table":"0"}]})";
         const auto                                     check = [&]()
         {
            QCOMPARE( mask.ShowChannelParts, ( QMap<QString, bool>{ { "2A", true }, { "3A", false } } ) );
            QCOMPARE( mask.ShowChannelItemParts["2A"], ( Texts{ { "Table", "0" }, { "Plot", "2" } } ) );
            QCOMPARE( mask.ShowChannelItemParts.size(), 2 );
         };
         ( window.*reach( ChannelMask() ) )( R"({"9A":[{"Table":"2"}]})", mask );
         ( window.*reach( ChannelMask() ) )( json, mask );
         check();
         mask = {};
         ( window.*reach( MwlMask() ) )( json, mask );
         check();
      }

      void combined_plots_are_shown_as_chosen()
      {
         US_ReporterGMP                               window;
         US_ReporterGMP::CombPlotsReportMaskStructure mask;
         ( window.*reach( PlotMask() ) )( R"({"s":[{"2DSA-IT":"2","PCSA-SL":"2"}],"D":[{"2DSA-IT":"0"}]})", mask );
         QCOMPARE( mask.ShowCombPlotParts["s"], ( Texts{ { "2DSA-IT", "2" }, { "PCSA", "2" } } ) );
         QCOMPARE( mask.ShowCombPlotParts["D"], ( Texts{ { "2DSA-IT", "0" } } ) );
         QCOMPARE( mask.has_combo_plots, 2 );
         ( window.*reach( PlotMask() ) )( "{}", mask );
         QVERIFY( mask.ShowCombPlotParts.isEmpty() );
         QCOMPARE( mask.has_combo_plots, 0 );
      }

      void plot_parameters_and_models_are_read()
      {
         US_ReporterGMP window;
         const Nested   plots =
            ( window.*reach( Combined() ) )( R"({"s,2DSA":[{"min":"1","max":"9"},{"wt":"0.5"}],"D,PCSA":[{"min":"2"}]})" );
         QCOMPARE(
            plots,
            ( Nested{ { "s,2DSA", { { "min", "1" }, { "max", "9" }, { "wt", "0.5" } } }, { "D,PCSA", { { "min", "2" } } } } ) );
         QVERIFY( ( window.*reach( Combined() ) )( "" ).isEmpty() );

         const QString models =
            R"({"2DSA_IT":[{"modelID":"7","modelGUID":"g7","editeddataID":"3"}],"2DSA_MC":[{"modelID":"8","modelGUID":"g8"}],)"
            R"("PCSA":[{"modelID":"9","modelGUID":"g9"},{"modelID":"10","modelGUID":"g10"}],"GA":[{"modelID":"11"}]})";
         QCOMPARE( ( window.*reach( Described() ) )( models, "modelID" ),
                   ( Texts{ { "2DSA-IT", "7" }, { "2DSA-MC", "8" }, { "PCSA", "10" }, { "eID", "3" } } ) );
         QCOMPARE( ( window.*reach( Described() ) )( models, "modelGUID" ),
                   ( Texts{ { "2DSA-IT", "g7" }, { "2DSA-MC", "g8" }, { "PCSA", "g9" }, { "eID", "3" } } ) );
      }

      void a_stage_record_is_read_whole()
      {
         US_ReporterGMP window;
         const Nested   all = ( window.*reach( Status() ) )(
            R"({"Person":[{"ID":"9","lname":"L"},{"fname":"F"}],"RefScan":"manual","Comment when SAVED":"saved","Comment":"why",)"
              R"("Dropped":[{"Triples":"2A"}],"DroppedItems":[{"Channels":"2A,3A"}],"ScanDifference":["2A: 90 of 100","3A: 80 of 100"],)"
              R"("Meniscus":[{"2 / A / 280":"manual"}],"Remote Operation":"STOP","Unknown":"x"})",
            "" );
         QCOMPARE( all,
                   ( Nested{ { "Person", { { "ID", "9" }, { "lname", "L" }, { "fname", "F" } } },
                             { "RefScan", { { "type", "manual" } } },
                             { "Comment when SAVED", { { "comment_when_saved", "saved" } } },
                             { "Comment", { { "comment", "why" } } },
                             { "Dropped", { { "Triples", "2A" } } },
                             { "DroppedItems", { { "Channels", "2A,3A" } } },
                             { "ScanDifference", { { "0", "2A: 90 of 100" }, { "1", "3A: 80 of 100" } } },
                             { "Meniscus", { { "2 / A / 280", "manual" } } },
                             { "Remote Operation", { { "type", "STOP" } } } } ) );
      }

      void dropped_triples_come_from_each_channels_report_items()
      {
         US_ReporterGMP   window;
         QXmlStreamReader xml(
            QString( "<p><channel_parms channel=\"2A\" chandesc=\"2A:UV/vis.:s\" load_volume=\"460\" report_id=\"5,6\"/>"
                     "<channel_parms channel=\"3A\" chandesc=\"3A:Interf.:s\" load_volume=\"460\" report_id=\"7\"/>"
                     "<channel_parms channel=\"4A\" chandesc=\"4A:UV/vis.:s\" load_volume=\"460\"/>"
                     "<channel_parms channel=\"5A\" chandesc=\"5A:UV/vis.:s\" report_id=\"8\"/><p_2dsa></p_2dsa>"
                     "<channel_parms channel=\"6A\" chandesc=\"6A:UV/vis.:s\" load_volume=\"460\" report_id=\"9\"/></p>" ) );
         Texts uv, interference;
         QVERIFY( ( window.*reach( Lists() ) )( xml, uv, interference ) );
         QCOMPARE( uv, ( Texts{ { "2A", "5,6" } } ) );
         QCOMPARE( interference, ( Texts{ { "3A", "7" } } ) );
         QXmlStreamReader broken( QString( "<p><channel_parms" ) );
         QVERIFY( !( window.*reach( Lists() ) )( broken, uv, interference ) );

         const auto item = []( const char* wavelength, const char* dropped )
         { return Script::Rows{ { 0, 0, 0, 0, 0, wavelength, 0, 0, 0, dropped } }; };
         script.rows["get_report_info_by_id 5"] = item( "280", "YES" );
         script.rows["get_report_info_by_id 6"] = item( "260", "NO" );
         script.rows["get_report_info_by_id 7"] = item( "660", "YES" );
         ScriptedDb db( script );
         QCOMPARE( ( window.*reach( Dropped() ) )( &db, Texts{ { "2A", "5,6" }, { "3A", "7" }, { "4A", "99" } } ),
                   ( QStringList{ "2A.280", "3A.660" } ) );
      }

      void each_optics_reads_its_own_run()
      {
         US_ReporterGMP window;
         const auto     file     = [&]( const QString& triple ) { return ( window.*reach( FileFor() ) )( triple ); };
         window.*reach( File() ) = "Run-1-IP,Run-1-RI";
         QCOMPARE( file( "2A.280" ), QString( "Run-1-RI" ) );
         QCOMPARE( file( "2A.Interference" ), QString( "Run-1-IP" ) );
         window.*reach( File() ) = "Run-1-RI";
         QCOMPARE( file( "2A.Interference" ), QString( "Run-1-RI" ) );
         // A single run ID may contain both optics codes without being a list.
         window.*reach( File() ) = "Run-IP-control-RI";
         QCOMPARE( file( "2A.Interference" ), QString( "Run-IP-control-RI" ) );
         window.*reach( File() ) = "Run-2-RI,Run-2-IP";
         QCOMPARE( file( "2A.Interference" ), QString( "Run-2-IP" ) );
         QCOMPARE( file( "2A.280" ), QString( "Run-2-RI" ) );
      }

      void simulation_ranges_are_the_profiles()
      {
         US_ReporterGMP window;
         window.cAP2.parms.clear();
         window.cAPp.parms.clear();
         US_AnaProfile::AnaProf2DSA::Parm2DSA two;
         two.channel = "2A:UV/vis.";
         two.s_min = 1, two.s_max = 10.5, two.k_min = 1.25, two.k_max = 4;
         two.cust_grid = two.cgrid_name = "";
         window.cAP2.parms << two;
         two.channel   = "3A:UV/vis.";
         two.s_max     = 20;
         two.cust_grid = "g", two.cgrid_name = "grid";
         window.cAP2.parms << two;
         two.channel    = "4A:UV/vis.";
         two.cgrid_name = "";
         window.cAP2.parms << two;
         US_AnaProfile::AnaProfPCSA::ParmPCSA curve;
         curve.channel = "2A:UV/vis.";
         curve.x_min = 2, curve.x_max = 8, curve.y_min = 0.5, curve.y_max = 3;
         window.cAPp.parms << curve;

         const auto ranges = [&]( const QString& channel, const QString& model )
         { return ( window.*reach( SimRanges() ) )( channel, model ); };
         QCOMPARE( ranges( "2A", "2DSA-IT" ), ( Ranges{ { "s_ranges", { "1", "10.5" } }, { "k_ranges", { "1.25", "4" } } } ) );
         QCOMPARE( ranges( "3A", "2DSA-MC" ).value( "s_ranges" ), ( QStringList{ "1", "20" } ) );
         QCOMPARE( ranges( "2A", "PCSA" ), ( Ranges{ { "s_ranges", { "2", "8" } }, { "y_ranges", { "0.5", "3" } } } ) );
         QVERIFY( ranges( "9A", "2DSA" ).isEmpty() && ranges( "9A", "PCSA" ).isEmpty() && ranges( "2A", "GA" ).isEmpty() );
         QVERIFY( !( window.*reach( CustomGrid() ) )( "2A" ) );
         QVERIFY( ( window.*reach( CustomGrid() ) )( "3A" ) );
         QVERIFY( !( window.*reach( CustomGrid() ) )( "4A" ) );
      }

      void ranges_are_converted_and_nothing_else()
      {
         US_ReporterGMP window;
         QCOMPARE( ( window.*reach( Convert() ) )( { "1:2.5", "3:4" }, 10 ), QString( "10:25,30:40" ) );
         Texts plot{ { "Plot Maximum:", "20" }, { "Plot Minimum:", "0.5" }, { "Gaussian Smoothing:", "0.3" } };
         ( window.*reach( ConvertAll() ) )( plot, 10 );
         QCOMPARE( plot, ( Texts{ { "Plot Maximum:", "200" }, { "Plot Minimum:", "5" }, { "Gaussian Smoothing:", "0.3" } } ) );
      }

      void the_heading_identifies_the_edited_dataset()
      {
         US_ReporterGMP        window;
         US_DataIO::EditedData data;
         data.runID = "Run-7", data.cell = "2", data.channel = "B", data.wavelength = "260", data.editID = "E12";
         const QString header = ( window.*reach( Header() ) )( "Run-7 E12", "2DSA-IT Analysis", &data );
         QVERIFY( header.startsWith( "<?xml version=\"1.0\"?>" ) );
         QVERIFY( header.contains( "<head>" ) );
         QVERIFY( header.contains( "<title> Run-7 E12 </title>" ) );
         const QString all = text( header );
         QCOMPARE(
            QString( all ).replace( QChar( 0xA0 ), ' ' ).simplified(),
            QString( "2DSA-IT Analysis Data Report for Run \"Run-7\", Cell 2, Channel B, Wavelength 260, Edited Dataset E12" ) );
         window.chndescs_alt = QStringList{ "2A:x", "2B:x", "3A:x" };
         window.replicates   = QList<int>{ 0, 2, 5 };
         QCOMPARE( ( window.*reach( Group() ) )( "2B:x" ), QString( "2" ) );
         QCOMPARE( ( window.*reach( Group() ) )( "3A:x" ), QString( "5" ) );
         QVERIFY( ( window.*reach( Group() ) )( "9A:x" ).isEmpty() );
      }
};

US3_GUI_TEST_MAIN( TestReporterGmpSections )
#include "test_us_reporter_gmp_sections.moc"
