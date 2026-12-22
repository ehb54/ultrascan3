//! \file test_us_experiment_operator_gui.cpp
// Operator assignment on the Lab/Rotor tab, against a fake database. The labs
// have no rotors, so the queries before the lab read end with NOROWS.

#include "ius_db_provider.h"
#include "mock_us_db2.h"
#include "us3_gui_test_main.h"
#include "us_experiment_gui_optima.h"
#include "us_session.h"

#include <QMessageBox>
#include <QTimer>

using ::testing::_;
using ::testing::An;
using ::testing::Invoke;
using ::testing::NiceMock;

namespace
{
//! What the fake database answers: operator rows by instrument ID
struct Fixture
{
      QMap<QString, QList<QStringList>> operators;
      QStringList                       queried;
      bool                              failOperators = false;
};

class FakeProvider : public IUS_DBProvider
{
   public:
      explicit FakeProvider( Fixture* f ) : fixture( f )
      {
      }

      std::unique_ptr<IUS_DB2> open() override
      {
         struct Result
         {
               QList<QStringList> rows;
               int                row    = -1;
               int                status = IUS_DB2::OK;
         };
         auto     db     = std::make_unique<NiceMock<US_DB2_Mock>>();
         auto     result = std::make_shared<Result>();
         Fixture* f      = fixture;

         ON_CALL( *db, query( An<const QStringList&>() ) )
            .WillByDefault( Invoke(
               [f, result]( const QStringList& q )
               {
                  const QString name = q[0];
                  f->queried << name;
                  *result = Result();

                  if ( name == "get_user_info" )
                  {
                     result->rows << QStringList{ "8", "Jan", "Doe", "", "", "4" };
                  }
                  else if ( name == "get_lab_names" )
                  {
                     result->rows << QStringList{ "1" };
                  }
                  else if ( name == "get_lab_info" )
                  {
                     result->rows << QStringList{ "guid", "Lab", "Building", "Room" };
                  }
                  else if ( name == "get_instrument_names" )
                  {
                     result->rows << QStringList{ "5" } << QStringList{ "6" };
                  }
                  else if ( name == "get_instrument_info_new" )
                  {
                     result->rows << QStringList{ "Optima " + q[1] };
                  }
                  else if ( name.startsWith( "get_operator_names" ) )
                  {
                     result->rows = f->operators.value( q[1] );
                  }

                  result->status = result->rows.isEmpty() ? IUS_DB2::NOROWS : IUS_DB2::OK;

                  if ( f->failOperators && name == "get_operator_names_active" )
                  {
                     result->status = IUS_DB2::DBERROR;
                  }
               } ) );
         ON_CALL( *db, next() ).WillByDefault( Invoke( [result] { return ++result->row < result->rows.size(); } ) );
         ON_CALL( *db, value( _ ) )
            .WillByDefault( Invoke(
               [result]( unsigned column )
               {
                  const int row = qMax( result->row, 0 );
                  return row < result->rows.size() ? QVariant( result->rows[row].value( column ) ) : QVariant();
               } ) );
         ON_CALL( *db, lastErrno() ).WillByDefault( Invoke( [result] { return result->status; } ) );

         return db;
      }

   private:
      Fixture* fixture;
};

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
         connect( &closeMessages,
                  &QTimer::timeout,
                  [&warnings]
                  {
                     for ( QWidget* widget : QApplication::topLevelWidgets() )
                     {
                        auto* message = qobject_cast<QMessageBox*>( widget );
                        if ( message != nullptr && message->isVisible() )
                        {
                           warnings << message->text();
                           message->accept();
                        }
                     }
                  } );
         closeMessages.start( 20 );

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
};

US3_GUI_TEST_MAIN( US_ExperimentOperatorTest )
#include "test_us_experiment_operator_gui.moc"
