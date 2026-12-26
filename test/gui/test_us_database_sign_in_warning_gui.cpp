//! \file test_us_database_sign_in_warning_gui.cpp
// Database Setup asks before a network sign-in to another database replaces the one
// UltraScan is using now. It needs no server: the question is answered through the
// notifier and the password box is closed, before any connection is made.

#include "us3_gui_test_main.h"

#include <QComboBox>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QTimer>

#include "us_database.h"
#include "us_notify.h"
#include "us_session.h"
#include "us_settings.h"

namespace
{
class AskedNotifier : public US_Notifier
{
   public:
      void notify( Kind, QWidget*, const QString&, const QString& ) override
      {
      }

      bool confirm( QWidget*, const QString& title, const QString& text, Choices ) override
      {
         questions << title + ": " + text;
         return agree;
      }

      QStringList questions;
      bool        agree = false;
};
} // namespace

class US_DatabaseSignInWarningTest : public QObject
{
      Q_OBJECT

      QPointer<QWidget>             answered;
      QTimer                        timer;
      QSharedPointer<AskedNotifier> notifier;
      int                           asked = 0; //!< Password boxes shown

      static constexpr const char*  current_name = "Current database";

      //! The window as a person left it: a network sign-in to the current database
      US_Database*                  open( const QString& host )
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
         notifier.reset( new AskedNotifier );
         US_Notify::setNotifierForTests( notifier );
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
         // Close the password box and any other message the window shows.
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
                        box->accept();
                     }
                  } );
         timer.start( 10 );
      }

      void cleanup()
      {
         US_Notify::setNotifierForTests( {} );
      }

      void explicitMasterPasswordDoesNotInheritDirectory()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );
         auto*              window  = open( "current.example.invalid" );
         auto*              methods = window->findChild<QComboBox*>();
         QVERIFY( methods );
         US_Settings::set_securityProvider( "directory" );
         methods->setCurrentIndex( methods->findData( QString() ) );
         auto*      password  = window->findChildren<QLineEdit*>().at( 2 );
         const bool inherited = !password->isEnabled();
         methods->setCurrentIndex( methods->findData( "master-password" ) );
         US_Settings::set_securityProvider( {} );
         QVERIFY( inherited );
         QVERIFY( password->isEnabled() );
         QCOMPARE( methods->currentData().toString(), QString( "master-password" ) );
         delete window;
      }

      void changingMethodPreservesTypedPasswordsAndActiveProvider()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );
         auto*              window  = open( "current.example.invalid" );
         const auto         active  = US_Session::instance().securityProvider();
         auto*              methods = window->findChild<QComboBox*>();
         const auto         fields  = window->findChildren<QLineEdit*>();
         QVERIFY( methods );
         QCOMPARE( fields.size(), 7 );
         methods->setCurrentIndex( methods->findData( QString() ) );
         QCOMPARE( US_Session::instance().securityProvider(), active );
         fields[2]->setText( "database draft" );
         fields[6]->setText( "investigator draft" );
         methods->setCurrentIndex( methods->findData( "directory" ) );
         QVERIFY( !fields[2]->isEnabled() );
         methods->setCurrentIndex( methods->findData( QString() ) );
         QCOMPARE( fields[2]->text(), QString( "database draft" ) );
         QCOMPARE( fields[6]->text(), QString( "investigator draft" ) );
         delete window;
      }

      void signingInToAnotherDatabaseAsksFirstAndCancelStopsBeforeAnyPassword()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );

         auto*              window = open( "another.example.invalid" );
         notifier->agree           = false;
         QVERIFY( QMetaObject::invokeMethod( window, "check_add" ) );

         QCOMPARE( notifier->questions.size(), 1 );
         QVERIFY2( notifier->questions.first().contains( current_name ), qPrintable( notifier->questions.first() ) );
         QVERIFY2( notifier->questions.first().contains( "signs you out" ), qPrintable( notifier->questions.first() ) );
         QCOMPARE( asked, 0 );
         QCOMPARE( US_Settings::defaultDB().value( 2 ), QString( "current_db" ) );
         delete window;
      }

      void agreeingGoesOnToTheNetworkPassword()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );

         auto*              window = open( "another.example.invalid" );
         notifier->agree           = true;
         QVERIFY( QMetaObject::invokeMethod( window, "check_add" ) );

         QCOMPARE( notifier->questions.size(), 1 );
         QCOMPARE( asked, 1 );
         delete window;
      }

      void theCurrentDatabaseAsksNoQuestionBeforeThePassword()
      {
         US_SessionOverride session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );

         auto*              window = open( "current.example.invalid" );
         QVERIFY( QMetaObject::invokeMethod( window, "check_add" ) );

         QCOMPARE( notifier->questions.size(), 0 );
         QCOMPARE( asked, 1 );
         delete window;
      }
};

US3_GUI_TEST_MAIN( US_DatabaseSignInWarningTest )
#include "test_us_database_sign_in_warning_gui.moc"
