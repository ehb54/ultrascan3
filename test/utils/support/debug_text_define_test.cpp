//! \file debug_text_define_test.cpp
#include "us_debug_text.h"
#include "us_settings.h"

#include <gtest/gtest.h>

#include <QCoreApplication>

#ifdef US3_HAS_DEBUG_TEXT_DEFAULTS_H
#error "debug_text_define_test must compile without US3_HAS_DEBUG_TEXT_DEFAULTS_H"
#endif

QString US_Settings::appBaseDir()
{
   return QString();
}

namespace
{
class EnvGuard
{
   public:
      EnvGuard()
      {
         qunsetenv( "US3_DEBUG_DEFAULTS" );
         qunsetenv( "US3_DEBUG_DEFAULTS_FILE" );
         qunsetenv( "US3_DEBUG_DEFAULTS_IGNORE_BUILD" );
      }

      ~EnvGuard()
      {
         qunsetenv( "US3_DEBUG_DEFAULTS" );
         qunsetenv( "US3_DEBUG_DEFAULTS_FILE" );
         qunsetenv( "US3_DEBUG_DEFAULTS_IGNORE_BUILD" );
      }
};
} // namespace

TEST( US_DebugTextDefineTest, MacroStringifyPreservesCommaSeparatedEntries )
{
   EXPECT_EQ( US_DebugText::build_defaults_raw(), QStringLiteral( "SimFloat=on,SimFloatNNLS=on" ) );
   EXPECT_EQ( US_DebugText::build_defaults(), QStringList( { "SimFloat=on", "SimFloatNNLS=on" } ) );
}

TEST( US_DebugTextDefineTest, IgnoreBuildDefaultsEnvSuppressesBuildLayer )
{
   EnvGuard                 guard;

   US_DebugText::Resolution active = US_DebugText::load_installation_defaults();
   EXPECT_TRUE( active.warnings.isEmpty() );
   EXPECT_EQ( active.texts(), QStringList( { "SimFloat=on", "SimFloatNNLS=on" } ) );
   US_DebugText::Source src = US_DebugText::Source::User;
   EXPECT_TRUE( active.source_of( "SimFloat", &src ) );
   EXPECT_EQ( src, US_DebugText::Source::Build );

   qputenv( "US3_DEBUG_DEFAULTS_IGNORE_BUILD", "1" );
   EXPECT_TRUE( US_DebugText::ignore_build_defaults() );
   EXPECT_TRUE( US_DebugText::load_installation_defaults().texts().isEmpty() );
   EXPECT_EQ( US_DebugText::build_defaults_raw(), QStringLiteral( "SimFloat=on,SimFloatNNLS=on" ) );

   qputenv( "US3_DEBUG_DEFAULTS_IGNORE_BUILD", "0" );
   EXPECT_FALSE( US_DebugText::ignore_build_defaults() );
   EXPECT_EQ( US_DebugText::load_installation_defaults().texts(), QStringList( { "SimFloat=on", "SimFloatNNLS=on" } ) );
}

int main( int argc, char** argv )
{
   QCoreApplication app( argc, argv );
   ::testing::InitGoogleTest( &argc, argv );
   return RUN_ALL_TESTS();
}
