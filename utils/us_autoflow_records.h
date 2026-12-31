//! \file us_autoflow_records.h
#ifndef US_AUTOFLOW_RECORDS_H
#define US_AUTOFLOW_RECORDS_H

#include "ius_db2.h"
#include "us_extern.h"
#include "us_gmp_run_save.h"

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QXmlStreamReader>
#include <functional>

//! \brief The autoflow record reads and the failed-run reset shared by the GMP run manager
//! (us_comproject) and protocol development (us_protocol_dev). No window is used: each call
//! reports what went wrong and the program shows its own message.
class US_UTIL_EXTERN US_AutoflowRecords
{
   public:
      //! Which records a program lists.
      enum Source
      {
         Gmp,     //!< autoflow runs that are not development records (us_comproject)
         Dev,     //!< protocol development records
         History  //!< finished runs a development run can be made from
      };

      using Details = QMap<QString, QString>;

      //! The Optima RunStatus of a run on the named instrument, 0 when it cannot be read.
      using StatusProbe = std::function<int( const QString& optimaName, const QString& runID )>;
      //! Whether the person is a listed operator, reviewer or approver of the run.
      using EsignCheck  = std::function<bool( int personID, const QString& autoflowID )>;

      struct ListOptions
      {
            Source      source{ Gmp };
            int         userLevel{ 0 };
            QString     userGuid;  //!< The signed-in person's GUID
            StatusProbe probe;     //!< Gmp: the live status of a started LIVE_UPDATE run
            EsignCheck  esign;     //!< Gmp: who sees a run at E-SIGNATURES
      };

      //! The Optima instruments of lab 1, as get_instrument_info_new gives them.
      static QList<Details> readOptimaMachines( IUS_DB2* db );

      //! The RunStatus of \p runID on \p instrument, 0 when the instrument cannot be reached.
      static int            optimaRunStatus( const Details& instrument, const QString& runID );

      //! The number of records of \p source (Gmp or Dev).
      static int            countRecords( IUS_DB2* db, Source source );

      //! The rows the run list shows: ID, run name, Optima name, created, Optima status, stage, GMP, failed.
      static int            listRecords( IUS_DB2* db, const ListOptions& options, QList<QStringList>& rows );

      //! Whether \p personID is in the run's operator, reviewer or approver list.
      static bool           isOperRev( IUS_DB2* db, int personID, const QString& autoflowID );

      //! Reads a record (History: from autoflowHistory); false with \p error when the call failed.
      static bool           readRecord( IUS_DB2* db, int autoflowID, Source source, Details& details, QString& error );

      //! Reads the failure of a run; false with \p error when the call failed.
      static bool           readFailedRecord( IUS_DB2* db, const QString& failedID, Details& failed, QString& error );

      //! The channel to report ID list map of an analysis profile, read up to its 2DSA section.
      static bool           readAProfileReports( QXmlStreamReader& xmli, Details& channels_report );

      //! Result of a failed-run reset.
      struct ResetOutcome
      {
            bool                  profileRead{ true }; //!< false: the profile could not be read; nothing was reset
            QString               error;
            US_GmpRunSave::Result result;

            bool stored() const { return profileRead && result.stored(); }
      };

      //! Resets the run's tables for a new acquisition; its profile's reports get tripleDropped back.
      static ResetOutcome   resetFailedRun( IUS_DB2* db, const Details& run_details );

      //! Result of the new status record of a reset run.
      struct StatusOutcome
      {
            enum Step
            {
               Done,
               ReadUser, //!< The person could not be read; nothing was written
               Create,   //!< The status record was not created
               Link      //!< The record exists but the run does not name it
            };

            Step    step{ Done };
            int     statusID{ 0 };
            QString error;
      };

      //! The createdGMPrun JSON of the signed-in person with \p comment.
      static QString        statusJson( int id, const QString& fname, const QString& lname, const QString& email, int level,
                                        const QString& comment );

      //! Creates the run's new status record as the signed-in person and links it to the run.
      static StatusOutcome  createStatusForFailedRun( IUS_DB2* db, const QString& autoflowID, const QString& comment );

      //! Progress and failures of a data cleanup.
      struct CleanupObserver
      {
            std::function<void()>                                   step;        //!< After each call
            std::function<void( int status, const QString& expID )> clearFailed; //!< clear_data_for_experiment failed
      };

      //! How a data cleanup ended.
      enum CleanupOutcome
      {
         Cleaned,
         NegativeCount, //!< count_calibration_experiments failed; the rest was skipped
         Calibration,   //!< An experiment is in a rotor calibration; the rest was skipped
         Signed         //!< The data belongs to a signed GMP run or could not be checked; nothing was deleted
      };

      //! The runs a record's filename names: both of a combined IP and RI run.
      static QStringList    runNames( const QString& filename );

      //! Why the data of the run's experiments may not be cleared, or empty. A server without the check gives empty.
      static QString        clearRefusal( IUS_DB2* db, const QString& filename );

      //! Deletes the edit profiles, models, noises and reports of the run's experiments, unless clearRefusal() has a reason.
      static CleanupOutcome cleanupRunData( IUS_DB2* db, const QString& filename, const QString& invID,
                                            const CleanupObserver& observer = CleanupObserver() );
};

#endif
