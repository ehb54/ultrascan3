//! \file us_gmp_esign_save.h
#ifndef US_GMP_ESIGN_SAVE_H
#define US_GMP_ESIGN_SAVE_H

#include "ius_db2.h"
#include "us_extern.h"

//! The desktop writes to a GMP e-signature record: the atomic signing and archiving, or the legacy procedures, as the server allows.
class US_UTIL_EXTERN US_GmpEsignSave
{
   public:
      //! The contract version this class speaks.
      static constexpr int contractVersion = 1;

      //! Which write a server supports.
      enum Mode
      {
         Atomic, //!< The server offers sign_gmp_review_record and archive_gmp_review_record at this contract version.
         Legacy  //!< The older procedures; also the answer when the capability check fails.
      };

      //! One operation and contract version pair of gmp_review_capabilities.
      using Operation = QPair<QString, int>;

      //! Atomic only for outcome OK with both operations at this contract version.
      static Mode modeFromCapabilities( bool queried, const QString& outcome, const QList<Operation>& operations );

      //! Asks gmp_review_capabilities; a missing procedure or a failed call gives Legacy.
      static Mode chooseMode( IUS_DB2* db );

      //! The stored revision of a run's e-signature record.
      struct Base
      {
            bool       valid{ false };
            int        esignID{ 0 };
            qulonglong revision{ 0 };
      };

      //! Reads the revision; not valid on a legacy server, when there is no record or when the read fails.
      static Base readBase( IUS_DB2* db, int autoflowID );

      //! The outcome of one atomic call; the outcome name is what callers branch on.
      struct Result
      {
            QString    outcome;           //!< SAVED, REPLAYED, STALE_REVISION, ..., or DB_ERROR and NO_RESULT
            int        esignID{ 0 };      //!< Set for SAVED and REPLAYED
            qulonglong revision{ 0 };     //!< Set for SAVED and REPLAYED; for an archive, the history row's revision
            bool       complete{ false }; //!< A signature: nobody is left to sign
            QString    detail;            //!< The connection's error text, or why nothing was sent

            bool       stored() const
            {
               return outcome == "SAVED" || outcome == "REPLAYED";
            }
      };

      //! Applies the caller's signature; the server moves the caller's entry from to_sign to signed.
      static Result sign( IUS_DB2*       db,
                          int            esignID,
                          int            autoflowID,
                          const QString& comment,
                          const QString& decision,
                          const QString& timeDate,
                          qulonglong     expectedRevision,
                          const QString& requestKey = QString() );

      //! Copies a fully signed record to history and deletes it in one transaction.
      static Result archive( IUS_DB2*       db,
                             int            esignID,
                             int            autoflowID,
                             qulonglong     expectedRevision,
                             const QString& requestKey = QString() );

      //! What is shown after a call; empty text means there is nothing to show.
      struct Report
      {
            bool    done{ false };
            QString title;
            QString text;
      };

      //! The message for a sign result.
      static Report reportForSign( const Result& result );

      //! The message for an archive result.
      static Report reportForArchive( const Result& result );

      //! The message for the status of a legacy procedure call.
      static Report reportForLegacyStatus( int status, const QString& error, const QString& what );

      //! The legacy history copy then delete, each status checked; a refusal of either keeps the record.
      static Report archiveLegacy( IUS_DB2* db, int esignID );
};
#endif
