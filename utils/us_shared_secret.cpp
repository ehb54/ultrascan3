//! \file us_shared_secret.cpp
#include "us_shared_secret.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <cstring>

#ifndef Q_OS_WIN
#include <unistd.h>
#endif

namespace
{
QByteArray digest( const QString& owner )
{
   return QCryptographicHash::hash( owner.toUtf8(), QCryptographicHash::Sha256 ).toHex();
}
} // namespace

US_SharedSecret::US_SharedSecret( const QString& segment )
{
   memory.setKey( segment );
}

QString US_SharedSecret::userSegment( const QString& purpose )
{
#ifndef Q_OS_WIN
   return QString( "UltraScan%1%2" ).arg( purpose ).arg( getuid() );
#else
   return "UltraScan" + purpose;
#endif
}

void US_SharedSecret::holdForProcess()
{
   static US_SharedSecret session( userSegment( QStringLiteral( "Session" ) ) );
   static US_SharedSecret network( userSegment( QStringLiteral( "Network" ) ) );
   session.attached();
   network.attached();
}

bool US_SharedSecret::attached()
{
   if ( memory.isAttached() || memory.attach() )
   {
      return true;
   }
   if ( memory.create( sizeof( Slot ) ) )
   {
      memory.lock();
      std::memset( memory.data(), 0, sizeof( Slot ) );
      memory.unlock();
      return true;
   }
   // Another program may have created it just now.
   return memory.attach();
}

QString US_SharedSecret::load( const QString& owner )
{
   if ( !attached() || !memory.lock() )
   {
      return {};
   }
   Slot slot;
   std::memcpy( &slot, memory.constData(), sizeof( Slot ) );
   // An expired secret is wiped by whoever finds it.
   if ( slot.expires <= QDateTime::currentSecsSinceEpoch() )
   {
      std::memset( memory.data(), 0, sizeof( Slot ) );
      std::memset( &slot, 0, sizeof( Slot ) );
   }
   memory.unlock();
   slot.owner[sizeof( slot.owner ) - 1]   = '\0';
   slot.secret[sizeof( slot.secret ) - 1] = '\0';
   return digest( owner ) == slot.owner ? QString::fromUtf8( slot.secret ) : QString();
}

bool US_SharedSecret::save( const QString& owner, const QString& secret, int seconds )
{
   const QByteArray bytes = secret.toUtf8();
   if ( bytes.size() > Capacity || !attached() || !memory.lock() )
   {
      return false;
   }
   Slot             slot  = {};
   const QByteArray whose = digest( owner );
   std::memcpy( slot.owner, whose.constData(), static_cast<size_t>( whose.size() ) );
   std::memcpy( slot.secret, bytes.constData(), static_cast<size_t>( bytes.size() ) );
   slot.expires = QDateTime::currentSecsSinceEpoch() + seconds;
   std::memcpy( memory.data(), &slot, sizeof( Slot ) );
   memory.unlock();
   return true;
}

void US_SharedSecret::clear( const QString& owner )
{
   // Checked and wiped under one lock, so another program's secret saved in
   // between is not lost.
   if ( !attached() || !memory.lock() )
   {
      return;
   }
   const Slot* slot = static_cast<const Slot*>( memory.constData() );
   if ( digest( owner ) == QByteArray( slot->owner, static_cast<qsizetype>( strnlen( slot->owner, sizeof( slot->owner ) ) ) ) )
   {
      std::memset( memory.data(), 0, sizeof( Slot ) );
   }
   memory.unlock();
}
