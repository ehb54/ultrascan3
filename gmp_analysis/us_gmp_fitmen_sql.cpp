//! \file us_gmp_fitmen_sql.cpp
#include "us_gmp_fitmen_sql.h"
#include "ius_db2.h"

bool US_GmpFitmenSql::busy( IUS_DB2& db )
{
   const int code = db.lastServerErrno();
   return code == lockWaitTimeout || code == deadlock;
}

QString US_GmpFitmenSql::literal( IUS_DB2& db, const QString& text )
{
   QByteArray          from = text.toUtf8();
   QByteArray          to;
   const unsigned long n = db.mysqlEscapeString( to, from, static_cast<unsigned long>( from.size() ) );
   return "'" + QString::fromUtf8( to.left( static_cast<int>( n ) ) ) + "'";
}

bool US_GmpFitmenSql::run( IUS_DB2& db, const QString& sql, QString& error )
{
   db.rawQuery( sql );
   if ( db.lastServerErrno() != 0 )
   {
      error = db.lastError();
      return false;
   }
   return true;
}

bool US_GmpFitmenSql::rows( IUS_DB2& db, const QString& sql, int columns, QList<QVariantList>& out, QString& error )
{
   out.clear();
   db.rawQuery( sql );
   if ( db.lastServerErrno() != 0 )
   {
      error = db.lastError();
      return false;
   }
   while ( db.next() )
   {
      QVariantList row;
      for ( int i = 0; i < columns; ++i )
      {
         row << db.value( static_cast<unsigned>( i ) );
      }
      out << row;
   }
   return true;
}

QString US_GmpFitmenSql::text( const QVariant& v )
{
   return v.isNull() ? QString() : v.toString();
}
