//! \file test_us_gmp_autoflow_cli.cpp
// How us_gmp_autoflow reads its request from stdin. Nothing here needs a database.
#include "../program_input_cases.h"

#include <QTemporaryDir>

namespace
{
class US_GmpAutoflowCli : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         ASSERT_TRUE( work.isValid() );
      }

      QStringList args() const
      {
         return { "analysis-status",
                  "--host",
                  "127.0.0.1:1",
                  "--database",
                  "uslims3_none",
                  "--user",
                  "nobody",
                  "--investigator-guid",
                  "00000000-0000-4000-8000-000000000900",
                  "--work-dir",
                  work.path() };
      }

      QTemporaryDir    work;
      const QString    exe = US_GMP_AUTOFLOW_EXE;
      const QByteArray request =
         "{\"autoflow_id\":345,\"actor_person_id\":1,\"actor_guid\":\"00000000-0000-4000-8000-000000000001\"}";
};

TEST_F( US_GmpAutoflowCli, ARequestThatArrivesInPartsIsReadWhole )
{
   const ProgramInput::Ran whole = ProgramInput::whole( exe, args(), request );
   const ProgramInput::Ran parts = ProgramInput::inParts( exe, args(), request );
   // The request was accepted: it got as far as the database, which is not there
   EXPECT_EQ( whole.exitCode, 6 );
   EXPECT_EQ( parts.exitCode, whole.exitCode );
   EXPECT_EQ( parts.answer, whole.answer );
}

TEST_F( US_GmpAutoflowCli, ALongerRequestIsRefused )
{
   const ProgramInput::Ran r = ProgramInput::whole( exe, args(), QByteArray( 64 * 1024 + 1, ' ' ) );
   EXPECT_EQ( r.exitCode, 5 );
   EXPECT_EQ( r.answer.value( "message" ).toString(), QString( "The request is too long" ) );
}

#ifndef Q_OS_WIN
TEST_F( US_GmpAutoflowCli, InputThatCannotBeReadIsReported )
{
   const ProgramInput::Ran r = ProgramInput::unreadable( exe, args(), work.path() );
   EXPECT_EQ( r.exitCode, 5 );
   EXPECT_EQ( r.answer.value( "message" ).toString(), QString( "The request cannot be read" ) );
}
#endif
} // namespace
