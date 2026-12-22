//! \file us_license.h
#ifndef US_LICENSE_H
#define US_LICENSE_H

#include "us_extern.h"
#include "us_help.h"
#include "us_registration_dialog.h"
#include "us_widgets.h"

//! \brief Manage a user's UltraScan license.

class US_GUI_EXTERN US_License : public US_Widgets
{
  Q_OBJECT
  
  public:
    /*! \brief Set up Gui page for license import.
         
        The constructor creates all needed widgets and provides
        appropriate connections to save the license via \ref US_Settings.
        \param parent A pointer to the parent widget.  This normally can be
                      left as NULL.
        \param flags  An enum value that describes the window properties.  This 
                      normally can be left as 0 (Qt::Widget).
    */
    US_License( QWidget* parent = nullptr, Qt::WindowFlags flags = Qt::WindowFlags() );

 private:
    QLabel*       registrationStatus;
    QLabel*       systemInfo;
    QStringList   pendingRequest;
    QString firstname;
    QString lastname;
    QString institution;
    QString address;
    QString city;
    QString state;
    QString zip;
    QString phone;
    QString email;
    QString os;
    QString platform;
    QString version;
    QString licensetype;
    QString validation;
    QString expiration;

    QLineEdit* le_firstname;
    QLineEdit* le_lastname;
    QLineEdit* le_institution;
    QLineEdit* le_city;
    QLineEdit*    le_email;
    QComboBox*    cbb_state;
    QComboBox* cbb_licensetype;
    
    US_Help       online_help;

    QStringList   states;
    QStringList   types;
    bool          updating_email;
    QPushButton*  pb_update;

    bool          server_reachable( void );
    void          update_screen( void );
    void          load_current( void );
    QString       titleCase( const QString& );
    void          request( void );
    QString       form_data( void ) const;
    bool          save( void );

 signals:
    void registrationSaved();

 private slots:
    void help              ( void );
    void update            ( void );
    void update_response   ( const QString& );
    void request_response  ( const QString& );
    QString trim           ( const QString& );

    void update_firstname  ( const QString& s ){ firstname   = trim( s ); };
    void update_lastname   ( const QString& s ){ lastname    = trim( s ); };
    void update_institution( const QString& s ){ institution = trim( s ); };
    void update_city       ( const QString& s ){ city        = trim( s ); };
    void update_state      ( const QString& s ){ state       = trim( s ); };
    void update_email      ( const QString& s ){ email       = trim( s ); };
    void update_licensetype( const QString& s ){ licensetype = trim( s ); };
};
#endif
