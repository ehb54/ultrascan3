//! \file mock_us_shared_segment.h
#ifndef MOCK_US_SHARED_SEGMENT_H
#define MOCK_US_SHARED_SEGMENT_H

#include <gmock/gmock.h>

#include "ius_shared_segment.h"

//! \brief A segment whose every call a test scripts and checks.
//! For the protocol US_Global follows: when it attaches, locks and unlocks.
//! Give data() a buffer of the record's size for operations that succeed.
class MockSharedSegment : public IUS_SharedSegment
{
   public:
      MOCK_METHOD( Attach, attach, ( QString & error ), ( override ) );
      MOCK_METHOD( bool, lock, ( QString & error ), ( override ) );
      MOCK_METHOD( void, unlock, (), ( override ) );
      MOCK_METHOD( char*, data, (), ( override ) );
      MOCK_METHOD( qsizetype, size, (), ( const, override ) );
      MOCK_METHOD( void, detach, (), ( override ) );
};

#endif
