// Desktop protocol development, driven as an operator drives it:
//   US3_PD_HISTORY=ID  from finished run ID (autoflowHistory) define an updated protocol
//                      and create the development run through the experiment panels' submission
//   US3_PD_OPEN=ID     open development record ID and follow it into its stage
// Output in $US3_BL_OUT: result.json (protocol details the desktop opened or created, and what the stage shows)
// and 99-transcript.json. Other settings as for us_gmp_baseline (sandbox.h).

#include <QMessageBox>
#include <QTextDocumentFragment>
#include <cstdlib>
#include <QtWidgets>
#include <QtTest>
#include <qwt_plot.h>

#include "modal_driver.h"
#include "sandbox.h"

#define private public
#define protected public
#include "../../programs/us_protocol_dev/us_protocol_dev_gui.h"
#undef private
#undef protected

#include "us_db2.h"
#include "us_passwd.h"

namespace
{
using Sandbox::env;

bool choose( QComboBox* cb, const QRegularExpression& re )
{
   for ( int i = 0; i < cb->count(); ++i )
      if ( re.match( cb->itemText( i ) ).hasMatch() )
      {
         cb->setCurrentIndex( i );
         emit cb->activated( i );
         emit cb->textActivated( cb->itemText( i ) );
         return true;
      }
   return false;
}

void typeInto( QLineEdit* le, const QString& text )
{
   le->setFocus();
   le->selectAll();
   le->clear();
   QTest::keyClicks( le, text );
   QTest::keyClick( le, Qt::Key_Return );
   emit le->editingFinished();
}

QJsonObject toJson( const QMap<QString, QString>& m )
{
   QJsonObject o;
   for ( auto it = m.constBegin(); it != m.constEnd(); ++it )
      o[ it.key() ] = it.value();
   return o;
}

QString selectAnd( QWidget* w, const QString& id, const QStringList& buttons )
{
   const bool sel = ModalDriver::selectRow( w, QRegularExpression( "^" + QRegularExpression::escape( id ) + " \\|" ) );
   for ( const QString& b : buttons )
      if ( ModalDriver::click( w, b ) )
         return QString( "row %1 %2, %3" ).arg( id, sel ? "selected" : "NOT FOUND", b );
   return QString( "row %1 %2, no accept button" ).arg( id, sel ? "selected" : "NOT FOUND" );
}
}

#define CHECK_DRIVER( step ) \
   do { if ( driver.failed() ) QFAIL( qPrintable( QString( "%1: %2" ).arg( step, driver.failureText() ) ) ); } while ( 0 )

class ProtocolDevDrive : public QObject
{
   Q_OBJECT

   private:
      ModalDriver         driver;
      QString             out;
      US_ProtocolDevMain* main = nullptr;
      QJsonObject         result;
      QString             stage;
      QMap<QString, QString> opened;

      void write( const QString& name, const QJsonValue& v )
      {
         QFile f( out + "/" + name );
         QVERIFY( f.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
         f.write( v.isObject() ? QJsonDocument( v.toObject() ).toJson() : QJsonDocument( v.toArray() ).toJson() );
      }

      void watch( const char* name, void ( US_InitDialogueGui::*sig )( QMap<QString, QString>& ) )
      {
         connect( main->epanInit, sig, this, [this, name]( QMap<QString, QString>& d ) {
            opened = d;
            stage  = name;
            driver.note( QString( "stage %1" ).arg( name ), toJson( d ) );
         } );
      }

      qint64 maxDevId()
      {
         US_Passwd pw;
         US_DB2    db( pw.getPasswd() );
         db.rawQuery( "SELECT COALESCE(MAX(ID),0) FROM autoflow" );
         return db.next() ? db.value( 0 ).toLongLong() : -1;
      }

      QJsonObject autoflowRow( qint64 id )
      {
         US_Passwd pw;
         US_DB2    db( pw.getPasswd() );
         db.rawQuery( QString( "SELECT ID, protName, runName, label, status, devRecord, dataSource, optimaName, expID, runID, gmpRun "
                               "FROM autoflow WHERE ID = %1" ).arg( id ) );
         QJsonObject o;
         const QStringList cols = { "ID", "protName", "runName", "label", "status", "devRecord", "dataSource", "optimaName", "expID", "runID", "gmpRun" };
         if ( db.next() )
            for ( int i = 0; i < cols.size(); ++i )
               o[ cols[ i ] ] = db.value( i ).toString();
         return o;
      }

   private slots:
      void initTestCase()
      {
         out = env( "US3_BL_OUT", QDir::currentPath() + "/protocol-dev-out" );
         QDir().mkpath( out );
         driver.addRule( "certificate-expiry", "certificate.*expire|expires in", []( QWidget* w, const DialogInfo& ) {
            return ModalDriver::click( w, "OK" ) ? "OK" : "no OK"; } );
         // The protocol loader's progress window closes itself
         driver.addRule( "loading-progress", "^QDialog \\| Loading Protocol \\|", []( QWidget*, const DialogInfo& ) {
            return QString( "leave open" ); } );
         // The panel setup's "Updating..." message closes itself
         driver.addRule( "updating-progress", "^QMessageBox \\| Updating\\.\\.\\. \\|", []( QWidget*, const DialogInfo& ) {
            return QString( "leave open" ); } );
         // The development run's data cleanup shows its own progress and closes it
         driver.addRule( "cleaning-progress", "^QProgressDialog \\| Cleaning Data", []( QWidget*, const DialogInfo& ) {
            return QString( "leave open" ); } );
         driver.addRule( "rotor-changed", "Rotor Changed", []( QWidget* w, const DialogInfo& ) {
            return ModalDriver::click( w, "OK" ) ? "OK" : "no OK"; } );
         main = new US_ProtocolDevMain;
         watch( "define_new_experiment", &US_InitDialogueGui::define_new_experiment_init );
         watch( "live_update", &US_InitDialogueGui::switch_to_live_update_init );
         watch( "post_processing", &US_InitDialogueGui::switch_to_post_processing_init );
         watch( "editing", &US_InitDialogueGui::switch_to_editing_init );
         watch( "analysis", &US_InitDialogueGui::switch_to_analysis_init );
         watch( "report", &US_InitDialogueGui::switch_to_report_init );
      }

      void createFromHistory()
      {
         const QString history = env( "US3_PD_HISTORY" );
         if ( history.isEmpty() )
            QSKIP( "US3_PD_HISTORY not set" );
         const qint64 before = maxDevId();
         driver.addRule( "no-dev-runs", "There are no PROTOCOL DEVELOPMENT runs", []( QWidget* w, const DialogInfo& ) {
            return ModalDriver::click( w, "OK" ) ? "OK" : "no OK"; }, 1 );
         driver.addRule( "dev-runs", "Select Optima Run to Follow", []( QWidget* w, const DialogInfo& ) {
            return ModalDriver::click( w, "Setup New Development Run" ) ? "Setup New Development Run" : "no button"; }, 1 );
         driver.addRule( "finished-run", "Select Completed Autoflow Run", [history]( QWidget* w, const DialogInfo& ) {
            return selectAnd( w, history, { "Select Optima Run to Follow", "Select Item" } ); }, 1 );
         driver.start();
         main->show();
         main->call_AutoflowDialogue();
         CHECK_DRIVER( "finished run" );
         QVERIFY2( QTest::qWaitFor( [&]() { return stage == "define_new_experiment"; }, 30000 ), qPrintable( "stage " + stage ) );
         US_ExperimentMain* exper = nullptr;
         QVERIFY2( QTest::qWaitFor( [&]() { exper = main->findChild<US_ExperimentMain*>(); return exper && exper->isVisible(); }, 60000 ),
                   "experiment panels not shown" );
         result[ "history_details" ] = toJson( opened );

         // The development change: the protocol name the new protocol is saved under; run name and label are read-only here
         if ( !env( "US3_PD_PROTOCOL" ).isEmpty() )
            typeInto( exper->epanGeneral->le_protocol, env( "US3_PD_PROTOCOL" ) );
         // On the Lab/Rotor tab, as an operator adds them: leaving the tab stores the role lists in the protocol
         for ( int i = 0; i < exper->tabWidget->count(); ++i )
            if ( exper->tabWidget->widget( i ) == exper->epanRotor || exper->tabWidget->widget( i )->isAncestorOf( exper->epanRotor ) )
               exper->tabWidget->setCurrentIndex( i );
         QTest::qWait( 500 );
         US_ExperGuiRotor* r = exper->epanRotor;
         for ( auto p : { std::make_tuple( r->cb_choose_operator, r->pb_add_oper, r->te_opers_to_assign, env( "US3_BL_OPERATOR_ID", "107" ) ),
                          std::make_tuple( r->cb_choose_rev, r->pb_add_rev, r->te_revs_to_assign, env( "US3_BL_REVIEWER_ID", "108" ) ),
                          std::make_tuple( r->cb_choose_appr, r->pb_add_appr, r->te_apprs_to_assign, env( "US3_BL_APPROVER_ID", "109" ) ) } )
            if ( std::get<2>( p )->toPlainText().trimmed().isEmpty() && choose( std::get<0>( p ), QRegularExpression( "^" + std::get<3>( p ) + "\\." ) ) )
               std::get<1>( p )->click();
         result[ "roles" ] = QJsonObject{ { "oper", r->te_opers_to_assign->toPlainText() }, { "rev", r->te_revs_to_assign->toPlainText() },
                                          { "appr", r->te_apprs_to_assign->toPlainText() } };
         for ( int i = 0; i < exper->tabWidget->count(); ++i )
            if ( exper->tabWidget->tabText( i ).contains( "Submit" ) )
               exper->tabWidget->setCurrentIndex( i );
         QTest::qWait( 500 );

         // Before protocol-saved: its text also says the protocol was saved; the role lists are in the informative text
         driver.addRule( "confirm-dev", "Confirm Development Run Submission", []( QWidget* w, const DialogInfo& ) {
            auto* mb = qobject_cast<QMessageBox*>( w );
            const QString info = mb ? QTextDocumentFragment::fromHtml( mb->informativeText() ).toPlainText().simplified() : QString();
            return ( ModalDriver::click( w, "OK" ) ? QString( "OK: " ) : QString( "no OK: " ) ) + info.left( 400 ); }, 1 );
         driver.addRule( "gmp-submitter-form", "GMP Run Submitter Form", []( QWidget* w, const DialogInfo& ) {
            ModalDriver::setField( w, "Comment:", env( "US3_PD_COMMENT", "T10 desktop protocol development" ) );
            ModalDriver::setField( w, "Master Password:", env( "US3_BL_MASTER_PW", "baseline-master" ) );
            return ModalDriver::click( w, "OK" ) ? "comment + master password, OK" : "no OK";
         }, 1 );
         driver.addRule( "reinitialize", "Run Reinitialization", []( QWidget* w, const DialogInfo& ) {
            return ModalDriver::click( w, "Proceed" ) ? "Proceed" : "no Proceed"; }, 1 );
         driver.addRule( "protocol-saved", "Protocol Name|protocol name|Save.*Protocol|saved", []( QWidget* w, const DialogInfo& d ) {
            if ( qobject_cast<QInputDialog*>( w ) )
            {
               ModalDriver::setField( w, "value", env( "US3_PD_PROTOCOL", "T10-desk-dev-protocol" ) );
               return ModalDriver::click( w, "OK" ) ? QString( "named" ) : QString( "no OK" );
            }
            return ModalDriver::click( w, "OK" ) ? QString( "OK: " ) + d.text.left( 80 ) : QString( "no OK" );
         } );
         driver.addRule( "after-dev", "Development Run|development run|Run Submitted|submitted", []( QWidget* w, const DialogInfo& ) {
            return ModalDriver::click( w, "OK" ) ? "OK" : "no OK"; } );
         exper->epanUpload->pb_submit->click();
         CHECK_DRIVER( "submit" );
         qint64 created = 0;
         QVERIFY2( QTest::qWaitFor( [&]() { created = maxDevId(); return created > before; }, 60000 ), "no development record was created" );
         const QJsonObject row = autoflowRow( created );
         result[ "created" ] = row;
         QVERIFY2( row[ "devRecord" ].toString() != "NO", qPrintable( "devRecord " + row[ "devRecord" ].toString() ) );
         CHECK_DRIVER( "created" );
      }

      void openDevRecord()
      {
         const QString id = env( "US3_PD_OPEN" );
         if ( id.isEmpty() )
            QSKIP( "US3_PD_OPEN not set" );
         driver.addRule( "dev-runs", "Select Optima Run to Follow", [id]( QWidget* w, const DialogInfo& ) {
            return selectAnd( w, id, { "Select Development Run to Follow", "Select Optima Run to Follow" } ); }, 1 );
         driver.addRule( "no-data-yet", "Please start this method scan|Live Update", []( QWidget*, const DialogInfo& ) {
            return QString( "leave open" ); } );
         driver.start();
         main->show();
         main->call_AutoflowDialogue();
         CHECK_DRIVER( "open" );
         QVERIFY2( QTest::qWaitFor( [&]() { return !stage.isEmpty(); }, 60000 ), "no stage was opened" );
         result[ "stage" ] = stage;
         result[ "details" ] = toJson( opened );
         result[ "record" ] = autoflowRow( id.toLongLong() );
         // What the stage shows: the run's data in Live Update, or the loaded triples in the later stages
         QJsonObject shown;
         if ( stage == "live_update" )
         {
            US_XpnDataViewer* v = main->findChild<US_XpnDataViewer*>();
            QVERIFY( v );
            QTest::qWaitFor( [&]() { return v->cb_cellchn->count() > 0 && v->data_plot->itemList( QwtPlotItem::Rtti_PlotCurve ).size() > 0; }, 180000 );
            QStringList cells;
            for ( int i = 0; i < v->cb_cellchn->count(); ++i )
               cells << v->cb_cellchn->itemText( i );
            shown[ "cellchn" ] = QJsonArray::fromStringList( cells );
            shown[ "optsys" ]  = v->cb_optsys->currentText();
            shown[ "curves" ]  = v->data_plot->itemList( QwtPlotItem::Rtti_PlotCurve ).size();
            shown[ "scans" ]   = v->cb_pltrec->count();
         }
         result[ "shown" ] = shown;
      }

      void cleanupTestCase()
      {
         write( "result.json", result );
         write( "99-transcript.json", driver.transcript() );
         driver.stop();
      }
};

int main( int argc, char** argv )
{
   const QString sandbox = Sandbox::prepare( "/protocol-dev-out" );
   QApplication app( argc, argv );
   Sandbox::configure( sandbox, "ultrascan3-protocol-dev" );
   ProtocolDevDrive test;
   const int rc = QTest::qExec( &test, argc, argv );
   fflush( nullptr );
   std::_Exit( rc );
}

#include "protocol_dev_drive.moc"
