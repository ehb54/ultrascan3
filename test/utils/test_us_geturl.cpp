//! \file test_us_geturl.cpp
#include "qt_test_base.h"
#include "us_geturl.h"

#include <QHostAddress>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>

// Every request goes to a server the test runs on 127.0.0.1, so no test needs
// outside network access. US_GetUrl has no timeout of its own, so a server
// that never answers is not tested.

namespace
{
constexpr int kWaitMs = 5000;

//! TCP server that answers each complete HTTP request head with a fixed reply,
//! or closes the connection without replying, and keeps the request heads.
class LocalHttpServer : public QTcpServer
{
   public:
      QByteArray        reply; //!< Raw bytes sent back for each request
      bool              closeWithoutReply = false;
      QList<QByteArray> requestHeads; //!< Everything before the blank line

      bool              start()
      {
         connect( this, &QTcpServer::newConnection, this, &LocalHttpServer::acceptAll );
         return listen( QHostAddress::LocalHost, 0 );
      }

      QString url( const QString& path ) const
      {
         return QString( "http://127.0.0.1:%1%2" ).arg( serverPort() ).arg( path );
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
         requestHeads << buffer.left( headerEnd );
         pending_.remove( socket );
         if ( !closeWithoutReply )
         {
            socket->write( reply );
         }
         socket->disconnectFromHost();
      }
};

QByteArray httpReply( const QByteArray& status, const QByteArray& body )
{
   return "HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number( body.size() ) +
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

class GetUrl : public QtTestBase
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

      //! Starts a GET and waits for the given number of downloaded() signals in total.
      static bool getAndWait( US_GetUrl& getter, QSignalSpy& spy, const QString& url, int total )
      {
         getter.get( url );
         return QTest::qWaitFor( [&spy, total]() { return spy.count() >= total; }, kWaitMs );
      }

   private:
      QNetworkProxy savedProxy_;
};

TEST_F( GetUrl, SendsAGetRequestForTheUrlPathAndQuery )
{
   LocalHttpServer server;
   server.reply = httpReply( "200 OK", "[]" );
   ASSERT_TRUE( server.start() );
   US_GetUrl  getter;
   QSignalSpy spy( &getter, &US_GetUrl::downloaded );

   ASSERT_TRUE( getAndWait( getter, spy, server.url( "/notices.json?rev=7" ), 1 ) );

   ASSERT_EQ( 1, server.requestHeads.size() );
   const QList<QByteArray> lines = server.requestHeads[0].split( '\n' );
   EXPECT_EQ( QByteArray( "GET /notices.json?rev=7 HTTP/1.1" ), lines[0].trimmed() );
   const QByteArray host     = "host: 127.0.0.1:" + QByteArray::number( server.serverPort() );
   bool             hostSeen = false;
   for ( const QByteArray& line : lines )
   {
      hostSeen = hostSeen || line.trimmed().toLower() == host;
   }
   EXPECT_TRUE( hostSeen ) << server.requestHeads[0].toStdString();
}

TEST_F( GetUrl, SuccessfulReplyBodyIsTheDownloadedData )
{
   const QByteArray body( "[{\"type\":\"info\",\"message\":\"hello\"}]\n\x01\xff" );
   LocalHttpServer  server;
   server.reply = httpReply( "200 OK", body );
   ASSERT_TRUE( server.start() );
   US_GetUrl  getter;
   QSignalSpy spy( &getter, &US_GetUrl::downloaded );

   ASSERT_TRUE( getAndWait( getter, spy, server.url( "/notices.json" ), 1 ) );

   EXPECT_EQ( 1, spy.count() );
   EXPECT_EQ( body, getter.downloadedData() );
}

TEST_F( GetUrl, HttpErrorStatusLeavesTheDownloadedDataEmpty )
{
   LocalHttpServer server;
   server.reply = httpReply( "404 Not Found", "<html>missing</html>" );
   ASSERT_TRUE( server.start() );
   US_GetUrl  getter;
   QSignalSpy spy( &getter, &US_GetUrl::downloaded );

   ASSERT_TRUE( getAndWait( getter, spy, server.url( "/notices.json" ), 1 ) );

   EXPECT_EQ( 1, spy.count() );
   EXPECT_TRUE( getter.downloadedData().isEmpty() ) << getter.downloadedData().toStdString();
}

TEST_F( GetUrl, RefusedConnectionSignalsWithEmptyData )
{
   US_GetUrl  getter;
   QSignalSpy spy( &getter, &US_GetUrl::downloaded );

   ASSERT_TRUE( getAndWait( getter, spy, QString( "http://127.0.0.1:%1/notices.json" ).arg( closedPort() ), 1 ) );

   EXPECT_EQ( 1, spy.count() );
   EXPECT_TRUE( getter.downloadedData().isEmpty() );
}

TEST_F( GetUrl, ServerClosingWithoutReplySignalsWithEmptyData )
{
   LocalHttpServer server;
   server.closeWithoutReply = true;
   ASSERT_TRUE( server.start() );
   US_GetUrl  getter;
   QSignalSpy spy( &getter, &US_GetUrl::downloaded );

   ASSERT_TRUE( getAndWait( getter, spy, server.url( "/notices.json" ), 1 ) );

   EXPECT_FALSE( server.requestHeads.isEmpty() );
   EXPECT_EQ( 1, spy.count() );
   EXPECT_TRUE( getter.downloadedData().isEmpty() );
}

TEST_F( GetUrl, EachGetSignalsOnceAndReplacesTheEarlierData )
{
   LocalHttpServer first;
   first.reply = httpReply( "200 OK", "first" );
   ASSERT_TRUE( first.start() );
   LocalHttpServer second;
   second.reply = httpReply( "200 OK", "second" );
   ASSERT_TRUE( second.start() );
   US_GetUrl  getter;
   QSignalSpy spy( &getter, &US_GetUrl::downloaded );

   ASSERT_TRUE( getAndWait( getter, spy, first.url( "/a" ), 1 ) );
   EXPECT_EQ( QByteArray( "first" ), getter.downloadedData() );
   ASSERT_TRUE( getAndWait( getter, spy, second.url( "/b" ), 2 ) );
   EXPECT_EQ( QByteArray( "second" ), getter.downloadedData() );

   // A further request that has finished shows any duplicate signal from the second one
   ASSERT_TRUE( getAndWait( getter, spy, first.url( "/c" ), 3 ) );
   EXPECT_EQ( 3, spy.count() );
}

TEST_F( GetUrl, FinishedRepliesAreFreed )
{
   LocalHttpServer server;
   server.reply = httpReply( "200 OK", "[]" );
   ASSERT_TRUE( server.start() );
   US_GetUrl  getter;
   QSignalSpy spy( &getter, &US_GetUrl::downloaded );

   ASSERT_TRUE( getAndWait( getter, spy, server.url( "/notices.json" ), 1 ) );

   // Replies are children of the manager until deleted
   EXPECT_TRUE( QTest::qWaitFor( [&getter]() { return getter.manager->findChildren<QNetworkReply*>().isEmpty(); }, kWaitMs ) );
}

TEST_F( GetUrl, ManagerIsFreedWithTheGetter )
{
   QPointer<QNetworkAccessManager> manager;
   {
      US_GetUrl getter;
      manager = getter.manager;
      ASSERT_FALSE( manager.isNull() );
   }
   EXPECT_TRUE( manager.isNull() );
   delete manager.data(); // only still alive when the expectation failed
}
} // namespace
