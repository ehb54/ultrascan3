//! \file us_lims_version.h
#ifndef US_LIMS_VERSION_H
#define US_LIMS_VERSION_H

#include "ius_db2.h"
#include <QVersionNumber>

//! The version of a LIMS, without a suffix such as -dev, for choosing between procedures of different releases.
//! This is the only place that interprets a missing procedure as an older LIMS.
struct US_LimsVersion
{
      static constexpr const char* oldestAccepted = "4.2"; //!< Fallbacks for older releases can be deleted
      static constexpr const char* lastUnreported = "4.2"; //!< Assumed for a LIMS without get_lims_version

      //! \return False when the LIMS could not be asked, or is older than \p oldest
      static bool read( IUS_DB2* db, QVersionNumber& release, QString& error, const QString& oldest = oldestAccepted )
      {
         constexpr int unknownProcedure = 1305;
         release                        = QVersionNumber();
         if ( !IUS_DB2::requireConnected( db, "LIMS version", error ) )
         {
            return false;
         }
         db->query( QStringList{ "get_lims_version" } );
         const IUS_DB2::Failure failure = db->lastFailure();
         if ( failure.serverCode == unknownProcedure && failure.text.contains( "get_lims_version" ) )
         {
            release = QVersionNumber::fromString( QString( lastUnreported ) );
         }
         else if ( failure.status != IUS_DB2::OK )
         {
            error = "Could not read the version of this LIMS. " + failure.text;
            return false;
         }
         else if ( db->next() )
         {
            release = QVersionNumber::fromString( db->value( 0 ).toString() );
         }
         if ( release.isNull() )
         {
            error = "This LIMS did not report its version.";
            return false;
         }
         if ( release < QVersionNumber::fromString( oldest ) )
         {
            error = QString( "This LIMS is version %1. UltraScan needs %2 or later. Ask the administrator to upgrade it." )
                       .arg( release.toString(), oldest );
            return false;
         }
         return true;
      }
};
#endif
