//! \file us_analyte_gui.h
#ifndef US_ANALYTE_H
#define US_ANALYTE_H

#include "us_extern.h"
#include "ius_db2.h"

class QIODevice;

//! A base  class to hold analytes
class US_UTIL_EXTERN US_Analyte
{
   public:
      //! An analyte constructor with default values.
      US_Analyte();

      //! A test for equality between two analytes.
      bool operator== ( const US_Analyte& ) const;

      //! The types of analytes used in UltraScan III
      enum analyte_t { PROTEIN, DNA, RNA, CARBOHYDRATE };

      double            vbar20;         //!< vbar at 20C
      double            mw;             //!< Molecular weight
      QString           description;    //!< Description of the analyte
      QString           analyteGUID;    //!< Global identifier of the analyte
      QString           sequence;       //!< Coded sequnce of analyte
      analyte_t         type;           //!< The type of analyte
      bool              grad_form;      //!< Flag if gradient-forming

      bool              replace_spectrum;
      bool              new_or_changed_spectrum;
      
      // The following values are valid for DNA/RNA only
      bool              doubleStranded; //!< Single or double stranded analyte?
      bool              complement;     //!< Is the strand a complement?
      bool              _3prime;        //!< Hydroxyl or Phosphate
      bool              _5prime;        //!< Hydroxyl or Phosphate
      double            sodium;         //!< Counterion molar ratio/nucleotide
      double            potassium;      //!< Counterion molar ratio/nucleotide
      double            lithium;        //!< Counterion molar ratio/nucleotide
      double            magnesium;      //!< Counterion molar ratio/nucleotide
      double            calcium;        //!< Counterion molar ratio/nucleotide

      //! extinction[ wavelength ] <=> value
      QMap< double, double > extinction;

      //! refraction[ wavelength ] <=> value
      QMap< double, double > refraction;

       //! fluorescence[ wavelength ] <=> value
      QMap< double, double > fluorescence;

      //! The following items are for internal use in memory.  They are
      //! not written to the disk or DB
      QString message;
      QString analyteID; //!< Current analyte DB ID

      //! Read an analyte from the disk or database.
      //! Failed database loads preserve existing data and update only message.
      //! \param db_access - A flag to indicate if the DB (true) or disk (false)
      //!                    should be searched for the analyte
      //! \param guid      - The guid of the analyte to be loaded
      //! \param db        - For DB access, an open database connection
      //! \returns         - The \ref IUS_DB2 return code for the operation
      int load( bool, const QString&, IUS_DB2* = 0 );

      //! Write an analyte to the disk or database
      //! \param db_access - A flag to indicate if the DB (true) or disk (false)
      //!                    should be used to save the analyte
      //! \param filename  - The filename (with path) where the xml file
      //!                    be written if disk access is specified
      //! \param db        - For DB access, an open database connection
      //! \returns         - The \ref IUS_DB2 return code for the operation. A DB
      //!                    write also fails when the lookup, the nucleotide info,
      //!                    the extinction profile or the disk copy fails; message
      //!                    says which.
      //! A DB write stores the analyte row, its nucleotide info and its extinction
      //! profile in one transaction. A failure in any of them rolls all back, keeps
      //! the ID of a stored analyte (a new one's is not set) and leaves the spectrum pending. An open transaction
      //! of the caller is joined instead: the caller commits or rolls it back, and
      //! the spectrum stays pending with no disk copy written. The disk copy follows
      //! a confirmed commit; when it fails, the DB keeps the analyte.
      int  write( bool, const QString&, IUS_DB2* = 0 );

      //! Write the local copy in the data directory's analytes folder; message says what failed.
      int                    write_local_copy( void );

      //! Read/write XML through a caller-owned, already-open device.
      //! Consume from the current position; never open, close or flush the device.
      //! Read the requested GUID, or the first analyte when guid is empty.
      //! Unknown fields/wrappers remain accepted. Invalid XML/I/O returns DBERROR;
      //! no matching analyte returns NO_ANALYTE. A successful read replaces the
      //! extinction, refraction and fluorescence values. Failed reads preserve data and
      //! update message. Failed writes may leave partial output; the filename
      //! wrapper checks flush, but neither API guarantees atomic/durable writes.
      int                    read_xml( QIODevice&, const QString& guid = QString() );
      int                    write_xml( QIODevice& );

      //! \param path - A reference where the path to ayalutes on the disk 
      //!               drive is written
      //! \returns    - Success if the path is found or created and failure
      //!               if the path cannot be created
      static bool analyte_path( QString& );

      //! \brief Find an analyte file on the disk
      //! \param path  The full path of the directory to search
      //! \param guid  The GUID of the desired analyte
      //! \return The file name of the analyte. 
      static QString get_filename( const QString&, const QString& );

      //! Dump the analyte values to stderr for debugging.
      void   dump        ( void );

   private:
      int    load_db     ( const QString&, IUS_DB2* );
      int    load_disk   ( const QString& );
      int    read_analyte( const QString&, const QString& );
      int    parse_xml( QIODevice&, const QString& );
      void   nucleotide  ( void );
      
      int    write_disk      ( const QString& );
      int    write_db        ( IUS_DB2* );
      void   set_spectrum    ( IUS_DB2* );
      int    write_nucleotide( IUS_DB2* );
};
#endif
