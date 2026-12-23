//! \file us3_screenshot.h
#ifndef US3_SCREENSHOT_H
#define US3_SCREENSHOT_H

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QPixmap>
#include <QRegularExpression>
#include <QTest>
#include <QWidget>

//! Takes a picture of a window in a GUI test. scripts/screenshots.sh sets the two variables:
//! US3_SCREENSHOT_DIR       save every picture here
//! US3_SCREENSHOT_APPROVED  also compare it with the approved picture of the same name here
//! With neither set the window is still drawn, so an ordinary test run catches a window that cannot be.
namespace US3_Screenshot
{
//! Pixels that differ visibly. Small differences in smoothing do not count. -1 for another size.
inline int differentPixels( const QImage& a, const QImage& b )
{
   constexpr int visible = 24;
   if ( a.size() != b.size() )
   {
      return -1;
   }
   int count = 0;
   for ( int y = 0; y < a.height(); ++y )
   {
      for ( int x = 0; x < a.width(); ++x )
      {
         const QRgb p = a.pixel( x, y );
         const QRgb q = b.pixel( x, y );
         if ( qAbs( qRed( p ) - qRed( q ) ) > visible || qAbs( qGreen( p ) - qGreen( q ) ) > visible ||
              qAbs( qBlue( p ) - qBlue( q ) ) > visible )
         {
            ++count;
         }
      }
   }
   return count;
}

//! \return An empty string, or what is wrong
inline QString take( QWidget* window, const QString& name )
{
   static const QRegularExpression valid( "^[a-z0-9]+(-[a-z0-9]+)*$" );
   if ( !valid.match( name ).hasMatch() )
   {
      return "Use lower-case words joined by hyphens for the picture name: " + name;
   }
   if ( window == nullptr )
   {
      return "No window for " + name;
   }
   QApplication::setCursorFlashTime( 0 );
   QApplication::processEvents();
   const QImage picture = window->grab().toImage().convertToFormat( QImage::Format_RGB32 );
   if ( picture.isNull() )
   {
      return "Could not draw " + name;
   }

   const QString output = qEnvironmentVariable( "US3_SCREENSHOT_DIR" );
   if ( output.isEmpty() )
   {
      return QString();
   }
   const QString file = QDir( output ).filePath( name + ".png" );
   if ( !QDir().mkpath( output ) || !picture.save( file ) )
   {
      return "Could not save " + file;
   }

   const QString approved = qEnvironmentVariable( "US3_SCREENSHOT_APPROVED" );
   if ( approved.isEmpty() )
   {
      return QString();
   }
   const QImage expected( QDir( approved ).filePath( name + ".png" ) );
   if ( expected.isNull() )
   {
      return name + " has no approved picture. Run scripts/screenshots.sh update.";
   }
   const int changed = differentPixels( picture, expected.convertToFormat( QImage::Format_RGB32 ) );
   if ( changed != 0 )
   {
      return changed < 0 ? QString( "%1 changed size from %2x%3 to %4x%5." )
                              .arg( name )
                              .arg( expected.width() )
                              .arg( expected.height() )
                              .arg( picture.width() )
                              .arg( picture.height() )
                         : QString( "%1 changed in %2 pixels." ).arg( name ).arg( changed );
   }
   return QString();
}
}

//! Take a picture of \p window in a test. Give each picture its own \p name. A difference fails the
//! test but does not end it, so one run shows every picture that changed.
#define US3_SCREENSHOT( window, name )                                                                                             \
   do                                                                                                                              \
   {                                                                                                                               \
      const QString screenshotProblem = US3_Screenshot::take( window, name );                                                      \
      QTest::qVerify( screenshotProblem.isEmpty(), name, qPrintable( screenshotProblem ), __FILE__, __LINE__ );                    \
   } while ( false )

#endif
