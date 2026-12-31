//! \file us_registration.cpp
#include "us_registration.h"
#include "us_endpoints.h"
#include "us_registration_keys.h"
#include <memory>
#include <openssl/evp.h>

namespace
{
QByteArray encoded( const QByteArray& value )
{
   return value.toBase64( QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals );
}

QByteArray readFile( const QString& path )
{
   QFile file( path );
   if ( !file.open( QIODevice::ReadOnly ) )
   {
      return {};
   }
   return file.read( 4097 );
}

bool writeFile( const QString& path, const QByteArray& value )
{
   QSaveFile file( path );
   file.setDirectWriteFallback( false );
   return file.open( QIODevice::WriteOnly ) && file.setPermissions( QFile::ReadOwner | QFile::WriteOwner ) &&
          file.write( value ) == value.size() && file.commit();
}

bool verifies( const QByteArray& key, const QByteArray& input, const QByteArray& sig )
{
   if ( key.size() != 32 || sig.size() != 64 )
   {
      return false;
   }
   std::unique_ptr<EVP_PKEY, decltype( &EVP_PKEY_free )> pkey(
      EVP_PKEY_new_raw_public_key(
         EVP_PKEY_ED25519, nullptr, reinterpret_cast<const unsigned char*>( key.constData() ), key.size() ),
      EVP_PKEY_free );
   std::unique_ptr<EVP_MD_CTX, decltype( &EVP_MD_CTX_free )> ctx( EVP_MD_CTX_new(), EVP_MD_CTX_free );
   return pkey && ctx && EVP_DigestVerifyInit( ctx.get(), nullptr, nullptr, nullptr, pkey.get() ) == 1 &&
          EVP_DigestVerify( ctx.get(),
                            reinterpret_cast<const unsigned char*>( sig.constData() ),
                            sig.size(),
                            reinterpret_cast<const unsigned char*>( input.constData() ),
                            input.size() ) == 1;
}
}

bool US_Registration::enabled()
{
   return !registrationKeys.isEmpty();
}

QString US_Registration::directory()
{
   const auto root = qEnvironmentVariable( "US3_SETTINGS_ROOT" );
   return ( root.isEmpty() ? QStandardPaths::writableLocation( QStandardPaths::GenericConfigLocation ) : root ) +
          QStringLiteral( "/UltraScan3/registration" );
}

US_Registration US_Registration::check( const QByteArray& raw, qint64 now )
{
   US_Registration result;
   if ( raw.isEmpty() )
   {
      return result;
   }
   result.status = Invalid;
   if ( raw.size() > 4096 )
   {
      return result;
   }
   const auto parts = raw.trimmed().split( '.' );
   if ( parts.size() != 3 )
   {
      return result;
   }
   QList<QByteArray> decoded;
   for ( const auto& part : parts )
   {
      auto bytes = QByteArray::fromBase64( part, QByteArray::Base64UrlEncoding );
      if ( bytes.isEmpty() || encoded( bytes ) != part )
      {
         return result;
      }
      decoded << bytes;
   }
   const auto header = QJsonDocument::fromJson( decoded[0] ).object();
   const auto kid    = header.value( "kid" ).toString().toLatin1();
   // v1 has one deterministic JSON representation shared with the PHP writer.
   if ( !QRegularExpression( "^[A-Za-z0-9_-]{1,64}$" ).match( QString::fromLatin1( kid ) ).hasMatch() ||
        decoded[0] != QByteArray( R"({"alg":"Ed25519","kid":")" ) + kid + R"(","typ":"us3-reg+jws"})" )
   {
      return result;
   }
   if ( !registrationKeys.contains( kid ) )
   {
      result.status = Unsupported;
      return result;
   }
   if ( !verifies( registrationKeys.value( kid ), parts[0] + "." + parts[1], decoded[2] ) )
   {
      return result;
   }
   const auto payload = QJsonDocument::fromJson( decoded[1] ).object();
   if ( payload.value( "v" ) != QJsonValue( 1 ) )
   {
      result.status = Unsupported;
      return result;
   }
   auto       rid       = payload.value( "rid" ).toString().toLatin1();
   auto       term      = payload.value( "jti" ).toString().toLatin1();
   auto       issued    = payload.value( "iat" ).toVariant().toLongLong();
   auto       expiry    = payload.value( "exp" ).toVariant().toLongLong();
   const auto canonical = QByteArray( R"({"v":1,"iss":")" ) + US_Endpoints::registrationIssuer().toLatin1() +
                          R"(","aud":"ultrascan3","rid":")" + rid + R"(","jti":")" + term + R"(","iat":)" +
                          QByteArray::number( issued ) + R"(,"exp":)" + QByteArray::number( expiry ) + "}";
   if ( decoded[1] != canonical || rid.size() != 36 || term.size() != 36 || QUuid( QString::fromLatin1( rid ) ).isNull() ||
        QUuid( QString::fromLatin1( term ) ).isNull() || issued < 0 || expiry <= issued )
   {
      return result;
   }
   result.term   = term;
   result.expiry = expiry;
   result.status = now < issued ? Future : now >= expiry ? Expired : Valid;
   return result;
}

US_Registration US_Registration::current()
{
   const auto path    = directory() + "/current";
   auto       primary = check( readFile( path ) );
   if ( primary.status == Valid )
   {
      return primary;
   }
   auto backup = check( readFile( path + ".previous" ) );
   return backup.status == Valid ? backup : primary;
}

US_Registration US_Registration::install( const QByteArray& raw )
{
   auto candidate = check( raw );
   if ( candidate.status != Valid )
   {
      return candidate;
   }
   US_Registration error;
   error.status      = WriteError;
   const QString dir = directory();
   if ( !QDir().mkpath( dir ) )
   {
      return error;
   }
   QLockFile lock( dir + "/import.lock" );
   if ( !lock.tryLock( 1000 ) )
   {
      return error;
   }
   const QString path         = dir + "/current";
   const auto    currentState = current();
   if ( currentState.status == Valid && currentState.expiry > candidate.expiry )
   {
      error.status = Older;
      return error;
   }
   const auto old = readFile( path );
   if ( check( old ).status == Valid && !writeFile( path + ".previous", old ) )
   {
      return error;
   }
   if ( !writeFile( path, raw.trimmed() ) )
   {
      return error;
   }
   const auto saved = readFile( path );
   if ( saved != raw.trimmed() || check( saved ).status != Valid )
   {
      if ( check( old ).status == Valid )
      {
         writeFile( path, old );
      }
      return error;
   }
   return candidate;
}
