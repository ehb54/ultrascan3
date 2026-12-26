// Chromatic aberration in the headless export, as the live update applies it
#include "mock/mock_us_db2.h"
#include "us_chromatic_aberration.h"
#include "us_optima_export.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QJsonValue>
#include <QTemporaryDir>

namespace
{
US_DataIO::RawData triple( double wavelength )
{
   US_DataIO::RawData d;
   d.type[0] = 'R';
   d.type[1] = 'I';
   d.xvalues = { 6.0, 6.5, 7.0 };
   US_DataIO::Scan s;
   s.wavelength = wavelength;
   d.scanData << s;
   return d;
}
} // namespace

TEST( US_OptimaExport, NeverFallsBackToUndatedHandoffOrConfigProfiles )
{
   const QJsonObject        inst{ { "instrument_id", 1 },
                                  { "chromatic_aberration", "(280,0.5)" },
                                  { "optima_db", QJsonObject{ { "host", "optima" }, { "user", "aucuser" } } } };
   QJsonObject              request{ { "instrument_id", 1 },
                                     { "native_run_id", 9 },
                                     { "native_experiment_id", 2 },
                                     { "optima_password", "test" },
                                     { "chromatic_aberration", "(280,0.2)" } };
   US_OptimaExport::Options options;
   US_ChromaticHistory      history;
   QString                  error;
   ASSERT_TRUE( US_OptimaExport::handoffOptions( request, inst, options, error ) );
   EXPECT_EQ( options.instrumentId, 1 );
   EXPECT_TRUE( options.chromoab.isEmpty() );
   ASSERT_TRUE( US_OptimaExport::calibrationFor( options, {}, history, error ) );
   EXPECT_TRUE( history.profile.isEmpty() );
   EXPECT_FALSE( history.notice.isEmpty() );
   EXPECT_FALSE( US_OptimaExport::calibrationFor( options, "2026-05-01 00:00:00", history, error ) );
   request.remove( "chromatic_aberration" );
   ASSERT_TRUE( US_OptimaExport::handoffOptions( request, inst, options, error ) );
   EXPECT_TRUE( options.chromoab.isEmpty() );
   request.insert( "instrument_id", 2 );
   EXPECT_FALSE( US_OptimaExport::handoffOptions( request, inst, options, error ) );
}

TEST( US_OptimaExport, DatedHandoffMatchesDesktopFromTheSameMeasuredData )
{
   using testing::Return;
   QString table, error;
   for ( int nm = 190; nm <= 800; ++nm )
   {
      table += QString( " (%1,%2)" ).arg( nm ).arg( nm == 280 ? "0.002" : "0" );
   }

   testing::StrictMock<US_DB2_Mock> db;
   const QString                    start = "2026-05-01 00:00:00.123456";
   const QStringList                query{ "get_instrument_chromatic_profile", "9", start };
   EXPECT_CALL( db, isConnected() ).Times( 2 ).WillRepeatedly( Return( true ) );
   EXPECT_CALL( db, query( query ) ).Times( 2 );
   EXPECT_CALL( db, lastErrno() ).Times( 2 ).WillRepeatedly( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).Times( 2 ).WillRepeatedly( Return( true ) );
   EXPECT_CALL( db, value( 0 ) ).Times( 2 ).WillRepeatedly( Return( QVariant( start ) ) );
   EXPECT_CALL( db, value( 1 ) ).Times( 2 ).WillRepeatedly( Return( QVariant( "250" ) ) );
   EXPECT_CALL( db, value( 2 ) ).Times( 2 ).WillRepeatedly( Return( QVariant( table ) ) );
   US_OptimaExport::Options options;
   options.instrumentId = 9;
   options.openLims     = [&]() { return &db; };
   US_ChromaticHistory desktop, headless;
   ASSERT_TRUE( desktop.lookup( &db, 9, start, error ) );
   ASSERT_TRUE( US_OptimaExport::calibrationFor( options, start, headless, error ) );
   QVector<US_DataIO::RawData> a{ triple( 280 ), triple( 281 ) };
   auto                        b = a;
   ASSERT_TRUE( desktop.profile.apply( a, error ) );
   ASSERT_TRUE( headless.profile.apply( b, error ) );
   EXPECT_NEAR( b[0].xvalues[0], 5.998, 1e-9 );
   EXPECT_EQ( b[0].xvalues, a[0].xvalues );
   EXPECT_EQ( b[1].xvalues, a[1].xvalues );
}

TEST( US_OptimaExport, MissingHistoryDoesNotUseAManualTable )
{
   using testing::Return;
   testing::StrictMock<US_DB2_Mock> db;
   const QString                    start = "2026-05-01 00:00:00";
   const QStringList                query{ "get_instrument_chromatic_profile", "2", start };
   EXPECT_CALL( db, isConnected() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, query( query ) );
   EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::NOROWS ) );
   US_OptimaExport::Options options;
   options.instrumentId = 2;
   options.openLims     = [&]() { return &db; };
   options.chromoab     = "(280,0.5)";
   US_ChromaticHistory history;
   QString             error;
   ASSERT_TRUE( US_OptimaExport::calibrationFor( options, start, history, error ) );
   EXPECT_TRUE( history.profile.isEmpty() );
   EXPECT_FALSE( history.notice.isEmpty() );
   options.instrumentId = 0;
   EXPECT_FALSE( US_OptimaExport::calibrationFor( options, start, history, error ) );
}

TEST( US_OptimaExport, ServiceEndsCoverageEvenWithValidStaticOffsets )
{
   using testing::Return;
   testing::StrictMock<US_DB2_Mock> db;
   const QString                    start   = "2026-05-01 12:30:00.000001";
   const QString                    service = "2026-05-01 12:30:00.000000";
   const QStringList                query{ "get_instrument_chromatic_profile", "2", start };
   EXPECT_CALL( db, isConnected() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, query( query ) );
   EXPECT_CALL( db, lastErrno() ).WillOnce( Return( IUS_DB2::OK ) );
   EXPECT_CALL( db, next() ).WillOnce( Return( true ) );
   EXPECT_CALL( db, value( 0 ) ).WillOnce( Return( QVariant( service ) ) );
   EXPECT_CALL( db, value( 1 ) ).WillOnce( Return( QVariant() ) );
   EXPECT_CALL( db, value( 2 ) ).WillOnce( Return( QVariant() ) );
   US_OptimaExport::Options options;
   options.instrumentId = 2;
   options.openLims     = [&]() { return &db; };
   for ( int nm = 190; nm <= 800; ++nm )
   {
      options.chromoab += QString( " (%1,%2)" ).arg( nm ).arg( nm == 280 ? "0.002" : "0" );
   }
   US_ChromaticHistory history;
   QString             error;
   ASSERT_TRUE( history.profile.loadStored( options.chromoab, error ) );
   ASSERT_TRUE( US_OptimaExport::calibrationFor( options, start, history, error ) );
   EXPECT_TRUE( history.profile.isEmpty() );
   EXPECT_EQ( history.effectiveUTC, service );
   EXPECT_TRUE( history.notice.contains( service ) );
   QVector<US_DataIO::RawData> output{ triple( 280 ) };
   ASSERT_TRUE( history.profile.apply( output, error ) );
   EXPECT_DOUBLE_EQ( output.first().xvalues.first(), 6.0 );
}

TEST( US_OptimaExport, TheRequestNamesThePluginHostsInstanceId )
{
   // The handoff worker sends the instance ID of the plugin host; the connector file names the database
   QTemporaryDir root;
   ASSERT_TRUE( QDir( root.path() ).mkpath( "uslims3_val" ) );
   QFile f( root.filePath( "uslims3_val/instance-id" ) );
   ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
   f.write( "bb3493d4-d1ba-4da6-a3e8-df0d34ca2f78\n" );
   f.close();
   const QJsonObject config{ { "instance", "uslims3_val" }, { "plugin_state_root", root.path() } };
   QString           problem;
   EXPECT_TRUE( US_OptimaExport::sameInstance( config, "bb3493d4-d1ba-4da6-a3e8-df0d34ca2f78", problem ) ) << problem.toStdString();
   EXPECT_FALSE( US_OptimaExport::sameInstance( config, "5dfb0b53-e423-4901-be64-424b9a9efd93", problem ) );
   EXPECT_FALSE( US_OptimaExport::sameInstance( config, "uslims3_val", problem ) );
   EXPECT_FALSE( US_OptimaExport::sameInstance( QJsonObject{ { "instance", "uslims3_test" }, { "plugin_state_root", root.path() } },
                                                "bb3493d4-d1ba-4da6-a3e8-df0d34ca2f78", problem ) );
   EXPECT_TRUE( problem.contains( "instance-id" ) ) << problem.toStdString();
}

TEST( US_OptimaExport, TheHandoffRequestCarriesTheOptimaPassword )
{
   // The password is the instrument record's, sent by the handoff worker; the connector file names no secret file
   const QJsonObject inst{ { "instrument_id", 1 },
                           { "optima_db", QJsonObject{ { "host", "optima1" }, { "port", 5433 }, { "user", "aucuser" } } } };
   const QJsonObject request{
      { "instrument_id", 1 }, { "native_run_id", 9 }, { "staging_dir", "/tmp" }, { "optima_password", "pw-from-record" }
   };
   US_OptimaExport::Options o;
   QString                  problem;
   ASSERT_TRUE( US_OptimaExport::handoffOptions( request, inst, o, problem ) ) << problem.toStdString();
   EXPECT_EQ( o.host, "optima1" );
   EXPECT_EQ( o.port, 5433 );
   EXPECT_EQ( o.dbname, "AUC_DATA_DB" );
   EXPECT_EQ( o.user, "aucuser" );
   EXPECT_EQ( o.password, "pw-from-record" );
   EXPECT_EQ( o.runId, 9 );

   QJsonObject without = request;
   without.remove( "optima_password" );
   EXPECT_FALSE( US_OptimaExport::handoffOptions( without, inst, o, problem ) );
   EXPECT_TRUE( problem.contains( "optima_password" ) ) << problem.toStdString();

   // A refusal never repeats the password
   QJsonObject noHost{ { "instrument_id", 1 } };
   EXPECT_FALSE( US_OptimaExport::handoffOptions( request, noHost, o, problem ) );
   EXPECT_FALSE( problem.contains( "pw-from-record" ) ) << problem.toStdString();
}
