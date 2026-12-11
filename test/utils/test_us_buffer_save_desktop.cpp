//! \file test_us_buffer_save_desktop.cpp
// The desktop buffer save: the atomic or legacy choice, the messages and the steps around the save.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_buffer_calc.h"
#include "us_buffer_save.h"
#include "us_settings.h"

#include <QDir>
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
         rows[ "buffer_save_capabilities" ] = { { "OK", "save_buffer", 1 }, { "OK", "save_buffer_in_import", 1 } };
      }

   private:
      QString current;
      int     pos{ -1 };
};

US_BufferComponent comp( const QString& id )
{
   US_BufferComponent c;
   c.componentID     = id;
   c.name            = "component " + id;
   c.unit            = "mM";
   c.range           = "0-1000 mM";
   c.dens_coeff[ 1 ] = 0.002 * id.toInt();
   c.visc_coeff[ 1 ] = 0.001 * id.toInt();
   return c;
}

US_Buffer recipe()
{
   US_Buffer b;
   b.GUID            = kGuid;
   b.description     = "Tris and salt";
   b.compressibility = 4.5e-6;
   b.pH              = 7.4;
   b.manual          = false;
   for ( const QString& id : { "1", "2" } )
   {
      b.component << comp( id );
      b.componentIDs << id;
      b.concentration << 20.0 / id.toInt();
   }
   b.density   = US_BufferCalc::density( b.component, b.concentration );
   b.viscosity = US_BufferCalc::viscosity( b.component, b.concentration );
   return b;
}

QJsonObject payloadOf( const QStringList& call )
{
   return QJsonDocument::fromJson( call.value( 4 ).toUtf8() ).object();
}

class BufferSaveDesktop : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         US_Settings::set_us_inv_ID( 23 );
      }

      static QString diskCopy()
      {
         bool          newFile = true;
         const QString name    = US_Buffer::get_filename( US_Settings::dataDir() + "/buffers", kGuid, newFile );
         return newFile ? QString() : name;
      }
};
} // namespace

TEST( BufferSaveMode, OnlyAnOkAnswerWithSaveBufferAtThisVersionIsAtomic )
{
   const QList<US_BufferSave::Operation> good = { { "save_buffer", 1 }, { "save_buffer_in_import", 1 } };

   EXPECT_EQ( US_BufferSave::Atomic, US_BufferSave::modeFromCapabilities( true, "OK", good ) );
   EXPECT_EQ( US_BufferSave::Legacy, US_BufferSave::modeFromCapabilities( false, "OK", good ) );
   EXPECT_EQ( US_BufferSave::Legacy, US_BufferSave::modeFromCapabilities( true, "NOT_PERMITTED", good ) );
   EXPECT_EQ( US_BufferSave::Legacy, US_BufferSave::modeFromCapabilities( true, "OK", {} ) );
   EXPECT_EQ( US_BufferSave::Legacy, US_BufferSave::modeFromCapabilities( true, "OK", { { "save_buffer", 2 } } ) );
   EXPECT_EQ( US_BufferSave::Legacy, US_BufferSave::modeFromCapabilities( true, "OK", { { "save_buffer_in_import", 1 } } ) );
   EXPECT_EQ( US_BufferSave::Atomic, US_BufferSave::modeFromCapabilities( true, "OK", { { "save_buffer", 2 }, { "save_buffer", 1 } } ) );
}

TEST( BufferSaveMode, AMissingProcedureOrADeniedCallIsLegacy )
{
   Script absent;
   absent.failing << "buffer_save_capabilities";
   EXPECT_EQ( US_BufferSave::Legacy, US_BufferSave::chooseMode( &absent.db ) );
   EXPECT_TRUE( absent.called( "buffer_save_capabilities" ) );

   Script denied;
   denied.rows[ "buffer_save_capabilities" ] = { { "NOT_PERMITTED", QVariant(), QVariant() } };
   EXPECT_EQ( US_BufferSave::Legacy, US_BufferSave::chooseMode( &denied.db ) );

   Script none;
   EXPECT_EQ( US_BufferSave::Legacy, US_BufferSave::chooseMode( &none.db ) );

   Script atomic;
   atomic.atomicServer();
   EXPECT_EQ( US_BufferSave::Atomic, US_BufferSave::chooseMode( &atomic.db ) );
}

TEST( BufferSaveBase, IsReadOnlyFromAnAtomicServer )
{
   Script legacy;
   EXPECT_FALSE( US_BufferSave::readBase( &legacy.db, 12 ).valid );
   EXPECT_FALSE( legacy.called( "get_buffer_revision" ) );

   Script atomic;
   atomic.atomicServer();
   atomic.rows[ "get_buffer_info" ]     = { { "guid", "desc", "1", "7.4", "1", "1", "0", 5, 0 } };
   atomic.rows[ "get_buffer_revision" ] = { { "OK", 77 } };
   const US_BufferSave::Base base       = US_BufferSave::readBase( &atomic.db, 12 );
   EXPECT_TRUE( base.valid );
   EXPECT_EQ( 5, base.ownerID );
   EXPECT_FALSE( base.isPrivate );
   EXPECT_EQ( 77u, base.revision );

   Script gone;
   gone.atomicServer();
   gone.rows[ "get_buffer_info" ]     = { { "guid", "desc", "1", "7.4", "1", "1", "0", 5, 1 } };
   gone.rows[ "get_buffer_revision" ] = { { "NOT_FOUND", QVariant() } };
   EXPECT_FALSE( US_BufferSave::readBase( &gone.db, 12 ).valid );
}

TEST( BufferSaveReport, LegacyCodesKeepTheirMessages )
{
   const US_BufferSave::Report copy = US_BufferSave::reportForLegacyCode( -6, "file" );
   EXPECT_TRUE( copy.stored );
   EXPECT_TRUE( copy.warning );
   EXPECT_EQ( "Local Buffer Copy Error", copy.title.toStdString() );

   const US_BufferSave::Report ok = US_BufferSave::reportForLegacyCode( 12, QString() );
   EXPECT_TRUE( ok.stored );
   EXPECT_TRUE( ok.text.isEmpty() );

   const US_BufferSave::Report commit = US_BufferSave::reportForLegacyCode( -8, "boom" );
   EXPECT_FALSE( commit.stored );
   EXPECT_FALSE( commit.warning );
   EXPECT_EQ( "DB Buffer Write Error", commit.title.toStdString() );
   EXPECT_TRUE( commit.text.contains( "rolled back" ) );
   EXPECT_TRUE( commit.text.contains( "-8" ) );
   EXPECT_TRUE( commit.text.contains( "boom" ) );
   EXPECT_TRUE( US_BufferSave::reportForLegacyCode( -10, QString() ).text.contains( "may be stored" ) );
   EXPECT_TRUE( US_BufferSave::reportForLegacyCode( -1, QString() ).text.contains( "Error saving the buffer" ) );
}

TEST( BufferSaveReport, NewOutcomesGetAClearMessage )
{
   const auto report = []( US_BufferSave::Status status )
   {
      US_BufferSave::Result r;
      r.status = status;
      r.error  = "detail";
      return US_BufferSave::reportForResult( r );
   };

   EXPECT_TRUE( report( US_BufferSave::StaleRevision ).text.contains( "changed since" ) );
   EXPECT_TRUE( report( US_BufferSave::StaleRevision ).text.contains( "select it again" ) );
   EXPECT_TRUE( report( US_BufferSave::DuplicateGuid ).text.contains( "already exists" ) );
   EXPECT_TRUE( report( US_BufferSave::NotFound ).text.contains( "no longer exists" ) );
   EXPECT_TRUE( report( US_BufferSave::NotPermitted ).text.contains( "not permitted" ) );
   EXPECT_TRUE( report( US_BufferSave::ComponentNotFound ).text.contains( "component" ) );
   EXPECT_TRUE( report( US_BufferSave::KeyConflict ).text.contains( "another" ) );
   EXPECT_TRUE( report( US_BufferSave::InvalidRequest ).text.contains( "detail" ) );
   EXPECT_TRUE( report( US_BufferSave::DbFailed ).text.contains( "detail" ) );
   for ( const auto status : { US_BufferSave::StaleRevision, US_BufferSave::NotPermitted, US_BufferSave::DbFailed } )
   {
      EXPECT_FALSE( report( status ).stored );
      EXPECT_FALSE( report( status ).warning );
   }
   EXPECT_TRUE( report( US_BufferSave::Replayed ).stored );
   EXPECT_TRUE( report( US_BufferSave::Replayed ).text.isEmpty() );
   EXPECT_TRUE( report( US_BufferSave::Saved ).text.isEmpty() );
   EXPECT_TRUE( report( US_BufferSave::Unchanged ).stored );
}

TEST_F( BufferSaveDesktop, AServerWithoutTheProceduresKeepsTheLegacyPath )
{
   Script s;
   s.failing << "buffer_save_capabilities" << "get_bufferID";

   US_Buffer                  buffer = recipe();
   const US_BufferSave::Report r      = US_BufferSave::saveForDesktop( &s.db, buffer, nullptr, nullptr );

   EXPECT_TRUE( s.called( "get_bufferID" ) );
   EXPECT_FALSE( s.called( "save_buffer" ) );
   EXPECT_FALSE( r.stored );
   EXPECT_TRUE( r.text.contains( "-9" ) );
}

TEST_F( BufferSaveDesktop, ANewBufferIsCreatedPrivateForTheSettingsInvestigator )
{
   Script s;
   s.atomicServer();
   s.rows[ "save_buffer" ] = { { "SAVED", 31, kGuid, 4 } };

   US_Buffer                  buffer = recipe();
   const US_BufferSave::Report r      = US_BufferSave::saveForDesktop( &s.db, buffer, nullptr, nullptr, "bbbbbbbb-1111-2222-3333-444444444444" );

   EXPECT_TRUE( r.stored );
   EXPECT_TRUE( r.text.isEmpty() );
   EXPECT_EQ( "31", buffer.bufferID.toStdString() );
   const QStringList call = s.call( "save_buffer" );
   ASSERT_EQ( 5, call.size() );
   EXPECT_EQ( "bbbbbbbb-1111-2222-3333-444444444444", call[ 2 ].toStdString() );
   EXPECT_TRUE( IUS_DB2::isNullArgument( call[ 3 ] ) );
   const QJsonObject payload = payloadOf( call );
   EXPECT_EQ( "create", payload[ "intent" ].toString().toStdString() );
   EXPECT_EQ( 23, payload[ "owner_id" ].toInt() );
   EXPECT_EQ( 1, payload[ "fields" ].toObject()[ "private" ].toInt() );
   EXPECT_FALSE( diskCopy().isEmpty() );
}

TEST_F( BufferSaveDesktop, TheManualMarkerIsLeftOffTheDescriptionAsBefore )
{
   Script s;
   s.atomicServer();
   s.rows[ "save_buffer" ] = { { "SAVED", 31, kGuid, 4 } };

   US_Buffer buffer    = recipe();
   buffer.description  = "Tris and salt  [M]";
   US_BufferSave::saveForDesktop( &s.db, buffer, nullptr, nullptr );

   EXPECT_EQ( "Tris and salt", payloadOf( s.call( "save_buffer" ) )[ "fields" ].toObject()[ "description" ].toString().toStdString() );
   EXPECT_EQ( "Tris and salt  [M]", buffer.description.toStdString() );
}

TEST_F( BufferSaveDesktop, AnEditSendsTheLoadedRevisionAndOnlyWhatChanged )
{
   Script s;
   s.atomicServer();
   s.rows[ "save_buffer" ] = { { "SAVED", 12, kGuid, 78 } };

   US_Buffer original   = recipe();
   original.bufferID    = "12";
   US_Buffer buffer     = original;
   buffer.pH            = 8.0;
   US_BufferSave::Base base;
   base.valid     = true;
   base.ownerID   = 5;
   base.isPrivate = true;
   base.revision  = 77;

   const US_BufferSave::Report r = US_BufferSave::saveForDesktop( &s.db, buffer, &original, &base );

   EXPECT_TRUE( r.stored );
   const QStringList call = s.call( "save_buffer" );
   EXPECT_EQ( "77", call[ 3 ].toStdString() );
   const QJsonObject payload = payloadOf( call );
   EXPECT_EQ( "edit", payload[ "intent" ].toString().toStdString() );
   EXPECT_EQ( 5, payload[ "owner_id" ].toInt() );
   EXPECT_EQ( QStringList( { "ph" } ), payload[ "fields" ].toObject().keys() );
   EXPECT_EQ( 78u, base.revision );
}

TEST_F( BufferSaveDesktop, AnEditOfAPublicBufferMakesItPrivateAsBefore )
{
   Script s;
   s.atomicServer();
   s.rows[ "save_buffer" ] = { { "SAVED", 12, kGuid, 78 } };

   US_Buffer original = recipe();
   US_Buffer buffer   = original;
   buffer.pH          = 8.0;
   US_BufferSave::Base base;
   base.valid     = true;
   base.ownerID   = 5;
   base.isPrivate = false;
   base.revision  = 77;

   US_BufferSave::saveForDesktop( &s.db, buffer, &original, &base );

   EXPECT_EQ( 1, payloadOf( s.call( "save_buffer" ) )[ "fields" ].toObject()[ "private" ].toInt() );
}

TEST_F( BufferSaveDesktop, AStaleEditIsRefusedWithAClearMessageAndWritesNothingElse )
{
   Script s;
   s.atomicServer();
   s.rows[ "save_buffer" ] = { { "STALE_REVISION", QVariant(), QVariant(), QVariant() } };

   US_Buffer original = recipe();
   US_Buffer buffer   = original;
   buffer.pH          = 8.0;
   US_BufferSave::Base base;
   base.valid    = true;
   base.ownerID  = 5;
   base.revision = 77;

   const US_BufferSave::Report r = US_BufferSave::saveForDesktop( &s.db, buffer, &original, &base );

   EXPECT_FALSE( r.stored );
   EXPECT_TRUE( r.text.contains( "changed since" ) );
   EXPECT_EQ( 77u, base.revision );
   EXPECT_TRUE( diskCopy().isEmpty() );
}

TEST_F( BufferSaveDesktop, AnEditWithoutABaseReadsItAndRefusesWhenItCannot )
{
   Script s;
   s.atomicServer();
   s.rows[ "get_buffer_info" ]     = { { "guid", "desc", "1", "7.4", "1", "1", "0", 5, 1 } };
   s.rows[ "get_buffer_revision" ] = { { "OK", 77 } };
   s.rows[ "save_buffer" ]         = { { "SAVED", 12, kGuid, 78 } };

   US_Buffer original = recipe();
   US_Buffer buffer   = original;
   buffer.pH          = 8.0;
   US_BufferSave::Base none;

   EXPECT_TRUE( US_BufferSave::saveForDesktop( &s.db, buffer, &original, &none ).stored );
   EXPECT_EQ( "77", s.call( "save_buffer" )[ 3 ].toStdString() );

   Script broken;
   broken.atomicServer();
   broken.failing << "get_buffer_info";
   US_BufferSave::Base again;
   const US_BufferSave::Report r = US_BufferSave::saveForDesktop( &broken.db, buffer, &original, &again );
   EXPECT_FALSE( r.stored );
   EXPECT_FALSE( broken.called( "save_buffer" ) );
   EXPECT_FALSE( r.text.isEmpty() );
}

TEST_F( BufferSaveDesktop, AnEditThatOnlyChangesTheSpectrumIsNotSentButItsSpectrumIsStored )
{
   Script s;
   s.atomicServer();

   US_Buffer original = recipe();
   original.bufferID  = "12";
   US_Buffer buffer   = original;
   buffer.extinction[ 280.0 ]       = 1.5;
   buffer.new_or_changed_spectrum   = true;
   buffer.replace_spectrum          = false;
   US_BufferSave::Base base;
   base.valid   = true;
   base.ownerID = 5;

   const US_BufferSave::Report r = US_BufferSave::saveForDesktop( &s.db, buffer, &original, &base );

   EXPECT_TRUE( r.stored );
   EXPECT_FALSE( s.called( "save_buffer" ) );
   EXPECT_TRUE( s.called( "new_eprofile" ) );
   EXPECT_FALSE( buffer.new_or_changed_spectrum );
}

TEST_F( BufferSaveDesktop, ARefusalLeavesTheBufferIdAndMakesNoLocalCopy )
{
   Script s;
   s.atomicServer();
   s.rows[ "save_buffer" ] = { { "NOT_PERMITTED", QVariant(), QVariant(), QVariant() } };

   US_Buffer buffer = recipe();
   buffer.bufferID  = "-1";
   const US_BufferSave::Report r = US_BufferSave::saveForDesktop( &s.db, buffer, nullptr, nullptr );

   EXPECT_FALSE( r.stored );
   EXPECT_EQ( "-1", buffer.bufferID.toStdString() );
   EXPECT_TRUE( diskCopy().isEmpty() );
}

TEST_F( BufferSaveDesktop, ABufferThatFailsValidationIsNotSent )
{
   Script s;
   s.atomicServer();

   US_Buffer buffer  = recipe();
   buffer.description = "   ";
   const US_BufferSave::Report r = US_BufferSave::saveForDesktop( &s.db, buffer, nullptr, nullptr );

   EXPECT_FALSE( r.stored );
   EXPECT_FALSE( s.called( "save_buffer" ) );
   EXPECT_TRUE( r.text.contains( "description" ) );
}
