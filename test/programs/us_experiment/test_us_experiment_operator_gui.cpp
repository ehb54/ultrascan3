//! \file test_us_experiment_operator_gui.cpp
// Operator assignment on the Lab/Rotor tab, against a fake database

#include "common_fake_operator_db.h"
#include "us3_gui_test_main.h"
#include "us_experiment_gui_optima.h"

namespace
{
template <class T> T* named( QWidget* parent, const QString& name )
{
   for ( T* widget : parent->findChildren<T*>() )
   {
      if ( widget->accessibleName() == name )
      {
         return widget;
      }
   }
   return nullptr;
}
} // namespace

class US_ExperimentOperatorTest : public QObject
{
      Q_OBJECT

   private slots:
      void addButtonAndCandidatesFollowEveryRefresh()
      {
         US_Settings::set_default_data_location( 1 );

         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );
         Fixture            fixture;
         fixture.operators["6"] = { { "8", "guid", "Doe", "Jan" } };
         session.session().setProvider( QSharedPointer<IUS_DBProvider>( new FakeProvider( &fixture ) ) );

         QStringList warnings;
         QTimer      closeMessages;
         collectWarnings( closeMessages, warnings );

         // Not deleted, as in the program's main()
         auto* window = new US_ExperimentMain;
         auto* panel  = window->findChild<US_ExperGuiRotor*>();
         QVERIFY( panel != nullptr );

         auto* lab        = named<QComboBox>( panel, "Laboratory" );
         auto* instrument = named<QComboBox>( panel, "Instrument" );
         auto* choose     = named<QComboBox>( panel, "Choose Operator" );
         auto* add        = named<QPushButton>( panel, "Add Operator to List" );
         auto* assigned   = named<QTextEdit>( panel, "Assigned Operators" );
         QVERIFY( lab && instrument && choose && add && assigned );
         QCOMPARE( instrument->count(), 2 );

         // empty -> eligible -> empty
         emit instrument->activated( 0 );
         QCOMPARE( choose->count(), 0 );
         QVERIFY( !add->isEnabled() );

         emit instrument->activated( 1 );
         QVERIFY( add->isEnabled() );
         add->click();
         QVERIFY( assigned->toPlainText().contains( "Doe" ) );

         emit instrument->activated( 0 );
         QVERIFY( !add->isEnabled() );

         // successful selection -> failed refresh
         emit instrument->activated( 1 );
         warnings.clear();
         fixture.failOperators = true;
         emit lab->activated( 0 );
         QTRY_VERIFY( !warnings.isEmpty() );
         QCOMPARE( instrument->count(), 0 );
         QCOMPARE( choose->count(), 0 );
         QVERIFY( !add->isEnabled() );
         QVERIFY( assigned->toPlainText().isEmpty() );

         // a valid empty result is not an error
         warnings.clear();
         fixture.failOperators = false;
         fixture.operators.clear();
         emit lab->activated( 0 );
         QCOMPARE( instrument->count(), 2 );
         QVERIFY( !add->isEnabled() );
         QVERIFY( warnings.isEmpty() );

         // retry succeeds
         fixture.operators["5"] = { { "8", "guid", "Doe", "Jan" } };
         emit lab->activated( 0 );
         QCOMPARE( choose->count(), 1 );
         QVERIFY( add->isEnabled() );

         QVERIFY( fixture.queried.contains( "get_operator_names_active" ) );
         QVERIFY( !fixture.queried.contains( "get_operator_names" ) );
      }

      void failedPermitCheckOffersNoInstruments()
      {
         US_Settings::set_default_data_location( 1 );
         US_Settings::set_us_inv_level( 2 );
         US_Settings::set_us_inv_ID( 8 );

         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );
         Fixture            fixture;
         fixture.userLevel      = 2;
         fixture.operators["6"] = { { "8", "guid", "Doe", "Jan" } };
         session.session().setProvider( QSharedPointer<IUS_DBProvider>( new FakeProvider( &fixture ) ) );

         QStringList warnings;
         QTimer      closeMessages;
         collectWarnings( closeMessages, warnings );

         auto* window     = new US_ExperimentMain;
         window->automode = true; // GMP mode
         auto* general    = window->findChild<US_ExperGuiGeneral*>();
         auto* panel      = window->findChild<US_ExperGuiRotor*>();
         QVERIFY( general && panel );
         auto* lab        = named<QComboBox>( panel, "Laboratory" );
         auto* instrument = named<QComboBox>( panel, "Instrument" );
         QVERIFY( lab && instrument );

         // good check: only the permitted instrument
         general->initPanel();
         panel->initPanel();
         QCOMPARE( instrument->count(), 1 );
         QCOMPARE( instrument->itemText( 0 ), QString( "6: Optima 6" ) );

         // failed check: nothing, on opening the tab and on lab reselection
         warnings.clear();
         fixture.failOperators = true;
         general->initPanel();
         QTRY_VERIFY( !warnings.isEmpty() );
         QVERIFY( !warnings.join( " " ).contains( "pull request" ) );
         panel->initPanel();
         QCOMPARE( instrument->count(), 0 );
         emit lab->activated( 0 );
         QCOMPARE( instrument->count(), 0 );

         // successful retry restores the permitted list
         fixture.failOperators = false;
         general->initPanel();
         panel->initPanel();
         QCOMPARE( instrument->count(), 1 );
         QCOMPARE( instrument->itemText( 0 ), QString( "6: Optima 6" ) );
      }
};

US3_GUI_TEST_MAIN( US_ExperimentOperatorTest )
#include "test_us_experiment_operator_gui.moc"
