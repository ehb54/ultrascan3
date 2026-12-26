//! \file us_memory.cpp
#include "us_memory.h"
#ifdef Q_OS_LINUX
#include <sys/sysinfo.h>
#include <unistd.h>
#endif

#ifdef Q_OS_MAC                          // Mac includes
#include <sys/types.h>
#include <sys/sysctl.h>
#include <mach/mach.h>
#include <mach/vm_statistics.h>
#include <mach/mach_types.h>
#include <mach/mach_init.h>
#include <mach/mach_host.h>
#endif
#ifndef Q_OS_WIN                         // Unix and Mac includes
#include <sys/user.h>
#else                                    // Windows includes
#include <windows.h>
#include <psapi.h>
#include <process.h>
#endif

// Get currently used memory (RSS) in kilobytes
long int US_Memory::rss_now( void )
{
   long int rssnow = 0L;

#ifdef Q_OS_LINUX       // Unix: based on /proc/$PID/stat
   // Read /proc/$pid/stat
   QFile f( "/proc/" + QString::number( getpid() ) + "/stat" );
   f.open( QIODevice::ReadOnly );
   QByteArray ba = f.read( 512 );
   f.close();

   const static long kk = sysconf( _SC_PAGESIZE ) / 1024;

   rssnow = QString( ba ).section( " ", 23, 23 ).toLong() * (long int)kk;
#endif

#ifdef Q_OS_MAC         // Mac : use task_info call
   struct task_basic_info task_stats;
   mach_msg_type_number_t inf_count = TASK_BASIC_INFO_COUNT;
   task_t   task    = current_task();

   int stat1 = task_info( task, TASK_BASIC_INFO, (task_info_t)&task_stats, &inf_count );
   if ( stat1 == KERN_SUCCESS )
   {
      rssnow  = ( (long)task_stats.resident_size + 512 ) / 1024;
   }
#endif

#ifdef Q_OS_WIN         // Windows: direct use of GetProcessMemoryInfo
   HANDLE hProcess;
   DWORD processID;
   PROCESS_MEMORY_COUNTERS pmc;
   pmc.cb       = (DWORD)sizeof( pmc );
   processID    = _getpid();

   hProcess = OpenProcess( PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
                           FALSE, processID );
   if ( hProcess != NULL )
   {
      if ( GetProcessMemoryInfo( hProcess, &pmc, sizeof( pmc ) ) )
      {
         rssnow  = ( (long)pmc.PeakWorkingSetSize + 512 ) / 1024;
      }

      CloseHandle( hProcess );
   }
#endif

   return rssnow;
}

// Update and return maximum used memory (RSS)
long int US_Memory::rss_max( long int& rssmax )
{
   rssmax = qMax( rssmax, rss_now() );

   return rssmax;
}

// Return the memory profile: used, available, total
int US_Memory::memory_profile( int* pMemA, int* pMemT, int* pMemU )
{
   int memavail = 0;
   int memtotal = 0;
   int memused  = 0;
   int memavpc  = 0;
#ifdef Q_OS_LINUX       // Unix: use free command
   QProcess qproc;
   qproc.start( "free", QStringList() << "-m" );
   qproc.waitForFinished( -1 );
   QString totmem   = QString( qproc.readAllStandardOutput() ).trimmed();
   totmem           = totmem.section( "\n", 1, 1 );
   totmem.replace( QRegularExpression( "\\s+" ), " " );
qDebug() << "  UsMEM:LINUX: totmem" << totmem;
   int fmtotal      = totmem.section( " ", 1, 1 ).toInt();
   int fmused       = totmem.section( " ", 2, 2 ).toInt();
   int fmfree       = totmem.section( " ", 3, 3 ).toInt();
   int fmbuffer     = totmem.section( " ", 5, 5 ).toInt();
   int fmcache      = totmem.section( " ", 6, 6 ).toInt();
qDebug() << "  UsMEM:LINUX: fmtotal,used,free,buffer,cache" << fmtotal << fmused
 << fmfree << fmbuffer << fmcache;
   memtotal         = fmtotal;
   memused          = qMax( fmused, ( fmtotal - fmfree - fmcache ) );
   memavail         = memtotal - memused;
#endif
#ifdef Q_OS_MAC         // Mac: use sysctl and host_statistics64()
   const double mb_bytes = ( 1024. * 1024. );
   int64_t totbytes = 0;
   size_t  totlen   = sizeof( totbytes );
   if ( sysctlbyname( "hw.memsize", &totbytes, &totlen, NULL, 0 ) != 0 )
      totbytes      = 0;
   memtotal         = qRound( (double)totbytes / mb_bytes );

   // System-wide usage, not this process's RSS: a page is in use when it is
   // active, wired down or held compressed.  Free, inactive and speculative
   // pages are all reclaimable, so they count as available.
   vm_size_t                pagesize = 0;
   vm_statistics64_data_t   vmstats;
   mach_msg_type_number_t   vm_count = HOST_VM_INFO64_COUNT;
   memused          = 0;

   if ( host_page_size( mach_host_self(), &pagesize ) == KERN_SUCCESS  &&
        host_statistics64( mach_host_self(), HOST_VM_INFO64,
                           (host_info64_t)&vmstats, &vm_count ) == KERN_SUCCESS )
   {
      const double usedbytes = (double)( vmstats.active_count
                                       + vmstats.wire_count
                                       + vmstats.compressor_page_count )
                             * (double)pagesize;
      memused       = qRound( usedbytes / mb_bytes );
   }

   memavail         = memtotal - memused;
qDebug() << "  UsMEM:Mac:  totmem" << totbytes << "memtotal" << memtotal;
#endif
#ifdef Q_OS_WIN         // Windows: direct use of GlobalMemoryStatusEx
   const double mb_bytes = ( 1024. * 1024. );
   MEMORYSTATUSEX mstatx;
   mstatx.dwLength  = sizeof( mstatx );
   long memload     = 0;
   if ( GlobalMemoryStatusEx( &mstatx ) )
   {
      memload  = (long) mstatx.dwMemoryLoad;
      memtotal = qRound( (double) mstatx.ullTotalPhys / mb_bytes );
      memavail = qRound( (double) mstatx.ullAvailPhys / mb_bytes );
      memused  = memtotal - memavail;
      memavpc  = ( memtotal > 0 ) ? qRound( memavail * 100.0 / memtotal ) : 0;
   }
   //qDebug() << "  UsMEM:Win:  mstatx.dwMemoryLoad" << mstatx.dwMemoryLoad;
   //qDebug() << "  UsMEM:Win:  mstatx.ullTotalPhys" << mstatx.ullTotalPhys;
   //qDebug() << "  UsMEM:Win:  mstatx.ullAvailPhys" << mstatx.ullAvailPhys;
   //qDebug() << "  UsMEM:Win:  gb_bytes" << gb_bytes;
   qDebug() << "  UsMEM:Win:  memload" << memload << "memavpc" << memavpc;
#endif
   qDebug() << "  UsMEM: memtotal,avail,used" << memtotal << memavail << memused;

   memavpc = ( memtotal > 0 ) ? qRound( memavail * 100.0 / memtotal ) : 0;
   if ( pMemA != NULL )
   {
      *pMemA = memavail;
   }
   if ( pMemT != NULL )
   {
      *pMemT = memtotal;
   }
   if ( pMemU != NULL )
   {
      *pMemU = memused;
   }

   return memavpc;
}

