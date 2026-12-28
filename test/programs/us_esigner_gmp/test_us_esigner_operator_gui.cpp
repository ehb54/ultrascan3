//! \file test_us_esigner_operator_gui.cpp
// The operator list of both eSigner assignment panels, against a fake database

#include "common_fake_operator_db.h"
#include "us3_gui_test_main.h"
#include "us_esigner_gmp.h"

class US_ESignerOperatorTest : public QObject
{
      Q_OBJECT

   private slots:
      void operatorLookupHandlesSuccessEmptyAndFailure_data()
      {
         QTest::addColumn<bool>( "reassign" );
         QTest::newRow( "assign panel" ) << false;
         QTest::newRow( "reassign panel" ) << true;
      }

      void operatorLookupHandlesSuccessEmptyAndFailure()
      {
         QFETCH( bool, reassign );

         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );
         Fixture            fixture;
         fixture.operators["6"] = { { "8", "guid", "Doe", "Jan" } };
         session.session().setProvider( QSharedPointer<IUS_DBProvider>( new FakeProvider( &fixture ) ) );

         QStringList warnings;
         QTimer      closeMessages;
         collectWarnings( closeMessages, warnings );

         US_eSignaturesGMP window;
         auto              load = [&]
         {
            window.reset_set_revOper_panel();
            window.gmp_run_details["OptimaID"] = "6";
            if ( reassign )
            {
               window.set_revOper_panel_gui_sa();
            }
            else
            {
               window.set_revOper_panel_gui();
            }
         };

         // success
         load();
         QCOMPARE( window.cb_choose_operator->count(), 1 );
         QVERIFY( window.pb_add_oper->isEnabled() );

         // failure clears the candidates and says how to retry
         warnings.clear();
         fixture.failOperators = true;
         load();
         QTRY_VERIFY( !warnings.isEmpty() );
         QCOMPARE( window.cb_choose_operator->count(), 0 );
         QVERIFY( !window.pb_add_oper->isEnabled() );
         QVERIFY( warnings.first().contains( "LIMS administrator" ) );
         QVERIFY( !warnings.first().contains( "pull request" ) );

         // an empty result is not an error
         warnings.clear();
         fixture.failOperators = false;
         fixture.operators.clear();
         load();
         QCOMPARE( window.cb_choose_operator->count(), 0 );
         QVERIFY( !window.pb_add_oper->isEnabled() );
         QVERIFY( warnings.isEmpty() );

         QVERIFY( fixture.queried.contains( "get_operator_names_active" ) );
         QVERIFY( !fixture.queried.contains( "get_operator_names" ) );
      }
};

US3_GUI_TEST_MAIN( US_ESignerOperatorTest )
#include "test_us_esigner_operator_gui.moc"
