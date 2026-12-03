//! \file us_advanced_search.h
#ifndef US_ADVANCED_SEARCH_H
#define US_ADVANCED_SEARCH_H

#include <QtWidgets>

#include "us_extern.h"
#include "us_widgets_dialog.h"
#include "us_help.h"

//! \brief Dialog to find GMP runs by several separate search criteria
//!        (ultrascan-tickets #1217).
//!
//! Each criterion is a separate line edit; every non-empty one must match
//! (logical AND, case-insensitive substring).  The search itself is done in
//! the database by the stored procedure search_autoflow_gmp.  The dialog is
//! meant to be reused: any program that lists GMP runs can run it modally
//! and then read the result, e.g. US_SelectItem ("Advanced search" button),
//! which is used by us_audit_trail_gmp, us_esigner_gmp and us_reporter_gmp.
//!
//! \code
//!    US_AdvancedSearch dlg( US_AdvancedSearch::AllFields, this );
//!    if ( dlg.exec() == QDialog::Accepted )
//!       QSet< QString > runs = dlg.matchingRunNames();
//! \endcode
class US_GUI_EXTERN US_AdvancedSearch : public US_WidgetsDialog
{
   Q_OBJECT

   public:

      //! Criteria that can be offered; combine with | to choose a subset
      enum Field
      {
         RunName          = 0x01,  //!< Run name of the GMP run
         SolutionName     = 0x02,  //!< Solution name in the run protocol
         SampleComment    = 0x04,  //!< Sample description (channel comment) entered beneath the solution
         AsciiDescription = 0x08,  //!< Line 1 of the Beckman ASCII files
         ImportComment    = 0x10,  //!< "Comments" of the run import
         ImportLabel      = 0x20,  //!< Run label of the import
         AllFields        = 0x3f
      };

      //! \param fields  Bit mask of the Field values to show
      //! \param parent  Parent widget (normally not specified)
      US_AdvancedSearch( int fields = AllFields, QWidget* parent = nullptr );

      //! Run names of the GMP runs (current and history) that matched
      QSet< QString > matchingRunNames( void ) const { return run_names; }

      //! IDs of matching records of the autoflow table
      QList< int >    matchingAutoflowIDs( void ) const { return ids_autoflow; }

      //! IDs of matching records of the autoflowHistory table
      QList< int >    matchingHistoryIDs( void ) const { return ids_history; }

      //! Short text listing the criteria used, e.g. for a status line
      QString         criteriaSummary( void ) const { return summary; }

   private:

      struct Criterion
      {
         int        field;
         QString    key;       //!< Name used in the summary
         QLineEdit* le;
      };

      QList< Criterion > criteria;
      QSet< QString >    run_names;
      QList< int >       ids_autoflow;
      QList< int >       ids_history;
      QString            summary;
      US_Help            showHelp;

      QString value_of( int ) const;

   private slots:
      void search( void );
      void clear_fields( void );
};
#endif
