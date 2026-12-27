//! \file us_termination.cpp
#include "us_termination.h"

#include <QApplication>
#include <QWidget>
#include <atomic>

#include "us_notify.h"

#ifdef Q_OS_UNIX
#include <QSocketNotifier>
#include <csignal>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace
{
std::atomic<bool> active{ false };

#ifdef Q_OS_UNIX
int  wake[2] = { -1, -1 };

// Only a write is safe in a signal handler; the event loop does the rest.
void requested( int )
{
   const char byte    = 1;
   const auto ignored = ::write( wake[0], &byte, 1 );
   (void) ignored;
}
#endif
} // namespace

void US_Termination::install()
{
#ifdef Q_OS_UNIX
   // A run without windows has nothing to save and ends at once, as before.
   if ( active.load() || qobject_cast<QApplication*>( QCoreApplication::instance() ) == nullptr ||
        qApp->property( US_Notify::HeadlessProperty ).toBool() )
   {
      return;
   }
   if ( ::socketpair( AF_UNIX, SOCK_STREAM, 0, wake ) != 0 )
   {
      return;
   }
   auto* notifier = new QSocketNotifier( wake[1], QSocketNotifier::Read, qApp );
   QObject::connect( notifier,
                     &QSocketNotifier::activated,
                     qApp,
                     []()
                     {
                        char       byte;
                        const auto ignored = ::read( wake[1], &byte, 1 );
                        (void) ignored;
                        bool shown = false;
                        for ( const QWidget* window : QApplication::topLevelWidgets() )
                        {
                           shown = shown || window->isVisible();
                        }
                        if ( !shown )
                        {
                           // No window can close: end as the request asks.
                           std::signal( SIGTERM, SIG_DFL );
                           std::raise( SIGTERM );
                           return;
                        }
                        // Each window may ask to save; the program ends when
                        // the last one has closed.
                        QApplication::closeAllWindows();
                     } );

   struct sigaction action
   {
   };
   action.sa_handler = requested;
   sigemptyset( &action.sa_mask );
   action.sa_flags = SA_RESTART;
   if ( sigaction( SIGTERM, &action, nullptr ) == 0 )
   {
      active = true;
   }
#endif
}

bool US_Termination::installed()
{
   return active.load();
}
