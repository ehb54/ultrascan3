//! \file test_us_sim_params_gui.cpp

#include "us3_gui_test_main.h"
#include "us_sim_params_gui.h"
#include "us_simparms.h"

#include <QApplication>
#include <QCoreApplication>
#include <QFileDialog>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QTemporaryDir>
#include <QTimer>

#include <qwt_counter.h>

#include <memory>

namespace
{
QwtCounter* findCounterByLabel( const US_SimParamsGui& dialog, const QString& labelFragment, QLabel** outLabel = nullptr )
{
   auto* grid = qobject_cast<QGridLayout*>( dialog.layout() );
   if ( grid == nullptr )
   {
      return nullptr;
   }

   for ( int row = 0; row < grid->rowCount(); ++row )
   {
      QLayoutItem* labelItem = grid->itemAtPosition( row, 4 );
      if ( labelItem == nullptr )
      {
         continue;
      }

      auto* label = qobject_cast<QLabel*>( labelItem->widget() );
      if ( label == nullptr || !label->text().contains( labelFragment ) )
      {
         continue;
      }

      if ( outLabel != nullptr )
      {
         *outLabel = label;
      }

      QLayoutItem* counterItem = grid->itemAtPosition( row, 7 );
      if ( counterItem == nullptr )
      {
         return nullptr;
      }

      return qobject_cast<QwtCounter*>( counterItem->widget() );
   }

   return nullptr;
}

QPushButton* findButton( const US_SimParamsGui& dialog, const QString& text )
{
   for ( QPushButton* button : dialog.findChildren<QPushButton*>() )
   {
      if ( button->text() == text )
      {
         return button;
      }
   }
   return nullptr;
}

QRadioButton* findRadioButton( const US_SimParamsGui& dialog, const QString& text )
{
   for ( QRadioButton* button : dialog.findChildren<QRadioButton*>() )
   {
      if ( button->text() == text )
      {
         return button;
      }
   }
   return nullptr;
}

QLineEdit* findStatusLineEdit( const US_SimParamsGui& dialog )
{
   return dialog.findChild<QLineEdit*>( QString(), Qt::FindDirectChildrenOnly );
}
} // namespace

class US_SimParamsGuiTest : public QObject
{
      Q_OBJECT

   private slots:
      void editingCellAngleUpdatesSimparams()
      {
         US_SimulationParameters params;
         params.cp_angle = 2.5;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QLabel*     angleLabel = nullptr;
         QwtCounter* angleCnt   = findCounterByLabel( *dialog, "Cell Angle (deg)", &angleLabel );
         QVERIFY( angleLabel != nullptr );
         QVERIFY( angleLabel->text().contains( "(deg)" ) );
         QVERIFY( angleCnt != nullptr );
         QVERIFY( angleCnt->isEnabled() );
         QCOMPARE( angleCnt->value(), 2.5 );

         angleCnt->setValue( 4.2 );
         QCOMPARE( params.cp_angle, 4.2 );
      }

      void zeroCellAngleSupportedAndRestored()
      {
         US_SimulationParameters params;
         params.cp_angle = 0.0;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QwtCounter* angleCnt = findCounterByLabel( *dialog, "Cell Angle (deg)" );
         QVERIFY( angleCnt != nullptr );
         QCOMPARE( angleCnt->minimum(), 0.0 );
         QCOMPARE( angleCnt->maximum(), 45.0 );
         QCOMPARE( angleCnt->value(), 0.0 );
         QCOMPARE( params.cp_angle, 0.0 );

         // Edit to non-zero and restore directly back to 0.0
         angleCnt->setValue( 3.5 );
         QCOMPARE( params.cp_angle, 3.5 );
         angleCnt->setValue( 0.0 );
         QCOMPARE( angleCnt->value(), 0.0 );
         QCOMPARE( params.cp_angle, 0.0 );

         // Edit to non-zero and verify Cancel / revert() restores 0.0
         angleCnt->setValue( 5.0 );
         QCOMPARE( params.cp_angle, 5.0 );
         QPushButton* cancelBtn = findButton( *dialog, "Cancel" );
         QVERIFY( cancelBtn != nullptr );
         cancelBtn->click();
         QCOMPARE( params.cp_angle, 0.0 );
         QCOMPARE( angleCnt->value(), 0.0 );

         // Verify loading a profile with cp_angle == 0.0 syncs both params and counter to 0.0
         US_SimulationParameters loadParams;
         loadParams.cp_angle = 4.0;
         std::unique_ptr<US_SimParamsGui> loadDialog( new US_SimParamsGui( loadParams ) );
         loadDialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QwtCounter* loadAngleCnt = findCounterByLabel( *loadDialog, "Cell Angle (deg)" );
         QVERIFY( loadAngleCnt != nullptr );
         QCOMPARE( loadAngleCnt->value(), 4.0 );

         QTemporaryDir dir;
         QVERIFY( dir.isValid() );
         const QString           spPath = dir.filePath( "sp_test_zero_angle.xml" );
         US_SimulationParameters saved;
         saved.cp_angle = 0.0;
         QCOMPARE( saved.save_simparms( spPath ), 0 );

         QCoreApplication::setAttribute( Qt::AA_DontUseNativeDialogs );
         QStringList warnings;
         QTimer      timer;
         QObject::connect( &timer,
                           &QTimer::timeout,
                           &timer,
                           [&]()
                           {
                              QWidget* modal = QApplication::activeModalWidget();
                              if ( auto* files = qobject_cast<QFileDialog*>( modal ) )
                              {
                                 if ( auto* edit = files->findChild<QLineEdit*>( "fileNameEdit" ) )
                                 {
                                    edit->setText( spPath );
                                    QMetaObject::invokeMethod( files, "accept" );
                                 }
                              }
                              else if ( auto* box = qobject_cast<QMessageBox*>( modal ) )
                              {
                                 warnings << box->text();
                                 box->accept();
                              }
                           } );
         timer.start( 20 );

         QPushButton* loadBtn = findButton( *loadDialog, "Load Profile" );
         QVERIFY( loadBtn != nullptr );
         loadBtn->click();
         timer.stop();

         QCOMPARE( warnings, QStringList() );
         QCOMPARE( loadParams.cp_angle, 0.0 );
         QCOMPARE( loadAngleCnt->value(), 0.0 );
      }

      void disconnectAndReconnectCellAngle()
      {
         US_SimulationParameters params;
         params.cp_angle = 2.5;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QwtCounter* angleCnt   = findCounterByLabel( *dialog, "Cell Angle (deg)" );
         QLineEdit*  statusEdit = findStatusLineEdit( *dialog );
         QVERIFY( angleCnt != nullptr );
         QVERIFY( statusEdit != nullptr );
         QCOMPARE( statusEdit->text(), QString( "Settings are the default ones." ) );

         int statusModCount = 0;
         QObject::connect( statusEdit,
                           &QLineEdit::textChanged,
                           statusEdit,
                           [&]( const QString& text )
                           {
                              if ( text == "Settings have been modified." )
                              {
                                 ++statusModCount;
                                 const QSignalBlocker blocker( statusEdit );
                                 statusEdit->setText( "Ready" );
                              }
                           } );

         QVERIFY( QMetaObject::invokeMethod( dialog.get(), "disconnect_all", Qt::DirectConnection ) );
         angleCnt->setValue( 9.5 );
         QCOMPARE( params.cp_angle, 2.5 );
         QCOMPARE( statusModCount, 0 );
         QCOMPARE( statusEdit->text(), QString( "Settings are the default ones." ) );

         QVERIFY( QMetaObject::invokeMethod( dialog.get(), "reconnect_all", Qt::DirectConnection ) );
         angleCnt->setValue( 10.5 );
         QCOMPARE( params.cp_angle, 10.5 );
         QCOMPARE( statusModCount, 1 );

         // Verify a second disconnect_all() / reconnect_all() cycle suppresses updates and avoids duplicates
         statusModCount = 0;
         QVERIFY( QMetaObject::invokeMethod( dialog.get(), "disconnect_all", Qt::DirectConnection ) );
         angleCnt->setValue( 14.0 );
         QCOMPARE( params.cp_angle, 10.5 );
         QCOMPARE( statusModCount, 0 );

         QVERIFY( QMetaObject::invokeMethod( dialog.get(), "reconnect_all", Qt::DirectConnection ) );
         angleCnt->setValue( 12.0 );
         QCOMPARE( params.cp_angle, 12.0 );
         QCOMPARE( statusModCount, 1 );
      }

      void revertRestoresBackedUpCellAngle()
      {
         US_SimulationParameters params;
         params.cp_angle = 3.0;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QwtCounter* angleCnt = findCounterByLabel( *dialog, "Cell Angle (deg)" );
         QVERIFY( angleCnt != nullptr );

         angleCnt->setValue( 7.5 );
         QCOMPARE( params.cp_angle, 7.5 );

         QPushButton* cancelBtn = findButton( *dialog, "Cancel" );
         QVERIFY( cancelBtn != nullptr );
         cancelBtn->click();

         QCOMPARE( params.cp_angle, 3.0 );
         QCOMPARE( angleCnt->value(), 3.0 );
      }

      void centerpieceAndLoadUpdatesSyncCellAngle()
      {
         US_SimulationParameters params;
         params.cp_angle     = 2.0;
         params.band_forming = true;
         params.band_volume  = 0.012;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QwtCounter*   angleCnt    = findCounterByLabel( *dialog, "Cell Angle (deg)" );
         QwtCounter*   lamellaCnt  = findCounterByLabel( *dialog, "Band loading volume" );
         QRadioButton* standardBtn = findRadioButton( *dialog, "Standard Centerpiece" );
         QRadioButton* bandBtn     = findRadioButton( *dialog, "Band-forming Centerpiece" );

         QVERIFY( angleCnt != nullptr );
         QVERIFY( lamellaCnt != nullptr );
         QVERIFY( standardBtn != nullptr );
         QVERIFY( bandBtn != nullptr );

         QVERIFY( angleCnt->isEnabled() );
         QCOMPARE( angleCnt->value(), 2.0 );
         QVERIFY( lamellaCnt->isEnabled() );
         QCOMPARE( lamellaCnt->value(), 12.0 );

         standardBtn->setChecked( true );
         QVERIFY( !params.band_forming );
         QVERIFY( !lamellaCnt->isEnabled() );
         QVERIFY( angleCnt->isEnabled() );
         QCOMPARE( angleCnt->value(), 2.0 );
         QCOMPARE( params.cp_angle, 2.0 );

         bandBtn->setChecked( true );
         QVERIFY( params.band_forming );
         QVERIFY( lamellaCnt->isEnabled() );
         QVERIFY( angleCnt->isEnabled() );
         QCOMPARE( angleCnt->value(), 2.0 );
         QCOMPARE( params.cp_angle, 2.0 );

         QTemporaryDir dir;
         QVERIFY( dir.isValid() );
         const QString           spPath = dir.filePath( "sp_test_angle.xml" );
         US_SimulationParameters saved;
         saved.cp_angle     = 6.5;
         saved.band_forming = true;
         saved.band_volume  = 0.018;
         saved.simpoints    = 250;
         QCOMPARE( saved.save_simparms( spPath ), 0 );

         QCoreApplication::setAttribute( Qt::AA_DontUseNativeDialogs );
         QStringList warnings;
         QTimer      timer;
         QObject::connect( &timer,
                           &QTimer::timeout,
                           &timer,
                           [&]()
                           {
                              QWidget* modal = QApplication::activeModalWidget();
                              if ( auto* files = qobject_cast<QFileDialog*>( modal ) )
                              {
                                 if ( auto* edit = files->findChild<QLineEdit*>( "fileNameEdit" ) )
                                 {
                                    edit->setText( spPath );
                                    QMetaObject::invokeMethod( files, "accept" );
                                 }
                              }
                              else if ( auto* box = qobject_cast<QMessageBox*>( modal ) )
                              {
                                 warnings << box->text();
                                 box->accept();
                              }
                           } );
         timer.start( 20 );

         QPushButton* loadBtn = findButton( *dialog, "Load Profile" );
         QVERIFY( loadBtn != nullptr );
         loadBtn->click();
         timer.stop();

         QCOMPARE( warnings, QStringList() );
         QCOMPARE( params.cp_angle, 6.5 );
         QCOMPARE( angleCnt->value(), 6.5 );
         QCOMPARE( lamellaCnt->value(), 18.0 );
         QVERIFY( lamellaCnt->isEnabled() );

         // Verify reconnect_all() reconnected cnt_angle after load()
         angleCnt->setValue( 8.5 );
         QCOMPARE( params.cp_angle, 8.5 );
      }
};

US3_GUI_TEST_MAIN( US_SimParamsGuiTest )

#include "test_us_sim_params_gui.moc"
