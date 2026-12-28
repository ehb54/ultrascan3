//! \file test_us_reporter_gmp_results.cpp
// What the GMP report says about results: the comparison with the profile's
// targets, integration results, replicate averages, missing models and
// failed analyses.

#include "us3_gui_test_main.h"

#include <QJsonDocument>
#include <QSharedPointer>
#include <QTextDocument>
#include <QTreeWidget>
#include <cmath>

#include "scripted_db.h"
#include "us_reporter_gmp.h"
#include "us_session.h"

namespace
{
using Texts = QMap<QString, QString>;
using Lists = QMap<QString, QStringList>;
using R     = US_ReporterGMP;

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

REACH( Results, report_results, US_ReportResults R::* );
REACH( Info, distrib_info, QString ( R::* )( Texts& ) );
REACH( Model, model, US_Model R::* );
REACH( Used, model_used, US_Model R::* );
REACH( Raw, rdata, US_DataIO::RawData* R::* );
REACH( Rmsd, rmsd_global, QString R::* );
REACH( ConstVbar, cnstvb, bool R::* );
REACH( ConstRatio, cnstff, bool R::* );
REACH( Dmga, is_dmga_mc, bool R::* );
REACH( RunName, runName, QString R::* );
REACH( RunId, runID, QString R::* );
REACH( Source, dataSource, QString R::* );
REACH( Simulated, simulatedData, bool R::* );
REACH( Intensity, intensityRIMap, Texts R::* );
REACH( Sim, simparams, US_SimulationParameters R::* );
REACH( Averages, calc_replicates_averages, QString ( R::* )() );
REACH( Existing, Triple_to_Models, Lists R::* );
REACH( Missing, Triple_to_ModelsMissing, Lists R::* );
REACH( Failed, Triple_to_FailedStage, Texts R::* );
REACH( DroppedList, droppedTriplesList, QStringList R::* );
REACH( Gmp, GMP_report, bool R::* );
REACH( CheckMissing, check_for_missing_models, void ( R::* )() );
REACH( MissingText, missing_models_msg, QString ( R::* )() );
REACH( MissingTable, compose_html_failed_stage_missing_models, QString ( R::* )() );
REACH( CheckFailed, check_failed_triples, void ( R::* )() );
REACH( Requests, analysisIDs, QString R::* );
REACH( CheckModels, check_models, void ( R::* )( int ) );
REACH( Names, Array_of_tripleNames, QVector<QString> R::* );
REACH( AbdeInfo, distrib_info_abde, QString ( R::* )( QString& ) );
REACH( AbdeHeader, html_header_abde, QString ( R::* )( QString, QString, QString ) );
REACH( AbdePercents, abde_ranges_percents, QMap<QString, QMap<QString, QMap<QString, double>>> R::* );
REACH( AbdeData, abde_data_per_channel, QMap<QString, QMap<QString, QVector<QVector<double>>>> R::* );
REACH( AbdeSignals, abde_selected_signals, Lists R::* );
REACH( AbdeEdited, editing_time_abde, QString R::* );
REACH( AbdeAnalysed, analysis_time_abde, QString R::* );
REACH( MwlInfo, distrib_info_velmwl, QString ( R::* )( const QString&, const QList<US_Model>&, const QStringList&, bool ) );
REACH( MwlHeader, html_header_velmwl, QString ( R::* )( QString, QString, QString ) );
REACH( MwlEdited, editing_time_velmwl, QString R::* );
REACH( MwlSpecies, velmwl_chan_selected_species, Lists R::* );
REACH( Pretty, prettify_abde_sample_name, QString ( R::* )( Texts&, QString ) );
REACH( TreeText, tree_to_json, QString ( R::* )( QMap<QString, QTreeWidgetItem*> ) );
REACH( Operators, get_assigned_oper_revs, QString ( R::* )( QJsonDocument ) );

QString text( const QString& html )
{
   QTextDocument document;
   document.setHtml( html );
   return document.toPlainText().simplified();
}

US_ReportGMP::ReportItem item( const QString& type,
                               const QString& method,
                               double         low,
                               double         high,
                               double         percent,
                               double         tolerance )
{
   US_ReportGMP::ReportItem i;
   i.type = type, i.method = method, i.range_low = low, i.range_high = high;
   i.total_percent = percent, i.tolerance = tolerance, i.integration_val = 0.5;
   i.integration_val_sim = i.total_percent_sim = -1;
   return i;
}

US_Model::SimulationComponent component( double s, double D, double mw, double ratio, double vbar, double concentration )
{
   US_Model::SimulationComponent c;
   c.s = s, c.D = D, c.mw = mw, c.f_f0 = ratio, c.vbar20 = vbar, c.signal_concentration = concentration;
   return c;
}

// A report on triple 2A280 whose every check passes: total 0.8 (target 0.4 x 2),
// 75% of it at 4 S and 25% at 8 S.
struct ReportedTriple
{
      US_ReporterGMP     window;
      US_DataIO::RawData raw;
      Texts              info{ { "triple_name", "2.A.280" } };

      explicit ReportedTriple( Script& script )
      {
         script.rows["get_abstractCenterpiece_names"]  = { { "3", "Other" }, { "4", "Standard" } };
         script.rows["get_abstractCenterpiece_info 4"] = { { 0, "Standard", 0, "7.09", 0, 0, "1.2", "2.5" } };

         US_Model m;
         m.description     = "Run-1.2A280.e1_a1_2DSA-IT_i1.model";
         m.timeCreated     = "2026-01-02 03:04:05";
         m.editDataUpdated = "2026-01-01 01:02:03";
         m.variance        = 0.000025;
         m.meniscus        = 6.0;
         m.components      = { component( 4e-13, 6e-7, 60000, 1.2, 0.72, 0.6 ), component( 8e-13, 4e-7, 180000, 1.6, 0.74, 0.2 ) };
         window.*reach( Used() )                   = m;
         m.components[0].s                         = 3e-13;
         window.*reach( Model() )                  = m;
         window.*reach( Rmsd() )                   = "0.004";
         window.*reach( Source() )                 = "INTENSITY";
         window.*reach( RunName() )                = "Run-1";
         window.*reach( RunId() )                  = "77";
         window.*reach( ConstVbar() )              = true;
         window.*reach( ConstRatio() )             = false;
         window.*reach( Dmga() )                   = false;
         window.*reach( Simulated() )              = false;
         window.*reach( Intensity() )              = Texts{ { "2A280", "900" }, { "3B260", "100" } };
         ( window.*reach( Sim() ) ).rotorcoeffs[0] = 1e-5;
         ( window.*reach( Sim() ) ).rotorcoeffs[1] = 1e-10;

         raw.scanData.resize( 2 );
         raw.scanData[0].seconds = 60;
         raw.scanData[1].seconds = 7200;
         window.*reach( Raw() )  = &raw;

         window.currProto.rpSpeed.ssteps.resize( 1 );
         window.currProto.rpSpeed.ssteps[0].speed = 10000;
         window.currProto.rpCells.used.resize( 2 );
         window.currProto.rpCells.used[0].cell        = 1;
         window.currProto.rpCells.used[0].centerpiece = "Other";
         window.currProto.rpCells.used[1].cell        = 2;
         window.currProto.rpCells.used[1].centerpiece = "Standard";

         window.chndescs_alt            = QStringList{ "1A:UV/vis.:s1", "2A:UV/vis.:s2" };
         window.currAProf.pchans        = QStringList{ "1A", "2A" };
         window.currAProf.lc_ratios     = { 1, 2 };
         window.currAProf.l_volumes     = { 1, 415 };
         window.currAProf.lv_tolers     = { 1, 10 };
         US_ReportGMP& report           = window.ch_reports["2A:UV/vis.:s2"]["280"];
         report.tot_conc                = 0.4;
         report.tot_conc_tol            = 5;
         report.rmsd_limit              = 0.005;
         report.av_intensity            = 500;
         report.experiment_duration     = 7000;
         report.experiment_duration_tol = 10;
         report.reportItems             = { item( "s", "2DSA-IT", 3, 5, 70, 5 ),
                                            item( "s", "2DSA-IT", 7, 9, 70, 5 ),
                                            item( "D", "2DSA-IT", 3, 5, 25, 1 ),
                                            item( "s", "PCSA-SL", 3, 5, 75, 1 ) };
         show( { "Total Concentration",
                 "RMSD Limit",
                 "Experiment Duration",
                 "Minimum Intensity",
                 "Loading Volume",
                 "Integration Results" } );
      }

      US_ReportGMP& report()
      {
         return window.ch_reports["2A:UV/vis.:s2"]["280"];
      }
      void show( const QStringList& rows )
      {
         Texts& parts = window.perChanMask_edited.ShowTripleModelParts["2A280"]["2DSA-IT"];
         parts.clear();
         for ( const QString& row : rows )
         {
            parts[row] = "2";
         }
      }
      QString html()
      {
         return ( window.*reach( Info() ) )( info );
      }
      // The section after a heading
      QString after( const QString& heading )
      {
         const QString all = text( html() );
         return all.contains( heading ) ? all.section( heading, 1 ).trimmed() : QString();
      }
      QString comparison()
      {
         return after( "Comparison Between Run/Simulation Results and Report Parameters:" )
            .section( " Integration Results:", 0, 0 );
      }
};
} // namespace

class TestReporterGmpResults : public QObject
{
      Q_OBJECT

   private:
      Script script;

   private slots:
      void init()
      {
         script = Script();
         QVERIFY( QDir().mkpath( US_Settings::reportDir() ) );
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>( new ScriptedProvider( script ) ) );
      }

      void cleanup()
      {
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>() );
      }

      void a_models_summary_is_reported()
      {
         ReportedTriple t( script );
         const QString  all = text( t.html() );
         QVERIFY2( all.startsWith(
                      "Timestamps: Data Edited at: 2026-01-01 01:02:03 (UTC) Model Analysed at: 2026-01-02 03:04:05 (UTC) "
                      "Data Analysis Settings: Model Analysis: a1_2DSA-IT_i1 Number of Components: 2 "
                      "Residual RMS Deviation: 0.004 Model-reported RMSD: 0.005 "
                      "Weight Average s20,W: 5.0000e-13 Weight Average D20,W: 5.5000e-07 W.A. Molecular Weight: 9.0000e+04 "
                      "Weight Average f/f0: 1.3 Total Concentration: 8.0000e-01 Constant vbar20: 0.72 Distribution Information:" ),
                   qPrintable( all ) );
         QVERIFY( QFile::exists( US_Settings::reportDir() + "/Run-1-run77/Run-1_2A280_e1_a1_2DSA-IT_i1_model.pdf" ) );

         t.window.*reach( ConstVbar() )  = false;
         t.window.*reach( ConstRatio() ) = true;
         const QString ratio             = text( t.html() );
         QVERIFY2(
            ratio.contains( "9.0000e+04 Weight Average vbar20: 0.725 Total Concentration: 8.0000e-01 Constant f/f0: 1.2 Dist" ),
            qPrintable( ratio ) );
         t.window.*reach( ConstRatio() ) = false;
         const QString neither           = text( t.html() );
         QVERIFY2( neither.contains( "Weight Average f/f0: 1.3 Weight Average vbar20: 0.725 Total Concentration: 8.0000e-01 Dist" ),
                   qPrintable( neither ) );
         ( t.window.*reach( Used() ) ).variance = 0;
         QVERIFY( text( t.html() ).contains( "Model-reported RMSD: (none)" ) );
         ( t.window.*reach( Used() ) ).components.clear();
         QVERIFY( t.html().isEmpty() );
      }

      void reversible_associations_are_reported()
      {
         ReportedTriple        t( script );
         US_Model::Association two, three;
         two.k_d = 1e-6, two.k_off = 0.01, two.rcomps = { 0, 1 }, two.stoichs = { 2, -1 };
         three.k_d = 2e-6, three.k_off = 0.02, three.rcomps = { 0, 1, 2 }, three.stoichs = { 1, 1, -1 };
         ( t.window.*reach( Used() ) ).associations  = { two, three };
         ( t.window.*reach( Model() ) ).associations = { two, three };
         const QString all                           = text( t.html() );
         QVERIFY2( all.contains( "k_off Rate component 1 (none) component 2 1.0000e-06 1.0000e-02 "
                                 "component 1 component 2 component 3 2.0000e-06 2.0000e-02" ),
                   qPrintable( all ) );
      }

      void results_are_compared_with_the_targets()
      {
         ReportedTriple t( script );
         const QString  all = t.comparison();
         QCOMPARE( all,
                   QString( "Parameter: Target Value: Tolerance, %: Measured Value: PASSED ? "
                            "Total Concentration 0.8 (factor 2) 5% 8.0000e-01 YES RMSD limit 0.005 0.004 YES "
                            "Experiment Duration 1 h 57 m 10% 2 h 00 m YES Minimum Intensity 500 900 YES "
                            "Loading Volume 415 10% 414.69 YES" ) );
         const auto checks = ( t.window.*reach( Results() ) ).entries( "triple_checks" );
         QCOMPARE( checks.size(), 5 );
         const auto concentration = checks.at( 0 ).toObject();
         QCOMPARE( concentration.value( "check" ).toString(), QString( "total_concentration" ) );
         QCOMPARE( concentration.value( "target" ).toDouble(), 0.8 );
         QCOMPARE( concentration.value( "measured" ).toDouble(), 0.8 );
         QCOMPARE( concentration.value( "tolerance" ).toDouble(), 5.0 );
         const auto rmsd = checks.at( 1 ).toObject();
         QCOMPARE( rmsd.value( "rule" ).toString(), QString( "upper_limit" ) );
         QCOMPARE( rmsd.value( "target" ).toDouble(), 0.005 );
         QCOMPARE( rmsd.value( "measured" ).toDouble(), 0.004 );
         QVERIFY( rmsd.value( "tolerance" ).isNull() );
         QCOMPARE( checks.at( 2 ).toObject().value( "unit" ).toString(), QString( "s" ) );
         QCOMPARE( checks.at( 2 ).toObject().value( "measured" ).toDouble(), 7200.0 );
         QCOMPARE( checks.at( 3 ).toObject().value( "rule" ).toString(), QString( "exclusive_minimum" ) );
         QCOMPARE( checks.at( 4 ).toObject().value( "unit" ).toString(), QString( "uL" ) );
         for ( const auto& check : checks )
         {
            QCOMPARE( check.toObject().value( "passed" ), QJsonValue( true ) );
         }
      }

      void a_result_outside_its_target_fails()
      {
         ReportedTriple t( script );
         t.report().tot_conc            = 0.5;
         t.report().rmsd_limit          = 0.003;
         t.report().experiment_duration = 5000;
         t.report().av_intensity        = 900;
         t.window.currAProf.l_volumes   = { 415, 300 };
         const QString all              = t.comparison();
         QCOMPARE( all.count( " NO" ), 5 );
         const auto checks = ( t.window.*reach( Results() ) ).entries( "triple_checks" );
         QCOMPARE( checks.size(), 5 );
         for ( const auto& check : checks )
         {
            QCOMPARE( check.toObject().value( "passed" ), QJsonValue( false ) );
         }
         QCOMPARE( all.count( " YES" ), 0 );
      }

      void only_the_chosen_rows_are_compared_data()
      {
         QTest::addColumn<QString>( "row" );
         QTest::addColumn<QString>( "name" );
         QTest::newRow( "concentration" ) << "Total Concentration" << "Total Concentration 0.8";
         QTest::newRow( "rmsd" ) << "RMSD Limit" << "RMSD limit";
         QTest::newRow( "duration" ) << "Experiment Duration" << "Experiment Duration";
         QTest::newRow( "intensity" ) << "Minimum Intensity" << "Minimum Intensity";
         QTest::newRow( "volume" ) << "Loading Volume" << "Loading Volume";
      }

      void only_the_chosen_rows_are_compared()
      {
         QFETCH( QString, row );
         QFETCH( QString, name );
         ReportedTriple t( script );
         t.show( { row } );
         const QString all = t.comparison();
         QVERIFY2( all.section( "PASSED ? ", 1 ).startsWith( name ), qPrintable( all ) );
         QCOMPARE( all.count( " YES" ), 1 );
         const auto& results = t.window.*reach( Results() );
         QCOMPARE( results.entries( "triple_checks" ).size(), 1 );
         QVERIFY( results.entries( "integration" ).isEmpty() );
         QVERIFY( !text( t.html() ).contains( "Integration Results" ) );
         t.show( {} );
         QVERIFY( !text( t.html() ).contains( "Comparison Between" ) );
      }

      void intensity_is_compared_for_intensity_data_only()
      {
         ReportedTriple t( script );
         t.window.*reach( Source() ) = "DiskAUC:Absorbance";
         QVERIFY( !t.comparison().contains( "Minimum Intensity" ) );
         QVERIFY( t.comparison().contains( "Loading Volume" ) );
      }

      void a_triple_without_a_report_is_not_compared()
      {
         ReportedTriple t( script );
         t.window.chndescs_alt = QStringList{ "1A:UV/vis.:s1", "3A:UV/vis.:s2" };
         const QString all     = text( t.html() );
         QVERIFY( all.contains( "Total Concentration: 8.0000e-01" ) );
         QVERIFY( !all.contains( "Comparison Between" ) && !all.contains( "Integration Results" ) );
      }

      void an_unknown_centerpiece_has_no_loading_volume()
      {
         ReportedTriple t( script );
         t.window.currProto.rpCells.used[1].centerpiece = "Missing";
         const QString all                              = t.comparison();
         QVERIFY2( all.endsWith( "Loading Volume 415 10% 0 NO" ), qPrintable( all ) );
      }

      void each_range_is_compared_with_its_target()
      {
         ReportedTriple t( script );
         const QString  all = t.after( "Integration Results: Fraction of Total Concentration:" );
         QCOMPARE(
            all,
            QString(
               "Type: Range: weight Avg.: Integration from Model (target): Fraction % from Model (target): Tolerance, %: PASSED ? "
               "s [3 - 5] 4.0000e-13 6.0000e-01 (0.5) 75.00% (70%) 5 YES "
               "s [7 - 9] 8.0000e-13 2.0000e-01 (0.5) 25.00% (70%) 5 NO "
               "D [3 - 5] 4.0000e-07 2.0000e-01 (0.5) 25.00% (25%) 1 YES" ) );
         const auto entries = ( t.window.*reach( Results() ) ).entries( "integration" );
         QCOMPARE( entries.size(), 3 );
         const auto first = entries.at( 0 ).toObject();
         QCOMPARE( first.value( "method" ).toString(), QString( "2DSA-IT" ) );
         QCOMPARE( first.value( "weight_average" ).toDouble(), 4e-13 );
         QCOMPARE( first.value( "integration_model" ).toDouble(), 0.6 );
         QCOMPARE( first.value( "integration_target" ).toDouble(), 0.5 );
         QCOMPARE( first.value( "fraction_model" ).toDouble(), 75.0 );
         QCOMPARE( first.value( "fraction_target" ).toDouble(), 70.0 );
         QCOMPARE( first.value( "tolerance" ).toDouble(), 5.0 );
         QCOMPARE( first.value( "passed" ), QJsonValue( true ) );
         QCOMPARE( entries.at( 1 ).toObject().value( "passed" ), QJsonValue( false ) );
         QCOMPARE( entries.at( 2 ).toObject().value( "weight_average" ).toDouble(), 4e-7 );

         // Kept for the replicate averages, for this model's items only.
         const QVector<US_ReportGMP::ReportItem>& items = t.report().reportItems;
         QCOMPARE( items[0].total_percent_sim, 75.0 );
         QCOMPARE( items[0].integration_val_sim, 0.6 );
         QCOMPARE( items[0].passed, QString( "YES" ) );
         QCOMPARE( items[1].passed, QString( "NO" ) );
         QCOMPARE( items[3].total_percent_sim, -1.0 );

         t.report().reportItems = { item( "s", "PCSA-SL", 3, 5, 75, 1 ) };
         QVERIFY( !text( t.html() ).contains( "Integration Results" ) );
      }

      void replicates_are_averaged_by_wavelength()
      {
         US_ReporterGMP window;
         window.chndescs_alt          = QStringList{ "1A:UV/vis.:s1", "2A:UV/vis.:s2", "3A:UV/vis.:s3" };
         window.currAProf.pchans      = QStringList{ "1A", "2A", "3A" };
         window.currAProf.wvl_not_run = { "", "", "260" };
         window.replicates            = QList<int>{ 4, 4, 4 };
         const auto put               = [&]( int channel, const QString& wavelength, double value, double percent )
         {
            US_ReportGMP&            report = window.ch_reports[window.chndescs_alt[channel]][wavelength];
            US_ReportGMP::ReportItem i      = item( "s", "2DSA-IT", 3, 5, 70, 5 );
            i.integration_val_sim           = value;
            i.total_percent_sim             = percent;
            report.reportItems              = { i };
            report.integration_results_mask = true;
         };
         // Standard deviations divide by the number of members.
         put( 0, "280", 0.5, 70 );
         put( 1, "280", 0.7, 80 );
         put( 2, "280", 0.6, 90 );
         put( 0, "260", 0.4, 72 );
         put( 2, "260", 0.4, 10 );
         window.ch_reports["2A:UV/vis.:s2"]["260"].integration_results_mask = false;
         window.channdesc_to_overlapping_wvls["1A:UV/vis.:s1"] =
            QStringList{ "1A.260", "2A.260", "3A.260", "1A.280", "2A.280", "3A.280" };

         const QString all = text( ( window.*reach( Averages() ) )() );
         QCOMPARE( all,
                   QString( "Replicate Groups Averaging Results: Replicate Group #4: [Channels: 1A,2A,3A (UV/vis.)] "
                            "Subgroup #1: [Triples: 1A.260] "
                            "Type: Method: Range: Av. Integration, Model (target): St. Dev.: Av. Fraction %, Model (target): St. "
                            "Dev.: Tol.%: PASSED? "
                            "s 2DSA-IT [3 - 5] 4.0000e-01 (0.5) N/A 72.00% (70.00%) N/A 5 YES "
                            "Subgroup #2: [Triples: 1A.280,2A.280,3A.280] "
                            "Type: Method: Range: Av. Integration, Model (target): St. Dev.: Av. Fraction %, Model (target): St. "
                            "Dev.: Tol.%: PASSED? "
                            "s 2DSA-IT [3 - 5] 6.0000e-01 (0.5) 8.16e-02 80.00% (70.00%) 8.16% 5 NO" ) );
         const auto groups = ( window.*reach( Results() ) ).entries( "replicate_average" );
         QCOMPARE( groups.size(), 2 );
         const auto single = groups.at( 0 ).toObject();
         QCOMPARE( single.value( "triples" ).toArray().size(), 1 );
         QVERIFY( single.value( "integration_stdev" ).isNull() );
         QVERIFY( single.value( "fraction_stdev" ).isNull() );
         QCOMPARE( single.value( "passed" ), QJsonValue( true ) );
         const auto pooled = groups.at( 1 ).toObject();
         QCOMPARE( pooled.value( "triples" ).toArray().size(), 3 );
         QCOMPARE( pooled.value( "group" ).toInt(), 4 );
         QCOMPARE( pooled.value( "integration_model_avg" ).toDouble(), 0.6 );
         QCOMPARE( pooled.value( "fraction_model_avg" ).toDouble(), 80.0 );
         QCOMPARE( pooled.value( "fraction_stdev" ).toDouble(), std::sqrt( 200.0 / 3.0 ) );
         QCOMPARE( pooled.value( "passed" ), QJsonValue( false ) );
         window.channdesc_to_overlapping_wvls.clear();
         QVERIFY( ( window.*reach( Averages() ) )().isEmpty() );
      }

      void missing_models_are_named_and_make_the_report_non_gmp()
      {
         US_ReporterGMP window;
         window.cAP2.job4run = window.cAP2.job5run = window.cAPp.job_run = true;
         window.*reach( Existing() ) = Lists{ { "2.A.280", { "2DSA-IT" } }, { "3.B.260", { "2DSA-IT", "2DSA-MC", "PCSA" } } };
         ( window.*reach( CheckMissing() ) )();
         QCOMPARE( window.*reach( Missing() ), ( Lists{ { "2.A.280", { "2DSA-MC", "PCSA" } }, { "3.B.260", {} } } ) );

         window.*reach( Gmp() ) = true;
         QCOMPARE( ( window.*reach( MissingText() ) )(), QString( "2.A.280, missing models: 2DSA-MC, PCSA<br>" ) );
         QVERIFY( !( window.*reach( Gmp() ) ) );
         QCOMPARE( text( ( window.*reach( MissingTable() ) )() ), QString( "2.A.280: Models missing: 2DSA-MC, PCSA" ) );

         // Dropped at import, so its models are not expected.
         window.*reach( DroppedList() ) = QStringList{ "4A.280", "2A.280" };
         window.*reach( Gmp() )         = true;
         QCOMPARE( text( ( window.*reach( MissingText() ) )() ),
                   QString( "2.A.280, missing models: 2DSA-MC, PCSA [triple dropped]" ) );
         QVERIFY( window.*reach( Gmp() ) );
         QVERIFY( text( ( window.*reach( MissingTable() ) )() ).endsWith( "PCSA [Triple dropped]" ) );

         // An analysis the profile does not ask for is not missing.
         window.cAP2.job4run = window.cAP2.job5run = window.cAPp.job_run = false;
         window.*reach( Existing() )                                     = Lists{ { "2.A.280", {} } };
         window.*reach( Missing() )                                      = Lists();
         ( window.*reach( CheckMissing() ) )();
         QVERIFY( ( window.*reach( MissingText() ) )().isEmpty() );
         QVERIFY( ( window.*reach( MissingTable() ) )().isEmpty() );
         QVERIFY( window.*reach( Gmp() ) );
      }

      void a_failed_analysis_is_reported_at_its_last_stage()
      {
         const auto request = []( const char* triple, const char* status, const char* stages )
         { return Script::Rows{ { 0, triple, 0, 0, 0, 0, 0, 0, stages, status, 0, 0, 0, 0, 0, 0, 0 } }; };
         const char* stages                            = R"({"to_process":["PCSA"],"processed":[{"2DSA":{}},{"2DSA_FM":{}}]})";
         script.rows["read_autoflowAnalysis_record 1"] = request( "2.A.280", "FAILED", stages );
         script.rows["read_autoflowAnalysisHistory_record 2"] = request( "3.A.280", "CANCELED", stages );
         script.rows["read_autoflowAnalysis_record 3"]        = request( "4.A.280", "COMPLETE", stages );
         script.rows["read_autoflowAnalysis_record 4"]        = request( "5.A.280", "FAILED", R"({"to_process":["2DSA"]})" );
         US_ReporterGMP window;
         window.*reach( Simulated() ) = false;
         window.*reach( Requests() )  = "1,2,3,4";
         ( window.*reach( CheckFailed() ) )();
         QCOMPARE( window.*reach( Failed() ), ( Texts{ { "2.A.280", "2DSA_FM" }, { "3.A.280", "2DSA_FM" } } ) );
         QVERIFY( !( window.*reach( Simulated() ) ) );

         script.rows["read_autoflowAnalysis_record 5"] = request( "2.S.280", "COMPLETE", stages );
         window.*reach( Requests() )                   = "3,5";
         ( window.*reach( CheckFailed() ) )();
         QVERIFY( window.*reach( Simulated() ) );
      }

      void a_triples_models_are_the_ones_recorded_for_it()
      {
         US_ReporterGMP window;
         window.chndescs = window.chndescs_alt = QStringList{ "2A:UV/vis.:s", "3B:Interf.:s", "4A:UV/vis.:s", "5A:UV/vis.:s" };
         window.currAProf.pchans               = QStringList{ "2A", "3B", "4A", "5A" };
         window.currAProf.wvl_not_run          = { "260:230", "", "", "" };
         window.analysis_runs                  = QList<int>{ 1, 1, 0, 1 };
         window.report_runs                    = QList<int>{ 1, 1, 1, 0 };
         window.ch_wvls                        = {
            { "2A:UV/vis.:s", { 260, 280 } }, { "3B:Interf.:s", { 660 } }, { "4A:UV/vis.:s", { 280 } }, { "5A:UV/vis.:s", { 280 } }
         };
         window.*reach( Simulated() )                    = false;
         script.rows["get_modelAnalysisInfo 2.A.280 12"] = {
            { R"({"2DSA_IT":[{"modelID":"7","editeddataID":"70"}],"2DSA_MC":[{"modelID":"8"}],"PCSA":[{"modelID":"9"}]})" }
         };
         script.rows["get_modelDescsIDs 70"] = {
            { "a_2DSA-IT_x", "6" }, { "a_2DSA-CG-IT_x", "7" }, { "a_2DSA-MC_x", "80" }, { "a_PCSA-SL_x", "9" }
         };
         ( window.*reach( CheckModels() ) )( 12 );
         QCOMPARE( window.*reach( Names() ), ( QVector<QString>{ "2.A.280", "3.B.Interference" } ) );
         // The Monte Carlo model of the edit is another analysis's.
         QCOMPARE( window.*reach( Existing() ), ( Lists{ { "2.A.280", { "2DSA-IT", "PCSA" } }, { "3.B.Interference", {} } } ) );
      }

      void a_velocity_mwl_channels_species_are_compared()
      {
         US_ReporterGMP window;
         const QString  channel                        = "2A:UV/vis.:s";
         window.chndescs_alt                           = QStringList{ channel };
         window.currAProf.pchans                       = QStringList{ "2A" };
         window.ch_wvls[channel]                       = { 260, 280 };
         window.*reach( RunName() )                    = "Run-1";
         window.*reach( RunId() )                      = "78";
         window.*reach( MwlEdited() )                  = "2026-01-01 00:00:00";
         window.ch_reports[channel]["260"].reportItems = { item( "s", "2DSA-IT", 3, 5, 70, 5 ),
                                                           item( "s", "2DSA-IT", 7, 9, 70, 5 ),
                                                           item( "Radius", "2DSA-IT", 1, 2, 70, 5 ) };
         US_Model one, two;
         one.dataDescrip = "DNA", one.timeCreated = "2026-01-03 00:00:00", one.variance = 0.0004;
         one.components  = { component( 4e-13, 6e-7, 60000, 1.2, 0.72, 0.6 ), component( 8e-13, 4e-7, 180000, 1.6, 0.74, 0.2 ) };
         two.dataDescrip = "Protein", two.timeCreated = "2026-01-02 00:00:00", two.variance = 0;
         two.components  = { component( 8e-13, 4e-7, 180000, 1.6, 0.74, 0.2 ) };
         one.modelGUID   = "00000000-0000-4000-8000-000000000001";
         two.modelGUID   = "00000000-0000-4000-8000-000000000002";
         const auto info = [&]( bool integrate )
         { return text( ( window.*reach( MwlInfo() ) )( "2A", { one, two }, { "S1", "S2" }, integrate ) ); };

         const QString summary = "Timestamps: Data Edited at: 2026-01-01 00:00:00 (UTC) Analysed at: 2026-01-03 00:00:00 (UTC) "
                                 "Deconvolved Species (Models Used): S1: DNA S2: Protein Data Analysis Settings: "
                                 "Residual RMS Deviation, S1: 0.02 Number of Components, S1: 2 "
                                 "Residual RMS Deviation, S2: (none) Number of Components, S2: 1 Distribution Information:";
         QVERIFY2( info( false ).startsWith( summary ), qPrintable( info( false ) ) );
         QVERIFY( !info( false ).contains( "Integration Results" ) );
         QVERIFY( QFile::exists( US_Settings::reportDir() + "/Run-1-run78/VelMwl_distro_2A.pdf" ) );

         const QString head = "signal Type: Range: Fraction % from Model (target): Tolerance, %: PASSED ? ";
         const QString first =
            "S1: DNA " + head + "s [3 - 5] 75.00% (70%) 5 YES s [7 - 9] 25.00% (70%) 5 NO Radius [1 - 2] n/a (70%) 5 n/a";
         const QString other =
            "S2: Protein " + head + "s [3 - 5] 0.00% (70%) 5 NO s [7 - 9] 100.00% (70%) 5 NO Radius [1 - 2] n/a (70%) 5 n/a";
         const auto results = [&]() { return info( true ).section( "Total Concentration: ", 1 ); };
         QCOMPARE( results(), first + " " + other );
         const auto entries = ( window.*reach( Results() ) ).entries( "velmwl" );
         QCOMPARE( entries.size(), 6 );
         QCOMPARE( entries.at( 0 ).toObject().value( "method" ).toString(), QString( "2DSA-IT" ) );
         QCOMPARE( entries.at( 0 ).toObject().value( "species" ).toString(), QString( "S1" ) );
         QCOMPARE( entries.at( 0 ).toObject().value( "fraction_model" ).toDouble(), 75.0 );
         QVERIFY( entries.at( 2 ).toObject().value( "passed" ).isNull() );
         QCOMPARE( entries.at( 3 ).toObject().value( "species" ).toString(), QString( "S2" ) );
         QCOMPARE( entries.at( 3 ).toObject().value( "fraction_model" ), QJsonValue( 0.0 ) );
         window.*reach( MwlSpecies() ) = Lists{ { "2A", { "S2" } } };
         auto& stored                  = window.*reach( Results() );
         stored.clear();
         QCOMPARE( results(), other );
         const auto selected = stored.entries( "velmwl" );
         QCOMPARE( selected.size(), 3 );
         for ( const auto row : selected )
         {
            const auto entry = row.toObject();
            QCOMPARE( entry.value( "model_guid" ), QJsonValue( two.modelGUID ) );
            QCOMPARE( entry.value( "channel_tag" ), QJsonValue( "2A" ) );
            QCOMPARE( entry.value( "species" ), QJsonValue( "S2" ) );
            QCOMPARE( entry.value( "fraction_target" ), QJsonValue( 70.0 ) );
            QCOMPARE( entry.value( "tolerance" ), QJsonValue( 5.0 ) );
         }
         QCOMPARE( selected.at( 0 ).toObject().value( "passed" ), QJsonValue( false ) );
         QCOMPARE( selected.at( 1 ).toObject().value( "fraction_model" ), QJsonValue( 100.0 ) );
         QVERIFY( !selected.at( 2 ).toObject().contains( "fraction_model" ) );
         QCOMPARE( selected.at( 2 ).toObject().value( "passed" ), QJsonValue( QJsonValue::Null ) );
         const auto rmsd = stored.entries( "rmsd" );
         QCOMPARE( rmsd.size(), 2 );
         QCOMPARE( rmsd.at( 0 ).toObject().value( "model_guid" ), QJsonValue( one.modelGUID ) );
         QCOMPARE( rmsd.at( 0 ).toObject().value( "rmsd" ).toDouble(), 0.02 );
         QCOMPARE( rmsd.at( 1 ).toObject().value( "model_guid" ), QJsonValue( two.modelGUID ) );
         QCOMPARE( rmsd.at( 1 ).toObject().value( "rmsd" ), QJsonValue( QJsonValue::Null ) );
         stored.clear();
         info( false );
         QVERIFY( stored.entries( "velmwl" ).isEmpty() );
         window.ch_reports.clear();
         QVERIFY( !info( true ).contains( "Integration Results" ) );
      }

      void an_abde_channels_signals_are_compared()
      {
         US_ReporterGMP window;
         const QString  channel                        = "2A:UV/vis.:s";
         QString        name                           = "2A";
         window.chndescs_alt                           = QStringList{ "1A:UV/vis.:s", channel };
         window.currAProf.pchans                       = QStringList{ "1A", "2A" };
         window.ch_wvls                                = { { "1A:UV/vis.:s", { 230 } }, { channel, { 260 } } };
         window.*reach( RunName() )                    = "Run-1";
         window.*reach( RunId() )                      = "79";
         window.*reach( AbdeEdited() )                 = "edited";
         window.*reach( AbdeAnalysed() )               = "analysed";
         window.ch_reports[channel]["260"].reportItems = { item( "Radius", "raw", 6, 6.5, 40, 5 ),
                                                           item( "Radius", "raw", 6.5, 7, 40, 5 ) };
         window.*reach( AbdePercents() )               = {
            { "2A", { { "a", { { "6-6.5", 45 }, { "6.5-7", 34.9 } } }, { "b", { { "6-6.5", 35 } } } } }
         };
         window.*reach( AbdeData() ) = {
            { "2A", { { "xvalues", { { 6, 7 } } }, { "yvaluesN", { { 1, 2 } } }, { "integralN", { { 0, 1 } } } } }
         };
         const auto info = [&]() { return text( ( window.*reach( AbdeInfo() ) )( name ) ); };
         QVERIFY2(
            info().startsWith( "Timestamps: Data Edited at: edited (UTC) Analysed at: analysed (UTC) Distribution Information:" ),
            qPrintable( info() ) );
         QVERIFY( QFile::exists( US_Settings::reportDir() + "/Run-1-run79/ABDE_distro_2A.pdf" ) );

         const QString head    = " signal Type: Range: Fraction % from Model (target): Tolerance, %: PASSED ? ";
         auto&         percentages    = window.*reach( AbdePercents() );
         auto&         reportItems    = window.ch_reports[channel]["260"].reportItems;
         auto&         stored         = window.*reach( Results() );
         reportItems[1].total_percent = 0;
         stored.clear();
         const QString absent = info();
         QVERIFY2( absent.contains( "Radius [6.5 - 7] missing (0%) 5 NO" ), qPrintable( absent ) );
         QVERIFY( !percentages.value( "2A" ).value( "b" ).contains( "6.5-7" ) );
         const auto absentEntry = stored.entries( "abde" ).last().toObject();
         QCOMPARE( absentEntry.value( "fraction_model" ), QJsonValue( QJsonValue::Null ) );
         QCOMPARE( absentEntry.value( "passed" ), QJsonValue( false ) );

         percentages["2A"]["b"]["6.5-7"] = 0.0;
         stored.clear();
         QVERIFY( info().contains( "Radius [6.5 - 7] 0.00% (0%) 5 YES" ) );
         const auto zeroEntry = stored.entries( "abde" ).last().toObject();
         QCOMPARE( zeroEntry.value( "fraction_model" ), QJsonValue( 0.0 ) );
         QCOMPARE( zeroEntry.value( "passed" ), QJsonValue( true ) );
         percentages["2A"]["b"].remove( "6.5-7" );
         reportItems[1].total_percent = 40;
         const QString first   = "a" + head + "Radius [6 - 6.5] 45.00% (40%) 5 YES Radius [6.5 - 7] 34.90% (40%) 5 NO";
         const QString other          = "b" + head + "Radius [6 - 6.5] 35.00% (40%) 5 YES Radius [6.5 - 7] missing (40%) 5 NO";
         const auto    results = [&]() { return info().section( "Total Concentration: ", 1 ); };
         QCOMPARE( results(), first + " " + other );
         stored.clear();
         window.*reach( AbdeSignals() ) = Lists{ { "2A", { "b" } } };
         QCOMPARE( results(), other );
         const auto entries = stored.entries( "abde" );
         QCOMPARE( entries.size(), 2 );
         const auto lower = entries.at( 0 ).toObject();
         QCOMPARE( lower.value( "signal" ).toString(), QString( "b" ) );
         QCOMPARE( lower.value( "fraction_model" ).toDouble(), 35.0 );
         QCOMPARE( lower.value( "fraction_target" ).toDouble(), 40.0 );
         QCOMPARE( lower.value( "tolerance" ).toDouble(), 5.0 );
         QCOMPARE( lower.value( "passed" ), QJsonValue( true ) );
         QCOMPARE( entries.at( 1 ).toObject().value( "passed" ), QJsonValue( false ) );
         stored.clear();
         Texts& parts = window.perChanMask_edited_abde.ShowChannelItemParts["Channel 2A"];
         parts        = { { "Integration Results", "0" }, { "Plots", "2" } };
         QVERIFY( !info().contains( "Integration Results" ) );
         QVERIFY( stored.entries( "abde" ).isEmpty() );
         parts = { { "Integration Results", "2" }, { "Plots", "0" } };
         QVERIFY( info().contains( "Integration Results" ) );
      }

      void other_analyses_have_their_own_heading()
      {
         US_ReporterGMP window;
         const auto     plain = []( const QString& html ) { return text( html ).replace( QChar( 0xA0 ), ' ' ).simplified(); };
         QCOMPARE( plain( ( window.*reach( AbdeHeader() ) )( "T", "Run-1", "2A" ) ),
                   QString( "ABDE Analysis Data Report for Run \"Run-1\", Channel 2A" ) );
         QCOMPARE( plain( ( window.*reach( MwlHeader() ) )( "T", "Run-1", "2A" ) ),
                   QString( "VELOCITY-MWL Analysis Data Report for Run \"Run-1\", Channel 2A" ) );
         window.currProto.rpRange.nranges = 1;
         window.currProto.rpRange.chrngs.resize( 1 );
         window.currProto.rpRange.chrngs[0].wvlens = { 260 };
         QVERIFY( !plain( ( window.*reach( AbdeHeader() ) )( "T", "Run-1", "2A" ) ).contains( "MWL-DECONV." ) );
         window.currProto.rpRange.chrngs[0].wvlens = { 260, 280 };
         QVERIFY(
            plain( ( window.*reach( AbdeHeader() ) )( "T", "Run-1", "2A" ) ).startsWith( "ABDE Analysis (MWL-DECONV.) Data" ) );
      }

      void signals_and_operators_are_named()
      {
         US_ReporterGMP window;
         Texts          names{ { "Analyte #1:", "DNA: 5'-(AB)" }, { "Analyte #2:", "Protein" }, { "Buffer:", "PBS" } };
         const auto     pretty = [&]( const QString& key ) { return ( window.*reach( Pretty() ) )( names, key ); };
         QCOMPARE( pretty( "dna_5_AB" ), QString( "DNA: 5'-(AB)" ) );
         QCOMPARE( pretty( "PBS" ), QString( "PBS" ) );
         QCOMPARE( pretty( "pbs" ), QString( "pbs" ) );
         QCOMPARE( pretty( "other" ), QString( "other" ) );
         QCOMPARE( pretty( "__" ), QString( "__" ) );

         const auto operators = [&]( const char* json )
         { return ( window.*reach( Operators() ) )( QJsonDocument::fromJson( json ) ); };
         QCOMPARE( operators( R"(["1: A, B","2: C, D"])" ), QString( "1: A, B; 2: C, D" ) );
         QVERIFY( operators( R"({"a":"b"})" ).isEmpty() );
      }

      void the_chosen_sections_are_saved()
      {
         US_ReporterGMP window;
         const auto     add = []( QTreeWidgetItem* parent, const char* name, bool on )
         {
            auto* child = new QTreeWidgetItem( parent, { "", name } );
            child->setCheckState( 0, on ? Qt::Checked : Qt::Unchecked );
            return child;
         };
         QTreeWidget      tree;
         QTreeWidgetItem* root     = tree.invisibleRootItem();
         QTreeWidgetItem* analysis = add( root, "Analysis", true );
         QTreeWidgetItem* general  = add( analysis, "General", true );
         add( general, "Job ", true );
         add( general, "Wait", false );
         add( add( analysis, "PCSA", true ), "x", true );
         QTreeWidgetItem*    cells = add( root, "Cells", false );
         const QJsonDocument saved = QJsonDocument::fromJson(
            ( window.*reach( TreeText() ) )( { { "Analysis ", analysis }, { "Cells", cells } } ).toUtf8() );
         QCOMPARE( saved,
                   QJsonDocument::fromJson( R"({"Analysis":[{"General":{"Job":"2","Wait":"0"},"PCSA":{"x":"2"}}],"Cells":"0"})" ) );
         QVERIFY( saved.isObject() );
      }
};

US3_GUI_TEST_MAIN( TestReporterGmpResults )
#include "test_us_reporter_gmp_results.moc"
