//! \file us_registration_dialog.h
#ifndef US_REGISTRATION_DIALOG_H
#define US_REGISTRATION_DIALOG_H
#include "us_extern.h"
#include "us_widgets_dialog.h"
#include <QtNetwork>
#include <QtWidgets>

class US_GUI_EXTERN US_RegistrationDialog : public US_WidgetsDialog
{
   public:
      explicit US_RegistrationDialog( bool startup = false, QWidget* parent = nullptr );
      static bool allowStartup();

   protected:
      void dragEnterEvent( QDragEnterEvent* ) override;
      void dropEvent( QDropEvent* ) override;

   private:
      void                  reset();
      void                  showStatus( const QString& );
      void                  importFile( const QString& );
      void                  review( const QByteArray& );
      void                  activate();
      void                  online();
      void                  request( const QString&, const QByteArray& );
      void                  poll();
      void                  failedOnline();
      QLabel*               status;
      QWidget*              choices;
      QLabel*               summary;
      QScrollArea*          scroll;
      QPushButton*          apply;
      QPushButton*          connectButton;
      QByteArray            pending;
      QByteArray            device;
      QTimer                timer;
      QElapsedTimer         elapsed;
      int                   interval = 5;
      int                   attempt  = 0;
      QNetworkAccessManager network;
};
#endif
