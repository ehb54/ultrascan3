//! \file us3_shared_memory_gui_test.h
//! For GUI tests that count what production windows do with the shared
//! record: a private record in place of the person's, the slots a stock
//! macOS leaves a process, auto positioning on or off, and closing the
//! windows a click opens.
#ifndef US3_SHARED_MEMORY_GUI_TEST_H
#define US3_SHARED_MEMORY_GUI_TEST_H

#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>
#include <memory>

#include "us3_shared_memory_test.h"
#include "us_global.h"
#include "us_settings.h"

namespace US3SharedMemoryTest
{
//! \brief A private native record installed as the process's, counted, with
//! (macOS) only as many attachment slots free as a stock system allows.
class RecordUnderTest
{
   public:
      static constexpr int StockSlots = 8;

      RecordUnderTest() :
          name( privateName( "gui" ) ),
          segment( new CountingSegment( name, US_Global::RecordBytes ) ),
          installed( new US_GlobalOverride( segment ) ),
          reserved( new ReservedSlots( StockSlots ) )
      {
      }

      ~RecordUnderTest()
      {
         reserved.reset();
         installed.reset();
         removeSegment( name );
      }

      //! \brief How the run was constrained, for the test log.
      QString conditions() const
      {
#ifdef Q_OS_MACOS
         return QString( "kern.sysv.shmseg %1, %2 slots held by the test, %3 left for the program" )
            .arg( reserved->limit )
            .arg( reserved->count() )
            .arg( reserved->limit - reserved->count() );
#else
         return QString( "no per-process attachment limit on this platform" );
#endif
      }

      //! \brief Whether the slots left free are the stock number (always true off macOS).
      bool constrained() const
      {
#ifdef Q_OS_MACOS
         return reserved->limit > 0 && reserved->limit - reserved->count() == StockSlots;
#else
         return true;
#endif
      }

      //! \brief The kernel's attachments to the record, or -1 when it does not exist (-2 on Windows).
      int attachments() const
      {
#ifndef Q_OS_WIN
         return kernelAttachments( name );
#else
         return -2;
#endif
      }

      QString                            name;
      QSharedPointer<CountingSegment>    segment;
      std::unique_ptr<US_GlobalOverride> installed;
      std::unique_ptr<ReservedSlots>     reserved;
};

//! \brief Turn the auto_positioning debug option on or off for this process.
inline void setAutoPositioning( bool on )
{
   US_Settings::set_debug_text_session( on ? QStringList{ "auto_positioning=true" } : QStringList() );
}

//! \brief A visible top-level window of the class, or null.
inline QWidget* shownWindow( const char* class_name )
{
   for ( QWidget* widget : QApplication::topLevelWidgets() )
   {
      if ( widget->isVisible() && widget->inherits( class_name ) )
      {
         return widget;
      }
   }
   return nullptr;
}

//! \brief Close the next window of the class once it is shown, also when a
//! click is about to block in its exec(); counts it in closed.
inline void closeWhenShown( const char* class_name, int& closed )
{
   auto*         timer = new QTimer;
   QElapsedTimer waited;
   waited.start();
   timer->setInterval( 20 );
   QObject::connect( timer,
                     &QTimer::timeout,
                     [timer, class_name, &closed, waited]
                     {
                        QWidget* window = shownWindow( class_name );
                        if ( window == nullptr && waited.elapsed() < 20000 )
                        {
                           return;
                        }
                        if ( window != nullptr )
                        {
                           closed++;
                           if ( auto* dialog = qobject_cast<QDialog*>( window ) )
                           {
                              dialog->reject();
                           }
                           else
                           {
                              window->close();
                           }
                        }
                        timer->stop();
                        timer->deleteLater();
                     } );
   timer->start();
}
} // namespace US3SharedMemoryTest

#endif
