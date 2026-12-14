//! \file us_investigator.h
#ifndef US_INVESTIGATOR_H
#define US_INVESTIGATOR_H

#include <QtGui>

#include "ius_db2.h"
#include "us_extern.h"
#include "us_help.h"
#include "us_widgets_dialog.h"
#include "us_investigator_save.h"

//! An Interface for investigator information.

/*! An interface for personal information.
    This interface can be found in "Database->Commit Data
    to DB->Investigator" and other places.  The program will save
    investigator information to database table 'people'.    
*/

class US_GUI_EXTERN US_Investigator : public US_WidgetsDialog
{
   Q_OBJECT

   public:
      US_Investigator( bool = false, int = -1 );
      US_Investigator( QString, bool = false, int = -1 );

      bool us_inv_auto_mode;
      
      //! \brief A method for overriding user permissions
      void override_permit( bool );

      //! \brief The new-password argument update_person is sent.
      //!
      //! update_person stores the argument as the edited person's password.
      //! The signed-in person's own password is only right for their own
      //! record; for anyone else's an empty one is sent, which a database with
      //! the operationRecord table (the same release) reads as keeping the
      //! stored password.  An older database would store the empty one, so the
      //! update is refused there.
      //! \param db          an open connection as the signed-in person
      //! \param editedID    the person whose record is updated
      //! \param ownPassword the signed-in person's own password
      //! \param argument    set to the argument to send
      //! \return false, with \p argument empty, if the update must not be sent
      static bool newPasswordArgument( IUS_DB2* db, int editedID, const QString& ownPassword, QString& argument );

      /*! Each element corresponds to an entry field in DB table
          'people'.
      */
      class US_InvestigatorData
      {
         public:
         int     invID;        //!< The uniqe ID in the DB for the entry.
         QString invGuid;      //!< Investigator's global ID
         QString lastName;     //!< Last Name
         QString firstName;    //!< First Name   
         QString address;      //!< Investigator's address
         QString city;         //!< Investigator's city
         QString state;        //!< Investigator's state
         QString zip;          //!< Investigator's zip code
         QString phone;        //!< Investigator's phone number
         QString email;        //!< Investigator's email address
         QString organization; //!< Investigator's organization
      };

   signals:
      //! \brief A signal that returns data to the invoking program
      //! \param investigatorID The index in the database for this person
      void investigator_accepted( int investigatorID );

   private:
      bool                         signal_wanted;
      US_InvestigatorData          info;
      QList< US_InvestigatorData > investigators;

      QLineEdit*   le_search;
      QLineEdit*   le_invID;
      QLineEdit*   le_invGuid;
      QLineEdit*   le_fname;
      QLineEdit*   le_lname;
      QLineEdit*   le_address;
      QLineEdit*   le_city;
      QLineEdit*   le_state;
      QLineEdit*   le_zip;
      QLineEdit*   le_phone;
      QLineEdit*   le_email;
      QLineEdit*   le_org;

      QListWidget* lw_names;

      QPushButton* pb_update;
      QPushButton* pb_queryDB;
      QPushButton* pb_reset;
      QPushButton* pb_close;

      US_Help      showHelp;

      bool         user_permit;

      US_InvestigatorSave::Base base;       //!< Revision and values read when the investigator was loaded
      QString                   pendingKey; //!< Kept to retry a save whose outcome is unknown

      bool         check_fields( void );
      bool         changed     ( void );
      void         atomic_update( IUS_DB2*, const QString& );

   private slots:
      void queryDB     ( void );
      void update      ( void );
      void reset       ( void );
      void close       ( void );
      void limit_names ( const QString& );
      void get_inv_data( QListWidgetItem* );

      void help        ( void )
      { showHelp.show_help( "us_investigator.html" ); };

};
#endif
