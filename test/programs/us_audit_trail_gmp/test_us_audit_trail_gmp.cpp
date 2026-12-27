//! \file test_us_audit_trail_gmp.cpp
// The audit trail of a GMP run, from the stored records to the text a reader
// sees. A scripted database answers each query, the panel is filled as it is
// when a run is loaded, and the report's HTML is read back as plain text.

#include "us3_gui_test_main.h"

#include <QLineEdit>
#include <QSharedPointer>
#include <QTextDocument>
#include <QTreeWidget>
#include <QXmlStreamReader>

#include "scripted_db.h"
#include "us_audit_trail_gmp.h"
#include "us_session.h"

namespace
{
// The window has no public interface, so the test reaches its members through
// explicit instantiation, for which access is not checked.
template <typename Tag, typename Tag::type Member> struct Reach
{
      friend typename Tag::type reach( Tag )
      {
         return Member;
      }
};

#define REACH( Name, Type, Member )                                                                                                \
   struct Name                                                                                                                     \
   {                                                                                                                               \
         using type = Type;                                                                                                        \
         friend type reach( Name );                                                                                                \
   };                                                                                                                              \
   template struct Reach<Name, &US_auditTrailGMP::Member>

using Details   = QMap<QString, QString>;
using StatusMap = QMap<QString, QMap<QString, QString>>;

REACH( InitPanel, void ( US_auditTrailGMP::* )( Details& ), initPanel_auto );
REACH( ReadRun, Details ( US_auditTrailGMP::* )( int ), read_autoflow_record );
REACH( ParseStatus, StatusMap ( US_auditTrailGMP::* )( const QString, const QString ), parse_autoflowStatus_json );
REACH( Html, QString US_auditTrailGMP::*, html_assembled );
REACH( StatusID, int US_auditTrailGMP::*, autoflowStatusID );
REACH( ProfileGUID, QString US_auditTrailGMP::*, AProfileGUID );
REACH( SignTree, QTreeWidget* US_auditTrailGMP::*, eSignTree );
REACH( EventTree, QTreeWidget* US_auditTrailGMP::*, uInteractionsTree );

// The columns of read_autoflow_status_record, in the order the procedure returns them.
enum StatusColumn
{
   ImportRI,
   ImportRIts,
   ImportIP,
   ImportIPts,
   EditRI,
   EditRIts,
   EditIP,
   EditIPts,
   Analysis,
   StopOptima,
   StopOptimats,
   SkipOptima,
   SkipOptimats,
   AnalysisCancel,
   CreatedRun,
   CreatedRunts,
   AnalysisABDE,
   AnalysisABDEts,
   AnalysisVelMwl,
   AnalysisVelMwlts,
   Report,
   Reportts,
   StatusColumns
};

// A person entry with values that appear nowhere else.
QString person( const QString& tag )
{
   return QString( R"("Person":[{"ID":"%1-id","lname":"%1-last","fname":"%1-first","email":"%1@x.org","level":"%1-level"}])" )
      .arg( tag );
}

QString personText( const QString& tag )
{
   return QString( "User ID: %1-id Name: %1-last, %1-first E-mail: %1@x.org Level: %1-level" ).arg( tag );
}

} // namespace

class TestAuditTrailGmp : public QObject
{
      Q_OBJECT

   private:
      Script            script;
      QVector<QVariant> status;
      Details           run;
      Details           signature;

      // Loads the run and returns the report as a reader sees it, spaces collapsed.
      QString           report( US_auditTrailGMP& window )
      {
         script.rows["read_autoflow_status_record 77"] = { status };
         if ( !signature.isEmpty() )
         {
            script.rows["get_gmp_review_info_by_autoflowID 41"] = { signatureRow() };
         }
         window.*reach( StatusID() )    = 77;
         window.*reach( ProfileGUID() ) = "profile-guid";
         ( window.*reach( InitPanel() ) )( run );
         return text( window.*reach( Html() ) );
      }

      QString report()
      {
         US_auditTrailGMP window;
         return report( window );
      }

      static QString text( const QString& html )
      {
         QTextDocument document;
         document.setHtml( html );
         return document.toPlainText().simplified();
      }

      // The part of the report between two headings.
      static QString section( const QString& whole, const QString& from, const QString& to )
      {
         const int start = whole.indexOf( from );
         const int end   = whole.indexOf( to, start + from.size() );
         return start < 0 || end < 0 ? QString( "no section %1" ).arg( from )
                                     : whole.mid( start + from.size(), end - start - from.size() ).simplified();
      }

      QVector<QVariant> signatureRow() const
      {
         return { "5",
                  "41",
                  "run",
                  signature["operators"],
                  signature["reviewers"],
                  signature["status"],
                  signature["all"],
                  signature["log"],
                  signature["approvers"],
                  "[]" };
      }

      static QString fields( QTreeWidget* tree, int item )
      {
         QStringList parts;
         for ( int i = 0; i < tree->topLevelItem( item )->childCount(); ++i )
         {
            parts << tree->topLevelItem( item )->child( i )->data( 1, Qt::AccessibleTextRole ).toString().simplified();
         }
         return parts.join( " | " );
      }

      static const QString Initiation, LiveUpdate, Import, Editing, FitmenAnalysis, AbdeAnalysis, MwlAnalysis, ReportStage,
         Reassigned, Signatures;

   private slots:
      void init()
      {
         script    = Script();
         status    = QVector<QVariant>( StatusColumns );
         signature = Details();
         run       = { { "autoflowID", "41" },    { "gmp_runname", "Run-7" }, { "dataSource", "INSTRUMENT" },
                       { "expType", "VELOCITY" }, { "filename", "Run-7-f" },  { "protocolName", "protocol" },
                       { "invID_passed", "9" } };
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>( new ScriptedProvider( script ) ) );
      }

      void cleanup()
      {
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>() );
      }

      void a_run_is_read_from_its_history_record()
      {
         QVector<QVariant> row;
         for ( int i = 0; i < 28; ++i )
         {
            row << QString( "c%1" ).arg( i );
         }
         script.rows["read_autoflow_history_record 41"] = { row };

         US_auditTrailGMP window;
         const Details    details = ( window.*reach( ReadRun() ) )( 41 );
         const Details    expected{ { "protocolName", "c0" },  { "CellChNumber", "c1" },   { "TripleNumber", "c2" },
                                    { "duration", "c3" },      { "experimentName", "c4" }, { "experimentId", "c5" },
                                    { "runID", "c6" },         { "status", "c7" },         { "dataPath", "c8" },
                                    { "OptimaName", "c9" },    { "runStarted", "c10" },    { "invID_passed", "c11" },
                                    { "correctRadii", "c13" }, { "expAborted", "c14" },    { "label", "c15" },
                                    { "gmpRun", "c16" },       { "filename", "c17" },      { "aprofileguid", "c18" },
                                    { "analysisIDs", "c19" },  { "intensityID", "c20" },   { "statusID", "c21" },
                                    { "failedID", "c22" },     { "operatorID", "c23" },    { "devRecord", "c24" },
                                    { "gmpReviewID", "c25" },  { "expType", "c26" },       { "dataSource", "c27" } };
         QCOMPARE( details, expected );
         QVERIFY( ( window.*reach( ReadRun() ) )( 42 ).isEmpty() );
      }

      void the_title_names_the_run_and_initiation_names_the_person()
      {
         status[CreatedRun]   = "{" + person( "init" ) + R"(,"Comment":"first of three"})";
         status[CreatedRunts] = "2026-01-02 03:04:05";
         US_auditTrailGMP window;
         const QString    all = report( window );
         QVERIFY2( all.startsWith( "Audit Trail for GMP Run: Run-7" ), qPrintable( all.left( 200 ) ) );
         QCOMPARE( section( all, Initiation, LiveUpdate ),
                   "Initiated by: " + personText( "init" ) +
                      " Time of GMP Run Initiation: Initiated at: 2026-01-02 03:04:05 (UTC)"
                      " Comment at the Time of GMP Run Initiation: Comment: first of three" );
         const QString panel = fields( window.*reach( EventTree() ), 0 );
         for ( const char* value :
               { "init-id", "init-last,init-first", "init@x.org", "init-level", "2026-01-02 03:04:05 (UTC)", "first of three" } )
         {
            QVERIFY2( panel.contains( value ), qPrintable( panel ) );
         }
      }

      void a_run_without_events_says_so()
      {
         US_auditTrailGMP window;
         const QString    all = report( window );
         QCOMPARE( section( all, LiveUpdate, Import ), QString( "There were NO remote operations." ) );
         QCOMPARE( section( all, Import, Editing ), QString() );
         QCOMPARE( section( all, Editing, FitmenAnalysis ), QString() );
         QCOMPARE( section( all, FitmenAnalysis, ReportStage ),
                   QString( "Meniscus Position Determination from FITMEN_MANUAL stage: "
                            "Information on CANCELED analysis jobs: No CANCELLED jobs." ) );
         QCOMPARE( section( all, Reassigned, Signatures ), QString( "There were NO reviewer(s) reassignments." ) );
         QVERIFY( fields( window.*reach( EventTree() ), 1 ).contains( "There were NO remote operations." ) );
         QVERIFY( fields( window.*reach( EventTree() ), 4 ).contains( "No CANCELLED jobs." ) );
         QVERIFY( fields( window.*reach( EventTree() ), 6 ).contains( "There were NO reassignments." ) );
      }

      void remote_operations_name_the_person_the_time_and_the_reason()
      {
         status[StopOptima]   = "{" + person( "stop" ) + R"(,"Remote Operation":"STOP-type","Comment":"rotor noise"})";
         status[StopOptimats] = "2026-02-02 02:02:02";
         status[SkipOptima]   = "{" + person( "skip" ) + R"(,"Remote Operation":"SKIP-type"})";
         status[SkipOptimats] = "2026-03-03 03:03:03";
         US_auditTrailGMP window;
         const QString    all  = section( report( window ), LiveUpdate, Import );
         const QString    stop = "Performed by: " + personText( "stop" ) +
                              " Operation, Timestamp: Type: STOP-type Performed at: 2026-02-02 02:02:02 (UTC)"
                              " Reason for Operation: Comment: rotor noise";
         const QString skip = "Performed by: " + personText( "skip" ) +
                              " Operation, Timestamp: Type: SKIP-type Performed at: 2026-03-03 03:03:03 (UTC)"
                              " Reason for Operation: Comment: N/A";
         QVERIFY2( all.contains( stop ), qPrintable( all ) );
         QVERIFY2( all.contains( skip ), qPrintable( all ) );
         QCOMPARE( all.count( "Performed by" ), 2 );

         // One operation alone is reported once
         status[SkipOptima] = QVariant();
         const QString one  = section( report(), LiveUpdate, Import );
         QVERIFY2( one.contains( stop ) && one.count( "Performed by" ) == 1, qPrintable( one ) );
         status[SkipOptima] = status[StopOptima];
         status[StopOptima] = QVariant();
         QCOMPARE( section( report(), LiveUpdate, Import ).count( "Performed by" ), 1 );
      }

      void imports_are_reported_for_each_optical_system()
      {
         status[ImportRI]   = "{" + person( "ri" ) + R"(,"RefScan":"automatic","Comment when SAVED":"ri saved"})";
         status[ImportRIts] = "2026-04-04 04:04:04";
         status[ImportIP]   = "{" + person( "ip" ) + R"(,"RefScan":"manual","Comment when SAVED":"ip saved"})";
         status[ImportIPts] = "2026-05-05 05:05:05";
         const QString ip   = "Data Type, Optics: IP (Interf.) Performed by: " + personText( "ip" ) +
                            " Reference Scan, Data Saving: Ref. Scan Method: manual Data Saved at: 2026-05-05 05:05:05 (UTC)"
                            " Comment at the Time of Data Saving: Comment: ip saved";
         const QString ri = "Data Type, Optics: RI (UV/vis.) Performed by: " + personText( "ri" ) +
                            " Reference Scan, Data Saving: Ref. Scan Method: automatic Data Saved at: 2026-04-04 04:04:04 (UTC)"
                            " Comment at the Time of Data Saving: Comment: ri saved";
         QCOMPARE( section( report(), Import, Editing ), ip + " " + ri );

         // Absorbance data on disk has no reference scan
         run["dataSource"] = "DiskAUC:Absorbance";
         QCOMPARE(
            section( report(), Import, Editing ),
            QString( ip + " " + ri ).replace( "Method: manual", "Method: N/A" ).replace( "Method: automatic", "Method: N/A" ) );
      }

      void dropped_data_and_missing_scans_are_listed()
      {
         status[ImportRI] =
            "{" + person( "ri" ) +
            R"(,"Dropped":[{"Triples":"dust"},{"Channels":"leak"}],"DroppedItems":[{"Triples":"4B.280"},{"Channels":"3 / B"}],)"
            R"("ScanDifference":["2A.260: 50 vs. 48","2A.280: 50 vs. 47"]})";
         QString all = section( report(), Import, Editing );
         QVERIFY2( all.endsWith( "Comments on [triples | channels | select channel] dropped: "
                                 "Dropped: Channels Comment: leak Dropped: Triples Comment: dust "
                                 "Channels dropped: 3 / B Triples dropped: 4B.280 "
                                 "Scan Count Mismatch (Expected vs. Collected): 2A.260: 50 vs. 48 2A.280: 50 vs. 47" ),
                   qPrintable( all ) );
         QVERIFY( !all.contains( "List of Dropped Triples" ) );

         // Triples marked as dropped in the analysis profile are listed by name, and not twice
         script.rows["get_aprofile_info profile-guid"] = {
            { "",
              "",
              R"(<p><channel_parms channel="4B" chandesc="4B:UV/vis.:x" load_volume="1" report_id="11,12"/>)"
              R"(<channel_parms channel="5A" chandesc="5A:Interf.:x" load_volume="1" report_id="13"/>)"
              R"(<channel_parms channel="6A" chandesc="6A:UV/vis.:x" report_id="14"/></p>)" }
         };
         const auto triple = []( const QString& wavelength, const QString& dropped )
         { return Script::Rows{ { "", "", "", "", "", wavelength, "", "", "", dropped } }; };
         script.rows["get_report_info_by_id 11"] = triple( "280", "YES" );
         script.rows["get_report_info_by_id 12"] = triple( "260", "NO" );
         script.rows["get_report_info_by_id 13"] = triple( "660", "YES" );
         script.rows["get_report_info_by_id 14"] = triple( "230", "YES" );
         status[ImportIP]                        = "{" + person( "ip" ) + "}";
         all                                     = section( report(), Import, Editing );
         const QString ip                        = all.left( all.indexOf( "RI (UV/vis.)" ) );
         const QString ri                        = all.mid( ip.size() );
         QVERIFY2( ip.contains( "List of Dropped Triples: Triple Name: 5A.660" ) && ip.count( "Triple Name" ) == 1,
                   qPrintable( ip ) );
         QVERIFY2( ri.contains( "List of Dropped Triples: Triple Name: 4B.280 Comments" ), qPrintable( ri ) );
         QVERIFY2( ri.contains( "Channels dropped: 3 / B" ) && !ri.contains( "Triples dropped" ), qPrintable( ri ) );
      }

      // A channel that was dropped as a whole does not have its triples listed too.
      void triples_of_a_dropped_channel_are_not_repeated()
      {
         status[ImportRI] =
            "{" + person( "ri" ) +
            R"(,"Dropped":[{"Channels":"leak"}],"DroppedItems":[{"Channels":"3 / B"},{"Triples":"3B.230, 4B.280, 4B.290"}]})";
         for ( const char* type : { "VELOCITY-MWL", "ABDE" } )
         {
            run["expType"]    = type;
            const QString all = report();
            QVERIFY2( all.contains( "Channels dropped: 3 / B Triples dropped: 4B.280, 4B.290" ), qPrintable( all ) );
            QVERIFY( !all.contains( "3B.230" ) );
         }
         run["expType"] = "VELOCITY";
         QVERIFY( report().contains( "3B.230" ) );
      }

      void editing_reports_meniscus_and_range_of_the_edit_used()
      {
         status[ImportRI] = "{" + person( "ri" ) + R"(,"DroppedItems":[{"Channels":"3 / B"},{"Triples":"2A.300"}]})";
         status[EditRI]   = "{" + person( "ed" ) +
                          R"(,"Comment when SAVED":"edited","Meniscus":[{"2 / A / 280":"manual"},{"2 / A / 260":"automatic"},)"
                          R"({"3 / B / 280":"manual"},{"2 / A / 300":"manual"}]})";
         status[EditRIts] = "2026-06-06 06:06:06";
         const auto edit  = []( const QString& name, int id, const QString& date )
         { return QVector<QVariant>{ name, id, "", QDateTime::fromString( date, Qt::ISODate ) }; };
         script.rows["get_editedDataFilenamesIDs Run-7-f"] = { edit( "Run-7-f.e1.RI.2.A.280.xml", 101, "2026-01-01T00:00:00" ),
                                                               edit( "Run-7-f.e3.RI.2.A.280.xml", 103, "2026-01-03T00:00:00" ),
                                                               edit( "Run-7-f.e2.RI.2.A.280.xml", 102, "2026-01-02T00:00:00" ),
                                                               edit( "Run-7-f.e4.RI.2.B.280.xml", 104, "2026-01-04T00:00:00" ),
                                                               edit( "Run-7-f.e1.RI.2.A.260.xml", 105, "2026-01-01T00:00:00" ) };
         const auto xml                                    = []( const char* meniscus, const char* left, const char* right )
         {
            return QString(
                      R"(<experiment><run><parameters><meniscus radius="%1"/><data_range left="%2" right="%3"/></parameters></run></experiment>)" )
               .arg( meniscus, left, right )
               .toUtf8();
         };
         script.files["download_editData 101"] = xml( "5.1", "5.2", "7.0" );
         script.files["download_editData 103"] = xml( "5.80349", "5.90051", "7.1" );
         script.rows["get_modelAnalysisInfo"]  = { { "{}" } };
         const QString common                  = "Data Type, Optics: RI (UV/vis.) Performed by: " + personText( "ed" ) +
                                " Meniscus Position Determination: Channel: 2 / A / 260 Type: automatic"
                                " Channel: 2 / A / 280 Type: manual"
                                " Channel: 2 / A / 300 Type: manual"
                                " Edit Profile: Saved on: 2026-06-06 06:06:06 (UTC)"
                                " Channel: 2 / A / 260 Edit profile values not available"
                                " Channel: 2 / A / 280 ";
         const QString end = " Comment at the Time of Data Saving: Comment: edited";
         QCOMPARE( section( report(), Editing, FitmenAnalysis ),
                   common + "Selected Meniscus: 5.803 cm Left Data Range Limit: 5.901 cm Right Data Range Limit: 7.100 cm" + end );

         // The edit that the models were fitted to comes before a newer edit
         script.rows["get_modelAnalysisInfo 2.A.280 41"] = { { R"({"2DSA_IT":[{"editeddataID":"101"}]})" } };
         QCOMPARE( section( report(), Editing, FitmenAnalysis ),
                   common + "Selected Meniscus: 5.100 cm Left Data Range Limit: 5.200 cm Right Data Range Limit: 7.000 cm" + end );

         // Values are shown only when both could be read
         script.files["download_editData 101"] = "<p><meniscus radius=\"5.1\"/></p>";
         QCOMPARE( section( report(), Editing, FitmenAnalysis ), common + "Edit profile values not available" + end );
         script.files["download_editData 101"] = "<p><data_range left=\"5\" right=\"7\"/></p>";
         QCOMPARE( section( report(), Editing, FitmenAnalysis ), common + "Edit profile values not available" + end );
         script.files["download_editData 101"] = xml( "5.1", "5.2", "7.0" ).chopped( 8 );
         QCOMPARE( section( report(), Editing, FitmenAnalysis ), common + "Edit profile values not available" + end );
      }

      // The two parts of a combined run have their own files.
      void a_combined_run_uses_the_file_of_each_optical_system()
      {
         run["filename"] = "Run-7-f-IP, Run-7-f-RI";
         status[EditRI]  = "{" + person( "ed" ) + R"(,"Meniscus":[{"2 / A / 280":"manual"}]})";
         status[EditIP]  = "{" + person( "ed" ) + R"(,"Meniscus":[{"2 / A / Interference":"manual"}]})";
         for ( const char* part : { "RI", "IP" } )
         {
            const bool ri                                                               = QString( part ) == "RI";
            script.rows[QString( "get_editedDataFilenamesIDs Run-7-f-%1" ).arg( part )] = {
               { QString( "Run-7-f-%1.e.%1.2.A.%2.xml" ).arg( part, ri ? "280" : "660" ),
                 ri ? 1 : 2,
                 "",
                 QDateTime::currentDateTime() }
            };
         }
         script.rows["get_modelAnalysisInfo"] = { { "{}" } };
         script.files["download_editData 1"]  = R"(<p><meniscus radius="5.111"/><data_range left="5.2" right="7"/></p>)";
         script.files["download_editData 2"]  = R"(<p><meniscus radius="5.222"/><data_range left="5.3" right="7"/></p>)";
         const QString all                    = section( report(), Editing, FitmenAnalysis );
         const int     split                  = all.indexOf( "RI (UV/vis.)" );
         QVERIFY2( all.left( split ).contains( "Selected Meniscus: 5.222 cm" ), qPrintable( all ) );
         QVERIFY2( all.mid( split ).contains( "Selected Meniscus: 5.111 cm" ), qPrintable( all ) );
      }

      void analysis_lists_who_set_each_meniscus_and_who_cancelled_jobs()
      {
         status[Analysis] =
            R"([{"2 / A / 280":"modified, by Ada, One; 2026-07-07 07:07:07"},{"2 / B / 280":"best fit selected, by Bo, Two"}])";
         status[AnalysisCancel] =
            R"({"3 / A / 280":"CANCELED, by Cy, Three; COMMENT, wrong buffer; 2026-08-08 08:08:08","3 / B / 280":"CANCELED, by Di, Four"})";
         US_auditTrailGMP window;
         QCOMPARE( section( report( window ), FitmenAnalysis, ReportStage ),
                   QString( "Meniscus Position Determination from FITMEN_MANUAL stage: "
                            "Channel: 2 / A / 280, modified, by: Ada, One, at: 2026-07-07 07:07:07 (UTC) "
                            "Channel: 2 / B / 280, best fit selected, by: Bo, Two, at: N/A (UTC) "
                            "Information on CANCELED analysis jobs: "
                            "Jobs Canceled for: 3 / A / 280, Jobs Canceled by: Cy, Three, Reason: COMMENT, wrong buffer, "
                            "When: 2026-08-08 08:08:08 (UTC) "
                            "Jobs Canceled for: 3 / B / 280, Jobs Canceled by: Di, Four, Reason: N/A, When: N/A (UTC)" ) );
         const QString panel = fields( window.*reach( EventTree() ), 4 );
         for ( const char* value : { "2 / A / 280",
                                     "modified",
                                     "Ada, One",
                                     "2026-07-07 07:07:07 (UTC)",
                                     "3 / A / 280",
                                     "Cy, Three",
                                     "wrong buffer",
                                     "2026-08-08 08:08:08 (UTC)" } )
         {
            QVERIFY2( panel.contains( value ), qPrintable( panel ) );
         }

         // With automatic positions there is nobody to name
         script.rows["get_aprofile_info profile-guid"] = {
            { "", "", R"(<p><p_2dsa><job_fitmen run="1" interactive="0"/></p_2dsa></p>)" }
         };
         QVERIFY( section( report(), FitmenAnalysis, ReportStage )
                     .startsWith( "Meniscus positions have been determined automatically as best fit values for all channels." ) );
         script.rows["get_aprofile_info profile-guid"] = {
            { "", "", R"(<p><p_2dsa><job_fitmen run="1" interactive="1"/></p_2dsa></p>)" }
         };
         QVERIFY( section( report(), FitmenAnalysis, ReportStage ).contains( "Ada, One" ) );
      }

      void abde_processing_and_selected_signals_are_reported()
      {
         run["expType"]                                     = "ABDE";
         status[AnalysisABDE]                               = "{" + person( "ab" ) + R"(,"Comment":"smooth"})";
         status[AnalysisABDEts]                             = "2026-09-09 09:09:09";
         script.rows["read_autoflowAnalysisABDE_record 41"] = {
            { "",
              "",
              R"({"2A":{"percents":{"s1":{},"s2":{},"old":1},"selected_signals":["s2"]},"3A":{"percents":{"s1":{}}},"filename":"f","blcorrs":{}})" }
         };
         QCOMPARE( section( report(), AbdeAnalysis, ReportStage ),
                   "Performed by: " + personText( "ab" ) +
                      " Time of ABDE profiles processing: Processed at: 2026-09-09 09:09:09 (UTC)"
                      " Comment at the Time of ABDE Profile Processing: Comment: smooth"
                      " Signals Selected for Report (Integration Results): 2A: s2 (of s1, s2)"
                      " 3A: no selection recorded (all signals shown)" );
         script.rows.remove( "read_autoflowAnalysisABDE_record 41" );
         QVERIFY( section( report(), AbdeAnalysis, ReportStage ).endsWith( "Comment: smooth" ) );
      }

      void mwl_channel_decisions_and_species_are_reported()
      {
         run["expType"]                                       = "VELOCITY-MWL";
         status[AnalysisVelMwl]                               = "{" + person( "mw" ) + R"(,"Comment":"two species"})";
         status[AnalysisVelMwlts]                             = "2026-10-10 10:10:10";
         script.rows["read_autoflowAnalysisVelMwl_record 41"] = {
            { R"({"10 / A":{"decision":"Accepted"},"2 / A":{"decision":"Rejected"},"3 / A":{}})",
              "",
              R"({"10 / A":{"selected":["dna"],"available":["dna","protein"]},"4 / A":{"selected":[],"available":["dna"]}})" }
         };
         const QString start = "Performed by: " + personText( "mw" ) +
                               " Time of VELOCITY-MWL analysis completion: Completed at: 2026-10-10 10:10:10 (UTC)"
                               " Comment at the Time of VELOCITY-MWL Analysis Completion: Comment: two species"
                               " Channels' Decisions and Species Selected for Report (Integration Results): ";
         US_auditTrailGMP window;
         const QString    shown = section( report( window ), MwlAnalysis, ReportStage );
         QVERIFY2( shown.startsWith( start ), qPrintable( shown ) );
         // The channel order depends on the locale
         QString channels = shown.mid( start.size() );
         for ( const char* line : { "10 / A: Approved -- dna (of dna, protein)",
                                    "2 / A: Rejected",
                                    "3 / A: Not decided",
                                    "4 / A: Not decided -- (of dna)" } )
         {
            QCOMPARE( channels.count( line ), 1 );
            channels.remove( line );
         }
         QCOMPARE( channels.simplified(), QString() );
         QVERIFY( ( window.*reach( Html() ) ).contains( "<font color=\"red\">2 / A: Rejected</font>" ) );
         QCOMPARE( ( window.*reach( Html() ) ).count( "color=\"red\"" ), 1 );
         script.rows.remove( "read_autoflowAnalysisVelMwl_record 41" );
         QCOMPARE( section( report(), MwlAnalysis, ReportStage ),
                   start + "No species selection recorded (all species shown in the Report)." );
      }

      void signers_are_listed_with_role_decision_comment_and_time()
      {
         signature = {
            { "operators", R"(["1. Ada, One"])" },
            { "reviewers", R"(["2. Bo, Two","3. Cy, Three"])" },
            { "approvers", R"(["4. Di, Four"])" },
            { "status",
              R"({"to_sign":["3. Cy, Three"],"signed":[{"1. Ada, One":{"Comment":"ok","timeDate":"01-01-2026 01:01:01"}},)"
              R"({"2. Bo, Two":{"Comment":"not clean","Decision":"Reject","timeDate":"02-02-2026 02:02:02"}},)"
              R"({"4. Di, Four":{"Comment":"fine","Decision":"Approve","timeDate":"04-04-2026 04:04:04"}}]})" },
            { "all", "NO" }
         };
         const QString signers =
            "Ada, One (ID=1) Role: Operator Status: SIGNED: Approve Comment: ok e-Signed at: 01-01-2026 01:01:01 "
            "Bo, Two (ID=2) Role: Reviewer Status: SIGNED: Reject Comment: not clean e-Signed at: 02-02-2026 02:02:02 "
            "Cy, Three (ID=3) Role: Reviewer Status: NOT SIGNED Comment: N/A e-Signed at: N/A "
            "Di, Four (ID=4) Role: Approver Status: SIGNED: Approve Comment: fine e-Signed at: 04-04-2026 04:04:04";
         US_auditTrailGMP window;
         const QString    all = report( window );
         QCOMPARE( all.mid( all.indexOf( Signatures ) + Signatures.size() ).simplified(), signers );
         const QString panel = fields( window.*reach( SignTree() ), 0 );
         for ( const char* value : { "1. Ada, One; Operator; 01-01-2026 01:01:01; ok; SIGNED: Approve",
                                     "3. Cy, Three; Reviewer; N/A; N/A; NOT SIGNED" } )
         {
            QVERIFY2( panel.contains( value ), qPrintable( panel ) );
         }
         const QString html = window.*reach( Html() );
         QCOMPARE( html.count( "color:green" ), 2 );
         QCOMPARE( html.count( "color:rgb(139, 128, 0)" ), 1 );

         // A completed record is in the history table
         const QVector<QVariant> row = signatureRow();
         signature.clear();
         script.rows.remove( "get_gmp_review_info_by_autoflowID 41" );
         script.rows["get_gmp_review_info_by_autoflowID_history 41"] = { row };
         QVERIFY2( report().endsWith( signers ), qPrintable( report() ) );

         // Nobody has signed yet
         script.rows.clear();
         signature = { { "operators", R"(["1. Ada, One"])" }, { "status", R"({"to_sign":["1. Ada, One"]})" } };
         QVERIFY( report().endsWith( "Ada, One (ID=1) Role: Operator Status: NOT SIGNED Comment: N/A e-Signed at: N/A" ) );
      }

      void reassignments_name_the_administrator_and_each_change()
      {
         signature = {
            { "status", "{}" },
            { "log",
              R"j({"Created by":[{"Person":"1. Ada, One"}],)j"
              R"j("Updated by (0)":[{"Person":"8. Eve, Admin","timeDate":"05-05-2026 05:05:05",)j"
              R"j("Comment":"Operator(s) replacement:NONE;Reviewer(s) replacement:(2. Bo) to (3. Cy);Approver(s) replacement:NONE"}],)j"
              R"j("Updated by (1)":[{"Person":"9. Flo, Admin","timeDate":"06-06-2026 06:06:06","Comment":"plain"}]})j" }
         };
         US_auditTrailGMP window;
         QCOMPARE(
            section( report( window ), Reassigned, Signatures ),
            QString(
               "Reviewers Update 1: Performed by: User: Eve, Admin (ID: 8) TimeDate: 05-05-2026 05:05:05 "
               "Reassingments: Operator(s) : NONE Reviewer(s) : (2. Bo) to (3. Cy) Approver(s) : NONE "
               "Reviewers Update 2: Performed by: User: Flo, Admin (ID: 9) TimeDate: 06-06-2026 06:06:06 Reassingments: plain" ) );
         const QString panel = fields( window.*reach( EventTree() ), 6 );
         for ( const char* value : { "8", "Eve, Admin", "05-05-2026 05:05:05", "Flo, Admin" } )
         {
            QVERIFY2( panel.contains( value ), qPrintable( panel ) );
         }
      }

      // Loading another run must not leave anything of the first behind.
      void a_second_run_replaces_the_first()
      {
         status[CreatedRun] = "{" + person( "init" ) + R"(,"Comment":"first run"})";
         signature          = { { "operators", R"(["1. Ada, One"])" }, { "status", "{}" } };
         US_auditTrailGMP window;
         QVERIFY( report( window ).contains( "first run" ) );
         signature           = { { "operators", R"(["2. Bo, Two"])" }, { "status", "{}" } };
         status[CreatedRun]  = "{" + person( "next" ) + R"(,"Comment":"other run"})";
         run["gmp_runname"]  = "Run-8";
         const QString other = report( window );
         QVERIFY2( other.startsWith( "Audit Trail for GMP Run: Run-8" ), qPrintable( other ) );
         QVERIFY( other.contains( "other run" ) && other.contains( "Bo, Two" ) );
         QVERIFY( !other.contains( "first run" ) && !other.contains( "init-id" ) && !other.contains( "Ada, One" ) );
      }

      void the_report_stage_names_the_person_and_the_time()
      {
         QCOMPARE( section( report(), ReportStage, Reassigned ),
                   QString( "No report generation event is recorded for this run." ) );
         status[Report]   = "{" + person( "rep" ) + "}";
         status[Reportts] = "2026-11-11 11:11:11";
         QCOMPARE( section( report(), ReportStage, Reassigned ),
                   "Report generated by: " + personText( "rep" ) +
                      " Time of GMP Report Generation: Generated at: 2026-11-11 11:11:11 (UTC)" );
      }

      void a_reason_may_contain_semicolons()
      {
         status[AnalysisCancel] =
            R"({"3 / A / 280":"CANCELED, by Cy, Three; COMMENT, wrong buffer; repeat, by hand; 2026-08-08 08:08:08"})";
         US_auditTrailGMP window;
         const QString    all = section( report( window ), FitmenAnalysis, ReportStage );
         QVERIFY2( all.endsWith( "Jobs Canceled by: Cy, Three, Reason: COMMENT, wrong buffer; repeat, by hand, "
                                 "When: 2026-08-08 08:08:08 (UTC)" ),
                   qPrintable( all ) );
         const QString panel = fields( window.*reach( EventTree() ), 4 );
         QVERIFY2( panel.contains( "wrong buffer; repeat, by hand" ) && panel.contains( "2026-08-08 08:08:08 (UTC)" ),
                   qPrintable( panel ) );
      }

      void every_event_of_a_triple_is_listed()
      {
         status[Analysis]       = R"([{"2 / A / 280":"modified, by Ada, One; 2026-07-07 07:07:07"},)"
                                  R"({"2 / A / 280":"best fit selected, by Bo, Two; 2026-07-08 07:07:07"}])";
         status[AnalysisCancel] = R"([{"3 / A / 280":"CANCELED, by Cy, Three; COMMENT, first; 2026-08-08 08:08:08"},)"
                                  R"({"3 / A / 280":"CANCELED, by Di, Four; COMMENT, second; 2026-08-09 08:08:08"}])";
         US_auditTrailGMP window;
         const QString    all   = section( report( window ), FitmenAnalysis, ReportStage );
         const QString    panel = fields( window.*reach( EventTree() ), 4 );
         for ( const QString& shown : { all, panel } )
         {
            int last = -1;
            for ( const char* value : { "Ada, One", "Bo, Two", "Cy, Three", "Di, Four" } )
            {
               const int at = int( shown.indexOf( value ) );
               QVERIFY2( at > last, qPrintable( shown ) );
               last = at;
            }
         }
      }

      void text_is_shown_as_it_was_typed()
      {
         const QString typed = "a<b and c>d; 95%4 & <i>50%1</i>";
         const auto    with  = [&typed]( QString json ) { return json.replace( "TYPED", typed ); };
         status[CreatedRun]  = with( "{" + person( "init" ) + R"(,"Comment":"TYPED"})" );
         status[StopOptima]  = with( "{" + person( "stop" ) + R"(,"Remote Operation":"STOP","Comment":"TYPED"})" );
         status[ImportRI]    = with( "{" + person( "ri" ) + R"(,"Comment when SAVED":"TYPED","Dropped":[{"Triples":"TYPED"}]})" );
         status[EditRI]      = with( "{" + person( "ed" ) + R"(,"Comment when SAVED":"TYPED"})" );
         status[AnalysisCancel] = with( R"({"3 / A / 280":"CANCELED, by Cy, Three; COMMENT, TYPED; 2026-08-08 08:08:08"})" );
         signature              = { { "operators", R"(["1. Ada, One"])" },
                                    { "status", with( R"({"signed":[{"1. Ada, One":{"Comment":"TYPED","timeDate":"T"}}]})" ) },
                                    { "log", with( R"j({"Updated by (0)":[{"Person":"8. Eve","timeDate":"T","Comment":"TYPED"}]})j" ) } };
         US_auditTrailGMP window;
         const QString    all = report( window );
         QVERIFY2( all.count( typed ) == 8, qPrintable( all ) );
         QVERIFY2( all.endsWith( "Comment: " + typed + " e-Signed at: T" ), qPrintable( all.right( 200 ) ) );
         for ( int i : { 0, 1, 2, 3, 4, 6 } )
         {
            const QString panel = fields( window.*reach( EventTree() ), i );
            QVERIFY2( panel.contains( typed ), qPrintable( panel ) );
         }
         QVERIFY( fields( window.*reach( SignTree() ), 0 ).contains( typed ) );

         // Each replaced role is still on its own line
         signature["log"] = R"j({"Updated by (0)":[{"Person":"8. Eve","timeDate":"T",)j"
                            R"j("Comment":"Operator(s) replacement:<a>;Reviewer(s) replacement:%1"}]})j";
         QVERIFY( report( window ).contains( "Operator(s) : <a> Reviewer(s) : %1" ) );
      }

      void names_may_contain_full_stops()
      {
         signature = { { "operators", R"(["1. Smith, J. R."])" },
                       { "status", "{}" },
                       { "log", R"j({"Updated by (0)":[{"Person":"8. Doe, E. F.","timeDate":"T","Comment":"plain"}]})j" } };
         US_auditTrailGMP window;
         const QString    all = report( window );
         QVERIFY2( all.contains( "Smith, J. R. (ID=1)" ) && all.contains( "User: Doe, E. F. (ID: 8)" ),
                   qPrintable( all.right( 300 ) ) );
         QVERIFY( fields( window.*reach( EventTree() ), 6 ).contains( "Doe, E. F." ) );
      }

      // Without an analysis record there is no linked edit, and the newest one is used.
      void a_channel_without_an_analysis_record_shows_its_newest_edit()
      {
         status[EditRI] = "{" + person( "ed" ) + R"(,"Meniscus":[{"2 / A / 280":"manual"},{"2 / B / 280":"manual"}]})";
         script.rows["get_editedDataFilenamesIDs Run-7-f"] = {
            { "Run-7-f.e.RI.2.A.280.xml", 1, "", QDateTime::currentDateTime() },
            { "Run-7-f.e.RI.2.B.280.xml", 2, "", QDateTime::currentDateTime() }
         };
         script.rows["get_modelAnalysisInfo 2.B.280 41"] = { { "{}" } };
         script.files["download_editData 1"]             = R"(<p><meniscus radius="5.111"/><data_range left="5.2" right="7"/></p>)";
         script.files["download_editData 2"]             = R"(<p><meniscus radius="5.222"/><data_range left="5.3" right="7"/></p>)";
         const QString all                               = section( report(), Editing, FitmenAnalysis );
         QVERIFY2( all.contains( "5.111" ) && all.contains( "5.222" ), qPrintable( all ) );
      }

      void damaged_records_give_no_entries()
      {
         US_auditTrailGMP window;
         QVERIFY( ( window.*reach( ParseStatus() ) )( "", "" ).isEmpty() );
         QVERIFY( ( window.*reach( ParseStatus() ) )( "{\"Person\":[", "" ).isEmpty() );
         QVERIFY( ( window.*reach( ParseStatus() ) )( "[1]", "" ).isEmpty() );
      }
};

const QString TestAuditTrailGmp::Initiation     = "GMP Run Initiation (1. EXPERIMENT)";
const QString TestAuditTrailGmp::LiveUpdate     = "Remote Stage Skipping, Stopping Machine (2. LIVE_UPDATE)";
const QString TestAuditTrailGmp::Import         = "Reference Scan Determination, Triples Dropped, Data Saving (3. IMPORT)";
const QString TestAuditTrailGmp::Editing        = "Meniscus Position Determination, Edit Profiles Saving (4. EDITING)";
const QString TestAuditTrailGmp::FitmenAnalysis = "Meniscus Position from FITMEN Stage, Job Cancellation (5. ANALYSIS)";
const QString TestAuditTrailGmp::AbdeAnalysis   = "ABDE Profile Processing (5. ANALYSIS)";
const QString TestAuditTrailGmp::MwlAnalysis    = "VELOCITY-MWL Analysis: Species Selection for Report (5. ANALYSIS)";
const QString TestAuditTrailGmp::ReportStage    = "GMP Report Generation (6. REPORT)";
const QString TestAuditTrailGmp::Reassigned     = "Information on Reassigning Reviewers (E-SIGNING)";
const QString TestAuditTrailGmp::Signatures     = "Electronic Signatures:";

US3_GUI_TEST_MAIN( TestAuditTrailGmp )
#include "test_us_audit_trail_gmp.moc"
