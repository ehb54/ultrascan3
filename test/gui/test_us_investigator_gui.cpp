//! \file test_us_investigator_gui.cpp
// The investigator dialog's update, with connections supplied through the
// session's provider or scripted directly, so no server is involved.

#include "us3_gui_test_main.h"

#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSharedPointer>
#include <QStringList>
#include <QTimer>
#include <functional>
#include <memory>

#include "us_crypto.h"
#include "us_db2.h"
#include "us_investigator.h"
#include "us_session.h"

namespace
{
// sha1( b"synthetic-master" ), computed independently with Python hashlib.
const QByteArray syntheticHash = QByteArray::fromHex( "536fe61853c3bd2a7c6cee6621fc33b0b41bb7e8" );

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
// The procedures each connection was asked to run, and their arguments.
QStringList        statusCalls;
QList<QStringList> statusArguments;

// An open connection with nothing in the database.
class EmptyDatabase : public US_DB2
{
   public:
      using US_DB2::query;
      using US_DB2::statusQuery;

      void query( const QStringList& arguments ) override
      {
         ownRecord = arguments.value( 0 ) == "get_user_info";
      }
      int statusQuery( const QStringList& arguments ) override
      {
         statusCalls << arguments.value( 0 );
         statusArguments << arguments;
         return US_DB2::OK;
      }
      bool next() override
      {
         const bool available = ownRecord;
         ownRecord            = false;
         return available;
      }
      QVariant value( unsigned ) override
      {
         return 7;
      }
      bool isConnected() override
      {
         return true;
      }
      int lastErrno() override
      {
         return US_DB2::OK;
      }
      QString lastError() override
      {
         return {};
      }

   private:
      bool ownRecord = false;
};

// Answers get_user_info with the signed-in person's ID, and the
// operationRecord check with whether the table is there.
class PeopleDatabase : public US_DB2
{
   public:
      using US_DB2::query;

      PeopleDatabase( int ownID, bool keepsPasswords ) : ownID( ownID ), keepsPasswords( keepsPasswords )
      {
      }

      void query( const QStringList& arguments ) override
      {
         calls << arguments.value( 0 );
         row    = ownID > 0 ? QVariant( ownID ) : QVariant();
         errno_ = ownID > 0 ? US_DB2::OK : US_DB2::NOROWS;
      }
      void rawQuery( const QString& sql ) override
      {
         calls << "raw";
         if ( sql.contains( "information_schema.TABLES" ) && sql.contains( "operationRecord" ) )
         {
            row    = keepsPasswords ? 1 : 0;
            errno_ = US_DB2::OK;
         }
         else
         {
            row    = QVariant();
            errno_ = US_DB2::DBERROR;
         }
      }
      bool next() override
      {
         const bool has = row.isValid();
         current        = row;
         row            = QVariant();
         return has;
      }
      QVariant value( unsigned ) override
      {
         return current;
      }
      int lastErrno() override
      {
         return errno_;
      }

      QStringList calls;

   private:
      int      ownID;
      bool     keepsPasswords;
      QVariant row;
      QVariant current;
      int      errno_ = US_DB2::OK;
};

class EmptyDatabaseProvider : public IUS_DBProvider
{
   public:
      std::unique_ptr<IUS_DB2> open() override
      {
         return std::unique_ptr<IUS_DB2>( new EmptyDatabase );
      }
};

// Answers each procedure with canned rows, as a server with or without the atomic investigator procedures
QMap<QString, QList<QVariantList>> scriptRows;
QSet<QString>                      scriptFailing;
QStringList                        scriptNames;
QStringList                        scriptSql;

class ScriptedDatabase : public US_DB2
{
   public:
      using US_DB2::query;
      using US_DB2::statusQuery;

      void query( const QStringList& arguments ) override
      {
         begin( arguments.value( 0 ), arguments.join( " " ) );
      }
      void resultQuery( const QStringList& arguments ) override
      {
         begin( arguments.value( 0 ), arguments.join( " " ) );
      }
      void rawQuery( const QString& sql ) override
      {
         begin( QRegularExpression( "^CALL (\\w+)" ).match( sql ).captured( 1 ), sql );
      }
      int statusQuery( const QStringList& arguments ) override
      {
         statusCalls << arguments.value( 0 );
         statusArguments << arguments;
         return US_DB2::OK;
      }
      bool next() override
      {
         return ++pos < scriptRows.value( current ).size();
      }
      QVariant value( unsigned index ) override
      {
         return scriptRows.value( current ).value( pos ).value( static_cast<int>( index ) );
      }
      bool isConnected() override
      {
         return true;
      }
      int lastErrno() override
      {
         return scriptFailing.contains( current ) ? US_DB2::DBERROR : US_DB2::OK;
      }
      QString lastError() override
      {
         return {};
      }

   private:
      void begin( const QString& name, const QString& text )
      {
         current = name;
         pos     = -1;
         scriptNames << name;
         scriptSql << text;
      }

      QString current;
      int     pos{ -1 };
};

class ScriptedDatabaseProvider : public IUS_DBProvider
{
   public:
      std::unique_ptr<IUS_DB2> open() override
      {
         return std::unique_ptr<IUS_DB2>( new ScriptedDatabase );
      }
};

const QString personGuid = "00000000-0000-4000-8000-000000000007";

// An investigator on the server, with the atomic procedures present or not
void useScriptedServer( bool atomic, const QString& saveOutcome = "SAVED" )
{
   scriptRows.clear();
   scriptFailing.clear();
   scriptNames.clear();
   scriptSql.clear();
   scriptRows[ "get_person_info" ] = { { "Ann", "Lee", "1 Main", "Austin", "TX", "78701", "555-0100", "Org", "a@example.org", personGuid } };
   if ( atomic )
   {
      scriptRows[ "investigator_save_capabilities" ] = { { "OK", "save_investigator", 1 } };
      scriptRows[ "get_investigator" ] = { { "OK", 7, personGuid, "Ann", "Lee", "1 Main", "Austin", "TX", "78701", "555-0100", "a@example.org", "Org", 41, 1 } };
      scriptRows[ "save_investigator" ] = { { saveOutcome, 7, personGuid, 42 } };
   }
   else
   {
      scriptFailing << "investigator_save_capabilities";
      // The signed-in person is the one edited, so update_person may send their own password
      scriptRows[ "get_user_info" ] = { { 7 } };
   }
}

// Picks investigator 7 from the list as the dialog does, then changes the phone and the state
QPushButton* loadedAndEdited( US_Investigator* dialog )
{
   dialog->override_permit( true );
   QListWidgetItem item( "InvID: (7), Lee, Ann" );
   QMetaObject::invokeMethod( dialog, "get_inv_data", Q_ARG( QListWidgetItem*, &item ) );
   for ( QLineEdit* field : dialog->findChildren<QLineEdit*>() )
   {
      if ( field->accessibleName() == "Phone" )
      {
         field->setText( "555-0199" );
      }
      else if ( field->accessibleName() == "State" )
      {
         field->setText( QString( 20, 'S' ) );
      }
   }
   for ( QPushButton* button : dialog->findChildren<QPushButton*>() )
   {
      if ( button->text() == "Update DB" )
      {
         return button;
      }
   }
   return nullptr;
}
#endif

// Answers each modal dialog in turn with the next scripted action.
class DialogScript : public QObject
{
   public:
      using Action = std::function<void( QWidget* )>;

      explicit DialogScript( QList<Action> actions ) : actions( actions )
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
         if ( auto* box = qobject_cast<QMessageBox*>( modal ) )
         {
            seen << box->text();
         }
         else
         {
            seen << modal->windowTitle();
         }
         actions.takeFirst()( modal );
      }

      QList<Action>     actions;
      QTimer            timer;
      QPointer<QWidget> last;
};

DialogScript::Action pressOk()
{
   return []( QWidget* w ) { qobject_cast<QMessageBox*>( w )->button( QMessageBox::Ok )->click(); };
}

DialogScript::Action cancel()
{
   return []( QWidget* w ) { qobject_cast<QDialog*>( w )->reject(); };
}

DialogScript::Action acknowledge()
{
   return []( QWidget* w ) { qobject_cast<QDialog*>( w )->accept(); };
}
#ifndef NO_DB
// A saved profile whose person password is the given cipher text, with
// connections supplied by the provider.
void useSyntheticDatabase( const QString& cipher, const QString& iv )
{
   US_Settings::set_UltraScanPW( syntheticHash );
   US_Settings::set_defaultDB( { "Synthetic", "user", "db", "127.0.0.1:1", "00", "00", "a@example.invalid", cipher, iv, "guid" } );
   US_Session::instance().setProvider( QSharedPointer<EmptyDatabaseProvider>( new EmptyDatabaseProvider ) );
   statusCalls.clear();
   statusArguments.clear();
}

// Fills the dialog as if an investigator had been picked and edited, and
// returns its update button.
QPushButton* editedEntry( US_Investigator* dialog )
{
   dialog->override_permit( true );
   for ( QLineEdit* field : dialog->findChildren<QLineEdit*>() )
   {
      if ( field->accessibleName() == "Investigator ID" )
      {
         field->setText( "7" ); // as if picked from the list
      }
      else if ( !field->isReadOnly() && field->accessibleName() != "Search" )
      {
         field->setText( "synthetic" );
      }
   }
   QPushButton* update = nullptr;
   for ( QPushButton* button : dialog->findChildren<QPushButton*>() )
   {
      if ( button->text() == "Update DB" )
      {
         update = button;
      }
   }
   return update;
}
#endif
} // namespace

class US_InvestigatorGuiTest : public QObject
{
      Q_OBJECT

   private slots:
#ifndef NO_DB
      // The update decrypts the saved person password with the master
      // password. If another program locked the session after the connection
      // opened and the prompt is cancelled, nothing is sent: an update without
      // it would set the person's password to an empty one.
      void aCancelledPasswordPromptSendsNoUpdate()
      {
         US_SessionOverride session( QSharedPointer<MemoryStore>( new MemoryStore ) );
         useSyntheticDatabase( "00", "00" );

         QPointer<US_Investigator> dialog = new US_Investigator;
         QPushButton*              update = editedEntry( dialog );
         QVERIFY( update != nullptr );

         // Confirm the update, cancel the password prompt; a third dialog
         // would be the update's result.
         DialogScript script( { pressOk(), cancel(), acknowledge() } );
         update->click();

         US_Session::instance().setProvider( {} );
         delete dialog.data();

         QVERIFY2( script.seen.size() == 2, qPrintable( script.seen.join( " | " ) ) );
         QVERIFY2( !statusCalls.contains( "update_person" ), qPrintable( statusCalls.join( ", " ) ) );
      }

      // Editing one's own record sends one's own password, as before.
      void theSignedInPersonsOwnRecordGetsTheirOwnPassword()
      {
         PeopleDatabase db( 7, false );
         QString        argument;
         QVERIFY( US_Investigator::newPasswordArgument( &db, 7, "own-pw", argument ) );
         QCOMPARE( argument, QString( "own-pw" ) );
         QVERIFY2( !db.calls.contains( "raw" ), qPrintable( db.calls.join( ", " ) ) );
      }

      // Someone else's record gets an empty password, which a database that
      // has the operationRecord table keeps the stored password for.
      void anotherPersonsRecordKeepsTheirPassword()
      {
         PeopleDatabase db( 7, true );
         QString        argument = "unchanged";
         QVERIFY( US_Investigator::newPasswordArgument( &db, 12, "own-pw", argument ) );
         QVERIFY( argument.isEmpty() );
      }

      // An older database would store the empty password, so nothing is sent.
      void anotherPersonsRecordIsRefusedByAnOlderDatabase()
      {
         PeopleDatabase db( 7, false );
         QString        argument = "unchanged";
         QVERIFY( !US_Investigator::newPasswordArgument( &db, 12, "own-pw", argument ) );
         QVERIFY( argument.isEmpty() );
      }

      // Without knowing who is signed in, nothing is sent.
      void anUnknownSignedInPersonSendsNothing()
      {
         PeopleDatabase db( 0, true );
         QString        argument = "unchanged";
         QVERIFY( !US_Investigator::newPasswordArgument( &db, 7, "own-pw", argument ) );
         QVERIFY( argument.isEmpty() );
      }

      // The update sends the entry with the saved person password, decrypted
      void anUpdateSendsTheEntryAndTheSavedPersonPassword()
      {
         const QStringList  saved = US_Crypto::encrypt( "person-password", "synthetic-master" );
         const auto         store = QSharedPointer<MemoryStore>( new MemoryStore );
         US_SessionOverride session( store );
         useSyntheticDatabase( saved.at( 0 ), saved.at( 1 ) );
         US_Session::instance().storeMasterPassword( "synthetic-master" );

         QPointer<US_Investigator> dialog = new US_Investigator;
         QPushButton*              update = editedEntry( dialog );
         QVERIFY( update != nullptr );

         DialogScript script( { pressOk(), acknowledge() } );
         update->click();

         US_Session::instance().setProvider( {} );
         delete dialog.data();

         QVERIFY2( script.seen.join( " | " ).contains( "The entry was updated" ), qPrintable( script.seen.join( " | " ) ) );
         const int sent = statusCalls.indexOf( "update_person" );
         QVERIFY( sent >= 0 );
         QStringList expected{ "update_person", "7" };
         for ( int ii = 0; ii < 9; ii++ )
         {
            expected << "synthetic";
         }
         expected << "person-password";
         QCOMPARE( statusArguments.at( sent ), expected );
      }

      // A saved password that does not decrypt must not become the new one
      void anUnreadableSavedPasswordSendsNoUpdate()
      {
         US_SessionOverride session( QSharedPointer<MemoryStore>( new MemoryStore ) );
         useSyntheticDatabase( "00", "00" );
         US_Session::instance().storeMasterPassword( "synthetic-master" );

         QPointer<US_Investigator> dialog = new US_Investigator;
         QPushButton*              update = editedEntry( dialog );
         QVERIFY( update != nullptr );

         DialogScript script( { pressOk(), acknowledge() } );
         update->click();

         US_Session::instance().setProvider( {} );
         delete dialog.data();

         QVERIFY2( script.seen.join( " | " ).contains( "could not be read" ), qPrintable( script.seen.join( " | " ) ) );
         QVERIFY2( !statusCalls.contains( "update_person" ), qPrintable( statusCalls.join( ", " ) ) );
      }

      // On an atomic server the save sends only the changed contact fields at the revision read when the
      // investigator was loaded, and never an update_person with the password
      void anAtomicServerSavesTheContactFieldsAtTheLoadedRevision()
      {
         const QStringList  saved = US_Crypto::encrypt( "person-password", "synthetic-master" );
         US_SessionOverride session( QSharedPointer<MemoryStore>( new MemoryStore ) );
         useSyntheticDatabase( saved.at( 0 ), saved.at( 1 ) );
         US_Session::instance().storeMasterPassword( "synthetic-master" );
         US_Session::instance().setProvider( QSharedPointer<ScriptedDatabaseProvider>( new ScriptedDatabaseProvider ) );
         useScriptedServer( true );

         QPointer<US_Investigator> dialog = new US_Investigator;
         QPushButton*              update = loadedAndEdited( dialog );
         QVERIFY( update != nullptr );

         DialogScript script( { pressOk(), acknowledge() } );
         update->click();

         US_Session::instance().setProvider( {} );
         delete dialog.data();

         QVERIFY2( script.seen.join( " | " ).contains( "The entry was updated" ), qPrintable( script.seen.join( " | " ) ) );
         QVERIFY( scriptNames.contains( "get_investigator" ) );
         QVERIFY( !statusCalls.contains( "update_person" ) );
         const int sent = scriptNames.indexOf( "save_investigator" );
         QVERIFY( sent >= 0 );
         const QString sql = scriptSql.at( sent );
         QVERIFY2( sql.contains( "'41'" ), qPrintable( sql ) );
         QVERIFY2( sql.contains( "\"phone\":\"555-0199\"" ) && sql.contains( "\"state\":\"SSSSSSSSSSSSSSSSSSSS\"" ), qPrintable( sql ) );
         QVERIFY2( !sql.contains( "\"fname\"" ) && !sql.contains( "\"password\"" ), qPrintable( sql ) );
      }

      // Someone else changed the investigator after it was loaded: the save is refused with its own message
      void aStaleRevisionIsRefusedWithAClearMessage()
      {
         const QStringList  saved = US_Crypto::encrypt( "person-password", "synthetic-master" );
         US_SessionOverride session( QSharedPointer<MemoryStore>( new MemoryStore ) );
         useSyntheticDatabase( saved.at( 0 ), saved.at( 1 ) );
         US_Session::instance().storeMasterPassword( "synthetic-master" );
         US_Session::instance().setProvider( QSharedPointer<ScriptedDatabaseProvider>( new ScriptedDatabaseProvider ) );
         useScriptedServer( true, "STALE_REVISION" );

         QPointer<US_Investigator> dialog = new US_Investigator;
         QPushButton*              update = loadedAndEdited( dialog );
         QVERIFY( update != nullptr );

         DialogScript script( { pressOk(), acknowledge() } );
         update->click();

         US_Session::instance().setProvider( {} );
         delete dialog.data();

         QVERIFY2( script.seen.join( " | " ).contains( "changed by someone else" ), qPrintable( script.seen.join( " | " ) ) );
         QVERIFY( !script.seen.join( " | " ).contains( "The entry was updated" ) );
         QVERIFY( !statusCalls.contains( "update_person" ) );
      }

      // Without the capability check update_person runs with the saved password
      void aServerWithoutTheAtomicProceduresStillUsesUpdatePerson()
      {
         const QStringList  saved = US_Crypto::encrypt( "person-password", "synthetic-master" );
         US_SessionOverride session( QSharedPointer<MemoryStore>( new MemoryStore ) );
         useSyntheticDatabase( saved.at( 0 ), saved.at( 1 ) );
         US_Session::instance().storeMasterPassword( "synthetic-master" );
         US_Session::instance().setProvider( QSharedPointer<ScriptedDatabaseProvider>( new ScriptedDatabaseProvider ) );
         useScriptedServer( false );

         QPointer<US_Investigator> dialog = new US_Investigator;
         QPushButton*              update = loadedAndEdited( dialog );
         QVERIFY( update != nullptr );

         DialogScript script( { pressOk(), acknowledge() } );
         update->click();

         US_Session::instance().setProvider( {} );
         delete dialog.data();

         QVERIFY2( script.seen.join( " | " ).contains( "The entry was updated" ), qPrintable( script.seen.join( " | " ) ) );
         QVERIFY( !scriptNames.contains( "get_investigator" ) );
         QVERIFY( !scriptNames.contains( "save_investigator" ) );
         const int sent = statusCalls.indexOf( "update_person" );
         QVERIFY( sent >= 0 );
         QCOMPARE( statusArguments.at( sent ).last(), QString( "person-password" ) );
      }
#endif
};

US3_GUI_TEST_MAIN( US_InvestigatorGuiTest )
#include "test_us_investigator_gui.moc"
