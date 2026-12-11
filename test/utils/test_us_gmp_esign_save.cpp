//! \file test_us_gmp_esign_save.cpp
// The desktop e-signature writes: the atomic or legacy choice, the requests sent and the messages.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_gmp_esign_save.h"

#include <QJsonDocument>
#include <QJsonObject>

using ::testing::_;
using ::testing::Matcher;
using ::testing::NiceMock;
using ::testing::Return;

namespace
{
Matcher<const QStringList&> anyArgs()
{
   return Matcher<const QStringList&>( _ );
}

using Rows = QList<QVariantList>;

// A database that answers each procedure with canned rows and records what was called
class Script
{
   public:
      NiceMock<US_DB2_Mock> db;
      QMap<QString, Rows>   rows;
      QMap<QString, int>    status;
      QSet<QString>         failing;
      QList<QStringList>    sent;

      Script()
      {
         const auto run = [this]( const QStringList& a )
         {
            sent << a;
            current = a.value( 0 );
            pos     = -1;
         };
         ON_CALL( db, resultQuery( anyArgs() ) ).WillByDefault( run );
         ON_CALL( db, query( anyArgs() ) ).WillByDefault( run );
         ON_CALL( db, statusQuery( anyArgs() ) ).WillByDefault( [this]( const QStringList& a )
         {
            sent << a;
            current = a.value( 0 );
            return status.value( current, static_cast<int>( IUS_DB2::OK ) );
         } );
         ON_CALL( db, lastErrno() ).WillByDefault( [this]()
         {
            return failing.contains( current ) ? static_cast<int>( IUS_DB2::DBERROR ) : static_cast<int>( IUS_DB2::OK );
         } );
         ON_CALL( db, lastError() ).WillByDefault( Return( QString( "database said no" ) ) );
         ON_CALL( db, next() ).WillByDefault( [this]() { return ++pos < rows.value( current ).size(); } );
         ON_CALL( db, value( _ ) ).WillByDefault( [this]( unsigned i ) { return rows.value( current ).value( pos ).value( static_cast<int>( i ) ); } );
      }

      QStringList call( const QString& name ) const
      {
         for ( const QStringList& a : sent )
         {
            if ( a.value( 0 ) == name )
            {
               return a;
            }
         }
         return QStringList();
      }

      bool called( const QString& name ) const { return !call( name ).isEmpty(); }

      void atomicServer()
      {
         rows[ "gmp_review_capabilities" ] = { { "OK", "sign_gmp_review_record", 1 }, { "OK", "archive_gmp_review_record", 1 } };
      }

   private:
      QString current;
      int     pos{ -1 };
};

QJsonObject payloadOf( const QStringList& call )
{
   return QJsonDocument::fromJson( call.value( 4 ).toUtf8() ).object();
}

US_GmpEsignSave::Result result( const QString& outcome )
{
   US_GmpEsignSave::Result r;
   r.outcome = outcome;
   r.detail  = "detail";
   return r;
}
} // namespace

TEST( GmpEsignMode, OnlyAnOkAnswerWithBothOperationsAtThisVersionIsAtomic )
{
   const QList<US_GmpEsignSave::Operation> good = { { "sign_gmp_review_record", 1 }, { "archive_gmp_review_record", 1 } };

   EXPECT_EQ( US_GmpEsignSave::Atomic, US_GmpEsignSave::modeFromCapabilities( true, "OK", good ) );
   EXPECT_EQ( US_GmpEsignSave::Legacy, US_GmpEsignSave::modeFromCapabilities( false, "OK", good ) );
   EXPECT_EQ( US_GmpEsignSave::Legacy, US_GmpEsignSave::modeFromCapabilities( true, "NOT_PERMITTED", good ) );
   EXPECT_EQ( US_GmpEsignSave::Legacy, US_GmpEsignSave::modeFromCapabilities( true, "OK", {} ) );
   EXPECT_EQ( US_GmpEsignSave::Legacy, US_GmpEsignSave::modeFromCapabilities( true, "OK", { { "sign_gmp_review_record", 1 } } ) );
   EXPECT_EQ( US_GmpEsignSave::Legacy, US_GmpEsignSave::modeFromCapabilities( true, "OK", { { "sign_gmp_review_record", 2 }, { "archive_gmp_review_record", 2 } } ) );
}

TEST( GmpEsignMode, AMissingProcedureOrADeniedCallIsLegacy )
{
   Script absent;
   absent.failing << "gmp_review_capabilities";
   EXPECT_EQ( US_GmpEsignSave::Legacy, US_GmpEsignSave::chooseMode( &absent.db ) );
   EXPECT_TRUE( absent.called( "gmp_review_capabilities" ) );

   Script denied;
   denied.rows[ "gmp_review_capabilities" ] = { { "NOT_PERMITTED", QVariant(), QVariant() } };
   EXPECT_EQ( US_GmpEsignSave::Legacy, US_GmpEsignSave::chooseMode( &denied.db ) );

   Script none;
   EXPECT_EQ( US_GmpEsignSave::Legacy, US_GmpEsignSave::chooseMode( &none.db ) );

   Script atomic;
   atomic.atomicServer();
   EXPECT_EQ( US_GmpEsignSave::Atomic, US_GmpEsignSave::chooseMode( &atomic.db ) );
}

TEST( GmpEsignBase, IsReadOnlyFromAnAtomicServer )
{
   Script legacy;
   EXPECT_FALSE( US_GmpEsignSave::readBase( &legacy.db, 100 ).valid );
   EXPECT_FALSE( legacy.called( "get_gmp_review_revision" ) );

   Script atomic;
   atomic.atomicServer();
   atomic.rows[ "get_gmp_review_revision" ] = { { "OK", 11, 77 } };
   const US_GmpEsignSave::Base base = US_GmpEsignSave::readBase( &atomic.db, 100 );
   EXPECT_TRUE( base.valid );
   EXPECT_EQ( 11, base.esignID );
   EXPECT_EQ( 77u, base.revision );
   EXPECT_EQ( "100", atomic.call( "get_gmp_review_revision" ).value( 1 ).toStdString() );

   Script gone;
   gone.atomicServer();
   gone.rows[ "get_gmp_review_revision" ] = { { "NOT_FOUND", QVariant(), QVariant() } };
   EXPECT_FALSE( US_GmpEsignSave::readBase( &gone.db, 100 ).valid );
}

TEST( GmpEsignSign, SendsTheCallersEntryAndTheExpectedRevision )
{
   Script s;
   s.rows[ "sign_gmp_review_record" ] = { { "SAVED", 11, 90, 1 } };
   const US_GmpEsignSave::Result r = US_GmpEsignSave::sign( &s.db, 11, 100, "ok", "Approve", "12-11-2026 10:00:00 (UTC)", 77 );

   EXPECT_EQ( "SAVED", r.outcome.toStdString() );
   EXPECT_TRUE( r.stored() );
   EXPECT_EQ( 11, r.esignID );
   EXPECT_EQ( 90u, r.revision );
   EXPECT_TRUE( r.complete );

   const QStringList sent = s.call( "sign_gmp_review_record" );
   ASSERT_EQ( 5, sent.size() );
   EXPECT_EQ( "1", sent[ 1 ].toStdString() );
   EXPECT_EQ( 36, sent[ 2 ].size() );
   EXPECT_EQ( "77", sent[ 3 ].toStdString() );
   const QJsonObject p = payloadOf( sent );
   EXPECT_EQ( 5, p.size() );
   EXPECT_EQ( 11, p[ "esign_id" ].toInt() );
   EXPECT_EQ( 100, p[ "autoflow_id" ].toInt() );
   EXPECT_EQ( "ok", p[ "comment" ].toString().toStdString() );
   EXPECT_EQ( "Approve", p[ "decision" ].toString().toStdString() );
   EXPECT_EQ( "12-11-2026 10:00:00 (UTC)", p[ "time_date" ].toString().toStdString() );
}

TEST( GmpEsignSign, ARetryUsesTheSameRequestKey )
{
   Script s;
   s.rows[ "sign_gmp_review_record" ] = { { "REPLAYED", 11, 90, 0 } };
   const QString key = "aaaaaaaa-1111-2222-3333-444444444444";
   const US_GmpEsignSave::Result r = US_GmpEsignSave::sign( &s.db, 11, 100, "", "Reject", "t", 77, key );
   EXPECT_TRUE( r.stored() );
   EXPECT_FALSE( r.complete );
   EXPECT_EQ( key.toStdString(), s.call( "sign_gmp_review_record" ).value( 2 ).toStdString() );
}

TEST( GmpEsignSign, ADatabaseErrorOrAMissingRowIsAFailureNotASignature )
{
   Script err;
   err.failing << "sign_gmp_review_record";
   const US_GmpEsignSave::Result e = US_GmpEsignSave::sign( &err.db, 11, 100, "", "Approve", "t", 1 );
   EXPECT_EQ( "DB_ERROR", e.outcome.toStdString() );
   EXPECT_FALSE( e.stored() );
   EXPECT_FALSE( US_GmpEsignSave::reportForSign( e ).done );

   Script none;
   const US_GmpEsignSave::Result n = US_GmpEsignSave::sign( &none.db, 11, 100, "", "Approve", "t", 1 );
   EXPECT_EQ( "NO_RESULT", n.outcome.toStdString() );
   EXPECT_FALSE( US_GmpEsignSave::reportForSign( n ).done );
}

TEST( GmpEsignReport, SignOutcomesGetAClearMessage )
{
   const auto text = []( const QString& o ) { return US_GmpEsignSave::reportForSign( result( o ) ).text; };

   EXPECT_TRUE( US_GmpEsignSave::reportForSign( result( "SAVED" ) ).done );
   EXPECT_TRUE( US_GmpEsignSave::reportForSign( result( "REPLAYED" ) ).done );
   EXPECT_TRUE( text( "STALE_REVISION" ).contains( "changed since" ) );
   EXPECT_TRUE( text( "NOT_PERMITTED" ).contains( "not the next person" ) );
   EXPECT_TRUE( text( "ALREADY_COMPLETE" ).contains( "already" ) );
   EXPECT_TRUE( text( "NOT_FOUND" ).contains( "no longer exists" ) );
   EXPECT_TRUE( text( "KEY_CONFLICT" ).contains( "another" ) );
   EXPECT_TRUE( text( "INCOMPATIBLE_CONTRACT" ).contains( "does not support" ) );
   EXPECT_TRUE( text( "INVALID_PAYLOAD" ).contains( "detail" ) );
   EXPECT_TRUE( text( "WRITE_FAILED" ).contains( "detail" ) );
   EXPECT_TRUE( text( "SOMETHING_NEW" ).contains( "detail" ) );
   for ( const char* o : { "STALE_REVISION", "NOT_PERMITTED", "WRITE_FAILED", "SOMETHING_NEW" } )
   {
      EXPECT_FALSE( US_GmpEsignSave::reportForSign( result( o ) ).done );
   }
}

TEST( GmpEsignArchive, SendsOneCallWithTheExpectedRevision )
{
   Script s;
   s.rows[ "archive_gmp_review_record" ] = { { "SAVED", 12, 95, QVariant() } };
   const US_GmpEsignSave::Result r = US_GmpEsignSave::archive( &s.db, 12, 101, 90 );
   EXPECT_TRUE( r.stored() );
   EXPECT_EQ( 95u, r.revision );

   const QStringList sent = s.call( "archive_gmp_review_record" );
   ASSERT_EQ( 5, sent.size() );
   EXPECT_EQ( "90", sent[ 3 ].toStdString() );
   const QJsonObject p = payloadOf( sent );
   EXPECT_EQ( 2, p.size() );
   EXPECT_EQ( 12, p[ "esign_id" ].toInt() );
   EXPECT_EQ( 101, p[ "autoflow_id" ].toInt() );
   EXPECT_FALSE( s.called( "new_gmp_review_history_record" ) );
   EXPECT_FALSE( s.called( "delete_gmp_review_record_by_id" ) );
}

TEST( GmpEsignReport, ArchiveOutcomesSayTheRecordWasKept )
{
   const auto report = []( const QString& o ) { return US_GmpEsignSave::reportForArchive( result( o ) ); };

   EXPECT_TRUE( report( "SAVED" ).done );
   EXPECT_TRUE( report( "REPLAYED" ).done );
   EXPECT_TRUE( report( "ALREADY_ARCHIVED" ).done );
   for ( const char* o : { "NOT_PERMITTED", "NOT_COMPLETE", "STALE_REVISION", "WRITE_FAILED", "DB_ERROR", "SOMETHING_NEW" } )
   {
      EXPECT_FALSE( report( o ).done ) << o;
      EXPECT_TRUE( report( o ).text.contains( "kept" ) ) << o;
   }
}

TEST( GmpEsignLegacy, TheDeleteRunsOnlyAfterAHistoryCopyThatSucceeded )
{
   Script ok;
   const US_GmpEsignSave::Report both = US_GmpEsignSave::archiveLegacy( &ok.db, 12 );
   EXPECT_TRUE( both.done );
   EXPECT_TRUE( ok.called( "new_gmp_review_history_record" ) );
   EXPECT_TRUE( ok.called( "delete_gmp_review_record_by_id" ) );
   EXPECT_EQ( "12", ok.call( "delete_gmp_review_record_by_id" ).value( 1 ).toStdString() );

   for ( const int copyStatus : { static_cast<int>( IUS_DB2::NO_AUTOFLOW_RECORD ), static_cast<int>( IUS_DB2::DBERROR ), static_cast<int>( IUS_DB2::NOTPERMITTED ) } )
   {
      Script copyFails;
      copyFails.status[ "new_gmp_review_history_record" ] = copyStatus;
      const US_GmpEsignSave::Report r = US_GmpEsignSave::archiveLegacy( &copyFails.db, 12 );
      EXPECT_FALSE( r.done ) << copyStatus;
      EXPECT_FALSE( copyFails.called( "delete_gmp_review_record_by_id" ) ) << "the record must not be deleted without a history copy";
      EXPECT_TRUE( r.text.contains( "kept" ) ) << copyStatus;
   }

   Script deleteFails;
   deleteFails.status[ "delete_gmp_review_record_by_id" ] = IUS_DB2::NOTPERMITTED;
   const US_GmpEsignSave::Report d = US_GmpEsignSave::archiveLegacy( &deleteFails.db, 12 );
   EXPECT_FALSE( d.done );
   EXPECT_TRUE( d.text.contains( "Not permitted" ) );
}

TEST( GmpEsignLegacy, StatusMessagesNameTheStep )
{
   EXPECT_TRUE( US_GmpEsignSave::reportForLegacyStatus( IUS_DB2::OK, QString(), "x" ).done );
   const US_GmpEsignSave::Report denied = US_GmpEsignSave::reportForLegacyStatus( IUS_DB2::NOTPERMITTED, "e", "save the e-Signature" );
   EXPECT_FALSE( denied.done );
   EXPECT_TRUE( denied.text.contains( "Not permitted" ) );
   EXPECT_TRUE( denied.text.contains( "save the e-Signature" ) );
   const US_GmpEsignSave::Report other = US_GmpEsignSave::reportForLegacyStatus( IUS_DB2::DBERROR, "boom", "save the e-Signature" );
   EXPECT_TRUE( other.text.contains( "boom" ) );
}
