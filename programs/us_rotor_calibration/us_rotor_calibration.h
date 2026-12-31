//! \file us_rotor_calibration.h
#ifndef US_ROTOR_CALIBRATION_H
#define US_ROTOR_CALIBRATION_H

#include <QApplication>
#include <QDomDocument>

#include "us_dataIO.h"
#include "us_editor.h"
#include "us_extern.h"
#include "us_help.h"
#include "us_matrix.h"
#include "us_plot.h"
#include "us_rotor_calibration_calc.h"
#include "us_widgets.h"

#include <qwt_plot_marker.h>

/**
 * @class US_RotorCalibration
 * @brief The US_RotorCalibration class provides a user interface for rotor calibration.
 */
class US_RotorCalibration : public US_Widgets
{
    Q_OBJECT

    public:
        /**
         * @brief Constructor for US_RotorCalibration.
         */
        US_RotorCalibration();

        US_Disk_DB_Controls* disk_controls;     //!< Radiobuttons for disk/db choice

    private:
       using Limit = US_RotorCalibrationCalc::Limit;

       double                      left;           //!< Left limit
       double                      right;          //!< Right limit
       double                      top;            //!< Top limit
       double                      bottom;         //!< Bottom limit
       double                      coef[3];        //!< Coefficients for calibration
       int                         maxcell;        //!< Maximum cell number
       int                         maxchannel;     //!< Maximum channel number
       int                         current_triple; //!< Current triple
       int                         current_cell;   //!< Current cell
       int                         minrpm;         //!< Minimum RPM
       bool                        top_of_cell;    //!< Top of cell flag
       bool                        newlimit;       //!< New limit flag
       bool                        zoomed;         //!< Zoomed flag

       QString                     rotor;           //!< Rotor name
       QString                     fileText;        //!< File text
       QString                     current_channel; //!< Current channel

       US_Help                     showHelp; //!< Help display object

       QPushButton*                pb_reset;     //!< Reset button
       QPushButton*                pb_accept;    //!< Accept button
       QPushButton*                pb_calculate; //!< Calculate button
       QPushButton*                pb_save;      //!< Save button
       QPushButton*                pb_load;      //!< Load button
       QPushButton*                pb_view;      //!< View button

       QString                     workingDir; //!< Working directory
       QString                     runID;      //!< Run ID
       QString                     editID;     //!< Edit ID
       QString                     dataType;   //!< Data type
       QStringList                 files;      //!< List of files
       QStringList                 triples;    //!< List of triples

       QwtPlot*                    data_plot;     //!< Data plot
       QwtPlotCurve*               fit_curve;     //!< Fit curve
       QwtPlotCurve*               v_line;        //!< Vertical line
       QwtPlotCurve*               minimum_curve; //!< Minimum curve
       QwtPlotGrid*                grid;          //!< Plot grid
       QwtPlotMarker*              marker;        //!< Plot marker
       QwtCounter*                 ct_cell;       //!< Cell counter
       QwtCounter*                 ct_channel;    //!< Channel counter

       US_PlotPicker*              pick; //!< Plot picker
       US_Plot*                    plot; //!< Plot

       QLineEdit*                  le_instructions; //!< Instructions line edit

       QRadioButton*               rb_channel; //!< Channel radio button
       QRadioButton*               rb_top;     //!< Top radio button
       QRadioButton*               rb_bottom;  //!< Bottom radio button

       QCheckBox*                  cb_assigned;    //!< Assigned checkbox
       QCheckBox*                  cb_6channel;    //!< 6-channel checkbox
       QComboBox*                  cb_wavelengths; //!< Wavelengths combo box
       QComboBox*                  cb_minrpm;      //!< Minimum RPM combo box

       US_DataIO::RawData          data;        //!< Raw data
       QVector<US_DataIO::RawData> allData;     //!< All raw data
       QVector<Limit>              limit;       //!< Limits
       QVector<double>             bounds;      //!< X-limits for multi-channel calibration mask
       QVector<QRectF>             bounds_rect; //!< Limits for multi-channel calibration mask

       QRectF                      zoom_mask;          //!< Zoomed rectangle for multi-channel calibration mask
       QStringList                 wavelengths;        //!< List of wavelengths
       int                         current_wavelength; //!< Current wavelength

       bool                        refused( const QString& problem );     //!< Show why the regions give no usable calibration
       void show_result( const US_RotorCalibrationCalc::Result& result ); //!< Keep and plot a calculated calibration

    private slots:
        void reset(void);                              //!< Slot to reset the calibration
        void changeLambda(int index);                  //!< Slot to change the wavelength
        void changeminrpm(QString minrpm);             //!< Slot to change the minimum RPM
        void source_changed(bool disk);                //!< Slot to handle source change
        void update_disk_db(bool disk);                //!< Slot to update disk/db choice
        void load(void);                               //!< Slot to load data
        void loadDB(void);                             //!< Slot to load data from the database
        void loadDisk(void);                           //!< Slot to load data from disk
        void plotAll(void);                            //!< Slot to plot all data
        void currentRect(QRectF rect);          //!< Slot to handle current rectangle selection
        void currentRectf(QRectF rect);                //!< Slot to handle current rectangle selection (QRectF)
        void divide(QRectF rect);               //!< Slot to divide the selected rectangle
        void mouse(const QPointF& point);       //!< Slot to handle mouse click
        void findTriple(void);                         //!< Slot to find triple
        void next(void);                               //!< Slot to go to next item
        void calculate(void);                          //!< Slot to calculate the calibration
        void calc_6channel(void);                      //!< Slot to calculate the 6-channel calibration
        void save(void);                               //!< Slot to save the calibration
        void view(void);                               //!< Slot to view the calibration
        void update_used(void);                        //!< Slot to update the used flag
        void use_6channel(void);                       //!< Slot to use the 6-channel calibration
        void update_cell(double cell);                 //!< Slot to update the cell
        void update_channel(double channel);           //!< Slot to update the channel
        void update_position(void);                    //!< Slot to update the position
        void update_plot(void);                        //!< Slot to update the plot
        void help(void)
        {
            showHelp.show_help("manual/rotor_calibration.html");
        }
};

#endif
