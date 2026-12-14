//! \file us_grid_view_2d.h
#ifndef US_GRID_VIEW_2D_H
#define US_GRID_VIEW_2D_H

#include "qwt_plot_curve.h"
#include "qwt_plot_picker.h"
#include "qwt_symbol.h"
#include "us_2dsa_process.h"
#include "us_extern.h"
#include "us_help.h"
#include "us_optimality_2d.h"
#include "us_plot.h"
#include "us_resplot_2d.h"
#include "us_solute.h"
#include "us_widgets_dialog.h"
#include "us_worker_2d.h"

//! \brief A class to provide a window displaying the 2DSA solute grid
//!        and its subgrids, similar to the Custom Grid Editor display.
//!        When fit task records are given, the grid of each refinement
//!        iteration is shown along with the solutes fitted by each
//!        subgrid (and deeper) task and by the final fit.
class US_GridView2D : public US_WidgetsDialog
{
      Q_OBJECT

   public:
      //! \brief Attribute types that may be plotted on the axes
      enum AttrType
      {
         ATTR_S,
         ATTR_K,
         ATTR_M,
         ATTR_V,
         ATTR_D
      };

      //! \brief US_GridView2D constructor
      //! \param subgrids The grid solutes as a list of subgrids
      //! \param desc     Description of the grid (e.g., "Uniform Grid")
      //! \param p        Pointer to the parent of this widget
      US_GridView2D( const QList<QVector<US_Solute>>&, const QString&, QWidget* p = 0 );

      //! \brief Destructor:  closes the task residuals viewers
      ~US_GridView2D();

      //! \brief Replace the grid displayed when fit results are not shown
      //! \param subgrids The grid solutes as a list of subgrids
      //! \param desc     Description of the grid
      void set_grid( const QList<QVector<US_Solute>>&, const QString& );

      //! \brief Replace the fit task records (empty list to clear)
      //! \param records  Task records from the 2DSA processor
      void set_fit_records( const QList<US_2dsaTaskRecord>& );

      //! \brief Show the results of a final fit optimality check
      //! \param points   Results for all grid points
      //! \param ssq      Residual sum of squares of the final fit
      //! \param iter     Refinement iteration (0,...) of the final fit
      //! \param summary  Text summary of the check
      void set_optimality( const QList<US_OptimalityPoint>&, double, int, const QString& );

      //! \brief Show a message about the optimality check (and clear it)
      void set_optimality_message( const QString& );

      //! \brief Show the optimality check progress
      void set_optimality_progress( int, int );

   signals:
      //! \brief The user asked for an optimality check of the final fit
      void optimality_requested( void );

   private:
      //! \brief Point values for all attribute types
      struct GridPt
      {
            double vals[5];
      };

      QList<QVector<US_Solute>> sgrid_sols; //!< Grid from settings
      QString                   sgrid_desc; //!< Settings grid type
      QList<US_2dsaTaskRecord>  recs;       //!< Fit task records

      QList<QVector<US_Solute>> grid_sols;    //!< Displayed grid
      QList<QVector<GridPt>>    grid;         //!< Displayed grid points
      QList<int>                stage_recs;   //!< Records of stage
      QVector<US_Solute>        added_sols;   //!< Refinement-added
      QVector<US_Solute>        final_sols;   //!< Final fit solutes
      QList<QwtPlotCurve*>      point_curves; //!< Grid curves
      QList<US_OptimalityPoint> opt_pts;      //!< Optimality results
      double                    opt_ssq;      //!< Fit sum of squares
      int                       opt_iter;     //!< Checked iteration
      QList<QwtPlotCurve*>      over_curves;  //!< Overlay curves
      QwtPlotCurve*             hl_curve;     //!< Highlight curve
      QVector<US_Solute>        over_sols;    //!< Overlaid solutes
      QStringList               over_kind;    //!< Overlaid solute kinds

      QwtPlot*                  data_plot;
      QwtPlotPicker*            pick;

      QButtonGroup*             x_axis;
      QButtonGroup*             y_axis;

      QLabel*                   lb_subgrid;
      QLabel*                   lb_npoints_curr;

      QLineEdit*                le_desc;
      QLineEdit*                le_npoints;
      QLineEdit*                le_nsubgrids;
      QLineEdit*                le_npoints_curr;
      QLineEdit*                le_task_rmsd;
      QLineEdit*                le_iter_rmsd;
      QLineEdit*                le_nearest;

      QComboBox*                cb_stage;

      QwtCounter*               ct_subgrid;
      QwtCounter*               ct_iter;
      QwtCounter*               ct_size;

      QCheckBox*                ck_fitres;
      QCheckBox*                ck_highlight;
      QCheckBox*                ck_colorall;
      QCheckBox*                ck_tasksols;
      QCheckBox*                ck_allsols;
      QCheckBox*                ck_finalsols;
      QCheckBox*                ck_addsols;
      QCheckBox*                ck_poolsols;
      QCheckBox*                ck_optmap;
      QPushButton*              pb_optcheck;
      QTextEdit*                te_optinfo;
      QCheckBox*                ck_origgrid;
      QPushButton*              pb_taskres;

      //! \brief A task being computed again for a residuals viewer
      struct ResidsJob
      {
            US_2dsaTaskRecord rec;   //!< Task record
            QString           label; //!< Label of the viewer
            QString           info;  //!< Description of the task
      };
      QMap<WorkerThread2D*, ResidsJob> resjobs;   //!< Running computations
      QList<QPointer<US_ResidPlot2D>>  resviews;  //!< Open viewers
      int                              nresviews; //!< Viewers requested

      QColor                           color_base;
      QColor                           color_subgrid;
      QColor                           color_tasksol;
      QColor                           color_final;
      QColor                           color_added;
      QColor                           color_pool;

      int                              dbg_level;

      US_Help                          showHelp;

      bool                             show_fit( void );
      int                              iter_count( void );
      int                              final_rec( int );
      int                              current_rec( void );
      void                             build_grid( void );
      void                             fill_stages( void );
      void                             fill_tasks( void );
      void                             plot_overlays( void );
      void                             plot_optimality( void );
      void                             refresh_all( void );
      void                             add_sol_curves( const QVector<US_Solute>&,
                                                       QwtSymbol::Style,
                                                       const QColor&,
                                                       bool,
                                                       bool,
                                                       const QString&,
                                                       const QString&,
                                                       double,
                                                       bool = true,
                                                       int  = 0 );
      QwtPlotCurve*                    point_curve( const QString&, bool );
      GridPt                           make_point( const US_Solute& );
      QString                          attr_title( int );
      QString                          attr_symbol( int );
      QString                          sol_text( const US_Solute& );
      QColor                           subgrid_color( int );
      QString                          task_stage( const US_2dsaTaskRecord& );
      void                             update_taskres( void );

   private slots:
      void plot_points( void );
      void plot_subgrid( void );
      void set_symbol_size( double );
      void select_axis( int );
      void subgrid_changed( double );
      void iter_changed( double );
      void stage_changed( int );
      void fitres_toggled( bool );
      void point_clicked( const QPointF& );
      void show_task_resids( void );
      void task_resids_done( WorkerThread2D* );
      void help( void )
      {
         showHelp.show_help( "manual/2dsa/2dsa_analys.html" );
      };
};
#endif
