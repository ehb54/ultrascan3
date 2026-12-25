//! \file test_us_link_ssl.cpp
#include "qt_test_base.h"
#include "us_link_ssl.h"
#include "us_settings.h"

#include <QAtomicInt>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHostAddress>
#include <QMutex>
#include <QMutexLocker>
#include <QSemaphore>
#include <QSslCertificate>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QThread>

// Link talks to the Optima's TLS message port with blocking waits, so the
// test's stand-in instrument runs on its own thread, on 127.0.0.1. The
// 15 s / 30 s waits of connectToServer() are not waited out; the silent-server
// case uses connectToServer_init_check(), whose waits are 3 s.

namespace
{
// Self-signed P-256 certificates and keys, valid until 2126: one for the
// instrument and one placed where Link looks for the client's files.
const char*      kServerKeyPem  = "-----BEGIN EC PRIVATE KEY-----\n"
                                  "MHcCAQEEIGTFZ8PQjhBdyNr0o4zN5qzzrVa5+Tej4ogjtJfjjzfGoAoGCCqGSM49\n"
                                  "AwEHoUQDQgAEt/EbyIdZWfi4eyXxeRN7T9o3wpFMvCI0vN/xtis0t85z0QDtBaO5\n"
                                  "dciW+8eW4GabRcYuxOQv6H6jz9RH0Ufv2A==\n"
                                  "-----END EC PRIVATE KEY-----\n";
const char*      kServerCertPem = "-----BEGIN CERTIFICATE-----\n"
                                  "MIIBajCCARCgAwIBAgIUTCQfagSpcDiExRiBvt3s+fMqz2AwCgYIKoZIzj0EAwIw\n"
                                  "GjEYMBYGA1UEAwwPdXMzLXRlc3Qtc2VydmVyMCAXDTI2MTIyMTIyNDgxNFoYDzIx\n"
                                  "MjYxMTI3MjI0ODE0WjAaMRgwFgYDVQQDDA91czMtdGVzdC1zZXJ2ZXIwWTATBgcq\n"
                                  "hkjOPQIBBggqhkjOPQMBBwNCAAS38RvIh1lZ+Lh7JfF5E3tP2jfCkUy8IjS83/G2\n"
                                  "KzS3znPRAO0Fo7l1yJb7x5bgZptFxi7E5C/ofqPP1EfRR+/YozIwMDAdBgNVHQ4E\n"
                                  "FgQUg9lRAre4bRQhdyumNYTZK8MIsnkwDwYDVR0TAQH/BAUwAwEB/zAKBggqhkjO\n"
                                  "PQQDAgNIADBFAiApI+DtSGrtdZ4cBS7x0tlNqejzAOpzfibeIgu8hrKJuQIhALKi\n"
                                  "DFUBrdAnE2OvbYZHV57mVdF9se28FRUHQS/GJNdg\n"
                                  "-----END CERTIFICATE-----\n";
const char*      kClientKeyPem  = "-----BEGIN EC PRIVATE KEY-----\n"
                                  "MHcCAQEEIGGFpNLAnTAaO5mKIXUA91NHbkJ6aRiOknP4HW3GU3svoAoGCCqGSM49\n"
                                  "AwEHoUQDQgAErZPdRWlYkFhNQAX/iv0QnpNWWbIedK6bI3c5t1HO1wmuO8590Yeb\n"
                                  "eZ31Ch5LhPYIOIg97ognrCPwxsh/WHaDlg==\n"
                                  "-----END EC PRIVATE KEY-----\n";
const char*      kClientCertPem = "-----BEGIN CERTIFICATE-----\n"
                                  "MIIBajCCARCgAwIBAgIUG0qPshEJ40CcDz9npq7yaXZnLBEwCgYIKoZIzj0EAwIw\n"
                                  "GjEYMBYGA1UEAwwPdXMzLXRlc3QtY2xpZW50MCAXDTI2MTIyMTIyNDgxNFoYDzIx\n"
                                  "MjYxMTI3MjI0ODE0WjAaMRgwFgYDVQQDDA91czMtdGVzdC1jbGllbnQwWTATBgcq\n"
                                  "hkjOPQIBBggqhkjOPQMBBwNCAAStk91FaViQWE1ABf+K/RCek1ZZsh50rpsjdzm3\n"
                                  "Uc7XCa47zn3Rh5t5nfUKHkuE9gg4iD3uiCesI/DGyH9YdoOWozIwMDAdBgNVHQ4E\n"
                                  "FgQUvgBfT/Cltni1ow2xTcompZLWLXMwDwYDVR0TAQH/BAUwAwEB/zAKBggqhkjO\n"
                                  "PQQDAgNIADBFAiBAC2l3iCD6RZVxJ9zvToDBbmroqu4KlnR1dp/k7YpgtgIhANCq\n"
                                  "707aEp2ivVoy4mTAbVPR8QZB8D90+pTE7z+XwEP7\n"
                                  "-----END CERTIFICATE-----\n";

constexpr int    kWaitMs = 5000;

//! A status message as the Optima sends it.
const QByteArray kStatus = "{\"elapsedTime\":\"01:02:03\",\"omega2T\":\"1.234e+10\",\"speed\":\"45000\","
                           "\"temperature\":\"20.0\",\"vacuum\":\"0.5\",\"stage\":\"2/5\","
                           "\"Running scan\":\"7\",\"Total scans\":\"30\"}";

//! TCP server that hands over the descriptor of the first connection.
class DescriptorServer : public QTcpServer
{
   public:
      qintptr descriptor = -1;

   protected:
      void incomingConnection( qintptr socketDescriptor ) override
      {
         if ( descriptor < 0 )
         {
            descriptor = socketDescriptor;
         }
      }
};

//! Stand-in for the Optima message port, run on its own thread. It accepts one
//! TLS connection, asks for a client certificate, sends the greeting, then
//! either closes or keeps reading what the client sends until the client
//! disconnects, the test calls finish(), or 5 s pass.
class OptimaPeer : public QThread
{
   public:
      QByteArray greeting;
      bool       closeAfterGreeting = false;
      bool       plainTcp           = false; //!< Send the greeting without TLS

      ~OptimaPeer() override
      {
         finish(); // also when an assertion ended the test early
      }

      quint16 port() const
      {
         return port_;
      }
      bool waitListening()
      {
         return listening_.tryAcquire( 1, kWaitMs );
      }
      void finish()
      {
         stop_.storeRelaxed( 1 );
         wait( kWaitMs + 1000 );
      }
      QByteArray received() const
      {
         QMutexLocker lock( &mutex_ );
         return received_;
      }
      QSslCertificate clientCertificate() const
      {
         QMutexLocker lock( &mutex_ );
         return clientCert_;
      }
      bool encrypted() const
      {
         QMutexLocker lock( &mutex_ );
         return encrypted_;
      }

   protected:
      void run() override
      {
         DescriptorServer server;
         server.listen( QHostAddress::LocalHost, 0 );
         port_ = server.serverPort();
         listening_.release();
         if ( !server.waitForNewConnection( kWaitMs ) || server.descriptor < 0 )
         {
            return;
         }
         QSslSocket socket;
         socket.setSocketDescriptor( server.descriptor );
         if ( plainTcp )
         {
            socket.write( greeting );
            socket.waitForBytesWritten( kWaitMs );
            socket.disconnectFromHost();
            if ( socket.state() != QAbstractSocket::UnconnectedState )
            {
               socket.waitForDisconnected( kWaitMs );
            }
            return;
         }
         socket.setLocalCertificate( QSslCertificate( QByteArray( kServerCertPem ) ) );
         socket.setPrivateKey( QSslKey( QByteArray( kServerKeyPem ), QSsl::Ec ) );
         socket.setPeerVerifyMode( QSslSocket::QueryPeer );
         socket.startServerEncryption();
         if ( !socket.waitForEncrypted( kWaitMs ) )
         {
            return;
         }
         {
            QMutexLocker lock( &mutex_ );
            encrypted_  = true;
            clientCert_ = socket.peerCertificate();
         }
         if ( !greeting.isEmpty() )
         {
            socket.write( greeting );
            socket.waitForBytesWritten( kWaitMs );
         }
         if ( closeAfterGreeting )
         {
            socket.disconnectFromHost();
            if ( socket.state() != QAbstractSocket::UnconnectedState )
            {
               socket.waitForDisconnected( kWaitMs );
            }
            return;
         }
         QElapsedTimer timer;
         timer.start();
         while ( stop_.loadRelaxed() == 0 && timer.elapsed() < kWaitMs && socket.state() == QAbstractSocket::ConnectedState )
         {
            if ( socket.waitForReadyRead( 50 ) )
            {
               QMutexLocker lock( &mutex_ );
               received_ += socket.readAll();
            }
         }
      }

   private:
      QSemaphore      listening_;
      quint16         port_ = 0;
      QAtomicInt      stop_{ 0 };
      mutable QMutex  mutex_;
      QByteArray      received_;
      QSslCertificate clientCert_;
      bool            encrypted_ = false;
};

//! A port on 127.0.0.1 with nothing listening on it.
quint16 closedPort()
{
   QTcpServer probe;
   probe.listen( QHostAddress::LocalHost, 0 );
   const quint16 port = probe.serverPort();
   probe.close();
   return port;
}

bool writeFile( const QString& path, const char* text )
{
   QFile file( path );
   return file.open( QIODevice::WriteOnly ) && file.write( text ) == qint64( qstrlen( text ) );
}

class LinkSsl : public QtTestBase
{
   protected:
      void SetUp() override
      {
         if ( !QSslSocket::supportsSsl() )
         {
            GTEST_SKIP() << "Qt has no TLS backend here";
         }
      }

      //! Starts the peer and returns once it listens.
      static void start( OptimaPeer& peer )
      {
         peer.start();
         ASSERT_TRUE( peer.waitListening() );
      }
};

TEST_F( LinkSsl, ConnectSucceedsOnceTheInstrumentSendsItsFirstMessage )
{
   OptimaPeer peer;
   peer.greeting = kStatus;
   start( peer );
   Link link( "optima" );

   EXPECT_TRUE( link.connectToServer( "127.0.0.1", peer.port() ) );

   EXPECT_TRUE( link.connected_itself );
   link.disconnectFromServer();
   peer.finish();
}

TEST_F( LinkSsl, StatusMessageFillsTheStatusFields )
{
   OptimaPeer peer;
   peer.greeting = kStatus;
   start( peer );
   Link link( "optima" );

   ASSERT_TRUE( link.connectToServer_init_check( "127.0.0.1", peer.port() ) );

   EXPECT_EQ( "01:02:03", link.elapsedTime );
   EXPECT_EQ( "1.234e+10", link.omega2T );
   EXPECT_EQ( "45000", link.rpm );
   EXPECT_EQ( "20.0", link.temperature );
   EXPECT_EQ( "0.5", link.vacuum );
   EXPECT_EQ( "2", link.current_stage );
   EXPECT_EQ( "5", link.tot_stages );
   EXPECT_EQ( "7", link.running_scans );
   EXPECT_EQ( "30", link.tot_scans );
   link.disconnectFromServer();
   peer.finish();
}

TEST_F( LinkSsl, StageWithoutTotalGivesTheCurrentStageAndAnEmptyTotal )
{
   OptimaPeer peer;
   peer.greeting = QByteArray( kStatus ).replace( "\"2/5\"", "\"3\"" );
   start( peer );
   Link link( "optima" );

   ASSERT_TRUE( link.connectToServer_init_check( "127.0.0.1", peer.port() ) );

   EXPECT_EQ( "3", link.current_stage );
   EXPECT_EQ( "", link.tot_stages );
   EXPECT_EQ( "45000", link.rpm );
   link.disconnectFromServer();
   peer.finish();
}

TEST_F( LinkSsl, ByteFFBetweenJsonTokensIsReadAsSpace )
{
   OptimaPeer peer;
   peer.greeting = QByteArray( kStatus ).replace( "\"speed\":", "\xff\"speed\":\xff" );
   start( peer );
   Link link( "optima" );

   ASSERT_TRUE( link.connectToServer_init_check( "127.0.0.1", peer.port() ) );

   EXPECT_EQ( "45000", link.rpm );
   EXPECT_EQ( "01:02:03", link.elapsedTime );
   link.disconnectFromServer();
   peer.finish();
}

TEST_F( LinkSsl, MessageMissingAFieldLeavesTheStatusFieldsUnchanged )
{
   OptimaPeer peer;
   peer.greeting = QByteArray( kStatus ).replace( "\"vacuum\":\"0.5\",", "" );
   start( peer );
   Link link( "optima" );

   ASSERT_TRUE( link.connectToServer_init_check( "127.0.0.1", peer.port() ) );

   EXPECT_TRUE( link.connected_itself );
   EXPECT_EQ( "", link.rpm );
   EXPECT_EQ( "", link.current_stage );
   EXPECT_EQ( "", link.tot_stages );
   link.disconnectFromServer();
   peer.finish();
}

TEST_F( LinkSsl, NonJsonMessageLeavesTheStatusFieldsUnchanged )
{
   OptimaPeer peer;
   peer.greeting = "OPTIMA READY\n";
   start( peer );
   Link link( "optima" );

   ASSERT_TRUE( link.connectToServer_init_check( "127.0.0.1", peer.port() ) );

   EXPECT_TRUE( link.connected_itself );
   EXPECT_EQ( "", link.rpm );
   EXPECT_EQ( "", link.elapsedTime );
   link.disconnectFromServer();
   peer.finish();
}

TEST_F( LinkSsl, StopAndSkipSendTheirOneDigitCommands )
{
   OptimaPeer peer;
   peer.greeting = kStatus;
   start( peer );
   Link link( "optima" );
   ASSERT_TRUE( link.connectToServer_init_check( "127.0.0.1", peer.port() ) );

   link.stopOptima();
   link.skipOptimaStage();

   EXPECT_TRUE( QTest::qWaitFor( [&peer]() { return peer.received().size() >= 4; }, kWaitMs ) );
   EXPECT_EQ( QByteArray( "9\n6\n" ), peer.received() );
   link.disconnectFromServer();
   peer.finish();
}

TEST_F( LinkSsl, PresentsTheClientCertificateNamedByTheAlias )
{
   // "  Optima   One " -> simplified "Optima One" -> no spaces "OptimaOne" -> lower case
   const QString dir = US_Settings::etcDir() + "/optima/";
   ASSERT_TRUE( QDir().mkpath( dir ) );
   ASSERT_TRUE( writeFile( dir + "optimaone.key", kClientKeyPem ) );
   ASSERT_TRUE( writeFile( dir + "optimaone.pem", kClientCertPem ) );
   OptimaPeer peer;
   peer.greeting = kStatus;
   start( peer );
   Link link( "  Optima   One " );

   ASSERT_TRUE( link.connectToServer_init_check( "127.0.0.1", peer.port() ) );

   EXPECT_TRUE( peer.encrypted() );
   EXPECT_EQ( QSslCertificate( QByteArray( kClientCertPem ) ), peer.clientCertificate() );
   link.disconnectFromServer();
   peer.finish();
}

TEST_F( LinkSsl, ConnectsWithoutAClientCertificateWhenTheFilesAreMissing )
{
   OptimaPeer peer;
   peer.greeting = kStatus;
   start( peer );
   Link link( "no such optima" );

   ASSERT_TRUE( link.connectToServer_init_check( "127.0.0.1", peer.port() ) );

   EXPECT_TRUE( peer.encrypted() );
   EXPECT_TRUE( peer.clientCertificate().isNull() );
   link.disconnectFromServer();
   peer.finish();
}

TEST_F( LinkSsl, RefusedConnectionFails )
{
   Link link( "optima" );

   EXPECT_FALSE( link.connectToServer( "127.0.0.1", closedPort() ) );
   EXPECT_FALSE( link.connected_itself );
}

TEST_F( LinkSsl, InitCheckOnARefusedConnectionFails )
{
   Link link( "optima" );

   EXPECT_FALSE( link.connectToServer_init_check( "127.0.0.1", closedPort() ) );
   EXPECT_FALSE( link.connected_itself );
}

TEST_F( LinkSsl, ServerWithoutTlsFails )
{
   OptimaPeer peer;
   peer.plainTcp = true;
   peer.greeting = "HTTP/1.1 400 Bad Request\r\n\r\n";
   start( peer );
   Link link( "optima" );

   EXPECT_FALSE( link.connectToServer_init_check( "127.0.0.1", peer.port() ) );
   EXPECT_FALSE( link.connected_itself );
   peer.finish();
}

TEST_F( LinkSsl, ServerClosingAfterTheHandshakeFailsAndMarksTheLinkDisconnected )
{
   OptimaPeer peer;
   peer.closeAfterGreeting = true;
   start( peer );
   Link link( "optima" );

   EXPECT_FALSE( link.connectToServer( "127.0.0.1", peer.port() ) );

   EXPECT_FALSE( link.connected_itself );
   EXPECT_TRUE( QTest::qWaitFor( [&link]() { return link.disconnected_itself; }, kWaitMs ) );
   peer.finish();
}

TEST_F( LinkSsl, ServerClosingAfterAMessageMarksTheLinkDisconnected )
{
   OptimaPeer peer;
   peer.greeting           = kStatus;
   peer.closeAfterGreeting = true;
   start( peer );
   Link link( "optima" );

   EXPECT_TRUE( link.connectToServer_init_check( "127.0.0.1", peer.port() ) );

   EXPECT_TRUE( QTest::qWaitFor( [&link]() { return link.disconnected_itself; }, kWaitMs ) );
   EXPECT_EQ( "45000", link.rpm );
   peer.finish();
}

TEST_F( LinkSsl, InitCheckFailsWhenTheInstrumentStaysSilent )
{
   OptimaPeer peer;
   start( peer );
   Link link( "optima" );

   EXPECT_FALSE( link.connectToServer_init_check( "127.0.0.1", peer.port() ) );

   EXPECT_TRUE( peer.encrypted() );
   EXPECT_FALSE( link.connected_itself );
   EXPECT_FALSE( link.disconnected_itself );
   link.disconnectFromServer();
   peer.finish();
}
} // namespace
