//! \file registration_issuer_test.cpp
// Signs registrations with a test key and checks which issuer is accepted.
// Built twice; see us3_add_issuer_test() in test/utils/CMakeLists.txt.
#include "us_endpoints.h"
#include "us_registration.h"

#include <gtest/gtest.h>
#include <memory>
#include <openssl/evp.h>

namespace
{
const QByteArray production = "https://ultrascan.aucsolutions.com";
const QByteArray preview    = "https://localhost:18443";
const QByteArray trusted    = EXPECTED_ORIGIN;
const QByteArray other      = trusted == production ? preview : production;
const qint64     now        = 1000;

QByteArray       base64( const QByteArray& value )
{
   return value.toBase64( QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals );
}

// The seed belongs to the "test" public key in test/utils/CMakeLists.txt.
QByteArray registration( const QByteArray& issuer, char seed = 7 )
{
   const QByteArray rid    = "11111111-1111-4111-8111-111111111111";
   const QByteArray header = R"({"alg":"Ed25519","kid":"test","typ":"us3-reg+jws"})";
   const QByteArray payload =
      R"({"v":1,"iss":")" + issuer + R"(","aud":"ultrascan3","rid":")" + rid + R"(","jti":")" + rid + R"(","iat":900,"exp":1100})";
   const QByteArray                                      input = base64( header ) + "." + base64( payload );
   const QByteArray                                      secret( 32, seed );
   std::unique_ptr<EVP_PKEY, decltype( &EVP_PKEY_free )> key(
      EVP_PKEY_new_raw_private_key(
         EVP_PKEY_ED25519, nullptr, reinterpret_cast<const unsigned char*>( secret.constData() ), secret.size() ),
      EVP_PKEY_free );
   std::unique_ptr<EVP_MD_CTX, decltype( &EVP_MD_CTX_free )> context( EVP_MD_CTX_new(), EVP_MD_CTX_free );
   QByteArray                                                signature( 64, 0 );
   size_t                                                    size = 64;
   EXPECT_EQ( EVP_DigestSignInit( context.get(), nullptr, nullptr, nullptr, key.get() ), 1 );
   EXPECT_EQ( EVP_DigestSign( context.get(),
                              reinterpret_cast<unsigned char*>( signature.data() ),
                              &size,
                              reinterpret_cast<const unsigned char*>( input.constData() ),
                              input.size() ),
              1 );
   return input + "." + base64( signature );
}
} // namespace

TEST( US_RegistrationIssuerTest, AcceptsTheConfiguredIssuer )
{
   EXPECT_EQ( US_Endpoints::registrationIssuer(), QString( trusted ) );
   EXPECT_EQ( US_Registration::check( registration( trusted ), now ).status, US_Registration::Valid );
}

TEST( US_RegistrationIssuerTest, RejectsAnyOtherIssuer )
{
   for ( const auto& issuer : { other, trusted + "/", trusted + ".example", QByteArray() } )
   {
      EXPECT_EQ( US_Registration::check( registration( issuer ), now ).status, US_Registration::Invalid ) << issuer.constData();
   }
}

TEST( US_RegistrationIssuerTest, RejectsTheRightIssuerWithTheWrongSignature )
{
   EXPECT_EQ( US_Registration::check( registration( trusted, 8 ), now ).status, US_Registration::Invalid );
}
