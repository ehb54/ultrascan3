//! \file test_us_debug_text.cpp
#include "qt_test_base.h"
#include "us_debug_text.h"
#include "us_settings.h"
#include "us_sim_cache.h"
#include "us_solve_sim.h"

#include <QFile>
#include <QTemporaryDir>

namespace
{
class DebugDefaultsEnvGuard
{
   public:
      DebugDefaultsEnvGuard()
      {
         qunsetenv( "US3_DEBUG_DEFAULTS" );
         qunsetenv( "US3_DEBUG_DEFAULTS_FILE" );
         qputenv( "US3_DEBUG_DEFAULTS_IGNORE_BUILD", "1" );
         qputenv( "US3_DEBUG_DEFAULTS_IGNORE_SITE", "1" );
         US_Settings::reload_debug_defaults();
      }

      ~DebugDefaultsEnvGuard()
      {
         qunsetenv( "US3_DEBUG_DEFAULTS" );
         qunsetenv( "US3_DEBUG_DEFAULTS_FILE" );
         qputenv( "US3_DEBUG_DEFAULTS_IGNORE_BUILD", "1" );
         qputenv( "US3_DEBUG_DEFAULTS_IGNORE_SITE", "1" );
         US_Settings::reload_debug_defaults();
      }
};
} // namespace

class US_DebugTextTest : public QtTestBase
{
};

TEST_F( US_DebugTextTest, EntryKeyHandlesFormsAndRemovals )
{
   bool removed = true;

   EXPECT_EQ( US_DebugText::entry_key( "SimFloat=on", &removed ), "SimFloat" );
   EXPECT_FALSE( removed );

   EXPECT_EQ( US_DebugText::entry_key( "SimFloat = on", &removed ), "SimFloat" );
   EXPECT_FALSE( removed );

   EXPECT_EQ( US_DebugText::entry_key( "base_sig 0.3", &removed ), "base_sig" );
   EXPECT_FALSE( removed );

   EXPECT_EQ( US_DebugText::entry_key( "2dsaTiming", &removed ), "2dsaTiming" );
   EXPECT_FALSE( removed );

   EXPECT_EQ( US_DebugText::entry_key( "g_redo_inc 5 base_sig=0.3", &removed ), "g_redo_inc" );
   EXPECT_FALSE( removed );

   EXPECT_EQ( US_DebugText::entry_key( "-SimFloat", &removed ), "SimFloat" );
   EXPECT_TRUE( removed );

   EXPECT_EQ( US_DebugText::entry_key( " - 2dsaTiming ", &removed ), "2dsaTiming" );
   EXPECT_TRUE( removed );

   EXPECT_EQ( US_DebugText::entry_key( "-SimFloat=off", &removed ), "SimFloat" );
   EXPECT_TRUE( removed );

   EXPECT_EQ( US_DebugText::entry_key( "   ", &removed ), "" );
   EXPECT_FALSE( removed );

   EXPECT_EQ( US_DebugText::entry_key( "-", &removed ), "" );
   EXPECT_TRUE( removed );
}

// The value after the key, for every form debug_value() and
//  US_SimCache::debug_size() read
TEST_F( US_DebugTextTest, EntryKeySplitsValue )
{
   bool    removed = true;
   QString value   = "stale";

   EXPECT_EQ( US_DebugText::entry_key( "SimCacheMB=32", &removed, &value ), "SimCacheMB" );
   EXPECT_EQ( value, "32" );
   EXPECT_FALSE( removed );

   EXPECT_EQ( US_DebugText::entry_key( " SimCacheMB = 16 ", &removed, &value ), "SimCacheMB" );
   EXPECT_EQ( value, "16" );

   EXPECT_EQ( US_DebugText::entry_key( "SimCache off", &removed, &value ), "SimCache" );
   EXPECT_EQ( value, "off" );

   EXPECT_EQ( US_DebugText::entry_key( "g_redo_inc 5 base_sig=0.3", &removed, &value ), "g_redo_inc" );
   EXPECT_EQ( value, "5 base_sig=0.3" );

   EXPECT_EQ( US_DebugText::entry_key( "ksame_base=a=b", &removed, &value ), "ksame_base" );
   EXPECT_EQ( value, "a=b" );

   EXPECT_EQ( US_DebugText::entry_key( "2dsaTiming", &removed, &value ), "2dsaTiming" );
   EXPECT_EQ( value, "" );

   EXPECT_EQ( US_DebugText::entry_key( "-SimFloat=off", &removed, &value ), "SimFloat" );
   EXPECT_EQ( value, "off" );
   EXPECT_TRUE( removed );

   EXPECT_EQ( US_DebugText::entry_key( "SimCacheMB=", &removed, &value ), "SimCacheMB" );
   EXPECT_EQ( value, "" );
   EXPECT_FALSE( removed );
}

TEST_F( US_DebugTextTest, ParseListAndFileContent )
{
   EXPECT_EQ( US_DebugText::parse_list( " SimFloat=on , , SimFloatNNLS=on,  base_sig   0.3 " ),
              QStringList( { "SimFloat=on", "SimFloatNNLS=on", "base_sig 0.3" } ) );
   EXPECT_TRUE( US_DebugText::parse_list( " ,  , " ).isEmpty() );

   const QByteArray file = "# Site defaults for cluster\r\n"
                           "\r\n"
                           "SimFloat=on    # half cache memory\r\n"
                           "SimFloatNNLS=on, SimCachePolicy=recent\n"
                           "  -2dsaTiming\n";
   EXPECT_EQ( US_DebugText::parse_file_content( file ),
              QStringList( { "SimFloat=on", "SimFloatNNLS=on", "SimCachePolicy=recent", "-2dsaTiming" } ) );
}

TEST_F( US_DebugTextTest, MergeOverridesRemovesAndOrdersHigherFirst )
{
   const QStringList defaults = { "SimFloat=on", "SimFloatNNLS=on", "SimCacheMB=1024", "SetSpeedReso=50", "2dsaTiming" };

   // Explicit value override (case-insensitive) + flag removal + multi-key & prefix ordering
   const QStringList user = { "simfloat=off", "-2dsaTiming", "SimCache=off", "SetSpeedResolution=25" };

   const QStringList merged = US_DebugText::merge( defaults, user );
   EXPECT_EQ(
      merged,
      QStringList(
         { "simfloat=off", "SimCache=off", "SetSpeedResolution=25", "SimFloatNNLS=on", "SimCacheMB=1024", "SetSpeedReso=50" } ) );
}

TEST_F( US_DebugTextTest, ResolveTracksLayersSourcesAndCancellation )
{
   QVector<US_DebugText::Layer> layers;
   layers.append( US_DebugText::Layer{ US_DebugText::Source::Build, { "SimFloat=on", "SimFloatNNLS=on", "2dsaTiming" } } );
   layers.append( US_DebugText::Layer{ US_DebugText::Source::SiteFile, { "-SimFloat", "SimCachePolicy=first" } } );
   layers.append( US_DebugText::Layer{ US_DebugText::Source::Environment, { "SimCachePolicy=recent" } } );
   layers.append( US_DebugText::Layer{ US_DebugText::Source::User, { "SimFloat=on", "-2dsaTiming" } } );

   const US_DebugText::Resolution res = US_DebugText::resolve( layers );
   EXPECT_TRUE( res.warnings.isEmpty() );
   EXPECT_EQ( res.texts(), QStringList( { "SimFloat=on", "SimCachePolicy=recent", "SimFloatNNLS=on" } ) );

   US_DebugText::Source src = US_DebugText::Source::Build;
   EXPECT_TRUE( res.source_of( "simfloat", &src ) );
   EXPECT_EQ( src, US_DebugText::Source::User );

   EXPECT_TRUE( res.source_of( "SimCachePolicy", &src ) );
   EXPECT_EQ( src, US_DebugText::Source::Environment );

   EXPECT_TRUE( res.source_of( "SimFloatNNLS", &src ) );
   EXPECT_EQ( src, US_DebugText::Source::Build );

   EXPECT_FALSE( res.source_of( "2dsaTiming" ) );
}

TEST_F( US_DebugTextTest, ResolveRefusesTestHooksInDefaultLayersOnly )
{
   QVector<US_DebugText::Layer> layers;
   layers.append( US_DebugText::Layer{ US_DebugText::Source::Build, { "fail_load_rank=1", "SimFloat=on" } } );
   layers.append( US_DebugText::Layer{ US_DebugText::Source::SiteFile, { "NodeSplit=2", "SimCacheStress=1" } } );
   layers.append( US_DebugText::Layer{ US_DebugText::Source::Environment, { "simcachelimitmb=256" } } );
   layers.append( US_DebugText::Layer{ US_DebugText::Source::User, { "NodeSplit=4" } } );

   const US_DebugText::Resolution res = US_DebugText::resolve( layers );
   EXPECT_EQ( res.warnings.size(), 4 );
   EXPECT_TRUE( res.warnings[0].contains( "fail_load_rank" ) && res.warnings[0].contains( "build defaults" ) );
   EXPECT_TRUE( res.warnings[1].contains( "NodeSplit" ) && res.warnings[1].contains( "site defaults" ) );
   EXPECT_TRUE( res.warnings[2].contains( "SimCacheStress" ) && res.warnings[2].contains( "site defaults" ) );
   EXPECT_TRUE( res.warnings[3].contains( "simcachelimitmb" ) && res.warnings[3].contains( "US3_DEBUG_DEFAULTS" ) );

   // Only User's NodeSplit=4 and Build's SimFloat=on survive
   EXPECT_EQ( res.texts(), QStringList( { "NodeSplit=4", "SimFloat=on" } ) );
}

TEST_F( US_DebugTextTest, LoadInstallationDefaultsReadsSiteFileAndReportsMissingRequired )
{
   QTemporaryDir dir;
   ASSERT_TRUE( dir.isValid() );

   const QString site_file = dir.path() + "/us3_debug_defaults";
   {
      QFile out( site_file );
      ASSERT_TRUE( out.open( QIODevice::WriteOnly | QIODevice::Text ) );
      out.write( "# Site defaults\nSimFloat=on\nSimFloatNNLS=on\n" );
   }

   const US_DebugText::Resolution res =
      US_DebugText::load_installation_defaults( "SimFloat=off,SimCacheMB=512", site_file, true, "SimFloatNNLS=off" );
   EXPECT_TRUE( res.warnings.isEmpty() );
   EXPECT_EQ( res.texts(), QStringList( { "SimFloatNNLS=off", "SimFloat=on", "SimCacheMB=512" } ) );

   // Absent optional default file: silent
   const US_DebugText::Resolution absent_opt =
      US_DebugText::load_installation_defaults( "SimFloat=on", dir.path() + "/missing", false, QString() );
   EXPECT_TRUE( absent_opt.warnings.isEmpty() );
   EXPECT_EQ( absent_opt.texts(), QStringList( { "SimFloat=on" } ) );

   // Absent required file (US3_DEBUG_DEFAULTS_FILE): warning
   const US_DebugText::Resolution absent_req =
      US_DebugText::load_installation_defaults( "SimFloat=on", dir.path() + "/missing", true, QString() );
   ASSERT_EQ( absent_req.warnings.size(), 1 );
   EXPECT_TRUE( absent_req.warnings[0].contains( "missing" ) );
   EXPECT_EQ( absent_req.texts(), QStringList( { "SimFloat=on" } ) );

   // US3_DEBUG_DEFAULTS_IGNORE_SITE suppresses implicit appBaseDir lookup,
   // while an explicit US3_DEBUG_DEFAULTS_FILE still takes effect.
   DebugDefaultsEnvGuard env_guard;
   bool                  env_override = true;
   EXPECT_TRUE( US_DebugText::ignore_site_defaults() );
   EXPECT_TRUE( US_DebugText::site_defaults_path( &env_override ).isEmpty() );
   EXPECT_FALSE( env_override );

   qputenv( "US3_DEBUG_DEFAULTS_FILE", QFile::encodeName( site_file ) );
   EXPECT_EQ( US_DebugText::site_defaults_path( &env_override ), site_file );
   EXPECT_TRUE( env_override );
}

TEST_F( US_DebugTextTest, SettingsAppliesDefaultsAndUserOverrides )
{
   DebugDefaultsEnvGuard env_guard;

   QTemporaryDir         dir;
   ASSERT_TRUE( dir.isValid() );
   const QString site_file = dir.path() + "/us3_debug_defaults";
   {
      QFile out( site_file );
      ASSERT_TRUE( out.open( QIODevice::WriteOnly | QIODevice::Text ) );
      out.write( "SimFloat=on\nSimFloatNNLS=on\n2dsaTiming\n" );
   }

   qputenv( "US3_DEBUG_DEFAULTS_FILE", QFile::encodeName( site_file ) );
   US_Settings::reload_debug_defaults();

   EXPECT_EQ( US_Settings::debug_text_defaults(), QStringList( { "SimFloat=on", "SimFloatNNLS=on", "2dsaTiming" } ) );

#ifndef NO_DB
   US_Settings::set_debug_text( QStringList() );
   EXPECT_TRUE( US_Settings::debug_text_user().isEmpty() );
   EXPECT_TRUE( US_SimCache::float_sims() );
   EXPECT_TRUE( US_SolveSim::float_nnls() );
   EXPECT_TRUE( US_Settings::debug_match( "2dsaTiming" ) );

   // User overrides SimFloat=off and drops 2dsaTiming with -2dsaTiming
   US_Settings::set_debug_text( QStringList( { "SimFloat=off", "-2dsaTiming" } ) );
   EXPECT_EQ( US_Settings::debug_text_user(), QStringList( { "SimFloat=off", "-2dsaTiming" } ) );
   EXPECT_FALSE( US_SimCache::float_sims() );
   EXPECT_TRUE( US_SolveSim::float_nnls() );
   EXPECT_FALSE( US_Settings::debug_match( "2dsaTiming" ) );

   // User drops SimFloatNNLS with -SimFloatNNLS
   US_Settings::set_debug_text( QStringList( { "-SimFloat", "-SimFloatNNLS" } ) );
   EXPECT_FALSE( US_SimCache::float_sims() );
   EXPECT_FALSE( US_SolveSim::float_nnls() );
#else
   // In NO_DB builds, US_Settings stores the already-resolved list set by
   // us_mpi_analysis (no implicit re-merge that could resurrect -Key removals).
   US_Settings::set_debug_text( QStringList() );
   EXPECT_TRUE( US_Settings::debug_text().isEmpty() );
   EXPECT_FALSE( US_SimCache::float_sims() );
#endif
}

// A process's session list (us_mpi_analysis:  the job's resolved list) is
//  what every reader sees, in builds with and without NO_DB:  installation
//  defaults are not merged over it again, and the user's saved list stays
TEST_F( US_DebugTextTest, SessionListIsNotMergedAgainAndNotSaved )
{
   DebugDefaultsEnvGuard env_guard;
   qputenv( "US3_DEBUG_DEFAULTS", "SimFloat=on" );
   US_Settings::reload_debug_defaults();

   US_Settings::set_debug_text( QStringList( { "2dsaTiming" } ) );

   // A job's -SimFloat resolves the default away:  the list is empty
   US_Settings::set_debug_text_session( QStringList() );
   EXPECT_TRUE( US_Settings::debug_text().isEmpty() );
   EXPECT_FALSE( US_SimCache::float_sims() );
   EXPECT_EQ( US_Settings::debug_text_user(), QStringList( { "2dsaTiming" } ) );

   US_Settings::set_debug_text_session( QStringList( { "SimCacheMB=64" } ) );
   EXPECT_EQ( US_Settings::debug_text(), QStringList( { "SimCacheMB=64" } ) );
   EXPECT_EQ( US_Settings::debug_text_user(), QStringList( { "2dsaTiming" } ) );

   US_Settings::clear_debug_text_session();
#ifndef NO_DB
   EXPECT_EQ( US_Settings::debug_text(), QStringList( { "2dsaTiming", "SimFloat=on" } ) );
   EXPECT_TRUE( US_SimCache::float_sims() );
#else
   EXPECT_EQ( US_Settings::debug_text(), QStringList( { "2dsaTiming" } ) );
#endif
   US_Settings::set_debug_text( QStringList() );
}

// Of SimCache and SimCacheMB, the first entry in the effective list decides:
//  a user's or job's entry of either key overrides a default of the other
TEST_F( US_DebugTextTest, SimCacheSizeFirstEntryDecides )
{
   const qint64 MB    = 1024 * 1024;
   qint64       bytes = -1;

   EXPECT_FALSE( US_SimCache::debug_size( QStringList( { "SimFloat=on", "SimCache=on" } ), bytes ) );

   EXPECT_TRUE( US_SimCache::debug_size( US_DebugText::merge( { "SimCache=off" }, { "SimCacheMB=64" } ), bytes ) );
   EXPECT_EQ( bytes, 64 * MB );

   EXPECT_TRUE( US_SimCache::debug_size( US_DebugText::merge( { "SimCacheMB=64" }, { "SimCache=off" } ), bytes ) );
   EXPECT_EQ( bytes, 0 );

   EXPECT_TRUE( US_SimCache::debug_size( QStringList( { "simcachemb=-3" } ), bytes ) );
   EXPECT_EQ( bytes, 0 );
}

// The "key value" and "key = value" forms, which the us_mpi_analysis
//  validator accepts, set the size as "key=value" does
TEST_F( US_DebugTextTest, SimCacheSizeSpacedForms )
{
   const qint64 MB    = 1024 * 1024;
   qint64       bytes = -1;

   EXPECT_TRUE( US_SimCache::debug_size( QStringList( { "SimCache off" } ), bytes ) );
   EXPECT_EQ( bytes, 0 );

   bytes = -1;
   EXPECT_TRUE( US_SimCache::debug_size( QStringList( { "SimCacheMB 32" } ), bytes ) );
   EXPECT_EQ( bytes, 32 * MB );

   bytes = -1;
   EXPECT_TRUE( US_SimCache::debug_size( QStringList( { "SimCacheMB = 16" } ), bytes ) );
   EXPECT_EQ( bytes, 16 * MB );

   EXPECT_FALSE( US_SimCache::debug_size( QStringList( { "SimCache maybe", "SimCacheMB x" } ), bytes ) );
}

// A user's or job's SimCache=on keeps the cache on against a default that
//  turns it off; a size given after it still applies
TEST_F( US_DebugTextTest, SimCacheOnOverridesDefaultOff )
{
   const qint64 MB    = 1024 * 1024;
   qint64       bytes = -1;

   EXPECT_FALSE( US_SimCache::debug_size( US_DebugText::merge( { "SimCacheMB=0" }, { "SimCache=on" } ), bytes ) );
   EXPECT_FALSE( US_SimCache::debug_size( US_DebugText::merge( { "SimCache=off" }, { "SimCache=on" } ), bytes ) );

   EXPECT_TRUE( US_SimCache::debug_size( US_DebugText::merge( { "SimCacheMB=64" }, { "SimCache=on" } ), bytes ) );
   EXPECT_EQ( bytes, 64 * MB );

   EXPECT_TRUE( US_SimCache::debug_size( QStringList( { "SimCache=on", "SimCacheMB=32" } ), bytes ) );
   EXPECT_EQ( bytes, 32 * MB );
}
