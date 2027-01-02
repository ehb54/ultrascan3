//! \file us_rpscan.h
#ifndef US_RP_SCAN_H
#define US_RP_SCAN_H

#include <QTimer>

#include "us_extern.h"
#include "us_widgets_dialog.h"
#include "us_plot.h"
#include "us_solve_sim.h"
#include "us_plot.h"
#include "us_pcsa_modelrec.h"
#include "us_worker_pc.h"
#include "us_help.h"

#include "qwt_plot_marker.h"

//! \brief A dialog class for Tikhonov regularization parameter scan/plot

class US_RpScan : public US_WidgetsDialog
{
   Q_OBJECT

   public:
      //! \brief Regularization Parameter Scan constructor
      US_RpScan( QList< US_SolveSim::DataSet* >&, US_ModelRecord&, int&,
                 double&, QWidget* p = 0 );

   private:
      QList< US_SolveSim::DataSet* >&  dsets;
      US_ModelRecord&                  mrec;
      int&                             nthr;
      double&                          alpha;
      double                           alpha_in; // Alpha as passed in

      QList< WorkerThreadPc* >         wthreads;

      US_Plot*           plotLayout1;

      QwtPlot*           data_plot1;

      QwtPlotCurve*      v_line;
      QwtPlotGrid*       grid;
      QwtPlotMarker*     marker;
      US_PlotPicker*     pick;

      QHBoxLayout*       mainLayout;
      QVBoxLayout*       leftLayout;
      QVBoxLayout*       rightLayout;
      QGridLayout*       pltctrlsLayout;
      QHBoxLayout*       buttonsLayout;

      QLineEdit*         le_mtype;
      QLineEdit*         le_npoints;
      QLineEdit*         le_mdlpar1;
      QLineEdit*         le_mdlpar2;
      QLineEdit*         le_selalpha;
      QLineEdit*         le_stattext;

      QwtCounter*        ct_stralpha;
      QwtCounter*        ct_endalpha;
      QwtCounter*        ct_incalpha;

      int                dbg_level;
      int                nalpha;
      int                nasubm;
      int                nacomp;
      int                lgv;
      int                lgx;

      double             vscl;
      double             xscl;

      QVector< double >  alphas;
      QVector< double >  varias;
      QVector< double >  xnorms;
      QVector< double >  sv_nnls_a;
      QVector< double >  sv_nnls_b;

      bool                             refit_failed; // A thread could not refit from the saved A,B

      // Fit the first alpha and save A and B;  stop the scan if all solutes are cut
      bool                             first_fit( double&, double&, int& );

      //! \brief Drop the scan and its curve, restore the alpha passed in and
      //!        tell the user why
      //! \param msg  Reason and remedy, for the status line and a message box
      void                             stop_scan( const QString& msg );

   protected:
      US_Help       showHelp;
      QProgressBar* b_progress;

   private slots:
      void reject_it  ( void   );
      void accept_it  ( void   );
      void scan       ( void   );
      void plot_data  ( void   );
      void mouse      ( const QPointF& );
      void process_job( WorkerThreadPc* );

      void help       ( void )
      { showHelp.show_help( "manual/pcsa/pcsa_rpscan.html" ); };

};
#endif

