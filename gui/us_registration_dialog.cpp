//! \file us_registration_dialog.cpp
#include "us_registration_dialog.h"
#include "us_defines.h"
#include "us_dialog_controls.h"
#include "us_endpoints.h"
#include "us_help.h"
#include "us_license.h"
#include "us_license_t.h"
#include "us_notify.h"
#include "us_registration.h"
#include "us_settings.h"

namespace
{
constexpr qint64 renewalWindow  = 30 * 86400;
constexpr int    timeoutSeconds = 15;
QString          deadline( qint64 expiry )
{
   return QDateTime::fromSecsSinceEpoch( expiry ).toString( "dd MMM yyyy HH:mm:ss t" );
}

QByteArray localPlatform()
{
#if defined( Q_OS_WIN )
   return "Windows";
#elif defined( Q_OS_MACOS )
   return "macOS";
#elif defined( Q_OS_LINUX )
   return "Linux";
#else
   return "Other";
#endif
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

US_RegistrationDialog::US_RegistrationDialog( bool startup, QWidget* parent ) : US_WidgetsDialog( parent )
{
   setWindowTitle( tr( "UltraScan registration" ) );
   setAcceptDrops( true );
   auto outer = new QVBoxLayout( this );
   scroll     = new QScrollArea;
   scroll->setWidgetResizable( true );
   scroll->setFrameShape( QFrame::NoFrame );
   auto body    = new QWidget;
   auto content = new QVBoxLayout( body );
   content->setContentsMargins( 0, 0, 0, 0 );
   status = US_DialogControls::statusLabel( us_banner( QString(), 4 ), tr( "Registration status" ) );
   content->addWidget( status );
   introPanel = new QWidget;
   content->addWidget( introPanel );
   auto intro = new QHBoxLayout( introPanel );
   intro->setContentsMargins( 6, 8, 6, 8 );
   intro->setSpacing( 14 );
   logo = new QLabel;
   logo->setPixmap( windowIcon().pixmap( 48, 48 ) );
   intro->addWidget( logo );
   guidance = us_label( QString(), 0, QFont::Normal );
   guidance->setWordWrap( true );
   guidance->setTextInteractionFlags( Qt::TextSelectableByMouse );
   auto description = new QVBoxLayout;
   description->setSpacing( 3 );
   heading = us_label( QString(), 2, QFont::Bold );
   heading->setWordWrap( true );
   heading->setTextFormat( Qt::PlainText );
   description->addWidget( heading );
   description->addWidget( guidance );
   intro->addLayout( description, 1 );
   scroll->setWidget( body );
   outer->addWidget( scroll );
   auto button = [this]( QLayout* row, QString caption )
   {
      auto b = us_pushbutton( caption );
      b->setAutoDefault( false );
      b->setMinimumHeight( b->fontMetrics().height() + 14 );
      if ( row )
      {
         row->addWidget( b );
      }
      return b;
   };
   resend      = button( description, tr( "Resend Email" ) );
   resendDelay = new QTimer( this );
   resendDelay->setObjectName( "resendDelay" );
   resendDelay->setSingleShot( true );
   resendDelay->setTimerType( Qt::PreciseTimer );
   resendDelay->setInterval( 60000 );
   connect( resendDelay, &QTimer::timeout, this, [this] { resend->setEnabled( timer.isActive() ); } );
   connect( resend, &QPushButton::clicked, this, &US_RegistrationDialog::online );
   status->setTextInteractionFlags( Qt::TextSelectableByKeyboard | Qt::TextSelectableByMouse );
   emailPanel = new QWidget;
   auto form  = new QFormLayout( emailPanel );
   form->setContentsMargins( 6, 0, 6, 0 );
   form->setVerticalSpacing( 4 );
   form->setFieldGrowthPolicy( QFormLayout::AllNonFixedFieldsGrow );
   auto addInput = [&]( const QString& name, const QString& label, int limit )
   {
      auto edit = us_lineedit( QString() );
      edit->setObjectName( name );
      edit->setAccessibleName( label );
      edit->setMaxLength( limit );
      fields.insert( name, edit );
      auto caption = us_label( label );
      caption->setBuddy( edit );
      form->addRow( caption, edit );
      connect( edit, &QLineEdit::textChanged, this, &US_RegistrationDialog::validateProfile );
      return edit;
   };
   email = addInput( "email", tr( "Email address" ), 100 );
   email->setPlaceholderText( tr( "name@example.org" ) );
   email->setInputMethodHints( Qt::ImhEmailCharactersOnly );
   addInput( "fname", tr( "First name" ), 50 );
   addInput( "lname", tr( "Last name" ), 50 );
   addInput( "institution", tr( "Institution" ), 100 );
   addInput( "city", tr( "City" ), 50 );
   addInput( "country", tr( "Country" ), 80 );
   auto              choices   = new QGridLayout;
   const QStringList platforms = { "Windows", "macOS", "Linux", "Other" };
   for ( const auto& name : platforms )
   {
      auto option = new QCheckBox( name );
      option->setChecked( name == QString::fromLatin1( localPlatform() ) );
      choices->addWidget( option, systems.size() / 2, systems.size() % 2 );
      systems.append( option );
      connect( option, &QCheckBox::toggled, this, &US_RegistrationDialog::validateProfile );
   }
   form->addRow( us_label( tr( "Operating systems" ) ), choices );
   auto licenses = new QHBoxLayout;
   academic      = new QRadioButton( tr( "Academic" ) );
   commercial    = new QRadioButton( tr( "Commercial" ) );
   academic->setChecked( true );
   for ( auto option : { academic, commercial } )
   {
      licenses->addWidget( option );
      connect( option, &QRadioButton::clicked, this, [this] { licenseChosen = true; } );
      connect( option, &QRadioButton::toggled, this, &US_RegistrationDialog::validateProfile );
   }
   form->addRow( us_label( tr( "License type" ) ), licenses );
   content->addWidget( emailPanel );
   offline = new QWidget;
   content->addWidget( offline );
   auto layout = new QVBoxLayout( offline );
   layout->setContentsMargins( 0, 0, 0, 0 );
   auto addressRow = new QHBoxLayout;
   layout->addLayout( addressRow );
   const QString site    = US_Endpoints::registrationPage();
   auto          address = us_label( QString(), 0, QFont::Normal );
   address->setObjectName( "registrationSite" );
   address->setTextFormat( Qt::RichText );
   address->setText( QString( "<a href=\"%1\">%1</a>" ).arg( site.toHtmlEscaped() ) );
   address->setOpenExternalLinks( false );
   address->setFocusPolicy( Qt::StrongFocus );
   connect( address,
            &QLabel::linkActivated,
            this,
            [this, site]( const QString& )
            {
               if ( !QDesktopServices::openUrl( QUrl( site ) ) )
               {
                  guidance->setText( tr( "Browser unavailable. Copy this address to a connected computer." ) );
                  fit();
               }
            } );
   address->setAccessibleName( tr( "Registration website" ) );
   address->setTextInteractionFlags( Qt::TextBrowserInteraction | Qt::TextSelectableByKeyboard );
   address->setWordWrap( true );
   address->setMinimumWidth( 0 );
   address->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Preferred );
   addressRow->setContentsMargins( 6, 0, 6, 0 );
   addressRow->addWidget( address, 1 );
   auto copy = button( addressRow, tr( "Copy" ) );
   copy->setAccessibleName( tr( "Copy registration website address" ) );
   connect( copy, &QPushButton::clicked, this, [site] { QApplication::clipboard()->setText( site ); } );
   auto textRow = new QHBoxLayout;
   textRow->setContentsMargins( 6, 0, 6, 0 );
   auto textLabel   = us_label( tr( "Registration text" ) );
   registrationText = us_lineedit( QString() );
   registrationText->setObjectName( "registrationText" );
   registrationText->setAccessibleName( textLabel->text() );
   registrationText->setPlaceholderText( tr( "Paste registration here" ) );
   registrationText->setClearButtonEnabled( true );
   registrationText->setAcceptDrops( false );
   registrationText->setMinimumWidth( 0 );
   textLabel->setBuddy( registrationText );
   textRow->addWidget( textLabel );
   textRow->addWidget( registrationText, 1 );
   layout->addLayout( textRow );
   help = button( nullptr, tr( "Help" ) );
   connect( help,
            &QPushButton::clicked,
            this,
            [this]
            {
               if ( page == Page::Offline )
               {
                  reset();
                  return;
               }
               const auto info   = QString( "UltraScan %1 / %2 / %3" )
                                      .arg( QCoreApplication::applicationVersion(),
                                            QSysInfo::productType(),
                                            localExpiry() ? "registered" : "registration required" );
               auto       legacy = [this]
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
               };
               US_Notify::offerActions( this,
                                        tr( "Registration help" ),
                                        tr( "Lost your file? Verify your email on the website and download another copy. "
                                            "Restart clears only this attempt. You can also register from another device. "
                                            "For older installations use the legacy form only if needed." ),
                                        { { tr( "Registration guide" ), [] { US_Help().show_help( "manual/register.html" ); } },
                                          { tr( "Copy support details" ), [info] { QApplication::clipboard()->setText( info ); } },
                                          { tr( "Legacy form" ), legacy } },
                                        { tr( "Close" ), {} },
                                        Qt::WindowModal,
                                        info );
            } );
   licenseStatus = new QWidget;
   auto details  = new QGridLayout( licenseStatus );
   details->setContentsMargins( 0, 0, 0, 0 );
   details->setVerticalSpacing( 2 );
   details->setColumnStretch( 1, 1 );
   licenseHeading = us_banner( tr( "License Status" ), 1 );
   details->addWidget( licenseHeading, 0, 0, 1, 2 );
   auto field = [this, details]( int row, const QString& label, const QString& value )
   {
      auto key  = us_label( label, 0, QFont::Bold );
      auto text = us_textlabel( value, 0, QFont::Normal );
      text->setTextFormat( Qt::PlainText );
      text->setWordWrap( true );
      text->setTextInteractionFlags( Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard );
      text->setAccessibleName( label );
      details->addWidget( key, row, 0 );
      details->addWidget( text, row, 1 );
      return text;
   };
   field( 1,
          tr( "Platform / OS:" ),
          QSysInfo::currentCpuArchitecture() + " / " + QSysInfo::prettyProductName().section( ' ', 0, 0 ) + " " +
             QSysInfo::productVersion() );
   expiration = field( 2, tr( "Expiration:" ), QString() );
   field( 3, fontMetrics().height() > 22 ? tr( "Version:" ) : tr( "UltraScan III Version:" ), US_Version );
   content->addWidget( licenseStatus );
   content->addStretch();
   alternate   = button( nullptr, tr( "Offline..." ) );
   dismissText = startup ? tr( "Cancel" ) : tr( "Close" );
   secondary   = button( nullptr, dismissText );
   primary     = button( nullptr, tr( "Register" ) );
   auto font   = primary->font();
   font.setBold( true );
   primary->setFont( font );
   footer = new QVBoxLayout;
   outer->addLayout( footer );
   setTabOrder( primary, alternate );
   setTabOrder( alternate, help );
   setTabOrder( help, secondary );
   connect( registrationText,
            &QLineEdit::textChanged,
            this,
            [this]( const QString& value )
            {
               if ( page != Page::Offline )
               {
                  return;
               }
               const bool ready = !value.trimmed().isEmpty();
               alternate->setText( ready ? tr( "Review" ) : tr( "Paste" ) );
               primary->setDefault( !ready );
               alternate->setDefault( ready );
            } );
   connect( alternate,
            &QPushButton::clicked,
            this,
            [this]
            {
               if ( page == Page::Offline )
               {
                  if ( registrationText->text().trimmed().isEmpty() )
                  {
                     registrationText->setText( QApplication::clipboard()->text().trimmed() );
                     registrationText->setFocus();
                     registrationText->selectAll();
                  }
                  else
                  {
                     review( registrationText->text().trimmed().toUtf8() );
                  }
               }
               else if ( page == Page::Review )
               {
                  reset();
               }
               else
               {
                  showOffline();
               }
            } );
   connect( secondary,
            &QPushButton::clicked,
            this,
            [this]
            {
               if ( page == Page::Active )
               {
                  accept();
               }
               else
               {
                  reject();
               }
            } );
   connect( primary,
            &QPushButton::clicked,
            this,
            [this]
            {
               switch ( page )
               {
                  case Page::Active:
                  {
                     const QUrl url( US_Endpoints::registrationPage() + "?profile=1" );
                     if ( !QDesktopServices::openUrl( url ) )
                     {
                        guidance->setText( tr( "To edit your profile, open %1" ).arg( url.toString() ) );
                     }
                     break;
                  }
                  case Page::Home:
                     online();
                     break;
                  case Page::Waiting:
                     reset();
                     break;
                  case Page::Review:
                     activate();
                     break;
                  case Page::Offline:
                  {
                     auto path = QFileDialog::getOpenFileName(
                        this, tr( "Import registration" ), QString(), tr( "Registration files (*.license);;All files (*)" ) );
                     if ( !path.isEmpty() )
                     {
                        importFile( path );
                     }
                     break;
                  }
               }
            } );
   timer.setSingleShot( true );
   connect( &timer, &QTimer::timeout, this, &US_RegistrationDialog::poll );
   connect( this,
            &QDialog::finished,
            this,
            [this]
            {
               ++attempt;
               timer.stop();
               resendDelay->stop();
            } );
   reset();
}

void US_RegistrationDialog::showStatus( const QString& message )
{
   status->setText( message );
}

void US_RegistrationDialog::fit()
{
   // Text set since the last layout pass is not in the cached heights yet.
   introPanel->updateGeometry();
   US_DialogControls::fitScrollableDialog( this, scroll );
}

void US_RegistrationDialog::reset()
{
   ++attempt;
   timer.stop();
   resendDelay->stop();
   device.clear();
   registrationText->clear();
   pending.clear();
   const auto end = localExpiry();
   QString    error;
   const bool expired = !end && ( US_Registration::current().status == US_Registration::Expired ||
                                  US_License_t::isValid( error ) == US_License_t::Expired );
   renewing           = end || expired;
   expiration->setText( end ? deadline( end ) : expired ? tr( "Expired" ) : tr( "Not registered" ) );
   showStatus( end ? tr( "Registration active" ) : expired ? tr( "Registration expired" ) : tr( "UltraScan registration" ) );
   if ( end > QDateTime::currentSecsSinceEpoch() + renewalWindow )
   {
      setPage( Page::Active, tr( "Update Profile" ), tr( "This computer is registered" ), tr( "No further action is needed." ) );
   }
   else if ( end || expired )
   {
      setPage( Page::Home,
               tr( "Update / Renew" ),
               end ? tr( "Renewal available" ) : tr( "Renew by email" ),
               tr( "Complete all fields and select all systems you use." ) );
   }
   else
   {
      setPage( Page::Home,
               tr( "Register" ),
               tr( "Register by email" ),
               tr( "Complete all fields. Select all systems you use.\nWe’ll send a confirmation link by email." ) );
   }
   fit();
}

void US_RegistrationDialog::setPage( Page next, const QString& action, const QString& title, const QString& message )
{
   page               = next;
   const bool compact = next == Page::Active && primary->fontMetrics().height() > 22;
   introPanel->setVisible( !compact );
   licenseHeading->setVisible( !compact );
   if ( compact )
   {
      showStatus( tr( "License Status: Active" ) );
   }
   licenseStatus->setVisible( next == Page::Home || next == Page::Active );
   emailPanel->setVisible( next == Page::Home );
   resend->setVisible( next == Page::Waiting && !device.isEmpty() );
   resend->setEnabled( false );
   offline->setVisible( next == Page::Offline );
   logo->setVisible( next != Page::Offline );
   heading->setVisible( !title.isEmpty() );
   heading->setText( title );
   guidance->setTextFormat( Qt::PlainText );
   guidance->setText( message );
   // Reserve room for explicit line breaks before the first layout pass.
   introPanel->layout()->invalidate();
   const auto inset    = introPanel->layout()->contentsMargins();
   const int  minLines = guidance->text().count( '\n' ) + 1;
   introPanel->setMinimumHeight( next == Page::Home ? inset.top() + inset.bottom() + heading->fontMetrics().height() +
                                                         guidance->fontMetrics().lineSpacing() * minLines + 12
                                                    : 0 );
   help->setText( next == Page::Offline ? tr( "Back" ) : tr( "Help" ) );
   alternate->setText( next == Page::Offline ? tr( "Paste" ) : next == Page::Review ? tr( "Back" ) : tr( "Offline..." ) );
   secondary->setText( next == Page::Active ? tr( "Close" ) : dismissText );
   primary->setText( action );
   validateProfile();
   auto font = primary->font();
   font.setBold( next != Page::Active && next != Page::Waiting );
   primary->setFont( font );
   font.setBold( next == Page::Active );
   secondary->setFont( font );
   // Keep long actions readable at large font sizes without widening the window.
   while ( auto item = footer->takeAt( 0 ) )
   {
      delete item;
   }
   const auto margins     = layout()->contentsMargins();
   const int  buttonSpace = 480 - margins.left() - margins.right() - 3 * footer->spacing();
   if ( next == Page::Review || 4 * primary->sizeHint().width() > buttonSpace )
   {
      footer->addWidget( primary );
      footer->addLayout( US_DialogControls::actionRow( { alternate, help, secondary } ) );
   }
   else
   {
      footer->addLayout( US_DialogControls::actionRow( { primary, alternate, help, secondary } ) );
   }
   secondary->setDefault( next == Page::Active );
   if ( next != Page::Active )
   {
      primary->setDefault( next != Page::Waiting );
   }
   if ( next == Page::Active )
   {
      secondary->setFocus();
      return;
   }
   if ( next == Page::Waiting )
   {
      alternate->setFocus();
   }
   else
   {
      if ( next == Page::Home )
      {
         email->setFocus();
      }
      else
      {
         primary->setFocus();
      }
   }
}

void US_RegistrationDialog::showOffline()
{
   reset();
   showStatus( tr( "Offline registration" ) );
   setPage( Page::Offline, tr( "Import..." ), QString(), tr( "Open or copy this link. Import the file or paste its text below." ) );
   registrationText->setFocus();
   fit();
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
      showOffline();
      showStatus( tr( "Choose one local registration file." ) );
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
      showOffline();
      showStatus( tr( "Cannot open file" ) );
      heading->show();
      heading->setText( tr( "Choose a readable registration file." ) );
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
      showOffline();
      showStatus( tr( "Cannot import registration" ) );
      heading->show();
      heading->setText( problem( candidate.status ) );
      fit();
      return;
   }
   pending = bytes;
   showStatus( tr( "Registration verified" ) );
   setPage( Page::Review,
            tr( "Finish Registration" ),
            tr( "Activate on this computer" ),
            tr( "Valid until %1." ).arg( deadline( candidate.expiry ) ) );
   fit();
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
      showStatus( tr( "Activation failed" ) );
      heading->setText( problem( result.status ) );
      fit();
   }
}

void US_RegistrationDialog::validateProfile()
{
   if ( page != Page::Home )
   {
      primary->setEnabled( true );
      return;
   }
   bool valid = QRegularExpression( R"(^[^@\s]+@[^@\s.]+(\.[^@\s.]+)+$)" ).match( email->text().trimmed() ).hasMatch();
   for ( auto edit : fields )
   {
      valid = valid && !edit->text().trimmed().isEmpty();
   }
   bool selected = false;
   for ( auto option : systems )
   {
      selected = selected || option->isChecked();
   }
   primary->setEnabled( valid && selected && ( academic->isChecked() || commercial->isChecked() ) );
}

void US_RegistrationDialog::online()
{
   validateProfile();
   if ( !primary->isEnabled() )
   {
      return;
   }
   QByteArray data = "client_id=ultrascan3-desktop&scope=registration.email";
   for ( auto it = fields.cbegin(); it != fields.cend(); ++it )
   {
      data += "&" + it.key().toLatin1() + "=" + QUrl::toPercentEncoding( it.value()->text().trimmed() );
   }
   for ( auto option : systems )
   {
      if ( option->isChecked() )
      {
         data += "&systems%5B%5D=" + option->text().toLatin1();
      }
   }
   data += academic->isChecked() ? "&license_type=academic" : "&license_type=commercial";
   // A default must not silently reclassify an existing commercial account.
   if ( !licenseChosen && academic->isChecked() )
   {
      data += "&license_default=1";
   }
   data += "&os=" + localPlatform();
   data += renewing ? "&intent=renew" : "&intent=register";
   if ( page == Page::Waiting )
   {
      // Keep the existing request until the server accepts the replacement.
      timer.stop();
      resend->setEnabled( false );
      showStatus( tr( "Resending email" ) );
      request( "device", data );
      return;
   }
   reset();
   showStatus( tr( "Sending confirmation email" ) );
   setPage( Page::Waiting, tr( "Back" ), tr( "Requesting registration" ), tr( "Keep UltraScan open." ) );
   fit();
   request( "device", data );
}
void US_RegistrationDialog::failedOnline( const QString& title, const QString& message )
{
   showOffline();
   showStatus( title );
   heading->show();
   heading->setText( tr( "Choose Back to retry or import a file" ) );
   guidance->setText( message );
   fit();
}
void US_RegistrationDialog::codeExpired()
{
   reset();
   showStatus( tr( "Link expired. Request a new email." ) );
   if ( page == Page::Home )
   {
      setPage( Page::Home,
               tr( "Resend Email" ),
               tr( "Check your details" ),
               tr( "Choose Resend Email to get a new confirmation link." ) );
      fit();
   }
}
void US_RegistrationDialog::poll()
{
   if ( elapsed.elapsed() >= 600000 )
   {
      codeExpired();
      return;
   }
   resend->setEnabled( false );
   request( "token", "client_id=ultrascan3-desktop&grant_type=urn:ietf:params:oauth:grant-type:device_code&device_code=" + device );
}

void US_RegistrationDialog::request( const QString& operation, const QByteArray& data )
{
   QNetworkRequest req( QUrl( US_Endpoints::registrationService( operation ) ) );
   req.setAttribute( QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy );
   req.setHeader( QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded" );
   if ( operation == "current" )
   {
      req.setRawHeader( "Authorization", "Bearer " + data );
   }
   auto      reply      = operation == "current" ? network.get( req ) : network.post( req, data );
   const int generation = attempt;
   QTimer::singleShot( timeoutSeconds * 1000,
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
               const bool resending  = operation == "device" && !device.isEmpty();
               if ( resending && statusCode != 200 )
               {
                  if ( elapsed.elapsed() >= 600000 )
                  {
                     codeExpired();
                     return;
                  }
                  showStatus( tr( "Could not resend email" ) );
                  guidance->setText( tr( "The original request is still active. Check your inbox or try again in one minute." ) );
                  resendDelay->start();
                  timer.start( interval * 1000 );
                  fit();
                  return;
               }
               if ( statusCode == 0 )
               {
                  // No HTTP answer. Only the timer aborts a current request.
                  const auto why = reply->error() == QNetworkReply::OperationCanceledError
                                      ? tr( "No answer within %1 seconds." ).arg( timeoutSeconds )
                                      : reply->errorString();
                  const QUrl url = reply->url();
                  failedOnline( tr( "Could not connect" ),
                                tr( "UltraScan cannot reach %1 on port %2 (HTTPS):\n%3\n"
                                    "Check your network connection. A firewall or proxy may be blocking outgoing HTTPS. Ask your "
                                    "network administrator to allow it, or get a file from this site on another device." )
                                   .arg( url.host(), QString::number( url.port( 443 ) ), why ) );
                  return;
               }
               auto unexpected = [this, statusCode]
               {
                  failedOnline( tr( "Registration website problem" ),
                                tr( "The registration website could not complete the request (HTTP status %1). Try again later." )
                                   .arg( statusCode ) );
               };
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
                  device = obj.value( "device_code" ).toString().toLatin1();
                  if ( !QRegularExpression( "^[a-f0-9]{64}$" ).match( QString::fromLatin1( device ) ).hasMatch() ||
                       obj.value( "expires_in" ).toInt() != 600 || obj.value( "interval" ).toInt() != 5 )
                  {
                     unexpected();
                     return;
                  }
                  interval = 5;
                  elapsed.start();
                  resendDelay->start();
                  showStatus( resending ? tr( "Email resent" ) : tr( "Waiting for email confirmation" ) );
                  setPage( Page::Waiting,
                           tr( "Back" ),
                           tr( "Check your email" ),
                           tr( "Confirm the newest link sent to %1 within 10 minutes. "
                               "Keep UltraScan open. You can resend after one minute." )
                              .arg( email->text().trimmed() ) );
                  fit();
               }
               else if ( operation == "device" && ( statusCode == 429 || statusCode == 422 || error == "mail_failed" ) )
               {
                  reset();
                  showStatus( statusCode == 429   ? tr( "Please wait before requesting another email." )
                              : statusCode == 422 ? tr( "Check your registration details and try again." )
                                                  : tr( "Email delivery failed. Check the address and try again." ) );
                  return;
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
               else if ( operation == "token" && error == "expired_token" )
               {
                  codeExpired();
                  return;
               }
               else if ( operation != "token" || error != "authorization_pending" )
               {
                  unexpected();
                  return;
               }
               timer.start( interval * 1000 );
               resend->setEnabled( !resendDelay->isActive() );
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
   if ( left <= renewalWindow )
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
            auto lock = QSharedPointer<QLockFile>::create( dir + "/reminder.lock" );
            if ( !lock->tryLock() )
            {
               return;
            }
            const auto path = dir + "/reminders.ini";
            const auto mark = QString::number( end ) + "/" + QString::number( left <= 86400 ? 1 : left <= 7 * 86400 ? 7 : 30 );
            if ( QSettings( path, QSettings::IniFormat ).contains( mark ) )
            {
               return;
            }
            auto manage = []
            {
               auto dialog = new US_RegistrationDialog;
               dialog->setAttribute( Qt::WA_DeleteOnClose );
               dialog->show();
            };
            // Retain the cross-process lock until the notice is destroyed.
            auto later = [lock, path, mark] { QSettings( path, QSettings::IniFormat ).setValue( mark, true ); };
            US_Notify::offerActions( QApplication::activeWindow(),
                                     tr( "UltraScan registration" ),
                                     tr( "Registration expires %1. You can continue working." ).arg( deadline( end ) ),
                                     { { tr( "Renew or import" ), manage } },
                                     { tr( "Later" ), later },
                                     Qt::NonModal );
         } );
   }
   return true;
}
