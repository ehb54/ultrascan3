//! \file test_us_calibration_history.cpp
#include "us3_gui_test_main.h"
#include "us3_screenshot.h"
#include "us_calibration_history.h"
#include "us_db2.h"
#include "us_newxpnhost_db.h"
#include "us_theme.h"
#include <QComboBox>
#include <QDateTimeEdit>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTableView>
#include <QTimeZone>
#include <QTimer>

namespace
{
class HistoryDB : public US_DB2
{
   public:
      using US_DB2::query;
      QVector<QStringList> entries;
      int                  row     = -1;
      int                  status  = OK;
      QString              message = "Read failed";
      bool                 dated   = true; // LIMS 4.3
      bool                 version = false;
      bool                 isConnected() override
      {
         return true;
      }
      int lastErrno() override
      {
         return version ? int( OK ) : status;
      }
      Failure lastFailure() override
      {
         return { lastErrno(), 0, lastError() };
      }
      QString lastError() override
      {
         return message;
      }
      void query( const QStringList& args ) override
      {
         version = args == QStringList{ "get_lims_version" };
         if ( !version )
         {
            QCOMPARE( args, ( QStringList{ "list_instrument_chromatic_profiles", "101" } ) );
         }
         row = -1;
      }
      bool next() override
      {
         return ++row < ( version ? 1 : int( entries.size() ) );
      }
      QVariant value( unsigned i ) override
      {
         return version ? QVariant( dated ? "4.3.0-dev" : "4.2.0" ) : QVariant( entries.at( row ).at( i ) );
      }
};

QString profile( const QString& first )
{
   QStringList pairs;
   for ( int nm = 190; nm <= 800; ++nm )
   {
      pairs << QString( "(%1,%2)" ).arg( nm ).arg( nm == 190 ? first : QStringLiteral( "0" ) );
   }
   return pairs.join( " " );
}
}

class CalibrationHistoryTest : public QObject
{
      Q_OBJECT
   private slots:
      void usesInstrumentEditorActions()
      {
         HistoryDB             db;
         US_CalibrationHistory panel( &db, 101, "Optima 1", {}, 250 );
         panel.show();
         const auto actions = panel.findChildren<QPushButton*>( QString(), Qt::FindDirectChildrenOnly );
         QCOMPARE( actions.size(), 5 );
         for ( const int width : { panel.minimumSizeHint().width(), panel.sizeHint().width() + 300 } )
         {
            panel.resize( width, panel.height() );
            panel.layout()->activate();
            for ( auto* button : actions )
            {
               QCOMPARE( button->property( US_Theme::roleProperty() ).toInt(), int( US_Theme::Pushbutton ) );
               QVERIFY( button->styleSheet().isEmpty() );
               QCOMPARE( button->height(), actions.first()->height() );
               QVERIFY( qAbs( button->width() - actions.first()->width() ) <= 1 );
               QVERIFY( button->width() >= button->sizeHint().width() );
            }
         }
      }

      void referenceHeaderFitsAfterResize()
      {
         HistoryDB db;
         db.entries = { { "2020-03-01 00:00:00.000000", "250", profile( "0" ), "current" } };
         US_CalibrationHistory panel( &db, 101, "Optima 1", {}, 250 );
         panel.show();
         auto* table  = panel.findChild<QTableView*>();
         auto* header = table->horizontalHeader();
         auto  font   = header->font();
         font.setBold( true );
         const QFontMetrics metrics( font );
         const QString      label    = table->model()->headerData( 3, Qt::Horizontal ).toString();
         const int          required = metrics.horizontalAdvance( label ) + metrics.horizontalAdvance( '0' );
         for ( int width : { panel.minimumSizeHint().width(), 1100, 700 } )
         {
            panel.resize( width, panel.height() );
            QCoreApplication::processEvents();
            QVERIFY2(
               header->sectionSize( 3 ) >= required,
               qPrintable( QString( "Reference column %1 px, needs %2 px" ).arg( header->sectionSize( 3 ) ).arg( required ) ) );
            QVERIFY( header->sectionViewportPosition( 3 ) + header->sectionSize( 3 ) <= header->viewport()->width() );
         }
      }

      void inspectOnlySelectedEntry()
      {
         HistoryDB db;
         db.entries = { { "2099-03-01 00:00:00.000000", "250", profile( "0" ), "scheduled" },
                        { "2020-03-01 00:00:00.000000", {}, {}, "current" },
                        { "2020-01-01 00:00:00.123456", "250", profile( "-2.2e-05" ), "past" } };
         US_CalibrationHistory panel( &db, 101, "Optima 1", {}, 250 );
         panel.refresh();
         auto* rows = panel.findChild<QTableView*>();
         QCOMPARE( rows->model()->rowCount(), 3 );
         auto* view = panel.findChild<QPushButton*>( "viewProfile" );
         QVERIFY( view );
         QCOMPARE( rows->currentIndex().row(), 1 );
         QVERIFY( !view->isEnabled() );
         rows->selectRow( 0 );
         QVERIFY( view->isEnabled() );
         QVERIFY( panel.findChild<QLabel*>( "historySummary" )->text().contains( "Service gap" ) );
         QCOMPARE( rows->model()->index( 2, 1 ).data().toString(), db.entries[2][0] );
         rows->selectRow( 2 );
         bool inspected = false;
         QTimer::singleShot( 0,
                             &panel,
                             [&]
                             {
                                auto* dialog = qobject_cast<QDialog*>( QApplication::activeModalWidget() );
                                QVERIFY( dialog );
                                dialog->reject();
                                auto* table = dialog->findChild<QTableView*>();
                                QCOMPARE( table->model()->rowCount(), 611 );
                                QCOMPARE( table->editTriggers(),
                                          QAbstractItemView::EditTriggers( QAbstractItemView::NoEditTriggers ) );
                                QCOMPARE( table->model()->index( 0, 1 ).data().toString(), QString( "-0.000022" ) );
                                QCOMPARE( table->model()->index( 60, 1 ).data().toString(), QString( "0.000000" ) );
                                dialog->findChild<QSpinBox*>()->setValue( 800 );
                                QCOMPARE( table->currentIndex().row(), 610 );
                                inspected = true;
                             } );
         view->click();
         QVERIFY( inspected );
      }

      void serviceOnlyWithoutLoadedProfile()
      {
         HistoryDB             db;
         US_CalibrationHistory panel( &db, 101, "Optima 1", {}, 250 );
         bool                  checked = false;
         QTimer::singleShot( 0,
                             &panel,
                             [&]
                             {
                                auto* dialog = qobject_cast<QDialog*>( QApplication::activeModalWidget() );
                                QVERIFY( dialog );
                                dialog->reject();
                                auto* save = dialog->findChild<QPushButton*>( "saveEntry" );
                                QVERIFY( !save->isEnabled() );
                                dialog->findChild<QComboBox*>()->setCurrentIndex( 1 );
                                QVERIFY( save->isEnabled() );
                                QCOMPARE( dialog->findChild<QDateTimeEdit*>()->dateTime().offsetFromUtc(), 0 );
                                checked = true;
                             } );
         panel.findChild<QPushButton*>( "newEntry" )->click();
         QVERIFY( checked );
         QVERIFY( db.entries.isEmpty() );
      }

      void warnsOnlyBeforeTheFirstEntry()
      {
         for ( const bool first : { true, false } )
         {
            HistoryDB db;
            if ( !first )
            {
               db.entries = { { "2020-01-01 00:00:00.000000", "250", profile( "0" ), "current" } };
            }
            US_CalibrationHistory panel( &db, 101, "Optima 1", {}, 250 );
            QString               question;
            QTimer::singleShot( 0,
                                &panel,
                                [&]
                                {
                                   auto* dialog = qobject_cast<QDialog*>( QApplication::activeModalWidget() );
                                   QVERIFY( dialog );
                                   dialog->findChild<QComboBox*>()->setCurrentIndex( 1 );
                                   QTimer::singleShot( 0,
                                                       dialog,
                                                       [&question, dialog]
                                                       {
                                                          auto* box =
                                                             qobject_cast<QMessageBox*>( QApplication::activeModalWidget() );
                                                          QVERIFY( box );
                                                          question = box->text();
                                                          box->reject();
                                                          QTimer::singleShot( 0, dialog, &QDialog::reject );
                                                       } );
                                   dialog->findChild<QPushButton*>( "saveEntry" )->click();
                                } );
            panel.findChild<QPushButton*>( "newEntry" )->click();
            QVERIFY( question.contains( "Record optical service" ) );
            QCOMPARE( question.contains( "first dated entry" ), first );
         }
      }

      // The pictures in the Instrument Preference Panel section of the manual
      void manualPictures()
      {
         US_NewXpnHostDB editor( { { "ID", "101" },
                                   { "name", "Optima 1" },
                                   { "serial", "OPT-0001" },
                                   { "host", "optima1.example.org" },
                                   { "port", "5432" },
                                   { "msgPort", "49552" },
                                   { "dbname", "AUC_DATA_DB" },
                                   { "dbusername", "operator" },
                                   { "dbpassw", "password" },
                                   { "os1", "UV/visible" },
                                   { "os2", "Rayleigh Interference" },
                                   { "os3", "(not installed)" },
                                   { "radcalwvl", "250" },
                                   { "chromoab", profile( "0.001" ) } } );
         editor.setAttribute( Qt::WA_DeleteOnClose, false );
         editor.show();
         US3_SCREENSHOT( &editor, "instrument-editor" );

         HistoryDB db;
         db.entries = { { "2027-01-18 13:00:00.000000", "250", profile( "0.0012" ), "scheduled" },
                        { "2025-06-05 16:00:00.000000", "250", profile( "0.0011" ), "current" },
                        { "2025-06-03 09:30:00.000000", {}, {}, "past" },
                        { "2024-02-12 14:00:00.000000", "250", profile( "0.001" ), "past" } };
         US_ChromaticAberration loaded;
         QString                error;
         QVERIFY( loaded.loadStored( profile( "0.0012" ), error ) );
         US_CalibrationHistory panel( &db, 101, "Optima 1", loaded, 250 );
         panel.show();
         US3_SCREENSHOT( &panel, "calibration-history" );

         bool opened = false;
         QTimer::singleShot( 0,
                             &panel,
                             [&opened]
                             {
                                auto* form = qobject_cast<QDialog*>( QApplication::activeModalWidget() );
                                QVERIFY( form );
                                form->findChild<QDateTimeEdit*>()->setDateTime(
                                   QDateTime( QDate( 2027, 1, 18 ), QTime( 13, 0 ), QTimeZone::utc() ) );
                                form->findChild<QPushButton*>( "saveEntry" )->setFocus();
                                US3_SCREENSHOT( form, "calibration-entry" );
                                // The local time follows the entry, also across a change to summer time.
                                auto* local = form->findChild<QLabel*>( "localTime" );
                                for ( const int month : { 1, 7 } )
                                {
                                   const QDateTime utc( QDate( 2027, month, 18 ), QTime( 13, 0 ), QTimeZone::utc() );
                                   form->findChild<QDateTimeEdit*>()->setDateTime( utc );
                                   QVERIFY2( local->text().contains( utc.toLocalTime().toString( "yyyy-MM-dd HH:mm" ) ),
                                             qPrintable( local->text() ) );
                                }
                                form->reject();
                                opened = true;
                             } );
         panel.findChild<QPushButton*>( "newEntry" )->click();
         QVERIFY( opened );
      }

      void refreshClearsStaleStatus()
      {
         HistoryDB             db;
         US_CalibrationHistory panel( &db, 101, "Optima 1", {}, 250 );
         auto*                 summary = panel.findChild<QLabel*>( "historySummary" );
         QVERIFY( summary );
         panel.refresh();
         QVERIFY( summary->text().contains( "No dated entries" ) );
         db.entries = { { "2020-01-01 00:00:00.000000", "250", profile( "0" ), "current" } };
         panel.refresh();
         QVERIFY( summary->text().contains( "Current calibration" ) );
         db.entries[0][2] = "(190,0)";
         panel.refresh();
         QVERIFY( summary->text().contains( "Invalid" ) );
         auto* rows = panel.findChild<QTableView*>();
         QVERIFY( !panel.findChild<QPushButton*>( "viewProfile" )->isEnabled() );
         db.status = IUS_DB2::DBERROR;
         panel.refresh();
         QCOMPARE( rows->model()->rowCount(), 0 );
         QVERIFY( summary->text().contains( "Read failed" ) );
         auto* add = panel.findChild<QPushButton*>( "newEntry" );
         QVERIFY( add->isEnabled() );
         db.dated = false;
         panel.refresh();
         QVERIFY( summary->text().contains( "does not support dated calibrations" ) );
         QVERIFY( !add->isEnabled() );
      }
};

US3_GUI_TEST_MAIN( CalibrationHistoryTest )
#include "test_us_calibration_history.moc"
