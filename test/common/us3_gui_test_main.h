#ifndef US3_GUI_TEST_MAIN_H
#define US3_GUI_TEST_MAIN_H

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "us_defines.h"
#include "us_settings.h"

// QVERIFY that static analysers can see through: they cannot tell that QVERIFY returns when it fails, and then report
// the following use of a pointer it checked as a null dereference.
#define US3_QVERIFY( condition )                                                                                                   \
   do                                                                                                                              \
   {                                                                                                                               \
      if ( !( condition ) )                                                                                                        \
      {                                                                                                                            \
         QFAIL( "'" #condition "' returned FALSE" );                                                                               \
      }                                                                                                                            \
   } while ( false )

// Configure headless rendering and isolate settings before QApplication starts.
#define US3_GUI_TEST_MAIN( TestClass )                                                                                             \
   int main( int argc, char** argv )                                                                                               \
   {                                                                                                                               \
      if ( qEnvironmentVariableIsEmpty( "QT_QPA_PLATFORM" ) )                                                                      \
      {                                                                                                                            \
         qputenv( "QT_QPA_PLATFORM", "offscreen" );                                                                                \
      }                                                                                                                            \
      if ( qEnvironmentVariableIsEmpty( "QT_OPENGL" ) )                                                                            \
      {                                                                                                                            \
         qputenv( "QT_OPENGL", "software" );                                                                                       \
      }                                                                                                                            \
      if ( qEnvironmentVariableIsEmpty( "LIBGL_ALWAYS_SOFTWARE" ) )                                                                \
      {                                                                                                                            \
         qputenv( "LIBGL_ALWAYS_SOFTWARE", "1" );                                                                                  \
      }                                                                                                                            \
                                                                                                                                   \
      QStandardPaths::setTestModeEnabled( true );                                                                                  \
                                                                                                                                   \
      /* Redirect before QApplication: theme setup caches the settings store. */                                                   \
      QTemporaryDir sandbox( QDir::tempPath() + "/ultrascan3-gui-test-XXXXXX" );                                                   \
      if ( !sandbox.isValid() )                                                                                                    \
      {                                                                                                                            \
         return 2;                                                                                                                 \
      }                                                                                                                            \
                                                                                                                                   \
      const QString settingsRoot  = sandbox.path() + "/settings";                                                                  \
      const QString workRoot      = sandbox.path() + "/work";                                                                      \
      const QString importRoot    = workRoot + "/imports";                                                                         \
      const QString temporaryRoot = workRoot + "/tmp";                                                                             \
      QDir().mkpath( settingsRoot );                                                                                               \
      QDir().mkpath( importRoot );                                                                                                 \
      QDir().mkpath( temporaryRoot );                                                                                              \
                                                                                                                                   \
      qputenv( "US3_TEST_SANDBOX", QFile::encodeName( sandbox.path() ) );                                                          \
      qputenv( "US3_TEST_SETTINGS_ROOT", QFile::encodeName( settingsRoot ) );                                                      \
      qputenv( "US3_TEST_WORK_ROOT", QFile::encodeName( workRoot ) );                                                              \
      /* Use INI files; setPath cannot redirect native macOS/Windows stores. */                                                    \
      qputenv( "US3_SETTINGS_ROOT", QFile::encodeName( settingsRoot ) );                                                           \
      qunsetenv( "US3_DEBUG_DEFAULTS" );                                                                                           \
      qunsetenv( "US3_DEBUG_DEFAULTS_FILE" );                                                                                      \
      qputenv( "US3_DEBUG_DEFAULTS_IGNORE_BUILD", "1" );                                                                           \
      qputenv( "US3_DEBUG_DEFAULTS_IGNORE_SITE", "1" );                                                                            \
      QSettings::setPath( QSettings::IniFormat, QSettings::UserScope, settingsRoot );                                              \
      QSettings::setPath( QSettings::IniFormat, QSettings::SystemScope, settingsRoot );                                            \
                                                                                                                                   \
      QApplication app( argc, argv );                                                                                              \
      QCoreApplication::setApplicationName( "ultrascan3-qtest" );                                                                  \
      QCoreApplication::setOrganizationName( US3 );                                                                                \
                                                                                                                                   \
      US_Settings::reload_debug_defaults();                                                                                        \
      US_Settings::set_workBaseDir( workRoot );                                                                                    \
      US_Settings::set_importDir( importRoot );                                                                                    \
      US_Settings::set_tmpDir( temporaryRoot );                                                                                    \
                                                                                                                                   \
      TestClass testObject;                                                                                                        \
      return QTest::qExec( &testObject, argc, argv );                                                                              \
   }

#endif
