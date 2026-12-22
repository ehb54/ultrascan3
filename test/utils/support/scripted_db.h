//! \file scripted_db.h
// A mock connection that answers each procedure with canned rows or statuses and records the calls.
#ifndef SCRIPTED_DB_H
#define SCRIPTED_DB_H

#include <gmock/gmock.h>

#include "mock_us_db2.h"

#include <QMap>
#include <QSet>
#include <QStringList>
#include <QVariantList>

namespace scripted_db
{
inline ::testing::Matcher<const QStringList&> anyArgs()
{
   return ::testing::Matcher<const QStringList&>( ::testing::_ );
}

using Rows = QList<QVariantList>;

class Script
{
   public:
      ::testing::NiceMock<US_DB2_Mock> db;
      QMap<QString, Rows>              rows;
      QMap<QString, int>               statuses;  //!< A status other than OK for a status procedure
      QMap<QString, int>               functions; //!< The ID a function returns; default 5
      QSet<QString>                    failing;   //!< Procedures whose call fails outright
      QSet<QString>                    noRows;    //!< Procedures that answer with no rows
      QList<QStringList>               sent;
      int                              insertID{ 41 };

      Script()
      {
         using ::testing::_;
         const auto run = [this]( const QStringList& a )
         {
            sent << a;
            current = a.value( 0 );
            pos     = -1;
         };
         ON_CALL( db, resultQuery( anyArgs() ) ).WillByDefault( run );
         ON_CALL( db, query( anyArgs() ) ).WillByDefault( run );
         ON_CALL( db, statusQuery( anyArgs() ) )
            .WillByDefault(
               [this]( const QStringList& a )
               {
                  sent << a;
                  current = a.value( 0 );
                  return statuses.value( current, static_cast<int>( IUS_DB2::OK ) );
               } );
         ON_CALL( db, functionQuery( anyArgs() ) )
            .WillByDefault(
               [this]( const QStringList& a )
               {
                  sent << a;
                  current = a.value( 0 );
                  return functions.value( current, 5 );
               } );
         ON_CALL( db, lastInsertID() ).WillByDefault( [this]() { return insertID; } );
         ON_CALL( db, lastErrno() )
            .WillByDefault(
               [this]()
               {
                  return failing.contains( current )  ? static_cast<int>( IUS_DB2::DBERROR )
                         : noRows.contains( current ) ? static_cast<int>( IUS_DB2::NOROWS )
                                                      : static_cast<int>( IUS_DB2::OK );
               } );
         ON_CALL( db, lastError() ).WillByDefault( ::testing::Return( QString( "database said no" ) ) );
         ON_CALL( db, next() ).WillByDefault( [this]() { return ++pos < rows.value( current ).size(); } );
         ON_CALL( db, value( _ ) )
            .WillByDefault( [this]( unsigned i ) { return rows.value( current ).value( pos ).value( static_cast<int>( i ) ); } );
      }

      QStringList names() const
      {
         QStringList out;
         for ( const QStringList& a : sent )
         {
            out << a.value( 0 );
         }
         return out;
      }

      QStringList call( const QString& name ) const
      {
         for ( const QStringList& a : sent )
         {
            if ( a.value( 0 ) == name )
            {
               return a;
            }
         }
         return QStringList();
      }

      bool called( const QString& name ) const
      {
         return !call( name ).isEmpty();
      }

   private:
      QString current;
      int     pos{ -1 };
};
} // namespace scripted_db
#endif
