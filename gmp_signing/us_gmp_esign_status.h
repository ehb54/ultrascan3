//! \file us_gmp_esign_status.h
//! The e-sign record's signing state, as stored in eSignStatusJson.
#ifndef US_GMP_ESIGN_STATUS_H
#define US_GMP_ESIGN_STATUS_H

#include <QDateTime>
#include <QJsonArray>
#include <QString>
#include <QStringList>

//! A signer's decision.  Stored as "Approve" or "Reject".
enum class US_GmpDecision
{
   Approve,
   Reject
};

//! The spelling the e-sign record stores for a decision.
QString us_gmp_decision_text( US_GmpDecision decision );

//! One entry of the "signed" list.
struct US_GmpSignature
{
   QString label;      //!< "12. Last, First", as listed
   QString decision;   //!< as stored, "Approve" or "Reject"
   QString comment;
   QString timeDate;   //!< as stored, "MM-dd-yyyy hh:mm:ss (UTC)"
};

//! Whether a person may sign next.
enum class US_GmpEligibility
{
   Eligible,        //!< listed first in "to_sign" and not yet signed
   AllSigned,       //!< nobody is left to sign
   AlreadySigned,   //!< the person is in "signed"
   NotListed,       //!< the person is in neither list
   WrongOrder       //!< listed, but somebody before them has not signed
};

//! The "to_sign" and "signed" lists of eSignStatusJson.
//!
//! People are identified by the number before the first "." of their label,
//! as the desktop e-signer does.  The "signed" entries are kept exactly as
//! read, so a signature adds one entry and changes nothing else.
class US_GmpEsignStatus
{
   public:
      //! Parses eSignStatusJson.  Returns false, with \a error set, unless it
      //! is an object whose "to_sign" and "signed" members, where present, are
      //! arrays of strings and of single-key objects.
      static bool parse( const QString& json, US_GmpEsignStatus& status, QString& error );

      const QStringList& toSign() const { return to_sign; }
      QList< US_GmpSignature > signatures() const;

      //! Whether \a personID may sign now.
      US_GmpEligibility eligibility( int personID ) const;

      //! The labels listed before \a personID in "to_sign".
      QStringList waitingFor( int personID ) const;

      //! The state after \a personID signs: they leave "to_sign" and one entry
      //! is appended to "signed".  \a signedAtUtc is stored to the second.
      //! Only meaningful when eligibility() is Eligible.
      US_GmpEsignStatus withSignature( int personID, US_GmpDecision decision, const QString& comment,
                                       const QDateTime& signedAtUtc ) const;

      //! Compact JSON with keys sorted, as the desktop writes it.
      QString toJson() const;

      //! "YES" when nobody is left to sign, otherwise "NO" (eSignStatusAll).
      QString statusAll() const { return to_sign.isEmpty() ? "YES" : "NO"; }

      //! The person ID a label starts with, or 0.
      static int personIdOf( const QString& label );

      //! The stored form of a signing time.
      static QString timeDateText( const QDateTime& utc );

      //! Reassignment may only change pending signers.
      bool                     sameSignatures( const US_GmpEsignStatus& other ) const
      {
         return signed_entries == other.signed_entries;
      }

   private:
      QStringList to_sign;
      QJsonArray  signed_entries;
};

#endif
