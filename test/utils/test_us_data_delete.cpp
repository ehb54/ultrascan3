//! \file test_us_data_delete.cpp
// The desktop data deletes: the atomic or legacy choice, the arguments sent and the messages.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_data_delete.h"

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
      QSet<QString>         failing;
      QMap<QString, int>    status;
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
         ON_CALL( db, statusQuery( anyArgs() ) ).WillByDefault( [this]( const QStringList& a )
         {
            sent << a;
            return status.value( a.value( 0 ), static_cast<int>( IUS_DB2::OK ) );
         } );
         ON_CALL( db, lastErrno() ).WillByDefault( [this]()
         {
            return failing.contains( current ) ? static_cast<int>( IUS_DB2::DBERROR ) : static_cast<int>( IUS_DB2::OK );
         } );
         ON_CALL( db, lastError() ).WillByDefault( Return( QString( "server text" ) ) );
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
         rows[ "data_delete_capabilities" ] = { { "OK", "atomic_deletes", 1 }, { "OK", "delete_rawData_record", 1 },
                                                { "OK", "delete_editedData_checked", 1 } };
      }

   private:
      QString current;
      int     pos{ -1 };
};

US_DataDelete::Capabilities all()
{
   US_DataDelete::Capabilities c;
   c.atomicDeletes = c.rawRecord = c.editChecked = true;
   return c;
}
} // namespace

TEST( DataDeleteCapabilities, OnlyAnOkAnswerAtThisVersionCounts )
{
   const QList<US_DataDelete::Operation> good = { { "atomic_deletes", 1 }, { "delete_rawData_record", 1 }, { "delete_editedData_checked", 1 } };

   const US_DataDelete::Capabilities c = US_DataDelete::capabilitiesFrom( true, "OK", good );
   EXPECT_TRUE( c.atomicDeletes );
   EXPECT_TRUE( c.rawRecord );
   EXPECT_TRUE( c.editChecked );

   for ( const US_DataDelete::Capabilities& none : { US_DataDelete::capabilitiesFrom( false, "OK", good ),
                                                     US_DataDelete::capabilitiesFrom( true, "NOT_PERMITTED", good ),
                                                     US_DataDelete::capabilitiesFrom( true, "OK", { { "delete_rawData_record", 2 } } ) } )
   {
      EXPECT_FALSE( none.atomicDeletes );
      EXPECT_FALSE( none.rawRecord );
      EXPECT_FALSE( none.editChecked );
   }

   const US_DataDelete::Capabilities partial = US_DataDelete::capabilitiesFrom( true, "OK", { { "atomic_deletes", 1 } } );
   EXPECT_TRUE( partial.atomicDeletes );
   EXPECT_FALSE( partial.rawRecord );
}

TEST( DataDeleteCapabilities, AMissingProcedureOrADeniedCallOffersNothing )
{
   Script absent;
   absent.failing << "data_delete_capabilities";
   EXPECT_FALSE( US_DataDelete::readCapabilities( &absent.db ).atomicDeletes );
   EXPECT_TRUE( absent.called( "data_delete_capabilities" ) );

   Script denied;
   denied.rows[ "data_delete_capabilities" ] = { { "NOT_PERMITTED", QVariant(), QVariant() } };
   EXPECT_FALSE( US_DataDelete::readCapabilities( &denied.db ).rawRecord );

   Script atomic;
   atomic.atomicServer();
   const US_DataDelete::Capabilities c = US_DataDelete::readCapabilities( &atomic.db );
   EXPECT_TRUE( c.atomicDeletes && c.rawRecord && c.editChecked );
}

TEST( DataDeleteRaw, AnAtomicServerGetsOnlyTheRecordAndAnOldOneTheWholeRun )
{
   Script atomic;
   const US_DataDelete::Report one = US_DataDelete::deleteRawRecord( &atomic.db, 41, 7, all() );
   EXPECT_TRUE( one.deleted );
   const QStringList sent = atomic.call( "delete_rawData_record" );
   ASSERT_EQ( 3, sent.size() );
   EXPECT_EQ( "41", sent.value( 1 ).toStdString() );
   EXPECT_TRUE( IUS_DB2::isNullArgument( sent.value( 2 ) ) );
   EXPECT_FALSE( atomic.called( "delete_rawData" ) );
   EXPECT_FALSE( US_DataDelete::rawDeleteRemovesWholeRun( all() ) );

   Script legacy;
   const US_DataDelete::Report run = US_DataDelete::deleteRawRecord( &legacy.db, 41, 7, US_DataDelete::Capabilities() );
   EXPECT_TRUE( run.deleted );
   EXPECT_EQ( "7", legacy.call( "delete_rawData" ).value( 1 ).toStdString() );
   EXPECT_FALSE( legacy.called( "delete_rawData_record" ) );
   EXPECT_TRUE( US_DataDelete::rawDeleteRemovesWholeRun( US_DataDelete::Capabilities() ) );
}

TEST( DataDeleteEdit, TheCheckedEntryIsUsedWhereTheServerHasIt )
{
   Script atomic;
   EXPECT_TRUE( US_DataDelete::deleteEdit( &atomic.db, 12, all() ).deleted );
   const QStringList sent = atomic.call( "delete_editedData_checked" );
   ASSERT_EQ( 3, sent.size() );
   EXPECT_EQ( "12", sent.value( 1 ).toStdString() );
   EXPECT_TRUE( IUS_DB2::isNullArgument( sent.value( 2 ) ) );

   Script legacy;
   EXPECT_TRUE( US_DataDelete::deleteEdit( &legacy.db, 12, US_DataDelete::Capabilities() ).deleted );
   EXPECT_EQ( 2, legacy.call( "delete_editedData" ).size() );
   EXPECT_FALSE( legacy.called( "delete_editedData_checked" ) );
}

TEST( DataDeleteReport, EachRefusalSaysWhatHappenedAndThatNothingWasDeleted )
{
   const US_DataDelete::Capabilities legacy;

   EXPECT_TRUE( US_DataDelete::reportForStatus( IUS_DB2::OK, QString(), legacy, "raw data" ).text.isEmpty() );

   const US_DataDelete::Report inUse = US_DataDelete::reportForStatus( US_DataDelete::DataInUse, "required by GMP", all(), "raw data" );
   EXPECT_FALSE( inUse.deleted );
   EXPECT_TRUE( inUse.text.contains( "required by GMP" ) );
   EXPECT_TRUE( inUse.text.contains( "Nothing was deleted" ) );

   const US_DataDelete::Report stale = US_DataDelete::reportForStatus( US_DataDelete::StaleRevision, QString(), all(), "raw data" );
   EXPECT_TRUE( stale.text.contains( "changed since it was read" ) );

   EXPECT_TRUE( US_DataDelete::reportForStatus( IUS_DB2::CALIB_IN_USE, QString(), all(), "experiment" ).text.contains( "rotor calibration" ) );
   EXPECT_TRUE( US_DataDelete::reportForStatus( IUS_DB2::NO_RAWDATA, QString(), all(), "raw data" ).text.contains( "no longer exists" ) );
   EXPECT_TRUE( US_DataDelete::reportForStatus( IUS_DB2::NOTPERMITTED, QString(), all(), "raw data" ).text.contains( "not permitted" ) );

   // A database error: an atomic server undid the delete, an old one may have left part of it
   const US_DataDelete::Report undone = US_DataDelete::reportForStatus( IUS_DB2::DBERROR, "lock wait", all(), "experiment" );
   EXPECT_TRUE( undone.text.contains( "nothing was deleted" ) );
   EXPECT_TRUE( undone.text.contains( "lock wait" ) );
   const US_DataDelete::Report partial = US_DataDelete::reportForStatus( IUS_DB2::DBERROR, "lock wait", legacy, "experiment" );
   EXPECT_TRUE( partial.text.contains( "only partly done" ) );
   EXPECT_FALSE( partial.text.contains( "nothing was deleted" ) );
}

TEST( DataDeleteReport, AFailedLegacyCallIsWordedFromTheServersCapabilities )
{
   Script atomic;
   atomic.atomicServer();
   const US_DataDelete::Report rep = US_DataDelete::reportForFailedCall( &atomic.db, IUS_DB2::DBERROR, "experiment" );
   EXPECT_TRUE( rep.text.contains( "server text" ) );
   EXPECT_TRUE( rep.text.contains( "nothing was deleted" ) );

   Script old;
   old.failing << "data_delete_capabilities";
   const US_DataDelete::Report oldRep = US_DataDelete::reportForFailedCall( &old.db, IUS_DB2::DBERROR, "experiment" );
   EXPECT_TRUE( oldRep.text.contains( "only partly done" ) );
}

TEST( DataDeleteRefusal, AServerRefusalIsShownNotSwallowed )
{
   Script s;
   s.status[ "delete_rawData_record" ]       = US_DataDelete::DataInUse;
   s.status[ "delete_editedData_checked" ]   = US_DataDelete::StaleRevision;
   EXPECT_FALSE( US_DataDelete::deleteRawRecord( &s.db, 1, 2, all() ).deleted );
   EXPECT_FALSE( US_DataDelete::deleteEdit( &s.db, 3, all() ).deleted );
   EXPECT_EQ( US_DataDelete::DataInUse, US_DataDelete::deleteRawRecord( &s.db, 1, 2, all() ).status );
   EXPECT_EQ( US_DataDelete::StaleRevision, US_DataDelete::deleteEdit( &s.db, 3, all() ).status );
}
