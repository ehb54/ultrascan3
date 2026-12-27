//! \file test_us_win_close_gui.cpp
// Closing the launcher while programs it started are open: it asks, closes or
// stops them, waits for them to end and only then closes itself. The programs
// are copies of a small stand-in started through the launcher's own menu
// entry for us_edit.
#include "us3_gui_test_main.h"

#include <QAbstractButton>
#include <QDir>
#include <QMenuBar>
#include <QMessageBox>
#include <QPointer>
#include <QTimer>
#include <memory>

#ifdef Q_OS_UNIX
#include <csignal>
#endif

#include "us.h"
#include "us_session.h"
#include "us_settings.h"
#include "us_win_data.h"

class US_WinCloseTest : public QObject
{
      Q_OBJECT

      std::unique_ptr<QTemporaryDir>      marks;   //!< Where the stand-in programs report
      std::unique_ptr<US_SessionOverride> session; //!< Signing out stays in this process
      std::unique_ptr<US_Win>             win;
      QTimer                              timer;
      QPointer<QWidget>                   answered;
      QString                             press;             //!< The button to answer the launcher's question with
      QStringList                         shown;             //!< Text of each message box
      bool                                pressed   = false; //!< The question has been answered
      bool                                menus_off = false; //!< The menus were off while the launcher waited

      int                                 marked( const QString& what ) const
      {
         return QDir( marks->path() ).entryList( { "*." + what } ).size();
      }

      //! Start programs from the launcher's menu and wait until they are set up.
      bool start( int programs, const QByteArray& mode )
      {
         qputenv( "US3_TEST_CHILD_MODE", mode );
         for ( int i = 0; i < programs; i++ )
         {
            if ( !QMetaObject::invokeMethod( win.get(), "onIndexTriggered", Q_ARG( int, int( US_WinData::P_EDIT ) ) ) )
            {
               return false;
            }
         }
         return QTest::qWaitFor( [&] { return marked( "ready" ) == programs; }, 30000 );
      }

   private slots:
      void initTestCase()
      {
         // Without a database the launcher makes no request for notices.
         US_Settings::set_default_data_location( 2 );

         // Answer the launcher's question and close every other message.
         connect( &timer,
                  &QTimer::timeout,
                  this,
                  [this]
                  {
                     QWidget* modal = QApplication::activeModalWidget();
                     if ( modal == nullptr )
                     {
                        menus_off = menus_off || ( pressed && win && !win->menuBar()->isEnabled() );
                        return;
                     }
                     auto* box = qobject_cast<QMessageBox*>( modal );
                     if ( box == nullptr || modal == answered )
                     {
                        return;
                     }
                     answered = modal;
                     // macOS shows no title, so only the text is kept.
                     shown << box->text();
                     const auto buttons = box->buttons();
                     for ( QAbstractButton* button : buttons )
                     {
                        if ( button->text() == press )
                        {
                           pressed = true;
                           button->click();
                           return;
                        }
                     }
                     box->accept();
                  } );
         timer.start( 10 );
      }

      void init()
      {
         marks.reset( new QTemporaryDir );
         QVERIFY( marks->isValid() );
         qputenv( "US3_TEST_CHILD_DIR", QFile::encodeName( marks->path() ) );
         session.reset( new US_SessionOverride( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) ) );
         shown.clear();
         pressed   = false;
         menus_off = false;
         win.reset( new US_Win );
         win->show();
         // Messages from starting the launcher are not part of a case.
         shown.clear();
      }

      void cleanup()
      {
#ifdef Q_OS_UNIX
         // No stand-in outlives its case.
         const QStringList ready = QDir( marks->path() ).entryList( { "*.ready" } );
         for ( const QString& name : ready )
         {
            ::kill( pid_t( name.section( '.', 0, 0 ).toLongLong() ), SIGKILL );
         }
         QTest::qWait( 200 );
#endif
         win.reset();
         session.reset();
      }

      void closingWithOneProgramOpenClosesItAndThenTheLauncher()
      {
         QVERIFY( start( 1, "window" ) );
         press = "&Close all";
         QVERIFY( win->close() );
         QVERIFY2( shown.size() == 1, qPrintable( shown.join( " / " ) ) );
         QVERIFY2( shown.first().contains( "still open" ) && shown.first().contains( "us_edit" ), qPrintable( shown.first() ) );
         QTRY_COMPARE( marked( "closed" ), 1 );
      }

      void closingWithTwoProgramsOpenClosesBoth()
      {
         QVERIFY( start( 2, "window" ) );
         press = "&Close all";
         QVERIFY( win->close() );
         QVERIFY2( shown.size() == 1, qPrintable( shown.join( " / " ) ) );
         QTRY_COMPARE( marked( "closed" ), 2 );
      }

      void terminateStopsTwoProgramsWithoutACrashReport()
      {
         QVERIFY( start( 2, "refuse" ) );
         press = "&Terminate";
         QVERIFY( win->close() );
         QVERIFY2( shown.size() == 1, qPrintable( shown.join( " / " ) ) );
         QCOMPARE( marked( "closed" ), 0 );
      }

      void aProgramEndedByTheRequestIsNotReportedAsCrashed()
      {
#ifdef Q_OS_WIN
         QSKIP( "QProcess::terminate closes windows on Windows" );
#else
         QVERIFY( start( 1, "plain" ) );
         press = "&Close all";
         QVERIFY( win->close() );
         QVERIFY2( shown.size() == 1, qPrintable( shown.join( " / " ) ) );
#endif
      }

      void aProgramThatStaysOpenKeepsTheLauncherWithItsMenusOffMeanwhile()
      {
         QVERIFY( start( 1, "refuse" ) );
         press = "&Close all";
         QVERIFY( !win->close() );
         QVERIFY2( shown.size() == 2, qPrintable( shown.join( " / " ) ) );
         QVERIFY2( shown.last().contains( "You stay signed in" ) && shown.last().contains( "us_edit" ),
                   qPrintable( shown.last() ) );
         QVERIFY( menus_off );
         QVERIFY( win->menuBar()->isEnabled() );
         QVERIFY( win->isVisible() );

         press = "&Terminate";
         QVERIFY( win->close() );
      }

      void aProgramThatCrashesByItselfIsStillReported()
      {
#ifdef Q_OS_WIN
         QSKIP( "The crash is made with a signal" );
#else
         QVERIFY( start( 1, "window" ) );
         const QString ready = QDir( marks->path() ).entryList( { "*.ready" } ).value( 0 );
         ::kill( pid_t( ready.section( '.', 0, 0 ).toLongLong() ), SIGKILL );
         QTRY_COMPARE( shown.size(), 1 );
         QVERIFY2( shown.first().contains( "Process Crash" ), qPrintable( shown.first() ) );
         QVERIFY( win->close() );
         QCOMPARE( shown.size(), 1 );
#endif
      }
};

US3_GUI_TEST_MAIN( US_WinCloseTest )

#include "test_us_win_close_gui.moc"
