//! \file scripted_run_db.h
// A scripted connection for the run writer tests: each stored procedure can be told what to return.
#ifndef SCRIPTED_RUN_DB_H
#define SCRIPTED_RUN_DB_H

#include <gmock/gmock.h>

#include "mock_us_db2.h"

#include "ius_db2.h"
#include "us_convert.h"
#include "us_experiment.h"
#include "us_util.h"

#include <QMap>
#include <QQueue>
#include <QStringList>

using ::testing::_;
using ::testing::An;
using ::testing::AnyNumber;
using ::testing::Invoke;
using ::testing::Return;
using ::testing::StrictMock;

namespace scripted_run
{
// A connection whose stored procedures return scripted rows and statuses; unscripted ones return OK with no rows.
class ScriptedDb : public StrictMock<US_DB2_Mock>
{
   public:
      ScriptedDb()
      {
         rowsFor["get_solutionID_from_GUID"] << ( QStringList() << "7" );

         ON_CALL( *this, query( An<const QStringList&>() ) ).WillByDefault( Invoke( this, &ScriptedDb::onQuery ) );
         ON_CALL( *this, resultQuery( _ ) ).WillByDefault( Invoke( this, &ScriptedDb::onQuery ) );
         ON_CALL( *this, rawQuery( _ ) ).WillByDefault( Invoke( this, &ScriptedDb::onRawQuery ) );
         ON_CALL( *this, transactionActive() ).WillByDefault( Invoke( [this] { return txnActive; } ) );
         ON_CALL( *this, beginTransaction( _ ) ).WillByDefault( Invoke( this, &ScriptedDb::onBegin ) );
         ON_CALL( *this, commitTransaction( _ ) ).WillByDefault( Invoke( this, &ScriptedDb::onCommit ) );
         ON_CALL( *this, rollbackTransaction( _ ) ).WillByDefault( Invoke( this, &ScriptedDb::onRollback ) );
         ON_CALL( *this, statusQuery( An<const QStringList&>() ) ).WillByDefault( Invoke( this, &ScriptedDb::onStatusQuery ) );
         ON_CALL( *this, next() ).WillByDefault( Invoke( this, &ScriptedDb::onNext ) );
         ON_CALL( *this, value( _ ) ).WillByDefault( Invoke( this, &ScriptedDb::onValue ) );
         ON_CALL( *this, lastErrno() ).WillByDefault( Invoke( [this] { return errno_; } ) );
         ON_CALL( *this, lastError() )
            .WillByDefault( Invoke( [this] { return errno_ == IUS_DB2::OK ? QString() : QString( "scripted failure" ); } ) );
         ON_CALL( *this, lastInsertID() ).WillByDefault( Invoke( [this] { return insertID; } ) );
         ON_CALL( *this, writeBlobToDB( _, _, _ ) ).WillByDefault( Invoke( this, &ScriptedDb::onBlob ) );
         EXPECT_CALL( *this, query( An<const QStringList&>() ) ).Times( AnyNumber() );
         EXPECT_CALL( *this, resultQuery( _ ) ).Times( AnyNumber() );
         EXPECT_CALL( *this, rawQuery( _ ) ).Times( AnyNumber() );
         EXPECT_CALL( *this, transactionActive() ).Times( AnyNumber() );
         EXPECT_CALL( *this, beginTransaction( _ ) ).Times( AnyNumber() );
         EXPECT_CALL( *this, commitTransaction( _ ) ).Times( AnyNumber() );
         EXPECT_CALL( *this, rollbackTransaction( _ ) ).Times( AnyNumber() );
         EXPECT_CALL( *this, statusQuery( An<const QStringList&>() ) ).Times( AnyNumber() );
         EXPECT_CALL( *this, next() ).Times( AnyNumber() );
         EXPECT_CALL( *this, value( _ ) ).Times( AnyNumber() );
         EXPECT_CALL( *this, lastErrno() ).Times( AnyNumber() );
         EXPECT_CALL( *this, lastError() ).Times( AnyNumber() );
         EXPECT_CALL( *this, lastInsertID() ).Times( AnyNumber() );
         EXPECT_CALL( *this, writeBlobToDB( _, _, _ ) ).Times( AnyNumber() );
      }

      //! Make one procedure fail; everything else keeps succeeding.
      void fail( const QString& procedure, int status = IUS_DB2::DBERROR )
      {
         statusFor[procedure] = status;
      }

      //! The server offers the atomic run import.
      void atomicServer()
      {
         rowsFor["import_run_capabilities"] << ( QStringList() << "OK" << "replace_run_data_in_import" << "1" );
         rowsFor["replace_run_data_in_import"] << ( QStringList() << "REPLACED" << "11" << "5" << "1" << "1" );
      }

      //! The replace answers with this outcome and reason instead of REPLACED.
      void refuseReplace( const QString& outcome, const QString& reason = QString() )
      {
         rowsFor["replace_run_data_in_import"].clear();
         rowsFor["replace_run_data_in_import"] << ( QStringList() << outcome << QString() << QString() << QString() << QString() );
         lastErrorText = reason;
      }

      QStringList                       called; //!< procedure names, in call order
      QStringList                       txn;    //!< begin, commit and rollback, in call order
      bool                              txnActive  = false;
      bool                              beginOK    = true;
      bool                              commitOK   = true;
      bool                              rollbackOK = true;
      QString                           lastErrorText;
      QStringList                       blobs;   //!< blob procedures, in call order
      QStringList                       blobPaths; //!< blob file paths, in call order
      QList<int>                        blobIDs;   //!< blob table IDs, in call order
      QMap<QString, QStringList>        argsFor; //!< last status-query arguments
      QMap<QString, int>                statusFor;
      int                               blobStatus = IUS_DB2::OK;
      int                               insertID   = 55;
      QMap<QString, QList<QStringList>> rowsFor; //!< rows a procedure returns

   private:
      int scripted( const QString& procedure )
      {
         return statusFor.value( procedure, IUS_DB2::OK );
      }

      void onQuery( const QStringList& args )
      {
         const QString procedure = args.value( 0 );
         called << procedure;
         argsFor[procedure] = args;
         errno_             = scripted( procedure );
         pending.clear();
         current.clear();

         if ( errno_ == IUS_DB2::OK )
         {
            for ( const QStringList& row : rowsFor.value( procedure ) )
            {
               pending.enqueue( row );
            }
         }
      }

      int onStatusQuery( const QStringList& args )
      {
         const QString procedure = args.value( 0 );
         called << procedure;
         argsFor[procedure] = args;
         errno_             = scripted( procedure );
         return errno_;
      }

      void onRawQuery( const QString& )
      {
         pending.clear();
         current.clear();
         pending.enqueue( QStringList() << lastErrorText );
      }

      bool onBegin( QString& error )
      {
         txn << "begin";
         error.clear();
         if ( !beginOK )
         {
            error = "scripted begin failure";
            return false;
         }
         txnActive = true;
         return true;
      }

      bool onCommit( QString& error )
      {
         txn << "commit";
         error.clear();
         if ( !commitOK )
         {
            error = "scripted commit failure";
            return false;
         }
         txnActive = false;
         return true;
      }

      bool onRollback( QString& error )
      {
         txn << "rollback";
         error.clear();
         txnActive = false;
         if ( !rollbackOK )
         {
            error = "scripted rollback failure";
            return false;
         }
         return true;
      }

      bool onNext()
      {
         if ( pending.isEmpty() )
         {
            current.clear();
            return false;
         }

         current = pending.dequeue();
         return true;
      }

      QVariant onValue( unsigned index )
      {
         return ( (int) index < current.size() ) ? QVariant( current[index] ) : QVariant();
      }

      int onBlob( const QString& path, const QString& procedure, const int tableID )
      {
         blobs << procedure;
         blobPaths << path;
         blobIDs << tableID;
         errno_ = blobStatus;
         return blobStatus;
      }

      QQueue<QStringList> pending;
      QStringList         current;
      int                 errno_ = IUS_DB2::OK;
};

inline US_Experiment sampleExperiment()
{
   US_Experiment experiment;
   experiment.clear();
   experiment.expID    = 11;
   experiment.invID    = 1;
   experiment.runID    = "inject-run";
   experiment.label    = "inject-run";
   experiment.comments = "";

   return experiment;
}

inline QList<US_Convert::TripleInfo> sampleTriples()
{
   US_Convert::TripleInfo triple;
   triple.clear();
   triple.tripleID              = 1;
   triple.tripleDesc            = "1 / A / 280";
   triple.tripleFilename        = "inject-run.RA.1.A.280.auc";
   triple.excluded              = false;
   triple.centerpiece           = 1;
   triple.solution.solutionID   = 7;
   triple.solution.solutionGUID = "11111111-2222-3333-4444-555555555555";
   US_Util::uuid_parse( "66666666-7777-8888-9999-aaaaaaaaaaaa", (unsigned char*) triple.tripleGUID );

   return QList<US_Convert::TripleInfo>() << triple;
}
}


#endif
