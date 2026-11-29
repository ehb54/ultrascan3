//! \file us_gmp_db_signing_store.h
//! The signing store over IUS_DB2.
#ifndef US_GMP_DB_SIGNING_STORE_H
#define US_GMP_DB_SIGNING_STORE_H

#include "us_gmp_signing_store.h"

#include <QString>

#include <functional>
#include <memory>

class IUS_DB2;

//! Reads and commits a signature through the e-sign procedures, under the
//! coordination lock plan: the run's stages row, the report, e-sign and
//! e-sign history rows, then the signer's person row, all FOR UPDATE except
//! the person row (LOCK IN SHARE MODE), then the operation record.
//!
//! Every call uses a new connection from \a connect, already authenticated as
//! the service person whose GUID and password the procedures are called with.
//! A call that cannot complete leaves its connection, and with it any open
//! transaction and locks, to be dropped.
class US_GmpDbSigningStore : public IUS_GmpSigningStore
{
   public:
      using Connect = std::function< std::unique_ptr< IUS_DB2 >( QString& error ) >;

      //! \a client is recorded as @US3_CLIENT, such as "us_gmp_sign 4.3.0".
      //! A lock not granted within \a lockWaitSeconds makes the call Busy.
      US_GmpDbSigningStore( Connect connect, const QString& client, int lockWaitSeconds = 15 );

      US_GmpResult< US_GmpSnapshot >   read( int reportID, int autoflowID, const QString& dir ) override;
      US_GmpResult< US_GmpOperation >  findOperation( const QUuid& operationID ) override;
      US_GmpResult< US_GmpSignResult > commit( const US_GmpSnapshot& snapshot, const US_GmpPrepared& prepared ) override;
      US_GmpResult< QByteArray >       version( int autoflowID ) override;
      US_GmpResult< US_GmpSignResult > reassign( const US_GmpReassignment& reassignment ) override;

      //! The operation record's kind for a signature.
      static const char* const kind;
      //! The operation record's kind for a reassignment.
      static const char* const reassignKind;

   private:
      Connect connect;
      QString client;
      int     lockWaitSeconds;
};

#endif
