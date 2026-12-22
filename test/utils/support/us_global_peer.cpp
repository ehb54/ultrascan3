//! \file us_global_peer.cpp
//! A separate process for test_us_global_ipc: uses the shared record under
//! the segment name it is given, as an UltraScan program does, or as an
//! earlier release did ("legacy" commands, whose record access is copied
//! from US_Global before one process came to share one attachment).
//!
//!   us_global_peer NAME hold                 attach, print "ready ok" or "ready fail: WHY", then serve stdin:
//!                                            read | write PW | setpos X Y | quit
//!   us_global_peer NAME read                 print the record and exit
//!   us_global_peer NAME write PW             cache a password and exit
//!   us_global_peer NAME move COUNT           move the position by (1,1) COUNT times
//!   us_global_peer NAME passwords COUNT      write passwords and session locks, reading each back
//!   us_global_peer NAME legacy-hold          as hold (read | quit), the earlier release's way
//!   us_global_peer NAME legacy-read          as read, the earlier release's way
//!   us_global_peer NAME legacy-write X Y PW  write the whole record, the earlier release's way
//!   us_global_peer NAME legacy-move COUNT    move the position, the earlier release's way
//!
//! The exit code is the number of failed or mismatched operations.
#include <QCoreApplication>
#include <QSharedPointer>
#include <QStringList>
#include <QTextStream>
#include <cstring>
#include <functional>
#include <iostream>
#include <string>

#include "us3_shared_memory_test.h"
#include "us_global.h"
#include "us_session.h"
#include "us_shared_segment.h"

#ifdef Q_OS_WIN
#include <QSharedMemory>
#elif !defined( Q_OS_MACOS )
#include <sys/ipc.h>
#include <sys/shm.h>
#else
#include <QSharedMemory>
#endif

namespace
{
QTextStream out( stdout );

void        say( const QString& line )
{
   out << line << Qt::endl;
}

void printRecord( const QPoint& position, const QString& password )
{
   say( QString( "position %1 %2" ).arg( position.x() ).arg( position.y() ) );
   say( QString( "password %1" ).arg( password ) );
}

int readRecord()
{
   QPoint  position;
   QString password;
   if ( !US_Global::instance().position( position ).ok() || !US_Global::instance().readPasswd( password ).ok() )
   {
      say( "read fail" );
      return 1;
   }
   printRecord( position, password );
   return 0;
}

// The record as the earlier release copied it in and out whole.
struct LegacyRecord
{
      QPoint position;
      char   passwd[US_Global::PasswdBytes];
};

// The earlier release's access: attach (creating if absent), then copy the
// whole record in or out, locking only on the Qt backends.
class Legacy
{
   public:
      explicit Legacy( const QString& name )
      {
#if defined( Q_OS_WIN ) || defined( Q_OS_MACOS )
         memory.setKey( name );
         if ( !memory.attach() )
         {
            ok = memory.create( sizeof( LegacyRecord ) );
            if ( ok )
            {
               LegacyRecord record = {};
               record.position     = QPoint( 50, 50 );
               write( record );
            }
            return;
         }
         ok = true;
#else
         const int shmid = shmget( US3SharedMemoryTest::systemKey( name ), sizeof( LegacyRecord ), IPC_CREAT | 0600 );
         if ( shmid == -1 )
         {
            return;
         }
         struct shmid_ds info;
         shmctl( shmid, IPC_STAT, &info );
         address = shmat( shmid, nullptr, 0 );
         ok      = address != reinterpret_cast<void*>( -1 );
         if ( ok && info.shm_nattch == 0 )
         {
            LegacyRecord record = {};
            record.position     = QPoint( 50, 50 );
            write( record );
         }
#endif
      }

      LegacyRecord read()
      {
         LegacyRecord record;
#if defined( Q_OS_WIN ) || defined( Q_OS_MACOS )
         memory.lock();
         memcpy( &record, memory.data(), sizeof( record ) );
         memory.unlock();
#else
         memcpy( &record, address, sizeof( record ) );
#endif
         return record;
      }

      void write( const LegacyRecord& record )
      {
#if defined( Q_OS_WIN ) || defined( Q_OS_MACOS )
         memory.lock();
         memcpy( memory.data(), &record, sizeof( record ) );
         memory.unlock();
#else
         memcpy( address, &record, sizeof( record ) );
#endif
      }

      bool ok = false;

   private:
#if defined( Q_OS_WIN ) || defined( Q_OS_MACOS )
      QSharedMemory memory;
#else
      void* address = nullptr;
#endif
};

int legacyRead( Legacy& legacy )
{
   const LegacyRecord record = legacy.read();
   printRecord( record.position, US_Global::decodePasswd( record.passwd ) );
   return 0;
}

int serve( const std::function<int( const QStringList& )>& command )
{
   int         failures = 0;
   std::string line;
   while ( std::getline( std::cin, line ) )
   {
      const QStringList words = QString::fromStdString( line ).split( ' ', Qt::SkipEmptyParts );
      if ( words.isEmpty() )
      {
         continue;
      }
      if ( words.at( 0 ) == "quit" )
      {
         break;
      }
      failures += command( words );
      say( "done" );
   }
   return failures;
}
} // namespace

int main( int argc, char** argv )
{
   QCoreApplication  application( argc, argv );
   const QStringList args = application.arguments();
   if ( args.size() < 3 )
   {
      return 100;
   }
   const QString     name    = args.at( 1 );
   const QString     command = args.at( 2 );
   const auto        number  = [&args]( int index ) { return args.value( index ).toInt(); };

   US_GlobalOverride record( QSharedPointer<IUS_SharedSegment>( new US_SharedSegment( name, US_Global::RecordBytes ) ) );
   US_Global&        global = US_Global::instance();

   if ( command == "hold" )
   {
      const US_GlobalStatus status = global.acquire();
      const bool            ready  = status.ok();
      say( ready ? QString( "ready ok" ) : "ready fail: " + status.message() );
      return ( ready ? 0 : 1 ) + serve(
                                    [&global]( const QStringList& words )
                                    {
                                       if ( words.at( 0 ) == "read" )
                                       {
                                          return readRecord();
                                       }
                                       if ( words.at( 0 ) == "write" )
                                       {
                                          return global.writePasswd( words.value( 1 ) ).ok() ? 0 : 1;
                                       }
                                       if ( words.at( 0 ) == "setpos" )
                                       {
                                          const QPoint point( words.value( 1 ).toInt(), words.value( 2 ).toInt() );
                                          return global.setPosition( point ).ok() ? 0 : 1;
                                       }
                                       return 1;
                                    } );
   }
   if ( command == "read" )
   {
      return readRecord();
   }
   if ( command == "write" )
   {
      return global.writePasswd( args.value( 3 ) ).ok() ? 0 : 1;
   }
   if ( command == "move" )
   {
      int failures = 0;
      for ( int step = 0; step < number( 3 ); step++ )
      {
         failures += global.movePosition( QPoint( 1, 1 ) ).ok() ? 0 : 1;
      }
      return failures;
   }
   if ( command == "passwords" )
   {
      // Synthetic passwords only; a lock goes through the session, as a person's would.
      int failures = 0;
      for ( int step = 0; step < number( 3 ); step++ )
      {
         const QString written = QString( "synthetic-%1" ).arg( step );
         QString       read;
         if ( !global.writePasswd( written ).ok() || !global.readPasswd( read ).ok() || read != written )
         {
            failures++;
         }
         if ( !US_Session::instance().lock() || !global.readPasswd( read ).ok() || !read.isEmpty() )
         {
            failures++;
         }
      }
      return failures;
   }

   Legacy legacy( name );
   if ( !legacy.ok )
   {
      say( "legacy fail" );
      return 1;
   }
   if ( command == "legacy-hold" )
   {
      say( "ready ok" );
      return serve( [&legacy]( const QStringList& words ) { return words.at( 0 ) == "read" ? legacyRead( legacy ) : 1; } );
   }
   if ( command == "legacy-read" )
   {
      return legacyRead( legacy );
   }
   if ( command == "legacy-write" )
   {
      LegacyRecord record = {};
      record.position     = QPoint( number( 3 ), number( 4 ) );
      US_Global::encodePasswd( args.value( 5 ), record.passwd );
      legacy.write( record );
      return 0;
   }
   if ( command == "legacy-move" )
   {
      for ( int step = 0; step < number( 3 ); step++ )
      {
         LegacyRecord record = legacy.read();
         record.position += QPoint( 1, 1 );
         legacy.write( record );
      }
      return 0;
   }
   return 100;
}
