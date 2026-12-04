//! \file us_search_runs.h
//! \brief Stand-alone advanced search for runs (ultrascan-tickets #1217).
#ifndef US_SEARCH_RUNS_H
#define US_SEARCH_RUNS_H

#include <QtWidgets>

#include "us_widgets.h"
#include "us_extern.h"
#include "us_advanced_search_form.h"

//! \class US_SearchRuns
//! \brief Finds runs by several separate criteria, in one of three modes:
//!        GMP runs and non-GMP R&D runs (both generated through the autoflow
//!        framework, so they have a protocol; four search fields), or manually
//!        imported data (no protocol; the fields entered at import).
class US_SearchRuns : public US_Widgets
{
   Q_OBJECT

   public:
      US_SearchRuns();

   private:
      enum Mode { GMP, RND, MANUAL };

      QRadioButton*          rb_gmp;
      QRadioButton*          rb_rnd;
      QRadioButton*          rb_manual;
      US_AdvancedSearchForm* form;
      QTableWidget*          tw_results;
      QLabel*                lb_status;
      QLabel*                lb_mode_info;

      Mode    mode( void ) const;

      // Fields offered in each mode
      static int autoflowFields( void );   // GMP and R&D runs
      static int manualFields( void );

      void    set_headers( const QStringList& );
      bool    search_autoflow( bool gmp );
      bool    search_manual( void );

   private slots:
      void mode_changed( void );
      void search      ( void );
      void clear_all   ( void );
};
#endif
