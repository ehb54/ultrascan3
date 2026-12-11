//! \file us_analyte_save.h
#ifndef US_ANALYTE_SAVE_H
#define US_ANALYTE_SAVE_H

#include "us_analyte.h"
#include "us_extern.h"
#include "ius_db2.h"

//! The atomic analyte save: builds the request and calls save_analyte.
//! One call stores the analyte row, its nucleotide columns, its owner link and its extinction profile.
class US_UTIL_EXTERN US_AnalyteSave
{
   public:
      //! The outcome of one save; the outcome name is what callers branch on.
      struct SaveResult
      {
         QString    outcome;               //!< SAVED, REPLAYED, STALE_REVISION, ..., or UNCHANGED when nothing was sent
         int        analyteID    = 0;      //!< Set for SAVED and REPLAYED
         QString    analyteGUID;           //!< Set for SAVED and REPLAYED
         qulonglong revision     = 0;      //!< The analyte's revision, for SAVED and REPLAYED
         QString    detail;                //!< The connection's error text, or why nothing was sent

         //! True when the analyte is stored: SAVED or REPLAYED
         bool stored() const { return outcome == "SAVED" || outcome == "REPLAYED"; }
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
            QString text;            //!< Empty when there is nothing to show.
      };

      //! The message for a legacy US_Analyte::write result.
      static Report reportForLegacyCode( int code, const QString& message, const QString& dbError );

      //! The message for an atomic save result.
      static Report reportForResult( const SaveResult& result );

      /*! \brief The desktop save: the atomic save or the legacy one as the server allows, then the local copy.
          \param analyte     The analyte to store; its analyteID is set when stored.
          \param original    The analyte as loaded, for an edit; null for a new analyte.
          \param base        The edit's base from readBase, updated after a save; null for a new analyte.
          \param requestKey  Kept by the caller across retries of one new analyte; empty for a fresh key.
          The owner of a new analyte is the investigator in the settings, as before.
      */
      static Report saveForDesktop( IUS_DB2* db, US_Analyte& analyte, const US_Analyte* original, Base* base,
                                    const QString& requestKey = QString() );

      //! Decimal text of a finite number, as the request carries it. Empty for a non-finite number.
      static QString formatDecimal( double );

      //! Decimal text of an extinction wavelength or value, in the form the stored profile uses.
      static QString formatExtinction( double );

      //! The first wavelength and value pair as "wavelength/value", the summary the desktop keeps in the row.
      //! Empty when the analyte has no pair or its first value is zero.
      static QString spectrumSummary( const US_Analyte& );

      /*! \brief The rules the New Analyte panel applies before it saves: a protein vbar in (0, 2],
                 a molecular weight above zero, finite numbers. Empty when the analyte passes.
          Not applied by the save, which accepts what the columns hold.
      */
      static QString checkValues( const US_Analyte& );

      /*! \brief Builds the request JSON: a create when \p stored is null, otherwise an edit that carries
                 only what differs from \p stored (the analyte as last read).
          Nucleotide columns are carried for DNA and RNA, as the desktop writes them. An extinction profile
          is carried when the analyte has one and it differs from the stored one; an empty profile is never sent.
          \param ownerID  The person who owns the analyte
          \param stored   The stored analyte, or null for a create
          \param changed  Set false for an edit that changes nothing; the request is then empty
          \param error    Set when the analyte cannot be sent
      */
      static QString buildPayload( const US_Analyte& analyte, int ownerID, const US_Analyte* stored, bool& changed, QString& error );

      /*! \brief Saves through the atomic routine; an edit that changes nothing is not sent.
          Writes no local file. Refused by the database inside an open transaction.
          \param db               An open authenticated connection
          \param analyte          The analyte to store
          \param ownerID          The person who owns the analyte
          \param stored           The stored analyte for an edit, null for a create
          \param expectedRevision The revision the edit is based on; unused for a create
          \param requestKey       A GUID to retry a request under; a new one when empty
      */
      static SaveResult save( IUS_DB2* db, const US_Analyte& analyte, int ownerID, const US_Analyte* stored = nullptr,
                              qulonglong expectedRevision = 0, const QString& requestKey = QString() );
};
#endif
