//! \file us_shared_secret.h
#ifndef US_SHARED_SECRET_H
#define US_SHARED_SECRET_H

#include <QSharedMemory>
#include <QString>

#include "us_extern.h"

//! \brief One secret in shared memory, for a limited time, so the programs a
//! person has running do not each ask for it.
//!
//! A segment holds one secret and whom it is for. It is apart from US_Global's,
//! whose size older programs depend on, and lasts while a program holds an
//! object for it. Like the cached master password, any program running as the
//! same user can read it.
class US_UTIL_EXTERN US_SharedSecret
{
   public:
      //! \brief The longest secret held, in UTF-8 bytes
      static constexpr int Capacity = 255;

      //! \param segment The segment's name, e.g. userSegment()
      explicit US_SharedSecret( const QString& segment );

      ~US_SharedSecret();
      Q_DISABLE_COPY( US_SharedSecret )

      //! \brief This user's segment for a purpose. Empty on Windows if the
      //! account's SID cannot be read, which leaves nothing to attach to.
      static QString userSegment( const QString& purpose );

      //! \brief Keep the network sign-in's segment for as long as this process
      //! runs. The launcher does, so it lasts while UltraScan is open.
      static void    holdForProcess();

      //! \brief The secret held for this owner, or empty if none or expired.
      QString        load( const QString& owner );

      //! \brief Hold this owner's secret, replacing any other.
      //! \return False if it cannot be held
      bool           save( const QString& owner, const QString& secret, int seconds );

      //! \brief Forget this owner's secret. A non-null expected value clears only that password.
      bool           clear( const QString& owner, const QString& expected = QString() );

#ifdef Q_OS_UNIX
      //! \brief The lock file for a segment, in a directory only this user
      //! can enter, or empty if there is none
      static QString lockFile( const QString& segment );
#endif

   private:
      struct Slot
      {
            char   owner[65]; //!< SHA-256 of the owner, in hex
            qint64 expires;   //!< Seconds since the epoch
            char   secret[Capacity + 1];
      };

      // Returns the slot under its interprocess lock. The caller releases it.
      Slot* lockSlot();
      void  unlockSlot();
#ifdef Q_OS_UNIX
      QString keyName;
      int     lockFd    = -1;
      int     segmentId = -1;
      Slot*   mapping   = nullptr;
#else
      QSharedMemory memory;
#endif
};

#endif
