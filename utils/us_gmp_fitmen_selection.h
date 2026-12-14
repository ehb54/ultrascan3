//! \file us_gmp_fitmen_selection.h
//! The desktop's rules for a FITMEN decision: the fit at the review settings,
//! the values written, their limits, the audit wording, the edit rewrites and
//! the models removed; and the version that ties a decision to what was
//! reviewed.
#ifndef US_GMP_FITMEN_SELECTION_H
#define US_GMP_FITMEN_SELECTION_H

#include "us_extern.h"
#include "us_gmp_fitmen_inputs.h"

#include <QByteArray>
#include <QList>
#include <QString>

//! Review settings that change the recommendation.
struct US_GmpFitmenSettings
{
      int order = US_GmpFitmenFit::defaultOrder; //!< the meniscus fit's order
};

//! The analyst's selection, as typed or picked.
struct US_GmpFitmenChoice
{
      bool   hasMeniscus = false;
      double meniscus    = 0.0;
      bool   hasBottom   = false;
      double bottom      = 0.0;
};

//! The fit of a set at given settings.
struct US_GmpFitmenReview
{
      bool              ok = false;
      QString           reason; //!< "non_square", "order" or "no_fit" when not ok
      QString           message;
      QString           mode; //!< "meniscus" or "meniscus_bottom"
      US_GmpFitmenFit2D fit2d;
      US_GmpFitmenFit3D fit3d;
      double            recommendedMeniscus = 0.0;
      double            recommendedBottom   = 0.0;
};

//! What a valid selection writes.
struct US_GmpFitmenDecision
{
      bool              ok = false;
      QString           field;   //!< on refusal: "meniscus", "bottom" or "selection"
      QString           limit;   //!< on refusal: the limit crossed
      QString           message; //!< on refusal
      bool              setMeniscus = false;
      bool              setBottom   = false;
      double            meniscus    = 0.0; //!< as written, 5 decimals
      double            bottom      = 0.0;
      QString           action; //!< "best fit selected" or "modified"
      QList<QByteArray> edits;  //!< the new profiles, as US_GmpFitmenInputs::edits
      int               retainedModelID = 0;
      QList<int>        removeModelIDs;
      QString           cleanup; //!< "removed", "bound_experiment", "not_one_to_one" or "none"
};

namespace US_GmpFitmenSelection
{
//! The fit the desktop shows for \a inputs at \a settings.
US_UTIL_EXTERN US_GmpFitmenReview   review( const US_GmpFitmenInputs& inputs, const US_GmpFitmenSettings& settings );

//! \a choice checked against every edit before anything is written.
US_UTIL_EXTERN US_GmpFitmenDecision decide( const US_GmpFitmenInputs& inputs,
                                            const US_GmpFitmenReview& review,
                                            const US_GmpFitmenChoice& choice );

//! Hex SHA-256 over the row versions and keys the decision depends on and the settings.
US_UTIL_EXTERN QByteArray           version( const US_GmpFitmenInputs& inputs, const US_GmpFitmenSettings& settings );

//! The audit target: the triple as "c / h / w".
US_UTIL_EXTERN QString              auditTriple( const QString& triple );
} // namespace US_GmpFitmenSelection

#endif
