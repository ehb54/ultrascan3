//! \file us_search_runs_main.cpp

#include "us_search_runs.h"
#include "us_license_t.h"
#include "us_license.h"

//! \brief Main program for US_SearchRuns. Loads translators and starts
//         the class

int main( int argc, char* argv[] )
{
   QApplication application( argc, argv );

   #include "main1.inc"

   // License is OK.  Start up.

   US_SearchRuns* w = new US_SearchRuns;
   w->show();                   //!< \memberof QWidget
   return application.exec();  //!< \memberof QApplication
}
