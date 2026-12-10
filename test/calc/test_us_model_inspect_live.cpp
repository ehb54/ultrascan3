//! \file test_us_model_inspect_live.cpp
// US_ModelInspect access tests against a scratch database with the real
// US3 procedures loaded.  They skip unless these are set:
//   US3_TEST_DB_HOST      host or host:port
//   US3_TEST_DB_NAME      a scratch database holding the US3 schema and procedures
//   US3_TEST_DB_USER      full rights on that database
//   US3_TEST_DB_PASSWORD
//   US3_TEST_PROCS_FIX_43 1 when the procedures take the caller from p_personGUID
//                         (us3_sql#43), 0 or unset when they use the session's user
// The tests replace the rows of the people, model, modelPerson and editedData
// tables.  US_DB2 connects over TLS, so the server needs TLS on.

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QFile>
#include <QMap>
#include <QString>

#include "us_db2.h"
#include "us_model.h"
#include "us_model_inspect.h"

using namespace US_ModelInspect;

#ifndef NO_DB
namespace
{
struct Person
{
      QString name;
      int     id;
      int     level;
      int     activated;
      int     enabled;
      QString guid() const { return QStringLiteral( "5e5e5e5e-0000-4000-8000-%1" ).arg( id, 12, 10, QChar( '0' ) ); }
      QString password() const { return "pw-" + name; }
};

// Every kind of actor the access table needs
const QVector<Person> kPeople = {
   { "owner", 9001, 2, 1, 1 },    { "other", 9002, 2, 1, 1 },     { "admin", 9003, 3, 1, 1 },
   { "super", 9004, 4, 1, 1 },    { "disabled", 9005, 2, 1, 0 },  { "unactivated", 9006, 2, 0, 1 },
   { "level1", 9007, 1, 1, 1 },   { "ownerless", 9008, 2, 1, 1 },
};

struct Model
{
      QString name;
      int     id;
      int     owner; // 0: no modelPerson row
      QString file;
};

const QString kPlain = "A_2dsa_it/fixA.2DSA-IT.1A260.i01.model.xml";
const QString kMc    = "A_2dsa_mc/fixA.2DSA-MC.1A260.mcN003.model.xml";

const QVector<Model> kModels = {
   { "owners", 9101, 9001, kPlain },
   { "others", 9102, 9002, kPlain },
   { "mc", 9103, 9001, kMc },
   { "unowned", 9104, 0, kPlain },
};

QString fixture( const QString& file )
{
   QFile f( QStringLiteral( CALC_FIXTURE_DIR ) + "/models/" + file );
   EXPECT_TRUE( f.open( QIODevice::ReadOnly ) ) << file.toStdString();
   return QString::fromUtf8( f.readAll() );
}

QString sqlEscape( QString v )
{
   return v.replace( '\\', "\\\\" ).replace( '\'', "\\'" );
}

class ModelInspectLive : public ::testing::Test
{
   protected:
      void SetUp() override
      {
         host     = qEnvironmentVariable( "US3_TEST_DB_HOST" );
         name     = qEnvironmentVariable( "US3_TEST_DB_NAME" );
         user     = qEnvironmentVariable( "US3_TEST_DB_USER" );
         password = qEnvironmentVariable( "US3_TEST_DB_PASSWORD" );
         if ( host.isEmpty() || name.isEmpty() || user.isEmpty() )
         {
            GTEST_SKIP() << "US3_TEST_DB_HOST, US3_TEST_DB_NAME and US3_TEST_DB_USER not set";
         }
         QString error;
         ASSERT_TRUE( svc.connect( host, name, user, password, error ) ) << error.toStdString();
         seed();
      }

      void exec( const QString& sql )
      {
         svc.rawQuery( sql );
         svc.rawQuery( "SELECT ROW_COUNT()" ); // -1 after a failed statement
         ASSERT_TRUE( svc.next() );
         ASSERT_GE( svc.value( 0 ).toInt(), 0 ) << sql.left( 80 ).toStdString() << ": " << svc.lastError().toStdString();
      }

      void seed()
      {
         exec( "SET FOREIGN_KEY_CHECKS = 0" );
         exec( "DELETE FROM modelPerson" );
         exec( "DELETE FROM model" );
         exec( "DELETE FROM editedData" );
         exec( "DELETE FROM people WHERE personID >= 9000" );
         for ( const Person& p : kPeople )
         {
            exec( QString( "INSERT INTO people ( personID, personGUID, fname, lname, email, password, activated, "
                           "account_enabled, userlevel, gmpReviewerRole, userNamePAM ) VALUES ( %1, '%2', '%3', 'Test', "
                           "'%3@example.org', MD5( '%4' ), %5, %6, %7, 'NONE', '%3' )" )
                     .arg( p.id )
                     .arg( p.guid(), p.name, p.password() )
                     .arg( p.activated )
                     .arg( p.enabled )
                     .arg( p.level ) );
         }
         exec( "INSERT INTO editedData ( editedDataID, editGUID, label, filename ) VALUES "
               "( 9201, '5e5e5e5e-0000-4000-8000-0000000092a1', 'edit', 'edit.xml' )" );
         for ( const Model& m : kModels )
         {
            exec( QString( "INSERT INTO model ( modelID, editedDataID, modelGUID, description, xml, variance, meniscus ) "
                           "VALUES ( %1, 9201, '5e5e5e5e-0000-4000-8000-%2', 'model %3', '%4', 0.25, 5.9 )" )
                     .arg( m.id )
                     .arg( m.id + 100000, 12, 10, QChar( '0' ) )
                     .arg( m.name, sqlEscape( fixture( m.file ) ) ) );
            if ( m.owner != 0 )
            {
               exec( QString( "INSERT INTO modelPerson ( modelID, personID ) VALUES ( %1, %2 )" ).arg( m.id ).arg( m.owner ) );
            }
         }
      }

      static Actor actor( const Person& p ) { return { p.guid() }; }

      const Person& person( const QString& n ) const
      {
         for ( const Person& p : kPeople )
         {
            if ( p.name == n )
            {
               return p;
            }
         }
         ADD_FAILURE() << "no person " << n.toStdString();
         return kPeople.first();
      }

      // A connection as the desktop has it: the person signed in.  Null when the account is refused.
      std::unique_ptr<US_DB2> signedIn( const Person& p )
      {
         auto    db = std::make_unique<US_DB2>();
         QString error;
         if ( !db->connectAuthenticated( host, name, user, password, p.guid(), p.password(), error ) )
         {
            return nullptr;
         }
         return db;
      }

      // The procedure's verdict for a person, on a session that checked that person first.
      bool procedureAllows( const Person& p, int model_id, const Person* sessionUser = nullptr )
      {
         US_DB2  db;
         QString error;
         if ( !db.connect( host, name, user, password, error ) )
         {
            ADD_FAILURE() << error.toStdString();
            return false;
         }
         const Person& s = sessionUser ? *sessionUser : p;
         db.rawQuery( QString( "SELECT check_user( '%1', '%2' )" ).arg( s.guid(), s.password() ) );
         db.next();
         db.rawQuery( QString( "CALL get_model_info( '%1', '%2', %3 )" ).arg( p.guid(), p.password() ).arg( model_id ) );
         return db.next() && db.value( 0 ).toInt() == IUS_DB2::OK;
      }

      QString   host, name, user, password;
      US_DB2    svc;
};

QString label( const Person& p, const Model& m )
{
   return p.name + " on " + m.name;
}
} // namespace

TEST_F( ModelInspectLive, TheSharedCheckAgreesWithTheProcedureForEveryPersonAndModel )
{
   int compared = 0;
   for ( const Person& p : kPeople )
   {
      for ( const Model& m : kModels )
      {
         SCOPED_TRACE( label( p, m ).toStdString() );
         QString     detail;
         const bool  mine      = check_model_access( &svc, actor( p ), m.id, detail ) == Error::None;
         const bool  procedure = procedureAllows( p, m.id );
         EXPECT_EQ( mine, procedure );
         ++compared;
      }
   }
   EXPECT_GE( compared, 30 );
}

TEST_F( ModelInspectLive, WhoMaySeeWhat )
{
   QString detail;
   auto    sees = [&]( const char* who, int model ) { return check_model_access( &svc, actor( person( who ) ), model, detail ) == Error::None; };
   EXPECT_TRUE( sees( "owner", 9101 ) );   // the owner
   EXPECT_FALSE( sees( "other", 9101 ) );  // another ordinary user
   EXPECT_TRUE( sees( "admin", 9101 ) );   // an administrator
   EXPECT_TRUE( sees( "super", 9101 ) );   // a higher level
   EXPECT_FALSE( sees( "disabled", 9101 ) );
   EXPECT_FALSE( sees( "unactivated", 9101 ) );
   EXPECT_FALSE( sees( "level1", 9101 ) );
   EXPECT_FALSE( sees( "ownerless", 9101 ) );
   EXPECT_TRUE( sees( "other", 9102 ) );
   EXPECT_FALSE( sees( "owner", 9102 ) );  // a direct request for another user's model
   EXPECT_EQ( check_model_access( &svc, { "5e5e5e5e-0000-4000-8000-000000009999" }, 9101, detail ), Error::NotAvailable );
}

TEST_F( ModelInspectLive, ARefusedModelAndAMissingModelLookTheSame )
{
   QString refusedDetail, missingDetail;
   const Error refused = check_model_access( &svc, actor( person( "other" ) ), 9101, refusedDetail );
   const Error missing = check_model_access( &svc, actor( person( "other" ) ), 99999, missingDetail );
   EXPECT_EQ( refused, Error::NotAvailable );
   EXPECT_EQ( missing, Error::NotAvailable );
   EXPECT_EQ( refusedDetail, missingDetail );
   EXPECT_TRUE( refusedDetail.isEmpty() );

   auto owner = signedIn( person( "owner" ) );
   ASSERT_TRUE( owner );
   const RangeInspection a = inspect_range( owner.get(), actor( person( "owner" ) ), 9102, { US_Calc::Quantity::Sedimentation, 2, 3 } );
   const RangeInspection b = inspect_range( owner.get(), actor( person( "owner" ) ), 99999, { US_Calc::Quantity::Sedimentation, 2, 3 } );
   EXPECT_EQ( a.error, Error::NotAvailable );
   EXPECT_EQ( b.error, Error::NotAvailable );
   EXPECT_EQ( a.error_detail, b.error_detail );
   EXPECT_TRUE( a.model.model_guid.isEmpty() );
}

TEST_F( ModelInspectLive, AnActorThatIsNotAGuidIsRefusedWithoutAQuery )
{
   QString detail;
   for ( const QString& bad : { QString( "' OR '1'='1" ), QString( "" ), QString( "9001" ), QString( "x; DROP TABLE model" ) } )
   {
      EXPECT_EQ( check_model_access( &svc, { bad }, 9101, detail ), Error::NotAvailable ) << bad.toStdString();
   }
   svc.rawQuery( "SELECT COUNT(*) FROM model" );
   ASSERT_TRUE( svc.next() );
   EXPECT_EQ( svc.value( 0 ).toInt(), kModels.size() );
}

TEST_F( ModelInspectLive, TheActorDecidesWhateverAccountTheConnectionUses )
{
   // The connection is signed in as an administrator; the actor is an ordinary user.
   auto admin = signedIn( person( "admin" ) );
   ASSERT_TRUE( admin );
   const ModelInspection refused = inspect_model( admin.get(), actor( person( "other" ) ), 9101 );
   EXPECT_EQ( refused.error, Error::NotAvailable );
   EXPECT_EQ( inspect_model( admin.get(), actor( person( "owner" ) ), 9101 ).error, Error::None );
   EXPECT_EQ( list_models( admin.get(), actor( person( "other" ) ), 9001 ).error, Error::NotAvailable );
   EXPECT_EQ( inspect_range( admin.get(), actor( person( "other" ) ), 9101, { US_Calc::Quantity::Sedimentation, 2, 3 } ).error, Error::NotAvailable );
}

TEST_F( ModelInspectLive, ListsFollowTheProcedureRules )
{
   auto owner = signedIn( person( "owner" ) );
   auto admin = signedIn( person( "admin" ) );
   ASSERT_TRUE( owner );
   ASSERT_TRUE( admin );

   // An ordinary user: own models, named by ID or by 0
   const ModelList own = list_models( owner.get(), actor( person( "owner" ) ), 9001 );
   ASSERT_EQ( own.error, Error::None );
   EXPECT_EQ( own.models.size(), 2 );
   const ModelList zero = list_models( owner.get(), actor( person( "owner" ) ), 0 );
   ASSERT_EQ( zero.error, Error::None );
   ASSERT_EQ( zero.models.size(), 2 );
   EXPECT_EQ( zero.models[0].model_id, 9103 ); // newest first
   EXPECT_EQ( zero.models[1].model_id, 9101 );
   EXPECT_EQ( zero.models[1].description, "model owners" );
   EXPECT_DOUBLE_EQ( zero.models[1].variance, 0.25 );
   EXPECT_DOUBLE_EQ( zero.models[1].meniscus, 5.9 );
   EXPECT_FALSE( zero.models[1].checksum.isEmpty() );
   EXPECT_GT( zero.models[1].size, 1000 );

   // Another person's models are refused, not an empty list
   EXPECT_EQ( list_models( owner.get(), actor( person( "owner" ) ), 9002 ).error, Error::NotAvailable );

   // An administrator: anyone's, or all
   const ModelList others = list_models( admin.get(), actor( person( "admin" ) ), 9002 );
   ASSERT_EQ( others.error, Error::None );
   ASSERT_EQ( others.models.size(), 1 );
   EXPECT_EQ( others.models[0].model_id, 9102 );
   const ModelList all = list_models( admin.get(), actor( person( "admin" ) ), 0 );
   ASSERT_EQ( all.error, Error::None );
   EXPECT_EQ( all.models.size(), 3 ); // the model without an owner row is not listed

   // A person with no models: an empty list
   auto ownerless = signedIn( person( "ownerless" ) );
   ASSERT_TRUE( ownerless );
   const ModelList none = list_models( ownerless.get(), actor( person( "ownerless" ) ), 0 );
   EXPECT_EQ( none.error, Error::None );
   EXPECT_TRUE( none.models.isEmpty() );

   // Accounts the procedures refuse
   for ( const char* who : { "disabled", "unactivated", "level1" } )
   {
      EXPECT_EQ( list_models( admin.get(), actor( person( who ) ), 0 ).error, Error::NotAvailable ) << who;
   }
}

TEST_F( ModelInspectLive, InspectAndRangeFromTheDatabaseEqualTheFileCalculation )
{
   auto owner = signedIn( person( "owner" ) );
   ASSERT_TRUE( owner );
   const US_Calc::Range s{ US_Calc::Quantity::Sedimentation, 2.001, 5.001 };

   for ( const Model& m : { kModels[0], kModels[2] } )
   {
      SCOPED_TRACE( m.name.toStdString() );
      US_Model file;
      ASSERT_EQ( file.load( QStringLiteral( CALC_FIXTURE_DIR ) + "/models/" + m.file ), 0 );
      const RangeInspection expected = summarize_range( file, s );

      const RangeInspection r = inspect_range( owner.get(), actor( person( "owner" ) ), m.id, s );
      ASSERT_EQ( r.error, Error::None ) << r.error_detail.toStdString();
      EXPECT_EQ( r.model.model_id, m.id );
      EXPECT_EQ( r.model.component_count, expected.model.component_count );
      EXPECT_EQ( r.model.monte_carlo, expected.model.monte_carlo );
      EXPECT_EQ( r.model.iteration_count, expected.model.iteration_count );
      EXPECT_EQ( r.selected_count, expected.selected_count );
      EXPECT_EQ( r.total_signal, expected.total_signal );
      EXPECT_EQ( r.range_signal, expected.range_signal );
      EXPECT_EQ( r.signal_fraction_percent, expected.signal_fraction_percent );
      EXPECT_EQ( r.within_range_mean, expected.within_range_mean );

      const ModelInspection i = inspect_model( owner.get(), actor( person( "owner" ) ), m.id );
      ASSERT_EQ( i.error, Error::None );
      EXPECT_EQ( i.model.component_count, expected.model.component_count );
      EXPECT_TRUE( i.means.defined );
   }

   const ModelInspection mc = inspect_model( owner.get(), actor( person( "owner" ) ), 9103 );
   EXPECT_TRUE( mc.model.monte_carlo );
   EXPECT_EQ( mc.model.iteration_count, 3 ); // one record holds every iteration
}

TEST_F( ModelInspectLive, AFailedLoadIsAnErrorNotADefault )
{
   exec( "UPDATE model SET xml = '<?xml version=\"1.0\"?><ModelData version=\"1.0\"><model description=\"cut' WHERE modelID = 9101" );
   auto owner = signedIn( person( "owner" ) );
   ASSERT_TRUE( owner );
   const RangeInspection r = inspect_range( owner.get(), actor( person( "owner" ) ), 9101, { US_Calc::Quantity::Sedimentation, 2, 3 } );
   EXPECT_EQ( r.error, Error::LoadFailed );
   EXPECT_FALSE( r.signal_fraction_defined );
   EXPECT_EQ( r.model.component_count, 0 );
   EXPECT_EQ( inspect_model( nullptr, actor( person( "owner" ) ), 9101 ).error, Error::NotConnected );
}

// Findings: behavior recorded, not changed.

TEST_F( ModelInspectLive, FindingAModelHasOneOwnerAndCannotBeSharedWithAnotherUser )
{
   svc.rawQuery( "INSERT INTO modelPerson ( modelID, personID ) VALUES ( 9101, 9002 )" );
   svc.rawQuery( "SELECT ROW_COUNT()" );
   ASSERT_TRUE( svc.next() );
   EXPECT_EQ( svc.value( 0 ).toInt(), -1 ) << "modelPerson holds one row per model";
}

TEST_F( ModelInspectLive, FindingAnAdministratorMaySeeAModelWithNoOwnerRowButTheProcedureReturnsNoRow )
{
   QString detail;
   EXPECT_EQ( check_model_access( &svc, actor( person( "admin" ) ), 9104, detail ), Error::None );
   auto admin = signedIn( person( "admin" ) );
   ASSERT_TRUE( admin );
   const ModelInspection i = inspect_model( admin.get(), actor( person( "admin" ) ), 9104 );
   EXPECT_EQ( i.error, Error::LoadFailed ); // get_model_info answers OK, then joins modelPerson: no row
   EXPECT_TRUE( procedureAllows( person( "admin" ), 9104 ) );
}

TEST_F( ModelInspectLive, FindingTheProcedureJudgesOwnershipOnTheSessionUserUnlessFix43IsLoaded )
{
   // The session checked "owner"; the call names "other", who does not own model 9101.
   const bool allowed = procedureAllows( person( "other" ), 9101, &person( "owner" ) );
   if ( qEnvironmentVariableIntValue( "US3_TEST_PROCS_FIX_43" ) == 1 )
   {
      EXPECT_FALSE( allowed );
   }
   else
   {
      EXPECT_TRUE( allowed ) << "without us3_sql#43 the procedure counts the session user's ownership";
   }
   // The shared check refuses either way
   QString detail;
   EXPECT_EQ( check_model_access( &svc, actor( person( "other" ) ), 9101, detail ), Error::NotAvailable );
}
#else
TEST( ModelInspectLive, NeedsADatabaseBuild )
{
   GTEST_SKIP() << "built without database support";
}
#endif

// The connection finds its CA file relative to the application directory.
int main( int argc, char** argv )
{
   QCoreApplication app( argc, argv );
   ::testing::InitGoogleTest( &argc, argv );
   return RUN_ALL_TESTS();
}
