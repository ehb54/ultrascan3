//! \file us_resplot_2d.h
#ifndef US_RESID_PLOT_2D_H
#define US_RESID_PLOT_2D_H

#include "us_dataIO.h"
#include "us_extern.h"
#include "us_help.h"
#include "us_noise.h"
#include "us_plot.h"
#include "us_resids_bitmap.h"
#include "us_species_2d.h"
#include "us_widgets_dialog.h"

#include <QComboBox>
#include <QTabWidget>
#include <QTableWidget>

//! \brief A class to provide a window with experimental/residuals plots

class US_ResidPlot2D : public US_WidgetsDialog
{
   Q_OBJECT

   public:
      //! \brief Residuals plot dialog constructor
      //! \param parent  A pointer to the parent widget of this one
      US_ResidPlot2D( QWidget* = NULL );

      //! \brief Residuals plot dialog for given data (e.g., of one fit task)
      //!
      //! The dialog keeps its own copies of the data, so several may be open
      //! at once; it is deleted when closed.
      //! \param edata     Experimental data that was fitted
      //! \param sdata     Simulated (modeled) data, without noise
      //! \param ti_noise  Fitted time-invariant noise (empty if none)
      //! \param ri_noise  Fitted radially-invariant noise (empty if none)
      //! \param label     Short label for the window titles
      //! \param info      Description shown above the controls
      //! \param spinput   Optional fitted species and dataset for per-species analysis
      US_ResidPlot2D( const US_DataIO::EditedData&,
                      const US_DataIO::RawData&,
                      const QVector<double>&,
                      const QVector<double>&,
                      const QString&,
                      const QString&,
                      const US_Species2DInput& = US_Species2DInput() );

      //! \brief Destructor:  a dialog with its own data closes its bitmap
      ~US_ResidPlot2D();

      //! \brief Return a QwtPlot pointer for the upper plot
      QwtPlot* rp_data_plot1();

      //! \brief Return a QwtPlot pointer for the lower plot
      QwtPlot* rp_data_plot2();

   private:
      QHBoxLayout*  mainLayout;
      QVBoxLayout*  leftLayout;
      QVBoxLayout*  rightLayout;
      QGridLayout*  datctrlsLayout;
      QGridLayout*  resctrlsLayout;
      QVBoxLayout*  buttonsLayout;

      US_Plot*      plotLayout1;
      US_Plot*      plotLayout2;

      bool          have_ed;
      bool          have_sd;
      bool          have_ti;
      bool          have_ri;
      bool          have_bm;
      bool          skip_plot;

      int           dbg_level;

      bool                       own_data;  // Flag: dialog has its own data
      QString                    label;     // Label for window titles
      US_DataIO::EditedData      own_edata; // Own experimental data
      US_DataIO::RawData         own_sdata; // Own simulated data
      US_Noise                   own_ti;    // Own TI noise
      US_Noise                   own_ri;    // Own RI noise
      QList<int>                 own_excl;  // Own excluded scans (none)

      QSize                      p1size;
      QSize                      p2size;

      US_Species2DInput          species_in;
      QVector<double>            own_resid;
      double                     task_rmsd;
      US_SpeciesSim2D*           species_sim;
      QVector<QVector<double>>   species_cols;
      QVector<US_Species2DStats> species_stats;
      bool                       species_ready;

      QTabWidget*                rightTabs;
      QLabel*                    lb_spstatus;
      QLabel*                    lb_sptbl_status;
      QComboBox*                 cb_species;
      QComboBox*                 cb_spmode;
      QLineEdit*                 le_sp_conc;
      QLineEdit*                 le_sp_sigrms;
      QLineEdit*                 le_sp_cancel;
      QLineEdit*                 le_sp_visrms;
      QLineEdit*                 le_sp_ti;
      QLineEdit*                 le_sp_ri;
      QLineEdit*                 le_sp_rmsdwo;
      QTableWidget*              tw_species;

      void                       build_gui( const QString& );
      void                       finish_setup( void );
      void                       update_species_stats( void );
      void                       fill_species_table( void );
      void                       update_mode_controls( void );
      QString                    species_short_desc( int ) const;
      int                        current_spmode( void ) const;

   protected:
      QwtPlot*      data_plot1;
      QwtPlot*      data_plot2;

      US_DataIO::EditedData*      edata;
      US_DataIO::Scan*            escan;
      US_DataIO::RawData*         sdata;
      QList< int >*               excllist;
      US_Noise*                   ri_noise;
      US_Noise*                   ti_noise;
      QPointer< US_ResidsBitmap > resbmap;

      QCheckBox*  ck_plteda;
      QCheckBox*  ck_subtin;
      QCheckBox*  ck_subrin;
      QCheckBox*  ck_pltsda;
      QCheckBox*  ck_addtin;
      QCheckBox*  ck_addrin;
      QCheckBox*  ck_pltres;
      QCheckBox*  ck_plttin;
      QCheckBox*  ck_pltrin;
      QCheckBox*  ck_pltran;
      QCheckBox*  ck_shorbm;

      QLineEdit*  le_vari;
      QLineEdit*  le_rmsd;

   private slots:
      void pedaCheck( bool );
      void stinCheck( bool );
      void srinCheck( bool );
      void psdaCheck( bool );
      void atinCheck( bool );
      void arinCheck( bool );
      void presCheck( bool );
      void ptinCheck( bool );
      void prinCheck( bool );
      void pranCheck( bool );
      void srbmCheck( bool );
      void close_all  ( void );
      void plot_data(   void );
      void plot_edata(  void );
      void plot_rdata(  void );
      void resids_closed(  void );
      void connect_pboxes( bool );
      void species_progress( int, int );
      void species_done( void );
      void species_selected( int );
      void species_mode_changed( int );
      void species_table_row( int, int, int, int );
      void species_table_dblclick( int, int );
};
#endif

