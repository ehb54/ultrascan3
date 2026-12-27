//! \file test_us_termination_gui.cpp
// A termination request, as the launcher sends when it closes, closes an
// UltraScan window the way the person would, and a window that refuses, such
// as one whose save was cancelled, stays open. A program with no window
// showing, such as a headless run, ends at once; those cases run a child.
#include <QCloseEvent>
#include <QDir>
#include <QProcess>
#include <QTemporaryDir>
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

      //! Run the stand-in program in a mode, ask it to terminate once it is set
      //! up, and tell how it ended.
      void terminated( const QByteArray& mode, QProcess::ExitStatus& status, QStringList& marks )
      {
         QTemporaryDir folder;
         QVERIFY( folder.isValid() );
         QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
         environment.insert( "US3_TEST_CHILD_MODE", mode );
         environment.insert( "US3_TEST_CHILD_DIR", folder.path() );
         QProcess child;
         child.setProcessEnvironment( environment );
         child.start( US3_WINDOW_CHILD_EXE, QStringList() );
         QVERIFY( child.waitForStarted() );
         QVERIFY( QTest::qWaitFor( [&] { return !QDir( folder.path() ).entryList( { "*.ready" } ).isEmpty(); }, 20000 ) );
         child.terminate();
         const bool ended = child.waitForFinished( 3000 );
         if ( !ended )
         {
            child.kill();
            child.waitForFinished();
         }
         QVERIFY2( ended, "the program ran on after the termination request" );
         status = child.exitStatus();
         marks.clear();
         const QStringList names = QDir( folder.path() ).entryList( QDir::Files );
         for ( const QString& name : names )
         {
            marks << name.section( '.', 1 );
         }
      }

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

      void aHeadlessRunEndsAtOnce()
      {
#ifdef Q_OS_WIN
         QSKIP( "QProcess::terminate closes windows on Windows" );
#else
         QProcess::ExitStatus status = QProcess::NormalExit;
         QStringList          marks;
         terminated( "headless", status, marks );
         if ( QTest::currentTestFailed() )
         {
            return;
         }
         QCOMPARE( status, QProcess::CrashExit );
         QCOMPARE( marks, QStringList{ "ready" } );
#endif
      }

      void aRunWithNoWindowShowingEndsAtOnce()
      {
#ifdef Q_OS_WIN
         QSKIP( "QProcess::terminate closes windows on Windows" );
#else
         QProcess::ExitStatus status = QProcess::NormalExit;
         QStringList          marks;
         terminated( "hidden", status, marks );
         if ( QTest::currentTestFailed() )
         {
            return;
         }
         QCOMPARE( status, QProcess::CrashExit );
         QCOMPARE( marks, QStringList{ "ready" } );
#endif
      }

      void aProgramWithAWindowClosesItAndEndsNormally()
      {
#ifdef Q_OS_WIN
         QSKIP( "QProcess::terminate closes windows on Windows" );
#else
         QProcess::ExitStatus status = QProcess::CrashExit;
         QStringList          marks;
         terminated( "window", status, marks );
         if ( QTest::currentTestFailed() )
         {
            return;
         }
         QCOMPARE( status, QProcess::NormalExit );
         QVERIFY2( marks.contains( "closed" ), qPrintable( marks.join( " " ) ) );
#endif
      }
};

US3_GUI_TEST_MAIN( US_TerminationTest )

#include "test_us_termination_gui.moc"
