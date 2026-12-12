//! \file test_us_model_save.cpp
// The atomic save of a model and a noise file: the capability choice, the request, the outcome mapping and the revision read.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "support/scripted_db.h"
#include "us_model_save.h"
#include "us_util.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>

namespace
{
const QString kKey       = "aaaaaaaa-1111-2222-3333-444444444444";
const QString kModelGuid = "bbbbbbbb-1111-2222-3333-444444444444";
const QString kNoiseGuid = "cccccccc-1111-2222-3333-444444444444";

using Kind = US_ModelSave::Kind;

struct Script : scripted_db::Script
{
      void atomicServer()
      {
         rows["model_save_capabilities"] = { { "OK", "save_model", 1 }, { "OK", "save_noise", 1 } };
      }
};

US_ModelSave::ModelRequest modelRequest( bool create = true )
{
   US_ModelSave::ModelRequest r;
   r.guid             = kModelGuid;
   r.ownerID          = 23;
   r.editGUID         = "dddddddd-1111-2222-3333-444444444444";
   r.description      = "run.2DSA";
   r.xml              = "<ModelData/>";
   r.variance         = 0.25;
   r.meniscus         = 5.9;
   r.create           = create;
   r.expectedRevision = 77;
   return r;
}

US_ModelSave::NoiseRequest noiseRequest( bool create = true )
{
   US_ModelSave::NoiseRequest r;
   r.guid             = kNoiseGuid;
   r.modelID          = 42;
   r.modelGUID        = kModelGuid;
   r.editID           = 9;
   r.noiseType        = "ti_noise";
   r.description      = "run.ti_noise";
   r.xml              = "<NoiseData/>";
   r.create           = create;
   r.expectedRevision = 77;
   return r;
}

QJsonObject payloadOf( const QString& json )
{
   return QJsonDocument::fromJson( json.toUtf8() ).object();
}
} // namespace

TEST( ModelSaveNames, EachKindHasItsOperation )
{
   EXPECT_EQ( "save_model", US_ModelSave::operationName( US_ModelSave::Model ).toStdString() );
   EXPECT_EQ( "save_noise", US_ModelSave::operationName( US_ModelSave::Noise ).toStdString() );
}

TEST( ModelSaveStatus, EveryOutcomeNameMapsAndAnUnknownOneIsAFailure )
{
   using S = US_ModelSave;
   EXPECT_EQ( S::Saved, S::statusFromOutcome( "SAVED" ) );
   EXPECT_EQ( S::Replayed, S::statusFromOutcome( "REPLAYED" ) );
   EXPECT_EQ( S::NotPermitted, S::statusFromOutcome( "NOT_PERMITTED" ) );
   EXPECT_EQ( S::InvalidRequest, S::statusFromOutcome( "INVALID_PAYLOAD" ) );
   EXPECT_EQ( S::NotFound, S::statusFromOutcome( "NOT_FOUND" ) );
   EXPECT_EQ( S::DuplicateGuid, S::statusFromOutcome( "DUPLICATE_GUID" ) );
   EXPECT_EQ( S::StaleRevision, S::statusFromOutcome( "STALE_REVISION" ) );
   EXPECT_EQ( S::KeyConflict, S::statusFromOutcome( "KEY_CONFLICT" ) );
   EXPECT_EQ( S::Unsupported, S::statusFromOutcome( "INCOMPATIBLE_CONTRACT" ) );
   EXPECT_EQ( S::TransactionLost, S::statusFromOutcome( "TRANSACTION_LOST" ) );
   EXPECT_EQ( S::DbFailed, S::statusFromOutcome( "WRITE_FAILED" ) );
   EXPECT_EQ( S::DbFailed, S::statusFromOutcome( "SOMETHING_NEW" ) );
}

TEST( ModelSaveMode, NeedsTheOperationOfItsKindFromItsCapabilityProcedure )
{
   for ( Kind kind : { US_ModelSave::Model, US_ModelSave::Noise } )
   {
      Script atomic;
      atomic.atomicServer();
      EXPECT_EQ( US_ModelSave::Atomic, US_ModelSave::chooseMode( &atomic.db, kind ) );
      EXPECT_TRUE( atomic.called( "model_save_capabilities" ) );

      Script none;
      EXPECT_EQ( US_ModelSave::Legacy, US_ModelSave::chooseMode( &none.db, kind ) );
   }
   EXPECT_EQ( US_ModelSave::Atomic,
              US_ModelSave::modeFromCapabilities( true, "OK", { { "save_noise", 1 } }, US_ModelSave::Noise ) );
   EXPECT_EQ( US_ModelSave::Legacy,
              US_ModelSave::modeFromCapabilities( true, "OK", { { "save_noise", 1 } }, US_ModelSave::Model ) );
   EXPECT_EQ( US_ModelSave::Legacy,
              US_ModelSave::modeFromCapabilities( false, "OK", { { "save_model", 1 } }, US_ModelSave::Model ) );
   EXPECT_EQ( US_ModelSave::Legacy,
              US_ModelSave::modeFromCapabilities( true, "OK", { { "save_model", 2 } }, US_ModelSave::Model ) );
   EXPECT_EQ( US_ModelSave::Legacy,
              US_ModelSave::modeFromCapabilities( true, "NOT_PERMITTED", { { "save_model", 1 } }, US_ModelSave::Model ) );
}

TEST( ModelSaveValidate, RefusesWhatTheDatabaseWouldRefuse )
{
   EXPECT_TRUE( US_ModelSave::validate( modelRequest() ).isEmpty() );
   EXPECT_TRUE( US_ModelSave::validate( noiseRequest() ).isEmpty() );

   auto m = modelRequest();
   m.guid = "not-a-guid";
   EXPECT_FALSE( US_ModelSave::validate( m ).isEmpty() );
   m             = modelRequest();
   m.description = QString( 161, 'x' );
   EXPECT_FALSE( US_ModelSave::validate( m ).isEmpty() );
   m.description = QString( 160, 'x' );
   EXPECT_TRUE( US_ModelSave::validate( m ).isEmpty() );
   m          = modelRequest();
   m.variance = std::nan( "" );
   EXPECT_FALSE( US_ModelSave::validate( m ).isEmpty() );
   m          = modelRequest();
   m.meniscus = INFINITY;
   EXPECT_FALSE( US_ModelSave::validate( m ).isEmpty() );
   m         = modelRequest();
   m.ownerID = 0;
   EXPECT_FALSE( US_ModelSave::validate( m ).isEmpty() );
   m.create = false;
   EXPECT_TRUE( US_ModelSave::validate( m ).isEmpty() ) << "an edit needs no owner";
   m          = modelRequest();
   m.editGUID = QString( 37, 'e' );
   EXPECT_FALSE( US_ModelSave::validate( m ).isEmpty() );

   auto n = noiseRequest();
   n.guid = "x";
   EXPECT_FALSE( US_ModelSave::validate( n ).isEmpty() );
   n           = noiseRequest();
   n.noiseType = "noise";
   EXPECT_FALSE( US_ModelSave::validate( n ).isEmpty() );
   n         = noiseRequest();
   n.modelID = -1;
   EXPECT_FALSE( US_ModelSave::validate( n ).isEmpty() );
   n        = noiseRequest();
   n.editID = -1;
   EXPECT_FALSE( US_ModelSave::validate( n ).isEmpty() );
   n.editID    = 0;
   n.modelID   = 0;
   n.modelGUID = QString();
   EXPECT_TRUE( US_ModelSave::validate( n ).isEmpty() ) << "the database answers a missing model";
}

TEST( ModelSavePayload, ACreateCarriesTheOwnerAndAnEditDoesNot )
{
   const QJsonObject create = payloadOf( US_ModelSave::buildPayload( modelRequest( true ) ) );
   EXPECT_EQ( ( QStringList{ "description", "edit_guid", "intent", "meniscus", "model_guid", "owner_id", "variance", "xml" } ),
              create.keys() );
   EXPECT_EQ( QString( "create" ), create.value( "intent" ).toString() );
   EXPECT_EQ( 23, create.value( "owner_id" ).toInt() );
   EXPECT_EQ( 0.25, create.value( "variance" ).toDouble() );
   EXPECT_EQ( 5.9, create.value( "meniscus" ).toDouble() );

   const QJsonObject edit = payloadOf( US_ModelSave::buildPayload( modelRequest( false ) ) );
   EXPECT_EQ( ( QStringList{ "description", "edit_guid", "intent", "meniscus", "model_guid", "variance", "xml" } ), edit.keys() );
   EXPECT_EQ( QString( "edit" ), edit.value( "intent" ).toString() );
}

TEST( ModelSavePayload, ANoisePayloadNamesTheModelAndTheEditAndTheTypeVerbatim )
{
   const QJsonObject p = payloadOf( US_ModelSave::buildPayload( noiseRequest() ) );
   EXPECT_EQ( ( QStringList{ "description", "edit_id", "intent", "model_guid", "model_id", "noise_guid", "noise_type", "xml" } ),
              p.keys() );
   EXPECT_EQ( 42, p.value( "model_id" ).toInt() );
   EXPECT_EQ( 9, p.value( "edit_id" ).toInt() );
   EXPECT_EQ( kModelGuid, p.value( "model_guid" ).toString() );
   EXPECT_EQ( QString( "ti_noise" ), p.value( "noise_type" ).toString() );
}

TEST( ModelSavePayload, TextIsSentAsAsciiEscapesAndReadsBackIntact )
{
   auto m             = modelRequest();
   m.description      = QString::fromUtf8( "Fit \"A\" \xc3\xa9 \xf0\x9f\x98\x80" );
   m.xml              = QString::fromUtf8( "<m a='1'>\xc3\xa9\n\t</m>" ).toUtf8();
   const QString json = US_ModelSave::buildPayload( m );
   for ( const QChar c : json )
   {
      EXPECT_LT( c.unicode(), 0x80 );
   }
   const QJsonObject p = payloadOf( json );
   EXPECT_EQ( m.description, p.value( "description" ).toString() );
   EXPECT_EQ( QString::fromUtf8( m.xml ), p.value( "xml" ).toString() );
}

TEST( ModelSavePayload, ARefusedRequestHasNoPayload )
{
   auto m = modelRequest();
   m.guid = "x";
   EXPECT_TRUE( US_ModelSave::buildPayload( m ).isEmpty() );
   auto n      = noiseRequest();
   n.noiseType = "x";
   EXPECT_TRUE( US_ModelSave::buildPayload( n ).isEmpty() );
}

TEST( ModelSaveSend, ACreateSendsANullRevisionAndReadsTheIdentity )
{
   Script s;
   s.rows["save_model"] = { { "SAVED", 42, kModelGuid, 901 } };
   auto m               = modelRequest( true );
   m.requestKey         = kKey;
   const auto r         = US_ModelSave::save( &s.db, m );
   EXPECT_EQ( US_ModelSave::Saved, r.status );
   EXPECT_TRUE( r.stored() );
   EXPECT_EQ( 42, r.id );
   EXPECT_EQ( kModelGuid, r.guid );
   EXPECT_EQ( 901ULL, r.revision );

   const QStringList call = s.call( "save_model" );
   ASSERT_EQ( 5, call.size() );
   EXPECT_EQ( QString( "1" ), call[1] );
   EXPECT_EQ( kKey, call[2] );
   EXPECT_TRUE( IUS_DB2::isNullArgument( call[3] ) );
   EXPECT_EQ( US_ModelSave::buildPayload( m ), call[4] );
}

TEST( ModelSaveSend, AnEditSendsTheRevisionAndANoiseUsesItsOwnOperation )
{
   Script s;
   s.rows["save_model"] = { { "SAVED", 42, kModelGuid, 902 } };
   s.rows["save_noise"] = { { "REPLAYED", 7, kNoiseGuid, 903 } };

   const auto m = US_ModelSave::save( &s.db, modelRequest( false ) );
   EXPECT_TRUE( m.stored() );
   const QStringList mcall = s.call( "save_model" );
   EXPECT_EQ( QString( "77" ), mcall.value( 3 ) );
   EXPECT_FALSE( mcall.value( 2 ).isEmpty() ) << "a fresh request key";
   EXPECT_TRUE( US_Util::UUID_REGEX.match( mcall.value( 2 ) ).hasMatch() );

   const auto n = US_ModelSave::save( &s.db, noiseRequest( false ) );
   EXPECT_EQ( US_ModelSave::Replayed, n.status );
   EXPECT_TRUE( n.stored() );
   EXPECT_EQ( 7, n.id );
   EXPECT_EQ( 903ULL, n.revision );
   EXPECT_EQ( QString( "77" ), s.call( "save_noise" ).value( 3 ) );
}

TEST( ModelSaveSend, EachRefusalIsMappedAndCarriesNoIdentity )
{
   const QMap<QString, US_ModelSave::Status> cases = { { "NOT_PERMITTED", US_ModelSave::NotPermitted },
                                                       { "NOT_FOUND", US_ModelSave::NotFound },
                                                       { "DUPLICATE_GUID", US_ModelSave::DuplicateGuid },
                                                       { "STALE_REVISION", US_ModelSave::StaleRevision },
                                                       { "KEY_CONFLICT", US_ModelSave::KeyConflict },
                                                       { "INVALID_PAYLOAD", US_ModelSave::InvalidRequest },
                                                       { "INCOMPATIBLE_CONTRACT", US_ModelSave::Unsupported },
                                                       { "TRANSACTION_LOST", US_ModelSave::TransactionLost },
                                                       { "WRITE_FAILED", US_ModelSave::DbFailed } };
   for ( auto it = cases.begin(); it != cases.end(); ++it )
   {
      Script s;
      s.rows["save_model"] = { { it.key(), QVariant(), QVariant(), QVariant() } };
      const auto r         = US_ModelSave::save( &s.db, modelRequest( false ) );
      EXPECT_EQ( it.value(), r.status ) << it.key().toStdString();
      EXPECT_FALSE( r.stored() );
      EXPECT_EQ( 0, r.id );
      EXPECT_FALSE( r.error.isEmpty() );
   }
}

TEST( ModelSaveSend, ARequestThatFailsValidationIsNotSentAndADatabaseFailureIsReported )
{
   Script s;
   auto   m = modelRequest();
   m.guid   = "x";
   auto r   = US_ModelSave::save( &s.db, m );
   EXPECT_EQ( US_ModelSave::InvalidRequest, r.status );
   EXPECT_TRUE( s.sent.isEmpty() );

   m            = modelRequest();
   m.requestKey = "not a guid";
   r            = US_ModelSave::save( &s.db, m );
   EXPECT_EQ( US_ModelSave::InvalidRequest, r.status );
   EXPECT_TRUE( s.sent.isEmpty() );

   s.failing << "save_noise";
   r = US_ModelSave::save( &s.db, noiseRequest() );
   EXPECT_EQ( US_ModelSave::DbFailed, r.status );
   EXPECT_EQ( QString( "DB_ERROR" ), r.outcome );
   EXPECT_EQ( QString( "database said no" ), r.error );

   Script none;
   none.rows["save_model"] = {};
   r                       = US_ModelSave::save( &none.db, modelRequest() );
   EXPECT_EQ( US_ModelSave::DbFailed, r.status );
   EXPECT_EQ( QString( "NO_RESULT" ), r.outcome );
}

TEST( ModelSaveRevision, ReadsTheRevisionOfAModelAndOfANoiseFileFromTheirProcedures )
{
   Script s;
   s.rows["get_model_revision"] = { { "OK", 555 } };
   s.rows["get_noise_revision"] = { { "OK", 556 } };
   qulonglong revision          = 0;
   EXPECT_EQ( US_ModelSave::Saved, US_ModelSave::readRevision( &s.db, US_ModelSave::Model, 42, revision ) );
   EXPECT_EQ( 555ULL, revision );
   EXPECT_EQ( QStringList( { "get_model_revision", "42" } ), s.call( "get_model_revision" ) );
   EXPECT_EQ( US_ModelSave::Saved, US_ModelSave::readRevision( &s.db, US_ModelSave::Noise, 7, revision ) );
   EXPECT_EQ( 556ULL, revision );
   EXPECT_EQ( QStringList( { "get_noise_revision", "7" } ), s.call( "get_noise_revision" ) );
}

TEST( ModelSaveRevision, ARefusedOrFailedReadIsReportedAndKeepsTheValue )
{
   QString    error;
   qulonglong revision = 12;
   for ( const auto& c : QList<QPair<QString, US_ModelSave::Status>>{ { "NOT_FOUND", US_ModelSave::NotFound },
                                                                      { "NOT_PERMITTED", US_ModelSave::NotPermitted },
                                                                      { "SOMETHING", US_ModelSave::DbFailed } } )
   {
      Script s;
      s.rows["get_model_revision"] = { { c.first, QVariant() } };
      EXPECT_EQ( c.second, US_ModelSave::readRevision( &s.db, US_ModelSave::Model, 1, revision, &error ) ) << c.first.toStdString();
      EXPECT_FALSE( error.isEmpty() );
   }
   Script failing;
   failing.failing << "get_model_revision";
   EXPECT_EQ( US_ModelSave::DbFailed, US_ModelSave::readRevision( &failing.db, US_ModelSave::Model, 1, revision, &error ) );
   Script none;
   none.rows["get_noise_revision"] = {};
   EXPECT_EQ( US_ModelSave::DbFailed, US_ModelSave::readRevision( &none.db, US_ModelSave::Noise, 1, revision, &error ) );
   EXPECT_EQ( 12ULL, revision );
}

TEST( ModelSaveReport, TheLegacyStatusAndTheReasonFollowTheOutcome )
{
   using S           = US_ModelSave;
   const auto result = []( S::Status status, const QString& error = QString() )
   {
      S::Result r;
      r.status = status;
      r.error  = error;
      return r;
   };
   EXPECT_EQ( IUS_DB2::OK, S::legacyStatus( result( S::Saved ) ) );
   EXPECT_EQ( IUS_DB2::OK, S::legacyStatus( result( S::Replayed ) ) );
   EXPECT_EQ( IUS_DB2::NOTPERMITTED, S::legacyStatus( result( S::NotPermitted ) ) );
   EXPECT_EQ( IUS_DB2::NO_MODEL, S::legacyStatus( result( S::NotFound ) ) );
   EXPECT_EQ( IUS_DB2::INSERTDUP, S::legacyStatus( result( S::DuplicateGuid ) ) );
   EXPECT_EQ( IUS_DB2::DBERROR, S::legacyStatus( result( S::StaleRevision ) ) );
   EXPECT_EQ( IUS_DB2::DBERROR, S::legacyStatus( result( S::DbFailed ) ) );

   EXPECT_TRUE( S::reasonFor( S::Model, result( S::Saved ) ).isEmpty() );
   EXPECT_TRUE( S::reasonFor( S::Model, result( S::StaleRevision ) ).contains( "changed" ) );
   EXPECT_TRUE( S::reasonFor( S::Noise, result( S::StaleRevision ) ).contains( "noise file" ) );
   EXPECT_TRUE( S::reasonFor( S::Model, result( S::NotPermitted ) ).contains( "not permitted" ) );
   EXPECT_EQ( QString( "boom" ), S::reasonFor( S::Model, result( S::DbFailed, "boom" ) ) );
}
