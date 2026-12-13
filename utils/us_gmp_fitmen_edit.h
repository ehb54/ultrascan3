//! \file us_gmp_fitmen_edit.h
//! Rewrites the meniscus and bottom of an edit profile's XML exactly as
//! US_FitMeniscus::edit_update does.
#ifndef US_GMP_FITMEN_EDIT_H
#define US_GMP_FITMEN_EDIT_H

#include "us_extern.h"
#include <QByteArray>
#include <QString>

//! What an edit profile holds that the FITMEN decision reads.
struct US_GmpFitmenEditInfo
{
   bool    ok = false;
   QString error;
   double  meniscus  = 0.0;
   double  bottom    = 0.0; //!< 0 when the profile has no bottom
   bool    hasBottom = false;
   double  dataLeft  = 0.0; //!< <data_range left="...">
   QString editGUID;
};

namespace US_GmpFitmenEdit
{
   //! The text the desktop works on: the profile read line by line, each line
   //! ended with "\n".
   US_UTIL_EXTERN QString normalized( const QByteArray& xml );

   //! The meniscus, bottom, data-range left and edit GUID of \a xml.
   US_UTIL_EXTERN US_GmpFitmenEditInfo read( const QByteArray& xml );

   //! \a xml with the meniscus (when \a setMeniscus) and the bottom (when
   //! \a setBottom) replaced by the 5-decimal values; a bottom line is
   //! inserted after the meniscus line when there is none.  Empty, with
   //! \a error set, when the profile has no meniscus or data-range line.
   US_UTIL_EXTERN QByteArray rewrite( const QByteArray& xml, bool setMeniscus, double meniscus, bool setBottom, double bottom,
                                      QString& error );
} // namespace US_GmpFitmenEdit

#endif
