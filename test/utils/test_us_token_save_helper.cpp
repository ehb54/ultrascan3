//! \file test_us_token_save_helper.cpp
// The one-shot token save: connect, identify, verify and save on one connection,
// with no path that falls back to a password.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_token_save_helper.h"

#include <QFile>
#include <QTemporaryDir>
#include <memory>

using ::testing::_;
using ::testing::Matcher;
using ::testing::NiceMock;
using ::testing::Return;

namespace
{
using Helper = US_TokenSaveHelper;

const QString guid     = "aaaaaaaa-0000-0000-0000-000000000001";
const QString instance = "lims.example/uslims3_a";

class TokenSave : public QtTestBase
{
   protected:
      QStringList     events;      //!< What happened, in order
      QStringList     seenProfile; //!< The profile the connector received
      QString         seenToken;   //!< The person credential the connector received
      int             connects       = 0;
      IUS_DB2*        connected      = nullptr; //!< The connection the connector made
      IUS_DB2*        saved          = nullptr; //!< The connection the save received
      bool            isConnected    = true;
      int             connectError   = IUS_DB2::OK;
      int             infoStatus     = IUS_DB2::OK;
      QString         answerGuid     = guid;
      QString         answerInstance = instance;
      int             saveStatus     = 0;

      Helper::Config  config;
      Helper::Request request{ guid, "tok-123" };

      void            SetUp() override
      {
         config.profile          = QStringList{ "name", "dbuser", "uslims3_a",     "lims.example",  "",
                                       "",     "",       "stored-person", "stored-secret", "other-guid" };
         config.databasePassword = "dbpass";
      }

      Helper::Connector connector()
      {
         return [this]( const QStringList& profile, const QString& dbpw, const QString& token ) -> std::unique_ptr<IUS_DB2>
         {
            ++connects;
            events << "connect";
            seenProfile = profile;
            seenToken   = token;
            EXPECT_EQ( QString( "dbpass" ), dbpw );
            auto* db  = new NiceMock<US_DB2_Mock>;
            connected = db;
            ON_CALL( *db, isConnected() ).WillByDefault( Return( isConnected ) );
            ON_CALL( *db, lastErrno() ).WillByDefault( [this] { return events.last() == "connect" ? connectError : infoStatus; } );
            ON_CALL( *db, lastError() ).WillByDefault( Return( QString( "server said no" ) ) );
            ON_CALL( *db, instance() ).WillByDefault( [this] { return answerInstance; } );
            ON_CALL( *db, query( Matcher<const QStringList&>( _ ) ) )
               .WillByDefault( [this]( const QStringList& q ) { events << q.first(); } );
            ON_CALL( *db, next() ).WillByDefault( Return( true ) );
            ON_CALL( *db, value( _ ) )
               .WillByDefault(
                  [this]( unsigned i ) -> QVariant
                  {
                     if ( events.last() == "get_user_info" )
                     {
                        return i == 0 ? QVariant( 7 ) : QVariant( 2 );
                     }
                     return i == 9 ? QVariant( answerGuid ) : QVariant();
                  } );
            return std::unique_ptr<IUS_DB2>( db );
         };
      }

      Helper::Save save()
      {
         return [this]( IUS_DB2& db, QString& error )
         {
            events << "save";
            saved = &db;
            error = "save said no";
            return saveStatus;
         };
      }

      Helper::Outcome run()
      {
         return Helper::run( config, request, connector(), save() );
      }
};

TEST_F( TokenSave, SuccessConnectsIdentifiesVerifiesAndSavesOnOneConnection )
{
   const auto outcome = run();
   EXPECT_EQ( Helper::Ok, outcome.exitCode );
   EXPECT_EQ( ( QStringList{ "connect", "get_user_info", "get_person_info", "save" } ), events );
   EXPECT_EQ( 1, connects );
   ASSERT_NE( nullptr, saved );
   EXPECT_EQ( connected, saved );
   EXPECT_EQ( QString( "tok-123" ), seenToken );
   EXPECT_EQ( guid, seenProfile.at( 9 ) );
}

TEST_F( TokenSave, StoredPersonPasswordIsNeverPassedOn )
{
   run();
   EXPECT_TRUE( seenProfile.at( 7 ).isEmpty() );
   EXPECT_TRUE( seenProfile.at( 8 ).isEmpty() );
}

TEST_F( TokenSave, PersonMismatchDoesNotSave )
{
   answerGuid         = "bbbbbbbb-0000-0000-0000-000000000002";
   const auto outcome = run();
   EXPECT_EQ( Helper::IdentityMismatch, outcome.exitCode );
   EXPECT_EQ( nullptr, saved );
}

TEST_F( TokenSave, InstanceMismatchDoesNotSave )
{
   answerInstance     = "other.example/uslims3_b";
   const auto outcome = run();
   EXPECT_EQ( Helper::IdentityMismatch, outcome.exitCode );
   EXPECT_EQ( nullptr, saved );
}

TEST_F( TokenSave, ConfiguredInstanceOverridesTheProfileDefault )
{
   config.instance = "other.example/uslims3_b";
   answerInstance  = "other.example/uslims3_b";
   EXPECT_EQ( Helper::Ok, run().exitCode );
}

TEST_F( TokenSave, RefusedTokenIsAnAuthenticationFailureWithoutFallback )
{
   isConnected        = false;
   connectError       = IUS_DB2::BADPASS;
   const auto outcome = run();
   EXPECT_EQ( Helper::AuthenticationFailed, outcome.exitCode );
   EXPECT_TRUE( outcome.message.contains( "Authentication failed" ) );
   EXPECT_FALSE( outcome.message.contains( "tok-123" ) );
   EXPECT_EQ( 1, connects ); // no second attempt with another credential
   EXPECT_EQ( QStringList{ "connect" }, events );
   EXPECT_EQ( nullptr, saved );
}

TEST_F( TokenSave, RefusalAfterConnectingIsAnAuthenticationFailure )
{
   infoStatus = IUS_DB2::NOTPERMITTED;
   EXPECT_EQ( Helper::AuthenticationFailed, run().exitCode );
   EXPECT_EQ( nullptr, saved );
}

TEST_F( TokenSave, UnreachableDatabaseIsNotAnAuthenticationFailure )
{
   isConnected  = false;
   connectError = IUS_DB2::NOT_CONNECTED;
   EXPECT_EQ( Helper::DatabaseUnavailable, run().exitCode );
   EXPECT_EQ( nullptr, saved );
}

TEST_F( TokenSave, NullConnectionIsUnavailable )
{
   const auto outcome = Helper::run(
      config, request, []( const QStringList&, const QString&, const QString& ) { return std::unique_ptr<IUS_DB2>(); }, save() );
   EXPECT_EQ( Helper::DatabaseUnavailable, outcome.exitCode );
}

TEST_F( TokenSave, SaveFailureHasItsOwnExitCode )
{
   saveStatus         = IUS_DB2::DBERROR;
   const auto outcome = run();
   EXPECT_EQ( Helper::SaveFailed, outcome.exitCode );
   EXPECT_TRUE( outcome.message.contains( "save said no" ) );
}

TEST_F( TokenSave, MissingProfileIsAUsageError )
{
   config.profile.clear();
   EXPECT_EQ( Helper::Usage, run().exitCode );
   EXPECT_EQ( 0, connects );
}

TEST( TokenSaveRequest, ParsesTheJsonObject )
{
   Helper::Request request;
   QString         error;
   ASSERT_TRUE( Helper::parseRequest(
      QByteArray( R"({"person_guid":"aaaaaaaa-0000-0000-0000-000000000001","token":"abc"})" + QByteArray( "\n" ) ),
      request,
      error ) );
   EXPECT_EQ( guid, request.personGuid );
   EXPECT_EQ( QString( "abc" ), request.token );
}

TEST( TokenSaveRequest, RejectsMalformedInput )
{
   const QList<QByteArray> bad = { "",
                                   "not json",
                                   "[]",
                                   R"({"token":"abc"})",
                                   R"({"person_guid":"aaaaaaaa-0000-0000-0000-000000000001"})",
                                   R"({"person_guid":"nope","token":"abc"})",
                                   R"({"person_guid":"aaaaaaaa-0000-0000-0000-000000000001","token":""})",
                                   R"({"person_guid":"aaaaaaaa-0000-0000-0000-000000000001","token":5})",
                                   QByteArray( R"({"person_guid":"aaaaaaaa-0000-0000-0000-000000000001","token":")" ) +
                                      QByteArray( 300000, 'x' ) + "\"}" };
   for ( const QByteArray& input : bad )
   {
      Helper::Request request;
      QString         error;
      EXPECT_FALSE( Helper::parseRequest( input, request, error ) ) << input.left( 60 ).toStdString();
      EXPECT_FALSE( error.isEmpty() );
      EXPECT_TRUE( request.token.isEmpty() );
   }
}

TEST( TokenSaveConfig, ReadsProfileAndPasswordFile )
{
   QTemporaryDir dir;
   const QString secret = dir.filePath( "pw" );
   const QString path   = dir.filePath( "c.json" );
   QFile( secret ).open( QIODevice::WriteOnly );
   QFile s( secret );
   ASSERT_TRUE( s.open( QIODevice::WriteOnly ) );
   s.write( "dbpass\n" );
   s.close();
   QFile::setPermissions( secret, QFile::ReadOwner | QFile::WriteOwner );
   QFile c( path );
   ASSERT_TRUE( c.open( QIODevice::WriteOnly ) );
   c.write( ( R"({"profile":["n","u","db","host","","","","","","g"],"database_password_file":")" + secret + R"("})" ).toUtf8() );
   c.close();

   Helper::Config config;
   QString        error;
   ASSERT_TRUE( Helper::loadConfig( path, config, error ) ) << error.toStdString();
   EXPECT_EQ( QString( "dbpass" ), config.databasePassword );
   EXPECT_EQ( QString( "host" ), config.profile.at( 3 ) );

   QFile::setPermissions( secret, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadOther );
   EXPECT_FALSE( Helper::loadConfig( path, config, error ) );
   EXPECT_FALSE( Helper::loadConfig( dir.filePath( "missing.json" ), config, error ) );
}

const QString key = "bbbbbbbb-0000-0000-0000-000000000009";

TEST( TokenSaveRequest, SaveFieldsAreParsedAndThePayloadIsKept )
{
   Helper::Request r;
   QString         error;
   const auto      doc = QString( R"({"person_guid":")" + guid + R"(","token":"t","request_key":")" + key +
                             R"(","expected_revision":null,"payload":{"intent":"create"}})" )
                       .toUtf8();
   ASSERT_TRUE( Helper::parseRequest( doc, r, error ) ) << error.toStdString();
   EXPECT_EQ( key, r.requestKey );
   EXPECT_TRUE( r.expectedRevision.isEmpty() );
   EXPECT_EQ( QString( R"({"intent":"create"})" ), r.payload );

   const auto edit = QString( R"({"person_guid":")" + guid + R"(","token":"t","request_key":")" + key +
                              R"(","expected_revision":"41","payload":{}})" )
                        .toUtf8();
   ASSERT_TRUE( Helper::parseRequest( edit, r, error ) );
   EXPECT_EQ( QString( "41" ), r.expectedRevision );

   const auto badKey = QString( R"({"person_guid":")" + guid + R"(","token":"t","request_key":"nope","payload":{}})" ).toUtf8();
   EXPECT_FALSE( Helper::parseRequest( badKey, r, error ) );
   const auto badRev = QString( R"({"person_guid":")" + guid + R"(","token":"t","request_key":")" + key +
                                R"(","expected_revision":41,"payload":{}})" )
                          .toUtf8();
   EXPECT_FALSE( Helper::parseRequest( badRev, r, error ) );
}

TEST( TokenSaveRequest, ACreateSendsSqlNullAndAnEditSendsTheRevision )
{
   for ( const QString& rev : { QString(), QString( "41" ) } )
   {
      NiceMock<US_DB2_Mock> db;
      Helper::Request       r;
      r.requestKey       = key;
      r.expectedRevision = rev;
      r.payload          = R"({"intent":"x"})";
      QStringList sent;
      EXPECT_CALL( db, resultQuery( _ ) ).WillOnce( [&sent]( const QStringList& a ) { sent = a; } );
      ON_CALL( db, lastErrno() ).WillByDefault( Return( 0 ) );
      ON_CALL( db, next() ).WillByDefault( Return( true ) );
      ON_CALL( db, value( 0 ) ).WillByDefault( Return( QVariant( "SAVED" ) ) );
      ON_CALL( db, value( 1 ) ).WillByDefault( Return( QVariant( 7 ) ) );
      ON_CALL( db, value( 2 ) ).WillByDefault( Return( QVariant( "g" ) ) );
      ON_CALL( db, value( 3 ) ).WillByDefault( Return( QVariant( "12" ) ) );
      QString json, error;
      EXPECT_EQ( 0, Helper::saveSolution( db, r, json, error ) );
      ASSERT_EQ( 5, sent.size() );
      EXPECT_EQ( QString( "save_solution" ), sent.at( 0 ) );
      EXPECT_EQ( key, sent.at( 2 ) );
      if ( rev.isEmpty() )
      {
         EXPECT_TRUE( IUS_DB2::isNullArgument( sent.at( 3 ) ) );
      }
      else
      {
         EXPECT_EQ( rev, sent.at( 3 ) );
      }
      EXPECT_TRUE( json.contains( "\"outcome\":\"SAVED\"" ) );
   }
}

TEST( TokenSaveRequest, ARefusedOutcomeIsAFailureThatStillReportsTheOutcome )
{
   NiceMock<US_DB2_Mock> db;
   Helper::Request       r;
   r.requestKey = key;
   r.payload    = "{}";
   ON_CALL( db, lastErrno() ).WillByDefault( Return( 0 ) );
   ON_CALL( db, next() ).WillByDefault( Return( true ) );
   ON_CALL( db, value( 0 ) ).WillByDefault( Return( QVariant( "STALE_REVISION" ) ) );
   QString json, error;
   EXPECT_NE( 0, Helper::saveSolution( db, r, json, error ) );
   EXPECT_TRUE( json.contains( "STALE_REVISION" ) );
}
} // namespace
