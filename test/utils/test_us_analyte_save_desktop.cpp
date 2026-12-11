//! \file test_us_analyte_save_desktop.cpp
// The desktop analyte save: the atomic or legacy choice, the messages and the steps around the save.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_analyte_save.h"
#include "us_settings.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

using ::testing::_;
using ::testing::Matcher;
using ::testing::NiceMock;
using ::testing::Return;

namespace
{
const QString kGuid = "aaaaaaaa-1111-2222-3333-444444444444";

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
         ON_CALL( db, statusQuery( anyArgs() ) ).WillByDefault( [this]( const QStringList& a ) { sent << a; return static_cast<int>( IUS_DB2::OK ); } );
         ON_CALL( db, lastInsertID() ).WillByDefault( Return( 9 ) );
         ON_CALL( db, lastErrno() ).WillByDefault( [this]() { return failing.contains( current ) ? IUS_DB2::DBERROR : IUS_DB2::OK; } );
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
         rows[ "analyte_save_capabilities" ] = { { "OK", "save_analyte", 1 }, { "OK", "save_analyte_in_import", 1 } };
      }

   private:
      QString current;
      int     pos{ -1 };
};

US_Analyte protein()
{
   US_Analyte a;
   a.analyteGUID         = kGuid;
   a.type                = US_Analyte::PROTEIN;
   a.sequence            = "ACDEFGHIK";
   a.description         = "Lysozyme";
   a.vbar20              = 0.7273;
   a.mw                  = 14300.5;
   a.extinction[ 280.0 ] = 37970.0;
   return a;
}

QJsonObject payloadOf( const QStringList& call )
{
   return QJsonDocument::fromJson( call.value( 4 ).toUtf8() ).object();
}

class AnalyteSaveDesktop : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         US_Settings::set_us_inv_ID( 23 );
      }

      static bool hasDiskCopy()
      {
         QString path;
         US_Analyte::analyte_path( path );
         const QString name = US_Analyte::get_filename( path, kGuid );
         return !name.isEmpty() && QFile::exists( name );
      }

      static US_AnalyteSave::Base base( qulonglong revision )
      {
         US_AnalyteSave::Base b;
         b.valid    = true;
         b.ownerID  = 5;
         b.revision = revision;
         return b;
      }
};
} // namespace

TEST( AnalyteSaveMode, OnlyAnOkAnswerWithSaveAnalyteAtThisVersionIsAtomic )
{
   const QList<US_AnalyteSave::Operation> good = { { "save_analyte", 1 }, { "save_analyte_in_import", 1 } };

   EXPECT_EQ( US_AnalyteSave::Atomic, US_AnalyteSave::modeFromCapabilities( true, "OK", good ) );
   EXPECT_EQ( US_AnalyteSave::Legacy, US_AnalyteSave::modeFromCapabilities( false, "OK", good ) );
   EXPECT_EQ( US_AnalyteSave::Legacy, US_AnalyteSave::modeFromCapabilities( true, "NOT_PERMITTED", good ) );
   EXPECT_EQ( US_AnalyteSave::Legacy, US_AnalyteSave::modeFromCapabilities( true, "OK", {} ) );
   EXPECT_EQ( US_AnalyteSave::Legacy, US_AnalyteSave::modeFromCapabilities( true, "OK", { { "save_analyte", 2 } } ) );
   EXPECT_EQ( US_AnalyteSave::Legacy, US_AnalyteSave::modeFromCapabilities( true, "OK", { { "save_analyte_in_import", 1 } } ) );
   EXPECT_EQ( US_AnalyteSave::Atomic, US_AnalyteSave::modeFromCapabilities( true, "OK", { { "save_analyte", 2 }, { "save_analyte", 1 } } ) );
}

TEST( AnalyteSaveMode, AMissingProcedureOrADeniedCallIsLegacy )
{
   Script absent;
   absent.failing << "analyte_save_capabilities";
   EXPECT_EQ( US_AnalyteSave::Legacy, US_AnalyteSave::chooseMode( &absent.db ) );
   EXPECT_TRUE( absent.called( "analyte_save_capabilities" ) );

   Script denied;
   denied.rows[ "analyte_save_capabilities" ] = { { "NOT_PERMITTED", QVariant(), QVariant() } };
   EXPECT_EQ( US_AnalyteSave::Legacy, US_AnalyteSave::chooseMode( &denied.db ) );

   Script none;
   EXPECT_EQ( US_AnalyteSave::Legacy, US_AnalyteSave::chooseMode( &none.db ) );

   Script atomic;
   atomic.atomicServer();
   EXPECT_EQ( US_AnalyteSave::Atomic, US_AnalyteSave::chooseMode( &atomic.db ) );
}

TEST( AnalyteSaveBase, IsReadOnlyFromAnAtomicServer )
{
   Script legacy;
   EXPECT_FALSE( US_AnalyteSave::readBase( &legacy.db, 12 ).valid );
   EXPECT_FALSE( legacy.called( "get_analyte_revision" ) );

   Script atomic;
   atomic.atomicServer();
   atomic.rows[ "get_analyte_info" ]     = { { kGuid, "Protein", "ACD", "0.7", "desc", "", "100", "0", 5 } };
   atomic.rows[ "get_analyte_revision" ] = { { "OK", 77 } };
   const US_AnalyteSave::Base base       = US_AnalyteSave::readBase( &atomic.db, 12 );
   EXPECT_TRUE( base.valid );
   EXPECT_EQ( 5, base.ownerID );
   EXPECT_EQ( 77u, base.revision );

   Script gone;
   gone.atomicServer();
   gone.rows[ "get_analyte_info" ]     = { { kGuid, "Protein", "ACD", "0.7", "desc", "", "100", "0", 5 } };
   gone.rows[ "get_analyte_revision" ] = { { "NOT_FOUND", QVariant() } };
   EXPECT_FALSE( US_AnalyteSave::readBase( &gone.db, 12 ).valid );

   Script noInfo;
   noInfo.atomicServer();
   noInfo.rows[ "get_analyte_revision" ] = { { "OK", 77 } };
   EXPECT_FALSE( US_AnalyteSave::readBase( &noInfo.db, 12 ).valid );
}

TEST( AnalyteSaveReport, LegacyCodesKeepTheirMessage )
{
   const US_AnalyteSave::Report ok = US_AnalyteSave::reportForLegacyCode( IUS_DB2::OK, "inserted into", "" );
   EXPECT_TRUE( ok.stored );
   EXPECT_TRUE( ok.text.isEmpty() );

   const US_AnalyteSave::Report bad = US_AnalyteSave::reportForLegacyCode( IUS_DB2::DBERROR, "Could not update the DB", "boom" );
   EXPECT_FALSE( bad.stored );
   EXPECT_EQ( "Analyte Save Error", bad.title.toStdString() );
   EXPECT_TRUE( bad.text.contains( "The analyte save did not finish" ) );
   EXPECT_TRUE( bad.text.contains( QString( "(Return Code = %1 ) " ).arg( IUS_DB2::DBERROR ) ) );
   EXPECT_TRUE( bad.text.contains( "Could not update the DB" ) );
   EXPECT_TRUE( bad.text.contains( "boom" ) );
}

TEST( AnalyteSaveReport, NewOutcomesGetAClearMessage )
{
   const auto report = []( const QString& outcome )
   {
      US_AnalyteSave::SaveResult r;
      r.outcome = outcome;
      r.detail  = "detail";
      return US_AnalyteSave::reportForResult( r );
   };

   EXPECT_TRUE( report( "STALE_REVISION" ).text.contains( "changed since" ) );
   EXPECT_TRUE( report( "STALE_REVISION" ).text.contains( "select it again" ) );
   EXPECT_TRUE( report( "DUPLICATE_GUID" ).text.contains( "already exists" ) );
   EXPECT_TRUE( report( "NOT_FOUND" ).text.contains( "no longer exists" ) );
   EXPECT_TRUE( report( "NOT_PERMITTED" ).text.contains( "not permitted" ) );
   EXPECT_TRUE( report( "KEY_CONFLICT" ).text.contains( "another" ) );
   EXPECT_TRUE( report( "INCOMPATIBLE_CONTRACT" ).text.contains( "does not support" ) );
   EXPECT_TRUE( report( "INVALID_PAYLOAD" ).text.contains( "detail" ) );
   EXPECT_TRUE( report( "WRITE_FAILED" ).text.contains( "Error saving the analyte" ) );
   EXPECT_TRUE( report( "DB_ERROR" ).text.contains( "detail" ) );
   for ( const char* outcome : { "STALE_REVISION", "NOT_PERMITTED", "WRITE_FAILED", "DUPLICATE_GUID" } )
   {
      EXPECT_FALSE( report( outcome ).stored );
      EXPECT_EQ( "Analyte Save Error", report( outcome ).title.toStdString() );
   }
   EXPECT_TRUE( report( "SAVED" ).stored );
   EXPECT_TRUE( report( "SAVED" ).text.isEmpty() );
   EXPECT_TRUE( report( "REPLAYED" ).stored );
   EXPECT_TRUE( report( "UNCHANGED" ).stored );
}

TEST_F( AnalyteSaveDesktop, AServerWithoutTheProceduresKeepsTheLegacyPath )
{
   Script s;
   s.failing << "analyte_save_capabilities" << "get_analyteID";

   US_Analyte                   analyte = protein();
   const US_AnalyteSave::Report r       = US_AnalyteSave::saveForDesktop( &s.db, analyte, nullptr, nullptr );

   EXPECT_TRUE( s.called( "get_analyteID" ) );
   EXPECT_FALSE( s.called( "save_analyte" ) );
   EXPECT_FALSE( r.stored );
   EXPECT_FALSE( r.text.isEmpty() );
}

TEST_F( AnalyteSaveDesktop, ANewAnalyteIsCreatedForTheSettingsInvestigatorAndKeepsItsLocalCopy )
{
   Script s;
   s.atomicServer();
   s.rows[ "save_analyte" ] = { { "SAVED", 31, kGuid, 4 } };

   US_Analyte                   analyte = protein();
   analyte.new_or_changed_spectrum      = true;
   const US_AnalyteSave::Report r       = US_AnalyteSave::saveForDesktop( &s.db, analyte, nullptr, nullptr, "bbbbbbbb-1111-2222-3333-444444444444" );

   EXPECT_TRUE( r.stored );
   EXPECT_TRUE( r.text.isEmpty() );
   EXPECT_EQ( "31", analyte.analyteID.toStdString() );
   EXPECT_FALSE( analyte.new_or_changed_spectrum );
   const QStringList call = s.call( "save_analyte" );
   ASSERT_EQ( 5, call.size() );
   EXPECT_EQ( "bbbbbbbb-1111-2222-3333-444444444444", call[ 2 ].toStdString() );
   EXPECT_TRUE( IUS_DB2::isNullArgument( call[ 3 ] ) );
   const QJsonObject payload = payloadOf( call );
   EXPECT_EQ( "create", payload[ "intent" ].toString().toStdString() );
   EXPECT_EQ( 23, payload[ "owner_id" ].toInt() );
   EXPECT_TRUE( hasDiskCopy() );
   EXPECT_FALSE( s.called( "new_analyte" ) );
}

TEST_F( AnalyteSaveDesktop, AnEditSendsTheLoadedRevisionAndOnlyWhatChanged )
{
   Script s;
   s.atomicServer();
   s.rows[ "save_analyte" ] = { { "SAVED", 12, kGuid, 78 } };

   US_Analyte original  = protein();
   original.analyteID   = "12";
   US_Analyte analyte   = original;
   analyte.description  = "Changed";
   US_AnalyteSave::Base base = this->base( 77 );

   const US_AnalyteSave::Report r = US_AnalyteSave::saveForDesktop( &s.db, analyte, &original, &base );

   EXPECT_TRUE( r.stored );
   const QStringList call = s.call( "save_analyte" );
   EXPECT_EQ( "77", call[ 3 ].toStdString() );
   const QJsonObject payload = payloadOf( call );
   EXPECT_EQ( "edit", payload[ "intent" ].toString().toStdString() );
   EXPECT_EQ( 5, payload[ "owner_id" ].toInt() );
   EXPECT_EQ( QStringList( { "description" } ), payload[ "fields" ].toObject().keys() );
   EXPECT_EQ( 78u, base.revision );
   EXPECT_TRUE( hasDiskCopy() );
}

TEST_F( AnalyteSaveDesktop, AStaleEditIsRefusedWithAClearMessageAndWritesNothingElse )
{
   Script s;
   s.atomicServer();
   s.rows[ "save_analyte" ] = { { "STALE_REVISION", QVariant(), QVariant(), QVariant() } };

   US_Analyte original = protein();
   US_Analyte analyte  = original;
   analyte.description = "Changed";
   US_AnalyteSave::Base base = this->base( 77 );

   const US_AnalyteSave::Report r = US_AnalyteSave::saveForDesktop( &s.db, analyte, &original, &base );

   EXPECT_FALSE( r.stored );
   EXPECT_TRUE( r.text.contains( "changed since" ) );
   EXPECT_EQ( 77u, base.revision );
   EXPECT_FALSE( hasDiskCopy() );
}

TEST_F( AnalyteSaveDesktop, AnEditWithoutABaseReadsItAndRefusesWhenItCannot )
{
   Script s;
   s.atomicServer();
   s.rows[ "get_analyte_info" ]     = { { kGuid, "Protein", "ACD", "0.7", "desc", "", "100", "0", 5 } };
   s.rows[ "get_analyte_revision" ] = { { "OK", 77 } };
   s.rows[ "save_analyte" ]         = { { "SAVED", 12, kGuid, 78 } };

   US_Analyte original  = protein();
   original.analyteID   = "12";
   US_Analyte analyte   = original;
   analyte.description  = "Changed";
   US_AnalyteSave::Base none;

   EXPECT_TRUE( US_AnalyteSave::saveForDesktop( &s.db, analyte, &original, &none ).stored );
   EXPECT_EQ( "77", s.call( "save_analyte" )[ 3 ].toStdString() );
   EXPECT_EQ( 5, payloadOf( s.call( "save_analyte" ) )[ "owner_id" ].toInt() );

   Script broken;
   broken.atomicServer();
   broken.failing << "get_analyte_info";
   US_AnalyteSave::Base again;
   const US_AnalyteSave::Report r = US_AnalyteSave::saveForDesktop( &broken.db, analyte, &original, &again );
   EXPECT_FALSE( r.stored );
   EXPECT_FALSE( broken.called( "save_analyte" ) );
   EXPECT_FALSE( r.text.isEmpty() );
}

TEST_F( AnalyteSaveDesktop, AnEditThatChangesNothingIsNotSentButStillWritesTheLocalCopy )
{
   Script s;
   s.atomicServer();

   US_Analyte original = protein();
   original.analyteID  = "12";
   US_Analyte analyte  = original;
   US_AnalyteSave::Base base = this->base( 77 );

   const US_AnalyteSave::Report r = US_AnalyteSave::saveForDesktop( &s.db, analyte, &original, &base );

   EXPECT_TRUE( r.stored );
   EXPECT_FALSE( s.called( "save_analyte" ) );
   EXPECT_EQ( 77u, base.revision );
   EXPECT_TRUE( hasDiskCopy() );
}

TEST_F( AnalyteSaveDesktop, ARefusalLeavesTheAnalyteIdAndMakesNoLocalCopy )
{
   Script s;
   s.atomicServer();
   s.rows[ "save_analyte" ] = { { "NOT_PERMITTED", QVariant(), QVariant(), QVariant() } };

   US_Analyte analyte = protein();
   analyte.analyteID  = "";
   const US_AnalyteSave::Report r = US_AnalyteSave::saveForDesktop( &s.db, analyte, nullptr, nullptr );

   EXPECT_FALSE( r.stored );
   EXPECT_TRUE( r.text.contains( "not permitted" ) );
   EXPECT_TRUE( analyte.analyteID.isEmpty() );
   EXPECT_FALSE( hasDiskCopy() );
}

TEST_F( AnalyteSaveDesktop, AnAnalyteWithoutAGuidIsNotSent )
{
   Script s;
   s.atomicServer();

   US_Analyte analyte = protein();
   analyte.analyteGUID.clear();
   const US_AnalyteSave::Report r = US_AnalyteSave::saveForDesktop( &s.db, analyte, nullptr, nullptr );

   EXPECT_FALSE( r.stored );
   EXPECT_FALSE( s.called( "save_analyte" ) );
   EXPECT_TRUE( r.text.contains( "GUID" ) );
}
