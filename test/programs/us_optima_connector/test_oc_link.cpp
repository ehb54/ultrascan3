//! \file test_oc_link.cpp
//! US_LinkSsl's verified mode against openssl s_server: the configured CA and expected peer name
//! are enforced, status messages are framed across reads, and a command is written once.
#include "us_link_ssl.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QProcess>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <memory>

namespace
{
   QCoreApplication* app()
   {
      static int   argc = 1;
      static char  name[] = "test_oc_link";
      static char* argv[] = { name, nullptr };
      static QCoreApplication* a = QCoreApplication::instance() ? QCoreApplication::instance()
                                                                 : new QCoreApplication( argc, argv );
      return a;
   }

   bool run( const QString& dir, const QStringList& args )
   {
      QProcess p;
      p.setWorkingDirectory( dir );
      p.start( "openssl", args );
      return p.waitForFinished( 20000 ) && p.exitCode() == 0;
   }

   //! A CA, a server certificate for optima-test.local and 127.0.0.1, a client certificate, and a
   //! second CA that signed nothing here
   bool makeCerts( const QString& d )
   {
      const QStringList ec{ "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes" };
      QFile             ext( d + "/server.ext" );
      if ( !ext.open( QIODevice::WriteOnly ) )
         return false;
      ext.write( "subjectAltName=DNS:optima-test.local,IP:127.0.0.1\n" );
      ext.close();
      return run( d, QStringList{ "req", "-x509" } + ec + QStringList{ "-keyout", "ca.key", "-out", "ca.crt", "-days", "2", "-subj", "/CN=Test CA" } )
             && run( d, QStringList{ "req", "-x509" } + ec + QStringList{ "-keyout", "other.key", "-out", "other.crt", "-days", "2", "-subj", "/CN=Other CA" } )
             && run( d, QStringList{ "req" } + ec + QStringList{ "-keyout", "server.key", "-out", "server.csr", "-subj", "/CN=optima-test.local" } )
             && run( d, { "x509", "-req", "-in", "server.csr", "-CA", "ca.crt", "-CAkey", "ca.key", "-CAcreateserial", "-out",
                          "server.crt", "-days", "2", "-extfile", "server.ext" } )
             && run( d, QStringList{ "req" } + ec + QStringList{ "-keyout", "client.key", "-out", "client.csr", "-subj", "/CN=connector" } )
             && run( d, { "x509", "-req", "-in", "client.csr", "-CA", "ca.crt", "-CAkey", "ca.key", "-CAcreateserial", "-out",
                          "client.crt", "-days", "2" } );
   }

   int freePort()
   {
      QTcpServer s;
      s.listen( QHostAddress::LocalHost, 0 );
      return s.serverPort();
   }

   class LinkTest : public ::testing::Test
   {
      protected:
         QTemporaryDir             dir;
         std::unique_ptr<QProcess> server;
         int                       port{ 0 };

         void SetUp() override
         {
            app();
            if ( QStandardPaths::findExecutable( "openssl" ).isEmpty() )
               GTEST_SKIP() << "openssl is not installed";
            ASSERT_TRUE( makeCerts( dir.path() ) );
            port = freePort();
            server.reset( new QProcess );
            server->setWorkingDirectory( dir.path() );
            server->setProcessChannelMode( QProcess::SeparateChannels );
            server->start( "openssl", { "s_server", "-accept", QString::number( port ), "-cert", "server.crt", "-key",
                                        "server.key", "-CAfile", "ca.crt", "-Verify", "1", "-quiet" } );
            ASSERT_TRUE( server->waitForStarted( 5000 ) );
            // s_server listens shortly after it starts
            QElapsedTimer t;
            t.start();
            while ( t.elapsed() < 5000 )
            {
               QTcpSocket probe;
               probe.connectToHost( "127.0.0.1", port );
               if ( probe.waitForConnected( 200 ) )
               {
                  probe.abort();
                  break;
               }
            }
            // The probe used s_server's single connection slot; let it return to accepting
            QThreadSleep( 300 );
         }

         void TearDown() override
         {
            if ( server )
            {
               server->kill();
               server->waitForFinished( 3000 );
            }
         }

         static void QThreadSleep( int ms )
         {
            QElapsedTimer t;
            t.start();
            while ( t.elapsed() < ms )
               QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
         }

         Link::Trust trust( const QString& ca = "ca.crt", const QString& peer = "optima-test.local" )
         {
            Link::Trust t;
            t.caFile   = dir.filePath( ca );
            t.certFile = dir.filePath( "client.crt" );
            t.keyFile  = dir.filePath( "client.key" );
            t.peerName = peer;
            return t;
         }

         QByteArray serverReceived( int waitMs )
         {
            QElapsedTimer t;
            t.start();
            QByteArray got;
            while ( t.elapsed() < waitMs )
            {
               server->waitForReadyRead( 50 );
               got += server->readAllStandardOutput();
               if ( !got.isEmpty() )
                  break;
            }
            return got;
         }
   };
}

TEST_F( LinkTest, VerifiedSessionWritesTheCommandOnce )
{
   Link    link( trust() );
   QString reason;
   ASSERT_TRUE( link.trustError.isEmpty() ) << link.trustError.toStdString();
   ASSERT_TRUE( link.connectVerified( "127.0.0.1", port, 5000, reason ) ) << reason.toStdString();
   EXPECT_TRUE( link.isVerifiedSession() );
   QString note;
   EXPECT_EQ( link.writeCommand( "9\n", 3000, note ), Link::Delivered ) << note.toStdString();
   EXPECT_EQ( serverReceived( 3000 ), QByteArray( "9\n" ) );
}

TEST_F( LinkTest, StatusMessageSplitAcrossReadsIsParsed )
{
   Link    link( trust() );
   QString reason;
   ASSERT_TRUE( link.connectVerified( "127.0.0.1", port, 5000, reason ) ) << reason.toStdString();
   server->write( "{\"elapsedTime\":\"120\",\"omega2T\":\"1.2e10\",\"speed\":\"45000\",\"temp" );
   QThreadSleep( 300 );
   server->write( "erature\":\"20.0\",\"vacuum\":\"0\",\"stage\":\"2/3\",\"Running scan\":\"4\",\"Total scans\":\"9\"}\n" );
   QElapsedTimer t;
   t.start();
   while ( !link.lastStatusAt.isValid() && t.elapsed() < 5000 )
      QCoreApplication::processEvents( QEventLoop::AllEvents, 50 );
   EXPECT_TRUE( link.lastStatusAt.isValid() );
   EXPECT_EQ( link.current_stage, "2" );
   EXPECT_EQ( link.tot_stages, "3" );
   EXPECT_EQ( link.rpm, "45000" );
}

TEST_F( LinkTest, WrongPeerNameIsRefused )
{
   Link    link( trust( "ca.crt", "optima-other.local" ) );
   QString reason;
   EXPECT_FALSE( link.connectVerified( "127.0.0.1", port, 5000, reason ) );
   EXPECT_FALSE( link.isVerifiedSession() );
   EXPECT_FALSE( reason.isEmpty() );
   QString note;
   EXPECT_EQ( link.writeCommand( "9\n", 1000, note ), Link::NotSent );
}

TEST_F( LinkTest, UntrustedCaIsRefused )
{
   Link    link( trust( "other.crt" ) );
   QString reason;
   EXPECT_FALSE( link.connectVerified( "127.0.0.1", port, 5000, reason ) );
   EXPECT_FALSE( link.isVerifiedSession() );
}

TEST_F( LinkTest, MissingTrustMaterialIsReported )
{
   Link::Trust t = trust();
   t.keyFile     = dir.filePath( "absent.key" );
   Link    link( t );
   EXPECT_FALSE( link.trustError.isEmpty() );
   QString reason;
   EXPECT_FALSE( link.connectVerified( "127.0.0.1", port, 2000, reason ) );
}
