//! \file us_db_unit_of_work.cpp
#include "us_db_unit_of_work.h"

#include <QDebug>

namespace
{
// Server and client library error codes (mysqld_error.h, errmsg.h).
const int kLockWaitTimeout = 1205;
const int kDeadlock        = 1213;
const int kDuplicateKey    = 1062;
const int kServerGone      = 2006;
const int kServerLost      = 2013;
} // namespace

const int US_DbUnitOfWork::attempts;

US_DbUnitOfWork::US_DbUnitOfWork( IUS_DB2& db, const Operation& operation ) : db( db ), op( operation ), transaction( &db )
{
}

US_DbUnitOfWork::~US_DbUnitOfWork()
{
   rollback();
   if ( attributed )
   {
      db.rawQuery( "SET @US3_ACTING_ID = NULL, @US3_CLIENT = NULL, @US3_COORDINATED = NULL" );
      // A connection that is gone keeps nothing; any other failure leaves the
      // variables set, and the caller must not reuse the connection.
      const int code = db.lastServerErrno();
      if ( code != 0 && code != kServerLost && code != kServerGone )
      {
         qWarning() << "US_DbUnitOfWork: attribution not cleared:" << db.lastError();
      }
   }
}

bool US_DbUnitOfWork::fail( Failure kind, const QString& text )
{
   failed  = kind;
   message = text;
   return false;
}

// The last statement's error, classified.
bool US_DbUnitOfWork::fromServer( const QString& text )
{
   const int code = db.lastServerErrno();
   if ( code == kLockWaitTimeout || code == kDeadlock )
   {
      return fail( Failure::Busy, text );
   }
   return fail( Failure::Failed, text );
}

QString US_DbUnitOfWork::literal( const QString& text ) const
{
   QByteArray          from = text.toUtf8();
   QByteArray          to;
   const unsigned long n = db.mysqlEscapeString( to, from, static_cast<unsigned long>( from.size() ) );
   return "'" + QString::fromUtf8( to.left( static_cast<int>( n ) ) ) + "'";
}

bool US_DbUnitOfWork::begin()
{
   attributed           = true;
   const QString acting = op.actingPersonID > 0 ? QString::number( op.actingPersonID ) : "0";
   if ( !exec( QString( "SET @US3_ACTING_ID = %1, @US3_CLIENT = %2, @US3_COORDINATED = 1, "
                        "SESSION innodb_lock_wait_timeout = %3" )
                  .arg( acting, literal( op.client.left( 64 ) ) )
                  .arg( op.lockWaitSeconds ) ) )
   {
      return false;
   }
   QString error;
   if ( !transaction.begin( error ) )
   {
      return fromServer( error );
   }
   if ( !transaction.owns() )
   {
      return fail( Failure::Refused, "A unit of work cannot join a transaction already open" );
   }
   return true;
}

bool US_DbUnitOfWork::fetch( const QString& sql, int columns, QList<QStringList>& rows )
{
   rows.clear();
   db.rawQuery( sql );
   if ( db.lastServerErrno() != 0 )
   {
      return fromServer( db.lastError() );
   }
   while ( db.next() )
   {
      QStringList row;
      for ( int i = 0; i < columns; ++i )
      {
         row << db.value( static_cast<unsigned>( i ) ).toString();
      }
      rows << row;
   }
   return true;
}

bool US_DbUnitOfWork::lock( Lock place, const QString& sql, int columns, QList<QStringList>& rows )
{
   const int rank = static_cast<int>( place );
   if ( rank < highest )
   {
      rows.clear();
      return fail( Failure::Refused, QString( "Lock %1 taken after lock %2, out of order" ).arg( rank ).arg( highest ) );
   }
   highest = rank;
   return fetch( sql, columns, rows );
}

bool US_DbUnitOfWork::read( const QString& sql, int columns, QList<QStringList>& rows )
{
   return fetch( sql, columns, rows );
}

bool US_DbUnitOfWork::exec( const QString& sql )
{
   db.rawQuery( sql );
   if ( db.lastServerErrno() != 0 )
   {
      return fromServer( db.lastError() );
   }
   return true;
}

bool US_DbUnitOfWork::call( const QStringList& procedure )
{
   const QString name = procedure.value( 0 );
   if ( !op.procedures.contains( name ) )
   {
      return fail( Failure::Refused, QString( "%1 is not declared by %2" ).arg( name, op.kind ) );
   }
   const int status = db.statusQuery( procedure );
   if ( status == IUS_DB2::NOTPERMITTED )
   {
      return fail( Failure::NotPermitted, QString( "%1 refused: %2" ).arg( name, db.lastError() ) );
   }
   if ( status != IUS_DB2::OK )
   {
      return fromServer( QString( "%1 returned %2: %3" ).arg( name ).arg( status ).arg( db.lastError() ) );
   }
   return true;
}

bool US_DbUnitOfWork::upload( const QString& path, const QString& procedure, int id )
{
   if ( !op.procedures.contains( procedure ) )
   {
      return fail( Failure::Refused, QString( "%1 is not declared by %2" ).arg( procedure, op.kind ) );
   }
   const int status = db.writeBlobToDB( path, procedure, id );
   if ( status == IUS_DB2::NOTPERMITTED )
   {
      return fail( Failure::NotPermitted, QString( "%1 refused: %2" ).arg( procedure, db.lastError() ) );
   }
   if ( status != IUS_DB2::OK )
   {
      return fromServer( QString( "%1 returned %2: %3" ).arg( procedure ).arg( status ).arg( db.lastError() ) );
   }
   return true;
}

bool US_DbUnitOfWork::record()
{
   const QString acting = op.actingPersonID > 0 ? QString::number( op.actingPersonID ) : "NULL";
   db.rawQuery( QString( "INSERT INTO operationRecord ( operationID, kind, roots, actingPersonID, authPersonID, client, "
                         "requestSHA256 ) VALUES ( %1, %2, %3, %4, NULLIF( @US3_ID, 0 ), @US3_CLIENT, %5 )" )
                   .arg( literal( op.id.toString( QUuid::WithoutBraces ) ),
                         literal( op.kind ),
                         literal( op.roots ),
                         acting,
                         literal( QString::fromLatin1( op.requestSha256 ) ) ) );
   if ( db.lastServerErrno() == kDuplicateKey )
   {
      return fail( Failure::Duplicate, "The operation was already recorded" );
   }
   if ( db.lastServerErrno() != 0 )
   {
      return fromServer( db.lastError() );
   }
   return true;
}

bool US_DbUnitOfWork::setReceipt( const QByteArray& json )
{
   return exec( QString( "UPDATE operationRecord SET receipt = %1 WHERE operationID = %2" )
                   .arg( literal( QString::fromUtf8( json ) ), literal( op.id.toString( QUuid::WithoutBraces ) ) ) );
}

bool US_DbUnitOfWork::commit()
{
   QString error;
   if ( !transaction.commit( error ) )
   {
      const int code = db.lastServerErrno();
      if ( code == kServerLost || code == kServerGone )
      {
         // It may have committed.  The rollback that follows changes nothing
         // either way; the outcome is settled by retrying with the same ID.
         return fail( Failure::Unknown, error );
      }
      return fromServer( error );
   }
   done = true;
   return true;
}

void US_DbUnitOfWork::rollback()
{
   if ( done )
   {
      return;
   }
   done = true;
   QString error;
   if ( !transaction.rollback( error ) )
   {
      qWarning() << "US_DbUnitOfWork: rollback not confirmed:" << error;
   }
}
