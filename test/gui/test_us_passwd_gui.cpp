//! \file test_us_passwd_gui.cpp
// US_Passwd's dialogs, retry loop and caching, driven through the modal
// dialogs it opens. Its messages are recorded through US_Notify instead of
// shown. The session uses an in-memory store so the user's shared memory is
// never touched.

#include "us3_gui_test_main.h"

#include <QDialogButtonBox>
#include <QInputDialog>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <functional>
#include <utility>

#include "us_credential_source.h"
#include "us_db2.h"
#include "us_db_provider.h"
#include "us_global.h"
#include "us_master_password_provider.h"
#include "us_notify.h"
#include "us_passwd.h"
#include "us_session.h"

namespace
{
// sha1( b"synthetic-master" ), computed independently with Python hashlib.
const QByteArray syntheticHash = QByteArray::fromHex( "536fe61853c3bd2a7c6cee6621fc33b0b41bb7e8" );

class MemoryStore : public US_Session::Store
{
   public:
      bool load( QString& password, QString& error ) const override
      {
         if ( !readable )
         {
            error = "could not attach (shmat: Too many open files)";
            return false;
         }
         password = value;
         return true;
      }
      bool save( const QString& password, QString& ) override
      {
         value = password;
         return true;
      }

      QString value;
      bool    readable = true;
};

// Simulate a full system pool without taking segment slots from other programs.
class FullPoolSegment : public IUS_SharedSegment
{
   public:
      bool   full = true;

      Attach attach( QString& error ) override
      {
         if ( full )
         {
            error = "shmget: No space left on device";
            return Attach::CreateFailed;
         }
         return Attach::StartedSession;
      }

      bool lock( QString& ) override
      {
         return true;
      }
      void unlock() override
      {
      }
      char* data() override
      {
         return bytes;
      }
      qsizetype size() const override
      {
         return sizeof( bytes );
      }
      void detach() override
      {
      }

   private:
      alignas( QPoint ) char bytes[US_Global::RecordBytes] = {};
};

// Records each message US_Passwd reports, instead of showing it.
class RecordingNotifier : public US_Notifier
{
   public:
      struct Message
      {
            Kind    kind;
            QString title;
            QString text;
      };

      void notify( Kind kind, QWidget*, const QString& title, const QString& text ) override
      {
         messages << Message{ kind, title, text };
      }

      QStringList texts() const
      {
         QStringList result;
         for ( const Message& message : messages )
         {
            result << message.text;
         }
         return result;
      }

      QList<Message> messages;
};

// Answers each modal dialog in turn with the next scripted action, and
// records what each dialog showed.
class DialogScript : public QObject
{
   public:
      using Action = std::function<void( QWidget* )>;

      explicit DialogScript( const QList<Action>& actions ) : actions( actions )
      {
         connect( &timer, &QTimer::timeout, this, [this] { poll(); } );
         timer.start( 10 );
      }

      QStringList seen;
      int         remaining() const
      {
         return actions.size();
      }

   private:
      void poll()
      {
         QWidget* modal = QApplication::activeModalWidget();
         if ( modal == nullptr || modal == last || actions.isEmpty() )
         {
            return;
         }
         last = modal;
         seen << modal->windowTitle();
         actions.takeFirst()( modal );
      }

      QList<Action>     actions;
      QTimer            timer;
      QPointer<QWidget> last;
};

DialogScript::Action typePassword( const QString& password )
{
   return [password]( QWidget* w )
   {
      auto* dialog = qobject_cast<QInputDialog*>( w );
      QVERIFY( dialog != nullptr );
      dialog->setTextValue( password );
      dialog->accept();
   };
}

DialogScript::Action cancel()
{
   return []( QWidget* w ) { qobject_cast<QDialog*>( w )->reject(); };
}

DialogScript::Action fillSignoff( const QString& comment, const QString& password )
{
   return [comment, password]( QWidget* w )
   {
      w->findChild<QLineEdit*>( "Comment:" )->setText( comment );
      w->findChild<QLineEdit*>( "Master Password:" )->setText( password );
      w->findChild<QDialogButtonBox*>()->button( QDialogButtonBox::Ok )->click();
   };
}
// Another mechanism built on the interface alone, as a token based one would
// be: no passwords, its own connection, its own proof.
class SubstituteSigning : public IUS_SecurityProvider
{
   public:
      bool signIn( IUS_Prompt& ) override
      {
         signed_in++;
         return true;
      }
      std::unique_ptr<IUS_DB2> connect( const QStringList& ) override
      {
         connected++;
         return std::unique_ptr<IUS_DB2>( new US_DB2 );
      }
      US_AuthenticationResult identify( IUS_DB2& ) override
      {
         return US_AuthenticationResult::authenticated( "token/instance", 9, 2 );
      }
      QString signingLabel() const override
      {
         return label;
      }
      US_SigningResult reconfirm( const QString& reason, const QString& secret, IUS_Prompt& ) override
      {
         asked << reason;
         if ( broken )
         {
            return US_SigningResult::unavailable( "The token service is down." );
         }
         return secret == expected ? US_SigningResult::confirmed( "token" ) : US_SigningResult::refused( "no" );
      }

      QString     label    = "Token Code";
      QString     expected = "123456";
      QStringList asked;
      bool        broken    = false;
      int         signed_in = 0;
      int         connected = 0;
};

DialogScript::Action fillToken( const QString& code )
{
   return [code]( QWidget* w )
   {
      QVERIFY( w->findChild<QLineEdit*>( "Master Password:" ) == nullptr );
      auto* field = w->findChild<QLineEdit*>( "Token Code:" );
      QVERIFY( field != nullptr );
      QCOMPARE( field->echoMode(), QLineEdit::Password );
      w->findChild<QLineEdit*>( "Comment:" )->setText( "synthetic comment" );
      field->setText( code );
      w->findChild<QDialogButtonBox*>()->button( QDialogButtonBox::Ok )->click();
   };
}

// Hands out the connection it was given and counts the calls.
class HandingProvider : public IUS_DBProvider
{
   public:
      explicit HandingProvider( IUS_DB2* db ) : db( db )
      {
      }

      std::unique_ptr<IUS_DB2> open() override
      {
         opened++;
         return std::unique_ptr<IUS_DB2>( std::exchange( db, nullptr ) );
      }

      IUS_DB2* db;
      int      opened = 0;
};

} // namespace

class US_PasswdGuiTest : public QObject
{
      Q_OBJECT

      QSharedPointer<MemoryStore>         store;
      QSharedPointer<RecordingNotifier>   notifier;
      std::unique_ptr<US_SessionOverride> session;

   private slots:
      void init()
      {
         store = QSharedPointer<MemoryStore>( new MemoryStore );
         session.reset();
         session.reset( new US_SessionOverride( store ) );
         // These cases are about the master password's own dialogs, which a
         // server without sessions still signs with.
         US_Session::instance().setSecurityProvider( QSharedPointer<IUS_SecurityProvider>( new US_MasterPasswordProvider ) );
         US_Settings::set_UltraScanPW( syntheticHash );
         qApp->setProperty( US_Notify::HeadlessProperty, QVariant() );
         notifier = QSharedPointer<RecordingNotifier>( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );
      }

      void cleanup()
      {
         US_Notify::setNotifierForTests( nullptr );
      }

      void cachedPasswordOpensNoDialog()
      {
         store->value = "synthetic-master";
         DialogScript script( { cancel() } );

         QCOMPARE( US_Passwd().getPasswd(), QString( "synthetic-master" ) );
         QCOMPARE( script.remaining(), 1 );
      }

      void unsetPasswordIsReported()
      {
         US_Settings::set_UltraScanPW( {} );
         DialogScript script( { cancel() } );

         QVERIFY( US_Passwd().getPasswd().isEmpty() );
         QCOMPARE( script.remaining(), 1 );
         QCOMPARE( notifier->texts(), QStringList( { "The Master Password has not been set." } ) );
      }

      void wrongPasswordIsReportedThenRetried()
      {
         DialogScript script( { typePassword( "wrong" ), typePassword( "synthetic-master" ) } );

         QCOMPARE( US_Passwd().getPasswd(), QString( "synthetic-master" ) );
         QCOMPARE( script.seen, QStringList( { "Master Password", "Master Password" } ) );
         QCOMPARE( notifier->texts(), QStringList( { "The password is incorrect." } ) );
         QCOMPARE( store->value, QString( "synthetic-master" ) );
      }

      void anUnreadableCacheIsReportedOnceWithItsCauseAndNoDialog()
      {
         store->readable = false;
         DialogScript script( { typePassword( "synthetic-master" ) } );

         QVERIFY( US_Passwd().getPasswd().isEmpty() );
         QCOMPARE( script.remaining(), 1 );
         QCOMPARE( notifier->messages.size(), 1 );
         QCOMPARE( notifier->messages.at( 0 ).kind, US_Notifier::Kind::Critical );
         QVERIFY2( notifier->messages.at( 0 ).text.contains( "shmat" ), qPrintable( notifier->messages.at( 0 ).text ) );

         // Once the cache can be used, the same action works.
         store->readable = true;
         QCOMPARE( US_Passwd().getPasswd(), QString( "synthetic-master" ) );
      }

      void fullSystemPoolExplainsRecoveryBeforePrompting()
      {
         auto              segment = QSharedPointer<FullPoolSegment>::create();
         US_GlobalOverride installed( segment );
         session.reset(); // Use the production shared store with our private segment.
         DialogScript script( { typePassword( "synthetic-master" ) } );

         QVERIFY( US_Passwd().getPasswd().isEmpty() );
         QCOMPARE( script.remaining(), 1 );
         QCOMPARE( notifier->messages.size(), 1 );
         const auto& message = notifier->messages.first();
         QCOMPARE( message.kind, US_Notifier::Kind::Critical );
         QVERIFY( message.text.contains( "could not create" ) );
         QVERIFY( message.text.contains( "shmget" ) );
         QVERIFY( message.text.contains( "shared memory slots" ) );
         QVERIFY( message.text.contains( "restart your computer" ) );
         QVERIFY( !message.text.contains( "could not be shared" ) );

         segment->full = false;
         QCOMPARE( US_Passwd().getPasswd(), QString( "synthetic-master" ) );
         QCOMPARE( script.remaining(), 0 );
         QCOMPARE( notifier->messages.size(), 1 );
      }

      void cancelReturnsNothingAndCachesNothing()
      {
         DialogScript script( { cancel() } );

         QVERIFY( US_Passwd().getPasswd().isEmpty() );
         QVERIFY( store->value.isEmpty() );
         QVERIFY( notifier->messages.isEmpty() );
      }

      void headlessRunWithoutSourcesOpensNoDialog()
      {
         qApp->setProperty( US_Notify::HeadlessProperty, true );
         DialogScript script( { cancel() } );

         QVERIFY( US_Passwd().getPasswd().isEmpty() );
         QCOMPARE( script.remaining(), 1 );
         QCOMPARE( notifier->messages.size(), 1 );
         QCOMPARE( notifier->messages.at( 0 ).kind, US_Notifier::Kind::Critical );
         QVERIFY2( notifier->messages.at( 0 ).text.contains( "--no-db" ), qPrintable( notifier->messages.at( 0 ).text ) );
      }

      void promptSourcesUnlockWithoutADialog()
      {
         qputenv( "US_PASSWD_GUI_TEST_SECRET", "synthetic-master" );
         US_Session::instance().setPromptSources(
            { QSharedPointer<US_CredentialSource>( new US_EnvironmentCredentialSource( "US_PASSWD_GUI_TEST_SECRET" ) ) } );
         DialogScript script( { cancel() } );

         QCOMPARE( US_Passwd().getPasswd(), QString( "synthetic-master" ) );
         QCOMPARE( script.remaining(), 1 );
         QVERIFY( notifier->messages.isEmpty() );
         qunsetenv( "US_PASSWD_GUI_TEST_SECRET" );
      }

      void failedPromptSourcesAreReportedWithoutADialog()
      {
         qunsetenv( "US_PASSWD_GUI_TEST_SECRET" );
         US_Session::instance().setPromptSources(
            { QSharedPointer<US_CredentialSource>( new US_EnvironmentCredentialSource( "US_PASSWD_GUI_TEST_SECRET" ) ) } );
         DialogScript script( { cancel() } );

         QVERIFY( US_Passwd().getPasswd().isEmpty() );
         QCOMPARE( script.remaining(), 1 );
         QCOMPARE( notifier->messages.size(), 1 );
         QCOMPARE( notifier->messages.at( 0 ).kind, US_Notifier::Kind::Critical );
         QCOMPARE( notifier->messages.at( 0 ).title, QString( "Password Error" ) );
      }

#ifndef NO_DB
      void anInstalledProviderIsUsedWithoutAPrompt()
      {
         // Locked: a provider that authenticates on its own needs no local
         // master password, so no dialog is shown.
         auto*                           connection = new US_DB2;
         QSharedPointer<HandingProvider> provider( new HandingProvider( connection ) );
         US_Session::instance().setProvider( provider );
         DialogScript             script( { cancel() } );

         std::unique_ptr<IUS_DB2> db = US_DBProvider::open();

         QCOMPARE( db.get(), static_cast<IUS_DB2*>( connection ) );
         QCOMPARE( provider->opened, 1 );
         QCOMPARE( script.remaining(), 1 );
         QVERIFY( store->value.isEmpty() );
      }

      void aCancelledUnlockFailsWithoutContactingTheServer()
      {
         // A saved profile pointing at a port nothing listens on: if the
         // connection were attempted, the error would be the server's.
         US_Settings::set_defaultDB(
            { "Synthetic", "user", "db", "127.0.0.1:1", "00", "00", "a@example.invalid", "00", "00", "guid" } );
         DialogScript             script( { cancel() } );

         std::unique_ptr<IUS_DB2> db = US_DBProvider::open();

         QVERIFY( db != nullptr );
         QVERIFY( db->lastErrno() != IUS_DB2::OK );
         QVERIFY2( db->lastError().contains( "cancelled or refused" ), qPrintable( db->lastError() ) );
         QCOMPARE( script.remaining(), 0 );
         QVERIFY( store->value.isEmpty() );
      }
#endif

      void signoffReturnsTheFormWithoutThePassword()
      {
         DialogScript                 script( { fillSignoff( "synthetic comment", "synthetic-master" ) } );

         const QMap<QString, QString> form =
            US_Passwd().getPasswd_auditTrail( "GMP Run EDIT Form", "Please fill out the form:", "Synthetic, User" );

         QCOMPARE( form.value( "User:" ), QString( "Synthetic, User" ) );
         QCOMPARE( form.value( "Comment:" ), QString( "synthetic comment" ) );
         QVERIFY( !form.contains( "Master Password:" ) );
         QVERIFY( store->value.isEmpty() );
      }

      void signoffRefusesAWrongPassword()
      {
         DialogScript                 script( { fillSignoff( "synthetic comment", "wrong" ), cancel() } );

         const QMap<QString, QString> form =
            US_Passwd().getPasswd_auditTrail( "GMP Run EDIT Form", "Please fill out the form:", "Synthetic, User" );

         QVERIFY( form.isEmpty() );
         QCOMPARE( script.seen.size(), 2 );
         QCOMPARE( notifier->messages.size(), 1 );
         QCOMPARE( notifier->messages.at( 0 ).kind, US_Notifier::Kind::Critical );
         QVERIFY2( notifier->messages.at( 0 ).text.contains( "The password is incorrect" ),
                   qPrintable( notifier->messages.at( 0 ).text ) );
      }

      void threeRefusalsEndSigningWithoutReturningAnAuditForm()
      {
         DialogScript script( { fillSignoff( "  ", "wrong" ),
                                fillSignoff( "one", "wrong" ),
                                fillSignoff( "two", "wrong" ),
                                fillSignoff( "three", "wrong" ),
                                cancel() } );
         QVERIFY(
            US_Passwd().getPasswd_auditTrail( "GMP Run EDIT Form", "Please fill out the form:", "Synthetic, User" ).isEmpty() );
         QCOMPARE( script.seen.size(), 4 );
         QCOMPARE( notifier->messages.first().title, QString( "Comment Required" ) );
      }

      void anInstalledSigningProviderReplacesTheMasterPassword()
      {
         const QSharedPointer<SubstituteSigning> signing( new SubstituteSigning );
         US_Session::instance().setSecurityProvider( signing );
         US_Settings::set_UltraScanPW( {} );
         DialogScript                 script( { fillToken( "synthetic-master" ), fillToken( "123456" ) } );

         const QMap<QString, QString> form =
            US_Passwd().getPasswd_auditTrail( "GMP Run EDIT Form", "Please fill out the form:", "Synthetic, User" );

         QCOMPARE( form.value( "Comment:" ), QString( "synthetic comment" ) );
         QCOMPARE( form.value( "ConfirmMethod" ), QString( "token" ) );
         QVERIFY( !form.contains( "Token Code:" ) );
         QCOMPARE( script.seen.size(), 2 );
         QCOMPARE( signing->asked, QStringList( { "GMP Run EDIT Form", "GMP Run EDIT Form" } ) );
      }

      void aProviderThatCollectsItsOwnProofGetsNoSecretField()
      {
         const QSharedPointer<SubstituteSigning> signing( new SubstituteSigning );
         signing->label.clear();
         signing->expected.clear();
         US_Session::instance().setSecurityProvider( signing );
         DialogScript script( { []( QWidget* w )
                                {
                                   QCOMPARE( w->findChildren<QLineEdit*>().size(), 2 ); // User and Comment
                                   w->findChild<QLineEdit*>( "Comment:" )->setText( "synthetic comment" );
                                   w->findChild<QDialogButtonBox*>()->button( QDialogButtonBox::Ok )->click();
                                } } );

         QVERIFY(
            !US_Passwd().getPasswd_auditTrail( "GMP Run EDIT Form", "Please fill out the form:", "Synthetic, User" ).isEmpty() );
         QCOMPARE( signing->asked.size(), 1 );
      }

      void aProviderWithNoPasswordsConnectsWithoutAnyPrompt()
      {
         const QSharedPointer<SubstituteSigning> provider( new SubstituteSigning );
         US_Session::instance().setSecurityProvider( provider );
         US_Settings::set_UltraScanPW( {} );
         DialogScript script( { cancel() } );

         auto         db = US_DBProvider::open();

         QCOMPARE( provider->signed_in, 1 );
         QCOMPARE( provider->connected, 1 );
         QCOMPARE( US_Session::instance().resolveActor( *db ).personID(), 9 );
         QCOMPARE( script.remaining(), 1 );
         QVERIFY( notifier->messages.isEmpty() );
      }

      void anUnavailableSigningProviderSignsNothing()
      {
         const QSharedPointer<SubstituteSigning> signing( new SubstituteSigning );
         signing->broken = true;
         US_Session::instance().setSecurityProvider( signing );
         DialogScript script( { fillToken( "123456" ), cancel() } );

         QVERIFY(
            US_Passwd().getPasswd_auditTrail( "GMP Run EDIT Form", "Please fill out the form:", "Synthetic, User" ).isEmpty() );
         QCOMPARE( script.seen.size(), 1 );
         QCOMPARE( notifier->texts(), QStringList( { "The token service is down." } ) );
      }

      void signoffIgnoresTheCachedUnlock()
      {
         store->value = "synthetic-master";
         DialogScript script( { fillSignoff( "synthetic comment", "wrong" ), cancel() } );

         QVERIFY(
            US_Passwd().getPasswd_auditTrail( "GMP Run EDIT Form", "Please fill out the form:", "Synthetic, User" ).isEmpty() );
         QCOMPARE( store->value, QString( "synthetic-master" ) );
      }
};

US3_GUI_TEST_MAIN( US_PasswdGuiTest )
#include "test_us_passwd_gui.moc"
