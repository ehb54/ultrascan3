//! \file us_memory_token_store.h
#ifndef US_MEMORY_TOKEN_STORE_H
#define US_MEMORY_TOKEN_STORE_H

#include <QHash>
#include <QMutex>

#include "ius_token_store.h"
#include "us_extern.h"

//! \brief A token store in this program's memory, shared with no other program.
//! For tests, and for a program that runs everything in one process.
class US_UTIL_EXTERN US_MemoryTokenStore : public IUS_TokenStore
{
   public:
      bool load( const QString& owner, Entry& entry, QString& error ) override;
      bool save( const QString& owner, const Entry& entry, QString& error ) override;
      bool clear( const QString& owner, const QString& expected, QString& error ) override;
      bool clearAll( QString& error ) override;

   private:
      QMutex                mutex;
      QHash<QString, Entry> entries;
};

#endif
