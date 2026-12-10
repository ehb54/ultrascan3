//! \file us_data_download.h
#ifndef US_DATA_DOWNLOAD_H
#define US_DATA_DOWNLOAD_H

#include <QtCore>
#include "us_extern.h"
#include "ius_db2.h"
#include "us_data_access.h"
#include "us_data_inventory.h"

//! \brief Authorized download of edited, model and noise records to files.
//!
//! Window-free and read-only. The actor's access is checked before any data
//! is read or written; a refused and a missing record give the same error.
//! A file is written beside its destination and replaces it only when
//! complete. Raw data is not downloadable here, as in the desktop window.
class US_UTIL_EXTERN US_DataDownload
{
   public:
      //! \brief One record to download and where to write it.
      struct Item
      {
            int     recType  = 0;     //!< US_DataInventory::RecordType value
            int     recordID = 0;     //!< Database identifier
            QString destPath;         //!< File to write
      };

      //! \brief Download one record.
      static bool fetch( IUS_DB2* db, const US_DataAccess::Actor& actor, const Item& item, QString& error );

      //! \brief Download a selection; each item succeeds or fails alone.
      //! \param errors One entry per item: empty on success, else the reason
      //! \return Number of items that failed
      static int fetchAll( IUS_DB2* db, const US_DataAccess::Actor& actor, const QList<Item>& items,
                           QStringList& errors );
};

#endif
