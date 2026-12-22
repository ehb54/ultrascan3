//! \file test_us_sim_params_gui.cpp

#include "us3_gui_test_main.h"
#include "us_sim_params_gui.h"
#include "us_simparms.h"

#include <QApplication>
#include <QCoreApplication>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QTemporaryDir>
#include <QTest>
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

QStringList triggerGuiLoad( US_SimParamsGui& dialog, const QString& spPath )
{
   QStringList messages;
   int         ticks = 0;
   QTimer      timer;
   QObject::connect( &timer,
                     &QTimer::timeout,
                     &timer,
                     [&]()
                     {
                        QWidget* modal = QApplication::activeModalWidget();
                        if ( modal != nullptr && ++ticks > 250 )
                        {
                           messages << "modal dialog timed out";
                           modal->close();
                        }
                        else if ( auto* files = qobject_cast<QFileDialog*>( modal ) )
                        {
                           if ( auto* edit = files->findChild<QLineEdit*>( "fileNameEdit" ) )
                           {
                              edit->setText( spPath );
                              QMetaObject::invokeMethod( files, "accept" );
                           }
                        }
                        else if ( auto* box = qobject_cast<QMessageBox*>( modal ) )
                        {
                           messages << box->text();
                           box->accept();
                        }
                     } );
   timer.start( 20 );

   QPushButton* loadBtn = findButton( dialog, "Load Profile" );
   if ( loadBtn == nullptr )
   {
      timer.stop();
      messages << "Load Profile button not found";
      return messages;
   }
   loadBtn->click();
   timer.stop();
   return messages;
}

// Save a band-forming profile (12 uL, 6.5 deg, 444 points), then replace "from" with "to" in the XML.
bool writeEditedProfile( const QString& path, const QByteArray& from, const QByteArray& to )
{
   US_SimulationParameters profile;
   profile.cp_angle     = 6.5;
   profile.band_forming = true;
   profile.band_volume  = 0.012;
   profile.simpoints    = 444;
   if ( profile.save_simparms( path ) != 0 )
   {
      return false;
   }

   QFile file( path );
   if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
   {
      return false;
   }
   QByteArray xml = file.readAll();
   file.close();

   if ( !xml.contains( from ) || !file.open( QIODevice::WriteOnly | QIODevice::Text ) )
   {
      return false;
   }
   xml.replace( from, to );
   return file.write( xml ) > 0;
}

bool writeStandardProfile( const QString& path )
{
   return writeEditedProfile( path, "bandform=\"1\" bandvolume=\"0.012\"", "bandform=\"0\" bandvolume=\"0\"" );
}
} // namespace

class US_SimParamsGuiTest : public QObject
{
      Q_OBJECT

   private slots:
      void initTestCase()
      {
         QCoreApplication::setAttribute( Qt::AA_DontUseNativeDialogs );
      }

      void editingCellAngleUpdatesSimparams()
      {
         US_SimulationParameters params;
         params.cp_angle = 2.5;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QLabel*     angleLabel = nullptr;
         QwtCounter* angleCnt   = findCounterByLabel( *dialog, "Cell Angle (deg)", &angleLabel );
         US3_QVERIFY( angleLabel != nullptr );
         QVERIFY( angleLabel->text().contains( "(deg)" ) );
         US3_QVERIFY( angleCnt != nullptr );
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
         US3_QVERIFY( angleCnt != nullptr );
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
         US3_QVERIFY( cancelBtn != nullptr );
         cancelBtn->click();
         QCOMPARE( params.cp_angle, 0.0 );
         QCOMPARE( angleCnt->value(), 0.0 );

         // Verify loading a profile with cp_angle == 0.0 syncs both params and counter to 0.0
         US_SimulationParameters loadParams;
         loadParams.cp_angle = 4.0;
         std::unique_ptr<US_SimParamsGui> loadDialog( new US_SimParamsGui( loadParams ) );
         loadDialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QwtCounter* loadAngleCnt = findCounterByLabel( *loadDialog, "Cell Angle (deg)" );
         US3_QVERIFY( loadAngleCnt != nullptr );
         QCOMPARE( loadAngleCnt->value(), 4.0 );

         QTemporaryDir dir;
         QVERIFY( dir.isValid() );
         const QString           spPath = dir.filePath( "sp_test_zero_angle.xml" );
         US_SimulationParameters saved;
         saved.cp_angle = 0.0;
         QCOMPARE( saved.save_simparms( spPath ), 0 );

         QStringList warnings;
         int         ticks = 0;
         QTimer      timer;
         QObject::connect( &timer,
                           &QTimer::timeout,
                           &timer,
                           [&]()
                           {
                              QWidget* modal = QApplication::activeModalWidget();
                              if ( modal != nullptr && ++ticks > 250 )
                              {
                                 // A dialog that cannot be driven must fail the test, not block it
                                 warnings << "modal dialog timed out";
                                 modal->close();
                              }
                              else if ( auto* files = qobject_cast<QFileDialog*>( modal ) )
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
         US3_QVERIFY( loadBtn != nullptr );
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
         US3_QVERIFY( angleCnt != nullptr );
         US3_QVERIFY( statusEdit != nullptr );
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
         US3_QVERIFY( angleCnt != nullptr );

         angleCnt->setValue( 7.5 );
         QCOMPARE( params.cp_angle, 7.5 );

         QPushButton* cancelBtn = findButton( *dialog, "Cancel" );
         US3_QVERIFY( cancelBtn != nullptr );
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

         US3_QVERIFY( angleCnt != nullptr );
         US3_QVERIFY( lamellaCnt != nullptr );
         US3_QVERIFY( standardBtn != nullptr );
         US3_QVERIFY( bandBtn != nullptr );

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

         QStringList warnings;
         int         ticks = 0;
         QTimer      timer;
         QObject::connect( &timer,
                           &QTimer::timeout,
                           &timer,
                           [&]()
                           {
                              QWidget* modal = QApplication::activeModalWidget();
                              if ( modal != nullptr && ++ticks > 250 )
                              {
                                 // A dialog that cannot be driven must fail the test, not block it
                                 warnings << "modal dialog timed out";
                                 modal->close();
                              }
                              else if ( auto* files = qobject_cast<QFileDialog*>( modal ) )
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
         US3_QVERIFY( loadBtn != nullptr );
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

      void cancelRestoresAngleAndBandCenterpiece()
      {
         // Band-forming -> edit to standard and different angle/volume -> Cancel restores all
         {
            US_SimulationParameters params;
            params.cp_angle     = 3.0;
            params.band_forming = true;
            params.band_volume  = 0.012;

            std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
            dialog->setAttribute( Qt::WA_DeleteOnClose, false );

            QwtCounter*   angleCnt    = findCounterByLabel( *dialog, "Cell Angle (deg)" );
            QwtCounter*   lamellaCnt  = findCounterByLabel( *dialog, "Band loading volume" );
            QRadioButton* standardBtn = findRadioButton( *dialog, "Standard Centerpiece" );
            QRadioButton* bandBtn     = findRadioButton( *dialog, "Band-forming Centerpiece" );
            QPushButton*  cancelBtn   = findButton( *dialog, "Cancel" );
            US3_QVERIFY( angleCnt != nullptr );
            US3_QVERIFY( lamellaCnt != nullptr );
            US3_QVERIFY( standardBtn != nullptr );
            US3_QVERIFY( bandBtn != nullptr );
            US3_QVERIFY( cancelBtn != nullptr );

            angleCnt->setValue( 7.5 );
            lamellaCnt->setValue( 18.0 );
            standardBtn->setChecked( true );
            QCOMPARE( params.cp_angle, 7.5 );
            QCOMPARE( params.band_volume, 0.018 );
            QVERIFY( !params.band_forming );
            QVERIFY( !lamellaCnt->isEnabled() );

            cancelBtn->click();
            QCOMPARE( dialog->result(), QDialog::Rejected );
            QCOMPARE( params.cp_angle, 3.0 );
            QCOMPARE( angleCnt->value(), 3.0 );
            QVERIFY( params.band_forming );
            QVERIFY( bandBtn->isChecked() );
            QVERIFY( !standardBtn->isChecked() );
            QCOMPARE( params.band_volume, 0.012 );
            QCOMPARE( lamellaCnt->value(), 12.0 );
            QVERIFY( lamellaCnt->isEnabled() );
         }

         // Standard -> edit to band-forming and different angle/volume -> Cancel restores default 15 uL & disabled
         {
            US_SimulationParameters params;
            params.cp_angle     = 2.5;
            params.band_forming = false;
            params.band_volume  = 0.0;

            std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
            dialog->setAttribute( Qt::WA_DeleteOnClose, false );

            QwtCounter*   angleCnt    = findCounterByLabel( *dialog, "Cell Angle (deg)" );
            QwtCounter*   lamellaCnt  = findCounterByLabel( *dialog, "Band loading volume" );
            QRadioButton* standardBtn = findRadioButton( *dialog, "Standard Centerpiece" );
            QRadioButton* bandBtn     = findRadioButton( *dialog, "Band-forming Centerpiece" );
            QPushButton*  cancelBtn   = findButton( *dialog, "Cancel" );
            US3_QVERIFY( angleCnt != nullptr );
            US3_QVERIFY( lamellaCnt != nullptr );
            US3_QVERIFY( standardBtn != nullptr );
            US3_QVERIFY( bandBtn != nullptr );
            US3_QVERIFY( cancelBtn != nullptr );

            bandBtn->setChecked( true );
            lamellaCnt->setValue( 19.0 );
            angleCnt->setValue( 9.0 );
            QVERIFY( params.band_forming );
            QCOMPARE( params.band_volume, 0.019 );
            QCOMPARE( params.cp_angle, 9.0 );

            cancelBtn->click();
            QCOMPARE( dialog->result(), QDialog::Rejected );
            QCOMPARE( params.cp_angle, 2.5 );
            QCOMPARE( angleCnt->value(), 2.5 );
            QVERIFY( !params.band_forming );
            QVERIFY( standardBtn->isChecked() );
            QVERIFY( !bandBtn->isChecked() );
            QCOMPARE( params.band_volume, 0.0 );
            QCOMPARE( lamellaCnt->value(), 15.0 );
            QVERIFY( !lamellaCnt->isEnabled() );
         }
      }

      void escapeRestoresEdits()
      {
         US_SimulationParameters params;
         params.cp_angle     = 3.0;
         params.band_forming = true;
         params.band_volume  = 0.012;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );
         dialog->show();
         QApplication::processEvents();

         QwtCounter*   angleCnt    = findCounterByLabel( *dialog, "Cell Angle (deg)" );
         QwtCounter*   lamellaCnt  = findCounterByLabel( *dialog, "Band loading volume" );
         QRadioButton* standardBtn = findRadioButton( *dialog, "Standard Centerpiece" );
         QRadioButton* bandBtn     = findRadioButton( *dialog, "Band-forming Centerpiece" );
         US3_QVERIFY( angleCnt != nullptr );
         US3_QVERIFY( lamellaCnt != nullptr );
         US3_QVERIFY( standardBtn != nullptr );
         US3_QVERIFY( bandBtn != nullptr );

         angleCnt->setValue( 11.0 );
         lamellaCnt->setValue( 17.5 );
         standardBtn->setChecked( true );

         QTest::keyClick( dialog.get(), Qt::Key_Escape );
         QCOMPARE( dialog->result(), QDialog::Rejected );
         QCOMPARE( params.cp_angle, 3.0 );
         QCOMPARE( angleCnt->value(), 3.0 );
         QVERIFY( params.band_forming );
         QVERIFY( bandBtn->isChecked() );
         QVERIFY( !standardBtn->isChecked() );
         QCOMPARE( params.band_volume, 0.012 );
         QCOMPARE( lamellaCnt->value(), 12.0 );
         QVERIFY( lamellaCnt->isEnabled() );
      }

      void closeRestoresEdits()
      {
         US_SimulationParameters params;
         params.cp_angle     = 4.0;
         params.band_forming = false;
         params.band_volume  = 0.0;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );
         dialog->show();
         QApplication::processEvents();

         QwtCounter*   angleCnt    = findCounterByLabel( *dialog, "Cell Angle (deg)" );
         QwtCounter*   lamellaCnt  = findCounterByLabel( *dialog, "Band loading volume" );
         QRadioButton* standardBtn = findRadioButton( *dialog, "Standard Centerpiece" );
         QRadioButton* bandBtn     = findRadioButton( *dialog, "Band-forming Centerpiece" );
         US3_QVERIFY( angleCnt != nullptr );
         US3_QVERIFY( lamellaCnt != nullptr );
         US3_QVERIFY( standardBtn != nullptr );
         US3_QVERIFY( bandBtn != nullptr );

         angleCnt->setValue( 12.5 );
         bandBtn->setChecked( true );
         lamellaCnt->setValue( 16.0 );

         QVERIFY( dialog->close() );
         QCOMPARE( dialog->result(), QDialog::Rejected );
         QCOMPARE( params.cp_angle, 4.0 );
         QCOMPARE( angleCnt->value(), 4.0 );
         QVERIFY( !params.band_forming );
         QVERIFY( standardBtn->isChecked() );
         QVERIFY( !bandBtn->isChecked() );
         QCOMPARE( params.band_volume, 0.0 );
         QCOMPARE( lamellaCnt->value(), 15.0 );
         QVERIFY( !lamellaCnt->isEnabled() );
      }

      void acceptRetainsEdits()
      {
         US_SimulationParameters params;
         params.cp_angle     = 2.5;
         params.band_forming = false;
         params.band_volume  = 0.0;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QwtCounter*   angleCnt   = findCounterByLabel( *dialog, "Cell Angle (deg)" );
         QwtCounter*   lamellaCnt = findCounterByLabel( *dialog, "Band loading volume" );
         QRadioButton* bandBtn    = findRadioButton( *dialog, "Band-forming Centerpiece" );
         QPushButton*  acceptBtn  = findButton( *dialog, "Accept" );
         US3_QVERIFY( angleCnt != nullptr );
         US3_QVERIFY( lamellaCnt != nullptr );
         US3_QVERIFY( bandBtn != nullptr );
         US3_QVERIFY( acceptBtn != nullptr );

         angleCnt->setValue( 6.25 );
         bandBtn->setChecked( true );
         lamellaCnt->setValue( 14.0 );

         acceptBtn->click();
         QCOMPARE( dialog->result(), QDialog::Accepted );
         QCOMPARE( params.cp_angle, 6.25 );
         QCOMPARE( angleCnt->value(), 6.25 );
         QVERIFY( params.band_forming );
         QVERIFY( bandBtn->isChecked() );
         QCOMPARE( params.band_volume, 0.014 );
         QCOMPARE( lamellaCnt->value(), 14.0 );
         QVERIFY( lamellaCnt->isEnabled() );
      }

      void loadParamsPreservesProfileOnCloseAndIgnoresFailure()
      {
         QTemporaryDir dir;
         QVERIFY( dir.isValid() );

         const QString           validPath = dir.filePath( "sp_valid_auto.xml" );
         US_SimulationParameters saved;
         saved.cp_angle     = 5.5;
         saved.band_forming = true;
         saved.band_volume  = 0.017;
         saved.simpoints    = 333;
         QCOMPARE( saved.save_simparms( validPath ), 0 );

         US_SimulationParameters params;
         params.cp_angle     = 2.0;
         params.band_forming = false;
         params.band_volume  = 0.0;
         params.simpoints    = 200;
         params.rotorCalID   = "cal-keep";

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QVERIFY( dialog->load_params( validPath, params ) );
         dialog->reject();
         QCOMPARE( dialog->result(), QDialog::Rejected );
         QCOMPARE( params.cp_angle, 5.5 );
         QVERIFY( params.band_forming );
         QCOMPARE( params.band_volume, 0.017 );
         QCOMPARE( params.simpoints, 333 );
         QCOMPARE( params.rotorCalID, QString( "cal-keep" ) );

         dialog->show();
         QApplication::processEvents();
         QVERIFY( dialog->close() );
         QCOMPARE( dialog->result(), QDialog::Rejected );
         QCOMPARE( params.cp_angle, 5.5 );
         QVERIFY( params.band_forming );
         QCOMPARE( params.band_volume, 0.017 );
         QCOMPARE( params.simpoints, 333 );
         QCOMPARE( params.rotorCalID, QString( "cal-keep" ) );

         // Malformed profile with angle=8 and missing speed steps must not mutate params
         const QString badPath = dir.filePath( "sp_missing_speeds.xml" );
         QFile         badFile( badPath );
         QVERIFY( badFile.open( QIODevice::WriteOnly | QIODevice::Text ) );
         badFile.write( "<!DOCTYPE US_SimParams>\n"
                        "<SimParams version=\"1.0\">\n"
                        "  <params simpoints=\"444\" angle=\"8\" bandform=\"0\" />\n"
                        "</SimParams>\n" );
         badFile.close();

         QVERIFY( !dialog->load_params( badPath, params ) );
         QCOMPARE( params.cp_angle, 5.5 );
         QVERIFY( params.band_forming );
         QCOMPARE( params.band_volume, 0.017 );
         QCOMPARE( params.simpoints, 333 );
      }

      void guiLoadValidatesSpeedStepsAndCellAngleRange()
      {
         QTemporaryDir dir;
         QVERIFY( dir.isValid() );

         US_SimulationParameters params;
         params.cp_angle     = 3.2;
         params.band_forming = true;
         params.band_volume  = 0.014;
         params.simpoints    = 222;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QwtCounter* angleCnt   = findCounterByLabel( *dialog, "Cell Angle (deg)" );
         QwtCounter* lamellaCnt = findCounterByLabel( *dialog, "Band loading volume" );
         US3_QVERIFY( angleCnt != nullptr );
         US3_QVERIFY( lamellaCnt != nullptr );

         // 1. 8 deg + missing speed steps preserves previous stored and displayed state
         const QString missingSpeedsPath = dir.filePath( "sp_8deg_no_speedstep.xml" );
         QFile         missingFile( missingSpeedsPath );
         QVERIFY( missingFile.open( QIODevice::WriteOnly | QIODevice::Text ) );
         missingFile.write( "<!DOCTYPE US_SimParams>\n"
                            "<SimParams version=\"1.0\">\n"
                            "  <params simpoints=\"444\" angle=\"8\" bandform=\"0\" />\n"
                            "</SimParams>\n" );
         missingFile.close();

         QStringList messages = triggerGuiLoad( *dialog, missingSpeedsPath );
         QCOMPARE( messages.size(), 1 );
         QVERIFY( messages.first().contains( "Could not read" ) );
         QCOMPARE( params.cp_angle, 3.2 );
         QCOMPARE( angleCnt->value(), 3.2 );
         QVERIFY( params.band_forming );
         QCOMPARE( params.band_volume, 0.014 );
         QCOMPARE( lamellaCnt->value(), 14.0 );
         QCOMPARE( params.simpoints, 222 );

         // 2. 60 deg (> 45 deg) rejects load and keeps stored/displayed angles equal
         const QString           tooLargePath = dir.filePath( "sp_60deg.xml" );
         US_SimulationParameters tooLarge;
         tooLarge.cp_angle = 60.0;
         QCOMPARE( tooLarge.save_simparms( tooLargePath ), 0 );

         messages = triggerGuiLoad( *dialog, tooLargePath );
         QCOMPARE( messages.size(), 1 );
         QVERIFY( messages.first().contains( "cell angle", Qt::CaseInsensitive ) );
         QVERIFY( messages.first().contains( "[0.0, 45.0]" ) );
         QCOMPARE( params.cp_angle, 3.2 );
         QCOMPARE( angleCnt->value(), 3.2 );

         // 2b. NaN and negative angles reject load and leave stored/displayed angles unchanged
         const QString           templatePath = dir.filePath( "sp_template.xml" );
         US_SimulationParameters templateParams;
         templateParams.cp_angle = 2.5;
         QCOMPARE( templateParams.save_simparms( templatePath ), 0 );

         QFile templateFile( templatePath );
         QVERIFY( templateFile.open( QIODevice::ReadOnly | QIODevice::Text ) );
         const QByteArray templateXml = templateFile.readAll();
         templateFile.close();
         QVERIFY( templateXml.contains( "angle=\"2.5\"" ) );

         for ( const QByteArray& badAngle : { QByteArray( "nan" ), QByteArray( "-1.5" ) } )
         {
            const QString badAnglePath = dir.filePath( QString( "sp_angle_%1.xml" ).arg( QString::fromLatin1( badAngle ) ) );
            QFile         badAngleFile( badAnglePath );
            QVERIFY( badAngleFile.open( QIODevice::WriteOnly | QIODevice::Text ) );
            QByteArray badXml = templateXml;
            badXml.replace( "angle=\"2.5\"", "angle=\"" + badAngle + "\"" );
            badAngleFile.write( badXml );
            badAngleFile.close();

            messages = triggerGuiLoad( *dialog, badAnglePath );
            QCOMPARE( messages.size(), 1 );
            QVERIFY( messages.first().contains( "cell angle", Qt::CaseInsensitive ) );
            QVERIFY( messages.first().contains( "[0.0, 45.0]" ) );
            QCOMPARE( params.cp_angle, 3.2 );
            QCOMPARE( angleCnt->value(), 3.2 );
         }

         // 3. 0 deg succeeds with matching stored/displayed angles
         const QString           zeroPath = dir.filePath( "sp_0deg.xml" );
         US_SimulationParameters zeroSaved;
         zeroSaved.cp_angle = 0.0;
         QCOMPARE( zeroSaved.save_simparms( zeroPath ), 0 );

         messages = triggerGuiLoad( *dialog, zeroPath );
         QCOMPARE( messages, QStringList() );
         QCOMPARE( params.cp_angle, 0.0 );
         QCOMPARE( angleCnt->value(), 0.0 );

         // 4. Valid 4.5 deg succeeds with matching stored/displayed angles
         const QString           validPath = dir.filePath( "sp_4p5deg.xml" );
         US_SimulationParameters validSaved;
         validSaved.cp_angle = 4.5;
         QCOMPARE( validSaved.save_simparms( validPath ), 0 );

         messages = triggerGuiLoad( *dialog, validPath );
         QCOMPARE( messages, QStringList() );
         QCOMPARE( params.cp_angle, 4.5 );
         QCOMPARE( angleCnt->value(), 4.5 );
      }

      void cancelEscapeClosePreserveAllNonDefaultFields()
      {
         QTemporaryDir dir;
         QVERIFY( dir.isValid() );

         const QString           otherProfilePath = dir.filePath( "sp_other_profile.xml" );
         US_SimulationParameters otherProfile;
         otherProfile.cp_angle                 = 7.5;
         otherProfile.band_forming             = false;
         otherProfile.band_volume              = 0.0;
         otherProfile.bottom_position          = 7.35;
         otherProfile.lrnoise                  = 1.25;
         otherProfile.temperature              = 14.0;
         otherProfile.meshType                 = US_SimulationParameters::MOVING_HAT;
         otherProfile.gridType                 = US_SimulationParameters::MOVING;
         otherProfile.cp_sector                = 1;
         otherProfile.cp_pathlen               = 0.6;
         otherProfile.cp_width                 = 0.4;
         otherProfile.speed_step[0].time_first = 999;
         otherProfile.speed_step[0].time_last  = 8888;
         otherProfile.speed_step[0].w2t_first  = 5.5e8;
         otherProfile.speed_step[0].w2t_last   = 2.2e10;
         QCOMPARE( otherProfile.save_simparms( otherProfilePath ), 0 );

         enum class DismissMode
         {
            Cancel,
            Escape,
            Close
         };
         enum class EditMode
         {
            NoEdits,
            EditAngleAndVolume,
            LoadProfile
         };

         for ( const DismissMode dismissMode : { DismissMode::Cancel, DismissMode::Escape, DismissMode::Close } )
         {
            for ( const EditMode editMode : { EditMode::NoEdits, EditMode::EditAngleAndVolume, EditMode::LoadProfile } )
            {
               US_SimulationParameters params;
               params.cp_angle                 = 3.0;
               params.band_forming             = true;
               params.band_volume              = 0.012;
               params.bottom_position          = 7.15;
               params.lrnoise                  = 0.5;
               params.temperature              = 25.0;
               params.meshType                 = US_SimulationParameters::CLAVERIE;
               params.gridType                 = US_SimulationParameters::FIXED;
               params.cp_sector                = 2;
               params.cp_pathlen               = 0.9;
               params.cp_width                 = 0.25;
               params.speed_step[0].time_first = 123;
               params.speed_step[0].time_last  = 4567;
               params.speed_step[0].w2t_first  = 1.25e8;
               params.speed_step[0].w2t_last   = 9.75e9;

               std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
               dialog->setAttribute( Qt::WA_DeleteOnClose, false );
               dialog->show();
               QApplication::processEvents();

               QwtCounter*   angleCnt    = findCounterByLabel( *dialog, "Cell Angle (deg)" );
               QwtCounter*   lamellaCnt  = findCounterByLabel( *dialog, "Band loading volume" );
               QRadioButton* standardBtn = findRadioButton( *dialog, "Standard Centerpiece" );
               QRadioButton* bandBtn     = findRadioButton( *dialog, "Band-forming Centerpiece" );
               QPushButton*  cancelBtn   = findButton( *dialog, "Cancel" );
               US3_QVERIFY( angleCnt != nullptr );
               US3_QVERIFY( lamellaCnt != nullptr );
               US3_QVERIFY( standardBtn != nullptr );
               US3_QVERIFY( bandBtn != nullptr );
               US3_QVERIFY( cancelBtn != nullptr );

               if ( editMode == EditMode::EditAngleAndVolume )
               {
                  angleCnt->setValue( 10.5 );
                  lamellaCnt->setValue( 18.0 );
                  QCOMPARE( params.cp_angle, 10.5 );
                  QCOMPARE( params.band_volume, 0.018 );
               }
               else if ( editMode == EditMode::LoadProfile )
               {
                  const QStringList messages = triggerGuiLoad( *dialog, otherProfilePath );
                  QCOMPARE( messages, QStringList() );
                  QCOMPARE( params.cp_angle, 7.5 );
                  QCOMPARE( params.temperature, 14.0 );
                  QCOMPARE( params.meshType, US_SimulationParameters::MOVING_HAT );
                  QCOMPARE( params.lrnoise, 1.25 );
                  QVERIFY( !params.band_forming );
               }

               if ( dismissMode == DismissMode::Cancel )
               {
                  cancelBtn->click();
               }
               else if ( dismissMode == DismissMode::Escape )
               {
                  QTest::keyClick( dialog.get(), Qt::Key_Escape );
               }
               else
               {
                  QVERIFY( dialog->close() );
               }

               QCOMPARE( dialog->result(), QDialog::Rejected );
               QCOMPARE( params.bottom_position, 7.15 );
               QCOMPARE( params.lrnoise, 0.5 );
               QCOMPARE( params.temperature, 25.0 );
               QCOMPARE( params.meshType, US_SimulationParameters::CLAVERIE );
               QCOMPARE( params.gridType, US_SimulationParameters::FIXED );
               QCOMPARE( params.cp_sector, 2 );
               QCOMPARE( params.cp_pathlen, 0.9 );
               QCOMPARE( params.cp_width, 0.25 );
               QCOMPARE( params.speed_step[0].time_first, 123 );
               QCOMPARE( params.speed_step[0].time_last, 4567 );
               QCOMPARE( params.speed_step[0].w2t_first, 1.25e8 );
               QCOMPARE( params.speed_step[0].w2t_last, 9.75e9 );
               QCOMPARE( params.cp_angle, 3.0 );
               QCOMPARE( angleCnt->value(), 3.0 );
               QVERIFY( params.band_forming );
               QVERIFY( bandBtn->isChecked() );
               QVERIFY( !standardBtn->isChecked() );
               QCOMPARE( params.band_volume, 0.012 );
               QCOMPARE( lamellaCnt->value(), 12.0 );
               QVERIFY( lamellaCnt->isEnabled() );
            }
         }
      }

      void loadParamsRefusesInvalidCellAngle_data()
      {
         QTest::addColumn<QByteArray>( "angle" );
         QTest::newRow( "60 deg" ) << QByteArray( "60" );
         QTest::newRow( "-1.5 deg" ) << QByteArray( "-1.5" );
         QTest::newRow( "nan" ) << QByteArray( "nan" );
         QTest::newRow( "inf" ) << QByteArray( "inf" );
      }

      void loadParamsRefusesInvalidCellAngle()
      {
         QFETCH( QByteArray, angle );

         QTemporaryDir dir;
         QVERIFY( dir.isValid() );
         const QString path = dir.filePath( "sp_bad_angle.xml" );
         QVERIFY( writeEditedProfile( path, "angle=\"6.5\"", "angle=\"" + angle + "\"" ) );

         US_SimulationParameters params;
         params.cp_angle     = 2.0;
         params.band_forming = true;
         params.band_volume  = 0.014;
         params.simpoints    = 222;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QTest::ignoreMessage( QtWarningMsg, QRegularExpression( "cell angle" ) );
         QVERIFY( !dialog->load_params( path, params ) );
         QCOMPARE( params.cp_angle, 2.0 );
         QCOMPARE( params.band_volume, 0.014 );
         QCOMPARE( params.simpoints, 222 );

         // reject() and close() restore the backup, which must not hold the refused profile either
         dialog->reject();
         QCOMPARE( params.cp_angle, 2.0 );
         QCOMPARE( params.simpoints, 222 );

         dialog->show();
         QApplication::processEvents();
         QVERIFY( dialog->close() );
         QCOMPARE( params.cp_angle, 2.0 );
         QVERIFY( params.band_forming );
         QCOMPARE( params.band_volume, 0.014 );
         QCOMPARE( params.simpoints, 222 );
      }

      void loadersRefuseBandVolumeOutOfRange_data()
      {
         QTest::addColumn<QByteArray>( "attribute" );
         QTest::newRow( "30 uL" ) << QByteArray( "bandvolume=\"0.030\"" );
         QTest::newRow( "0.5 uL" ) << QByteArray( "bandvolume=\"0.0005\"" );
         QTest::newRow( "zero" ) << QByteArray( "bandvolume=\"0.0\"" );
         QTest::newRow( "negative" ) << QByteArray( "bandvolume=\"-0.005\"" );
         QTest::newRow( "nan" ) << QByteArray( "bandvolume=\"nan\"" );
         QTest::newRow( "inf" ) << QByteArray( "bandvolume=\"inf\"" );
         QTest::newRow( "missing" ) << QByteArray( "" );
      }

      void loadersRefuseBandVolumeOutOfRange()
      {
         QFETCH( QByteArray, attribute );

         QTemporaryDir dir;
         QVERIFY( dir.isValid() );
         const QString path = dir.filePath( "sp_bad_volume.xml" );
         QVERIFY( writeEditedProfile( path, "bandvolume=\"0.012\"", attribute ) );

         US_SimulationParameters params;
         params.cp_angle     = 3.2;
         params.band_forming = true;
         params.band_volume  = 0.014;
         params.simpoints    = 222;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QwtCounter*   angleCnt   = findCounterByLabel( *dialog, "Cell Angle (deg)" );
         QwtCounter*   lamellaCnt = findCounterByLabel( *dialog, "Band loading volume" );
         QRadioButton* bandBtn    = findRadioButton( *dialog, "Band-forming Centerpiece" );
         US3_QVERIFY( angleCnt != nullptr );
         US3_QVERIFY( lamellaCnt != nullptr );
         US3_QVERIFY( bandBtn != nullptr );

         const QStringList messages = triggerGuiLoad( *dialog, path );
         QCOMPARE( messages.size(), 1 );
         QVERIFY( messages.first().contains( "band-loading volume" ) );
         QVERIFY( messages.first().contains( "[0.001, 0.020] mL" ) );
         QCOMPARE( params.cp_angle, 3.2 );
         QCOMPARE( params.band_volume, 0.014 );
         QCOMPARE( params.simpoints, 222 );
         QCOMPARE( angleCnt->value(), 3.2 );
         QCOMPARE( lamellaCnt->value(), 14.0 );
         QVERIFY( bandBtn->isChecked() );

         QTest::ignoreMessage( QtWarningMsg, QRegularExpression( "band-loading volume" ) );
         QVERIFY( !dialog->load_params( path, params ) );
         dialog->reject();
         QCOMPARE( params.cp_angle, 3.2 );
         QVERIFY( params.band_forming );
         QCOMPARE( params.band_volume, 0.014 );
         QCOMPARE( params.simpoints, 222 );
         QCOMPARE( lamellaCnt->value(), 14.0 );
      }

      void loadersAcceptBandVolumeBounds_data()
      {
         QTest::addColumn<QByteArray>( "text" );
         QTest::addColumn<double>( "volume" );
         QTest::addColumn<double>( "microliters" );
         QTest::newRow( "1 uL" ) << QByteArray( "0.001" ) << 0.001 << 1.0;
         QTest::newRow( "20 uL" ) << QByteArray( "0.020" ) << 0.020 << 20.0;
      }

      void loadersAcceptBandVolumeBounds()
      {
         QFETCH( QByteArray, text );
         QFETCH( double, volume );
         QFETCH( double, microliters );

         QTemporaryDir dir;
         QVERIFY( dir.isValid() );
         const QString path = dir.filePath( "sp_bound_volume.xml" );
         QVERIFY( writeEditedProfile( path, "bandvolume=\"0.012\"", "bandvolume=\"" + text + "\"" ) );

         US_SimulationParameters          automated;
         std::unique_ptr<US_SimParamsGui> automatedDialog( new US_SimParamsGui( automated ) );
         automatedDialog->setAttribute( Qt::WA_DeleteOnClose, false );
         QVERIFY( automatedDialog->load_params( path, automated ) );
         QVERIFY( automated.band_forming );
         QCOMPARE( automated.band_volume, volume );
         QCOMPARE( automated.simpoints, 444 );

         US_SimulationParameters          params;
         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );
         QwtCounter* lamellaCnt = findCounterByLabel( *dialog, "Band loading volume" );
         US3_QVERIFY( lamellaCnt != nullptr );

         QCOMPARE( triggerGuiLoad( *dialog, path ), QStringList() );
         QVERIFY( params.band_forming );
         QCOMPARE( params.band_volume, volume );
         QCOMPARE( lamellaCnt->value(), microliters );
         QVERIFY( lamellaCnt->isEnabled() );
      }

      void loadersAcceptStandardProfileWithoutBandVolume()
      {
         QTemporaryDir dir;
         QVERIFY( dir.isValid() );
         const QString path = dir.filePath( "sp_standard.xml" );
         QVERIFY( writeStandardProfile( path ) );

         US_SimulationParameters          automated;
         std::unique_ptr<US_SimParamsGui> automatedDialog( new US_SimParamsGui( automated ) );
         automatedDialog->setAttribute( Qt::WA_DeleteOnClose, false );
         QVERIFY( automatedDialog->load_params( path, automated ) );
         QVERIFY( !automated.band_forming );
         QCOMPARE( automated.band_volume, 0.0 );
         QCOMPARE( automated.simpoints, 444 );

         US_SimulationParameters params;
         params.band_forming = true;
         params.band_volume  = 0.014;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );
         QwtCounter*   lamellaCnt  = findCounterByLabel( *dialog, "Band loading volume" );
         QRadioButton* standardBtn = findRadioButton( *dialog, "Standard Centerpiece" );
         QLineEdit*    statusEdit  = findStatusLineEdit( *dialog );
         US3_QVERIFY( lamellaCnt != nullptr );
         US3_QVERIFY( standardBtn != nullptr );
         US3_QVERIFY( statusEdit != nullptr );

         // Loading sets the radio buttons without running their slot, so nothing counts as an edit
         QStringList statuses;
         QObject::connect( statusEdit, &QLineEdit::textChanged, statusEdit, [&]( const QString& status ) { statuses << status; } );

         QCOMPARE( triggerGuiLoad( *dialog, path ), QStringList() );
         QVERIFY( !params.band_forming );
         QCOMPARE( params.band_volume, 0.0 );
         QVERIFY( standardBtn->isChecked() );
         QCOMPARE( lamellaCnt->value(), 15.0 );
         QVERIFY( !lamellaCnt->isEnabled() );
         QVERIFY( !statuses.contains( "Settings have been modified." ) );
      }

      void bandFormingAfterStandardLoadStoresDisplayedVolume_data()
      {
         QTest::addColumn<bool>( "automated" );
         QTest::newRow( "load_params" ) << true;
         QTest::newRow( "Load Profile" ) << false;
      }

      void bandFormingAfterStandardLoadStoresDisplayedVolume()
      {
         QFETCH( bool, automated );

         QTemporaryDir dir;
         QVERIFY( dir.isValid() );
         const QString path = dir.filePath( "sp_standard.xml" );
         QVERIFY( writeStandardProfile( path ) );

         US_SimulationParameters params;
         if ( automated )
         {
            std::unique_ptr<US_SimParamsGui> loader( new US_SimParamsGui( params ) );
            loader->setAttribute( Qt::WA_DeleteOnClose, false );
            QVERIFY( loader->load_params( path, params ) );
            loader->close();
            QCOMPARE( params.band_volume, 0.0 );
         }

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );
         if ( !automated )
         {
            QCOMPARE( triggerGuiLoad( *dialog, path ), QStringList() );
            QCOMPARE( params.band_volume, 0.0 );
         }

         QwtCounter*   lamellaCnt = findCounterByLabel( *dialog, "Band loading volume" );
         QRadioButton* bandBtn    = findRadioButton( *dialog, "Band-forming Centerpiece" );
         QPushButton*  acceptBtn  = findButton( *dialog, "Accept" );
         US3_QVERIFY( lamellaCnt != nullptr );
         US3_QVERIFY( bandBtn != nullptr );
         US3_QVERIFY( acceptBtn != nullptr );

         bandBtn->setChecked( true );
         acceptBtn->click();

         QCOMPARE( dialog->result(), QDialog::Accepted );
         QVERIFY( params.band_forming );
         QCOMPARE( lamellaCnt->value(), 15.0 );
         QCOMPARE( params.band_volume * 1000.0, lamellaCnt->value() );
      }

      void centerpieceSwitchingKeepsBandVolume()
      {
         US_SimulationParameters params;
         params.band_forming = true;
         params.band_volume  = 0.012;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QwtCounter*   lamellaCnt  = findCounterByLabel( *dialog, "Band loading volume" );
         QRadioButton* standardBtn = findRadioButton( *dialog, "Standard Centerpiece" );
         QRadioButton* bandBtn     = findRadioButton( *dialog, "Band-forming Centerpiece" );
         US3_QVERIFY( lamellaCnt != nullptr );
         US3_QVERIFY( standardBtn != nullptr );
         US3_QVERIFY( bandBtn != nullptr );

         standardBtn->setChecked( true );
         bandBtn->setChecked( true );
         QVERIFY( params.band_forming );
         QCOMPARE( params.band_volume, 0.012 );
         QCOMPARE( lamellaCnt->value(), 12.0 );
         QVERIFY( lamellaCnt->isEnabled() );
      }

      void cancelAfterSelectingBandFormingRestoresStandard()
      {
         US_SimulationParameters params;
         params.band_forming = false;
         params.band_volume  = 0.0;

         std::unique_ptr<US_SimParamsGui> dialog( new US_SimParamsGui( params ) );
         dialog->setAttribute( Qt::WA_DeleteOnClose, false );

         QwtCounter*   lamellaCnt = findCounterByLabel( *dialog, "Band loading volume" );
         QRadioButton* bandBtn    = findRadioButton( *dialog, "Band-forming Centerpiece" );
         QPushButton*  cancelBtn  = findButton( *dialog, "Cancel" );
         US3_QVERIFY( lamellaCnt != nullptr );
         US3_QVERIFY( bandBtn != nullptr );
         US3_QVERIFY( cancelBtn != nullptr );

         bandBtn->setChecked( true );
         QCOMPARE( params.band_volume, 0.015 );

         cancelBtn->click();
         QCOMPARE( dialog->result(), QDialog::Rejected );
         QVERIFY( !params.band_forming );
         QCOMPARE( params.band_volume, 0.0 );
         QCOMPARE( lamellaCnt->value(), 15.0 );
         QVERIFY( !lamellaCnt->isEnabled() );
      }
};

US3_GUI_TEST_MAIN( US_SimParamsGuiTest )

#include "test_us_sim_params_gui.moc"
