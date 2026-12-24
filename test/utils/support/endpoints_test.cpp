//! \file endpoints_test.cpp
// Built three times; see us3_add_endpoints_test() in test/utils/CMakeLists.txt.
#include "us_endpoints.h"

#include <gtest/gtest.h>

const QString origin = EXPECTED_ORIGIN;

TEST( US_EndpointsTest, RegistrationUsesTheConfiguredWebsite )
{
   EXPECT_EQ( US_Endpoints::registrationOrigin(), origin );
   EXPECT_EQ( US_Endpoints::registrationIssuer(), origin );
   EXPECT_EQ( US_Endpoints::registrationPage(), origin + "/register/" );
   EXPECT_EQ( US_Endpoints::registrationService( "device" ), origin + "/registration/v1/device/" );
   EXPECT_EQ( US_Endpoints::registrationRequest(), origin + "/request-license.php" );
   EXPECT_EQ( US_Endpoints::registrationUpdate(), origin + "/update-license-new.php" );
   EXPECT_EQ( US_Endpoints::registrationProbe(), origin + "/notices.json" );
}

TEST( US_EndpointsTest, NoticesUseTheirOwnSetting )
{
   EXPECT_EQ( US_Endpoints::notices(), QString( EXPECTED_NOTICES ) );
}

TEST( US_EndpointsTest, PublicPagesNeverFollowThePreviewSettings )
{
   EXPECT_EQ( US_Endpoints::homePage(), QString( "https://ultrascan.aucsolutions.com/" ) );
   EXPECT_EQ( US_Endpoints::downloadPage(), QString( "https://ultrascan3.aucsolutions.com/download.php" ) );
   EXPECT_EQ( US_Endpoints::licensePage(), QString( "https://ultrascan.aucsolutions.com/license.php" ) );
   EXPECT_EQ( US_Endpoints::contributorsPage(), QString( "https://www.ultrascan.aucsolutions.com/contributors.php" ) );
   EXPECT_EQ( US_Endpoints::aboutWebsite(), QString( "https://www.ultrascan.aucsolutions.com/" ) );
}
