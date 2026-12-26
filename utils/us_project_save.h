//! \file us_project_save.h
#ifndef US_PROJECT_SAVE_H
#define US_PROJECT_SAVE_H

#include "us_extern.h"
#include "us_project.h"

//! The desktop project save: the atomic save or the legacy one, as the server allows.
class US_UTIL_EXTERN US_ProjectSave
{
   public:
      //! The contract version this class speaks.
      static constexpr int contractVersion = 1;

      //! Which save a server supports.
      enum Mode
      {
         Atomic, //!< The server offers save_project at this contract version.
         Legacy  //!< The older procedures; also the answer when the capability check fails.
      };

      //! One operation and contract version pair of project_save_capabilities.
      using Operation = QPair<QString, int>;

      //! Atomic only for outcome OK and save_project at this contract version.
      static Mode modeFromCapabilities( bool queried, const QString& outcome, const QList<Operation>& operations );

      //! Asks project_save_capabilities; a missing procedure or a failed call gives Legacy.
      static Mode chooseMode( IUS_DB2* db );

      //! Atomic only for outcome OK and save_project_in_import at this contract version.
      static Mode modeFromImportCapabilities( bool queried, const QString& outcome, const QList<Operation>& operations );

      //! Asks project_save_capabilities for the in-import entry; a missing procedure or a failed call gives Legacy.
      static Mode chooseImportMode( IUS_DB2* db );

      //! What an edit is based on, read when the project is loaded.
      struct Base
      {
            bool       valid{ false };
            int        ownerID{ 0 };
            qulonglong revision{ 0 };
      };

      //! Reads the owner and revision of a stored project; not valid on a legacy server or when a read fails.
      static Base readBase( IUS_DB2* db, int projectID );

      //! What the panel shows after a save.
      struct Report
      {
            bool    stored{ false }; //!< The project is saved.
            QString title;
            QString text; //!< Empty when there is nothing to show.
      };

      //! The message for a legacy saveToDB status.
      static Report reportForLegacyStatus( int status, const QString& error );

      //! The message for an atomic save result.
      static Report reportForResult( const US_Project::SaveResult& result );

      //! The desktop save. A project without a valid base is looked up by GUID, edited when stored and created otherwise.
      static Report saveForDesktop( IUS_DB2* db, US_Project& project, const US_Project* original, Base* base );

      //! The project save of a run import, inside the open transaction; the legacy writer when the server lacks the in-import entry.
      //! A new project is owned by \p ownerID. Returns an IUS_DB2 status; \p error gets the reason of a refusal.
      static int    saveForImport( IUS_DB2* db, US_Project& project, int ownerID, QString* error = nullptr );
};
#endif
