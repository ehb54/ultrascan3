//! \file test_us_data_delete.cpp
// The desktop data deletes: the atomic or legacy choice, the arguments sent and the messages.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "support/scripted_db.h"
#include "us_data_delete.h"

using ::testing::_;
using ::testing::Matcher;
using ::testing::NiceMock;
using ::testing::Return;

namespace
{
using scripted_db::anyArgs;
using scripted_db::Rows;

struct Script : scripted_db::Script
{
      Script()
      {
         ON_CALL( db, lastError() ).WillByDefault( Return( QString( "server text" ) ) );
      }

      void atomicServer()
      {
         rows["data_delete_capabilities"] = { { "OK", "atomic_deletes", 1 },
                                              { "OK", "delete_rawData_record", 1 },
                                              { "OK", "delete_editedData_checked", 1 } };
      }
};

US_DataDelete::Capabilities all()
{
   US_DataDelete::Capabilities c;
   c.atomicDeletes = c.rawRecord = c.editChecked = true;
   return c;
}
} // namespace

TEST( DataDeleteCapabilities, EachFlagFollowsItsOperationFromItsCapabilityProcedure )
{
   const US_DataDelete::Capabilities partial = US_DataDelete::capabilitiesFrom( true, "OK", { { "atomic_deletes", 1 } } );
   EXPECT_TRUE( partial.atomicDeletes );
   EXPECT_FALSE( partial.rawRecord );
   EXPECT_FALSE( partial.editChecked );
   EXPECT_FALSE( US_DataDelete::capabilitiesFrom( false, "OK", { { "atomic_deletes", 1 } } ).atomicDeletes );

   Script atomic;
   atomic.atomicServer();
   const US_DataDelete::Capabilities c = US_DataDelete::readCapabilities( &atomic.db );
   EXPECT_TRUE( c.atomicDeletes && c.rawRecord && c.editChecked );
   EXPECT_TRUE( atomic.called( "data_delete_capabilities" ) );

   Script none;
   EXPECT_FALSE( US_DataDelete::readCapabilities( &none.db ).atomicDeletes );
}

TEST( DataDeleteRaw, AnAtomicServerGetsOnlyTheRecordAndAnOldOneTheWholeRun )
{
   Script                      atomic;
   const US_DataDelete::Report one = US_DataDelete::deleteRawRecord( &atomic.db, 41, 7, all() );
   EXPECT_TRUE( one.deleted );
   const QStringList sent = atomic.call( "delete_rawData_record" );
   ASSERT_EQ( 3, sent.size() );
   EXPECT_EQ( "41", sent.value( 1 ).toStdString() );
   EXPECT_TRUE( IUS_DB2::isNullArgument( sent.value( 2 ) ) );
   EXPECT_FALSE( atomic.called( "delete_rawData" ) );
   EXPECT_FALSE( US_DataDelete::rawDeleteRemovesWholeRun( all() ) );

   Script                      legacy;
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

   const US_DataDelete::Report inUse =
      US_DataDelete::reportForStatus( US_DataDelete::DataInUse, "required by GMP", all(), "raw data" );
   EXPECT_FALSE( inUse.deleted );
   EXPECT_TRUE( inUse.text.contains( "required by GMP" ) );
   EXPECT_TRUE( inUse.text.contains( "Nothing was deleted" ) );

   const US_DataDelete::Report stale = US_DataDelete::reportForStatus( US_DataDelete::StaleRevision, QString(), all(), "raw data" );
   EXPECT_TRUE( stale.text.contains( "changed since it was read" ) );

   EXPECT_TRUE( US_DataDelete::reportForStatus( IUS_DB2::CALIB_IN_USE, QString(), all(), "experiment" )
                   .text.contains( "rotor calibration" ) );
   EXPECT_TRUE(
      US_DataDelete::reportForStatus( IUS_DB2::NO_RAWDATA, QString(), all(), "raw data" ).text.contains( "no longer exists" ) );
   EXPECT_TRUE(
      US_DataDelete::reportForStatus( IUS_DB2::NOTPERMITTED, QString(), all(), "raw data" ).text.contains( "not permitted" ) );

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
   s.statuses["delete_rawData_record"]     = US_DataDelete::DataInUse;
   s.statuses["delete_editedData_checked"] = US_DataDelete::StaleRevision;
   EXPECT_FALSE( US_DataDelete::deleteRawRecord( &s.db, 1, 2, all() ).deleted );
   EXPECT_FALSE( US_DataDelete::deleteEdit( &s.db, 3, all() ).deleted );
   EXPECT_EQ( US_DataDelete::DataInUse, US_DataDelete::deleteRawRecord( &s.db, 1, 2, all() ).status );
   EXPECT_EQ( US_DataDelete::StaleRevision, US_DataDelete::deleteEdit( &s.db, 3, all() ).status );
}

namespace
{
// A script whose experiment_delete_impact answers a status row and the counts
void answerImpact( Script& s, int status, const QStringList& first, const QList<QStringList>& more )
{
   ON_CALL( s.db, statusQueryRows( anyArgs(), _, _ ) )
      .WillByDefault(
         [&s, status, first, more]( const QStringList& a, QStringList& firstRow, QList<QStringList>& rows )
         {
            s.sent << a;
            firstRow = first;
            rows     = more;
            return status;
         } );
}
} // namespace

TEST( DataDeletePreview, ARunIsPreviewedOnlyWhenTheServerOffersTheCapability )
{
   Script none;
   answerImpact( none, IUS_DB2::OK, { "0", "0" }, { { "editedData", "3" } } );
   const US_DataDelete::Report old = US_DataDelete::previewRawDelete( &none.db, 9 );
   EXPECT_EQ( 0, old.status );
   EXPECT_TRUE( old.text.isEmpty() );
   EXPECT_FALSE( none.called( "experiment_delete_impact" ) );

   Script failing;
   failing.failing << "delete_impact_capabilities";
   answerImpact( failing, IUS_DB2::OK, { "0", "0" }, { { "editedData", "3" } } );
   EXPECT_EQ( 0, US_DataDelete::previewRawDelete( &failing.db, 9 ).status );
   EXPECT_FALSE( failing.called( "experiment_delete_impact" ) );

   Script s;
   s.rows["delete_impact_capabilities"] = { { "OK", "delete_impact", 1 } };
   answerImpact( s, IUS_DB2::OK, { "0", "0" }, { { "editedData", "3" }, { "model", "0" } } );
   const US_DataDelete::Report rep = US_DataDelete::previewRawDelete( &s.db, 9 );
   EXPECT_EQ( 0, rep.status );
   EXPECT_TRUE( rep.text.contains( "3 edited data" ) );
   EXPECT_EQ( QStringList( { "experiment_delete_impact", "9" } ), s.call( "experiment_delete_impact" ) );

   Script v2;
   v2.rows["delete_impact_capabilities"] = { { "OK", "delete_impact", 2 } };
   EXPECT_FALSE( US_DataDelete::offersPreview( &v2.db ) );
}

TEST( DataDeletePreview, ARefusalAndABoundRunCarryTheirTextInTheReport )
{
   Script refused;
   refused.rows["delete_impact_capabilities"] = { { "OK", "delete_impact", 1 } };
   answerImpact( refused, IUS_DB2::NOTPERMITTED, {}, {} );
   const US_DataDelete::Report no = US_DataDelete::previewRawDelete( &refused.db, 9 );
   EXPECT_EQ( static_cast<int>( IUS_DB2::NOTPERMITTED ), no.status );
   EXPECT_TRUE( no.text.contains( "permission" ) );
   EXPECT_TRUE( no.text.contains( "server text" ) );

   Script other;
   other.rows["delete_impact_capabilities"] = { { "OK", "delete_impact", 1 } };
   answerImpact( other, IUS_DB2::DBERROR, {}, {} );
   const US_DataDelete::Report bad = US_DataDelete::previewRawDelete( &other.db, 9 );
   EXPECT_EQ( static_cast<int>( IUS_DB2::DBERROR ), bad.status );
   EXPECT_TRUE( bad.text.contains( "could not perform" ) );

   Script bound;
   bound.rows["delete_impact_capabilities"] = { { "OK", "delete_impact", 1 } };
   answerImpact( bound, IUS_DB2::OK, { "0", "1" }, { { "rawData", "1" } } );
   const US_DataDelete::Report b = US_DataDelete::previewRawDelete( &bound.db, 9 );
   EXPECT_EQ( static_cast<int>( IUS_DB2::NOTPERMITTED ), b.status );
   EXPECT_TRUE( b.text.contains( "bound" ) );
}

TEST( DataDeleteReport, ARefusedDeleteShowsTheServersExplanation )
{
   const US_DataDelete::Report rep =
      US_DataDelete::reportForStatus( IUS_DB2::NOTPERMITTED, "bound to an accepted run", all(), "raw data" );
   EXPECT_TRUE( rep.text.contains( "not permitted" ) );
   EXPECT_TRUE( rep.text.contains( "bound to an accepted run" ) );
}
