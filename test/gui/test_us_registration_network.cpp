//! \file test_us_registration_network.cpp
// Drives the registration windows against a local HTTPS server that stands in
// for the registration website. Requests reach it through an HTTP proxy
// setting, so the configured addresses and TLS checks stay in use.

#include "us3_gui_test_main.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkProxy>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <functional>
#include <memory>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509v3.h>

#include "us_endpoints.h"
#include "us_license.h"
#include "us_notify.h"
#include "us_registration_dialog.h"

namespace
{
const QUrl       website_url( US_Endpoints::registrationOrigin() );
const QByteArray host = website_url.host().toLatin1();

struct Identity
{
      QSslCertificate certificate;
      QSslKey         key;
};

QByteArray pem( const std::function<int( BIO* )>& write )
{
   std::unique_ptr<BIO, decltype( &BIO_free )> bio( BIO_new( BIO_s_mem() ), BIO_free );
   write( bio.get() );
   char*      data = nullptr;
   const long size = BIO_get_mem_data( bio.get(), &data );
   return QByteArray( data, int( size ) );
}

// A throwaway certificate for this run, so no private key is stored.
Identity makeIdentity()
{
   std::unique_ptr<EVP_PKEY, decltype( &EVP_PKEY_free )> key( EVP_RSA_gen( 2048 ), EVP_PKEY_free );
   std::unique_ptr<X509, decltype( &X509_free )>         cert( X509_new(), X509_free );
   X509_set_version( cert.get(), 2 );
   ASN1_INTEGER_set( X509_get_serialNumber( cert.get() ), 1 );
   X509_gmtime_adj( X509_getm_notBefore( cert.get() ), -86400 );
   X509_gmtime_adj( X509_getm_notAfter( cert.get() ), 86400 );
   X509_set_pubkey( cert.get(), key.get() );
   std::unique_ptr<X509_NAME, decltype( &X509_NAME_free )> name( X509_NAME_new(), X509_NAME_free );
   X509_NAME_add_entry_by_txt(
      name.get(), "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>( host.constData() ), -1, -1, 0 );
   X509_set_subject_name( cert.get(), name.get() );
   X509_set_issuer_name( cert.get(), name.get() );
   const QByteArray san       = "DNS:" + host;
   auto             extension = X509V3_EXT_conf_nid( nullptr, nullptr, NID_subject_alt_name, san.constData() );
   X509_add_ext( cert.get(), extension, -1 );
   X509_EXTENSION_free( extension );
   X509_sign( cert.get(), key.get(), EVP_sha256() );
   return { QSslCertificate( pem( [&]( BIO* b ) { return PEM_write_bio_X509( b, cert.get() ); } ) ),
            QSslKey(
               pem( [&]( BIO* b ) { return PEM_write_bio_PrivateKey( b, key.get(), nullptr, nullptr, 0, nullptr, nullptr ); } ),
               QSsl::Rsa ) };
}

// An HTTP proxy that answers every tunnelled HTTPS request itself.
class Website : public QTcpServer
{
   public:
      struct Request
      {
            QString    path;
            QByteArray body;
      };
      struct Answer
      {
            int        status = 200;
            QByteArray body;
      };

      explicit Website( const Identity& id ) : identity( id )
      {
      }

      int count( const QString& path ) const
      {
         int found = 0;
         for ( const auto& r : requests )
         {
            found += r.path == path;
         }
         return found;
      }

      QByteArray last( const QString& path ) const
      {
         for ( int i = requests.size() - 1; i >= 0; i-- )
         {
            if ( requests[i].path == path )
            {
               return requests[i].body;
            }
         }
         return {};
      }

      QList<Request>        requests;
      QMap<QString, Answer> answers;

   protected:
      void incomingConnection( qintptr descriptor ) override
      {
         auto socket = new QSslSocket( this );
         socket->setSocketDescriptor( descriptor );
         socket->setLocalCertificate( identity.certificate );
         socket->setPrivateKey( identity.key );
         auto buffer = std::make_shared<QByteArray>();
         connect( socket, &QSslSocket::disconnected, socket, &QObject::deleteLater );
         connect( socket,
                  &QSslSocket::readyRead,
                  this,
                  [this, socket, buffer]
                  {
                     *buffer += socket->readAll();
                     const int end = buffer->indexOf( "\r\n\r\n" );
                     if ( end < 0 )
                     {
                        return;
                     }
                     if ( buffer->startsWith( "CONNECT " ) )
                     {
                        buffer->clear();
                        socket->write( "HTTP/1.1 200 Connection established\r\n\r\n" );
                        socket->flush();
                        socket->startServerEncryption();
                        return;
                     }
                     int length = 0;
                     for ( const auto& line : buffer->left( end ).split( '\n' ) )
                     {
                        if ( line.toLower().startsWith( "content-length:" ) )
                        {
                           length = line.mid( 15 ).trimmed().toInt();
                        }
                     }
                     if ( buffer->size() < end + 4 + length )
                     {
                        return;
                     }
                     const QString path = QString::fromLatin1( buffer->split( ' ' ).value( 1 ) );
                     requests << Request{ path, buffer->mid( end + 4, length ) };
                     buffer->clear();
                     const Answer answer = answers.value( path );
                     socket->write( "HTTP/1.1 " + QByteArray::number( answer.status ) + " Test\r\nContent-Length: " +
                                    QByteArray::number( answer.body.size() ) + "\r\nConnection: close\r\n\r\n" + answer.body );
                     socket->disconnectFromHost();
                  } );
      }

   private:
      Identity identity;
};

class Recorder : public US_Notifier
{
   public:
      void notify( Kind, QWidget*, const QString&, const QString& text ) override
      {
         texts << text;
      }
      bool confirm( QWidget*, const QString&, const QString& text, Choices ) override
      {
         questions << text;
         return agree;
      }
      QStringList texts;
      QStringList questions;
      bool        agree = false;
};

QPushButton* button( QWidget* widget, const QString& name )
{
   for ( auto b : widget->findChildren<QPushButton*>() )
   {
      if ( b->text() == name && !b->isHidden() )
      {
         return b;
      }
   }
   return nullptr;
}

// Everything the person can read in the window.
QString shown( QWidget* widget )
{
   QStringList result;
   for ( auto label : widget->findChildren<QLabel*>() )
   {
      if ( label->isVisible() )
      {
         result << label->text();
      }
   }
   return result.join( "\n" );
}

// The whole message can be read without scrolling.
bool fits( QWidget* widget )
{
   auto area = widget->findChild<QScrollArea*>();
   return area->verticalScrollBar()->maximum() == 0 && area->horizontalScrollBar()->maximum() == 0;
}

const QString     device    = "/registration/v1/device/";
const QString     token     = "/registration/v1/token/";
const QString     update    = "/update-license-new.php";
const QString     newSignup = "/request-license.php";
const QByteArray  issued    = R"({"device_code":")" + QByteArray( 64, 'a' ) + R"(","expires_in":600,"interval":5})";
const QStringList pending   = { "Example", "Synthetic", "Lab", "n/a", "Test", "TX", "n/a", "n/a", "lab+reg@example.invalid",
                                PLATFORM,  OS,          "4.3" };
} // namespace

class TestRegistrationNetwork : public QObject
{
      Q_OBJECT

      Identity                 identity;
      std::unique_ptr<Website> website;
      QSharedPointer<Recorder> recorder;

      void                     useProxy( quint16 port )
      {
         QNetworkProxy::setApplicationProxy( QNetworkProxy( QNetworkProxy::HttpProxy, "127.0.0.1", port ) );
      }

      void fillProfile( US_RegistrationDialog& dialog )
      {
         for ( auto edit : dialog.findChildren<QLineEdit*>() )
         {
            edit->setText( "Sample" );
         }
         dialog.findChild<QLineEdit*>( "email" )->setText( "lab+reg@example.invalid" );
         QVERIFY( dialog.findChild<QRadioButton*>()->isChecked() );
      }
      QUrl             opened;
      Q_INVOKABLE void recordWebsite( const QUrl& url )
      {
         opened = url;
      }
   private slots:
      void initTestCase()
      {
         if ( website_url.host() == "localhost" )
         {
            QSKIP( "Qt uses no proxy for localhost. Configure US3_REGISTRATION_ORIGIN with another host name for this test." );
         }
         QVERIFY( QSslSocket::supportsSsl() );
         identity = makeIdentity();
         QVERIFY( !identity.certificate.isNull() && !identity.key.isNull() );
         auto trust = QSslConfiguration::defaultConfiguration();
         trust.setCaCertificates( { identity.certificate } );
         QSslConfiguration::setDefaultConfiguration( trust );
      }

      void init()
      {
         website = std::make_unique<Website>( identity );
         QVERIFY( website->listen( QHostAddress::LocalHost ) );
         useProxy( website->serverPort() );
         recorder = QSharedPointer<Recorder>::create();
         US_Notify::setNotifierForTests( recorder );
         US_Settings::set_license( pending );
      }

      void cleanup()
      {
         US_Notify::setNotifierForTests( {} );
         QNetworkProxy::setApplicationProxy( QNetworkProxy::NoProxy );
      }

      void offlineLinkAndCopyUseTheConfiguredSite()
      {
         US_RegistrationDialog dialog( true );
         dialog.show();
         button( &dialog, "Offline..." )->click();
         auto link = dialog.findChild<QLabel*>( "registrationSite" );
         QVERIFY( link && link->isVisible() );
         QVERIFY( link->textInteractionFlags().testFlag( Qt::LinksAccessibleByMouse ) );
         QVERIFY( link->textInteractionFlags().testFlag( Qt::LinksAccessibleByKeyboard ) );
         QDesktopServices::setUrlHandler( "https", this, "recordWebsite" );
         link->linkActivated( US_Endpoints::registrationPage() );
         QDesktopServices::unsetUrlHandler( "https" );
         QCOMPARE( opened, QUrl( US_Endpoints::registrationPage() ) );
         button( &dialog, "Copy" )->click();
         QCOMPARE( QApplication::clipboard()->text(), US_Endpoints::registrationPage() );
      }

      void blockedConnectionIsExplainedEveryTime()
      {
         const auto port = website->serverPort();
         website->close();
         useProxy( port );
         US_RegistrationDialog dialog( true );
         dialog.show();
         auto email = dialog.findChild<QLineEdit*>();
         QVERIFY( email );
         fillProfile( dialog );
         for ( int attempt = 0; attempt < 2; attempt++ )
         {
            QVERIFY( button( &dialog, "Register" ) );
            button( &dialog, "Register" )->click();
            QTRY_VERIFY( shown( &dialog ).contains( "Could not connect" ) );
            const auto text = shown( &dialog );
            QVERIFY2( text.contains( host ) && text.contains( QString( "port %1" ).arg( website_url.port( 443 ) ) ),
                      qPrintable( text ) );
            QVERIFY2( text.contains( "firewall" ), qPrintable( text ) );
            QTRY_VERIFY( fits( &dialog ) );
            QCOMPARE( US_Settings::license(), pending );
            button( &dialog, "Back" )->click();
         }
      }

      void websiteErrorIsNotReportedAsConnectionProblem()
      {
         website->answers[device] = { 503, R"({"error":"temporarily_unavailable"})" };
         US_RegistrationDialog dialog( true );
         dialog.show();
         auto email = dialog.findChild<QLineEdit*>();
         QVERIFY( email );
         fillProfile( dialog );
         button( &dialog, "Register" )->click();
         QTRY_VERIFY( button( &dialog, "Import..." ) );
         const auto text = shown( &dialog );
         QVERIFY2( text.contains( "503" ) && !text.contains( "Could not connect" ) && !text.contains( "firewall" ),
                   qPrintable( text ) );
         QTRY_VERIFY( fits( &dialog ) );
      }

      void expiredLinkIsNotReportedAsConnectionProblem()
      {
         website->answers[device] = { 200, issued };
         website->answers[token]  = { 400, R"({"error":"expired_token"})" };
         US_RegistrationDialog dialog( true );
         dialog.show();
         auto email = dialog.findChild<QLineEdit*>();
         QVERIFY( email );
         fillProfile( dialog );
         button( &dialog, "Register" )->click();
         QTRY_VERIFY_WITH_TIMEOUT( shown( &dialog ).contains( "Link expired" ), 15000 );
         QVERIFY( email->isVisible() && button( &dialog, "Resend Email" ) );
         const auto text = shown( &dialog );
         QVERIFY2( text.contains( "Link expired" ) && !text.contains( "Could not connect" ), qPrintable( text ) );
         QTRY_VERIFY( fits( &dialog ) );
      }

      void resendPreservesDetailsAndRestartsCooldown()
      {
         website->answers[device] = { 200, issued };
         website->answers[token]  = { 400, R"({"error":"authorization_pending"})" };
         US_RegistrationDialog dialog( true );
         dialog.show();
         fillProfile( dialog );
         button( &dialog, "Register" )->click();
         QTRY_VERIFY( button( &dialog, "Resend Email" ) );
         const auto first  = website->last( device );
         auto       resend = button( &dialog, "Resend Email" );
         auto       delay  = dialog.findChild<QTimer*>( "resendDelay" );
         QVERIFY( delay && delay->isActive() && delay->interval() == 60000 );
         QVERIFY( !resend->isEnabled() );
         resend->click();
         QCOMPARE( website->count( device ), 1 );
         delay->start( 1 );
         QTRY_VERIFY( resend->isEnabled() );
         delay->setInterval( 60000 );
         resend->click();
         resend->click();
         QTRY_VERIFY( shown( &dialog ).contains( "Email resent" ) );
         QCOMPARE( website->count( device ), 2 );
         QCOMPARE( website->last( device ), first );
         QVERIFY( !resend->isEnabled() && delay->isActive() );
         QTRY_VERIFY( fits( &dialog ) );
         website->answers[device] = { 429, R"({"error":"rate_limited"})" };
         delay->start( 1 );
         QTRY_VERIFY( resend->isEnabled() );
         delay->setInterval( 60000 );
         resend->click();
         QTRY_VERIFY( shown( &dialog ).contains( "original request is still active" ) );
         QTRY_VERIFY_WITH_TIMEOUT( website->count( token ) > 0, 15000 );
         button( &dialog, "Back" )->click();
         QVERIFY( !delay->isActive() && !resend->isVisible() );
      }

      void desktopSendsEmailAndPollsWithoutBrowser()
      {
         website->answers[device] = { 200, issued };
         website->answers[token]  = { 400, R"({"error":"authorization_pending"})" };
         US_RegistrationDialog dialog( true );
         dialog.show();
         auto email = dialog.findChild<QLineEdit*>();
         QVERIFY( email );
         fillProfile( dialog );
         button( &dialog, "Register" )->click();
         QTRY_COMPARE( website->count( device ), 1 );
         QTRY_VERIFY( shown( &dialog ).contains( "Check your email" ) );
         const auto text = shown( &dialog );
         QVERIFY2( text.contains( "lab+reg@example.invalid" ) && !text.contains( "Device code" ), qPrintable( text ) );
         QTRY_VERIFY( fits( &dialog ) );
         QTRY_VERIFY_WITH_TIMEOUT( website->count( token ) > 0, 15000 );
         QVERIFY( shown( &dialog ).contains( "Waiting for email confirmation" ) );
         const auto request = website->last( device );
         QVERIFY( request.contains( "scope=registration.email" ) );
         QVERIFY( request.contains( "email=lab%2Breg%40example.invalid" ) );
         QVERIFY( request.contains( "license_type=academic&license_default=1" ) && request.contains( "systems%5B%5D=" ) &&
                  request.contains( "city=Sample" ) && request.contains( "&os=" ) && request.contains( "&intent=register" ) );
         button( &dialog, "Back" )->click();
         QVERIFY( email->isVisible() );
         QCOMPARE( email->text(), QString( "lab+reg@example.invalid" ) );
      }

      void legacyFormOffersAnotherEmail_data()
      {
         QTest::addColumn<bool>( "agree" );
         QTest::newRow( "send again" ) << true;
         QTest::newRow( "keep waiting" ) << false;
      }

      void legacyFormOffersAnotherEmail()
      {
         QFETCH( bool, agree );
         recorder->agree             = agree;
         website->answers[update]    = { 200, "7-The record identified by this email was not previously validated" };
         website->answers[newSignup] = { 200, "0-OK" };
         US_License form;
         form.show();
         button( &form, "Finish Registration" )->click();
         QTRY_COMPARE( recorder->questions.size(), 1 );
         if ( agree )
         {
            QTRY_COMPARE( website->count( newSignup ), 1 );
            QVERIFY( website->last( newSignup ).contains( "email=lab%2Breg%40example.invalid" ) );
            QTRY_VERIFY( recorder->texts.join( "\n" ).contains( "You have been sent an email" ) );
         }
         else
         {
            QTest::qWait( 300 );
            QCOMPARE( website->count( newSignup ), 0 );
         }
         QCOMPARE( US_Settings::license(), pending );
      }

      void legacyFormChecksEmailBeforeSending_data()
      {
         QTest::addColumn<QString>( "address" );
         QTest::addColumn<bool>( "accepted" );
         QTest::newRow( "no at sign" ) << "lab.example.org" << false;
         QTest::newRow( "no domain" ) << "lab@" << false;
         QTest::newRow( "no dot in domain" ) << "lab@example" << false;
         QTest::newRow( "two at signs" ) << "lab@one@example.org" << false;
         QTest::newRow( "space inside" ) << "lab one@example.org" << false;
         QTest::newRow( "dot at end" ) << "lab@example.org." << false;
         QTest::newRow( "plus and subdomain" ) << "first.last+tag@bio.example.co.uk" << true;
         QTest::newRow( "spaces around" ) << " lab@example.org " << true;
      }

      void legacyFormChecksEmailBeforeSending()
      {
         QFETCH( QString, address );
         QFETCH( bool, accepted );
         recorder->agree             = true;
         website->answers[newSignup] = { 200, "0-OK" };
         US_License form;
         form.show();
         for ( auto edit : form.findChildren<QLineEdit*>() )
         {
            if ( edit->accessibleName() == "Email address" )
            {
               edit->setText( address );
            }
         }
         button( &form, "Finish Registration" )->click();
         if ( accepted )
         {
            QTRY_COMPARE( website->count( newSignup ), 1 );
         }
         else
         {
            QTest::qWait( 300 );
            QCOMPARE( website->requests.size(), 0 );
            QVERIFY2( recorder->texts.join( "\n" ).contains( "valid email address" ), qPrintable( recorder->texts.join( "\n" ) ) );
         }
      }
};

US3_GUI_TEST_MAIN( TestRegistrationNetwork )
#include "test_us_registration_network.moc"
