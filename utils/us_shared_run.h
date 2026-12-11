//! \file us_shared_run.h
#ifndef US_SHARED_RUN_H
#define US_SHARED_RUN_H

#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

#include "ius_db2.h"
#include "us_extern.h"

//! \brief Helpers to run a protocol that was shared with the signed-in person
//!        or that is run for another investigator. All methods are static.
class US_UTIL_EXTERN US_SharedRun
{
   public:
      //! \brief List the protocols shared with the signed-in person.
      //!
      //! Each entry is: name, updated (UTC text), db id, owner text.
      //! \param protdata  Output list of entries.
      //! \param dbP       DB connector.
      //! \param error     Receives the error text on failure.
      //! \returns         The count of entries, or -1 on failure.
      static int     listShared( QList<QStringList>& protdata, IUS_DB2* dbP, QString* error = nullptr );

      //! \brief Read a shared protocol (read-only) by its database id.
      //! \param protocolID  Database id of the protocol.
      //! \param xml         Receives the XML exactly as stored.
      //! \param ownerID     Receives the owner's person id, if not NULL.
      //! \returns           true if read.
      static bool    readShared( int protocolID, QString* xml, QString* ownerID, IUS_DB2* dbP, QString* error = nullptr );

      //! \brief SHA2-256 of the XML as UTF-8, in lower-case hex.
      static QString xmlDigest( const QString& xml );

      //! \brief A new unique submission identifier.
      static QString newSubmissionId();

      //! \brief Whether a run needs an accepted-input record: the protocol is
      //!        shared, or the investigator is not the signed-in person.
      static bool    needsAcceptance( bool sharedProtocol, int investigatorID, int signedInID );

      //! \brief Ask the server to accept a run.
      //! \param protocolID      Database id of the protocol that was reviewed.
      //! \param investigatorID  The experiment data owner.
      //! \param submissionID    Stable id of the submit attempt.
      //! \param xml             The protocol XML as loaded for review.
      //! \param acceptID        Receives the accept id (0 if the server gave none).
      //! \param error           Receives the reason on failure.
      //! \returns               true if accepted.
      static bool    accept( int            protocolID,
                             int            investigatorID,
                             const QString& submissionID,
                             const QString& xml,
                             int*           acceptID,
                             IUS_DB2*       dbP,
                             QString*       error );

      //! \brief Text for a server status code of the run procedures.
      static QString statusText( int status );

      //! \brief What deleting the data of an experiment removes, as the server counts it.
      struct DeleteImpact
      {
            bool                       bound = false; //!< The run is bound to an accepted run
            QList<QPair<QString, int>> items;         //!< Server item name and count

            //! \brief The count of an item, 0 if the server gave none.
            int                        count( const QString& item ) const;
      };

      //! \brief Ask the server what deleting the data of an experiment removes.
      //! \param experimentID  Database id of the experiment.
      //! \param impact        Receives the bound flag and the counts.
      //! \param dbP           DB connector.
      //! \param error         Receives the refusal text when the server refuses.
      //! \param status        Receives the server status, if not NULL.
      //! \returns            true if the server gave the preview.
      static bool    deleteImpact( int           experimentID,
                                   DeleteImpact* impact,
                                   IUS_DB2*      dbP,
                                   QString*      error  = nullptr,
                                   int*          status = nullptr );

      //! \brief Text for the confirmation before a delete: what else goes with the data.
      //!        Empty if only the raw data itself goes.
      static QString impactText( const DeleteImpact& impact );

      //! \brief Text for an access operation the server refused or failed.
      //! \param status  Server status code.
      //! \param detail  The server's own explanation, may be empty.
      static QString refusalText( int status, const QString& detail );

      //! \brief Discard the imported data of an accepted run that has no derived data.
      //! \param acceptID  The accept id the run was accepted under.
      //! \param error     Receives the refusal text on failure.
      //! \returns        true if the server discarded the run.
      static bool    discardRun( int acceptID, IUS_DB2* dbP, QString* error = nullptr );
};

#endif
