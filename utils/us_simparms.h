//! \file us_simparms.h
#ifndef US_SIM_PARAMS_H
#define US_SIM_PARAMS_H

#include "us_extern.h"
#include "us_dataIO.h"
#include "ius_db2.h"
#include "us_time_state.h"

//! A class to hold parameters of a run for simulation purposes.

class US_UTIL_EXTERN US_SimulationParameters
{
   public:
  
   //! The type of mesh used internally for the simulation.
   enum MeshType  { ASTFEM, CLAVERIE, MOVING_HAT, USER, ASTFVM };
   
   //! For a simulation, specify the grid type.
   enum GridType  { FIXED, MOVING };

   class SpeedProfile;
   class SimSpeedProf;

   US_SimulationParameters();

   //! \brief A function to update the simulation parameters to match 
   //! an experiment's raw data.
   //! \param db         Pointer to opened database connection or NULL
   //! \param rawdata    Data structure of raw data that contains run info.
   //! \param incl_speed Flag to include speed steps in update
   //! \param runID      Run ID string
   //! \param dataType   Data type string ("RA", "RI", ...)
   void initFromData( IUS_DB2*, US_DataIO::RawData&, bool = true,
		   QString = "",  QString = "");

   void initFromData( IUS_DB2*, US_DataIO::RawData&, int,  bool = true,
		      QString = "",  QString = "");

   //! \brief A function to update the simulation parameters to match
   //! an experiment's edited data.
   //! \param db         Pointer to opened database connection or NULL
   //! \param editdata   Data structure of edited data that contains run info.
   //! \param incl_speed Flag to include speed steps in update
   //! \param invID      Investigator who owns the run, or -1 for the current investigator.
   void                    initFromData( IUS_DB2* db, US_DataIO::EditedData& editdata, bool incl_speed = true, int invID = -1 );

   //! \brief Read hardware files to update bottom and rotor coefficients array
   //! \param db     Pointer to opened database connection or NULL
   //! \param rCalID New rotor calibration identifier to set and use for
   //!               coefficients (default = "0")
   //! \param cp     Centerpiece index (default = 0)
   //! \param ch     Index to channel in centerpiece (default = 0)
   //! \return true when both centerpiece geometry and rotor calibration load.
   bool                    setHardware( IUS_DB2* = NULL, QString = "0", int = 0, int = 0 );

   //! \brief Read hardware files to update bottom and rotor coefficients array
   //! \param rCalID New rotor calibration identifier to set and use for
   //!               coefficients (default = "0")
   //! \param cp     Centerpiece index (default = 0)
   //! \param ch     Index to channel in centerpiece (default = 0)
   //! \return true when both centerpiece geometry and rotor calibration load.
   bool                    setHardware( QString = "0", int = 0, int = 0 );

   //! \brief Load simulation parameters from an xml file
   //! \param fname Full path name of file from which to load simulation
   //!              parameters; name part in "sp_*.xml" form.
   //! \returns     Status flag:  0 if able to read from file
   int  load_simparms( QString );

   //! \brief Save simulation parameters into an xml file
   //! \param fname Full path name of file to which to save simulation
   //!              parameters; name part usually in "sp_*.xml" form.
   //! \returns     Status flag:  0 if able to write to file
   int  save_simparms( QString );

   //! \brief Static function to load simulation parameters from an xml file
   //! \param sparms Reference to simulation parameters object to load
   //! \param fname  Full path name of file from which to load simulation
   //!               parameters; name part in "sp_*.xml" form.
   //! \returns      Status flag:  0 if able to read from file
   static int get_simparms( US_SimulationParameters&, QString );

   //! \brief Static function to save simulation parameters into an xml file
   //! \param sparms Reference to simulation parameters object to save
   //! \param fname  Full path name of file to which to save simulation
   //!               parameters; name part usually in "sp_*.xml" form.
   //! \returns      Status flag:  0 if able to write to file
   static int put_simparms( US_SimulationParameters&, QString );

   //! \brief A function to read speed steps from runID file
   //! \param runID      Run ID string
   //! \param dataType   Data type string (e.g., "RI")
   //! \param speedsteps Returned vector of speed step profiles
   //! \returns          Number of speed steps found
   static int  readSpeedSteps( QString, QString, QVector< SpeedProfile >& );

   //! \brief A function to compute speed steps from data scans
   //! \param scans      Pointer to vector of data scans
   //! \param speedsteps Returned vector of speed step profiles
   static void computeSpeedSteps( QVector< US_DataIO::Scan >*, QVector< SpeedProfile >& );

   //! \brief Replace experiment speed steps with those from a TimeState, keeping
   //!        the experiment's scan counts
   //! \param speedsteps Experiment speed steps (from the database); replaced by
   //!                   the TimeState steps, each given the scan count of the
   //!                   experiment step it replaces (extra steps get the last one's)
   //! \param tssteps    Speed steps from the TimeState; given the same scan counts.
   //!                   When there are no experiment steps, both keep the
   //!                   TimeState's own scan counts.
   static void             mergeTimeStateSteps( QVector<SpeedProfile>&, QVector<SpeedProfile>& );

   //! \brief Whether experiment speed steps cover a data set's scan times
   //! \param speedsteps Speed steps recorded for the experiment
   //! \param editdata   Edited data whose first and last scan times are checked
   //! \returns          True if there is at least one step and the first and last
   //!                    scans lie within the run the steps describe, from the
   //!                    first step's start to the last step's end; false means
   //!                    the speed steps should be derived from the data instead
   static bool             speedStepsCoverData( const QVector<SpeedProfile>&, const US_DataIO::EditedData& );

   //! \brief A function to compute speed steps from all data scans
   //! \param allrData   Pointer to vector of raw datas
   //! \param speedsteps Returned vector of speed step profiles
   static void computeSpeedSteps( QVector< US_DataIO::RawData >&, QVector< SpeedProfile >& );

   //! \brief Static function to get a speed step profile from an xml portion
   //! \param xmli   Reference to xml stream from which to read
   //! \param spo    Reference to speed profile to populate
   static void speedstepFromXml( QXmlStreamReader&, SpeedProfile& );

   //! \brief Static function to write a speed step profile to an xml portion
   //! \param xmlo   Reference to xml stream to which to write
   //! \param spi    Pointer to speed profile to represent in xml
   static void speedstepToXml( QXmlStreamWriter&, SpeedProfile* );

   //! \brief Static function to get all speed steps for an experiment from DB
   //! \param dbP    Pointer to opened database connection
   //! \param expID  ID of experiment for which to fetch speed steps
   //! \param sps    Reference to vector of speed profiles to populate
   //! \returns      The number of speed steps found for experiment
   static int speedstepsFromDB( IUS_DB2*, int, QVector< SpeedProfile >& );

   //! \brief Static function to write a speed step profile to an xml portion
   //! \param dbP    Pointer to opened database connection
   //! \param expID  ID of experiment for which to upload a speed step
   //! \param spi    Pointer to speed profile to upload to the database
   //! \returns      IUS_DB2::OK, or the failing status of new_speedstep
   //!               (which does not report the new row's ID)
   static int speedstepToDB( IUS_DB2*, int, SpeedProfile* );

   //! \brief Static function to build a simulation speed step profile
   //!        from a TimeState object.
   //! \param tsobj  Pointer to opened TimeState object to analyze
   //! \param ssps   Reference to vector of simulationspeed profiles to create
   //! \returns      The number of speed steps found in the TimeState
   static int ssProfFromTimeState( US_TimeState*, QVector< SimSpeedProf >& );

   //! \brief Set edit radii from simulated cell geometry.
   //! The data range spans the column from the first reading past the
   //! meniscus spike to the bottom.
   //! \param edits      Reference to the edit values to fill in
   //! \param meniscus   Meniscus radius of the simulated cell
   //! \param bottom     Bottom radius of the simulated cell
   //! \param resolution Radial grid spacing of the simulated data
   static void             editRadiiFromCell( US_DataIO::EditValues& edits, double meniscus, double bottom, double resolution );

   //! \brief Function to build an internal simulation speed step profile
   //!        vector from an internal TimeState object.
   //! \param tmst_fpath  Path to TimeState binary file to read.
   //! \returns           The number of speed steps created internally
   int simSpeedsFromTimeState( const QString );

   //! \brief Function to build internal speed steps from the internal
   //!        simulation speed step profile
   //! \returns           The number of speed steps created internally
   int speedstepsFromSSprof  ( void );

   //! \brief Dump class contents to stderr
   void debug( void );


   //! The radii from a user-selected mesh file (mesh == USER)
   QVector< double > mesh_radius; 

   /*!< Note: the radius points of c0 do not have to match the radii in the
        mesh file. The radius values of the c0 vector will be interpolated
        onto whatever mesh the user has selected.  however, the first and last
        point of either the c0 or mesh_radius should match the meniscus,
        otherwise they will be ignored or interpolated to the actual meniscus
        and bottom position set by the user, which will take precedence. */

   //! Specifics for each rpm value in the simulation
   QVector< SpeedProfile > speed_step;
   QVector< SimSpeedProf > sim_speed_prof;
   US_TimeState*           tsobj;

   int       simpoints;         //!< number of radial grid points used in sim
   MeshType  meshType;          //!< Type of radial grid 
   GridType  gridType;          //!< Designation if grid is fixed or can move
   double    radial_resolution; //!< The radial datapoint increment/resolution 
                                //!< of the final data
   double    meniscus;          //!< Meniscus position at first constant speed
                                //!< For multiple speeds, the user must measure 
                                //!< the meniscus at the first constant speed 
                                //!< and use that to initialize the routine
   double    bottom;            //!< Bottom of cell position with rotor stretch
   double    temperature;       //!< Temperature in degrees centigrade
   double    rnoise;            //!< Random noise, proportional to total concentration
   double    lrnoise;           //!< Random noise, proportional to local concentration
   double    tinoise;           //!< Time invariant noise
   double    rinoise;           //!< Radially invariant noise
   double    baseline;          //!< constant baseline offset, can be negative
   bool      band_forming;      //!< True for band-forming centerpieces
   double    band_volume;       //!< Loading volume (of lamella) in a 
                                //!< Band-forming centerpiece
   double    bottom_position;   //!< Bottom at rest from centerpiece,channel
   QString   rotorCalID;        //!< Rotor calibration identifier in DB/XML
   double    rotorcoeffs[ 2 ];  //!< Rotor coefficients for stretch calculation

   //! First sedimentation scan is initializer for concentration
   bool      firstScanIsConcentration; 
  
   bool      sim ;
   int       cp_sector;         //!< Shape of centerpiece (0-4: see US_Hardware)
   double    cp_pathlen;        //!< Pathlength of centerpiece
   double    cp_angle;          //!< Angle of centerpiece sector
   double    cp_width;          //!< Width of centerpiece channel if rectangular
   bool                    centerpieceFound = true; //!< Whether setHardware() found the centerpiece and channel

   //! \brief Intensity-mode settings, from an <intensity> element.
   //! Used when a simulator writes RI data: the absorbance is turned into the
   //! intensities a sample (A) and a reference (B) sector record.
   class US_UTIL_EXTERN IntensitySettings
   {
      public:
         bool   given         = false;  //!< The simparams file has an <intensity> element
         double source_counts = 9000.0; //!< Light-source intensity at the window center, in counts
         bool   curved        = true;   //!< Radial light profile: curved (true) or flat
         double read_noise    = 12.0;   //!< Read noise a, in counts
         double shot_noise    = 0.24;   //!< Shot-noise factor b: sigma(I) = sqrt( a^2 + b I ); 12-60 counts over 3.6k-14k
         double dark          = 20.0;   //!< Counts recorded where no light reaches the detector
   };

   //! \brief Instrument window settings, from a <window> element.
   //! Data covers this fixed radial window instead of starting at the meniscus.
   class US_UTIL_EXTERN WindowSettings
   {
      public:
         bool   given             = false; //!< The simparams file has a <window> element
         double start             = 5.75;  //!< First radius, cm
         double end               = 7.25;  //!< Radius one step past the last point, cm
         double resolution        = 0.001; //!< Point spacing, cm
         double meniscus_artifact = 1.5;   //!< Least meniscus spike height, as a multiple of the loading
   };

   //! \brief Scan scheduling, from a <schedule> element.
   //! A run's cells are scanned in turn, one slot each, in cycles. Every
   //! channel of a run is given the same slots and its own slot index, so
   //! each can compute the whole run's scan times.
   class US_UTIL_EXTERN ScheduleSettings
   {
      public:
         bool            given = false;             //!< The simparams file has a <schedule> element
         QVector<double> slot_seconds;              //!< Seconds each cell's slot takes, in scan order
         int             slot               = 0;    //!< This channel's slot
         double          wavelength_seconds = 40.0; //!< Seconds between a multi-wavelength cell's wavelengths
         double          interval           = 0.0;  //!< Seconds between cycle starts; 0 runs cycles back to back
   };

   //! \brief Recorded telemetry, from a <telemetry> element.
   //! Changes what the TimeState and scan headers record, never the
   //! sedimentation, which runs at the set speed and temperature.
   class US_UTIL_EXTERN TelemetrySettings
   {
      public:
         bool    given             = false; //!< The simparams file has a <telemetry> element
         quint32 seed              = 1;     //!< Seeds the telemetry stream; a run's channels share it
         double  rpm_jitter        = 2.0;   //!< Largest recorded departure from the set speed, rpm
         double  temperature_sd    = 0.1;   //!< Spread of the recorded temperature, degrees C
         double  temperature_drift = 0.0;   //!< Steady temperature change, degrees C per hour
   };

   //! \brief Interference optics, from an <interference> element.
   //! An IP run then records fringes on the interference detector's grid, with
   //! the interference noise model in place of the absorbance one.
   class US_UTIL_EXTERN InterferenceSettings
   {
      public:
         bool   given             = false;   //!< The simparams file has an <interference> element
         double start             = 5.80;    //!< First radius, cm
         int    points            = 2048;    //!< Detector points
         double resolution        = 0.00068; //!< Point spacing, cm
         double scale             = 3.3;     //!< Fringes per unit of signal (loading)
         double random            = 0.0015;  //!< Random noise sigma, fringes
         double offset            = 0.02;    //!< Per-scan baseline offset sigma, fringes
         double structure         = 0.01;    //!< Fixed radial structure sigma, fringes
         double jump_rate         = 0.02;    //!< Chance per scan of an integer fringe jump
         double step_fraction     = 0.5;     //!< Share of jumps that are steps at a radius, not whole-scan
         double meniscus_artifact = 1.5;     //!< Least meniscus spike height, as a multiple of the loading
   };

   //! \brief A wavelength scan, from a <wavelength_scan> element.
   //! A WI run records intensity across wavelengths at one radius.
   class US_UTIL_EXTERN WavelengthScanSettings
   {
      public:
         bool                 given    = false; //!< The simparams file has a <wavelength_scan> element
         double               position = 6.5;   //!< Radius scanned, cm
         double               start    = 180.0; //!< First wavelength, nm
         double               end      = 800.0; //!< Last wavelength, nm
         double               step     = 1.0;   //!< Wavelength increment, nm
         QMap<double, double> spectrum;         //!< Sample extinction by wavelength, from <point> children
   };

   IntensitySettings      intensity;       //!< Intensity mode for RI output
   WindowSettings         window;          //!< Fixed instrument window; off unless given
   ScheduleSettings       schedule;        //!< Staggered scan times; off unless given
   TelemetrySettings      telemetry;       //!< Recorded speed and temperature variation; off unless given
   InterferenceSettings   interference;    //!< Interference optics for IP runs; off unless given
   WavelengthScanSettings wavelength_scan; //!< Wavelength scan for WI runs; off unless given

   //! Each distinct RPM value in a series of speeds 
   class US_UTIL_EXTERN  SpeedProfile
   {
      public:

      SpeedProfile();

      double duration_minutes;  //!< Minutes at the given speed (0-59)
      double delay_minutes;     //!< Minutes delay before starting scans (0-59)
      double w2t_first;         //!< omega2t at first scan of step
      double w2t_last;          //!< omega2t at last scan of step
      double avg_speed;         //!< Unrounded average speed in speed step
      double speed_stddev;      //!< Standard deviation of speeds in speed step
      int    duration_hours;    //!< Hours at the given speed
      int    delay_hours;       //!< Hours delay before starting scans
      int    time_first;        //!< Seconds at first scan of step
      int    time_last;         //!< Seconds at last scan of step
      int    scans;             //!< Number of scans at this RPM
      int    rotorspeed;        //!< RPM for this step
      int    acceleration;      //!< Acceleration rate from previous RPM (RPM/second)
      int    set_speed;         //!< Set speed for MWL data
      bool   acceleration_flag; //!< Flag to simulate RPM acceleration or not
   };

   //! \brief Simulation Speed Profile for a single speed step.
   //!
   //! Each simulation speed step extends from the beginning of the
   //! acceleration zone ("time_b_accel") for a specified duration
   //! (step ends at "time_b_accel"  + "duration"). Speed values over the
   //! acceleration zone increase at the given rate ("acceleration") each
   //! second, and the zone is ("time_e_accel" - "time_b_accel") in seconds.
   //! Thereafter, the speed step continues at a constant speed ("rotorspeed"
   //! or "avg_speed" if significantly different) until "duration" seconds
   //! have expired in the step. Omega-squared-t values are given ("w2t-*")
   //! for the time points at beginning of acceleration, end of acceleration,
   //! and end of step. Times for first and last scan in step are given.
   class US_UTIL_EXTERN  SimSpeedProf
   {
      public:

      SimSpeedProf();

      double acceleration;      //!< Acceleration in rpm/seconds
      double w2t_b_accel;       //!< omega2t at beginning of acceleration zone
      double w2t_e_accel;       //!< omega2t at end of acceleration zone
      double w2t_e_step;        //!< omega2t at end of step (next w2t_b_accel)
      double avg_speed;         //!< Unrounded average speed in speed step
      int    rotorspeed;        //!< RPM for this step
      int    duration;          //!< Step duration in seconds
      int    time_b_accel;      //!< time at beginning of acceleration zone
      int    time_e_accel;      //!< time at end of acceleration zone
      int    time_f_scan;       //!< time at first scan of step
      int    time_l_scan;       //!< time at last scan of step
      int    time_e_step;       //!< time at end of step 
      QVector< double > rpm_timestate; //!< rpms from timestate reading 
      QVector< double > w2t_timestate; //!< w2ts from timestate reading
   };
};

#endif
