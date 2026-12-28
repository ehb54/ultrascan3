//! \file test_us_reporter_gmp_document.cpp
// The text of each section of the GMP report, the checks on the run itself,
// and a triple taken from its stored data through simulation to its plots.

#include "us3_gui_test_main.h"

#include <QMessageBox>
#include <QPushButton>
#include <QSharedPointer>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QTimer>

#include "scripted_db.h"
#include "us_reporter_gmp.h"
#include "us_session.h"
#include "us_time_state.h"
#include "us_util.h"

namespace
{
using Texts = QMap<QString, QString>;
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

REACH( Assemble, assemble_pdf, void ( R::* )( US_GmpProgress* ) );
REACH( Progress, progress_msg, US_GmpProgress* R::* );
REACH( Times, format_needed_params, void ( R::* )() );
REACH( RunDetails, assemble_run_details_html, void ( R::* )() );
REACH( Simulate, simulate_triple, bool ( R::* )( const QString, QString ) );
REACH( Html, html_assembled, QString R::* );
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
REACH( Type, expType, QString R::* );
REACH( Source, dataSource, QString R::* );
REACH( Simulated, simulatedData, bool R::* );
REACH( RunId, runID, QString R::* );
REACH( RunName, runName, QString R::* );
REACH( File, FileName, QString R::* );
REACH( Investigator, invID, int R::* );
REACH( Details, prot_details_at_report, Texts R::* );
REACH( Signers, eSign_details, Texts R::* );
REACH( Date, current_date, QString R::* );
REACH( Results, report_results, US_ReportResults R::* );
REACH( Storable, results_storable, bool R::* );
REACH( Current, currentTripleName, QString R::* );
REACH( ModelIds, Triple_to_ModelsDesc, QMap<QString, Texts> R::* );
REACH( Rmsd, rmsd_global, QString R::* );
REACH( SimData, sdata, US_DataIO::RawData* R::* );
REACH( Unsaved, unsaved_plots, QStringList R::* );

QString text( const QString& html )
{
   QTextDocument document;
   document.setHtml( html );
   return document.toPlainText().simplified();
}

void addChannel( US_ReporterGMP& window, const QString& cell, double wavelength, int n )
{
   const QString description = cell + ":UV/vis.:s" + QString::number( n );
   window.chndescs << description;
   window.chndescs_alt << description;
   window.ch_wvls[description] = { wavelength, wavelength + 20 };
   US_AnaProfile& p            = window.currAProf;
   p.pchans << cell;
   p.lc_ratios << n + 0.1, p.lc_tolers << n + 0.2, p.l_volumes << n + 0.3, p.lv_tolers << n + 0.4, p.data_ends << n + 0.5;
   p.ld_dens_0s << n + 0.6, p.gm_vbars << n + 0.7, p.gm_mws << n + 0.8;
   p.analysis_run << 1, p.report_run << 1, p.wvl_edit << int( wavelength ), p.ref_channels << 0, p.ref_use_channels << 0;
   window.scan_excl_beg << 0, window.scan_excl_nth << 1, window.scan_excl_end << 0;
   for ( int w = 0; w < 2; w++ )
   {
      US_ReportGMP& r = window.ch_reports[description][QString::number( wavelength + 20 * w )];
      r.tot_conc = 10 * n + w + 0.1, r.tot_conc_tol = 10 * n + w + 0.2, r.rmsd_limit = 10 * n + w + 0.3;
      r.av_intensity = 10 * n + w + 0.4, r.experiment_duration_tol = 10 * n + w + 0.5;
      r.experiment_duration = ( ( n * 24 + 2 ) * 60 + 3 + w ) * 60;
      US_ReportGMP::ReportItem i;
      i.type = "s", i.method = "2DSA-IT", i.range_low = 1.5 + w, i.range_high = 2.5 + w;
      i.integration_val = 3.5 + w, i.tolerance = 4.5 + w, i.total_percent = 5.5 + w;
      r.reportItems = { i };
   }
}

QString triple( const QString& name, int n, int w )
{
   const auto v = [n, w]( double tenth ) { return QString::number( 10 * n + w + tenth ); };
   return QString( " Report Parameters for Triple: %1 Total Concentration: %2 Total Concentration Tolerance: %3 "
                   "RMSD (upper limit): %4 Average Intensity: %5 Experiment Duration: %6d 2h %7m "
                   "Experiment Duration Tolerance: %8" )
      .arg( name, v( 0.1 ), v( 0.2 ), v( 0.3 ), v( 0.4 ) )
      .arg( n )
      .arg( 3 + w )
      .arg( v( 0.5 ) );
}
QString reportItem( int w )
{
   return QString( " Report Item #1: Type | Method Parameters Type: s Method: 2DSA-IT Range Low: %1 Range High: %2 "
                   "Integration Value: %3 Tolerance (%): %4 Fraction of Total (%): %5" )
      .arg( 1.5 + w )
      .arg( 2.5 + w )
      .arg( 3.5 + w )
      .arg( 4.5 + w )
      .arg( 5.5 + w );
}

// A reporter with a complete protocol and profile of two channels
struct Document
{
      US_ReporterGMP window;

      Document()
      {
         auto& protocol        = window.currProto;
         protocol.investigator = "7: Lee <Ann>", protocol.protoname = "Prot & Co", protocol.project = "Proj <1>";
         protocol.temperature = 20.5, protocol.temeq_delay = 11;
         ( window.*reach( Details() ) )["label"] = "Label <2>";
         protocol.rpRotor.laboratory = "Lab <3>", protocol.rpRotor.rotor = "Rotor <4>";
         protocol.rpRotor.calibration = "2026-01-02", protocol.rpRotor.instrname = "Optima <5>",
         protocol.rpRotor.exptype = "Velocity";
         protocol.rpSpeed.ssteps.resize( 1 );
         auto& step = protocol.rpSpeed.ssteps[0];
         step.speed = 42000, step.accel = 400, step.duration = 3600, step.delay_stage = 60, step.total_time = 7200;
         step.delay = 120, step.scanintv = 180, step.delay_int = 240, step.scanintv_int = 300;
         step.scancount = 90, step.scancount_int = 45;
         auto& cells = protocol.rpCells;
         cells.nused = 2;
         cells.used.resize( 2 );
         cells.used[0].cell = 2, cells.used[0].centerpiece = "Epon <6>", cells.used[0].windows = "quartz";
         cells.used[1].cell = 8, cells.used[1].centerpiece = "none", cells.used[1].windows = "none";
         cells.used[1].cbalance  = "Beckman counterbalance";
         protocol.rpSolut.nschan = 2;
         protocol.rpSolut.chsols.resize( 2 );
         protocol.rpSolut.chsols[0].channel = "2 / A", protocol.rpSolut.chsols[1].channel = "2 / B";
         protocol.rpSolut.chsols[0].ch_comment = "first", protocol.rpSolut.chsols[1].ch_comment = "second";
         protocol.rpOptic.nochan = 2;
         protocol.rpOptic.chopts.resize( 2 );
         protocol.rpOptic.chopts[0].channel = "2 / A", protocol.rpOptic.chopts[0].scan1 = "UV/visible";
         protocol.rpOptic.chopts[1].channel = "2 / B", protocol.rpOptic.chopts[1].scan2 = "Rayleigh";
         protocol.rpRange.nranges = 2;
         protocol.rpRange.chrngs.resize( 2 );
         protocol.rpRange.chrngs[0].channel = "2 / A", protocol.rpRange.chrngs[0].lo_rad = 5.75;
         protocol.rpRange.chrngs[0].hi_rad  = 7.15;
         protocol.rpRange.chrngs[0].wvlens  = { 230, 240, 250, 260, 270, 280, 290, 300, 310 };
         protocol.rpRange.chrngs[1].channel = "2 / B", protocol.rpRange.chrngs[1].lo_rad = 5.8;
         protocol.rpRange.chrngs[1].hi_rad = 7.2, protocol.rpRange.chrngs[1].wvlens = { 280 };
         // A new profile has a channel already
         auto& p = window.currAProf;
         p.pchans.clear();
         for ( QList<double>* list :
               { &p.lc_ratios, &p.lc_tolers, &p.l_volumes, &p.lv_tolers, &p.data_ends, &p.ld_dens_0s, &p.gm_vbars, &p.gm_mws } )
         {
            list->clear();
         }
         for ( QList<int>* list : { &p.analysis_run, &p.report_run, &p.wvl_edit, &p.ref_channels, &p.ref_use_channels } )
         {
            list->clear();
         }
         addChannel( window, "2A", 260, 1 );
         addChannel( window, "2B", 230, 2 );
         window.currAProf.aprofname = "Profile", window.currAProf.protoname = "Its protocol";
         window.*reach( Type() )     = "VELOCITY";
         window.*reach( Source() )   = "INSTRUMENT";
         window.*reach( RunId() )    = "77";
         window.*reach( RunName() )  = "Run <7>";
         window.*reach( Date() )     = "Jan 2, 2026";
         window.*reach( Storable() ) = false;
         auto& mask                  = window.genMask_edited;
         mask.ShowAnalysisGenParts   = Texts{ { "Channel General Settings", "2" },
                                              { "Report Parameters (per-triple)", "2" },
                                              { "Report Item Parameters (per-triple)", "2" } };
         mask.ShowAnalysis2DSAParts  = mask.ShowAnalysisPCSAParts =
            Texts{ { "Job Flow Summary", "2" }, { "Per-Channel Profiles", "2" } };
      }
      void assemble()
      {
         window.gmp_stage( 2, "T" );
         ( window.*reach( Html() ) ).clear();
         ( window.*reach( Times() ) )();
         ( window.*reach( Assemble() ) )( window.*reach( Progress() ) );
      }
      template <typename Tag> QString section( Tag tag )
      {
         return text( window.*reach( tag ) );
      }
};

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

QByteArray contents( const QString& path )
{
   QFile file( path );
   return file.open( QIODevice::ReadOnly ) ? file.readAll() : QByteArray();
}

// Stored data of cell 2, channel A at 280 nm: eight scans, 40000 rpm at 20 C
struct StoredTriple
{
      US_DataIO::RawData raw;
      Script&            script;

      explicit StoredTriple( Script& script ) : script( script )
      {
         memcpy( raw.type, "RA", 2 );
         memcpy( raw.rawGUID, "0123456789abcdef", 16 );
         raw.cell = 2, raw.channel = 'A', raw.description = "stored";
         for ( int i = 0; i <= 240; i++ )
         {
            raw.xvalues << 6.0 + i * 0.005;
         }
         for ( int i = 1; i <= 8; i++ )
         {
            US_DataIO::Scan scan;
            scan.temperature = 20, scan.rpm = 40000, scan.seconds = 900 * i, scan.wavelength = 280, scan.delta_r = 0.005;
            const double omega = 40000 * M_PI / 30;
            // The rotor reaches its speed in 100 seconds, which count as a third
            scan.omega2t       = omega * omega * ( scan.seconds - 100 * 2.0 / 3.0 );
            scan.rvalues.fill( 0.5, 241 );
            scan.interpolated = QByteArray( 31, '\0' );
            raw.scanData << scan;
         }
         const QString model = "<?xml version=\"1.0\"?><!DOCTYPE US_Model><ModelData version=\"1.0\"><model "
                               "description=\"Run-1.e1_a1_2DSA-IT_i1.model\" "
                               "modelGUID=\"00000000-0000-4000-8000-000000000003\" "
                               "editGUID=\"00000000-0000-4000-8000-000000000004\"><analyte name=\"SC1\" mw=\"60000\" "
                               "s=\"4e-13\" D=\"6e-7\" f=\"6.7e-8\" f_f0=\"1.3\" vbar20=\"0.72\" signal=\"0.5\" type=\"0\"/>"
                               "</model></ModelData>";
         script.rows["get_editedDataFilenamesIDs_forReport"] = { { "Run-1.2601010000.RA.2.A.280.xml", 41, 51, "2026-01-02" } };
         script.rows["get_model_info 61"]                    = { { 0, 0, model, "0.0001", 0, 0, "2026-01-03" } };
         script.rows["get_rawDataID_from_GUID"]              = { { 51, 5, 8 } };
         script.rows["get_solutionBuffer 8"]                 = { { "6", "bg", "Water" } };
         script.rows["get_buffer_info 6"]                    = { { "bg", "Water", "0", "7", "1.00194", "0.998234", 0, "1" } };
         script.rows["get_solution 8"]                       = { { "sg", "Sample", "0.72", "4", "" } };
      }
      void store()
      {
         QTemporaryDir         folder;
         US_DataIO::EditValues edit;
         edit.expType = "Velocity", edit.runID = "Run-1", edit.cell = "2", edit.channel = "A", edit.wavelength = "280";
         edit.editGUID = "11111111-2222-3333-4444-555555555555";
         edit.dataGUID = US_Util::uuid_unparse( (uchar*) raw.rawGUID );
         edit.meniscus = 6.0, edit.bottom = 7.2, edit.rangeLeft = 6.1, edit.rangeRight = 7.0, edit.plateau = 6.9;
         edit.baseline = 6.11, edit.ODlimit = 1.5;
         QCOMPARE( int( US_DataIO::writeRawData( folder.filePath( "a.auc" ), raw ) ), int( US_DataIO::OK ) );
         QCOMPARE( int( US_DataIO::writeEdits( folder.filePath( "a.xml" ), edit ) ), int( US_DataIO::OK ) );
         script.files["download_aucData 51"]  = contents( folder.filePath( "a.auc" ) );
         script.files["download_editData 41"] = contents( folder.filePath( "a.xml" ) );
         QVERIFY( !script.files["download_aucData 51"].isEmpty() && !script.files["download_editData 41"].isEmpty() );
      }
      // The readings are the simulated ones, 0.01 above and below in turn
      void readingsFrom( US_DataIO::RawData simulated )
      {
         for ( int s = 0; s < raw.scanData.size(); s++ )
         {
            raw.scanData[s].rvalues.fill( 0, 241 );
            for ( int i = 0; i < simulated.pointCount(); i++ )
            {
               const int at                = qRound( ( simulated.radius( i ) - 6.0 ) / 0.005 );
               raw.scanData[s].rvalues[at] = simulated.value( s, i ) + ( i % 2 ? 0.01 : -0.01 );
            }
         }
      }
};
} // namespace

class TestReporterGmpDocument : public QObject
{
      Q_OBJECT

   private:
      Script script;

   private slots:
      void init()
      {
         script                            = Script();
         script.rows["get_solution"]       = { { "sg", "Sample", "0.72", "4", "" } };
         script.rows["get_solutionBuffer"] = { { "6", "bg", "Water" } };
         script.rows["get_buffer_info"]    = { { "bg", "Water", "0", "7", "1.00194", "0.998234", 0, "1" } };
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>( new ScriptedProvider( script ) ) );
         QVERIFY( QDir().mkpath( US_Settings::reportDir() ) );
      }

      void cleanup()
      {
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>() );
      }

      void the_run_is_introduced()
      {
         Document document;
         ( document.window.*reach( Signers() ) ) = Texts{ { "operatorListJson", "[\"2. Lee, Ann\",\"3. Roe, Bo\"]" },
                                                          { "reviewersListJson", "[\"4. Poe, Cy\"]" },
                                                          { "approversListJson", "[\"5. Fox, Di\"]" } };
         document.assemble();
         const QString all = text( document.window.*reach( Html() ) );
         QVERIFY2( all.startsWith( "Created, Jan 2, 2026 with UltraScan-GMP Version " ), qPrintable( all ) );
         QVERIFY2( all.endsWith( "by AUC Solutions Report for Run: Run <7>" ), qPrintable( all ) );
         QVERIFY( !( document.window.*reach( Html() ) ).contains( "checksum", Qt::CaseInsensitive ) );
         QCOMPARE( document.section( HtmlGeneral() ),
                   QString( "General Settings Investigator: 7: Lee <Ann> Protocol Name: Prot & Co Run Label: Label <2> "
                            "Project: Proj <1> Run Temperature (℃): 20.5 Temperature-Equilibration Delay (mins): 11" ) );
         QCOMPARE( document.section( HtmlRotor() ),
                   QString( "Lab/Rotor Parameters Laboratory: Lab <3> Rotor: Rotor <4> Calibration Date: 2026-01-02" ) );
         const QString people = document.section( HtmlOperator() );
         QVERIFY2( people.startsWith( "Optima Machine/Operator Optima: Optima <5> Optima's RunID: 77 Operator(s): " ),
                   qPrintable( people ) );
         QVERIFY2( people.section( "Operator(s):", 1 ).section( "Reviewer(s):", 0, 0 ).contains( "Lee, Ann" ),
                   qPrintable( people ) );
         QVERIFY2( people.section( "Reviewer(s):", 1 ).section( "Approver(s):", 0, 0 ).contains( "Poe, Cy" ),
                   qPrintable( people ) );
         QVERIFY2( people.section( "Approver(s):", 1 ).contains( "Fox, Di" ), qPrintable( people ) );
         QVERIFY2( people.endsWith( "Experiment Type: Velocity" ), qPrintable( people ) );

         // Data that did not come from the instrument names no instrument run
         document.window.*reach( Source() )   = "INTENSITY";
         document.window.*reach( Type() )     = "VELOCITY-MWL";
         document.window.*reach( Storable() ) = true;
         document.assemble();
         const QString imported = document.section( HtmlOperator() );
         QVERIFY2( imported.contains( "Optima: dataDisk Optima's RunID: N/A" ), qPrintable( imported ) );
         QVERIFY2( imported.endsWith( "Experiment Type: Velocity-MWL" ), qPrintable( imported ) );
         QVERIFY( ( document.window.*reach( Html() ) ).contains( "checksum", Qt::CaseInsensitive ) );
      }

      void the_runs_settings_are_printed()
      {
         Document document;
         document.assemble();
         const QString uv = "UV-visible optics", rayleigh = "Interference optics";
         QString       printed = document.section( HtmlSpeed() );
         QCOMPARE( printed,
                   "Speed Parameters Rotor Speed (RPM): 42000 Acceleration (RMP/sec): 400 Active Scaning Time: 0d 1h 0m "
                   "Stage Delay: 0h 1m Total Time (without equilibration): 0d 2h 0m " +
                      uv + " (total): Delay to First Scan: 0d 0h 2m Scan Interval: 0h 3m 0s " + rayleigh +
                      " (per cell): Delay to First Scan: 0d 0h 4m Scan Interval: 0h 5m 0s" );
         QCOMPARE( document.section( HtmlCells() ),
                   QString( "Cell Centerpiece Usage # of Used Cells: 2 Cell Number: 2 Centerpiece: Epon <6> Windows: quartz "
                            "Cell Number: 8 Counterbalance: Beckman counterbalance Windows: N/A" ) );
         const QString solutions = document.section( HtmlSolutions() );
         QVERIFY2( solutions.startsWith( "Solutions for Channels # of Solution Channels: 2 Cell/Channel: 2 / A " ),
                   qPrintable( solutions ) );
         QVERIFY2( solutions.section( "Cell/Channel: 2 / A", 1 )
                      .section( "Cell/Channel: 2 / B", 0, 0 )
                      .contains( "Solution Comment: first" ),
                   qPrintable( solutions ) );
         QVERIFY2( solutions.section( "Cell/Channel: 2 / B", 1 ).contains( "Solution Comment: second" ), qPrintable( solutions ) );
         QCOMPARE( document.section( HtmlOptical() ),
                   QString( "Optical Systems # of Channels With Optics: 2 Cell/Channel: 2 / A UV/visible: "
                            "Cell/Channel: 2 / B Rayleigh:" ) );
         QCOMPARE( document.section( HtmlRanges() ),
                   QString( "Ranges # of Channels With Ranges: 2 Cell/Channel: 2 / A Selected Wavelength count: 9 "
                            "Selected Wavelength range: 230 to 310 Radius range: 5.75 to 7.15 "
                            "Selected Wavelengths: 230, 240, 250, 260, 270, 280, 290, 300, 310 "
                            "Cell/Channel: 2 / B Selected Wavelength count: 1 Radius range: 5.8 to 7.2 "
                            "Selected Wavelengths: 280" ) );

         // Optics that were not used are named as such
         for ( bool interference : { false, true } )
         {
            for ( auto& channel : document.window.currProto.rpOptic.chopts )
            {
               channel.scan1 = interference ? "" : "UV/visible", channel.scan2 = interference ? "Rayleigh" : "";
            }
            document.assemble();
            printed = document.section( HtmlSpeed() );
            QCOMPARE( printed.contains( uv + ": Not Used" ), interference );
            QCOMPARE( printed.contains( rayleigh + ": Not Used" ), !interference );
            QCOMPARE( printed.count( "Delay to First Scan" ), 1 );
         }
      }

      void a_cell_without_a_counterbalance_is_a_cell()
      {
         Document document;
         document.window.currProto.rpCells.used[1].cbalance = "";
         document.assemble();
         QVERIFY( document.section( HtmlCells() ).endsWith( "Cell Number: 8 Centerpiece: none Windows: none" ) );
      }

      void scan_counts_are_printed_for_the_optics_in_use()
      {
         Document      document;
         const QString heading = "Scan Counts, Intervals, and Exclusions For Optics in Use";
         const QString uv =
            " UV-visible optics: Scan Interval: 0h 3m 0s # Scans per Triple: 90 Exclusion Profiles: No Scan Exclusions";
         const QString rayleigh =
            " Interference optics: Scan Interval: 0h 5m 0s # Scans per Cell: 45 Exclusion Profiles: No Scan Exclusions";
         document.assemble();
         QCOMPARE( document.section( HtmlScans() ), heading + uv + rayleigh );
         document.window.scan_excl_beg = { 10, 0 };
         document.assemble();
         const QString excluded = document.section( HtmlScans() );
         QVERIFY2(
            excluded.contains( "Channel: Scan Begin: Include every Nth: Scan End: # Remaining Scans: 2A 10 1 0 80 2B 0 1 0 90" ),
            qPrintable( excluded ) );
         document.window.scan_excl_beg = { 0, 0 };
         auto& optics                  = document.window.currProto.rpOptic.chopts;
         optics[0].scan1               = "";
         document.assemble();
         QCOMPARE( document.section( HtmlScans() ), heading + rayleigh );
         optics[0].scan1 = "UV/visible", optics[1].scan2 = "";
         document.assemble();
         QCOMPARE( document.section( HtmlScans() ), heading + uv );
      }

      void the_analysis_profile_is_printed()
      {
         Document document;
         document.assemble();
         const QString heading = "Analysis Profile: General Settings and Reports Profile Name: Profile Protocol Name: Its protocol";
         const auto    channel = []( const QString& name, int n )
         {
            return QString( " Channel: %1:UV/vis.:s%2 Loading Ratio: %2.1 Ratio Tolerance (±%): %2.2 Loading Volume (µl): %2.3 "
                            "Volume Tolerance (±%): %2.4 Data End (cm): %2.5" )
               .arg( name )
               .arg( n );
         };
         const auto analysed = []( int wavelength, const char* reported )
         {
            return QString( " Run Analysis: YES Wavelength for Edit, 2DSA-FM & Fitmen Stages (nm): %1 Run Report: %2" )
               .arg( wavelength )
               .arg( reported );
         };
         const QString first = triple( "2A/260", 1, 0 ) + reportItem( 0 ) + triple( "2A/280", 1, 1 ) + reportItem( 1 );
         const QString next  = triple( "2B/230", 2, 0 ) + reportItem( 0 ) + triple( "2B/250", 2, 1 ) + reportItem( 1 );
         QCOMPARE( document.section( HtmlProfile() ),
                   heading + channel( "2A", 1 ) + analysed( 260, "YES" ) + first + channel( "2B", 2 ) + analysed( 230, "YES" ) +
                      next );

         // Channels that are not analyzed or not reported have no report parameters
         document.window.currAProf.analysis_run[0] = 0;
         document.window.currAProf.report_run[1]   = 0;
         document.assemble();
         QCOMPARE( document.section( HtmlProfile() ),
                   heading + channel( "2A", 1 ) + " Run Analysis: NO" + channel( "2B", 2 ) + analysed( 230, "NO" ) );

         // Only what was chosen is printed
         document.window.currAProf.analysis_run[0] = 1;
         auto& parts                               = document.window.genMask_edited.ShowAnalysisGenParts;
         parts["Channel General Settings"] = parts["Report Item Parameters (per-triple)"] = "0";
         document.assemble();
         const QString title = "Analysis Profile: General Settings and Reports";
         QCOMPARE( document.section( HtmlProfile() ), title + triple( "2A/260", 1, 0 ) + triple( "2A/280", 1, 1 ) );
         parts["Report Item Parameters (per-triple)"] = "2", parts["Report Parameters (per-triple)"] = "0";
         document.assemble();
         QCOMPARE( document.section( HtmlProfile() ), title + reportItem( 0 ) + reportItem( 1 ) );

         // Many wavelengths share the first one's report
         document.window.*reach( Type() ) = "VELOCITY-MWL";
         document.assemble();
         QCOMPARE( document.section( HtmlProfile() ), title + reportItem( 0 ) );
      }

      void a_density_gradient_profile_is_printed()
      {
         Document document;
         document.window.*reach( Type() )              = "ABDE";
         document.window.currAProf.ref_channels[1]     = 4;
         document.window.currAProf.ref_use_channels[0] = 4;
         document.assemble();
         const auto channel = []( const QString& name, int n, const QString& reference )
         {
            return QString( " Channel: %1:UV/vis.:s%2 Loading Density (g/ml): %2.6 Gradient Mat. vbar (ml/g): %2.7 "
                            "Gradient Mat. MW (g/mol): %2.8 Loading Volume (µl): %2.3 Volume Tolerance (±%): %2.4 "
                            "Run Analysis: YES Run Report: YES Reference Channel? %4 "
                            "Report Parameters for Triple: %1/%3 Experiment Duration: %2d 2h 3m "
                            "Experiment Duration Tolerance: %20.5 Report Item #1: Type | Method Parameters Type: s "
                            "Method: 2DSA-IT Range Low: 1.5 Range High: 2.5 Tolerance (%): 4.5 Fraction of Total (%): 5.5" )
               .replace( "%20.5", QString::number( n * 10 + 0.5 ) )
               .arg( name )
               .arg( n )
               .arg( n == 1 ? 260 : 230 )
               .arg( reference );
         };
         QCOMPARE( document.section( HtmlProfile() ),
                   "Analysis Profile: General Settings and Reports Profile Name: Profile Protocol Name: Its protocol" +
                      channel( "2A", 1, "NO Using Reference #: 4" ) + channel( "2B", 2, "YES Reference #: 4" ) );
      }

      void the_fitting_controls_are_printed()
      {
         Document document;
         auto&    c2 = document.window.cAP2;
         c2.grpoints = 11, c2.fitrng = 0.03, c2.fmb = "Meniscus", c2.rfiters = 5, c2.mciters = 100;
         US_AnaProfile::AnaProf2DSA::Parm2DSA p;
         p.channel = "2A", p.s_min = 1, p.s_max = 10, p.s_grpts = 64, p.k_min = 1.5, p.k_max = 4, p.k_grpts = 32;
         p.gridreps = 8, p.varyvbar = true, p.ff0_const = 1.25, p.cgrid_name = "", p.cust_grid = "";
         c2.parms  = { p };
         p.channel = "2B", p.varyvbar = false, p.cgrid_name = "Grid", p.cust_grid = "guid";
         c2.parms << p;
         const auto flow = []( const char* a, const char* b, const char* c, const char* automatic, const char* d, const char* e )
         {
            return QString( " Job Flow Summary: \"2DSA (TI Noise)\": Run? %1 \"2DSA-FM (TI+RI Noise)\": Run? %2 "
                            "Meniscus Grid Points: 11 Meniscus Fit Range (cm): 0.03 Fit Type: Meniscus \"FITMEN\": Run? %3 "
                            "Auto-pick? %4 \"2DSA-IT (TI+RI Noise)\": Run? %5 Refinement Iterations: 5 "
                            "\"2DSA-MC\": Run? %6 MonteCarlo Iterations: 100" )
               .arg( a, b, c, automatic, d, e );
         };
         const QString heading  = "Analysis Profile: 2DSA Controls";
         const QString channels = " Per-Channel Profile: Channel: 2A s Min, Max, Grid Points: 1, 10, 64 "
                                  "f/f0 Min, Max, Grid Points: 1.5, 4, 32 Grid Repetitions: 8 Custom Grid: N/A Varying Vbar: YES "
                                  "Constant f/f0: 1.25 Channel: 2B Custom Grid Name: Grid Custom Grid GUID: guid";
         bool* const   jobs[]   = { &c2.job1run, &c2.job2run, &c2.job3run, &c2.job3auto, &c2.job4run, &c2.job5run };
         for ( int on = 0; on < 6; on++ )
         {
            const char* said[6];
            for ( int i = 0; i < 6; i++ )
            {
               *jobs[i] = i == on;
               said[i]  = i == on ? "YES" : "NO";
            }
            document.assemble();
            QCOMPARE( document.section( Html2dsa() ),
                      heading + flow( said[0], said[1], said[2], said[3], said[4], said[5] ) + channels );
         }
         auto& parts               = document.window.genMask_edited.ShowAnalysis2DSAParts;
         parts["Job Flow Summary"] = "0";
         document.assemble();
         QCOMPARE( document.section( Html2dsa() ), heading + channels );
         parts["Per-Channel Profiles"] = "0";
         document.assemble();
         QCOMPARE( document.section( Html2dsa() ), heading );

         auto&                                cp = document.window.cAPp;
         US_AnaProfile::AnaProfPCSA::ParmPCSA q;
         q.channel = "2A", q.curv_type = "SL", q.x_type = "s", q.x_min = 1, q.x_max = 10, q.y_type = "f/f0", q.y_min = 1.5;
         q.y_max = 4, q.z_type = "vbar", q.z_value = 0.72, q.varcount = 6, q.grf_iters = 3, q.creso_pts = 200;
         q.noise_type = "none", q.treg_type = "auto", q.tr_alpha = 0.25, q.mc_iters = 50;
         cp.parms   = { q };
         cp.job_run = true;
         document.assemble();
         const QString controls = "Analysis Profile: PCSA Controls", run = " \"PCSA\": Run? ";
         const QString curve = " Channel: 2A Curve Type: SL X Axis Type, Min, Max: s, 1, 10 Y Axis Type, Min, Max: f/f0, 1.5, 4 "
                               "Z Axis Type, Value: vbar, 0.72 Variations Count: 6 Grid Fit Iterations: 3 "
                               "Curve Resolution Points: 200 Noise Type: none Tikhonov Regularization: auto Tikhonov Alpha: 0.25 "
                               "MonteCarlo Iterations: 50";
         QCOMPARE( document.section( HtmlPcsa() ), controls + run + "YES" + curve );
         cp.job_run = false;
         document.assemble();
         QCOMPARE( document.section( HtmlPcsa() ), controls + run + "no" );
         cp.job_run                                                               = true;
         document.window.genMask_edited.ShowAnalysisPCSAParts["Job Flow Summary"] = "0";
         document.assemble();
         QCOMPARE( document.section( HtmlPcsa() ), controls + curve );
         document.window.genMask_edited.ShowAnalysisPCSAParts["Per-Channel Profiles"] = "0";
         document.assemble();
         QCOMPARE( document.section( HtmlPcsa() ), controls );
      }

      void the_run_is_checked_from_its_time_state()
      {
         QTemporaryDir folder;
         const QString path = folder.filePath( "a.time_state.tmst" );
         US_TimeState  state;
         QCOMPARE( state.open_write_data( path, 60.0, 60.0 ), 0 );
         state.set_key( "Time", "I4" ), state.set_key( "RawSpeed", "F4" ), state.set_key( "Temperature", "F4" );
         state.set_key( "Scan", "I2" );
         // An hour, whose first scan is its third record
         for ( int i = 0; i <= 60; i++ )
         {
            state.set_value( "Time", 60 + 60 * i );
            state.set_value( "RawSpeed", i < 2 ? 100.0 : i == 60 || i % 2 ? 40006.0 : 40000.0 );
            state.set_value( "Temperature", i < 2 ? 25.0 : i == 60 || i % 2 ? 20.5 : 20.25 );
            state.set_value( "Scan", i == 2 ? 1 : i == 30 ? 2 : 0 );
            state.flush_record();
         }
         state.write_defs( 60.0 );
         state.close_write_data();

         script.rows["get_experiment_info_by_runID Run-T-RI 7"] = { { 0, 55 } };
         script.rows["get_experiment_timestate 55"]             = {
            { 3, "Run-T-RI.time_state.tmst", QString::fromUtf8( contents( folder.filePath( "a.time_state.xml" ) ) ), "", "", "" }
         };
         script.files["download_timestate 3"] = contents( path );
         QVERIFY( !script.files["download_timestate 3"].isEmpty() );

         Document document;
         auto&    window                 = document.window;
         window.*reach( Investigator() ) = 7;
         window.*reach( File() )         = "Run-T-RI,Run-T-IP";
         window.*reach( RunName() )      = "Run-T";
         auto& step                      = window.currProto.rpSpeed.ssteps[0];
         step.speed = 40000, step.accel = 400, step.duration = 3620;
         auto&      tolerance = window.ch_reports["2A:UV/vis.:s1"]["260"].experiment_duration_tol;
         const auto details   = [&]()
         {
            ( window.*reach( Html() ) ).clear();
            ( window.*reach( RunDetails() ) )();
            return text( window.*reach( Html() ) );
         };
         // 58 records alternate from the third on, and the last is high: 30 of 59 high.
         const auto expected = []( const QString& duration, const QString& speed, const QString& temperature )
         {
            return "Run Details Parameter: Target Value: Tolerance: Measured Value: Std. Dev. PASSED ? Duration 1 h 02 m " +
                   duration + " Speed (RPM) " + speed + " Temperature (℃) " + temperature;
         };
         tolerance                    = 4;
         window.currProto.temperature = 20;
         QString printed              = details();
         QVERIFY2( printed.startsWith( expected( "4% 1 h 00 m YES", "40000 ±4 40003.1 YES", "20 ±0.5 20.3771 0.124982 YES" ) ),
                   qPrintable( printed ) );
         // Target 3720 s: an hour is 3.2% short of it
         const auto checks = ( window.*reach( Results() ) ).entries( "run_checks" );
         QCOMPARE( checks.size(), 3 );
         QMap<QString, QJsonObject> byName;
         for ( const auto& value : checks )
         {
            const auto check = value.toObject();
            QCOMPARE( check.value( "passed" ), QJsonValue( true ) );
            byName.insert( check.value( "check" ).toString(), check );
         }
         QCOMPARE( byName.value( "duration" ).value( "target" ).toDouble(), 3720.0 );
         QCOMPARE( byName.value( "duration" ).value( "measured" ).toDouble(), 3600.0 );
         QCOMPARE( byName.value( "speed" ).value( "unit" ).toString(), QString( "rpm" ) );
         QCOMPARE( byName.value( "speed" ).value( "tolerance" ).toDouble(), 4.0 );
         const auto temperature = byName.value( "temperature" );
         QCOMPARE( temperature.value( "tolerance" ).toDouble(), 0.5 );
         QCOMPARE( temperature.value( "measured" ).toDouble(), ( 30 * 20.5 + 29 * 20.25 ) / 59 );
         ( window.*reach( Results() ) ).clear();
         tolerance                    = 3;
         step.speed                   = 40008;
         window.currProto.temperature = 21;
         printed                      = details();
         QVERIFY2( printed.startsWith( expected( "3% 1 h 00 m NO", "40008 ±4 40003.1 NO", "21 ±0.5 20.3771 0.124982 NO" ) ),
                   qPrintable( printed ) );
         const auto failed = ( window.*reach( Results() ) ).entries( "run_checks" );
         QCOMPARE( failed.size(), 3 );
         for ( const auto& value : failed )
         {
            QCOMPARE( value.toObject().value( "passed" ), QJsonValue( false ) );
         }
         QCOMPARE( ( window.*reach( Html() ) ).count( "<img " ), 2 );
         const QString plots = US_Settings::reportDir() + "/Run-T-run77/RunDetails_";
         for ( const char* name : { "Temperature", "Speed" } )
         {
            QVERIFY( ( window.*reach( Html() ) ).contains( plots + name + ".png" ) );
            QVERIFY( QFileInfo( plots + name + ".png" ).size() > 0 );
         }
      }

      void a_run_without_a_time_state_is_reported()
      {
         Document document;
         Answers  answers;
         document.window.*reach( File() )         = "Run-U";
         document.window.*reach( Investigator() ) = 7;
         ( document.window.*reach( RunDetails() ) )();
         script.rows["get_experiment_info_by_runID Run-U 7"] = { { 0, 56 } };
         ( document.window.*reach( RunDetails() ) )();
         QCOMPARE( answers.messages, ( QStringList{ "Experiment ID zero!!!: \n", "TimeState ID zero!!!: \n" } ) );
      }

      void a_triple_is_simulated_and_plotted()
      {
         StoredTriple stored( script );
         stored.store();
         US_ReporterGMP window;
         Answers        answers;
         for ( int i = 0; i < 20; i++ )
         {
            answers.press << "Continue";
         }
         window.*reach( File() )                    = "Run-1";
         window.*reach( RunName() )                 = "Run-1";
         window.*reach( RunId() )                   = "78";
         window.*reach( Investigator() )            = 7;
         window.*reach( Source() )                  = "INTENSITY";
         window.*reach( Simulated() )               = false;
         window.*reach( Type() )                    = "VELOCITY";
         window.*reach( Current() )                 = "2.A.280";
         ( window.*reach( ModelIds() ) )["2.A.280"] = Texts{ { "eID", "41" }, { "2DSA-IT", "61" } };
         auto& plots                                = window.perChanMask_edited.ShowTripleModelPlotParts["2A280"]["2DSA-IT"];
         QVERIFY2( ( window.*reach( Simulate() ) )( "2.A.280", "2DSA-IT" ), qPrintable( answers.messages.join( '|' ) ) );
         QVERIFY( !( window.*reach( Html() ) ).contains( "<img " ) );

         US_DataIO::RawData simulated = *( window.*reach( SimData() ) );
         QCOMPARE( simulated.scanData.size(), 8 );
         // The boundary moves outwards: a radius near the meniscus empties while the plateau stays
         QVERIFY( simulated.value( 0, 60 ) > 0.4 );
         QVERIFY( simulated.value( 7, 0 ) < 0.01 );
         QVERIFY( simulated.value( 7, 0 ) < simulated.value( 0, 60 ) );

         stored.readingsFrom( simulated );
         stored.store();
         const QStringList names{ "Experiment-Simulation Velocity Data (noise corrected)",
                                  "Experiment-Simulation Residuals",
                                  "Sedimentation Coefficient Distribution",
                                  "Molecular Weight Distribution",
                                  "Diffusion Coefficient Distribution",
                                  "f/f0-vs-s 2D Model",
                                  "f/f0-vs-MW 2D Model",
                                  "D-vs-s 2D Model",
                                  "D-vs-MW 2D Model" };
         const QStringList files{ "velocity_nc", "residuals", "s_distrib", "mw_distrib", "D_distrib",
                                  "ff0_vs_s",    "ff0_vs_mw", "D_vs_s",    "D_vs_mw" };
         for ( int i = 0; i < names.size(); i++ )
         {
            plots = Texts{ { names[i], "2" } };
            QDir( US_Settings::resultDir() + "/Run-1" ).removeRecursively();
            QDir( US_Settings::reportDir() + "/Run-1-run78" ).removeRecursively();
            ( window.*reach( Html() ) ).clear();
            QVERIFY( ( window.*reach( Simulate() ) )( "2.A.280", "2DSA-IT" ) );
            const double rmsd = ( window.*reach( Rmsd() ) ).toDouble();
            QVERIFY2( qAbs( rmsd - 0.01 ) < 1e-4, qPrintable( QString::number( rmsd ) ) );
            const QString html = window.*reach( Html() );
            QCOMPARE( html.count( "<img " ), 1 );
            const QString file = html.section( "<img src=\"", 1 ).section( '"', 0, 0 );
            QVERIFY2( file.startsWith( US_Settings::reportDir() + "/Run-1-run78/" ), qPrintable( file ) );
            QVERIFY2( file.endsWith( ".2A280." + files[i] + ".png" ), qPrintable( file ) );
            QVERIFY2( QFileInfo( file ).size() > 0, qPrintable( file ) );
         }
         QVERIFY( ( window.*reach( Unsaved() ) ).isEmpty() );
      }

      void a_triple_without_data_or_model_is_left_out()
      {
         StoredTriple stored( script );
         stored.store();
         US_ReporterGMP window;
         Answers        answers;
         window.*reach( File() )         = "Run-1";
         window.*reach( Investigator() ) = 7;
         QVERIFY( !( window.*reach( Simulate() ) )( "2.A.280", "2DSA-IT" ) );
         QCOMPARE( answers.messages, QStringList{ "No edited-data record is linked to triple 2.A.280." } );
         ( window.*reach( ModelIds() ) )["2.A.280"]["eID"] = "41";
         QVERIFY( !( window.*reach( Simulate() ) )( "2.A.280", "2DSA-IT" ) );
         QVERIFY( text( window.*reach( Html() ) ).contains( "No model was found for 2.A.280 (2DSA-IT)." ) );
      }
};

US3_GUI_TEST_MAIN( TestReporterGmpDocument )
#include "test_us_reporter_gmp_document.moc"
