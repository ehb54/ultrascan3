//! \file test_us_security_mechanisms.cpp
// How US_Session chooses its security provider, what the master password and
// keychain providers do, and the level authorization. No server is needed.

#include "mock_us_db2.h"
#include "qt_test_base.h"
#include "us_credential_source.h"
#include "us_directory_provider.h"
#include "us_keychain_provider.h"
#include "us_level_authorization.h"
#include "us_master_password_provider.h"
#include "us_memory_token_store.h"
#include "us_security_registry.h"
#include "us_session.h"
#include "us_session_token_provider.h"
#include "us_settings.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSharedPointer>
#include <QTemporaryDir>
#include <QUuid>
#include <future>
#include <memory>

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

// The password provider behind a registered provider, which adds session tokens.
template <class Provider> Provider* credentialsOf( const QSharedPointer<IUS_SecurityProvider>& provider )
{
   auto* tokens = dynamic_cast<US_SessionTokenProvider*>( provider.data() );
   return tokens ? dynamic_cast<Provider*>( tokens->credentialProvider().data() ) : nullptr;
}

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
   EXPECT_NE( nullptr, credentialsOf<US_MasterPasswordProvider>( current() ) );
   EXPECT_EQ( "Master Password", current()->signingLabel() );
   EXPECT_TRUE( current()->passwords()->editable() );
}

TEST_F( SecurityProviders, TheEnvironmentOverridesTheSettingAndTheInstanceIsKept )
{
   US_Settings::set_securityProvider( "keychain" );
   const auto keychain = current();
   EXPECT_NE( nullptr, credentialsOf<US_KeychainProvider>( keychain ) );
   EXPECT_EQ( keychain, current() ) << "what sign-in obtained must still be there";

   qputenv( "US_SECURITY_PROVIDER", "master-password" );
   EXPECT_NE( nullptr, credentialsOf<US_MasterPasswordProvider>( current() ) );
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

TEST_F( SecurityProviders, TokenLoginRequiresACompleteProfile )
{
   auto db = current()->connect( {} );
   EXPECT_NE( IUS_DB2::OK, db->lastErrno() );
   EXPECT_TRUE( db->lastError().contains( "not configured" ) ) << db->lastError().toStdString();
   QStringList untested = profile;
   untested[9].clear();
   db = current()->connect( untested );
   EXPECT_TRUE( db->lastError().contains( "complete database profile" ) ) << db->lastError().toStdString();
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

TEST_F( SecurityProviders, AnUnknownNameCanBeCorrectedWithoutARestart )
{
   US_Settings::set_defaultDB( profile );
   US_Settings::set_securityProvider( "typo" );
   EXPECT_TRUE( current()->unavailableReason().contains( "typo" ) );

   US_Settings::set_securityProvider( "directory" );
   EXPECT_TRUE( current()->unavailableReason().isEmpty() ) << current()->unavailableReason().toStdString();
   EXPECT_EQ( "Your Server Account Password", current()->signingLabel() );
   US_Settings::set_defaultDB( QStringList() );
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

TEST_F( SecurityProviders, ADirectoryAccountSendsADifferentUnguessablePersonPasswordEachTime )
{
   QStringList profile;
   for ( int i = 0; i < 10; i++ )
   {
      profile << QString::number( i );
   }
   US_DirectoryProvider provider( 60 );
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
   US_DirectoryProvider provider( 60 );
   EXPECT_FALSE( provider.signInTo( profile, prompt ) ) << "the test prompt cannot ask for a password";
   QString value;
   QString error;
   EXPECT_FALSE( provider.read( Secret::Database, profile, value, error ) );
   EXPECT_FALSE( error.isEmpty() );
   EXPECT_NE( "You are not signed in.", error ) << "the reason sign-in failed is kept";
}

TEST_F( SecurityProviders, ConcurrentDirectoryCallsReportMissingCredentials )
{
   US_DirectoryProvider provider;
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
   EXPECT_EQ( "Your Server Account Password", US_Session::instance().securityProvider( profile )->signingLabel() );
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

// A directory provider whose server accepts one password, so its sign-in can
// be tested without one.
class AcceptingDirectory : public US_DirectoryProvider
{
   public:
      explicit AcceptingDirectory( int lifetime = Lifetime ) : US_DirectoryProvider( lifetime )
      {
      }
      int logins = 0;
      using US_DirectoryProvider::holdsPassword;

   protected:
      bool login( const QStringList&, const QString& password, QString& error, bool& rejected ) override
      {
         logins++;
         rejected = password != "synthetic";
         error    = rejected ? QStringLiteral( "Access denied" ) : QString();
         return !rejected;
      }
};

// Answers the master password prompt and the password prompt.
class Typing : public Prompt, public US_PasswordPrompt
{
   public:
      explicit Typing( QStringList typed ) : typed( std::move( typed ) )
      {
      }
      bool password( const QString&, const QString&, const QString&, QString& value ) override
      {
         passwords++;
         if ( typed.isEmpty() )
         {
            return false;
         }
         value = typed.takeFirst();
         return true;
      }
      QStringList typed;
      int         passwords = 0;
};

TEST_F( SecurityProviders, ADirectorySignInIsHeldByThisProgramOnlyUntilSignOut )
{
   auto   directory = QSharedPointer<AcceptingDirectory>::create();
   Typing typing( { "wrong", "synthetic" } );
   ASSERT_TRUE( directory->signInTo( profile, typing ) );
   EXPECT_EQ( 2, typing.passwords ) << "asked again after a rejected password";
   QString value;
   QString error;
   ASSERT_TRUE( directory->read( Secret::Database, profile, value, error ) );
   EXPECT_EQ( "synthetic", value );

   AcceptingDirectory another;
   EXPECT_FALSE( another.read( Secret::Database, profile, value, error ) ) << "another program has to ask";

   EXPECT_TRUE( directory->signInTo( profile, typing ) );
   EXPECT_EQ( 2, typing.passwords ) << "this program does not ask twice";
   EXPECT_TRUE( directory->signOut() );
   EXPECT_FALSE( directory->read( Secret::Database, profile, value, error ) ) << "wiped at sign-out";
}

TEST_F( SecurityProviders, ADirectoryPasswordIsForgottenWhenItsTimeIsUp )
{
   AcceptingDirectory directory( 0 );
   Typing             typing( { "synthetic" } );
   ASSERT_TRUE( directory.signInTo( profile, typing ) );
   QString value;
   QString error;
   EXPECT_FALSE( directory.read( Secret::Database, profile, value, error ) ) << "held for no time";
   EXPECT_FALSE( directory.holdsPassword() ) << "wiped when found expired, not at the next sign-in";
}

TEST_F( SecurityProviders, AFailedDirectorySignInSaysWhyUnlessThePersonDeclined )
{
   AcceptingDirectory directory;
   Typing             wrong( { "one", "two", "three", "four" } );
   EXPECT_FALSE( directory.signInTo( profile, wrong ) );
   EXPECT_EQ( 3, wrong.passwords ) << "three tries";
   EXPECT_EQ( "Access denied", directory.signInProblem() );

   Typing declines( {} );
   EXPECT_FALSE( directory.signInTo( profile, declines ) );
   EXPECT_TRUE( directory.signInProblem().isEmpty() ) << directory.signInProblem().toStdString();

   Typing right( { "synthetic" } );
   EXPECT_TRUE( directory.signInTo( profile, right ) );
   EXPECT_TRUE( directory.signInProblem().isEmpty() );
}

TEST_F( SecurityProviders, AFailedDirectorySignInSaysWhyThroughItsSessionTokens )
{
   const QString                  owner = QStringLiteral( "db.example.invalid:3307\nuslims3_lab\nguid" );
   QSharedPointer<IUS_TokenStore> store( new US_MemoryTokenStore );
   US_SessionTokenProvider        tokens( QSharedPointer<AcceptingDirectory>::create(), store );
   Typing                         wrong( { "one", "two", "three" } );
   EXPECT_FALSE( tokens.signInTo( profile, wrong ) );
   EXPECT_EQ( "Access denied", tokens.signInProblem() );

   Typing declines( {} );
   EXPECT_FALSE( tokens.signInTo( profile, declines ) );
   EXPECT_TRUE( tokens.signInProblem().isEmpty() ) << tokens.signInProblem().toStdString();

   // A session another program started is used without asking, so nothing failed.
   Typing unanswered( { "one", "two", "three" } );
   EXPECT_FALSE( tokens.signInTo( profile, unanswered ) );
   IUS_TokenStore::Entry entry;
   QString               error;
   entry.token   = "token";
   entry.expires = QDateTime::currentSecsSinceEpoch() + 60;
   ASSERT_TRUE( store->save( owner, entry, error ) );
   Typing unused( {} );
   EXPECT_TRUE( tokens.signInTo( profile, unused ) );
   EXPECT_EQ( 0, unused.passwords );
   EXPECT_TRUE( tokens.signInProblem().isEmpty() ) << tokens.signInProblem().toStdString();
}

TEST_F( SecurityProviders, ASetupSignInWithSessionTokensAsksOnceAndLeavesOtherSessionsAlone )
{
   const QString                  owner = QStringLiteral( "db.example.invalid:3307\nuslims3_lab\nguid" );
   QSharedPointer<IUS_TokenStore> store( new US_MemoryTokenStore );
   IUS_TokenStore::Entry          shared;
   QString                        error;
   shared.token   = "the session the open programs use";
   shared.expires = QDateTime::currentSecsSinceEpoch() + 60;
   ASSERT_TRUE( store->save( owner, shared, error ) );

   // Another database on the same server, before its test has given the person's GUID.
   QStringList setup = profile;
   setup[2]          = "uslims3_other";
   setup[9].clear();
   auto                    directory = QSharedPointer<AcceptingDirectory>::create();
   US_SessionTokenProvider tokens( directory, store );
   Typing                  typing( { "synthetic" } );
   ASSERT_TRUE( tokens.signInTo( setup, typing ) );
   // A passed test fills in the GUID; saving and becoming the default sign in again.
   setup[9] = "guid";
   EXPECT_TRUE( tokens.signInTo( setup, typing ) );
   EXPECT_TRUE( tokens.signInTo( setup, typing ) );
   EXPECT_EQ( 1, typing.passwords ) << "asked once";
   EXPECT_EQ( 1, directory->logins );

   IUS_TokenStore::Entry kept;
   ASSERT_TRUE( store->load( owner, kept, error ) );
   EXPECT_EQ( shared.token, kept.token ) << "the open programs keep their session";
   ASSERT_TRUE( store->load( QStringLiteral( "db.example.invalid:3307\nuslims3_other\nguid" ), kept, error ) );
   EXPECT_TRUE( kept.isEmpty() ) << "a setup sign-in starts no session";
}

TEST_F( SecurityProviders, ASignInThatFailsGivesTheConnectionItsReason )
{
   US_Settings::set_defaultDB( profile );
   US_Session::instance().setSecurityProvider( QSharedPointer<AcceptingDirectory>::create() );
   Typing     wrong( { "one", "two", "three" } );
   const auto db = US_Session::instance().openDatabase( &wrong );
   EXPECT_NE( IUS_DB2::OK, db->lastErrno() );
   EXPECT_TRUE( db->lastError().contains( "Access denied" ) ) << db->lastError().toStdString();
   US_Settings::set_defaultDB( QStringList() );
}

TEST_F( SecurityProviders, ASetupSignInIsKeptThroughTestSaveAndBecomingTheDefault )
{
   QStringList setup = profile;
   setup << "directory";
   Typing                               declines( {} );
   QSharedPointer<IUS_SecurityProvider> tested;
   QSharedPointer<IUS_SecurityProvider> saved;
   US_Session::instance().signInForSetup( setup, declines, tested );
   // A passed test fills in the person's GUID before the profile is saved.
   setup[9] = "guid-from-the-test";
   US_Session::instance().signInForSetup( setup, declines, saved );
   EXPECT_EQ( tested, saved ) << "saving uses the provider the test signed in";
   EXPECT_EQ( tested, US_Session::instance().securityProvider( setup ) );

   US_Settings::set_defaultDB( setup );
   EXPECT_EQ( tested, current() ) << "and so does the profile once it is the default";

   QStringList other = setup;
   other[1]          = "bob";
   EXPECT_NE( tested, US_Session::instance().securityProvider( other ) ) << "another login signs in itself";
   other     = setup;
   other[10] = "master-password";
   EXPECT_NE( tested, US_Session::instance().securityProvider( other ) ) << "and so does another method";
   US_Settings::set_defaultDB( QStringList() );
}

// Gives one scripted master password, as a headless run's environment does.
class Scripted : public US_CredentialSource
{
   public:
      bool available() const override
      {
         return true;
      }
      Outcome request( const QString&, int, QString& secret ) override
      {
         secret = QStringLiteral( "synthetic-master" );
         return Outcome::Provided;
      }
      int maxAttempts() const override
      {
         return 1;
      }
};

// A headless run beside a signed-in desktop: the shared store holds the desktop's entry.
class HeadlessBesideADesktop : public SecurityProviders
{
   protected:
      void SetUp() override
      {
         SecurityProviders::SetUp();
         hash_was = US_Settings::UltraScanPW();
         US_Settings::set_UltraScanPW( QCryptographicHash::hash( QByteArray( "synthetic-master" ), QCryptographicHash::Sha1 ) );
         // Nothing listens on port 1, so a login is tried and refused at once.
         target          = profile;
         target[3]       = "127.0.0.1:1";
         desktop.token   = "the desktop's session";
         desktop.secret  = "synthetic-master";
         desktop.expires = QDateTime::currentSecsSinceEpoch() + 600;
         QString error;
         shared.reset( new US_MemoryTokenStore );
         shared->save( owner, desktop, error );
         US_Session::instance().setTokenStore( shared );
      }
      void TearDown() override
      {
         US_Settings::set_defaultDB( QStringList() );
         US_Settings::set_UltraScanPW( hash_was );
         SecurityProviders::TearDown();
      }
      //! The run's own unlock, then its saved passwords in the profile
      void unlockAndSave()
      {
         Scripted scripted;
         ASSERT_EQ( US_Session::Result::Ok, US_Session::instance().unlock( scripted ) );
         QString error;
         ASSERT_TRUE( US_Session::instance().securityProvider( target )->passwords()->write( target, "db-secret", "own", error ) );
         US_Settings::set_defaultDB( target );
      }
      IUS_TokenStore::Entry sharedEntry()
      {
         IUS_TokenStore::Entry entry;
         QString               error;
         shared->load( owner, entry, error );
         return entry;
      }

      const QString                  owner = QStringLiteral( "127.0.0.1:1\nuslims3_lab\nguid" );
      QStringList                    target;
      IUS_TokenStore::Entry          desktop;
      QSharedPointer<IUS_TokenStore> shared;
      QByteArray                     hash_was;
};

TEST_F( HeadlessBesideADesktop, ARunThatIgnoresTheDesktopNeitherUsesNorChangesItsSignIn )
{
   US_Settings::set_defaultDB( target );
   // A provider made before the run isolates itself must not stay in use.
   const auto before = current();
   US_Session::instance().keepUnlockInProcess( US_Session::DesktopUnlock::Ignore );
   EXPECT_NE( before, current() );

   prompt.answers = false;
   EXPECT_FALSE( current()->signInTo( target, prompt ) ) << "the desktop's sign-in was taken";
   EXPECT_FALSE( US_Session::instance().isUnlocked() ) << "unlocked with the desktop's master password";
   EXPECT_EQ( 1, prompt.asked );

   unlockAndSave();
   QString value;
   QString error;
   ASSERT_TRUE( current()->passwords()->read( IUS_PasswordStore::Secret::Database, target, value, error ) );
   EXPECT_EQ( "db-secret", value ) << "its own password opens the saved one";
   const auto db = current()->connect( target );
   EXPECT_NE( IUS_DB2::OK, db->lastErrno() );
   EXPECT_FALSE( db->lastError().contains( "session" ) ) << "tried the desktop's session: " << db->lastError().toStdString();
   EXPECT_EQ( desktop.token, sharedEntry().token );

   // A profile chosen later gets the run's own store too.
   QStringList other = target;
   other[2]          = "uslims3_other";
   US_Settings::set_defaultDB( other );
   current()->connect( other );
   US_Settings::set_defaultDB( target );
   current()->connect( target );

   US_Session::instance().signOut();
   EXPECT_EQ( desktop.token, sharedEntry().token ) << "the run's sign-out ended the desktop's sign-in";
   EXPECT_EQ( desktop.secret, sharedEntry().secret );
}

TEST_F( HeadlessBesideADesktop, ASavedPasswordThatDoesNotDecryptIsNotReadAsEmpty )
{
   // No sign-in to take from another program, so the saved password is what connects.
   US_Session::instance().setTokenStore( QSharedPointer<IUS_TokenStore>( new US_MemoryTokenStore ) );
   unlockAndSave();
   const auto store = current()->passwords();
   QString    value;
   QString    error;
   ASSERT_TRUE( store->read( IUS_PasswordStore::Secret::Database, target, value, error ) );
   EXPECT_EQ( "db-secret", value );

   // Saved under another master password, as while a profile is being rewritten.
   QStringList other = target;
   other[5][0]       = other[5][0] == QChar( '0' ) ? QChar( '1' ) : QChar( '0' );
   value             = "unchanged";
   EXPECT_FALSE( store->read( IUS_PasswordStore::Secret::Database, other, value, error ) );
   EXPECT_FALSE( error.isEmpty() );
   const auto db = current()->connect( other );
   EXPECT_TRUE( db->lastError().contains( error ) ) << "a login was sent: " << db->lastError().toStdString();

   // An empty password that was saved is still read.
   QStringList empty = target;
   ASSERT_TRUE( store->write( empty, QString(), QString(), error ) );
   value = "unchanged";
   EXPECT_TRUE( store->read( IUS_PasswordStore::Secret::Database, empty, value, error ) );
   EXPECT_TRUE( value.isEmpty() );
}

TEST_F( HeadlessBesideADesktop, ARunThatAllowsTheDesktopUsesItsSignIn )
{
   US_Settings::set_defaultDB( target );
   US_Session::instance().keepUnlockInProcess( US_Session::DesktopUnlock::Allow );
   prompt.answers = false;
   EXPECT_TRUE( current()->signInTo( target, prompt ) );
   EXPECT_EQ( 0, prompt.asked );
   EXPECT_TRUE( US_Session::instance().isUnlocked() );
}

// Session tokens over a server that is scripted: reachable or not, and which email the session's person has.
class TokensWithServer : public US_SessionTokenProvider
{
   public:
      using US_SessionTokenProvider::US_SessionTokenProvider;
      bool    reachable   = true;
      bool    refuses     = false;
      QString email       = QStringLiteral( "alice@example.invalid" );
      int     connections = 0;

   protected:
      std::unique_ptr<IUS_DB2> tokenConnection( const QStringList&,
                                                const QString&,
                                                const QString&,
                                                QString& error,
                                                bool&    refused ) override
      {
         connections++;
         if ( !reachable || refuses )
         {
            refused = refuses;
            error   = refuses ? QStringLiteral( "Invalid session" ) : QStringLiteral( "Can't connect to server" );
            return nullptr;
         }
         auto* db = new ::testing::NiceMock<US_DB2_Mock>;
         ON_CALL( *db, lastErrno() ).WillByDefault( ::testing::Return( static_cast<int>( IUS_DB2::OK ) ) );
         ON_CALL( *db, next() ).WillByDefault( ::testing::Return( true ) );
         ON_CALL( *db, value( ::testing::_ ) ).WillByDefault( ::testing::Return( QVariant( email ) ) );
         return std::unique_ptr<IUS_DB2>( db );
      }
};

// Database Setup beside open programs that share a server account session for the saved profile.
class SetupBesideASession : public SecurityProviders
{
   protected:
      void SetUp() override
      {
         SecurityProviders::SetUp();
         saved = profile;
         saved << "directory";
         US_Settings::set_defaultDB( saved );
         IUS_TokenStore::Entry entry;
         QString               error;
         entry.token   = "the shared session";
         entry.expires = QDateTime::currentSecsSinceEpoch() + 600;
         store.reset( new US_MemoryTokenStore );
         store->save( owner, entry, error );
         directory = QSharedPointer<AcceptingDirectory>::create();
         directory->setDesktopAccount( "desktop", "desktop-secret" );
         tokens.reset( new TokensWithServer( directory, store ) );
         US_Session::instance().setSecurityProvider( tokens );
      }
      void TearDown() override
      {
         US_Session::instance().setSecurityProvider( {} );
         US_Settings::set_defaultDB( QStringList() );
         SecurityProviders::TearDown();
      }
      //! What Test Connection does with the form: sign in, then test
      bool test( const QStringList& form, Typing& typing, QString& guid, QString& error )
      {
         QSharedPointer<IUS_SecurityProvider> security;
         return US_Session::instance().signInForSetup( form, typing, security ) &&
                security->testProfile( form, QString(), QString(), guid, error );
      }

      const QString                      owner = QStringLiteral( "db.example.invalid:3307\nuslims3_lab\nguid" );
      QStringList                        saved;
      QSharedPointer<IUS_TokenStore>     store;
      QSharedPointer<AcceptingDirectory> directory;
      QSharedPointer<TokensWithServer>   tokens;
};

TEST_F( SetupBesideASession, TheSavedProfileIsTestedThroughItsSessionWithoutAsking )
{
   Typing  typing( { "synthetic" } );
   QString guid;
   QString error;
   EXPECT_TRUE( test( saved, typing, guid, error ) ) << error.toStdString();
   EXPECT_EQ( "guid", guid );
   EXPECT_EQ( 0, typing.passwords );
   EXPECT_EQ( 1, tokens->connections );
}

TEST_F( SetupBesideASession, AnUnreachableServerOrAnEndedSessionFailsTheTest )
{
   Typing  typing( { "synthetic" } );
   QString guid;
   QString error;
   tokens->reachable = false;
   EXPECT_FALSE( test( saved, typing, guid, error ) );
   EXPECT_TRUE( error.contains( "Can't connect" ) ) << error.toStdString();
   EXPECT_TRUE( guid.isEmpty() );

   tokens->reachable = true;
   tokens->email     = "someone.else@example.invalid";
   EXPECT_FALSE( test( saved, typing, guid, error ) ) << "the session is another person's";

   tokens->refuses = true;
   EXPECT_FALSE( test( saved, typing, guid, error ) );
   EXPECT_EQ( 0, typing.passwords );
   IUS_TokenStore::Entry entry;
   QString               ignored;
   store->load( owner, entry, ignored );
   EXPECT_TRUE( entry.isEmpty() ) << "the next test asks for the password";
}

TEST_F( SetupBesideASession, AnEditedProfileIsTestedWithThePasswordNotTheSession )
{
   for ( int field : { 1, 2, 3, 6 } )
   {
      QStringList edited = saved;
      edited[field]      = field == 3 ? "other.example.invalid:1" : "edited";
      Typing  typing( { "synthetic" } );
      QString guid;
      QString error;
      EXPECT_FALSE( test( edited, typing, guid, error ) ) << "field " << field;
      EXPECT_EQ( 1, typing.passwords ) << "field " << field;
      EXPECT_FALSE( error.contains( "not signed in" ) ) << error.toStdString();
      directory->signOut();
   }
   EXPECT_EQ( 0, tokens->connections ) << "the session of the saved profile proves nothing about another";
}

// Two programs of one person: each its own session object, one shared token store.
class TwoPrograms : public SecurityProviders
{
   protected:
      void SetUp() override
      {
         SecurityProviders::SetUp();
         old_default = profile;
         old_default << "directory";
         new_default    = old_default;
         new_default[2] = "uslims3_other";
         store.reset( new US_MemoryTokenStore );
         put( old_owner, "the old database's session" );
         put( new_owner, "the new database's session" );
         config.reset( new US_Session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) ) );
         other.reset( new US_Session( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) ) );
         config->setTokenStore( store );
         other->setTokenStore( store );
         US_Settings::set_defaultDB( old_default );
      }
      void TearDown() override
      {
         US_Settings::set_defaultDB( QStringList() );
         SecurityProviders::TearDown();
      }
      void put( const QString& owner, const QString& token )
      {
         IUS_TokenStore::Entry entry;
         QString               error;
         entry.token   = token;
         entry.expires = QDateTime::currentSecsSinceEpoch() + 600;
         store->save( owner, entry, error );
      }
      QString token( const QString& owner )
      {
         IUS_TokenStore::Entry entry;
         QString               error;
         store->load( owner, entry, error );
         return entry.token;
      }

      const QString                  old_owner = QStringLiteral( "db.example.invalid:3307\nuslims3_lab\nguid" );
      const QString                  new_owner = QStringLiteral( "db.example.invalid:3307\nuslims3_other\nguid" );
      QStringList                    old_default;
      QStringList                    new_default;
      QSharedPointer<IUS_TokenStore> store;
      std::unique_ptr<US_Session>    config; //!< Database Setup, where the default is changed
      std::unique_ptr<US_Session>    other;  //!< A program that stays open
};

TEST_F( TwoPrograms, MakingAnotherDatabaseTheDefaultEndsNoSession )
{
   Typing unanswered( {} );
   ASSERT_TRUE( other->securityProvider()->signInTo( old_default, unanswered ) );
   config->securityProvider();

   US_Settings::set_defaultDB( new_default );
   const auto now = config->securityProvider();
   EXPECT_TRUE( now->unavailableReason().isEmpty() ) << now->unavailableReason().toStdString();
   EXPECT_EQ( "the old database's session", token( old_owner ) );
   EXPECT_EQ( "the new database's session", token( new_owner ) );
   EXPECT_TRUE( other->securityProvider( old_default )->signInTo( old_default, unanswered ) );
   EXPECT_EQ( 0, unanswered.passwords ) << "the open program was signed out";
}

TEST_F( TwoPrograms, MakingAnotherDatabaseTheDefaultAfterConnectingEndsNoSession )
{
   // The connection fails without a server, but the program has used the old database.
   config->securityProvider()->connect( old_default );

   US_Settings::set_defaultDB( new_default );
   const auto now = config->securityProvider();
   EXPECT_TRUE( now->unavailableReason().isEmpty() ) << now->unavailableReason().toStdString();
   EXPECT_EQ( "the old database's session", token( old_owner ) );
   EXPECT_EQ( "the new database's session", token( new_owner ) );
}

TEST_F( TwoPrograms, SignOutEndsTheSessionOfTheDatabaseTheProgramSignedInTo )
{
   Typing unanswered( {} );
   ASSERT_TRUE( other->securityProvider()->signInTo( old_default, unanswered ) );
   // Database Setup makes another database the default while this program stays as it is.
   US_Settings::set_defaultDB( new_default );

   other->signOut();
   EXPECT_TRUE( token( old_owner ).isEmpty() ) << "its own sign-in is left";
   EXPECT_EQ( "the new database's session", token( new_owner ) );
}

TEST_F( SecurityProviders, LogoutClearsTheSignedInAccountAfterProfileChanges )
{
   auto directory = QSharedPointer<AcceptingDirectory>::create();
   US_Session::instance().setSecurityProvider( directory );
   Typing                               typing( { "synthetic" } );
   QSharedPointer<IUS_SecurityProvider> setup;
   ASSERT_TRUE( US_Session::instance().signInForSetup( profile, typing, setup ) );
   US_Session::instance().setSecurityProvider( {} );
   QStringList changed = profile;
   changed[3]          = "other.example.invalid";
   US_Settings::set_defaultDB( changed );
   ASSERT_NE( setup, current() );
   EXPECT_TRUE( US_Session::instance().signOut() );
   QString value;
   QString error;
   EXPECT_FALSE( directory->read( Secret::Database, profile, value, error ) );
}
