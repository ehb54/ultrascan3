//! \file test_gmp_signing_db.cpp
// The commit proof: signing through the database store on a disposable
// database loaded with us3_sql (us3.sql, us3_procedures.sql,
// us3_row_version_triggers.sql), as the service login, never an administrator.
//
// The connection is killed before and after every statement of the commit;
// each case must leave no signature or one whole signature, and the retry
// must then complete it once.  Concurrent commits, a reassignment and an
// HTML-only change between prepare and commit, a held run lock, a missing
// stages row and the run's legacy flags are run against the real locks.
//
//   US3_TEST_GMP_DB_HOST            host or host:port
//   US3_TEST_GMP_DB_NAME            the loaded database; its signing tables are emptied
//   US3_TEST_GMP_DB_USER            the service login: SELECT, INSERT, UPDATE, DELETE, EXECUTE
//   US3_TEST_GMP_DB_PASSWORD
//   US3_TEST_GMP_DB_ADMIN_USER      seeds the tables and kills connections
//   US3_TEST_GMP_DB_ADMIN_PASSWORD
#include "gmp_composition_required.h"
#include <gtest/gtest.h>

#include "us_db2.h"
#include "us_defines.h"
#include "us_gmp_db_signing_store.h"
#include "us_gmp_esign_status.h"
#include "us_gmp_pdf_composer.h"
#include "us_gmp_renderer.h"
#include "us_gmp_report_archive.h"
#include "us_gmp_report_format.h"
#include "us_gmp_signing_operation.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPageSize>
#include <QPrinter>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QTimeZone>

#include <atomic>
#include <thread>

namespace
{
const QString kFixtures        = QString( GMP_SIGNING_FIXTURE_DIR ) + "/archives";
const int     kRun             = 345;
const int     kReport          = 12;
const int     kEsign           = 7;
const int     kService         = 900;
const char*   kServicePassword = "service-pw";
const char*   kClient          = "us_gmp_sign test";

QString       guidOf( int person )
{
   return QString( "00000000-0000-4000-8000-%1" ).arg( person, 12, 10, QChar( '0' ) );
}

QByteArray contents( const QString& path )
{
   QFile f( path );
   return f.open( QIODevice::ReadOnly ) ? f.readAll() : QByteArray();
}

QByteArray sha256( const QByteArray& bytes )
{
   return QCryptographicHash::hash( bytes, QCryptographicHash::Sha256 ).toHex();
}

class FixedClock : public IUS_Clock
{
   public:
      QDateTime nowUtc() const override
      {
         return QDateTime( QDate( 2026, 11, 29 ), QTime( 10, 0, 0 ), QTimeZone::utc() );
      }
};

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

//! An administrator's connection for seeding, inspecting and killing.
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
         EXPECT_EQ( db.lastServerErrno(), 0 ) << sql.left( 200 ).toStdString() << ": " << db.lastError().toStdString();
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

//! A connection that forwards everything, and can be killed by the
//! administrator at one step, or lose the reply to its COMMIT.
class KillableDb : public IUS_DB2
{
   public:
      enum class Plan
      {
         None,
         KillBefore,           //!< kill before step `at`
         KillAfter,            //!< kill after step `at`
         LoseReplyAfterCommit, //!< COMMIT takes effect, its reply is lost
         LoseReplyBeforeCommit //!< the connection dies with COMMIT unsent, reported as a lost reply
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
         const int n = count++;
         if ( steps )
         {
            ++*steps;
         }
         if ( plan == Plan::LoseReplyAfterCommit )
         {
            inner->commitTransaction( e );
            forced = 2013;
            e      = "Lost connection to server during query";
            return false;
         }
         if ( plan == Plan::LoseReplyBeforeCommit )
         {
            kill();
            inner->commitTransaction( e );
            forced = 2013;
            e      = "Lost connection to server during query";
            return false;
         }
         if ( plan == Plan::KillBefore && n == at )
         {
            kill();
         }
         const bool ok = inner->commitTransaction( e );
         if ( plan == Plan::KillAfter && n == at )
         {
            kill();
         }
         return ok;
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
      int writeBlobToDB( const QString& f, const QString& p, const int id ) override
      {
         int s = 0;
         step(
            [&]
            {
               s = inner->writeBlobToDB( f, p, id );
               return true;
            } );
         return s;
      }
      int readBlobFromDB( const QString& f, const QString& p, const int id ) override
      {
         int s = 0;
         step(
            [&]
            {
               s = inner->readBlobFromDB( f, p, id );
               return true;
            } );
         return s;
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
            kill();
         }
         const bool ok = f();
         if ( plan == Plan::KillAfter && n == at )
         {
            kill();
         }
         return ok;
      }

      void kill()
      {
         admin->exec( "KILL CONNECTION " + id );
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

class US_GmpSigningDb : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         env = Env::read();
         if ( !env.set() )
         {
            GTEST_SKIP() << "US3_TEST_GMP_DB_HOST, _NAME, _USER and _ADMIN_USER not set";
         }
         ASSERT_TRUE( work.isValid() );
         QString error;
         ASSERT_TRUE( admin.open( env, error ) ) << error.toStdString();
         archive = contents( kFixtures + "/standard.tar" );
         ASSERT_FALSE( archive.isEmpty() );
         reviewedPdf = sha256( contents( kFixtures + "/expected/standard.pdf" ) );
         seed( R"({"signed":[],"to_sign":["1. Admin_UL4, Admin","103. Test, Level3","102. Test, Level2"]})" );
      }

      //! The run with its report and e-sign rows, the people, and no records.
      void seed( const QString& status )
      {
         // Evidence rows are never deleted; TRUNCATE fires no trigger.
         for ( const char* t : { "operationRecord",
                                 "autoflowGMPReportEsignHistory",
                                 "autoflowGMPReportEsign",
                                 "autoflowGMPReport",
                                 "autoflowStages" } )
         {
            admin.exec( QString( "TRUNCATE TABLE %1" ).arg( t ) );
         }
         if ( customTables() )
         {
            admin.exec( "TRUNCATE TABLE gmpCustomReportRun" );
            admin.exec( "TRUNCATE TABLE gmpCustomReportRevision" );
         }
         admin.exec( "DELETE FROM people WHERE personID IN (1, 103, 102, 50, 900)" );
         for ( int id : { 1, 103, 102, 50, kService } )
         {
            const QString pw = id == kService ? kServicePassword : "pw";
            admin.exec( QString( "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, "
                                 "userlevel, gmpReviewerRole, userNamePAM ) VALUES ( %1, '%2', 'F%1', 'L%1', 'p%1@test', "
                                 "MD5('%3'), 1, %4, '%5', 'pam%1' )" )
                           .arg( id )
                           .arg( guidOf( id ), pw )
                           .arg( id == kService ? 3 : 2 )
                           .arg( id == 50 || id == 103 ? "REVIEWER"
                                 : id == 102           ? "APPROVER"
                                                       : "NONE" ) );
         }
         admin.exec( QString( "INSERT INTO autoflowStages ( autoflowID ) VALUES ( %1 )" ).arg( kRun ) );
         admin.exec( QString( "INSERT INTO autoflowGMPReport ( ID, autoflowHistoryID, autoflowHistoryName, fileNamePdf, data, "
                              "html_s ) VALUES ( %1, %2, 'GMP-Run-Alpha', 'report_alpha.pdf', X'%3', '%4' )" )
                        .arg( kReport )
                        .arg( kRun )
                        .arg( QString::fromLatin1( archive.toHex() ),
                              "<h1>Report</h1><p>Body</p><img src=\"/home/op/r/GMP-Run-Alpha/plot.png\">" ) );
         admin.exec( QString( "INSERT INTO autoflowGMPReportEsign ( ID, autoflowID, autoflowName, operatorListJson, "
                              "reviewersListJson, approversListJson, eSignStatusJson, eSignStatusAll ) VALUES ( %1, %2, "
                              "'GMP-Run-Alpha', '[\"1. Admin_UL4, Admin\"]', '[\"103. Test, Level3\"]', "
                              "'[\"102. Test, Level2\"]', '%3', 'NO' )" )
                        .arg( kEsign )
                        .arg( kRun )
                        .arg( status ) );
         seededStatus = status;
      }

      //! Whether the loaded schema has the custom report tables.
      bool customTables()
      {
         return admin.one( "SELECT COUNT(*) FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() "
                           "AND TABLE_NAME IN ( 'gmpCustomReportRun', 'gmpCustomReportRevision' )" ) == "2";
      }

      //! The run's custom report published as the report row, its revision's PDF digest \a pdfSha256.
      void publishCustomRevision( const QByteArray& pdfSha256 )
      {
         admin.exec( QString( "INSERT INTO gmpCustomReportRevision ( autoflowID, revision, inputID, templateVersionID, "
                              "interpretation, interpretationSHA256, document, documentSHA256, pdfSHA256, fileNamePdf, "
                              "rendererVersion, authorID ) VALUES ( %1, 2, 1, 1, '{}', REPEAT('0', 64), '', "
                              "REPEAT('0', 64), '%2', 'report_alpha.pdf', 'test', 1 )" )
                        .arg( kRun )
                        .arg( QString::fromLatin1( pdfSha256 ) ) );
         admin.exec( QString( "INSERT INTO gmpCustomReportRun ( autoflowID, templateVersionID, inputID, revision, state, "
                              "reportID, publishedRevision ) VALUES ( %1, 1, 1, 2, 'PUBLISHED', %2, 2 )" )
                        .arg( kRun )
                        .arg( kReport ) );
      }

      //! A base PDF report stored as the report row's archive, its base PDF written to \a base.
      void storeBasePdfReport( const QString& base )
      {
         QString html = "<h1>Custom report</h1><p>s<sub>20,w</sub> = 4.31 \u00b1 0.02 S</p>";
         for ( int i = 0; i < 160; ++i )
         {
            html += QString( "<p>Result line %1</p>" ).arg( i );
         }
         QString error;
         ASSERT_TRUE( US_GmpRenderer::writeReport( html, "", US_GmpEsignStatus(), US_GmpRoles(), base, error ) );
         QTemporaryDir build;
         const QString runPath = QDir( build.path() ).filePath( "GMP-Run-Alpha" );
         ASSERT_TRUE( QDir().mkpath( runPath ) );
         ASSERT_TRUE( US_GmpReportFormat::writeBasePdfRecord( runPath, base, "report_alpha.pdf", error ) ) << error.toStdString();
         const QString tar = QDir( build.path() ).filePath( "a.tar" );
         ASSERT_TRUE( US_GmpReportArchive::pack( build.path(), "GMP-Run-Alpha", tar, error ) ) << error.toStdString();
         archive = contents( tar );
         admin.exec( QString( "UPDATE autoflowGMPReport SET data = X'%1' WHERE ID = %2" )
                        .arg( QString::fromLatin1( archive.toHex() ) )
                        .arg( kReport ) );
      }

      //! New connections as the service login; the commit's (the third) is
      //! killable.
      US_GmpDbSigningStore::Connect connector( KillableDb::Plan  plan  = KillableDb::Plan::None,
                                               int               at    = -1,
                                               std::atomic<int>* steps = nullptr )
      {
         auto opened = std::make_shared<int>( 0 );
         return [this, plan, at, steps, opened]( QString& error ) -> std::unique_ptr<IUS_DB2>
         {
            auto db = std::make_unique<US_DB2>();
            if ( !db->connectAuthenticated(
                    env.host, env.name, env.user, env.password, guidOf( kService ), kServicePassword, error ) )
            {
               return nullptr;
            }
            const bool commitConnection = ++*opened == 3;
            return std::make_unique<KillableDb>(
               std::move( db ), &admin, commitConnection ? plan : KillableDb::Plan::None, at, commitConnection ? steps : nullptr );
         };
      }

      US_GmpSignRequest request( const char* operationID, int person ) const
      {
         US_GmpSignRequest q;
         q.operationID       = QUuid( QString( operationID ) );
         q.reportID          = kReport;
         q.autoflowID        = kRun;
         q.reviewedPdfSha256 = person == 1 ? reviewedPdf : QByteArray();
         q.decision          = US_GmpDecision::Approve;
         q.comment           = "Checked";
         q.confirmMethod     = "password";
         q.confirmedAt       = "2026-11-29T09:59:00Z";
         return q;
      }

      US_GmpSignResult sign( IUS_GmpSigningStore& store, int person, const US_GmpSignRequest& q )
      {
         US_GmpSigningOperation op( store, clock, work.path() );
         return op.sign( { person, guidOf( person ) }, q );
      }

      US_GmpSignResult sign( int person, const US_GmpSignRequest& q, int lockWait = 5 )
      {
         US_GmpDbSigningStore store( connector(), kClient, lockWait );
         return sign( store, person, q );
      }

      //! The archive in the report row.
      QStringList storedMembers()
      {
         const QByteArray bytes = QByteArray::fromHex(
            admin.one( QString( "SELECT HEX(data) FROM autoflowGMPReport WHERE ID = %1" ).arg( kReport ) ).toLatin1() );
         const QString path = work.filePath( "stored.tar" );
         QFile         f( path );
         EXPECT_TRUE( f.open( QIODevice::WriteOnly ) );
         f.write( bytes );
         f.close();
         QStringList members;
         QString     error;
         EXPECT_TRUE( US_GmpReportArchive::list( path, members, error ) ) << error.toStdString();
         return members;
      }

      //! Nothing of the signature is in the database.
      void expectNothing( const char* operationID )
      {
         EXPECT_EQ( admin.one( QString( "SELECT COUNT(*) FROM operationRecord WHERE operationID = '%1'" ).arg( operationID ) ),
                    "0" );
         EXPECT_EQ( admin.one( QString( "SELECT eSignStatusJson FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) ),
                    seededStatus );
         EXPECT_EQ( admin.one( QString( "SELECT data IS NULL FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) ), "1" );
         EXPECT_EQ( admin.one( QString( "SELECT SHA2(data, 256) FROM autoflowGMPReport WHERE ID = %1" ).arg( kReport ) ),
                    QString::fromLatin1( sha256( archive ) ) );
         EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReportEsignHistory" ), "0" );
         expectStagesFree();
      }

      //! The signature of \a person is there once, whole, with its receipt.
      void expectWhole( const char* operationID, int person, bool final, const QString& client = kClient )
      {
         const QStringList op = admin.row( QString( "SELECT COUNT(*), receipt, actingPersonID, authPersonID, client, kind FROM "
                                                    "operationRecord WHERE operationID = '%1'" )
                                              .arg( operationID ),
                                           6 );
         ASSERT_EQ( op.value( 0 ), "1" );
         US_GmpSignResult receipt;
         EXPECT_TRUE( US_GmpSignResult::fromJson( op.value( 1 ).toUtf8(), receipt ) );
         EXPECT_EQ( receipt.outcome, US_GmpOutcome::Completed );
         EXPECT_EQ( op.value( 2 ), QString::number( person ) );
         EXPECT_EQ( op.value( 3 ), QString::number( kService ) );
         EXPECT_EQ( op.value( 4 ), client );
         EXPECT_EQ( op.value( 5 ), QString( "gmp.sign" ) );

         const QString     table = final ? "autoflowGMPReportEsignHistory" : "autoflowGMPReportEsign";
         const QStringList e     = admin.row(
            QString( "SELECT eSignStatusJson, eSignStatusAll, LEFT(data, 5), rowUpdatedBy, rowUpdatedVia FROM %1 WHERE ID = %2" )
               .arg( table )
               .arg( kEsign ),
            5 );
         ASSERT_EQ( e.size(), 5 ) << table.toStdString();
         US_GmpEsignStatus status;
         QString           error;
         ASSERT_TRUE( US_GmpEsignStatus::parse( e[0], status, error ) ) << error.toStdString();
         int times = 0;
         for ( const US_GmpSignature& s : status.signatures() )
         {
            times += US_GmpEsignStatus::personIdOf( s.label ) == person ? 1 : 0;
         }
         EXPECT_EQ( times, 1 );
         EXPECT_EQ( e[1], final ? "YES" : "NO" );
         EXPECT_EQ( e[2], "%PDF-" );
         EXPECT_EQ( e[3], QString::number( person ) );
         EXPECT_EQ( e[4], client );
         EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReportEsign" ), final ? "0" : "1" );
         EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReportEsignHistory" ), final ? "1" : "0" );

         EXPECT_NE( admin.one( QString( "SELECT SHA2(data, 256) FROM autoflowGMPReport WHERE ID = %1" ).arg( kReport ) ),
                    QString::fromLatin1( sha256( archive ) ) );
         const QStringList members = storedMembers();
         EXPECT_TRUE( members.contains( "GMP-Run-Alpha/eSignatures.pdf" ) );
         EXPECT_TRUE( members.contains( "GMP-Run-Alpha/report_alpha.pdf" ) );
         expectStagesFree();
      }

      void expectStagesFree()
      {
         EXPECT_EQ( admin.row( QString( "SELECT reporting, esigning FROM autoflowStages WHERE autoflowID = %1" ).arg( kRun ), 2 ),
                    QStringList() << "unknown" << "unknown" );
      }

      //! The e-sign state just before the final signature, by 102.
      static QString beforeFinal()
      {
         return R"j({"signed":[{"1. Admin_UL4, Admin":{"Comment":"a","Decision":"Approve","timeDate":"11-28-2026 10:00:00 (UTC)"}},)j"
                R"j({"103. Test, Level3":{"Comment":"b","Decision":"Approve","timeDate":"11-28-2026 11:00:00 (UTC)"}}],)j"
                R"j("to_sign":["102. Test, Level2"]})j";
      }

      Env           env;
      Admin         admin;
      QTemporaryDir work;
      FixedClock    clock;
      QByteArray    archive;
      QByteArray    reviewedPdf;
      QString       seededStatus;
};

const char* const kOp = "6f1c1e5e-0000-4000-8000-000000000001";

TEST_F( US_GmpSigningDb, SignsThroughTheProceduresAsTheSigner )
{
   const US_GmpSignResult r = sign( 1, request( kOp, 1 ) );
   ASSERT_EQ( r.outcome, US_GmpOutcome::Completed ) << r.reason.toStdString() << ": " << r.message.toStdString();
   EXPECT_EQ( r.nextSignerID, 103 );
   expectWhole( kOp, 1, false );

   // The retry returns the receipt; the e-sign row is untouched by it.
   const QString version = admin.one( QString( "SELECT rowVersion FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) );
   EXPECT_EQ( sign( 1, request( kOp, 1 ) ).toJson(), r.toJson() );
   EXPECT_EQ( admin.one( QString( "SELECT rowVersion FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) ), version );
}

TEST_F( US_GmpSigningDb, FinalSignatureMovesTheRecordToHistoryInTheSameCommit )
{
   seed( beforeFinal() );
   const US_GmpSignResult r = sign( 102, request( kOp, 102 ) );
   ASSERT_EQ( r.outcome, US_GmpOutcome::Completed ) << r.reason.toStdString() << ": " << r.message.toStdString();
   EXPECT_TRUE( r.allSigned );
   expectWhole( kOp, 102, true );
   EXPECT_EQ( sign( 102, request( kOp, 102 ) ).toJson(), r.toJson() );
   EXPECT_EQ( sign( 102, request( "6f1c1e5e-0000-4000-8000-0000000000ee", 102 ) ).reason, QString( "already_signed" ) );
}

TEST_F( US_GmpSigningDb, CommentReachesTheRecordUnchanged )
{
   US_GmpSignRequest q = request( kOp, 1 );
   q.comment           = QString::fromUtf8( "Zeile eins: \xC3\xA4\xC3\xB6\xC3\xBC \xE6\x97\xA5\xE6\x9C\xAC \xF0\x9F\x99\x82\n"
                                            "line two 'quoted' \"double\" \\ back <b>&</b>" );
   while ( q.comment.toUtf8().size() < US_GmpSignRequest::maxCommentBytes - 4 )
   {
      q.comment += QString::fromUtf8( "\xE6\x97\xA5" );
   }
   const US_GmpSignResult r = sign( 1, q );
   ASSERT_EQ( r.outcome, US_GmpOutcome::Completed ) << r.toJson().toStdString();
   US_GmpEsignStatus status;
   QString           error;
   ASSERT_TRUE( US_GmpEsignStatus::parse(
      admin.one( QString( "SELECT eSignStatusJson FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) ), status, error ) );
   ASSERT_EQ( status.signatures().size(), 1 );
   EXPECT_EQ( status.signatures().first().comment, q.comment );
}

TEST_F( US_GmpSigningDb, KilledConnectionLeavesNothingOrOneWholeSignature )
{
   const QString first = seededStatus;
   for ( const bool final : { false, true } )
   {
      const int person = final ? 102 : 1;
      seed( final ? beforeFinal() : first );

      // Count the commit's steps.
      std::atomic<int> steps( 0 );
      {
         US_GmpDbSigningStore store( connector( KillableDb::Plan::None, -1, &steps ), kClient, 5 );
         ASSERT_EQ( sign( store, person, request( kOp, person ) ).outcome, US_GmpOutcome::Completed );
      }
      ASSERT_GT( steps.load(), 10 );
      SCOPED_TRACE( QString( "final %1, %2 steps" ).arg( final ).arg( steps.load() ).toStdString() );

      int whole = 0, nothing = 0;
      for ( int at = 0; at < steps.load(); ++at )
      {
         for ( const KillableDb::Plan plan : { KillableDb::Plan::KillBefore, KillableDb::Plan::KillAfter } )
         {
            SCOPED_TRACE(
               QString( "%1 step %2" ).arg( plan == KillableDb::Plan::KillBefore ? "before" : "after" ).arg( at ).toStdString() );
            seed( final ? beforeFinal() : first );
            US_GmpDbSigningStore   store( connector( plan, at ), kClient, 5 );
            const US_GmpSignResult r = sign( store, person, request( kOp, person ) );
            if ( r.outcome == US_GmpOutcome::Completed )
            {
               ++whole;
               expectWhole( kOp, person, final );
            }
            else
            {
               ++nothing;
               EXPECT_TRUE( r.outcome == US_GmpOutcome::Failed || r.outcome == US_GmpOutcome::Busy ) << r.toJson().toStdString();
               expectNothing( kOp );
            }
            // The retry completes it, once, without waiting on a stranded lock.
            const US_GmpSignResult retry = sign( person, request( kOp, person ) );
            ASSERT_EQ( retry.outcome, US_GmpOutcome::Completed ) << retry.toJson().toStdString();
            expectWhole( kOp, person, final );
            if ( HasFatalFailure() )
            {
               return;
            }
         }
      }
      EXPECT_GT( nothing, 0 );
      EXPECT_GT( whole, 0 );
   }
}

TEST_F( US_GmpSigningDb, LostCommitReplyIsResolvedByTheRecord )
{
   {
      US_GmpDbSigningStore   store( connector( KillableDb::Plan::LoseReplyAfterCommit ), kClient, 5 );
      const US_GmpSignResult r = sign( store, 1, request( kOp, 1 ) );
      EXPECT_EQ( r.outcome, US_GmpOutcome::Completed ) << r.toJson().toStdString();
      expectWhole( kOp, 1, false );
   }
   seed( seededStatus );
   {
      US_GmpDbSigningStore   store( connector( KillableDb::Plan::LoseReplyBeforeCommit ), kClient, 5 );
      const US_GmpSignResult r = sign( store, 1, request( kOp, 1 ) );
      EXPECT_EQ( r.outcome, US_GmpOutcome::Failed ) << r.toJson().toStdString();
      EXPECT_EQ( r.reason, QString( "not_committed" ) );
      expectNothing( kOp );
   }
}

//! Passes reads and lookups through; on commit it runs \a between first, as
//! another writer between prepare and commit, or keeps the prepared commit
//! instead of making it.
class InterposedStore : public IUS_GmpSigningStore
{
   public:
      InterposedStore( IUS_GmpSigningStore& real, const QString& keep ) : real( real ), keepDir( keep )
      {
      }

      std::function<void()>        between;
      bool                         hold = false;
      US_GmpSnapshot               snapshot;
      US_GmpPrepared               prepared;

      US_GmpResult<US_GmpSnapshot> read( int r, int a, const QString& d ) override
      {
         return real.read( r, a, d );
      }
      US_GmpResult<US_GmpOperation> findOperation( const QUuid& id ) override
      {
         return real.findOperation( id );
      }
      US_GmpResult<QByteArray> version( int a ) override
      {
         return real.version( a );
      }
      US_GmpResult<US_GmpSignResult> reassign( const US_GmpReassignment& r ) override
      {
         return real.reassign( r );
      }
      US_GmpResult<US_GmpSignResult> commit( const US_GmpSnapshot& s, const US_GmpPrepared& p ) override
      {
         if ( between )
         {
            between();
         }
         if ( !hold )
         {
            return real.commit( s, p );
         }
         // The operation's work directory goes when it returns; keep its files.
         snapshot = s;
         prepared = p;
         QDir().mkpath( keepDir );
         prepared.archivePath = QDir( keepDir ).filePath( "signed.tar" );
         prepared.sheetPath   = QDir( keepDir ).filePath( "eSignatures.pdf" );
         QFile::copy( p.archivePath, prepared.archivePath );
         QFile::copy( p.sheetPath, prepared.sheetPath );
         return US_GmpResult<US_GmpSignResult>::fail( US_GmpStoreStatus::Failed, "held" );
      }

   private:
      IUS_GmpSigningStore& real;
      QString              keepDir;
};

TEST_F( US_GmpSigningDb, ConcurrentCommitsSignOnce )
{
   // Two attempts by the same signer, prepared from the same state, commit at once.
   US_GmpDbSigningStore store( connector(), kClient, 10 );
   InterposedStore      a( store, work.filePath( "a" ) ), b( store, work.filePath( "b" ) );
   a.hold = b.hold = true;
   sign( a, 1, request( "6f1c1e5e-0000-4000-8000-00000000000a", 1 ) );
   sign( b, 1, request( "6f1c1e5e-0000-4000-8000-00000000000b", 1 ) );
   ASSERT_FALSE( a.prepared.archivePath.isEmpty() );
   ASSERT_FALSE( b.prepared.archivePath.isEmpty() );

   US_GmpResult<US_GmpSignResult> ra, rb;
   std::thread                    ta(
      [&]
      {
         US_GmpDbSigningStore s( connector(), kClient, 10 );
         ra = s.commit( a.snapshot, a.prepared );
      } );
   std::thread tb(
      [&]
      {
         US_GmpDbSigningStore s( connector(), kClient, 10 );
         rb = s.commit( b.snapshot, b.prepared );
      } );
   ta.join();
   tb.join();
   EXPECT_EQ( ( ra.status == US_GmpStoreStatus::Ok ) + ( rb.status == US_GmpStoreStatus::Ok ), 1 )
      << ra.error.toStdString() << " / " << rb.error.toStdString();
   const US_GmpResult<US_GmpSignResult>& loser = ra.status == US_GmpStoreStatus::Ok ? rb : ra;
   EXPECT_EQ( loser.status, US_GmpStoreStatus::Changed ) << loser.error.toStdString();
   expectWhole( ra.status == US_GmpStoreStatus::Ok ? "6f1c1e5e-0000-4000-8000-00000000000a"
                                                   : "6f1c1e5e-0000-4000-8000-00000000000b",
                1,
                false );
}

TEST_F( US_GmpSigningDb, ConcurrentRetriesOfOneOperationRecordItOnce )
{
   US_GmpDbSigningStore store( connector(), kClient, 10 );
   InterposedStore      a( store, work.filePath( "a" ) );
   a.hold = true;
   sign( a, 1, request( kOp, 1 ) );
   ASSERT_FALSE( a.prepared.archivePath.isEmpty() );

   US_GmpResult<US_GmpSignResult> r1, r2;
   std::thread                    t1(
      [&]
      {
         US_GmpDbSigningStore s( connector(), kClient, 10 );
         r1 = s.commit( a.snapshot, a.prepared );
      } );
   std::thread t2(
      [&]
      {
         US_GmpDbSigningStore s( connector(), kClient, 10 );
         r2 = s.commit( a.snapshot, a.prepared );
      } );
   t1.join();
   t2.join();
   EXPECT_EQ( ( r1.status == US_GmpStoreStatus::Ok ) + ( r2.status == US_GmpStoreStatus::Ok ), 1 );
   const US_GmpResult<US_GmpSignResult>& other = r1.status == US_GmpStoreStatus::Ok ? r2 : r1;
   EXPECT_EQ( other.status, US_GmpStoreStatus::Duplicate ) << other.error.toStdString();
   expectWhole( kOp, 1, false );
}

TEST_F( US_GmpSigningDb, ReassignmentBetweenPrepareAndCommitIsAConflict )
{
   US_GmpDbSigningStore store( connector(), kClient, 5 );
   InterposedStore      s( store, work.filePath( "s" ) );
   s.between = [this]
   {
      admin.exec(
         QString(
            "UPDATE autoflowGMPReportEsign SET reviewersListJson = '[\"50. L50, F50\"]', "
            "eSignStatusJson = '{\"signed\":[],\"to_sign\":[\"1. Admin_UL4, Admin\",\"50. L50, F50\",\"102. Test, Level2\"]}' "
            "WHERE ID = %1" )
            .arg( kEsign ) );
   };
   const US_GmpSignResult r = sign( s, 1, request( kOp, 1 ) );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Conflict );
   EXPECT_EQ( r.reason, QString( "report_changed" ) );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord" ), "0" );
   EXPECT_EQ( admin.one( QString( "SELECT SHA2(data, 256) FROM autoflowGMPReport WHERE ID = %1" ).arg( kReport ) ),
              QString::fromLatin1( sha256( archive ) ) );
}

TEST_F( US_GmpSigningDb, HtmlOnlyChangeBetweenPrepareAndCommitIsAConflict )
{
   US_GmpDbSigningStore store( connector(), kClient, 5 );
   InterposedStore      s( store, work.filePath( "s" ) );
   s.between = [this]
   { admin.exec( QString( "UPDATE autoflowGMPReport SET html_s = '<h1>Regenerated</h1>' WHERE ID = %1" ).arg( kReport ) ); };
   const US_GmpSignResult r = sign( s, 1, request( kOp, 1 ) );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Conflict );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord" ), "0" );
   EXPECT_EQ( admin.one( QString( "SELECT eSignStatusJson FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) ),
              seededStatus );
}

TEST_F( US_GmpSigningDb, HeldRunLockTimesOutAsBusy )
{
   Admin   holder;
   QString error;
   ASSERT_TRUE( holder.open( env, error ) ) << error.toStdString();
   ASSERT_TRUE( holder.db.beginTransaction( error ) ) << error.toStdString();
   holder.row( QString( "SELECT reporting FROM autoflowStages WHERE autoflowID = %1 FOR UPDATE" ).arg( kRun ), 1 );

   const US_GmpSignResult r = sign( 1, request( kOp, 1 ), 1 );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Busy ) << r.toJson().toStdString();
   expectNothing( kOp );

   ASSERT_TRUE( holder.db.rollbackTransaction( error ) ) << error.toStdString();
   EXPECT_EQ( sign( 1, request( kOp, 1 ), 1 ).outcome, US_GmpOutcome::Completed );
}

TEST_F( US_GmpSigningDb, MissingStagesRowFails )
{
   US_GmpDbSigningStore store( connector(), kClient, 5 );
   InterposedStore      s( store, work.filePath( "s" ) );
   s.between                = [this] { admin.exec( QString( "DELETE FROM autoflowStages WHERE autoflowID = %1" ).arg( kRun ) ); };
   const US_GmpSignResult r = sign( s, 1, request( kOp, 1 ) );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Failed );
   EXPECT_EQ( r.reason, QString( "run_missing" ) );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord" ), "0" );
}

// Reassignment: the admin's new lists, based on the aggregate as read.
const char* const  kReassignOp = "6f1c1e5e-0000-4000-8000-0000000000a1";

US_GmpReassignment reassignment( const QByteArray& version, const QString& status )
{
   US_GmpReassignment r;
   r.operationID     = QUuid( QString( kReassignOp ) );
   r.admin           = { kService, guidOf( kService ) };
   r.autoflowID      = kRun;
   r.expectedVersion = version;
   r.operatorsJson   = R"(["1. Admin_UL4, Admin"])";
   r.reviewersJson   = R"(["50. L50, F50"])";
   r.approversJson   = R"(["102. Test, Level2"])";
   r.smeJson         = "[]";
   r.eSignStatusJson = status;
   r.logJson         = R"([{"by":"900","reviewers":["50. L50, F50"]}])";
   r.requestSha256   = r.valuesSha256();
   return r;
}

TEST_F( US_GmpSigningDb, ReassignmentKeepsSignaturesAndIsRecordedOnce )
{
   ASSERT_EQ( sign( 1, request( kOp, 1 ) ).outcome, US_GmpOutcome::Completed );
   const QString signedStatus =
      admin.one( QString( "SELECT eSignStatusJson FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) );
   US_GmpEsignStatus status;
   QString           error;
   ASSERT_TRUE( US_GmpEsignStatus::parse( signedStatus, status, error ) ) << error.toStdString();
   // The operator's signature stays; the new reviewer signs before the approver.
   QJsonObject next = QJsonDocument::fromJson( signedStatus.toUtf8() ).object();
   next.insert( "to_sign", QJsonArray{ "50. L50, F50", "102. Test, Level2" } );
   const QString                  nextStatus = QString::fromUtf8( QJsonDocument( next ).toJson( QJsonDocument::Compact ) );

   US_GmpDbSigningStore           store( connector(), "desktop/us_esigner_gmp test", 5 );
   const US_GmpResult<QByteArray> version = store.version( kRun );
   ASSERT_EQ( version.status, US_GmpStoreStatus::Ok ) << version.error.toStdString();
   const US_GmpReassignment             r    = reassignment( version.value, nextStatus );
   const US_GmpResult<US_GmpSignResult> done = store.reassign( r );
   ASSERT_EQ( done.status, US_GmpStoreStatus::Ok ) << done.reason.toStdString() << ": " << done.error.toStdString();
   EXPECT_EQ( done.value.nextSignerID, 50 );

   EXPECT_EQ( admin.row( QString( "SELECT reviewersListJson, eSignStatusJson, smeListJson, createUpdateLogJson, rowUpdatedBy, "
                                  "rowUpdatedVia FROM autoflowGMPReportEsign WHERE ID = %1" )
                            .arg( kEsign ),
                         6 ),
              QStringList() << r.reviewersJson << nextStatus << r.smeJson << r.logJson << QString::number( kService )
                            << "desktop/us_esigner_gmp test" );
   EXPECT_EQ(
      admin.row( QString( "SELECT kind, actingPersonID FROM operationRecord WHERE operationID = '%1'" ).arg( kReassignOp ), 2 ),
      QStringList() << "gmp.reassign" << QString::number( kService ) );
   expectStagesFree();

   // A retry returns the receipt and writes nothing; other values under the
   // same ID are a different request.
   const QString rowVersion = admin.one( QString( "SELECT rowVersion FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) );
   const US_GmpResult<US_GmpSignResult> again = store.reassign( r );
   EXPECT_EQ( again.status, US_GmpStoreStatus::Ok ) << again.error.toStdString();
   EXPECT_EQ( again.value.nextSignerID, 50 );
   US_GmpReassignment other = r;
   other.reviewersJson      = R"(["103. Test, Level3"])";
   other.requestSha256      = other.valuesSha256();
   EXPECT_EQ( store.reassign( other ).reason, QString( "request_mismatch" ) );
   EXPECT_EQ( admin.one( QString( "SELECT rowVersion FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) ), rowVersion );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord WHERE kind = 'gmp.reassign'" ), "1" );
}

TEST_F( US_GmpSigningDb, CurrentVersionCannotAuthorizeErasingSignatures )
{
   ASSERT_EQ( sign( 1, request( kOp, 1 ) ).outcome, US_GmpOutcome::Completed );
   US_GmpDbSigningStore store( connector(), kClient, 5 );
   const auto           version = store.version( kRun );
   ASSERT_EQ( version.status, US_GmpStoreStatus::Ok );
   const auto result = store.reassign( reassignment( version.value, seededStatus ) );
   EXPECT_EQ( result.reason, "signatures_changed" );
   EXPECT_EQ( store.version( kRun ).value, version.value );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord WHERE kind = 'gmp.reassign'" ), "0" );
}

TEST_F( US_GmpSigningDb, ReassignmentAfterASignatureLandsIsRefused )
{
   US_GmpDbSigningStore           store( connector(), kClient, 5 );
   const US_GmpResult<QByteArray> version = store.version( kRun );
   ASSERT_EQ( version.status, US_GmpStoreStatus::Ok );
   // The operator signs while the admin edits the lists read before it.
   ASSERT_EQ( sign( 1, request( kOp, 1 ) ).outcome, US_GmpOutcome::Completed );
   const QString signedStatus =
      admin.one( QString( "SELECT eSignStatusJson FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) );

   const US_GmpResult<US_GmpSignResult> r = store.reassign( reassignment( version.value, seededStatus ) );
   EXPECT_EQ( r.status, US_GmpStoreStatus::Changed );
   EXPECT_EQ( r.reason, QString( "report_changed" ) );
   EXPECT_EQ( admin.one( QString( "SELECT eSignStatusJson FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) ),
              signedStatus );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord WHERE kind = 'gmp.reassign'" ), "0" );
}

TEST_F( US_GmpSigningDb, ReassignmentWaitsForTheRunLockAndNeedsALiveRecord )
{
   US_GmpDbSigningStore           store( connector(), kClient, 1 );
   const US_GmpResult<QByteArray> version = store.version( kRun );
   ASSERT_EQ( version.status, US_GmpStoreStatus::Ok );

   Admin   holder;
   QString error;
   ASSERT_TRUE( holder.open( env, error ) ) << error.toStdString();
   ASSERT_TRUE( holder.db.beginTransaction( error ) ) << error.toStdString();
   holder.row( QString( "SELECT reporting FROM autoflowStages WHERE autoflowID = %1 FOR UPDATE" ).arg( kRun ), 1 );
   EXPECT_EQ( store.reassign( reassignment( version.value, seededStatus ) ).status, US_GmpStoreStatus::Busy );
   ASSERT_TRUE( holder.db.rollbackTransaction( error ) ) << error.toStdString();
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord" ), "0" );

   // Once every signature is in, the record is in history and nothing is left
   // to reassign.
   seed( beforeFinal() );
   ASSERT_EQ( sign( 102, request( kOp, 102 ) ).outcome, US_GmpOutcome::Completed );
   const US_GmpResult<QByteArray> after = store.version( kRun );
   EXPECT_EQ( store.reassign( reassignment( after.value, seededStatus ) ).reason, QString( "all_signed" ) );
}

// A NULL archive or HTML cannot be downloaded, and stays NULL until the report
// is generated again: refused for good, before any download, writing nothing.
TEST_F( US_GmpSigningDb, ReportStoredWithoutHtmlOrArchiveIsNotSignable )
{
   admin.exec( QString( "UPDATE autoflowGMPReport SET html_s = NULL WHERE ID = %1" ).arg( kReport ) );
   US_GmpSignResult r = sign( 1, request( kOp, 1 ) );
   EXPECT_EQ( r.outcome, US_GmpOutcome::NotEligible ) << r.toJson().toStdString();
   EXPECT_EQ( r.reason, QString( "report_html_missing" ) );
   expectNothing( kOp );

   admin.exec( QString( "UPDATE autoflowGMPReport SET html_s = '<h1>Report</h1>', data = NULL WHERE ID = %1" ).arg( kReport ) );
   r = sign( 1, request( kOp, 1 ) );
   EXPECT_EQ( r.outcome, US_GmpOutcome::NotEligible ) << r.toJson().toStdString();
   EXPECT_EQ( r.reason, QString( "report_archive_missing" ) );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord" ), "0" );
}

// Writing the run's report: once, in one transaction.
class US_GmpReportPublish : public US_GmpSigningDb
{
   protected:
      static constexpr int kStatusRow = 77;

      //! The run at REPORT, with its status row, stages and e-sign lists, and
      //! no report yet.
      void                 seedReport()
      {
         admin.exec( "DELETE FROM autoflowGMPReport" );
         admin.exec( QString( "DELETE FROM autoflow WHERE ID = %1" ).arg( kRun ) );
         admin.exec( QString( "DELETE FROM autoflowHistory WHERE ID = %1" ).arg( kRun ) );
         admin.exec( QString( "DELETE FROM autoflowStatus WHERE autoflowID = %1" ).arg( kRun ) );
         admin.exec( QString( "INSERT INTO autoflow ( ID, protName, runName, status, corrRadii, expAborted, gmpRun, devRecord, "
                              "expType ) VALUES ( %1, 'GMP-Prot', 'GMP-Run-Alpha', 'REPORT', 'YES', 'NO', 'YES', 'NO', "
                              "'VELOCITY' )" )
                        .arg( kRun ) );
         admin.exec( QString( "INSERT INTO autoflowStatus ( ID, autoflowID ) VALUES ( %1, %2 )" ).arg( kStatusRow ).arg( kRun ) );
         admin.exec( QString( "UPDATE autoflowGMPReportEsign SET eSignStatusJson = NULL WHERE ID = %1" ).arg( kEsign ) );
         html = work.filePath( "html_string.html" );
         QFile f( html );
         ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
         f.write( "<h1>Report</h1><p>Body</p>" );
         f.close();
         tar = work.filePath( "report.tar" );
         QFile t( tar );
         ASSERT_TRUE( t.open( QIODevice::WriteOnly ) );
         t.write( archive );
         t.close();
      }

      US_GmpPublication publication( const char* operationID ) const
      {
         US_GmpPublication p;
         p.operationID      = QUuid( QString( operationID ) );
         p.reporter         = { kService, guidOf( kService ) };
         p.autoflowID       = kRun;
         p.autoflowStatusID = kStatusRow;
         p.runName          = "GMP-Run-Alpha";
         p.protocolName     = "GMP-Prot";
         p.fileNamePdf      = "report_alpha.pdf";
         p.archivePath      = tar;
         p.htmlPath         = html;
         p.reportingJson    = R"({"Person":[{"ID":"900"}]})";
         return p;
      }

      //! A publication that stores \a json as the report results.
      US_GmpPublication withResults( const char* operationID, const QByteArray& json, const QString& name = "results.json" )
      {
         const QString path = work.filePath( name );
         QFile         f( path );
         EXPECT_TRUE( f.open( QIODevice::WriteOnly ) );
         f.write( json );
         f.close();
         US_GmpPublication p = publication( operationID );
         p.resultsPath       = path;
         return p;
      }

      //! The run as it was before any publication.
      void expectUnpublished()
      {
         EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReport" ), "0" );
         EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord" ), "0" );
         EXPECT_EQ( admin.one( QString( "SELECT status FROM autoflow WHERE ID = %1" ).arg( kRun ) ), "REPORT" );
         EXPECT_EQ( admin.one( QString( "SELECT reporting FROM autoflowStages WHERE autoflowID = %1" ).arg( kRun ) ), "unknown" );
         EXPECT_EQ( admin.one( QString( "SELECT eSignStatusJson IS NULL FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) ),
                    "1" );
      }

      QString html, tar;
};

const char* const kPublishOp = "6f1c1e5e-0000-4000-8000-0000000000b1";

TEST_F( US_GmpReportPublish, ReportIsWrittenOnceInOneTransactionAndCanBeSigned )
{
   seedReport();
   US_GmpDbSigningStore                 store( connector(), "desktop/us_reporter_gmp test", 5 );
   const US_GmpResult<US_GmpSignResult> r = store.publish( publication( kPublishOp ) );
   ASSERT_EQ( r.status, US_GmpStoreStatus::Ok ) << r.reason.toStdString() << ": " << r.error.toStdString();
   EXPECT_EQ( r.value.nextSignerID, 1 );

   const QString report = admin.one( QString( "SELECT ID FROM autoflowGMPReport WHERE autoflowHistoryID = %1" ).arg( kRun ) );
   EXPECT_EQ(
      admin.row( QString( "SELECT SHA2(data, 256), html_s, fileNamePdf FROM autoflowGMPReport WHERE ID = %1" ).arg( report ), 3 ),
      QStringList() << QString::fromLatin1( sha256( archive ) ) << "<h1>Report</h1><p>Body</p>" << "report_alpha.pdf" );
   EXPECT_EQ( admin.one( QString( "SELECT eSignStatusJson FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) ),
              R"({"to_sign":["1. Admin_UL4, Admin","103. Test, Level3","102. Test, Level2"]})" );
   EXPECT_EQ( admin.one( QString( "SELECT status FROM autoflowHistory WHERE ID = %1" ).arg( kRun ) ), "E-SIGNATURES" );
   EXPECT_EQ( admin.one( QString( "SELECT COUNT(*) FROM autoflow WHERE ID = %1" ).arg( kRun ) ), "0" );
   EXPECT_EQ( admin.one( QString( "SELECT reporting FROM autoflowStages WHERE autoflowID = %1" ).arg( kRun ) ), "COMPLETED" );
   EXPECT_EQ( admin.one( QString( "SELECT GMPreport FROM autoflowStatus WHERE ID = %1" ).arg( kStatusRow ) ),
              R"({"Person":[{"ID":"900"}]})" );
   EXPECT_EQ(
      admin.row( QString( "SELECT kind, actingPersonID FROM operationRecord WHERE operationID = '%1'" ).arg( kPublishOp ), 2 ),
      QStringList() << "gmp.publish" << QString::number( kService ) );

   // A retry returns the receipt; another attempt finds the report written.
   EXPECT_EQ( store.publish( publication( kPublishOp ) ).status, US_GmpStoreStatus::Ok );
   const US_GmpResult<US_GmpSignResult> again = store.publish( publication( "6f1c1e5e-0000-4000-8000-0000000000b2" ) );
   EXPECT_EQ( again.status, US_GmpStoreStatus::Refused );
   EXPECT_EQ( again.reason, QString( "report_exists" ) );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReport" ), "1" );

   // The run's stages row stays, so the report can be signed.
   US_GmpSignRequest q               = request( kOp, 1 );
   q.reportID                        = report.toInt();
   const US_GmpSignResult signedOnce = sign( 1, q );
   EXPECT_EQ( signedOnce.outcome, US_GmpOutcome::Completed ) << signedOnce.toJson().toStdString();
}

TEST_F( US_GmpReportPublish, FailedWriteLeavesTheRunAsItWas )
{
   seedReport();
   // No e-sign record: refused after the report row's insert would have run.
   admin.exec( QString( "DELETE FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) );
   US_GmpDbSigningStore                 store( connector(), kClient, 5 );
   const US_GmpResult<US_GmpSignResult> r = store.publish( publication( kPublishOp ) );
   EXPECT_EQ( r.status, US_GmpStoreStatus::Failed );
   EXPECT_EQ( r.reason, QString( "esign_record_missing" ) );

   // A failure inside the writes: the status row the reporter record names is gone.
   admin.exec(
      QString( "INSERT INTO autoflowGMPReportEsign ( ID, autoflowID, autoflowName, operatorListJson, reviewersListJson, "
               "approversListJson, eSignStatusAll ) VALUES ( %1, %2, 'GMP-Run-Alpha', '[\"1. Admin_UL4, Admin\"]', '[]', '[]', "
               "'NO' )" )
         .arg( kEsign )
         .arg( kRun ) );
   admin.exec( QString( "DELETE FROM autoflowStatus WHERE ID = %1" ).arg( kStatusRow ) );
   const US_GmpResult<US_GmpSignResult> f = store.publish( publication( kPublishOp ) );
   EXPECT_EQ( f.status, US_GmpStoreStatus::Failed ) << f.error.toStdString();

   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReport" ), "0" );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord" ), "0" );
   EXPECT_EQ( admin.one( QString( "SELECT status FROM autoflow WHERE ID = %1" ).arg( kRun ) ), "REPORT" );
   EXPECT_EQ( admin.one( QString( "SELECT COUNT(*) FROM autoflowHistory WHERE ID = %1" ).arg( kRun ) ), "0" );
   EXPECT_EQ( admin.one( QString( "SELECT reporting FROM autoflowStages WHERE autoflowID = %1" ).arg( kRun ) ), "unknown" );
   EXPECT_EQ( admin.one( QString( "SELECT eSignStatusJson IS NULL FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) ),
              "1" );
}

// The reporter takes runs at REPORT or already at E-SIGNATURES; others are refused.
TEST_F( US_GmpReportPublish, RunStatusDecidesWhetherTheReportIsWritten )
{
   seedReport();
   admin.exec( QString( "UPDATE autoflow SET status = 'ANALYSIS' WHERE ID = %1" ).arg( kRun ) );
   US_GmpDbSigningStore store( connector(), kClient, 5 );
   EXPECT_EQ( store.publish( publication( kPublishOp ) ).reason, QString( "run_not_reportable" ) );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReport" ), "0" );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord" ), "0" );

   admin.exec( QString( "UPDATE autoflow SET status = 'E-SIGNATURES' WHERE ID = %1" ).arg( kRun ) );
   const US_GmpResult<US_GmpSignResult> r = store.publish( publication( kPublishOp ) );
   EXPECT_EQ( r.status, US_GmpStoreStatus::Ok ) << r.reason.toStdString() << ": " << r.error.toStdString();
   EXPECT_EQ( admin.one( QString( "SELECT status FROM autoflowHistory WHERE ID = %1" ).arg( kRun ) ), "E-SIGNATURES" );
}

// A run marked failed while its report was generated keeps its stage and gets no report until it is unmarked.
TEST_F( US_GmpReportPublish, FailedRunIsRefused )
{
   seedReport();
   admin.exec( QString( "UPDATE autoflow SET failedID = 77 WHERE ID = %1" ).arg( kRun ) );
   US_GmpDbSigningStore                 store( connector(), kClient, 5 );
   const US_GmpResult<US_GmpSignResult> r = store.publish( publication( kPublishOp ) );
   EXPECT_EQ( r.status, US_GmpStoreStatus::Refused );
   EXPECT_EQ( r.reason, QString( "run_failed" ) );
   expectUnpublished();

   admin.exec( QString( "UPDATE autoflow SET failedID = 0 WHERE ID = %1" ).arg( kRun ) );
   EXPECT_EQ( store.publish( publication( kPublishOp ) ).status, US_GmpStoreStatus::Ok );
}

TEST_F( US_GmpReportPublish, TakenReportingStageIsRefused )
{
   seedReport();
   admin.exec( QString( "UPDATE autoflowStages SET reporting = 'STARTED' WHERE autoflowID = %1" ).arg( kRun ) );
   US_GmpDbSigningStore store( connector(), kClient, 5 );
   EXPECT_EQ( store.publish( publication( kPublishOp ) ).reason, QString( "report_exists" ) );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReport" ), "0" );
}

const QByteArray kResults = R"({"run":{"autoflow_id":345},"integration":[{"species":"Ω","passed":true}]})";

TEST_F( US_GmpReportPublish, ResultsAreStoredInThePublicationAndReadBack )
{
   seedReport();
   US_GmpDbSigningStore                 store( connector(), kClient, 5 );
   const US_GmpResult<US_GmpSignResult> r = store.publish( withResults( kPublishOp, kResults ) );
   ASSERT_EQ( r.status, US_GmpStoreStatus::Ok ) << r.reason.toStdString() << ": " << r.error.toStdString();
   EXPECT_EQ( admin.row( "SELECT HEX( CAST( results AS BINARY ) ), SHA2( results, 256 ) FROM autoflowGMPReport", 2 ),
              QStringList() << QString::fromLatin1( kResults.toHex().toUpper() ) << QString::fromLatin1( sha256( kResults ) ) );

   // The request hash covers the results: it differs from the same report without them.
   EXPECT_NE( withResults( kPublishOp, kResults ).requestSha256(), publication( kPublishOp ).requestSha256() );
   EXPECT_EQ( admin.one( QString( "SELECT requestSHA256 FROM operationRecord WHERE operationID = '%1'" ).arg( kPublishOp ) ),
              QString::fromLatin1( withResults( kPublishOp, kResults ).requestSha256() ) );

   // A retry after a lost reply gets the receipt and writes nothing more.
   const US_GmpResult<US_GmpSignResult> again = store.publish( withResults( kPublishOp, kResults ) );
   EXPECT_EQ( again.status, US_GmpStoreStatus::Ok );
   EXPECT_EQ( again.value.toJson(), r.value.toJson() );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReport" ), "1" );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord" ), "1" );
}

TEST_F( US_GmpReportPublish, SameOperationWithOtherResultsIsRefused )
{
   seedReport();
   US_GmpDbSigningStore store( connector(), kClient, 5 );
   ASSERT_EQ( store.publish( withResults( kPublishOp, kResults ) ).status, US_GmpStoreStatus::Ok );
   const US_GmpResult<US_GmpSignResult> other =
      store.publish( withResults( kPublishOp, R"({"run":{"autoflow_id":345}})", "other.json" ) );
   EXPECT_EQ( other.status, US_GmpStoreStatus::Refused );
   EXPECT_EQ( other.reason, QString( "request_mismatch" ) );
   EXPECT_EQ( admin.one( "SELECT SHA2( results, 256 ) FROM autoflowGMPReport" ), QString::fromLatin1( sha256( kResults ) ) );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReport" ), "1" );
}

// Results the database refuses fail the whole publication, which can then be retried.
TEST_F( US_GmpReportPublish, RefusedResultsLeaveTheRunAsItWas )
{
   seedReport();
   US_GmpDbSigningStore                 store( connector(), kClient, 5 );
   const US_GmpResult<US_GmpSignResult> bad = store.publish( withResults( kPublishOp, "not json", "bad.json" ) );
   EXPECT_EQ( bad.status, US_GmpStoreStatus::Failed ) << bad.error.toStdString();
   expectUnpublished();

   const US_GmpResult<US_GmpSignResult> r = store.publish( withResults( kPublishOp, kResults ) );
   ASSERT_EQ( r.status, US_GmpStoreStatus::Ok ) << r.reason.toStdString() << ": " << r.error.toStdString();
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReport" ), "1" );
}

TEST_F( US_GmpReportPublish, ConcurrentPublicationsWriteOneReport )
{
   seedReport();
   const US_GmpPublication        a = withResults( "6f1c1e5e-0000-4000-8000-0000000000c1", kResults, "a.json" );
   const US_GmpPublication        b = withResults( "6f1c1e5e-0000-4000-8000-0000000000c2", kResults, "b.json" );
   US_GmpResult<US_GmpSignResult> ra, rb;
   std::thread                    ta(
      [&]
      {
         US_GmpDbSigningStore s( connector(), kClient, 10 );
         ra = s.publish( a );
      } );
   std::thread tb(
      [&]
      {
         US_GmpDbSigningStore s( connector(), kClient, 10 );
         rb = s.publish( b );
      } );
   ta.join();
   tb.join();
   EXPECT_EQ( ( ra.status == US_GmpStoreStatus::Ok ) + ( rb.status == US_GmpStoreStatus::Ok ), 1 )
      << ra.error.toStdString() << " / " << rb.error.toStdString();
   const US_GmpResult<US_GmpSignResult>& loser = ra.status == US_GmpStoreStatus::Ok ? rb : ra;
   EXPECT_EQ( loser.reason, QString( "report_exists" ) ) << loser.error.toStdString();
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReport" ), "1" );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord WHERE kind = 'gmp.publish'" ), "1" );
   EXPECT_EQ( admin.one( QString( "SELECT eSignStatusJson FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) ),
              R"({"to_sign":["1. Admin_UL4, Admin","103. Test, Level3","102. Test, Level2"]})" );
}

// An administrator assigning signers to a run with no e-sign row creates it
// and links the run to it in one transaction; the report then starts from it.
TEST_F( US_GmpReportPublish, AssigningSignersCreatesAMissingRecord )
{
   seedReport();
   admin.exec( "DELETE FROM autoflowGMPReportEsign" );
   US_GmpDbSigningStore           store( connector(), "desktop/us_esigner_gmp test", 5 );
   const US_GmpResult<QByteArray> version = store.version( kRun );
   ASSERT_EQ( version.status, US_GmpStoreStatus::Ok ) << version.error.toStdString();
   const QString      status                 = R"({"to_sign":["1. Admin_UL4, Admin","50. L50, F50","102. Test, Level2"]})";
   US_GmpReassignment r                      = reassignment( version.value, status );
   r.autoflowName                            = "GMP-Prot";
   r.requestSha256                           = r.valuesSha256();
   const US_GmpResult<US_GmpSignResult> done = store.reassign( r );
   ASSERT_EQ( done.status, US_GmpStoreStatus::Ok ) << done.reason.toStdString() << ": " << done.error.toStdString();
   EXPECT_EQ( done.value.nextSignerID, 1 );

   const QString eSign = admin.one( QString( "SELECT ID FROM autoflowGMPReportEsign WHERE autoflowID = %1" ).arg( kRun ) );
   EXPECT_EQ( admin.row( QString( "SELECT autoflowName, operatorListJson, reviewersListJson, approversListJson, smeListJson, "
                                  "eSignStatusJson, createUpdateLogJson FROM autoflowGMPReportEsign WHERE ID = %1" )
                            .arg( eSign ),
                         7 ),
              QStringList() << "GMP-Prot" << r.operatorsJson << r.reviewersJson << r.approversJson << r.smeJson << status
                            << r.logJson );
   EXPECT_EQ( admin.one( QString( "SELECT gmpReviewID FROM autoflow WHERE ID = %1" ).arg( kRun ) ), eSign );
   EXPECT_EQ( store.reassign( r ).status, US_GmpStoreStatus::Ok );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReportEsign" ), "1" );

   const US_GmpResult<US_GmpSignResult> published = store.publish( publication( kPublishOp ) );
   ASSERT_EQ( published.status, US_GmpStoreStatus::Ok ) << published.reason.toStdString() << ": " << published.error.toStdString();
   EXPECT_EQ( admin.one( QString( "SELECT gmpReviewID FROM autoflowHistory WHERE ID = %1" ).arg( kRun ) ), eSign );
}

// A run that cannot be linked keeps no e-sign row and no record.
TEST_F( US_GmpReportPublish, AssigningSignersToAMissingRunWritesNothing )
{
   seedReport();
   admin.exec( "DELETE FROM autoflowGMPReportEsign" );
   admin.exec( QString( "DELETE FROM autoflow WHERE ID = %1" ).arg( kRun ) );
   US_GmpDbSigningStore           store( connector(), "desktop/us_esigner_gmp test", 5 );
   const US_GmpResult<QByteArray> version = store.version( kRun );
   ASSERT_EQ( version.status, US_GmpStoreStatus::Ok ) << version.error.toStdString();
   US_GmpReassignment r = reassignment( version.value, seededStatus );
   r.autoflowName       = "GMP-Prot";
   r.requestSha256      = r.valuesSha256();
   EXPECT_EQ( store.reassign( r ).status, US_GmpStoreStatus::Failed );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReportEsign" ), "0" );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord" ), "0" );
}

TEST_F( US_GmpSigningDb, RunFlagsAndClaims )
{
   const QString stage = QString( "UPDATE autoflowStages SET %1 = %2 WHERE autoflowID = " ) + QString::number( kRun );
   admin.exec( stage.arg( "reporting", "'STARTED'" ) );
   EXPECT_EQ( sign( 1, request( kOp, 1 ) ).outcome, US_GmpOutcome::Busy );
   admin.exec( stage.arg( "reporting", "'unknown'" ) );
   admin.exec( stage.arg( "esigning", "'STARTED'" ) );
   EXPECT_EQ( sign( 1, request( kOp, 1 ) ).outcome, US_GmpOutcome::Busy );
   admin.exec( stage.arg( "esigning", "'unknown'" ) );

   // A live claim on reporting is a lock; an expired one is not.
   const QString claim = "JSON_OBJECT( 'owner', 'o-1', 'kind', 'person', 'person', 50, 'host', 'h', 'program', 'us_reporter_gmp', "
                         "'since', UTC_TIMESTAMP(), 'renewed', UTC_TIMESTAMP(), 'expires', %1 )";
   admin.exec( stage.arg( "reporting", claim.arg( "UTC_TIMESTAMP() + INTERVAL 5 MINUTE" ) ) );
   EXPECT_EQ( sign( 1, request( kOp, 1 ) ).outcome, US_GmpOutcome::Busy );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord" ), "0" );
   admin.exec( stage.arg( "reporting", claim.arg( "UTC_TIMESTAMP() - INTERVAL 1 MINUTE" ) ) );
   EXPECT_EQ( sign( 1, request( kOp, 1 ) ).outcome, US_GmpOutcome::Completed );
}

TEST_F( US_GmpSigningDb, SignerIsCheckedAtCommit )
{
   for ( const char* change : { "activated = 0", "account_enabled = 0", "userlevel = 1" } )
   {
      SCOPED_TRACE( change );
      seed( seededStatus );
      admin.exec( QString( "UPDATE people SET %1 WHERE personID = 1" ).arg( change ) );
      EXPECT_EQ( sign( 1, request( kOp, 1 ) ).outcome, US_GmpOutcome::NotEligible );
      expectNothing( kOp );
   }
   seed( seededStatus );
   US_GmpDbSigningStore   store( connector(), kClient, 5 );
   US_GmpSigningOperation op( store, clock, work.path() );
   const US_GmpSignResult r = op.sign( { 1, guidOf( 103 ) }, request( kOp, 1 ) );
   EXPECT_EQ( r.reason, QString( "unknown_signer" ) );
   expectNothing( kOp );
}

TEST_F( US_GmpSigningDb, ReportOfAnotherRunIsRefused )
{
   US_GmpSignRequest q = request( kOp, 1 );
   q.autoflowID        = kRun + 1;
   EXPECT_EQ( sign( 1, q ).reason, QString( "unknown_report" ) );
   expectNothing( kOp );
}
#ifdef US_GMP_SIGN_EXE
// The program as its caller runs it: its options, exactly the caller's
// environment, the request on stdin and one JSON object on stdout.
TEST_F( US_GmpSigningDb, ProgramSignsAsItsCallerRunsIt )
{
   const auto run = [this]( const QByteArray& input, QByteArray& out )
   {
      QProcess            p;
      QProcessEnvironment e;
      e.insert( "PATH", "/usr/bin:/bin" );
      e.insert( "LANG", "C.UTF-8" );
      e.insert( "QT_QPA_PLATFORM", "offscreen" );
      e.insert( "HOME", work.path() );
      e.insert( "US_DB_PASSWORD", env.password );
      e.insert( "US_INV_PASSWORD", kServicePassword );
      p.setProcessEnvironment( e );
      p.start( US_GMP_SIGN_EXE,
               { "sign",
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
      EXPECT_TRUE( p.waitForStarted() );
      p.write( input );
      p.closeWriteChannel();
      EXPECT_TRUE( p.waitForFinished( 120000 ) );
      out                  = p.readAllStandardOutput();
      const QByteArray err = p.readAllStandardError();
      EXPECT_FALSE( err.contains( "Checked by program" ) );
      return p.exitCode();
   };
   QJsonObject request{ { "operation_id", kOp },
                        { "report_id", kReport },
                        { "autoflow_id", kRun },
                        { "signer_person_id", 1 },
                        { "signer_guid", guidOf( 1 ) },
                        { "decision", "approve" },
                        { "comment", "Checked by program" },
                        { "reviewed_pdf_sha256", QString::fromLatin1( reviewedPdf ) },
                        { "confirm_method", "password" },
                        { "confirmed_at", "2026-11-29T09:59:00Z" } };
   QByteArray  out;
   ASSERT_EQ( run( QJsonDocument( request ).toJson(), out ), 0 ) << out.toStdString();
   const QJsonObject result = QJsonDocument::fromJson( out ).object();
   EXPECT_EQ( result.value( "result" ).toString(), QString( "completed" ) );
   EXPECT_EQ( result.value( "next_signer_id" ).toInt(), 103 );
   EXPECT_EQ( out.count( '\n' ), 1 );
   expectWhole( kOp, 1, false, QString( "us_gmp_sign " ) + US_Version );

   // The retry returns the same receipt; a changed request under the same ID is refused.
   QByteArray again;
   EXPECT_EQ( run( QJsonDocument( request ).toJson(), again ), 0 );
   EXPECT_EQ( again, out );
   request.insert( "comment", "Changed" );
   EXPECT_EQ( run( QJsonDocument( request ).toJson(), again ), 5 );
   EXPECT_EQ( QJsonDocument::fromJson( again ).object().value( "reason" ).toString(), QString( "request_mismatch" ) );

   // The next signer, with the PDF the first signature changed, is a conflict.
   request.insert( "operation_id", "6f1c1e5e-0000-4000-8000-0000000000f2" );
   request.insert( "signer_person_id", 103 );
   request.insert( "signer_guid", guidOf( 103 ) );
   EXPECT_EQ( run( QJsonDocument( request ).toJson(), again ), 3 );
   EXPECT_EQ( QJsonDocument::fromJson( again ).object().value( "reason" ).toString(), QString( "pdf_changed" ) );
   EXPECT_TRUE( QDir( work.path() ).entryList( { "us_gmp_sign-*" }, QDir::Dirs ).isEmpty() );
}
// A base PDF report signed in turn by the library, as the desktop e-signer
// signs, and by the program, as LIMS signs: every signature keeps the
// reviewed pages and the base PDF, and both read the same stored bytes.
TEST_F( US_GmpSigningDb, BasePdfReportKeepsItsPagesAcrossBothSigners )
{
   US3_REQUIRE_COMPOSITION();
   if ( !customTables() )
   {
      GTEST_SKIP() << "a schema without the custom report tables";
   }
   const QString base = work.filePath( "reviewed.pdf" );
   storeBasePdfReport( base );
   ASSERT_FALSE( HasFatalFailure() );
   const QByteArray baseBytes = contents( base );
   publishCustomRevision( sha256( baseBytes ) );

   const auto program = [this]( int person, const char* operationID, const QByteArray& reviewed, QByteArray& out )
   {
      QProcess            p;
      QProcessEnvironment e;
      e.insert( "PATH", "/usr/bin:/bin" );
      e.insert( "LANG", "C.UTF-8" );
      e.insert( "QT_QPA_PLATFORM", "offscreen" );
      e.insert( "HOME", work.path() );
      e.insert( "US_DB_PASSWORD", env.password );
      e.insert( "US_INV_PASSWORD", kServicePassword );
      p.setProcessEnvironment( e );
      p.start( US_GMP_SIGN_EXE, { "sign", "--host", env.host, "--database", env.name, "--user", env.user,
                                  "--investigator-guid", guidOf( kService ), "--work-dir", work.path() } );
      EXPECT_TRUE( p.waitForStarted() );
      QJsonObject request{ { "operation_id", operationID },   { "report_id", kReport },
                           { "autoflow_id", kRun },           { "signer_person_id", person },
                           { "signer_guid", guidOf( person ) }, { "decision", "approve" },
                           { "comment", "Signed in LIMS" },   { "confirm_method", "password" },
                           { "confirmed_at", "2026-11-29T09:59:00Z" } };
      if ( !reviewed.isEmpty() )
      {
         request.insert( "reviewed_pdf_sha256", QString::fromLatin1( reviewed ) );
      }
      p.write( QJsonDocument( request ).toJson() );
      p.closeWriteChannel();
      EXPECT_TRUE( p.waitForFinished( 120000 ) );
      out = p.readAllStandardOutput();
      return p.exitCode();
   };

   // The stored report as a client downloads it, and its primary PDF's digest.
   const auto stored = [this]( QTemporaryDir& into, QByteArray& primarySha ) -> QString
   {
      storedMembers();
      QStringList members;
      QString     e;
      EXPECT_EQ( US_GmpReportArchive::unpack( work.filePath( "stored.tar" ), "GMP-Run-Alpha", into.path(), members, e ),
                 US_GmpReportArchive::Status::Ok )
         << e.toStdString();
      const QString run = QDir( into.path() ).filePath( "GMP-Run-Alpha" );
      primarySha        = sha256( contents( QDir( run ).filePath( "report_alpha.pdf" ) ) );
      return run;
   };
   const auto expectKept = [&]()
   {
      QTemporaryDir    into;
      QByteArray       primarySha;
      const QString    run     = stored( into, primarySha );
      const QString    primary = QDir( run ).filePath( "report_alpha.pdf" );
      const QString    sheet   = QDir( run ).filePath( "eSignatures.pdf" );
      QString          e;
      const int        body    = US_GmpPdfComposer::pageCount( base, e );
      const int        sheets  = US_GmpPdfComposer::pageCount( sheet, e );
      EXPECT_EQ( contents( QDir( run ).filePath( US_GmpReportFormat::basePdfFileName ) ), baseBytes );
      EXPECT_EQ( US_GmpPdfComposer::pageCount( primary, e ), body + sheets );
      EXPECT_TRUE( US_GmpPdfComposer::pagesMatch( base, 0, primary, 0, body, e ) ) << e.toStdString();
      EXPECT_TRUE( US_GmpPdfComposer::pagesMatch( sheet, 0, primary, body, sheets, e ) ) << e.toStdString();
      return primarySha;
   };

   // The operator in LIMS, having reviewed the base pages.
   QByteArray out;
   ASSERT_EQ( program( 1, "6f1c1e5e-0000-4000-8000-0000000000b1", sha256( baseBytes ), out ), 0 ) << out.toStdString();
   const QByteArray afterFirst = expectKept();

   // The reviewer on the desktop, having reviewed the report as the first signature left it.
   US_GmpSignRequest q = request( "6f1c1e5e-0000-4000-8000-0000000000b2", 103 );
   q.reviewedPdfSha256 = afterFirst;
   const US_GmpSignResult second = sign( 103, q );
   ASSERT_EQ( second.outcome, US_GmpOutcome::Completed ) << second.reason.toStdString() << ": " << second.message.toStdString();
   const QByteArray afterSecond = expectKept();

   // A stale review is refused in LIMS; the approver then signs with the current one.
   EXPECT_EQ( program( 102, "6f1c1e5e-0000-4000-8000-0000000000b3", afterFirst, out ), 3 ) << out.toStdString();
   ASSERT_EQ( program( 102, "6f1c1e5e-0000-4000-8000-0000000000b4", afterSecond, out ), 0 ) << out.toStdString();
   expectKept();
   expectWhole( "6f1c1e5e-0000-4000-8000-0000000000b4", 102, true, QString( "us_gmp_sign " ) + US_Version );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord WHERE kind = 'gmp.sign'" ), "3" );
}

// A base PDF and its record rewritten together still differ from the published revision's digest.
TEST_F( US_GmpSigningDb, BasePdfNotThePublishedRevisionsIsRefused )
{
   US3_REQUIRE_COMPOSITION();
   if ( !customTables() )
   {
      GTEST_SKIP() << "a schema without the custom report tables";
   }
   const QString base = work.filePath( "reviewed.pdf" );
   storeBasePdfReport( base );
   ASSERT_FALSE( HasFatalFailure() );

   // No published revision: no trusted digest.
   US_GmpSignRequest q = request( kOp, 1 );
   q.reviewedPdfSha256 = sha256( contents( base ) );
   US_GmpSignResult r  = sign( 1, q );
   EXPECT_EQ( r.outcome, US_GmpOutcome::NotEligible );
   EXPECT_EQ( r.reason, QString( "base_pdf_unrecorded" ) ) << r.message.toStdString();
   expectNothing( kOp );

   publishCustomRevision( sha256( "the PDF the reviewers previewed" ) );
   r = sign( 1, q );
   EXPECT_EQ( r.outcome, US_GmpOutcome::Failed );
   EXPECT_EQ( r.reason, QString( "base_pdf_changed" ) ) << r.message.toStdString();
   expectNothing( kOp );
}
#endif

// The desktop e-signer's record of three signatures in order (milestone 1,
// fixtures/desktop/sign_in_order.json), made again through the library: the
// same run, archive, HTML, signers, comments and decisions, read back into the
// same fields with the same normalization.
class US_GmpSigningDesktopRecord : public US_GmpSigningDb
{
   protected:
      static constexpr int kDeskRun = 9001;
      const QString        runName  = "GMP-G1-fixA-run9001";
      const QString        pdfName  = "GMP-G1-fixA-run9001.pdf";
      QString              html;
      QString              reportID, esignID;

      void                 seedDesktopFixture()
      {
         const QString folder = work.filePath( "fixture/" + runName );
         ASSERT_TRUE( QDir().mkpath( folder ) );
         QImage plot( 40, 30, QImage::Format_RGB32 );
         plot.fill( Qt::darkGreen );
         ASSERT_TRUE( plot.save( folder + "/plot_1A.png" ) );
         html = QString( "<html><body><h1>GMP report fixture %1</h1><p>Line one.</p>"
                         "<img src=\"/home/reporter/ultrascan/reports/%1/plot_1A.png\">"
                         "</body></html>" )
                   .arg( runName );
         {
            QTextDocument doc;
            doc.setHtml( html );
            QPrinter printer( QPrinter::PrinterResolution );
            printer.setOutputFormat( QPrinter::PdfFormat );
            printer.setPageSize( QPageSize( QPageSize::Letter ) );
            printer.setOutputFileName( folder + "/" + pdfName );
            doc.print( &printer );
         }
         QString error;
         ASSERT_TRUE( US_GmpReportArchive::pack( work.filePath( "fixture" ), runName, work.filePath( "fixture.tar" ), error ) )
            << error.toStdString();

         admin.exec( QString( "DELETE FROM autoflowStages WHERE autoflowID = %1" ).arg( kDeskRun ) );
         admin.exec( QString( "INSERT INTO autoflowStages ( autoflowID ) VALUES ( %1 )" ).arg( kDeskRun ) );
         admin.exec( QString( "INSERT INTO autoflowGMPReport ( autoflowHistoryID, autoflowHistoryName, protocolName, fileNamePdf, "
                              "data, html_s ) VALUES ( %1, '%2', 'GMP-G1-fixA', '%3', X'%4', X'%5' )" )
                        .arg( kDeskRun )
                        .arg( runName,
                              pdfName,
                              QString::fromLatin1( contents( work.filePath( "fixture.tar" ) ).toHex() ),
                              QString::fromLatin1( html.toUtf8().toHex() ) ) );
         reportID = admin.one( QString( "SELECT ID FROM autoflowGMPReport WHERE autoflowHistoryID = %1" ).arg( kDeskRun ) );
         admin.exec( QString( "INSERT INTO autoflowGMPReportEsign ( autoflowID, autoflowName, operatorListJson, reviewersListJson, "
                              "approversListJson, smeListJson, eSignStatusJson, eSignStatusAll ) VALUES ( %1, 'GMP-G1-fixA', "
                              "'[\"1. Admin_UL4, Admin\"]', '[\"103. Test, Level3\"]', '[\"102. Test, Level2\"]', '[]', "
                              "'{\"to_sign\":[\"1. Admin_UL4, Admin\",\"103. Test, Level3\",\"102. Test, Level2\"]}', 'NO' )" )
                        .arg( kDeskRun ) );
         esignID = admin.one( QString( "SELECT ID FROM autoflowGMPReportEsign WHERE autoflowID = %1" ).arg( kDeskRun ) );
      }

      static int pdfPages( const QByteArray& pdf )
      {
         int pages = 0;
         for ( int at = pdf.indexOf( "/Type /Page" ); at >= 0; at = pdf.indexOf( "/Type /Page", at + 1 ) )
         {
            pages += pdf.mid( at + 11, 1 ) != "s" ? 1 : 0;
         }
         return pages;
      }

      static QJsonValue statusJson( const QString& stored )
      {
         static const QRegularExpression stamp( "^\\d\\d-\\d\\d-\\d{4} \\d\\d:\\d\\d:\\d\\d \\(UTC\\)$" );
         QJsonObject                     status = QJsonDocument::fromJson( stored.toUtf8() ).object();
         QJsonArray                      signedList;
         for ( const QJsonValue& entry : status.value( "signed" ).toArray() )
         {
            QJsonObject outer = entry.toObject();
            for ( const QString& key : outer.keys() )
            {
               QJsonObject   inner = outer.value( key ).toObject();
               const QString time  = inner.value( "timeDate" ).toString();
               inner["timeDate"]   = stamp.match( time ).hasMatch() ? QString( "<MM-dd-yyyy hh:mm:ss (UTC)>" ) : time;
               outer[key]          = inner;
            }
            signedList.append( outer );
         }
         if ( status.contains( "signed" ) )
         {
            status["signed"] = signedList;
         }
         return status;
      }

      QByteArray blob( const QString& sql )
      {
         return QByteArray::fromHex( admin.one( sql ).toLatin1() );
      }

      //! The milestone 1 snapshot's fields.
      QJsonObject snapshot()
      {
         QJsonObject       state;
         const QStringList e = admin.row( QString( "SELECT ID, eSignStatusJson, eSignStatusAll, LENGTH(data) FROM "
                                                   "autoflowGMPReportEsign WHERE autoflowID = %1" )
                                             .arg( kDeskRun ),
                                          4 );
         QJsonObject       live{ { "present", false } };
         if ( !e.isEmpty() )
         {
            live = { { "present", true },
                     { "sameID", e[0] == esignID },
                     { "eSignStatusJson", statusJson( e[1] ) },
                     { "eSignStatusAll", e[2] },
                     { "signaturePdfStored", e[3].toInt() > 0 } };
         }
         state["esign"] = live;

         QJsonArray        history;
         const QStringList h = admin.row( QString( "SELECT ID, autoflowID, eSignStatusJson, eSignStatusAll, LENGTH(data) FROM "
                                                   "autoflowGMPReportEsignHistory WHERE autoflowID = %1" )
                                             .arg( kDeskRun ),
                                          5 );
         if ( !h.isEmpty() )
         {
            history.append( QJsonObject{ { "idIsLiveID", h[0] == esignID },
                                         { "autoflowID", h[1].toInt() },
                                         { "eSignStatusJson", statusJson( h[2] ) },
                                         { "eSignStatusAll", h[3] },
                                         { "signaturePdfStored", h[4].toInt() > 0 } } );
         }
         state["history"] = history;

         const QStringList st =
            admin.row( QString( "SELECT reporting, esigning FROM autoflowStages WHERE autoflowID = %1" ).arg( kDeskRun ), 2 );
         state["stages"] = QJsonObject{ { "reporting", st.value( 0 ) }, { "esigning", st.value( 1 ) } };

         QJsonObject   report;
         const QString tar = work.filePath( "check.tar" );
         QFile         f( tar );
         f.open( QIODevice::WriteOnly );
         f.write( blob( QString( "SELECT HEX(data) FROM autoflowGMPReport WHERE ID = %1" ).arg( reportID ) ) );
         f.close();
         QStringList   members;
         QString       error;
         QTemporaryDir out;
         US_GmpReportArchive::unpack( tar, runName, out.path(), members, error );
         // tar -tf names directories with a trailing "/".
         QStringList named;
         for ( const QString& m : members )
         {
            named << ( QFileInfo( out.filePath( m ) ).isDir() ? m + "/" : m );
         }
         named.sort();
         report["archiveMembers"]  = QJsonArray::fromStringList( named );
         report["primaryPdfPages"] = pdfPages( contents( out.filePath( runName + "/" + pdfName ) ) );
         report["htmlUnchanged"] =
            blob( QString( "SELECT HEX(html_s) FROM autoflowGMPReport WHERE ID = %1" ).arg( reportID ) ) == html.toUtf8();
         if ( live["present"].toBool() )
         {
            const QByteArray sheet = blob( QString( "SELECT HEX(data) FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( esignID ) );
            if ( !sheet.isEmpty() )
            {
               report["signaturePdfPages"] = pdfPages( sheet );
            }
         }
         state["report"] = report;
         return state;
      }

      US_GmpSignResult signAs( int person, const char* operationID, const QString& comment, US_GmpDecision decision )
      {
         US_GmpSignRequest q;
         q.operationID   = QUuid( QString( operationID ) );
         q.reportID      = reportID.toInt();
         q.autoflowID    = kDeskRun;
         q.decision      = decision;
         q.comment       = comment;
         q.confirmMethod = "password";
         q.confirmedAt   = "2026-11-29T09:59:00Z";
         return sign( person, q );
      }
};

TEST_F( US_GmpSigningDesktopRecord, SigningInOrderMatchesTheDesktopsRecord )
{
   seedDesktopFixture();
   if ( HasFatalFailure() )
   {
      return;
   }
   QFile file( QString( GMP_SIGNING_FIXTURE_DIR ) + "/desktop/sign_in_order.json" );
   ASSERT_TRUE( file.open( QIODevice::ReadOnly ) );
   const QJsonObject expected = QJsonDocument::fromJson( file.readAll() ).object();

   const auto        compare = [&]( const char* step, const QJsonObject& actual )
   {
      const QJsonObject want = QString( step ) == "before" ? expected.value( step ).toObject()
                                                           : expected.value( step ).toObject().value( "after" ).toObject();
      EXPECT_EQ( actual, want ) << step << "\nlibrary: " << QJsonDocument( actual ).toJson().toStdString()
                                << "\ndesktop: " << QJsonDocument( want ).toJson().toStdString();
   };

   compare( "before", snapshot() );
   ASSERT_EQ( signAs( 1, "6f1c1e5e-0000-4000-8000-0000000090a1", "Operator check complete", US_GmpDecision::Approve ).outcome,
              US_GmpOutcome::Completed );
   compare( "first", snapshot() );
   ASSERT_EQ( signAs( 103, "6f1c1e5e-0000-4000-8000-0000000090a2", "Deviation noted", US_GmpDecision::Reject ).outcome,
              US_GmpOutcome::Completed );
   compare( "second", snapshot() );
   ASSERT_EQ( signAs( 102, "6f1c1e5e-0000-4000-8000-0000000090a3", "Approved for release", US_GmpDecision::Approve ).outcome,
              US_GmpOutcome::Completed );
   compare( "final", snapshot() );
}
} // namespace

// Changing who signs by person ID, as us_gmp_sign's reassign does: the run is
// owned by 102 and uses instrument 5, on which 1 and 50 hold permits; the seed
// makes 50 and 103 reviewers and 102 an approver.
class US_GmpAssign : public US_GmpSigningDb
{
   protected:
      void SetUp() override
      {
         US_GmpSigningDb::SetUp();
         if ( IsSkipped() || HasFatalFailure() )
         {
            return;
         }
         admin.exec( QString( "DELETE FROM autoflow WHERE ID = %1" ).arg( kRun ) );
         admin.exec( QString( "DELETE FROM autoflowHistory WHERE ID = %1" ).arg( kRun ) );
         admin.exec( "DELETE FROM permits" );
         admin.exec( "DELETE FROM protocol WHERE description = 'GMP-Prot'" );
         admin.exec( QString( "INSERT INTO autoflow ( ID, protName, runName, status, invID, gmpRun ) VALUES ( %1, 'GMP-Prot', "
                              "'GMP-Run-Alpha', 'E-SIGNATURES', 102, 'YES' )" )
                        .arg( kRun ) );
         admin.exec( "INSERT INTO protocol ( protocolGUID, description, xml, optimaHost ) VALUES ( "
                     "'6f1c1e5e-0000-4000-8000-0000000000c0', 'GMP-Prot', "
                     "'<?xml version=\"1.0\"?><ProtocolData><protocol><rotor rotor=\"R\" instid=\"5\" instname=\"Optima\"/>"
                     "</protocol></ProtocolData>', 'h' )" );
         admin.exec( "INSERT INTO permits ( personID, instrumentID ) VALUES ( 1, 5 ), ( 50, 5 ), ( 103, 6 )" );
      }

      US_GmpAssignRequest assignment( const QByteArray& version, int adminID = kService ) const
      {
         US_GmpAssignRequest q;
         q.operationID     = QUuid( QString( "6f1c1e5e-0000-4000-8000-0000000000c1" ) );
         q.autoflowID      = kRun;
         q.admin           = { adminID, guidOf( adminID ) };
         q.expectedVersion = version;
         q.confirmMethod   = "password";
         q.confirmedAt     = "2026-11-30T10:00:00Z";
         return q;
      }

      static QList<int> ids( const QList<US_GmpCandidate>& people )
      {
         QList<int> out;
         for ( const US_GmpCandidate& c : people )
         {
            out << c.personID;
         }
         return out;
      }
};

TEST_F( US_GmpAssign, CandidatesFollowEachRolesRule )
{
   US_GmpDbSigningStore                     store( connector(), kClient, 5 );
   const US_GmpResult<US_GmpAssignmentView> view = store.candidates( kRun );
   ASSERT_EQ( view.status, US_GmpStoreStatus::Ok ) << view.error.toStdString();
   EXPECT_EQ( view.value.version, store.version( kRun ).value );
   EXPECT_EQ( ids( view.value.operators ), QList<int>( { 1, 50 } ) );
   EXPECT_EQ( ids( view.value.reviewers ), QList<int>( { 50, 103 } ) );
   EXPECT_EQ( ids( view.value.approvers ), QList<int>{ 102 } );
   EXPECT_EQ( view.value.reviewers.at( 0 ).label, QString( "50. L50, F50" ) );

   // Someone who signed in one role is offered for no other; an inactive
   // person for none.
   admin.exec( "UPDATE people SET gmpReviewerRole = 'REVIEWER' WHERE personID = 1" );
   admin.exec( "UPDATE people SET activated = 0 WHERE personID = 50" );
   ASSERT_EQ( sign( 1, request( kOp, 1 ) ).outcome, US_GmpOutcome::Completed );
   const US_GmpResult<US_GmpAssignmentView> after = store.candidates( kRun );
   ASSERT_EQ( after.status, US_GmpStoreStatus::Ok ) << after.error.toStdString();
   EXPECT_EQ( ids( after.value.operators ), QList<int>{ 1 } );
   EXPECT_EQ( ids( after.value.reviewers ), QList<int>{ 103 } );

   // Without a protocol there is no instrument, so no operator.
   admin.exec( "DELETE FROM protocol WHERE description = 'GMP-Prot'" );
   EXPECT_TRUE( store.candidates( kRun ).value.operators.isEmpty() );
}

TEST_F( US_GmpAssign, ReassignByIdKeepsSignaturesAndIsRecordedOnce )
{
   ASSERT_EQ( sign( 1, request( kOp, 1 ) ).outcome, US_GmpOutcome::Completed );
   US_GmpDbSigningStore store( connector(), "us_gmp_sign test", 5 );
   US_GmpAssignRequest  q                    = assignment( store.version( kRun ).value );
   q.reviewers                               = QList<int>{ 50 };
   const US_GmpResult<US_GmpSignResult> done = store.assign( q );
   ASSERT_EQ( done.status, US_GmpStoreStatus::Ok ) << done.reason.toStdString() << ": " << done.error.toStdString();
   EXPECT_EQ( done.value.toSign, QStringList( { "50. L50, F50", "102. Test, Level2" } ) );
   EXPECT_EQ( done.value.nextSignerID, 50 );

   const QStringList row =
      admin.row( QString( "SELECT operatorListJson, reviewersListJson, approversListJson, eSignStatusJson, createUpdateLogJson "
                          "FROM autoflowGMPReportEsign WHERE ID = %1" )
                    .arg( kEsign ),
                 5 );
   EXPECT_EQ( row[0], R"(["1. Admin_UL4, Admin"])" );
   EXPECT_EQ( row[1], R"(["50. L50, F50"])" );
   EXPECT_EQ( row[2], R"(["102. Test, Level2"])" );
   const QJsonObject state = QJsonDocument::fromJson( row[3].toUtf8() ).object();
   EXPECT_EQ( state.value( "to_sign" ).toArray(), QJsonArray( { "50. L50, F50", "102. Test, Level2" } ) );
   EXPECT_EQ( state.value( "signed" ).toArray().size(), 1 );
   EXPECT_TRUE( state.value( "signed" ).toArray().at( 0 ).toObject().contains( "1. Admin_UL4, Admin" ) );
   const QJsonObject entry =
      QJsonDocument::fromJson( row[4].toUtf8() ).object().value( "Updated by (0)" ).toArray().at( 0 ).toObject();
   EXPECT_EQ( entry.value( "Person" ).toString(), QString( "900. L900, F900" ) );
   EXPECT_EQ( entry.value( "Comment" ).toString(),
              QString( "Operator(s) replacement:NONE;Reviewer(s) replacement:(103. Test, Level3) to (50. L50, F50);"
                       "Approver(s) replacement:NONE" ) );
   EXPECT_EQ( entry.value( "ConfirmMethod" ).toString(), QString( "password" ) );
   EXPECT_EQ( entry.value( "ConfirmedAt" ).toString(), QString( "2026-11-30T10:00:00Z" ) );
   EXPECT_EQ( admin.row( "SELECT kind, actingPersonID, client FROM operationRecord WHERE operationID = "
                         "'6f1c1e5e-0000-4000-8000-0000000000c1'",
                         3 ),
              QStringList() << "gmp.reassign" << QString::number( kService ) << "us_gmp_sign test" );
   expectStagesFree();

   // A retry returns the receipt and writes nothing; other values under the
   // same ID are a different request.
   const QString rowVersion = admin.one( QString( "SELECT rowVersion FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) );
   const US_GmpResult<US_GmpSignResult> again = store.assign( q );
   ASSERT_EQ( again.status, US_GmpStoreStatus::Ok ) << again.error.toStdString();
   EXPECT_EQ( again.value.toSign, done.value.toSign );
   US_GmpAssignRequest other = q;
   other.reviewers           = QList<int>{ 103 };
   EXPECT_EQ( store.assign( other ).reason, QString( "request_mismatch" ) );
   EXPECT_EQ( admin.one( QString( "SELECT rowVersion FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) ), rowVersion );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord WHERE kind = 'gmp.reassign'" ), "1" );

   // The new reviewer signs next.
   ASSERT_EQ( sign( 50, request( "6f1c1e5e-0000-4000-8000-0000000000c2", 50 ) ).outcome, US_GmpOutcome::Completed );
}

TEST_F( US_GmpAssign, EveryRuleRefusesAndWritesNothing )
{
   ASSERT_EQ( sign( 1, request( kOp, 1 ) ).outcome, US_GmpOutcome::Completed );
   US_GmpDbSigningStore store( connector(), kClient, 5 );
   const QByteArray     version = store.version( kRun ).value;
   const QString       before = admin.one( QString( "SELECT rowVersion FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) );
   auto                reason = [&]( US_GmpAssignRequest q ) { return store.assign( q ).reason.toStdString(); };

   US_GmpAssignRequest q = assignment( version );
   q.reviewers           = QList<int>{ 102 };
   EXPECT_EQ( reason( q ), "person_not_eligible" ); // an approver, not a reviewer
   q.reviewers.reset();
   q.operators = QList<int>{ 50 };
   EXPECT_EQ( reason( q ), "role_complete" ); // the operator has signed
   q.operators.reset();
   q.reviewers = QList<int>{ 103 };
   EXPECT_EQ( reason( q ), "no_change" );
   q.reviewers.reset();
   q.approvers = QList<int>{ 50, 102 };
   EXPECT_EQ( reason( q ), "person_not_eligible" ); // 50 is a reviewer, not an approver
   q.approvers.reset();

   // Level 2 may change only their own runs: 102 owns the run, 103 does not.
   US_GmpAssignRequest notOwner = assignment( version, 103 );
   notOwner.reviewers           = QList<int>{ 50 };
   EXPECT_EQ( reason( notOwner ), "not_permitted" );
   US_GmpAssignRequest wrongGuid = assignment( version );
   wrongGuid.admin.personGUID    = guidOf( 1 );
   wrongGuid.reviewers           = QList<int>{ 50 };
   EXPECT_EQ( reason( wrongGuid ), "unknown_signer" );

   US_GmpAssignRequest stale                    = assignment( QByteArray( 64, 'a' ) );
   stale.reviewers                              = QList<int>{ 50 };
   const US_GmpResult<US_GmpSignResult> changed = store.assign( stale );
   EXPECT_EQ( changed.status, US_GmpStoreStatus::Changed );
   EXPECT_EQ( changed.reason, QString( "assignment_changed" ) );

   EXPECT_EQ( admin.one( QString( "SELECT rowVersion FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ) ), before );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord WHERE kind = 'gmp.reassign'" ), "0" );

   // The owner at level 2 may.
   US_GmpAssignRequest owner = assignment( version, 102 );
   owner.reviewers           = QList<int>{ 50 };
   EXPECT_EQ( store.assign( owner ).status, US_GmpStoreStatus::Ok );
}

TEST_F( US_GmpAssign, OnePersonOneRoleAndARecordToChange )
{
   US_GmpDbSigningStore store( connector(), kClient, 5 );
   // 103 holds a permit for instrument 6 only; on instrument 5 too, they may
   // be an operator, but not while staying a reviewer.
   admin.exec( "INSERT INTO permits ( personID, instrumentID ) VALUES ( 103, 5 )" );
   US_GmpAssignRequest q = assignment( store.version( kRun ).value );
   q.operators           = QList<int>{ 103 };
   EXPECT_EQ( store.assign( q ).reason, QString( "multiple_roles" ) );

   admin.exec(
      QString( "UPDATE autoflowGMPReportEsign SET approversListJson = '[\"103. Test, Level3\"]' WHERE ID = %1" ).arg( kEsign ) );
   q           = assignment( store.version( kRun ).value );
   q.reviewers = QList<int>{ 50 };
   EXPECT_EQ( store.assign( q ).reason, QString( "record_inconsistent" ) );

   admin.exec( "DELETE FROM autoflowGMPReportEsign" );
   q           = assignment( store.version( kRun ).value );
   q.reviewers = QList<int>{ 50 };
   EXPECT_EQ( store.assign( q ).reason, QString( "esign_record_missing" ) );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord" ), "0" );
}

// A run in progress has its signers but no signing status, which its report's publication writes.
TEST_F( US_GmpAssign, SignersCanChangeBeforeTheReportExists )
{
   US_GmpDbSigningStore store( connector(), kClient, 5 );
   admin.exec( QString( "UPDATE autoflow SET status = 'ANALYSIS' WHERE ID = %1" ).arg( kRun ) );
   admin.exec( QString( "UPDATE autoflowGMPReportEsign SET eSignStatusJson = NULL WHERE ID = %1" ).arg( kEsign ) );

   // With a report, a record without its status is still refused
   US_GmpAssignRequest q = assignment( store.version( kRun ).value );
   q.reviewers           = QList<int>{ 50 };
   EXPECT_EQ( store.assign( q ).reason, QString( "record_inconsistent" ) );

   admin.exec( "DELETE FROM autoflowGMPReport" );
   q                                         = assignment( store.version( kRun ).value );
   q.reviewers                               = QList<int>{ 50 };
   const US_GmpResult<US_GmpSignResult> done = store.assign( q );
   ASSERT_EQ( done.status, US_GmpStoreStatus::Ok ) << done.reason.toStdString() << ": " << done.error.toStdString();
   EXPECT_EQ( done.value.toSign, QStringList( { "1. Admin_UL4, Admin", "50. L50, F50", "102. Test, Level2" } ) );
   const QStringList row = admin.row(
      QString( "SELECT reviewersListJson, eSignStatusJson FROM autoflowGMPReportEsign WHERE ID = %1" ).arg( kEsign ), 2 );
   EXPECT_EQ( row[0], R"(["50. L50, F50"])" );
   EXPECT_EQ( row[1], R"({"signed":[],"to_sign":["1. Admin_UL4, Admin","50. L50, F50","102. Test, Level2"]})" );

   // Changed again, from the status now stored
   q             = assignment( store.version( kRun ).value );
   q.operationID = QUuid( QString( "6f1c1e5e-0000-4000-8000-0000000000c5" ) );
   q.reviewers   = QList<int>{ 103 };
   EXPECT_EQ( store.assign( q ).status, US_GmpStoreStatus::Ok );
}

#ifdef US_GMP_SIGN_EXE
// The version and reassign commands as their caller runs them, without
// --work-dir.
TEST_F( US_GmpAssign, ProgramReportsCandidatesAndReassignsAsItsCallerRunsIt )
{
   const auto run = [this]( const QString& command, const QJsonObject& input, QJsonObject& out )
   {
      QProcess            p;
      QProcessEnvironment e;
      e.insert( "PATH", "/usr/bin:/bin" );
      e.insert( "LANG", "C.UTF-8" );
      e.insert( "QT_QPA_PLATFORM", "offscreen" );
      e.insert( "HOME", work.path() );
      e.insert( "TMPDIR", work.path() );
      e.insert( "US_DB_PASSWORD", env.password );
      e.insert( "US_INV_PASSWORD", kServicePassword );
      p.setProcessEnvironment( e );
      p.start(
         US_GMP_SIGN_EXE,
         { command, "--host", env.host, "--database", env.name, "--user", env.user, "--investigator-guid", guidOf( kService ) } );
      EXPECT_TRUE( p.waitForStarted() );
      p.write( QJsonDocument( input ).toJson( QJsonDocument::Compact ) );
      p.closeWriteChannel();
      EXPECT_TRUE( p.waitForFinished( 120000 ) );
      const QByteArray stdoutBytes = p.readAllStandardOutput();
      EXPECT_EQ( stdoutBytes.count( '\n' ), 1 ) << stdoutBytes.toStdString();
      out = QJsonDocument::fromJson( stdoutBytes ).object();
      return p.exitCode();
   };
   ASSERT_EQ( sign( 1, request( kOp, 1 ) ).outcome, US_GmpOutcome::Completed );

   QJsonObject version;
   ASSERT_EQ( run( "version", { { "autoflow_id", kRun } }, version ), 0 ) << QJsonDocument( version ).toJson().toStdString();
   EXPECT_EQ( version.value( "result" ).toString(), QString( "completed" ) );
   US_GmpDbSigningStore store( connector(), kClient, 5 );
   EXPECT_EQ( version.value( "version" ).toString().toLatin1(), store.version( kRun ).value );
   const QJsonArray           reviewers = version.value( "candidates" ).toObject().value( "reviewers" ).toArray();
   const QJsonObject          lists     = version.value( "candidates" ).toObject();
   const US_GmpAssignmentView view      = store.candidates( kRun ).value;
   EXPECT_EQ( lists.value( "operators" ).toArray().size(), view.operators.size() );
   EXPECT_EQ( reviewers.size(), view.reviewers.size() );
   EXPECT_EQ( lists.value( "approvers" ).toArray().size(), view.approvers.size() );
   EXPECT_GT( view.operators.size(), 0 );
   ASSERT_EQ( reviewers.size(), 2 );
   EXPECT_EQ( reviewers.at( 0 ).toObject(), QJsonObject( { { "person_id", 50 }, { "label", "50. L50, F50" } } ) );

   QJsonObject request{ { "operation_id", "6f1c1e5e-0000-4000-8000-0000000000c3" },
                        { "autoflow_id", kRun },
                        { "admin_person_id", kService },
                        { "admin_guid", guidOf( kService ) },
                        { "expected_version", version.value( "version" ) },
                        { "operators", QJsonValue::Null },
                        { "reviewers", QJsonArray{ 50 } },
                        { "approvers", QJsonValue::Null },
                        { "confirm_method", "pam" },
                        { "confirmed_at", "2026-11-30T10:00:00Z" } };
   QJsonObject done;
   ASSERT_EQ( run( "reassign", request, done ), 0 ) << QJsonDocument( done ).toJson().toStdString();
   EXPECT_EQ( done.value( "result" ).toString(), QString( "completed" ) );
   EXPECT_EQ( done.value( "to_sign" ).toArray(), QJsonArray( { "50. L50, F50", "102. Test, Level2" } ) );
   EXPECT_EQ( done.value( "next_signer_id" ).toInt(), 50 );
   QJsonObject again;
   EXPECT_EQ( run( "reassign", request, again ), 0 );
   EXPECT_EQ( again, done );
   EXPECT_EQ( admin.one( "SELECT client FROM operationRecord WHERE kind = 'gmp.reassign'" ),
              QString( "us_gmp_sign " ) + US_Version );

   // The page read before the change is stale now.
   request["operation_id"] = "6f1c1e5e-0000-4000-8000-0000000000c4";
   request["reviewers"]    = QJsonArray{ 103 };
   QJsonObject stale;
   EXPECT_EQ( run( "reassign", request, stale ), 3 );
   EXPECT_EQ( stale.value( "reason" ).toString(), QString( "assignment_changed" ) );
   request["expected_version"] = QString::fromLatin1( store.version( kRun ).value );
   request["reviewers"]        = QJsonArray{ 102 };
   QJsonObject refused;
   EXPECT_EQ( run( "reassign", request, refused ), 4 );
   EXPECT_EQ( refused.value( "reason" ).toString(), QString( "person_not_eligible" ) );
   request["reviewers"] = QJsonArray{};
   QJsonObject invalid;
   EXPECT_EQ( run( "reassign", request, invalid ), 5 );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM operationRecord WHERE kind = 'gmp.reassign'" ), "1" );
}
#endif

// The tests below read, change or fail single statements of a store call.
namespace
{
//! What a connection was sent, and what a test does to it.
struct Script
{
      QStringList                               sent; //!< every statement and call, in order
      int                                       connections = 0;
      std::function<void( const QString& )>     before; //!< runs before a statement is sent
      std::function<int( int, const QString& )> fail;   //!< a server error in place of the connection's nth statement
      std::function<QString( const QString&, unsigned, const QString& )> value; //!< alters a value a statement returned
      QString withoutRows;                                                      //!< a statement containing this returns no row
};

class ScriptedDb : public KillableDb
{
   public:
      ScriptedDb( std::unique_ptr<US_DB2> inner, Admin* admin, Script& script ) :
          KillableDb( std::move( inner ), admin, Plan::None, -1, nullptr ),
          script( script )
      {
         ++script.connections;
      }

      bool beginTransaction( QString& e ) override
      {
         return refused( "BEGIN" ) ? failed( e ) : KillableDb::beginTransaction( e );
      }
      bool commitTransaction( QString& e ) override
      {
         return refused( "COMMIT" ) ? failed( e ) : KillableDb::commitTransaction( e );
      }
      void rawQuery( const QString& q ) override
      {
         if ( !refused( q ) )
         {
            KillableDb::rawQuery( q );
         }
      }
      int statusQuery( const QStringList& a ) override
      {
         return refused( "CALL " + a.join( ' ' ) ) ? IUS_DB2::DBERROR : KillableDb::statusQuery( a );
      }
      int writeBlobToDB( const QString& f, const QString& p, const int id ) override
      {
         return refused( QString( "CALL %1 %2" ).arg( p ).arg( id ) ) ? IUS_DB2::DBERROR : KillableDb::writeBlobToDB( f, p, id );
      }
      int readBlobFromDB( const QString& f, const QString& p, const int id ) override
      {
         return refused( QString( "CALL %1 %2" ).arg( p ).arg( id ) ) ? IUS_DB2::DBERROR : KillableDb::readBlobFromDB( f, p, id );
      }
      bool next() override
      {
         const bool none = !script.withoutRows.isEmpty() && statement.contains( script.withoutRows );
         return code == 0 && !none && KillableDb::next();
      }
      QVariant value( unsigned i ) override
      {
         const QVariant v = KillableDb::value( i );
         return script.value ? QVariant( script.value( statement, i, v.toString() ) ) : v;
      }
      QString lastError() override
      {
         return code ? QString( "scripted error" ) : KillableDb::lastError();
      }
      int lastServerErrno() override
      {
         return code ? code : KillableDb::lastServerErrno();
      }

   private:
      bool refused( const QString& text )
      {
         statement = text;
         script.sent << text;
         if ( script.before )
         {
            script.before( text );
         }
         code = script.fail ? script.fail( count++, text ) : 0;
         return code != 0;
      }

      static bool failed( QString& e )
      {
         e = "scripted error";
         return false;
      }

      Script& script;
      QString statement;
      int     code  = 0;
      int     count = 0;
};

const char* const kReadBackLists  = "SELECT operatorListJson, reviewersListJson, approversListJson, smeListJson";
const char* const kReadBackReport = "SELECT SHA2( r.data, 256 )";
const char* const kReadBackSign   = "SELECT eSignStatusJson, eSignStatusAll, SHA2( data, 256 )";

int               position( const QStringList& sent, const QString& text )
{
   for ( int i = 0; i < sent.size(); ++i )
   {
      if ( sent[i].contains( text ) )
      {
         return i;
      }
   }
   return -1;
}
} // namespace

//! The four writes and the four reads of the store, each ready to run on a
//! run that allows it.
class US_GmpStoreCalls : public US_GmpAssign
{
   protected:
      using Result = US_GmpResult<US_GmpSignResult>;
      using Write  = std::function<Result( US_GmpDbSigningStore& )>;

      US_GmpDbSigningStore::Connect scripted( Script& script )
      {
         return [this, &script]( QString& error ) -> std::unique_ptr<IUS_DB2>
         {
            auto db = std::make_unique<US_DB2>();
            if ( !db->connectAuthenticated(
                    env.host, env.name, env.user, env.password, guidOf( kService ), kServicePassword, error ) )
            {
               return nullptr;
            }
            return std::make_unique<ScriptedDb>( std::move( db ), &admin, script );
         };
      }

      Result run( Script& script, const Write& write )
      {
         US_GmpDbSigningStore store( scripted( script ), kClient, 5 );
         return write( store );
      }

      //! Everything a write may change.
      QStringList state()
      {
         QStringList sums;
         for ( const char* t : { "operationRecord",
                                 "autoflowGMPReport",
                                 "autoflowGMPReportEsign",
                                 "autoflowGMPReportEsignHistory",
                                 "autoflowStages",
                                 "autoflow",
                                 "autoflowHistory",
                                 "autoflowStatus" } )
         {
            sums << QString( t ) + " " + admin.row( QString( "CHECKSUM TABLE %1" ).arg( t ), 2 ).value( 1 );
         }
         return sums;
      }

      //! A signature by \a person, prepared and not committed.
      Write signature( int person )
      {
         US_GmpDbSigningStore store( connector(), kClient, 5 );
         InterposedStore      held( store, work.filePath( QString( "held-%1" ).arg( ++holds ) ) );
         held.hold = true;
         sign( held, person, request( kOp, person ) );
         EXPECT_FALSE( held.prepared.archivePath.isEmpty() );
         return committing( held.snapshot, held.prepared );
      }
      static Write committing( const US_GmpSnapshot& snapshot, const US_GmpPrepared& prepared )
      {
         return [snapshot, prepared]( US_GmpDbSigningStore& s ) { return s.commit( snapshot, prepared ); };
      }

      QByteArray version()
      {
         return US_GmpDbSigningStore( connector(), kClient, 5 ).version( kRun ).value;
      }

      US_GmpReassignment newLists()
      {
         return reassignment( version(), R"({"signed":[],"to_sign":["1. Admin_UL4, Admin","50. L50, F50","102. Test, Level2"]})" );
      }
      static Write reassigning( const US_GmpReassignment& r )
      {
         return [r]( US_GmpDbSigningStore& s ) { return s.reassign( r ); };
      }

      US_GmpAssignRequest newReviewer()
      {
         US_GmpAssignRequest q = assignment( version() );
         q.reviewers           = QList<int>{ 50 };
         return q;
      }
      static Write assigning( const US_GmpAssignRequest& q )
      {
         return [q]( US_GmpDbSigningStore& s ) { return s.assign( q ); };
      }

      //! The run at REPORT with no report, and the report to write.
      US_GmpPublication newReport()
      {
         for ( const char* sql : { "DELETE FROM autoflowGMPReport",
                                   "DELETE FROM autoflowHistory WHERE ID = 345",
                                   "DELETE FROM autoflowStatus WHERE autoflowID = 345",
                                   "INSERT INTO autoflowStatus ( ID, autoflowID ) VALUES ( 77, 345 )",
                                   "UPDATE autoflow SET status = 'REPORT', corrRadii = 'YES', expAborted = 'NO', devRecord = 'NO', "
                                   "expType = 'VELOCITY' WHERE ID = 345",
                                   "UPDATE autoflowGMPReportEsign SET eSignStatusJson = NULL WHERE autoflowID = 345" } )
         {
            admin.exec( sql );
         }
         US_GmpPublication p;
         p.operationID      = QUuid( QString( kPublishOp ) );
         p.reporter         = { kService, guidOf( kService ) };
         p.autoflowID       = kRun;
         p.autoflowStatusID = 77;
         p.runName          = "GMP-Run-Alpha";
         p.protocolName     = "GMP-Prot";
         p.fileNamePdf      = "report_alpha.pdf";
         p.archivePath      = file( "report.tar", archive );
         p.htmlPath         = file( "report.html", "<h1>Report</h1>" );
         p.reportingJson    = R"({"Person":[{"ID":"900"}]})";
         return p;
      }
      static Write publishing( const US_GmpPublication& p )
      {
         return [p]( US_GmpDbSigningStore& s ) { return s.publish( p ); };
      }

      QString file( const QString& name, const QByteArray& bytes )
      {
         QFile f( work.filePath( name ) );
         EXPECT_TRUE( f.open( QIODevice::WriteOnly ) );
         f.write( bytes );
         return f.fileName();
      }

      //! \a write is refused with \a reason, and nothing changes.
      void expectRefused( const Write& write, US_GmpStoreStatus status, const QString& reason )
      {
         const QStringList before = state();
         Script            script;
         const Result      r = run( script, write );
         EXPECT_EQ( r.status, status ) << r.reason.toStdString() << ": " << r.error.toStdString();
         EXPECT_EQ( r.reason, reason ) << r.error.toStdString();
         EXPECT_EQ( state(), before );
      }

      //! Answers each statement of \a write in turn with an error.  An error is
      //! reported and a lock wait is Busy once every attempt met it; both
      //! leave nothing.  Then a write that waits once for a lock goes through.
      void expectEachFailureReported( const Write& write )
      {
         const QStringList before = state();
         QString           sql;
         int               statements = 0;
         for ( ; sql != "COMMIT"; ++statements )
         {
            for ( const int code : { 1146, 1205 } )
            {
               Script script;
               script.fail = [&]( int n, const QString& text )
               {
                  if ( n == statements )
                  {
                     sql = text;
                     return code;
                  }
                  return 0;
               };
               const Result r = run( script, write );
               SCOPED_TRACE( QString( "error %1 for: %2" ).arg( code ).arg( sql ).toStdString() );
               EXPECT_EQ( r.status, code == 1205 ? US_GmpStoreStatus::Busy : US_GmpStoreStatus::Failed );
               EXPECT_EQ( r.reason, QString() );
               EXPECT_TRUE( r.error.contains( "scripted error" ) ) << r.error.toStdString();
               EXPECT_EQ( script.connections, code == 1205 ? int( US_DbUnitOfWork::attempts ) : 1 );
               ASSERT_EQ( state(), before );
            }
         }
         EXPECT_GT( statements, 10 );

         Script script;
         script.fail    = [&]( int n, const QString& ) { return n == 4 && script.connections == 1 ? 1213 : 0; };
         const Result r = run( script, write );
         EXPECT_EQ( r.status, US_GmpStoreStatus::Ok ) << r.reason.toStdString() << ": " << r.error.toStdString();
         EXPECT_EQ( script.connections, 2 );
         EXPECT_NE( state(), before );
      }

      //! Each value \a write reads back in the statement \a sql, changed, and
      //! no row at all, is a failure that leaves nothing.
      void expectReadBack( const Write& write, const QString& sql, int columns )
      {
         const QStringList before = state();
         for ( int column = -1; column < columns; ++column )
         {
            SCOPED_TRACE( column );
            Script script;
            if ( column < 0 )
            {
               script.withoutRows = sql;
            }
            script.value = [&]( const QString& statement, unsigned i, const QString& v )
            { return statement.contains( sql ) && int( i ) == column ? QString( "9" ) : v; };
            const Result r = run( script, write );
            EXPECT_EQ( r.status, US_GmpStoreStatus::Failed );
            EXPECT_TRUE( r.error.contains( "read back" ) ) << r.error.toStdString();
            EXPECT_EQ( state(), before );
         }
      }

      //! \a write takes its locks in the store's order, records its run and
      //! waits as long as it was told to.
      void expectLocksInOrder( const Write& write, const QStringList& order, const QString& operationID )
      {
         Script       script;
         const Result r = run( script, write );
         ASSERT_EQ( r.status, US_GmpStoreStatus::Ok ) << r.reason.toStdString() << ": " << r.error.toStdString();
         int last = -1;
         for ( const QString& text : order )
         {
            const int at = position( script.sent, text );
            EXPECT_GT( at, last ) << text.toStdString() << " in\n" << script.sent.join( "\n" ).toStdString();
            last = at;
         }
         EXPECT_GE( position( script.sent, "innodb_lock_wait_timeout = 5" ), 0 );
         EXPECT_EQ( admin.one( QString( "SELECT roots FROM operationRecord WHERE operationID = '%1'" ).arg( operationID ) ),
                    QString( "[{\"aggregate\":\"gmpReport\",\"id\":%1}]" ).arg( kRun ) );
      }

      void addRecord( const QUuid& id, const QString& kind, const QByteArray& sha, const QString& receipt )
      {
         admin.exec( QString( "INSERT INTO operationRecord ( operationID, kind, roots, client, requestSHA256, receipt ) VALUES "
                              "( '%1', '%2', '[]', 'test', '%3', '%4' )" )
                        .arg( id.toString( QUuid::WithoutBraces ), kind, QString::fromLatin1( sha ), receipt ) );
      }

      //! An operation ID recorded for anything but this request, or with a
      //! receipt that cannot be read, is refused.
      void expectOnlyItsOwnRecord( const Write& write, const QUuid& id, const QString& kind, const QByteArray& sha )
      {
         const QString    receipt = QString::fromUtf8( US_GmpSignResult::make( US_GmpOutcome::Completed, "", "Earlier" ).toJson() );
         const QByteArray other( 64, 'b' );
         const struct
         {
               QString    kind;
               QByteArray sha;
               QString    receipt;
         } records[] = { { "gmp.other", sha, receipt }, { kind, other, receipt }, { kind, sha, "{}" } };
         for ( const auto& r : records )
         {
            SCOPED_TRACE( ( r.kind + " " + r.receipt ).toStdString() );
            admin.exec( "TRUNCATE TABLE operationRecord" );
            addRecord( id, r.kind, r.sha, r.receipt );
            expectRefused( write, US_GmpStoreStatus::Refused, "request_mismatch" );
         }
         admin.exec( "TRUNCATE TABLE operationRecord" );
         addRecord( id, kind, sha, receipt );
         const QStringList before = state();
         Script            script;
         const Result      r = run( script, write );
         EXPECT_EQ( r.status, US_GmpStoreStatus::Ok ) << r.error.toStdString();
         EXPECT_EQ( r.value.message, QString( "Earlier" ) );
         EXPECT_EQ( state(), before );
      }

      //! \a write, made for \a person, is refused while their account is off
      //! or when the GUID is not theirs.
      void expectActivePerson( const Write& write, int person, const QString& inactive )
      {
         const QString set = "UPDATE people SET %1 WHERE personID = " + QString::number( person );
         for ( const QString& column : { QString( "activated" ), QString( "account_enabled" ) } )
         {
            SCOPED_TRACE( column.toStdString() );
            admin.exec( set.arg( column + " = 0" ) );
            expectRefused( write, US_GmpStoreStatus::Refused, inactive );
            admin.exec( set.arg( column + " = 1" ) );
         }
         admin.exec( set.arg( "personGUID = '" + guidOf( 7 ) + "'" ) );
         expectRefused( write, US_GmpStoreStatus::Refused, "unknown_signer" );
         admin.exec( QString( "DELETE FROM people WHERE personID = %1" ).arg( person ) );
         expectRefused( write, US_GmpStoreStatus::Refused, "unknown_signer" );
      }

      //! \a write is Busy while \a stages of the run are taken.
      void expectRunLock( const Write& write, const QStringList& stages )
      {
         const QString set = "UPDATE autoflowStages SET %1 = %2 WHERE autoflowID = " + QString::number( kRun );
         for ( const QString& stage : stages )
         {
            SCOPED_TRACE( stage.toStdString() );
            admin.exec( set.arg( stage, "'STARTED'" ) );
            expectRefused( write, US_GmpStoreStatus::Busy, "run_locked" );
            admin.exec( set.arg( stage, "'unknown'" ) );
         }
      }

      int holds = 0;
};

const char* const kClaim = "JSON_OBJECT( 'owner', 'o-1', 'kind', 'person', 'person', 50, 'host', 'h', 'program', "
                           "'us_reporter_gmp', 'since', UTC_TIMESTAMP(), 'renewed', UTC_TIMESTAMP(), 'expires', "
                           "UTC_TIMESTAMP() + INTERVAL 5 MINUTE )";

TEST_F( US_GmpStoreCalls, ReadReturnsEveryStoredFieldAndTakesNoLock )
{
   const auto read = [this]( Script& script, const QString& dir )
   {
      EXPECT_TRUE( QDir( work.path() ).mkpath( dir ) );
      US_GmpDbSigningStore store( scripted( script ), kClient, 5 );
      return store.read( kReport, kRun, work.filePath( dir ) );
   };
   Script     script;
   const auto live = read( script, "live" );
   ASSERT_EQ( live.status, US_GmpStoreStatus::Ok ) << live.error.toStdString();
   EXPECT_EQ( live.value.reportID, kReport );
   EXPECT_EQ( live.value.autoflowID, kRun );
   EXPECT_EQ( live.value.runName, QString( "GMP-Run-Alpha" ) );
   EXPECT_EQ( live.value.fileNamePdf, QString( "report_alpha.pdf" ) );
   EXPECT_EQ( contents( live.value.archivePath ), archive );
   EXPECT_TRUE( contents( live.value.htmlPath ).startsWith( "<h1>Report</h1>" ) );
   EXPECT_EQ( live.value.eSignID, kEsign );
   EXPECT_EQ( live.value.operatorsJson, QString( R"(["1. Admin_UL4, Admin"])" ) );
   EXPECT_EQ( live.value.reviewersJson, QString( R"(["103. Test, Level3"])" ) );
   EXPECT_EQ( live.value.approversJson, QString( R"(["102. Test, Level2"])" ) );
   EXPECT_EQ( live.value.eSignStatusJson, seededStatus );
   EXPECT_EQ( live.value.eSignStatusAll, QString( "NO" ) );
   EXPECT_FALSE( live.value.hasHistory );
   EXPECT_EQ( live.value.aggregateVersion, version() );
   EXPECT_EQ( live.value.aggregateVersion.size(), 64 );
   EXPECT_EQ( position( script.sent, "FOR UPDATE" ), -1 );
   EXPECT_EQ( position( script.sent, "SHARE MODE" ), -1 );
   EXPECT_GE( position( script.sent, "innodb_lock_wait_timeout = 5" ), 0 );

   // Changed while it is read: read it again.
   Script changing;
   changing.before = [this]( const QString& sql )
   {
      if ( sql.contains( "download_gmpReportData_html" ) )
      {
         admin.exec( QString( "UPDATE autoflowGMPReportEsign SET eSignStatusAll = 'YES' WHERE ID = %1" ).arg( kEsign ) );
      }
   };
   const auto torn = read( changing, "torn" );
   EXPECT_EQ( torn.status, US_GmpStoreStatus::Busy );
   EXPECT_EQ( torn.reason, QString( "report_changing" ) );

   // After the final signature the record is in history.
   seed( beforeFinal() );
   ASSERT_EQ( sign( 102, request( kOp, 102 ) ).outcome, US_GmpOutcome::Completed );
   Script     again;
   const auto done = read( again, "done" );
   ASSERT_EQ( done.status, US_GmpStoreStatus::Ok ) << done.error.toStdString();
   EXPECT_EQ( done.value.eSignID, 0 );
   EXPECT_TRUE( done.value.hasHistory );
   EXPECT_EQ( done.value.historyStatusJson, admin.one( "SELECT eSignStatusJson FROM autoflowGMPReportEsignHistory" ) );
}

TEST_F( US_GmpStoreCalls, EachFailedReadIsReported )
{
   ASSERT_TRUE( QDir( work.path() ).mkpath( "read" ) );
   using Read    = std::function<QPair<US_GmpStoreStatus, QString>( US_GmpDbSigningStore& )>;
   const auto of = []( const auto& r ) { return QPair<US_GmpStoreStatus, QString>( r.status, r.error ); };
   ASSERT_EQ( sign( 1, request( kOp, 1 ) ).outcome, US_GmpOutcome::Completed );
   const QPair<const char*, Read> reads[] = {
      { "read", [&]( US_GmpDbSigningStore& s ) { return of( s.read( kReport, kRun, work.filePath( "read" ) ) ); } },
      { "findOperation", [&]( US_GmpDbSigningStore& s ) { return of( s.findOperation( QUuid( QString( kOp ) ) ) ); } },
      { "version", [&]( US_GmpDbSigningStore& s ) { return of( s.version( kRun ) ); } },
      { "candidates", [&]( US_GmpDbSigningStore& s ) { return of( s.candidates( kRun ) ); } }
   };
   for ( const auto& r : reads )
   {
      Script plain;
      {
         US_GmpDbSigningStore store( scripted( plain ), kClient, 5 );
         ASSERT_EQ( r.second( store ).first, US_GmpStoreStatus::Ok ) << r.first;
      }
      for ( int at = 0; at < plain.sent.size(); ++at )
      {
         // Only a lock wait timeout and a deadlock are worth another try.
         for ( const int code : { 1146, 1204, 1205, 1206, 1212, 1213, 1214 } )
         {
            SCOPED_TRACE( QString( "%1, error %2 for: %3" ).arg( r.first ).arg( code ).arg( plain.sent[at] ).toStdString() );
            Script script;
            script.fail = [&]( int n, const QString& ) { return n == at ? code : 0; };
            US_GmpDbSigningStore store( scripted( script ), kClient, 5 );
            const auto           result = r.second( store );
            EXPECT_EQ( result.first, code == 1205 || code == 1213 ? US_GmpStoreStatus::Busy : US_GmpStoreStatus::Failed );
            EXPECT_TRUE( result.second.contains( "scripted error" ) ) << result.second.toStdString();
         }
      }
      US_GmpDbSigningStore none(
         []( QString& error )
         {
            error = "no route";
            return std::unique_ptr<IUS_DB2>();
         },
         kClient,
         5 );
      EXPECT_EQ( r.second( none ).first, US_GmpStoreStatus::Failed ) << r.first;
      EXPECT_TRUE( r.second( none ).second.contains( "no route" ) ) << r.first;
   }
}

TEST_F( US_GmpStoreCalls, EachFailedStatementOfASignatureIsReported )
{
   expectEachFailureReported( signature( 1 ) );
}

TEST_F( US_GmpStoreCalls, EachFailedStatementOfTheFinalSignatureIsReported )
{
   seed( beforeFinal() );
   expectEachFailureReported( signature( 102 ) );
}

TEST_F( US_GmpStoreCalls, EachFailedStatementOfAReassignmentIsReported )
{
   expectEachFailureReported( reassigning( newLists() ) );
}

TEST_F( US_GmpStoreCalls, EachFailedStatementOfAFirstAssignmentIsReported )
{
   admin.exec( "DELETE FROM autoflowGMPReportEsign" );
   US_GmpReassignment r = newLists();
   r.eSignStatusJson    = R"({"to_sign":["1. Admin_UL4, Admin"]})";
   expectEachFailureReported( reassigning( r ) );
}

TEST_F( US_GmpStoreCalls, EachFailedStatementOfAChangeOfSignersIsReported )
{
   expectEachFailureReported( assigning( newReviewer() ) );
}

TEST_F( US_GmpStoreCalls, EachFailedStatementOfAReportIsReported )
{
   expectEachFailureReported( publishing( newReport() ) );
}

TEST_F( US_GmpStoreCalls, NoConnectionWritesNothing )
{
   US_GmpDbSigningStore store(
      []( QString& error )
      {
         error = "no route";
         return std::unique_ptr<IUS_DB2>();
      },
      kClient,
      5 );
   const Write sign = signature( 1 );
   for ( const Write& write : { sign, reassigning( newLists() ), assigning( newReviewer() ), publishing( newReport() ) } )
   {
      const Result r = write( store );
      EXPECT_EQ( r.status, US_GmpStoreStatus::Failed );
      EXPECT_TRUE( r.error.contains( "no route" ) ) << r.error.toStdString();
   }
}

TEST_F( US_GmpStoreCalls, ASignatureThatDoesNotReadBackIsNotKept )
{
   expectReadBack( signature( 1 ), kReadBackSign, 5 );
   seed( beforeFinal() );
   expectReadBack( signature( 102 ), kReadBackSign, 5 );
}

TEST_F( US_GmpStoreCalls, AReassignmentThatDoesNotReadBackIsNotKept )
{
   expectReadBack( reassigning( newLists() ), kReadBackLists, 6 );
   expectReadBack( assigning( newReviewer() ), kReadBackLists, 6 );
}

TEST_F( US_GmpStoreCalls, AReportThatDoesNotReadBackIsNotKept )
{
   expectReadBack( publishing( newReport() ), kReadBackReport, 6 );
}

TEST_F( US_GmpStoreCalls, FilesThatCannotBeReadAreNotStored )
{
   US_GmpPublication p = newReport();
   for ( QString* path : { &p.archivePath, &p.htmlPath } )
   {
      const QString kept = *path;
      *path              = work.filePath( "missing" );
      expectRefused( publishing( p ), US_GmpStoreStatus::Failed, "" );
      *path = kept;
   }
}

TEST_F( US_GmpStoreCalls, LocksAreTakenInOneOrder )
{
   const QString     record = "INSERT INTO operationRecord";
   const QStringList sign   = { "FROM autoflowStages WHERE autoflowID = 345 FOR UPDATE",
                                "FROM autoflowGMPReport WHERE autoflowHistoryID = 345 ORDER BY ID FOR UPDATE",
                                "FROM autoflowGMPReportEsign WHERE autoflowID = 345 ORDER BY ID FOR UPDATE",
                                "FROM people WHERE personID = ",
                                record,
                                "UPDATE operationRecord SET receipt",
                                "COMMIT" };
   expectLocksInOrder( signature( 1 ), sign, kOp );
   seed( seededStatus );
   expectLocksInOrder( reassigning( newLists() ), sign, kReassignOp );
   seed( seededStatus );
   const US_GmpAssignRequest q = newReviewer();
   expectLocksInOrder( assigning( q ), sign, q.operationID.toString( QUuid::WithoutBraces ) );
   QStringList publish = sign;
   publish.insert( 1, "FROM autoflow WHERE ID = 345 FOR UPDATE" );
   expectLocksInOrder( publishing( newReport() ), publish, kPublishOp );
}

TEST_F( US_GmpStoreCalls, ASignatureIsOnlyWrittenOnTheReportItWasMadeFor )
{
   US_GmpDbSigningStore store( connector(), kClient, 5 );
   InterposedStore      held( store, work.filePath( "held" ) );
   held.hold = true;
   sign( held, 1, request( kOp, 1 ) );
   ASSERT_EQ( held.snapshot.eSignID, kEsign );

   US_GmpSnapshot changed = held.snapshot;
   changed.reportID       = kReport + 1;
   expectRefused( committing( changed, held.prepared ), US_GmpStoreStatus::Changed, "report_changed" );
   changed         = held.snapshot;
   changed.eSignID = 0;
   expectRefused( committing( changed, held.prepared ), US_GmpStoreStatus::Changed, "report_changed" );
   changed                  = held.snapshot;
   changed.aggregateVersion = QByteArray( 64, 'a' );
   expectRefused( committing( changed, held.prepared ), US_GmpStoreStatus::Changed, "report_changed" );

   US_GmpPrepared lost = held.prepared;
   lost.sheetPath      = work.filePath( "missing" );
   expectRefused( committing( held.snapshot, lost ), US_GmpStoreStatus::Failed, "" );
   lost             = held.prepared;
   lost.archivePath = work.filePath( "missing" );
   expectRefused( committing( held.snapshot, lost ), US_GmpStoreStatus::Failed, "" );

   Script script;
   EXPECT_EQ( run( script, committing( held.snapshot, held.prepared ) ).status, US_GmpStoreStatus::Ok );
}

TEST_F( US_GmpStoreCalls, EveryWriteRespectsTheRunLock )
{
   const QString claimed  = QString( "UPDATE autoflowStages SET reporting = %1 WHERE autoflowID = %2" ).arg( kClaim ).arg( kRun );
   const Write   writes[] = { signature( 1 ), reassigning( newLists() ), assigning( newReviewer() ) };
   for ( const Write& write : writes )
   {
      expectRunLock( write, { "reporting", "esigning" } );
      admin.exec( claimed );
      expectRefused( write, US_GmpStoreStatus::Busy, "run_locked" );
      admin.exec( "UPDATE autoflowStages SET reporting = 'unknown'" );
   }
   expectRunLock( publishing( newReport() ), { "esigning" } );
   admin.exec( claimed );
   expectRefused( publishing( newReport() ), US_GmpStoreStatus::Refused, "report_exists" );

   // No stages row at all.
   admin.exec( "DELETE FROM autoflowStages" );
   expectRefused( reassigning( newLists() ), US_GmpStoreStatus::Failed, "run_missing" );
   expectRefused( assigning( newReviewer() ), US_GmpStoreStatus::Failed, "run_missing" );
   expectRefused( publishing( newReport() ), US_GmpStoreStatus::Failed, "run_missing" );
}

TEST_F( US_GmpStoreCalls, OnlyAnActivePersonMayReassign )
{
   US_GmpReassignment r = newLists();
   r.admin              = { 50, guidOf( 50 ) };
   expectActivePerson( reassigning( r ), 50, "inactive" );
}

TEST_F( US_GmpStoreCalls, OnlyAnActivePersonMayStoreTheReport )
{
   US_GmpPublication p = newReport();
   p.reporter          = { 50, guidOf( 50 ) };
   expectActivePerson( publishing( p ), 50, "inactive" );
}

TEST_F( US_GmpStoreCalls, OnlyAnActiveOwnerOrAdministratorMayChangeTheSigners )
{
   // 102 owns the run.
   US_GmpAssignRequest q = assignment( version(), 102 );
   q.reviewers           = QList<int>{ 50 };
   admin.exec( "UPDATE people SET userlevel = 1 WHERE personID = 102" );
   expectRefused( assigning( q ), US_GmpStoreStatus::Refused, "not_permitted" );
   admin.exec( "UPDATE people SET userlevel = 2 WHERE personID = 102" );
   expectActivePerson( assigning( q ), 102, "not_permitted" );
}

TEST_F( US_GmpStoreCalls, AnOperationIDAnswersOnlyForItsOwnRequest )
{
   const US_GmpReassignment r = newLists();
   expectOnlyItsOwnRecord( reassigning( r ), r.operationID, "gmp.reassign", r.requestSha256 );
   const US_GmpAssignRequest q = newReviewer();
   expectOnlyItsOwnRecord( assigning( q ), q.operationID, "gmp.reassign", q.requestSha256() );
   const US_GmpPublication p = newReport();
   expectOnlyItsOwnRecord( publishing( p ), p.operationID, "gmp.publish", p.requestSha256() );
}

TEST_F( US_GmpStoreCalls, FindOperationReturnsOnlySignatures )
{
   US_GmpDbSigningStore store( connector(), kClient, 5 );
   const QUuid          id( QString( "6f1c1e5e-0000-4000-8000-0000000000d1" ) );
   const QByteArray     sha( 64, 'c' );
   EXPECT_EQ( store.findOperation( id ).status, US_GmpStoreStatus::NotFound );

   addRecord( id, "gmp.reassign", sha, "{}" );
   const auto other = store.findOperation( id );
   EXPECT_EQ( other.status, US_GmpStoreStatus::Ok );
   EXPECT_TRUE( other.value.requestSha256.isEmpty() );

   admin.exec( "TRUNCATE TABLE operationRecord" );
   addRecord( id, "gmp.sign", sha, "{}" );
   EXPECT_EQ( store.findOperation( id ).status, US_GmpStoreStatus::Failed );

   admin.exec( "TRUNCATE TABLE operationRecord" );
   addRecord(
      id, "gmp.sign", sha, QString::fromUtf8( US_GmpSignResult::make( US_GmpOutcome::Completed, "", "Earlier" ).toJson() ) );
   const auto found = store.findOperation( id );
   ASSERT_EQ( found.status, US_GmpStoreStatus::Ok );
   EXPECT_EQ( found.value.requestSha256, sha );
   EXPECT_EQ( found.value.receipt.message, QString( "Earlier" ) );
}

// Another attempt with the same ID commits between the first look and the
// insert, which then finds the key taken.
TEST_F( US_GmpStoreCalls, AReportStoredMeanwhileGivesItsReceipt )
{
   const US_GmpPublication p = newReport();
   const QString receipt     = QString::fromUtf8( US_GmpSignResult::make( US_GmpOutcome::Completed, "", "Earlier" ).toJson() );
   Script        taken;
   taken.before = [&]( const QString& sql )
   {
      if ( sql.startsWith( "INSERT INTO operationRecord" ) )
      {
         addRecord( p.operationID, "gmp.publish", p.requestSha256(), receipt );
      }
   };
   const Result r = run( taken, publishing( p ) );
   EXPECT_EQ( r.status, US_GmpStoreStatus::Ok ) << r.error.toStdString();
   EXPECT_EQ( r.value.message, QString( "Earlier" ) );
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReport" ), "0" );

   admin.exec( "TRUNCATE TABLE operationRecord" );
   Script vanished;
   vanished.fail  = []( int, const QString& sql ) { return sql.startsWith( "INSERT INTO operationRecord" ) ? 1062 : 0; };
   const Result v = run( vanished, publishing( p ) );
   EXPECT_EQ( v.status, US_GmpStoreStatus::Failed );
   EXPECT_TRUE( v.error.contains( "cannot be read" ) ) << v.error.toStdString();
   EXPECT_EQ( admin.one( "SELECT COUNT(*) FROM autoflowGMPReport" ), "0" );
}

TEST_F( US_GmpStoreCalls, TheFirstRowsOfAnEmptyDatabaseWork )
{
   US_GmpPublication p = newReport();
   admin.exec( "TRUNCATE TABLE autoflowGMPReportEsign" );
   admin.exec( "TRUNCATE TABLE autoflowGMPReport" );
   US_GmpReassignment r = newLists();
   r.eSignStatusJson    = R"({"to_sign":["1. Admin_UL4, Admin"]})";
   Script       script;
   const Result created = run( script, reassigning( r ) );
   ASSERT_EQ( created.status, US_GmpStoreStatus::Ok ) << created.error.toStdString();
   EXPECT_EQ( admin.one( "SELECT ID FROM autoflowGMPReportEsign" ), "1" );
   const Result stored = run( script, publishing( p ) );
   ASSERT_EQ( stored.status, US_GmpStoreStatus::Ok ) << stored.error.toStdString();
   EXPECT_EQ( admin.row( "SELECT ID, autoflowHistoryID, autoflowHistoryName, protocolName, fileNamePdf FROM autoflowGMPReport", 5 ),
              QStringList() << "1" << "345" << "GMP-Run-Alpha" << "GMP-Prot" << "report_alpha.pdf" );
}

TEST_F( US_GmpStoreCalls, ReportsNeedARunItsRecordAndSigners )
{
   const US_GmpPublication p = newReport();
   admin.exec( "UPDATE autoflowGMPReportEsign SET operatorListJson = '[]', reviewersListJson = '[]', approversListJson = '[]'" );
   expectRefused( publishing( p ), US_GmpStoreStatus::Failed, "no_signers" );
   // Every list is used, in the order of signing.
   admin.exec( "UPDATE autoflowGMPReportEsign SET approversListJson = '[\"102. Test, Level2\",\"50. L50, F50\"]'" );
   Script       script;
   const Result r = run( script, publishing( p ) );
   ASSERT_EQ( r.status, US_GmpStoreStatus::Ok ) << r.error.toStdString();
   EXPECT_EQ( r.value.nextSignerID, 102 );
   EXPECT_EQ( admin.one( "SELECT eSignStatusJson FROM autoflowGMPReportEsign" ),
              R"({"to_sign":["102. Test, Level2","50. L50, F50"]})" );

   // The stage reads as free while a report row exists.
   newReport();
   admin.exec( "UPDATE autoflowStages SET reporting = 'unknown'" );
   admin.exec( "TRUNCATE TABLE operationRecord" );
   admin.exec( "DELETE FROM autoflow WHERE ID = 345" );
   expectRefused( publishing( p ), US_GmpStoreStatus::Failed, "run_missing" );
   admin.exec( "INSERT INTO autoflow ( ID, protName, runName, status, gmpRun ) VALUES ( 345, 'GMP-Prot', 'GMP-Run-Alpha', "
               "'REPORT', 'YES' )" );
   admin.exec( "INSERT INTO autoflowGMPReport ( ID, autoflowHistoryID ) VALUES ( 12, 345 )" );
   expectRefused( publishing( p ), US_GmpStoreStatus::Refused, "report_exists" );
}

TEST_F( US_GmpStoreCalls, ReassignmentReadsTheStoredAndTheNewState )
{
   seed( beforeFinal() );
   // Nobody is left to sign.
   US_GmpReassignment r = newLists();
   QJsonObject        o = QJsonDocument::fromJson( beforeFinal().toUtf8() ).object();
   o.insert( "to_sign", QJsonArray() );
   r.eSignStatusJson = QString::fromUtf8( QJsonDocument( o ).toJson( QJsonDocument::Compact ) );
   Script       script;
   const Result none = run( script, reassigning( r ) );
   ASSERT_EQ( none.status, US_GmpStoreStatus::Ok ) << none.error.toStdString();
   EXPECT_EQ( none.value.nextSignerID, 0 );

   seed( seededStatus );
   r                 = newLists();
   r.eSignStatusJson = "[]";
   expectRefused( reassigning( r ), US_GmpStoreStatus::Refused, "signatures_changed" );
   admin.exec( "UPDATE autoflowGMPReportEsign SET eSignStatusJson = '[]'" );
   expectRefused( reassigning( newLists() ), US_GmpStoreStatus::Failed, "" );
}

TEST_F( US_GmpStoreCalls, CandidatesComeFromTheRunsInstrumentWithoutLocks )
{
   Script script;
   {
      US_GmpDbSigningStore store( scripted( script ), kClient, 5 );
      EXPECT_EQ( ids( store.candidates( kRun ).value.operators ), QList<int>( { 1, 50 } ) );
   }
   EXPECT_EQ( position( script.sent, "FOR UPDATE" ), -1 );
   EXPECT_EQ( position( script.sent, "SHARE MODE" ), -1 );

   US_GmpDbSigningStore store( connector(), kClient, 5 );
   EXPECT_EQ( store.candidates( kRun + 1 ).reason, QString( "run_missing" ) );
   admin.exec( "UPDATE people SET account_enabled = 0 WHERE personID = 1" );
   EXPECT_EQ( ids( store.candidates( kRun ).value.operators ), QList<int>{ 50 } );
   admin.exec( "UPDATE people SET account_enabled = 1, userlevel = 1 WHERE personID = 1" );
   EXPECT_EQ( ids( store.candidates( kRun ).value.operators ), QList<int>{ 50 } );

   // Permits for instrument 1 do not stand in for a protocol that names none.
   admin.exec( "INSERT INTO permits ( personID, instrumentID ) VALUES ( 50, 1 ), ( 50, 0 )" );
   admin.exec( "UPDATE protocol SET xml = '<ProtocolData><protocol/></ProtocolData>' WHERE description = 'GMP-Prot'" );
   admin.exec( "DELETE FROM permits WHERE instrumentID = 0" );
   EXPECT_TRUE( store.candidates( kRun ).value.operators.isEmpty() );

   // Once its report is written the run is in history.
   admin.exec( "UPDATE protocol SET xml = '<P><rotor instid=\"1\"/><rotor instid=\"5\"/></P>' WHERE description = 'GMP-Prot'" );
   admin.exec( "INSERT INTO autoflowHistory ( ID, protName, runName, invID ) SELECT ID, protName, runName, invID FROM autoflow "
               "WHERE ID = 345" );
   admin.exec( "DELETE FROM autoflow WHERE ID = 345" );
   EXPECT_EQ( ids( store.candidates( kRun ).value.operators ), QList<int>{ 50 } );
   admin.exec( "DELETE FROM autoflowHistory WHERE ID = 345" );
}

TEST_F( US_GmpStoreCalls, EachRoleCanBeChangedAlone )
{
   admin.exec( "UPDATE people SET gmpReviewerRole = 'APPROVER' WHERE personID = 50" );
   const QString log = R"j({"Created by":[{"Person":"900. L900, F900"}],"Updated by (0)":[{"Person":"1. L1, F1"}]})j";
   admin.exec( "UPDATE autoflowGMPReportEsign SET smeListJson = '[\"7. S, M\"]', createUpdateLogJson = '" + log + "'" );

   US_GmpAssignRequest q = assignment( version() );
   q.operators           = QList<int>{ 50 };
   Script       script;
   const Result operators = run( script, assigning( q ) );
   ASSERT_EQ( operators.status, US_GmpStoreStatus::Ok ) << operators.reason.toStdString();
   EXPECT_EQ( operators.value.toSign, QStringList( { "50. L50, F50", "103. Test, Level3", "102. Test, Level2" } ) );
   EXPECT_EQ( operators.value.nextSignerID, 50 );

   q             = assignment( version() );
   q.operationID = QUuid( QString( "6f1c1e5e-0000-4000-8000-0000000000d2" ) );
   q.operators   = QList<int>{ 1 };
   q.approvers   = QList<int>{ 102, 50 };
   ASSERT_EQ( run( script, assigning( q ) ).status, US_GmpStoreStatus::Ok );
   q             = assignment( version() );
   q.operationID = QUuid( QString( "6f1c1e5e-0000-4000-8000-0000000000d3" ) );
   q.approvers   = QList<int>{ 50 };
   ASSERT_EQ( run( script, assigning( q ) ).status, US_GmpStoreStatus::Ok );

   const QStringList row = admin.row( "SELECT operatorListJson, reviewersListJson, approversListJson, smeListJson, "
                                      "createUpdateLogJson FROM autoflowGMPReportEsign",
                                      5 );
   EXPECT_EQ( row[0], R"(["1. L1, F1"])" );
   EXPECT_EQ( row[1], R"(["103. Test, Level3"])" );
   EXPECT_EQ( row[2], R"(["50. L50, F50"])" );
   EXPECT_EQ( row[3], R"(["7. S, M"])" );
   // Earlier entries stay, and each change adds one.
   const QJsonObject entries = QJsonDocument::fromJson( row[4].toUtf8() ).object();
   EXPECT_EQ( entries.keys(),
              QStringList() << "Created by" << "Updated by (0)" << "Updated by (1)" << "Updated by (2)" << "Updated by (3)" );
   const QJsonObject earlier = QJsonDocument::fromJson( log.toUtf8() ).object();
   EXPECT_EQ( entries.value( "Updated by (0)" ), earlier.value( "Updated by (0)" ) );
}

TEST_F( US_GmpStoreCalls, WhoeverSignedStaysInTheirRole )
{
   // 103 and 50 review; 103 has signed and is no longer a reviewer.
   seed( R"j({"signed":[{"1. Admin_UL4, Admin":{"Comment":"a","Decision":"Approve","timeDate":"11-28-2026 10:00:00 (UTC)"}},)j"
         R"j({"103. Test, Level3":{"Comment":"b","Decision":"Approve","timeDate":"11-28-2026 11:00:00 (UTC)"}}],)j"
         R"j("to_sign":["50. L50, F50","102. Test, Level2"]})j" );
   admin.exec( "UPDATE autoflowGMPReportEsign SET reviewersListJson = '[\"103. Test, Level3\",\"50. L50, F50\"]'" );
   admin.exec( "UPDATE people SET gmpReviewerRole = 'NONE' WHERE personID IN ( 103, 50 )" );

   US_GmpAssignRequest q = assignment( version() );
   q.reviewers           = QList<int>{ 103, 50 };
   expectRefused( assigning( q ), US_GmpStoreStatus::Refused, "person_not_eligible" ); // 50 has not signed
   q.reviewers = QList<int>{ 103 };
   Script       script;
   const Result r = run( script, assigning( q ) );
   ASSERT_EQ( r.status, US_GmpStoreStatus::Ok ) << r.reason.toStdString();
   EXPECT_EQ( r.value.toSign, QStringList{ "102. Test, Level2" } );
   EXPECT_EQ( admin.one( "SELECT reviewersListJson FROM autoflowGMPReportEsign" ), R"(["103. Test, Level3"])" );
   const QJsonObject state =
      QJsonDocument::fromJson( admin.one( "SELECT eSignStatusJson FROM autoflowGMPReportEsign" ).toUtf8() ).object();
   EXPECT_EQ( state.value( "signed" ).toArray().size(), 2 );
}

TEST_F( US_GmpStoreCalls, SignersChangeOnlyOnARecordThatCanBeRead )
{
   const QString set = "UPDATE autoflowGMPReportEsign SET %1";
   admin.exec( set.arg( "eSignStatusJson = '[]'" ) );
   expectRefused( assigning( newReviewer() ), US_GmpStoreStatus::Refused, "record_inconsistent" );
   admin.exec( set.arg( "eSignStatusJson = '{\"signed\":[],\"to_sign\":[]}'" ) );
   expectRefused( assigning( newReviewer() ), US_GmpStoreStatus::Refused, "esign_complete" );
   admin.exec( set.arg( "eSignStatusJson = '" + seededStatus + "', createUpdateLogJson = '[]'" ) );
   expectRefused( assigning( newReviewer() ), US_GmpStoreStatus::Refused, "record_inconsistent" );

   // A record that never held a signature or a log gets both.
   admin.exec( set.arg( "eSignStatusJson = '{\"to_sign\":[\"1. Admin_UL4, Admin\"]}', createUpdateLogJson = NULL" ) );
   Script script;
   ASSERT_EQ( run( script, assigning( newReviewer() ) ).status, US_GmpStoreStatus::Ok );
   const QStringList row = admin.row( "SELECT eSignStatusJson, smeListJson, createUpdateLogJson FROM autoflowGMPReportEsign", 3 );
   EXPECT_EQ( QJsonDocument::fromJson( row[0].toUtf8() ).object().value( "signed" ), QJsonValue( QJsonArray() ) );
   EXPECT_EQ( row[1], "[]" );
   EXPECT_TRUE( QJsonDocument::fromJson( row[2].toUtf8() ).object().contains( "Updated by (0)" ) );

   // Without its run, and once every signature is collected.
   seed( seededStatus );
   admin.exec( "DELETE FROM autoflow WHERE ID = 345" );
   expectRefused( assigning( newReviewer() ), US_GmpStoreStatus::Failed, "run_missing" );
   admin.exec( "INSERT INTO autoflow ( ID, protName, runName, status, invID, gmpRun ) VALUES ( 345, 'GMP-Prot', 'GMP-Run-Alpha', "
               "'E-SIGNATURES', 102, 'YES' )" );
   seed( beforeFinal() );
   ASSERT_EQ( sign( 102, request( kOp, 102 ) ).outcome, US_GmpOutcome::Completed );
   expectRefused( assigning( newReviewer() ), US_GmpStoreStatus::Refused, "esign_complete" );
}
