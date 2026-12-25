//! \file us_memory_token_store.cpp
#include "us_memory_token_store.h"

#include <QDateTime>

bool US_MemoryTokenStore::load( const QString& owner, Entry& entry, QString& )
{
   QMutexLocker lock( &mutex );
   entry = entries.value( owner );
   if ( ( !entry.isEmpty() || !entry.secret.isEmpty() ) && entry.expires <= QDateTime::currentSecsSinceEpoch() )
   {
      entries.remove( owner );
      entry = Entry();
   }
   return true;
}

bool US_MemoryTokenStore::save( const QString& owner, const Entry& entry, QString& )
{
   QMutexLocker lock( &mutex );
   entries.insert( owner, entry );
   return true;
}

bool US_MemoryTokenStore::clear( const QString& owner, const QString& expected, QString& )
{
   QMutexLocker lock( &mutex );
   if ( expected.isEmpty() || entries.value( owner ).token == expected )
   {
      entries.remove( owner );
   }
   return true;
}

bool US_MemoryTokenStore::clearAll( QString& )
{
   QMutexLocker lock( &mutex );
   entries.clear();
   return true;
}
