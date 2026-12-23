//! \file test_us_buffer_gui.cpp
// The New Buffer panel's database read, with a connection supplied through
// the session's provider so no server is involved.

#include "us3_gui_test_main.h"

#include <QDir>
#include <QLineEdit>
#include <QListWidget>
#include <QSharedPointer>
#include <QStringList>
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
#endif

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
         QVERIFY( waterItem != nullptr );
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
         QVERIFY( descripEdit != nullptr );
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
