//! \file test_us_gmp_signing_main.cpp
// Runs the GMP signing tests under a QGuiApplication: rendering needs fonts
// and a paint device, which the offscreen platform provides.
#include <gtest/gtest.h>

#include <QGuiApplication>

int main( int argc, char** argv )
{
   if ( qEnvironmentVariableIsEmpty( "QT_QPA_PLATFORM" ) )
   {
      qputenv( "QT_QPA_PLATFORM", "offscreen" );
   }
   QGuiApplication app( argc, argv );
   ::testing::InitGoogleTest( &argc, argv );
   return RUN_ALL_TESTS();
}
