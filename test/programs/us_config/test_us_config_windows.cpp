//! \file test_us_config_windows.cpp
// The preferences windows with made-up settings. Their pictures illustrate the Preferences page of the manual.
#include "us3_gui_test_main.h"
#include "us3_screenshot.h"
#include "us_admin.h"
#include "us_advanced.h"
#include "us_color.h"
#include "us_config.h"
#include "us_crypto.h"
#include "us_database.h"
#include "us_db2.h"
#include "us_font.h"
#include "us_session.h"
#include "us_xpnhost_db.h"
#include <QLineEdit>
#include <QListWidget>

namespace
{
const QString master = "synthetic-master";

class MemoryStore : public US_Session::Store
{
   public:
      QString load() const override
      {
         return value;
      }
      void save( const QString& password ) override
      {
         value = password;
      }
      QString value;
};

// Two instruments and the signed-in user.
class InstrumentDB : public US_DB2
{
   public:
      using US_DB2::query;
      bool isConnected() override
      {
         return true;
      }
      int lastErrno() override
      {
         return OK;
      }
      void query( const QStringList& args ) override
      {
         rows.clear();
         if ( args.first() == "get_instrument_names" )
         {
            rows = { { "101", "Optima 1" }, { "102", "Optima 2" } };
         }
         else if ( args.first() == "get_instrument_info_new" )
         {
            const QString number = args.last().right( 1 );
            rows                 = { { "Optima " + number,
                                       "OPT-000" + number,
                                       "",
                                       "",
                                       "",
                                       "optima" + number + ".example.org",
                                       "5432",
                                       "AUC_DATA_DB",
                                       "operator",
                                       "password",
                       number == "1" ? "1" : "0",
                                       "UV/visible",
                                       "Rayleigh Interference",
                                       "(not installed)",
                                       "250",
                                       "(190,0)",
                                       "49552" } };
         }
         else if ( args.first() == "get_user_info" )
         {
            rows = { { "1", "Pat", "Example", "", "", "3" } };
         }
         row = -1;
      }
      bool next() override
      {
         return ++row < rows.size();
      }
      QVariant value( unsigned i ) override
      {
         return rows.at( row ).at( i );
      }

   private:
      QList<QStringList> rows;
      int                row = -1;
};

class InstrumentProvider : public IUS_DBProvider
{
   public:
      std::unique_ptr<IUS_DB2> open() override
      {
         return std::unique_ptr<IUS_DB2>( new InstrumentDB );
      }
};
}

class ConfigWindowsTest : public QObject
{
      Q_OBJECT
      std::unique_ptr<US_SessionOverride>    session;

      // The windows delete themselves when closed. The test owns them instead.
      template <typename Window> static void open( Window& window )
      {
         window.setAttribute( Qt::WA_DeleteOnClose, false );
         window.show();
      }

   private slots:
      void init()
      {
         session.reset();
         session.reset( new US_SessionOverride( QSharedPointer<MemoryStore>( new MemoryStore ) ) );
         US_Session::instance().storeMasterPassword( master );
         US_Settings::set_default_data_location( 1 ); // the database
         US_Session::instance().setProvider( QSharedPointer<InstrumentProvider>( new InstrumentProvider ) );
      }

      void preferences()
      {
         US_Settings::set_browser( "/usr/bin/browser" );
         US_Config window;
         open( window );
         // The test's own folders are temporary, so show ordinary ones.
         const QString home = "/home/user/ultrascan";
         int           used = 0;
         for ( auto* edit : window.findChildren<QLineEdit*>() )
         {
            edit->setMinimumWidth( 240 ); // it was sized for the temporary folder
            for ( const auto& folder : { qMakePair( US_Settings::importDir(), home + "/imports" ),
                                         qMakePair( US_Settings::tmpDir(), home + "/tmp" ),
                                         qMakePair( US_Settings::workBaseDir(), home ) } )
            {
               if ( edit->text() == folder.first )
               {
                  edit->setText( folder.second );
                  edit->setCursorPosition( 0 );
                  ++used;
               }
            }
         }
         QCOMPARE( used, 3 );
         QApplication::processEvents();
         window.resize( 440, window.sizeHint().height() );
         US3_SCREENSHOT( &window, "preferences" );
      }

      void colors()
      {
         US_Color window;
         open( window );
         US3_SCREENSHOT( &window, "color-preferences" );
      }

      void fonts()
      {
         US_Font window;
         open( window );
         US3_SCREENSHOT( &window, "font-preferences" );
      }

      void masterPassword()
      {
         US_Admin window;
         open( window );
         US3_SCREENSHOT( &window, "master-password" );
      }

      void advancedSettings()
      {
         US_Advanced window;
         open( window );
         US3_SCREENSHOT( &window, "advanced-settings" );
      }

      void databaseListShowsTheDefault()
      {
         const QStringList  password = US_Crypto::encrypt( "password", master );
         QList<QStringList> databases;
         for ( const QString name : { "Teaching", "Research" } )
         {
            databases << QStringList{ name + " lab",     name.toLower() + "_sec",
                                      "uslims3_" + name, "lims.example.org",
                                      password.at( 0 ),  password.at( 1 ),
                                      "pat@example.org", password.at( 0 ),
                                      password.at( 1 ),  "11111111-1111-1111-1111-111111111111" };
         }
         US_Settings::set_databases( databases );
         US_Settings::set_defaultDB( databases.last() );
         US_Database window;
         open( window );
         auto* list = window.findChild<QListWidget*>();
         QVERIFY( list );
         QCOMPARE( list->count(), 2 );
         QVERIFY( list->item( 0 )->text().contains( "Research lab" ) && list->item( 0 )->text().contains( "default" ) );
         US3_SCREENSHOT( &window, "database-preferences" );
      }

      void instrumentListShowsTheSelectedInstrument()
      {
         US_XpnHostDB window;
         open( window );
         auto* list = window.findChild<QListWidget*>();
         QVERIFY( list );
         QCOMPARE( list->count(), 2 );
         bool shown = false;
         for ( auto* edit : window.findChildren<QLineEdit*>() )
         {
            shown = shown || edit->text() == "optima1.example.org";
         }
         QVERIFY( shown );
         // The test screen is small, and a window opens at no more than two thirds of its height.
         window.resize( window.sizeHint() );
         US3_SCREENSHOT( &window, "instrument-list" );
      }
};

US3_GUI_TEST_MAIN( ConfigWindowsTest )
#include "test_us_config_windows.moc"
