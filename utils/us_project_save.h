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
            QString text;            //!< Empty when there is nothing to show.
      };

      //! The message for a legacy saveToDB status.
      static Report reportForLegacyStatus( int status, const QString& error );

      //! The message for an atomic save result.
      static Report reportForResult( const US_Project::SaveResult& result );

      /*! \brief The desktop save to the database.
          \param project   The project to store; its projectID is set when stored.
          \param original  The project as loaded, for an edit; null when not loaded from the database.
          \param base      The edit's base from readBase, updated after a save; may be null.
          A project without a valid base is looked up by GUID: a stored one is edited from a fresh read, otherwise it is created.
          The owner of a new project is the investigator in the settings.
      */
      static Report saveForDesktop( IUS_DB2* db, US_Project& project, const US_Project* original, Base* base );
};
#endif
