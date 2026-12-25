//! \file us_gmp_sign_result.h
//! The outcome of a signing request, as the signing program reports it.
#ifndef US_GMP_SIGN_RESULT_H
#define US_GMP_SIGN_RESULT_H

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>

//! What happened to a request.  Each has the program's exit code.
enum class US_GmpOutcome
{
   Completed,      //!< 0: signed, including a retry of a completed request
   Busy,           //!< 2: the run is locked or being regenerated; retry
   Conflict,       //!< 3: what the signer reviewed changed; reopen the report
   NotEligible,    //!< 4: this person may not sign now
   Invalid,        //!< 5: malformed input, or a different request under the same operation ID
   Failed,         //!< 6: nothing was committed; retry
   OutcomeUnknown  //!< 7: whether it committed is unknown; retry, which finds it if it did
};

//! The result and reason a request ended with, and on completion what it signed.
struct US_GmpSignResult
{
   US_GmpOutcome outcome = US_GmpOutcome::Failed;
   QString       reason;        //!< such as "pdf_changed"; empty when there is none
   QString       message;       //!< for people; never holds a comment or password
   QDateTime     signedAt;      //!< the recorded signing time (UTC), when there is one
   bool          allSigned    = false;
   int           nextSignerID = 0; //!< the person to sign next, or 0
   QStringList   toSign;           //!< after a reassignment: who signs, in order; else empty

   static US_GmpSignResult make( US_GmpOutcome outcome, const QString& reason, const QString& message );

   //! "completed", "busy", "conflict", "not_eligible", "invalid", "failed" or "outcome_unknown".
   static QString outcomeText( US_GmpOutcome outcome );

   //! The program's exit code for \a outcome.
   static int exitCode( US_GmpOutcome outcome );

   int exitCode() const { return exitCode( outcome ); }

   //! The program's output: result, reason, message, signed_at, all_signed
   //! and next_signer_id, compact, plus to_sign when it is not empty.  signed_at and next_signer_id are null
   //! when there is none.  This is also the receipt an operation record keeps.
   QByteArray toJson() const;

   //! Reads toJson()'s form back; false when it is not one.
   static bool fromJson( const QByteArray& json, US_GmpSignResult& result );
};

#endif
