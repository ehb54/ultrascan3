//! \file gmp_composition_required.h
//! A build with qpdf must compose PDFs; only a build configured without it skips.
#ifndef GMP_COMPOSITION_REQUIRED_H
#define GMP_COMPOSITION_REQUIRED_H

#include "us_gmp_pdf_composer.h"

#include <gtest/gtest.h>

#ifdef US3_EXPECT_BASE_PDF
#define US3_REQUIRE_COMPOSITION() \
   ASSERT_TRUE( US_GmpPdfComposer::available() ) << "built with qpdf, but PDF composition is not available"
#else
#define US3_REQUIRE_COMPOSITION()                                 \
   if ( !US_GmpPdfComposer::available() )                         \
   {                                                              \
      GTEST_SKIP() << "built without PDF composition (US3_GMP_BASE_PDF=OFF)"; \
   }
#endif

#endif
