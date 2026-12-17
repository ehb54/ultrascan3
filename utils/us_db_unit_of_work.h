//! \file us_db_unit_of_work.h
#ifndef US_DB_UNIT_OF_WORK_H
#define US_DB_UNIT_OF_WORK_H

#include "ius_db2.h"
#include "us_extern.h"

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUuid>

//! \brief One atomic submission: a transaction on one connection.
//!
//! A unit of work sets the attribution variables, opens a transaction, takes
//! its locks in the global order, records its operation, runs its writes
//! through the procedures it declared, and commits.  Any failure leaves it
//! rolled back, and the attribution variables are cleared on every path.
//!
//! A deadlock or lock wait timeout ends the transaction, and the whole unit
//! of work is run again: see rerun().
class US_UTIL_EXTERN US_DbUnitOfWork
{
   public:
      //! Where a lock comes in the global order.  Locks are taken in this
      //! order; rows of one kind by ascending ID.  Rows the unit creates, and
      //! its operation record, are outside the order.
      enum class Lock
      {
         Reference = 1, //!< reference data, in share mode
         Project,
         Lab,
         Instrument,
         Rotor,
         Buffer,
         Analyte,
         Solution,
         Protocol,
         AnalysisProfile,
         ReferenceScan,
         Experiment,
         Model,
         HpcRequest,
         RunLock, //!< the GMP run's autoflowStages row
         Run,     //!< the autoflow or autoflowHistory row
         Analysis,
         Report, //!< the GMP report, e-sign and e-sign history rows
         Person  //!< always last
      };

      //! How the last step failed.
      enum class Failure
      {
         None,
         Busy,      //!< a deadlock or lock wait timeout; run the unit again
         Duplicate, //!< the operation was already recorded
         Refused,   //!< out of lock order, or a procedure not declared
         NotPermitted, //!< a procedure refused the signed-in person
         Failed,    //!< any other error
         Unknown    //!< the commit's reply was lost: it may have committed
      };

      //! What the unit of work is.
      struct Operation
      {
            QUuid         id;                   //!< the same on every retry
            QString       kind;                 //!< e.g. "gmp.sign"
            QString       roots;                //!< JSON array of {"aggregate","id"}
            int           actingPersonID = 0;   //!< the person the work is for; 0 for none
            QByteArray    requestSha256;        //!< lowercase hex
            QString       client;               //!< the program, up to 64 characters
            int           lockWaitSeconds = 15; //!< a lock not granted in time is Busy
            QSet<QString> procedures;           //!< the only procedures call() may run
      };

      US_DbUnitOfWork( IUS_DB2& db, const Operation& operation );

      //! Rolls back if not committed, and clears the attribution variables.
      ~US_DbUnitOfWork();

      US_DbUnitOfWork( const US_DbUnitOfWork& )            = delete;
      US_DbUnitOfWork& operator=( const US_DbUnitOfWork& ) = delete;

      //! Set the attribution variables and open the transaction.
      bool             begin();

      //! A locking read at \a place in the global order.  Refused when a lock
      //! later in the order is already held.
      bool             lock( Lock place, const QString& sql, int columns, QList<QStringList>& rows );

      //! A read that takes no lock of its own.
      bool             read( const QString& sql, int columns, QList<QStringList>& rows );

      //! A statement that returns no rows.
      bool             exec( const QString& sql );

      //! A declared procedure, whose status row must be 0.
      bool             call( const QStringList& procedure );

      //! Upload \a path through a declared blob procedure.
      bool             upload( const QString& path, const QString& procedure, int id );

      //! Insert the operation record: the first write, after the locks.  A
      //! concurrent attempt with the same ID waits for this one, then fails
      //! as Duplicate.
      bool             record();

      //! Store the receipt, just before commit().
      bool             setReceipt( const QByteArray& json );

      bool             commit();

      //! Roll back now, rather than at destruction.
      void             rollback();

      //! A string literal, escaped for this connection.
      QString          literal( const QString& text ) const;

      Failure          failure() const
      {
         return failed;
      }
      QString error() const
      {
         return message;
      }

      //! The connection, for steps the unit has no method for.
      IUS_DB2& connection()
      {
         return db;
      }

      //! How many times a unit of work is run before Busy is final.
      static const int                                      attempts = 3;

      //! Run \a body until it does not end Busy, at most attempts times.
      //! \a busy tells whether a result ended Busy.
      template <typename Body, typename IsBusy> static auto rerun( Body body, IsBusy busy ) -> decltype( body() )
      {
         auto result = body();
         for ( int n = 1; n < attempts && busy( result ); ++n )
         {
            result = body();
         }
         return result;
      }

   private:
      bool              fail( Failure kind, const QString& text );
      bool              fromServer( const QString& text );
      bool              fetch( const QString& sql, int columns, QList<QStringList>& rows );

      IUS_DB2&          db;
      Operation         op;
      US_DB2Transaction transaction;
      bool              attributed = false;
      bool              done       = false;
      int               highest    = 0;
      Failure           failed     = Failure::None;
      QString           message;
};

#endif
