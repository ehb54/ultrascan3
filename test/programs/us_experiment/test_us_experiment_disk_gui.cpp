//! \file test_us_experiment_disk_gui.cpp
// The experiment window with the data location set to Disk, where there is no
// database connection to read the lab's instruments from.

#include "us3_gui_test_main.h"
#include "us_experiment_gui_optima.h"

#include <QMessageBox>
#include <QTimer>

namespace
{
// Private members, through explicit instantiation, for which access is not checked.
template <typename Tag, typename Tag::type Member> struct Reach
{
      friend typename Tag::type reach( Tag )
      {
         return Member;
      }
};

using Channels = QMap<QString, QStringList>;
using Names    = QMap<QString, QString>;

struct BuildProtocol
{
      using type = Channels ( US_ExperGuiRotor::* )( Channels );
      friend type reach( BuildProtocol );
};
template struct Reach<BuildProtocol, &US_ExperGuiRotor::build_protocol_for_data_import>;

struct SolutionIds
{
      using type = Names US_ExperGuiSolutions::*;
      friend type        reach( SolutionIds );
};
template struct Reach<SolutionIds, &US_ExperGuiSolutions::solu_ids>;

US_DataIO::RawData rawData( int cell )
{
   US_DataIO::RawData data;
   memcpy( data.type, "RI", 2 );
   data.cell    = cell;
   data.channel = 'A';
   data.xvalues = { 6.0, 6.1, 6.2 };
   for ( int i = 1; i <= 3; ++i )
   {
      US_DataIO::Scan scan;
      scan.temperature = 20.0;
      scan.rpm         = 40000.0;
      scan.seconds     = 600.0 * i;
      scan.omega2t     = 1.0e10 * i;
      scan.wavelength  = 280.0;
      scan.delta_r     = 0.1;
      scan.rvalues     = { 0.1, 0.2, 0.3 };
      data.scanData << scan;
   }
   return data;
}
} // namespace

class US_ExperimentDiskTest : public QObject
{
      Q_OBJECT

   private slots:
      void opensWithTheDataLocationSetToDisk()
      {
         US_Settings::set_default_data_location( 2 );

         // The window shows messages about the missing database while it opens
         QTimer closeMessages;
         connect( &closeMessages,
                  &QTimer::timeout,
                  []
                  {
                     for ( QWidget* widget : QApplication::topLevelWidgets() )
                     {
                        QMessageBox* message = qobject_cast<QMessageBox*>( widget );

                        if ( message != nullptr && message->isVisible() )
                        {
                           message->accept();
                        }
                     }
                  } );
         closeMessages.start( 20 );

         // Not deleted, as in the program's main()
         US_ExperimentMain* window = new US_ExperimentMain;

         QCOMPARE( window->windowTitle(), QString( "Define An Experiment" ) );
      }
      void refusesSaveAndSubmitWithoutACurrentProfile()
      {
         US_Settings::set_default_data_location( 2 );
         int    refusals = 0;
         QTimer closeMessages;
         connect( &closeMessages,
                  &QTimer::timeout,
                  [&]
                  {
                     for ( QWidget* widget : QApplication::topLevelWidgets() )
                     {
                        auto* message = qobject_cast<QMessageBox*>( widget );
                        if ( message && message->isVisible() )
                        {
                           if ( message->text().contains( "Review the analysis profile for the current protocol" ) )
                           {
                              ++refusals;
                           }
                           message->accept();
                        }
                     }
                  } );
         closeMessages.start( 20 );

         auto* window = new US_ExperimentMain;
         auto* upload = window->findChild<US_ExperGuiUpload*>();
         QVERIFY( upload != nullptr );
         QVERIFY( !window->aprofile_usable() );
         bool aborted = false;
         QVERIFY( QMetaObject::invokeMethod( upload, "saveRunProtocol", Qt::DirectConnection, Q_RETURN_ARG( bool, aborted ) ) );
         QVERIFY( aborted );
         QVERIFY( QMetaObject::invokeMethod( upload, "submitExperiment_confirm_dataDisk", Qt::DirectConnection ) );
         QCOMPARE( refusals, 2 );
         QVERIFY( window->currProto.rpSubmt.us_xml.isEmpty() );
      }
      void importsChannelsInNumberOrderInAnyLocale()
      {
         US_Settings::set_default_data_location( 2 );
         QTimer closeMessages;
         connect( &closeMessages,
                  &QTimer::timeout,
                  []
                  {
                     if ( auto* message = qobject_cast<QMessageBox*>( QApplication::activeModalWidget() ) )
                     {
                        message->accept();
                     }
                  } );
         closeMessages.start( 20 );

         auto* window    = new US_ExperimentMain;
         auto* rotor     = window->findChild<US_ExperGuiRotor*>();
         auto* solutions = window->findChild<US_ExperGuiSolutions*>();
         QVERIFY( rotor != nullptr && solutions != nullptr );
         window->solutions_change           = false;
         solutions->*reach( SolutionIds() ) = { { "buffer", "1" } };
         Channels types;
         for ( int cell : { 10, 2 } )
         {
            US_Convert::TripleInfo triple;
            triple.tripleDesc     = QString( "%1 / A / 280" ).arg( cell );
            triple.tripleFilename = QString( "run.RI.%1.A.280.auc" ).arg( cell );
            rotor->all_tripinfo << triple;
            rotor->allData << rawData( cell );
            types[QString::number( cell )] << "RI";
         }

         const QLocale locale;
         QLocale::setDefault( QLocale::c() );
         ( rotor->*reach( BuildProtocol() ) )( types );
         QLocale::setDefault( locale );

         QCOMPARE( rotor->channels_for_dataDisk, ( QStringList{ "2 / A", "10 / A" } ) );
         QList<int> cells;
         for ( const auto& used : window->currProto.rpCells.used )
         {
            cells << used.cell;
         }
         QCOMPARE( cells, ( QList<int>{ 2, 10 } ) );
      }
};

US3_GUI_TEST_MAIN( US_ExperimentDiskTest )
#include "test_us_experiment_disk_gui.moc"
