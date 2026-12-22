//! \file ius_shared_segment.h
#ifndef IUS_SHARED_SEGMENT_H
#define IUS_SHARED_SEGMENT_H

#include <QString>
#include <QtGlobal>

//! \brief One named block of memory that the user's processes share.
//! Only the native operations: attaching, locking against other processes
//! and detaching. What the bytes mean is the caller's business (US_Global
//! keeps the UltraScan record in one). The production segment is
//! US_SharedSegment; tests use a mock or an in-memory segment.
//!
//! One object holds at most one native attachment. Its members are not
//! thread-safe; the caller serializes them.
class IUS_SharedSegment
{
   public:
      //! \brief The outcome of attach().
      enum class Attach
      {
         Joined,         //!< Attached; the contents are whatever is there
         StartedSession, //!< Attached as the only process; the bytes were zeroed before any other process could use them
         AttachFailed,   //!< The segment exists but could not be attached
         CreateFailed,   //!< The segment does not exist and could not be created
         TooSmall        //!< The segment exists but is smaller than requested; it is left unchanged and not attached
      };

      virtual ~IUS_SharedSegment() = default;

      //! \brief Attach, creating the segment when it does not exist.
      //! Called again while attached, reports the state again without
      //! another native attachment. A failure may be tried again later.
      //! \param error Receives the system's diagnostic on failure
      virtual Attach    attach( QString& error ) = 0;

      //! \brief Wait until no other process or object holds the lock, and take it.
      //! Only valid after attach() returned Joined or StartedSession.
      virtual bool      lock( QString& error ) = 0;

      //! \brief Release the lock taken by lock().
      virtual void      unlock() = 0;

      //! \brief The attached bytes, or null when not attached.
      virtual char*     data() = 0;

      //! \brief The attached segment's size in bytes, 0 when not attached.
      virtual qsizetype size() const = 0;

      //! \brief Give up the attachment, if there is one; safe in any state.
      //! Never removes a segment another process still uses.
      virtual void      detach() = 0;
};

#endif
