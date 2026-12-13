//! \file us_link_ssl.cpp
#include "us_link_ssl.h"
#include "us_settings.h"

#include <QFile>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>

Link::Link( QString alias )
//Link::Link()
{
  connect(&server, &QSslSocket::readyRead, this, &Link::rx);
  connect(&server, &QSslSocket::disconnected, this, &Link::serverDisconnect);
  // Qt5 also declares a sslErrors() getter, so plain &QSslSocket::sslErrors is an ambiguous overload set there.
  connect(&server, qOverload< const QList< QSslError >& >( &QSslSocket::sslErrors ),
          this, &Link::sslErrors);
 
  certPath = US_Settings::etcDir() + QString("/optima/");

  disconnected_itself = false;
  connected_itself    = false;
  
  QString client_name = alias;
  client_name = client_name.simplified();
  client_name.replace(" ", "");
  client_name = client_name.toLower();
  
  // QString keyFile  = certPath + QString( "client.key" );
  // QString pemFile  = certPath + QString( "client.pem" );

  QString keyFile  = certPath + client_name + QString( ".key" );
  QString pemFile  = certPath + client_name + QString( ".pem" );
  
  //  qDebug() << "keyFile, pemFile -- " << keyFile << pemFile;

  server.setPrivateKey(keyFile, QSsl::Ec );
  server.setLocalCertificate(pemFile);

  qDebug() << "Client's certs directory: " << keyFile << pemFile;
   
  server.setPeerVerifyMode(QSslSocket::VerifyNone);

}

Link::Link( const Trust& trust )
{
  connect(&server, &QSslSocket::readyRead, this, &Link::rx);
  connect(&server, &QSslSocket::disconnected, this, &Link::serverDisconnect);
  connect(&server, qOverload< const QList< QSslError >& >( &QSslSocket::sslErrors ),
          this, &Link::sslErrors);

  trusted             = true;
  disconnected_itself = false;
  connected_itself    = false;

  QSslConfiguration conf = server.sslConfiguration();
  const QList< QSslCertificate > cas = QSslCertificate::fromPath( trust.caFile, QSsl::Pem );
  const QList< QSslCertificate > own = QSslCertificate::fromPath( trust.certFile, QSsl::Pem );
  QFile keyFile( trust.keyFile );
  QSslKey key;
  if ( keyFile.open( QIODevice::ReadOnly ) )
  {
    const QByteArray pem = keyFile.readAll();
    key = QSslKey( pem, QSsl::Ec );
    if ( key.isNull() )
      key = QSslKey( pem, QSsl::Rsa );
  }

  if ( cas.isEmpty() )
    trustError = "no CA certificate in " + trust.caFile;
  else if ( own.isEmpty() )
    trustError = "no client certificate in " + trust.certFile;
  else if ( key.isNull() )
    trustError = "no usable private key in " + trust.keyFile;
  else if ( trust.peerName.isEmpty() )
    trustError = "no expected peer name";

  // Only the configured CA is trusted, and the peer must carry the expected name
  conf.setCaCertificates( cas );
  conf.setPeerVerifyMode( QSslSocket::VerifyPeer );
  if ( !own.isEmpty() )
    conf.setLocalCertificate( own.first() );
  if ( !key.isNull() )
    conf.setPrivateKey( key );
  server.setSslConfiguration( conf );
  server.setPeerVerifyName( trust.peerName );
}

bool Link::connectVerified( const QString& host, int port, int msecs, QString& reason )
{
  if ( isVerifiedSession() )
    return true;
  if ( !trustError.isEmpty() )
  {
    reason = trustError;
    return false;
  }
  server.abort();
  rxBuffer.clear();
  lastSslErrors.clear();
  disconnected_itself = false;
  server.connectToHostEncrypted( host, port, server.peerVerifyName() );
  if ( !server.waitForEncrypted( msecs ) )
  {
    reason = server.errorString();
    if ( !lastSslErrors.isEmpty() )
      reason += ": " + lastSslErrors;
    server.abort();
    return false;
  }
  return isVerifiedSession();
}

bool Link::isVerifiedSession() const
{
  if ( server.state() != QAbstractSocket::ConnectedState || !server.isEncrypted() )
    return false;
  return !trusted || server.peerVerifyMode() == QSslSocket::VerifyPeer;
}

Link::WriteStatus Link::writeCommand( const QByteArray& line, int msecs, QString& note )
{
  if ( !isVerifiedSession() )
  {
    note = "no verified session";
    return NotSent;
  }
  const qint64 written = server.write( line );
  if ( written < 0 )
  {
    note = "the write was refused: " + server.errorString();
    return NotSent;
  }
  if ( written != line.size() )
  {
    note = QString( "only %1 of %2 bytes were accepted" ).arg( written ).arg( line.size() );
    return Uncertain;
  }
  if ( !server.waitForBytesWritten( msecs ) && ( server.bytesToWrite() > 0 || server.encryptedBytesToWrite() > 0 ) )
  {
    note = QString( "not flushed within %1 ms: %2" ).arg( msecs ).arg( server.errorString() );
    return Uncertain;
  }
  if ( server.state() != QAbstractSocket::ConnectedState )
  {
    note = "the connection closed during the write";
    return Uncertain;
  }
  note = "written and flushed";
  return Delivered;
}

bool Link::connectToServer( const QString& host, const int port )
{
  bool status_ok = false;

  // if ( !QDir( certPath ).exists() )
  //   return status_ok;

  
  server.connectToHostEncrypted(host, port);
  if (server.waitForEncrypted(15000))
    {
      //server.write("***qsslsocket_client_example sent this nothing command***\n");
      //status_ok = true;
      status_ok = server.waitForReadyRead(30000);
    }
  else
    {
      qDebug("Unable to connect to server");
      //exit(0);
    }

  return status_ok;
}

bool Link::connectToServer_init_check( const QString& host, const int port )
{
  bool status_ok = false;

  // if ( !QDir( certPath ).exists() )
  //   return status_ok;

  
  server.connectToHostEncrypted(host, port);
  if (server.waitForEncrypted(3000))
    {
      //server.write("***qsslsocket_client_example sent this nothing command***\n");
      //status_ok = true;
      status_ok = server.waitForReadyRead(3000);
    }
  else
    {
      qDebug("Unable to connect to server");
      //exit(0);
    }

  return status_ok;
}


void Link::stopOptima( void )
{
  server.write("9\n");
  // if (server.waitForEncrypted(10000)) {
  //   server.write("9\n");
  // }
  // else {
  //   qDebug("Unable to connect to server");
  //   //exit(0);
  // }
}

void Link::skipOptimaStage( void )
{
  server.write("6\n");
  // if (server.waitForEncrypted(10000)) {
  //   server.write("6\n");
  // }
  // else {
  //   qDebug("Unable to connect to server");
  //   //exit(0);
  // }
}

void Link::disconnectFromServer( void  )
{
  server.disconnectFromHost();
  qDebug() << "Closing Connection";
}

void Link::sslErrors(const QList<QSslError> &errors)
{
  QStringList texts;
  foreach (const QSslError &error, errors)
    {
      texts << error.errorString();
      qDebug() << error.errorString();
      // if ( QString (error.errorString() ).contains("The certificate is self-signed, and untrusted")  )
      // 	server.ignoreSslErrors(errors);
    }
  //server.ignoreSslErrors(errors);
  lastSslErrors = texts.join( "; " );
}

void Link::serverDisconnect(void)
{
  qDebug() << "Server disconnected from inside LINK -- e.g. [DROPPED CONNECTION]";
  disconnected_itself = true;

  //exit(0);
}

void Link::rx(void)
{
   connected_itself = true;

   // Messages are unframed JSON objects; a read may hold part of one or several
   rxBuffer += server.readAll();
   // optima sometimes returns 0xFF for the board
   rxBuffer.replace( '\xff', ' ' );

   int  depth    = 0;
   int  start    = -1;
   bool inString = false;
   bool escaped  = false;
   int  consumed = 0;
   for ( int ii = 0; ii < rxBuffer.size(); ii++ )
   {
      const char ch = rxBuffer.at( ii );
      if ( inString )
      {
         if ( escaped )
            escaped = false;
         else if ( ch == '\\' )
            escaped = true;
         else if ( ch == '"' )
            inString = false;
         continue;
      }
      if ( ch == '"' && depth > 0 )
         inString = true;
      else if ( ch == '{' )
      {
         if ( depth == 0 )
            start = ii;
         depth++;
      }
      else if ( ch == '}' && depth > 0 )
      {
         depth--;
         if ( depth == 0 )
         {
            parseStatus( rxBuffer.mid( start, ii - start + 1 ) );
            consumed = ii + 1;
         }
      }
      else if ( depth == 0 )
      {
         consumed = ii + 1;
      }
   }
   rxBuffer.remove( 0, consumed );
   if ( rxBuffer.size() > 1024 * 1024 )
      rxBuffer.clear();
}

void Link::parseStatus( const QByteArray& response_data )
{
   QJsonParseError parseerror;
   QJsonDocument json = QJsonDocument::fromJson(response_data, &parseerror );
   if ( parseerror.error ) {
      qDebug() << "Link::rx() json parse error " << parseerror.errorString() << "\n";
      qDebug() << "Link::rx() response_data " << response_data;
      return;
   }
   QJsonObject rootObj = json.object();

   if (
       rootObj.contains("elapsedTime") &&
       rootObj.contains("omega2T") &&
       rootObj.contains("speed") &&
       rootObj.contains("temperature") &&
       rootObj.contains("vacuum") &&
       rootObj.contains("stage") &&
       rootObj.contains("Running scan") &&
       rootObj.contains("Total scans")
       ) {

      const QStringList stage = rootObj["stage"].toString().split("/");
      elapsedTime = rootObj["elapsedTime"].toString();
      omega2T     = rootObj["omega2T"].toString();
      rpm         = rootObj["speed"].toString();
      temperature = rootObj["temperature"].toString();
      vacuum      = rootObj["vacuum"].toString();
      current_stage = stage.value( 0 );
      tot_stages  = stage.value( 1 );
      running_scans = rootObj["Running scan"].toString();
      tot_scans   = rootObj["Total scans"].toString();
      lastStatusAt = QDateTime::currentDateTimeUtc();
      emit statusReceived();
   } else {
      qDebug() << "Link::rx() received incorrect json\n";
      qDebug() << "Link::rx() response_data " << response_data;
   }
}
