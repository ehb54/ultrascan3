//! \file test_us3_screenshot.cpp
#include "us3_gui_test_main.h"
#include "us3_screenshot.h"
#include <QLabel>
#include <QTemporaryDir>

class ScreenshotTest : public QObject
{
      Q_OBJECT
      const QByteArray outputBefore   = qgetenv( "US3_SCREENSHOT_DIR" );
      const QByteArray approvedBefore = qgetenv( "US3_SCREENSHOT_APPROVED" );

      static void      restore( const char* variable, const QByteArray& value )
      {
         value.isEmpty() ? qunsetenv( variable ) : qputenv( variable, value );
      }

   private slots:
      void init()
      {
         qunsetenv( "US3_SCREENSHOT_DIR" );
         qunsetenv( "US3_SCREENSHOT_APPROVED" );
      }

      void cleanupTestCase()
      {
         restore( "US3_SCREENSHOT_DIR", outputBefore );
         restore( "US3_SCREENSHOT_APPROVED", approvedBefore );
      }

      void drawsWithoutSavingInAnOrdinaryRun()
      {
         QLabel window( "Example" );
         US3_SCREENSHOT( &window, "example" );
         QVERIFY( !US3_Screenshot::take( nullptr, "example" ).isEmpty() );
         for ( const QString name : { "", "Example", "example_1", "../example", "example.png", "example-" } )
         {
            QVERIFY2( !US3_Screenshot::take( &window, name ).isEmpty(), qPrintable( name ) );
         }
      }

      void comparesWithTheApprovedPicture()
      {
         QTemporaryDir approved;
         QTemporaryDir output;
         QLabel        window( "Example" );
         window.resize( 120, 40 );
         window.setAutoFillBackground( true );

         qputenv( "US3_SCREENSHOT_DIR", QFile::encodeName( output.path() ) );
         qputenv( "US3_SCREENSHOT_APPROVED", QFile::encodeName( approved.path() ) );
         QVERIFY( US3_Screenshot::take( &window, "example" ).contains( "no approved picture" ) );
         QVERIFY( QFile::copy( output.filePath( "example.png" ), approved.filePath( "example.png" ) ) );
         QCOMPARE( US3_Screenshot::take( &window, "example" ), QString() );

         auto colors = window.palette();
         colors.setColor( QPalette::Window, Qt::darkRed );
         window.setPalette( colors );
         QVERIFY( US3_Screenshot::take( &window, "example" ).contains( "pixels" ) );
         window.resize( 121, 40 );
         QVERIFY( US3_Screenshot::take( &window, "example" ).contains( "changed size" ) );
      }

      void ignoresInvisibleDifferences()
      {
         QImage a( 4, 4, QImage::Format_RGB32 );
         a.fill( QColor( 100, 100, 100 ) );
         QImage b = a;
         b.setPixelColor( 1, 1, QColor( 110, 100, 100 ) );
         QCOMPARE( US3_Screenshot::differentPixels( a, b ), 0 );
         b.setPixelColor( 1, 1, QColor( 200, 100, 100 ) );
         QCOMPARE( US3_Screenshot::differentPixels( a, b ), 1 );
      }
};

US3_GUI_TEST_MAIN( ScreenshotTest )
#include "test_us3_screenshot.moc"
