//! \file fake_gmp_signing_store.h
// The in-memory signing store: the database store's rules over plain maps.
// Its version is the same agg-v1 hash of row IDs and versions, and its commit
// checks the run lock, the report row, the signer and the operation record in
// the database store's order, then compares the version and writes.
#ifndef FAKE_GMP_SIGNING_STORE_H
#define FAKE_GMP_SIGNING_STORE_H

#include "us_gmp_aggregate_version.h"
#include "us_gmp_signing_store.h"

#include <QDir>
#include <QFile>
#include <QMap>

#include <functional>

struct FakeGmpDb
{
      struct Report
      {
            int        id    = 0;
            int        runID = 0;
            QString    runName;
            QString    fileNamePdf;
            QByteArray data;
            QByteArray html;
            qint64     version = 0;
      };
      struct Esign
      {
            int        id    = 0;
            int        runID = 0;
            QString    operators, reviewers, approvers;
            QString    status;
            QString    all = "NO";
            QByteArray data;
            qint64     version = 0;
      };
      struct Person
      {
            QString guid;
            bool    activated = true;
            bool    enabled   = true;
            int     userlevel = 2;
      };
      struct Stages
      {
            QString reporting        = "unknown";
            QString esigning         = "unknown";
            bool    reportingClaimed = false; //!< an unexpired claim by another holder
      };
      struct Operation
      {
            QByteArray requestSha256;
            QByteArray receipt;
            int        actingPersonID = 0;
      };

      QMap<int, Report>        reports; // by ID
      QMap<int, Esign>         esigns;  // by run
      QMap<int, Esign>         history; // by run
      QMap<int, Stages>        stages;  // by run
      QMap<int, Person>        people;  // by person ID
      QMap<QString, Operation> operations;
      qint64                   sequence = 1000;

      qint64                   next()
      {
         return ++sequence;
      }

      QByteArray version( int runID ) const
      {
         QList<US_GmpAggregateTable> tables;
         US_GmpAggregateTable        r{ "autoflowGMPReport", {} };
         for ( const Report& report : reports )
         {
            if ( report.runID == runID )
            {
               r.rows << QStringList{ QString::number( report.id ), QString::number( report.version ) };
            }
         }
         tables << r;
         for ( const auto* rows : { &esigns, &history } )
         {
            US_GmpAggregateTable t{ rows == &esigns ? "autoflowGMPReportEsign" : "autoflowGMPReportEsignHistory", {} };
            if ( rows->contains( runID ) )
            {
               t.rows << QStringList{ QString::number( rows->value( runID ).id ), QString::number( rows->value( runID ).version ) };
            }
            tables << t;
         }
         QString error;
         return US_GmpAggregateVersion::version( US_GmpAggregateVersion::gmpReport, tables, error );
      }
};

class FakeGmpSigningStore : public IUS_GmpSigningStore
{
   public:
      //! How the next commit fails.
      enum class Fault
      {
         None,
         BeforeCommit,     //!< the connection drops before COMMIT: nothing written
         LostAfterCommit,  //!< the connection drops during COMMIT, which took effect
         LostBeforeCommit, //!< the connection drops during COMMIT, which did not
         LockTimeout       //!< a lock wait times out
      };

      FakeGmpDb                    db;
      Fault                        fault       = Fault::None;
      bool                         lookupFails = false;
      //! Runs between prepare and commit, as another writer would.
      std::function<void()>        beforeCommit;
      int                          commits = 0;
      int                          lookups = 0;
      int                          reads   = 0;

      US_GmpResult<US_GmpSnapshot> read( int reportID, int autoflowID, const QString& dir ) override
      {
         ++reads;
         if ( !db.reports.contains( reportID ) || db.reports[reportID].runID != autoflowID )
         {
            return US_GmpResult<US_GmpSnapshot>::fail( US_GmpStoreStatus::NotFound, "no such report for the run" );
         }
         const FakeGmpDb::Report& r = db.reports[reportID];
         US_GmpSnapshot           s;
         s.reportID    = reportID;
         s.autoflowID  = autoflowID;
         s.runName     = r.runName;
         s.fileNamePdf = r.fileNamePdf;
         s.archivePath = QDir( dir ).filePath( "GMP_Report_from_DB.tar" );
         s.htmlPath    = QDir( dir ).filePath( "html_string.html" );
         if ( !write( s.archivePath, r.data ) || !write( s.htmlPath, r.html ) )
         {
            return US_GmpResult<US_GmpSnapshot>::fail( US_GmpStoreStatus::Failed, "could not write the download" );
         }
         if ( db.esigns.contains( autoflowID ) )
         {
            const FakeGmpDb::Esign& e = db.esigns[autoflowID];
            s.eSignID                 = e.id;
            s.operatorsJson           = e.operators;
            s.reviewersJson           = e.reviewers;
            s.approversJson           = e.approvers;
            s.eSignStatusJson         = e.status;
            s.eSignStatusAll          = e.all;
         }
         if ( db.history.contains( autoflowID ) )
         {
            s.hasHistory        = true;
            s.historyStatusJson = db.history[autoflowID].status;
         }
         s.aggregateVersion = db.version( autoflowID );
         return US_GmpResult<US_GmpSnapshot>::ok( s );
      }

      US_GmpResult<US_GmpOperation> findOperation( const QUuid& operationID ) override
      {
         ++lookups;
         if ( lookupFails )
         {
            return US_GmpResult<US_GmpOperation>::fail( US_GmpStoreStatus::Failed, "lookup failed" );
         }
         const QString key = operationID.toString( QUuid::WithoutBraces );
         if ( !db.operations.contains( key ) )
         {
            return US_GmpResult<US_GmpOperation>::fail( US_GmpStoreStatus::NotFound, "" );
         }
         US_GmpOperation op;
         op.requestSha256 = db.operations[key].requestSha256;
         US_GmpSignResult::fromJson( db.operations[key].receipt, op.receipt );
         return US_GmpResult<US_GmpOperation>::ok( op );
      }

      US_GmpResult<US_GmpSignResult> commit( const US_GmpSnapshot& snapshot, const US_GmpPrepared& prepared ) override
      {
         using R = US_GmpResult<US_GmpSignResult>;
         ++commits;
         if ( beforeCommit )
         {
            beforeCommit();
         }
         const Fault f = fault;
         fault         = Fault::None;
         if ( f == Fault::LockTimeout )
         {
            return R::fail( US_GmpStoreStatus::Busy, "lock wait timeout", "lock_timeout" );
         }
         if ( f == Fault::BeforeCommit )
         {
            return R::fail( US_GmpStoreStatus::Failed, "connection lost" );
         }

         const int run = snapshot.autoflowID;
         if ( !db.stages.contains( run ) )
         {
            return R::fail( US_GmpStoreStatus::Failed, "the run has no stages row", "run_missing" );
         }
         const FakeGmpDb::Stages& st = db.stages[run];
         if ( st.reportingClaimed || st.reporting == "STARTED" || st.esigning == "STARTED" )
         {
            return R::fail( US_GmpStoreStatus::Busy, "the run is locked", "run_locked" );
         }
         if ( !db.reports.contains( snapshot.reportID ) || db.reports[snapshot.reportID].runID != run )
         {
            return R::fail( US_GmpStoreStatus::Changed, "the report is gone", "report_changed" );
         }
         QString refusal;
         if ( !signerMaySign( prepared.signer, refusal ) )
         {
            return R::fail( US_GmpStoreStatus::Refused, "the signer may not sign", refusal );
         }
         const QString key = prepared.operationID.toString( QUuid::WithoutBraces );
         if ( db.operations.contains( key ) )
         {
            return R::fail( US_GmpStoreStatus::Duplicate, "operation already recorded" );
         }
         if ( db.version( run ) != snapshot.aggregateVersion || !db.esigns.contains( run ) )
         {
            return R::fail( US_GmpStoreStatus::Changed, "the report changed", "report_changed" );
         }

         if ( f == Fault::LostBeforeCommit )
         {
            return R::fail( US_GmpStoreStatus::Unknown, "connection lost during COMMIT" );
         }

         FakeGmpDb::Esign& e  = db.esigns[run];
         e.status             = prepared.eSignStatusJson;
         e.all                = prepared.eSignStatusAll;
         e.data               = contents( prepared.sheetPath );
         e.version            = db.next();
         FakeGmpDb::Report& r = db.reports[snapshot.reportID];
         r.data               = contents( prepared.archivePath );
         r.version            = db.next();
         if ( prepared.isFinal() )
         {
            FakeGmpDb::Esign h = e;
            h.version          = db.next();
            db.history[run]    = h;
            db.esigns.remove( run );
         }
         db.operations[key] = { prepared.requestSha256, prepared.receipt.toJson(), prepared.signer.personID };

         if ( f == Fault::LostAfterCommit )
         {
            return R::fail( US_GmpStoreStatus::Unknown, "connection lost during COMMIT" );
         }
         return R::ok( prepared.receipt );
      }

   private:
      bool signerMaySign( const US_GmpSigner& signer, QString& refusal ) const
      {
         if ( !db.people.contains( signer.personID ) || db.people[signer.personID].guid != signer.personGUID )
         {
            refusal = "unknown_signer";
            return false;
         }
         const FakeGmpDb::Person& p = db.people[signer.personID];
         if ( !p.activated || !p.enabled )
         {
            refusal = "inactive";
            return false;
         }
         if ( p.userlevel < 2 )
         {
            refusal = "below_analyst";
            return false;
         }
         return true;
      }

      static bool write( const QString& path, const QByteArray& bytes )
      {
         QFile f( path );
         return f.open( QIODevice::WriteOnly ) && f.write( bytes ) == bytes.size();
      }

      static QByteArray contents( const QString& path )
      {
         QFile f( path );
         return f.open( QIODevice::ReadOnly ) ? f.readAll() : QByteArray();
      }
};

#endif
