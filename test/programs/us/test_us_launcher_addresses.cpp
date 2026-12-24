//! \file test_us_launcher_addresses.cpp
// Opens the main window with a local HTTP proxy that records where each
// request was going and refuses it, so nothing leaves this computer.
#include "us3_gui_test_main.h"

#include <QAction>
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

#include "us.h"
#include "us_endpoints.h"
#include "us_win_data.h"

class TestLauncherAddresses : public QObject
{
      Q_OBJECT

      QTcpServer  proxy;
      QStringList destinations;

   private slots:
      void initTestCase()
      {
         connect( &proxy,
                  &QTcpServer::newConnection,
                  this,
                  [this]
                  {
                     auto socket = proxy.nextPendingConnection();
                     connect( socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater );
                     connect( socket,
                              &QTcpSocket::readyRead,
                              this,
                              [this, socket]
                              {
                                 if ( !socket->canReadLine() )
                                 {
                                    return;
                                 }
                                 destinations << QString::fromLatin1( socket->readLine().split( ' ' ).value( 1 ) );
                                 socket->readAll();
                                 socket->write( "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n" );
                                 socket->disconnectFromHost();
                              } );
                  } );
         QVERIFY( proxy.listen( QHostAddress::LocalHost ) );
         QNetworkProxy::setApplicationProxy( QNetworkProxy( QNetworkProxy::HttpProxy, "127.0.0.1", proxy.serverPort() ) );
      }

      void bothNoticeRequestsGoToTheNoticesFeed()
      {
         const QUrl    feed( US_Endpoints::notices() );
         const QString expected = QString( "%1:%2" ).arg( feed.host() ).arg( feed.port( 443 ) );

         if ( feed.host() == "localhost" )
         {
            QSKIP( "Qt uses no proxy for localhost. Configure US3_NOTICES_URL with another host name for this test." );
         }

         US_Settings::set_default_data_location( 1 );
         US_Win window;
         QTRY_COMPARE( destinations, QStringList( expected ) );

         QAction* show = nullptr;
         for ( auto action : window.findChildren<QAction*>() )
         {
            if ( action->text().remove( '&' ) == "Show Notices" )
            {
               show = action;
            }
         }
         QVERIFY( show );
         show->trigger();
         QTRY_COMPARE( destinations, QStringList( { expected, expected } ) );
      }

      void helpMenuOpensThePublicPages()
      {
         QMap<int, QString> pages;
         for ( auto entry = US_WinData::h; entry->index != US_WinData::HELP_END; entry++ )
         {
            if ( entry->type == US_WinData::URL )
            {
               pages[entry->index] = entry->url;
            }
         }
         const QMap<int, QString> expected = {
            { US_WinData::HELP_HOME, "https://ultrascan.aucsolutions.com/" },
            { US_WinData::HELP_UPGRADE, "https://ultrascan3.aucsolutions.com/download.php" },
            { US_WinData::HELP_LICENSE, "https://ultrascan.aucsolutions.com/license.php" },
         };
         QCOMPARE( pages, expected );
      }
};

US3_GUI_TEST_MAIN( TestLauncherAddresses )
#include "test_us_launcher_addresses.moc"
