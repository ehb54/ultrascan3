//! \file test_us_reporter_gmp_save.cpp
// Saving an automatic GMP report: the report is stored and its run moves to
// e-signatures, or nothing changes and the report can be generated again.

#include "us3_gui_test_main.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSharedPointer>
#include <QTimer>

#include "scripted_db.h"
#include "us_reporter_gmp.h"
#include "us_session.h"

namespace
{
using R = US_ReporterGMP;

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

REACH( Generate, generate_report, void ( R::* )() );
REACH( RunName, runName, QString R::* );
REACH( RunId, runID, QString R::* );
REACH( Autoflow, AutoflowID_auto, QString R::* );
REACH( Status, autoflowStatusID, QString R::* );
REACH( Protocol, ProtocolName_auto, QString R::* );
REACH( FullName, FullRunName_auto, QString R::* );

// What the database is asked to do, and which steps it refuses.
struct Server : Script
{
      QHash<QString, int> status; // result by procedure, OK when not named
      QString             refuseOnce;
      QStringList         writes;
      bool                hasResults     = true; // the database has the results procedures
      int                 insertID       = 25;
      bool                beginWorks     = true;
      bool                commitWorks    = true;
      int                 connections    = 0;
      int                 lastConnection = 1000;

      int                 answer( const QString& procedure )
      {
         if ( procedure == refuseOnce )
         {
            refuseOnce.clear();
            return IUS_DB2::DBERROR;
         }
         return status.value( procedure, procedure == "autoflow_report_status" ? 1 : int( IUS_DB2::OK ) );
      }
};

class SavingDb : public ScriptedDb
{
   public:
      using ScriptedDb::query;
      using ScriptedDb::statusQuery;

      explicit SavingDb( Server& server ) : ScriptedDb( server ), server( server ), number( ++server.connections )
      {
      }
      bool beginTransaction( QString& error ) override
      {
         server.writes << "begin";
         error = server.beginWorks ? QString() : QString( "begin refused" );
         return server.beginWorks;
      }
      bool commitTransaction( QString& error ) override
      {
         server.writes << "commit";
         error = server.commitWorks ? QString() : QString( "commit refused" );
         return server.commitWorks;
      }
      bool rollbackTransaction( QString& ) override
      {
         server.writes << "rollback";
         return true;
      }
      int statusQuery( const QStringList& query ) override
      {
         if ( query.value( 0 ).endsWith( "gmpReportData_results" ) ) // whether the procedures are there
         {
            return server.hasResults ? int( NOROWS ) : int( DBERROR );
         }
         server.writes << query.join( '|' );
         return server.answer( query.value( 0 ) );
      }
      void rawQuery( const QString& ) override // counts the results procedures
      {
         server.rows["routines"] = { { server.hasResults ? 1 : 0 } };
         query( QStringList{ "routines" } );
      }
      int writeBlobToDB( const QString& path, const QString& procedure, int id ) override
      {
         server.writes << QString( "%1|%2|%3" ).arg( procedure ).arg( id ).arg( QFileInfo( path ).size() > 0 ? "data" : "empty" );
         return server.answer( procedure );
      }
      int lastInsertID() override
      {
         return server.insertID;
      }
      int lastErrno() override
      {
         return number > server.lastConnection      ? int( NOT_CONNECTED )
                : ScriptedDb::lastErrno() == NOROWS ? int( NOROWS )
                                                    : int( OK );
      }
      QString lastError() override
      {
         return "server reason";
      }

   private:
      Server& server;
      int     number;
};

class SavingProvider : public IUS_DBProvider
{
   public:
      explicit SavingProvider( Server& server ) : server( server )
      {
      }
      std::unique_ptr<IUS_DB2> open() override
      {
         return std::unique_ptr<IUS_DB2>( new SavingDb( server ) );
      }

   private:
      Server& server;
};

// The automatic reporter with a run of one unanalyzed channel, whose message
// boxes are recorded and answered.
struct AutomaticReport
{
      US_ReporterGMP window{ "AUTO" };
      QStringList    messages;
      QStringList    press; // buttons to press, by text; otherwise a box is dismissed
      QTimer         answer;

      AutomaticReport()
      {
         window.*reach( RunName() )  = "Run-1";
         window.*reach( RunId() )    = "77";
         window.*reach( Autoflow() ) = "345";
         window.*reach( Status() )   = "9";
         window.*reach( Protocol() ) = "Prot";
         window.*reach( FullName() ) = "Run-1-run77";

         window.currProto.rpSpeed.ssteps.resize( 1 );
         window.chndescs = window.chndescs_alt = QStringList{ "1A:UV/vis.:s1" };
         US_AnaProfile& profile                = window.currAProf;
         profile.pchans                        = QStringList{ "1A" };
         profile.lc_ratios = profile.lc_tolers = profile.l_volumes = profile.lv_tolers = profile.data_ends = { 1 };
         profile.ld_dens_0s = profile.gm_vbars = profile.gm_mws = { 1 };
         profile.analysis_run = profile.report_run = profile.ref_channels = profile.ref_use_channels = { 0 };
         profile.replicates = profile.scan_excl_begin = profile.scan_excl_end = profile.scan_excl_nth = { 0 };
         profile.wvl_edit                                                                             = { 280 };
         window.ch_wvls["1A:UV/vis.:s1"]                                                              = { 280 };

         QObject::connect( &answer,
                           &QTimer::timeout,
                           &window,
                           [this]
                           {
                              auto* box = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() );
                              if ( box == nullptr )
                              {
                                 return;
                              }
                              messages << box->text() + " " + box->informativeText();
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
         answer.start( 5 );
      }
      void generate()
      {
         ( window.*reach( Generate() ) )();
      }
      bool told( const QString& what ) const
      {
         return messages.join( '\n' ).contains( what );
      }
};

const char* const kReady = "Report PDF Ready!";
} // namespace

class TestReporterGmpSave : public QObject
{
      Q_OBJECT

      QSharedPointer<Server> server;

      // Procedures called, in order
      QStringList            steps() const
      {
         QStringList names;
         for ( const QString& write : server->writes )
         {
            names << write.section( '|', 0, 0 );
         }
         return names;
      }
      QString sent( const QString& procedure ) const
      {
         return server->writes.filter( QRegularExpression( '^' + procedure + "\\|" ) ).value( 0 );
      }

   private slots:
      void init()
      {
         server.reset( new Server );
         server->rows["get_user_info"]                     = { { 7, "Ann \"Annie\"", "O\\Lee", "", "a@b", 2 } };
         server->rows["get_gmp_review_info_by_autoflowID"] = {
            { 12, 345, "Prot", "[\"2. Lee, Ann \\\"A\\\"\"]", "[\"3. Roe, Bo\"]", "", "NO", "", "[\"4. Poe, Cy\"]", "[]" }
         };
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>( new SavingProvider( *server ) ) );
         QVERIFY( QDir().mkpath( US_Settings::reportDir() ) );
      }
      void cleanup()
      {
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>() );
      }

      void aSavedReportMovesItsRunInOneTransaction()
      {
         AutomaticReport report;
         report.generate();
         QCOMPARE( steps(),
                   ( QStringList{ "autoflow_report_status",
                                  "begin",
                                  "new_autoflow_gmp_report_record",
                                  "upload_gmpReportData",
                                  "upload_gmpReportData_results",
                                  "upload_gmpReportData_html",
                                  "update_autoflowStatusReport_record",
                                  "update_gmp_review_record_by_esigner",
                                  "update_autoflow_at_report",
                                  "new_autoflow_history_record",
                                  "delete_autoflow_record_by_id",
                                  "commit" } ) );
         QCOMPARE( sent( "autoflow_report_status" ), QString( "autoflow_report_status|345" ) );
         QCOMPARE( sent( "new_autoflow_gmp_report_record" ),
                   QString( "new_autoflow_gmp_report_record|345|Run-1-run77|Prot|Prot.pdf" ) );
         QCOMPARE( sent( "upload_gmpReportData" ), QString( "upload_gmpReportData|25|data" ) );
         QCOMPARE( sent( "upload_gmpReportData_html" ), QString( "upload_gmpReportData_html|25|data" ) );
         QCOMPARE( sent( "update_autoflow_at_report" ), QString( "update_autoflow_at_report|345" ) );
         QCOMPARE( sent( "new_autoflow_history_record" ), QString( "new_autoflow_history_record|345" ) );
         QCOMPARE( sent( "delete_autoflow_record_by_id" ), QString( "delete_autoflow_record_by_id|345" ) );
         QVERIFY( report.told( kReady ) );
         QCOMPARE( report.messages.size(), 1 );
         QVERIFY( !QFile::exists( US_Settings::reportDir() + "/Run-1-run77_GMP_DB.tar" ) );
      }

      void thePersonAndTheSignersAreStoredAsValidJson()
      {
         AutomaticReport report;
         report.generate();
         const QString person = sent( "update_autoflowStatusReport_record" );
         QVERIFY( person.startsWith( "update_autoflowStatusReport_record|9|345|" ) );
         const QJsonObject who =
            QJsonDocument::fromJson( person.section( '|', 3 ).toUtf8() ).object().value( "Person" ).toArray().at( 0 ).toObject();
         QCOMPARE(
            who,
            ( QJsonObject{
               { "ID", "7" }, { "fname", "Ann \"Annie\"" }, { "lname", "O\\Lee" }, { "email", "a@b" }, { "level", "2" } } ) );
         const QString signers = sent( "update_gmp_review_record_by_esigner" );
         QVERIFY( signers.startsWith( "update_gmp_review_record_by_esigner|12|345|" ) );
         QCOMPARE( signers.section( '|', 4 ), QString( "NO" ) );
         QCOMPARE( QJsonDocument::fromJson( signers.section( '|', 3, 3 ).toUtf8() ).object(),
                   ( QJsonObject{ { "to_sign", QJsonArray{ "2. Lee, Ann \"A\"", "3. Roe, Bo", "4. Poe, Cy" } } } ) );
      }

      void aReportIsSavedWithoutItsSeparateResults()
      {
         server->hasResults = false;
         {
            AutomaticReport report;
            report.generate();
            QVERIFY( !steps().contains( "upload_gmpReportData_results" ) );
            QCOMPARE( steps().last(), QString( "commit" ) );
            QCOMPARE( report.messages.size(), 1 );
         }
         server->hasResults                             = true;
         server->status["upload_gmpReportData_results"] = IUS_DB2::DBERROR;
         AutomaticReport report;
         report.generate();
         QCOMPARE( steps().last(), QString( "commit" ) );
         QCOMPARE( report.messages.size(), 2 );
         QVERIFY( report.messages.first().contains( "saved with its results in the report archive" ) );
         QVERIFY( report.told( kReady ) );
      }

      void aRunWithNobodyAssignedStoresAnEmptyList()
      {
         server->rows["get_gmp_review_info_by_autoflowID"] = { { 12, 345, "Prot", "[]", "[]", "", "NO", "", "[]", "[]" } };
         AutomaticReport report;
         report.generate();
         QCOMPARE( sent( "update_gmp_review_record_by_esigner" ),
                   QString( "update_gmp_review_record_by_esigner|12|345|{\"to_sign\":[]}|NO" ) );
      }

      void aRunWithoutASigningRecordIsStillSaved()
      {
         server->rows.remove( "get_gmp_review_info_by_autoflowID" );
         AutomaticReport report;
         report.generate();
         QVERIFY( sent( "update_gmp_review_record_by_esigner" ).isEmpty() );
         QCOMPARE( steps().last(), QString( "commit" ) );
         QVERIFY( report.told( kReady ) );
      }

      void aRefusedStepLeavesTheRunAsItWas_data()
      {
         QTest::addColumn<QString>( "refused" );
         for ( const char* step : { "new_autoflow_gmp_report_record",
                                    "upload_gmpReportData",
                                    "upload_gmpReportData_html",
                                    "update_autoflowStatusReport_record",
                                    "update_gmp_review_record_by_esigner",
                                    "update_autoflow_at_report",
                                    "new_autoflow_history_record",
                                    "delete_autoflow_record_by_id" } )
         {
            QTest::newRow( step ) << QString( step );
         }
      }
      void aRefusedStepLeavesTheRunAsItWas()
      {
         QFETCH( QString, refused );
         server->status[refused] = IUS_DB2::DBERROR;
         AutomaticReport report;
         report.generate();
         const QStringList done = steps();
         QCOMPARE( done.mid( done.indexOf( refused ) ), ( QStringList{ refused, "rollback", "autoflow_report_status_revert" } ) );
         QCOMPARE( sent( "autoflow_report_status_revert" ), QString( "autoflow_report_status_revert|345" ) );
         QVERIFY( !report.told( kReady ) );
         QCOMPARE( report.messages.size(), 1 );
         QVERIFY( report.told( "could not be saved" ) );
         QVERIFY( report.told( "server reason" ) );
         QVERIFY( report.told( "Nothing was stored" ) );
      }

      void aReportWithoutARecordNumberIsNotSaved()
      {
         server->insertID = 0;
         AutomaticReport report;
         report.generate();
         QVERIFY( sent( "upload_gmpReportData" ).isEmpty() );
         QVERIFY( steps().contains( "rollback" ) );
         QVERIFY( report.told( "no record was created" ) );
      }

      void aTransactionThatDoesNotStartOrCommitIsReported()
      {
         server->beginWorks = false;
         {
            AutomaticReport report;
            report.generate();
            QCOMPARE( steps(), ( QStringList{ "autoflow_report_status", "begin", "autoflow_report_status_revert" } ) );
            QVERIFY( report.told( "begin refused" ) );
            QVERIFY( !report.told( kReady ) );
         }
         server->beginWorks  = true;
         server->commitWorks = false;
         server->writes.clear();
         AutomaticReport report;
         report.generate();
         QCOMPARE( steps().mid( steps().indexOf( "commit" ) ),
                   ( QStringList{ "commit", "rollback", "autoflow_report_status_revert" } ) );
         QVERIFY( report.told( "commit refused" ) );
         QVERIFY( !report.told( kReady ) );
      }

      void aRunThatCannotBeReleasedNeedsAnAdministrator()
      {
         server->status["upload_gmpReportData"]          = IUS_DB2::DBERROR;
         server->status["autoflow_report_status_revert"] = IUS_DB2::DBERROR;
         AutomaticReport report;
         report.generate();
         QVERIFY( report.told( "Ask an administrator" ) );
         QVERIFY( !report.told( "Nothing was stored" ) );
      }

      void generateAgainSavesTheReport()
      {
         server->refuseOnce = "upload_gmpReportData";
         AutomaticReport report;
         report.press = QStringList{ "Generate Again" };
         report.generate();
         QVERIFY( !report.told( kReady ) );
         QTRY_VERIFY_WITH_TIMEOUT( report.told( kReady ), 30000 );
         QCOMPARE( steps().count( "delete_autoflow_record_by_id" ), 1 );
         QCOMPARE( steps().last(), QString( "commit" ) );
      }

      void aReportHandledByAnotherSessionIsLeftAlone()
      {
         server->status["autoflow_report_status"] = 0;
         AutomaticReport report;
         report.generate();
         QCOMPARE( steps(), QStringList{ "autoflow_report_status" } );
         QVERIFY( report.told( "another program session" ) );
         QVERIFY( !report.told( kReady ) );
      }

      void aFailedClaimIsNotTakenForAnotherSession()
      {
         server->status["autoflow_report_status"] = IUS_DB2::DBERROR;
         AutomaticReport report;
         report.generate();
         QCOMPARE( steps(), QStringList{ "autoflow_report_status" } );
         QVERIFY( report.told( "server reason" ) );
         QVERIFY( !report.told( "another program session" ) );
         QVERIFY( !report.told( kReady ) );
      }

      void anUnknownUserSavesNothing()
      {
         server->rows.remove( "get_user_info" );
         AutomaticReport report;
         report.generate();
         QCOMPARE( steps(), QStringList() );
         QVERIFY( report.told( "Your user record could not be read" ) );
         QVERIFY( !report.told( kReady ) );
      }

      void withoutAConnectionNothingIsSaved()
      {
         AutomaticReport report;
         server->lastConnection = server->connections;
         report.generate();
         QCOMPARE( steps(), QStringList() );
         QVERIFY( report.told( "Could not connect to database" ) );
         QVERIFY( !report.told( kReady ) );
      }
};

US3_GUI_TEST_MAIN( TestReporterGmpSave )
#include "test_us_reporter_gmp_save.moc"
