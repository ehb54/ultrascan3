//! \file us_endpoints.h
#ifndef US_ENDPOINTS_H
#define US_ENDPOINTS_H

#include "us_extern.h"

#include <QString>

/*! \brief The UltraScan web addresses used by the desktop programs.

    The registration website, its issuer and the notices feed are build
    settings (admin/cmake/Endpoints.cmake). The public pages are fixed, so a
    preview build still links to the real website.
*/
class US_UTIL_EXTERN US_Endpoints
{
   public:
      //! Scheme, host and port of the registration website, with no final slash
      static QString registrationOrigin();
      //! Issuer that a signed registration must name
      static QString registrationIssuer();
      //! Page where a person registers, approves a device or edits a profile
      static QString registrationPage();
      //! Registration service for one operation: device, token or current
      static QString registrationService( const QString& operation );
      //! Receives a new registration from the license window
      static QString registrationRequest();
      //! Receives an update or renewal from the license window
      static QString registrationUpdate();
      //! Small file on the registration website, used to test the connection
      static QString registrationProbe();

      //! Notices shown by the main window
      static QString notices();

      //! Home page opened from the Help menu
      static QString homePage();
      //! Upgrade page opened from the Help menu
      static QString downloadPage();
      //! Copyright and license page opened from the Help menu
      static QString licensePage();
      //! List of contributors linked from the splash screen
      static QString contributorsPage();
      //! Website address shown in the About window
      static QString aboutWebsite();
};

#endif
