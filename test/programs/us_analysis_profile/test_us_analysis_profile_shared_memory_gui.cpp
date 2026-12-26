//! \file test_us_analysis_profile_shared_memory_gui.cpp
//! The Analysis Profile's General Report Settings, Global Parameters for
//! Combined Plots and Excluded Scans Ranges windows, opened and closed again
//! and again on a multi-channel protocol, with only the attachment slots a
//! stock macOS gives a process. These windows are not deleted on close; they
//! must not hold the shared record.
#include "us3_gui_test_main.h"
#include "us3_shared_memory_gui_test.h"
#include "us_analysis_profile.h"

#include <QPushButton>

using namespace US3SharedMemoryTest;

namespace
{
US_RunProtocol make_protocol()
{
   US_RunProtocol protocol;
   protocol.protoname         = "Shared memory";
   protocol.protoGUID         = "13360000-0000-0000-0000-000000000002";
   protocol.rpAprof.aprofname = protocol.protoname;
   protocol.rpSolut.chsols.clear();
   protocol.rpOptic.chopts.clear();
   protocol.rpRange.chrngs.clear();
   for ( const QString& channel : QStringList{ "1 / A", "1 / B", "2 / A", "2 / B" } )
   {
      US_RunProtocol::RunProtoSolutions::ChanSolu solution;
      solution.channel  = channel;
      solution.solution = "Sample";
      protocol.rpSolut.chsols << solution;

      US_RunProtocol::RunProtoOptics::OpticSys optics;
      optics.channel = channel;
      optics.scan1   = "UV/visible";
      protocol.rpOptic.chopts << optics;

      US_RunProtocol::RunProtoRanges::Ranges range;
      range.channel = channel;
      range.wvlens  = { 280.0 };
      protocol.rpRange.chrngs << range;
   }
   return protocol;
}

QPushButton* button( QWidget* window, const QString& text )
{
   for ( QPushButton* candidate : window->findChildren<QPushButton*>() )
   {
      if ( candidate->text() == text )
      {
         return candidate;
      }
   }
   return nullptr;
}
} // namespace

class US_AnalysisProfileSharedMemoryTest : public QObject
{
      Q_OBJECT

   private:
      std::unique_ptr<RecordUnderTest> record;

      //! Open and close each of the three windows cycles times.
      void                             openDialogs( int cycles )
      {
         US_RunProtocol        protocol = make_protocol();
         US_AnalysisProfileGui window;
         window.currProf.aprofname = protocol.protoname;
         window.inherit_protocol( &protocol );
         window.show();

         const QList<QPair<QString, const char*>> dialogs = { { "General Report Settings", "US_ReportGenGui" },
                                                              { "Global Parameters for \nCombined Plots", "US_CombPlotsGui" },
                                                              { "Excluded Scans Ranges", "US_ScanExclGui" } };
         for ( const auto& dialog : dialogs )
         {
            QPushButton* opener = button( &window, dialog.first );
            QVERIFY2( opener != nullptr, qPrintable( dialog.first ) );
            int closed = 0;
            for ( int cycle = 1; cycle <= cycles; cycle++ )
            {
               closeWhenShown( dialog.second, closed );
               opener->click();
               QTRY_COMPARE_WITH_TIMEOUT( closed, cycle, 20000 );
            }
         }
      }

   private slots:
      void initTestCase()
      {
         US_Settings::set_default_data_location( 2 );
         QVERIFY( QDir().mkpath( US_Settings::dataDir() + "/projects" ) );
         record.reset( new RecordUnderTest );
         qInfo().noquote() << "Constrained process:" << record->conditions();
         QVERIFY2( record->constrained(), qPrintable( record->conditions() ) );
      }

      void cleanupTestCase()
      {
         setAutoPositioning( false );
         record.reset();
      }

      void withoutPositioningNothingAttaches()
      {
         setAutoPositioning( false );
         openDialogs( 5 );
         QCOMPARE( record->segment->calls.loadRelaxed(), 0 );
#ifndef Q_OS_WIN
         QCOMPARE( record->attachments(), -1 );
#endif
      }

      void withPositioningOneAttachmentServesEveryWindow()
      {
         setAutoPositioning( true );
         openDialogs( 5 );
         QCOMPARE( record->segment->failures.loadRelaxed(), 0 );
         QCOMPARE( record->segment->successes.loadRelaxed(), 1 );
#ifndef Q_OS_WIN
         QCOMPARE( record->attachments(), 1 );
#endif
      }
};

US3_GUI_TEST_MAIN( US_AnalysisProfileSharedMemoryTest )
#include "test_us_analysis_profile_shared_memory_gui.moc"
