//! \file us_gmp_signing_store.h
//! What signing reads from and writes to the database.
#ifndef US_GMP_SIGNING_STORE_H
#define US_GMP_SIGNING_STORE_H

#include "us_gmp_sign_request.h"
#include "us_gmp_sign_result.h"

#include <QByteArray>
#include <QString>
#include <QUuid>

//! How a store call ended.
enum class US_GmpStoreStatus
{
   Ok,
   NotFound,   //!< read: no such report for the run; findOperation: no record
   Duplicate,  //!< commit: another attempt recorded this operation ID first
   Busy,       //!< the run is locked, a lock wait timed out, or a deadlock rolled back
   Changed,    //!< commit: the report aggregate changed since it was read
   Refused,    //!< commit: the signer may not sign (reason says why)
   Failed,     //!< nothing was written
   Unknown     //!< the connection was lost during COMMIT
};

template< typename T >
struct US_GmpResult
{
   US_GmpStoreStatus status = US_GmpStoreStatus::Failed;
   QString           reason; //!< for Refused and Changed: the result's reason
   QString           error;  //!< for people and logs; never holds a comment or password
   T                 value{};

   static US_GmpResult ok( const T& value )
   {
      US_GmpResult r;
      r.status = US_GmpStoreStatus::Ok;
      r.value  = value;
      return r;
   }
   static US_GmpResult fail( US_GmpStoreStatus status, const QString& error, const QString& reason = QString() )
   {
      US_GmpResult r;
      r.status = status;
      r.error  = error;
      r.reason = reason;
      return r;
   }
};

//! The report as signing found it, read without locks.
struct US_GmpSnapshot
{
   int        reportID   = 0;
   int        autoflowID = 0;
   QString    runName;      //!< autoflowGMPReport.autoflowHistoryName
   QString    fileNamePdf;  //!< autoflowGMPReport.fileNamePdf
   QString    archivePath;  //!< the downloaded archive (autoflowGMPReport.data)
   QString    htmlPath;     //!< the downloaded report HTML (autoflowGMPReport.html_s)
   //! The base PDF digest the database records for the report, lowercase
   //! hex; empty when it records none.  A base PDF report is signed only
   //! when it is recorded and matches.
   QByteArray basePdfSha256;

   int        eSignID = 0;  //!< 0 when the run has no e-sign row
   QString    operatorsJson;
   QString    reviewersJson;
   QString    approversJson;
   QString    eSignStatusJson;
   QString    eSignStatusAll;

   bool       hasHistory = false; //!< the run's e-sign row has moved to history
   QString    historyStatusJson;

   QByteArray aggregateVersion; //!< the gmpReport aggregate's version when read
};

//! The signature, ready to write.
struct US_GmpPrepared
{
   QUuid            operationID;
   QByteArray       requestSha256;
   US_GmpSigner     signer;
   QString          eSignStatusJson; //!< the new state
   QString          eSignStatusAll;  //!< "YES" when this is the final signature
   QString          archivePath;     //!< the new archive
   QString          sheetPath;       //!< the new eSignatures.pdf
   US_GmpSignResult receipt;         //!< what this signature reports, kept in its operation record

   bool             isFinal() const { return eSignStatusAll == "YES"; }
};

//! New signer lists for a run, as an administrator set them.
struct US_GmpReassignment
{
   QUuid        operationID;     //!< reused on every retry of this reassignment
   QByteArray   requestSha256;   //!< of the values below; a retry must match it
   US_GmpSigner admin;           //!< who reassigns
   int          autoflowID = 0;  //!< the run
   QString      autoflowName;    //!< the e-sign row's name, when the run has none yet
   QByteArray   expectedVersion; //!< the gmpReport aggregate's version the lists were based on
   QString      operatorsJson;
   QString      reviewersJson;
   QString      approversJson;
   QString      smeJson;
   QString      eSignStatusJson; //!< the new state: signatures kept, the rest to sign
   QString      logJson;         //!< the new createUpdateLogJson
   //! SHA-256 of the lists, state and log, lowercase hex.
   QByteArray   valuesSha256() const;
};

//! A recorded operation.
struct US_GmpOperation
{
   QByteArray       requestSha256;
   US_GmpSignResult receipt;
};

//! The database side of signing.  US_GmpDbSigningStore implements it over
//! IUS_DB2; tests use an in-memory fake with the same rules.
class IUS_GmpSigningStore
{
   public:
      virtual ~IUS_GmpSigningStore() = default;

      //! Reads the report \a reportID, which must belong to the run
      //! \a autoflowID, its e-sign and history rows, and downloads its archive
      //! and HTML into \a dir.  Takes no lock and writes nothing.
      virtual US_GmpResult< US_GmpSnapshot > read( int reportID, int autoflowID, const QString& dir ) = 0;

      //! The committed record of \a operationID, if any.  A commit of it still
      //! in progress is waited for.
      virtual US_GmpResult< US_GmpOperation > findOperation( const QUuid& operationID ) = 0;

      //! Writes \a prepared in one transaction, if the run is not locked, the
      //! signer is an active analyst or above with the request's GUID, no other
      //! attempt recorded the operation ID, and the report aggregate is as
      //! \a snapshot saw it.  Returns the receipt it recorded.
      virtual US_GmpResult< US_GmpSignResult > commit( const US_GmpSnapshot& snapshot, const US_GmpPrepared& prepared ) = 0;
      //! The gmpReport aggregate's version for the run \a autoflowID, read
      //! without locks.  Read it before what a reassignment is based on.
      virtual US_GmpResult< QByteArray > version( int autoflowID ) = 0;
      //! Writes \a reassignment in one transaction, under the same locks as a
      //! signature, if the run is not locked, the aggregate is still at
      //! \a reassignment.expectedVersion and the run's e-sign row has not moved
      //! to history.  A run with no e-sign row gets one, linked to the run.  A
      //! retry of a committed reassignment returns its receipt.
      virtual US_GmpResult< US_GmpSignResult > reassign( const US_GmpReassignment& reassignment ) = 0;
};

#endif
