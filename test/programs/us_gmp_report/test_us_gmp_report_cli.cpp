//! \file test_us_gmp_report_cli.cpp
// us_gmp_report as LIMS runs it: --version and --self-test of a bundle.
#include <gtest/gtest.h>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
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

Ran run( const QString& exe, const QStringList& args, const QString& home )
{
   QProcess            p;
   QProcessEnvironment env;
   env.insert( "PATH", "/usr/bin:/bin" );
   env.insert( "LANG", "C.UTF-8" );
   env.insert( "QT_QPA_PLATFORM", "offscreen" );
   env.insert( "HOME", home );
   p.setProcessEnvironment( env );
   p.start( exe, args );
   EXPECT_TRUE( p.waitForStarted() );
   p.closeWriteChannel();
   EXPECT_TRUE( p.waitForFinished( 60000 ) );
   return { p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1, p.readAllStandardOutput(), p.readAllStandardError() };
}

QByteArray sha256Of( const QString& path )
{
   QFile f( path );
   return f.open( QIODevice::ReadOnly ) ? QCryptographicHash::hash( f.readAll(), QCryptographicHash::Sha256 ).toHex()
                                        : QByteArray();
}

//! A bundle directory: bin/us_gmp_report, \a fonts under fonts/, and a manifest of them all.
QString makeBundle( const QString& root, const QStringList& fonts )
{
   EXPECT_TRUE( QDir().mkpath( root + "/bin" ) && QDir().mkpath( root + "/fonts" ) );
   const QString exe = root + "/bin/us_gmp_report";
   EXPECT_TRUE( QFile::copy( US_GMP_REPORT_EXE, exe ) );
   QFile( exe ).setPermissions( QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner );
   QByteArray manifest = sha256Of( exe ) + "  bin/us_gmp_report\n";
   for ( const QString& font : fonts )
   {
      const QString name = QFileInfo( font ).fileName();
      EXPECT_TRUE( QFile::copy( font, root + "/fonts/" + name ) );
      manifest += sha256Of( font ) + "  fonts/" + name.toUtf8() + "\n";
   }
   QFile f( root + "/manifest.sha256" );
   EXPECT_TRUE( f.open( QIODevice::WriteOnly ) );
   f.write( manifest );
   return exe;
}

class US_GmpReportCli : public ::testing::Test
{
   protected:
      void SetUp() override { ASSERT_TRUE( home.isValid() && bundle.isValid() ); }

      QTemporaryDir home, bundle;
};

TEST_F( US_GmpReportCli, VersionIsJsonWithApiAndBundleFormat )
{
   const Ran         r = run( US_GMP_REPORT_EXE, { "--version" }, home.path() );
   const QJsonObject o = QJsonDocument::fromJson( r.out ).object();
   EXPECT_EQ( r.exitCode, 0 );
   EXPECT_EQ( o.value( "api" ).toInt(), 1 );
   EXPECT_EQ( o.value( "bundle_format" ).toInt(), 1 );
   EXPECT_FALSE( o.value( "version" ).toString().isEmpty() );
}

TEST_F( US_GmpReportCli, SelfTestNeedsTheManifest )
{
   const Ran r = run( US_GMP_REPORT_EXE, { "--self-test" }, home.path() );
   EXPECT_NE( r.exitCode, 0 );
   EXPECT_TRUE( r.err.contains( "no bundle manifest" ) ) << r.err.toStdString();
}

TEST_F( US_GmpReportCli, SelfTestNeedsThePinnedFonts )
{
   const QString exe = makeBundle( bundle.path(), {} );
   const Ran     r   = run( exe, { "--self-test" }, home.path() );
   EXPECT_NE( r.exitCode, 0 );
   EXPECT_TRUE( r.err.contains( "the pinned font DejaVuSans.ttf is missing" ) ) << r.err.toStdString();
}

//! A one-section bundle in \a dir.
void writeBundle( const QString& dir )
{
   ASSERT_TRUE( QDir().mkpath( dir + "/assets" ) );
   QFile f( dir + "/bundle.json" );
   ASSERT_TRUE( f.open( QIODevice::WriteOnly ) );
   f.write( R"({"format":1,"metadata":{},"results":"{}","assets":[],)"
            R"("sections":[{"id":"report_title","instance":"","html":"<p>Report</p>"}]})" );
}

QJsonArray renderFontMissing( const QString& exe, const QString& work, const QString& home )
{
   const Ran r = run( exe, { "render", "--bundle", work + "/b", "--output", work + "/out.pdf" }, home );
   EXPECT_EQ( r.exitCode, 0 ) << r.out.toStdString() << r.err.toStdString();
   return QJsonDocument::fromJson( r.out ).object().value( "font_missing" ).toArray();
}

TEST_F( US_GmpReportCli, RenderNamesThePinnedFontsItCouldNotLoad )
{
   QTemporaryDir work;
   writeBundle( work.path() + "/b" );
   // The build tree holds no fonts.
   EXPECT_EQ( renderFontMissing( US_GMP_REPORT_EXE, work.path(), home.path() ),
              QJsonArray( { "DejaVuSans.ttf", "DejaVuSansMono.ttf" } ) );
#ifdef US3_TEST_DEJAVU_DIR
   const QString exe = makeBundle( bundle.path(), { US3_TEST_DEJAVU_DIR "/DejaVuSans.ttf", US3_TEST_DEJAVU_DIR "/DejaVuSansMono.ttf" } );
   EXPECT_EQ( renderFontMissing( exe, work.path(), home.path() ), QJsonArray() );
#endif
}

#ifdef US3_TEST_DEJAVU_DIR
TEST_F( US_GmpReportCli, SelfTestRendersAndComposesASampleReport )
{
   const QString exe = makeBundle( bundle.path(), { US3_TEST_DEJAVU_DIR "/DejaVuSans.ttf", US3_TEST_DEJAVU_DIR "/DejaVuSansMono.ttf" } );
   const Ran     r   = run( exe, { "--self-test" }, home.path() );
   EXPECT_EQ( r.exitCode, 0 ) << r.err.toStdString();
   EXPECT_TRUE( r.out.startsWith( "self-test passed: 3 bundle files, standard 1 page, custom 2 pages" ) ) << r.out.toStdString();
#ifdef US3_EXPECT_BASE_PDF
   EXPECT_TRUE( r.out.contains( "composed 3 pages, formats rerender,base-pdf-v1" ) ) << r.out.toStdString();
#endif

   // A changed file fails it.
   QFile font( bundle.path() + "/fonts/DejaVuSans.ttf" );
   ASSERT_TRUE( font.open( QIODevice::Append ) );
   font.write( "x" );
   font.close();
   const Ran changed = run( exe, { "--self-test" }, home.path() );
   EXPECT_NE( changed.exitCode, 0 );
   EXPECT_TRUE( changed.err.contains( "fonts/DejaVuSans.ttf" ) ) << changed.err.toStdString();
}
#endif
} // namespace
