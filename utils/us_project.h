//! \file us_project.h
#ifndef US_PROJECT_H
#define US_PROJECT_H

#include "ius_db2.h"
#include "us_extern.h"
#include "us_record_delete.h"

/*! \class US_Project
           This class provides the ability to enter information about a
           new project, and to select the project.
           */

class US_UTIL_EXTERN US_Project
{
public:

    //! \brief   Some status codes to keep track of where project data has been saved to
    enum projectStatus
    {
        NOT_SAVED,                           //!< The file has not been saved
        EDITING,                             //!< Data is being edited; certain operations not permitted
        HD_ONLY,                             //!< The file has been saved to the HD
        DB_ONLY,                             //!< The file has been saved to the DB
        BOTH                                 //!< The file has been saved to both HD and DB
    };

    int              projectID;          //!< The ID of the project
    QString          projectGUID;        //!< The GUID of the project
    QString          goals;              //!< A detailed description of the goals of the research
    QString          molecules;          //!< Proteins/DNA molecules involved, and mw
    QString          purity;             //!< Approximate purity of the samples, in %
    QString          expense;            //!< Expense of providing appropriate concentration ok
    QString          bufferComponents;   //!< A text listing of buffer components
    QString          saltInformation;    //!< Explanation of an acceptable salt concentration
    QString          AUC_questions;      //!< Questions research is attempting to answer with the AUC
    QString          expDesign;          //!< Experiment design
    QString          notes;              //!< Special instructions, notes, questions
    QString          projectDesc;        //!< A description of the project
    QString          status;             //!< Project status

    projectStatus    saveStatus;         //!< Most recent save status
    QDateTime        lastUpdated;        //!< Last date-time updated

    //! \brief Generic constructor for the US_Project class.
    US_Project();

    //! A null destructor.
    ~US_Project() {};

    /*! \brief    Function to read an entire project structure from the disk

        \param    guid The GUID of the project to look for
        \return   One of the IUS_DB2 error codes
    */
    int readFromDisk( QString& );

    /*! \brief    Function to read an entire project structure from the DB

        \param    projectID The database projectID of the desired project
        \param    db For database access, an open database connection
        \return   One of the IUS_DB2 error codes
    */
    int readFromDB( int projectID, IUS_DB2* db );

    //! \brief    Quick method to zero out the project attributes
    void clear();

    //! \brief    Method to save the current project to disk
    void saveToDisk();

    /*! \brief    Function to save the project information to db

        \param    db For database access, an open database connection
        \return   One of the IUS_DB2 error codes
    */
    int saveToDB( IUS_DB2* db );

    /*! \brief    Function to save the project information to db with specific investigator ID

        \param    invID_passed The investigator ID to use
        \param    db For database access, an open database connection
        \return   One of the IUS_DB2 error codes
    */
    int saveToDB_auto( int invID_passed, IUS_DB2* db );

    //! The outcome of one atomic save; the outcome name is what callers branch on.
    struct SaveResult
    {
          QString    outcome;       //!< SAVED, REPLAYED, STALE_REVISION, ..., or UNCHANGED when nothing was sent
          int        projectID = 0; //!< Set for SAVED and REPLAYED
          QString    projectGUID;   //!< Set for SAVED and REPLAYED
          qulonglong revision = 0;  //!< The project's revision, for SAVED and REPLAYED
          QString    detail;        //!< The connection's error text, or why nothing was sent

          //! True when the project is stored: SAVED or REPLAYED
          bool       stored() const
          {
             return outcome == "SAVED" || outcome == "REPLAYED";
          }
    };

    //! Builds the save payload JSON: a create when \p stored is null, otherwise an edit of only what differs from it.
    //! \p changed is false for an edit that changes nothing; \p error is set when the project cannot be sent.
    QString    buildSavePayload( int ownerID, const US_Project* stored, bool& changed, QString& error ) const;

    //! Saves through the atomic routine; an edit that changes nothing is not sent. A new GUID is used when \p requestKey is empty.
    //! \p inImport saves inside the caller's open transaction (save_project_in_import).
    SaveResult saveAtomic( IUS_DB2*          db,
                           int               ownerID,
                           const US_Project* stored           = nullptr,
                           qulonglong        expectedRevision = 0,
                           const QString&    requestKey       = QString(),
                           bool              inImport         = false );

    //! \brief    Function to delete the current project from disk, if it exists
    void deleteFromDisk();

    /*! \brief    Function to delete the current project from the db, if it exists.
                  The project is kept, and PROJECT_IN_USE returned, while any
                  experiment is linked to it.

        \param    db For database access, an open database connection
        \param    error Set to the server's text when it refuses; cleared otherwise
        \return   One of the IUS_DB2 error codes. A refused project is kept as it was.
    */
    int        deleteFromDB( IUS_DB2* db, QString* error = nullptr );

    /*! \brief    Function to list the experiments in the db that are linked to
                  the current project

        \param    db For database access, an open database connection
        \param    runIDs The function will return the run IDs here, empty if none
        \return   One of the IUS_DB2 error codes. DBERROR if the db has no
                  get_project_experiments procedure.
    */
    int        linkedExperiments( IUS_DB2* db, QStringList& runIDs );

    /*! \brief   The same delete through the atomic procedure where the server has it, else the legacy one.

        \param    report Set to the message to show; may be null
        \param    base The revision the project was selected with; read now when null or not for this project
        \return   OK when deleted or not stored, else a status; a refused project is kept as it was.
    */
    int        deleteFromDB( IUS_DB2* db, US_RecordDelete::Report* report, const US_RecordDelete::Base* base );

    /*! \brief    Function to find the filename of a project on disk, if it exists.
                  Returns true if successful, false otherwise

        \param    guid The GUID of the project to look for on disk
        \param    filename The function will return the filename here if it is found
    */
    bool diskFilename( const QString& guid, QString& filename );

    /*! \brief    Function to find out where the project xml files are stored on disk
                  Returns true if successful, false otherwise

        \param    path The function will return the path here if it is found
    */
    bool diskPath( QString& path );

    //! \brief Displays the contents of the class variables in qDebug() statements
    void show();

private:

    void readProjectInfo( QXmlStreamReader& xml );
    QString get_filename( const QString& path, bool& newFile );
    int     lookupProjectID( IUS_DB2* db );
};
#endif
