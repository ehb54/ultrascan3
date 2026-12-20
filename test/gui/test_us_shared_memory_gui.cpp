//! \file test_us_shared_memory_gui.cpp
//! Solution Management's Buffer and Analyte pickers, opened from Enter New
//! Solution, with only the attachment slots a stock macOS gives a process:
//! the windows open on the first click and the process attaches the shared
//! record at most once, and only when it positions windows.
#include "us3_gui_test_main.h"
#include "us3_shared_memory_gui_test.h"

#include <QPushButton>
#include <QTabWidget>

#include "us_session.h"
#include "us_solution_gui.h"

using namespace US3SharedMemoryTest;

class US_SharedMemoryGuiTest : public QObject
{
      Q_OBJECT

   private:
      std::unique_ptr<RecordUnderTest> record;

      //! Open Select Buffer and Add Analyte from Enter New Solution, cycles times each.
      void                             openPickers( int cycles )
      {
         US_SolutionGui solutions( 1, 1, false, US_Disk_DB_Controls::Disk, US_Solution(), false );
         solutions.show();
         auto* tabs = solutions.findChild<QTabWidget*>();
         QVERIFY( tabs != nullptr );
         tabs->setCurrentIndex( 1 );
         QCOMPARE( tabs->tabText( 1 ), QString( "Enter New Solution" ) );

         QPushButton* buffer  = nullptr;
         QPushButton* analyte = nullptr;
         for ( QPushButton* button : tabs->widget( 1 )->findChildren<QPushButton*>() )
         {
            if ( button->text() == "Select Buffer" )
            {
               buffer = button;
            }
            else if ( button->text() == "Add Analyte" )
            {
               analyte = button;
            }
         }
         QVERIFY( buffer != nullptr && buffer->isEnabled() );
         QVERIFY( analyte != nullptr && analyte->isEnabled() );

         int buffers  = 0;
         int analytes = 0;
         for ( int cycle = 1; cycle <= cycles; cycle++ )
         {
            closeWhenShown( "US_BufferGui", buffers );
            buffer->click();
            QCOMPARE( buffers, cycle );
            closeWhenShown( "US_AnalyteGui", analytes );
            analyte->click();
            QCOMPARE( analytes, cycle );
         }
      }

   private slots:
      void initTestCase()
      {
         US_Settings::set_default_data_location( 2 );
         for ( const QString& folder : QStringList{ "/buffers", "/analytes", "/solutions" } )
         {
            QVERIFY( QDir().mkpath( US_Settings::dataDir() + folder ) );
         }
         record.reset( new RecordUnderTest );
         qInfo().noquote() << "Constrained process:" << record->conditions();
         QVERIFY2( record->constrained(), qPrintable( record->conditions() ) );
      }

      void cleanupTestCase()
      {
         setAutoPositioning( false );
         record.reset();
      }

      // The default: the system places windows, and nothing needs the record.
      void withoutPositioningNothingAttaches()
      {
         setAutoPositioning( false );
         openPickers( 3 );
         QCOMPARE( record->segment->calls.loadRelaxed(), 0 );
#ifndef Q_OS_WIN
         QCOMPARE( record->attachments(), -1 );
#endif
      }

      void withPositioningOneAttachmentServesEveryWindow()
      {
         setAutoPositioning( true );
         openPickers( 3 );
         // The session reads its cache from the same attachment.
         QVERIFY( !US_Session::instance().isUnlocked() );
         QVERIFY( US_Session::instance().storageError().isEmpty() );

         QCOMPARE( record->segment->failures.loadRelaxed(), 0 );
         QCOMPARE( record->segment->successes.loadRelaxed(), 1 );
#ifndef Q_OS_WIN
         QCOMPARE( record->attachments(), 1 );
#endif
      }
};

US3_GUI_TEST_MAIN( US_SharedMemoryGuiTest )
#include "test_us_shared_memory_gui.moc"
