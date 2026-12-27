//! \file us3_window_child.cpp
// A stand-in program for tests that close or terminate a child process.
// US3_TEST_CHILD_MODE selects what it is:
//   window    an UltraScan window, the default
//   refuse    an UltraScan window that refuses to close
//   plain     a window without UltraScan's termination handling
//   hidden    an UltraScan window that is never shown, working on the GUI thread
//   headless  the same, in a run marked headless
// In the folder US3_TEST_CHILD_DIR it writes <pid>.ready once set up,
// <pid>.closed after its windows have closed and <pid>.finished when a run
// without a window has done its work. It ends by itself after 30 seconds.
#include <QApplication>
#include <QCloseEvent>
#include <QElapsedTimer>
#include <QFile>
#include <QThread>
#include <QTimer>
#include <cstdlib>
#include <memory>

#include "us_notify.h"
#include "us_widgets.h"

namespace
{
class Refusing : public US_Widgets
{
   public:
      Refusing() : US_Widgets( false )
      {
      }

   protected:
      void closeEvent( QCloseEvent* e ) override
      {
         e->ignore();
      }
};

void mark( const char* what )
{
   const QString folder = qEnvironmentVariable( "US3_TEST_CHILD_DIR" );
   if ( folder.isEmpty() )
   {
      return;
   }
   QFile file( QStringLiteral( "%1/%2.%3" ).arg( folder ).arg( QCoreApplication::applicationPid() ).arg( what ) );
   file.open( QIODevice::WriteOnly );
}
} // namespace

int main( int argc, char** argv )
{
   if ( qEnvironmentVariableIsEmpty( "QT_QPA_PLATFORM" ) )
   {
      qputenv( "QT_QPA_PLATFORM", "offscreen" );
   }
   QApplication  app( argc, argv );
   const QString mode = qEnvironmentVariable( "US3_TEST_CHILD_MODE", "window" );
   QTimer::singleShot( 30000, &app, [] { std::_Exit( 4 ); } );

   if ( mode == "hidden" || mode == "headless" )
   {
      app.setProperty( US_Notify::HeadlessProperty, mode == "headless" );
      US_Widgets window( false );
      mark( "ready" );
      QElapsedTimer worked;
      worked.start();
      while ( worked.elapsed() < 5000 )
      {
         QCoreApplication::processEvents();
         QThread::msleep( 20 );
      }
      mark( "finished" );
      return 0;
   }

   std::unique_ptr<QWidget> window;
   if ( mode == "refuse" )
   {
      window.reset( new Refusing );
   }
   else if ( mode == "plain" )
   {
      window.reset( new QWidget );
   }
   else
   {
      window.reset( new US_Widgets( false ) );
   }
   window->show();
   mark( "ready" );
   const int result = app.exec();
   mark( "closed" );
   return result;
}
