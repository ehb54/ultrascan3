//! \file us_solution.h
#ifndef US_SOLUTION_H
#define US_SOLUTION_H

#include "us_analyte.h"
#include "us_buffer.h"
#include "us_db2.h"
#include "us_extern.h"
#include "us_record_delete.h"

/*! \class US_Solution
           This class provides the ability to associate the solution
           parameters, buffers, and analytes with the appropriate
           cell / channel / wavelength combination in the experiment.
*/
           
class US_UTIL_EXTERN US_Solution
{
   public:

      //! Class that contains information about the individual analytes
      class US_UTIL_EXTERN AnalyteInfo
      {
         public:
         US_Analyte    analyte;           //!< The analyte information
         double        amount;            //!< The amount of the analyte in the solution

         //! Constructor for the AnalyteInfo class
         AnalyteInfo();

         //! Test for equality
         bool          operator==( const AnalyteInfo& ) const;

      };

      //! \brief   Some status codes to keep track of where solution data has been saved to
      enum solutionStatus
      {
         NOT_SAVED,                           //!< The file has not been saved
         EDITING,                             //!< Data is being edited; certain operations not permitted
         HD_ONLY,                             //!< The file has been saved to the HD
         DB_ONLY,                             //!< The file has been saved to the DB
         BOTH                                 //!< The file has been saved to both HD and DB
      };

      //! The longest description, in characters, that the LIMS
      //! solution.description column (VARCHAR(80)) holds.
      static constexpr int   descriptionLimit = 80;

      int              solutionID;         //!< The ID of the solution for this triple
      QString          solutionGUID;       //!< The GUID of the solution for this triple
      QString          solutionDesc;       //!< A description of the solution 
      US_Buffer        buffer;             //!< The associated buffer information
      QList< AnalyteInfo > analyteInfo;    //!< A list of the analyte information
      double           commonVbar20;       //!< The weighted average vbar of all analytes present ( 20 degrees C)
      double           storageTemp;        //!< The temperature that the solution was stored
      QString          notes;              //!< Notes on the channel solution
      solutionStatus   saveStatus;         //!< Most recent save status

      bool             replace_spectrum;
      bool             new_or_changed_spectrum;
      
      //! extinction[ wavelength ] <=> value
      QMap< double, double > extinction;

      //! \brief Generic constructor for the US_Solution class.
      US_Solution();

      //! A null destructor. 
      ~US_Solution() {};

      /*! \brief    Function to read an entire solution structure from the disk

          \param    guid The GUID of the solution to look for
          \return   One of the IUS_DB2 error codes. On failure the solution is
                    cleared, never partly loaded.
      */
      int readFromDisk( QString& );

      /*! \brief    Function to read an entire solution structure from the DB

          \param    solutionID The database solutionID of the desired solution
          \param    db For database access, an open database connection
          \return   One of the IUS_DB2 error codes: NO_SOLUTION, NO_BUFFER or
                    NO_ANALYTE when a required row is missing or unreadable, or a
                    failed query's status. On failure the solution is cleared, never
                    partly loaded.
      */
      int readFromDB  ( int, IUS_DB2* = 0 );

      /*! \brief    Describe why readFromDB failed, for a message to the user

          \param    status  The status readFromDB returned
          \param    dbError The connection's lastError(), used for any other status
      */
      static QString         readErrorText( int, const QString& );

      //! \brief    Quick method to zero out the solution attributes
      void clear             ( void );

      /*! \brief    Method to save the current solution to disk, with its buffer
                    and analyte files

          \return   True when the solution file, the buffer file (when the buffer
                    has a GUID and no file yet) and every analyte file are written.
                    False when the solution lacks a description or a valid buffer,
                    or any of those writes fails; saveStatus then is unchanged.
      */
      bool                   saveToDisk( void );

      //! \brief    Stores the buffer and analytes the database does not hold yet.
      //! \param    inImport Save in the import's open transaction
      //! \return   OK, NO_BUFFER, NO_ANALYTE or a failed query's status
      int                    saveConstituents( IUS_DB2*, bool inImport = false );

      //! \brief    Stores a new or changed spectrum of the stored solution.
      //! \return   OK, or DBERROR when the spectrum could not be written
      int                    saveSpectrum( IUS_DB2* );

      /*! \brief    Function to save the solution information to db

          \param    expID The ID of the experiment this solution is associated with
          \param    channelID The ID of the channel
          \param    db For database access, an open database connection
      */
      int saveToDB           ( int = 1, int = 1, IUS_DB2* = 0 );

      //! \brief    Function to delete the current solution from disk, if it exists
      int deleteFromDisk    ( void );

      /*! \brief    Function to delete the current solution from the db, if it exists

          \param    db For database access, an open database connection
      */
      int deleteFromDB      ( IUS_DB2* = 0 );

      //! The same delete through US_RecordDelete: atomic when the server has it, otherwise the legacy procedure.
      //! \p base is read now when null or not valid.
      int                    deleteFromDB( IUS_DB2* db, US_RecordDelete::Report* report, const US_RecordDelete::Base* base );

      /*! \brief    Function to find the filename of a solution on disk, if it exists.
                    Returns true if successful, false otherwise

          \param    guid The GUID of the solution to look for on disk
          \param    filename The function will return the filename here if it is found
      */
      bool diskFilename      ( const QString& , QString& );

      /*! \brief    Function to find out where the solution xml files are stored on disk
                    Returns true if successful, false otherwise

          \param    path The function will return the path here if it is found
      */
      bool diskPath          ( QString& );

      //! The outcome of one atomic save; the outcome name is what callers branch on.
      struct SaveResult
      {
            QString    outcome;        //!< SAVED, REPLAYED, STALE_REVISION, ..., or UNCHANGED when nothing was sent
            int        solutionID = 0; //!< Set for SAVED and REPLAYED
            QString    solutionGUID;   //!< Set for SAVED and REPLAYED
            qulonglong revision = 0;   //!< The solution's revision, for SAVED and REPLAYED
            QString    detail;         //!< The connection's error text, or why nothing was sent

            //! True when the solution is stored: SAVED or REPLAYED
            bool       stored() const
            {
               return outcome == "SAVED" || outcome == "REPLAYED";
            }
      };

      //! \brief Decimal text of an amount, as the save payload carries it. Empty for a negative or non-finite amount.
      static QString formatAmount( double );

      /*! \brief Builds the save payload JSON: a create when \p stored is null, otherwise an edit
                 that carries only what differs from \p stored (the solution as last read).
          \param ownerID  The person who owns the solution
          \param stored   The stored solution, or null for a create
          \param changed  Set false for an edit that changes nothing; the payload is then empty
          \param error    Set when the solution cannot be sent
      */
      QString        buildSavePayload( int, const US_Solution*, bool&, QString& ) const;

      /*! \brief Saves through the atomic routine; an edit that changes nothing is not sent.
          \param db               An open authenticated connection
          \param ownerID          The person who owns the solution
          \param stored           The stored solution for an edit, null for a create
          \param expectedRevision The revision the edit is based on; unused for a create
          \param requestKey       A GUID to retry a request under; a new one when empty
          \param inImport         Save inside the caller's open transaction (save_solution_in_import)
      */
      SaveResult     saveAtomic( IUS_DB2*,
                                 int,
                                 const US_Solution* = nullptr,
                                 qulonglong         = 0,
                                 const QString&     = QString(),
                                 bool               = false );

      //! \brief Function to count occurrences of solution in protocols
      //! \param    dbP  Pointer to database connection or NULL if local test
      //! \returns       Count of this solution in protocols, or -1 if the DB
      //!                protocols could not be read
      int countInProtocols   ( IUS_DB2* = 0 );

      //! \brief Copy constructor; copies every member
      US_Solution( const US_Solution& ) = default;

      //! \brief An overloaded assignment operator
      US_Solution&           operator=( const US_Solution& );

      //! \brief Displays the contents of the class variables in qDebug() statements
      void show              ( void );

   private:

      void readSolutionInfo  ( QXmlStreamReader& xml );
      int     loadFromDisk( QString& );
      int readBufferDiskGUID ( US_Buffer& , QString& );
      bool    saveBufferDisk( void ) const;
      bool    saveAnalytesDisk( void );
      QString get_filename   ( const QString&, bool& ) const;
      int analyte_type       (const QString& antype);
      QString analyte_typetext( int );
      bool solutionInUse     ( QString& );
      bool solutionInProtocol( const QString, const bool );
};
#endif
