//! \file us_data_access.cpp
#include "us_data_access.h"

bool US_DataAccess::isAdmin( const Actor& actor )
{
   return actor.verified && actor.userLevel >= AdminLevel;
}

bool US_DataAccess::isOwner( const Actor& actor, const QList<int>& owners )
{
   return actor.verified && actor.personID > 0 && owners.contains( actor.personID );
}

bool US_DataAccess::mayList( const Actor& actor, int investigatorID )
{
   if ( !actor.verified )
   {
      return false;
   }

   if ( isAdmin( actor ) )
   {
      return investigatorID > 0;
   }

   return investigatorID == 0 || investigatorID == actor.personID;
}

bool US_DataAccess::mayReadExperiment( const Actor& actor, int experimentID, const QList<int>& owners )
{
   // Experiment 1 is the shared placeholder any verified person may use.
   if ( experimentID == 1 )
   {
      return actor.verified;
   }

   return isAdmin( actor ) || isOwner( actor, owners );
}

bool US_DataAccess::mayReadEdit( const Actor& actor, int editID, int experimentID, const QList<int>& owners )
{
   if ( editID == 1 )
   {
      return actor.verified;
   }

   return mayReadExperiment( actor, experimentID, owners );
}

bool US_DataAccess::mayReadModel( const Actor& actor, const QList<int>& owners )
{
   return isAdmin( actor ) || isOwner( actor, owners );
}
