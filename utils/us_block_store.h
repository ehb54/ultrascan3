//! \file us_block_store.h
#ifndef US_BLOCK_STORE_H
#define US_BLOCK_STORE_H

#include <QtCore>
#include <map>
#include <memory>
#include <vector>

#include "us_extern.h"

//! \brief Memory for many blocks of readings of a few sizes, shared by the
//!        threads of a fit
//!
//! A fit keeps thousands of simulations of the same size.  Taken one by one
//! from the heap by many threads, they make the system extend the address
//! space in tiny steps, which it does for one thread at a time.  Here they
//! are cut from large chunks.  A released block is used again for the next
//! one of its size;  the chunks go back to the system with the store, which
//! the blocks keep alive.  So the store takes no more than the most blocks
//! in use at once, for each size at most one partly used chunk, and in each
//! chunk less than 2 MB that hold no whole block.
//!
//! All methods are thread-safe.
class US_UTIL_EXTERN US_BlockStore : public std::enable_shared_from_this<US_BlockStore>
{
   public:
      //! \brief Create an empty store
      static std::shared_ptr<US_BlockStore> create();

      ~US_BlockStore();
      US_BlockStore( const US_BlockStore& )                     = delete;
      US_BlockStore&          operator=( const US_BlockStore& ) = delete;

      //! \brief A block for a number of doubles, not initialized
      //! \param count  Number of doubles
      //! \returns      The block;  it returns to the store with its last copy
      std::shared_ptr<double> doubles( qsizetype count );

      //! \brief Bytes of the chunks the store holds
      size_t                  bytes() const;

      //! \brief Bytes of a chunk (of a single block, if that is larger)
      static constexpr size_t CHUNK_BYTES = 32 * 1024 * 1024;

   private:
      US_BlockStore() = default;

      void release( double* block, size_t size ) noexcept;

      // Blocks of one size
      struct Shelf
      {
            std::vector<double*> free;           // Released blocks
            char*                next = nullptr; // Unused rest of the newest chunk
            size_t               left = 0;       // Blocks in that rest
            size_t               made = 0;       // Blocks of all its chunks
      };

      mutable QMutex          mutex;
      std::map<size_t, Shelf> shelves; // By block bytes
      std::vector<void*>      chunks;
      size_t                  held = 0;
};
#endif
