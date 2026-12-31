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
      QVBoxLayout* footer;
      QPushButton* primary;
      QPushButton* secondary;
      QString      dismissText;
      QPushButton* help;
      QPushButton* resend;
      QTimer*      resendDelay;
      QWidget*     introPanel;
      QLabel*      licenseHeading;
      QWidget*     licenseStatus;
      QLabel*      expiration;
      QLabel*      logo;
      QLabel*      heading;
      enum class Page
      {
         Home,
         Active,
         Offline,
         Waiting,
         Review
      };
      Page                      page = Page::Home;
      void                      setPage( Page, const QString&, const QString&, const QString& );
      void                      fit();
      void                      reset();
      void                      showOffline();
      void                      showStatus( const QString& );
      void                      importFile( const QString& );
      void                      review( const QByteArray& );
      void                      activate();
      void                      online();
      void                      request( const QString&, const QByteArray& );
      void                      poll();
      void                      failedOnline( const QString&, const QString& );
      void                      codeExpired();
      QLabel*                   status;
      QWidget*                  offline;
      QWidget*                  emailPanel;
      QLineEdit*                email;
      QLineEdit*                registrationText;
      QMap<QString, QLineEdit*> fields;
      QList<QCheckBox*>         systems;
      QRadioButton*             academic;
      QRadioButton*             commercial;
      void                      validateProfile();
      bool                      licenseChosen = false;
      bool                      renewing      = false;
      QLabel*                   guidance;
      QPushButton*              alternate;
      QScrollArea*              scroll;
      QByteArray                pending;
      QByteArray                device;
      QTimer                    timer;
      QElapsedTimer             elapsed;
      int                       interval = 5;
      int                       attempt  = 0;
      QNetworkAccessManager     network;
};
#endif
