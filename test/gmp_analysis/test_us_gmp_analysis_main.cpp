//! \file test_us_gmp_analysis_main.cpp
#include <gtest/gtest.h>

#include <QCoreApplication>

int main( int argc, char** argv )
{
   QCoreApplication app( argc, argv );
   ::testing::InitGoogleTest( &argc, argv );
   return RUN_ALL_TESTS();
}
