//! \file us_advanced_search_form.h
#ifndef US_ADVANCED_SEARCH_FORM_H
#define US_ADVANCED_SEARCH_FORM_H

#include <QtWidgets>

#include "us_extern.h"
#include "us_widgets.h"

//! \brief The search fields of the advanced run search (ultrascan-tickets #1217)
//!
//! A widget with one line edit per search criterion.  It is shared by the
//! US_AdvancedSearch dialog (GMP run lists) and the us_search_runs program.
//! Fields can be shown or hidden with setFields(), so that the same widget
//! offers fewer fields for GMP runs than for manually imported runs.
class US_GUI_EXTERN US_AdvancedSearchForm : public US_Widgets
{
   Q_OBJECT

   public:

      //! Criteria that can be offered; combine with | to choose a subset
      enum Field
      {
         RunName          = 0x01,  //!< Run name
         SolutionName     = 0x02,  //!< Solution name
         SampleComment    = 0x04,  //!< Sample description (channel comment of the protocol)
         AsciiDescription = 0x08,  //!< Line 1 of the Beckman ASCII files
         ImportComment    = 0x10,  //!< "Comments" of the run import
         ImportLabel      = 0x20,  //!< Run label of the import
         AllFields        = 0x3f
      };

      //! \param fields  Bit mask of the Field values to show initially
      //! \param parent  Parent widget
      US_AdvancedSearchForm( int fields = AllFields, QWidget* parent = nullptr );

      //! Show only the fields in the mask (the hidden ones are also cleared)
      void    setFields( int fields );

      //! The Field bit mask currently shown
      int     fields( void ) const { return shown; }

      //! Trimmed text of a field ("" if it is empty or hidden)
      QString value( int field ) const;

      //! True if at least one visible field has text
      bool    hasInput( void ) const;

      //! Text of the visible, non-empty fields, e.g. for a status line
      QString summary( void ) const;

      //! Empty all fields and put the cursor in the first visible one
      void    clear( void );

      //! Put the cursor in the first visible field
      void    focusFirst( void );

   signals:
      //! Emitted when Enter is pressed in a field
      void    returnPressed( void );

   private:

      struct Row
      {
         int        field;
         QString    key;    //!< Name used in the summary
         QLabel*    label;
         QLineEdit* edit;
      };

      QList< Row > rows;
      int          shown;
};
#endif
