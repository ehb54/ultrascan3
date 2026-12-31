#ifndef US_HYDRODYN_SAXS_BUFFER_UPTURN_H
#define US_HYDRODYN_SAXS_BUFFER_UPTURN_H

#include "us_hydrodyn_saxs_buffer.h"
#include "us3i_plot.h"
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QCheckBox>
#include <QPushButton>
#include <QTableWidget>
#include <QSplitter>
#include <QCloseEvent>
#include <qwt_plot.h>
#include <qwt_plot_curve.h>
#include <qwt_plot_marker.h>
#include <qwt_plot_grid.h>

#include <map>
#include <vector>

using namespace std;

// SAS Data Utility "Upturn corr": removes a low-q upturn caused by a small amount of large scatterers.
// Each curve's low-q region is fitted, one curve at a time, with a Guinier term for the solute plus a
// large-scatterer term (a Beaucage unified level: a Guinier knee with a power-law tail cut off at the
// solute's size); the fit runs up to q Rg = 1.3 of the solute. A corrected copy has the large-scatterer
// term subtracted up to where it falls below a fraction of the data's errors (the splice), its errors
// include the term's uncertainty (at most the larger of the term and the rest of the intensity; a fit whose term
// uncertainty exceeds half the corrected intensity above the reliable limit is flagged as poorly determined). Where
// the term is too large next to the solute's signal for the
// subtraction to be reliable, the user is asked whether to cut those points or keep them (noted).
// With a common start q set, every copy starts there instead (so a series shares its q range): a curve without an
// upturn is copied unchanged, and the points kept below a curve's reliable limit have their errors increased by how
// far the term exceeds the reliable fraction of the solute's intensity, at most to a multiple of the error at that limit.
// Making the copies can also save a csv file: a row for each curve with the settings, the results and its copy.

class US_EXTERN US_Hydrodyn_Saxs_Buffer_Upturn : public QFrame
{
   Q_OBJECT

   public:
      US_Hydrodyn_Saxs_Buffer_Upturn( US_Hydrodyn_Saxs_Buffer * buffer, QStringList files, QWidget * p = 0 );
      ~US_Hydrodyn_Saxs_Buffer_Upturn();

      struct fit_result
      {
         bool              ok          = false;
         bool              upturn      = false;
         QString           msg;
         double            q_fit_from  = 0e0;
         double            q_fit_to    = 0e0;
         int               npts        = 0;
         double            chi2r       = 0e0;
         vector < double > par;          // fitted parameters, transformed (see the .cpp)
         double            G           = 0e0;   // solute I(0)
         double            Rg          = 0e0;   // solute Rg
         double            Ga          = 0e0;   // large scatterer Guinier amplitude
         double            Ra          = 0e0;   // large scatterer Rg
         double            Ba          = 0e0;   // power-law amplitude
         double            Pa          = 0e0;   // power-law slope
         vector < double > large;        // large-scatterer term on the curve's q grid
         vector < double > large_sd;     // its standard error
         vector < double > solute;       // solute Guinier term
         int               i_reliable  = 0;     // first point the correction is trusted at
         int               i_end       = 0;     // first point not corrected (the splice)
         vector < bool >   sd_bounded;   // the term's SD bounded at that point (by the larger of the term and the rest)
         double            sd_ratio    = 0e0;   // the largest term SD / corrected intensity above the reliable limit
         double            q_sd_ratio  = 0e0;   // its q
         bool              poor        = false; // sd_ratio above 0.5: the fit can not tell the two terms apart
         double            ra_min      = 0e0;   // 1.3 / the first fitted q: the largest Ra whose Guinier region is in the data
         bool              ra_undetermined = false; // with an upturn, Ra above ra_min: its Guinier region below the fitted data
         bool              close       = false; // with an upturn, Ra below 3 Rg: the two terms can not be separated reliably
         int               npar        = 6;     // the fitted parameters: 4 without a power law, 2 without a large scatterer
         QStringList       msg_lines;    // with an upturn, the Result's lines: the outcome, then each note (msg joins them)
      };

   private:
      US_Hydrodyn_Saxs_Buffer *       buffer;
      US_Config *                     USglobal;
      QStringList                     files;
      map < QString, fit_result >     results;

      QLabel *                        lbl_info;
      QLineEdit *                     le_q_from;
      QLineEdit *                     le_qrg;
      QLineEdit *                     le_end_sd;
      QLineEdit *                     le_rel;
      QLineEdit *                     le_start;
      QLineEdit *                     le_sd_max;
      QPushButton *                   pb_fit;
      QTableWidget *                  t_results;
      QSplitter *                     qs_split;                         // the table and the plot
      bool                            split_moved;                      // the handle moved: the table keeps its height
      bool                            split_pending;                    // the table to be fitted to its rows (shown, fit)
      int                             split_width;                      // the table's width when last fitted to its rows
      int                             split_fitted;                     // the table's height then
      QComboBox *                     cmb_curve;
      mQwtPlot *                      plot;
      US_Plot *                       usp_plot;
      QwtPlotGrid *                   grid;
      vector < QwtPlotCurve * >       plot_curves;
      vector < QwtPlotMarker * >      plot_markers;
      QLabel *                        lbl_status;
      QPushButton *                   pb_help;
      QPushButton *                   pb_make;
      QCheckBox *                     cb_csv;                           // make() also saves the csv file
      QString                         csv_file;                         // the last one saved, offered again
      QPushButton *                   pb_close;
      bool                            sizing_table;                     // size_table() running

      void                            setupGUI();
      bool                            fit_one( const QString & file, fit_result & r );
      void                            clear_plot();
      QTableWidgetItem *              cell( const QString & text, bool numeric = true );
      double                          rel_fraction();                   // le_rel, 0.25 when not valid
      double                          splice_factor();                  // le_end_sd, 0.5 when not valid
      bool                            common_start( double & q_start ); // le_start: 0 when empty; false when not valid
      bool                            sd_max_factor( double & k );      // le_sd_max: 0 when empty (no limit); false when not valid
      static QString                  csv_header();
      QString                         csv_results( const QString & file ); // a row's values from the fit, as in the table
      QString                         save_csv( const QStringList & rows ); // asks for the file; the text for the status line

   private slots:
      void                            fit();
      void                            make();
      void                            show_curve( int );
      void                            inputs_changed();
      void                            q_from_changed();
      void                            start_changed();
      void                            help();
      void                            usp_config_plot( const QPoint & );
      void                            size_table();                     // the Result's width; the table's height
      void                            split_handle_moved( int, int );   // by the user
      void                            fit_texts();                      // the wrapped texts' minimum heights

   protected:
      void                            resizeEvent( QResizeEvent * );   // the table follows the window (size_table)
      bool                            event( QEvent * );               // a layout request: fit_texts

   protected slots:
      void                            closeEvent( QCloseEvent * );
};

#endif
