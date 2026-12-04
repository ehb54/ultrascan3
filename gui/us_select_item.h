//! \file us_select_item.h
#ifndef US_SELECT_ITEM_H
#define US_SELECT_ITEM_H

#include "us_extern.h"
#include "us_widgets_dialog.h"
#include "us_widgets.h"
#include "us_help.h"
#include <QSet>

//! This class presents a Table Widget for selecting one or more items.
//! It is designed to be generic; so that title, headers, column contents
//! are passed in and no knowledge of their source or type is needed herein.

//! \brief A dialog class to select from an input list of items
class US_GUI_EXTERN US_SelectItem : public US_WidgetsDialog
{
   Q_OBJECT

   public:
      //! Show (default for AUTOFLOW_GMP_REPORT lists) or hide the "Advanced search"
      //! button.  The search covers completed GMP runs (autoflowHistory) only.
      //! \param enable    Show the button
      //! \param idColumn  Column of each list item that holds the ID of its
      //!                  autoflowHistory record: 0 for lists of completed runs
      //!                  (default), 4 for the GMP report lists, whose items are
      //!                  (report ID, name, created, PDF file, autoflowHistory ID)
      void set_advanced_search( bool enable, int idColumn = 0 );

      //! \brief Main constructor for dialog to select one item
      //! \param items    A list of item string lists to comprise select list
      //! \param hdrs     A list of headers for the table widget
      //! \param titl     The dialog title to show
      //! \param aselxP   Pointer for returned index to the selected item
      //! \param def_sort The default sort column/order flag (e.g., -1,-2,-3,1,2,3)

      US_SelectItem( QList< QStringList >&, QStringList&, const QString,
                     int*, const int = (-1) );

      // Same as above but with Delete button and delete functionality for us_experiment
      US_SelectItem( QList< QStringList >&, QStringList&, const QString,
                     int*, QString, const int = (-1) );


      //! \brief Alternate constructor for dialog to select multiple items
      //! \param items    A list of item string lists to comprise select list
      //! \param hdrs     A list of headers for the table widget
      //! \param titl     The dialog title to show
      //! \param aselxsP  Pointer for returned list of indexes to the selected items
      //! \param def_sort The default sort column/order flag (e.g., -1,-2,-3,1,2,3)

      US_SelectItem( QList< QStringList >&, QStringList&, const QString,
                     QList< int >*, const int = (-2) );

      QPushButton* pb_cancel;

   private:
      QList< QStringList >&  items;
      QStringList&           hdrs;
      int*                   selxP;
      QList< int >*          selxsP;

      US_Help showHelp;

      QLineEdit*     le_dfilter;  //!< Data search filter text entry

      QTableWidget*  tw_data;     //!< Data table list widget

      QString        dsearch;     //!< Current data search string

      QStringList    itemlist;    //!< List of column-0 item text

      //! Index into items of the record shown in a table row; kept on the
      //! row's column-0 item so it survives sorting and filtering.
      int                    source_index( int ) const;

      bool           multi_sel = false;   //!< Flag: multiple selections enabled?
      bool           deleted_button = false; //If Delete button is present
      bool           deleted_button_autoflow = false; //If Delete Autoflow button is present
      bool           autoflow_button = false; //If autoflow, Cancel becomes define another Experiment
      bool           autoflow_da = false;  // If called by non-GMP us_comproject (DA)
      bool           autoflow_gmp_report = false;
      bool           set_unset_failed_button_autoflow = false;
      bool           refresh_state_autoflow = false;
      bool           autoflow_dev = false;
      bool           adv_search_button = false;  //!< Show the "Advanced search" button (GMP run lists)
      bool           adv_active = false;         //!< Flag: list is filtered by an advanced search
      QSet< int >    adv_ids;            //!< autoflowHistory IDs found by the advanced search
      int            adv_id_col = 0;     //!< Column of an item holding its autoflowHistory ID
      bool           adv_row_matches( int ) const;
      QPushButton*   pb_adv_search;
      QPushButton*   pb_adv_clear;
      QLabel*        lb_adv_info;
      
      Qt::SortOrder  sort_ord;    //!< Default sort order flag
      int            sort_col;    //!< Default sort column
      int            nitems;      //!< Number of items (rows)
      int            ncols;       //!< Number of columns (hdrs.count())
      int            failed_run_row = 0;

   private slots:
      void build_layout   ( const QString );
      void list_data      ( void );
      void search         ( const QString& );
      void cancelled      ( void );
      void advanced_search( void );
      void clear_advanced_search( void );
      void accepted       ( void );
      void deleted        ( void );
      bool check_protocol_for_autoflow( QString, QString );
      void deleted_autoflow ( void );
      void set_unset_failed_autoflow ( void );
      void do_refresh_state_autoflow( void );
      void show_autoflow_run_as_failed( void );
      void help           ( void )
      { showHelp.show_help( "common_dialogs.html#select-pre-filter" ); };

   signals:
      void accept_deletion( void );
      void accept_autoflow_deletion( void );
      void accept_refresh_states( void );
};
#endif
