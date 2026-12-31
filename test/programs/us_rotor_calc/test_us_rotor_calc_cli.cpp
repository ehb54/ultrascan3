//! \file test_us_rotor_calc_cli.cpp
// us_rotor_calc's options, limits and exit codes.  The calculation has its tests in test/utils.

#include "us3_gui_test_main.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>

class US_RotorCalcCliTest : public QObject
{
      Q_OBJECT

      struct Answer
      {
            int         code = -1;
            QByteArray  out;
            QJsonObject json;
      };

      static Answer run( const QStringList& args, const QByteArray& input = QByteArray() )
      {
         QProcess program;
         program.start( US_ROTOR_CALC_EXE, args );
         program.write( input );
         program.closeWriteChannel();
         Answer a;
         if ( !program.waitForFinished( 60000 ) )
         {
            program.kill();
            return a;
         }
         a.code = program.exitCode();
         a.out  = program.readAllStandardOutput();
         a.json = QJsonDocument::fromJson( a.out ).object();
         return a;
      }

      QStringList options( const QString& command ) const
      {
         return { command,
                  "--host",
                  "127.0.0.1:1",
                  "--database",
                  "none",
                  "--user",
                  "none",
                  "--investigator-guid",
                  "00000000-0000-4000-8000-000000000900",
                  "--work-dir",
                  work.path() };
      }

      QTemporaryDir work;

   private slots:
      void versionNamesTheCommands()
      {
         const Answer a = run( { "--version" } );
         QCOMPARE( a.code, 0 );
         QCOMPARE( a.json["api"].toInt(), 1 );
         QVERIFY( a.out.contains( "\"commands\":[\"scans\",\"calculate\"]" ) );
      }

      void selfTestCalculatesASample()
      {
         const Answer a = run( { "--self-test" } );
         QCOMPARE( a.code, 0 );
         QVERIFY( a.out.startsWith( "self-test passed" ) );
      }

      void badCommandsAndRequestsAreInvalid()
      {
         QCOMPARE( run( { "save" } ).code, 5 );
         QCOMPARE( run( { "scans" }, "{\"experiment_id\":1}" ).json["message"].toString(), QString( "Missing option --host" ) );
         QCOMPARE( run( options( "scans" ), "{}" ).code, 5 );
         QCOMPARE( run( options( "scans" ), QByteArray( 70000, ' ' ) ).json["message"].toString(),
                   QString( "The request is too long" ) );
      }

      void anUnreachableDatabaseIsAFailureThatLeavesNoFiles()
      {
         const Answer a = run( options( "scans" ), "{\"experiment_id\":1}" );
         QCOMPARE( a.code, 6 );
         QCOMPARE( a.json["result"].toString(), QString( "failed" ) );
         QVERIFY( QDir( work.path() ).isEmpty() );
      }
};

US3_GUI_TEST_MAIN( US_RotorCalcCliTest )
#include "test_us_rotor_calc_cli.moc"
