//! \file test_us_buffer_create.cpp
#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_buffer_calc.h"
#include "us_buffer_create.h"
#include "us_settings.h"
#include <QDir>
#include <cmath>
#include <functional>

using ::testing::_;
using ::testing::Eq;
using ::testing::InSequence;
using ::testing::Matcher;
using ::testing::Return;
using ::testing::SetArgReferee;
using ::testing::StrictMock;

namespace
{
const QString kGuid = "0b0f0e0d-1234-4321-a1b2-c3d4e5f60718";

Matcher<const QStringList&> args( const QStringList& expected )
{
   return Matcher<const QStringList&>( Eq( expected ) );
}

// Values of sodium chloride (70) and Tris (92) from etc/bufferComponents.xml.
const QString kNaClDens = "0.99823 0.00000 4.14712 -1.23975 1.15528 -5.21415";
const QString kNaClVisc = "1.00193 -5.05987 9.63862 0.00000 31.65830 0.00000";
const QString kTrisDens = "0.99823 0.00000 2.84717 1.31068 -3.93586 38.96285";
const QString kTrisVisc = "0.99846 0.00000 32.16556 59.46483 344.51401 0.00000";

US_BufferComponent component( const QString& id, const QString& dens, const QString& visc, const QString& range )
{
   US_BufferComponent c;
   c.componentID = id;
   c.unit        = "mM";
   c.range       = range;
   const QStringList d = dens.split( ' ' );
   const QStringList v = visc.split( ' ' );
   for ( int i = 0; i < 6; i++ )
   {
      c.dens_coeff[ i ] = d[ i ].toDouble();
      c.visc_coeff[ i ] = v[ i ].toDouble();
   }
   return c;
}

US_BufferComponent nacl()
{
   return component( "70", kNaClDens, kNaClVisc, "0-5.326 M" );
}
US_BufferComponent tris()
{
   return component( "92", kTrisDens, kTrisVisc, "0-3.657 M" );
}

US_BufferCreate::Request recipe()
{
   US_BufferCreate::Request r;
   r.guid           = kGuid;
   r.description    = "Tris and salt";
   r.compressibility = 4.6e-10;
   r.pH             = 7.4;
   r.componentIDs   = { "92", "70" };
   r.concentrations = { 20.0, 150.0 };
   r.actorID        = 23;
   r.ownerID        = 23;
   return r;
}

class BufferCreate : public QtTestBase
{
   protected:
      StrictMock<US_DB2_Mock> db;

      static QString bufferPath()
      {
         return US_Settings::dataDir() + "/buffers";
      }

      void expectComponent( const QString& id, const QString& dens, const QString& visc, const QString& range )
      {
         EXPECT_CALL( db, query( args( { "get_buffer_component_info", id } ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
         EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
         EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( "mM" ) ) );
         EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant( "name" ) ) );
         EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant( visc ) ) );
         EXPECT_CALL( db, value( 3 ) ).WillOnce( Return( QVariant( dens ) ) );
         EXPECT_CALL( db, value( 4 ) ).WillOnce( Return( QVariant( range ) ) );
         EXPECT_CALL( db, value( 5 ) ).WillOnce( Return( QVariant( "0" ) ) );
      }

      void expectComponents()
      {
         expectComponent( "92", kTrisDens, kTrisVisc, "0-3.657 M" );
         expectComponent( "70", kNaClDens, kNaClVisc, "0-5.326 M" );
      }

      void expectUnusedGuid()
      {
         EXPECT_CALL( db, query( args( { "get_bufferID", kGuid } ) ) );
         EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
      }

      void expectBegin()
      {
         EXPECT_CALL( db, transactionActive() ).WillOnce( Return( false ) );
         EXPECT_CALL( db, beginTransaction( _ ) ).WillOnce( Return( true ) );
      }
};
} // namespace

TEST( BufferCreateAuthority, OnlyTheSignedInPersonOwnsAPrivateNewBuffer )
{
   EXPECT_TRUE( US_BufferCreate::checkAuthority( 23, 23, true ).isEmpty() );
   EXPECT_FALSE( US_BufferCreate::checkAuthority( 23, 24, true ).isEmpty() );
   EXPECT_FALSE( US_BufferCreate::checkAuthority( 23, 23, false ).isEmpty() );
   EXPECT_FALSE( US_BufferCreate::checkAuthority( 0, 0, true ).isEmpty() );
   EXPECT_FALSE( US_BufferCreate::checkAuthority( -1, -1, true ).isEmpty() );
}

TEST_F( BufferCreate, PrepareComputesPropertiesFromTheRecipe )
{
   US_Buffer buffer;
   auto      result = US_BufferCreate::prepare( recipe(), { tris(), nacl() }, buffer );
   ASSERT_EQ( US_BufferCreate::Created, result.status );
   EXPECT_NEAR( 1.0050101280218824, result.density, 1e-12 );
   EXPECT_NEAR( 1.0209870787694528, result.viscosity, 1e-12 );
   EXPECT_EQ( buffer.density, result.density );
   EXPECT_EQ( ( QStringList{ "92", "70" } ), buffer.componentIDs );
   EXPECT_EQ( QString( "92" ), buffer.component[ 0 ].componentID );
}

TEST_F( BufferCreate, PrepareIgnoresDensityAndViscosityGivenForARecipe )
{
   auto r      = recipe();
   r.density   = 9.0;
   r.viscosity = 9.0;
   US_Buffer buffer;
   auto      result = US_BufferCreate::prepare( r, { tris(), nacl() }, buffer );
   ASSERT_EQ( US_BufferCreate::Created, result.status );
   EXPECT_NEAR( 1.0050101280218824, buffer.density, 1e-12 );
}

TEST_F( BufferCreate, PrepareKeepsManualValues )
{
   US_BufferCreate::Request r = recipe();
   r.manual                   = true;
   r.componentIDs.clear();
   r.concentrations.clear();
   r.density   = 1.05;
   r.viscosity = 1.25;
   US_Buffer buffer;
   auto      result = US_BufferCreate::prepare( r, {}, buffer );
   ASSERT_EQ( US_BufferCreate::Created, result.status );
   EXPECT_EQ( 1.05, buffer.density );
   EXPECT_EQ( 1.25, buffer.viscosity );
   EXPECT_TRUE( buffer.manual );
}

TEST_F( BufferCreate, PrepareRefusesBadRequests )
{
   const auto status = [&]( const std::function<void( US_BufferCreate::Request& )>& change )
   {
      auto r = recipe();
      change( r );
      US_Buffer buffer;
      return US_BufferCreate::prepare( r, { tris(), nacl() }, buffer ).status;
   };
   EXPECT_EQ( US_BufferCreate::InvalidRequest, status( []( auto& r ) { r.guid = "not-a-guid"; } ) );
   EXPECT_EQ( US_BufferCreate::InvalidRequest, status( []( auto& r ) { r.guid.clear(); } ) );
   EXPECT_EQ( US_BufferCreate::InvalidRequest, status( []( auto& r ) { r.description = "  "; } ) );
   EXPECT_EQ( US_BufferCreate::InvalidRequest, status( []( auto& r ) { r.concentrations = { 20.0 }; } ) );
   EXPECT_EQ( US_BufferCreate::InvalidRequest, status( []( auto& r ) { r.concentrations = { 20.0, 5326.001 }; } ) );
   EXPECT_EQ( US_BufferCreate::InvalidRequest, status( []( auto& r ) { r.concentrations = { 0.0, 150.0 }; } ) );
   EXPECT_EQ( US_BufferCreate::InvalidRequest, status( []( auto& r ) { r.concentrations = { -1.0, 150.0 }; } ) );
   EXPECT_EQ( US_BufferCreate::InvalidRequest, status( []( auto& r ) { r.componentIDs = { "92", "92" }; } ) );
   EXPECT_EQ( US_BufferCreate::InvalidRequest, status( []( auto& r ) { r.pH = std::nan( "" ); } ) );
   EXPECT_EQ( US_BufferCreate::InvalidRequest, status( []( auto& r ) { r.manual = true; r.density = 1; r.viscosity = 1; } ) );
}

TEST_F( BufferCreate, PrepareRefusesAnEmptyRecipeAndBadManualValues )
{
   auto r = recipe();
   r.componentIDs.clear();
   r.concentrations.clear();
   US_Buffer buffer;
   EXPECT_EQ( US_BufferCreate::InvalidRequest, US_BufferCreate::prepare( r, {}, buffer ).status );
   r.manual = true;
   EXPECT_EQ( US_BufferCreate::InvalidRequest, US_BufferCreate::prepare( r, {}, buffer ).status );
   r.density   = 1.0;
   r.viscosity = -1.0;
   EXPECT_EQ( US_BufferCreate::InvalidRequest, US_BufferCreate::prepare( r, {}, buffer ).status );
}

TEST_F( BufferCreate, TheTopRangeEdgeIsAccepted )
{
   auto r           = recipe();
   r.concentrations = { 3657.0, 5326.0 };
   US_Buffer buffer;
   EXPECT_EQ( US_BufferCreate::Created, US_BufferCreate::prepare( r, { tris(), nacl() }, buffer ).status );
}

TEST_F( BufferCreate, RefusesAnotherOwnerBeforeTouchingTheDatabase )
{
   auto r    = recipe();
   r.ownerID = 24;
   EXPECT_EQ( US_BufferCreate::NotPermitted, US_BufferCreate::create( &db, r ).status );
   r         = recipe();
   r.isPrivate = false;
   EXPECT_EQ( US_BufferCreate::NotPermitted, US_BufferCreate::create( &db, r ).status );
}

TEST_F( BufferCreate, CreatesInOneTransactionAndWritesNoLocalFile )
{
   const QString dir = bufferPath();
   QDir( dir ).removeRecursively();
   {
      InSequence sequence;
      expectComponents();
      expectUnusedGuid();
      expectBegin();
      EXPECT_CALL( db, statusQuery( args( { "new_buffer", kGuid, "Tris and salt", "4.6000e-10", "7.4000", "1.005010",
                                            "1.02099", "0", "1", "23" } ) ) ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 55 ) );
      EXPECT_CALL( db, statusQuery( args( { "add_buffer_component", "55", "92", "20.00000" } ) ) )
         .WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, statusQuery( args( { "add_buffer_component", "55", "70", "150.00000" } ) ) )
         .WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
      EXPECT_CALL( db, commitTransaction( _ ) ).WillOnce( Return( true ) );
   }
   auto result = US_BufferCreate::create( &db, recipe() );
   ASSERT_EQ( US_BufferCreate::Created, result.status ) << result.error.toStdString();
   EXPECT_EQ( 55, result.bufferID );
   EXPECT_FALSE( QDir( dir ).exists() );
}

TEST_F( BufferCreate, RefusesAnExistingGuidWithoutAnyWrite )
{
   InSequence sequence;
   expectComponents();
   EXPECT_CALL( db, query( args( { "get_bufferID", kGuid } ) ) );
   EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
   EXPECT_EQ( US_BufferCreate::DuplicateGuid, US_BufferCreate::create( &db, recipe() ).status );
}

TEST_F( BufferCreate, ReportsAnUnreadableComponent )
{
   EXPECT_CALL( db, query( args( { "get_buffer_component_info", "92" } ) ) );
   EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
   EXPECT_EQ( US_BufferCreate::ComponentNotFound, US_BufferCreate::create( &db, recipe() ).status );
}

TEST_F( BufferCreate, RollsBackWhenAComponentWriteFails )
{
   InSequence sequence;
   expectComponents();
   expectUnusedGuid();
   expectBegin();
   EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) ).WillOnce( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, lastInsertID() ).WillOnce( Return( 55 ) );
   EXPECT_CALL( db, statusQuery( Matcher<const QStringList&>( _ ) ) ).WillOnce( Return( IUS_DB2::DBERROR ) );
   EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::DBERROR ) );
   EXPECT_CALL( db, rollbackTransaction( _ ) ).WillOnce( Return( true ) );
   auto result = US_BufferCreate::create( &db, recipe() );
   EXPECT_EQ( US_BufferCreate::DbFailed, result.status );
   EXPECT_EQ( 0, result.bufferID );
}
