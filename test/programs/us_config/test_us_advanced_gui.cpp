//! \file test_us_advanced_gui.cpp
#include "us3_gui_test_main.h"
#include "us_advanced.h"

#include <QMessageBox>
#include <QPushButton>
#include <QTextEdit>
#include <QTimer>

namespace
{
QPushButton* findButton( QWidget* root, const QString& text )
{
   for ( QPushButton* btn : root->findChildren<QPushButton*>() )
   {
      if ( btn->text() == text )
      {
         return btn;
      }
   }
   return nullptr;
}
} // namespace

class US_AdvancedGuiTest : public QObject
{
      Q_OBJECT

   private slots:
      void cleanup()
      {
         qunsetenv( "US3_DEBUG_DEFAULTS" );
         qunsetenv( "US3_DEBUG_DEFAULTS_FILE" );
         qputenv( "US3_DEBUG_DEFAULTS_IGNORE_BUILD", "1" );
         qputenv( "US3_DEBUG_DEFAULTS_IGNORE_SITE", "1" );
         US_Settings::reload_debug_defaults();
         US_Settings::set_debug_text( QStringList() );
      }

      void hidesInstallationDefaultsWhenUnconfigured()
      {
         US_Settings::set_debug_text( QStringList( { "2dsaTiming" } ) );

         US_Advanced window;
         window.setAttribute( Qt::WA_DeleteOnClose, false );

         const QList<QTextEdit*> edits = window.findChildren<QTextEdit*>();
         QCOMPARE( edits.size(), 2 );
         QTextEdit* userEdit     = edits.at( 0 );
         QTextEdit* defaultsEdit = edits.at( 1 );

         QCOMPARE( userEdit->toPlainText(), QString( "2dsaTiming" ) );
         QVERIFY( !userEdit->isReadOnly() );
         QVERIFY( defaultsEdit->isReadOnly() );
         QVERIFY( defaultsEdit->isHidden() );
      }

      void displaysInstallationDefaultsReadOnlyAndSavesOnlyUserEntries()
      {
         qputenv( "US3_DEBUG_DEFAULTS", "SimFloat=on,SimFloatNNLS=on" );
         US_Settings::reload_debug_defaults();
         US_Settings::set_debug_text( QStringList() );

         US_Advanced window;
         window.setAttribute( Qt::WA_DeleteOnClose, false );

         const QList<QTextEdit*> edits = window.findChildren<QTextEdit*>();
         QCOMPARE( edits.size(), 2 );
         QTextEdit* userEdit     = edits.at( 0 );
         QTextEdit* defaultsEdit = edits.at( 1 );

         QVERIFY( !defaultsEdit->isHidden() );
         QVERIFY( defaultsEdit->isReadOnly() );
         QCOMPARE( defaultsEdit->toPlainText(), QString( "SimFloat=on\nSimFloatNNLS=on" ) );
         QVERIFY( userEdit->toPlainText().isEmpty() );

         // Save a user override; installation defaults must not be written into user QSettings.
         userEdit->setPlainText( "  SimFloat=off  \n\n" );

         QPushButton* saveBtn = findButton( &window, "Save" );
         QVERIFY( saveBtn != nullptr );

         QTimer closeInfo;
         connect( &closeInfo,
                  &QTimer::timeout,
                  []
                  {
                     for ( QWidget* widget : QApplication::topLevelWidgets() )
                     {
                        QMessageBox* box = qobject_cast<QMessageBox*>( widget );
                        if ( box != nullptr && box->isVisible() )
                        {
                           box->accept();
                        }
                     }
                  } );
         closeInfo.start( 20 );
         saveBtn->click();
         closeInfo.stop();

         QCOMPARE( US_Settings::debug_text_user(), QStringList( { "SimFloat=off" } ) );
         QCOMPARE( US_Settings::debug_text(), QStringList( { "SimFloat=off", "SimFloatNNLS=on" } ) );
      }
};

US3_GUI_TEST_MAIN( US_AdvancedGuiTest )
#include "test_us_advanced_gui.moc"
