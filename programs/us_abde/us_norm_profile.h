//! \file us_norm_profile.h
//! \brief Contains the declaration of the US_Norm_Profile class and its members.

#ifndef US_NORM_PROFILE_H
#define US_NORM_PROFILE_H

#include "us_settings.h"
#include "us_gui_settings.h"
#include "us_util.h"
#include "us_images.h"
#include "us_widgets.h"
#include "us_plot.h"
#include "us_dataIO.h"
#include "us_minimize.h"
#include "qwt_legend.h"
#include <qwt_scale_div.h>

class US_RunProtocol;   //!< forward decl.; full type only needed in the .cpp

//! \class US_Norm_Profile
//! \brief A class for handling normalization profiles in the analysis.
class US_Norm_Profile : public US_Widgets
{
    Q_OBJECT

    public:
        //! \brief Constructor for the US_Norm_Profile class.
        explicit US_Norm_Profile();
        US_Norm_Profile(QString);

        bool us_auto_mode;
        bool us_auto_mode_report;
        void load_data_auto_report( QMap<QString,QString>& );
        QwtPlot* rp_data_plot();
        QString select_channel_public( int index );
        void set_channels_analytes_pretty_names( QMap< QString, QMap< QString, QString > >& );

        //! \brief ABDE/MWL: read the analytes (& buffer, if used) for one channel's
        //! solution out of a given run protocol. Shared by US_Norm_Profile itself
        //! and by any caller (e.g. US_ReporterGMP) that already has a US_RunProtocol
        //! loaded, so the lookup only has to be implemented once. On any DB/read
        //! error this logs via qDebug() and returns an empty map -- callers should
        //! not assume every channel yields entries (non-MWL channels legitimately
        //! return empty).
        //! \param proto        The run protocol to read channel/solution info from.
        //! \param abde_channame The (sanitized) channel name to look up, e.g. "3A".
        //! \return channel's {"Analyte #1:":pretty_name, ..., "Buffer:":pretty_name} map.
        static QMap< QString, QString > get_channels_analytes_mwl_abde(
                US_RunProtocol& proto, QString abde_channame );

    signals:
        //! \brief Signal emitted when the widget is closed.
        void widgetClosed();
        void abde_to_report( QMap<QString,QString>&);
        void back_to_runManager();
        void pass_channels_info( QStringList& );
        void pass_rmsd_info( QMap< QString, double >& );
        void pass_menisc_info( QMap< QString, double >& );
        void pass_percents_info( QMap< QString, QMap < QString, QMap < QString, double>>>& );
        void pass_data_per_channel( QMap< QString, QMap < QString, QVector<QVector<double>> > >&);
        //! \brief channel -> list of (raw, sanitized) sample keys the user picked in
        //! show_signal_selection_dialog() to appear in the Report's Integration
        //! Results section. A channel missing from the map means "no selection was
        //! recorded" (older saved run, pre-dating this feature) -- callers should
        //! treat that as "show every signal", not as "show none".
        void pass_selected_signals_info( QMap< QString, QStringList >& );
  
    protected:
        //! \brief Override of the close event to emit widgetClosed signal.
        //! \param event The close event.
        void closeEvent(QCloseEvent* event) override;

    private:
        enum PickerState {XRANGE, XNORM, XNONE};

        enum PickerState picker_state;
        QPushButton* pb_load; //!< Button to load data.
        QPushButton* pb_reset; //!< Button to reset the profile.
        QPushButton* pb_close; //!< Button to close the widget.
        QPushButton* pb_save; //!< Button to save the profile.
        QPushButton* pb_save_auto; 

        QLineEdit* le_investigator; //!< Line edit for investigator name.
        QLineEdit* le_runinfo; //!< Line edit for run information.

        US_Disk_DB_Controls* disk_controls; //!< Radiobuttons for disk/db choice.

        US_Plot* usplot; //!< US_Plot object for plotting.
        QwtPlot* plot; //!< QwtPlot object for the main plot.
        QwtPlotGrid* grid; //!< Grid for the QwtPlot.

        int scanid; //!< Scan ID.
        int nscans; //!< Number of scans.
        QStringList filenames; //!< List of filenames.
        QStringList filePaths; //!< List of file paths.
        QStringList selFilenames; //!< List of selected filenames.
        QVector<QVector<double>> xvalues; //!< X values for the plot.
        QVector<QVector<double>> yvalues; //!< Y values for the plot.
        QVector<QVector<double>> xvalues_sel; //!< Selected X values.
        QVector<QVector<double>> midxval_sel; //!< Selected mid X values.
        QVector<QVector<double>> yvalues_sel; //!< Selected Y values.
        QVector<QVector<double>> yvaluesN_sel; //!< Normalized selected Y values.
        QVector<QVector<double>> integral_sel; //!< Selected integral values.
        QVector<QVector<double>> integralN_sel; //!< Normalized selected integral values.
        double x_min_picked = -1; //!< Minimum X value picked.
        double x_max_picked = -1; //!< Maximum X value picked.
        double x_norm = -1; //!< A radial point that normalization occurs based on
        QString channels_ranges;
        QString channels_rmsds;
        QString abde_etype;
        QMap< QString, QMap < QString, QVector<QVector<double>> > > data_per_channel;
        QMap< QString, double > data_per_channel_xnorm;
        QMap< QString, double > data_per_channel_meniscus;
        QMap< QString, double > data_per_channel_rmsd;
        QMap< QString, int > data_per_channel_norm_cb;
        QMap< QString, QMap < QString, double>> data_per_channel_ranges_percents;
        QMap< QString, QMap < QString, double>> data_per_channel_ranges_percents_dna;
        QMap< QString, QMap < QString, QMap < QString, double>>> data_per_channel_ranges_percents_sample;
        QMap< QString, bool > data_per_channel_processed;
        QMap< QString, QString > prot_details;

        //! \brief channel -> list of raw sample keys the user picked (in
        //! show_signal_selection_dialog(), at Save-Profiles time) to appear in
        //! the Report's Integration Results section. A channel absent from this
        //! map (e.g. a run saved before this feature existed) means "no
        //! selection was recorded" -- treat as "show every signal", not "show
        //! none". Populated locally in save_auto() (Analysis stage) and, on
        //! the GMP-report side, by parse_abde_analysis_jsons() reading it back
        //! out of the saved JSON.
        QMap< QString, QStringList > data_per_channel_selected_signals;

        //! \brief channel (e.g. "2A") -> centerpiece sector angle in degrees
        //! (abstractCenterpiece "angle", same source as US_Buoyancy's
        //! alpha_centerpiece). 0 (or absent) means "unknown / non-sectoral":
        //! trapz() then integrates the plain rectangular way (uncorrected).
        QMap< QString, double > data_per_channel_alpha;

        //! \brief Fill data_per_channel_alpha for all loaded channels by
        //! DB lookup: runID/invID -> experiment -> cell/channel -> centerpiece
        //! -> angle. Must run BEFORE the channel combobox is populated, since
        //! that triggers the first trapz(). Logs and leaves angles at 0 on failure.
        void load_centerpiece_angles( QMap<QString,QString>& protocol_details );

        //! \brief channel -> {"Analyte #1:":pretty_name, "Analyte #2:":pretty_name, "Buffer:":..}
        //! Set by US_ReporterGMP (which has DB/solution access) before ABDE plots are
        //! rendered, so plot legends can show human-readable analyte names instead of
        //! the sanitized filename tokens used internally as sample keys.
        QMap< QString, QMap< QString, QString > > channs_analytes_pretty;
 
        QListWidget *lw_inpData; //!< List widget for input data.
        QListWidget *lw_selData; //!< List widget for selected data.

        QPushButton *pb_rmItem; //!< Button to remove an item.
        QPushButton *pb_cleanList; //!< Button to clean the list.
        QPushButton *pb_pick_rp; //!< Button to pick a reference point.
        QPushButton *pb_pick_norm; //!< Button to pick a reference normalization point.
        QCheckBox *ckb_rawData; //!< Checkbox for raw data.
        QCheckBox *ckb_integral; //!< Checkbox for integral.
        QCheckBox *ckb_norm; //!< Checkbox for normalization.
        QCheckBox *ckb_legend; //!< Checkbox for legend.
        QCheckBox *ckb_xrange; //!< Checkbox for X range.
        QCheckBox *ckb_norm_max; //!< Normalize by Maximum.
        QCheckBox *ckb_ranges;
        US_PlotPicker *picker; //!< Plot picker object.

        QStringList channList;
        QComboBox* cb_chann;
        QPushButton *pb_next_chann;
        QPushButton *pb_prev_chann;

        //! \brief Select data for the plot.
        void selectData(void);
        void selectData_auto(void);
        void find_percent_from_range( QString, QString, QString, QString, QVector<double>, QVector< double > );

        //! \brief Plot the selected data.
        void plotData(void);

        //! \brief Perform trapezoidal integration.
        //! \param x X values.
        //! \param y Y values.
        //! \return A map containing the integration results.
        QMap<QString, QVector<double>> trapz(QVector<double> x, QVector<double> y);

        //! \brief Get X limits for the plot.
        //! \param x X values.
        //! \param xmin Minimum X value.
        //! \param xmax Maximum X value.
        //! \param imin Pointer to the minimum index.
        //! \param imax Pointer to the maximum index.
        //! \return QPair of X limits.
        QPair<int, int> getXlimit(QVector<double> x, double xmin, double xmax);

        //! \brief Enable or disable widgets.
        //! \param enable Boolean to enable or disable the widgets.
        void enableWidgets(bool enable);

        //! \brief Look up the human-readable analyte description for a given
        //! channel/sample-key (the sample key is the sanitized filename token
        //! used internally, e.g. "AAV_capsid_-_empty_VP1_VP2_VP3_1_1_10_5_5_50_").
        //! Falls back to returning sample_key unchanged if no match is found.
        QString prettify_sample_name( QString channame, QString sample_key );

        //! \brief At Save-Profiles time (after all channels are confirmed
        //! normalized), let the user pick, per channel, which analyte signal(s)
        //! should appear in the Report's "Integration Results: Fraction of
        //! Total Concentration" section. Defaults every checkbox to checked,
        //! so a user who doesn't touch anything keeps today's "show every
        //! signal" behavior. Options come from data_per_channel_ranges_percents_sample
        //! (already populated during this Analysis session -- no extra DB
        //! round-trip needed), displayed via prettify_sample_name().
        //! \param selected_signals [out] channel -> list of the raw (sanitized)
        //!        sample keys the user left checked. Cleared and (re)filled here.
        //! \return false if the user cancelled -- caller should abort the save.
        bool show_signal_selection_dialog( QMap< QString, QStringList >& selected_signals );

    public slots:
        void load_data_auto( QMap<QString,QString>& );

    private slots:
        //! \brief Slot to load AUC data.
        void slt_loadAUC(void);
        void slt_loadAUC_auto( QMap<QString,QString>& );
        void slt_loadAUC_auto_report(QMap<QString,QString>& );
  //void load_data_auto_report( QMap<QString,QString>& );
        void new_chann_auto   ( int  );
        void next_chann_auto( void );
        void prev_chann_auto( void );
        void save_auto( void );
        bool areAllProcessed_auto( void );
        bool areAllNormalized_auto( QString& );
        int  read_autoflowAnalyisABDEstages_record( QString );
        void revert_autoflowAnalysisABDEstages_record( QString );
        void record_AnalysisABDE_status( QMap<QString,QString> );
        void update_autoflow_record_atAnalysisABDE( void );
        QMap <QString, QString> read_autoflowAnalysisABDE_record( QString );
        void parse_abde_analysis_jsons( QString,
					QMap <QString, QString>&,
					QMap <QString, double>&,
					QMap< QString, int >&,
					QMap< QString, QMap< QString, QMap < QString, double>>>&,
					QMap <QString, double>&,
					QMap <QString, double>&,
					QMap< QString, QStringList >& );

        //! \brief Slot to add or remove an item.
        //! \param item The list widget item.
        void slt_addRmItem(QListWidgetItem *);

        //! \brief Slot to remove an item.
        void slt_rmItem(void);

        //! \brief Slot for input item selection.
        //! \param index The selected index.
        void slt_inItemSel(int index);

        //! \brief Slot for output item selection.
        //! \param index The selected index.
        void slt_outItemSel(int index);

        //! \brief Slot to clean the list.
        void slt_cleanList(void);

        //! \brief Slot to pick two points on the plot.
        void slt_pickRange(void);

        //! \brief Slot to pick a normaling point on the plot.
        void slt_pickPoint(void);
        //void slt_pickPoint_auto(void);

        //! \brief Slot to handle mouse events on the plot.
        //! \param point The point where the mouse event occurred.
        void slt_mouse(const QPointF& point);

        //! \brief Slot to set the X range.
        //! \param state The state of the X range checkbox.
        void slt_xrange(int state);

        //! \brief Slot to toggle the legend.
        //! \param state The state of the legend checkbox.
        void slt_legend(int state);

        //! \brief Slot to toggle the integral.
        //! \param state The state of the integral checkbox.
        void slt_integral(int state);

        //! \brief Slot to toggle the normalization.
        //! \param state The state of the normalization checkbox.
        void slt_norm(int state);
       
        //! \brief Slot to toggle the raw data.
        //! \param state The state of the raw data checkbox.
        void slt_rawData(int state);

        void slt_ranges(int state);

        //! \brief Slot to reset the profile.
        void slt_reset(void);

        //! \brief Slot to save the profile.
        void slt_save(void);

        //! \brief Slot to normalize by maximum peak
        void slt_norm_by_max(int state);
};

#endif // US_NORM_PROFILE_H
