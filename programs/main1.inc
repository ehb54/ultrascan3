/*! \file main1.inc

 \brief A standard main program for UltraScan III processes.

 This code fragment adds internationalization and checks for a 
 proper UltraScan license prior to launching the main program.

 \code
 Usage:
   // Other includes 

int main( int argc, char* argv[] )
{
  QApplication application( argc, argv );

  #include "main.1"
  // License is OK.  Start up.

  US_Config w;  // Use main class of choice here
  w.show();
  return application.exec();
  \endcode
}

*/

//! \brief Standard main program startup include file

  // Set up language localization
  QString locale = QLocale::system().name();
  QString program = application.applicationFilePath();
  program.remove( QRegularExpression( "/.*/" ) );

  QTranslator translator1;
  translator1.load( program + "_" + locale );
  application.installTranslator( &translator1 );

  QTranslator translator2;
  translator2.load( QString( "us_gui_" ) + locale );
  application.installTranslator( &translator2 );

  QTranslator translator3;
  translator3.load( QString( "us_utils_" ) + locale );
  application.installTranslator( &translator3 );

  QTranslator translator4;
  translator3.load( QString( "us_db_" ) + locale );
  application.installTranslator( &translator4 );

  if ( !US_RegistrationDialog::allowStartup() )
  {
     return 1;
  }
