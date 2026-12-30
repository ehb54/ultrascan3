//! \file test_us_autoflow_profile_refusal_gui.cpp
#include "scripted_db.h"
#include "us3_gui_test_main.h"
#include "us_autoflow_analysis.h"
#include "us_session.h"

#include <QCheckBox>
#include <QMessageBox>
#include <QSharedPointer>
#include <QSignalSpy>
#include <QTimer>

class US_AutoflowProfileRefusalTest : public QObject
{
      Q_OBJECT

   private slots:
      void resetsBeforeReturningToRunManager_data()
      {
         QTest::addColumn<bool>( "initializing" );
         QTest::newRow( "ABDE setup" ) << true;
         QTest::newRow( "VEL-MWL 2DSA" ) << false;
      }

      void resetsBeforeReturningToRunManager()
      {
         QFETCH( bool, initializing );

         US_Analysis_auto analysis;
         QSignalSpy       close_setup( &analysis, &US_Analysis_auto::close_analysissetup_msg );
         QSignalSpy       back_to_runs( &analysis, &US_Analysis_auto::analysis_back_to_initAutoflow );
         analysis.all_processed = false;
         analysis.timer_update->start( 5000 );
         US_GmpProgress::acquire( &analysis, analysis.progress_msg_mwlsim )->show();
         US_GmpProgress::acquire( &analysis, analysis.progress_msg_2dsa )->show();
         analysis.twodsa_profile_ready = true;
         analysis.twodsa_chan_idx      = -1;
         analysis.channels_2dsa_approved << "1 / A";
         analysis.channels_2dsa_filenames["1 / A"]              = "run";
         analysis.protocol_details_at_analysis_2dsa["filename"] = "run";

         connect( &analysis,
                  &US_Analysis_auto::analysis_back_to_initAutoflow,
                  this,
                  [&]()
                  {
                     QVERIFY( analysis.all_processed );
                     QVERIFY( !analysis.timer_update->isActive() );
                     QVERIFY( !analysis.progress_msg_mwlsim->isVisible() );
                     QVERIFY( !analysis.progress_msg_2dsa->isVisible() );
                     QVERIFY( analysis.channels_2dsa_approved.isEmpty() );
                     QVERIFY( analysis.channels_2dsa_filenames.isEmpty() );
                     QVERIFY( analysis.protocol_details_at_analysis_2dsa.isEmpty() );
                     QCOMPARE( close_setup.count(), initializing ? 1 : 0 );
                  } );

         analysis.abort_profile_setup( initializing );
         QCOMPARE( back_to_runs.count(), 1 );

         // A callback queued by the previous channel cannot advance the pipeline.
         analysis.start_next_2dsa_channel();
         QCOMPARE( analysis.twodsa_chan_idx, -1 );
      }

      void offersSpeciesInNumberOrderInAnyLocale()
      {
         Script script;
         script.rows["read_autoflowAnalysisVelMwl_record"] = { { R"({"2 / A":{"models":{"S10":"ten","S2":"two"}}})" } };
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>( new ScriptedProvider( script ) ) );

         // Confirm the species, then leave the submission form unfilled
         QStringList offered;
         QTimer      answer;
         connect( &answer,
                  &QTimer::timeout,
                  this,
                  [&offered]()
                  {
                     auto* dialog = qobject_cast<QDialog*>( QApplication::activeModalWidget() );
                     if ( dialog == nullptr )
                     {
                        return;
                     }
                     if ( auto* message = qobject_cast<QMessageBox*>( dialog ) )
                     {
                        message->done( message->button( QMessageBox::No ) != nullptr ? QMessageBox::No : QMessageBox::Ok );
                     }
                     else if ( dialog->windowTitle() == "Select Species for Report" )
                     {
                        for ( const QCheckBox* box : dialog->findChildren<QCheckBox*>() )
                        {
                           offered << box->text();
                        }
                        dialog->accept();
                     }
                     else
                     {
                        dialog->reject();
                     }
                  } );
         answer.start( 20 );

         const QLocale locale;
         QLocale::setDefault( QLocale::c() );
         {
            US_Analysis_auto analysis;
            analysis.autoflowID_passed = 41;
            analysis.channels_2dsa_approved << "2 / A";
            analysis.finalize_velmwl_species_selection();
         }
         QLocale::setDefault( locale );
         US_Session::instance().setProvider( QSharedPointer<IUS_DBProvider>() );
         QCOMPARE( offered, ( QStringList{ "S2", "S10" } ) );
      }
};

US3_GUI_TEST_MAIN( US_AutoflowProfileRefusalTest )
#include "test_us_autoflow_profile_refusal_gui.moc"
