//! \file us_analyte_save.h
#ifndef US_ANALYTE_SAVE_H
#define US_ANALYTE_SAVE_H

#include "ius_db2.h"
#include "us_analyte.h"
#include "us_extern.h"

//! The atomic analyte save: builds the request and calls save_analyte.
//! One call stores the analyte row, its nucleotide columns, its owner link and its extinction profile.
class US_UTIL_EXTERN US_AnalyteSave
{
   public:
      //! The outcome of one save; the outcome name is what callers branch on.
      struct SaveResult
      {
            QString    outcome;       //!< SAVED, REPLAYED, STALE_REVISION, ..., or UNCHANGED when nothing was sent
            int        analyteID = 0; //!< Set for SAVED and REPLAYED
            QString    analyteGUID;   //!< Set for SAVED and REPLAYED
            qulonglong revision = 0;  //!< The analyte's revision, for SAVED and REPLAYED
            QString    detail;        //!< The connection's error text, or why nothing was sent

            //! True when the analyte is stored: SAVED or REPLAYED
            bool       stored() const
            {
               return outcome == "SAVED" || outcome == "REPLAYED";
            }
      };

      //! Which save a server supports.
      enum Mode
      {
         Atomic, //!< The server offers save_analyte at this contract version.
         Legacy  //!< The older procedures; also the answer when the capability check fails.
      };

      //! The contract version this class speaks.
      static constexpr int contractVersion = 1;

      //! One operation and contract version pair of analyte_save_capabilities.
      using Operation = QPair<QString, int>;

      //! The decision from the capability answer: Atomic only for outcome OK and save_analyte at this contract version.
      static Mode modeFromCapabilities( bool queried, const QString& outcome, const QList<Operation>& operations );

      //! Asks analyte_save_capabilities; a missing procedure or a failed call gives Legacy.
      static Mode chooseMode( IUS_DB2* db );

      //! Atomic only for outcome OK and save_analyte_in_import at this contract version.
      static Mode modeFromImportCapabilities( bool queried, const QString& outcome, const QList<Operation>& operations );

      //! Asks analyte_save_capabilities for the in-import entry; a missing procedure or a failed call gives Legacy.
      static Mode chooseImportMode( IUS_DB2* db );

      //! What an edit is based on, read when the analyte is loaded.
      struct Base
      {
            bool       valid{ false };
            int        ownerID{ 0 };
            qulonglong revision{ 0 };
      };

      //! Reads the owner and revision of a stored analyte; not valid on a legacy server or when a read fails.
      static Base readBase( IUS_DB2* db, int analyteID );

      //! What the desktop panels show after a save.
      struct Report
      {
            bool    stored{ false }; //!< The database holds the analyte and its local copy is written.
            QString title;
            QString text; //!< Empty when there is nothing to show.
      };

      //! The message for a legacy US_Analyte::write result.
      static Report     reportForLegacyCode( int code, const QString& message, const QString& dbError );

      //! The message for an atomic save result.
      static Report     reportForResult( const SaveResult& result );

      //! The desktop save: atomic or legacy as the server allows, then the local copy. A new analyte is owned by the investigator in the settings.
      //! \p inImport saves inside the caller's open transaction, through save_analyte_in_import when the server has it.
      static Report     saveForDesktop( IUS_DB2*          db,
                                        US_Analyte&       analyte,
                                        const US_Analyte* original,
                                        Base*             base,
                                        const QString&    requestKey = QString(),
                                        bool              inImport   = false );

      //! Decimal text of a finite number, as the request carries it. Empty for a non-finite number.
      static QString    formatDecimal( double );

      //! Decimal text of an extinction wavelength or value, in the form the stored profile uses.
      static QString    formatExtinction( double );

      //! The first wavelength and value pair as "wavelength/value", the summary the desktop keeps in the row.
      //! Empty when the analyte has no pair or its first value is zero.
      static QString    spectrumSummary( const US_Analyte& );

      //! The rules the New Analyte panel applies before it saves; empty when the analyte passes. The save does not apply them.
      static QString    checkValues( const US_Analyte& );

      //! Builds the request JSON: a create when \p stored is null, otherwise an edit of only what differs from it.
      //! \p changed is false for an edit that changes nothing; \p error is set when the analyte cannot be sent.
      static QString    buildPayload( const US_Analyte& analyte,
                                      int               ownerID,
                                      const US_Analyte* stored,
                                      bool&             changed,
                                      QString&          error );

      //! Saves through the atomic routine; an edit that changes nothing is not sent and no local file is written.
      //! A new GUID is used when \p requestKey is empty.
      //! \p inImport saves in the caller's open transaction.
      static SaveResult save( IUS_DB2*          db,
                              const US_Analyte& analyte,
                              int               ownerID,
                              const US_Analyte* stored           = nullptr,
                              qulonglong        expectedRevision = 0,
                              const QString&    requestKey       = QString(),
                              bool              inImport         = false );
};
#endif
