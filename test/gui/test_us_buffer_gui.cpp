//! \file test_us_buffer_gui.cpp
// The New Buffer panel's database read and its new-component action, with
// connections supplied through the session's provider so no server is involved.

#include "us3_gui_test_main.h"

#include "us_component_dialog_driver.h"

#include <QDir>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QSharedPointer>
#include <QStringList>
#include <QTimer>
#include <memory>
#include <utility>

#include "us_buffer.h"
#include "us_buffer_gui.h"
#include "us_db2.h"
#include "us_notify.h"
#include "us_session.h"
#include "us_settings.h"

namespace
{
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

#ifndef NO_DB
// A connection whose server accepted the account but whose login refused the
// saved person, as US_DB2::connect() leaves it: open, with the refusal as its
// last error. A query replaces that error, as on a real connection.
class RefusedLogin : public US_DB2
{
   public:
      using US_DB2::query;

      void query( const QStringList& ) override
      {
         error = "the component query was refused";
      }
      bool next() override
      {
         return false;
      }
      bool isConnected() override
      {
         return true;
      }
      int lastErrno() override
      {
         return US_DB2::NOTPERMITTED;
      }
      QString lastError() override
      {
         return error;
      }

      QString error = "the saved person's login was refused";
};

class HandingProvider : public IUS_DBProvider
{
   public:
      explicit HandingProvider( IUS_DB2* db ) : db( db )
      {
      }

      std::unique_ptr<IUS_DB2> open() override
      {
         return std::unique_ptr<IUS_DB2>( std::exchange( db, nullptr ) );
      }

      IUS_DB2* db;
};
#endif

#ifndef NO_DB
// What the connections were asked to do, each entry prefixed with the number
// of the connection it went to.
struct ServerLog
{
      int         opened = 0;
      QStringList calls;
      int         identityStatus = US_DB2::OK;
      int         level          = 4;

      int         saves() const
      {
         return calls.filter( "create_buffer_component" ).size();
      }
};

class RecordingDatabase : public US_DB2
{
   public:
      RecordingDatabase( ServerLog& log, int number ) : log( log ), number( number )
      {
      }

      using US_DB2::query;
      using US_DB2::statusQuery;

      void query( const QStringList& arguments ) override
      {
         record( arguments );
         const bool identity = arguments.value( 0 ) == "get_user_info";
         // Failing the reload that follows a save keeps the panel from writing
         // etc/bufferComponents.xml, which in a build tree is the source file.
         status              = identity ? log.identityStatus : US_DB2::DBERROR;
         row                 = identity && status == US_DB2::OK;
      }
      int statusQuery( const QStringList& arguments ) override
      {
         record( arguments );
         status = US_DB2::OK;
         return status;
      }
      bool next() override
      {
         const bool had = row;
         row            = false;
         return had;
      }
      QVariant value( unsigned column ) override
      {
         return column == 0 ? 11 : column == 5 ? log.level : 0;
      }
      int lastInsertID() override
      {
         return 1;
      }
      bool isConnected() override
      {
         return true;
      }
      QString instance() const override
      {
         return "recording/db";
      }
      int lastErrno() override
      {
         return status;
      }
      QString lastError() override
      {
         return status == US_DB2::OK ? QString() : QString( "the identity read failed" );
      }

   private:
      void record( const QStringList& arguments )
      {
         log.calls << QString( "%1:%2" ).arg( number ).arg( arguments.value( 0 ) );
      }

      ServerLog& log;
      int        number;
      int        status = US_DB2::OK;
      bool       row    = false;
};

class RecordingProvider : public IUS_DBProvider
{
   public:
      explicit RecordingProvider( ServerLog& log ) : log( log )
      {
      }

      std::unique_ptr<IUS_DB2> open() override
      {
         return std::unique_ptr<IUS_DB2>( new RecordingDatabase( log, ++log.opened ) );
      }

      ServerLog& log;
};

// Stands in for another sign-in backend.
struct ScriptedSignIn
{
      US_AuthenticationResult answer = US_AuthenticationResult::authenticated( "test/instance", 5, 2 );
      int                     asked  = 0;
};

// Built on the interface alone: no passwords, no master password.
class ScriptedAuthentication : public IUS_SecurityProvider
{
   public:
      explicit ScriptedAuthentication( ScriptedSignIn& script ) : script( script )
      {
      }

      US_AuthenticationResult identify( IUS_DB2& ) override
      {
         ++script.asked;
         return script.answer;
      }
      std::unique_ptr<IUS_DB2> connect( const QStringList& ) override
      {
         return nullptr; // the tests install the connection
      }
      QString signingLabel() const override
      {
         return {};
      }
      US_SigningResult reconfirm( const QString&, const QString&, IUS_Prompt& ) override
      {
         return US_SigningResult::unavailable( "not used" );
      }

      ScriptedSignIn& script;
};
#endif

class RecordingNotifier : public US_Notifier
{
   public:
      void notify( Kind, QWidget*, const QString& title, const QString& text ) override
      {
         messages << title + ": " + text;
      }

      QStringList messages;
};
} // namespace

class US_BufferGuiTest : public QObject
{
      Q_OBJECT

   private slots:
#ifndef NO_DB
      void aRefusedLoginIsReportedWithoutQueryingComponents()
      {
         US_SessionOverride session( QSharedPointer<MemoryStore>( new MemoryStore ) );
         US_Session::instance().setProvider( QSharedPointer<HandingProvider>( new HandingProvider( new RefusedLogin ) ) );
         QSharedPointer<RecordingNotifier> notifier( new RecordingNotifier );
         US_Notify::setNotifierForTests( notifier );

         int             investigator = 1;
         int             from_db      = 1;
         US_Buffer       buffer;
         US_BufferGuiNew panel( &investigator, &from_db, &buffer );
         panel.init_buffer();

         US_Notify::setNotifierForTests( {} );
         US_Session::instance().setProvider( {} );

         QCOMPARE( notifier->messages.size(), 1 );
         QVERIFY2( notifier->messages.first().contains( "the saved person's login was refused" ),
                   qPrintable( notifier->messages.first() ) );
      }

      // Synchronizing components reports the refused login, not the
      // component query's error
      void aRefusedLoginStopsComponentSynchronization()
      {
         US_SessionOverride session( QSharedPointer<MemoryStore>( new MemoryStore ) );
         US_Session::instance().setProvider( QSharedPointer<HandingProvider>( new HandingProvider( new RefusedLogin ) ) );

         int                  investigator = 1;
         int                  from_db      = 1;
         US_BufferGuiSettings panel( &investigator, &from_db );
         QVERIFY( QMetaObject::invokeMethod( &panel, "synch_components" ) );

         US_Session::instance().setProvider( {} );

         QStringList statuses;
         for ( const QLineEdit* line : panel.findChildren<QLineEdit*>() )
         {
            if ( line->text().startsWith( "Not synchronized" ) )
            {
               statuses << line->text();
            }
         }
         QCOMPARE( statuses.size(), 1 );
         QVERIFY2( statuses.first().contains( "the saved person's login was refused" ), qPrintable( statuses.first() ) );
      }

      // By default the identity is read on the one connection that then saves.
      void theDefaultProviderReadsTheActorOnTheConnectionThatSaves()
      {
         NewComponent action;
         action.log.level = 2;

         QVERIFY( action.run() );
         QCOMPARE( action.log.opened, 1 );
         QCOMPARE( action.log.calls.mid( 0, 2 ), QStringList( { "1:get_user_info", "1:create_buffer_component" } ) );
      }

      void theDefaultProviderDeniesALowLevel()
      {
         NewComponent action;
         action.log.level = 1;

         QVERIFY( !action.run() );
         QCOMPARE( action.log.saves(), 0 );
         QVERIFY2( action.lastMessage().startsWith( "Insufficient permissions" ), qPrintable( action.lastMessage() ) );
      }

      void aFailedIdentityReadStopsTheSave()
      {
         NewComponent action;
         action.log.identityStatus = US_DB2::BADPASS;

         QVERIFY( !action.run() );
         QCOMPARE( action.log.saves(), 0 );
         QVERIFY2( action.lastMessage().startsWith( "User Level Unknown" ), qPrintable( action.lastMessage() ) );
         QVERIFY2( action.lastMessage().contains( "the identity read failed" ), qPrintable( action.lastMessage() ) );
      }

      // A substitute decides alone: the connection is never asked who it is,
      // although it would answer with level 4.
      void aSubstituteProviderReplacesTheDefault()
      {
         NewComponent action;
         auto&        substitute = action.substitute();

         QVERIFY( action.run() );
         QCOMPARE( substitute.asked, 1 );
         QCOMPARE( action.log.saves(), 1 );
         QVERIFY( action.log.calls.filter( "get_user_info" ).isEmpty() );
      }

      void aSubstituteWithoutAPermittedActorStopsTheSave_data()
      {
         QTest::addColumn<int>( "outcome" );
         QTest::addColumn<QString>( "title" );
         QTest::newRow( "cancelled" ) << 0 << "User Level Unknown";
         QTest::newRow( "refused" ) << 1 << "User Level Unknown";
         QTest::newRow( "unavailable" ) << 2 << "User Level Unknown";
         QTest::newRow( "level 1" ) << 3 << "Insufficient permissions";
      }

      void aSubstituteWithoutAPermittedActorStopsTheSave()
      {
         QFETCH( int, outcome );
         QFETCH( QString, title );
         NewComponent action;
         auto&        substitute = action.substitute();
         substitute.answer       = denial( outcome );

         QVERIFY( !action.run() );
         QCOMPARE( action.log.saves(), 0 );
         QVERIFY2( action.lastMessage().startsWith( title ), qPrintable( action.lastMessage() ) );
      }

      // The same panel and provider, straight after a successful save.
      void anEarlierActorIsNotReused_data()
      {
         aSubstituteWithoutAPermittedActorStopsTheSave_data();
      }

      void anEarlierActorIsNotReused()
      {
         QFETCH( int, outcome );
         QFETCH( QString, title );
         NewComponent action;
         auto&        substitute = action.substitute();
         QVERIFY( action.run() );
         QCOMPARE( action.log.saves(), 1 );

         substitute.answer = denial( outcome );
         QVERIFY( !action.run() );
         QCOMPARE( substitute.asked, 2 );
         QCOMPARE( action.log.saves(), 1 );
         QVERIFY2( action.lastMessage().startsWith( title ), qPrintable( action.lastMessage() ) );
      }

      void aNullSubstituteRestoresTheDefault()
      {
         NewComponent action;
         action.substitute().answer = US_AuthenticationResult::unavailable( "offline" );
         US_Session::instance().setSecurityProvider( {} );

         QVERIFY( action.run() );
         QCOMPARE( action.log.calls.filter( "get_user_info" ).size(), 1 );
      }

   private:
      static US_AuthenticationResult denial( int outcome )
      {
         switch ( outcome )
         {
            case 0:
               return US_AuthenticationResult::cancelled( "sign-in cancelled" );
            case 1:
               return US_AuthenticationResult::refused( "sign-in refused" );
            case 2:
               return US_AuthenticationResult::unavailable( "sign-in unavailable" );
            default:
               return US_AuthenticationResult::authenticated( "test/instance", 5, 1 );
         }
      }

      // A New Buffer panel over recording connections.
      struct NewComponent
      {
            NewComponent()
            {
               US_Settings::set_defaultDB(
                  { "Synthetic", "user", "db", "127.0.0.1:1", "00", "00", "a@example.invalid", "00", "00", "guid" } );
               US_Session::instance().setProvider( QSharedPointer<RecordingProvider>( new RecordingProvider( log ) ) );
               US_Notify::setNotifierForTests( notifier );
            }
            ~NewComponent()
            {
               US_Notify::setNotifierForTests( {} );
               US_Session::instance().setProvider( {} );
               US_Settings::set_defaultDB( {} );
            }

            // Installed on the session; the panel is not told.
            ScriptedSignIn& substitute()
            {
               US_Session::instance().setSecurityProvider(
                  QSharedPointer<ScriptedAuthentication>( new ScriptedAuthentication( script ) ) );
               return script;
            }
            // Whether the component dialog was shown.
            bool run()
            {
               return us3_test::createComponent( panel, "synthetic component" );
            }
            QString lastMessage() const
            {
               return notifier->messages.value( notifier->messages.size() - 1 );
            }

            ScriptedSignIn                    script;
            US_SessionOverride                session{ QSharedPointer<MemoryStore>( new MemoryStore ) };
            ServerLog                         log;
            QSharedPointer<RecordingNotifier> notifier{ new RecordingNotifier };
            int                               investigator = 1;
            int                               from_db      = 1;
            US_Buffer                         buffer;
            US_BufferGuiNew                   panel{ &investigator, &from_db, &buffer };
      };
#endif

   private slots:
      void waterBufferAfterGradientBufferDoesNotInheritCosedComponents()
      {
         const QString buffersDir = US_Settings::dataDir() + "/buffers";
         QDir( buffersDir ).removeRecursively();
         QVERIFY( QDir().mkpath( buffersDir ) );

         US_Buffer gradient;
         gradient.GUID        = "11111111-1111-4111-8111-111111111111";
         gradient.description = "Gradient Source";
         US_CosedComponent cc;
         cc.componentID = "5";
         cc.GUID        = "22222222-2222-4222-8222-222222222222";
         cc.name        = "CsCl";
         cc.conc        = 0.5;
         cc.d_coeff     = 1.8e-5;
         cc.overlaying  = true;
         gradient.cosed_component << cc;
         gradient.cosed_componentIDs << "5";
         const QString gradFile = buffersDir + "/B0000001.xml";
         QVERIFY( gradient.writeToDisk( gradFile ) );

         US_Buffer active;
         QVERIFY( active.readFromDisk( gradFile ) );
         QCOMPARE( active.cosed_component.size(), 1 );
         QCOMPARE( active.cosed_componentIDs.size(), 1 );

         int             investigator = 1;
         int             from_db      = 0;
         US_BufferGuiNew panel( &investigator, &from_db, &active );

         // First visit populates component_list and clears the loaded gradient buffer.
         panel.init_buffer();
         QVERIFY( active.cosed_component.isEmpty() );
         QVERIFY( active.cosed_componentIDs.isEmpty() );

         // Simulate re-entering New after another gradient buffer is loaded into the shared US_Buffer.
         QVERIFY( active.readFromDisk( gradFile ) );
         QCOMPARE( active.cosed_component.size(), 1 );
         panel.init_buffer();
         QVERIFY( active.cosed_component.isEmpty() );
         QVERIFY( active.cosed_componentIDs.isEmpty() );

         // Also verify select_water() directly clears any residual cosed components.
         QVERIFY( active.readFromDisk( gradFile ) );
         QListWidgetItem* waterItem = nullptr;
         for ( const QListWidget* list : panel.findChildren<QListWidget*>() )
         {
            if ( list->accessibleName() == QStringLiteral( "Available Components" ) )
            {
               for ( int i = 0; i < list->count(); ++i )
               {
                  if ( list->item( i )->type() < 0 )
                  {
                     waterItem = list->item( i );
                     break;
                  }
               }
            }
         }
         US3_QVERIFY( waterItem != nullptr );
         QVERIFY( QMetaObject::invokeMethod( &panel, "select_water", Q_ARG( QListWidgetItem*, waterItem ) ) );
         QVERIFY( active.cosed_component.isEmpty() );
         QVERIFY( active.cosed_componentIDs.isEmpty() );

         QLineEdit* descripEdit = nullptr;
         for ( QLineEdit* line : panel.findChildren<QLineEdit*>() )
         {
            if ( line->accessibleName() == QStringLiteral( "Description" ) )
            {
               descripEdit = line;
               break;
            }
         }
         US3_QVERIFY( descripEdit != nullptr );
         descripEdit->setText( "Water After Gradient" );
         QVERIFY( QMetaObject::invokeMethod( &panel, "new_description" ) );
         QVERIFY( QMetaObject::invokeMethod( &panel, "newAccepted" ) );

         bool foundWater = false;
         for ( const QString& name : QDir( buffersDir ).entryList( { "B*.xml" }, QDir::Files ) )
         {
            US_Buffer reopened;
            QVERIFY( reopened.readFromDisk( buffersDir + "/" + name ) );
            if ( reopened.description == QStringLiteral( "Water After Gradient" ) )
            {
               foundWater = true;
               QVERIFY( reopened.cosed_component.isEmpty() );
               QVERIFY( reopened.cosed_componentIDs.isEmpty() );
            }
         }
         QVERIFY( foundWater );
         QDir( buffersDir ).removeRecursively();
      }
};

US3_GUI_TEST_MAIN( US_BufferGuiTest )
#include "test_us_buffer_gui.moc"
