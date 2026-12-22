//! \file us_capability.h
#ifndef US_CAPABILITY_H
#define US_CAPABILITY_H

#include "ius_db2.h"
#include "us_extern.h"

#include <QList>
#include <QPair>
#include <QString>

//! The server's answer to a *_capabilities procedure: which atomic operations it offers.
class US_UTIL_EXTERN US_Capability
{
   public:
      //! An operation name and contract version.
      using Operation = QPair<QString, int>;

      //! True for outcome OK when every required operation is listed.
      static bool offers( const QString& outcome, const QList<Operation>& operations, const QList<Operation>& required );

      //! Calls \p procedure; false when the call fails, else the last row's outcome and the operations of the OK rows.
      static bool read( IUS_DB2* db, const QString& procedure, QString& outcome, QList<Operation>& operations );

      //! True when \p procedure answers OK and lists every required operation; a missing procedure or failed call gives false.
      static bool query( IUS_DB2* db, const QString& procedure, const QList<Operation>& required );
};
#endif
