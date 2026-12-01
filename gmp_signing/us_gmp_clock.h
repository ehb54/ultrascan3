//! \file us_gmp_clock.h
//! The time a signature records, injectable for tests.
#ifndef US_GMP_CLOCK_H
#define US_GMP_CLOCK_H

#include <QDateTime>

class IUS_Clock
{
   public:
      virtual ~IUS_Clock()             = default;
      virtual QDateTime nowUtc() const = 0;
};

//! The system clock.
class US_SystemClock : public IUS_Clock
{
   public:
      QDateTime nowUtc() const override { return QDateTime::currentDateTimeUtc(); }
};

#endif
