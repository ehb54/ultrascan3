//! \file us_data_delete.h
#ifndef US_DATA_DELETE_H
#define US_DATA_DELETE_H

#include "ius_db2.h"
#include "us_extern.h"

//! Deletes of experiment data from the desktop: the per-record entries when the server has them, the legacy ones otherwise.
class US_UTIL_EXTERN US_DataDelete
{
   public:
      //! The contract version this class speaks.
      static constexpr int contractVersion = 1;

      //! Server status codes the legacy delete procedures return since the atomic deletes.
      static constexpr int DataInUse     = 564; //!< The data is required by a GMP run.
      static constexpr int StaleRevision = 565; //!< The record changed since it was read.

      //! One operation and contract version pair of data_delete_capabilities.
      using Operation = QPair<QString, int>;

      //! What a server offers.
      struct Capabilities
      {
            bool atomicDeletes{ false }; //!< The legacy deletes run in one transaction.
            bool rawRecord{ false };     //!< delete_rawData_record exists.
            bool editChecked{ false };   //!< delete_editedData_checked exists.
      };

      //! Capabilities for outcome OK and the listed operations; none when the query failed.
      static Capabilities capabilitiesFrom( bool queried, const QString& outcome, const QList<Operation>& operations );

      //! Asks data_delete_capabilities; a missing procedure or a failed call gives no capability.
      static Capabilities readCapabilities( IUS_DB2* db );

      //! What the panel shows after a delete.
      struct Report
      {
            bool    deleted{ false };
            int     status{ 0 };
            QString title;
            QString text; //!< Empty when there is nothing to show.
      };

      //! True when the server offers the preview of what a delete of a run's raw data also removes (the delete_impact capability).
      static bool   offersPreview( IUS_DB2* db );

      //! What deleting the raw data of the experiment also removes. A report with status 0 means go on; its text is the
      //! list of what goes along and is empty when only the raw data goes or the server has no preview. A refusal, or a run
      //! bound to an accepted run, comes back as a failed report with the refusal text.
      static Report previewRawDelete( IUS_DB2* db, int experimentID );

      //! The message for the status a delete procedure returned.
      static Report reportForStatus( int status, const QString& error, const Capabilities& caps, const QString& what );

      //! The message for a failed legacy delete, reading the server's capabilities to word it; the error text is read from \p db first.
      static Report reportForFailedCall( IUS_DB2* db, int status, const QString& what );

      //! Deletes one raw record with its edits, models and noise; a server without the per-record call deletes the whole run's raw data.
      static Report deleteRawRecord( IUS_DB2* db, int rawDataID, int experimentID, const Capabilities& caps );

      //! Deletes one edit (and its models and noise), refusing data a GMP run needs where the server can.
      static Report deleteEdit( IUS_DB2* db, int editedDataID, const Capabilities& caps );

      //! True when a raw record delete on this server removes the whole run's raw data.
      static bool   rawDeleteRemovesWholeRun( const Capabilities& caps )
      {
         return !caps.rawRecord;
      }
};
#endif
