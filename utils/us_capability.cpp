//! \file us_capability.cpp
#include "us_capability.h"

bool US_Capability::offers( const QString& outcome, const QList<Operation>& operations, const QList<Operation>& required )
{
   if ( outcome != "OK" )
   {
      return false;
   }
   for ( const Operation& op : required )
   {
      if ( !operations.contains( op ) )
      {
         return false;
      }
   }
   return true;
}

bool US_Capability::read( IUS_DB2* db, const QString& procedure, QString& outcome, QList<Operation>& operations )
{
   outcome.clear();
   operations.clear();
   db->resultQuery( QStringList( procedure ) );
   if ( db->lastErrno() != IUS_DB2::OK )
   {
      return false;
   }

   while ( db->next() )
   {
      outcome = db->value( 0 ).toString();
      if ( outcome == "OK" )
      {
         operations << Operation( db->value( 1 ).toString(), db->value( 2 ).toInt() );
      }
   }
   return true;
}

bool US_Capability::query( IUS_DB2* db, const QString& procedure, const QList<Operation>& required )
{
   QString          outcome;
   QList<Operation> operations;
   return read( db, procedure, outcome, operations ) && offers( outcome, operations, required );
}
