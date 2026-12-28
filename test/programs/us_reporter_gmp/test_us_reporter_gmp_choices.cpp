//! \file test_us_reporter_gmp_choices.cpp
// What a user can choose for the GMP report, how the choice reaches the
// report, and which run and model it is made from.

#include "us3_gui_test_main.h"

#include <QImage>
#include <QMessageBox>
#include <QPageSize>
#include <QPrinter>
#include <QPushButton>
#include <QRegularExpression>
#include <QSharedPointer>
#include <QTextDocument>
#include <QTimer>
#include <QTreeWidget>

#include "scripted_db.h"
#include "us_constants.h"
#include "us_math2.h"
#include "us_reporter_gmp.h"
#include "us_session.h"

namespace
{
using Texts  = QMap<QString, QString>;
using Nested = QMap<QString, Texts>;
using Items  = QMap<QString, QTreeWidgetItem*>;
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

using Ranges = QMap<QString, QMap<QString, QMap<QString, bool>>>;

REACH( ParseCombined, parse_edited_combPlots_mask_json, void ( R::* )( const QString, R::CombPlotsReportMaskStructure& ) );
REACH( ParseChannel, parse_edited_perChan_mask_json, void ( R::* )( const QString, R::PerChanReportMaskStructure& ) );
REACH( ParseGeneral, parse_gen_mask_json, void ( R::* )( const QString ) );
REACH( BuildGeneral, build_genTree, void ( R::* )() );
REACH( BuildTriples, build_perChanTree, void ( R::* )() );
REACH( BuildMwl, build_perChanTree_velmwl, void ( R::* )() );
REACH( BuildCombined, build_combPlotsTree, void ( R::* )() );
REACH( BuildMisc, build_miscTree, void ( R::* )() );
REACH( ToParameters, gui_to_parms, void ( R::* )() );
REACH( Reset, reset_report_panel, void ( R::* )() );
REACH( SelectAll, select_all, void ( R::* )() );
REACH( UnselectAll, unselect_all, void ( R::* )() );
REACH( ExpandAll, expand_all, void ( R::* )() );
REACH( CollapseAll, collapse_all, void ( R::* )() );
REACH( LoadRun, loadRun_auto, void ( R::* )( Texts& ) );
REACH( MwlGuids, velmwl_chan_guids, QMap<QString, QStringList> R::* );
REACH( MwlNames, velmwl_chan_species, QMap<QString, QStringList> R::* );
REACH( LoadMwl, load_velmwl_models, int ( R::* )( const QString&, QList<US_Model>&, QStringList& ) );
REACH( LoadModel, loadModel, bool ( R::* )( Texts& ) );
REACH( Adjust, adjustModel, void ( R::* )() );
REACH( GuidExists, modelGuidExistsForStage, bool ( R::* )( QString, QString ) );
REACH( GuidExistsFor, modelGuidExistsForStage_ind, bool ( R::* )( QString, QString, QString ) );
REACH( PlotsHtml, assemble_plots_html, void ( R::* )( QStringList, const QString ) );
REACH( Type, expType, QString R::* );
REACH( Source, dataSource, QString R::* );
REACH( Simulated, simulatedData, bool R::* );
REACH( Models, Triple_to_Models, QMap<QString, QStringList> R::* );
REACH( ModelIds, Triple_to_ModelsDesc, Nested R::* );
REACH( ModelGuids, Triple_to_ModelsDescGuid, Nested R::* );
REACH( Triples, Array_of_triples, QVector<QString> R::* );
REACH( Names, Array_of_tripleNames, QVector<QString> R::* );
REACH( Combined, comboPlotsMapTypes, QMap<QString, int> R::* );
REACH( Individual, indComboPlotsMapTripleTypeRangeBool, Ranges R::* );
REACH( Dropped, droppedTriplesList, QStringList R::* );
REACH( Html, html_assembled, QString R::* );
REACH( HtmlFailed, html_failed, QString R::* );
REACH( HtmlGeneral, html_general, QString R::* );
REACH( HtmlRotor, html_lab_rotor, QString R::* );
REACH( HtmlOperator, html_operator, QString R::* );
REACH( HtmlSpeed, html_speed, QString R::* );
REACH( HtmlCells, html_cells, QString R::* );
REACH( HtmlSolutions, html_solutions, QString R::* );
REACH( HtmlOptical, html_optical, QString R::* );
REACH( HtmlRanges, html_ranges, QString R::* );
REACH( HtmlScans, html_scan_count, QString R::* );
REACH( HtmlProfile, html_analysis_profile, QString R::* );
REACH( Html2dsa, html_analysis_profile_2dsa, QString R::* );
REACH( HtmlPcsa, html_analysis_profile_pcsa, QString R::* );
REACH( Legends, CombPlotsParmsMap, QMap<QString, QStringList> R::* );
REACH( LegendColors, CombPlotsParmsMap_Colors, QMap<QString, QList<QColor>> R::* );
REACH( ProfileId, AProfileGUID, QString R::* );
REACH( Protocol, ProtocolName_auto, QString R::* );
REACH( RunNumber, AutoflowID_auto, QString R::* );
REACH( FullName, FullRunName_auto, QString R::* );
REACH( Investigator, invID, int R::* );
REACH( RunId, runID, QString R::* );
REACH( RunName, runName, QString R::* );
REACH( File, FileName, QString R::* );
REACH( IntensityId, intensityID, QString R::* );
REACH( Requests, analysisIDs, QString R::* );
REACH( StatusId, autoflowStatusID, QString R::* );
REACH( Optima, optimaName, QString R::* );
REACH( AbdeChannels, abde_channList, QStringList R::* );
REACH( MwlChannels, velmwl_channList, QStringList R::* );
REACH( Model, model, US_Model R::* );
REACH( Used, model_used, US_Model R::* );
REACH( Dmga, is_dmga_mc, bool R::* );
REACH( Edited, edata, US_DataIO::EditedData* R::* );
REACH( Solution, solution_rec, US_Solution R::* );
REACH( Vbar, svbar_global, QString R::* );
REACH( Density, density, double R::* );
REACH( Viscosity, viscosity, double R::* );
REACH( ConstVbar, cnstvb, bool R::* );

QString text( const QString& html )
{
   QTextDocument document;
   document.setHtml( html );
   return document.toPlainText().simplified();
}

//! One line per item: its path, "+" when checked, and "hidden".
void describe( QTreeWidgetItem* item, const QString& path, QStringList& lines )
{
   const QString here = path.isEmpty() ? item->text( 1 ).trimmed() : path + " / " + item->text( 1 ).trimmed();
   lines << here + ( item->checkState( 0 ) == Qt::Checked ? " +" : "" ) + ( item->isHidden() ? " hidden" : "" );
   for ( int i = 0; i < item->childCount(); i++ )
   {
      describe( item->child( i ), here, lines );
   }
}
QStringList describe( QTreeWidget* tree )
{
   QStringList lines;
   for ( int i = 0; i < tree->topLevelItemCount(); i++ )
   {
      describe( tree->topLevelItem( i ), "", lines );
   }
   return lines;
}

//! Whether every item is announced to a screen reader by its path.
bool announced( QTreeWidgetItem* item, const QString& path = QString() )
{
   const QString here = path.isEmpty() ? item->text( 1 ).trimmed() : path + " / " + item->text( 1 ).trimmed();
   bool          all  = item->data( 0, Qt::AccessibleTextRole ) == here && item->data( 1, Qt::AccessibleTextRole ) == here;
   for ( int i = 0; i < item->childCount(); i++ )
   {
      all = announced( item->child( i ), here ) && all;
   }
   return all;
}
bool announced( QTreeWidget* tree )
{
   bool all = tree->topLevelItemCount() > 0;
   for ( int i = 0; i < tree->topLevelItemCount(); i++ )
   {
      all = announced( tree->topLevelItem( i ) ) && all;
   }
   return all;
}

QTreeWidgetItem* find( QTreeWidget* tree, const QString& path )
{
   QTreeWidgetItem* item = tree->invisibleRootItem();
   for ( const QString& name : path.split( " / " ) )
   {
      QTreeWidgetItem* next = nullptr;
      for ( int i = 0; i < item->childCount() && next == nullptr; i++ )
      {
         next = item->child( i )->text( 1 ).trimmed() == name ? item->child( i ) : nullptr;
      }
      if ( next == nullptr )
      {
         return nullptr;
      }
      item = next;
   }
   return item;
}

const char* const kGeneral =
   R"({"Cells":"0","Solutions Info":[{"Analyte":"1"},{"Buffer":"0"}],"Speeds":"1",)"
   R"("Analysis Profile":[{"General":{"Job":"1","Wait":"0"},"2DSA Controls":{"s max":"0","s min":"1"},"PCSA Controls":{"x max":"0"}}]})";

US_ReportGMP::ReportItem item( const QString& type, const QString& method, double low, double high, int combined, int individual )
{
   US_ReportGMP::ReportItem i;
   i.type = type, i.method = method, i.range_low = low, i.range_high = high;
   i.combined_plot = combined, i.ind_combined_plot = individual;
   return i;
}

US_ReportGMP report()
{
   US_ReportGMP r;
   r.tot_conc_mask = r.av_intensity_mask = r.plots_mask = true;
   r.rmsd_limit_mask = r.integration_results_mask = r.pseudo3d_mask = false;
   r.pseudo3d_2dsait_s_ff0 = r.pseudo3d_2dsait_mw_d = true;
   r.pseudo3d_2dsait_s_d = r.pseudo3d_2dsait_mw_ff0 = false;
   r.pseudo3d_2dsamc_s_d                            = true;
   r.pseudo3d_2dsamc_s_ff0 = r.pseudo3d_2dsamc_mw_ff0 = r.pseudo3d_2dsamc_mw_d = false;
   r.pseudo3d_pcsa_mw_ff0                                                      = true;
   r.pseudo3d_pcsa_s_ff0 = r.pseudo3d_pcsa_s_d = r.pseudo3d_pcsa_mw_d = false;
   return r;
}

// Two reported channels, one that is not analyzed and one that is not reported
void profile( US_ReporterGMP& window )
{
   window.chndescs = window.chndescs_alt = QStringList{ "2A:UV/vis.:s1", "3B:Interf.:s2", "4A:UV/vis.:s3", "5A:UV/vis.:s4" };
   window.currAProf.pchans               = QStringList{ "2A", "3B", "4A", "5A" };
   window.currAProf.analysis_run         = { 1, 1, 0, 1 };
   window.currAProf.report_run           = { 1, 1, 1, 0 };
   window.ch_wvls["2A:UV/vis.:s1"]       = { 260, 280 };
   window.ch_wvls["3B:Interf.:s2"]       = { 660 };
   window.ch_wvls["4A:UV/vis.:s3"] = window.ch_wvls["5A:UV/vis.:s4"] = { 280 };
   US_ReportGMP two                                                  = report();
   two.reportItems                                                   = { item( "s", "2DSA-IT", 1, 3, 1, 1 ),
                                                                         item( "s", "2DSA-IT", 4, 6, 1, 0 ),
                                                                         item( "D", "2DSA-IT", 1, 2, 0, 0 ),
                                                                         item( "s", "PCSA-SL", 2, 3, 1, 0 ),
                                                                         item( "MW", "2DSA-MC", 2, 3, 0, 1 ) };
   window.ch_reports["2A:UV/vis.:s1"]["280"]                         = two;
   window.ch_reports["2A:UV/vis.:s1"]["260"]                         = report();
   window.ch_reports["3B:Interf.:s2"]["660"]                         = report();
   ( window.*reach( Models() ) )["2.A.280"]                          = QStringList{ "2DSA-IT", "PCSA" };
   ( window.*reach( Models() ) )["3.B.Interference"]                 = QStringList{ "2DSA-MC" };
   window.*reach( Type() )                                           = "VELOCITY";
   window.*reach( Simulated() )                                      = false;
}

// Closes message boxes, keeping what they said and pressing the named buttons
struct Answers
{
      QStringList messages, press;
      QTimer      timer;

      Answers()
      {
         QObject::connect( &timer,
                           &QTimer::timeout,
                           &timer,
                           [this]
                           {
                              auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() );
                              if ( box == nullptr )
                              {
                                 return;
                              }
                              messages << box->text();
                              for ( QAbstractButton* button : box->buttons() )
                              {
                                 if ( !press.isEmpty() && button->text() == press.first() )
                                 {
                                    press.removeFirst();
                                    button->click();
                                    return;
                                 }
                              }
                              box->done( 0 );
                           } );
         timer.start( 5 );
      }
};

QString modelXml( const QString& attributes, int components )
{
   QString xml = "<?xml version=\"1.0\"?><!DOCTYPE US_Model><ModelData version=\"1.0\"><model "
                 "description=\"Run-1.2A280.e1_a1_2DSA-IT_i1.model\" "
                 "modelGUID=\"00000000-0000-4000-8000-000000000003\" editGUID=\"00000000-0000-4000-8000-000000000004\" " +
                 attributes + ">";
   for ( int i = 0; i < components; i++ )
   {
      xml += QString( "<analyte name=\"SC%1\" mw=\"60000\" s=\"%1e-13\" D=\"6e-7\" f=\"6e-8\" f_f0=\"1.2\" vbar20=\"0.72\" "
                      "signal=\"0.5\" type=\"0\"/>" )
                .arg( i + 1 );
   }
   return xml + "</model></ModelData>";
}
} // namespace

class TestReporterGmpChoices : public QObject
{
      Q_OBJECT

   private:
      Script script;

   private slots:
      void init()
      {
         script = Script();
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>( new ScriptedProvider( script ) ) );
         QVERIFY( QDir().mkpath( US_Settings::reportDir() ) );
      }

      void cleanup()
      {
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>() );
      }

      void the_general_sections_start_as_the_profile_says()
      {
         US_ReporterGMP window;
         ( window.*reach( ParseGeneral() ) )( kGeneral );
         ( window.*reach( BuildGeneral() ) )();
         QCOMPARE( describe( window.genTree ),
                   ( QStringList{ "Analysis Profile +",
                                  "Analysis Profile / 2DSA Controls +",
                                  "Analysis Profile / 2DSA Controls / s max",
                                  "Analysis Profile / 2DSA Controls / s min +",
                                  "Analysis Profile / General +",
                                  "Analysis Profile / General / Job +",
                                  "Analysis Profile / General / Wait",
                                  "Analysis Profile / PCSA Controls",
                                  "Analysis Profile / PCSA Controls / x max",
                                  "Cells",
                                  "Solutions Info +",
                                  "Solutions Info / Analyte +",
                                  "Solutions Info / Buffer",
                                  "Speeds +" } ) );
         QVERIFY( announced( window.genTree ) );
      }

      void a_section_with_nothing_chosen_starts_unchecked()
      {
         US_ReporterGMP window;
         ( window.*reach( ParseGeneral() ) )(
            R"({"Solutions Info":[{"Analyte":"0"}],)"
            R"("Analysis Profile":[{"General":{"Job":"0"},"2DSA Controls":{"s min":"0"},"PCSA Controls":{"x max":"1"}}]})" );
         ( window.*reach( BuildGeneral() ) )();
         QCOMPARE( describe( window.genTree ),
                   ( QStringList{ "Analysis Profile +",
                                  "Analysis Profile / 2DSA Controls",
                                  "Analysis Profile / 2DSA Controls / s min",
                                  "Analysis Profile / General",
                                  "Analysis Profile / General / Job",
                                  "Analysis Profile / PCSA Controls +",
                                  "Analysis Profile / PCSA Controls / x max +",
                                  "Solutions Info",
                                  "Solutions Info / Analyte" } ) );
      }

      void a_density_gradient_run_offers_no_fitting_controls()
      {
         US_ReporterGMP window;
         window.*reach( Type() ) = "ABDE";
         ( window.*reach( ParseGeneral() ) )(
            R"({"Analysis Profile":[{"General":{"Job":"0"},"2DSA Controls":{"s min":"1"},"PCSA Controls":{"x max":"1"}}]})" );
         ( window.*reach( BuildGeneral() ) )();
         QCOMPARE( describe( window.genTree ),
                   ( QStringList{ "Analysis Profile", "Analysis Profile / General", "Analysis Profile / General / Job" } ) );
      }

      void a_choice_reaches_the_items_above_and_below_it()
      {
         US_ReporterGMP window;
         ( window.*reach( ParseGeneral() ) )( kGeneral );
         ( window.*reach( BuildGeneral() ) )();
         QTreeWidget* tree    = window.genTree;
         const auto   checked = [&]( const QString& path ) { return find( tree, path )->checkState( 0 ) == Qt::Checked; };

         find( tree, "Analysis Profile / General / Job" )->setCheckState( 0, Qt::Unchecked );
         QVERIFY( !checked( "Analysis Profile / General" ) );
         QVERIFY( checked( "Analysis Profile" ) );
         find( tree, "Analysis Profile / 2DSA Controls / s min" )->setCheckState( 0, Qt::Unchecked );
         QVERIFY( !checked( "Analysis Profile / 2DSA Controls" ) );
         QVERIFY( !checked( "Analysis Profile" ) );
         find( tree, "Analysis Profile / PCSA Controls / x max" )->setCheckState( 0, Qt::Checked );
         QVERIFY( checked( "Analysis Profile / PCSA Controls" ) && checked( "Analysis Profile" ) );
         QVERIFY( !checked( "Analysis Profile / General" ) );
         // From the top, to every level below, and nothing else
         find( tree, "Analysis Profile" )->setCheckState( 0, Qt::Unchecked );
         QVERIFY( describe( tree ).filter( "Analysis Profile" ).filter( "+" ).isEmpty() );
         find( tree, "Analysis Profile" )->setCheckState( 0, Qt::Checked );
         QCOMPARE( describe( tree ).filter( "Analysis Profile" ).filter( "+" ).size(), 9 );
         QVERIFY( !checked( "Cells" ) && checked( "Speeds" ) && !checked( "Solutions Info / Buffer" ) );
      }

      void a_triples_sections_start_as_its_report_says()
      {
         US_ReporterGMP window;
         profile( window );
         ( window.*reach( BuildTriples() ) )();
         const QString it     = "Channel 2A-UV/vis. / 280 nm Wavelength / 2DSA-IT Model";
         const QString pc     = "Channel 2A-UV/vis. / 280 nm Wavelength / PCSA Model";
         const QString mc     = "Channel 3B-Interf. / 660 nm Wavelength / 2DSA-MC Model";
         const auto    common = []( const QString& model )
         {
            return QStringList{ model + " +",
                                model + " / Total Concentration +",
                                model + " / RMSD Limit",
                                model + " / Minimum Intensity +",
                                model + " / Loading Volume +",
                                model + " / Integration Results",
                                model + " / Plots +",
                                model + " / Plots / Experiment-Simulation Velocity Data (noise corrected) +",
                                model + " / Plots / Experiment-Simulation Residuals +",
                                model + " / Pseudo3d Distributions" };
         };
         const auto pseudo = []( const QString& model, const char* chosen )
         {
            const QString at = model + " / Pseudo3d Distributions / Pseudo3d ";
            QStringList   lines;
            const char*   names[] = { "s-vs-f/f0", "s-vs-D", "MW-vs-f/f0", "MW-vs-D" };
            for ( int i = 0; i < 4; i++ )
            {
               lines << at + names[i] + " Distribution" + ( chosen[i] == '+' ? " +" : "" );
            }
            return lines;
         };
         const QStringList expected =
            QStringList{ "Channel 2A-UV/vis. +",
                         "Channel 2A-UV/vis. / 260 nm Wavelength hidden",
                         "Channel 2A-UV/vis. / 280 nm Wavelength +" } +
            common( it ) + pseudo( it, "+--+" ) +
            QStringList{ it + " / Individual Combined Distributions +",
                         it + " / Individual Combined Distributions / D[1:2]",
                         it + " / Individual Combined Distributions / s[1:3] +",
                         it + " / Individual Combined Distributions / s[4:6]" } +
            common( pc ) + pseudo( pc, "--+-" ) +
            QStringList{ pc + " / Individual Combined Distributions", pc + " / Individual Combined Distributions / s[2:3]" } +
            QStringList{ "Channel 3B-Interf. +", "Channel 3B-Interf. / 660 nm Wavelength +" } + common( mc ) + pseudo( mc, "-+--" );
         QCOMPARE( describe( window.perChanTree ), expected );
         QVERIFY( announced( window.perChanTree ) );
         QCOMPARE( window.*reach( Triples() ), ( QVector<QString>{ "2.A.260", "2.A.280", "3.B.Interference" } ) );
         QCOMPARE( window.*reach( Combined() ), ( QMap<QString, int>{ { "s,2DSA-IT", 1 }, { "s,PCSA", 1 } } ) );
         const Ranges& individual = window.*reach( Individual() );
         QCOMPARE( individual.value( "2.A.280" ).value( "s,2DSA-IT" ),
                   ( QMap<QString, bool>{ { "1:3", true }, { "4:6", false } } ) );
         QVERIFY( individual.value( "2.A.260" ).isEmpty() && individual.value( "3.B.Interference" ).isEmpty() );
      }

      void parts_the_report_leaves_out_start_unchecked()
      {
         US_ReporterGMP window;
         profile( window );
         US_ReportGMP& two = window.ch_reports["2A:UV/vis.:s1"]["280"];
         two.tot_conc_mask = two.av_intensity_mask = two.plots_mask = false;
         two.rmsd_limit_mask = two.integration_results_mask = two.pseudo3d_mask = true;
         ( window.*reach( BuildTriples() ) )();
         const QString model = "Channel 2A-UV/vis. / 280 nm Wavelength / 2DSA-IT Model / ";
         QStringList   chosen;
         for ( const QString& line : describe( window.perChanTree ).filter( model ).filter( "+" ) )
         {
            chosen << line.mid( model.size() );
         }
         QCOMPARE( chosen,
                   ( QStringList{ "RMSD Limit +",
                                  "Loading Volume +",
                                  "Integration Results +",
                                  "Pseudo3d Distributions +",
                                  "Pseudo3d Distributions / Pseudo3d s-vs-f/f0 Distribution +",
                                  "Pseudo3d Distributions / Pseudo3d MW-vs-D Distribution +",
                                  "Individual Combined Distributions +",
                                  "Individual Combined Distributions / s[1:3] +" } ) );
      }

      void a_channel_without_models_is_hidden()
      {
         US_ReporterGMP window;
         profile( window );
         ( window.*reach( Models() ) ).remove( "3.B.Interference" );
         ( window.*reach( BuildTriples() ) )();
         const QStringList lines = describe( window.perChanTree );
         QVERIFY( lines.contains( "Channel 3B-Interf. hidden" ) );
         QVERIFY( lines.contains( "Channel 2A-UV/vis. +" ) );
      }

      void simulated_absorbance_data_has_its_own_channel_name()
      {
         US_ReporterGMP window;
         profile( window );
         window.*reach( Source() ) = "DiskAUC:Absorbance";
         ( window.*reach( BuildTriples() ) )();
         QCOMPARE( ( window.*reach( Triples() ) ).first(), QString( "2.A.260" ) );
         ( window.*reach( Reset() ) )();
         profile( window );
         window.*reach( Simulated() ) = true;
         ( window.*reach( BuildTriples() ) )();
         QCOMPARE( ( window.*reach( Triples() ) ).first(), QString( "2.S.260" ) );
      }

      void a_multiwavelength_channel_offers_its_plots()
      {
         US_ReporterGMP window;
         window.*reach( Type() )                           = "VELOCITY-MWL";
         script.rows["read_autoflowAnalysisVelMwl_record"] = {
            { R"({"2 / A":{"decision":"Accepted","models":{"S1":"g1"}},"3 / A":{"decision":"Rejected","models":{"S1":"g2"}}})",
              "",
              "{}" }
         };
         ( window.*reach( BuildMwl() ) )();
         QCOMPARE( describe( window.perChanTree ),
                   ( QStringList{ "Channel 2A +",
                                  "Channel 2A / Integration Results +",
                                  "Channel 2A / Integral Plot - Sedimentation Coeff. (s) +",
                                  "Channel 2A / Integral Plot - Molar Mass (MW)",
                                  "Channel 2A / Integral Plot - Diffusion Coeff. (D)",
                                  "Channel 2A / Integral Plot - Frictional Ratio (f/f0)",
                                  "Channel 2A / Integral Plot - Partial Spec. Volume (vbar)",
                                  "Channel 2A / Integral Plot - Hydrodynamic Radius (Rh)" } ) );
         find( window.perChanTree, "Channel 2A" )->setCheckState( 0, Qt::Unchecked );
         QVERIFY( describe( window.perChanTree ).filter( "+" ).isEmpty() );
      }

      void combined_plot_choices_replace_the_previous_selection()
      {
         US_ReporterGMP window;
         auto&          mask  = window.combPlotsMask_edited;
         const auto     parse = [&]( const QString& json ) { ( window.*reach( ParseCombined() ) )( json, mask ); };
         parse( R"({"s":[{"PCSA-SL":"2"},{"2DSA-IT":"0"}],"D":[{"2DSA-IT":"2"}]})" );
         QCOMPARE( mask.has_combo_plots, 2 );
         QCOMPARE( mask.ShowCombPlotParts.value( "s" ), ( Texts{ { "PCSA", "2" }, { "2DSA-IT", "0" } } ) );
         QCOMPARE( mask.ShowCombPlotParts.value( "D" ).value( "2DSA-IT" ), QString( "2" ) );
         parse( R"({"s":[{"PCSA-SL":"0"}]})" );
         QCOMPARE( mask.has_combo_plots, 0 );
         QVERIFY( !mask.ShowCombPlotParts.contains( "D" ) );
         QVERIFY( !mask.ShowCombPlotParts.value( "s" ).contains( "2DSA-IT" ) );
         parse( "{}" );
         QVERIFY( mask.ShowCombPlotParts.isEmpty() );
      }

      void interference_plot_ranges_follow_the_optical_channel()
      {
         US_ReporterGMP window;
         auto&          mask = window.perChanMask_edited;
         const QString  json = R"({"Channel 3B-Interf.":[{"660 nm Wavelength":{"2DSA-MC Model":)"
                               R"({"Individual Combined Distributions":{"s[1:3]":"2","s[4:6]":"0"}}}}]})";
         ( window.*reach( ParseChannel() ) )( json, mask );
         const auto ranges = mask.ShowTripleTypeModelRangeIndividualCombo.value( "3BInterference" ).value( "2DSA-MC" );
         QCOMPARE( ranges, ( Texts{ { "s[1:3]", "2" }, { "s[4:6]", "0" } } ) );
         QCOMPARE( mask.has_tripleModelIndCombo_items.value( "3BInterference" ).value( "2DSA-MC" ), 1 );
         QVERIFY( !mask.ShowTripleTypeModelRangeIndividualCombo.contains( "3B660" ) );
         ( window.*reach( ParseChannel() ) )( "{}", mask );
         QVERIFY( mask.ShowTripleTypeModelRangeIndividualCombo.isEmpty() );
         QVERIFY( mask.has_tripleModelIndCombo_items.isEmpty() );
      }

      void combined_plots_are_offered_by_type()
      {
         US_ReporterGMP window;
         window.*reach( Combined() ) =
            QMap<QString, int>{ { "s,2DSA-IT", 1 }, { "s,PCSA", 1 }, { "D,2DSA-IT", 1 }, { "MW,2DSA-IT", 0 } };
         ( window.*reach( BuildCombined() ) )();
         QCOMPARE( describe( window.combPlotsTree ),
                   ( QStringList{ "D +", "D / 2DSA-IT +", "s +", "s / 2DSA-IT +", "s / PCSA +" } ) );
         QVERIFY( announced( window.combPlotsTree ) );
         find( window.combPlotsTree, "D / 2DSA-IT" )->setCheckState( 0, Qt::Unchecked );
         QCOMPARE( describe( window.combPlotsTree ).filter( "D" ).first(), QString( "D" ) );
      }

      void averages_are_offered_when_there_are_replicates()
      {
         US_ReporterGMP window;
         ( window.*reach( BuildMisc() ) )();
         QCOMPARE( describe( window.miscTree ), ( QStringList{ "User Input +", "Run Details +" } ) );
         ( window.*reach( Reset() ) )();
         window.channdesc_to_overlapping_wvls["2A"] = QStringList{ "280" };
         ( window.*reach( BuildMisc() ) )();
         QCOMPARE( describe( window.miscTree ),
                   ( QStringList{ "User Input +", "Run Details +", "Replicate Groups Averaging +" } ) );
         QVERIFY( announced( window.miscTree ) );
      }

      void the_users_choice_is_what_the_report_shows()
      {
         US_ReporterGMP window;
         profile( window );
         ( window.*reach( ParseGeneral() ) )( kGeneral );
         ( window.*reach( BuildGeneral() ) )();
         ( window.*reach( BuildTriples() ) )();
         ( window.*reach( BuildCombined() ) )();
         ( window.*reach( BuildMisc() ) )();
         find( window.genTree, "Cells" )->setCheckState( 0, Qt::Checked );
         find( window.genTree, "Solutions Info / Analyte" )->setCheckState( 0, Qt::Unchecked );
         find( window.perChanTree, "Channel 2A-UV/vis. / 280 nm Wavelength / PCSA Model" )->setCheckState( 0, Qt::Unchecked );
         find( window.combPlotsTree, "s / PCSA" )->setCheckState( 0, Qt::Unchecked );
         find( window.miscTree, "Run Details" )->setCheckState( 0, Qt::Unchecked );
         ( window.*reach( ToParameters() ) )();

         QCOMPARE( window.genMask_edited.ShowReportParts,
                   ( QMap<QString, bool>{
                      { "Analysis Profile", true }, { "Cells", true }, { "Solutions Info", false }, { "Speeds", true } } ) );
         QCOMPARE( window.genMask_edited.has_anagen_items, 1 );
         QCOMPARE( window.genMask_edited.has_ana2dsa_items, 1 );
         QCOMPARE( window.genMask_edited.has_anapcsa_items, 0 );
         auto& triples = window.perChanMask_edited;
         QCOMPARE( triples.ShowChannelParts,
                   ( QMap<QString, bool>{ { "Channel 2A-UV/vis.", true }, { "Channel 3B-Interf.", true } } ) );
         QCOMPARE( triples.ShowTripleModelParts["2A280"]["2DSA-IT"],
                   ( Texts{ { "Total Concentration", "2" },
                            { "RMSD Limit", "0" },
                            { "Minimum Intensity", "2" },
                            { "Loading Volume", "2" },
                            { "Integration Results", "0" } } ) );
         QCOMPARE( triples.has_tripleModelPlot_items["2A280"]["2DSA-IT"], 2 );
         QCOMPARE( triples.has_tripleModelPseudo3d_items["2A280"]["2DSA-IT"], 2 );
         QCOMPARE( triples.has_tripleModelIndCombo_items["2A280"]["2DSA-IT"], 1 );
         QCOMPARE( triples.has_tripleModel_items["2A280"]["PCSA"], 0 );
         QCOMPARE( window.combPlotsMask_edited.ShowCombPlotParts["s"], ( Texts{ { "2DSA-IT", "2" }, { "PCSA", "0" } } ) );
         QCOMPARE( window.miscMask_edited.ShowMiscParts,
                   ( QMap<QString, bool>{ { "User Input", true }, { "Run Details", false } } ) );

         // The models left to simulate: 2DSA-IT of 2A and 2DSA-MC of 3B
         QCOMPARE( window.count_part2_jobs(), 2 );
         window.*reach( Type() ) = "VELOCITY-MWL";
         QCOMPARE( window.count_part2_jobs(), 0 );
      }

      void a_changed_report_is_no_longer_the_profiles_report()
      {
         US_ReporterGMP window;
         ( window.*reach( ParseGeneral() ) )( kGeneral );
         ( window.*reach( BuildGeneral() ) )();
         window.GMP_report              = true;
         window.JsonMask_perChan_loaded = "{}";
         window.JsonMask_gen_loaded     = R"({"Analysis Profile":[{"2DSA Controls":{"s max":"0","s min":"2"},)"
                                          R"("General":{"Job":"2","Wait":"0"},"PCSA Controls":{"x max":"0"}}],"Cells":"0",)"
                                          R"("Solutions Info":[{"Analyte":"2","Buffer":"0"}],"Speeds":"2"})";
         ( window.*reach( ToParameters() ) )();
         QVERIFY( window.GMP_report );
         find( window.genTree, "Cells" )->setCheckState( 0, Qt::Checked );
         ( window.*reach( ToParameters() ) )();
         QVERIFY( !window.GMP_report );
      }

      void everything_can_be_selected_or_cleared()
      {
         US_ReporterGMP window;
         profile( window );
         ( window.*reach( ParseGeneral() ) )( kGeneral );
         ( window.*reach( BuildGeneral() ) )();
         ( window.*reach( BuildTriples() ) )();
         ( window.*reach( BuildCombined() ) )();
         ( window.*reach( BuildMisc() ) )();
         const QList<QTreeWidget*> trees{ window.genTree, window.perChanTree, window.combPlotsTree, window.miscTree };
         ( window.*reach( UnselectAll() ) )();
         for ( QTreeWidget* tree : trees )
         {
            QCOMPARE( describe( tree ).filter( QRegularExpression( " \\+( hidden)?$" ) ).size(), 0 );
         }
         // Also when only an item below the top is checked
         ( window.*reach( SelectAll() ) )();
         for ( QTreeWidget* tree : trees )
         {
            QCOMPARE( describe( tree ).filter( QRegularExpression( " \\+( hidden)?$" ) ).size(), describe( tree ).size() );
            find( tree, tree->topLevelItem( 0 )->text( 1 ).trimmed() )->setCheckState( 0, Qt::Unchecked );
         }
         ( window.*reach( SelectAll() ) )();
         ( window.*reach( CollapseAll() ) )();
         for ( QTreeWidget* tree : trees )
         {
            QCOMPARE( describe( tree ).filter( QRegularExpression( " \\+( hidden)?$" ) ).size(), describe( tree ).size() );
            QVERIFY( !tree->topLevelItem( 0 )->isExpanded() );
         }
         ( window.*reach( ExpandAll() ) )();
         for ( QTreeWidget* tree : { window.genTree, window.perChanTree, window.combPlotsTree } )
         {
            QVERIFY( tree->topLevelItem( 0 )->isExpanded() );
         }
      }

      void nothing_of_the_last_run_is_left()
      {
         US_ReporterGMP window;
         profile( window );
         ( window.*reach( ParseGeneral() ) )( kGeneral );
         ( window.*reach( BuildGeneral() ) )();
         ( window.*reach( BuildTriples() ) )();
         ( window.*reach( BuildCombined() ) )();
         ( window.*reach( BuildMisc() ) )();
         window.GMP_report              = false;
         window.JsonMask_gen_loaded     = "x";
         window.JsonMask_perChan_loaded = "x";
         window.*reach( Names() )       = { "2.A.280" };
         window.*reach( Dropped() )     = QStringList{ "2.A.280" };
         window.currProto.protoname     = "old";
         const QList<QString R::*> sections{ reach( Html() ),       reach( HtmlFailed() ),    reach( HtmlGeneral() ),
                                             reach( HtmlRotor() ),  reach( HtmlOperator() ),  reach( HtmlSpeed() ),
                                             reach( HtmlCells() ),  reach( HtmlSolutions() ), reach( HtmlOptical() ),
                                             reach( HtmlRanges() ), reach( HtmlScans() ),     reach( HtmlProfile() ),
                                             reach( Html2dsa() ),   reach( HtmlPcsa() ) };
         for ( QString R::*section : sections )
         {
            window.*section = "old";
         }
         ( window.*reach( Reset() ) )();
         for ( QString R::*section : sections )
         {
            QVERIFY( ( window.*section ).isEmpty() );
         }
         for ( QTreeWidget* tree : { window.genTree, window.perChanTree, window.combPlotsTree, window.miscTree } )
         {
            QCOMPARE( tree->topLevelItemCount(), 0 );
         }
         QVERIFY( window.GMP_report );
         QVERIFY( window.JsonMask_gen_loaded.isEmpty() && window.JsonMask_perChan_loaded.isEmpty() );
         QVERIFY( ( window.*reach( Triples() ) ).isEmpty() && ( window.*reach( Names() ) ).isEmpty() );
         QVERIFY( ( window.*reach( Models() ) ).isEmpty() && ( window.*reach( Combined() ) ).isEmpty() );
         QVERIFY( ( window.*reach( Individual() ) ).isEmpty() && ( window.*reach( Dropped() ) ).isEmpty() );
         QVERIFY( window.currProto.protoname != "old" && window.currAProf.pchans != QStringList( { "2A", "3B", "4A", "5A" } ) );

         // A second run's sections are its own
         ( window.*
           reach( ParseGeneral() ) )( R"({"Solutions Info":[{"Buffer":"1"}],"Analysis Profile":[{"General":{"New":"1"}}]})" );
         ( window.*reach( BuildGeneral() ) )();
         QCOMPARE( describe( window.genTree ),
                   ( QStringList{ "Analysis Profile +",
                                  "Analysis Profile / General +",
                                  "Analysis Profile / General / New +",
                                  "Solutions Info +",
                                  "Solutions Info / Buffer +" } ) );
      }

      void a_run_that_cannot_be_loaded_can_be_loaded_again()
      {
         US_ReporterGMP window( "AUTO" );
         Answers        answers;
         window.*reach( AbdeChannels() ) = QStringList{ "9A" };
         window.*reach( MwlChannels() )  = QStringList{ "9A" };
         window.*reach( Simulated() )    = true;
         answers.press                   = QStringList{ "OK", "Load Again" };
         Texts details{ { "aprofileguid", "pg" }, { "protocolName", "Prot" },    { "invID_passed", "7" },
                        { "runID", "77" },        { "experimentName", "Run-1" }, { "filename", "Run-1-RI,Run-1-IP" },
                        { "intensityID", "4" },   { "autoflowID", "31" },        { "analysisIDs", "5,6" },
                        { "statusID", "9" },      { "OptimaName", "Optima 1" },  { "dataSource", "INTENSITY" },
                        { "expType", "VELOCITY" } };
         ( window.*reach( LoadRun() ) )( details );
         QCOMPARE( window.*reach( ProfileId() ), QString( "pg" ) );
         QCOMPARE( window.*reach( Protocol() ), QString( "Prot" ) );
         QCOMPARE( window.*reach( Investigator() ), 7 );
         QCOMPARE( window.*reach( RunId() ), QString( "77" ) );
         QCOMPARE( window.*reach( RunName() ), QString( "Run-1" ) );
         QCOMPARE( window.*reach( File() ), QString( "Run-1-RI,Run-1-IP" ) );
         QCOMPARE( window.*reach( IntensityId() ), QString( "4" ) );
         QCOMPARE( window.*reach( RunNumber() ), QString( "31" ) );
         QCOMPARE( window.*reach( Requests() ), QString( "5,6" ) );
         QCOMPARE( window.*reach( StatusId() ), QString( "9" ) );
         QCOMPARE( window.*reach( Optima() ), QString( "Optima 1" ) );
         QCOMPARE( window.*reach( Source() ), QString( "INTENSITY" ) );
         QCOMPARE( window.*reach( Type() ), QString( "VELOCITY" ) );
         QCOMPARE( window.*reach( FullName() ), QString( "Run-1-run77 (combined RI+IP) " ) );
         QCOMPARE( window.lb_hdr1->text(), QString( "Report for run: Run-1-run77 (combined RI+IP) " ) );
         QVERIFY( !( window.*reach( Simulated() ) ) );
         QVERIFY( ( window.*reach( AbdeChannels() ) ).isEmpty() && ( window.*reach( MwlChannels() ) ).isEmpty() );
         const QStringList refused{ "Could not read the run protocol.",
                                    "The run's protocol or analysis profile could not be loaded." };
         QCOMPARE( answers.messages, refused );
         // Load Again loads the same run, and Close ends it
         QTRY_COMPARE( answers.messages, refused + refused );
         QTest::qWait( 50 );
         QCOMPARE( answers.messages.size(), 4 );
         QVERIFY( window.genTree->topLevelItemCount() == 0 );
      }

      void a_model_that_cannot_be_used_is_named_in_the_report()
      {
         US_ReporterGMP window;
         Texts          triple{ { "triple_name", "2.A.280" }, { "stage_name", "2DSA-IT" }, { "eID_updated", "2026-01-01" } };
         const auto     refused = [&]()
         {
            ( window.*reach( Html() ) ).clear();
            return ( window.*reach( LoadModel() ) )( triple ) ? QString( "loaded" ) : text( window.*reach( Html() ) );
         };
         window.gmp_stage( 3, "T" );
         QCOMPARE( refused(), QString( "Skipped: No model was found for 2.A.280 (2DSA-IT)." ) );
         ( window.*reach( ModelIds() ) )["2.A.280"]["2DSA-IT"] = "41";
         QCOMPARE( refused(), QString( "Skipped: Could not load model 41 for 2.A.280 (2DSA-IT)." ) );
         script.rows["get_model_info 41"] = { { 0, 0, modelXml( "", 0 ), "0.00001", 0, 0, "2026-01-02" } };
         QCOMPARE( refused(), QString( "Skipped: Model 41 for 2.A.280 (2DSA-IT) has no components." ) );
      }

      void velocity_models_keep_their_species_when_intermediate_records_are_invalid()
      {
         US_ReporterGMP window;
         const QString  original = "00000000-0000-4000-8000-000000000003";
         const auto     guid     = []( int n ) { return QString( "abcd0000-0000-4000-8000-00000000000%1" ).arg( n ); };
         auto&          ids      = ( window.*reach( MwlGuids() ) )["2A"];
         auto&          names    = ( window.*reach( MwlNames() ) )["2A"];
         for ( int n = 1; n <= 5; ++n )
         {
            ids << " " + guid( n ) + " ";
            names << QString( "S%1" ).arg( n );
            if ( n == 2 )
            {
               continue; // No database row.
            }
            script.rows["get_modelID " + guid( n )] = { { n } };
            // One lookup returns a different model, another has no components.
            const QString xml = modelXml( "", n == 4 ? 0 : n ).replace( original, n == 3 ? guid( 1 ) : guid( n ).toUpper() );
            script.rows[QString( "get_model_info %1" ).arg( n )] = { { 0, 0, xml, "0.00001", 0, 0, "2026-01-02" } };
         }
         QList<US_Model> models;
         QStringList     species;
         QCOMPARE( ( window.*reach( LoadMwl() ) )( "2A", models, species ), 2 );
         QCOMPARE( species, ( QStringList{ "S1", "S5" } ) );
         QCOMPARE( models.size(), 2 );
         QCOMPARE( models.first().modelGUID.toLower(), guid( 1 ) );
         QCOMPARE( models.last().modelGUID.toLower(), guid( 5 ) );
         QCOMPARE( models.last().components.size(), 5 );
         QCOMPARE( ( window.*reach( LoadMwl() ) )( "3B", models, species ), 0 );
         QVERIFY( models.isEmpty() );
         QVERIFY( species.isEmpty() );
      }

      void a_model_is_kept_as_loaded()
      {
         script.rows["get_model_info 41"] = { { 0, 0, modelXml( "", 2 ), "0.00001", 0, 0, "2026-01-02" } };
         US_ReporterGMP        window;
         US_DataIO::EditedData data;
         window.*reach( Edited() )                             = &data;
         ( window.*reach( ModelIds() ) )["2.A.280"]["2DSA-IT"] = "41";
         Texts triple{ { "triple_name", "2.A.280" }, { "stage_name", "2DSA-IT" }, { "eID_updated", "2026-01-01" } };
         window.gmp_stage( 3, "T" );
         QVERIFY( ( window.*reach( LoadModel() ) )( triple ) );
         QCOMPARE( ( window.*reach( Used() ) ).components.size(), 2 );
         QCOMPARE( ( window.*reach( Used() ) ).editDataUpdated, QString( "2026-01-01" ) );
         QCOMPARE( ( window.*reach( Used() ) ).timeCreated, QString( "2026-01-02" ) );
         QCOMPARE( ( window.*reach( Used() ) ).components[1].s, 2e-13 );
         QCOMPARE( triple.value( "mID" ), QString( "41" ) );
         QVERIFY( !( window.*reach( Dmga() ) ) );
      }

      void a_model_is_moved_to_the_experiments_conditions()
      {
         US_ReporterGMP        window;
         US_DataIO::EditedData data;
         data.scanData.resize( 2 );
         data.scanData[0].temperature = data.scanData[1].temperature = 20.0;
         window.*reach( Edited() )                                   = &data;
         window.*reach( Vbar() )                                     = "0.73";
         window.*reach( Density() )                                  = DENS_20W;
         window.*reach( Viscosity() )                                = 2 * VISC_20W;
         US_Model                      model;
         US_Model::SimulationComponent c;
         c.s = 4e-13, c.D = 6e-7, c.vbar20 = 0.72, c.signal_concentration = 0.5, c.extinction = 2;
         model.components << c;
         c.vbar20 = 0, c.extinction = 0, c.molar_concentration = 7;
         model.components << c;
         window.*reach( Used() ) = model;
         ( window.*reach( Adjust() ) )();
         const auto  near  = []( double value, double expected ) { return qAbs( value / expected - 1 ) < 0.001; };
         const auto& moved = ( window.*reach( Model() ) ).components;
         // Twice the viscosity of water halves both coefficients
         QVERIFY2( near( moved[0].s, 2e-13 ), qPrintable( QString::number( moved[0].s ) ) );
         QVERIFY2( near( moved[0].D, 3e-7 ), qPrintable( QString::number( moved[0].D ) ) );
         QVERIFY( near( moved[1].s, 2e-13 ) );
         QCOMPARE( moved[0].vbar20, 0.72 );
         QCOMPARE( moved[1].vbar20, 0.73 );
         QCOMPARE( moved[0].molar_concentration, 0.25 );
         QCOMPARE( moved[1].molar_concentration, 7.0 );
         QVERIFY( !( window.*reach( ConstVbar() ) ) );
         // The model as loaded is not changed
         QCOMPARE( ( window.*reach( Used() ) ).components[0].s, 4e-13 );

         // In a denser buffer a shared vbar of the model is used, not the solution's
         for ( auto& each : model.components )
         {
            each.vbar20 = 0.60;
         }
         window.*reach( Used() )      = model;
         window.*reach( Density() )   = 1.1;
         window.*reach( Viscosity() ) = VISC_20W;
         ( window.*reach( Adjust() ) )();
         QVERIFY( window.*reach( ConstVbar() ) );
         const double buoyancy = ( 1 - 0.60 * 1.1 ) / ( 1 - 0.60 * DENS_20W );
         QVERIFY2( near( ( window.*reach( Model() ) ).components[0].s, 4e-13 * buoyancy ),
                   qPrintable( QString::number( ( window.*reach( Model() ) ).components[0].s ) ) );
      }

      void a_models_stage_is_found_by_its_guid()
      {
         US_ReporterGMP window;
         window.*reach( Names() )      = { "2.A.280", "3.A.280" };
         window.*reach( ModelGuids() ) = Nested{ { "2.A.280", { { "2DSA-IT", "g1" } } }, { "3.A.280", { { "2DSA-IT", "g2" } } } };
         const auto any = [&]( const char* model, const char* guid ) { return ( window.*reach( GuidExists() ) )( model, guid ); };
         const auto of  = [&]( const char* triple, const char* guid )
         { return ( window.*reach( GuidExistsFor() ) )( triple, "2DSA-IT", guid ); };
         QVERIFY( any( "2DSA-IT", "g1" ) && any( "2DSA-IT", "g2" ) );
         QVERIFY( !any( "2DSA-IT", "g3" ) && !any( "PCSA", "g1" ) );
         QVERIFY( of( "2A280", "g1" ) && of( "3A280", "g2" ) );
         QVERIFY( !of( "2A280", "g2" ) && !of( "4A280", "g1" ) );
      }

      void plots_fit_the_page_and_keep_their_shape()
      {
         const QString file = US_Settings::reportDir() + "/plot.png";
         QImage        image( 400, 100, QImage::Format_RGB32 );
         image.fill( Qt::white );
         QVERIFY( image.save( file ) );
         QPrinter printer( QPrinter::PrinterResolution );
         printer.setOutputFormat( QPrinter::PdfFormat );
         printer.setPageSize( QPageSize( QPageSize::Letter ) );
         const QSizeF   page = printer.pageLayout().paintRectPixels( printer.resolution() ).size();

         US_ReporterGMP window;
         window.*reach( Legends() )      = QMap<QString, QStringList>{ { file, { "(2A 280", "(3A 280" } } };
         window.*reach( LegendColors() ) = QMap<QString, QList<QColor>>{ { file, { QColor( "#ff0000" ), QColor( "#00ff00" ) } } };
         const auto html                 = [&]( const char* type )
         {
            ( window.*reach( Html() ) ).clear();
            ( window.*reach( PlotsHtml() ) )( { file, file }, type );
            return window.*reach( Html() );
         };
         const auto size = []( const QString& all )
         {
            const auto found = QRegularExpression( "height=\"([0-9.]+)\"width=\"([0-9.]+)\"" ).match( all );
            return QSizeF( found.captured( 2 ).toDouble(), found.captured( 1 ).toDouble() );
         };
         const auto    same = []( double a, double b ) { return qAbs( a - b ) < 0.01; };

         const QString triple = html( "" ), details = html( "RunDetails" ), combined = html( "CombPlots" ), other = html( "ABDE" );
         for ( const QString& all : { triple, details, combined, other } )
         {
            QCOMPARE( all.count( "<img src=\"" + file + "\"" ), 2 );
            QCOMPARE( all.count( "<p " ), 1 );
            QVERIFY( all.endsWith( "</p>\n" ) );
         }
         QVERIFY( same( size( triple ).width(), page.width() * 0.75 ) );
         QVERIFY( same( size( triple ).height(), page.width() * 0.75 / 4 ) );
         QVERIFY( same( size( details ).width(), page.width() * 0.75 * 0.9 ) );
         QVERIFY( same( size( details ).height(), page.width() * 0.75 * 0.9 / 4 ) );
         QVERIFY( qAbs( size( combined ).height() / ( page.height() * 0.55 ) - 1 ) < 1e-4 );
         QVERIFY( qAbs( size( combined ).width() / ( page.height() * 0.55 * 4 ) - 1 ) < 1e-4 );
         QCOMPARE( size( other ), size( triple ) );
         // Only these start a new page
         QVERIFY( other.contains( "pagebreak" ) );
         QVERIFY( !triple.contains( "pagebreak" ) && !details.contains( "pagebreak" ) && !combined.contains( "pagebreak" ) );
         // The combined plots' legend
         QVERIFY( !triple.contains( "2A 280" ) );
         QCOMPARE( combined.count( "<span style='color:#ff0000'>&#9726;</span>(2A 280)&nbsp;" ), 2 );
         QCOMPARE( combined.count( "<span style='color:#00ff00'>&#9726;</span>(3A 280)&nbsp;" ), 2 );
         ( window.*reach( LegendColors() ) ).clear();
         QCOMPARE( html( "CombPlots" ).count( "<span style='color:blue'>&#9726;</span>(3A 280)&nbsp;" ), 2 );
      }
};

US3_GUI_TEST_MAIN( TestReporterGmpChoices )
#include "test_us_reporter_gmp_choices.moc"
