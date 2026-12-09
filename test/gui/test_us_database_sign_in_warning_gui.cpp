//! \file test_us_database_sign_in_warning_gui.cpp
// Database Setup warns before a network sign-in to another database replaces the one
// UltraScan is using now. It needs no server: the window is closed or answered at the
// password box, before any connection is made.

#include "us3_gui_test_main.h"

#include <QAbstractButton>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QTimer>

#include "us_database.h"
#include "us_session.h"
#include "us_settings.h"

class US_DatabaseSignInWarningTest : public QObject
{
      Q_OBJECT

      QStringList                  messages;
      QPointer<QWidget>            answered;
      QTimer                       timer;
      QMessageBox::StandardButton  warningAnswer = QMessageBox::Cancel;
      int                          asked         = 0; //!< Password boxes shown

      static constexpr const char* current_name = "Current database";

      //! The window as a person left it: a network sign-in to the current database
      US_Database*                 open( const QString& host )
      {
         US_Settings::set_UltraScanPW( {} );
         US_Settings::set_databases( {} );
         US_Settings::set_defaultDB( { current_name,
                                       "alice",
                                       "current_db",
                                       "current.example.invalid",
                                       "",
                                       "",
                                       "alice@example.invalid",
                                       "",
                                       "",
                                       "aaaaaaaa-0000-0000-0000-000000000001",
                                       "directory" } );
         messages.clear();
         asked = 0;

         auto* window = new US_Database;
         window->show();
         // Fields in the order the window creates them: description, user, (password),
         // database, host, email
         const QList<QLineEdit*> fields = window->findChildren<QLineEdit*>();
         fields[0]->setText( current_name );
         fields[1]->setText( "alice" );
         fields[3]->setText( "current_db" );
         fields[4]->setText( host );
         fields[5]->setText( "alice@example.invalid" );
         return window;
      }

   private slots:
      void initTestCase()
      {
         // Answer what the window shows, and keep what the messages say.
         connect( &timer,
                  &QTimer::timeout,
                  this,
                  [this]
                  {
                     QWidget* modal = QApplication::activeModalWidget();
                     if ( modal == nullptr || modal == answered )
                     {
                        return;
                     }
                     answered = modal;
                     if ( auto* ask = qobject_cast<QInputDialog*>( modal ) )
                     {
                        asked++;
                        ask->reject();
                     }
                     else if ( auto* box = qobject_cast<QMessageBox*>( modal ) )
                     {
                        messages << box->text();
                        QAbstractButton* choice = box->text().contains( "signs you out" ) ? box->button( warningAnswer ) : nullptr;
                        choice != nullptr ? choice->click() : box->accept();
                     }
                  } );
         timer.start( 10 );
      }

      void signingInToAnotherDatabaseAsksFirstAndCancelStopsBeforeAnyPassword()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );
         warningAnswer = QMessageBox::Cancel;

         auto* window = open( "another.example.invalid" );
         QVERIFY( QMetaObject::invokeMethod( window, "check_add" ) );

         QStringList warnings = messages.filter( "signs you out" );
         QCOMPARE( warnings.size(), 1 );
         QVERIFY2( warnings.first().contains( current_name ), qPrintable( warnings.first() ) );
         QCOMPARE( asked, 0 );
         QCOMPARE( US_Settings::defaultDB().value( 2 ), QString( "current_db" ) );
         delete window;
      }

      void agreeingGoesOnToTheNetworkPassword()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );
         warningAnswer = QMessageBox::Yes;

         auto* window = open( "another.example.invalid" );
         QVERIFY( QMetaObject::invokeMethod( window, "check_add" ) );

         QCOMPARE( messages.filter( "signs you out" ).size(), 1 );
         QCOMPARE( asked, 1 );
         delete window;
      }

      void theCurrentDatabaseAsksNoQuestionBeforeThePassword()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );
         warningAnswer = QMessageBox::Cancel;

         auto* window = open( "current.example.invalid" );
         QVERIFY( QMetaObject::invokeMethod( window, "check_add" ) );

         QCOMPARE( messages.filter( "signs you out" ).size(), 0 );
         QCOMPARE( asked, 1 );
         delete window;
      }
};

US3_GUI_TEST_MAIN( US_DatabaseSignInWarningTest )
#include "test_us_database_sign_in_warning_gui.moc"
