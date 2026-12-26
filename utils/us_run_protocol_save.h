//! \file us_run_protocol_save.h
#ifndef US_RUN_PROTOCOL_SAVE_H
#define US_RUN_PROTOCOL_SAVE_H

#include "ius_db2.h"
#include "us_extern.h"
#include "us_report_gmp.h"

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>

class US_AnaProfile;

//! The atomic save of a run protocol with its analysis profile, reports and report items: builds the request
//! and calls save_run_protocol. The older separate calls stay in the caller for a server without it.
class US_UTIL_EXTERN US_RunProtocolSave
{
   public:
      //! Outcome of a save, from the database's outcome names.
      enum Status
      {
         Saved,           //!< SAVED: the protocol, profile, reports and items were written.
         Replayed,        //!< REPLAYED: the same request was saved before; nothing was written again.
         NotPermitted,    //!< NOT_PERMITTED: bad credentials, or no authority to save for the owner.
         InvalidRequest,  //!< INVALID_PAYLOAD, or a request that failed validation before it was sent.
         NotFound,        //!< NOT_FOUND: a replay of a request whose protocol was deleted since.
         DuplicateGuid,   //!< DUPLICATE_GUID: a protocol or profile with this GUID exists.
         DuplicateName,   //!< DUPLICATE_NAME: a protocol with this description exists.
         KeyConflict,     //!< KEY_CONFLICT: the request key was used for other contents or by another person.
         Unsupported,     //!< INCOMPATIBLE_CONTRACT: the database does not support this contract version.
         TransactionLost, //!< TRANSACTION_LOST: the database ended the caller's whole transaction.
         DbFailed         //!< WRITE_FAILED, a failed call or an unknown outcome; nothing was kept.
      };

      //! The fields of the protocol row, read from the protocol XML.
      struct ProtocolFields
      {
            int     ownerID{ 0 };
            QString guid;
            QString description;
            QString xml;
            QString optimaHost;
            int     rotorID{ -1 };
            int     speed1{ 0 };
            double  duration{ 0.0 };
            int     usedCells{ 0 };
            int     estScans{ 0 };
            QString solution1;
            QString solution2;
            int     wavelengths{ 0 };
      };

      //! The analysis profile row.
      struct ProfileFields
      {
            QString guid;
            QString name;
            QString xml; //!< Names its reports by placeholderID( 0 ), placeholderID( 1 ) and so on.
            QString reportMask;
            QString combinedPlots;
      };

      //! One report of the profile, in the order of the placeholders.
      struct ReportEntry
      {
            QString      guid;
            US_ReportGMP report;
      };

      //! What the caller supplies.
      struct Request
      {
            ProtocolFields     protocol;
            ProfileFields      profile;
            QList<ReportEntry> reports;
            QString            requestKey; //!< A GUID to retry a request under; a new one when empty.
      };

      //! Result of a save; the error text carries no record contents.
      struct Result
      {
            Status     status{ InvalidRequest };
            QString    outcome;         //!< The database's outcome name, or the reason nothing was sent.
            int        protocolID{ 0 }; //!< Set for Saved and Replayed.
            int        aprofileID{ 0 };
            qulonglong protocolRevision{ 0 };
            qulonglong aprofileRevision{ 0 };
            QList<int> reportIDs; //!< The new report IDs, in the order of the request.
            QString    error;

            //! True when the set is stored: Saved or Replayed
            bool       stored() const
            {
               return status == Saved || status == Replayed;
            }
      };

      //! The contract version this class speaks.
      static constexpr int contractVersion = 1;

      //! Which save a server supports.
      enum Mode
      {
         Atomic, //!< The server offers save_run_protocol at this contract version.
         Legacy  //!< The separate procedures; also the answer when the capability check fails.
      };

      //! One operation and contract version pair of protocol_write_capabilities.
      using Operation = QPair<QString, int>;

      //! Atomic only for outcome OK and save_run_protocol at this contract version.
      static Mode modeFromCapabilities( bool queried, const QString& outcome, const QList<Operation>& operations );

      //! Asks protocol_write_capabilities; a missing procedure or a failed call gives Legacy.
      static Mode chooseMode( IUS_DB2* db );

      //! The report ID the profile XML holds for the report at \p index until the database assigns the real one.
      static int  placeholderID( int index )
      {
         return -( index + 1 );
      }

      //! The GUID of the report at \p index, derived from the protocol GUID so a retried save sends the same request.
      static QString        reportGuid( const QString& protocolGuid, int index );

      //! The protocol row fields from the protocol XML; \p valid is false when the XML names no protocol.
      static ProtocolFields fieldsFromXml( const QString& xml, bool* valid = nullptr );

      //! The JSON text of a report's mask, as stored with the report.
      static QString        reportMaskJson( const US_ReportGMP& report );

      //! The reason the request cannot be sent; empty when it passes.
      static QString        validate( const Request& request );

      //! The request JSON, with decimal numbers as text in the form the separate procedures were given.
      static QString        buildPayload( const Request& request );

      //! Map the database's outcome name to a status. An unknown name is DbFailed.
      static Status         statusFromOutcome( const QString& outcome );

      //! The profile's reports in save order, one per channel for ABDE: each channel's report IDs
      //! become placeholders and its GUIDs derive from the profile GUID.
      static QList<ReportEntry> collectReports( US_AnaProfile& aprof, bool abde );

      //! Puts the saved report IDs in place of the profile's placeholders.
      static void           applyReportIds( US_AnaProfile& aprof, const Result& result );

      //! Validates, then saves through save_run_protocol on an open authenticated connection.
      static Result         save( IUS_DB2* db, const Request& request );

      //! What the desktop panel shows after a save.
      struct Report
      {
            bool    stored{ false };
            QString title;
            QString text; //!< Empty when there is nothing to show.
      };

      //! The message for a save result.
      static Report reportForResult( const Result& result );

      //! Remembers the key of the last request, so a repeat of the same request is sent under the same key.
      class US_UTIL_EXTERN KeyMemory
      {
         public:
            //! The remembered key when \p payload is the one last asked about, otherwise a new key.
            QString keyFor( const QString& payload );

         private:
            QString    key;
            QByteArray digest;
      };
};
#endif
