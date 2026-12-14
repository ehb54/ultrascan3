//! \file us_gmp_assignment.cpp
#include "us_gmp_assignment.h"

#include "us_gmp_esign_status.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace
{
int idOf( const QString& label )
{
   return US_GmpEsignStatus::personIdOf( label.trimmed() );
}

//! Adds \a label unless its person is listed already.
void addOnce( QStringList& list, const QString& label )
{
   const int id = idOf( label );
   for ( const QString& l : list )
   {
      if ( id != 0 ? idOf( l ) == id : l == label )
      {
         return;
      }
   }
   list << label;
}
} // namespace

QString US_GmpAssignment::label( int personID, const QString& lastName, const QString& firstName )
{
   return QString::number( personID ) + ". " + lastName + ", " + firstName;
}

US_GmpRoleMerge US_GmpAssignment::mergeRole( const QStringList& stored, const QSet< int >& signedIDs,
                                             const std::optional< QStringList >& requested )
{
   US_GmpRoleMerge r;
   QStringList     waiting;
   for ( const QString& raw : stored )
   {
      const QString l = raw.trimmed();
      if ( l.isEmpty() )
      {
         continue;
      }
      if ( signedIDs.contains( idOf( l ) ) )
      {
         addOnce( r.names, l );
      }
      else
      {
         addOnce( waiting, l );
      }
   }
   r.complete = !r.names.isEmpty() && waiting.isEmpty();
   if ( r.complete )
   {
      return r;
   }

   QSet< int > signedHere;
   for ( const QString& l : r.names )
   {
      signedHere.insert( idOf( l ) );
   }
   QStringList add;
   for ( const QString& raw : requested.value_or( waiting ) )
   {
      const QString l = raw.trimmed();
      if ( !l.isEmpty() && !signedHere.contains( idOf( l ) ) )
      {
         addOnce( add, l );
      }
   }
   for ( const QString& l : add )
   {
      addOnce( r.names, l );
      r.toSign << l;
   }
   return r;
}

QStringList US_GmpAssignment::toSign( const QList< US_GmpRoleMerge >& roles )
{
   QStringList out;
   for ( const US_GmpRoleMerge& role : roles )
   {
      for ( const QString& l : role.toSign )
      {
         addOnce( out, l );
      }
   }
   return out;
}

QList< int > US_GmpAssignment::multipleRoles( const QList< QStringList >& roles )
{
   QSet< int > seen, twice;
   for ( const QStringList& role : roles )
   {
      QSet< int > inRole;
      for ( const QString& l : role )
      {
         const int id = idOf( l );
         if ( id != 0 )
         {
            inRole.insert( id );
         }
      }
      for ( int id : inRole )
      {
         if ( seen.contains( id ) )
         {
            twice.insert( id );
         }
         seen.insert( id );
      }
   }
   QList< int > out( twice.begin(), twice.end() );
   std::sort( out.begin(), out.end() );
   return out;
}

bool US_GmpAssignment::sameParties( const QStringList& a, const QStringList& b )
{
   QSet< int > x, y;
   for ( const QString& l : a )
   {
      x.insert( idOf( l ) );
   }
   for ( const QString& l : b )
   {
      y.insert( idOf( l ) );
   }
   return x == y;
}

QString US_GmpAssignment::changeComment( const QList< QStringList >& before, const QList< QStringList >& after )
{
   const QStringList titles = { "Operator(s) replacement:", "Reviewer(s) replacement:", "Approver(s) replacement:" };
   QStringList       parts;
   for ( int i = 0; i < titles.size(); ++i )
   {
      const QStringList b = before.value( i );
      const QStringList a = after.value( i );
      parts << titles[ i ] + ( sameParties( b, a ) ? QString( "NONE" ) : "(" + b.join( ", " ) + ") to (" + a.join( ", " ) + ")" );
   }
   return parts.join( ";" );
}

bool US_GmpAssignment::withUpdate( const QString& logJson, const QString& person, const QString& timeDate,
                                   const QString& comment, const QList< QPair< QString, QString > >& extra, QString& out )
{
   QJsonObject log;
   if ( !logJson.trimmed().isEmpty() )
   {
      const QJsonDocument doc = QJsonDocument::fromJson( logJson.toUtf8() );
      if ( !doc.isObject() )
      {
         return false;
      }
      log = doc.object();
   }
   int earlier = 0;
   for ( const QString& key : log.keys() )
   {
      if ( key.contains( "Updated by" ) )
      {
         ++earlier;
      }
   }
   QJsonObject entry;
   entry[ "Person" ]   = person;
   entry[ "timeDate" ] = timeDate;
   entry[ "Comment" ]  = comment;
   for ( const QPair< QString, QString >& e : extra )
   {
      entry[ e.first ] = e.second;
   }
   log[ QString( "Updated by (%1)" ).arg( earlier ) ] = QJsonArray{ entry };
   out = QString::fromUtf8( QJsonDocument( log ).toJson( QJsonDocument::Compact ) );
   return true;
}
