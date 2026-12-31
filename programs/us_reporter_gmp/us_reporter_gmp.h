//! \file us_reporter_gmp.h
#ifndef US_REPORTER_GMP_H
#define US_REPORTER_GMP_H

#include <QJsonArray>
#include <QJsonObject>
#include <QPrinter>

#include "../us_abde/us_norm_profile.h"
#include "../us_ddist_combine/us_ddist_combine.h"
#include "../us_integral/us_integral.h"
#include "../us_pseudo3d_combine/us_pseudo3d_combine.h"
#include "us_ana_profile_loader.h"
#include "us_calc_replicate_group.h"
#include "us_db2.h"
#include "us_extern.h"
#include "us_gmp_progress.h"
#include "us_help.h"
#include "us_passwd.h"
#include "us_plot_control_fem.h"
#include "us_protocol_util.h"
#include "us_report_results.h"
#include "us_resplot_fem.h"
#include "us_run_protocol.h"
#include "us_select_item.h"
#include "us_simparms.h"
#include "us_solution.h"
#include "us_thread_worker.h"
#include "us_widgets.h"

class US_ModelSimulation;

/**
 * @class US_ReporterGMP
 * @brief The US_ReporterGMP class provides functionality for generating GMP reports.
 */
class US_ReporterGMP : public US_Widgets
{
    Q_OBJECT

    public:
        /**
         * @brief Default constructor for US_ReporterGMP.
         */
        US_ReporterGMP();

        /**
         * @brief Constructor for US_ReporterGMP with a specified parameter.
         * @param param The specified parameter
         */
        US_ReporterGMP(QString param);

        /**
         * @brief Constructor for US_ReporterGMP for testing.
         * @param test_params The parameters for testing
         */
        US_ReporterGMP(QMap<QString, QString> test_params);

        /**
         * @brief Function to write GMP report to DB for testing.
         * @param runID The run ID
         * @param protocolID The protocol ID
         * @param invID The investigator ID
         * @param protocolName The protocol name
         * @param esign The electronic signature
         */
        void write_gmp_report_DB_test(QString runID, QString protocolID, int invID, QString protocolName, QString esign);

        QTreeWidget*           genTree       = nullptr;       //!< General report tree
        QTreeWidget*           miscTree      = nullptr;       //!< Miscellaneous report tree
        QTreeWidget*           perChanTree   = nullptr;       //!< Per-channel report tree
        QTreeWidget*           combPlotsTree = nullptr;       //!< Combined plots tree
        bool first_time_gen_tree_build;     //!< Flag for first time general tree build
        bool first_time_misc_tree_build;    //!< Flag for first time miscellaneous tree build
        bool first_time_perChan_tree_build; //!< Flag for first time per-channel tree build

        bool auto_mode;                     //!< Flag for auto mode
        QLabel*                lb_hdr1 = nullptr;             //!< Header label

        US_GmpProgress*        progress_msg = nullptr; //!< The ONE progress dialog (lazily created by
                                                       //!< gmp_progress(); only ever hidden)
        int                    part2_total  = 0;       //!< Report Part 2: number of (triple,model) jobs
        int                    part2_done   = 0;       //!< Report Part 2: jobs started so far

        US_GmpProgress*        gmp_progress( void ); //!< Create-if-needed progress dialog, child of window()
        void                   gmp_stage( int, const QString&, const QString& = QString(),
                                          int = 1 );       //!< Enter report stage 1..4 (see .cpp)
        void                   gmp_busy( const QString& ); //!< Detail text + indeterminate step bar
        void                   gmp_progress_hide( void );  //!< Hide the progress dialog
        int                    count_part2_jobs( void );   //!< Number of (triple,model) simulations Part 2 will run
        US_RunProtocol currProto;           //!< Current run protocol

        QString ap_xml;                     //!< XML string for analysis profile

        US_Norm_Profile*       sdiag_norm_profile = nullptr;
        US_Integral*           sdiag_integral     = nullptr;

        US_Pseudo3D_Combine*   sdiag_pseudo3d = nullptr; //!< Pseudo3D combine dialog
        US_DDistr_Combine*     sdiag_combplot = nullptr; //!< D distribution combine dialog
        US_AnaProfile currAProf;            //!< Current analysis profile
        US_AnaProfile::AnaProf2DSA cAP2;    //!< 2DSA analysis profile
        US_AnaProfile::AnaProfPCSA cAPp;    //!< PCSA analysis profile
        QStringList chndescs;               //!< Channel descriptions
        QStringList chndescs_alt;           //!< Alternative channel descriptions
        QList<int> analysis_runs;           //!< Analysis runs  
        QList<int> report_runs;             //!< Report runs
        QMap<QString, QMap<QString, US_ReportGMP>> ch_reports; //!< Channel reports
        QMap<QString, QMap<QString, US_ReportGMP>> ch_reports_internal; //!< Internal channel reports
        QMap<QString, QList<double>> ch_wvls; //!< Channel wavelengths
        QList<int> scan_excl_beg;
        QList<int> scan_excl_nth;
        QList<int> scan_excl_end;

        QList<int> replicates;              //!< Replicate list
        QMap<int, QStringList> replicates_to_channdesc; //!< Replicate to channel descriptions map
        QMap<QString, QStringList> channdesc_to_overlapping_wvls; //!< Channel descriptions to overlapping wavelengths map

        QPointer<US_ResidPlotFem> resplotd;    //!< Residual plot dialog
        QPointer<US_PlotControlFem> eplotcd;     //!< Plot control dialog

        struct GenReportMaskStructure
        {
            QMap<QString, bool> ShowReportParts;          //!< Map of report parts to show
            QMap<QString, QString> ShowSolutionParts;     //!< Map of solution parts to show
            QMap<QString, QString> ShowAnalysisGenParts;  //!< Map of general analysis parts to show
            QMap<QString, QString> ShowAnalysis2DSAParts; //!< Map of 2DSA analysis parts to show
            QMap<QString, QString> ShowAnalysisPCSAParts; //!< Map of PCSA analysis parts to show
            int has_anagen_items;                         //!< Flag for general analysis items
            int has_ana2dsa_items;                        //!< Flag for 2DSA analysis items
            int has_anapcsa_items;                        //!< Flag for PCSA analysis items
        };

        GenReportMaskStructure genMask_edited; //!< Edited general report mask structure

        struct PerChanReportMaskStructureABDE
        {
	  QMap<QString, bool> ShowChannelParts;
	  QMap<QString, QMap<QString, QString>> ShowChannelItemParts;
	};
  
        struct PerChanReportMaskStructure
        {
            QMap<QString, bool> ShowChannelParts; //!< Map of channel parts to show

            // triple_name -> model -> feature -> value [Exp. Duration, Intensity, RMSD, Integration Results, Tot. Conc.]
            QMap<QString, QMap<QString, QMap<QString, QString>>> ShowTripleModelParts; //!< Map of triple model parts to show
            QMap<QString, QMap<QString, int>> has_tripleModel_items;                   //!< Map of triple model items

            // triple_name -> model -> feature -> value [All types of plots]
            QMap<QString, QMap<QString, QMap<QString, QString>>> ShowTripleModelPlotParts; //!< Map of triple model plot parts to show
            QMap<QString, QMap<QString, int>> has_tripleModelPlot_items;                   //!< Map of triple model plot items

            // triple_name -> model -> feature -> value [All types of pseudo distr.]
            QMap<QString, QMap<QString, QMap<QString, QString>>> ShowTripleModelPseudo3dParts; //!< Map of triple model pseudo3d parts to show
            QMap<QString, QMap<QString, int>> has_tripleModelPseudo3d_items;                   //!< Map of triple model pseudo3d items

            // Individual Combined Plots
            QMap<QString, QMap<QString, QMap<QString, QString>>> ShowTripleTypeModelRangeIndividualCombo; //!< Map of individual combined plots
            QMap<QString, QMap<QString, int>> has_tripleModelIndCombo_items;                               //!< Map of triple model individual combined items
        };

        PerChanReportMaskStructureABDE perChanMask_edited_abde;

        //! VELOCITY-MWL per-channel mask: same shape as ABDE's
        //! (channel -> on/off; channel -> feature -> "0"/"2")
        typedef PerChanReportMaskStructureABDE PerChanReportMaskStructureVelMwl;
        PerChanReportMaskStructureVelMwl       perChanMask_edited_velmwl;
        PerChanReportMaskStructure perChanMask_edited; //!< Edited per-channel report mask structure

        struct CombPlotsReportMaskStructure
        {
            QMap<QString, int> ShowCombPlotsTypes; //!< Map of combined plots types to show

            // type (s,D,..) -> model -> yes/no
            QMap<QString, QMap<QString, QString>> ShowCombPlotParts; //!< Map of combined plot parts to show

            int has_combo_plots; //!< Flag for combined plots
        };

        CombPlotsReportMaskStructure combPlotsMask_edited; //!< Edited combined plots report mask structure

        struct MiscReportMaskStructure
        {
            QMap<QString, bool> ShowMiscParts; //!< Map of miscellaneous parts to show
        };

        MiscReportMaskStructure miscMask_edited; //!< Edited miscellaneous report mask structure

        QString JsonMask_gen_loaded;     //!< Loaded general JSON mask
        QString JsonMask_perChan_loaded; //!< Loaded per-channel JSON mask

        bool GMP_report;                 //!< Flag for GMP report
        bool                    report_published      = false; //!< write_gmp_report_DB stored the report
        bool                    report_already_stored = false; //!< another session had already stored it

        US_Plot*                plotLayout1 = nullptr; //!< Plot layout 1
        US_Plot*                plotLayout2 = nullptr; //!< Plot layout 2

        // Widgets
        QwtPlot*                data_plot1 = nullptr; //!< Data plot 1
        QwtPlot*                data_plot2 = nullptr; //!< Data plot 2

        //! Headless historical report: every dialog becomes a recorded failure, and the database is never written.
        void                    enable_historical();
        //! Headless capture of a live run awaiting custom report input: reads the run from autoflow and
        //! writes the report bundle to report_bundle_dir instead of storing it.
        void                    enable_capture();
        //! Headless publication of a live standard run at REPORT: dialogs are recorded failures as in a historical
        //! report, and the finished report is published for the run's owner \a ownerID, the one write it makes.
        void                    enable_publish( int ownerID );
        QJsonObject             publish_receipt;                                                       //!< The publication's receipt when it was published
        bool                    historical_failed( void ) const { return !historical_failures.isEmpty(); } //!< A dialog was shown during a historical report
        bool                    eventFilter( QObject*, QEvent* ) override;                       //!< Records and closes dialogs
        QJsonArray              historical_failures;                                                  //!< Dialogs shown during a historical report
        QJsonObject             historical_manifest;                                                  //!< Protocol and profile a historical report read
        QJsonArray              historical_triples;                                                   //!< Data and model each simulation used

     private:
        friend class US_ReporterHistorical;
        bool                    historical_mode  = false; //!< Headless historical report: outputs only
        bool                    capture_mode     = false; //!< Headless capture of a live run's custom report input
        bool                    publish_mode     = false; //!< Headless publication of a live standard run
        int                     publish_owner    = 0;     //!< The run's owner, who a publication is made for
        bool                    publish_session_checked = false; //!< The calculation's session was checked and ended before publishing
        void                    publish_report_DB( const QString& filename, const QString& filename_pdf, const QString& html_filePath,
                                                   const QString& results_filePath ); //!< The headless publication
        QString                 custom_state;             //!< gmp_custom_report_state's state; empty when not read
        QString                 historical_stage;         //!< Title of the report stage in progress
        void                    historical_note_inputs( const QMap<QString, QString>& ); //!< Records the data and model a simulation used
        void                    historical_missing( const QString& input, const QString& detail ); //!< Records an input the run needs and the database does not have
        QJsonObject json;                         //!< JSON object
        QMap<QString, QTreeWidgetItem*> topItem;  //!< Map of top items
        QMap<QString, QTreeWidgetItem*> solutionItem; //!< Map of solution items
        QMap<QString, QTreeWidgetItem*> analysisItem; //!< Map of analysis items
        QMap<QString, QTreeWidgetItem*> analysisGenItem; //!< Map of general analysis items
        QMap<QString, QTreeWidgetItem*> analysis2DSAItem; //!< Map of 2DSA analysis items
        QMap<QString, QTreeWidgetItem*> analysisPCSAItem; //!< Map of PCSA analysis items
        QStringList topLevelItems;                     //!< List of top-level items

        QStringList solutionItems;             //!< List of solution items
        QStringList solutionItems_vals;        //!< List of solution item values

        QStringList analysisItems;             //!< List of analysis items

        QStringList analysisGenItems;          //!< List of general analysis items
        QStringList analysisGenItems_vals;     //!< List of general analysis item values

        QStringList analysis2DSAItems;         //!< List of 2DSA analysis items
        QStringList analysis2DSAItems_vals;    //!< List of 2DSA analysis item values

        QStringList analysisPCSAItems;         //!< List of PCSA analysis items
        QStringList analysisPCSAItems_vals;    //!< List of PCSA analysis item values

        // Miscellaneous tree masks
        QMap<QString, QTreeWidgetItem*> miscItem; //!< Map of miscellaneous items
        QStringList miscTopLevelItems;            //!< List of miscellaneous top-level items

        // Per-channel report masks
        QMap<QString, QTreeWidgetItem*> chanItem;               //!< Map of channel items
        QMap<QString, QTreeWidgetItem*> tripleItem;             //!< Map of triple items
        QMap<QString, QTreeWidgetItem*> tripleModelItem;        //!< Map of triple model items
        QMap<QString, QTreeWidgetItem*> tripleMaskItem;         //!< Map of triple mask items
        QMap<QString, QTreeWidgetItem*> tripleMaskPlotItem;     //!< Map of triple mask plot items
        QMap<QString, QTreeWidgetItem*> tripleMaskPseudoItem;   //!< Map of triple mask pseudo items
        QMap<QString, QTreeWidgetItem*> tripleMaskIndComboPlotItem; //!< Map of triple mask individual combined plot items

        // Combined plots masks
        QMap<QString, QTreeWidgetItem*> topItemCombPlots; //!< Map of top items for combined plots
        QMap<QString, QTreeWidgetItem*> ItemCombPlots;    //!< Map of items for combined plots

        QList<QStringList> gmpReportsDBdata; //!< GMP reports DB data
        QList<QStringList> autoflowdata;     //!< Autoflow data
        US_SelectItem*                  pdiag_autoflow    = nullptr; //!< Autoflow select item dialog
        US_SelectItem*                  pdiag_autoflow_db = nullptr; //!< Autoflow select item dialog for DB

        QString html_assembled;              //!< Assembled HTML string
        US_ReportResults                report_results;              //!< Results of the report, stored as JSON
        QByteArray                      report_results_json;         //!< report_results as saved, once the PDF is written
        QString report_marked_html; //!< the report HTML with its section markers, once the PDF is written
        QString report_bundle_dir;  //!< where to write the report bundle; empty for none
        bool results_storable = false; //!< The database has the results procedures (checked when a report starts)
        int custom_template_version = 0; //!< the run's pending custom layout; 0 for the standard report
        int custom_input_id = 0;         //!< the run's captured input that a new capture replaces; 0 for none
        bool custom_prepared = false;    //!< the run's input was captured for the LIMS
        QMap<QString, QString>
                integration_model_guids;     //!< Model GUID behind each stored integration value, by channel, wavelength and method
        QString html_failed;                 //!< Failed HTML string
        QString html_general;                //!< General HTML string
        QString html_lab_rotor;              //!< Lab rotor HTML string
        QString html_operator;               //!< Operator HTML string
        QString html_speed;                  //!< Speed HTML string
        QString html_cells;                  //!< Cells HTML string
        QString html_solutions;              //!< Solutions HTML string
        QString html_optical;                //!< Optical HTML string
        QString html_ranges;                 //!< Ranges HTML string
        QString html_scan_count;             //!< Scan count HTML string
        QString html_analysis_profile;       //!< Analysis profile HTML string
        QString html_analysis_profile_2dsa;  //!< 2DSA analysis profile HTML string
        QString html_analysis_profile_pcsa;  //!< PCSA analysis profile HTML string

        US_Help showHelp;                    //!< Help display object

        QPushButton*                    pb_download_report  = nullptr; //!< Download report button
        QPushButton*                    pb_gen_report       = nullptr; //!< Generate report button
        QPushButton*                    pb_view_report      = nullptr; //!< View report button
        QPushButton*                    pb_view_report_db   = nullptr; //!< View report from DB button
        QPushButton*                    pb_view_report_auto = nullptr; //!< View auto report button
        QPushButton*                    pb_select_all       = nullptr; //!< Select all button
        QPushButton*                    pb_unselect_all     = nullptr; //!< Unselect all button
        QPushButton*                    pb_expand_all       = nullptr; //!< Expand all button
        QPushButton*                    pb_collapse_all     = nullptr; //!< Collapse all button
        QPushButton*                    pb_help             = nullptr; //!< Help button
        QPushButton*                    pb_close            = nullptr; //!< Close button
        QLineEdit*                      le_loaded_run       = nullptr; //!< Loaded run line edit
        QLineEdit*                      le_loaded_run_db    = nullptr; //!< Loaded run DB line edit

        QTextEdit*                      te_fpath_info    = nullptr; //!< File path info text edit
        QTextEdit*                      te_fpath_info_db = nullptr; //!< File path info DB text edit

        QString AProfileGUID;                //!< Analysis profile GUID
        QString ProtocolName_auto;           //!< Auto protocol name
        QString AutoflowID_auto;             //!< Auto autoflow ID
        QString FullRunName_auto;            //!< Auto full run name
        int invID;                           //!< Investigator ID
        QString runID;                       //!< Run ID
        QString runName;                     //!< Run name
        QString filePath;                    //!< File path
        QString filePath_db;                 //!< File path for DB
        QString FileName;                    //!< File name
        QString intensityID;                 //!< Intensity ID
        QString analysisIDs;                 //!< Analysis IDs
        QString autoflowStatusID;            //!< Autoflow status ID
        QString optimaName;                  //!< Optima name
        QString dataSource;
        bool    simulatedData;
        QString expType;
        QStringList abde_channList;
        QMap<QString, QString >prot_details_at_report;
        QMap< QString, QMap < QString, QMap < QString, double>>> abde_ranges_percents;
        QMap< QString, double > abde_rmsd;
        QMap< QString, double > abde_menisc;
        QMap<QString, QString > abde_plots_filenames;
        QMap< QString, QMap < QString, QVector<QVector<double>> > > abde_data_per_channel;
        //! \brief channel -> list of raw sample keys the user picked (at
        //! Save-Profiles time, in the Analysis stage) to appear in this
        //! channel's Integration Results section. A channel missing from this
        //! map means no selection was recorded (older saved run) -- treated
        //! as "show every signal" in assemble_distrib_ABDE_html().
        QMap< QString, QStringList > abde_selected_signals;
  
        QString current_date;                //!< Current date

        QString duration_str;                //!< Duration string
        QString delay_stage_str;             //!< Delay stage string
        QString total_time_str;              //!< Total time string

        QString delay_uvvis_str;             //!< UVVIS delay string
        QString scanint_uvvis_str;           //!< UVVIS scan interval string
        QString delay_int_str;               //!< Intensity delay string
        QString scanint_int_str;             //!< Intensity scan interval string

        int ncells_used;                     //!< Number of cells used
        int nsol_channels;                   //!< Number of solution channels
        int nchan_optics;                    //!< Number of optical channels
        int nchan_ranges;                    //!< Number of channel ranges

        QString editing_time_abde;
        QString                                                     editing_time_velmwl; //!< VELOCITY-MWL: time of data editing

        //! VELOCITY-MWL: Approved channels (e.g. "2A") having recorded 2DSA-IT
        //! models; filled by read_velmwl_channels() from autoflowAnalysisVelMwl
        QStringList                                                 velmwl_channList;
        QMap<QString, QStringList>                                  velmwl_chan_species; //!< channel -> species names (S1, S2, ...)
        QMap<QString, QStringList>                                  velmwl_chan_guids;   //!< channel -> modelGUIDs (same order)
        QMap<QString, QString>                                      velmwl_chan_fname;   //!< channel -> filename recorded at Accept
        QMap<QString, QStringList>                                  velmwl_chan_selected_species; //!< channel -> species chosen for
                                                                                                  //!< Integration Results; channel
                                                                                                  //!< absent = show all
        QString analysis_time_abde;
        QString                                                     analysis_time_velmwl;

        QVector<QString> Array_of_triples;   //!< Array of triples
        QVector<QString> Array_of_tripleNames; //!< Array of triple names
        QMap<QString, QStringList> Triple_to_Models; //!< Triple to models map
        QMap<QString, QStringList> Triple_to_ModelsMissing; //!< Triple to missing models map
        QMap<QString, QString> Triple_to_FailedStage; //!< Triple to failed stage map
        QMap<QString, QMap<QString, QString>> Triple_to_ModelsDesc; //!< Triple to models description map
        QMap<QString, QMap<QString, QString>> Triple_to_ModelsDescGuid; //!< Triple to models description GUID map

        QStringList droppedTriplesList; //!< List of dropped triples

        QMap<QString, QString> triple_info_map; //!< Triple info map
        QString currentTripleName; //!< Current triple name

        QMap<QString, QString> intensityRIMap; //!< Intensity RI map
        QMap<QString, QMap<QString, QString>> comboPlotsMap; //!< Combined plots map
        QMap<QString, int> comboPlotsMapTypes; //!< Combined plots types map
        QMap<QString, QMap<QString, QMap<QString, bool>>> indComboPlotsMapTripleTypeRangeBool; //!< Individual combined plots map
        QMap<QString, QStringList> CombPlots_Type_to_Models; //!< Combined plots type to models map
        QMap<QString, QString> eSign_details; //!< Electronic signature details

        QMap<QString, QStringList> CombPlotsParmsMap; //!< Combined plots parameters map
        QMap<QString, QList<QColor>> CombPlotsParmsMap_Colors; //!< Combined plots parameters colors map

        void get_current_date(void); //!< Get the current date
        void format_needed_params(void); //!< Format needed parameters
        void                                              assemble_pdf( US_GmpProgress* );   //!< Assemble PDF
        void add_solution_details(const QString, const QString, QString&); //!< Add solution details
        void assemble_parts(QString&); //!< Assemble parts
        int                    list_all_gmp_reports_db( QList<QStringList>&, IUS_DB2* ); //!< List all GMP reports from DB
        int list_all_autoflow_records(QList<QStringList>&); //!< List all autoflow records
        QMap<QString, QString> read_autoflow_record(int); //!< Read autoflow record
        void write_pdf_report(void); //!< Write PDF report
        void remove_files_by_mask(QString, QStringList); //!< Remove files by mask
        void write_gmp_report_DB(QString, QString); //!< Write GMP report to DB
        void read_custom_report_state(); //!< Sets custom_template_version and custom_input_id
        void prepare_custom_report(const QString& bundleDir); //!< Captures a custom run's input for the LIMS
        bool                   results_procedures_exist( void );      //!< Whether the database has the results procedures
        QString display_scan_excls( QList<int>, QList<int>, QList<int>, int, bool&, QString );
        
        void assemble_user_inputs_html(void); //!< Assemble user inputs in HTML
        void user_interactions_analysis( QString, QString );
        void user_interactions_analysis_abde( QString, QString );
        void                   user_interactions_analysis_velmwl( QString, QString );

        void assemble_run_details_html(void); //!< Assemble run details in HTML
        int                    get_expID_by_runID_invID( IUS_DB2*, QString ); //!< Get experiment ID by run ID and investigator ID
        double                 get_loading_volume( int, const QString& );     //!< Get loading volume

        void                   read_autoflowStatus_record( QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString&,
                                                           QString& ); //!< Read autoflow status record (last 2:
                                                                       //!< analysisVelMwl json/ts)
        QMap<QString, QMap<QString, QString>> parse_autoflowStatus_json(const QString, const QString); //!< Parse autoflow status JSON
        QMap<QString, QString> parse_autoflowStatus_analysis_json(const QString); //!< Parse autoflow status analysis JSON

        void read_reportLists_from_aprofile(QStringList&, QStringList&); //!< Read report lists from analysis profile
        bool readReportLists(QXmlStreamReader&, QMap<QString, QString>&, QMap<QString, QString>&); //!< Read report lists
        QStringList buildDroppedTriplesList( IUS_DB2*, QMap<QString, QString> ); //!< Build dropped triples list

        //! \brief Read protocol and report masks
        //! \returns false if the analysis profile cannot be used
        bool        read_protocol_and_reportMasks( void );
        void        report_load_refused();                                  //!< Offer to load the automatic report's run again
        QMap<QString, QString> read_autoflowIntensity( QString, IUS_DB2* ); //!< Read autoflow intensity
        QMap<QString, QString> read_autoflowGMPReportEsign_record(
           IUS_DB2* ); //!< Read autoflow GMP report electronic signature record
        QString get_assigned_oper_revs(QJsonDocument); //!< Get assigned operator revisions
        void parse_gen_mask_json(const QString); //!< Parse general mask JSON
        QMap<QString, QMap<QString, QString>> parse_comb_plots_json(const QString); //!< Parse combined plots JSON
        QMap<QString, QString> parse_models_desc_json(const QString, const QString); //!< Parse models description JSON

        void get_item_childs(QList<QTreeWidgetItem*>&, QTreeWidgetItem*); //!< Get item children
        void build_genTree(void); //!< Build general tree
        void build_miscTree(void); //!< Build miscellaneous tree
        void build_perChanTree(void); //!< Build per-channel tree
        bool                                  build_perChanTree_abde( void ); //!< Build per-channel tree
        void    build_perChanTree_velmwl( void ); //!< Build per-channel tree: VELOCITY-MWL (Integral plots)
        bool    read_velmwl_channels( void );     //!< Read Approved channels & model
                                                  //!< GUIDs from autoflowAnalysisVelMwl
        void build_combPlotsTree(void); //!< Build combined plots tree
        void gui_to_parms(void); //!< Convert GUI to parameters

        void get_children_to_json(QString&, QTreeWidgetItem*); //!< Get children to JSON
        QString tree_to_json(QMap<QString, QTreeWidgetItem*>); //!< Convert tree to JSON
        void parse_edited_gen_mask_json(const QString, GenReportMaskStructure&); //!< Parse edited general mask JSON
        void parse_edited_perChan_mask_json(const QString, PerChanReportMaskStructure&); //!< Parse edited per-channel mask JSON
        void parse_edited_perChan_mask_json_abde(const QString, PerChanReportMaskStructureABDE&);
        void    parse_edited_perChan_mask_json_velmwl( const QString, PerChanReportMaskStructureVelMwl& );
        void parse_edited_combPlots_mask_json(const QString, CombPlotsReportMaskStructure&); //!< Parse edited combined plots mask JSON
        void parse_edited_misc_mask_json(const QString, MiscReportMaskStructure&); //!< Parse edited miscellaneous mask JSON

        bool model_exists; //!< Flag for model existence

        QVector<US_DataIO::RawData> rawData; //!< Raw data vector
        QVector<US_DataIO::EditedData> editedData; //!< Edited data vector

        QVector<US_SimulationParameters::SpeedProfile> speed_steps; //!< Speed steps

        US_DataIO::EditedData* edata; //!< Edited data
        US_DataIO::RawData* rdata; //!< Raw data
        US_DataIO::RawData* sdata; //!< Simulation data

        US_ModelSimulation*                            simrun = nullptr; //!< Simulation runner

        US_DataIO::RawData wsdata; //!< Workspace data


        /**
         * @class ModelDesc
         * @brief Class to hold model descriptions.
         */
        class ModelDesc
        {
            public:
                QString description; //!< Full model description
                QString baseDescr; //!< Base analysis-set description
                QString fitfname; //!< Associated fit file name
                QString modelID; //!< Model DB ID
                QString modelGUID; //!< Model GUID
                QString filepath; //!< Full path model file name
                QString editID; //!< Edit parent DB ID
                QString editGUID; //!< Edit parent GUID
                QString antime; //!< Analysis date & time (yymmddHHMM)
                QDateTime lmtime; //!< Record last modified date & time
                double variance; //!< Variance value
                double meniscus; //!< Meniscus radius value
                double bottom; //!< Bottom radius value

                /**
                 * @brief Less than operator to enable sort.
                 * @param md The ModelDesc object to compare with
                 * @return True if this object is less than the given object
                 */
                bool operator<(const ModelDesc& md) const { return (description < md.description); }
        };

        /**
         * @class NoiseDesc
         * @brief Class to hold noise descriptions.
         */
        class NoiseDesc
        {
            public:
                QString description; //!< Full noise description
                QString baseDescr; //!< Base analysis-set description
                QString noiseID; //!< Noise DB ID
                QString noiseGUID; //!< Noise GUID
                QString filepath; //!< Full path noise file name
                QString modelID; //!< Model parent DB ID
                QString modelGUID; //!< Model parent GUID
                QString antime; //!< Analysis date & time (yymmddHHMM)

                /**
                 * @brief Less than operator to enable sort.
                 * @param nd The NoiseDesc object to compare with
                 * @return True if this object is less than the given object
                 */
                bool operator<(const NoiseDesc& nd) const { return (description < nd.description); }
        };

        QVector<double> v_meni; //!< Meniscus vector
        QVector<double> v_bott; //!< Bottom vector
        QVector<double> v_rmsd; //!< RMSD vector

        QString filedir; //!< File directory
        QString fname_load; //!< File name to load
        QString fname_edit; //!< Edit file name
        QStringList edtfiles; //!< Edit files list
        int nedtfs; //!< Number of edit files
        int ix_best; //!< Best index
        int ix_setfit; //!< Set fit index
        bool have3val; //!< Flag for having 3 values
        bool bott_fit; //!< Flag for bottom fit
        int idEdit; //!< Edit ID

        double fit_xvl; //!< Fit x value for 2D data
        double f_meni; //!< Meniscus value for 3D data
        double f_bott; //!< Bottom value for 3D data

        double dy_global; //!< Global y value
        double miny_global; //!< Global minimum y value
        QString tripleInfo; //!< Triple information

        int eID_global; //!< Global experiment ID
        QString eID_updated; //!< Updated experiment ID

        US_Model model; //!< Model
        US_Model model_loaded; //!< Loaded model
        US_Model model_used; //!< Used model

        US_Noise ri_noise; //!< RI noise
        US_Noise ti_noise; //!< TI noise
        QString                   noise_problem; //!< Why the current model's noise was not loaded, for the report
        QList<int> excludedScans; //!< Excluded scans list
        US_Solution solution_rec; //!< Solution record

        US_Math2::SolutionData solution; //!< Solution data
        QVector<QVector<double>> resids; //!< Residuals vector

        US_SimulationParameters   simparams; //!< Simulation parameters


        double density; //!< Density
        double viscosity; //!< Viscosity
        double vbar; //!< Vbar
        double compress; //!< Compressibility

        QString svbar_global; //!< Global svbar

        bool manual; //!< Manual flag
        bool dataLoaded; //!< Data loaded flag
        bool haveSim; //!< Have simulation flag
        bool dataLatest; //!< Data latest flag
        bool buffLoaded; //!< Buffer loaded flag
        bool cnstvb; //!< Constant vbar flag
        bool cnstff; //!< Constant f/f0 flag
        bool exp_steps; //!< Experimental steps flag
        bool dat_steps; //!< Data steps flag
        bool                      abde_report_valid = false;
        bool                      report_aborted = false; //!< User aborted a simulation; stop the report
        QStringList               unsaved_plots;          //!< Plot files an autoflow report could not write
        bool is_dmga_mc; //!< DMGA Monte Carlo flag

        QMap<QString, QString> adv_vals; //!< Advanced values map

        int dbg_level; //!< Debug level
        int nthread; //!< Number of threads
        int scanCount; //!< Scan count

        QPoint rpd_pos; //!< Residuals plot position
        QString FileName_parsed; //!< Parsed file name

        QString rmsd_global; //!< Global RMSD

        bool                      simulate_triple( const QString, QString ); //!< Simulate triple; false on load failure or abort
        void        report_generation_aborted();       //!< Tell the user the report was aborted and offer to generate it again
        bool loadData(QMap<QString, QString>&); //!< Load data
        bool loadModel(QMap<QString, QString>&); //!< Load model
        bool        loadNoises( const QMap<QString, QString>& ); //!< Load noises

        bool        simulateModel( QMap<QString, QString>& );    //!< Simulate model; false if the user aborts
        void adjustModel(void); //!< Adjust model

        QStringList scan_dbase_models(QStringList); //!< Scan database models

        QString html_header(QString, QString, US_DataIO::EditedData*); //!< Generate HTML header
        QString html_header_abde(QString, QString, QString); //!< Generate HTML header
        QString distrib_info(QMap<QString, QString>&); //!< Generate distribution information
        QString distrib_info_abde( QString& ); //!< Generate distribution information
        //NOTE: analyte/buffer lookup for a channel now lives in
        //US_Norm_Profile::get_channels_analytes_mwl_abde() (shared with the
        //Analysis-stage ABDE flow) -- call that instead of a local copy here.
        QString prettify_abde_sample_name( QMap< QString, QString >& channs_analytes_buffers, QString sample_key );
  
        QString calc_replicates_averages(void); //!< Calculate replicates averages
        QString get_replicate_group_number(QString); //!< Get replicate group number
        US_Calc::Gmp::ReplicateGroupResult get_replicate_group_results( US_ReportGMP::ReportItem,
                                                                        QString,
                                                                        QStringList,
                                                                        int ); //!< Get replicate group results
        void assemble_replicate_av_integration_html(void); //!< Assemble replicate average integration HTML
        bool triple_exist_inMWL( QString );
        
        QString get_filename(QString); //!< Get file name

     public slots:
        void resplot_done(void); //!< Slot for residuals plot done
        void update_progress(int); //!< Slot for updating progress

    public slots:
        void loadRun_auto(QMap<QString, QString>&); //!< Load run automatically
        void reset_report_panel(void); //!< Reset report panel

    private slots:
        void check_failed_triples(void); //!< Check failed triples
        QMap<QString, QString> read_autoflowAnalysis_record( IUS_DB2*, const QString& ); //!< Read autoflow analysis record
        QMap<QString, QString> read_autoflowAnalysisHistory_record( IUS_DB2*,
                                                                    const QString& ); //!< Read autoflow analysis history record
        void check_models(int); //!< Check models
        void check_for_missing_models(void); //!< Check for missing models
        void check_for_dropped_triples(void); //!< Check for dropped triples
        QString compose_html_failed_stage_missing_models(void); //!< Compose HTML for failed stage with missing models
        QString missing_models_msg(void); //!< Generate missing models message
        void view_report(void); //!< View report
        void view_report_db(void); //!< View report from DB
        void load_gmp_report_db(void); //!< Load GMP report from DB
        void load_gmp_run(void); //!< Load GMP run
        void generate_report(void); //!< Generate report
        void changedItem(QTreeWidgetItem*, int); //!< Handle item change
        void select_all(void); //!< Select all items
        void unselect_all(void); //!< Unselect all items
        void expand_all(void); //!< Expand all items
        void collapse_all(void); //!< Collapse all items

        void show_results(QMap<QString, QString>&); //!< Show results
        void calc_residuals(void); //!< Calculate residuals
        void assemble_distrib_html(QMap<QString, QString>&); //!< Assemble distribution HTML
        void assemble_distrib_ABDE_html( QString& ); //!< Assemble distribution HTML
        void                   assemble_plots_html( QStringList, QString = QString( "" ) ); //!< Assemble plots HTML
        void plotres(QMap<QString, QString>&); //!< Plot residuals
        void plot_pseudo3D(QString, QString); //!< Plot pseudo 3D
        //! VELOCITY-MWL: per-channel "VELOCITY-MWL Analysis" report section
        //! (integration results vs. analysis-profile report items,
        //! distributions, Integral plots), from recorded 2DSA-IT model GUIDs
        void                   process_velmwl_analysis( void );
        int                    load_velmwl_models( const QString&, QList<US_Model>&,
                                                   QStringList& );      //!< load channel's species models by GUID
        QString                abde_criteria_wavelength( const QString& ); //!< wavelength holding a channel's ABDE/MWL report items
        US_ReportGMP*          velmwl_channel_report( const QString& ); //!< channel's report (1st wavelength) from the
                                                                        //!< analysis profile
        QString                html_header_velmwl( QString, QString,
                                    QString ); //!< HTML header of the VELOCITY-MWL section
        QString                distrib_info_velmwl( const QString&,
                                                    const QList<US_Model>&,
                                                    const QStringList&,
                                                    bool );               //!< Timestamps, species, integration results
        bool modelGuidExistsForStage(QString, QString); //!< Check if model GUID exists for stage
        bool modelGuidExistsForStage_ind(QString, QString, QString); //!< Check if model GUID exists for stage (individual)
        void process_combined_plots(QString); //!< Process combined plots
        void process_combined_plots_individual(QString, QString); //!< Process combined plots (individual)
        QMap< QString, QStringList > find_sim_ranges( QString, QString );
        bool isCustomGidModel( QString );
        QString convert_ranges( QStringList, double );
        void convert_ranges_global( QMap<QString,QString>&, double );
        bool                         process_abde_plots( void );
        void get_abde_channels( QStringList& );
        void get_abde_rmsds(QMap< QString, double >&);
        void get_abde_menisc(QMap< QString, double >&);
        void get_abde_percents( QMap< QString, QMap < QString, QMap < QString, double>>>& );
        void get_abde_data_per_channel(QMap< QString, QMap < QString, QVector<QVector<double>> > >&);
        void get_abde_selected_signals( QMap< QString, QStringList >& );

        QMap<QString, QString> read_autoflowGMPReportEsign_record(QString); //!< Read autoflow GMP report electronic signature record
        void get_assigned_oper_revs(QJsonDocument, QStringList&); //!< Get assigned operator revisions


        /**
         * @brief Return the family name of the font that must be used for the
         *        GMP report body text ("DejaVu Sans") and the fixed-width
         *        sections ("DejaVu Sans Mono"). The font is loaded once, from
         *        a copy shipped with the application, so that report
         *        pagination is deterministic and identical across OS/distro
         *        installs (Ubuntu, Oracle Linux, etc.) regardless of what
         *        that system's fontconfig resolves "sans-serif" / "monospace"
         *        to. Falls back to requesting the family by name (best
         *        effort) if the embedded font file cannot be found/loaded.
         * @param monospace If true, return the fixed-width report font;
         *        otherwise the regular body font.
         * @return The resolved, guaranteed-available font family name.
         */
        static QString reportFontFamily(bool monospace = false);

        /**
         * @brief Report a plot file that could not be written.
         *
         * Interactive reports show a warning; autoflow reports log it and list the
         * file in the message shown when the report is complete.
         * @param filename The file name
         */
        void           plot_not_saved( const QString& filename );

        /**
         * @brief Write plot to file.
         * @param filename The file name
         * @param plot The QwtPlot object
         */
        void write_plot(const QString& filename, const QwtPlot* plot);

        /**
         * @brief Create directory if it does not exist.
         * @param dirPath The directory path
         * @param dirName The directory name
         * @return True if the directory was created, false otherwise
         */
        bool mkdir(const QString& dirPath, const QString& dirName);

        /**
         * @brief Plot stick distribution.
         * @param index The index of the distribution
         */
        void distrib_plot_stick(int index);

        /**
         * @brief Plot 2D distribution.
         * @param index The index of the distribution
         */
        void distrib_plot_2d(int index);

        /**
         * @brief Display help.
         */
        void help(void)
        { showHelp.show_help("manual/gmp/gmp_report_generator.html"); };

        signals:
                /**
                 * @brief Signal to reset reports.
                 */
                void reset_reports(void);
};

#endif
