//! \file us_shared_segment.h
#ifndef US_SHARED_SEGMENT_H
#define US_SHARED_SEGMENT_H

#include <memory>

#include "ius_shared_segment.h"
#include "us_extern.h"

//! \brief The operating system's shared memory, under a name.
//!
//! On macOS and Windows it is Qt's QSharedMemory with the name as its legacy
//! key, so it uses the same backend and native key as earlier releases
//! (System V on macOS, a named file mapping on Windows); the segment goes
//! away when its last process detaches. On Linux it is System V directly,
//! as in earlier releases, with a System V semaphore of the same key as its
//! lock (released by the kernel if its holder dies); the segment stays after
//! its last process detaches, and the next attacher is told StartedSession.
class US_UTIL_EXTERN US_SharedSegment : public IUS_SharedSegment
{
   public:
      //! \param name The segment's name, such as personalName()
      //! \param size The bytes to create it with, and the least an existing one must have
      US_SharedSegment( const QString& name, qsizetype size );
      ~US_SharedSegment() override;

      US_SharedSegment( const US_SharedSegment& )            = delete;
      US_SharedSegment& operator=( const US_SharedSegment& ) = delete;

      //! \brief The name of the user's UltraScan segment, as every release uses it.
      static QString    personalName();

      Attach            attach( QString& error ) override;
      bool              lock( QString& error ) override;
      void              unlock() override;
      char*             data() override;
      qsizetype         size() const override;
      void              detach() override;

   private:
      struct Native;
      std::unique_ptr<Native> native;
};

#endif
