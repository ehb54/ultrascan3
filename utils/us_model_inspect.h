//! \file us_model_inspect.h
//! \brief Browse, inspect and summarize a range of saved models, without windows.
#ifndef US_MODEL_INSPECT_H
#define US_MODEL_INSPECT_H

#include "ius_db2.h"
#include "us_calc_types.h"
#include "us_extern.h"
#include "us_model.h"

#include <QString>
#include <QVector>

//! Read-only model operations shared by the desktop and plugins.
//!
//! The actor is the verified person making the request.  Every operation
//! applies model_access_allowed() to the actor before it returns anything,
//! whatever account the connection uses.  A refused model and a missing
//! model give the same error.
namespace US_ModelInspect
{
//! The person making the request, as the caller knows them; the caller has already verified them.
struct Actor
{
      int  person_id  = 0;     //!< people.personID; 0 means no person
      int  user_level = 0;     //!< people.userlevel
      bool activated  = true;  //!< people.activated
      bool enabled    = true;  //!< people.account_enabled
};

//! Why an operation returned no result.
enum class Error
{
   None,
   NotAvailable, //!< The model does not exist or the actor may not see it
   NotConnected, //!< No database connection
   Database,     //!< A query failed
   LoadFailed,   //!< The stored model could not be loaded
   InvalidInput  //!< The request is malformed
};

//! What the rule needs to know about the actor (people table).
struct ActorFacts
{
      bool found          = false; //!< A person with that GUID exists
      int  person_id      = 0;
      int  user_level     = 0;     //!< people.userlevel
      bool activated      = false;
      bool enabled        = true;  //!< account_enabled
};

//! What the rule needs to know about a model.
struct ModelFacts
{
      bool exists        = false;
      bool owned_by_actor = false; //!< A modelPerson row links the actor
};

//! The access rule of verify_model_permission (us3_model_procs.sql), after the
//! account checks of check_user: the person must exist, be activated and
//! enabled, and have user level 2 or more; an administrator (level 3) may see
//! any existing model, anyone else only a model they own.  Passwords are the
//! caller's concern.
US_UTIL_EXTERN bool model_access_allowed( const ActorFacts& actor, const ModelFacts& model );

//! The user level that counts as administrator in the procedures.
constexpr int admin_level = 3;

//! The rule's view of the actor.
US_UTIL_EXTERN ActorFacts actor_facts( const Actor& actor );

//! The shared check: true only when the actor may see model_id.
//! \param error Set when the check could not run (not for a refusal).
US_UTIL_EXTERN Error check_model_access( IUS_DB2* db, const Actor& actor, int model_id, QString& error );

//! One row of the model list (get_model_desc).
struct ModelListEntry
{
      int     model_id        = 0;
      QString model_guid;
      QString description;
      double  variance        = 0.0;
      double  meniscus        = 0.0;
      QString edit_guid;
      int     edited_data_id  = 0;
      QString last_updated_utc;
      QString checksum;
      qint64  size            = 0;
};

//! The result of list_models.
struct ModelList
{
      Error                  error = Error::None;
      QString                error_detail;
      QVector<ModelListEntry> models; //!< Newest first, as get_model_desc returns them
};

//! The models a person owns, as the Manage Models window lists them.
//!
//! \param owner_id  An administrator may name any person, or 0 for every
//!                  model.  Anyone else may name only themselves, or 0,
//!                  which means themselves.  A request for another person's
//!                  models is NotAvailable.
//! No models gives an empty list, not an error.
US_UTIL_EXTERN ModelList list_models( IUS_DB2* db, const Actor& actor, int owner_id );

//! What a saved model is.
struct ModelSummary
{
      int     model_id        = 0;     //!< 0 for a model read from a file
      QString model_guid;
      QString edit_guid;
      QString description;
      QString data_description;
      double  variance        = 0.0;
      double  meniscus        = 0.0;
      QString time_created;
      int     component_count = 0;
      //! The model is a Monte Carlo analysis stored as one record holding every
      //! iteration; the components below are the composite of those iterations
      //! (US_Calc::mc_composite), never a single iteration.
      bool    monte_carlo     = false;
      int     iteration_count = 0;     //!< Iterations in the stored record (Monte Carlo only)
};

//! Concentration-weighted means of a whole model, in model units.
struct ModelMeansView
{
      double  total_signal = 0.0;
      bool    defined      = false; //!< False when the total is zero or not finite
      double  s            = qQNaN();  //!< seconds
      double  D            = qQNaN();  //!< cm^2/s
      double  mw           = qQNaN();  //!< g/mol (Da)
      double  f_f0         = qQNaN();  //!< no unit
      double  vbar20       = qQNaN();  //!< mL/g
};

//! The result of inspect_model.
struct ModelInspection
{
      Error                         error = Error::None;
      QString                       error_detail;
      ModelSummary                  model;
      ModelMeansView                means;
      QVector<US_Calc::Diagnostic>  diagnostics;
      US_Calc::AlgorithmVersion     algorithm;
};

//! Loads one model and reports what it is and its weighted means.
US_UTIL_EXTERN ModelInspection inspect_model( IUS_DB2* db, const Actor& actor, int model_id );

//! The signal fraction of a model in a range.
//!
//! The range bounds are in report units and the mean is in model units; both
//! units are named in the result.  The fraction is a share of the model's
//! signal concentration, not a purity or an aggregate percentage.
struct RangeInspection
{
      Error                         error = Error::None;
      QString                       error_detail;
      ModelSummary                  model;

      QString                       quantity;     //!< "s", "D", "MW" or "f/f0"
      double                        low  = 0.0;   //!< Bound, in bounds_unit
      double                        high = 0.0;
      QString                       bounds_unit;  //!< Report unit of the bounds
      QString                       mean_unit;    //!< Model unit of within_range_mean

      int                           selected_count = 0;
      double                        total_signal   = 0.0; //!< Signal concentration of the whole model
      double                        range_signal   = 0.0; //!< Signal concentration inside the range
      //! 100 * range / total; meaningful only when signal_fraction_defined.
      double                        signal_fraction_percent = qQNaN();
      bool                          signal_fraction_defined = false;
      //! Signal-weighted mean of the quantity inside the range, in mean_unit;
      //! meaningful only when within_range_mean_defined.
      double                        within_range_mean         = qQNaN();
      bool                          within_range_mean_defined = false;

      QVector<US_Calc::Diagnostic>  diagnostics;
      US_Calc::AlgorithmVersion     algorithm;
};

//! The signal fraction and weighted mean of one saved model in a range.
//! A vbar range is not supported and gives a diagnostic and no numbers.
US_UTIL_EXTERN RangeInspection inspect_range( IUS_DB2* db, const Actor& actor, int model_id, const US_Calc::Range& range );

//! The calculation on a loaded model, with no database or access check.
//! inspect_range calls it; so do tests that read a model from a file.
US_UTIL_EXTERN RangeInspection summarize_range( const US_Model& model, const US_Calc::Range& range );

//! The identity of a loaded model, with no database or access check.
US_UTIL_EXTERN ModelInspection summarize_model( const US_Model& model );

//! The report unit of a quantity's range bounds ("S", "1e-7 cm^2/s", "kDa", "").
US_UTIL_EXTERN QString bounds_unit( US_Calc::Quantity quantity );

//! The model unit of a quantity ("s", "cm^2/s", "Da", "").
US_UTIL_EXTERN QString model_unit( US_Calc::Quantity quantity );
} // namespace US_ModelInspect

#endif
