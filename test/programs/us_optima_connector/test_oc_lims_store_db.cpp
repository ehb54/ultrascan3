//! \file test_oc_lims_store_db.cpp
// LimsStore against a LIMS instance database loaded with us3_sql, as the connector's login and
// service person. Skipped unless US3_TEST_OPTIMA_DB_* name one.
//
//   US3_TEST_OPTIMA_DB_HOST              host or host:port
//   US3_TEST_OPTIMA_DB_NAME              the instance database
//   US3_TEST_OPTIMA_DB_USER              the connector login (EXECUTE, SELECT on instrument)
//   US3_TEST_OPTIMA_DB_PASSWORD
//   US3_TEST_OPTIMA_SERVICE_GUID         the service person
//   US3_TEST_OPTIMA_SERVICE_PASSWORD
//   US3_TEST_OPTIMA_INSTRUMENT           an existing instrument ID with optimaHost and optimaDBpassw set
#include <gtest/gtest.h>

#include "oc_adapters.h"

#include <QCoreApplication>

using namespace US_OptimaConnector;

namespace
{
QString env( const char* name )
{
   return qEnvironmentVariable( name );
}

bool configured( InstanceConfig& ic, int& instrument )
{
   if ( env( "US3_TEST_OPTIMA_DB_HOST" ).isEmpty() || env( "US3_TEST_OPTIMA_INSTRUMENT" ).isEmpty() )
      return false;
   const QStringList host = env( "US3_TEST_OPTIMA_DB_HOST" ).split( ':' );
   ic.name                = env( "US3_TEST_OPTIMA_DB_NAME" );
   ic.lims.host           = host.value( 0 );
   ic.lims.port           = host.value( 1, "3306" ).toInt();
   ic.lims.database       = ic.name;
   ic.lims.user           = env( "US3_TEST_OPTIMA_DB_USER" );
   ic.lims.password       = env( "US3_TEST_OPTIMA_DB_PASSWORD" );
   ic.serviceGuid         = env( "US3_TEST_OPTIMA_SERVICE_GUID" );
   ic.servicePassword     = env( "US3_TEST_OPTIMA_SERVICE_PASSWORD" );
   instrument             = env( "US3_TEST_OPTIMA_INSTRUMENT" ).toInt();
   return true;
}
}

TEST( OcLimsStoreDb, InstrumentRecordReadsTheRecordWithItsPassword )
{
   InstanceConfig ic;
   int            id = 0;
   if ( !configured( ic, id ) )
      GTEST_SKIP() << "US3_TEST_OPTIMA_DB_* not set";
   LimsStore        store( ic );
   InstrumentConfig inst;
   inst.id = id;
   QString error;
   ASSERT_TRUE( store.instrumentRecord( inst, error ) ) << error.toStdString();
   EXPECT_FALSE( inst.name.isEmpty() );
   EXPECT_FALSE( inst.optima.host.isEmpty() );
   EXPECT_GT( inst.optima.port, 0 );
   EXPECT_FALSE( inst.optima.user.isEmpty() );
   EXPECT_EQ( inst.tls.host, inst.optima.host );
   EXPECT_EQ( inst.tls.peerName, inst.tls.host );
   // The Optima password as the desktop reads it, and again from the record at each new connection
   EXPECT_FALSE( inst.optima.password.isEmpty() );
   ASSERT_TRUE( bool( inst.optima.passwordSource ) );
   EXPECT_EQ( inst.optima.currentPassword(), inst.optima.password );

   InstrumentConfig missing;
   missing.id = 987654;
   EXPECT_FALSE( store.instrumentRecord( missing, error ) );
   EXPECT_TRUE( error.contains( "does not exist" ) ) << error.toStdString();
}

int main( int argc, char** argv )
{
   QCoreApplication app( argc, argv );
   ::testing::InitGoogleTest( &argc, argv );
   return RUN_ALL_TESTS();
}
