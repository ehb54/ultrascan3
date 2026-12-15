//! \file us_global.cpp
#include "us_global.h"

#include <QMutexLocker>
#include <QObject>

#include <cstddef>
#include <cstring>

#include "us_shared_segment.h"

// The layout every release and admin/shmutil use.
struct US_Global::Record
{
      QPoint current_position;
      char   passwd[PasswdBytes];
};

namespace
{
const QPoint FirstPosition( 50, 50 );
}

US_Global* US_Global::override_global = nullptr;

US_GlobalStatus::US_GlobalStatus( Operation operation, const QString& detail ) : op( operation ), diagnostic( detail )
{
}

QString US_GlobalStatus::message() const
{
   const QString limits = QObject::tr( "Close UltraScan programs you no longer need and try again; if this continues, "
                                       "ask your administrator to check the system's shared-memory limits." );
   switch ( op )
   {
      case Operation::None:
         return QString();
      case Operation::Attach:
         return QObject::tr( "UltraScan could not attach to its shared memory (%1). %2" ).arg( diagnostic, limits );
      case Operation::Create:
         return QObject::tr( "UltraScan could not create its shared memory (%1). %2" ).arg( diagnostic, limits );
      case Operation::Lock:
         return QObject::tr( "UltraScan could not lock its shared memory (%1). Try again; if this continues, "
                             "close every UltraScan program and start UltraScan again." )
            .arg( diagnostic );
      case Operation::Validate:
         return QObject::tr( "UltraScan's shared memory is not the size this version expects (%1). Close every "
                             "UltraScan program, including other versions, and try again." )
            .arg( diagnostic );
   }
   return QString();
}

US_Global::US_Global( QSharedPointer<IUS_SharedSegment> segment ) : segment( segment )
{
   static_assert( sizeof( QPoint ) == 8, "QPoint must stay two ints" );
   static_assert( offsetof( Record, current_position ) == 0, "position offset" );
   static_assert( offsetof( Record, passwd ) == 8, "password offset" );
   static_assert( sizeof( Record ) == RecordBytes, "record size" );
}

US_Global::~US_Global()
{
   segment->detach();
}

US_Global& US_Global::instance()
{
   if ( override_global != nullptr )
   {
      return *override_global;
   }
   static US_Global global(
      QSharedPointer<IUS_SharedSegment>( new US_SharedSegment( US_SharedSegment::personalName(), RecordBytes ) ) );
   return global;
}

// Attach if needed, lock, apply change to the record, unlock. The process
// mutex is always taken before the segment's lock.
template <typename Change> US_GlobalStatus US_Global::change( Change change )
{
   QMutexLocker locked( &mutex );
   QString      error;
   if ( !attached )
   {
      switch ( segment->attach( error ) )
      {
         case IUS_SharedSegment::Attach::Joined:
            started = false;
            break;
         case IUS_SharedSegment::Attach::StartedSession:
            started = true;
            break;
         case IUS_SharedSegment::Attach::AttachFailed:
            return US_GlobalStatus( US_GlobalStatus::Operation::Attach, error );
         case IUS_SharedSegment::Attach::CreateFailed:
            return US_GlobalStatus( US_GlobalStatus::Operation::Create, error );
         case IUS_SharedSegment::Attach::TooSmall:
            return US_GlobalStatus( US_GlobalStatus::Operation::Validate, error );
      }
      attached       = true;
      needs_checking = true;
   }

   if ( !segment->lock( error ) )
   {
      return US_GlobalStatus( US_GlobalStatus::Operation::Lock, error );
   }
   if ( segment->data() == nullptr || segment->size() < RecordBytes )
   {
      segment->unlock();
      return US_GlobalStatus(
         US_GlobalStatus::Operation::Validate,
         QObject::tr( "the segment holds %1 bytes; %2 are needed" ).arg( segment->size() ).arg( RecordBytes ) );
   }
   Record& record = *reinterpret_cast<Record*>( segment->data() );

   if ( needs_checking )
   {
      static const Record zero = {};
      if ( started )
      {
         // A new session does not reuse a password left by one that ended.
         record = zero;
      }
      if ( memcmp( &record, &zero, sizeof( Record ) ) == 0 )
      {
         // A new segment is zero. Whoever first finds it so sets the first
         // position; that need not be its creator, as a create whose attach
         // failed leaves the segment to the next process.
         record.current_position = FirstPosition;
      }
      needs_checking = false;
   }

   change( record );
   segment->unlock();
   return US_GlobalStatus();
}

US_GlobalStatus US_Global::acquire()
{
   return change( []( Record& ) {} );
}

US_GlobalStatus US_Global::position( QPoint& point )
{
   return change( [&point]( Record& record ) { point = record.current_position; } );
}

US_GlobalStatus US_Global::setPosition( const QPoint& point )
{
   return change( [&point]( Record& record ) { record.current_position = point; } );
}

US_GlobalStatus US_Global::movePosition( const QPoint& delta, QPoint* before )
{
   return change(
      [&delta, before]( Record& record )
      {
         if ( before != nullptr )
         {
            *before = record.current_position;
         }
         record.current_position += delta;
      } );
}

US_GlobalStatus US_Global::readPasswd( QString& password )
{
   return change( [&password]( Record& record ) { password = decodePasswd( record.passwd ); } );
}

US_GlobalStatus US_Global::writePasswd( const QString& password )
{
   return change( [&password]( Record& record ) { encodePasswd( password, record.passwd ); } );
}

void US_Global::encodePasswd( const QString& pw, char ( &field )[PasswdBytes] )
{
   const QByteArray bytes = pw.toLatin1();
   memset( field, 0, PasswdBytes );
   memcpy( field, bytes.constData(), static_cast<size_t>( qMin<qsizetype>( bytes.size(), PasswdBytes ) ) );
}

QString US_Global::decodePasswd( const char ( &field )[PasswdBytes] )
{
   // A 64-byte password fills the field with no terminator.
   return QString::fromLatin1( field, qstrnlen( field, PasswdBytes ) );
}

US_GlobalOverride::US_GlobalOverride( QSharedPointer<IUS_SharedSegment> segment ) :
    replacement( segment ),
    previous( US_Global::override_global )
{
   US_Global::override_global = &replacement;
}

US_GlobalOverride::~US_GlobalOverride()
{
   US_Global::override_global = previous;
}
