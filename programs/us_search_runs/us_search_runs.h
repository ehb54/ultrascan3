//! \file us_search_runs.h
//! \brief Stand-alone advanced search for runs (ultrascan-tickets #1217).
#ifndef US_SEARCH_RUNS_H
#define US_SEARCH_RUNS_H

#include <QtWidgets>

#include "us_widgets.h"
#include "us_extern.h"
#include "us_advanced_search_form.h"

//! \class US_SearchRuns
//! \brief Finds runs by several separate criteria, in one of two modes:
//!        GMP runs (autoflow framework; ongoing runs from the autoflow table,
//!        completed runs from autoflowHistory; four search fields) or non-GMP
//!        data (R&D runs and manually imported data, found through experiment
//!        and rawData; the fields entered at import).
class US_SearchRuns : public US_Widgets
{
   Q_OBJECT

   public:
      US_SearchRuns();

   private:
      enum Mode { GMP, NONGMP };

      QRadioButton*          rb_gmp;
      QRadioButton*          rb_nongmp;
      US_AdvancedSearchForm* form;
      QTableWidget*          tw_results;
      QLabel*                lb_status;
      QLabel*                lb_mode_info;

      Mode    mode( void ) const;

      // Fields offered in each mode
      static int gmpFields( void );
      static int nonGmpFields( void );

      void    set_headers( const QStringList& );
      void    fit_window_to_results( void );
      bool    search_gmp   ( void );
      bool    search_nongmp( void );

   private slots:
      void mode_changed( void );
      void search      ( void );
      void clear_all   ( void );
};
#endif
