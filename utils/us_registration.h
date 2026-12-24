//! \file us_registration.h
#ifndef US_REGISTRATION_H
#define US_REGISTRATION_H
#include "us_extern.h"
#include <QtCore>

struct US_UTIL_EXTERN US_Registration
{
      enum Status
      {
         Missing,
         Invalid,
         Unsupported,
         Future,
         Expired,
         Valid,
         WriteError,
         Older
      };
      Status                 status = Missing;
      qint64                 expiry = 0;
      QByteArray             term;
      static bool            enabled();
      static US_Registration check( const QByteArray&, qint64 now = QDateTime::currentSecsSinceEpoch() );
      static US_Registration current();
      static US_Registration install( const QByteArray& );
      static QString         directory();
};
#endif
