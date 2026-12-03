//! \file us_advanced_search.h
#ifndef US_ADVANCED_SEARCH_H
#define US_ADVANCED_SEARCH_H

#include <QtWidgets>

#include "us_extern.h"
#include "us_widgets_dialog.h"
#include "us_advanced_search_form.h"

//! \brief Dialog to find GMP runs by several separate search criteria
//!        (ultrascan-tickets #1217).  The scope selects current runs,
//!        completed runs (autoflowHistory) or both.
//!
//! Each criterion is a separate line edit; every non-empty one must match
//! (logical AND, case-insensitive substring).  The search itself is done in
//! the database by the stored procedure search_autoflow_gmp.  The dialog is
//! meant to be reused: any program that lists GMP runs can run it modally
//! and then read the result, e.g. US_SelectItem ("Advanced search" button),
//! which is used by us_audit_trail_gmp, us_esigner_gmp and us_reporter_gmp.
//!
//! \code
//!    US_AdvancedSearch dlg( US_AdvancedSearch::RunName | US_AdvancedSearch::SampleComment,
//!                           this, US_AdvancedSearch::Completed );
//!    if ( dlg.exec() == QDialog::Accepted )
//!       QSet< QString > runs = dlg.matchingRunNames();
//! \endcode
class US_GUI_EXTERN US_AdvancedSearch : public US_WidgetsDialog
{
   Q_OBJECT

   public:

      //! Criteria that can be offered (same values as US_AdvancedSearchForm::Field)
      enum Field
      {
         RunName          = US_AdvancedSearchForm::RunName,
         SolutionName     = US_AdvancedSearchForm::SolutionName,
         SampleComment    = US_AdvancedSearchForm::SampleComment,
         AsciiDescription = US_AdvancedSearchForm::AsciiDescription,
         ImportComment    = US_AdvancedSearchForm::ImportComment,
         ImportLabel      = US_AdvancedSearchForm::ImportLabel,
         AllFields        = US_AdvancedSearchForm::AllFields
      };

      //! Which GMP runs are searched
      enum Scope
      {
         Current,    //!< Runs in progress (autoflow table)
         Completed,  //!< Completed runs (autoflowHistory table)
         Both        //!< Both
      };

      //! \param fields  Bit mask of the Field values to show
      //! \param parent  Parent widget (normally not specified)
      //! \param scope   Which GMP runs to search (default: both)
      US_AdvancedSearch( int fields = AllFields, QWidget* parent = nullptr,
                         Scope scope = Both );

      //! Run names of the GMP runs (current and history) that matched
      QSet< QString > matchingRunNames( void ) const { return run_names; }

      //! IDs of matching records of the autoflow table
      QList< int >    matchingAutoflowIDs( void ) const { return ids_autoflow; }

      //! IDs of matching records of the autoflowHistory table
      QList< int >    matchingHistoryIDs( void ) const { return ids_history; }

      //! Short text listing the criteria used, e.g. for a status line
      QString         criteriaSummary( void ) const { return summary; }

   private:

      US_AdvancedSearchForm* form;
      Scope                  scope;
      QSet< QString >        run_names;
      QList< int >           ids_autoflow;
      QList< int >           ids_history;
      QString                summary;

   private slots:
      void search( void );
};
#endif
