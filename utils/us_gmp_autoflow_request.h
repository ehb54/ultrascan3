//! \file us_gmp_autoflow_request.h
//! The us_gmp_autoflow program's JSON requests.
#ifndef US_GMP_AUTOFLOW_REQUEST_H
#define US_GMP_AUTOFLOW_REQUEST_H

#include "us_extern.h"
#include "us_gmp_autoflow_store.h"

#include <QByteArray>
#include <QString>
#include <QUuid>

struct US_UTIL_EXTERN US_GmpAutoflowRequest
{
      QString
         command; //!< import-prepare, import-save, edit-prepare, edit-save, analysis-status, analysis-fit, analysis-cancel or analysis-complete
      int                  autoflowID = 0;
      US_GmpAutoflowActor  actor;
      QUuid                operationID;   //!< saves, analysis-fit, analysis-cancel and analysis-complete
      int                  requestID = 0; //!< analysis-fit, analysis-cancel: the triple's analysis request
      QString              analysisIDs; //!< analysis-complete: the requests the caller observed
      QList<int>           without;     //!< analysis-complete: failed or canceled requests a person goes on without
      QByteArray           version;     //!< saves only
      QString              comment;     //!< saves, analysis-cancel, and analysis-complete with \a without
      US_GmpImportDecision import;
      US_GmpEditDecision   edit;
      US_GmpScanView       scanView; //!< prepares only

      static QStringList   commands();

      //! {"autoflow_id", "actor_person_id", "actor_guid"}, all that analysis-status takes, and, for a save, "operation_id", "version"
      //! and "comment".  The import adds "reference_center", "drop_channels" and "drop_comment"; the
      //! edit adds "triples": {"2.A.280": {"meniscus", "reason"}}.  A prepare may give "scan_view":
      //! {"max_scans", "max_points"}, each 2 to 100000.
      static bool fromJson( const QString& command, const QByteArray& json, US_GmpAutoflowRequest& request, QString& error );
};

#endif
