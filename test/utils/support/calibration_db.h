//! \file calibration_db.h
// A scripted LIMS for the chromatic calibration tests.
#ifndef CALIBRATION_DB_H
#define CALIBRATION_DB_H

#include "mock_us_db2.h"
#include "us_chromatic_history.h"

namespace calibration_lims
{
const QString     start = "2026-03-15 09:00:00.123456";
const QStringList lookup{ "get_instrument_chromatic_profile", "101", start };

inline QString    storedProfile( double offset )
{
   QStringList rows;
   for ( int nm = 190; nm <= 800; ++nm )
   {
      rows << QString( "(%1,%2)" ).arg( nm ).arg( nm == 249 ? offset : 0 );
   }
   return rows.join( " " );
}

// A server with dated calibrations must never use this profile.
const QString undated = storedProfile( 0.009 );

// Answers get_lims_version and the dated lookup separately. Records every call.
class CalibrationDB : public testing::NiceMock<US_DB2_Mock>
{
   public:
      struct Answer
      {
            Failure            failure;
            QList<QStringList> rows;
      };
      Answer             version{ {}, { { "4.3.0-dev" } } };
      Answer             profile;
      Answer             entries{ {}, { { start, "NULL", "NULL", "past" } } }; // the instrument's whole history
      Answer             instrument{ {}, { QStringList( 17, "NULL" ) } }; // the instrument record, without an undated profile
      QList<QStringList> calls;

      using US_DB2_Mock::query;
      bool isConnected() override
      {
         return true;
      }
      void query( const QStringList& args ) override
      {
         calls << args;
         row = -1;
      }
      bool next() override
      {
         return ++row < current().rows.size();
      }
      QVariant value( unsigned i ) override
      {
         const QString text = current().rows.at( row ).at( i );
         return text == "NULL" ? QVariant() : QVariant( text );
      }
      int lastErrno() override
      {
         return current().failure.status;
      }
      QString lastError() override
      {
         return current().failure.text;
      }
      Failure lastFailure() override
      {
         return current().failure;
      }

   private:
      int           row = -1;
      const Answer& current() const
      {
         const QString procedure = calls.last().first();
         if ( procedure == "get_instrument_info_new" )
         {
            return instrument;
         }
         return procedure == "get_lims_version" ? version : procedure == lookup.first() ? profile : entries;
      }
};

} // namespace calibration_lims

#endif
