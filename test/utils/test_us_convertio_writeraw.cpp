//! \file test_us_convertio_writeraw.cpp
// Failure injection at every write stage of US_ConvertIO::writeRawDataToDB().
//
// The writer takes an IUS_DB2*, so a scripted stand-in can fail one stored
// procedure at a time and the caller's reporting and
// cleanup can be checked without a server.  The live rollback contract is a
// separate thing, established against a real database; what these pin is that
// the writer notices each failure, says which one it was, and still runs the
// cleanup that nontransactional GUI callers depend on.

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "mock_us_db2.h"

#include "ius_db2.h"
#include "us_convert.h"
#include "us_convertio.h"
#include "us_experiment.h"
#include "us_util.h"

#include <QMap>
#include <QQueue>
#include <QRegularExpression>
#include <QStringList>

using ::testing::_;
using ::testing::An;
using ::testing::AnyNumber;
using ::testing::Invoke;
using ::testing::Return;
using ::testing::StrictMock;

namespace
{
// A connection whose every stored procedure can be told what to return.
//
// Rows are scripted per procedure so the writer's two listing loops and its
// solution lookup behave; anything not scripted returns OK with no rows.
// Calls outside the scripted methods fail the test.
class ScriptedDb : public StrictMock<US_DB2_Mock>
{
   public:
      ScriptedDb()
      {
         rowsFor["get_solutionID_from_GUID"] << ( QStringList() << "7" );

         ON_CALL( *this, query( An<const QStringList&>() ) ).WillByDefault( Invoke( this, &ScriptedDb::onQuery ) );
         ON_CALL( *this, statusQuery( An<const QStringList&>() ) ).WillByDefault( Invoke( this, &ScriptedDb::onStatusQuery ) );
         ON_CALL( *this, next() ).WillByDefault( Invoke( this, &ScriptedDb::onNext ) );
         ON_CALL( *this, value( _ ) ).WillByDefault( Invoke( this, &ScriptedDb::onValue ) );
         ON_CALL( *this, lastErrno() ).WillByDefault( Invoke( [this] { return errno_; } ) );
         ON_CALL( *this, lastError() )
            .WillByDefault( Invoke( [this] { return errno_ == IUS_DB2::OK ? QString() : QString( "scripted failure" ); } ) );
         ON_CALL( *this, lastInsertID() ).WillByDefault( Invoke( [this] { return insertID; } ) );
         ON_CALL( *this, writeBlobToDB( _, _, _ ) ).WillByDefault( Invoke( this, &ScriptedDb::onBlob ) );
         EXPECT_CALL( *this, query( An<const QStringList&>() ) ).Times( AnyNumber() );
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

      QStringList                called;  //!< procedure names, in call order
      QStringList                blobs;   //!< blob procedures, in call order
      QStringList                blobPaths; //!< blob file paths, in call order
      QList<int>                 blobIDs;   //!< blob table IDs, in call order
      QMap<QString, QStringList> argsFor; //!< last status-query arguments
      QStringList                rawDataChannels; //!< channel argument of each new_rawData
      QList<QStringList>         associations;    //!< experiment, solution, channel rows kept like experimentSolutionChannel
      QMap<QString, int>         statusFor;
      int                        blobStatus = IUS_DB2::OK;
      int                        insertID   = 55;

   private:
      int scripted( const QString& procedure )
      {
         return statusFor.value( procedure, IUS_DB2::OK );
      }

      void onQuery( const QStringList& args )
      {
         const QString procedure = args.value( 0 );
         called << procedure;
         errno_ = scripted( procedure );
         pending.clear();
         current.clear();

         if ( errno_ == IUS_DB2::OK && procedure == "get_solutionIDs" )
         {
            for ( const QStringList& row : associations )
            {
               pending.enqueue( QStringList() << row[1] );
            }
         }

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

         if ( procedure == "new_rawData" )
         {
            rawDataChannels << args.last();
         }

         if ( errno_ == IUS_DB2::OK && procedure == "new_experiment_solution" )
         {
            associations << args.mid( 1 );
         }
         else if ( errno_ == IUS_DB2::OK && ( procedure == "delete_experiment_solutions" || procedure == "delete_experiment" ) )
         {
            associations.clear();
         }

         return errno_;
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

      QMap<QString, QList<QStringList>> rowsFor;
      QQueue<QStringList>               pending;
      QStringList                       current;
      int                               errno_ = IUS_DB2::OK;
};

US_Experiment sampleExperiment()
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

QList<US_Convert::TripleInfo> sampleTriples()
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

// Two channels of one cell that use the same solution.
QList<US_Convert::TripleInfo> twoChannelTriples()
{
   QList<US_Convert::TripleInfo> triples = sampleTriples();
   US_Convert::TripleInfo        second  = triples[0];
   second.tripleID                       = 2;
   second.tripleDesc                     = "1 / B / 280";
   second.tripleFilename                 = "inject-run.RA.1.B.280.auc";
   US_Util::uuid_parse( "66666666-7777-8888-9999-bbbbbbbbbbbb", (unsigned char*) second.tripleGUID );
   triples << second;

   return triples;
}
}

class WriteRawDataInjectionTest : public ::testing::Test
{
   protected:
      QString write()
      {
         US_Experiment                 experiment = sampleExperiment();
         QList<US_Convert::TripleInfo> t          = sampleTriples();

         return US_ConvertIO::writeRawDataToDB( experiment, t, "/runs/inject/", &db );
      }

      static QString status()
      {
         return QString::number( IUS_DB2::DBERROR );
      }

      static QString aucPath()
      {
         return "/runs/inject/inject-run.RA.1.A.280.auc";
      }

      ScriptedDb db;
};

TEST_F( WriteRawDataInjectionTest, WritesARunAndDoesNotCleanUpAfterItself )
{
   const QString error = write();

   EXPECT_TRUE( error.isEmpty() ) << error.toStdString();
   // The cleanup only runs on failure, so a clean write never deletes the
   // experiment it just populated.
   EXPECT_EQ( db.called,
              ( QStringList{ "get_edit_desc_by_runID",
                             "get_mrecs_desc",
                             "delete_rawData",
                             "delete_experiment_solutions",
                             "delete_cell_experiments",
                             "get_solutionID_from_GUID",
                             "new_rawData",
                             "all_cell_experiments",
                             "new_cell_experiment",
                             "new_experiment_solution" } ) );
   EXPECT_EQ( db.blobs, QStringList{ "upload_aucData" } );
   // The .auc file goes to the rawData row just inserted (lastInsertID 55),
   // not to the experiment (ID 11).
   EXPECT_EQ( db.blobPaths, QStringList{ aucPath() } );
   EXPECT_EQ( db.blobIDs, QList<int>{ 55 } );

   for ( const QString& procedure : QStringList{ "delete_rawData", "delete_experiment_solutions", "delete_cell_experiments" } )
   {
      EXPECT_EQ( db.argsFor[procedure], ( QStringList{ procedure, "11" } ) );
   }
   EXPECT_EQ(
      db.argsFor["new_rawData"],
      ( QStringList{
         "new_rawData", "66666666-7777-8888-9999-aaaaaaaaaaaa", "inject-run", "inject-run.RA.1.A.280.auc", "", "11", "7", "1" } ) );
   const QStringList cell = db.argsFor["new_cell_experiment"];
   ASSERT_EQ( cell.size(), 6 );
   EXPECT_EQ( cell[0], QString( "new_cell_experiment" ) );
   EXPECT_TRUE( QRegularExpression( "^[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}$" ).match( cell[1] ).hasMatch() )
      << cell[1].toStdString();
   EXPECT_EQ( cell.mid( 2 ), ( QStringList{ "1", "1", "1", "11" } ) );
   EXPECT_EQ( db.argsFor["new_experiment_solution"], ( QStringList{ "new_experiment_solution", "11", "7", "1" } ) );
}

TEST_F( WriteRawDataInjectionTest, PreservesBothChannelsOnFirstSaveAndResaveWithASharedSolution )
{
   const QList<QStringList> both{ { "11", "7", "1" }, { "11", "7", "2" } };
   US_Experiment            experiment = sampleExperiment();

   for ( int save = 1; save <= 2; ++save )
   {
      SCOPED_TRACE( save );
      db.rawDataChannels.clear();
      QList<US_Convert::TripleInfo> triples = twoChannelTriples();
      ASSERT_TRUE( US_ConvertIO::writeRawDataToDB( experiment, triples, "/runs/inject/", &db ).isEmpty() );
      EXPECT_EQ( db.rawDataChannels, ( QStringList{ "1", "2" } ) );
      EXPECT_EQ( db.associations, both );
   }
}

TEST_F( WriteRawDataInjectionTest, KeepsEachChannelsAssociationWhenChannelsShareASolutionAndTheWriteIsRetried )
{
   const QList<QStringList>      both{ { "11", "7", "1" }, { "11", "7", "2" } };

   // First attempt: the uploads fail, so the run is rolled back.
   QList<US_Convert::TripleInfo> triples    = twoChannelTriples();
   US_Experiment                 experiment = sampleExperiment();
   db.blobStatus                            = IUS_DB2::DBERROR;
   EXPECT_FALSE( US_ConvertIO::writeRawDataToDB( experiment, triples, "/runs/inject/", &db ).isEmpty() );
   EXPECT_TRUE( db.associations.isEmpty() );
   db.blobStatus = IUS_DB2::OK;
   db.rawDataChannels.clear();

   // The retry starts over and must again associate the solution with each channel.
   triples = twoChannelTriples();
   EXPECT_TRUE( US_ConvertIO::writeRawDataToDB( experiment, triples, "/runs/inject/", &db ).isEmpty() );
   EXPECT_EQ( db.associations, both );
   EXPECT_EQ( db.rawDataChannels, ( QStringList{ "1", "2" } ) );
}

TEST_F( WriteRawDataInjectionTest, StoresASingleChannelTripleAsChannelOne )
{
   US_Experiment                 experiment = sampleExperiment();
   QList<US_Convert::TripleInfo> triples    = sampleTriples();
   triples[0].tripleDesc                    = "1 / S / 280";

   EXPECT_TRUE( US_ConvertIO::writeRawDataToDB( experiment, triples, "/runs/inject/", &db ).isEmpty() );
   EXPECT_EQ( db.rawDataChannels, ( QStringList{ "1" } ) );
   EXPECT_EQ( db.argsFor["new_experiment_solution"], ( QStringList{ "new_experiment_solution", "11", "7", "1" } ) );
   EXPECT_EQ( db.argsFor["new_cell_experiment"].mid( 2 ), ( QStringList{ "1", "0", "1", "11" } ) );
}

TEST_F( WriteRawDataInjectionTest, StoresAChannelAfterBAsChannelOneAndKeepsItsCellRecord )
{
   US_Experiment                 experiment = sampleExperiment();
   QList<US_Convert::TripleInfo> triples    = sampleTriples();
   triples[0].tripleDesc                    = "1 / C / 280";

   EXPECT_TRUE( US_ConvertIO::writeRawDataToDB( experiment, triples, "/runs/inject/", &db ).isEmpty() );
   EXPECT_EQ( db.rawDataChannels, ( QStringList{ "1" } ) );
   EXPECT_EQ( db.argsFor["new_experiment_solution"], ( QStringList{ "new_experiment_solution", "11", "7", "1" } ) );
   EXPECT_EQ( db.argsFor["new_cell_experiment"].mid( 2 ), ( QStringList{ "1", "3", "1", "11" } ) );
}

TEST_F( WriteRawDataInjectionTest, RejectsInvalidLastChannelBeforeReplacingAnExistingRun )
{
   for ( const QString& description : QStringList{ "1 / Z / 280", "1 /  / 280", "1 / AB / 280", "1" } )
   {
      SCOPED_TRACE( description.toStdString() );
      ScriptedDb    store;
      US_Experiment experiment = sampleExperiment();
      auto          triples    = twoChannelTriples();
      ASSERT_TRUE( US_ConvertIO::writeRawDataToDB( experiment, triples, "/runs/inject/", &store ).isEmpty() );
      const auto saved = store.associations;
      ASSERT_EQ( saved.size(), 2 );
      store.called.clear();
      store.blobs.clear();
      store.rawDataChannels.clear();
      triples                   = twoChannelTriples();
      triples.last().tripleDesc = description;
      const QString error       = US_ConvertIO::writeRawDataToDB( experiment, triples, "/runs/inject/", &store );
      EXPECT_TRUE( error.contains( "does not name a channel" ) ) << error.toStdString();
      EXPECT_TRUE( store.called.isEmpty() );
      EXPECT_TRUE( store.blobs.isEmpty() );
      EXPECT_EQ( store.associations, saved );
      triples.last().excluded = true;
      EXPECT_TRUE( US_ConvertIO::validateChannels( triples ).isEmpty() );

      triples = twoChannelTriples();
      ASSERT_TRUE( US_ConvertIO::writeRawDataToDB( experiment, triples, "/runs/inject/", &store ).isEmpty() );
      EXPECT_EQ( store.associations, saved );
      EXPECT_EQ( store.rawDataChannels, ( QStringList{ "1", "2" } ) );
   }
}

TEST_F( WriteRawDataInjectionTest, StopsBeforeTheTriplesWhenTheRawDeleteFails )
{
   db.fail( "delete_rawData" );

   const QString error = write();

   EXPECT_EQ( error, QString( US_ConvertIO::deleteRawDataFailedMessage ).arg( status(), "scripted failure" ) );

   // Nothing was written, so there is nothing to clean up and no experiment
   // to delete.
   EXPECT_FALSE( db.called.contains( "new_rawData" ) );
   EXPECT_FALSE( db.called.contains( "delete_experiment" ) );
   EXPECT_TRUE( db.blobs.isEmpty() );
}

TEST_F( WriteRawDataInjectionTest, ReportsAFailedExperimentSolutionDelete )
{
   db.fail( "delete_experiment_solutions" );

   EXPECT_EQ( write(), QString( US_ConvertIO::deleteExperimentSolutionsFailedMessage ).arg( status(), "scripted failure" ) );
   EXPECT_FALSE( db.called.contains( "new_rawData" ) );
}

TEST_F( WriteRawDataInjectionTest, ReportsAFailedCellExperimentDelete )
{
   db.fail( "delete_cell_experiments" );

   EXPECT_EQ( write(), QString( US_ConvertIO::deleteCellExperimentsFailedMessage ).arg( status(), "scripted failure" ) );
   EXPECT_FALSE( db.called.contains( "new_rawData" ) );
}

TEST_F( WriteRawDataInjectionTest, NamesTheFileWhenTheRawRowFails )
{
   db.fail( "new_rawData" );

   const QString error = write();

   EXPECT_EQ( error, QString( US_ConvertIO::aucFileFailedMessage ).arg( aucPath(), "scripted failure" ) );

   // No row, so no blob was attempted.
   EXPECT_TRUE( db.blobs.isEmpty() );

   // And the experiment is deleted so the run ID is not left tainted.
   EXPECT_TRUE( db.called.contains( "delete_experiment" ) );
}

TEST_F( WriteRawDataInjectionTest, NamesTheFileWhenTheRawBlobFails )
{
   db.blobStatus = IUS_DB2::DBERROR;

   const QString error = write();

   EXPECT_EQ( error, QString( US_ConvertIO::aucFileUnreadableMessage ).arg( aucPath(), "scripted failure" ) );
   EXPECT_EQ( db.blobs, QStringList{ "upload_aucData" } );
   EXPECT_TRUE( db.called.contains( "delete_experiment" ) );
}

TEST_F( WriteRawDataInjectionTest, ReportsAFailedCellRecord )
{
   db.fail( "new_cell_experiment" );

   const QString error = write();

   const QString cellGUID = db.argsFor["new_cell_experiment"].value( 1 );
   ASSERT_FALSE( cellGUID.isEmpty() );
   EXPECT_EQ( error, QString( US_ConvertIO::cellRecordFailedMessage ).arg( cellGUID, status(), "scripted failure" ) );
   EXPECT_TRUE( db.called.contains( "delete_experiment" ) );
}

TEST_F( WriteRawDataInjectionTest, ReportsAFailedExperimentSolutionLink )
{
   db.fail( "new_experiment_solution" );

   const QString error = write();

   EXPECT_EQ( error,
              QString( US_ConvertIO::experimentSolutionLinkFailedMessage )
                 .arg( "11", "11111111-2222-3333-4444-555555555555", status(), "scripted failure" ) );
   EXPECT_TRUE( db.called.contains( "delete_experiment" ) );
}

TEST_F( WriteRawDataInjectionTest, AddsTheCleanupsOwnFailureToTheReport )
{
   // The cleanup is a last resort and can itself fail.  When it does, the
   // caller has to hear about both, because the run ID really is tainted then.
   db.fail( "new_rawData" );
   db.fail( "delete_experiment" );

   const QString error = write();

   EXPECT_EQ( error,
              QString( US_ConvertIO::aucFileFailedMessage ).arg( aucPath(), "scripted failure" ) +
                 QString( US_ConvertIO::deleteExperimentFailedMessage ).arg( "11", "scripted failure" ) );
}
