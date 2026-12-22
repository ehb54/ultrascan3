//! \file test_us_investigator_save_desktop.cpp
// The desktop investigator save: the atomic or legacy choice, the base read at load, the messages and the diff sent.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_investigator_save.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

using ::testing::_;
using ::testing::Matcher;
using ::testing::NiceMock;
using ::testing::Return;

namespace
{
const QString kActor   = "00000000-0000-4000-8000-000000000002";
const QString kPerson  = "00000000-0000-4000-8000-000000000003";
const QString kSession = "analyst-pw";

using Rows = QList<QVariantList>;

// A database that answers each procedure with canned rows and records what was called
class Script
{
   public:
      NiceMock<US_DB2_Mock> db;
      QMap<QString, Rows>   rows;
      QSet<QString>         failing;
      QStringList           sent;  //!< composed statements and authenticated calls, in order
      QStringList           names; //!< procedure names, in order

      Script()
      {
         ON_CALL( db, resultQuery( Matcher<const QStringList&>( _ ) ) )
            .WillByDefault(
               [this]( const QStringList& a )
               {
                  names << a.value( 0 );
                  sent << a.join( " " );
                  start( a.value( 0 ) );
               } );
         ON_CALL( db, rawQuery( _ ) )
            .WillByDefault(
               [this]( const QString& sql )
               {
                  const QString name = QRegularExpression( "^CALL (\\w+)" ).match( sql ).captured( 1 );
                  names << name;
                  sent << sql;
                  start( name );
               } );
         ON_CALL( db, lastErrno() )
            .WillByDefault( [this]() { return failing.contains( current ) ? IUS_DB2::DBERROR : IUS_DB2::OK; } );
         ON_CALL( db, next() ).WillByDefault( [this]() { return ++pos < rows.value( current ).size(); } );
         ON_CALL( db, value( _ ) )
            .WillByDefault( [this]( unsigned i ) { return rows.value( current ).value( pos ).value( static_cast<int>( i ) ); } );
      }

      bool called( const QString& name ) const
      {
         return names.contains( name );
      }

      QString statement( const QString& name ) const
      {
         for ( int i = 0; i < names.size(); i++ )
         {
            if ( names[i] == name )
            {
               return sent[i];
            }
         }
         return QString();
      }

      void atomicServer()
      {
         rows["investigator_save_capabilities"] = { { "OK", "save_investigator", 1 }, { "OK", "save_investigator_in_import", 1 } };
      }

      void stored( int revision, int editable = 1 )
      {
         rows["get_investigator"] = { { "OK",
                                        3,
                                        kPerson,
                                        "Ann",
                                        "Lee",
                                        "1 Main",
                                        "Austin",
                                        "TX",
                                        "78701",
                                        "555-0100",
                                        "a@example.org",
                                        "Org",
                                        revision,
                                        editable } };
      }

   private:
      void start( const QString& name )
      {
         current = name;
         pos     = -1;
      }

      QString current;
      int     pos{ -1 };
};

US_InvestigatorSave::Fields everyField()
{
   return { { "fname", "Ann" }, { "lname", "Lee" },      { "address", "1 Main" },      { "city", "Austin" },     { "state", "TX" },
            { "zip", "78701" }, { "phone", "555-0100" }, { "email", "a@example.org" }, { "organization", "Org" } };
}

QJsonObject payloadOf( const QString& sql )
{
   const int     open  = sql.indexOf( '{' );
   const int     close = sql.lastIndexOf( '}' );
   const QString json  = sql.mid( open, close - open + 1 ).replace( "\\\"", "\"" ).replace( "\\\\", "\\" );
   return QJsonDocument::fromJson( json.toUtf8() ).object();
}

US_InvestigatorSave::Result outcome( US_InvestigatorSave::Status s )
{
   US_InvestigatorSave::Result r;
   r.status = s;
   r.error  = "detail";
   return r;
}
} // namespace

TEST( InvestigatorSaveMode, UsesItsCapabilityProcedureAndOperation )
{
   EXPECT_EQ( US_InvestigatorSave::Atomic,
              US_InvestigatorSave::modeFromCapabilities( true, "OK", { { "save_investigator", 1 } } ) );
   EXPECT_EQ( US_InvestigatorSave::Unavailable,
              US_InvestigatorSave::modeFromCapabilities( false, "OK", { { "save_investigator", 1 } } ) );
   EXPECT_EQ( US_InvestigatorSave::Legacy,
              US_InvestigatorSave::modeFromCapabilities( true, "OK", { { "save_investigator_in_import", 1 } } ) );

   Script atomic;
   atomic.atomicServer();
   EXPECT_EQ( US_InvestigatorSave::Atomic, US_InvestigatorSave::chooseMode( &atomic.db ) );
   EXPECT_TRUE( atomic.called( "investigator_save_capabilities" ) );

   Script none;
   EXPECT_EQ( US_InvestigatorSave::Unavailable, US_InvestigatorSave::chooseMode( &none.db ) );
   none.failing.insert( "investigator_save_capabilities" );
   EXPECT_EQ( US_InvestigatorSave::Unavailable, US_InvestigatorSave::chooseMode( &none.db ) );
}

TEST( InvestigatorSaveBase, IsReadOnlyFromAnAtomicServer )
{
   Script legacy;
   legacy.stored( 77 );
   EXPECT_FALSE( US_InvestigatorSave::readBase( &legacy.db, kActor, kSession, kPerson ).valid );
   EXPECT_FALSE( legacy.called( "get_investigator" ) );

   Script atomic;
   atomic.atomicServer();
   atomic.stored( 77 );
   const US_InvestigatorSave::Base base = US_InvestigatorSave::readBase( &atomic.db, kActor, kSession, kPerson );
   EXPECT_TRUE( base.valid );
   EXPECT_EQ( 3, base.personID );
   EXPECT_TRUE( base.editable );
   EXPECT_EQ( 77u, base.revision );
   EXPECT_EQ( QString( "Austin" ), base.fields.value( "city" ) );

   Script gone;
   gone.atomicServer();
   gone.rows["get_investigator"] = { { "NOT_FOUND", QVariant() } };
   EXPECT_FALSE( US_InvestigatorSave::readBase( &gone.db, kActor, kSession, kPerson ).valid );
}

TEST( InvestigatorSaveReport, EachOutcomeHasItsOwnMessage )
{
   using S = US_InvestigatorSave;
   EXPECT_TRUE( S::reportForResult( outcome( S::Saved ) ).stored );
   EXPECT_TRUE( S::reportForResult( outcome( S::Saved ) ).text.isEmpty() );
   EXPECT_TRUE( S::reportForResult( outcome( S::Replayed ) ).stored );

   QSet<QString> texts;
   for ( S::Status s : { S::NotPermitted,
                         S::InvalidRequest,
                         S::NotFound,
                         S::StaleRevision,
                         S::DuplicateEmail,
                         S::KeyConflict,
                         S::Unsupported,
                         S::TransactionOpen,
                         S::DbFailed } )
   {
      const S::Report r = S::reportForResult( outcome( s ) );
      EXPECT_FALSE( r.stored ) << s;
      EXPECT_FALSE( r.text.isEmpty() ) << s;
      texts << r.text;
   }
   EXPECT_EQ( 8, texts.size() ); // an invalid request and a failed call share the generic text
   EXPECT_TRUE( S::reportForResult( outcome( S::StaleRevision ) ).text.contains( "changed" ) );
   EXPECT_TRUE( S::reportForResult( outcome( S::DuplicateEmail ) ).text.contains( "email" ) );
   EXPECT_TRUE( S::reportForResult( outcome( S::NotPermitted ) ).text.contains( "own record" ) );
   EXPECT_TRUE( S::reportForResult( outcome( S::InvalidRequest ) ).text.contains( "detail" ) );
}

class InvestigatorSaveDesktop : public QtTestBase
{
   protected:
      Script                      script;
      QString                     key;
      US_InvestigatorSave::Fields entered = everyField();

      US_InvestigatorSave::Base   base()
      {
         script.atomicServer();
         script.stored( 41 );
         return US_InvestigatorSave::readBase( &script.db, kActor, kSession, kPerson );
      }

      US_InvestigatorSave::Report save( US_InvestigatorSave::Base* b )
      {
         return US_InvestigatorSave::saveForDesktop( &script.db, kActor, kSession, kPerson, entered, b, key );
      }
};

TEST_F( InvestigatorSaveDesktop, SendsOnlyTheChangedFieldsAtTheRevisionReadAtLoad )
{
   US_InvestigatorSave::Base b      = base();
   entered["phone"]                 = "555-0199";
   entered["state"]                 = QString( 20, 'S' );
   script.rows["save_investigator"] = { { "SAVED", 3, kPerson, 42 } };

   const auto report = save( &b );
   EXPECT_TRUE( report.stored ) << report.text.toStdString();
   EXPECT_TRUE( report.text.isEmpty() );

   const QString sql = script.statement( "save_investigator" );
   EXPECT_TRUE( sql.contains( "'41'" ) ) << sql.toStdString();
   const QJsonObject fields = payloadOf( sql ).value( "fields" ).toObject();
   EXPECT_EQ( QStringList( { "phone", "state" } ), fields.keys() );
   EXPECT_EQ( QString( 20, 'S' ), fields.value( "state" ).toString() );
   EXPECT_EQ( kPerson, payloadOf( sql ).value( "person_guid" ).toString() );
   EXPECT_FALSE( sql.contains( "password", Qt::CaseInsensitive ) );
   EXPECT_FALSE( script.called( "update_person" ) );

   EXPECT_EQ( 42u, b.revision );
   EXPECT_EQ( QString( "555-0199" ), b.fields.value( "phone" ) );
   EXPECT_TRUE( key.isEmpty() );
}

TEST_F( InvestigatorSaveDesktop, AStaleRevisionIsRefusedAndTheKeyIsNotKept )
{
   US_InvestigatorSave::Base b      = base();
   entered["city"]                  = "Dallas";
   script.rows["save_investigator"] = { { "STALE_REVISION", QVariant(), QVariant(), QVariant() } };

   const auto report = save( &b );
   EXPECT_FALSE( report.stored );
   EXPECT_TRUE( report.text.contains( "changed" ) ) << report.text.toStdString();
   EXPECT_EQ( 41u, b.revision );
   EXPECT_TRUE( key.isEmpty() );
}

TEST_F( InvestigatorSaveDesktop, AnUnknownOutcomeKeepsTheKeyForTheRetryAndASavedOneIsReplayed )
{
   US_InvestigatorSave::Base b      = base();
   entered["city"]                  = "Dallas";
   script.rows["save_investigator"] = {};

   EXPECT_FALSE( save( &b ).stored );
   const QString kept = key;
   EXPECT_EQ( 36, kept.size() );

   script.rows["save_investigator"] = { { "REPLAYED", 3, kPerson, 42 } };
   EXPECT_TRUE( save( &b ).stored );
   EXPECT_TRUE( script.statement( "save_investigator" ).contains( kept ) );
   EXPECT_TRUE( key.isEmpty() );
}

TEST_F( InvestigatorSaveDesktop, RefusesWithoutSendingWhenNothingChangedTheFieldIsTooLongOrTheRecordIsNotEditable )
{
   US_InvestigatorSave::Base b      = base();
   auto                      report = save( &b );
   EXPECT_FALSE( report.stored );
   EXPECT_TRUE( report.warning );
   EXPECT_TRUE( report.text.contains( "Nothing has changed" ) );

   entered["state"] = QString( 21, 'S' );
   report           = save( &b );
   EXPECT_FALSE( report.stored );
   EXPECT_FALSE( report.warning );
   EXPECT_TRUE( report.text.contains( "state" ) ) << report.text.toStdString();

   entered["state"] = "TX";
   entered["city"]  = "Dallas";
   script.stored( 41, 0 );
   b      = US_InvestigatorSave::readBase( &script.db, kActor, kSession, kPerson );
   report = save( &b );
   EXPECT_FALSE( report.stored );
   EXPECT_TRUE( report.text.contains( "own record" ) );
   EXPECT_FALSE( script.called( "save_investigator" ) );
}

TEST_F( InvestigatorSaveDesktop, ReadsTheBaseAgainWhenNoneWasReadAtLoad )
{
   script.atomicServer();
   script.stored( 55 );
   script.rows["save_investigator"] = { { "SAVED", 3, kPerson, 56 } };
   entered["city"]                  = "Dallas";

   US_InvestigatorSave::Base none;
   EXPECT_TRUE( save( &none ).stored );
   EXPECT_TRUE( script.statement( "save_investigator" ).contains( "'55'" ) );
   EXPECT_EQ( 56u, none.revision );
}

TEST_F( InvestigatorSaveDesktop, ADuplicateEmailAndAMissingPersonAreNamed )
{
   US_InvestigatorSave::Base b      = base();
   entered["email"]                 = "other@example.org";
   script.rows["save_investigator"] = { { "DUPLICATE_EMAIL", QVariant(), QVariant(), QVariant() } };
   EXPECT_TRUE( save( &b ).text.contains( "email" ) );

   script.rows["save_investigator"] = { { "NOT_FOUND", QVariant(), QVariant(), QVariant() } };
   EXPECT_TRUE( save( &b ).text.contains( "no longer exists" ) );
}
