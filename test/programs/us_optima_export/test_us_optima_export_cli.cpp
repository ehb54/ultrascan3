//! \file test_us_optima_export_cli.cpp
// How us_optima_export --handoff reads its request from stdin. Nothing here needs a database.
#include "../program_input_cases.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>

namespace
{
class US_OptimaExportCli : public ::testing::Test
{
   protected:
      static void SetUpTestSuite()
      {
#ifndef Q_OS_WIN
         // The program looks for its libraries where it is installed, not in the build tree
         for ( const char* variable : { "LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH" } )
         {
            const QByteArray before = qgetenv( variable );
            qputenv( variable, before.isEmpty() ? QByteArray( US_OPTIMA_EXPORT_LIBS ) : US_OPTIMA_EXPORT_LIBS ":" + before );
         }
#endif
      }

      void SetUp() override
      {
         ASSERT_TRUE( work.isValid() && QDir( work.path() ).mkdir( "lims" ) );
         const QJsonObject db{ { "host", "127.0.0.1" }, { "user", "nobody" } };
         const QJsonObject instrument{ { "instrument_id", 1 }, { "optima_db", db } };
         const QJsonObject config{ { "instance", "lims" },
                                   { "plugin_state_root", work.path() },
                                   { "instruments", QJsonArray{ instrument } } };
         save( "lims/instance-id", "instance-1\n" );
         save( "lims.json", QJsonDocument( config ).toJson() );
      }

      void save( const QString& name, const QByteArray& content )
      {
         QFile f( work.filePath( name ) );
         ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
         ASSERT_EQ( f.write( content ), content.size() );
      }

      QStringList args() const
      {
         return { "--handoff", "--config", work.filePath( "lims.json" ) };
      }

      static QString error( const ProgramInput::Ran& r )
      {
         return r.answer.value( "errors" ).toArray().first().toString();
      }

      QTemporaryDir    work;
      const QString    exe     = US_OPTIMA_EXPORT_EXE;
      const QByteArray request = R"({"instance_id":"instance-1","instrument_id":1,"native_experiment_id":2,"native_run_id":3})";
};

TEST_F( US_OptimaExportCli, ARequestThatArrivesInPartsIsReadWhole )
{
   const ProgramInput::Ran r = ProgramInput::inParts( exe, args(), request );
   EXPECT_EQ( r.exitCode, 5 );
   // The instance and instrument in the request were accepted; the password is what it lacks
   EXPECT_EQ( error( r ), QString( "the request carries no optima_password" ) );
}

TEST_F( US_OptimaExportCli, ALongerRequestIsRefused )
{
   const ProgramInput::Ran r = ProgramInput::whole( exe, args(), QByteArray( 64 * 1024 + 1, ' ' ) );
   EXPECT_EQ( r.exitCode, 5 );
   EXPECT_EQ( error( r ), QString( "The request is too long" ) );
}

#ifndef Q_OS_WIN
TEST_F( US_OptimaExportCli, InputThatCannotBeReadIsReported )
{
   const ProgramInput::Ran r = ProgramInput::unreadable( exe, args(), work.path() );
   EXPECT_EQ( r.exitCode, 5 );
   EXPECT_EQ( error( r ), QString( "The request cannot be read" ) );
}
#endif
} // namespace
