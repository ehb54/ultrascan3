//! \file us_lims_features.h
#ifndef US_LIMS_FEATURES_H
#define US_LIMS_FEATURES_H

#include "ius_db2.h"
#include <QMap>
#include <QVersionNumber>

//! The release line of a LIMS and the optional features it lists in get_lims_features.
//! This is the only place that interprets a missing procedure as an older LIMS.
struct US_LimsFeatures
{
      static constexpr const char* oldestAccepted = "4.2"; //!< Fallbacks for older releases can be deleted
      static constexpr const char* lastUnlisted   = "4.2"; //!< Assumed for a LIMS without get_lims_features

      QVersionNumber               release;
      QMap<QString, int>           features; //!< Name and interface version

      //! \return False when the LIMS could not be asked, or is older than \p oldest
      bool                         read( IUS_DB2* db, QString& error, const QString& oldest = oldestAccepted )
      {
         constexpr int unknownProcedure = 1305;
         *this                          = US_LimsFeatures{};
         if ( !IUS_DB2::requireConnected( db, "LIMS features", error ) )
         {
            return false;
         }
         db->query( QStringList{ "get_lims_features" } );
         const IUS_DB2::Failure failure = db->lastFailure();
         if ( failure.serverCode == unknownProcedure && failure.text.contains( "get_lims_features" ) )
         {
            release = QVersionNumber::fromString( QString( lastUnlisted ) );
         }
         else if ( failure.status != IUS_DB2::OK )
         {
            error = "Could not read the version and features of this LIMS. " + failure.text;
            return false;
         }
         else
         {
            while ( db->next() )
            {
               const QString name    = db->value( 0 ).toString();
               const QString version = db->value( 1 ).toString();
               if ( name == "lims" )
               {
                  release = QVersionNumber::fromString( version );
               }
               else
               {
                  features.insert( name, version.toInt() );
               }
            }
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

      //! \param version   The interface version that the caller was written for
      //! \param supported True when the LIMS lists the feature
      //! \return False on a read error or another interface version. Neither means that the feature is absent.
      static bool supports( IUS_DB2* db, const QString& feature, int version, bool& supported, QString& error )
      {
         US_LimsFeatures lims;
         supported = false;
         if ( !lims.read( db, error ) )
         {
            return false;
         }
         supported = lims.features.contains( feature );
         if ( supported && lims.features.value( feature ) != version )
         {
            error = QString( "This LIMS needs another version of UltraScan for %1." ).arg( feature );
            return false;
         }
         return true;
      }
};
#endif
