//! \file test_us_project_save_desktop.cpp
// The desktop project save: the atomic or legacy choice, the messages and the steps around the save.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "support/scripted_db.h"
#include "us_project_save.h"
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

using scripted_db::anyArgs;
using scripted_db::Rows;

struct Script : scripted_db::Script
{
      Script()
      {
         insertID = 9;
      }

      void atomicServer()
      {
         rows["project_save_capabilities"] = { { "OK", "save_project", 1 }, { "OK", "save_project_in_import", 1 } };
      }

      // A stored project: info row (value 12 is the owner) and its revision
      void storedProject( int id, int owner, int revision )
      {
         rows["get_projectID_from_GUID"] = { { id } };
         rows["get_project_info"]        = { { id,
                                               kGuid,
                                               "goals",
                                               "mol",
                                               "95%",
                                               "exp",
                                               "buf",
                                               "salt",
                                               "q",
                                               "notes",
                                               "desc",
                                               "submitted",
                                               owner,
                                               "design",
                                               QDateTime() } };
         rows["get_project_revision"]    = { { "OK", revision } };
      }
};

US_Project project()
{
   US_Project p;
   p.projectGUID      = kGuid;
   p.goals            = "goals";
   p.molecules        = "mol";
   p.purity           = "95%";
   p.expense          = "exp";
   p.bufferComponents = "buf";
   p.saltInformation  = "salt";
   p.AUC_questions    = "q";
   p.expDesign        = "design";
   p.notes            = "notes";
   p.projectDesc      = "desc";
   p.status           = "submitted";
   return p;
}

QJsonObject payloadOf( const QStringList& call )
{
   return QJsonDocument::fromJson( call.value( 4 ).toUtf8() ).object();
}

class ProjectSaveDesktop : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_NO_FATAL_FAILURE( QtTestBase::SetUp() );
         US_Settings::set_us_inv_ID( 23 );
      }

      static bool hasDiskCopy()
      {
         QString name;
         return US_Project().diskFilename( kGuid, name );
      }
};
} // namespace

TEST( ProjectSaveMode, UsesItsCapabilityProcedureAndOperation )
{
   EXPECT_EQ( US_ProjectSave::Atomic, US_ProjectSave::modeFromCapabilities( true, "OK", { { "save_project", 1 } } ) );
   EXPECT_EQ( US_ProjectSave::Legacy, US_ProjectSave::modeFromCapabilities( false, "OK", { { "save_project", 1 } } ) );
   EXPECT_EQ( US_ProjectSave::Legacy, US_ProjectSave::modeFromCapabilities( true, "OK", { { "save_project_in_import", 1 } } ) );

   Script atomic;
   atomic.atomicServer();
   EXPECT_EQ( US_ProjectSave::Atomic, US_ProjectSave::chooseMode( &atomic.db ) );
   EXPECT_TRUE( atomic.called( "project_save_capabilities" ) );

   Script none;
   EXPECT_EQ( US_ProjectSave::Legacy, US_ProjectSave::chooseMode( &none.db ) );
}

TEST( ProjectSaveBase, IsReadOnlyFromAnAtomicServer )
{
   Script legacy;
   EXPECT_FALSE( US_ProjectSave::readBase( &legacy.db, 12 ).valid );
   EXPECT_FALSE( legacy.called( "get_project_revision" ) );

   Script atomic;
   atomic.atomicServer();
   atomic.storedProject( 12, 5, 77 );
   const US_ProjectSave::Base base = US_ProjectSave::readBase( &atomic.db, 12 );
   EXPECT_TRUE( base.valid );
   EXPECT_EQ( 5, base.ownerID );
   EXPECT_EQ( 77u, base.revision );

   Script gone;
   gone.atomicServer();
   gone.storedProject( 12, 5, 77 );
   gone.rows["get_project_revision"] = { { "NOT_FOUND", QVariant() } };
   EXPECT_FALSE( US_ProjectSave::readBase( &gone.db, 12 ).valid );
}

TEST( ProjectSaveReport, LegacyStatusesKeepTheirMessages )
{
   const US_ProjectSave::Report ok = US_ProjectSave::reportForLegacyStatus( IUS_DB2::OK, QString() );
   EXPECT_TRUE( ok.stored );
   EXPECT_TRUE( ok.text.isEmpty() );

   const US_ProjectSave::Report none = US_ProjectSave::reportForLegacyStatus( IUS_DB2::NO_PROJECT, QString() );
   EXPECT_FALSE( none.stored );
   EXPECT_EQ( "Attention", none.title.toStdString() );
   EXPECT_TRUE( none.text.contains( "problem saving the project" ) );

   const US_ProjectSave::Report other = US_ProjectSave::reportForLegacyStatus( IUS_DB2::DBERROR, "boom" );
   EXPECT_FALSE( other.stored );
   EXPECT_EQ( "Database Problem", other.title.toStdString() );
   EXPECT_TRUE( other.text.contains( "Database returned the following error" ) );
   EXPECT_TRUE( other.text.contains( "boom" ) );
}

TEST( ProjectSaveReport, NewOutcomesGetAClearMessage )
{
   const auto report = []( const QString& outcome )
   {
      US_Project::SaveResult r;
      r.outcome = outcome;
      r.detail  = "detail";
      return US_ProjectSave::reportForResult( r );
   };

   EXPECT_TRUE( report( "STALE_REVISION" ).text.contains( "changed since" ) );
   EXPECT_TRUE( report( "STALE_REVISION" ).text.contains( "Select it again" ) );
   EXPECT_TRUE( report( "DUPLICATE_GUID" ).text.contains( "already exists" ) );
   EXPECT_TRUE( report( "NOT_FOUND" ).text.contains( "no longer exists" ) );
   EXPECT_TRUE( report( "NOT_PERMITTED" ).text.contains( "not permitted" ) );
   EXPECT_TRUE( report( "KEY_CONFLICT" ).text.contains( "another" ) );
   EXPECT_TRUE( report( "INCOMPATIBLE_CONTRACT" ).text.contains( "does not support" ) );
   EXPECT_TRUE( report( "INVALID_PAYLOAD" ).text.contains( "detail" ) );
   EXPECT_TRUE( report( "WRITE_FAILED" ).text.contains( "detail" ) );
   EXPECT_TRUE( report( "DB_ERROR" ).text.contains( "detail" ) );
   EXPECT_TRUE( report( "SOMETHING_NEW" ).text.contains( "detail" ) );
   for ( const char* outcome : { "STALE_REVISION", "NOT_PERMITTED", "WRITE_FAILED", "SOMETHING_NEW" } )
   {
      EXPECT_FALSE( report( outcome ).stored );
      EXPECT_EQ( "Project Save Error", report( outcome ).title.toStdString() );
   }
   for ( const char* outcome : { "SAVED", "REPLAYED", "UNCHANGED" } )
   {
      EXPECT_TRUE( report( outcome ).stored );
      EXPECT_TRUE( report( outcome ).text.isEmpty() );
   }
}

TEST_F( ProjectSaveDesktop, AServerWithoutTheProceduresKeepsTheLegacyPath )
{
   Script s;
   s.failing << "project_save_capabilities" << "get_projectID_from_GUID";

   US_Project                   p = project();
   const US_ProjectSave::Report r = US_ProjectSave::saveForDesktop( &s.db, p, nullptr, nullptr );

   EXPECT_TRUE( s.called( "get_projectID_from_GUID" ) );
   EXPECT_FALSE( s.called( "save_project" ) );
   EXPECT_FALSE( r.stored );
   EXPECT_TRUE( r.text.contains( "database said no" ) );
}

TEST_F( ProjectSaveDesktop, TheLegacyPathStillCreatesThroughNewProject2ForTheSettingsInvestigator )
{
   Script s;
   s.noRows << "get_projectID_from_GUID";

   US_Project                   p = project();
   const US_ProjectSave::Report r = US_ProjectSave::saveForDesktop( &s.db, p, nullptr, nullptr );

   EXPECT_TRUE( r.stored );
   EXPECT_EQ( "23", s.call( "new_project2" ).last().toStdString() );
   EXPECT_EQ( 9, p.projectID );
}

TEST_F( ProjectSaveDesktop, ANewProjectIsCreatedForTheSettingsInvestigatorAndKeptOnDisk )
{
   Script s;
   s.atomicServer();
   s.noRows << "get_projectID_from_GUID";
   s.rows["save_project"] = { { "SAVED", 31, kGuid, 4 } };

   US_Project                   p = project();
   const US_ProjectSave::Report r = US_ProjectSave::saveForDesktop( &s.db, p, nullptr, nullptr );

   EXPECT_TRUE( r.stored );
   EXPECT_TRUE( r.text.isEmpty() );
   EXPECT_EQ( 31, p.projectID );
   EXPECT_EQ( US_Project::BOTH, p.saveStatus );
   EXPECT_FALSE( s.called( "new_project2" ) );
   const QStringList call = s.call( "save_project" );
   ASSERT_EQ( 5, call.size() );
   EXPECT_TRUE( IUS_DB2::isNullArgument( call[3] ) );
   const QJsonObject payload = payloadOf( call );
   EXPECT_EQ( "create", payload["intent"].toString().toStdString() );
   EXPECT_EQ( 23, payload["owner_id"].toInt() );
   EXPECT_TRUE( hasDiskCopy() );
}

TEST_F( ProjectSaveDesktop, AnEditSendsTheLoadedRevisionAndOnlyWhatChanged )
{
   Script s;
   s.atomicServer();
   s.rows["save_project"] = { { "SAVED", 12, kGuid, 78 } };

   US_Project original = project();
   original.projectID  = 12;
   US_Project p        = original;
   p.notes             = "new notes";
   US_ProjectSave::Base base;
   base.valid    = true;
   base.ownerID  = 5;
   base.revision = 77;

   const US_ProjectSave::Report r = US_ProjectSave::saveForDesktop( &s.db, p, &original, &base );

   EXPECT_TRUE( r.stored );
   EXPECT_FALSE( s.called( "get_projectID_from_GUID" ) );
   const QStringList call = s.call( "save_project" );
   EXPECT_EQ( "77", call[3].toStdString() );
   const QJsonObject payload = payloadOf( call );
   EXPECT_EQ( "edit", payload["intent"].toString().toStdString() );
   EXPECT_EQ( 5, payload["owner_id"].toInt() );
   EXPECT_EQ( QStringList( { "notes" } ), payload["fields"].toObject().keys() );
   EXPECT_EQ( 78u, base.revision );
   EXPECT_EQ( 12, p.projectID );
}

TEST_F( ProjectSaveDesktop, AProjectNotLoadedFromTheDatabaseIsEditedFromAFreshReadWhenItsGuidIsStored )
{
   Script s;
   s.atomicServer();
   s.storedProject( 12, 5, 77 );
   s.rows["save_project"] = { { "SAVED", 12, kGuid, 78 } };

   US_Project p                   = project();
   p.notes                        = "from disk";
   const US_ProjectSave::Report r = US_ProjectSave::saveForDesktop( &s.db, p, nullptr, nullptr );

   EXPECT_TRUE( r.stored );
   const QStringList call = s.call( "save_project" );
   EXPECT_EQ( "77", call[3].toStdString() );
   const QJsonObject payload = payloadOf( call );
   EXPECT_EQ( "edit", payload["intent"].toString().toStdString() );
   EXPECT_EQ( 5, payload["owner_id"].toInt() );
   EXPECT_EQ( QStringList( { "notes" } ), payload["fields"].toObject().keys() );
   EXPECT_EQ( 12, p.projectID );
}

TEST_F( ProjectSaveDesktop, AnEditThatChangesNothingSendsNothingAndIsStored )
{
   Script s;
   s.atomicServer();

   US_Project original    = project();
   original.projectID     = 12;
   US_Project           p = original;
   US_ProjectSave::Base base;
   base.valid    = true;
   base.ownerID  = 5;
   base.revision = 77;

   const US_ProjectSave::Report r = US_ProjectSave::saveForDesktop( &s.db, p, &original, &base );

   EXPECT_TRUE( r.stored );
   EXPECT_TRUE( r.text.isEmpty() );
   EXPECT_FALSE( s.called( "save_project" ) );
}

TEST_F( ProjectSaveDesktop, AStaleRevisionIsRefusedWithAMessageAndTheProjectIsNotMarkedSaved )
{
   Script s;
   s.atomicServer();
   s.rows["save_project"] = { { "STALE_REVISION", QVariant(), QVariant(), QVariant() } };

   US_Project original = project();
   original.projectID  = 12;
   US_Project p        = original;
   p.notes             = "mine";
   US_ProjectSave::Base base;
   base.valid    = true;
   base.ownerID  = 5;
   base.revision = 70;

   const US_ProjectSave::Report r = US_ProjectSave::saveForDesktop( &s.db, p, &original, &base );

   EXPECT_FALSE( r.stored );
   EXPECT_TRUE( r.text.contains( "changed since" ) );
   EXPECT_EQ( 70u, base.revision );
   EXPECT_NE( US_Project::BOTH, p.saveStatus );
}

TEST_F( ProjectSaveDesktop, AFailedLookupOfTheGuidIsReportedAndNothingIsSaved )
{
   Script s;
   s.atomicServer();
   s.failing << "get_projectID_from_GUID";

   US_Project                   p = project();
   const US_ProjectSave::Report r = US_ProjectSave::saveForDesktop( &s.db, p, nullptr, nullptr );

   EXPECT_FALSE( r.stored );
   EXPECT_TRUE( r.text.contains( "database said no" ) );
   EXPECT_FALSE( s.called( "save_project" ) );
}

TEST_F( ProjectSaveDesktop, ABaseOfAnotherProjectIsNotUsed )
{
   Script s;
   s.atomicServer();
   s.noRows << "get_projectID_from_GUID";
   s.rows["save_project"] = { { "SAVED", 31, kGuid, 4 } };

   US_Project original    = project();
   original.projectGUID   = "bbbbbbbb-1111-2222-3333-444444444444";
   original.projectID     = 12;
   US_Project           p = project();
   US_ProjectSave::Base base;
   base.valid    = true;
   base.ownerID  = 5;
   base.revision = 77;

   EXPECT_TRUE( US_ProjectSave::saveForDesktop( &s.db, p, &original, &base ).stored );
   EXPECT_EQ( "create", payloadOf( s.call( "save_project" ) )["intent"].toString().toStdString() );
}

TEST( ProjectSaveMode, TheImportEntryIsChosenOnItsOwnOperation )
{
   EXPECT_EQ( US_ProjectSave::Atomic,
              US_ProjectSave::modeFromImportCapabilities( true, "OK", { { "save_project_in_import", 1 } } ) );
   EXPECT_EQ( US_ProjectSave::Legacy, US_ProjectSave::modeFromImportCapabilities( true, "OK", { { "save_project", 1 } } ) );
   EXPECT_EQ( US_ProjectSave::Legacy,
              US_ProjectSave::modeFromImportCapabilities( false, "OK", { { "save_project_in_import", 1 } } ) );

   Script atomic;
   atomic.atomicServer();
   EXPECT_EQ( US_ProjectSave::Atomic, US_ProjectSave::chooseImportMode( &atomic.db ) );

   Script none;
   EXPECT_EQ( US_ProjectSave::Legacy, US_ProjectSave::chooseImportMode( &none.db ) );
}

TEST_F( ProjectSaveDesktop, AnImportCreatesThroughTheInImportEntryForTheGivenOwner )
{
   Script s;
   s.atomicServer();
   s.noRows << "get_projectID_from_GUID";
   s.rows["save_project_in_import"] = { { "SAVED", 31, kGuid, 4 } };

   US_Project p      = project();
   const int  status = US_ProjectSave::saveForImport( &s.db, p, 41 );

   EXPECT_EQ( IUS_DB2::OK, status );
   EXPECT_FALSE( s.called( "save_project" ) );
   EXPECT_FALSE( s.called( "new_project2" ) );
   const QStringList call = s.call( "save_project_in_import" );
   ASSERT_EQ( 5, call.size() );
   EXPECT_TRUE( IUS_DB2::isNullArgument( call[3] ) );
   EXPECT_EQ( 41, payloadOf( call )["owner_id"].toInt() );
   EXPECT_EQ( 31, p.projectID );
}

TEST_F( ProjectSaveDesktop, AnImportOfAStoredProjectEditsItWithItsRevisionAndKeepsItsOwner )
{
   Script s;
   s.atomicServer();
   s.storedProject( 12, 5, 77 );
   s.rows["save_project_in_import"] = { { "SAVED", 12, kGuid, 78 } };

   US_Project p = project();
   p.notes      = "new notes";
   EXPECT_EQ( IUS_DB2::OK, US_ProjectSave::saveForImport( &s.db, p, 41 ) );

   const QStringList call = s.call( "save_project_in_import" );
   EXPECT_EQ( "77", call[3].toStdString() );
   EXPECT_EQ( 5, payloadOf( call )["owner_id"].toInt() );
}

TEST_F( ProjectSaveDesktop, AnImportFallsBackToTheLegacyWriterWithoutTheInImportEntry )
{
   Script s;
   s.rows["project_save_capabilities"] = { { "OK", "save_project", 1 } };
   s.noRows << "get_projectID_from_GUID";

   US_Project p = project();
   EXPECT_EQ( IUS_DB2::OK, US_ProjectSave::saveForImport( &s.db, p, 41 ) );

   EXPECT_FALSE( s.called( "save_project_in_import" ) );
   EXPECT_FALSE( s.called( "save_project" ) );
   EXPECT_EQ( "41", s.call( "new_project2" ).last().toStdString() );
}

TEST_F( ProjectSaveDesktop, ARefusedImportSaveReportsAFailureWithItsReason )
{
   Script s;
   s.atomicServer();
   s.noRows << "get_projectID_from_GUID";
   s.rows["save_project_in_import"] = { { "NOT_PERMITTED", QVariant(), QVariant(), QVariant() } };

   US_Project p = project();
   QString    error;
   EXPECT_EQ( IUS_DB2::NO_PROJECT, US_ProjectSave::saveForImport( &s.db, p, 41, &error ) );
   EXPECT_TRUE( error.contains( "not permitted" ) ) << error.toStdString();
}
