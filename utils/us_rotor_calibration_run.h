//! \file us_rotor_calibration_run.h
//! A rotor calibration from an experiment in the database, for a caller without a window (us_rotor_calc).
//! It writes nothing to the database.
#ifndef US_ROTOR_CALIBRATION_RUN_H
#define US_ROTOR_CALIBRATION_RUN_H

#include "us_extern.h"
#include "us_gmp_fitmen_result.h"
#include "us_rotor_calibration_calc.h"

#include <QMap>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVector>

class IUS_DB2;

//! The us_rotor_calc program's JSON requests.
struct US_UTIL_EXTERN US_RotorCalibrationRequest
{
      QString                                       command; //!< scans or calculate
      int                                           experimentID  = 0;
      int                                           scansPerSpeed = 1;   //!< scans: how many of each speed to return
      int                                           maxPoints     = 800; //!< scans: how many radii of each scan to return
      QString                                       rotor;               //!< calculate: the rotor's name for the report
      bool                                          isMask = false;      //!< calculate: a calibration mask, not regions
      QMap<QString, US_RotorCalibrationCalc::Limit> regions;             //!< calculate: "1.A.260" -> its edges
      QRectF                                        mask;                //!< calculate: the region holding every edge
      QVector<double>                               dividers;            //!< calculate: the radii between the mask's edges
      int                                           minRpm = 0;          //!< calculate: slower speeds of a mask are ignored

      static QStringList                            commands();

      //! Both commands take "experiment_id".  scans may give "scans_per_speed" (1 to 20) and "max_points" (2 to
      //! 5000).  calculate takes "rotor" and either "regions": {"1.A.260": {"top": R, "bottom": R}} or "mask":
      //! {"region": R, "dividers": [radius, ...], "min_rpm": N}, where R is [lowest radius, highest radius,
      //! lowest intensity, highest intensity].
      static bool fromJson( const QString& command, const QByteArray& json, US_RotorCalibrationRequest& request, QString& error );
};

class US_UTIL_EXTERN US_RotorCalibrationRun
{
   public:
      static const int          kMaxTriples   = 64;
      static const qint64       kMaxDataBytes = 256 * 1024 * 1024;

      //! Runs \a request.  \a workDir is an existing directory for the downloaded data.
      static US_GmpFitmenResult run( IUS_DB2& db, const US_RotorCalibrationRequest& request, const QString& workDir );

      //! The experiment's triples in order of cell, channel and wavelength.
      struct Data
      {
            QString                     runID;
            QStringList                 names; //!< "1.A.260"
            QVector<US_DataIO::RawData> triples;
            QByteArray                  sha256; //!< over the names and the files
      };

      //! Reads the data of \a experimentID, or gives the refusal in \a result.
      static bool read( IUS_DB2& db, int experimentID, const QString& workDir, Data& data, US_GmpFitmenResult& result );

      //! What is needed to choose the regions: triples, speeds and reduced scans.
      static US_GmpFitmenResult scans( const Data& data, const US_RotorCalibrationRequest& request );

      //! The calibration that \a request asks for.  "version" covers the data, the request and the coefficients.
      static US_GmpFitmenResult calculate( const Data&                       data,
                                           const US_RotorCalibrationRequest& request,
                                           const QDateTime&                  performed );
};
#endif
