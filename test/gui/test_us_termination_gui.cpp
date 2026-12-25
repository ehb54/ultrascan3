//! \file test_us_termination_gui.cpp
// A termination request, as the launcher sends when it closes, closes an
// UltraScan window the way the person would, and a window that refuses, such
// as one whose save was cancelled, stays open.
#include <QCloseEvent>
#include <csignal>

#include "us3_gui_test_main.h"
#include "us_termination.h"
#include "us_widgets.h"

namespace
{
class Refusing : public US_Widgets
{
   public:
      Refusing() : US_Widgets( false )
      {
      }
      int asked = 0;

   protected:
      void closeEvent( QCloseEvent* e ) override
      {
         asked++;
         e->ignore();
      }
};
} // namespace

class US_TerminationTest : public QObject
{
      Q_OBJECT

   private slots:
      void initTestCase()
      {
         QGuiApplication::setQuitOnLastWindowClosed( false );
      }

      void aWindowInstallsTheHandling()
      {
#ifdef Q_OS_WIN
         QSKIP( "QProcess::terminate closes windows on Windows" );
#else
         US_Widgets window( false );
         QVERIFY( US_Termination::installed() );
#endif
      }

      void aTerminationRequestClosesTheWindows()
      {
#ifdef Q_OS_WIN
         QSKIP( "QProcess::terminate closes windows on Windows" );
#else
         US_Widgets window( false );
         window.show();
         QVERIFY( QTest::qWaitForWindowExposed( &window ) || window.isVisible() );
         std::raise( SIGTERM );
         QTRY_VERIFY( !window.isVisible() );
#endif
      }

      void aWindowThatRefusesStaysOpen()
      {
#ifdef Q_OS_WIN
         QSKIP( "QProcess::terminate closes windows on Windows" );
#else
         Refusing window;
         window.show();
         std::raise( SIGTERM );
         QTRY_COMPARE( window.asked, 1 );
         QVERIFY( window.isVisible() );
#endif
      }
};

US3_GUI_TEST_MAIN( US_TerminationTest )

#include "test_us_termination_gui.moc"
