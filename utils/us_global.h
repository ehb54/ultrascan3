//! \file us_global.h
#ifndef US_GLOBAL_H
#define US_GLOBAL_H

#include <QMutex>
#include <QPoint>
#include <QSharedPointer>
#include <QString>

#include "ius_shared_segment.h"
#include "us_extern.h"

//! \brief The result of an operation on the shared UltraScan record.
//! A failure names the step that failed and carries the system's
//! diagnostic; never a password or other content of the record.
class US_UTIL_EXTERN US_GlobalStatus
{
   public:
      //! \brief The step that failed.
      enum class Operation
      {
         None,    //!< Nothing failed
         Attach,  //!< Attaching to the existing segment
         Create,  //!< Creating the segment
         Lock,    //!< Taking the lock other processes also take
         Validate //!< The segment is too small to hold the record
      };

      US_GlobalStatus() = default;
      US_GlobalStatus( Operation operation, const QString& detail );

      bool ok() const
      {
         return op == Operation::None;
      }

      Operation operation() const
      {
         return op;
      }

      //! \brief The system's diagnostic; empty on success.
      QString detail() const
      {
         return diagnostic;
      }

      //! \brief What failed and what to do about it, for a message or log; empty on success.
      QString message() const;

   private:
      Operation op = Operation::None;
      QString   diagnostic;
};

/*! \class US_Global
    \brief The record every UltraScan process of a user shares.

    The record holds the position for the next window and the cached master
    password. It lives in a shared segment (US_SharedSegment in production)
    with the layout, key and backend of earlier releases, so programs of
    different versions started separately still share it.

    A US_Global attaches its segment when an operation first needs it and
    keeps that one attachment until it is destroyed; nothing is attached by
    constructing one. A failed attachment is tried again by the next
    operation. Each operation locks the record against other threads and
    processes, reads or changes only its own field, and says whether it
    worked.

    instance() is the process's record, as US_Session::instance() is its
    session; tests give it another segment with US_GlobalOverride.
*/
class US_UTIL_EXTERN US_Global
{
   public:
      //! \brief Size of the shared password field, in bytes.
      static constexpr int PasswdBytes = 64;

      //! \brief Size of the whole record, in bytes.
      static constexpr int RecordBytes = 72;

      //! \brief A record kept in the given segment.
      explicit US_Global( QSharedPointer<IUS_SharedSegment> segment );

      //! \brief Detaches the segment.
      ~US_Global();

      US_Global( const US_Global& )                   = delete;
      US_Global&        operator=( const US_Global& ) = delete;

      //! \brief The process's record, in the user's UltraScan segment, or the
      //! one a US_GlobalOverride has installed.
      static US_Global& instance();

      //! \brief Attach now if not yet attached. The launcher calls it at
      //! startup, so the cached unlock outlives the programs it starts.
      US_GlobalStatus   acquire();

      //! \brief Read the position for the next window.
      US_GlobalStatus   position( QPoint& point );

      //! \brief Set the position for the next window.
      US_GlobalStatus   setPosition( const QPoint& point );

      //! \brief Add delta to the position as one step no other process interrupts.
      //! \param delta  E.g. QPoint( 30, 30 ) when a window opens
      //! \param before If not null, receives the position before the change
      US_GlobalStatus   movePosition( const QPoint& delta, QPoint* before = nullptr );

      //! \brief Read the cached master password; empty when none is cached.
      US_GlobalStatus   readPasswd( QString& password );

      //! \brief Cache a master password; an empty one clears the cache.
      US_GlobalStatus   writePasswd( const QString& password );

      //! \brief Writes a password into the shared field as Latin-1, as many
      //! bytes as fit; shorter passwords are zero-terminated.
      static void       encodePasswd( const QString& pw, char ( &field )[PasswdBytes] );

      //! \brief Reads a password back from the shared field, never past its
      //! end, as the Latin-1 text encodePasswd() wrote.
      static QString    decodePasswd( const char ( &field )[PasswdBytes] );

   private:
      struct Record;

      QMutex                                     mutex; // taken before the segment's lock
      QSharedPointer<IUS_SharedSegment>          segment;
      bool                                       attached       = false;
      bool                                       started        = false; // attach() said StartedSession
      bool                                       needs_checking = false; // the record is checked once after attaching

      template <typename Change> US_GlobalStatus change( Change change );

      friend class US_GlobalOverride;
      static US_Global* override_global;
};

//! \brief Makes US_Global::instance() return a record in the given segment
//! for this object's lifetime, so tests never touch the person's record.
class US_UTIL_EXTERN US_GlobalOverride
{
   public:
      explicit US_GlobalOverride( QSharedPointer<IUS_SharedSegment> segment );
      ~US_GlobalOverride();

      US_GlobalOverride( const US_GlobalOverride& )            = delete;
      US_GlobalOverride& operator=( const US_GlobalOverride& ) = delete;

      //! \brief The record instance() now returns.
      US_Global&         global()
      {
         return replacement;
      }

   private:
      US_Global  replacement;
      US_Global* previous;
};

#endif
