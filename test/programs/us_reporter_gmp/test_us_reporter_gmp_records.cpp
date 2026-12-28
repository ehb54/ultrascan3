//! \file test_us_reporter_gmp_records.cpp
// What the GMP report takes from the database and says about it: the run's
// records, who did what at each stage, its solutions and its models.

#include "us3_gui_test_main.h"

#include <QSharedPointer>
#include <QTextDocument>

#include "scripted_db.h"
#include "us_reporter_gmp.h"
#include "us_session.h"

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

REACH( Autoflow, read_autoflow_record, Texts ( R::* )( int ) );
REACH( Analysis, read_autoflowAnalysis_record, Texts ( R::* )( IUS_DB2*, const QString& ) );
REACH( AnalysisHistory, read_autoflowAnalysisHistory_record, Texts ( R::* )( IUS_DB2*, const QString& ) );
REACH( Esign, read_autoflowGMPReportEsign_record, Texts ( R::* )( IUS_DB2* ) );
REACH( Intensity, read_autoflowIntensity, Texts ( R::* )( QString, IUS_DB2* ) );
REACH( Runs, list_all_autoflow_records, int ( R::* )( QList<QStringList>& ) );
REACH( Reports, list_all_gmp_reports_db, int ( R::* )( QList<QStringList>&, IUS_DB2* ) );
REACH( Experiment, get_expID_by_runID_invID, int ( R::* )( IUS_DB2*, QString ) );
REACH( Volume, get_loading_volume, double ( R::* )( int ) );
REACH( Models, scan_dbase_models, QStringList ( R::* )( QStringList ) );
REACH( Solution, add_solution_details, void ( R::* )( const QString, const QString, QString& ) );
REACH( Inputs, assemble_user_inputs_html, void ( R::* )() );
REACH( CheckDropped, check_for_dropped_triples, void ( R::* )() );
REACH( Parts, assemble_parts, void ( R::* )( QString& ) );
REACH( Times, format_needed_params, void ( R::* )() );
REACH( Html, html_assembled, QString R::* );
REACH( RunNumber, AutoflowID_auto, QString R::* );
REACH( StatusNumber, autoflowStatusID, QString R::* );
REACH( Profile, AProfileGUID, QString R::* );
REACH( Investigator, invID, int R::* );
REACH( Type, expType, QString R::* );
REACH( Source, dataSource, QString R::* );
REACH( Used, model_used, US_Model R::* );
REACH( Sim, simparams, US_SimulationParameters R::* );
REACH( Names, Array_of_tripleNames, QVector<QString> R::* );
REACH( Described, Triple_to_ModelsDesc, QMap<QString, Texts> R::* );
REACH( DroppedList, droppedTriplesList, QStringList R::* );
REACH( AbdeChannels, abde_channList, QStringList R::* );
REACH( AbdeMenisci, abde_menisc, QMap<QString, double> R::* );
REACH( AbdeEdited, editing_time_abde, QString R::* );
REACH( MwlEdited, editing_time_velmwl, QString R::* );
REACH( AbdeAnalysed, analysis_time_abde, QString R::* );
REACH( MwlAnalysed, analysis_time_velmwl, QString R::* );
REACH( File, FileName, QString R::* );
REACH( Duration, duration_str, QString R::* );
REACH( StageDelay, delay_stage_str, QString R::* );
REACH( Total, total_time_str, QString R::* );
REACH( UvDelay, delay_uvvis_str, QString R::* );
REACH( UvInterval, scanint_uvvis_str, QString R::* );
REACH( IntDelay, delay_int_str, QString R::* );
REACH( IntInterval, scanint_int_str, QString R::* );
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

QString text( const QString& html )
{
   QTextDocument document;
   document.setHtml( html );
   return document.toPlainText().simplified();
}

QDateTime utc( const char* time )
{
   return QDateTime::fromString( time, Qt::ISODate );
}

//! A row whose columns hold their own numbers.
QVector<QVariant> numbered( int columns )
{
   QVector<QVariant> row;
   for ( int i = 0; i < columns; i++ )
   {
      row << QString( "c%1" ).arg( i );
   }
   return row;
}

//! A stage record by person \a n, with further members.
QString by( int n, const QString& more = QString() )
{
   return QString( "{\"Person\":[{\"ID\":\"%1\",\"lname\":\"Last%1\",\"fname\":\"First%1\",\"email\":\"p%1@x.org\","
                   "\"level\":\"%1\"}]%2}" )
      .arg( n )
      .arg( more.isEmpty() ? QString() : "," + more );
}

QString person( int n )
{
   return QString( "User ID: %1 Name: Last%1, First%1 E-mail: p%1@x.org Level: %1" ).arg( n );
}

QByteArray editProfile( const char* meniscus, const char* left, const char* right )
{
   return QString( "<experiment><run><parameters><meniscus radius=\"%1\"/><data_range left=\"%2\" right=\"%3\"/>"
                   "</parameters></run></experiment>" )
      .arg( meniscus, left, right )
      .toUtf8();
}
} // namespace

class TestReporterGmpRecords : public QObject
{
      Q_OBJECT

   private:
      Script            script;
      QVector<QVariant> status;

      // The user interactions section, split at its headings
      QStringList       stages( US_ReporterGMP& window )
      {
         script.rows["read_autoflow_status_record 77"] = { status };
         window.*reach( StatusNumber() )               = "77";
         ( window.*reach( Html() ) ).clear();
         ( window.*reach( Inputs() ) )();
         QStringList all = ( window.*reach( Html() ) ).split( "<h3 align=left>" );
         for ( QString& part : all )
         {
            part = text( part );
         }
         return all;
      }
      static QString stage( const QStringList& all, const QString& name )
      {
         for ( const QString& part : all )
         {
            if ( part.section( ')', 0, 0 ).endsWith( name ) )
            {
               return part.section( ')', 1 ).trimmed();
            }
         }
         return "(no stage " + name + ")";
      }

   private slots:
      void init()
      {
         script = Script();
         status = QVector<QVariant>( 20 );
         US_Settings::set_us_inv_level( 3 );
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>( new ScriptedProvider( script ) ) );
      }

      void cleanup()
      {
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>() );
      }

      void a_runs_record_is_read_by_column()
      {
         script.rows["read_autoflow_history_record 12"] = { numbered( 28 ) };
         US_ReporterGMP    window;
         const QStringList names{ "protocolName",
                                  "CellChNumber",
                                  "TripleNumber",
                                  "duration",
                                  "experimentName",
                                  "experimentId",
                                  "runID",
                                  "status",
                                  "dataPath",
                                  "OptimaName",
                                  "runStarted",
                                  "invID_passed",
                                  "",
                                  "correctRadii",
                                  "expAborted",
                                  "label",
                                  "gmpRun",
                                  "filename",
                                  "aprofileguid",
                                  "analysisIDs",
                                  "intensityID",
                                  "statusID",
                                  "failedID",
                                  "operatorID",
                                  "devRecord",
                                  "gmpReviewID",
                                  "expType",
                                  "dataSource" };
         Texts             expected;
         for ( int i = 0; i < names.size(); i++ )
         {
            if ( !names[i].isEmpty() )
            {
               expected[names[i]] = QString( "c%1" ).arg( i );
            }
         }
         QCOMPARE( ( window.*reach( Autoflow() ) )( 12 ), expected );
         QVERIFY( ( window.*reach( Autoflow() ) )( 13 ).isEmpty() );
      }

      void an_analysis_record_is_read_by_column()
      {
         script.rows["read_autoflowAnalysis_record 5"]        = { numbered( 17 ) };
         script.rows["read_autoflowAnalysisHistory_record 6"] = { numbered( 17 ) };
         US_ReporterGMP    window;
         ScriptedDb        db( script );
         const QStringList names{ "requestID",      "triple_name",      "cluster",        "filename",     "aprofileGUID",
                                  "invID",          "CurrentGfacID",    "currentHPCARID", "status_json",  "status",
                                  "status_msg",     "create_time",      "update_time",    "create_userd", "update_user",
                                  "nextWaitStatus", "nextWaitStatusMsg" };
         Texts             expected;
         for ( int i = 0; i < names.size(); i++ )
         {
            expected[names[i]] = QString( "c%1" ).arg( i );
         }
         QCOMPARE( ( window.*reach( Analysis() ) )( &db, "5" ), expected );
         QVERIFY( ( window.*reach( Analysis() ) )( &db, "6" ).isEmpty() );
         QCOMPARE( ( window.*reach( AnalysisHistory() ) )( &db, "6" ), expected );
         QVERIFY( ( window.*reach( AnalysisHistory() ) )( &db, "5" ).isEmpty() );
      }

      void a_signing_record_may_be_in_the_history()
      {
         US_ReporterGMP window;
         ScriptedDb     db( script );
         window.*reach( RunNumber() ) = "31";
         const QStringList names{ "ID",
                                  "autoflowID",
                                  "autoflowName",
                                  "operatorListJson",
                                  "reviewersListJson",
                                  "eSignStatusJson",
                                  "eSignStatusAll",
                                  "createUpdateLogJson",
                                  "approversListJson",
                                  "smeListJson" };
         Texts             expected{ { "isEsignRecord", "YES" }, { "isHistory", "YES" } };
         for ( int i = 0; i < names.size(); i++ )
         {
            expected[names[i]] = QString( "c%1" ).arg( i );
         }
         QVERIFY( ( window.*reach( Esign() ) )( &db ).isEmpty() );
         script.rows["get_gmp_review_info_by_autoflowID_history 31"] = { numbered( 10 ) };
         QCOMPARE( ( window.*reach( Esign() ) )( &db ), expected );
         script.rows["get_gmp_review_info_by_autoflowID 31"] = { numbered( 10 ) };
         expected["isHistory"]                               = "NO";
         QCOMPARE( ( window.*reach( Esign() ) )( &db ), expected );
      }

      void intensities_are_read_for_one_or_many_wavelengths()
      {
         US_ReporterGMP window;
         ScriptedDb     db( script );
         script.rows["read_autoflow_intensity_record 4"] = { { R"({"RI":"1200"})" } };
         script.rows["read_autoflow_intensity_record 5"] = { { R"({"RI":[{"2A280":"900","2A260":"800"},{"3B260":"100"}]})" } };
         QCOMPARE( ( window.*reach( Intensity() ) )( "4", &db ), ( Texts{ { "singlewvl", "1200" } } ) );
         QCOMPARE( ( window.*reach( Intensity() ) )( "5", &db ),
                   ( Texts{ { "2A280", "900" }, { "2A260", "800" }, { "3B260", "100" } } ) );
         QVERIFY( ( window.*reach( Intensity() ) )( "6", &db ).isEmpty() );
      }

      void runs_are_listed_for_those_who_may_see_them()
      {
         const auto run = []( int         id,
                              const char* name,
                              const char* stage,
                              bool        started,
                              int         investigator,
                              const char* file,
                              const char* development )
         {
            QVector<QVariant> row( 19 );
            row[0] = id, row[5] = name, row[8] = stage, row[10] = "Optima 1", row[12] = investigator;
            row[11] = started ? utc( "2026-01-02T03:04:05Z" ) : QDateTime();
            row[13] = utc( "2026-01-01T02:03:04Z" );
            row[14] = "YES", row[15] = file, row[16] = 9, row[18] = development;
            return row;
         };
         script.rows["get_autoflow_history_desc"] = { run( 1, "One", "EDITING", true, 7, "One-RI", "NO" ),
                                                      run( 2, "Two", "REPORT", true, 8, "Two-RI,Two-IP", "NO" ),
                                                      run( 3, "Three", "LIVE_UPDATE", true, 7, "Three", "NO" ),
                                                      run( 4, "Four", "LIVE_UPDATE", false, 8, "Four", "NO" ),
                                                      run( 5, "Five", "REPORT", true, 7, "Five", "Processed" ) };
         script.rows["get_personID_from_GUID"]    = { { 7 } };
         QStringList person                       = US_Settings::defaultDB();
         while ( person.size() < 10 )
         {
            person << QString();
         }
         US_Settings::set_defaultDB( person );

         const QString      created = "2026-01-01 02:03 UTC";
         const QStringList  one{ "1", "One", "Optima 1", created, "COMPLETED", "LIMS_IMPORT", "YES" };
         const QStringList  two{ "2", "Two (combined RI+IP) ", "Optima 1", created, "COMPLETED", "REPORT", "YES" };
         const QStringList  three{ "3", "Three", "Optima 1", created, "RUNNING", "LIVE_UPDATE", "YES" };
         const QStringList  four{ "4", "Four", "Optima 1", created, "NOT STARTED", "LIVE_UPDATE", "YES" };

         US_ReporterGMP     window;
         QList<QStringList> runs{ { "old" } };
         QCOMPARE( ( window.*reach( Runs() ) )( runs ), 4 );
         QCOMPARE( runs, ( QList<QStringList>{ one, two, three, four } ) );
         // Below level 3 a person sees the runs they are the investigator of
         US_Settings::set_us_inv_level( 2 );
         QCOMPARE( ( window.*reach( Runs() ) )( runs ), 2 );
         QCOMPARE( runs, ( QList<QStringList>{ one, three } ) );
         // Someone the database does not know sees none, even of runs without an investigator
         script.rows["get_personID_from_GUID"]    = {};
         script.rows["get_autoflow_history_desc"] = { run( 6, "Six", "REPORT", true, 0, "Six", "NO" ) };
         QCOMPARE( ( window.*reach( Runs() ) )( runs ), 0 );
         QVERIFY( runs.isEmpty() );
      }

      void every_stage_of_a_finished_run_reads_completed()
      {
         US_ReporterGMP     window;
         QList<QStringList> runs;
         for ( const char* stage : { "EDITING", "EDIT_DATA", "ANALYSIS", "REPORT", "E-SIGNATURES" } )
         {
            QVector<QVariant> row( 19 );
            row[8] = stage, row[11] = utc( "2026-01-02T03:04:05Z" );
            script.rows["get_autoflow_history_desc"] = { row };
            ( window.*reach( Runs() ) )( runs );
            QCOMPARE( runs.value( 0 ).value( 4 ), QString( "COMPLETED" ) );
         }
      }

      void a_run_at_an_unlisted_stage_keeps_its_columns()
      {
         QVector<QVariant> row( 19 );
         row[0] = 1, row[5] = "One", row[8] = "CANCELED", row[10] = "Optima 1", row[14] = "YES";
         row[11] = row[13]                        = utc( "2026-01-02T03:04:05Z" );
         script.rows["get_autoflow_history_desc"] = { row };
         US_ReporterGMP     window;
         QList<QStringList> runs;
         ( window.*reach( Runs() ) )( runs );
         QCOMPARE( runs.value( 0 ),
                   ( QStringList{ "1", "One", "Optima 1", "2026-01-02 03:04 UTC", "UNKNOWN", "CANCELED", "YES" } ) );
      }

      void stored_reports_are_listed()
      {
         const QDateTime created                   = utc( "2026-01-01T02:03:04Z" );
         script.rows["get_autoflowGMPReport_desc"] = { { 3, 30, "Run three", "P", created, "three.pdf", "label 3" },
                                                       { 4, 40, "Run four", "P", created, "four.pdf", "label 4" } };
         US_ReporterGMP     window;
         ScriptedDb         db( script );
         QList<QStringList> reports{ { "old" } };
         QCOMPARE( ( window.*reach( Reports() ) )( reports, &db ), 2 );
         QCOMPARE( reports,
                   ( QList<QStringList>{ { "3", "Run three", "2026-01-01 02:03 UTC", "three.pdf", "label 3" },
                                         { "4", "Run four", "2026-01-01 02:03 UTC", "four.pdf", "label 4" } } ) );
      }

      void a_runs_experiment_is_its_investigators()
      {
         US_ReporterGMP window;
         ScriptedDb     db( script );
         window.*reach( Investigator() )                     = 7;
         script.rows["get_experiment_info_by_runID Run-1 7"] = { { 99, 55, 98 } };
         QCOMPARE( ( window.*reach( Experiment() ) )( &db, "Run-1" ), 55 );
         QCOMPARE( ( window.*reach( Experiment() ) )( &db, "Run-2" ), 0 );
      }

      void the_loading_volume_comes_from_the_cells_centerpiece()
      {
         US_ReporterGMP window;
         window.currProto.rpSpeed.ssteps.resize( 1 );
         window.currProto.rpSpeed.ssteps[0].speed = 10000;
         window.currProto.rpCells.used.resize( 2 );
         window.currProto.rpCells.used[0].cell         = 1;
         window.currProto.rpCells.used[0].centerpiece  = "Other";
         window.currProto.rpCells.used[1].cell         = 2;
         window.currProto.rpCells.used[1].centerpiece  = "Standard";
         ( window.*reach( Sim() ) ).rotorcoeffs[0]     = 1e-5;
         ( window.*reach( Sim() ) ).rotorcoeffs[1]     = 1e-10;
         ( window.*reach( Used() ) ).meniscus          = 6.0;
         script.rows["get_abstractCenterpiece_names"]  = { { "3", "Standard" }, { "4", "Unused" }, { "5", "Standard" } };
         script.rows["get_abstractCenterpiece_info 3"] = { { 0, "Standard", 0, "7.09", 0, 0, "1.2", "2.5" } };
         // (7.2^2 - 6^2) x 1000 x 1.2 cm x 2.5 degrees x pi / 360
         const double volume                           = ( window.*reach( Volume() ) )( 2 );
         QVERIFY2( qAbs( volume - 414.690 ) < 0.001, qPrintable( QString::number( volume, 'f', 6 ) ) );
         QCOMPARE( ( window.*reach( Volume() ) )( 1 ), 0.0 );
      }

      void models_are_listed_with_their_run_and_dataset()
      {
         const auto model = []( int id, const char* name, int edit )
         { return QVector<QVariant>{ id, QString( "g%1" ).arg( id ), name, 0, 0, 0, edit }; };
         script.rows["get_model_desc_by_editID 7 1"] = { model( 1, "Run-1.e1.a1.model", 1 ), model( 2, "Run-9.e1.a1.model", 1 ) };
         script.rows["get_model_desc_by_runID 7 Run-1"] = { model( 3, "Run-1.e2.a2.model", 20 ), model( 4, "Run-1.e3.a3", 30 ) };
         script.rows["get_model_desc_by_runID 7 Global-Run-1%"] = { model( 5, "Global-Run-1.e4.a4.model", 20 ) };
         script.rows["get_model_desc_by_runID 7 Global-%"]      = { model( 5, "Global-Run-1.e4.a4.model", 20 ),
                                                                    model( 6, "Global-X.e5.a5.model", 60 ) };
         script.rows["get_model_info 5"]                        = { { 0, 0, "<model dataDescrip=\"cell two\" x=\"y\">" } };
         script.rows["get_model_info 4"]                        = { { 0, 0, "<model x=\"y\">" } };
         script.rows["get_model_info 6"]                        = { { 0, 0, "<model dataDescrip=\"free\">" } };
         US_ReporterGMP window;
         window.*reach( Investigator() ) = 7;
         QCOMPARE( ( window.*reach( Models() ) )( { "Run-1" } ),
                   ( QStringList{ "UNASSIGNED\tg1\tRun-1.e1.a1\tfree",
                                  "Run-1\tg3\tRun-1.e2.a2\tcell two",
                                  "Run-1\tg4\tRun-1.e3.a3\t",
                                  "Global-Run-1\tg5\tGlobal-Run-1.e4.a4\tcell two",
                                  "UNASSIGNED\tg6\tGlobal-X.e5.a5\tfree" } ) );
         // Asked for, the unassigned models of every run are listed
         const QStringList all = ( window.*reach( Models() ) )( { "UNASSIGNED" } );
         QCOMPARE( all.filter( "\tg2\t" ).size(), 1 );
      }

      void a_solution_is_described()
      {
         script.rows["get_solution 8"]               = { { "sg", "Buffer <A>", "0.7300", "4.5", "note" } };
         script.rows["get_solutionBuffer 8"]         = { { "6", "bg", "PBS & salt" } };
         script.rows["get_buffer_info 6"]            = { { "bg", "PBS & salt", "4.6", "7.4", "1.002", "0.9983", 0, "1" } };
         script.rows["get_buffer_components 6"]      = { { "11", 0, 0, 0, "150" }, { "12", 0, 0, 0, "2.5" } };
         script.rows["get_buffer_component_info 11"] = { { "mM", "Sodium chloride", "1 2 3 4 5 6", "1 2 3 4 5 6", "0 to 1", 0 } };
         script.rows["get_buffer_component_info 12"] = { { "%", "Glycerol", "1 2 3 4 5 6", "1 2 3 4 5 6", "0 to 1", 0 } };
         script.rows["get_solutionAnalyte 8"]        = { { 0, "ag1", 0, "2" }, { 0, "ag2", 0, "0.5" } };
         script.rows["get_analyteID ag1"]            = { { "21" } };
         script.rows["get_analyteID ag2"]            = { { "22" } };
         script.rows["get_analyte_info 21"]          = {
            { 0, "Protein", "wwyycaaaaaaaaaaaaaaaaaaaaaaaaakk", "0.7311", "Protein <P>", 0, "3500.5" }
         };
         script.rows["get_analyte_info 22"] = { { 0, "Other", "", "0.61", "Sugar", 0, "180", 0 } };
         US_ReporterGMP window;
         QString        html;
         const auto     describe = [&]()
         {
            html.clear();
            ( window.*reach( Solution() ) )( "8", "keep <cold>", html );
            return text( html );
         };
         const QString general = "Solution Information Solution Name: Buffer <A> Solution Comment: keep <cold> "
                                 "Common VBar (20℃): 0.73 Storage Temperature (℃): 4.5";
         const QString analytes =
            " Analytes Information Analyte #1: Name: Protein <P> Molar Ratio: 2 Type: Protein Molecular Weight: 3500.5 D "
            "Vbar (20 ℃): 0.7311 Sequence Length: 32 Sequence Summary: wwyycaaaaa ... aaaaaaaakk "
            "25 A, 1 C, 2 K, 2 W, 2 Y, 32 tot AAs absorbing at 280 nm: 1 Cys, 2 Trp, 2 Tyr, 5 tot E280: 0 Extinction count: 1 "
            "Analyte #2: Name: Sugar Molar Ratio: 0.5 Type: Carbohydrate/Other Molecular Weight: 180 D Vbar (20 ℃): 0.61 "
            "Sequence Length: 0 Sequence Summary: (empty)";
         const QString buffer =
            " Buffer Information Buffer Name: PBS & salt Density (20℃, g/cm3): 0.9983 Viscosity (20℃, cP): 1.002 "
            "pH: 7.4 Compressibility: 4.6 Component Name: Sodium chloride (150 mM) Component Name: Glycerol (2.5 %)";

         QCOMPARE( describe(), general );
         window.genMask_edited.ShowSolutionParts = Texts{ { "Analyte Information", "2" }, { "Buffer Information", "2" } };
         QCOMPARE( describe(), general + analytes + buffer );
         window.genMask_edited.ShowSolutionParts = Texts{ { "Analyte Information", "2" }, { "Buffer Information", "0" } };
         QCOMPARE( describe(), general + analytes );
         window.genMask_edited.ShowSolutionParts = Texts{ { "Analyte Information", "0" }, { "Buffer Information", "2" } };
         QCOMPARE( describe(), general + buffer );
      }

      void a_sequence_is_counted_in_either_case()
      {
         script.rows["get_solution 8"]        = { { "sg", "S", "0", "0", "" } };
         script.rows["get_solutionBuffer 8"]  = { { "6", "bg", "B" } };
         script.rows["get_buffer_info 6"]     = { { "bg", "B", "0", "7", "1", "1", 0, "1" } };
         script.rows["get_solutionAnalyte 8"] = { { 0, "ag1", 0, "1" } };
         script.rows["get_analyteID ag1"]     = { { "21" } };
         for ( const char* sequence : { "wwyycaaakk", "WWYYCAAAKK", "WwYyCaAaKk" } )
         {
            script.rows["get_analyte_info 21"] = { { 0, "Protein", sequence, "0.73", "P", 0, "3500.5" } };
            US_ReporterGMP window;
            window.genMask_edited.ShowSolutionParts = Texts{ { "Analyte Information", "2" } };
            QString html;
            ( window.*reach( Solution() ) )( "8", "", html );
            const QString all = text( html );
            QVERIFY2( all.contains( "Sequence Summary: wwyycaaakk 3 A, 1 C, 2 K, 2 W, 2 Y, 10 tot" ), qPrintable( all ) );
         }
      }

      void a_missing_weight_is_calculated_for_a_protein_only()
      {
         script.rows["get_solution 8"]        = { { "sg", "S", "0", "0", "" } };
         script.rows["get_solutionBuffer 8"]  = { { "6", "bg", "B" } };
         script.rows["get_buffer_info 6"]     = { { "bg", "B", "0", "7", "1", "1", 0, "1" } };
         script.rows["get_solutionAnalyte 8"] = { { 0, "ag1", 0, "1" } };
         script.rows["get_analyteID ag1"]     = { { "21" } };
         const auto weight                    = [&]( const char* type, const char* sequence, const char* stored )
         {
            script.rows["get_analyte_info 21"] = { { 0, type, sequence, "0.73", "P", 0, stored } };
            US_ReporterGMP window;
            window.genMask_edited.ShowSolutionParts = Texts{ { "Analyte Information", "2" } };
            QString html;
            ( window.*reach( Solution() ) )( "8", "", html );
            return text( html ).section( "Molecular Weight: ", 1 ).section( " D ", 0, 0 );
         };
         // Triglycine: three residues and a water, with the program's rounded masses
         QVERIFY2( qAbs( weight( "Protein", "ggg", "0" ).toDouble() - 189.2 ) < 0.2,
                   qPrintable( weight( "Protein", "ggg", "0" ) ) );
         QCOMPARE( weight( "Protein", "ggg", "3500.5" ), QString( "3500.5" ) );
         QCOMPARE( weight( "Protein", "", "0" ), QString( "0" ) );
         QCOMPARE( weight( "Other", "ggg", "0" ), QString( "0" ) );
      }

      void nucleic_acids_are_named()
      {
         script.rows["get_solution 8"]        = { { "sg", "S", "0", "0", "" } };
         script.rows["get_solutionBuffer 8"]  = { { "6", "bg", "B" } };
         script.rows["get_buffer_info 6"]     = { { "bg", "B", "0", "7", "1", "1", 0, "1" } };
         script.rows["get_solutionAnalyte 8"] = { { 0, "ag1", 0, "1" }, { 0, "ag2", 0, "1" } };
         script.rows["get_analyteID ag1"]     = { { "21" } };
         script.rows["get_analyteID ag2"]     = { { "22" } };
         script.rows["get_analyte_info 21"]   = { { 0, "DNA", "", "0.55", "D", 0, "100" } };
         script.rows["get_analyte_info 22"]   = { { 0, "RNA", "", "0.55", "R", 0, "100" } };
         script.rows["get_nucleotide_info"]   = { { 1, 0, 0, 0, "0", "0", "0", "0", "0" } };
         US_ReporterGMP window;
         window.genMask_edited.ShowSolutionParts = Texts{ { "Analyte Information", "2" } };
         QString html;
         ( window.*reach( Solution() ) )( "8", "", html );
         const QString all = text( html );
         QVERIFY2( all.contains( "Name: D Molar Ratio: 1 Type: DNA " ), qPrintable( all ) );
         QVERIFY2( all.contains( "Name: R Molar Ratio: 1 Type: RNA " ), qPrintable( all ) );
         // Only a protein has residues that absorb
         QVERIFY2( !all.contains( "absorbing" ), qPrintable( all ) );
      }

      void each_stage_says_who_did_what_and_when()
      {
         status[0]  = by( 1, R"("RefScan":"manual","Comment when SAVED":"import RI")" );
         status[1]  = "T-import-RI";
         status[2]  = by( 2, R"("RefScan":"automated","Comment when SAVED":"import IP")" );
         status[3]  = "T-import-IP";
         status[4]  = by( 3, R"("Meniscus":[{"2 / A":"automated","3 / B":"manual"}],"Comment when SAVED":"edit RI")" );
         status[5]  = "T-edit-RI";
         status[6]  = by( 4, R"("Meniscus":[{"4 / A":"manual"}],"Comment when SAVED":"edit IP")" );
         status[7]  = "T-edit-IP";
         status[9]  = by( 5, R"("Remote Operation":"STOP","Comment":"leaking")" );
         status[10] = "T-stop";
         status[11] = by( 6, R"("Remote Operation":"SKIP")" );
         status[12] = "T-skip";
         status[14] = by( 7, R"("Comment":"start")" );
         status[15] = "T-start";
         script.files["download_editData 41"] = editProfile( "6.0123", "6.1", "7.0567" );
         script.files["download_editData 42"] = editProfile( "6.02", "6.2", "7.1" );

         US_ReporterGMP window;
         window.*reach( Type() )                                     = "VELOCITY";
         window.*reach( Source() )                                   = "INTENSITY";
         window.*reach( Names() )                                    = { "2.A.280", "3.B.Interference", "5.A.280" };
         ( window.*reach( Described() ) )["2.A.280"]["eID"]          = "41";
         ( window.*reach( Described() ) )["3.B.Interference"]["eID"] = "42";
         ( window.*reach( Described() ) )["5.A.280"]["eID"]          = "43";
         const QStringList all                                       = stages( window );

         QCOMPARE( stage( all, "(1. EXPERIMENT" ),
                   "Initiated by: " + person( 7 ) +
                      " Time of GMP Run Initiation: Initiated at: T-start (UTC) Comment at the Time of GMP Run Initiation: "
                      "Comment: start" );
         QCOMPARE( stage( all, "(2. LIVE_UPDATE" ),
                   "Operation Type:: Skipping Stage Performed by: " + person( 6 ) +
                      " Operation, Timestamp: Type: SKIP Performed at: T-skip (UTC) Reason for Operation: Comment: N/A "
                      "Operation Type:: Stopping Optima Performed by: " +
                      person( 5 ) +
                      " Operation, Timestamp: Type: STOP Performed at: T-stop (UTC) Reason for Operation: Comment: leaking" );
         QCOMPARE( stage( all, "(3. IMPORT" ),
                   "Data Type, Optics: IP (Interf.) Performed by: " + person( 2 ) +
                      " Reference Scan, Data Saving: Ref. Scan Method: automated Data Saved at: T-import-IP (UTC) "
                      "Comment at the Time of Data Saving: Comment: import IP Data Type, Optics: RI (UV/vis.) Performed by: " +
                      person( 1 ) +
                      " Reference Scan, Data Saving: Ref. Scan Method: manual Data Saved at: T-import-RI (UTC) "
                      "Comment at the Time of Data Saving: Comment: import RI" );
         QCOMPARE( stage( all, "(4. EDITING" ),
                   "Data Type, Optics: IP (Interf.) Performed by: " + person( 4 ) +
                      " Meniscus Position Determination: Channel: 4 / A Type: manual Edit Profile: Saved on: T-edit-IP (UTC) "
                      "Channel: 3 / B / Interference Selected Meniscus: 6.020 cm Left Data Range Limit: 6.200 cm "
                      "Right Data Range Limit: 7.100 cm Comment at the Time of Data Saving: Comment: edit IP "
                      "Data Type, Optics: RI (UV/vis.) Performed by: " +
                      person( 3 ) +
                      " Meniscus Position Determination: Channel: 2 / A Type: automated Channel: 3 / B Type: manual "
                      "Edit Profile: Saved on: T-edit-RI (UTC) Channel: 2 / A / 280 Selected Meniscus: 6.012 cm "
                      "Left Data Range Limit: 6.100 cm Right Data Range Limit: 7.057 cm "
                      "Channel: 5 / A / 280 Edit profile values not available "
                      "Comment at the Time of Data Saving: Comment: edit RI" );

         // Absorbance data has no reference scan
         window.*reach( Source() ) = "DiskAUC:Absorbance";
         const QString import      = stage( stages( window ), "(3. IMPORT" );
         QCOMPARE( import.count( "Ref. Scan Method: N/A" ), 2 );
      }

      void a_stage_with_nothing_recorded_is_left_out()
      {
         US_ReporterGMP window;
         window.*reach( Type() ) = "VELOCITY";
         QStringList all         = stages( window );
         QCOMPARE( stage( all, "(2. LIVE_UPDATE" ), QString( "(no stage (2. LIVE_UPDATE)" ) );
         QVERIFY( stage( all, "(3. IMPORT" ).isEmpty() );
         QVERIFY( stage( all, "(4. EDITING" ).isEmpty() );
         status[9] = by( 5, R"("Remote Operation":"STOP")" );
         all       = stages( window );
         QVERIFY( stage( all, "(2. LIVE_UPDATE" ).startsWith( "Operation Type:: Stopping Optima" ) );
         QVERIFY( !stage( all, "(2. LIVE_UPDATE" ).contains( "Skipping" ) );
      }

      void dropped_data_is_listed_and_not_reported_as_edited()
      {
         script.rows["get_aprofile_info pg"] = {
            { 0,
              0,
              "<p><channel_parms channel=\"2A\" chandesc=\"2A:UV/vis.:s\" load_volume=\"460\" report_id=\"5\"/>"
              "<channel_parms channel=\"3A\" chandesc=\"3A:Interf.:s\" load_volume=\"460\" report_id=\"7\"/></p>" }
         };
         script.rows["get_report_info_by_id 5"] = { { 0, 0, 0, 0, 0, "280", 0, 0, 0, "YES" } };
         script.rows["get_report_info_by_id 7"] = { { 0, 0, 0, 0, 0, "660", 0, 0, 0, "YES" } };
         status[0]                              = by( 1,
                         "\"Dropped\":[{\"Triples\":\"bubble\",\"Channels\":\"leak\"}],"
                                                      "\"DroppedItems\":[{\"Triples\":\"2A.280, 2A.260\",\"Channels\":\"4 / A\"}],"
                                                      "\"ScanDifference\":[\"2A: 90 of 100\",\"3A: 80 of 100\"]" );
         status[2]                              = by( 2 );
         status[4]                              = by( 3, R"("Meniscus":[{"2 / A":"automated","4 / A":"manual"}])" );
         US_ReporterGMP window;
         window.*reach( Type() )    = "VELOCITY";
         window.*reach( Profile() ) = "pg";
         ( window.*reach( CheckDropped() ) )();
         QCOMPARE( window.*reach( DroppedList() ), ( QStringList{ "2A.280", "3A.Interference" } ) );
         window.*reach( Names() ) = { "2.A.280", "2.A.260", "4.A.280" };
         const QStringList all    = stages( window );
         const QString     import = stage( all, "(3. IMPORT" );
         QVERIFY2( import.contains( "Comment: List of Dropped Triples: Triple Name: 3A.660 Data Type, Optics: RI" ),
                   qPrintable( import ) );
         QVERIFY2( import.endsWith( "List of Dropped Triples: Triple Name: 2A.280 "
                                    "Comments on [triples | channels | select channel] dropped: Dropped: Channels Comment: leak "
                                    "Dropped: Triples Comment: bubble Channels dropped: 4 / A Triples dropped: 2A.280, 2A.260 "
                                    "Scan Count Mismatch (Expected vs. Collected): 2A: 90 of 100 3A: 80 of 100" ),
                   qPrintable( import ) );
         const QString edit = stage( all, "(4. EDITING" );
         QVERIFY2( edit.contains( "Channel: 2 / A Type: automated Edit Profile: Saved on: (UTC) Channel: 2 / A / 260 "
                                  "Edit profile values not available Comment" ),
                   qPrintable( edit ) );

         // What the profile already lists is not repeated
         status[0] = by( 1, R"("Dropped":[{"Triples":"bubble"}],"DroppedItems":[{"Triples":"2A.280"}])" );
         QVERIFY( stage( stages( window ), "(3. IMPORT" ).endsWith( "Dropped: Triples Comment: bubble" ) );
      }

      void a_dropped_channels_triples_are_not_repeated()
      {
         status[0] = by( 1,
                         R"("Dropped":[{"Channels":"leak"}],)"
                         R"("DroppedItems":[{"Triples":"3B.230, 2A.260","Channels":"3 / B","Selected Channel":"5 / A"}])" );
         for ( const char* type : { "VELOCITY-MWL", "ABDE" } )
         {
            US_ReporterGMP window;
            window.*reach( Type() ) = type;
            const QString import    = stage( stages( window ), "(3. IMPORT" );
            QVERIFY2( import.endsWith( "Channels dropped: 3 / B Selected Channel dropped: 5 / A Triples dropped: 2A.260" ),
                      qPrintable( import ) );
         }
         status[0] = by( 1, R"("Dropped":[{"Channels":"leak"}],"DroppedItems":[{"Triples":"3B.230","Channels":"3 / B"}])" );
         US_ReporterGMP window;
         window.*reach( Type() ) = "ABDE";
         const QString import    = stage( stages( window ), "(3. IMPORT" );
         QVERIFY2( import.endsWith( "Channels dropped: 3 / B" ), qPrintable( import ) );
      }

      void a_density_gradient_run_reports_its_channels()
      {
         status[0]                                          = by( 1, R"("DroppedItems":[{"Channels":"4 / A"}])" );
         status[4]                                          = by( 3, R"("Meniscus":[{"2 / A":"x","3 / A":"x","4 / A":"x"}])" );
         status[5]                                          = "T-edit";
         status[16]                                         = by( 8, R"("Comment":"analysed")" );
         status[17]                                         = "T-abde";
         const QDateTime day                                = utc( "2026-01-02T03:04:05Z" );
         script.rows["get_editedDataFilenamesIDs Run-1-RI"] = { { "Run-1.E1.RI.2.A.260.xml", 41, 0, day },
                                                                { "Run-1.E2.RI.2.A.280.xml", 42, 0, day.addSecs( 60 ) },
                                                                { "Run-1.E0.RI.2.A.230.xml", 43, 0, day.addSecs( -60 ) },
                                                                { "Run-1.E3.RI.12.A.280.xml", 44, 0, day.addDays( 1 ) } };
         script.files["download_editData 42"]               = editProfile( "6.02", "6.2", "7.1" );
         script.rows["read_autoflowAnalysisABDE_record 31"] = {
            { 0,
              0,
              R"({"filename":{"x":1},"blcorrs":{"x":1},"note":"x","2A":{"percents":{"S1":{},"S2":{},"old":5},"selected_signals":["S2"]},)"
              R"("3A":{"percents":{"S1":{}}}})" }
         };
         US_ReporterGMP window;
         window.*reach( Type() )          = "ABDE";
         window.*reach( RunNumber() )     = "31";
         window.*reach( File() )          = "Run-1-RI";
         window.*reach( AbdeChannels() )  = QStringList{ "2A", "3A", "4A" };
         window.*reach( AbdeMenisci() )   = QMap<QString, double>{ { "2A", 6.01 }, { "3A", 6.03 } };
         window.currProto.rpRange.nranges = 1;
         window.currProto.rpRange.chrngs.resize( 1 );
         for ( int wavelengths = 1; wavelengths < 3; wavelengths++ )
         {
            window.currProto.rpRange.chrngs[0].wvlens = QList<double>{ 260, 280 }.mid( 0, wavelengths );
            const QStringList all                     = stages( window );
            QCOMPARE( stage( all, "(4. EDITING" ),
                      "Data Type, Optics: RI (UV/vis.) Performed by: " + person( 3 ) +
                         " Meniscus Position Determination: Channel: 2 / A Type: manual; Meniscus Value: 6.01 "
                         "Channel: 3 / A Type: manual; Meniscus Value: 6.03 Edit Profile: Saved on: T-edit (UTC) "
                         "Channel: 2 / A Selected Meniscus: 6.020 cm Left Data Range Limit: 6.200 cm "
                         "Right Data Range Limit: 7.100 cm Comment at the Time of Data Saving: Comment:" );
            QCOMPARE( stage( all, "(5. ANALYSIS" ),
                      "Performed by: " + person( 8 ) +
                         " Time of ABDE profiles processing: Processed at: T-abde (UTC) Comment at the Time of ABDE Profile "
                         "Processing: Comment: analysed Signals Selected for Report (Integration Results): 2A: S2 (of S1, S2) "
                         "3A: no selection recorded (all signals shown)" );
         }
         QCOMPARE( window.*reach( AbdeEdited() ), QString( "T-edit" ) );
         QCOMPARE( window.*reach( AbdeAnalysed() ), QString( "T-abde" ) );
         QVERIFY( ( window.*reach( MwlEdited() ) ).isEmpty() );
      }

      void a_multiwavelength_run_reports_its_channels()
      {
         status[4]                                            = by( 3 );
         status[5]                                            = "T-edit";
         status[18]                                           = by( 8, R"("Comment":"analysed")" );
         status[19]                                           = "T-mwl";
         script.rows["read_autoflowAnalysisVelMwl_record 31"] = {
            { R"({"2 / A":{"decision":"Accepted","models":{"S1":"mg1"}},"3 / A":{"decision":"Rejected"}})",
              "",
              R"({"2 / A":{"selected":["S1"],"available":["S1","S2"]},"4 / A":{"selected":[],"available":["S1"]}})" }
         };
         US_ReporterGMP window;
         window.*reach( Type() )      = "VELOCITY-MWL";
         window.*reach( RunNumber() ) = "31";
         QStringList all              = stages( window );
         QVERIFY2( stage( all, "(4. EDITING" ).contains( "Channel: 2 / A Edit profile values not available Comment" ),
                   qPrintable( stage( all, "(4. EDITING" ) ) );
         QCOMPARE( stage( all, "(5. ANALYSIS" ),
                   "Performed by: " + person( 8 ) +
                      " Time of VELOCITY-MWL analysis completion: Completed at: T-mwl (UTC) Comment at the Time of VELOCITY-MWL "
                      "Analysis Completion: Comment: analysed Channels' Decisions and Species Selected for Report (Integration "
                      "Results): 2 / A: Approved -- S1 (of S1, S2) 3 / A: Rejected 4 / A: Not decided -- (of S1)" );
         QCOMPARE( window.*reach( MwlEdited() ), QString( "T-edit" ) );
         QCOMPARE( window.*reach( MwlAnalysed() ), QString( "T-mwl" ) );
         QVERIFY( ( window.*reach( AbdeEdited() ) ).isEmpty() );
         script.rows.clear();
         QVERIFY( stage( stages( window ), "(5. ANALYSIS" )
                     .endsWith( "No species selection recorded (all species shown in the Report)." ) );
      }

      void an_automatic_fit_says_so()
      {
         US_ReporterGMP window;
         window.*reach( Type() ) = "VELOCITY";
         window.cAP2.job3auto    = true;
         status[8]               = R"([{"2 / A / 280":"modified, by Ada, One; 2026-07-07 07:07:07"}])";
         QCOMPARE( stage( stages( window ), "(5. ANALYSIS" ),
                   QString( "Meniscus positions have been determined automatically as best fit values for all channels. "
                            "Information on CANCELED analysis jobs: No CANCELLED jobs." ) );
      }

      void times_are_written_in_days_hours_and_minutes()
      {
         US_ReporterGMP window;
         window.currProto.rpSpeed.ssteps.resize( 1 );
         auto&      step = window.currProto.rpSpeed.ssteps[0];
         const auto time = []( int d, int h, int m, int s ) { return double( ( ( d * 24 + h ) * 60 + m ) * 60 + s ); };
         step.duration = time( 1, 2, 3, 4 ), step.delay_stage = time( 0, 5, 6, 7 ), step.total_time = time( 2, 8, 9, 10 );
         step.delay = time( 3, 11, 12, 13 ), step.scanintv = time( 0, 1, 14, 15 );
         step.delay_int = time( 4, 16, 17, 18 ), step.scanintv_int = time( 0, 2, 19, 20 );
         ( window.*reach( Times() ) )();
         QCOMPARE( window.*reach( Duration() ), QString( "1d 2h 3m " ) );
         QCOMPARE( window.*reach( StageDelay() ), QString( "5h 6m " ) );
         QCOMPARE( window.*reach( Total() ), QString( "2d 8h 9m " ) );
         QCOMPARE( window.*reach( UvDelay() ), QString( "3d 11h 12m " ) );
         QCOMPARE( window.*reach( UvInterval() ), QString( "1h 14m 15s " ) );
         QCOMPARE( window.*reach( IntDelay() ), QString( "4d 16h 17m " ) );
         QCOMPARE( window.*reach( IntInterval() ), QString( "2h 19m 20s " ) );
         QCOMPARE( step.duration, time( 1, 2, 3, 4 ) );
      }

      void only_the_chosen_parts_are_printed()
      {
         US_ReporterGMP window;
         window.*reach( HtmlFailed() )    = "failed ";
         window.*reach( HtmlGeneral() )   = "general ";
         window.*reach( HtmlRotor() )     = "rotor ";
         window.*reach( HtmlOperator() )  = "operator ";
         window.*reach( HtmlSpeed() )     = "speed ";
         window.*reach( HtmlCells() )     = "cells ";
         window.*reach( HtmlSolutions() ) = "solutions ";
         window.*reach( HtmlOptical() )   = "optical ";
         window.*reach( HtmlRanges() )    = "ranges ";
         window.*reach( HtmlScans() )     = "scans ";
         window.*reach( HtmlProfile() )   = "profile ";
         window.*reach( Html2dsa() )      = "2dsa ";
         window.*reach( HtmlPcsa() )      = "pcsa ";
         const QMap<QString, QString> parts{ { "General", "general" },
                                             { "Lab/Rotor", "rotor" },
                                             { "Operator", "operator" },
                                             { "Speeds and Speed", "speed" },
                                             { "Cell", "cells" },
                                             { "Solutions", "solutions" },
                                             { "Optical Systems", "optical" },
                                             { "Ranges", "ranges" },
                                             { "Scan Counts", "scans" },
                                             { "Analysis Profile", "profile 2dsa pcsa" } };
         auto&                        mask  = window.genMask_edited;
         const auto                   print = [&]()
         {
            QString html;
            ( window.*reach( Parts() ) )( html );
            return html.trimmed();
         };
         mask.has_anagen_items = mask.has_ana2dsa_items = mask.has_anapcsa_items = 1;
         window.*reach( Type() )                                                 = "VELOCITY";
         for ( auto part = parts.begin(); part != parts.end(); ++part )
         {
            mask.ShowReportParts.clear();
            for ( const QString& other : parts.keys() )
            {
               mask.ShowReportParts[other] = other == part.key();
            }
            QCOMPARE( print(), "failed " + part.value() );
         }
         mask.ShowReportParts    = QMap<QString, bool>{ { "Analysis Profile", true }, { "Scan Counts", true } };
         window.*reach( Type() ) = "VELOCITY-MWL";
         QCOMPARE( print(), QString( "failed profile 2dsa" ) );
         window.*reach( Type() ) = "ABDE";
         QCOMPARE( print(), QString( "failed profile" ) );
         window.*reach( Type() ) = "VELOCITY";
         mask.has_anagen_items   = 0;
         QCOMPARE( print(), QString( "failed 2dsa pcsa scans" ) );
         mask.has_ana2dsa_items = 0;
         QCOMPARE( print(), QString( "failed pcsa scans" ) );
         mask.has_anapcsa_items = 0;
         QCOMPARE( print(), QString( "failed scans" ) );
      }
};

US3_GUI_TEST_MAIN( TestReporterGmpRecords )
#include "test_us_reporter_gmp_records.moc"
