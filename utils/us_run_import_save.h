#ifndef US_RUN_IMPORT_SAVE_H
#define US_RUN_IMPORT_SAVE_H

#include "ius_db2.h"
#include "us_convert.h"
#include "us_experiment.h"
#include "us_extern.h"

//! The run import in one transaction: a re-imported run keeps its data unless the new data is stored.
class US_UTIL_EXTERN US_RunImportSave
{
   public:
      //! The contract version this class speaks.
      static constexpr int contractVersion = 1;

      //! Which import a server supports.
      enum Mode
      {
         Atomic, //!< The server offers replace_run_data_in_import at this contract version.
         Legacy  //!< The older delete and rebuild; also the answer when the capability check fails.
      };

      //! One operation and contract version pair of import_run_capabilities.
      using Operation = QPair<QString, int>;

      //! Atomic only for outcome OK and replace_run_data_in_import at this contract version.
      static Mode modeFromCapabilities( bool queried, const QString& outcome, const QList<Operation>& operations );

      //! Asks import_run_capabilities; a missing procedure or a failed call gives Legacy.
      static Mode chooseMode( IUS_DB2* db );

      //! The answer of replace_run_data_in_import.
      struct ReplaceResult
      {
            QString    outcome;            //!< REPLACED or a refusal name, DB_ERROR or NO_RESULT for a failed call.
            qulonglong revision{ 0 };      //!< The experiment's row version after the removal.
            int        rawRemoved{ 0 };    //!< Raw data rows removed.
            int        editsRemoved{ 0 };  //!< Edit rows removed.
            QString    detail;             //!< The reason the server left, when there is one.

            bool replaced() const
            {
               return outcome == "REPLACED";
            }
      };

      //! The run's revision as read with get_run_revision, for the replace to check.
      struct RunBase
      {
            int        experimentID{ 0 }; //!< The run the revision belongs to.
            bool       valid{ false };    //!< False on a server without get_run_revision, a refusal or a failed read.
            qulonglong revision{ 0 };
      };

      //! Reads the revision of a stored run; not valid for a new run, on a legacy server or when the read fails.
      static RunBase readRunBase( IUS_DB2* db, int experimentID );

      //! Removes a run's raw data, edits, models, noise, reports, cells and solution links in the open transaction.
      //! Refused when the run's row version differs from \p expectedRevision; negative skips the check.
      static ReplaceResult replaceRunData( IUS_DB2* db, int experimentID, qlonglong expectedRevision = -1 );

      //! The text the user sees for a result that is not REPLACED.
      static QString messageForResult( const ReplaceResult& result );

      //! Replaces the run's data with the triples' data in one transaction, or in the caller's, which then commits.
      //! Empty when stored, otherwise the reason; an owned transaction is rolled back on failure.
      static QString writeRun( US_Experiment& experiment, QList<US_Convert::TripleInfo>& triples, const QString& dir, IUS_DB2* db );

      //! The caller's transaction around the experiment save and writeRun, so a new run is undone as well.
      class US_UTIL_EXTERN Scope
      {
         public:
            explicit Scope( IUS_DB2* db );
            ~Scope();
            Scope( const Scope& )            = delete;
            Scope& operator=( const Scope& ) = delete;

            //! Opens the transaction on an Atomic server; does nothing on a Legacy one. False with the reason in \p error.
            bool begin( QString& error );
            //! True when begin opened or joined a transaction.
            bool atomic() const;
            //! Takes the run in the open transaction before the experiment is saved: the replace refuses the import when the
            //! run's revision is no longer \p base's, and its lock holds the run until the end. The experiment save changes the
            //! revision, so this is the only point where the read revision can still be compared.
            //! Does nothing without an open transaction, a valid \p base for \p experimentID or a stored run. False with the reason in \p error.
            bool claimRun( const RunBase& base, int experimentID, QString& error );
            //! Commits an owned transaction. On false the outcome is unknown or the commit was refused, and \p error says which.
            bool commit( QString& error );
            //! Rolls back an owned transaction. False with the reason in \p error when the rollback was not confirmed.
            bool rollback( QString& error );

         private:
            IUS_DB2*          db;
            US_DB2Transaction transaction;
            bool              active = false;
      };

      //! Message formats shared with the tests.
      //! The previous data of the run was kept: %1 the reason.
      static constexpr const char* replaceFailedMessage = "The previous data of the run could not be replaced, so the run was left as it was.\n%1\n";
      //! The rollback could not be confirmed: %1 the reason.
      static constexpr const char* rollbackUnconfirmedMessage = "The rollback could not be confirmed: %1\n";
      //! The commit failed: %1 the reason.
      static constexpr const char* commitFailedMessage = "The import could not be committed: %1\nCheck the run in the database before importing again.\n";
      //! The transaction could not be opened: %1 the reason.
      static constexpr const char* beginFailedMessage = "The import could not start a database transaction: %1\n";
      //! A failed import kept the previous data.
      static constexpr const char* previousKeptMessage = "The import was undone and the previous data of the run is unchanged.\n";
};

#endif
