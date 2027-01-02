//! \file us_buffer.h
#ifndef US_BUFFER_H
#define US_BUFFER_H

#include "us_extern.h"
#include "ius_db2.h"

//! The internal structure of a buffer component

class US_UTIL_EXTERN US_BufferComponent
{
   public:
      QString componentID;       //!< The BufferComponentID field in the DB.
      QString name;              //!< The buffer component's description. 
      QString unit;              //!< The buffer component value's unit.
      double      dens_coeff[6]{ 0.0 }; //!< The density coefficients.
      double      visc_coeff[6]{ 0.0 }; //!< The viscosity coefficients.
      QString range;             //!< The buffer component's range. 
      bool    grad_form{false};         //!< Flag if gradient forming.

      //! Get all component data from the DB. Components whose rows cannot be read are skipped.
      //! \param db An open connection, which may already have been used: the
      //!           result of its last statement does not matter.
      //! \param componentList A reference to where the data should be placed.
      //! \param error If not null, receives the reason when the read fails.
      //! \return False when the connection is not open, the component list cannot be queried, or
      //!         none of the listed components can be read.
      static bool getAllFromDB( IUS_DB2&, QMap<QString, US_BufferComponent>&, QString* error = nullptr );

      //! Get all component data from the etc/buffer_comp.xml file
      //! \param componentList A reference to where the data should be placed.
      static void getAllFromHD ( QMap< QString, US_BufferComponent >& );

      //! Write all component data from the etc/buffer_comp.xml file
      //! \param componentList A reference to where the data is found.
      static void putAllToHD ( const QMap< QString, US_BufferComponent >& );

      //! Get the info for an individual component from the DB.
      //! \param db A \ref IUS_DB2 structure to an opened connection to the DB.
      //! \return False, leaving the component unchanged, when the query fails,
      //!         finds no row or the row lacks six numeric coefficients per field.
      bool        getInfoFromDB( IUS_DB2* = 0 );

      //! \brief Write a new buffer to the DB.
      //! \param db An open database connection
      //! \return The buffercomponentID of the new buffer component
      int saveToDB( IUS_DB2* = 0);

   private:
      static void component( QXmlStreamReader&, QMap< QString, US_BufferComponent >& );
};

//! The internal structure of a cosedimenting buffer component

class US_UTIL_EXTERN US_CosedComponent
{
   public:
      int         id = 0;
      QString     GUID;
      QString     componentID;                //!< The Cosedimenting ComponentID field in the DB.
      QString     name;                       //!< The cosed component's name.
      double      dens_coeff[6]{ 0.0 };       //!< The density coefficients.
      double      visc_coeff[6]{ 0.0 };       //!< The viscosity coefficients.
      double      s_coeff              = 0.0; //!< The cosed component's s coefficient in s.
      double      d_coeff              = 0.0; //!< The cosed component's D coefficient in cm^2/s.
      double      vbar                 = 0.0; //!< The cosed component's vbar.
      double      conc                 = 0.0; //!< The cosed component's concentration in M.
      bool        overlaying           = false;
      double      concentration_offset = 0.0; //!< The cosed component's concentration offset in M.

      bool        operator==( const US_CosedComponent& ) const;

      inline bool operator!=( const US_CosedComponent& c ) const
      {
         return !operator==( c );
      }

      //! Get the info for an individual cosedimenting component from the DB.
      //! \param db A \ref IUS_DB2 structure to an opened connection to the DB.
      //! \param error Optional diagnostic output, cleared on entry and populated on failure.
      //! \return False, leaving the component unchanged, when the query fails,
      //!         finds no row, the row lacks valid finite numeric values / six coefficients,
      //!         or conc / d_coeff is non-finite or negative.
      bool              getInfoFromDB( IUS_DB2* = nullptr, QString* error = nullptr );

      //! \brief Write a cosedimenting component to the DB.
      //! \param db An open database connection.
      //! \param buffer_ID The buffer_id the cosedimenting component belongs to.
      //! \param error Optional diagnostic output, cleared on entry and populated on failure.
      //! \return The cosed_componentID of the saved cosedimenting component, or negative on error;
      //!         -4 for an invalid value or a nonempty GUID that is not a 36-character UUID.
      int               saveToDB( IUS_DB2* = nullptr, const int = 0, QString* error = nullptr );

      //! \brief Return a copy of this cosedimenting component.
      US_CosedComponent clone() const;

      static void       component( QXmlStreamReader&, QList<US_CosedComponent>&, QList<QString>& );
};

//! The internal structure of a buffer.

class US_UTIL_EXTERN US_Buffer 
{
   public:
      //int     personID;    //!< Investigator's ID of for this  buffer.
      QString person;      //!< Convenience value of investigator's name.
      QString bufferID;    //!< The buffer's DB ID, or -1 if from harddrive.
      QString GUID;        //!< The buffer's Global Identifier
      QString description; //!< The buffer's description. 
      double  compressibility; //!< The buffer's compressibility
      double  pH;          //!< Acidity or basicity of the buffer
      double  density;     //!< The density of the buffer. 
      double  viscosity;   //!< The viscosity of the buffer. 
      bool    manual;      //!< Manual explicit unadjusted density & viscosity

      bool    replace_spectrum;
      bool    new_or_changed_spectrum;
      //static int profileID;

      //! An associative array of extinction coefficients indexed by wavelength.
      QMap< double, double > extinction;  
      //! An associative array of refraction coefficients indexed by wavelength.
      QMap< double, double > refraction;
      //! An associative array of fluorescence coefficients indexed by wavelength.
      QMap< double, double > fluorescence;
      
      //! The list of ingredients
      QList< US_BufferComponent > component;  //!< A list of components that 
                                      //!< make up the buffer.
      QList<US_CosedComponent>    cosed_component; //!< A list of cosedimenting components that make up the buffer.
      QList< double > concentration;  //!< Concentrations for each component.
      QStringList                 componentIDs;   //!< An aux list for disk input of buffer components.
      QStringList                 cosed_componentIDs; //!< An aux list for disk input of cosed components.

      // Constructor of a null buffer
      US_Buffer();

      //! \brief Write the buffer to a disk file
      //! \param filename  The full path, including filename.
      //! \param error Optional diagnostic output, cleared on entry and populated on failure.
      //! \return A boolean success or failure. Returns false without modifying the file if
      //!         any cosedimenting component has non-finite or negative conc or d_coeff.
      bool           writeToDisk( const QString&, QString* error = nullptr ) const;

      //! \brief Find a buffer file on the disk
      //! \param path  The full path of the directory to search
      //! \param guid  The GUID of the desired buffer 
      //! \param newFile A reference to a boolean variable.  Sets
      //!                false if the buffer exists, true otherwise.
      //! \return The file name of the buffer.  If newFile is true
      //!         the name is the next in the B???????.xml numeric sequence
      //!         but does not yet exist.
      static QString get_filename( const QString& path, const QString& guid, 
                                   bool& newFile );

      //! \brief Read a buffer from a disk file
      //! \param filename  The full path, including filename.
      //! \param error Optional diagnostic output, cleared on entry and populated on failure.
      //! \return A boolean success or failure. The file's extinction, refraction
      //!         and fluorescence values replace the ones the buffer held. On
      //!         failure (an unreadable file, malformed or truncated XML, no
      //!         buffer element, or a cosedimenting component with invalid,
      //!         non-finite, or negative conc / d_coeff) the buffer is unchanged.
      bool           readFromDisk( const QString&, QString* error = nullptr );

      //! \brief Write a new buffer to the DB.
      //! \param db An open database connection
      //! \param private_buffer An indication to mark the buffer
      //!        public "0" or private "1";
      //! \param error Optional diagnostic output, cleared on entry. Preserves
      //!        transaction errors even if rollback changes the DB error state.
      //! \return The bufferID of the new buffer, or a negative error: -9 failed
      //!         lookup, -1 failed insert, -2 failed update, -3 failed component
      //!         delete, -4 failed component write or cosedimenting validation rejection
      //!         (duplicate GUIDs/names, a nonempty GUID that is not a UUID, or
      //!         non-finite or negative conc / d_coeff), -5 failed extinction-profile
      //!         write, -6 failed disk copy (DB already committed), -7 failed begin,
      //!         -8 failed commit (rolled back, nothing kept), -10 unconfirmed rollback
      //!         (the error text says whether anything may have been kept).
      //! Joins an existing transaction, otherwise owns a new one. When joining,
      //! the owner MUST roll back on failure; success returns a provisional ID,
      //! leaves spectrum flags pending, and does not write a disk copy.
      //! Owned DB writes use one transaction; DB failures restore the previous bufferID
      //! and leave spectrum flags pending. Requires transactional tables and
      //! procedures without implicit commits (see IUS_DB2::beginTransaction).
      //! An unconfirmed rollback (-10) requires reconciliation before retrying.
      int            saveToDB( IUS_DB2* = 0, const QString = "1", QString* error = nullptr );

      //! \brief Read a buffer from the DB
      //! \param db  An open database connection
      //! \param bufID  ID number in string format of the buffer to be read.
      //! \param error Optional diagnostic output, cleared on entry and populated on failure.
      //! \return A boolean success or failure. On failure (a failed query, a
      //!         missing buffer row, an unreadable component, or a cosedimenting
      //!         component with non-finite or negative conc / d_coeff) the buffer is
      //!         unchanged. Requires the buffercosedLink table and
      //!         get_cosed_components procedure from ehb54/us3_sql#65; any
      //!         query error other than OK or NOROWS fails. A buffer with no
      //!         stored profile loads with empty extinction values.
      bool           readFromDB( IUS_DB2*, const QString&, QString* error = nullptr );

      //! \brief Get spectrum data from the DB for a type
      //! \param db An open database connection
      //! \param type The type of data to retrieve.  One of:  "Extinction", 
      //!             "Refraction", or "Fluorescence"
      void getSpectrum( IUS_DB2*, const QString& );

      //! \brief Put spectrum data to the DB for a type
      //! \param db An open database connection
      //! \param type The type of data to put to the DB.  One of:  "Extinction",
      //!             "Refraction", or "Fluorescence"
      void putSpectrum( IUS_DB2*, const QString& ) const;

      //! \brief Compute composite density,viscosity coefficients
      //! \param d_coeff Output array of composite density coefficients
      //! \param v_coeff Output array of composite viscosity coefficients
      void compositeCoeffs( double*, double* );

      //! \brief Partition cosedimenting components into upper excess, lower excess, and equal layers.
      //! \param comps Input list of cosedimenting components.
      //! \param upper_cosed Output map of components in excess in the upper (overlaying) layer.
      //! \param lower_cosed Output map of components in excess in the lower layer.
      //! \param equal_cosed Output map of components with equal concentrations in both layers.
      //! \param error Optional diagnostic output cleared on entry and populated on failure.
      //! \return True on success, or false (clearing all output maps) if a layer contains duplicate names.
      static bool    split_cosed_layers( const QList<US_CosedComponent>&   comps,
                                         QMap<QString, US_CosedComponent>& upper_cosed,
                                         QMap<QString, US_CosedComponent>& lower_cosed,
                                         QMap<QString, US_CosedComponent>& equal_cosed,
                                         QString*                          error = nullptr );

      //! \brief A debug function to write buffer contents to stderr
      void dumpBuffer( void ) const;

   private:
      bool readBuffer( QXmlStreamReader&, QString* error = nullptr );
      void readSpectrum( QXmlStreamReader& );
};
#endif
