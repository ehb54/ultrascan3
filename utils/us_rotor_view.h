//! \file us_rotor_view.h
#ifndef US_ROTOR_VIEW_H
#define US_ROTOR_VIEW_H

#include "ius_db2.h"
#include "us_extern.h"

#include <QDate>
#include <QString>
#include <QVector>

/*! \class US_RotorView
    Read-only view of the labs, their rotors and each rotor's calibration history.
    It uses no widgets, settings or files, and returns an error instead of a partial list.
*/
class US_UTIL_EXTERN US_RotorView
{
   public:
      //! The person asking, as the database procedures see them
      struct Actor
      {
            QString personGUID;
            int     userLevel      = 0;
            bool    activated      = false;
            bool    accountEnabled = false;
      };

      //! Outcome of a read
      enum Status
      {
         Ok,
         Denied,           //!< the actor may not read hardware records
         NotFound,         //!< the requested lab does not exist
         ConnectionFailed, //!< no database connection
         ReadFailed        //!< a query failed; no data is returned
      };

      static const char* const coeff1Units;  //!< "cm/rpm"
      static const char* const coeff2Units;  //!< "cm/rpm^2"
      static const char* const omega2tUnits; //!< "rad^2/s"

      //! One calibration of a rotor
      struct Calibration
      {
            int     ID = 0;
            QString GUID;
            QString label;
            QDate   dateUpdated;
            double  coeff1                  = 0.0; //!< first order stretch coefficient
            double  coeff2                  = 0.0; //!< second order stretch coefficient
            double  omega2t                 = 0.0; //!< cumulative force on the rotor
            int     calibrationExperimentID = 0;
            QString report;
            bool    isDummy = false; //!< placeholder written when a rotor is added
      };

      //! What a delete would have to consider, known without writing anything
      struct Dependencies
      {
            int calibrationCount      = 0; //!< calibrations that go with the rotor, -1 if not read
            int dummyCalibrationCount = 0;
            int experimentCount       = -1; //!< -1: no read procedure reports experiment use
      };

      //! One rotor with its calibrations, newest first
      struct Rotor
      {
            int                  ID = 0;
            QString              GUID;
            QString              name;
            QString              serialNumber;
            int                  abstractRotorID = 0;
            QString              abstractRotorGUID;
            int                  labID = 0;
            QVector<Calibration> calibrations;
            Dependencies         dependencies;
      };

      //! One lab with its rotors, ordered by name
      struct Lab
      {
            int            ID = 0;
            QString        GUID;
            QString        name;
            QString        building;
            QString        room;
            QVector<Rotor> rotors;
      };

      //! The result of a read
      struct Result
      {
            Status       status = ReadFailed;
            QString      message;
            QVector<Lab> labs;
      };

      //! The shared access check, mirroring verify_user in the database procedures
      static bool mayView( const Actor& actor );

      //! The calibrations of one rotor, newest first
      struct CalibrationResult
      {
            Status               status = ReadFailed;
            QString              message;
            QVector<Calibration> calibrations;
      };

      /*! Read the labs, or the one lab with labID > 0.
          Any verified person may read every lab, rotor and calibration.
          Without calibrations, the rotors carry none and no counts.
      */
      static Result            read( IUS_DB2* db, const Actor& actor, int labID = 0, bool withCalibrations = true );

      //! Read the calibrations of one rotor, with the same access rule
      static CalibrationResult readCalibrations( IUS_DB2* db, const Actor& actor, int rotorID );
};

#endif
