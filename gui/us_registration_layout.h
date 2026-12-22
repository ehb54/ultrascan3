//! \file us_registration_layout.h
#ifndef US_REGISTRATION_LAYOUT_H
#define US_REGISTRATION_LAYOUT_H
#include <QtWidgets>

namespace RegistrationLayout
{
// Reserve screen space for the window manager. Only the body scrolls.
inline void fit( QWidget* window, QScrollArea* scroll )
{
   const auto screen    = window->parentWidget() ? window->parentWidget()->window()->windowHandle() : nullptr;
   auto       available = ( screen && screen->screen() ? screen->screen() : QGuiApplication::primaryScreen() )->availableGeometry();
   auto       body      = scroll->widget();
   auto       layout    = window->layout();
   layout->activate();
   const auto metrics = window->fontMetrics();
   const int  width =
      qMin( available.width() - 32, qMax( qMax( 480, metrics.averageCharWidth() * 65 ), body->minimumSizeHint().width() + 56 ) );
   const int inner  = width - layout->contentsMargins().left() - layout->contentsMargins().right();
   int       height = body->layout()->totalHeightForWidth( inner );
   if ( height < 0 )
   {
      height = body->sizeHint().height();
   }
   const int chrome = layout->sizeHint().height() - scroll->sizeHint().height();
   window->resize( width, qMin( available.height() - 64, height + chrome + 10 ) );
}
}
#endif
