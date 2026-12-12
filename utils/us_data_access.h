//! \file us_data_access.h
#ifndef US_DATA_ACCESS_H
#define US_DATA_ACCESS_H

#include <QList>
#include "us_extern.h"

//! \brief Who may list and read raw, edited, model and noise data.
//!
//! Mirrors verify_experiment_permission, verify_editData_permission,
//! verify_model_permission and verify_noise_permission, and the investigator
//! limit of the Manage Data window. Pure rules: no database access.
class US_UTIL_EXTERN US_DataAccess
{
   public:
      static const int AdminLevel = 3;    //!< Lowest user level that is an administrator

      //! \brief The signed-in person making the request.
      struct Actor
      {
            int  personID  = 0;       //!< Database person ID
            int  userLevel = 0;       //!< Database user level
            bool verified  = false;   //!< Account is activated and enabled
      };

      //! \brief Whether the actor may list the data owned by an investigator.
      //! An administrator may name any investigator; others only themselves
      //! (0 means themselves, as in the list procedures).
      static bool mayList( const Actor& actor, int investigatorID );

      //! \brief Whether the actor may read an experiment's raw and edited data.
      //! \param owners experimentPerson IDs of the experiment
      static bool mayReadExperiment( const Actor& actor, int experimentID, const QList<int>& owners );

      //! \brief Whether the actor may read an edit; edit 1 is open to any verified person.
      static bool mayReadEdit( const Actor& actor, int editID, int experimentID, const QList<int>& owners );

      //! \brief Whether the actor may read a model, or a noise of that model.
      //! \param owners modelPerson IDs of the model
      static bool mayReadModel( const Actor& actor, const QList<int>& owners );

   private:
      static bool isAdmin( const Actor& actor );
      static bool isOwner( const Actor& actor, const QList<int>& owners );
};

#endif
