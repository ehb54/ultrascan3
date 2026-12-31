//! \file us_gmp_fitmen_store.h
//! Preview and apply of a manual GMP FITMEN decision, and the automatic one.
//! The desktop and the headless program both commit a manual one through apply().
#ifndef US_GMP_FITMEN_STORE_H
#define US_GMP_FITMEN_STORE_H

#include "us_extern.h"
#include "us_gmp_fitmen_result.h"
#include "us_gmp_fitmen_selection.h"

#include <QUuid>

#include <functional>
#include <memory>

class IUS_DB2;

//! The person the decision is made for.
struct US_GmpFitmenActor
{
      int     personID = 0;
      QString personGUID;
};

class US_UTIL_EXTERN US_GmpFitmenStore
{
   public:
      using Connect = std::function<std::unique_ptr<IUS_DB2>( QString& error )>;

      //! The declared procedures of the commit.
      static QStringList procedures();
      //! The operation record's kind.
      static const char* kind;

      US_GmpFitmenStore( Connect connect, const QString& client, int lockWaitSeconds = 15 );

      //! The review of \a requestID for \a actor at \a settings.  Writes nothing.
      US_GmpFitmenResult preview( int requestID, const US_GmpFitmenActor& actor, const US_GmpFitmenSettings& settings );

      //! Commits \a choice for \a requestID, reviewed at \a version and
      //! \a settings, as one transaction.  A repeat of \a operationID with the
      //! same request returns the first outcome.
      US_GmpFitmenResult apply( const QUuid&                operationID,
                                int                         requestID,
                                const US_GmpFitmenActor&    actor,
                                const QByteArray&           version,
                                const US_GmpFitmenSettings& settings,
                                const US_GmpFitmenChoice&   choice );

      //! Commits the best fit of \a requestID, a request of run \a autoflowID at FITMEN_AUTO, as one
      //! transaction, computed from the rows it locks.  A fit the desktop would cancel the triple for is
      //! refused as not eligible and nothing is written, so a person decides.
      US_GmpFitmenResult applyAutomatic( const QUuid& operationID, int autoflowID, int requestID, const US_GmpFitmenActor& actor );

      //! The hash an operation record keeps for an automatic request.
      static QByteArray  automaticSha256( int autoflowID, int requestID, const US_GmpFitmenActor& actor );

      //! The hash an operation record keeps for an apply request.
      static QByteArray  requestSha256( int                         requestID,
                                        const US_GmpFitmenActor&    actor,
                                        const QByteArray&           version,
                                        const US_GmpFitmenSettings& settings,
                                        const US_GmpFitmenChoice&   choice );

   private:
      US_GmpFitmenResult applyOnce( const QUuid&                operationID,
                                    int                         requestID,
                                    const US_GmpFitmenActor&    actor,
                                    const QByteArray&           version,
                                    const US_GmpFitmenSettings& settings,
                                    const US_GmpFitmenChoice&   choice,
                                    const QByteArray&           sha,
                                    int                         automaticRun = 0 );
      //! The stored outcome of \a operationID: true with \a result when found or reused.
      bool               receipt( IUS_DB2& db, const QUuid& operationID, const QByteArray& sha, US_GmpFitmenResult& result );

      Connect            connect;
      QString            client;
      int                lockWaitSeconds;
};

#endif
