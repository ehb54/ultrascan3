//! \file us_gmp_assign_request.h
//! A request to change who signs a GMP report, and the signing program's
//! input for it.
#ifndef US_GMP_ASSIGN_REQUEST_H
#define US_GMP_ASSIGN_REQUEST_H

#include "us_gmp_sign_request.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUuid>

#include <optional>

//! New signers for a run, by person ID, as an administrator confirmed them.
struct US_GmpAssignRequest
{
   QUuid                        operationID;     //!< reused on every retry of this request
   int                          autoflowID = 0;  //!< the run
   US_GmpSigner                 admin;           //!< who changes the signers
   QByteArray                   expectedVersion; //!< the gmpReport aggregate's version the change is based on
   std::optional< QList< int > > operators;      //!< the role's new parties, or nothing to keep it
   std::optional< QList< int > > reviewers;
   std::optional< QList< int > > approvers;
   QString                      confirmMethod;   //!< how the administrator confirmed, such as "password"
   QString                      confirmedAt;     //!< when, as the caller recorded it

   //! The bytes hashed into operationRecord.requestSHA256: the input without
   //! operation_id, keys sorted, no whitespace.
   QByteArray canonicalJson() const;
   //! SHA-256 of canonicalJson(), lowercase hex.
   QByteArray requestSha256() const;

   //! Reads the program's reassign input: one JSON object holding exactly
   //! operation_id, autoflow_id, admin_person_id, admin_guid,
   //! expected_version, operators, reviewers, approvers, confirm_method and
   //! confirmed_at.  Each role is null, to keep it, or a non-empty array of
   //! positive person IDs.  The version is 64 lowercase hex characters.
   //! Anything else returns false with \a error naming the field.
   static bool fromProgramInput( const QByteArray& input, US_GmpAssignRequest& request, QString& error );

   //! Reads the program's version input: exactly {"autoflow_id": N}.
   static bool autoflowFromProgramInput( const QByteArray& input, int& autoflowID, QString& error );
};

#endif
