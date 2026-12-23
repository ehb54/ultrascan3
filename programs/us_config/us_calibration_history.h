//! \file us_calibration_history.h
#ifndef US_CALIBRATION_HISTORY_H
#define US_CALIBRATION_HISTORY_H

#include "us_chromatic_history.h"
#include "us_widgets_dialog.h"

class QLabel;
class QPushButton;
class QStandardItemModel;
class QTableView;

//! The caller owns the connection for the duration of the instrument editor's dialog.
class US_CalibrationHistory : public US_WidgetsDialog
{
   public:
      US_CalibrationHistory( IUS_DB2*,
                             int                           instrument,
                             const QString&                name,
                             const US_ChromaticAberration& loaded,
                             double                        reference,
                             QWidget*                      parent = nullptr );
      void refresh();

   private:
      void                         inspect();
      void                         newEntry();
      IUS_DB2*                     db;
      const int                    instrument;
      const QString                name;
      const US_ChromaticAberration loaded;
      const double                 reference;
      QLabel*                      summary;
      QTableView*                  rows;
      QStandardItemModel*          model;
      QPushButton*                 view;
      QPushButton*                 add;
      bool                         firstEntry = false; //!< The history was read and is empty
};
#endif
