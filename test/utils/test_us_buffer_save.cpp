//! \file test_us_buffer_save.cpp
// The atomic buffer save: validation, request bytes, outcome mapping and the call.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_buffer_calc.h"
#include "us_buffer_save.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <cmath>
#include <functional>

using ::testing::_;
using ::testing::Matcher;
using ::testing::Return;
using ::testing::StrictMock;

namespace
{
const QString      kGuid = "aaaaaaaa-1111-2222-3333-444444444444";

US_BufferComponent comp( const QString& id, const QString& unit = "mM", const QString& range = "0-1000 mM" )
{
   US_BufferComponent c;
   c.componentID   = id;
   c.name          = "component " + id;
   c.unit          = unit;
   c.range         = range;
   c.dens_coeff[1] = 0.002 * id.toInt();
   c.visc_coeff[1] = 0.001 * id.toInt();
   return c;
}

void addComponent( US_Buffer& b, const QString& id, double conc, const QString& range = "0-1000 mM" )
{
   b.component << comp( id, "mM", range );
   b.componentIDs << id;
   b.concentration << conc;
}

// Density and viscosity as the save computes them from the recipe
void settle( US_Buffer& b )
{
   b.density   = US_BufferCalc::density( b.component, b.concentration );
   b.viscosity = US_BufferCalc::viscosity( b.component, b.concentration );
}

US_Buffer recipe()
{
   US_Buffer b;
   b.GUID            = kGuid;
   b.description     = "Tris and salt";
   b.compressibility = 4.5e-6;
   b.pH              = 7.4;
   b.density         = 1.005;
   b.viscosity       = 1.02;
   b.manual          = false;
   addComponent( b, "1", 20.0 );
   addComponent( b, "2", 0.5 );
   settle( b );
   return b;
}

US_Buffer manualBuffer()
{
   US_Buffer b;
   b.GUID        = kGuid;
   b.description = "Hand made";
   b.density     = 1.234567;
   b.viscosity   = 0.98765;
   b.manual      = true;
   return b;
}

US_BufferSave::Request create( const US_Buffer& b = recipe() )
{
   US_BufferSave::Request r;
   r.buffer    = b;
   r.ownerID   = 7;
   r.isPrivate = true;
   return r;
}

US_BufferSave::Request edit( const US_Buffer& stored, const US_Buffer& now, bool storedPrivate = true, bool isPrivate = true )
{
   static US_Buffer keep;
   keep = stored;
   US_BufferSave::Request r;
   r.buffer           = now;
   r.ownerID          = 7;
   r.isPrivate        = isPrivate;
   r.stored           = &keep;
   r.storedPrivate    = storedPrivate;
   r.expectedRevision = 41;
   return r;
}

QJsonObject build( const US_BufferSave::Request& r, bool* changed = nullptr )
{
   bool          c = false;
   QString       error;
   const QString json = US_BufferSave::buildPayload( r, c, error );
   EXPECT_TRUE( error.isEmpty() ) << error.toStdString();
   if ( changed != nullptr )
   {
      *changed = c;
   }
   return QJsonDocument::fromJson( json.toUtf8() ).object();
}

QJsonObject parse( const QString& json )
{
   return QJsonDocument::fromJson( json.toUtf8() ).object();
}

bool refused( const US_BufferSave::Request& r )
{
   return !US_BufferSave::validate( r ).isEmpty();
}

Matcher<const QStringList&> anyArgs()
{
   return Matcher<const QStringList&>( _ );
}
} // namespace

TEST( UsBufferSaveOutcome, EveryDatabaseOutcomeMapsToAStatus )
{
   using S = US_BufferSave;
   EXPECT_EQ( S::Saved, S::statusFromOutcome( "SAVED" ) );
   EXPECT_EQ( S::Replayed, S::statusFromOutcome( "REPLAYED" ) );
   EXPECT_EQ( S::TransactionOpen, S::statusFromOutcome( "TRANSACTION_ACTIVE" ) );
   EXPECT_EQ( S::TransactionRequired, S::statusFromOutcome( "TRANSACTION_REQUIRED" ) );
   EXPECT_EQ( S::NotPermitted, S::statusFromOutcome( "NOT_PERMITTED" ) );
   EXPECT_EQ( S::Unsupported, S::statusFromOutcome( "INCOMPATIBLE_CONTRACT" ) );
   EXPECT_EQ( S::InvalidRequest, S::statusFromOutcome( "INVALID_PAYLOAD" ) );
   EXPECT_EQ( S::NotFound, S::statusFromOutcome( "NOT_FOUND" ) );
   EXPECT_EQ( S::DuplicateGuid, S::statusFromOutcome( "DUPLICATE_GUID" ) );
   EXPECT_EQ( S::StaleRevision, S::statusFromOutcome( "STALE_REVISION" ) );
   EXPECT_EQ( S::KeyConflict, S::statusFromOutcome( "KEY_CONFLICT" ) );
   EXPECT_EQ( S::ComponentNotFound, S::statusFromOutcome( "COMPONENT_NOT_FOUND" ) );
   EXPECT_EQ( S::DbFailed, S::statusFromOutcome( "WRITE_FAILED" ) );
   EXPECT_EQ( S::TransactionLost, S::statusFromOutcome( "TRANSACTION_LOST" ) );
   EXPECT_EQ( S::DbFailed, S::statusFromOutcome( "SOMETHING_NEW" ) );
   EXPECT_EQ( S::DbFailed, S::statusFromOutcome( "" ) );
}

TEST( UsBufferSaveValidate, ARecipeAndAManualBufferPass )
{
   EXPECT_TRUE( US_BufferSave::validate( create() ).isEmpty() );
   EXPECT_TRUE( US_BufferSave::validate( create( manualBuffer() ) ).isEmpty() );
}

TEST( UsBufferSaveValidate, TheBufferFieldsFollowTheNewBufferPanel )
{
   const auto bad = []( const std::function<void( US_Buffer& )>& change )
   {
      US_Buffer b = recipe();
      change( b );
      return refused( create( b ) );
   };
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.GUID = "not-a-guid"; } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.GUID.clear(); } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.description = "   "; } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.description.clear(); } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.description = "Tris  [M]"; } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.pH = std::nan( "" ); } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.compressibility = INFINITY; } ) );
   // A recipe's density and viscosity are computed, so only a manual buffer's are checked
   EXPECT_FALSE( bad( []( US_Buffer& b ) { b.density = std::nan( "" ); } ) );
   EXPECT_TRUE( bad(
      []( US_Buffer& b )
      {
         b.manual = true;
         b.component.clear();
         b.componentIDs.clear();
         b.concentration.clear();
         b.density = std::nan( "" );
      } ) );
   EXPECT_TRUE( bad(
      []( US_Buffer& b )
      {
         b.manual = true;
         b.component.clear();
         b.componentIDs.clear();
         b.concentration.clear();
         b.viscosity = INFINITY;
      } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.compressibility = 1e39; } ) );
   // The panel puts no bound on pH or on the size of a computed density
   EXPECT_FALSE( bad( []( US_Buffer& b ) { b.pH = 14.5; } ) );
   EXPECT_FALSE( bad( []( US_Buffer& b ) { b.pH = -2.5; } ) );
   EXPECT_FALSE( bad( []( US_Buffer& b ) { b.density = -1.0; } ) );
   EXPECT_FALSE( bad( []( US_Buffer& b ) { b.description = QString( 20000, 'x' ); } ) );
}

TEST( UsBufferSaveValidate, TheOwnerIsAPersonID )
{
   US_BufferSave::Request r = create();
   r.ownerID                = 0;
   EXPECT_TRUE( refused( r ) );
   r.ownerID = -3;
   EXPECT_TRUE( refused( r ) );
}

TEST( UsBufferSaveValidate, ComponentsFollowTheNewBufferPanel )
{
   const auto bad = []( const std::function<void( US_Buffer& )>& change )
   {
      US_Buffer b = recipe();
      change( b );
      return refused( create( b ) );
   };
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.concentration.removeLast(); } ) );
   EXPECT_TRUE( bad(
      []( US_Buffer& b )
      {
         b.component.clear();
         b.componentIDs.clear();
         b.concentration.clear();
      } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.component[1].componentID = "1"; } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.component[0].componentID = "x"; } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.component[0].componentID = "0"; } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.concentration[0] = 0.0; } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.concentration[0] = -1.0; } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.concentration[0] = std::nan( "" ); } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.concentration[0] = 1000.5; } ) );
   EXPECT_FALSE( bad( []( US_Buffer& b ) { b.concentration[0] = 1000.0; } ) );
}

TEST( UsBufferSaveValidate, AManualBufferHasNoComponentsAndPositiveProperties )
{
   US_Buffer withComponent = manualBuffer();
   addComponent( withComponent, "1", 5.0 );
   EXPECT_TRUE( refused( create( withComponent ) ) );

   const auto bad = []( const std::function<void( US_Buffer& )>& change )
   {
      US_Buffer b = manualBuffer();
      change( b );
      return refused( create( b ) );
   };
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.density = 0.0; } ) );
   EXPECT_TRUE( bad( []( US_Buffer& b ) { b.viscosity = -1.0; } ) );
}

TEST( UsBufferSaveValidate, AnEditChecksOnlyTheConcentrationsItChanges )
{
   US_Buffer stored        = recipe();
   stored.concentration[0] = 5000.0; // stored outside the range, as an older buffer may be
   US_Buffer now           = stored;
   now.description         = "renamed";
   EXPECT_TRUE( US_BufferSave::validate( edit( stored, now ) ).isEmpty() );

   US_Buffer moved        = stored;
   moved.concentration[0] = 6000.0;
   EXPECT_TRUE( refused( edit( stored, moved ) ) );

   US_Buffer added = stored;
   addComponent( added, "3", 2000.0 );
   EXPECT_TRUE( refused( edit( stored, added ) ) );
}

TEST( UsBufferSaveValidate, AnEditNeedsTheSameGuidAndKeepsTheRules )
{
   US_Buffer now = recipe();
   now.GUID      = "bbbbbbbb-1111-2222-3333-444444444444";
   EXPECT_TRUE( refused( edit( recipe(), now ) ) );

   US_Buffer empty   = recipe();
   empty.description = "";
   EXPECT_TRUE( refused( edit( recipe(), empty ) ) );

   US_Buffer none = recipe();
   none.component.clear();
   none.componentIDs.clear();
   none.concentration.clear();
   EXPECT_TRUE( refused( edit( recipe(), none ) ) );
}

TEST( UsBufferSavePayload, ACreateCarriesEveryFieldAndComponentInTheLegacyPrecision )
{
   bool              changed = false;
   const QJsonObject p       = build( create(), &changed );

   EXPECT_TRUE( changed );
   EXPECT_EQ( p.keys(), ( QStringList{ "buffer_guid", "components", "fields", "intent", "owner_id" } ) );
   EXPECT_EQ( "create", p["intent"].toString().toStdString() );
   EXPECT_EQ( kGuid, p["buffer_guid"].toString() );
   EXPECT_EQ( 7, p["owner_id"].toInt() );
   EXPECT_TRUE( p["owner_id"].isDouble() );

   const QJsonObject f = p["fields"].toObject();
   EXPECT_EQ( f.keys(), ( QStringList{ "compressibility", "density", "description", "manual", "ph", "private", "viscosity" } ) );
   EXPECT_EQ( "Tris and salt", f["description"].toString().toStdString() );
   EXPECT_EQ( "4.5000e-06", f["compressibility"].toString().toStdString() );
   EXPECT_EQ( "7.4000", f["ph"].toString().toStdString() );
   EXPECT_EQ( QString::number( recipe().density, 'f', 6 ).toStdString(), f["density"].toString().toStdString() );
   EXPECT_EQ( QString::number( recipe().viscosity, 'f', 5 ).toStdString(), f["viscosity"].toString().toStdString() );
   EXPECT_TRUE( f["compressibility"].isString() );
   EXPECT_EQ( 0, f["manual"].toInt() );
   EXPECT_EQ( 1, f["private"].toInt() );

   const QJsonObject c = p["components"].toObject();
   EXPECT_EQ( c.keys(), ( QStringList{ "upsert" } ) );
   const QJsonArray up = c["upsert"].toArray();
   ASSERT_EQ( 2, up.size() );
   EXPECT_EQ( 1, up[0].toObject()["component_id"].toInt() );
   EXPECT_EQ( "20.00000", up[0].toObject()["concentration"].toString().toStdString() );
   EXPECT_EQ( 2, up[1].toObject()["component_id"].toInt() );
   EXPECT_EQ( "0.50000", up[1].toObject()["concentration"].toString().toStdString() );
}

TEST( UsBufferSavePayload, TheExactBytesOfACreate )
{
   US_BufferSave::Request r = create( manualBuffer() );
   r.isPrivate              = false;
   bool          changed    = false;
   QString       error;
   const QString json = US_BufferSave::buildPayload( r, changed, error );
   EXPECT_EQ( QString( "{\"buffer_guid\":\"" + kGuid +
                       "\",\"components\":{},\"fields\":{\"compressibility\":\"0.0000e+00\","
                       "\"density\":\"1.234567\",\"description\":\"Hand made\",\"manual\":1,\"ph\":\"7.0000\","
                       "\"private\":0,\"viscosity\":\"0.98765\"},\"intent\":\"create\",\"owner_id\":7}" )
                 .toStdString(),
              json.toStdString() );
}

TEST( UsBufferSavePayload, NonAsciiTextIsEscapedSoTheConnectionCharsetCannotChangeIt )
{
   US_Buffer b           = recipe();
   b.description         = QString::fromUtf8( "Tris \xc2\xb5M" );
   bool          changed = false;
   QString       error;
   const QString json = US_BufferSave::buildPayload( create( b ), changed, error );
   EXPECT_TRUE( json.contains( "Tris \\u00b5M" ) ) << json.toStdString();
   for ( const QChar ch : json )
   {
      EXPECT_LT( ch.unicode(), 0x80 );
   }
   EXPECT_EQ( b.description, parse( json )["fields"].toObject()["description"].toString() );
}

TEST( UsBufferSavePayload, AnEditCarriesOnlyTheDifference )
{
   const US_Buffer stored = recipe();
   US_Buffer       now    = recipe();
   now.description        = "Tris and more salt";
   now.pH                 = 8.0;
   now.concentration[0]   = 25.0;
   addComponent( now, "3", 1.5 );
   now.component.removeAt( 1 );
   now.componentIDs.removeAt( 1 );
   now.concentration.removeAt( 1 );

   bool              changed = false;
   const QJsonObject p       = build( edit( stored, now, true, false ), &changed );
   EXPECT_TRUE( changed );
   EXPECT_EQ( "edit", p["intent"].toString().toStdString() );
   EXPECT_EQ( 7, p["owner_id"].toInt() );

   const QJsonObject f = p["fields"].toObject();
   EXPECT_EQ( f.keys(), ( QStringList{ "density", "description", "ph", "private", "viscosity" } ) );
   US_Buffer settled = now;
   settle( settled );
   EXPECT_EQ( QString::number( settled.density, 'f', 6 ).toStdString(), f["density"].toString().toStdString() );
   EXPECT_EQ( "8.0000", f["ph"].toString().toStdString() );
   EXPECT_EQ( 0, f["private"].toInt() );

   const QJsonObject c  = p["components"].toObject();
   const QJsonArray  up = c["upsert"].toArray();
   ASSERT_EQ( 2, up.size() );
   EXPECT_EQ( 1, up[0].toObject()["component_id"].toInt() );
   EXPECT_EQ( "25.00000", up[0].toObject()["concentration"].toString().toStdString() );
   EXPECT_EQ( 3, up[1].toObject()["component_id"].toInt() );
   const QJsonArray rm = c["remove"].toArray();
   ASSERT_EQ( 1, rm.size() );
   EXPECT_EQ( 2, rm[0].toInt() );
}

TEST( UsBufferSavePayload, AnEditThatChangesNothingIsNotSent )
{
   bool    changed = true;
   QString error;
   EXPECT_TRUE( US_BufferSave::buildPayload( edit( recipe(), recipe() ), changed, error ).isEmpty() );
   EXPECT_FALSE( changed );
   EXPECT_TRUE( error.isEmpty() );
}

TEST( UsBufferSavePayload, ValuesTheStoredColumnHoldsAreNotSentAgain )
{
   // A FLOAT column keeps single precision: the stored value read back is not the double that was typed
   US_Buffer stored = recipe();
   stored.pH        = static_cast<double>( static_cast<float>( 7.4 ) );
   stored.density   = static_cast<double>( static_cast<float>( stored.density ) );
   bool    changed  = true;
   QString error;
   US_BufferSave::buildPayload( edit( stored, recipe() ), changed, error );
   EXPECT_FALSE( changed );
}

TEST( UsBufferSavePayload, ChangingToManualSendsTheFlagAndRemovesTheComponents )
{
   const QJsonObject p = build( edit( recipe(),
                                      []
                                      {
                                         US_Buffer b   = manualBuffer();
                                         b.description = recipe().description;
                                         return b;
                                      }() ) );
   EXPECT_EQ( 1, p["fields"].toObject()["manual"].toInt() );
   EXPECT_EQ( 2, p["components"].toObject()["remove"].toArray().size() );
   EXPECT_FALSE( p["components"].toObject().contains( "upsert" ) );
}

TEST( UsBufferSavePayload, AnUnsendableNumberIsReported )
{
   US_Buffer b     = manualBuffer();
   b.density       = 1e36; // text longer than the 40 characters the database takes
   bool    changed = true;
   QString error;
   EXPECT_TRUE( US_BufferSave::buildPayload( create( b ), changed, error ).isEmpty() );
   EXPECT_FALSE( error.isEmpty() );
}

TEST( UsBufferSaveCall, ACreateSendsSqlNullForTheRevisionAndReadsTheRow )
{
   StrictMock<US_DB2_Mock> db;

   QStringList             sent;
   EXPECT_CALL( db, resultQuery( anyArgs() ) ).WillOnce( [&]( const QStringList& a ) { sent = a; } );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "SAVED" ) ) );
   EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "12" ) ) );
   EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( kGuid ) ) );
   EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( "455" ) ) );

   const US_BufferSave::Result r = US_BufferSave::save( &db, create() );

   ASSERT_EQ( 5, sent.size() );
   EXPECT_EQ( "save_buffer", sent[0].toStdString() );
   EXPECT_EQ( "1", sent[1].toStdString() );
   EXPECT_FALSE( QUuid( sent[2] ).isNull() );
   EXPECT_TRUE( IUS_DB2::isNullArgument( sent[3] ) );
   EXPECT_EQ( "create", parse( sent[4] )["intent"].toString().toStdString() );
   EXPECT_EQ( US_BufferSave::Saved, r.status );
   EXPECT_TRUE( r.stored() );
   EXPECT_EQ( 12, r.bufferID );
   EXPECT_EQ( kGuid, r.bufferGUID );
   EXPECT_EQ( 455u, r.revision );
}

TEST( UsBufferSaveCall, ARetryKeepsTheCallersKey )
{
   StrictMock<US_DB2_Mock> db;
   const QString           key = "bbbbbbbb-1111-2222-3333-444444444444";

   QStringList             sent;
   EXPECT_CALL( db, resultQuery( anyArgs() ) ).WillOnce( [&]( const QStringList& a ) { sent = a; } );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "REPLAYED" ) ) );
   EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "12" ) ) );
   EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( kGuid ) ) );
   EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( "455" ) ) );

   US_BufferSave::Request r        = create();
   r.requestKey                    = key;
   const US_BufferSave::Result res = US_BufferSave::save( &db, r );

   EXPECT_EQ( key, sent[2] );
   EXPECT_EQ( US_BufferSave::Replayed, res.status );
   EXPECT_TRUE( res.stored() );
}

TEST( UsBufferSaveCall, AnEditSendsTheExpectedRevisionAndReportsStale )
{
   StrictMock<US_DB2_Mock> db;
   US_Buffer               now = recipe();
   now.pH                      = 8.0;

   QStringList sent;
   EXPECT_CALL( db, resultQuery( anyArgs() ) ).WillOnce( [&]( const QStringList& x ) { sent = x; } );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "STALE_REVISION" ) ) );

   const US_BufferSave::Result r = US_BufferSave::save( &db, edit( recipe(), now ) );

   EXPECT_EQ( "41", sent[3].toStdString() );
   EXPECT_EQ( US_BufferSave::StaleRevision, r.status );
   EXPECT_EQ( "STALE_REVISION", r.outcome.toStdString() );
   EXPECT_FALSE( r.stored() );
   EXPECT_EQ( 0, r.bufferID );
   EXPECT_EQ( 0u, r.revision );
}

TEST( UsBufferSaveCall, EachRefusalOutcomeIsReportedAsItsStatus )
{
   const QList<QPair<QString, US_BufferSave::Status>> cases = { { "NOT_PERMITTED", US_BufferSave::NotPermitted },
                                                                { "INVALID_PAYLOAD", US_BufferSave::InvalidRequest },
                                                                { "NOT_FOUND", US_BufferSave::NotFound },
                                                                { "DUPLICATE_GUID", US_BufferSave::DuplicateGuid },
                                                                { "KEY_CONFLICT", US_BufferSave::KeyConflict },
                                                                { "COMPONENT_NOT_FOUND", US_BufferSave::ComponentNotFound },
                                                                { "INCOMPATIBLE_CONTRACT", US_BufferSave::Unsupported },
                                                                { "TRANSACTION_ACTIVE", US_BufferSave::TransactionOpen },
                                                                { "WRITE_FAILED", US_BufferSave::DbFailed } };
   for ( const auto& c : cases )
   {
      StrictMock<US_DB2_Mock> db;
      EXPECT_CALL( db, resultQuery( anyArgs() ) );
      EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( c.first ) ) );
      const US_BufferSave::Result r = US_BufferSave::save( &db, create() );
      EXPECT_EQ( c.second, r.status ) << c.first.toStdString();
      EXPECT_FALSE( r.stored() ) << c.first.toStdString();
   }
}

TEST( UsBufferSaveCall, AnUnchangedEditIsNotSubmitted )
{
   StrictMock<US_DB2_Mock> db;
   const auto              r = US_BufferSave::save( &db, edit( recipe(), recipe() ) );
   EXPECT_EQ( US_BufferSave::Unchanged, r.status );
   EXPECT_FALSE( r.stored() );
}

TEST( UsBufferSaveCall, AnInvalidRequestIsNotSubmitted )
{
   StrictMock<US_DB2_Mock> db;
   US_Buffer               b = recipe();
   b.description             = "";
   const auto r              = US_BufferSave::save( &db, create( b ) );
   EXPECT_EQ( US_BufferSave::InvalidRequest, r.status );
   EXPECT_FALSE( r.error.isEmpty() );
}

TEST( UsBufferSaveCall, AStatementFailureIsReportedWithoutReadingARow )
{
   StrictMock<US_DB2_Mock> db;
   EXPECT_CALL( db, resultQuery( anyArgs() ) );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::DBERROR ) );
   EXPECT_CALL( db, lastError() ).WillRepeatedly( Return( QString( "gone" ) ) );

   const auto r = US_BufferSave::save( &db, create() );
   EXPECT_EQ( US_BufferSave::DbFailed, r.status );
   EXPECT_EQ( "gone", r.error.toStdString() );
}

TEST( UsBufferSaveCall, AMissingRowIsReported )
{
   StrictMock<US_DB2_Mock> db;
   EXPECT_CALL( db, resultQuery( anyArgs() ) );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( false ) );
   EXPECT_EQ( US_BufferSave::DbFailed, US_BufferSave::save( &db, create() ).status );
}

TEST( UsBufferSaveRevision, ReadsTheRevisionOfTheBuffer )
{
   StrictMock<US_DB2_Mock> db;
   QStringList             sent;
   EXPECT_CALL( db, resultQuery( anyArgs() ) ).WillOnce( [&]( const QStringList& a ) { sent = a; } );
   EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "OK" ) ) );
   EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "77" ) ) );

   qulonglong revision = 0;
   EXPECT_EQ( US_BufferSave::Saved, US_BufferSave::readRevision( &db, 12, revision ) );
   EXPECT_EQ( 77u, revision );
   EXPECT_EQ( ( QStringList{ "get_buffer_revision", "12" } ), sent );
}

TEST( UsBufferSaveRevision, RefusalsAndFailuresLeaveTheRevisionAlone )
{
   const QList<QPair<QString, US_BufferSave::Status>> cases = { { "NOT_FOUND", US_BufferSave::NotFound },
                                                                { "NOT_PERMITTED", US_BufferSave::NotPermitted },
                                                                { "OTHER", US_BufferSave::DbFailed } };
   for ( const auto& c : cases )
   {
      StrictMock<US_DB2_Mock> db;
      EXPECT_CALL( db, resultQuery( anyArgs() ) );
      EXPECT_CALL( db, lastErrno() ).WillRepeatedly( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
      EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( c.first ) ) );
      qulonglong revision = 9;
      QString    error;
      EXPECT_EQ( c.second, US_BufferSave::readRevision( &db, 12, revision, &error ) ) << c.first.toStdString();
      EXPECT_EQ( 9u, revision );
      EXPECT_FALSE( error.isEmpty() );
   }

   StrictMock<US_DB2_Mock> failed;
   EXPECT_CALL( failed, resultQuery( anyArgs() ) );
   EXPECT_CALL( failed, lastErrno() ).WillRepeatedly( Return( IUS_DB2::DBERROR ) );
   EXPECT_CALL( failed, lastError() ).WillRepeatedly( Return( QString( "gone" ) ) );
   qulonglong revision = 9;
   EXPECT_EQ( US_BufferSave::DbFailed, US_BufferSave::readRevision( &failed, 12, revision ) );
}

TEST( UsBufferSavePayload, ADensityAndViscosityGivenForARecipeAreReplacedByTheComputedOnes )
{
   US_Buffer b         = recipe();
   b.density           = 9.0;
   b.viscosity         = 8.0;
   const QJsonObject f = build( create( b ) )["fields"].toObject();
   EXPECT_EQ( QString::number( recipe().density, 'f', 6 ).toStdString(), f["density"].toString().toStdString() );
   EXPECT_EQ( QString::number( recipe().viscosity, 'f', 5 ).toStdString(), f["viscosity"].toString().toStdString() );
   EXPECT_NE( "9.000000", f["density"].toString().toStdString() );
}

TEST( UsBufferSavePayload, AChangedComponentListSendsTheRecomputedProperties )
{
   US_Buffer now             = recipe();
   now.concentration[0]      = 40.0;
   const QJsonObject f       = build( edit( recipe(), now ) )["fields"].toObject();
   US_Buffer         settled = now;
   settle( settled );
   EXPECT_EQ( QString::number( settled.density, 'f', 6 ).toStdString(), f["density"].toString().toStdString() );
}

TEST( UsBufferSavePayload, AManualBufferKeepsTheSuppliedProperties )
{
   const QJsonObject f = build( create( manualBuffer() ) )["fields"].toObject();
   EXPECT_EQ( "1.234567", f["density"].toString().toStdString() );
   EXPECT_EQ( "0.98765", f["viscosity"].toString().toStdString() );
}
