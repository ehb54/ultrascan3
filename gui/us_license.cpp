//! \file gui/us_license.cpp
#include "us_license.h"
#include "us_defines.h"
#include "us_dialog_controls.h"
#include "us_help.h"
#include "us_http_post.h"
#include "us_license_t.h"
#include "us_notify.h"
#include "us_settings.h"

US_License::US_License( QWidget* parent, Qt::WindowFlags flags ) : US_Widgets( false, parent, flags )
{
   setWindowTitle( tr( "UltraScan III Registration" ) );
   auto outer  = new QVBoxLayout( this );
   auto scroll = new QScrollArea;
   scroll->setFrameShape( QFrame::NoFrame );
   scroll->setWidgetResizable( true );
   auto body   = new QWidget;
   auto layout = new QVBoxLayout( body );
   layout->setContentsMargins( 0, 0, 0, 0 );
   scroll->setWidget( body );
   outer->addWidget( scroll );

   registrationStatus = US_DialogControls::statusLabel( us_banner( QString(), 4 ), tr( "Registration status" ) );
   layout->addWidget( registrationStatus );
   systemInfo = us_label( QString(), 0, QFont::Normal );
   systemInfo->setWordWrap( true );
   systemInfo->setTextFormat( Qt::PlainText );
   layout->addWidget( systemInfo );
   layout->addWidget( us_banner( tr( "Registration details" ), 1 ) );

   auto form = new QFormLayout;
   form->setFieldGrowthPolicy( QFormLayout::AllNonFixedFieldsGrow );
   form->setRowWrapPolicy( QFormLayout::WrapLongRows );
   layout->addLayout( form );
   auto addField = [&]( const QString& caption, QWidget* control )
   {
      auto label = us_label( caption );
      label->setBuddy( control );
      control->setAccessibleName( caption );
      control->setMinimumHeight( control->fontMetrics().height() + 10 );
      form->addRow( label, control );
   };
   auto entry = [&]( const QString& caption, void ( US_License::*slot )( const QString& ) )
   {
      auto edit = us_lineedit( QString(), 0 );
      addField( caption, edit );
      connect( edit, &QLineEdit::textChanged, this, slot );
      return edit;
   };
   le_firstname   = entry( tr( "First name" ), &US_License::update_firstname );
   le_lastname    = entry( tr( "Last name" ), &US_License::update_lastname );
   le_email       = entry( tr( "Email address" ), &US_License::update_email );
   le_institution = entry( tr( "Institution" ), &US_License::update_institution );
   le_city        = entry( tr( "City" ), &US_License::update_city );
   cbb_state      = us_comboBox();
   states << "NON-US" << "AL" << "AR" << "AZ" << "CA" << "CO" << "CT"
          << "DC" << "DE" << "FL" << "GA" << "HI" << "IA" << "ID"
          << "IL" << "IN" << "KS" << "KY" << "LA" << "MA" << "MD"
          << "ME" << "MI" << "MN" << "MO" << "MS" << "MT" << "NC"
          << "ND" << "NE" << "NH" << "NJ" << "NM" << "NV" << "NY"
          << "OH" << "OK" << "OR" << "PA" << "PR" << "RI" << "SC"
          << "SD" << "TN" << "TX" << "UT" << "VA" << "VI" << "VT"
          << "WA" << "WI" << "WV" << "WY";


   cbb_state->addItems( states );
   addField( tr( "State" ), cbb_state );
   connect( cbb_state, &QComboBox::currentTextChanged, this, &US_License::update_state );
   cbb_licensetype = us_comboBox();
   types << "academic" << "commercial";
   cbb_licensetype->addItems( types );
   licensetype = types.first();
   addField( tr( "License type" ), cbb_licensetype );
   connect( cbb_licensetype, &QComboBox::currentTextChanged, this, &US_License::update_licensetype );
   layout->addStretch();

   auto helpButton  = us_pushbutton( tr( "Help" ) );
   auto closeButton = us_pushbutton( tr( "Close" ) );
   pb_update        = us_pushbutton( tr( "Register" ) );
   outer->addLayout( US_DialogControls::actionRow( { helpButton, closeButton, pb_update } ) );
   connect( helpButton, &QPushButton::clicked, this, &US_License::help );
   connect( closeButton, &QPushButton::clicked, this, &QWidget::close );
   connect( pb_update, &QPushButton::clicked, this, &US_License::update );
   updating_email = false;
   load_current();
   le_firstname->setFocus();
   US_DialogControls::fitScrollableDialog( this, scroll );
}

void US_License::help( void )
{
  online_help.show_help( "manual/register.html" );
}

QString US_License::titleCase( const QString& phrase )
{
  QString title = phrase; 
  bool    cap = true;

  for ( int i = 0; i < title.size(); i++ )
  {
    QChar c = title[ i ];
    
    if ( c == QChar( ' ' ) ) cap = true;
    
    if ( cap )
    {
      title[ i ] = c.toUpper();
      cap = false;
    }
    else
      title[ i ] = c.toLower();
  }

  return title;
}

void US_License::load_current( void )
{
  lastname    = "";
  firstname   = "";
  institution = "";
  address     = "n/a";
  city        = "";
  state       = "NON-US";
  zip         = "n/a";
  phone       = "n/a";
  email       = "";
  version     = US_Version;  // us_defines.h
  validation  = "";
  expiration  = "";

  os          = titleCase( OS );
  platform    = titleCase( PLATFORM );
   
  QStringList license = US_Settings::license();

  if ( license.size() >= 12 )
  {
    lastname    = license [ 0 ];
    firstname   = license [ 1 ];
    institution = license [ 2 ];
    address     = license [ 3 ];
    city        = license [ 4 ];
    state       = license [ 5 ];
    zip         = license [ 6 ];
    phone       = license [ 7 ];
    email       = license [ 8 ];
    platform    = titleCase( license [ 9 ]  );
    os          = titleCase( license [ 10 ] );
    version     = license [ 11 ];
  }

  if ( license.size() == 14 )
  {
    validation  = license [ 12 ];
    expiration  = license [ 13 ];
  }
  // Force unused fields to "n/a"
  address     = "n/a";
  zip         = "n/a";
  phone       = "n/a";

  update_screen();
}

void US_License::update_screen( void )
{
  le_firstname   ->setText( firstname   );
  le_lastname    ->setText( lastname    );
  le_institution ->setText( institution );
  le_city        ->setText( city        );
  le_email       ->setText( email       );

  systemInfo->setText( tr( "UltraScan %1   •   %2 / %3" ).arg( version, platform, os ) );

  // License type
  for ( int i = 0; i < types.count(); i++ )
  {
    if ( licensetype == types.at( i ) )
    {
      cbb_licensetype->setCurrentIndex( i );
      break;
    }
  }

  // State
  for ( int i = 0; i < states.count(); i++ )
  {
    if ( state == states.value( i ) )
    {
      cbb_state->setCurrentIndex( i );
      break;
     }
   } 

  // Update status
  QString error;
  const int status  = US_License_t::isValid( error );
  QString   message = tr( "Registration required" );
  if ( status == US_License_t::OK || status == US_License_t::Expired )
  {
     const bool valid = status == US_License_t::OK;
     message          = ( valid ? tr( "Registered through %1" ) : tr( "Registration expired on %1" ) ).arg( expiration );
     pb_update->setText( tr( "Update / Renew" ) );
  }
  else if ( status == US_License_t::Pending )
  {
     message = tr( "Check your email, then finish registration." );
     pb_update->setText( tr( "Finish Registration" ) );
  }
  else if ( status != US_License_t::Missing )
  {
     message = tr( "Registration is not valid on this computer." );
  }
  registrationStatus->setText( message );
}

void US_License::update( void )
{
   // The registration scripts refuse a request with any of these empty
   QStringList missing;

   if ( firstname.isEmpty() )
   {
      missing << tr( "First name" );
   }
   if ( lastname.isEmpty() )
   {
      missing << tr( "Last name" );
   }
   if ( email.isEmpty() )
   {
      missing << tr( "E-mail Address" );
   }
   if ( institution.isEmpty() )
   {
      missing << tr( "Institution" );
   }
   if ( city.isEmpty() )
   {
      missing << tr( "City" );
   }
   if ( state.isEmpty() )
   {
      missing << tr( "State" );
   }

   if ( !missing.isEmpty() )
   {
      US_Notify::warning( this,
                          tr( "Request Error" ),
                          tr( "Your request is incomplete.\n"
                              "Please fill in: %1." )
                             .arg( missing.join( ", " ) ) );

      return;
   }

   // Catches typing mistakes only; the server makes the full check
   static const QRegularExpression address( "^[^\\s@]+@[^\\s@.]+(\\.[^\\s@.]+)+$" );
   if ( !address.match( email ).hasMatch() )
   {
      US_Notify::warning( this, tr( "Request Error" ), tr( "Please enter a valid email address, such as name@example.org." ) );
      le_email->setFocus();
      return;
   }

  // Nothing is sent or saved unless the registration server can be reached.
  // This comes before the e-mail-change question, so nobody is asked to
  // confirm a change that cannot be sent.
  if ( !server_reachable() )
  {
     return;
  }

  // If the email address has changed, just do a normal request.
  QStringList license = pendingRequest.isEmpty() ? US_Settings::license() : pendingRequest;

  if ( license.size() > 8 )
  {
    // qDebug() << "license len > 8";
    if ( le_email->text() != license[ 8 ] )
    {
       if ( US_Notify::confirm( this,
                                tr( "Change email address?" ),
                                tr( "You will need to verify the new email address. Continue?" ),
                                US_Notifier::Choices::YesOrNo ) )
       {
          request();
       }
       return;
    }
  }
  else
  {
    request();
    return;
  }

//qDebug() << "requesting update";
  // Send request
  QString url     = "https://ultrascan.aucsolutions.com/update-license-new.php";
  US_HttpPost* transmit = new US_HttpPost( url, form_data() );
  connect( transmit, &US_HttpPost::US_Http_post_response, this, &US_License::update_response );
}

// Process response
void US_License::update_response( const QString& response )
{
  QStringList data = response.split( "-" );

  int error = data[ 0 ].toInt();

  // 5: the server has no record of this email.  If the saved registration
  // is still pending (12 entries: saved by request(), no key yet), its
  // request never succeeded (refused, or lost to a network error), so send
  // the request again.  Otherwise every later attempt with this address
  // would end here.  The size is tested directly, because isValid() reports
  // a pending record from another platform or OS as BadPlatform or BadOS.
  if ( error == 5 && ( !pendingRequest.isEmpty() || US_Settings::license().size() == 12 ) )
  {
     request();
     return;
  }

  // 7: the email was never confirmed, perhaps because the message was lost
  if ( error == 7 )
  {
     if ( US_Notify::confirm( this,
                              tr( "Email not confirmed" ),
                              tr( "This email address has not been confirmed yet. Open the link in the confirmation email, "
                                  "then select 'Finish Registration'.\n\n"
                                  "If you did not receive it, check your spam folder. Send another confirmation email?" ),
                              US_Notifier::Choices::YesOrNo ) )
     {
        request();
     }
     return;
  }

  // 0 comes with a key and an expiration; a shorter reply is an error
  if ( error == 0 && data.size() >= 3 )
  {
    validation = data[ 1 ];
    expiration = data[ 2 ];
    version    = US_Version;

    if ( save() ) 
    {
      pb_update->setText( "Update / Renew" );
      update_screen();
      emit registrationSaved();
    }

    // After registration, ensure basic user directories are created
    QDir dir;
    dir.mkpath( US_Settings::dataDir() );
    dir.mkpath( US_Settings::resultDir() );
    dir.mkpath( US_Settings::reportDir() );
    dir.mkpath( US_Settings::tmpDir() );
  }
  else
    // Process possible errors
    US_Notify::warning( this, tr( "Update Error" ), response );
}

void US_License::request( void )
{
   //qDebug() << "Starting Req";
   // A new request is for this computer (form_data() sends PLATFORM and OS),
   // whatever a saved record from another one says
   platform = titleCase( PLATFORM );
   os       = titleCase( OS );

   // A failed POST must never replace a usable license.
   QStringList license;
   license << lastname << firstname << institution << address << city << state << zip << phone << email << platform.toLower()
           << os.toLower() << version;

   pendingRequest = license;

   // Send request
   //qDebug() << "sending: " << form_data();
   QString      url      = "https://ultrascan.aucsolutions.com/request-license.php";
   US_HttpPost* transmit = new US_HttpPost( url, form_data() );
   connect( transmit, &US_HttpPost::US_Http_post_response, this, &US_License::request_response );
}

void US_License::request_response( const QString& response )
{
  QStringList data = response.split( "-" );
  //qDebug() << data;
  int error = data[ 0 ].toInt();

  //qDebug() << "Request response data: " << error;
  if ( error == 0 )
  {
     pb_update->setText( tr( "Finish Registration" ) );
     registrationStatus->setText( tr( "Check your email, then finish registration." ) );

     US_Notify::information( this,
                             tr( "Request Success" ),
                             tr( "You have been sent an email to confirm your request.\n"
                                 "After you respond to the email, select 'Finish Registration'." ) );
  }
  else
  {
    // Process possible errors
    US_Notify::warning( this, tr( "Request Error" ), response );

    return;
  } 
}

// The body of a registration POST (application/x-www-form-urlencoded).
// Each value is percent-encoded, so an '&', '=', '+' or '%' in a field
// reaches the server as typed.  The bytes stay Latin-1, as they were when
// the values went unencoded, so the server stores what it stored before.
QString US_License::form_data( void ) const
{
   const QStringList names  = { "firstname", "lastname", "institution", "address",  "city",    "state",      "zip",
                                "phone",     "email",    "os",          "platform", "version", "licensetype" };
   const QStringList values = { firstname, lastname, institution, address,  city,       state,      zip,
                                phone,     email,    OS,          PLATFORM, US_Version, licensetype };
   QStringList       items;

   Q_ASSERT( names.size() == values.size() );
   for ( int i = 0; i < names.size(); i++ )
   {
      items << names[i] + "=" + QString::fromLatin1( values[i].toLatin1().toPercentEncoding() );
   }

   return items.join( "&" );
}

bool US_License::save( void )
{
  QString     error;
  QString     message;
  QStringList license;

  license << lastname              << firstname 
          << institution           << address 
          << city                  << state                 
          << zip                   << phone       
          << email                 << platform.toLower() 
          << os.toLower()          << version   
          << validation.toUpper()  << expiration; 

  bool isOK = false;
  switch ( US_License_t::isValid( error, license ) )
  {
    case US_License_t::Expired:
      message = tr( "Failure.\n"
          "The date of the registration is more than one year ago." );
      break;

    case US_License_t::Invalid:
      message = tr( "Failure.\n"
          "The data presented is invalid." ) + error;
      break;

    case US_License_t::BadPlatform:
      message = tr( "Failure.\n"
          "The wrong hardware architecture has been selected." );
      break;

    case US_License_t::BadOS:
      message = tr( "Failure.\n"
          "The wrong operating system has been selected." );
      break;

    case US_License_t::OK:
      US_Settings::set_license( license );
      pendingRequest.clear();
      message        = tr( "Success.\n"
          "The registration has been saved successfully." );
      isOK           = true;
      updating_email = false;
      break;

    default:
      message = tr( "An unknown error occured." );
      break;
  }

  US_Notify::information( this, tr( "License save results" ), message );
  return isOK;
}

QString US_License::trim( const QString& st )
{
   QString s = st;
   QRegularExpression blanks( "(^\\s+)|(\\s+$)" );

   s.replace( blanks, "" );
   return s;
}

// Can the registration server be reached on port 443 (HTTPS)?  This asks for
// the small static file the main window reads its notices from, the same way
// US_HttpPost sends a registration: through the same proxy, with the same TLS
// settings.  Any HTTP answer means the port is open, a redirect included.
// Otherwise the user is told why, and update() stops before anything is sent
// or saved.  It also stops, without a message, if the dialog was closed
// during the check.
bool US_License::server_reachable( void )
{
   const int         timeout_s = 15;
   const QUrl        url( "https://ultrascan.aucsolutions.com/notices.json" );
   QNetworkRequest   request( url );
   QSslConfiguration conf = request.sslConfiguration();

   conf.setPeerVerifyMode( QSslSocket::VerifyNone ); // as in US_HttpPost
   request.setSslConfiguration( conf );
   // Qt 6 follows redirects by default; the server's own answer is enough
   request.setAttribute( QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy );

   QNetworkAccessManager manager;
   QEventLoop            loop;
   QTimer                timer;
   QNetworkReply*        reply   = manager.head( request );
   const bool            visible = isVisible();

   timer.setSingleShot( true );
   connect( &timer, &QTimer::timeout, reply, &QNetworkReply::abort );
   connect( reply, &QNetworkReply::finished, &loop, &QEventLoop::quit );
   timer.start( timeout_s * 1000 );

   // The loop holds back clicks and key presses and delivers them when it
   // ends.  They then reach a disabled dialog, which drops them, so another
   // click on Register cannot start a second request.
   setEnabled( false );
   QApplication::setOverrideCursor( Qt::WaitCursor );
   if ( !reply->isFinished() )
   {
      loop.exec( QEventLoop::ExcludeUserInputEvents );
   }
   QCoreApplication::processEvents();
   QApplication::restoreOverrideCursor();
   setEnabled( true );

   const bool closed    = visible && !isVisible();
   const bool reachable = !closed && reply->attribute( QNetworkRequest::HttpStatusCodeAttribute ).isValid();

   if ( !reachable && !closed )
   {
      // Only the timer aborts the request
      const QString why = reply->error() == QNetworkReply::OperationCanceledError
                             ? tr( "No answer within %1 seconds." ).arg( timeout_s )
                             : reply->errorString();

      US_Notify::warning( this,
                          tr( "Connection Error" ),
                          tr( "UltraScan cannot reach the registration server\n"
                              "%1 on port %2 (HTTPS):\n"
                              "%3\n\n"
                              "Nothing has been sent or saved.\n\n"
                              "Please check your network connection and try again.  "
                              "If this keeps happening, a firewall or proxy may be "
                              "blocking outgoing HTTPS to %1; your network "
                              "administrator must allow it, at least temporarily, "
                              "to obtain or renew the license." )
                             .arg( url.host(), QString::number( url.port( 443 ) ), why ) );
   }

   delete reply;
   return reachable;
}
