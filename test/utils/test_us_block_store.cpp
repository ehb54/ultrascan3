//! \file test_us_block_store.cpp
// test_us_block_store.cpp - Unit tests for US_BlockStore
#include "qt_test_base.h"
#include "us_block_store.h"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

// Blocks in use at once do not overlap and start at a cache line
TEST( TestUSBlockStore, BlocksAreAlignedAndDistinct )
{
   const auto                           store = US_BlockStore::create();
   std::vector<std::shared_ptr<double>> blocks;

   for ( int ii = 0; ii < 50; ii++ )
   {
      const int count = ( ii % 2 == 0 ) ? 1001 : 77;
      blocks.push_back( store->doubles( count ) );
      EXPECT_EQ( reinterpret_cast<std::uintptr_t>( blocks.back().get() ) % 64, 0u );
      std::fill_n( blocks.back().get(), count, ii );
   }

   for ( int ii = 0; ii < 50; ii++ )
   {
      const double* block = blocks[ii].get();
      const int     count = ( ii % 2 == 0 ) ? 1001 : 77;
      EXPECT_EQ( std::count( block, block + count, ii ), count );
   }
}

// A released block serves the next request of its size, without more memory
TEST( TestUSBlockStore, ReleasedBlocksAreUsedAgain )
{
   const auto              store = US_BlockStore::create();
   std::shared_ptr<double> block = store->doubles( 1000 );
   const double*           first = block.get();
   const size_t            held  = store->bytes();
   std::shared_ptr<double> copy  = block;

   block.reset();
   EXPECT_NE( store->doubles( 1000 ).get(), first ) << "a copy still uses the block";

   copy.reset();
   EXPECT_EQ( store->doubles( 1000 ).get(), first );

   for ( int ii = 0; ii < 100000; ii++ )
   {
      store->doubles( 1000 );
   }
   EXPECT_EQ( store->bytes(), held );
}

// All blocks of several chunks come back and serve again
TEST( TestUSBlockStore, BlocksOfSeveralChunksAreAllUsedAgain )
{
   const auto                           store = US_BlockStore::create();
   const qsizetype                      count = 400000; // 10 blocks a chunk
   std::vector<std::shared_ptr<double>> blocks( 25 );
   std::vector<const double*>           first;
   std::vector<const double*>           again;

   for ( auto& block : blocks )
   {
      block = store->doubles( count );
      first.push_back( block.get() );
   }
   const size_t held = store->bytes();
   blocks.assign( blocks.size(), nullptr );

   for ( auto& block : blocks )
   {
      block = store->doubles( count );
      again.push_back( block.get() );
   }
   EXPECT_EQ( store->bytes(), held );

   std::sort( first.begin(), first.end() );
   std::sort( again.begin(), again.end() );
   EXPECT_EQ( again, first );

   for ( size_t ii = 1; ii < again.size(); ii++ )
   {
      EXPECT_GE( reinterpret_cast<std::uintptr_t>( again[ii] ) - reinterpret_cast<std::uintptr_t>( again[ii - 1] ),
                 count * sizeof( double ) );
   }
}

// The store holds whole chunks for what is in use, also for large blocks
TEST( TestUSBlockStore, HoldsNoMoreThanOnePartlyUsedChunk )
{
   const auto store = US_BlockStore::create();
   EXPECT_EQ( store->bytes(), 0u );

   const qsizetype                      count = 400000; // 3.2 MB
   std::vector<std::shared_ptr<double>> blocks;
   for ( int ii = 0; ii < 35; ii++ )
   {
      blocks.push_back( store->doubles( count ) );
      const size_t used   = blocks.size() * count * sizeof( double );
      const size_t chunks = used / US_BlockStore::CHUNK_BYTES + 2;
      EXPECT_LE( store->bytes(), used + US_BlockStore::CHUNK_BYTES + chunks * 2 * 1024 * 1024 ) << blocks.size();
   }

   const size_t held  = store->bytes();
   const auto   large = store->doubles( US_BlockStore::CHUNK_BYTES / sizeof( double ) + 1 );
   EXPECT_LE( store->bytes() - held, US_BlockStore::CHUNK_BYTES + 2 * 1024 * 1024 );
   EXPECT_NE( store->doubles( 0 ), nullptr );
}

// Blocks stay valid when the store's owner lets it go
TEST( TestUSBlockStore, BlocksKeepTheStoreAlive )
{
   auto                         store = US_BlockStore::create();
   std::weak_ptr<US_BlockStore> watch = store;
   std::shared_ptr<double>      block = store->doubles( 10 );

   store.reset();
   EXPECT_FALSE( watch.expired() );
   std::fill_n( block.get(), 10, 1.0 );

   block.reset();
   EXPECT_TRUE( watch.expired() );
}

// Threads that take and release blocks never share one
TEST( TestUSBlockStore, ConcurrentUseIsSafe )
{
   const auto               store = US_BlockStore::create();
   std::atomic<int>         errors( 0 );
   std::vector<std::thread> threads;

   for ( int tt = 0; tt < 8; tt++ )
   {
      threads.emplace_back(
         [&, tt]()
         {
            std::vector<std::shared_ptr<double>> mine( 5 );
            for ( int ii = 0; ii < 2000; ii++ )
            {
               std::shared_ptr<double>& block = mine[ii % 5];
               if ( block && std::count( block.get(), block.get() + 100, tt ) != 100 )
               {
                  errors++;
               }
               block = store->doubles( 100 );
               std::fill_n( block.get(), 100, tt );
            }
         } );
   }

   for ( std::thread& thread : threads )
   {
      thread.join();
   }
   EXPECT_EQ( errors.load(), 0 );
}
