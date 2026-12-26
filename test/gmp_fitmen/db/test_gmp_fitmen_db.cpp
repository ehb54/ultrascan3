//! \file test_gmp_fitmen_db.cpp
// The FITMEN commit on a disposable database loaded with us3_sql (us3.sql,
// us3_procedures.sql, us3_row_version_triggers.sql), as an analyst-level
// service login, never an administrator.
//
//   US3_TEST_GMP_DB_HOST            host or host:port
//   US3_TEST_GMP_DB_NAME            the loaded database; the tables used are emptied
//   US3_TEST_GMP_DB_USER            the service login: SELECT, INSERT, UPDATE, DELETE, EXECUTE
//   US3_TEST_GMP_DB_PASSWORD
//   US3_TEST_GMP_DB_ADMIN_USER      seeds the tables and kills connections
//   US3_TEST_GMP_DB_ADMIN_PASSWORD
#include <gtest/gtest.h>

#include "us_db2.h"
#include "us_gmp_fitmen_request.h"
#include "us_gmp_fitmen_store.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QUuid>

#include <atomic>
#include <thread>

namespace
{
const int     kRun             = 610;
const int     kStatus          = 61;
const int     kExperiment      = 9610;
const int     kOwner           = 10;
const int     kOperator        = 11;
const int     kAdmin           = 12;
const int     kStranger        = 13;
const int     kService         = 900;
const char*   kServicePassword = "service-pw";
const char*   kClient          = "us_gmp_fitmen test";
const QString kFile            = "GMP-Fitmen-Run";
const int     kR260 = 7001, kR280 = 7002, kR2A = 7003;
const int     kE260 = 8001, kE280 = 8002, kE2A = 8003;
const char*   kOp    = "6b1f3c2a-0000-4000-8000-000000000001";
const char*   kOther = "6b1f3c2a-0000-4000-8000-000000000002";

QString       guidOf( int person )
{
   return QString( "00000000-0000-4000-8000-%1" ).arg( person, 12, 10, QChar( '0' ) );
}

US_GmpFitmenActor actor( int person )
{
   return US_GmpFitmenActor{ person, guidOf( person ) };
}

QString profile( const QString& wavelength, double left = 5.98 )
{
   return QString( "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE US_Edit>\n<experiment type=\"Velocity\">\n"
                   "    <identification>\n        <runid value=\"%1\"/>\n"
                   "        <editGUID value=\"10000000-0000-4000-8000-000000000%2\"/>\n    </identification>\n"
                   "    <run cell=\"1\" channel=\"A\" wavelength=\"%2\">\n        <parameters>\n"
                   "            <meniscus radius=\"5.90000000\"/>\n"
                   "            <data_range left=\"%3\" right=\"7.10000000\"/>\n"
                   "        </parameters>\n    </run>\n</experiment>\n" )
      .arg( kFile, wavelength )
      .arg( left, 0, 'f', 8 );
}

struct Env
{
      QString host, name, user, password, adminUser, adminPassword;
      bool    set() const
      {
         return !host.isEmpty() && !name.isEmpty() && !user.isEmpty() && !adminUser.isEmpty();
      }
      static Env read()
      {
         return { qEnvironmentVariable( "US3_TEST_GMP_DB_HOST" ),       qEnvironmentVariable( "US3_TEST_GMP_DB_NAME" ),
                  qEnvironmentVariable( "US3_TEST_GMP_DB_USER" ),       qEnvironmentVariable( "US3_TEST_GMP_DB_PASSWORD" ),
                  qEnvironmentVariable( "US3_TEST_GMP_DB_ADMIN_USER" ), qEnvironmentVariable( "US3_TEST_GMP_DB_ADMIN_PASSWORD" ) };
      }
};

class Admin
{
   public:
      bool open( const Env& env, QString& error )
      {
         return db.connect( env.host, env.name, env.adminUser, env.adminPassword, error );
      }
      void exec( const QString& sql )
      {
         db.rawQuery( sql );
         EXPECT_EQ( db.lastServerErrno(), 0 ) << sql.left( 300 ).toStdString() << ": " << db.lastError().toStdString();
      }
      QStringList row( const QString& sql, int columns )
      {
         db.rawQuery( sql );
         EXPECT_EQ( db.lastServerErrno(), 0 ) << sql.toStdString() << ": " << db.lastError().toStdString();
         QStringList out;
         if ( db.next() )
         {
            for ( int i = 0; i < columns; ++i )
            {
               out << db.value( i ).toString();
            }
         }
         return out;
      }
      QString one( const QString& sql )
      {
         return row( sql, 1 ).value( 0 );
      }
      US_DB2 db;
};

//! Forwards everything; can be killed by the administrator before or after one step.
class KillableDb : public IUS_DB2
{
   public:
      enum class Plan
      {
         None,
         KillBefore,
         KillAfter,
         LoseReplyAfterCommit
      };
      KillableDb( std::unique_ptr<US_DB2> inner, Admin* admin, Plan plan, int at, std::atomic<int>* steps ) :
          inner( std::move( inner ) ),
          admin( admin ),
          plan( plan ),
          at( at ),
          steps( steps )
      {
         this->inner->rawQuery( "SELECT CONNECTION_ID()" );
         this->inner->next();
         id = this->inner->value( 0 ).toString();
      }
      bool connect( const QString& m, QString& e ) override
      {
         return inner->connect( m, e );
      }
      bool connect( const QString& h, const QString& d, const QString& u, const QString& p, QString& e ) override
      {
         return inner->connect( h, d, u, p, e );
      }
      bool transactionActive() const override
      {
         return inner->transactionActive();
      }
      bool beginTransaction( QString& e ) override
      {
         return step( [&] { return inner->beginTransaction( e ); } );
      }
      bool commitTransaction( QString& e ) override
      {
         if ( plan == Plan::LoseReplyAfterCommit )
         {
            inner->commitTransaction( e );
            forced = 2013;
            e      = "Lost connection to server during query";
            return false;
         }
         return step( [&] { return inner->commitTransaction( e ); } );
      }
      bool rollbackTransaction( QString& e ) override
      {
         return inner->rollbackTransaction( e );
      }
      void query( const QString& q ) override
      {
         step(
            [&]
            {
               inner->query( q );
               return true;
            } );
      }
      void query( const QStringList& a ) override
      {
         step(
            [&]
            {
               inner->query( a );
               return true;
            } );
      }
      int statusQuery( const QString& q ) override
      {
         int s = 0;
         step(
            [&]
            {
               s = inner->statusQuery( q );
               return true;
            } );
         return s;
      }
      int statusQuery( const QStringList& a ) override
      {
         int s = 0;
         step(
            [&]
            {
               s = inner->statusQuery( a );
               return true;
            } );
         return s;
      }
      bool next() override
      {
         return inner->next();
      }
      QVariant value( unsigned i ) override
      {
         return inner->value( i );
      }
      bool isConnected() override
      {
         return inner->isConnected();
      }
      QString lastError() override
      {
         return inner->lastError();
      }
      int lastErrno() override
      {
         return inner->lastErrno();
      }
      int lastInsertID() override
      {
         return inner->lastInsertID();
      }
      int lastServerErrno() override
      {
         return forced ? forced : inner->lastServerErrno();
      }
      bool test_db_connection( const QString& h, const QString& d, const QString& u, const QString& p, QString& e ) override
      {
         return inner->test_db_connection( h, d, u, p, e );
      }
      bool test_secure_connection( const QString& h,
                                   const QString& d,
                                   const QString& u,
                                   const QString& p,
                                   const QString& m,
                                   const QString& w,
                                   QString&       e ) override
      {
         return inner->test_secure_connection( h, d, u, p, m, w, e );
      }
      int writeBlobToDB( const QString& f, const QString& p, const int i ) override
      {
         return inner->writeBlobToDB( f, p, i );
      }
      int readBlobFromDB( const QString& f, const QString& p, const int i ) override
      {
         return inner->readBlobFromDB( f, p, i );
      }
      void rawQuery( const QString& q ) override
      {
         step(
            [&]
            {
               inner->rawQuery( q );
               return true;
            } );
      }
      int functionQuery( const QStringList& a ) override
      {
         int s = 0;
         step(
            [&]
            {
               s = inner->functionQuery( a );
               return true;
            } );
         return s;
      }
      int numRows() override
      {
         return inner->numRows();
      }
      QString lastDebug() override
      {
         return inner->lastDebug();
      }
      unsigned long mysqlEscapeString( QByteArray& to, QByteArray& from, unsigned long n ) override
      {
         return inner->mysqlEscapeString( to, from, n );
      }

   private:
      template <typename F> bool step( F f )
      {
         forced      = 0;
         const int n = count++;
         if ( steps )
         {
            ++*steps;
         }
         if ( plan == Plan::KillBefore && n == at )
         {
            admin->exec( "KILL CONNECTION " + id );
         }
         const bool ok = f();
         if ( plan == Plan::KillAfter && n == at )
         {
            admin->exec( "KILL CONNECTION " + id );
         }
         return ok;
      }
      std::unique_ptr<US_DB2> inner;
      Admin*                  admin;
      Plan                    plan;
      int                     at;
      std::atomic<int>*       steps;
      int                     count  = 0;
      int                     forced = 0;
      QString                 id;
};

class US_GmpFitmenDb : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         env = Env::read();
         if ( !env.set() )
         {
            GTEST_SKIP() << "US3_TEST_GMP_DB_HOST, _NAME, _USER and _ADMIN_USER not set";
         }
         QString error;
         ASSERT_TRUE( admin.open( env, error ) ) << error.toStdString();
         seed();
      }

      //! A GMP run in analysis: channel 1.A at 260 and 280, channel 2.A at 260;
      //! 1.A.260 waits at manual FITMEN with nine FM models.
      void seed( const QString& submitted = "FITMEN" )
      {
         admin.exec( "SET SESSION sql_mode = '', SESSION foreign_key_checks = 0" );
         admin.exec( "DROP TRIGGER IF EXISTS fitmen_test_fail" );
         // Records of gmp kinds are never deleted; TRUNCATE fires no trigger.
         admin.exec( "TRUNCATE TABLE operationRecord" );
         for ( const char* t : { "autoflowAnalysisStages",
                                 "autoflowAnalysis",
                                 "autoflowAnalysisHistory",
                                 "autoflowStatus",
                                 "autoflowStages",
                                 "autoflow",
                                 "noise",
                                 "modelPerson",
                                 "model",
                                 "editedData",
                                 "rawData",
                                 "experiment" } )
         {
            admin.exec( QString( "DELETE FROM %1" ).arg( t ) );
         }
         admin.exec( QString( "DELETE FROM people WHERE personID IN (%1, %2, %3, %4, %5)" )
                        .arg( kOwner )
                        .arg( kOperator )
                        .arg( kAdmin )
                        .arg( kStranger )
                        .arg( kService ) );
         for ( int id : { kOwner, kOperator, kAdmin, kStranger, kService } )
         {
            admin.exec( QString( "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, "
                                 "userlevel, gmpReviewerRole, userNamePAM ) VALUES ( %1, '%2', 'F%1', 'L%1', 'p%1@test', "
                                 "MD5('%3'), 1, %4, 'NONE', 'pam%1' )" )
                           .arg( id )
                           .arg( guidOf( id ), id == kService ? kServicePassword : "pw" )
                           .arg( id == kAdmin ? 3 : 2 ) );
         }
         admin.exec( QString( "INSERT INTO autoflow ( ID, protName, runName, status, invID, operatorID, gmpRun, filename, "
                              "statusID, devRecord, expType, dataSource ) VALUES ( %1, 'P', '%2', 'ANALYSIS', %3, %4, "
                              "'YES', '%2', %5, 'NO', 'VELOCITY', 'dataDiskAUC' )" )
                        .arg( kRun )
                        .arg( kFile )
                        .arg( kOwner )
                        .arg( kOperator )
                        .arg( kStatus ) );
         admin.exec( QString( "INSERT INTO autoflowStatus ( ID, autoflowID ) VALUES ( %1, %2 )" ).arg( kStatus ).arg( kRun ) );
         admin.exec( QString( "INSERT INTO autoflowStages ( autoflowID ) VALUES ( %1 )" ).arg( kRun ) );
         admin.exec( QString( "INSERT INTO experiment ( experimentID, experimentGUID, runID, label ) "
                              "VALUES ( %1, UUID(), '%2', '%2' )" )
                        .arg( kExperiment )
                        .arg( kFile ) );
         admin.exec( QString( "INSERT INTO rawData ( rawDataID, rawDataGUID, label, filename, experimentID ) VALUES "
                              "( %1, UUID(), '%2', '%2.RI.1.A.260.auc', %1 )" )
                        .arg( kExperiment )
                        .arg( kFile ) );
         const QList<QPair<int, QString>> edits{ { kE260, "RI.1.A.260" }, { kE280, "RI.1.A.280" }, { kE2A, "RI.2.A.260" } };
         for ( const auto& e : edits )
         {
            admin.exec( QString( "INSERT INTO editedData ( editedDataID, rawDataID, editGUID, label, data, filename ) "
                                 "VALUES ( %1, %2, UUID(), '%3', '%4', '%3.e1.%5.xml' )" )
                           .arg( e.first )
                           .arg( kExperiment )
                           .arg( kFile, profile( e.second.section( '.', -1 ) ), e.second ) );
         }
         const QList<QPair<int, QString>> requests{ { kR260, "1.A.260" }, { kR280, "1.A.280" }, { kR2A, "2.A.260" } };
         for ( const auto& r : requests )
         {
            const QString json = QString( "{\"to_process\":[\"2DSA_IT\"],\"submitted\":\"%1\"}" ).arg( submitted );
            admin.exec( QString( "INSERT INTO autoflowAnalysis ( requestID, tripleName, filename, invID, statusJson, "
                                 "status, autoflowID ) VALUES ( %1, '%2', '%3', %4, '%5', 'WAIT', %6 )" )
                           .arg( r.first )
                           .arg( r.second, kFile )
                           .arg( kOwner )
                           .arg( json )
                           .arg( kRun ) );
            admin.exec( QString( "INSERT INTO autoflowAnalysisStages ( requestID ) VALUES ( %1 )" ).arg( r.first ) );
         }
         for ( int ii = 0; ii < 9; ii++ )
         {
            const double  m    = 5.82 + 0.01 * ii;
            const double  rmsd = 0.004 + 0.5 * ( m - 5.86 ) * ( m - 5.86 );
            const QString desc = QString( "%1.1A260.ee1_a2612010101_2DSA-FM_%2_i%3-m%4.model" )
                                    .arg( kFile )
                                    .arg( kR260 )
                                    .arg( ii + 1, 2, 10, QChar( '0' ) )
                                    .arg( qRound( m * 10000 ) );
            addModel( 500 + ii, kE260, desc, m, rmsd * rmsd );
         }
      }

      void addModel( int id, int edit, const QString& desc, double meniscus, double variance )
      {
         admin.exec( QString( "INSERT INTO model ( modelID, editedDataID, modelGUID, meniscus, variance, description, xml ) "
                              "VALUES ( %1, %2, UUID(), %3, %4, '%5', '<model description=\"%5\"/>' )" )
                        .arg( id )
                        .arg( edit )
                        .arg( meniscus, 0, 'f', 6 )
                        .arg( variance, 0, 'e', 10 )
                        .arg( desc ) );
         admin.exec( QString( "INSERT INTO modelPerson ( modelID, personID ) VALUES ( %1, %2 )" ).arg( id ).arg( kOwner ) );
         admin.exec( QString( "INSERT INTO noise ( noiseGUID, editedDataID, modelID, modelGUID, noiseType, description, xml ) "
                              "VALUES ( UUID(), %1, %2, UUID(), 'ti_noise', 'n', '<noise/>' )" )
                        .arg( edit )
                        .arg( id ) );
      }

      US_GmpFitmenStore::Connect connector( KillableDb::Plan  plan  = KillableDb::Plan::None,
                                            int               at    = -1,
                                            std::atomic<int>* steps = nullptr )
      {
         return [this, plan, at, steps]( QString& error ) -> std::unique_ptr<IUS_DB2>
         {
            auto db = std::make_unique<US_DB2>();
            if ( !db->connectAuthenticated(
                    env.host, env.name, env.user, env.password, guidOf( kService ), kServicePassword, error ) )
            {
               return nullptr;
            }
            return std::make_unique<KillableDb>( std::move( db ), &admin, plan, at, steps );
         };
      }

      US_GmpFitmenResult preview( int person, int request = kR260 )
      {
         US_GmpFitmenStore store( connector(), kClient, 5 );
         return store.preview( request, actor( person ), US_GmpFitmenSettings() );
      }

      US_GmpFitmenResult apply( US_GmpFitmenStore& store,
                                const char*        op,
                                int                person,
                                const QByteArray&  version,
                                double             meniscus,
                                int                request = kR260 )
      {
         US_GmpFitmenChoice c;
         c.hasMeniscus = true;
         c.meniscus    = meniscus;
         return store.apply( QUuid( QString( op ) ), request, actor( person ), version, US_GmpFitmenSettings(), c );
      }

      US_GmpFitmenResult apply( const char* op, int person, const QByteArray& version, double meniscus, int request = kR260 )
      {
         US_GmpFitmenStore store( connector(), kClient, 5 );
         return apply( store, op, person, version, meniscus, request );
      }

      //! The database state a decision touches, as text.
      QString state()
      {
         return admin.one( QString( "SELECT CONCAT_WS( '|', "
                                    "(SELECT GROUP_CONCAT( MD5( data ) ORDER BY editedDataID ) FROM editedData), "
                                    "(SELECT GROUP_CONCAT( modelID ORDER BY modelID ) FROM model), "
                                    "(SELECT COUNT(*) FROM noise), (SELECT COUNT(*) FROM modelPerson), "
                                    "(SELECT GROUP_CONCAT( analysisFitmen ORDER BY requestID ) FROM autoflowAnalysisStages), "
                                    "(SELECT GROUP_CONCAT( CONCAT( requestID, ':', IFNULL( nextWaitStatus, '' ) ) "
                                    "ORDER BY requestID ) FROM autoflowAnalysis), "
                                    "(SELECT IFNULL( analysis, '' ) FROM autoflowStatus WHERE ID = %1), "
                                    "(SELECT COUNT(*) FROM operationRecord) )" )
                              .arg( kStatus ) );
      }

      void expectWhole( int person, double meniscus )
      {
         const QString m = QString::asprintf( "<meniscus radius=\"%.5f\"/>", meniscus );
         EXPECT_TRUE( admin.one( QString( "SELECT data FROM editedData WHERE editedDataID = %1" ).arg( kE260 ) ).contains( m ) );
         EXPECT_TRUE( admin.one( QString( "SELECT data FROM editedData WHERE editedDataID = %1" ).arg( kE280 ) ).contains( m ) );
         EXPECT_FALSE( admin.one( QString( "SELECT data FROM editedData WHERE editedDataID = %1" ).arg( kE2A ) ).contains( m ) );
         EXPECT_EQ( admin.one( "SELECT GROUP_CONCAT( modelID ) FROM model" ), "504" );
         EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM noise" ), "1" );
         EXPECT_EQ( admin.one( QString( "SELECT analysisFitmen FROM autoflowAnalysisStages WHERE requestID = %1" ).arg( kR260 ) ),
                    "STARTED" );
         EXPECT_EQ( admin.one( "SELECT GROUP_CONCAT( requestID ORDER BY requestID ) FROM autoflowAnalysis "
                               "WHERE nextWaitStatus = 'COMPLETE'" ),
                    QString( "%1,%2" ).arg( kR260 ).arg( kR280 ) );
         const QString audit = admin.one( QString( "SELECT analysis FROM autoflowStatus WHERE ID = %1" ).arg( kStatus ) );
         EXPECT_TRUE( audit.contains( QString( "1 / A / 260" ) ) ) << audit.toStdString();
         EXPECT_TRUE( audit.contains( QString( "by F%1, L%1" ).arg( person ) ) ) << audit.toStdString();
         EXPECT_EQ( audit.count( "by F" ), 1 );
         EXPECT_EQ( admin.row( "SELECT actingPersonID, authPersonID, kind FROM operationRecord", 3 ),
                    QStringList() << QString::number( person ) << QString::number( kService ) << "gmp.fitmen" );
      }

      Env   env;
      Admin admin;
};
} // namespace

TEST_F( US_GmpFitmenDb, PreviewWritesNothingAndFollowsTheRunRule )
{
   const QString before = state();
   for ( int person : { kOwner, kOperator, kAdmin } )
   {
      const US_GmpFitmenResult r = preview( person );
      ASSERT_EQ( r.outcome, US_GmpFitmenOutcome::Completed ) << r.toJson().toStdString();
      EXPECT_EQ( r.data.value( "fit_mode" ).toString(), "meniscus" );
      EXPECT_EQ( r.data.value( "candidates" ).toArray().size(), 9 );
      EXPECT_EQ( r.data.value( "edits" ).toArray().size(), 2 );
      EXPECT_EQ( r.data.value( "requests" ).toArray().size(), 2 );
      EXPECT_NEAR( r.data.value( "fit" ).toObject().value( "recommended" ).toObject().value( "meniscus" ).toDouble(), 5.86, 1e-3 );
   }
   const US_GmpFitmenResult s = preview( kStranger );
   EXPECT_EQ( s.outcome, US_GmpFitmenOutcome::NotEligible );
   EXPECT_EQ( s.reason, "unauthorized" );
   EXPECT_FALSE( s.data.contains( "candidates" ) );
   EXPECT_EQ( state(), before );
}

TEST_F( US_GmpFitmenDb, ApplyCommitsTheDesktopsWritesAsTheAnalyst )
{
   const US_GmpFitmenResult p = preview( kOperator );
   ASSERT_EQ( p.outcome, US_GmpFitmenOutcome::Completed );
   const QByteArray         version = p.data.value( "version" ).toString().toLatin1();
   const double             rec = p.data.value( "fit" ).toObject().value( "recommended" ).toObject().value( "meniscus" ).toDouble();
   const US_GmpFitmenResult r   = apply( kOp, kOperator, version, rec );
   ASSERT_EQ( r.outcome, US_GmpFitmenOutcome::Completed ) << r.toJson().toStdString();
   EXPECT_EQ( r.data.value( "classification" ).toString(), "best fit selected" );
   EXPECT_EQ( r.data.value( "retained_model_id" ).toInt(), 504 );
   EXPECT_EQ( r.data.value( "models_removed" ).toArray().size(), 8 );
   expectWhole( kOperator, rec );

   // A retry gets the same receipt and changes nothing.
   const QString            after = state();
   const US_GmpFitmenResult again = apply( kOp, kOperator, version, rec );
   EXPECT_EQ( again.toJson(), r.toJson() );
   EXPECT_EQ( state(), after );

   // The ID with another selection is a conflict.
   const US_GmpFitmenResult other = apply( kOp, kOperator, version, 5.85 );
   EXPECT_EQ( other.outcome, US_GmpFitmenOutcome::Conflict );
   EXPECT_EQ( other.reason, "request_mismatch" );

   // A new decision is refused: the stage is done.
   EXPECT_EQ( apply( kOther, kOperator, version, rec ).outcome, US_GmpFitmenOutcome::NotEligible );
   EXPECT_EQ( state(), after );
}

TEST_F( US_GmpFitmenDb, ModifiedSelectionIsAuditedAsModified )
{
   const US_GmpFitmenResult p = preview( kOwner );
   const US_GmpFitmenResult r = apply( kOp, kOwner, p.data.value( "version" ).toString().toLatin1(), 5.84 );
   ASSERT_EQ( r.outcome, US_GmpFitmenOutcome::Completed ) << r.toJson().toStdString();
   EXPECT_EQ( r.data.value( "retained_model_id" ).toInt(), 502 );
   EXPECT_TRUE( admin.one( QString( "SELECT analysis FROM autoflowStatus WHERE ID = %1" ).arg( kStatus ) )
                   .contains( "modified, by F10, L10" ) );
}

TEST_F( US_GmpFitmenDb, RefusalsWriteNothing )
{
   const US_GmpFitmenResult p       = preview( kOwner );
   const QByteArray         version = p.data.value( "version" ).toString().toLatin1();
   const QString            before  = state();

   const US_GmpFitmenResult range = apply( kOp, kOwner, version, 5.985 );
   EXPECT_EQ( range.outcome, US_GmpFitmenOutcome::Invalid );
   EXPECT_EQ( range.data.value( "field" ).toString(), "meniscus" );
   EXPECT_EQ( apply( kOp, kStranger, version, 5.86 ).reason, "unauthorized" );
   EXPECT_EQ( apply( kOp, kOwner, version, 5.86, kR2A ).outcome, US_GmpFitmenOutcome::NotEligible );
   EXPECT_EQ( state(), before );

   // A model added after the review changes the version.
   addModel( 520, kE260, kFile + ".1A260.ee1_a2612010101_2DSA-FM_7001_i10-m59100.model", 5.91, 0.0004 );
   const QString            added   = state();
   const US_GmpFitmenResult changed = apply( kOther, kOwner, version, 5.86 );
   EXPECT_EQ( changed.outcome, US_GmpFitmenOutcome::Conflict );
   EXPECT_EQ( changed.reason, "changed" );
   EXPECT_EQ( state(), added );
}

TEST_F( US_GmpFitmenDb, TakenOrAutomaticStagesAreNotEligible )
{
   admin.exec( QString( "UPDATE autoflowAnalysisStages SET analysisFitmen = 'STARTED' WHERE requestID = %1" ).arg( kR260 ) );
   EXPECT_EQ( preview( kOwner ).reason, "claimed" );
   seed( "FITMEN_AUTO" );
   EXPECT_EQ( preview( kOwner ).reason, "automatic" );
   seed();
   admin.exec( QString( "UPDATE autoflow SET gmpRun = 'NO' WHERE ID = %1" ).arg( kRun ) );
   EXPECT_EQ( preview( kOwner ).reason, "not_gmp" );
   seed();
   admin.exec( QString( "UPDATE autoflowStages SET reporting = 'STARTED' WHERE autoflowID = %1" ).arg( kRun ) );
   EXPECT_EQ( preview( kOwner ).reason, "run_locked" );
}

TEST_F( US_GmpFitmenDb, AutomaticFitCommitsTheBestFitOnce )
{
   seed( "FITMEN_AUTO" );
   const QUuid              op( kOp );
   US_GmpFitmenStore        store( connector(), kClient, 5 );
   const US_GmpFitmenResult r = store.applyAutomatic( op, kRun, kR260, actor( kOwner ) );
   ASSERT_EQ( r.outcome, US_GmpFitmenOutcome::Completed ) << r.toJson().toStdString();
   const double men = r.data.value( "committed" ).toObject().value( "meniscus" ).toDouble();
   EXPECT_NEAR( men, 5.86, 1e-3 );
   expectWhole( kOwner, men );
   EXPECT_TRUE( admin.one( QString( "SELECT analysis FROM autoflowStatus WHERE ID = %1" ).arg( kStatus ) )
                   .contains( "best fit applied automatically, by F10, L10" ) );

   const QString after = state();
   EXPECT_EQ( store.applyAutomatic( op, kRun, kR260, actor( kOwner ) ).toJson(), r.toJson() );
   EXPECT_EQ( store.applyAutomatic( op, kRun, kR280, actor( kOwner ) ).reason, "request_mismatch" );
   EXPECT_EQ( store.applyAutomatic( QUuid( kOther ), kRun, kR260, actor( kOwner ) ).outcome, US_GmpFitmenOutcome::NotEligible );
   EXPECT_EQ( state(), after );
}

TEST_F( US_GmpFitmenDb, AutomaticFitMatchesTheManualBestFit )
{
   const US_GmpFitmenResult p = preview( kOwner );
   const double men = p.data.value( "fit" ).toObject().value( "recommended" ).toObject().value( "meniscus" ).toDouble();
   ASSERT_EQ( apply( kOp, kOwner, p.data.value( "version" ).toString().toLatin1(), men ).outcome, US_GmpFitmenOutcome::Completed );
   const QString edits  = "SELECT GROUP_CONCAT( MD5( data ) ORDER BY editedDataID ) FROM editedData";
   const QString manual = admin.one( edits );
   seed( "FITMEN_AUTO" );
   US_GmpFitmenStore store( connector(), kClient, 5 );
   ASSERT_EQ( store.applyAutomatic( QUuid( kOp ), kRun, kR260, actor( kOwner ) ).outcome, US_GmpFitmenOutcome::Completed );
   EXPECT_EQ( admin.one( edits ), manual );
}

TEST_F( US_GmpFitmenDb, AutomaticFitStopsWhereAPersonIsNeeded )
{
   US_GmpFitmenStore store( connector(), kClient, 5 );
   const auto        refused = [&]( const char* reason )
   {
      const QString            before = state();
      const US_GmpFitmenResult r      = store.applyAutomatic( QUuid( kOp ), kRun, kR260, actor( kOwner ) );
      EXPECT_EQ( r.outcome, US_GmpFitmenOutcome::NotEligible ) << r.toJson().toStdString();
      EXPECT_EQ( r.reason, reason ) << r.toJson().toStdString();
      EXPECT_FALSE( r.message.isEmpty() );
      EXPECT_EQ( state(), before );
   };
   refused( "manual" );

   // The best fit is at or past the data of one wavelength of the channel
   seed( "FITMEN_AUTO" );
   admin.exec( QString( "UPDATE editedData SET data = '%1' WHERE editedDataID = %2" ).arg( profile( "280", 5.85 ) ).arg( kE280 ) );
   refused( "fit_refused" );

   seed( "FITMEN_AUTO" );
   admin.exec( "DELETE FROM model" );
   refused( "no_fm_models" );

   // Downward-opening: the curve has no minimum
   seed( "FITMEN_AUTO" );
   admin.exec( "UPDATE model SET variance = POW( 0.004 - 0.5 * POW( meniscus - 5.86, 2 ), 2 )" );
   refused( "fit_refused" );

   // The minimum is beyond the last radius tested
   seed( "FITMEN_AUTO" );
   admin.exec( "UPDATE model SET variance = POW( 0.004 + 0.5 * POW( meniscus - 5.95, 2 ), 2 )" );
   refused( "fit_refused" );

   // Too few points for a curve
   seed( "FITMEN_AUTO" );
   admin.exec( "DELETE FROM model WHERE modelID > 501" );
   refused( "no_fit" );

   seed( "FITMEN_AUTO" );
   admin.exec( QString( "UPDATE autoflow SET failedID = 3 WHERE ID = %1" ).arg( kRun ) );
   refused( "failed" );

   seed( "FITMEN_AUTO" );
   admin.exec( QString( "UPDATE autoflowAnalysisStages SET analysisFitmen = 'STARTED' WHERE requestID = %1" ).arg( kR260 ) );
   refused( "claimed" );

   seed( "FITMEN_AUTO" );
   const QString before = state();
   EXPECT_EQ( store.applyAutomatic( QUuid( kOp ), kRun + 1, kR260, actor( kOwner ) ).reason, "other_run" );
   EXPECT_EQ( store.applyAutomatic( QUuid( kOp ), kRun, kR260, actor( kStranger ) ).reason, "unauthorized" );
   EXPECT_EQ( state(), before );
}

// A completed edit leaves its claim set, so the run reaches analysis with editing STARTED
TEST_F( US_GmpFitmenDb, ACompletedEditDoesNotHoldTheRun )
{
   admin.exec( QString( "UPDATE autoflowStages SET `import` = 'STARTED', editing = 'STARTED' WHERE autoflowID = %1" ).arg( kRun ) );
   const US_GmpFitmenResult r = preview( kOwner );
   EXPECT_EQ( r.outcome, US_GmpFitmenOutcome::Completed ) << r.toJson().toStdString();
}

TEST_F( US_GmpFitmenDb, AFailingWriteRollsBackTheWholeDecision )
{
   const US_GmpFitmenResult p       = preview( kOwner );
   const QByteArray         version = p.data.value( "version" ).toString().toLatin1();
   const QString            before  = state();
   // The last release fails, after every other write.
   admin.exec( QString( "CREATE TRIGGER fitmen_test_fail BEFORE UPDATE ON autoflowAnalysis FOR EACH ROW "
                        "BEGIN IF NEW.requestID = %1 AND NEW.nextWaitStatus = 'COMPLETE' THEN "
                        "SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT = 'test failure'; END IF; END" )
                  .arg( kR280 ) );
   const US_GmpFitmenResult r = apply( kOp, kOwner, version, 5.86 );
   EXPECT_EQ( r.outcome, US_GmpFitmenOutcome::Failed ) << r.toJson().toStdString();
   EXPECT_EQ( state(), before );
   admin.exec( "DROP TRIGGER fitmen_test_fail" );
   const US_GmpFitmenResult retry = apply( kOp, kOwner, version, 5.86 );
   ASSERT_EQ( retry.outcome, US_GmpFitmenOutcome::Completed ) << retry.toJson().toStdString();
   expectWhole( kOwner, 5.86 );
}

TEST_F( US_GmpFitmenDb, KilledConnectionLeavesNothingOrTheWholeDecision )
{
   const QByteArray version = preview( kOwner ).data.value( "version" ).toString().toLatin1();
   const QString    before  = state();
   std::atomic<int> steps( 0 );
   {
      US_GmpFitmenStore store( connector( KillableDb::Plan::None, -1, &steps ), kClient, 5 );
      ASSERT_EQ( apply( store, kOp, kOwner, version, 5.86 ).outcome, US_GmpFitmenOutcome::Completed );
   }
   ASSERT_GT( steps.load(), 15 );
   int whole = 0, nothing = 0;
   for ( int at = 0; at < steps.load(); ++at )
   {
      for ( const KillableDb::Plan plan : { KillableDb::Plan::KillBefore, KillableDb::Plan::KillAfter } )
      {
         SCOPED_TRACE(
            QString( "%1 step %2" ).arg( plan == KillableDb::Plan::KillBefore ? "before" : "after" ).arg( at ).toStdString() );
         seed();
         ASSERT_EQ( state(), before );
         // Row versions come from a sequence, so each seed is reviewed again.
         const QByteArray   seeded = preview( kOwner ).data.value( "version" ).toString().toLatin1();
         const QByteArray   op     = QUuid::createUuid().toString( QUuid::WithoutBraces ).toLatin1();
         US_GmpFitmenResult r;
         {
            US_GmpFitmenStore store( connector( plan, at ), kClient, 5 );
            r = apply( store, op.constData(), kOwner, seeded, 5.86 );
         }
         if ( r.outcome == US_GmpFitmenOutcome::Completed )
         {
            ++whole;
            expectWhole( kOwner, 5.86 );
         }
         else
         {
            ++nothing;
            EXPECT_TRUE( r.outcome == US_GmpFitmenOutcome::Failed || r.outcome == US_GmpFitmenOutcome::Busy ||
                         r.outcome == US_GmpFitmenOutcome::OutcomeUnknown )
               << r.toJson().toStdString();
            if ( r.outcome != US_GmpFitmenOutcome::OutcomeUnknown )
            {
               EXPECT_EQ( state(), before );
            }
         }
         const US_GmpFitmenResult retry = apply( op.constData(), kOwner, seeded, 5.86 );
         ASSERT_EQ( retry.outcome, US_GmpFitmenOutcome::Completed ) << retry.toJson().toStdString();
         expectWhole( kOwner, 5.86 );
         if ( HasFatalFailure() )
         {
            return;
         }
      }
   }
   EXPECT_GT( whole, 0 );
   EXPECT_GT( nothing, 0 );
}

TEST_F( US_GmpFitmenDb, LostCommitReplyIsResolvedByTheRecord )
{
   const QByteArray version = preview( kOwner ).data.value( "version" ).toString().toLatin1();
   {
      US_GmpFitmenStore        store( connector( KillableDb::Plan::LoseReplyAfterCommit ), kClient, 5 );
      const US_GmpFitmenResult r = apply( store, kOp, kOwner, version, 5.86 );
      EXPECT_EQ( r.outcome, US_GmpFitmenOutcome::OutcomeUnknown ) << r.toJson().toStdString();
   }
   const US_GmpFitmenResult retry = apply( kOp, kOwner, version, 5.86 );
   ASSERT_EQ( retry.outcome, US_GmpFitmenOutcome::Completed ) << retry.toJson().toStdString();
   expectWhole( kOwner, 5.86 );
}

TEST_F( US_GmpFitmenDb, ConcurrentDecisionsCommitOnce )
{
   const QByteArray   version = preview( kOwner ).data.value( "version" ).toString().toLatin1();
   US_GmpFitmenResult a, b;
   std::thread        ta( [&] { a = apply( kOp, kOwner, version, 5.86 ); } );
   std::thread        tb( [&] { b = apply( kOther, kOperator, version, 5.84 ); } );
   ta.join();
   tb.join();
   const int done = ( a.outcome == US_GmpFitmenOutcome::Completed ) + ( b.outcome == US_GmpFitmenOutcome::Completed );
   EXPECT_EQ( done, 1 ) << a.toJson().toStdString() << " " << b.toJson().toStdString();
   const US_GmpFitmenResult& loser = a.outcome == US_GmpFitmenOutcome::Completed ? b : a;
   EXPECT_TRUE( loser.outcome == US_GmpFitmenOutcome::NotEligible || loser.outcome == US_GmpFitmenOutcome::Conflict )
      << loser.toJson().toStdString();
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord" ), "1" );
   EXPECT_EQ( admin.one( QString( "SELECT analysis FROM autoflowStatus WHERE ID = %1" ).arg( kStatus ) ).count( "by F" ), 1 );
}

TEST_F( US_GmpFitmenDb, ConcurrentRetriesOfOneOperationGetOneReceipt )
{
   const QByteArray   version = preview( kOwner ).data.value( "version" ).toString().toLatin1();
   US_GmpFitmenResult a, b;
   std::thread        ta( [&] { a = apply( kOp, kOwner, version, 5.86 ); } );
   std::thread        tb( [&] { b = apply( kOp, kOwner, version, 5.86 ); } );
   ta.join();
   tb.join();
   ASSERT_EQ( a.outcome, US_GmpFitmenOutcome::Completed ) << a.toJson().toStdString();
   EXPECT_EQ( a.toJson(), b.toJson() );
   expectWhole( kOwner, 5.86 );
}

TEST_F( US_GmpFitmenDb, InterferenceReleasesOnlyItsOwnRequest )
{
   admin.exec( QString( "UPDATE autoflowAnalysis SET tripleName = '1.A.Interference' WHERE requestID = %1" ).arg( kR260 ) );
   admin.exec(
      QString( "UPDATE editedData SET filename = '%1.e1.IP.1.A.660.xml' WHERE editedDataID = %2" ).arg( kFile ).arg( kE260 ) );
   admin.exec( "UPDATE model SET description = REPLACE( description, '.1A260.', '.1A660.' )" );
   const US_GmpFitmenResult p = preview( kOwner );
   ASSERT_EQ( p.outcome, US_GmpFitmenOutcome::Completed ) << p.toJson().toStdString();
   EXPECT_TRUE( p.data.value( "interference" ).toBool() );
   EXPECT_EQ( p.data.value( "requests" ).toArray().size(), 1 );
   const US_GmpFitmenResult r = apply( kOp, kOwner, p.data.value( "version" ).toString().toLatin1(), 5.86 );
   ASSERT_EQ( r.outcome, US_GmpFitmenOutcome::Completed ) << r.toJson().toStdString();
   EXPECT_EQ( admin.one( "SELECT GROUP_CONCAT( requestID ) FROM autoflowAnalysis WHERE nextWaitStatus = 'COMPLETE'" ),
              QString::number( kR260 ) );
   EXPECT_TRUE( admin.one( QString( "SELECT analysis FROM autoflowStatus WHERE ID = %1" ).arg( kStatus ) )
                   .contains( "1 / A / Interference" ) );
}

#ifdef US_GMP_FITMEN_EXE
TEST_F( US_GmpFitmenDb, ProgramPreviewsAndAppliesAsItsCallerRunsIt )
{
   QTemporaryDir       work;
   QProcessEnvironment pe = QProcessEnvironment::systemEnvironment();
   pe.insert( "US_DB_PASSWORD", env.password );
   pe.insert( "US_INV_PASSWORD", kServicePassword );
   const QStringList args{ "--host",           env.host,     "--database", env.name, "--user", env.user, "--investigator-guid",
                           guidOf( kService ), "--work-dir", work.path() };
   const auto        run = [&]( const QString& command, const QJsonObject& request, int& code )
   {
      QProcess p;
      p.setProcessEnvironment( pe );
      p.start( US_GMP_FITMEN_EXE, QStringList{ command } + args );
      p.write( QJsonDocument( request ).toJson( QJsonDocument::Compact ) );
      p.closeWriteChannel();
      p.waitForFinished( 60000 );
      code = p.exitCode();
      return QJsonDocument::fromJson( p.readAllStandardOutput() ).object();
   };
   int               code = -1;
   const QJsonObject pv   = run(
      "preview", QJsonObject{ { "request_id", kR260 }, { "actor_person_id", kOwner }, { "actor_guid", guidOf( kOwner ) } }, code );
   ASSERT_EQ( code, 0 ) << QJsonDocument( pv ).toJson().toStdString();
   const double      rec = pv.value( "fit" ).toObject().value( "recommended" ).toObject().value( "meniscus" ).toDouble();
   const QJsonObject req{ { "operation_id", kOp },
                          { "request_id", kR260 },
                          { "actor_person_id", kOwner },
                          { "actor_guid", guidOf( kOwner ) },
                          { "version", pv.value( "version" ) },
                          { "selection", QJsonObject{ { "meniscus", rec } } } };
   const QJsonObject done = run( "apply", req, code );
   ASSERT_EQ( code, 0 ) << QJsonDocument( done ).toJson().toStdString();
   EXPECT_EQ( done.value( "result" ).toString(), "completed" );
   expectWhole( kOwner, rec );
   const QJsonObject again = run( "apply", req, code );
   EXPECT_EQ( code, 0 );
   EXPECT_EQ( again, done );
   QJsonObject other = req;
   other.insert( "selection", QJsonObject{ { "meniscus", 5.85 } } );
   run( "apply", other, code );
   EXPECT_EQ( code, 3 );
}
#endif

#ifdef US_GMP_AUTOFLOW_EXE
TEST_F( US_GmpFitmenDb, AutoflowProgramReportsAndAppliesTheAutomaticFit )
{
   seed( "FITMEN_AUTO" );
   admin.exec( QString( "UPDATE autoflow SET analysisIDs = '%2,%3,%4' WHERE ID = %1" ).arg( kRun ).arg( kR260 ).arg( kR280 ).arg( kR2A ) );
   admin.exec( QString( "UPDATE autoflowAnalysis SET statusJson = '{\"to_process\":[\"2DSA_IT\"],\"processed\":[{\"2DSA_FM\":\"COMPLETE\"}],"
                        "\"submitted\":\"FITMEN_AUTO\"}' WHERE requestID = %1" )
                  .arg( kR260 ) );
   QTemporaryDir       work;
   QProcessEnvironment pe = QProcessEnvironment::systemEnvironment();
   pe.insert( "US_DB_PASSWORD", env.password );
   pe.insert( "US_INV_PASSWORD", kServicePassword );
   const auto run = [&]( const QString& command, QJsonObject request, int& code )
   {
      request.insert( "autoflow_id", kRun );
      request.insert( "actor_person_id", kOwner );
      request.insert( "actor_guid", guidOf( kOwner ) );
      QProcess p;
      p.setProcessEnvironment( pe );
      p.start( US_GMP_AUTOFLOW_EXE,
               QStringList{ command,
                            "--host",
                            env.host,
                            "--database",
                            env.name,
                            "--user",
                            env.user,
                            "--investigator-guid",
                            guidOf( kService ),
                            "--work-dir",
                            work.path() } );
      p.write( QJsonDocument( request ).toJson( QJsonDocument::Compact ) );
      p.closeWriteChannel();
      p.waitForFinished( 60000 );
      code = p.exitCode();
      return QJsonDocument::fromJson( p.readAllStandardOutput() ).object();
   };
   const auto triple = [&]( const QJsonObject& status )
   {
      for ( const QJsonValue& t : status.value( "triples" ).toArray() )
      {
         if ( t.toObject().value( "request_id" ).toInt() == kR260 )
         {
            return t.toObject();
         }
      }
      return QJsonObject();
   };
   int               code   = -1;
   const QJsonObject before = run( "analysis-status", QJsonObject(), code );
   ASSERT_EQ( code, 0 ) << QJsonDocument( before ).toJson().toStdString();
   EXPECT_EQ( triple( before ).value( "state" ).toString(), "waiting_fit" ) << QJsonDocument( before ).toJson().toStdString();
   EXPECT_EQ( triple( before ).value( "fit" ).toObject().value( "kind" ).toString(), "automatic" );

   const QJsonObject req{ { "operation_id", kOp }, { "request_id", kR260 } };
   const QJsonObject done = run( "analysis-fit", req, code );
   ASSERT_EQ( code, 0 ) << QJsonDocument( done ).toJson().toStdString();
   expectWhole( kOwner, done.value( "committed" ).toObject().value( "meniscus" ).toDouble() );
   EXPECT_EQ( run( "analysis-fit", req, code ), done );
   // Applied, it waits only for the daemon
   EXPECT_EQ( triple( run( "analysis-status", QJsonObject(), code ) ).value( "state" ).toString(), "running" );
}
#endif
