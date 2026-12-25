//! \file test_us_security_mechanisms.cpp
// How US_Session chooses its security provider, what the master password and
// keychain providers do, and the level authorization. No server is needed.

#include "qt_test_base.h"
#include "us_directory_provider.h"
#include "us_keychain_provider.h"
#include "us_level_authorization.h"
#include "us_master_password_provider.h"
#include "us_security_registry.h"
#include "us_session.h"
#include "us_settings.h"
#include "us_shared_secret.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSharedPointer>
#include <QTemporaryDir>
#include <QUuid>
#include <future>
#include <memory>
#ifdef Q_OS_UNIX
#include <sys/ipc.h>
#include <sys/shm.h>
#include <unistd.h>
#endif

namespace
{
using Secret = IUS_PasswordStore::Secret;
using Status = US_SigningResult::Status;

const QStringList profile = { "Lab", "labdb", "uslims3_lab", "db.example.invalid:3307", "", "", "alice@example.invalid",
                              "",    "",      "guid" };

// Records whether it was asked, answering as the person would.
class Prompt : public US_MasterPasswordPrompt
{
   public:
      bool masterPassword() override
      {
         asked++;
         return answers;
      }
      int  asked   = 0;
      bool answers = true;
};

class SecurityProviders : public QtTestBase
{
   protected:
      void SetUp() override
      {
         forget();
         session.reset( new US_SessionOverride( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) ) );
      }
      void TearDown() override
      {
         forget();
      }
      static void forget()
      {
         qunsetenv( "US_SECURITY_PROVIDER" );
         qunsetenv( "US_SECRET_COMMAND" );
         US_Settings::set_securityProvider( QString() );
         US_Settings::set_securitySecretCommand( {} );
      }
      static QSharedPointer<IUS_SecurityProvider> current()
      {
         return US_Session::instance().securityProvider();
      }

      std::unique_ptr<US_SessionOverride> session;
      Prompt                              prompt;
};

TEST_F( SecurityProviders, TheMasterPasswordIsTheDefault )
{
   EXPECT_NE( nullptr, dynamic_cast<US_MasterPasswordProvider*>( current().data() ) );
   EXPECT_EQ( "Master Password", current()->signingLabel() );
   EXPECT_TRUE( current()->passwords()->editable() );
}

TEST_F( SecurityProviders, TheEnvironmentOverridesTheSettingAndTheInstanceIsKept )
{
   US_Settings::set_securityProvider( "keychain" );
   const auto keychain = current();
   EXPECT_NE( nullptr, dynamic_cast<US_KeychainProvider*>( keychain.data() ) );
   EXPECT_EQ( keychain, current() ) << "what sign-in obtained must still be there";

   qputenv( "US_SECURITY_PROVIDER", "master-password" );
   EXPECT_NE( nullptr, dynamic_cast<US_MasterPasswordProvider*>( current().data() ) );
}

TEST_F( SecurityProviders, ExplicitMasterPasswordIsDifferentFromInheritingTheSiteSetting )
{
   US_Settings::set_securityProvider( "directory" );
   QStringList saved = profile.mid( 0, 10 );
   ASSERT_EQ( 10, saved.size() );
   EXPECT_EQ( "directory", US_Session::securityProviderName( saved ) );
   saved << "master-password";
   EXPECT_EQ( "master-password", US_Session::securityProviderName( saved ) );
   EXPECT_EQ( "Master Password", US_Session::instance().securityProvider( saved )->signingLabel() );
   EXPECT_TRUE( US_Session::profileConfigurationError( saved ).isEmpty() );
   qputenv( "US_SECURITY_PROVIDER", "directory" );
   EXPECT_FALSE( US_Session::profileConfigurationError( saved ).isEmpty() );
   qputenv( "US_SECURITY_PROVIDER", "unregistered" );
   EXPECT_FALSE( US_Session::profileConfigurationError( profile ).isEmpty() );
   EXPECT_TRUE( US_Session::instance().securityProvider( saved )->unavailableReason().contains( "unregistered" ) );
}

TEST_F( SecurityProviders, EveryRegisteredNameGivesItsOwnProvider )
{
   EXPECT_EQ( QStringList( { "directory", "keychain", "master-password" } ), US_SecurityRegistry::names() );
   for ( const QString& name : US_SecurityRegistry::names() )
   {
      const auto provider = US_SecurityRegistry::create( name, nullptr );
      EXPECT_FALSE( provider->unavailableReason().contains( "Unknown" ) ) << name.toStdString();
      EXPECT_FALSE( provider->signingLabel().isEmpty() ) << name.toStdString();
   }
}

TEST_F( SecurityProviders, TheOfferedChoicesAreRegisteredAndTheDefaultComesFirst )
{
   const auto choices = US_SecurityRegistry::choices();
   ASSERT_EQ( 3, choices.size() );
   EXPECT_EQ( QString( "master-password" ), choices.at( 1 ).name );
   EXPECT_TRUE( choices.first().name.isEmpty() ) << "a default profile records nothing";
   for ( const auto& choice : choices.mid( 1 ) )
   {
      EXPECT_TRUE( US_SecurityRegistry::names().contains( choice.name ) ) << choice.name.toStdString();
   }
}

TEST_F( SecurityProviders, AnUnknownNameRefusesEverything )
{
   US_Settings::set_securityProvider( "smartcard" );
   US_Session::instance().storeMasterPassword( "synthetic-master" );
   QString value;
   QString error;

   EXPECT_TRUE( current()->unavailableReason().contains( "smartcard" ) );
   EXPECT_FALSE( current()->signInTo( profile, prompt ) );
   EXPECT_EQ( 0, prompt.asked );
   EXPECT_FALSE( current()->testProfile( profile, {}, {}, value, error ) );
   EXPECT_FALSE( current()->passwords()->read( Secret::Database, profile, value, error ) );
   EXPECT_EQ( Status::Unavailable, current()->reconfirm( "form", "synthetic-master", prompt ).status() );
   const auto db = current()->connect( profile );
   EXPECT_NE( IUS_DB2::OK, db->lastErrno() );
   EXPECT_TRUE( db->lastError().contains( "smartcard" ) ) << db->lastError().toStdString();
}

TEST_F( SecurityProviders, OnlyTheMasterPasswordProviderAsksForIt )
{
   EXPECT_TRUE( US_MasterPasswordProvider().signIn( prompt ) );
   EXPECT_EQ( 1, prompt.asked );
   prompt.answers = false;
   EXPECT_FALSE( US_MasterPasswordProvider().signIn( prompt ) );

   EXPECT_TRUE( US_KeychainProvider( { "unused" } ).signIn( prompt ) );
   EXPECT_EQ( 2, prompt.asked );

   IUS_Prompt other;
   EXPECT_FALSE( US_MasterPasswordProvider().signIn( other ) ) << "no way to ask is not a sign-in";
}

TEST_F( SecurityProviders, EachProviderSaysHowItsPasswordsAreKept )
{
   US_Session::instance().storeMasterPassword( "synthetic-master" );
   US_MasterPasswordProvider master;
   US_KeychainProvider       keychain( { "unused" } );
   QStringList               entry = profile;
   QString                   value;
   QString                   error;

   EXPECT_FALSE( keychain.editable() );
   ASSERT_TRUE( keychain.write( entry, "db-secret", "own-secret", error ) );
   EXPECT_EQ( profile, entry ) << "nothing is kept in the entry";

   ASSERT_TRUE( master.write( entry, "db-secret", "own-secret", error ) ) << error.toStdString();
   EXPECT_FALSE( entry.join( " " ).contains( "secret" ) );
   ASSERT_TRUE( master.read( Secret::Database, entry, value, error ) );
   EXPECT_EQ( "db-secret", value );
   ASSERT_TRUE( master.read( Secret::Person, entry, value, error ) );
   EXPECT_EQ( "own-secret", value );

   // Locked, it neither reads nor writes over what is there.
   US_SessionOverride locked( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) );
   const QStringList  saved = entry;
   EXPECT_FALSE( US_MasterPasswordProvider().write( entry, "other", "other", error ) );
   EXPECT_FALSE( US_MasterPasswordProvider().read( Secret::Database, entry, value, error ) );
   EXPECT_EQ( saved, entry );
}

TEST_F( SecurityProviders, MasterPasswordSigningConfirmsOnlyTheMasterPassword )
{
   US_Session::instance().storeMasterPassword( "synthetic-master" );
   US_MasterPasswordProvider master;

   EXPECT_TRUE( master.signingUnavailableReason().isEmpty() );
   EXPECT_EQ( "master-password", master.reconfirm( "form", "synthetic-master", prompt ).method() );
   EXPECT_EQ( Status::Refused, master.reconfirm( "form", "wrong", prompt ).status() );
}

TEST_F( SecurityProviders, UserLevelsDecideForTheResolvedActorOnly )
{
   US_LevelAuthorization levels;
   const auto            at = []( int level ) { return US_AuthenticationResult::authenticated( "h/d", 7, level ); };

   EXPECT_FALSE( levels.permits( at( 1 ), US_Permission::CreateBufferComponent ) );
   EXPECT_TRUE( levels.permits( at( 2 ), US_Permission::CreateBufferComponent ) );
   EXPECT_FALSE( levels.permits( at( 2 ), US_Permission::SelectOtherInvestigator ) );
   EXPECT_TRUE( levels.permits( at( 3 ), US_Permission::SelectOtherInvestigator ) );
   EXPECT_FALSE( levels.permits( US_AuthenticationResult::refused( "no" ), US_Permission::CreateBufferComponent ) );

   const int saved = US_Settings::us_inv_level();
   US_Settings::set_us_inv_level( 2 );
   EXPECT_FALSE( levels.offers( US_Permission::SelectOtherInvestigator ) );
   US_Settings::set_us_inv_level( 3 );
   EXPECT_TRUE( levels.offers( US_Permission::SelectOtherInvestigator ) );
   US_Settings::set_us_inv_level( saved );
}

#ifdef Q_OS_UNIX
TEST( SharedSecretTest, RefusesNonPrivateSegment )
{
   const QString name = QUuid::createUuid().toString();
   const QString path = US_SharedSecret::lockFile( name );
   ASSERT_FALSE( path.isEmpty() );
   {
      US_SharedSecret holder( name );
      ASSERT_TRUE( holder.save( "test", "fixture", 60 ) );
      const key_t key = ftok( QFile::encodeName( path ).constData(), 'U' );
      ASSERT_NE( static_cast<key_t>( -1 ), key );
      const int id = shmget( key, 0, 0 );
      struct shmid_ds info
      {
      };
      ASSERT_EQ( 0, shmctl( id, IPC_STAT, &info ) );
      info.shm_perm.mode |= 0040;
      ASSERT_EQ( 0, shmctl( id, IPC_SET, &info ) );
      US_SharedSecret second( name );
      EXPECT_FALSE( second.save( "test", "fixture", 60 ) );
      EXPECT_TRUE( holder.load( "test" ).isEmpty() );
      info.shm_perm.mode &= ~0040;
      ASSERT_EQ( 0, shmctl( id, IPC_SET, &info ) );
      EXPECT_EQ( QStringLiteral( "fixture" ), holder.load( "test" ) );
   }
   QFile::remove( path );
}

namespace
{
// Sets an environment variable for one scope.
class ScopedEnvironment
{
   public:
      ScopedEnvironment( const char* name, const QByteArray& value ) :
          name( name ),
          had( qEnvironmentVariableIsSet( name ) ),
          saved( qgetenv( name ) )
      {
         qputenv( name, value );
      }
      ~ScopedEnvironment()
      {
         had ? qputenv( name, saved ) : qunsetenv( name );
      }
      Q_DISABLE_COPY( ScopedEnvironment )

   private:
      const char*      name;
      const bool       had;
      const QByteArray saved;
};

bool onlyOwnerCanEnter( const QString& directory )
{
   const QFileInfo info( directory );
   return info.isDir() && !info.isSymLink() && info.ownerId() == geteuid() &&
          ( info.permissions() & ( QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup |
                                   QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther ) ) == 0;
}
} // namespace

TEST( SharedSecretTest, KeepsItsLockWhereOnlyThisUserCanEnter )
{
   const QString path = US_SharedSecret::lockFile( QUuid::createUuid().toString() );
   ASSERT_FALSE( path.isEmpty() );
   EXPECT_TRUE( onlyOwnerCanEnter( QFileInfo( path ).absolutePath() ) ) << qPrintable( path );
   EXPECT_FALSE( QFileInfo( path ).absolutePath() == QDir::temp().absolutePath() );
}

TEST( SharedSecretTest, PublicTempFileDoesNotBlockSharing )
{
   // Where the lock used to be, made first by someone else and readable by all.
   const QString    name = "us3test" + QUuid::createUuid().toString( QUuid::Id128 ).left( 12 );
   const QByteArray hash = QCryptographicHash::hash( name.toUtf8(), QCryptographicHash::Sha256 ).toHex();
   const QString    old =
      QDir::temp().filePath( QStringLiteral( "ultrascan-secret-%1-%2.lock" ).arg( geteuid() ).arg( QString::fromLatin1( hash ) ) );
   {
      QFile squat( old );
      ASSERT_TRUE( squat.open( QIODevice::WriteOnly ) );
      ASSERT_TRUE( squat.setPermissions( QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup |
                                         QFileDevice::ReadOther ) );
   }
   {
      US_SharedSecret first( name );
      US_SharedSecret second( name );
      EXPECT_TRUE( first.save( "alice", "synthetic", 60 ) );
      EXPECT_EQ( QStringLiteral( "synthetic" ), second.load( "alice" ) );
   }
   QFile::remove( old );
   QFile::remove( US_SharedSecret::lockFile( name ) );
}

TEST( SharedSecretTest, RefusesNonPrivateLock )
{
   const QString name = QUuid::createUuid().toString();
   const QString path = US_SharedSecret::lockFile( name );
   ASSERT_FALSE( path.isEmpty() );
   {
      QFile lock( path );
      ASSERT_TRUE( lock.open( QIODevice::WriteOnly ) );
      ASSERT_TRUE( lock.setPermissions( QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup |
                                        QFileDevice::ReadOther ) );
   }
   {
      US_SharedSecret holder( name );
      EXPECT_FALSE( holder.save( "alice", "synthetic", 60 ) );
      EXPECT_TRUE( holder.load( "alice" ).isEmpty() );
   }
   QFile::remove( path );
}

TEST( SharedSecretTest, UsesAPrivateHomeDirectoryWithoutARuntimeDirectory )
{
   QTemporaryDir home;
   QTemporaryDir open;
   ASSERT_TRUE( home.isValid() && open.isValid() );
   ASSERT_TRUE( QFile::setPermissions( open.path(),
                                       QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                                          QFileDevice::ReadOther | QFileDevice::ExeOther ) );
   ScopedEnvironment homeVariable( "HOME", QFile::encodeName( home.path() ) );
   ScopedEnvironment runtime( "XDG_RUNTIME_DIR", QFile::encodeName( open.path() ) );

   const QString     path = US_SharedSecret::lockFile( "fallback" );
   EXPECT_EQ( QDir( home.path() ).filePath( ".ultrascan/run" ), QFileInfo( path ).absolutePath() );
   EXPECT_TRUE( onlyOwnerCanEnter( QFileInfo( path ).absolutePath() ) );

   // A run directory others can enter is not used.
   ASSERT_TRUE(
      QFile::setPermissions( QFileInfo( path ).absolutePath(),
                             QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ExeOther ) );
   EXPECT_TRUE( US_SharedSecret::lockFile( "fallback" ).isEmpty() );
   US_SharedSecret refused( "fallback" );
   EXPECT_FALSE( refused.save( "alice", "synthetic", 60 ) );
}
#endif

#ifdef Q_OS_WIN
TEST( SharedSecretTest, WindowsSegmentNamesTheAccount )
{
   const QString name = US_SharedSecret::userSegment( "Network" );
   ASSERT_FALSE( name.isEmpty() );
   EXPECT_TRUE( name.startsWith( "UltraScanNetworkS-1-" ) ) << qPrintable( name );
   EXPECT_EQ( name, US_SharedSecret::userSegment( "Network" ) );
}
#endif

TEST( SharedSecretTest, HoldsOneOwnersSecretForItsTime )
{
   const QString name   = "us3test" + QUuid::createUuid().toString( QUuid::Id128 ).left( 12 );
   const QString secret = QString::fromUtf8( "pass w\xc3\xb6rd" );
   {
      US_SharedSecret first( name );
      US_SharedSecret second( name );
      EXPECT_TRUE( first.load( "alice" ).isEmpty() );
      EXPECT_TRUE( first.save( "alice", secret, 60 ) );
      EXPECT_EQ( secret, second.load( "alice" ) );
      EXPECT_TRUE( second.load( "bob" ).isEmpty() );

      EXPECT_FALSE( second.clear( "alice", "previous password" ) );
      EXPECT_EQ( secret, first.load( "alice" ) );
      second.clear( "bob" );
      EXPECT_EQ( secret, first.load( "alice" ) ) << "only its owner clears it";
      second.clear( "alice" );
      EXPECT_TRUE( first.load( "alice" ).isEmpty() );

      EXPECT_TRUE( first.save( "alice", secret, 0 ) );
      EXPECT_TRUE( second.load( "alice" ).isEmpty() ) << "expired";

      const QString longest( US_SharedSecret::Capacity, 'x' );
      EXPECT_TRUE( first.save( "alice", longest, 60 ) );
      EXPECT_EQ( longest, second.load( "alice" ) );
      EXPECT_FALSE( first.save( "alice", longest + "x", 60 ) ) << "too long to hold whole";
   }
   US_SharedSecret later( name );
   EXPECT_TRUE( later.load( "alice" ).isEmpty() ) << "gone once no program holds it";
}

TEST_F( SecurityProviders, ADirectoryAccountSendsADifferentUnguessablePersonPasswordEachTime )
{
   QStringList profile;
   for ( int i = 0; i < 10; i++ )
   {
      profile << QString::number( i );
   }
   US_DirectoryProvider provider( "us3test" + QUuid::createUuid().toString( QUuid::Id128 ).left( 12 ), 60 );
   QString              first;
   QString              second;
   QString              error;
   EXPECT_TRUE( provider.read( Secret::Person, profile, first, error ) );
   EXPECT_TRUE( provider.read( Secret::Person, profile, second, error ) );
   EXPECT_FALSE( first.isEmpty() );
   EXPECT_NE( first, second );
   EXPECT_NE( US_DirectoryProvider::noPersonPassword(), first );
}

TEST_F( SecurityProviders, ADirectorySignInWithoutAPasswordPromptSaysWhy )
{
   QStringList profile;
   for ( int i = 0; i < 10; i++ )
   {
      profile << QString::number( i );
   }
   US_DirectoryProvider provider( "us3test" + QUuid::createUuid().toString( QUuid::Id128 ).left( 12 ), 60 );
   EXPECT_FALSE( provider.signInTo( profile, prompt ) ) << "the test prompt cannot ask for a password";
   QString value;
   QString error;
   EXPECT_FALSE( provider.read( Secret::Database, profile, value, error ) );
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_NE( "You are not signed in.", error ) << "the reason sign-in failed is kept";
}

TEST_F( SecurityProviders, ConcurrentDirectoryCallsReportMissingCredentials )
{
   US_DirectoryProvider provider( QUuid::createUuid().toString() );
   auto                 writer = std::async( std::launch::async,
                             [&]
                             {
                                Prompt unavailable;
                                for ( int i = 0; i < 100; ++i )
                                {
                                   if ( provider.signInTo( profile, unavailable ) )
                                   {
                                      return false;
                                   }
                                }
                                return true;
                             } );
   for ( int i = 0; i < 100; ++i )
   {
      QString value;
      QString error;
      EXPECT_FALSE( provider.read( Secret::Database, profile, value, error ) );
      EXPECT_FALSE( error.isEmpty() );
   }
   EXPECT_TRUE( writer.get() );
}

TEST_F( SecurityProviders, AProfileChoosesItsOwnSignInMethod )
{
   qunsetenv( "US_SECURITY_PROVIDER" );
   QStringList profile;
   for ( int i = 0; i < 10; i++ )
   {
      profile << QString::number( i );
   }
   EXPECT_EQ( "Master Password", US_Session::instance().securityProvider( profile )->signingLabel() );
   profile << "directory";
   EXPECT_EQ( "Your Network Password", US_Session::instance().securityProvider( profile )->signingLabel() );
}

#ifndef Q_OS_WIN
class KeychainProvider : public SecurityProviders
{
   protected:
      QStringList script( const QByteArray& body )
      {
         QFile file( dir.filePath( "secrets" ) );
         EXPECT_TRUE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
         file.write( body );
         return { "/bin/sh", file.fileName() };
      }
      QTemporaryDir dir;
};

TEST_F( KeychainProvider, IsToldWhichPasswordForWhichProfileAndPrintsIt )
{
   US_KeychainProvider source( script( "printf '%s|%s|%s \\n' \"$1\" \"$2\" \"$3\"\n" ) );
   QString             value;
   QString             error;

   ASSERT_TRUE( source.read( Secret::Database, profile, value, error ) ) << error.toStdString();
   EXPECT_EQ( "database|db.example.invalid:3307/uslims3_lab|labdb ", value ) << "only the line ending is removed";
   ASSERT_TRUE( source.read( Secret::Person, profile, value, error ) );
   EXPECT_EQ( "person|db.example.invalid:3307/uslims3_lab|alice@example.invalid ", value );
}

TEST_F( KeychainProvider, FailsWithoutRepeatingWhatTheCommandPrinted )
{
   QString             value;
   QString             error;

   US_KeychainProvider failing( script( "echo hunter2; echo hunter2 >&2; exit 3\n" ) );
   EXPECT_FALSE( failing.read( Secret::Database, profile, value, error ) );
   EXPECT_FALSE( error.contains( "hunter2" ) );
   EXPECT_TRUE( value.isEmpty() );

   US_KeychainProvider silent( script( "exit 0\n" ) );
   EXPECT_FALSE( silent.read( Secret::Database, profile, value, error ) );
   EXPECT_TRUE( silent.read( Secret::Person, profile, value, error ) ) << "a PAM account has no person password";

   US_KeychainProvider slow( script( "sleep 5\n" ), 100 );
   EXPECT_FALSE( slow.read( Secret::Database, profile, value, error ) );
   EXPECT_FALSE( US_KeychainProvider( QStringList() ).read( Secret::Database, profile, value, error ) );
   EXPECT_FALSE( US_KeychainProvider( { dir.filePath( "missing" ) } ).read( Secret::Database, profile, value, error ) );
}
#endif
} // namespace

TEST_F( SecurityProviders, RequiredMethodConstrainsOverridesWithoutChangingAcademicDefaults )
{
   EXPECT_TRUE( US_Session::providerPolicyError( {}, "master-password" ).isEmpty() );
   EXPECT_TRUE( US_Session::providerPolicyError( "directory", "directory" ).isEmpty() );
   EXPECT_FALSE( US_Session::providerPolicyError( "directory", "master-password" ).isEmpty() );
   EXPECT_FALSE( US_Session::providerPolicyError( "unsupported", "unsupported" ).isEmpty() );
}

TEST_F( SecurityProviders, AnIncompleteProfileSaysItIsNotConfiguredWithoutAsking )
{
   US_Settings::set_defaultDB( QStringList() );
   const auto db = US_Session::instance().openDatabase( &prompt );
   ASSERT_NE( nullptr, db );
   EXPECT_NE( IUS_DB2::OK, db->lastErrno() );
   EXPECT_TRUE( db->lastError().contains( "DB not configured" ) ) << qPrintable( db->lastError() );
   EXPECT_EQ( 0, prompt.asked );
}

TEST_F( SecurityProviders, DifferentDatabaseDoesNotReuseTheActiveProvider )
{
   US_Settings::set_defaultDB( profile );
   const auto  original = current();
   QStringList proposed = profile;
   proposed[3]          = "other.example.invalid";
   EXPECT_NE( original, US_Session::instance().securityProvider( proposed ) );
   EXPECT_EQ( original, current() );
   US_Settings::set_defaultDB( proposed );
   EXPECT_NE( original, current() );
}

TEST_F( SecurityProviders, LogoutClearsTheSignedInAccountAfterProfileChanges )
{
   const QString   key = QUuid::createUuid().toString();
   US_SharedSecret held( key );
   const QString   owner = QStringList{ profile[3], profile[2], profile[1] }.join( "\n" );
   ASSERT_TRUE( held.save( owner, "synthetic", 60 ) );
   auto directory = QSharedPointer<US_DirectoryProvider>::create( key );
   US_Session::instance().setSecurityProvider( directory );
   QSharedPointer<IUS_SecurityProvider> setup;
   ASSERT_TRUE( US_Session::instance().signInForSetup( profile, prompt, setup ) );
   US_Session::instance().setSecurityProvider( {} );
   QStringList changed = profile;
   changed[3]          = "other.example.invalid";
   US_Settings::set_defaultDB( changed );
   ASSERT_NE( setup, current() );
   EXPECT_TRUE( US_Session::instance().signOut() );
   EXPECT_TRUE( held.load( owner ).isEmpty() );
}
