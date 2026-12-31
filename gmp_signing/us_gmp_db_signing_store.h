//! \file us_gmp_db_signing_store.h
//! The signing store over IUS_DB2.
#ifndef US_GMP_DB_SIGNING_STORE_H
#define US_GMP_DB_SIGNING_STORE_H

#include "us_gmp_assign_request.h"
#include "us_db_unit_of_work.h"
#include "us_gmp_signing_store.h"

#include <QString>

#include <functional>
#include <memory>

class IUS_DB2;

//! A run's GMP report, written once when report generation finishes.
struct US_GmpPublication
{
   QUuid        operationID; //!< reused on every retry of this write
   US_GmpSigner reporter;    //!< who generated the report
   int          autoflowID = 0;
   int          autoflowStatusID = 0; //!< the run's autoflowStatus row, which records the reporter
   QString      runName;              //!< autoflowGMPReport.autoflowHistoryName
   QString      protocolName;
   QString      fileNamePdf; //!< the primary PDF's name inside the archive
   QString      archivePath; //!< the report archive to store
   QString      htmlPath;    //!< the report HTML to store
   QString      resultsPath; //!< the report results JSON to store; empty for none
   QString      reportingJson; //!< who generated it, for autoflowStatus.GMPreport
   //! SHA-256 of the fields and files, lowercase hex; empty if a file cannot be read.
   QByteArray   requestSha256() const;
};

//! A person who may take a role.
struct US_GmpCandidate
{
   int     personID = 0;
   QString label; //!< "12. Last, First"
};

//! A run's report aggregate version, and who may take each role.
struct US_GmpAssignmentView
{
   QByteArray               version;
   QList< US_GmpCandidate > operators; //!< permitted on the run's instrument
   QList< US_GmpCandidate > reviewers; //!< gmpReviewerRole REVIEWER
   QList< US_GmpCandidate > approvers; //!< gmpReviewerRole APPROVER
};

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
      //! Each write is a US_DbUnitOfWork.  A lock not granted within
      //! \a lockWaitSeconds, or a deadlock, runs the write again, and makes the
      //! call Busy after US_DbUnitOfWork::attempts tries.
      US_GmpDbSigningStore( Connect connect, const QString& client, int lockWaitSeconds = 15 );

      US_GmpResult< US_GmpSnapshot >   read( int reportID, int autoflowID, const QString& dir ) override;
      US_GmpResult< US_GmpOperation >  findOperation( const QUuid& operationID ) override;
      US_GmpResult< US_GmpSignResult > commit( const US_GmpSnapshot& snapshot, const US_GmpPrepared& prepared ) override;
      US_GmpResult< QByteArray >       version( int autoflowID ) override;
      US_GmpResult< US_GmpSignResult > reassign( const US_GmpReassignment& reassignment ) override;

      //! Writes the run's report once, in one transaction under the run lock:
      //! the report row with its archive and HTML, the reporter record, the run
      //! to E-SIGNATURES, the e-sign state started from the assigned lists, and
      //! the run's move to history.  Refused with report_exists when the run
      //! has a report or its reporting stage is taken or done; a report is
      //! never overwritten.  A retry of a committed write returns its receipt.
      US_GmpResult< US_GmpSignResult > publish( const US_GmpPublication& publication );

      //! The run's report aggregate version, read first, then who may take
      //! each role: active, enabled people of userlevel 2 or more who meet the
      //! role's rule, leaving out anyone who signed in another role.  Takes
      //! no lock and writes nothing.
      US_GmpResult< US_GmpAssignmentView > candidates( int autoflowID );

      //! Changes who signs the run's report, by person ID, in one transaction
      //! under the same locks as a signature.  The rules are
      //! US_GmpAssignment's; the names, signing order and log entry are built
      //! here from the database, and every check is made under the locks.
      //! Refused, writing nothing, with: unknown_signer, not_permitted,
      //! esign_record_missing, esign_complete, record_inconsistent,
      //! role_complete, person_not_eligible, multiple_roles or no_change;
      //! Changed with assignment_changed when the aggregate is no longer at
      //! the expected version.  A retry of a committed request returns its
      //! receipt, which carries the new signing order.
      US_GmpResult< US_GmpSignResult > assign( const US_GmpAssignRequest& request );

      //! The operation record's kind for a signature.
      static const char* const kind;
      //! The operation record's kind for a reassignment.
      static const char* const reassignKind;
      //! The operation record's kind for writing a run's report.
      static const char* const publishKind;

   private:
      //! One unit of work's description: its kind, run, acting person, request
      //! hash, and the procedures it may call.
      US_DbUnitOfWork::Operation operation( const QUuid& id, const QString& kind, int run, int acting,
                                            const QByteArray& requestSha256, const QStringList& procedures ) const;

      // One attempt at each write; the public methods run them again when a
      // lock wait or deadlock ended the attempt.
      US_GmpResult< US_GmpSignResult > commitOnce( const US_GmpSnapshot& snapshot, const US_GmpPrepared& prepared );
      US_GmpResult< US_GmpSignResult > reassignOnce( const US_GmpReassignment& reassignment );
      US_GmpResult< US_GmpSignResult > publishOnce( const US_GmpPublication& publication );
      US_GmpResult< US_GmpSignResult > assignOnce( const US_GmpAssignRequest& request );

      Connect connect;
      QString client;
      int     lockWaitSeconds;
};

#endif
