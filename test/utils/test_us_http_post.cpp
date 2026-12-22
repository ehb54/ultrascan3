//! \file test_us_http_post.cpp
#include "qt_test_base.h"
#include "us_http_post.h"

#include <QHostAddress>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPointer>
#include <QSslCertificate>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QTcpSocket>

// Every request goes to a server the test runs on 127.0.0.1, so no test needs
// outside network access. US_HttpPost has no timeout of its own, so a server
// that never answers is not tested.

namespace
{
// Self-signed P-256 certificate and key for the local HTTPS server, valid until 2126.
const char*   kServerKeyPem  = "-----BEGIN EC PRIVATE KEY-----\n"
                               "MHcCAQEEIGTFZ8PQjhBdyNr0o4zN5qzzrVa5+Tej4ogjtJfjjzfGoAoGCCqGSM49\n"
                               "AwEHoUQDQgAEt/EbyIdZWfi4eyXxeRN7T9o3wpFMvCI0vN/xtis0t85z0QDtBaO5\n"
                               "dciW+8eW4GabRcYuxOQv6H6jz9RH0Ufv2A==\n"
                               "-----END EC PRIVATE KEY-----\n";
const char*   kServerCertPem = "-----BEGIN CERTIFICATE-----\n"
                               "MIIBajCCARCgAwIBAgIUTCQfagSpcDiExRiBvt3s+fMqz2AwCgYIKoZIzj0EAwIw\n"
                               "GjEYMBYGA1UEAwwPdXMzLXRlc3Qtc2VydmVyMCAXDTI2MTIyMTIyNDgxNFoYDzIx\n"
                               "MjYxMTI3MjI0ODE0WjAaMRgwFgYDVQQDDA91czMtdGVzdC1zZXJ2ZXIwWTATBgcq\n"
                               "hkjOPQIBBggqhkjOPQMBBwNCAAS38RvIh1lZ+Lh7JfF5E3tP2jfCkUy8IjS83/G2\n"
                               "KzS3znPRAO0Fo7l1yJb7x5bgZptFxi7E5C/ofqPP1EfRR+/YozIwMDAdBgNVHQ4E\n"
                               "FgQUg9lRAre4bRQhdyumNYTZK8MIsnkwDwYDVR0TAQH/BAUwAwEB/zAKBggqhkjO\n"
                               "PQQDAgNIADBFAiApI+DtSGrtdZ4cBS7x0tlNqejzAOpzfibeIgu8hrKJuQIhALKi\n"
                               "DFUBrdAnE2OvbYZHV57mVdF9se28FRUHQS/GJNdg\n"
                               "-----END CERTIFICATE-----\n";

constexpr int kWaitMs = 5000;

//! One HTTP request as the server received it.
struct ReceivedRequest
{
      QByteArray                   requestLine;
      QMap<QByteArray, QByteArray> headers; //!< Names in lower case
      QByteArray                   body;
};

//! TCP server that answers each complete HTTP request with a fixed reply, or
//! closes the connection without replying. With tls set, it speaks HTTPS with
//! the self-signed certificate above.
class LocalHttpServer : public QTcpServer
{
   public:
      QByteArray             reply; //!< Raw bytes sent back for each request
      bool                   closeWithoutReply = false;
      bool                   tls               = false;
      QList<ReceivedRequest> requests;

      bool                   start()
      {
         connect( this, &QTcpServer::newConnection, this, &LocalHttpServer::acceptAll );
         return listen( QHostAddress::LocalHost, 0 );
      }

      QString url( const QString& path ) const
      {
         return QString( "%1://127.0.0.1:%2%3" ).arg( tls ? "https" : "http" ).arg( serverPort() ).arg( path );
      }

   protected:
      void incomingConnection( qintptr descriptor ) override
      {
         if ( !tls )
         {
            QTcpServer::incomingConnection( descriptor );
            return;
         }
         QSslSocket* socket = new QSslSocket( this );
         socket->setSocketDescriptor( descriptor );
         socket->setLocalCertificate( QSslCertificate( QByteArray( kServerCertPem ) ) );
         socket->setPrivateKey( QSslKey( QByteArray( kServerKeyPem ), QSsl::Ec ) );
         socket->setPeerVerifyMode( QSslSocket::VerifyNone );
         addPendingConnection( socket );
         socket->startServerEncryption();
      }

   private:
      QMap<QTcpSocket*, QByteArray> pending_;

      void                          acceptAll()
      {
         while ( hasPendingConnections() )
         {
            QTcpSocket* socket = nextPendingConnection();
            connect( socket, &QTcpSocket::readyRead, this, [this, socket]() { readFrom( socket ); } );
            if ( socket->bytesAvailable() > 0 )
            {
               readFrom( socket );
            }
         }
      }

      void readFrom( QTcpSocket* socket )
      {
         QByteArray& buffer = pending_[socket];
         buffer += socket->readAll();
         const int headerEnd = buffer.indexOf( "\r\n\r\n" );
         if ( headerEnd < 0 )
         {
            return;
         }
         ReceivedRequest         request;
         const QList<QByteArray> lines = buffer.left( headerEnd ).split( '\n' );
         request.requestLine           = lines.value( 0 ).trimmed();
         for ( int i = 1; i < lines.size(); ++i )
         {
            const int colon = lines[i].indexOf( ':' );
            request.headers.insert( lines[i].left( colon ).trimmed().toLower(), lines[i].mid( colon + 1 ).trimmed() );
         }
         const int length = request.headers.value( "content-length", "0" ).toInt();
         if ( buffer.size() < headerEnd + 4 + length )
         {
            return;
         }
         request.body = buffer.mid( headerEnd + 4, length );
         requests << request;
         pending_.remove( socket );
         if ( closeWithoutReply )
         {
            socket->disconnectFromHost();
            return;
         }
         socket->write( reply );
         socket->disconnectFromHost();
      }
};

QByteArray httpReply( const QByteArray& status, const QByteArray& body )
{
   return "HTTP/1.1 " + status + "\r\nContent-Type: text/plain\r\nContent-Length: " + QByteArray::number( body.size() ) +
          "\r\nConnection: close\r\n\r\n" + body;
}

//! A port on 127.0.0.1 with nothing listening on it.
quint16 closedPort()
{
   QTcpServer probe;
   probe.listen( QHostAddress::LocalHost, 0 );
   const quint16 port = probe.serverPort();
   probe.close();
   return port;
}

QString networkErrorPrefix( QNetworkReply::NetworkError error )
{
   return QString( "9-Network Error (%1): " ).arg( static_cast<int>( error ) );
}

class HttpPost : public QtTestBase
{
   protected:
      void SetUp() override
      {
         savedProxy_ = QNetworkProxy::applicationProxy();
         QNetworkProxy::setApplicationProxy( QNetworkProxy::NoProxy );
      }
      void TearDown() override
      {
         QNetworkProxy::setApplicationProxy( savedProxy_ );
      }

      //! Posts and waits until the object has deleted itself; returns the emitted responses.
      QStringList post( const QString& url, const QString& request )
      {
         QStringList           responses;
         QPointer<US_HttpPost> poster = new US_HttpPost( url, request );
         QObject::connect(
            poster, &US_HttpPost::US_Http_post_response, [&responses]( const QString& response ) { responses << response; } );
         deleted_ = QTest::qWaitFor( [&poster]() { return poster.isNull(); }, kWaitMs );
         delete poster; // only still alive when the wait failed
         return responses;
      }

      bool deleted_ = false;

   private:
      QNetworkProxy savedProxy_;
};

TEST_F( HttpPost, SendsTheRequestAsAFormEncodedPostToTheUrlPath )
{
   LocalHttpServer server;
   server.reply = httpReply( "200 OK", "0-ok" );
   ASSERT_TRUE( server.start() );

   post( server.url( "/register.php?mode=new" ), "firstname=Ann&lastname=O%27Neil" );

   ASSERT_EQ( 1, server.requests.size() );
   const ReceivedRequest& request = server.requests[0];
   EXPECT_EQ( QByteArray( "POST /register.php?mode=new HTTP/1.1" ), request.requestLine );
   EXPECT_EQ( QByteArray( "application/x-www-form-urlencoded" ), request.headers.value( "content-type" ) );
   EXPECT_EQ( QByteArray( "31" ), request.headers.value( "content-length" ) );
   EXPECT_EQ( "127.0.0.1:" + QByteArray::number( server.serverPort() ), request.headers.value( "host" ) );
   EXPECT_EQ( QByteArray( "firstname=Ann&lastname=O%27Neil" ), request.body );
}

TEST_F( HttpPost, SendsTheRequestTextAsLatin1Bytes )
{
   LocalHttpServer server;
   server.reply = httpReply( "200 OK", "" );
   ASSERT_TRUE( server.start() );

   post( server.url( "/" ), QString::fromUtf8( "city=Z\xc3\xbcrich" ) );

   ASSERT_EQ( 1, server.requests.size() );
   // U+00FC is the single Latin-1 byte 0xFC
   EXPECT_EQ( QByteArray( "city=Z\xfcrich" ), server.requests[0].body );
}

TEST_F( HttpPost, EmitsTheReplyBodyOnceAndDeletesItself )
{
   LocalHttpServer server;
   server.reply = httpReply( "200 OK", "0-registered-2026" );
   ASSERT_TRUE( server.start() );

   const QStringList responses = post( server.url( "/register.php" ), "a=1" );

   EXPECT_TRUE( deleted_ );
   EXPECT_EQ( QStringList{ "0-registered-2026" }, responses );
}

TEST_F( HttpPost, HttpErrorStatusEmitsOneNetworkErrorAndNoBody )
{
   LocalHttpServer server;
   server.reply = httpReply( "404 Not Found", "no such page" );
   ASSERT_TRUE( server.start() );

   const QStringList responses = post( server.url( "/missing.php" ), "a=1" );

   EXPECT_TRUE( deleted_ );
   ASSERT_EQ( 1, responses.size() );
   EXPECT_TRUE( responses[0].startsWith( networkErrorPrefix( QNetworkReply::ContentNotFoundError ) ) )
      << responses[0].toStdString();
   EXPECT_TRUE( responses[0].contains( "Not Found" ) ) << responses[0].toStdString();
   EXPECT_FALSE( responses[0].contains( "no such page" ) ) << responses[0].toStdString();
}

TEST_F( HttpPost, ServerErrorStatusEmitsOneNetworkError )
{
   LocalHttpServer server;
   server.reply = httpReply( "500 Internal Server Error", "" );
   ASSERT_TRUE( server.start() );

   const QStringList responses = post( server.url( "/register.php" ), "a=1" );

   EXPECT_TRUE( deleted_ );
   ASSERT_EQ( 1, responses.size() );
   EXPECT_TRUE( responses[0].startsWith( networkErrorPrefix( QNetworkReply::InternalServerError ) ) ) << responses[0].toStdString();
}

TEST_F( HttpPost, RefusedConnectionEmitsOneNetworkError )
{
   const QStringList responses = post( QString( "http://127.0.0.1:%1/register.php" ).arg( closedPort() ), "a=1" );

   EXPECT_TRUE( deleted_ );
   ASSERT_EQ( 1, responses.size() );
   EXPECT_TRUE( responses[0].startsWith( networkErrorPrefix( QNetworkReply::ConnectionRefusedError ) ) )
      << responses[0].toStdString();
}

TEST_F( HttpPost, ServerClosingBeforeReplyingEmitsOneNetworkError )
{
   LocalHttpServer server;
   server.closeWithoutReply = true;
   ASSERT_TRUE( server.start() );

   const QStringList responses = post( server.url( "/register.php" ), "a=1" );

   EXPECT_TRUE( deleted_ );
   EXPECT_FALSE( server.requests.isEmpty() );
   ASSERT_EQ( 1, responses.size() );
   EXPECT_TRUE( responses[0].startsWith( networkErrorPrefix( QNetworkReply::RemoteHostClosedError ) ) )
      << responses[0].toStdString();
}

TEST_F( HttpPost, AcceptsASelfSignedHttpsServer )
{
   if ( !QSslSocket::supportsSsl() )
   {
      GTEST_SKIP() << "Qt has no TLS backend here";
   }
   LocalHttpServer server;
   server.tls   = true;
   server.reply = httpReply( "200 OK", "0-secure" );
   ASSERT_TRUE( server.start() );

   const QStringList responses = post( server.url( "/register.php" ), "a=1" );

   EXPECT_TRUE( deleted_ );
   EXPECT_EQ( QStringList{ "0-secure" }, responses );
   ASSERT_EQ( 1, server.requests.size() );
   EXPECT_EQ( QByteArray( "a=1" ), server.requests[0].body );
}
} // namespace
