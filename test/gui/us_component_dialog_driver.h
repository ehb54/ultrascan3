//! \file us_component_dialog_driver.h
// Drives the New Buffer panel's "create new component" action, as the person
// would: fill in the component dialog, press Accept, then close the window.
// Accept leaves the dialog open, and closing it is what lets the save happen.
// Its range check is inverted, so Accept also reports this valid range as an
// error.
#ifndef US_COMPONENT_DIALOG_DRIVER_H
#define US_COMPONENT_DIALOG_DRIVER_H

#include <QApplication>
#include <QDialog>
#include <QLineEdit>
#include <QMetaObject>
#include <QPushButton>
#include <QString>
#include <QTimer>

#include "us_buffer_gui.h"

namespace us3_test
{
// Runs the action and returns whether the component dialog appeared.
inline bool createComponent( US_BufferGuiNew& panel, const QString& name )
{
   bool   shown = false;
   QTimer timer;
   QObject::connect( &timer,
                     &QTimer::timeout,
                     [&]
                     {
                        auto* dialog = qobject_cast<QDialog*>( QApplication::activeModalWidget() );
                        if ( shown || dialog == nullptr || dialog->windowTitle() != "Buffer component creator" )
                        {
                           return;
                        }
                        shown = true;
                        for ( QLineEdit* field : dialog->findChildren<QLineEdit*>() )
                        {
                           const QString label = field->accessibleName();
                           field->setText( label == "Component Name" ? name
                                           : label == "Unit"         ? QString( "mM" )
                                           : label == "Range Low"    ? QString( "0" )
                                                                     : QString( "1" ) );
                        }
                        QMetaObject::invokeMethod( dialog->findChild<QLineEdit*>(), "editingFinished" );
                        for ( QPushButton* button : dialog->findChildren<QPushButton*>() )
                        {
                           if ( button->text() == "Accept" )
                           {
                              button->click();
                           }
                        }
                        dialog->close();
                     } );
   timer.start( 10 );
   // The button is not offered in the panel (issue #275), so call its slot.
   QMetaObject::invokeMethod( &panel, "create_new_buffer_component" );
   return shown;
}
} // namespace us3_test

#endif
