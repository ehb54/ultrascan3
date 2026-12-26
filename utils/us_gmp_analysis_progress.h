//! \file us_gmp_analysis_progress.h
//! The analysis progress of a GMP run, read without widgets: each triple's stages, whether
//! it waits for a fit meniscus decision, and whether the run is ready to leave ANALYSIS.
#ifndef US_GMP_ANALYSIS_PROGRESS_H
#define US_GMP_ANALYSIS_PROGRESS_H

#include "us_extern.h"

#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>

class IUS_DB2;

class US_UTIL_EXTERN US_GmpAnalysisProgress
{
   public:
      //! One autoflowAnalysis or autoflowAnalysisHistory row.
      struct Request
      {
            int     requestID  = 0;
            int     autoflowID = 0;
            QString triple; //!< "2.A.280"
            QString status;
            QString statusMsg;
            QString nextWaitStatus;
            QString statusJson;
            QString gfacID;
            QString updateTime;
      };

      //! What the reader needs from the database, also the fixture format.
      struct Snapshot
      {
            int                autoflowID = 0;
            QString            status;
            QString            failedID;
            QString            analysisIDs;
            QString            gmpRun;
            QString            devRecord;
            QString            expType;
            QString            dataSource;
            QString            opticsFailedType;
            QMap<int, Request> live;    //!< by requestID
            QMap<int, Request> history; //!< by requestID
            QMap<int, QString> fitmen;  //!< autoflowAnalysisStages.analysisFitmen by requestID
      };

      //! Reads run \a autoflowID and the rows of its requests.  False with \a error when the run
      //! does not exist or a read fails.
      static bool        read( IUS_DB2& db, int autoflowID, Snapshot& snapshot, QString& error );

      //! The same read inside the caller's transaction, locking the run row and sharing the request rows.
      static bool        readLocked( IUS_DB2& db, int autoflowID, Snapshot& snapshot, QString& error );

      //! The progress of \a snapshot:
      //! {"autoflow_id", "run_status", "failed_id", "supported", "unsupported_reason",
      //!  "triples": [{"request_id", "triple", "location", "state", "status", "status_msg",
      //!               "next_wait_status", "update_time", "stages", "fit"}],
      //!  "complete", "blockers": [{"reason", "message", "request_id"}], "desktop_complete"}.
      //! "complete" is the server's rule: every request is in history for this run.
      //! "desktop_complete" is the desktop's rule, which also counts a live failed or canceled stage.
      static QJsonObject evaluate( const Snapshot& snapshot );

      //! What still blocks a run of \a progress when a person goes on without the requests \a without: a blocker as
      //! above, or empty.  Only requests in history that failed or were canceled can be left out, and one must be
      //! complete.  \a names returns their triples.
      static QJsonObject blockerWithout( const QJsonObject& progress, const QList<int>& without, QStringList& names );

      //! The request IDs of autoflow.analysisIDs: positive, distinct, comma separated.
      static bool        requestIDs( const QString& analysisIDs, QList<int>& ids, QString& error );

      //! Fixture conversion.
      static QJsonObject toJson( const Snapshot& snapshot );
      static bool        fromJson( const QJsonObject& json, Snapshot& snapshot, QString& error );

   private:
      static bool readIn( IUS_DB2& db, int autoflowID, bool locking, Snapshot& snapshot, QString& error );
};

#endif
