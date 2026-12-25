//! \file test_us_token_file.cpp
// The token file the person's programs share a sign-in session through, its
// private directory, and the in-memory store. No server is needed.

#include "qt_test_base.h"
#include "us_master_password_provider.h"
#include "us_memory_token_store.h"
#include "us_private_directory.h"
#include "us_session.h"
#include "us_session_token_provider.h"
#include "us_token_file.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <future>
#include <vector>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace
{
using Entry = IUS_TokenStore::Entry;

Entry entry( const QString& token, qint64 seconds = 600, const QString& secret = QStringLiteral( "synthetic" ) )
{
   Entry made;
   made.token   = token;
   made.secret  = secret;
   made.expires = QDateTime::currentSecsSinceEpoch() + seconds;
   return made;
}

// Sets an environment variable for one scope.
class ScopedEnvironment
{
   public:
      ScopedEnvironment( const char* name, const QByteArray& value ) :
          name( name ),
          had( qEnvironmentVariableIsSet( name ) ),
          saved( qgetenv( name ) )
      {
         value.isNull() ? qunsetenv( name ) : qputenv( name, value );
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

class TokenFile : public QtTestBase
{
   protected:
      void SetUp() override
      {
         ASSERT_TRUE( directory.isValid() );
         store.reset( new US_TokenFile( directory.path() ) );
      }
      QString file() const
      {
         return QDir( directory.path() ).filePath( "sessions" );
      }

      QTemporaryDir                 directory; // made for this user alone
      std::unique_ptr<US_TokenFile> store;
      QString                       error;
};

TEST_F( TokenFile, KeepsEachOwnersSessionUntilItIsCleared )
{
   ASSERT_TRUE( store->save( "alice", entry( "token-a" ), error ) ) << error.toStdString();
   ASSERT_TRUE( store->save( "bob", entry( "token-b" ), error ) );
   Entry read;
   ASSERT_TRUE( US_TokenFile( directory.path() ).load( "alice", read, error ) ) << "another program reads it";
   EXPECT_EQ( "token-a", read.token );
   EXPECT_EQ( "synthetic", read.secret );
   EXPECT_TRUE( store->clear( "alice", QString(), error ) );
   EXPECT_TRUE( store->load( "alice", read, error ) );
   EXPECT_TRUE( read.isEmpty() );
   EXPECT_TRUE( store->load( "bob", read, error ) );
   EXPECT_EQ( "token-b", read.token );
}

TEST_F( TokenFile, TheOwnerIsNotWrittenInTheFile )
{
   ASSERT_TRUE( store->save( "db.example.invalid\nlabdb\nalice-guid", entry( "token-a" ), error ) );
   QFile in( file() );
   ASSERT_TRUE( in.open( QIODevice::ReadOnly ) );
   EXPECT_FALSE( in.readAll().contains( "alice-guid" ) );
}

TEST_F( TokenFile, AnExpiredSessionIsRemovedByWhoeverReadsIt )
{
   ASSERT_TRUE( store->save( "alice", entry( "old", -1 ), error ) );
   Entry read;
   EXPECT_TRUE( store->load( "alice", read, error ) );
   EXPECT_TRUE( read.isEmpty() );
   EXPECT_FALSE( QFileInfo::exists( file() ) ) << "nothing is left behind";
}

TEST_F( TokenFile, ASignInWithoutASessionIsSharedAndExpiresAlike )
{
   ASSERT_TRUE( store->save( "alice", entry( QString(), 600, "the master password" ), error ) );
   Entry read;
   ASSERT_TRUE( US_TokenFile( directory.path() ).load( "alice", read, error ) );
   EXPECT_TRUE( read.isEmpty() ) << "no session";
   EXPECT_EQ( "the master password", read.secret );

   ASSERT_TRUE( store->save( "alice", entry( QString(), -1, "the master password" ), error ) );
   EXPECT_TRUE( store->load( "alice", read, error ) );
   EXPECT_TRUE( read.secret.isEmpty() );
   EXPECT_FALSE( QFileInfo::exists( file() ) );
}

TEST_F( TokenFile, ClearingARefusedTokenKeepsANewerSession )
{
   ASSERT_TRUE( store->save( "alice", entry( "newer" ), error ) );
   EXPECT_TRUE( store->clear( "alice", "refused", error ) );
   Entry read;
   EXPECT_TRUE( store->load( "alice", read, error ) );
   EXPECT_EQ( "newer", read.token );
}

TEST_F( TokenFile, SignOutRemovesTheFile )
{
   ASSERT_TRUE( store->save( "alice", entry( "token-a" ), error ) );
   EXPECT_TRUE( store->clearAll( error ) );
   EXPECT_FALSE( QFileInfo::exists( file() ) );
   EXPECT_TRUE( QFileInfo::exists( QDir( directory.path() ).filePath( "sessions.lock" ) ) ) << "the lock file stays";
}

TEST_F( TokenFile, ProgramsWritingAtOnceLoseNothing )
{
   std::vector<std::future<bool>> writers;
   for ( int i = 0; i < 8; i++ )
   {
      writers.push_back( std::async( std::launch::async,
                                     [this, i]
                                     {
                                        US_TokenFile own( directory.path() );
                                        QString      why;
                                        bool         ok = true;
                                        for ( int n = 0; n < 10; n++ )
                                        {
                                           ok = own.save( QString( "owner-%1-%2" ).arg( i ).arg( n ), entry( "t" ), why ) && ok;
                                        }
                                        return ok;
                                     } ) );
   }
   for ( auto& writer : writers )
   {
      EXPECT_TRUE( writer.get() );
   }
   for ( int i = 0; i < 8; i++ )
   {
      for ( int n = 0; n < 10; n++ )
      {
         Entry read;
         EXPECT_TRUE( store->load( QString( "owner-%1-%2" ).arg( i ).arg( n ), read, error ) );
         EXPECT_EQ( "t", read.token ) << i << " " << n;
      }
   }
}

#ifdef Q_OS_UNIX
TEST_F( TokenFile, TheFileIsReadableByItsOwnerOnly )
{
   ASSERT_TRUE( store->save( "alice", entry( "token-a" ), error ) );
   EXPECT_EQ( QFileDevice::ReadOwner | QFileDevice::WriteOwner,
              QFileInfo( file() ).permissions() & ( QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                                                    QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup |
                                                    QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther ) );
}

TEST_F( TokenFile, AFileOthersCanReadIsNotUsed )
{
   ASSERT_TRUE( store->save( "alice", entry( "token-a" ), error ) );
   ASSERT_TRUE( QFile::setPermissions( file(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadOther ) );
   Entry read;
   EXPECT_FALSE( store->load( "alice", read, error ) );
   EXPECT_TRUE( read.isEmpty() );
   EXPECT_FALSE( error.isEmpty() );
}

TEST_F( TokenFile, ALinkIsNotFollowed )
{
   QTemporaryDir elsewhere;
   const QString target = QDir( elsewhere.path() ).filePath( "planted" );
   {
      US_TokenFile planted( elsewhere.path() );
      ASSERT_TRUE( planted.save( "alice", entry( "planted-token" ), error ) );
      ASSERT_TRUE( QFile::rename( QDir( elsewhere.path() ).filePath( "sessions" ), target ) );
   }
   ASSERT_TRUE( QFile::link( target, file() ) );
   Entry read;
   EXPECT_FALSE( store->load( "alice", read, error ) );
   EXPECT_TRUE( read.isEmpty() );
}

TEST_F( TokenFile, AFileWithASecondNameIsNotUsed )
{
   ASSERT_TRUE( store->save( "alice", entry( "token-a" ), error ) );
   const QString second = QDir( directory.path() ).filePath( "second-name" );
   ASSERT_EQ( 0, ::link( QFile::encodeName( file() ).constData(), QFile::encodeName( second ).constData() ) );
   Entry read;
   EXPECT_FALSE( store->load( "alice", read, error ) );
}

TEST_F( TokenFile, NothingIsStoredInADirectoryOthersCanEnter )
{
   ASSERT_TRUE( QFile::setPermissions(
      directory.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ExeOther ) );
   EXPECT_TRUE( store->path().isEmpty() );
   EXPECT_FALSE( store->save( "alice", entry( "token-a" ), error ) );
   Entry read;
   EXPECT_FALSE( store->load( "alice", read, error ) );
}

TEST( PrivateDirectory, IsMadeForThisUserAlone )
{
   QTemporaryDir temp;
   ASSERT_TRUE( temp.isValid() );
   ScopedEnvironment tmpdir( "TMPDIR", QFile::encodeName( temp.path() ) );
   ScopedEnvironment runtime( "XDG_RUNTIME_DIR", QByteArray() );
   ScopedEnvironment home( "HOME", QFile::encodeName( temp.path() ) );
   const QString     made = US_PrivateDirectory::signInDirectory();
   ASSERT_FALSE( made.isEmpty() );
   EXPECT_TRUE( made.startsWith( QDir( temp.path() ).canonicalPath() ) || made.startsWith( temp.path() ) ) << made.toStdString();
   EXPECT_TRUE( US_PrivateDirectory::isPrivate( made ) );
#ifndef Q_OS_MACOS
   // A home directory several hosts share gets one directory per host.
   EXPECT_EQ( QDir( temp.path() ).filePath( ".ultrascan/run/" ), made.left( made.lastIndexOf( '/' ) + 1 ) );
#endif
}

TEST( PrivateDirectory, ADirectoryOthersCanEnterIsRefused )
{
   QTemporaryDir temp;
   ASSERT_TRUE( temp.isValid() );
   EXPECT_TRUE( US_PrivateDirectory::isPrivate( temp.path() ) );
   ASSERT_TRUE( QFile::setPermissions(
      temp.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ExeGroup ) );
   EXPECT_FALSE( US_PrivateDirectory::isPrivate( temp.path() ) );
   const QString link = temp.path() + "-link";
   ASSERT_TRUE( QFile::link( temp.path(), link ) );
   EXPECT_FALSE( US_PrivateDirectory::isPrivate( link ) );
   QFile::remove( link );
}
#endif

TEST( MemoryTokenStore, KeepsSessionsForThisProgramOnly )
{
   US_MemoryTokenStore store;
   QString             error;
   ASSERT_TRUE( store.save( "alice", entry( "token-a" ), error ) );
   Entry read;
   EXPECT_TRUE( store.load( "alice", read, error ) );
   EXPECT_EQ( "token-a", read.token );
   EXPECT_TRUE( store.clear( "alice", "other", error ) );
   EXPECT_TRUE( store.load( "alice", read, error ) );
   EXPECT_EQ( "token-a", read.token );
   ASSERT_TRUE( store.save( "bob", entry( "old", -1 ), error ) );
   EXPECT_TRUE( store.load( "bob", read, error ) );
   EXPECT_TRUE( read.isEmpty() );
}

TEST( MemoryTokenStore, ASignInWithoutASessionExpiresToo )
{
   US_MemoryTokenStore store;
   QString             error;
   ASSERT_TRUE( store.save( "alice", entry( QString(), -1, "the master password" ), error ) );
   Entry read;
   EXPECT_TRUE( store.load( "alice", read, error ) );
   EXPECT_TRUE( read.secret.isEmpty() );
}

// Records whether it was asked for the master password.
class Asking : public US_MasterPasswordPrompt
{
   public:
      bool masterPassword() override
      {
         asked++;
         return false;
      }
      int asked = 0;
};

class SessionSharing : public QtTestBase
{
   protected:
      void SetUp() override
      {
         session.reset( new US_SessionOverride( QSharedPointer<US_Session::Store>( new US_Session::MemoryStore ) ) );
         EXPECT_TRUE( US_Session::instance().storeMasterPassword( "synthetic-master" ) );
         EXPECT_TRUE( US_Session::instance().lock() );
         store.reset( new US_MemoryTokenStore );
         provider.reset(
            new US_SessionTokenProvider( QSharedPointer<US_PasswordProvider>( new US_MasterPasswordProvider ), store ) );
      }
      void TearDown() override
      {
         provider.reset();
         session.reset();
      }
      std::unique_ptr<US_SessionOverride>      session;
      QSharedPointer<IUS_TokenStore>           store;
      std::unique_ptr<US_SessionTokenProvider> provider;
      Asking                                   prompt;
      QString                                  error;
      const QStringList                        profile = { "Lab",
                                                           "labdb",
                                                           "uslims3_lab",
                                                           "db.example.invalid",
                                                           "",
                                                           "",
                                                           "alice@example.invalid",
                                                           "",
                                                           "",
                                                           "aaaaaaaa-0000-0000-0000-000000000001" };
      QString                                  owner() const
      {
         return QStringList{ profile[3], profile[2], profile[9] }.join( "\n" );
      }
};

TEST_F( SessionSharing, AnotherProgramsSessionSignsInWithoutAsking )
{
   ASSERT_TRUE( store->save( owner(), entry( "token-a", 600, "synthetic-master" ), error ) );
   EXPECT_TRUE( provider->signInTo( profile, prompt ) );
   EXPECT_EQ( 0, prompt.asked );
   EXPECT_TRUE( US_Session::instance().isUnlocked() ) << "the kept master password unlocks this program";
}

TEST_F( SessionSharing, AKeptSecretThatIsNoLongerTheMasterPasswordIsRemovedAndAsks )
{
   ASSERT_TRUE( store->save( owner(), entry( "token-a", 600, "changed-since" ), error ) );
   EXPECT_FALSE( provider->signInTo( profile, prompt ) );
   EXPECT_EQ( 1, prompt.asked );
   Entry read;
   EXPECT_TRUE( store->load( owner(), read, error ) );
   EXPECT_TRUE( read.isEmpty() );
   EXPECT_FALSE( US_Session::instance().isUnlocked() );
}

TEST_F( SessionSharing, AnotherProfilesSessionIsNotUsed )
{
   ASSERT_TRUE( store->save( "other\nserver\nperson", entry( "token-a", 600, "synthetic-master" ), error ) );
   EXPECT_FALSE( provider->signInTo( profile, prompt ) );
   EXPECT_EQ( 1, prompt.asked );
}
} // namespace
