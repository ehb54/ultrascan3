//! \file us_block_store.cpp
#include "us_block_store.h"

#include <algorithm>
#include <new>

#ifdef Q_OS_LINUX
#include <sys/mman.h>
#endif

// Chunks start at, and hold whole numbers of, huge pages (x86-64, AArch64)
static constexpr size_t CHUNK_ALIGN = 2 * 1024 * 1024;

// Blocks start at a cache line
static constexpr size_t BLOCK_ALIGN = 64;

static size_t           round_up( size_t value, size_t unit )
{
   return ( value + unit - 1 ) / unit * unit;
}

std::shared_ptr<US_BlockStore> US_BlockStore::create()
{
   return std::shared_ptr<US_BlockStore>( new US_BlockStore );
}

US_BlockStore::~US_BlockStore()
{
   for ( void* chunk : chunks )
   {
      ::operator delete( chunk, std::align_val_t( CHUNK_ALIGN ) );
   }
}

// A block:  a released one of this size, or the next one of a chunk
std::shared_ptr<double> US_BlockStore::doubles( qsizetype count )
{
   const size_t size  = round_up( static_cast<size_t>( std::max( count, (qsizetype) 1 ) ) * sizeof( double ), BLOCK_ALIGN );
   double*      block = nullptr;
   {
      QMutexLocker locker( &mutex );
      Shelf&       shelf = shelves[size];

      if ( !shelf.free.empty() )
      {
         block = shelf.free.back();
         shelf.free.pop_back();
      }
      else
      {
         if ( shelf.left == 0 )
         {
            const size_t nblocks = std::max( CHUNK_BYTES / size, (size_t) 1 );
            const size_t nbytes  = round_up( nblocks * size, CHUNK_ALIGN );
            // Room for every block to come back, so that release() need not
            //  allocate.  Nothing has changed yet if this or the chunk fails
            shelf.free.reserve( shelf.made + nblocks );
            chunks.reserve( chunks.size() + 1 );
            void* chunk = ::operator new( nbytes, std::align_val_t( CHUNK_ALIGN ) );
            chunks.push_back( chunk );
#ifdef MADV_HUGEPAGE
            // One page fault for each 2 MB, also where the system gives huge
            //  pages on request only (no matter if it refuses)
            madvise( chunk, nbytes, MADV_HUGEPAGE );
#endif
            held += nbytes;
            shelf.next = static_cast<char*>( chunk );
            shelf.left = nblocks;
            shelf.made += nblocks;
         }

         block = reinterpret_cast<double*>( shelf.next );
         shelf.next += size;
         shelf.left--;
      }
   }

   return std::shared_ptr<double>( block, [store = shared_from_this(), size]( double* ptr ) { store->release( ptr, size ); } );
}

// The shelf exists and has room:  a deleter must not throw
void US_BlockStore::release( double* block, size_t size ) noexcept
{
   QMutexLocker locker( &mutex );
   shelves.find( size )->second.free.push_back( block );
}

size_t US_BlockStore::bytes() const
{
   QMutexLocker locker( &mutex );
   return held;
}
