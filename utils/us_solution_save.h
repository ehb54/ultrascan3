//! \file us_solution_save.h
#ifndef US_SOLUTION_SAVE_H
#define US_SOLUTION_SAVE_H

#include "ius_db2.h"
#include "us_extern.h"
#include "us_solution.h"

//! The desktop solution save: the atomic save when the server offers it, the legacy one otherwise.
class US_UTIL_EXTERN US_SolutionSave
{
   public:
      //! The contract version this class speaks.
      static constexpr int contractVersion = 1;

      //! Which save a server supports.
      enum Mode
      {
         Atomic, //!< The server offers save_solution at this contract version.
         Legacy  //!< The older procedures; also the answer when the capability check fails.
      };

      //! One operation and contract version pair of solution_save_capabilities.
      using Operation = QPair<QString, int>;

      //! The decision from the capability answer: Atomic only for outcome OK and save_solution at this contract version.
      static Mode modeFromCapabilities( bool queried, const QString& outcome, const QList<Operation>& operations );

      //! Asks solution_save_capabilities; a missing procedure or a failed call gives Legacy.
      static Mode chooseMode( IUS_DB2* db );

      //! What an edit is based on, read when the solution is loaded.
      struct Base
      {
            bool       valid{ false };   //!< False for a legacy server or when the read failed.
            int        ownerID{ 0 };     //!< The owner the edit names; the investigator whose solutions are listed.
            qulonglong revision{ 0 };    //!< The stored revision the edit expects.
      };

      //! The base of an edit of a stored solution; not valid for a legacy server.
      static Base readBase( IUS_DB2* db, int solutionID, int ownerID );

      //! Which panel saves, which sets the wording of its messages.
      enum Context
      {
         NewSolution,  //!< The New Solution panel.
         EditSolution, //!< The Edit Solution panel.
         Upload,       //!< Upload of a local solution from the Select panel.
         Import        //!< Saving a solution while a run is written to the database.
      };

      //! What the caller shows after a save.
      struct Report
      {
            bool    stored{ false };  //!< The database holds the solution.
            bool    keepKey{ false }; //!< The outcome is unknown, so a retry should reuse the request key.
            int     status{ IUS_DB2::OK }; //!< IUS_DB2::OK, NO_BUFFER, NO_ANALYTE, NOROWS or an error code.
            QString title;
            QString text;             //!< Empty when there is nothing to show.
            enum Severity { Info, Warning, Critical } severity{ Warning };
      };

      //! The message for the status the legacy save returned.
      static Report reportForLegacyStatus( int status, IUS_DB2* db, Context context, int experimentID, int channelID );

      //! The message for an atomic save result.
      static Report reportForResult( const US_Solution::SaveResult& result, Context context );

      /*! \brief The desktop save, then the spectrum.
          \param solution    The solution to store; its ID and GUID are set when stored.
          \param original    The solution as loaded, for an edit; null for a new solution.
          \param base        The edit's base from readBase, updated after a save; null for a new solution.
          \param requestKey  Kept by the caller across retries of one new solution; empty for a fresh key.
          The owner of a new solution is the investigator in the settings. A buffer or analyte that is not
          stored yet is stored first by its own save, as before.
      */
      static Report saveForDesktop( IUS_DB2*            db,
                                    US_Solution&        solution,
                                    const US_Solution*  original,
                                    Base*               base,
                                    Context             context,
                                    int                 experimentID,
                                    int                 channelID,
                                    const QString&      requestKey = QString() );
};

#endif
