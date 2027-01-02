//! \file us_analysis_control_2d.h
#ifndef US_ANALYSIS_CTL_H
#define US_ANALYSIS_CTL_H

#include "qwt_color_map.h"
#include "qwt_plot_layout.h"
#include "qwt_plot_marker.h"
#include "qwt_plot_panner.h"
#include "qwt_plot_spectrogram.h"
#include "qwt_plot_zoomer.h"
#include "qwt_scale_draw.h"
#include "qwt_scale_widget.h"
#include "us_2dsa_process.h"
#include "us_colorgradIO.h"
#include "us_extern.h"
#include "us_grid_view_2d.h"
#include "us_help.h"
#include "us_plot.h"
#include "us_show_norm.h"
#include "us_spectrodata.h"
#include "us_widgets_dialog.h"
#include "us_worker_calcnorm.h"
#include <QApplication>

#define PA_TMDIS_MS 0

#ifndef SS_DATASET
#define SS_DATASET US_SolveSim::DataSet
#endif

//! \brief A class to provide a window with 2DSA analysis controls
class US_AnalysisControl2D : public US_WidgetsDialog
{
   Q_OBJECT

   public:
      //! \brief US_AnalysisControl2D constructor
      //! \param dsets   Pointer to the experiment data
      //! \param loadDB  Flag for whether loads are from DB
      //! \param p       Pointer to the parent of this widget
      US_AnalysisControl2D( QList< SS_DATASET* >&, bool&, QWidget* p = 0 );
      enum attr_type { ATTR_S, ATTR_K, ATTR_W, ATTR_V, ATTR_D, ATTR_F };

      //! \brief Headless equivalent of the user clicking "Start Fit" --
      //! for US_2dsa's auto (VEL-MWL post-processing) constructor, via
      //! US_2dsa::run_2dsa_auto(), to run a 2DSA-IT fit with no GUI
      //! interaction, using the default grid/fit parameters this dialog
      //! is constructed with (see the .cpp constructor -- a full uniform
      //! grid fit, no noise fitting, no meniscus/bottom fit, no Monte
      //! Carlo). Sets auto_mode, which also makes completed_process()
      //! call save() itself once the fit finishes (instead of just
      //! enabling the Save Results button and waiting for a click that
      //! will never come), and makes memory_check() log instead of
      //! popping a blocking confirmation dialog. See start()'s and
      //! memory_check()'s own comments for the couple of *other*,
      //! data-dependent (not parameter-dependent) QMessageBox::critical
      //! early-returns in start() -- e.g. a buoyancy-sign mismatch for
      //! an unusual analyte -- that are NOT guarded by auto_mode; those
      //! remain a known residual risk of this headless path hanging on
      //! a modal dialog for those specific, uncommon inputs.
      void      fit_auto( void );

      //! \brief Apply Analysis-Profile-sourced grid-fit parameters ahead
      //! of a headless fit_auto() run -- called from US_2dsa::
      //! run_2dsa_auto() right after this dialog is constructed and
      //! before fit_auto() itself. Any of the six keys below that is
      //! present in `params` overrides this dialog's own default for
      //! that field (see the constructor's ct_lolimits/ct_uplimits/
      //! ct_nstepss/ct_lolimitk/ct_uplimitk/ct_nstepsk setup); a key
      //! that's absent leaves the corresponding field at its existing
      //! (default) value. Regardless of what's in `params`, this also
      //! unconditionally turns on the iterative-refinement method
      //! (ck_iters) with a fixed 10 iterations (ct_iters) -- that
      //! requirement is independent of the Analysis Profile's own
      //! contents, so it is not read from `params`.
      //! \param params  Flat string-keyed fit parameters, expected keys
      //!        (all optional): "s_min", "s_max", "s_grpts", "k_min",
      //!        "k_max", "k_grpts" -- mirroring US_AnaProfile::
      //!        AnaProf2DSA's per-channel parms[] fields of the same
      //!        names (see US_ReporterGMP for that struct's use).
      void      apply_auto_fit_params( const QMap<QString, QString>& params );

      //! \brief Stop any fit, norm calculation or optimality check and close,
      //! without delivering anything more to the main window. For when the data
      //! or solution the controls were opened with has changed.
      void      abandon();

      US_Model  model2 ;
      //void calculate_norms( US_Model& ) ;
      void set_comp_attr     ( US_Model::SimulationComponent&,
                             US_Solute&, int );

   signals:
      //! \brief Forwards this dialog's own internal fit-progress counters
      //! (ncsteps/nctotal -- the same values driving b_progress below) to
      //! whatever constructed this dialog. Added so US_2dsa's headless
      //! auto path (US_2dsa::run_2dsa_auto()) can relay real per-
      //! iteration fit progress up to a centralized progress dialog
      //! (US_Analysis_auto::progress_msg_2dsa) even though this dialog
      //! itself is never shown on that path. Emitted from
      //! update_progress()/reset_steps() alongside their existing
      //! b_progress updates -- no other behavior change.
      void fit_progress_s( int step, int total );

   public slots:
      void update_progress (  int  );
      void completed_process( int  );
      void progress_message(  QString, bool = true );
      void reset_steps(       int,     int );
      void norm_progress(     int  );
      void norm_complete( WorkerThreadCalcNorm* );

   private:
      friend class US_2dsaAnalysisControlGuiTest;

      QList< SS_DATASET* >&            dsets;
      US_Model                         cusmodel;

      bool&         loadDB;

      //! \brief Set true by fit_auto() -- see completed_process()'s
      //! alldone branch (auto-saves instead of waiting for a click) and
      //! memory_check() (logs instead of a blocking confirmation dialog).
      bool                             auto_mode;

      bool                             abandoned = false; //!< Set by abandon()
      int                              pumping   = 0;     //!< Methods on the stack that process events

      //! \brief Held by a method that processes events, during which abandon()
      //! may run: the controls are only deleted when the last one has returned
      class EventPump
      {
         public:
            explicit EventPump( US_AnalysisControl2D* controls ) : controls( controls )
            {
               controls->pumping++;
            }
            ~EventPump()
            {
               if ( --controls->pumping == 0 && controls->abandoned )
               {
                  controls->deleteLater();
               }
            }

         private:
            Q_DISABLE_COPY( EventPump )
            US_AnalysisControl2D* controls;
      };

      int           dbg_level;
      int           ncsteps;
      int           nctotal;
      int           grtype;
      int           baserss;
      int           memneed;
      int           normstep;
      int           kthrdr;
      int           nsolutes;

      QHBoxLayout*  mainLayout;
      QGridLayout*  controlsLayout;
      QGridLayout*  optimizeLayout;

      US_DataIO::EditedData*           edata;
      US_DataIO::RawData*              sdata;
      US_DataIO::RawData*              rdata;
      US_Model*                        model;
      US_Noise*                        ri_noise;
      US_Noise*                        ti_noise;
      QVector< double >                normvA;
      US_SimulationParameters*         sparms;
      QPointer< QTextEdit    >         mw_stattext;
      int*                             mw_baserss;
      QPointer< US_show_norm >         analcd1;
      QPointer<US_GridView2D>          gridview;
      QTimer*                          gridtimer;
      QList<US_2dsaTaskRecord>         fitrecs;
      QPointer<US_OptimalityCheck2D>   optcheck;
      int                              optiter;

      QWidget*                         parentw;
      US_2dsaProcess*                  processor;

      QLabel*       lb_lolimitk;
      QLabel*       lb_uplimitk;
      QLabel*       lb_nstepsk;
      QLabel*       lb_constff0;

      QwtCounter*   ct_lolimits;
      QwtCounter*   ct_uplimits;
      QwtCounter*   ct_nstepss;
      QwtCounter*   ct_lolimitk;
      QwtCounter*   ct_uplimitk;
      QwtCounter*   ct_nstepsk;
      QwtCounter*   ct_thrdcnt;
      QwtCounter*   ct_menisrng;
      QwtCounter*   ct_menispts;
      QwtCounter*   ct_repetloc;
      QwtCounter*   ct_scfactor;
      QwtCounter*   ct_scfact2;
      QwtCounter*   ct_repetran;
      QwtCounter*   ct_stddevia;
      QwtCounter*   ct_coaldist;
      QwtCounter*   ct_nbrclips;
      QwtCounter*   ct_mciters;
      QwtCounter*   ct_iters;
      QwtCounter*   ct_tol;
      QwtCounter*   ct_constff0;

      QCheckBox*    ck_tinoise;
      QCheckBox*    ck_rinoise;
      QCheckBox*    ck_autoplt;
      QCheckBox*    ck_unifgr;
      QCheckBox*    ck_custgr;
      QCheckBox*    ck_menisc;
      QCheckBox*    ck_bottom;
      QCheckBox*    ck_ranlgr;
      QCheckBox*    ck_soluco;
      QCheckBox*    ck_clipcs;
      QCheckBox*    ck_mcarlo;
      QCheckBox*    ck_iters;
      QCheckBox*    ck_varvbar;
      QCheckBox*    ck_norm;


      QLineEdit*    le_estmemory;
      QLineEdit*    le_iteration;
      QLineEdit*    le_oldvari;
      QLineEdit*    le_newvari;
      QLineEdit*    le_improve;
      QLineEdit*    le_gridreps;

      QTextEdit*    te_status;

      QPushButton*  pb_strtfit;
      QPushButton*  pb_stopfit;
      QPushButton*  pb_plot;
      QPushButton*  pb_save;
      QPushButton*  pb_ldmodel;
      QPushButton*                     pb_showgrid;

   protected:
      US_Help       showHelp;
      QProgressBar* b_progress;

   private slots:
      void optimize_options( void );
      void calculate_norms ( void );
      void uncheck_optimize( int  );
      void checkUniGrid (    bool );
      void checkCusGrid (    bool );
      void checkMeniscus(    bool );
      void checkIterate (    bool );
      void checkLocalUni(    bool );
      void checkRandLoc (    bool );
      void checkSoluCoal(    bool );
      void checkClipLow (    bool );
      void checkMonteCar(    bool );
      void checkRegular (    bool );
      void checkVaryVbar(    bool );
      void grid_change(      void );
      void slim_change(      void );
      void klim_change(      void );
      void kstep_change(     void );
      void start(            void );
      void stop_fit(         void );
      void plot(             void );
      void save(             void );
      void close_all(        void );
      void advanced(         void );
      void load_model(       void );
      int  memory_check(     void );
      void show_grid( void );
      void update_grid_view( void );
      void grid_records_changed( void );
      void update_grid_records( void );
      void check_optimality( void );
      void optimality_progress( int, int );
      void optimality_done( void );
      void stop_optimality( void );
      bool build_grid( QList<QVector<US_Solute>>&, QString& );
      void help     ( void )
      { showHelp.show_help( "manual/2dsa/2dsa_analys.html" ); };
};
#endif

