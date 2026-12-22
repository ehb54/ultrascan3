//! \file us_registration_dialog.cpp
#include "us_registration_dialog.h"
#include "us_license.h"
#include "us_license_t.h"
#include "us_registration.h"
#include "us_settings.h"
#include "us_theme.h"

namespace
{
const QString site = QStringLiteral( "https://ultrascan.aucsolutions.com" );
QString       deadline( qint64 expiry )
{
   return QDateTime::fromSecsSinceEpoch( expiry ).toString( "dd MMM yyyy HH:mm:ss t" );
}

qint64 localExpiry()
{
   auto    web    = US_Registration::current();
   qint64  result = web.status == US_Registration::Valid ? web.expiry : 0;
   QString error;
   if ( US_License_t::isValid( error ) == US_License_t::OK )
   {
      auto date = QDate::fromString( US_Settings::license().value( 13 ) );
      result    = qMax( result, QDateTime( date.addDays( 1 ), QTime( 0, 0 ) ).toSecsSinceEpoch() );
   }
   return result;
}

QString problem( US_Registration::Status error )
{
   switch ( error )
   {
      case US_Registration::Expired:
         return QObject::tr( "Registration expired. Renew online or import a newer file." );
      case US_Registration::Unsupported:
         return QObject::tr( "Unknown registration format or key. Check for an UltraScan update." );
      case US_Registration::Future:
         return QObject::tr( "Registration starts in the future. Check the computer clock." );
      case US_Registration::Older:
         return QObject::tr( "Your current registration lasts longer. Keep it or download the latest file." );
      case US_Registration::WriteError:
         return QObject::tr( "Cannot save registration. Check available space and permissions, then retry." );
      default:
         return QObject::tr( "Cannot read this registration. Choose an UltraScan file or copy it again." );
   }
}
}

US_RegistrationDialog::US_RegistrationDialog( bool startup, QWidget* parent ) : QDialog( parent )
{
   US_Theme::apply();
   setWindowTitle( tr( "UltraScan registration" ) );
   setAcceptDrops( true );
   auto outer  = new QVBoxLayout( this );
   auto scroll = new QScrollArea;
   scroll->setWidgetResizable( true );
   scroll->setFrameShape( QFrame::NoFrame );
   auto body   = new QWidget;
   auto layout = new QVBoxLayout( body );
   layout->setSpacing( 10 );
   scroll->setWidget( body );
   outer->addWidget( scroll );
   auto text = [layout]( QString value, bool title = false )
   {
      auto label = new QLabel( value );
      label->setTextFormat( Qt::PlainText );
      label->setWordWrap( true );
      if ( title )
      {
         auto font = label->font();
         font.setBold( true );
         font.setPointSize( font.pointSize() + 2 );
         label->setFont( font );
      }
      layout->addWidget( label );
      return label;
   };
   auto button = []( QLayout* row, QString caption )
   {
      auto b = new QPushButton( caption );
      b->setAutoDefault( false );
      b->setMinimumHeight( b->fontMetrics().height() + 14 );
      row->addWidget( b );
      return b;
   };
   text( tr( "UltraScan registration" ), true );
   status = text( QString() );
   status->setAccessibleName( tr( "Registration status" ) );
   status->setTextInteractionFlags( Qt::TextSelectableByKeyboard | Qt::TextSelectableByMouse );
   text( tr( "Register or renew on any connected device. This computer can stay offline." ) );
   auto address = new QLineEdit( site + "/register/" );
   address->setAccessibleName( tr( "Registration website" ) );
   address->setReadOnly( true );
   layout->addWidget( address );
   auto web = new QHBoxLayout;
   layout->addLayout( web );
   connectButton = button( web, tr( "Register online" ) );
   connect( connectButton, &QPushButton::clicked, this, &US_RegistrationDialog::online );
   connect( button( web, tr( "Copy address" ) ),
            &QPushButton::clicked,
            this,
            [address] { QApplication::clipboard()->setText( address->text() ); } );
   text( tr( "Already have a registration?" ), true );
   text( tr( "Choose a file, drop it here, or paste the registration from the website." ) );
   auto row = new QHBoxLayout;
   layout->addLayout( row );
   connect( button( row, tr( "Import registration file" ) ),
            &QPushButton::clicked,
            this,
            [this]
            {
               auto path = QFileDialog::getOpenFileName(
                  this, tr( "Import registration" ), QString(), tr( "Registration files (*.license);;All files (*)" ) );
               if ( !path.isEmpty() )
               {
                  importFile( path );
               }
            } );
   connect( button( row, tr( "Paste registration" ) ),
            &QPushButton::clicked,
            this,
            [this] { review( QApplication::clipboard()->text().toUtf8() ); } );
   auto help = button( layout, tr( "Help and recovery" ) );
   connect( help,
            &QPushButton::clicked,
            this,
            [this]
            {
               QMessageBox box( this );
               box.setWindowTitle( tr( "Registration help" ) );
               box.setText( tr( "Lost your file? Verify your email on the website and download another copy. "
                                "Start over clears only this attempt. You can also register from another device. "
                                "For older installations use the legacy form only if needed." ) );
               auto details = box.addButton( tr( "Copy support details" ), QMessageBox::ActionRole );
               auto old     = box.addButton( tr( "Legacy form" ), QMessageBox::ActionRole );
               box.addButton( QMessageBox::Close );
               const auto info = QString( "UltraScan %1 / %2 / %3" )
                                    .arg( QCoreApplication::applicationVersion(),
                                          QSysInfo::productType(),
                                          localExpiry() ? "registered" : "registration required" );
               box.setDetailedText( info );
               box.exec();
               if ( box.clickedButton() == details )
               {
                  QApplication::clipboard()->setText( info );
               }
               if ( box.clickedButton() == old )
               {
                  reset();
                  auto panel = new US_License;
                  panel->setAttribute( Qt::WA_DeleteOnClose );
                  panel->setWindowModality( Qt::ApplicationModal );
                  connect( panel,
                           &QObject::destroyed,
                           this,
                           [this]
                           {
                              if ( localExpiry() )
                              {
                                 accept();
                              }
                           } );
                  panel->show();
               }
            } );
   layout->addStretch();
   auto actions = new QHBoxLayout;
   outer->addLayout( actions );
   connect( button( actions, tr( "Start over" ) ), &QPushButton::clicked, this, &US_RegistrationDialog::reset );
   actions->addStretch();
   connect( button( actions, startup ? tr( "Cancel" ) : tr( "Close" ) ), &QPushButton::clicked, this, &QDialog::reject );
   apply = button( actions, startup ? tr( "Activate and continue" ) : tr( "Activate" ) );
   connect( apply, &QPushButton::clicked, this, &US_RegistrationDialog::activate );
   timer.setSingleShot( true );
   connect( &timer, &QTimer::timeout, this, &US_RegistrationDialog::poll );
   connect( this,
            &QDialog::finished,
            this,
            [this]
            {
               ++attempt;
               timer.stop();
            } );
   for ( auto control : findChildren<QWidget*>() )
   {
      if ( !qobject_cast<QPushButton*>( control ) && !qobject_cast<QLineEdit*>( control ) )
      {
         continue;
      }
      auto pal = control->palette();
      pal.setColor( QPalette::Mid, US_Theme::isDark() ? QColor( "#99acba" ) : QColor( "#637588" ) );
      if ( control == apply || control == connectButton )
      {
         pal.setColor( QPalette::Button, QColor( "#2b5ea7" ) );
         pal.setColor( QPalette::ButtonText, Qt::white );
         pal.setColor( QPalette::Midlight, QColor( "#204876" ) );
         pal.setColor( QPalette::Dark, QColor( "#163551" ) );
      }
      control->setPalette( pal );
   }
   resize( QSize( 540, 393 ).boundedTo( QGuiApplication::primaryScreen()->availableGeometry().size() ) );
   reset();
}

void US_RegistrationDialog::showStatus( const QString& message, const QString& color )
{
   status->setText( message );
   status->setStyleSheet( "QLabel { padding: 8px; font-weight: bold; color: white; background: " + color + "; }" );
}

void US_RegistrationDialog::reset()
{
   ++attempt;
   timer.stop();
   device.clear();
   pending.clear();
   apply->hide();
   connectButton->setEnabled( true );
   const auto end = localExpiry();
   connectButton->setText( end ? tr( "Manage online" ) : tr( "Register online" ) );
   if ( end )
   {
      showStatus( tr( "Registered until %1" ).arg( deadline( end ) ), "#1d7a46" );
   }
   else
   {
      QString msg;
      if ( US_Registration::current().status == US_Registration::Expired || US_License_t::isValid( msg ) == US_License_t::Expired )
      {
         showStatus( problem( US_Registration::Expired ), "#b42318" );
      }
      else
      {
         showStatus( tr( "Registration required" ) );
      }
   }
}

void US_RegistrationDialog::dragEnterEvent( QDragEnterEvent* e )
{
   if ( e->mimeData()->hasUrls() )
   {
      e->acceptProposedAction();
   }
}
void US_RegistrationDialog::dropEvent( QDropEvent* e )
{
   const auto urls = e->mimeData()->urls();
   if ( urls.size() != 1 || !urls.first().isLocalFile() )
   {
      reset();
      showStatus( tr( "Choose one local registration file." ), "#b42318" );
      return;
   }
   e->acceptProposedAction();
   importFile( urls.first().toLocalFile() );
}
void US_RegistrationDialog::importFile( const QString& path )
{
   QFile file( path );
   if ( !QFileInfo( file ).isFile() || !file.open( QIODevice::ReadOnly ) )
   {
      reset();
      showStatus( tr( "Cannot open file. Choose a readable registration file." ), "#b42318" );
      return;
   }
   review( file.read( 4097 ) );
}
void US_RegistrationDialog::review( const QByteArray& bytes )
{
   reset();
   const auto candidate = US_Registration::check( bytes );
   if ( candidate.status != US_Registration::Valid )
   {
      showStatus( problem( candidate.status ), "#b42318" );
      return;
   }
   pending = bytes;
   showStatus( tr( "Ready to activate until %1" ).arg( deadline( candidate.expiry ) ), "#1d7a46" );
   apply->show();
   apply->setFocus();
}
void US_RegistrationDialog::activate()
{
   const auto result = US_Registration::install( pending );
   if ( result.status == US_Registration::Valid )
   {
      accept();
   }
   else
   {
      showStatus( problem( result.status ), "#b42318" );
   }
}

void US_RegistrationDialog::online()
{
   reset();
   connectButton->setEnabled( false );
   showStatus( tr( "Connecting… You can still import a file." ), "#2b5ea7" );
   request( "device", "client_id=ultrascan3-desktop&scope=registration.download" );
}
void US_RegistrationDialog::failedOnline()
{
   reset();
   showStatus( tr( "Online activation unavailable. Open the address on another device and import a file." ), "#805800" );
}
void US_RegistrationDialog::poll()
{
   if ( elapsed.elapsed() >= 600000 )
   {
      failedOnline();
      return;
   }
   request( "token", "client_id=ultrascan3-desktop&grant_type=urn:ietf:params:oauth:grant-type:device_code&device_code=" + device );
}

void US_RegistrationDialog::request( const QString& operation, const QByteArray& data )
{
   QNetworkRequest req( QUrl( site + "/registration/v1/" + operation + "/" ) );
   req.setAttribute( QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy );
   req.setHeader( QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded" );
   if ( operation == "current" )
   {
      req.setRawHeader( "Authorization", "Bearer " + data );
   }
   auto      reply      = operation == "current" ? network.get( req ) : network.post( req, data );
   const int generation = attempt;
   QTimer::singleShot( 15000,
                       reply,
                       [reply]
                       {
                          if ( reply->isRunning() )
                          {
                             reply->abort();
                          }
                       } );
   connect( reply,
            &QNetworkReply::finished,
            this,
            [this, reply, generation, operation]
            {
               reply->deleteLater();
               if ( generation != attempt )
               {
                  return;
               }
               const auto bytes      = reply->read( 8193 );
               const int  statusCode = reply->attribute( QNetworkRequest::HttpStatusCodeAttribute ).toInt();
               if ( operation == "current" && statusCode == 200 )
               {
                  review( bytes );
                  if ( !pending.isEmpty() )
                  {
                     activate();
                  }
                  return;
               }
               const auto obj   = QJsonDocument::fromJson( bytes ).object();
               const auto token = obj.value( "access_token" ).toString().toLatin1();
               const auto error = obj.value( "error" ).toString();
               if ( operation == "device" && statusCode == 200 )
               {
                  device          = obj.value( "device_code" ).toString().toLatin1();
                  const auto code = obj.value( "user_code" ).toString();
                  if ( !QRegularExpression( "^[A-F0-9]{10}$" ).match( code ).hasMatch() || device.size() != 64 )
                  {
                     failedOnline();
                     return;
                  }
                  interval = 5;
                  elapsed.start();
                  showStatus( tr( "Enter %1 on the website to approve this device." ).arg( code ), "#2b5ea7" );
                  if ( !QDesktopServices::openUrl( QUrl( site + "/register/?code=" + code ) ) )
                  {
                     failedOnline();
                     return;
                  }
               }
               else if ( operation == "token" && statusCode == 200 && token.size() == 64 )
               {
                  request( "current", token );
                  return;
               }
               else if ( operation == "token" && error == "slow_down" )
               {
                  interval += 5;
               }
               else if ( operation != "token" || error != "authorization_pending" )
               {
                  failedOnline();
                  return;
               }
               timer.start( interval * 1000 );
            } );
}

bool US_RegistrationDialog::allowStartup()
{
   const auto end = localExpiry();
   if ( !end && !US_Registration::enabled() )
   {
      US_License panel;
      QEventLoop wait;
      QObject::connect( &panel, &US_License::registrationSaved, &wait, &QEventLoop::quit );
      QObject::connect( qApp, &QGuiApplication::lastWindowClosed, &wait, &QEventLoop::quit );
      panel.show();
      wait.exec();
      return localExpiry() != 0;
   }
   if ( !end )
   {
      US_RegistrationDialog dialog( true );
      return dialog.exec() == QDialog::Accepted;
   }
   const auto left = end - QDateTime::currentSecsSinceEpoch();
   if ( left <= 30 * 86400 )
   {
      QTimer::singleShot(
         0,
         qApp,
         [end, left]
         {
            const auto dir = US_Registration::directory();
            if ( !QDir().mkpath( dir ) )
            {
               return;
            }
            auto lock = new QLockFile( dir + "/reminder.lock" );
            if ( !lock->tryLock() )
            {
               delete lock;
               return;
            }
            const auto path = dir + "/reminders.ini";
            const auto mark = QString::number( end ) + "/" + QString::number( left <= 86400 ? 1 : left <= 7 * 86400 ? 7 : 30 );
            if ( QSettings( path, QSettings::IniFormat ).contains( mark ) )
            {
               delete lock;
               return;
            }
            auto notice = new QMessageBox( QMessageBox::Information,
                                           tr( "UltraScan registration" ),
                                           tr( "Registration expires %1. You can continue working." ).arg( deadline( end ) ),
                                           QMessageBox::NoButton,
                                           QApplication::activeWindow() );
            notice->setAttribute( Qt::WA_DeleteOnClose );
            auto manage = notice->addButton( tr( "Renew or import" ), QMessageBox::ActionRole );
            auto later  = notice->addButton( tr( "Later" ), QMessageBox::RejectRole );
            connect( notice, &QObject::destroyed, [lock] { delete lock; } );
            connect( notice,
                     &QMessageBox::buttonClicked,
                     notice,
                     [=]( QAbstractButton* b )
                     {
                        if ( b == later )
                        {
                           QSettings( path, QSettings::IniFormat ).setValue( mark, true );
                        }
                        if ( b == manage )
                        {
                           auto dialog = new US_RegistrationDialog;
                           dialog->setAttribute( Qt::WA_DeleteOnClose );
                           dialog->show();
                        }
                     } );
            notice->setWindowModality( Qt::NonModal );
            notice->show();
         } );
   }
   return true;
}
