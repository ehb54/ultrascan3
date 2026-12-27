//! \file us_chromatic_history.h
#ifndef US_CHROMATIC_HISTORY_H
#define US_CHROMATIC_HISTORY_H

#include "ius_db2.h"
#include "us_chromatic_aberration.h"
#include "us_lims_version.h"

//! Resolve one instrument at one UTC instant, before exporting any optics.
//! Stored offsets already use the selected reference. Never normalize them a second time.
struct US_ChromaticHistory
{
      US_ChromaticAberration profile;
      QString                effectiveUTC;
      int                    referenceNm = 0;
      QString                notice;
      bool                   datedSupported = true; //!< False when the LIMS is older than 4.3
      //! True when the profile in use has no effective time
      bool                   isUndated() const
      {
         return !profile.isEmpty() && effectiveUTC.isEmpty();
      }

      static bool supported( IUS_DB2* db, bool& dated, QString& error )
      {
         QVersionNumber release;
         const bool     known = US_LimsVersion::read( db, release, error );
         dated                = known && release >= QVersionNumber( 4, 3 );
         return known;
      }

      //! \param undated The instrument's undated profile. Used only while the instrument has no dated entry.
      bool lookup( IUS_DB2* db, int instrument, const QString& startUTC, const QString& undated, QString& error )
      {
         *this = US_ChromaticHistory{};
         error.clear();
         if ( !supported( db, datedSupported, error ) )
         {
            return false;
         }
         if ( !datedSupported )
         {
            return useUndated( undated, "This LIMS does not support dated calibrations. ", error );
         }
         if ( instrument <= 0 )
         {
            error = "No Optima instrument was selected for calibration.";
            return false;
         }
         if ( startUTC.isEmpty() )
         {
            return uncovered( db, instrument, undated, "No experiment start time is available.", error );
         }

         db->query( QStringList{ "get_instrument_chromatic_profile", QString::number( instrument ), startUTC } );
         const int status = db->lastErrno();
         if ( status == IUS_DB2::NOROWS )
         {
            return uncovered( db, instrument, undated, "No dated calibration covers this experiment.", error );
         }
         if ( status != IUS_DB2::OK || !db->next() )
         {
            error = "Could not retrieve the dated chromatic calibration. " + db->lastError();
            return false;
         }

         return readEntry( db, error );
      }

      //! Decode the common three-column prefix of the lookup and history results.
      bool readEntry( IUS_DB2* db, QString& error )
      {
         *this = US_ChromaticHistory{};
         error.clear();
         effectiveUTC            = db->value( 0 ).toString();
         const QString reference = db->value( 1 ).toString();
         const QString stored    = db->value( 2 ).toString();
         if ( effectiveUTC.isEmpty() )
         {
            error = "Missing effective time in the calibration record.";
            return false;
         }
         if ( reference.isNull() && stored.isNull() )
         {
            notice = "Optical service ended calibration coverage at " + effectiveUTC + " UTC.";
            return true;
         }
         const int nm = reference.toInt();
         if ( nm < US_ChromaticAberration::first || nm > US_ChromaticAberration::last || stored.trimmed().isEmpty() )
         {
            error = "Invalid reference or empty chromatic calibration.";
            return false;
         }
         if ( !profile.loadStored( stored, error ) )
         {
            return false;
         }
         referenceNm = nm;
         return true;
      }

      static bool record( IUS_DB2*                      db,
                          int                           instrument,
                          const QDateTime&              effective,
                          const US_ChromaticAberration* calibration,
                          double                        reference,
                          QString&                      error )
      {
         error.clear();
         if ( instrument <= 0 || !effective.isValid() )
         {
            error = "Select a saved instrument and a valid effective time.";
            return false;
         }
         QStringList args{ calibration ? "add_instrument_chromatic_profile" : "record_instrument_optical_service",
                           QString::number( instrument ),
                           effective.toUTC().toString( "yyyy-MM-dd HH:mm:ss.zzz" ) };
         if ( calibration )
         {
            if ( calibration->isEmpty() )
            {
               error = "Load a valid calibration before recording its effective time.";
               return false;
            }
            QString stored;
            if ( !calibration->normalized( reference, stored, error ) )
            {
               return false;
            }
            args << QString::number( int( reference ) ) << stored;
         }
         if ( !IUS_DB2::requireConnected( db, "Record calibration", error ) )
         {
            return false;
         }
         const int status = db->statusQuery( args );
         if ( status == IUS_DB2::OK )
         {
            return true;
         }
         error = status == IUS_DB2::INSERTDUP ? "This instrument already has an entry at that time."
                                              : "Could not record calibration history. " + db->lastError();
         return false;
      }

   private:
      //! One dated entry of any kind, even a scheduled one, ends the use of the undated profile.
      bool uncovered( IUS_DB2* db, int instrument, const QString& undated, const QString& reason, QString& error )
      {
         db->query( QStringList{ "list_instrument_chromatic_profiles", QString::number( instrument ) } );
         if ( db->lastErrno() != IUS_DB2::OK )
         {
            error = "Could not read the calibration history. " + db->lastError();
            return false;
         }
         if ( db->next() )
         {
            notice = reason;
            return true;
         }
         return useUndated( undated, "This instrument has no dated calibrations. ", error );
      }

      bool useUndated( const QString& undated, const QString& reason, QString& error )
      {
         if ( !profile.loadStored( undated, error ) )
         {
            error = "Invalid undated chromatic calibration. " + error;
            return false;
         }
         notice =
            reason + ( profile.isEmpty() ? "The instrument has no chromatic profile." : "Using the instrument's undated profile." );
         return true;
      }
};
#endif
