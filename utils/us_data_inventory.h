//! \file us_data_inventory.h
#ifndef US_DATA_INVENTORY_H
#define US_DATA_INVENTORY_H

#include "ius_db2.h"
#include "us_data_access.h"
#include "us_extern.h"
#include <QtCore>
#include <functional>

//! \brief Read-only inventory of the raw, edited, model and noise hierarchy.
//!
//! Window-free: no widgets, no investigator setting, no files on disk. The
//! actor is the signed-in person; the rules of US_DataAccess apply before any
//! database read. Failed reads return false with a reason and no records.
class US_UTIL_EXTERN US_DataInventory
{
   public:
      //! Record levels of the hierarchy
      enum RecordType
      {
         Raw   = 1,
         Edit  = 2,
         Model = 3,
         Noise = 4
      };

      //! \brief One database record in the hierarchy.
      struct Record
      {
            int     recordID = 0; //!< Database identifier
            int     recType  = 0; //!< RecordType value
            int     parentID = 0; //!< Parent's database identifier (experiment for raw)
            QString subType;      //!< Sub-type, such as TI or RI for noise
            QString dataGUID;     //!< This record's GUID
            QString parentGUID;   //!< Parent's GUID
            QString filename;     //!< File name stored in the database, if any
            QString contents;     //!< Checksum and length of the data
            QString label;        //!< Short label
            QString description;  //!< Description
            QString lastmodDate;  //!< Last update, UTC
      };

      //! \brief Optional progress callbacks.
      struct Progress
      {
            std::function<void( const QString& )> status; //!< Current step text
            std::function<void( int, int )>       step;   //!< Maximum and value
      };

      //! \brief Run IDs of an investigator.
      static bool runIDs( IUS_DB2* db, const US_DataAccess::Actor& actor, int investigatorID, QStringList& runIDs, QString& error );

      //! \brief Triples of one run of an investigator.
      static bool triples( IUS_DB2*                    db,
                           const US_DataAccess::Actor& actor,
                           int                         investigatorID,
                           const QString&              runID,
                           QStringList&                triples,
                           QString&                    error );

      //! \brief Read the hierarchy of an investigator, optionally for one run or triple.
      //! Records come grouped by level in the order the database returns them.
      //! \param runFilter    Run ID, or empty or "ALL" for every run
      //! \param tripleFilter Triple, or empty or "ALL" for every triple
      static bool scan( IUS_DB2*                    db,
                        const US_DataAccess::Actor& actor,
                        int                         investigatorID,
                        const QString&              runFilter,
                        const QString&              tripleFilter,
                        QVector<Record>&            out,
                        QString&                    error,
                        const Progress&             progress = Progress() );
};

#endif
