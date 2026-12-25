//! \file us_experiment.h
#ifndef US_EXPERIMENT_CONVERT_H
#define US_EXPERIMENT_CONVERT_H

#include "us_extern.h"
#include "us_convert.h"
#include "us_project.h"
#include "us_simparms.h"
#include "us_rotor.h"

#ifndef SP_SPEEDPROFILE
#define SP_SPEEDPROFILE US_SimulationParameters::SpeedProfile
#endif

/*! \class US_Experiment
           This class provides a data structure and associated routines to 
           represent the relevant experiment parameters, such as the lab, 
           instrument, and rotor on which the experiment was run. 
*/
           
class US_UTIL_EXTERN US_Experiment
{
   public:

      struct CalibrationInfo
      {
         int              calibrationID;      //!< The ID of the rotor calibration
         double           rotorCoeff1;        //!< The first rotor stretch calibration coefficient
         double           rotorCoeff2;        //!< The second rotor stretch coefficient
      };

      struct RotorInfo
      {
            int                    rotorID = 0;     //!< The rotor that was used
            QString                rotorGUID;       //!< The GUID of the rotor
            QString                rotorSerial;     //!< The serial number of the rotor
            QList<CalibrationInfo> calibrationInfo; //!< All available calibration profiles for this rotor
      };

      int                     invID = 0;          //!< The personID of the investigator
      QString          invGUID;            //!< The GUID of the investigator
      
      QString          name;               //!< The name of the investigator
      int                     expID = 0;          //!< The ID of the experiment itself
      QString          expGUID;            //!< The GUID of the experiment
      US_Project       project;            //!< The project this experiment is associated with
      QString          runID;              //!< The run ID
      int                     labID        = 0;   //!< The lab in which the experiment was conducted
      int                     instrumentID = 0;   //!< The identifier of the ultra-centrifuge
      QString          instrumentSerial;   //!< The serial number of the instrument
      int                     operatorID = 0;     //!< The personID of the person who operated the centrifuge
      QString          operatorGUID;       //!< The GUID of the operator
      int                     rotorID = 0;        //!< The rotor that was used
      QString          rotorGUID;          //!< The GUID of the rotor
      QString          rotorSerial;        //!< The serial number of the rotor
      QString          rotorName;          //!< The name of the rotor
      int                     calibrationID = 0;  //!< The ID of the rotor calibration
      double                  rotorCoeff1   = 0.0; //!< The first rotor stretch calibration coefficient
      double                  rotorCoeff2   = 0.0; //!< The second rotor stretch coefficient
      QDate            rotorUpdated;       //!< The date of the calibration
      QString          expType;            //!< The type of experiment
      QByteArray       opticalSystem;      //!< The type of optical system used
      QList< double >  rpms;               //!< A list of rotor speeds observed during the experiment
      QString          runTemp;            //!< The run temperature
      QString          label;              //!< The experiment label, or identifying information
      QString          comments;           //!< Comments that were associated with the experiment
      QString          protocolGUID;       //!< The protocol GUID
      QString          date;               //!< The date the record was entered or last updated
      bool                    syncOK = false;     //!< The user has connected with the db
      QStringList      experimentTypes;    //!< A list of possible experiment types
      QVector< double > RIProfile;         //!< If RI data, the intensity profile
      QVector< int >    RIwvlns;           //!< For RI+MWL, wavelengths present
      QMap< QString, double > RIProfileMap; //!< Referecne Profile, cell/chanell/wavelength/scan -> radial intensity
      int                     RI_nscans = 0; //!< RI+MWL scans per profile
      int                     RI_nwvlns = 0; //!< RI+MWL wavelengths (profiles count)

      /*! \brief Generic constructor for the US_Experiment class.
      */
      US_Experiment( void );

      /*! \brief    Determine if the current experiment runID exists in the DB. 
                    Updates expID accordingly, or to 0 if not found.

          \param    db For database access, an open database connection
      */
      int checkRunID( IUS_DB2* = nullptr );
      int checkRunID_auto( int invID_passed, IUS_DB2* = nullptr );

      /*! \brief    Function to save the experiment information to db

          \param    update Is it ok to update an existing database runID 
                           (maybe the user is updating a DB record)?
          \param    db For database access, an open database connection
          \param    speedsteps Reference to vector of experiment speed steps
          \return   IUS_DB2::OK, DUPFIELD when the run exists and update is
                    false, or the status of the first failed lookup or write
                    (DBERROR for a failed speed step). Speed steps are only
                    written after the old ones are deleted.
      */
      int saveToDB( bool, IUS_DB2*, QVector<SP_SPEEDPROFILE>& );
      int saveToDB_auto( bool, IUS_DB2*, QVector<SP_SPEEDPROFILE>&, int );

      /*! \brief    Reads experiment information from the db.
          A missing optional RI intensity profile leaves RIProfile empty and
          does not prevent speed-step loading or turn success into DBERROR.

          \param runID  The run ID of the experiment.
          \param    db For database access, an open database connection
          \param    speedsteps Reference to vector of experiment speed steps
          \returns  One of the IUS_DB2 error codes
      */
      int readFromDB( QString, IUS_DB2*, QVector<SP_SPEEDPROFILE>&, const QString = QString( "" ) );

      /*! \brief    Writes an xml file

          \param triples A reference to a structure provided by the calling
                         function that already contains all the different
                         cell/channel/wavelength combinations in the data.
          \param runType A reference to a variable that already contains the
                         type of data ( "RA", "IP", "RI", "FI", "WA", or "WI").
                         This information will affect how the data is written.
          \param runID   The run ID of the experiment.
          \param dirname The directory in which the files are to be written.
          \param speedsteps  Reference to a vector of speed steps for the
                             experiment.
      */
      int saveToDisk( QList< US_Convert::TripleInfo >&,
                      QString, QString, QString,
                      QVector< SP_SPEEDPROFILE >& );

      //! \brief Whether a dataset uses the same solution as the dataset
      //!        before it.  A solution in the database is identified by its
      //!        ID; one not yet in the database (ID 0 or less) by its GUID.
      //!        Datasets with neither have no solution assigned, and are not
      //!        the same.
      static bool sameSolution( int previousID, const QString& previousGUID, int solutionID, const QString& solutionGUID );

      /*! \brief    Reads an xml file

          \param triples A reference to a structure provided by the calling
                         function that will contain all the different
                         cell/channel/wavelength defined by the xml file.
          \param runType A reference to a variable that will contain the type
                         of data ( "RA", "IP", "RI", "FI", "WA", or "WI").
                         This information will affect how the data is stored.
          \param runID   The run ID of the experiment.
          \param dirname The directory from which the files are read.
      */
      int readFromDisk( QList< US_Convert::TripleInfo >&,
                        QString, QString, QString );

      /*! \brief    Reads an xml file, also returning its speed steps and a
                    description of any dataset/triple disagreement.

          Same parsing as the four-argument overload, which is for callers
          that do not want diagnostics.  This one also returns the serialized
          `<speedstep>` entries, and reports an experiment `<dataset>` that
          matched no triple or matched one a previous dataset already claimed.

          Speed steps are returned exactly as the file gives them.  They are
          not validated against the scans and no missing profile is computed;
          a run whose XML carries no `<speedstep>` returns an empty vector.

          \param triples    As the four-argument overload
          \param runType    As the four-argument overload
          \param runID      As the four-argument overload
          \param dirname    As the four-argument overload
          \param speedsteps Filled with the serialized speed steps, in file
                            order; cleared first
          \param detail     Set to a description of what disagreed, when the
                            return value is not OK

          \returns US_Convert::PARTIAL_XML when a dataset matched no triple or
                   a triple got no dataset, US_Convert::BADGUID when two
                   datasets claimed the same triple, otherwise the same status
                   the four-argument overload would return
      */
      int readFromDisk( QList<US_Convert::TripleInfo>&, QString, QString, QString, QVector<SP_SPEEDPROFILE>&, QString& );

      //! \brief Detail formats of the diagnostic readFromDisk(), shared with
      //! the tests; fill them with QString::arg().
      //! Datasets claiming one triple: %1 the triple descriptions.
      static constexpr const char* duplicatedDatasetMessage  = "The experiment record describes %1 more than once";
      //! Datasets matching no data file: %1 the triple descriptions.
      static constexpr const char* datasetWithoutDataMessage = "the experiment record describes %1, which has no data file";
      //! Data files the XML does not describe: %1 the triple descriptions.
      static constexpr const char* dataWithoutDatasetMessage =
         "the data files include %1, which the experiment record does not describe";

      /*! \brief    Writes the radial intensity profile data to the HD

          \param    runID   The run ID associated with the RI data
          \param    dirname The location where the RI Profile is to go.
      */
      int saveRIDisk( QString , QString );

      /*! \brief    Reads radial intensity profile data from the HD

          \param    runID   The run ID associated with the RI data
          \param    dirname The location where the RI Profile is.
      */
      int readRIDisk( QString , QString );

      /*! \brief    Static function to delete any pcsa_modelrecs for the run
          \param    db      Database connection pointer or NULL for local
          \param    invID   Investigator
          \param    runID   Run ID for which to delete records
          \returns          Flag if delete was OK;
      */
      static bool       deleteRunPcsaMrecs( IUS_DB2*, const QString, const QString );

      void clear( void ); //!< Function to reset all class variables to defaults
      void show ( void ); //!< Temporary function to display current exp info

      RotorInfo         hwInfo;

   private:
      //! \brief What one experiment-XML read collected beyond the record
      //!        itself.  Everything here is optional: the four-argument
      //!        readFromDisk() passes a default-constructed instance and
      //!        ignores it.
      struct DiskReadState
      {
            //! Serialized speed steps, in file order, when wanted.
            QVector<SP_SPEEDPROFILE>* speedsteps = nullptr;

            //! Triple descriptions of datasets that matched no triple.
            QStringList               unmatched;

            //! Triple descriptions claimed by more than one dataset.
            QStringList               duplicated;

            //! Indexes of the triples a dataset filled in.
            QSet<int>                 filled;
      };

      int  readFromDisk( QList<US_Convert::TripleInfo>&, QString, QString, QString, DiskReadState& );

      void readExperiment( QXmlStreamReader&, QList<US_Convert::TripleInfo>&, QString, QString, DiskReadState& );

      void readDataset( QXmlStreamReader&, US_Convert::TripleInfo& );

      void createRIXml( QByteArray& );

      int  importRIxml( QByteArray& );
};
#endif
