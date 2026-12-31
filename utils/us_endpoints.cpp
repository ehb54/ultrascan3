//! \file us_endpoints.cpp
#include "us_endpoints.h"

#ifdef US3_HAS_ENDPOINTS_CONFIG_H
#include "us_endpoints_config.h"
#else
// qmake builds have no settings. Keep these equal to admin/cmake/Endpoints.cmake.
#define US3_REGISTRATION_ORIGIN "https://ultrascan.aucsolutions.com"
#define US3_REGISTRATION_ISSUER "https://ultrascan.aucsolutions.com"
#define US3_NOTICES_URL "https://ultrascan.aucsolutions.com/notices.json"
#endif

// Global tables call these functions before main(), so keep no static objects here.

QString US_Endpoints::registrationOrigin()
{
   return QStringLiteral( US3_REGISTRATION_ORIGIN );
}

QString US_Endpoints::registrationIssuer()
{
   return QStringLiteral( US3_REGISTRATION_ISSUER );
}

QString US_Endpoints::registrationRequest()
{
   return registrationOrigin() + QStringLiteral( "/request-license.php" );
}

QString US_Endpoints::registrationUpdate()
{
   return registrationOrigin() + QStringLiteral( "/update-license-new.php" );
}

QString US_Endpoints::registrationProbe()
{
   return registrationOrigin() + QStringLiteral( "/notices.json" );
}

QString US_Endpoints::notices()
{
   return QStringLiteral( US3_NOTICES_URL );
}

QString US_Endpoints::homePage()
{
   return QStringLiteral( "http://www.ultrascan3.aucsolutions.com/" );
}

QString US_Endpoints::downloadPage()
{
   return QStringLiteral( "http://www.ultrascan3.aucsolutions.com/download.php" );
}

QString US_Endpoints::contributorsPage()
{
   return QStringLiteral( "https://www.ultrascan.aucsolutions.com/contributors.php" );
}

QString US_Endpoints::aboutWebsite()
{
   return QStringLiteral( "https://www.ultrascan.aucsolutions.com/" );
}
