//! \file us_database.h
#ifndef US_DATABASE_H
#define US_DATABASE_H

#include <QComboBox>
#include <QtCore>

#include "ius_security_provider.h"
#include "us_widgets.h"

/*! \brief A class to allow the user to set, modify or delete
    parameters for database access.
*/
class US_Database : public US_Widgets
{
  Q_OBJECT
  
  public:
    
    //!  Construct the window to manage database parameters.
    explicit US_Database( QWidget* w = nullptr, Qt::WindowFlags flags = Qt::WindowFlags() );
    int dbg_level;
    
  private:
    QList<QStringList> dblist;
    //! Keeps the passwords of the profiles this window edits, for as long as
    //! the window is open
    QSharedPointer<IUS_SecurityProvider> security;

    //! Whether passwords are typed into this window
    bool                                 typed_here() const;
    //! How the form's database is signed in to
    QComboBox*                           cb_sign_in;
    //! Whether that is with the person's network account
    bool                                 network() const;
    //! Select a profile's way of signing in
    void                                 show_sign_in( const QString& );
    //! The form as a profile, without passwords
    QStringList                          form_entry() const;
    //! Let the form's sign-in method ask for what it needs
    bool                                 sign_in();
    //! The database (host, name, user) this window has signed in to after the
    //! person agreed to leave the one in use, so saving does not ask again
    QString                              signed_in_to;
    //! Follow the list: its sign-in method, and which fields are typed
    void                                 use_sign_in();
    QString            uuid;

    QPushButton* pb_delete;
    QPushButton* pb_save;
    QPushButton* pb_reset; 
    QPushButton* pb_testConnect;
    QPushButton* pb_paste;
    QLineEdit*   le_description;
    QLineEdit*   le_username; 
    QLineEdit*   le_password;
    QLineEdit*   le_dbname; 
    QLineEdit*   le_host;  
    QLineEdit*   le_investigator_email;  
    QLineEdit*   le_investigator_pw;

    QListWidget* lw_entries;

    void update_lw               ( const QString& = nullptr );
    bool parse_database_url      ( const QString& );
    static QString validate_value( QLineEdit*, const QString&);
    //! The passwords for the form's entry, typed or from the secret source
    bool                                 form_passwords( QString&, QString&, QString& ) const;
    //! Put the form's passwords into an entry, reporting a failure
    bool                                 save_passwords( QStringList& );

 private slots:
    void help                ( );
    int  get_autoflow_records( );
    void select_db           ( QListWidgetItem* );
    void check_add           ( );
    void reset               ( );
    void save_default        ( );
    void deleteDB            ( );
    bool test_connect        ( );
    void update_inv          ( );
    void paste_db            ( );
    void values_updated      ( ) const;
};
#endif
