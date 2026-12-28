//! \file us_gmp_fitmen_result.h
//! The outcome of a FITMEN preview or apply, as the program reports it.
#ifndef US_GMP_FITMEN_RESULT_H
#define US_GMP_FITMEN_RESULT_H

#include "us_extern.h"
#include <QByteArray>
#include <QJsonObject>
#include <QString>

//! What happened.  Each has the program's exit code, as us_gmp_sign's.
enum class US_GmpFitmenOutcome
{
   Completed,     //!< 0: done, including a retry of a completed apply
   Busy,          //!< 2: locked; retry
   Conflict,      //!< 3: what was reviewed changed, or an operation ID reused for another request
   NotEligible,   //!< 4: this person may not do this now
   Invalid,       //!< 5: malformed input or a refused selection
   Failed,        //!< 6: nothing was committed; retry
   OutcomeUnknown //!< 7: whether it committed is unknown; retry with the same operation ID
};

struct US_UTIL_EXTERN US_GmpFitmenResult
{
      US_GmpFitmenOutcome       outcome = US_GmpFitmenOutcome::Failed;
      QString                   reason;  //!< such as "changed"; empty when there is none
      QString                   message; //!< for people
      QJsonObject               data;    //!< the preview, the committed values, or a refusal's field and limit

      static US_GmpFitmenResult make( US_GmpFitmenOutcome outcome,
                                      const QString&      reason,
                                      const QString&      message,
                                      const QJsonObject&  data = QJsonObject() );
      static QString            outcomeText( US_GmpFitmenOutcome outcome );
      static int                exitCode( US_GmpFitmenOutcome outcome );
      int                       exitCode() const
      {
         return exitCode( outcome );
      }

      //! {"result", "reason", "message", ...data}, compact.  Also the receipt an operation record keeps.
      QByteArray  toJson() const;
      static bool fromJson( const QByteArray& json, US_GmpFitmenResult& result );
};

#endif
