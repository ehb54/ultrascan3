//! \file us_gmp_fitmen_request.h
//! The us_gmp_fitmen program's JSON requests.
#ifndef US_GMP_FITMEN_REQUEST_H
#define US_GMP_FITMEN_REQUEST_H

#include "us_extern.h"
#include "us_gmp_fitmen_store.h"

#include <QByteArray>
#include <QString>
#include <QUuid>

struct US_UTIL_EXTERN US_GmpFitmenProgramRequest
{
      QUuid                operationID; //!< apply only
      int                  requestID = 0;
      US_GmpFitmenActor    actor;
      QByteArray           version; //!< apply only
      US_GmpFitmenSettings settings;
      US_GmpFitmenChoice   choice; //!< apply only

      //! {"request_id", "actor_person_id", "actor_guid", "settings":{"order"}?}
      static bool          previewFromJson( const QByteArray& json, US_GmpFitmenProgramRequest& request, QString& error );

      //! The preview fields plus "operation_id", "version" and
      //! "selection":{"meniscus", "bottom"?}.
      static bool          applyFromJson( const QByteArray& json, US_GmpFitmenProgramRequest& request, QString& error );
};

#endif
