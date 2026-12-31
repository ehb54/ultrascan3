//! \file test_us_gmp_sign_cli.cpp
// us_gmp_sign as its caller runs it: options, environment, stdin and
// stdout, exit codes, --version and --self-test.  Nothing here needs a
// database; signing against one is in test/gmp_signing/db.
#include <gtest/gtest.h>

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>

namespace
{
struct Ran
{
      int        exitCode = -1;
      QByteArray out, err;
};

//! Runs the program with exactly the environment its caller gives it.
Ran run( const QString& exe, const QStringList& args, const QByteArray& input, const QString& home )
{
   QProcess            p;
   QProcessEnvironment env;
   env.insert( "PATH", "/usr/bin:/bin" );
   env.insert( "LANG", "C.UTF-8" );
   env.insert( "QT_QPA_PLATFORM", "offscreen" );
   env.insert( "HOME", home );
   env.insert( "US_DB_PASSWORD", "db-secret-value" );
   env.insert( "US_INV_PASSWORD", "inv-secret-value" );
   p.setProcessEnvironment( env );
   p.start( exe, args );
   EXPECT_TRUE( p.waitForStarted() );
   p.write( input );
   p.closeWriteChannel();
   EXPECT_TRUE( p.waitForFinished( 60000 ) );
   return { p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1, p.readAllStandardOutput(), p.readAllStandardError() };
}

QJsonObject onlyJson( const QByteArray& out )
{
   EXPECT_TRUE( out.endsWith( "\n" ) );
   EXPECT_EQ( out.count( '\n' ), 1 ) << out.toStdString();
   QJsonParseError     e;
   const QJsonDocument doc = QJsonDocument::fromJson( out, &e );
   EXPECT_EQ( e.error, QJsonParseError::NoError ) << out.toStdString();
   return doc.object();
}

//! Every file and directory under \a dir, relative to it.
QStringList everything( const QString& dir )
{
   QStringList  found;
   QDirIterator it( dir, QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden, QDirIterator::Subdirectories );
   while ( it.hasNext() )
   {
      const QString path = QDir( dir ).relativeFilePath( it.next() );
      // Rosetta, which runs x86_64 test images on Apple silicon, caches
      // translations under HOME; a native host has none.
      if ( path != ".cache" && !path.startsWith( ".cache/rosetta" ) )
      {
         found << path;
      }
   }
   found.sort();
   return found;
}

class US_GmpSignCli : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         ASSERT_TRUE( home.isValid() && work.isValid() );
      }

      QStringList signArgs() const
      {
         return { "sign",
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

      QTemporaryDir home, work;
      const QString exe = US_GMP_SIGN_EXE;
};

TEST_F( US_GmpSignCli, VersionIsJsonWithApiAndSchema )
{
   const Ran         r = run( exe, { "--version" }, "", home.path() );
   const QJsonObject o = onlyJson( r.out );
   EXPECT_EQ( r.exitCode, 0 );
   EXPECT_EQ( o.value( "api" ).toInt(), 1 );
   EXPECT_FALSE( o.value( "version" ).toString().isEmpty() );
   EXPECT_FALSE( o.value( "schema" ).toString().isEmpty() );
}

TEST_F( US_GmpSignCli, VersionListsTheReportFormatsItSigns )
{
   const Ran         r       = run( exe, { "--version" }, "", home.path() );
   const QJsonArray  formats = onlyJson( r.out ).value( "formats" ).toArray();
   EXPECT_TRUE( formats.contains( "rerender" ) ) << r.out.toStdString();
#ifdef US3_EXPECT_BASE_PDF
   EXPECT_TRUE( formats.contains( "base-pdf-v1" ) ) << r.out.toStdString();
#endif
}

TEST_F( US_GmpSignCli, MalformedRequestIsInvalidWithOnlyJsonOnStdout )
{
   const QByteArray comment = "secret comment text";
   const Ran        r       = run( exe, signArgs(), "{\"comment\":\"" + comment + "\"}", home.path() );
   EXPECT_EQ( r.exitCode, 5 );
   const QJsonObject o = onlyJson( r.out );
   EXPECT_EQ( o.value( "result" ).toString(), QString( "invalid" ) );
   // Never the comment or a password, anywhere.
   for ( const QByteArray& stream : { r.out, r.err } )
   {
      EXPECT_FALSE( stream.contains( comment ) );
      EXPECT_FALSE( stream.contains( "db-secret-value" ) );
      EXPECT_FALSE( stream.contains( "inv-secret-value" ) );
   }
   // Nothing is left in the work directory or HOME.
   EXPECT_TRUE( QDir( home.path() ).entryList( QDir::NoDotAndDotDot | QDir::AllEntries ).isEmpty() );
}

TEST_F( US_GmpSignCli, MissingOptionsAreInvalid )
{
   QStringList args = signArgs();
   args.removeAt( args.indexOf( "--database" ) + 1 );
   args.removeAll( "--database" );
   const Ran r = run( exe, args, "{}", home.path() );
   EXPECT_EQ( r.exitCode, 5 );
   EXPECT_EQ( onlyJson( r.out ).value( "result" ).toString(), QString( "invalid" ) );

   const Ran none = run( exe, {}, "", home.path() );
   EXPECT_EQ( none.exitCode, 5 );
   onlyJson( none.out );
}

TEST_F( US_GmpSignCli, UnwritableWorkDirectoryFails )
{
   QStringList args                       = signArgs();
   args[args.indexOf( "--work-dir" ) + 1] = work.filePath( "missing" );
   const Ran r                            = run( exe, args, "{}", home.path() );
   EXPECT_EQ( r.exitCode, 6 );
   EXPECT_EQ( onlyJson( r.out ).value( "result" ).toString(), QString( "failed" ) );
}

TEST_F( US_GmpSignCli, UnreachableDatabaseFailsWithoutSigning )
{
   const QByteArray request =
      R"({"operation_id":"6f1c1e5e-0000-4000-8000-000000000001","report_id":12,"autoflow_id":345,"signer_person_id":1,)"
      R"("signer_guid":"00000000-0000-4000-8000-000000000001","decision":"approve","comment":"ok",)"
      R"("reviewed_pdf_sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",)"
      R"("confirm_method":"password","confirmed_at":"2026-11-29T09:59:00Z"})";
   const Ran r = run( exe, signArgs(), request, home.path() );
   EXPECT_EQ( r.exitCode, 6 ) << r.err.toStdString();
   EXPECT_EQ( onlyJson( r.out ).value( "result" ).toString(), QString( "failed" ) );
   EXPECT_FALSE( r.err.contains( "db-secret-value" ) );
   EXPECT_EQ( everything( home.path() ), QStringList() );
   EXPECT_EQ( everything( work.path() ), QStringList() );
}

TEST_F( US_GmpSignCli, SelfTestNeedsTheBundleManifest )
{
   // The build tree is not a bundle.
   EXPECT_NE( run( exe, { "--self-test" }, "", home.path() ).exitCode, 0 );

   // A bundle: bin/us_gmp_sign and a manifest naming it.
   QTemporaryDir bundle;
   ASSERT_TRUE( QDir().mkpath( bundle.filePath( "bin" ) ) );
   const QString copy = bundle.filePath( "bin/us_gmp_sign" );
   ASSERT_TRUE( QFile::copy( exe, copy ) );
   QFile( copy ).setPermissions( QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner );
   QFile bytes( copy );
   ASSERT_TRUE( bytes.open( QIODevice::ReadOnly ) );
   const QByteArray digest = QCryptographicHash::hash( bytes.readAll(), QCryptographicHash::Sha256 ).toHex();
   QFile            manifest( bundle.filePath( "manifest.sha256" ) );
   ASSERT_TRUE( manifest.open( QIODevice::WriteOnly ) );
   manifest.write( digest + "  bin/us_gmp_sign\n" );
   manifest.close();

   const Ran passed = run( copy, { "--self-test" }, "", home.path() );
   EXPECT_EQ( passed.exitCode, 0 ) << passed.err.toStdString();
   EXPECT_TRUE( passed.out.startsWith( "self-test passed: 1 bundle files" ) ) << passed.out.toStdString();
   EXPECT_TRUE( passed.out.contains( ", formats rerender" ) ) << passed.out.toStdString();
#ifdef US3_EXPECT_BASE_PDF
   EXPECT_TRUE( passed.out.contains( "; base PDF report 2 pages, " ) ) << passed.out.toStdString();
#endif

   // A changed file fails it.
   ASSERT_TRUE( manifest.open( QIODevice::WriteOnly ) );
   manifest.write( QByteArray( 64, '0' ) + "  bin/us_gmp_sign\n" );
   manifest.close();
   const Ran changed = run( copy, { "--self-test" }, "", home.path() );
   EXPECT_NE( changed.exitCode, 0 );
   EXPECT_TRUE( changed.err.contains( "bin/us_gmp_sign" ) );
}

// Qt may print a notice of its own before the program's message.
TEST_F( US_GmpSignCli, StderrSaysWhyARequestWasNotTaken )
{
   const Ran unknown = run( exe, { "sign", "--no-such-option" }, "", home.path() );
   EXPECT_EQ( unknown.exitCode, 5 );
   EXPECT_TRUE( unknown.err.contains( "no-such-option" ) ) << unknown.err.toStdString();
   const Ran none = run( exe, {}, "", home.path() );
   EXPECT_TRUE( none.err.contains( "usage: us_gmp_sign sign|version|reassign" ) ) << none.err.toStdString();
   for ( const QString& option : { "host", "database", "user", "investigator-guid", "work-dir" } )
   {
      QStringList args = signArgs();
      args.removeAt( args.indexOf( "--" + option ) + 1 );
      args.removeAll( "--" + option );
      const Ran r = run( exe, args, "{}", home.path() );
      EXPECT_EQ( r.exitCode, 5 ) << option.toStdString();
      EXPECT_EQ( onlyJson( r.out ).value( "message" ).toString(), "Missing option --" + option );
      EXPECT_TRUE( r.err.endsWith( "--" + option.toUtf8() + " is required\n" ) ) << r.err.toStdString();
   }

   QFile file( work.filePath( "file" ) );
   ASSERT_TRUE( file.open( QIODevice::WriteOnly ) );
   file.close();
   QStringList args                       = signArgs();
   args[args.indexOf( "--work-dir" ) + 1] = file.fileName();
   const Ran r                            = run( exe, args, "{}", home.path() );
   EXPECT_EQ( r.exitCode, 6 );
   EXPECT_EQ( onlyJson( r.out ).value( "reason" ).toString(), QString( "workspace" ) );
   EXPECT_TRUE( r.err.contains( "--work-dir is not a writable directory: " ) ) << r.err.toStdString();
}

TEST_F( US_GmpSignCli, RequestsUpTo64KiBAreRead )
{
   const QByteArray longest( 64 * 1024, ' ' );
   const QString    path = work.filePath( "request.json" );
   for ( const QByteArray& input : { longest, longest + " " } )
   {
      QFile f( path );
      ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
      f.write( input );
      f.close();
      QProcess p;
      p.setStandardInputFile( path );
      p.start( exe, signArgs() );
      ASSERT_TRUE( p.waitForFinished( 60000 ) );
      EXPECT_EQ( p.exitCode(), 5 );
      const QString message = onlyJson( p.readAllStandardOutput() ).value( "message" ).toString();
      EXPECT_EQ( message == "The request is too long", input.size() > longest.size() ) << message.toStdString();
   }
}

TEST_F( US_GmpSignCli, ARequestThatArrivesInPartsIsReadWhole )
{
   const QByteArray request =
      R"({"operation_id":"6f1c1e5e-0000-4000-8000-000000000001","report_id":12,"autoflow_id":345,"signer_person_id":1,)"
      R"("signer_guid":"00000000-0000-4000-8000-000000000001","decision":"approve","comment":"ok",)"
      R"("reviewed_pdf_sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",)"
      R"("confirm_method":"password","confirmed_at":"2026-11-29T09:59:00Z"})";
   QProcess p;
   p.start( exe, signArgs() );
   ASSERT_TRUE( p.waitForStarted() );
   p.write( request.left( 100 ) );
   ASSERT_TRUE( p.waitForBytesWritten() );
   // Long enough for the program to have read the first part
   EXPECT_FALSE( p.waitForFinished( 3000 ) );
   p.write( request.mid( 100 ) );
   p.closeWriteChannel();
   ASSERT_TRUE( p.waitForFinished( 60000 ) );
   // The request was accepted: it got as far as the database, which is not there
   EXPECT_EQ( p.exitCode(), 6 );
   const QString message = onlyJson( p.readAllStandardOutput() ).value( "message" ).toString();
   EXPECT_TRUE( message.contains( "Could not connect" ) ) << message.toStdString();
}

TEST_F( US_GmpSignCli, ALongerRequestIsRefusedFromAPipeToo )
{
   const Ran r = run( exe, signArgs(), QByteArray( 64 * 1024 + 1, ' ' ), home.path() );
   EXPECT_EQ( r.exitCode, 5 );
   EXPECT_EQ( onlyJson( r.out ).value( "message" ).toString(), QString( "The request is too long" ) );
}

#ifndef Q_OS_WIN
TEST_F( US_GmpSignCli, InputThatCannotBeReadIsReported )
{
   QProcess p;
   p.setStandardInputFile( work.path() ); // a directory opens but cannot be read
   p.start( exe, signArgs() );
   ASSERT_TRUE( p.waitForFinished( 60000 ) );
   EXPECT_EQ( p.exitCode(), 5 );
   EXPECT_EQ( onlyJson( p.readAllStandardOutput() ).value( "message" ).toString(), QString( "The request cannot be read" ) );
}
#endif

TEST_F( US_GmpSignCli, FailuresAreLoggedWithTheirOperation )
{
   const QByteArray request =
      R"({"operation_id":"6f1c1e5e-0000-4000-8000-000000000001","report_id":12,"autoflow_id":345,"signer_person_id":1,)"
      R"("signer_guid":"00000000-0000-4000-8000-000000000001","decision":"approve","comment":"ok",)"
      R"("reviewed_pdf_sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",)"
      R"("confirm_method":"password","confirmed_at":"2026-11-29T09:59:00Z"})";
   const Ran signing = run( exe, signArgs(), request, home.path() );
   EXPECT_TRUE( signing.err.contains( "connect failed: " ) ) << signing.err.toStdString();
   EXPECT_TRUE( signing.err.contains( "operation 6f1c1e5e-0000-4000-8000-000000000001: failed" ) ) << signing.err.toStdString();

   QStringList args  = signArgs();
   args[0]           = "version";
   const Ran version = run( exe, args, "{\"autoflow_id\":345}", home.path() );
   EXPECT_TRUE( version.err.contains( "version 345: " ) ) << version.err.toStdString();
}

TEST_F( US_GmpSignCli, SelfTestChecksEveryFileOfTheManifest )
{
   const Ran none = run( exe, { "--self-test" }, "", home.path() );
   EXPECT_EQ( none.exitCode, 1 );
   EXPECT_TRUE( none.err.contains( "self-test failed: no bundle manifest at " ) ) << none.err.toStdString();

   QTemporaryDir bundle;
   ASSERT_TRUE( QDir().mkpath( bundle.filePath( "bin" ) ) );
   const QString copy = bundle.filePath( "bin/us_gmp_sign" );
   ASSERT_TRUE( QFile::copy( exe, copy ) );
   QFile( copy ).setPermissions( QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner );
   const auto write = []( const QString& path, const QByteArray& bytes )
   {
      QFile f( path );
      EXPECT_TRUE( f.open( QIODevice::WriteOnly ) );
      f.write( bytes );
   };
   const auto line = []( const QByteArray& bytes, const QByteArray& path )
   { return QCryptographicHash::hash( bytes, QCryptographicHash::Sha256 ).toHex() + "  " + path + "\n"; };
   write( bundle.filePath( "a.txt" ), "a" );
   write( bundle.filePath( "b.txt" ), "b" );

   const QString manifest = bundle.filePath( "manifest.sha256" );
   write( manifest, line( "a", "a.txt" ) + "\n" + line( "b", "b.txt" ) );
   const Ran passed = run( copy, { "--self-test" }, "", home.path() );
   EXPECT_EQ( passed.exitCode, 0 ) << passed.err.toStdString();
   EXPECT_TRUE( passed.out.startsWith( "self-test passed: 2 bundle files, 1 page, " ) ) << passed.out.toStdString();

   const QByteArray digest = QCryptographicHash::hash( "a", QCryptographicHash::Sha256 ).toHex();
   for ( const QByteArray& bad : { "\n" + line( "changed", "b.txt" ),
                                   line( "a", "missing.txt" ),
                                   line( "a", "bin/../a.txt" ),
                                   digest + " a.txt\n",
                                   digest.left( 63 ) + "  a.txt\n" } )
   {
      write( manifest, line( "a", "a.txt" ) + bad );
      const Ran r = run( copy, { "--self-test" }, "", home.path() );
      EXPECT_EQ( r.exitCode, 1 ) << bad.toStdString();
      EXPECT_TRUE( r.err.contains( "self-test failed: bundle file differs from its manifest: " ) ) << r.err.toStdString();
   }
}
} // namespace

TEST_F( US_GmpSignCli, SelfTestFailsWhenItCannotRender )
{
   QTemporaryDir bundle;
   ASSERT_TRUE( QDir().mkpath( bundle.filePath( "bin" ) ) );
   const QString copy = bundle.filePath( "bin/us_gmp_sign" );
   ASSERT_TRUE( QFile::copy( exe, copy ) );
   QFile manifest( bundle.filePath( "manifest.sha256" ) );
   ASSERT_TRUE( manifest.open( QIODevice::WriteOnly ) );
   manifest.write( QCryptographicHash::hash( "a", QCryptographicHash::Sha256 ).toHex() + "  a.txt\n" );
   manifest.close();
   QFile listed( bundle.filePath( "a.txt" ) );
   ASSERT_TRUE( listed.open( QIODevice::WriteOnly ) );
   listed.write( "a" );
   listed.close();

   QProcess            p;
   QProcessEnvironment env;
   env.insert( "PATH", "/usr/bin:/bin" );
   env.insert( "QT_QPA_PLATFORM", "offscreen" );
   env.insert( "HOME", home.path() );
   env.insert( "TMPDIR", bundle.filePath( "no-such-directory" ) );
   p.setProcessEnvironment( env );
   p.start( copy, { "--self-test" } );
   ASSERT_TRUE( p.waitForFinished( 60000 ) );
   EXPECT_EQ( p.exitCode(), 1 );
   EXPECT_TRUE( p.readAllStandardError().contains( "self-test failed: " ) );
   EXPECT_TRUE( p.readAllStandardOutput().isEmpty() );
}

TEST_F( US_GmpSignCli, VersionAndReassignNeedNoWorkDirectoryAndCheckTheirInput )
{
   QStringList args = signArgs();
   args.removeAt( args.indexOf( "--work-dir" ) + 1 );
   args.removeAll( "--work-dir" );
   for ( const QString& command : { QString( "version" ), QString( "reassign" ) } )
   {
      args[0]     = command;
      const Ran r = run( exe, args, "{\"autoflow_id\":\"345\"}", home.path() );
      EXPECT_EQ( r.exitCode, 5 ) << command.toStdString();
      EXPECT_EQ( onlyJson( r.out ).value( "result" ).toString(), QString( "invalid" ) );
   }
   args[0]     = "version";
   const Ran r = run( exe, args, "{\"autoflow_id\":345}", home.path() );
   EXPECT_EQ( r.exitCode, 6 ) << r.err.toStdString();
   EXPECT_EQ( onlyJson( r.out ).value( "result" ).toString(), QString( "failed" ) );
   EXPECT_FALSE( r.err.contains( "db-secret-value" ) );
   EXPECT_EQ( everything( home.path() ), QStringList() );

   args[0] = "unsign";
   EXPECT_EQ( run( exe, args, "{}", home.path() ).exitCode, 5 );
}
