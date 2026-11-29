//! \file us_gmp_sign_request.h
//! A request to sign a GMP report, and the signing program's input.
#ifndef US_GMP_SIGN_REQUEST_H
#define US_GMP_SIGN_REQUEST_H

#include "us_gmp_esign_status.h"

#include <QByteArray>
#include <QString>
#include <QUuid>

//! The person signing.
struct US_GmpSigner
{
   int     personID = 0;
   QString personGUID;
};

//! One signature, as the signer confirmed it.
struct US_GmpSignRequest
{
   QUuid          operationID;       //!< reused on every retry of this request
   int            reportID   = 0;    //!< autoflowGMPReport.ID
   int            autoflowID = 0;    //!< the run: autoflowGMPReport.autoflowHistoryID
   QByteArray     reviewedPdfSha256; //!< lowercase hex; empty when the signer signs the copy shown
   US_GmpDecision decision = US_GmpDecision::Approve;
   QString        comment;           //!< used exactly as entered
   QString        confirmMethod;     //!< how the signer confirmed, such as "password"
   QString        confirmedAt;       //!< when, as the caller recorded it

   //! The longest comment, in UTF-8 bytes.
   static constexpr int maxCommentBytes = 4000;

   //! The bytes hashed into operationRecord.requestSHA256: the program's
   //! input for this request without operation_id, with its keys sorted and
   //! no whitespace.  Two attempts are the same request when these match.
   QByteArray canonicalJson( const US_GmpSigner& signer ) const;

   //! SHA-256 of canonicalJson(), lowercase hex.
   QByteArray requestSha256( const US_GmpSigner& signer ) const;

   //! Reads the signing program's input: one JSON object holding exactly
   //! operation_id, report_id, autoflow_id, signer_person_id, signer_guid,
   //! decision ("approve" or "reject"), comment, reviewed_pdf_sha256,
   //! confirm_method and confirmed_at.  IDs are positive integers, the
   //! operation ID and GUID are hyphenated UUIDs, the digest is 64 lowercase
   //! hex characters, the input is valid UTF-8 and the comment has no NUL and
   //! at most maxCommentBytes bytes.  Anything else returns false with
   //! \a error naming the field, never quoting the comment.
   static bool fromProgramInput( const QByteArray& input, US_GmpSignRequest& request, US_GmpSigner& signer,
                                 QString& error );
};

#endif
