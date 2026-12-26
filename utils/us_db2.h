//! \file us_db2.h
#ifndef US_DB2_H
#define US_DB2_H

#include <QtCore>
#include "ius_db2.h"  // Include the interface

// The supercomputer does not use the DB
#ifndef NO_DB
#include "mysql.h"
#endif
#include "us_extern.h"

/*! \brief This class provides connectivity and convenience functions
           for database access in the US3 system.
*/

class US_UTIL_EXTERN US_DB2 : public IUS_DB2
{
public:

    /*! \brief Generic constructor for the US_DB2 class. Initialization is
        performed but database connection is not attempted.
    */
    US_DB2();

    /*! \brief Constructor for the US_DB2 class. Initialization is performed
        and connection is attempted. Connects to a database using the currently
        defined database stored by US_Config and \ref US_Settings. This
        constructor uses an SSL connection.

        \param masterPW Master password to decrypt DB password
    */
    US_DB2( const QString& );

    /*! \brief Generic destructor for the US_DB2 class. Database connection
        is terminated and any resources in use are closed and deleted.
        A transaction still open is rolled back first.
    */
    ~US_DB2() override;

    // Methods from IUS_DB2 interface

    /*! \brief Provides a quick test of database connectivity
        to ensure that the parameters in the database setup are correct.
        The database is merely opened and then immediately closed.

        \param host     The name of the host of the database server.
        \param dbname   The name of the database to access.
        \param user     The user name that can access the database.
        \param password The unencrypted password for the database/user.
        \param error    A reference to a string for error responses.
    */
    bool test_db_connection( const QString& host, const QString& dbname,
                             const QString& user, const QString& password,
                             QString& error ) override;

    /*! \brief Provides a quick test of database connectivity
        over an SSL connection. The database is merely opened and
        then immediately closed.

        \param host     The name of the host of the database server.
        \param dbname   The name of the database to access.
        \param user     The user name that can access the database.
        \param password The unencrypted password for the database/user.
        \param email    The email address of the investigator
        \param pw       The investigator's password
        \param err      A reference to a string for error responses.
    */
    bool test_secure_connection( const QString& host, const QString& dbname,
                                 const QString& user, const QString& password,
                                 const QString& email, const QString& pw,
                                 QString& err ) override;

    //! Whether the database server rejected the most recent connection credentials.
    bool loginRejected() const;

    /*! \brief Connects to a database using the currently defined database
        stored by US_Config and \ref US_Settings. This constructor
        uses an SSL connection.

        \param masterPW Master password to decrypt DB password
        \param err      A reference to a string for error responses.
    */
    bool connect( const QString& masterPW, QString& err ) override;

    /*! \brief Connects to a database using authentication parameters
        supplied in the argument list.

        \param host     The name of the host of the database server.
        \param dbname   The name of the database to access.
        \param user     The user name that can access the database.
        \param password The unencrypted password for the database/user.
        \param err    A reference to a string for error responses.
    */
    bool connect( const QString& host, const QString& dbname,
                  const QString& user, const QString& password,
                  QString& err ) override;

    /*! \brief Connect and authenticate with explicit credentials.

        connect( masterPW, err ) reads the stored database profile, and writes
        it back when the account's email has changed.  This takes the same
        values as arguments and reads or writes no settings, for a program
        that has no profile.

        Unlike the connect() that takes host, database, user and password, it
        also calls validate_user.  Every stored procedure takes the caller's
        identity as its first two arguments and runs only after validate_user
        has accepted it.

        Not on IUS_DB2: code using the interface receives a connection that is
        already open and authenticated.

        \param host           Host name, optionally host:port
        \param dbname         Database name
        \param user           Database user
        \param password       That user's password
        \param personGUID     The US3 investigator's GUID
        \param personPassword That investigator's US3 password
        \param err            Set to the reason on failure
        \return True if connected and authenticated
    */
    //! \brief Connect to a database entry with its passwords already in hand,
    //! as US_Settings::defaultDB() gives the entry. An email changed in the
    //! database is saved back to the entry. A failure leaves the connection
    //! reporting NOT_CONNECTED and why.
    bool connectProfile( const QStringList& profile, const QString& databasePassword, const QString& personPassword, QString& err );

    bool                         connectAuthenticated( const QString& host,
                                                       const QString& dbname,
                                                       const QString& user,
                                                       const QString& password,
                                                       const QString& personGUID,
                                                       const QString& personPassword,
                                                       QString&       err );

    //! Transaction error formats; %1 is the refused operation or the server's error text.
    static constexpr const char* transactionOpenMessage = "%1: a transaction is already open";
    static constexpr const char* noTransactionMessage   = "%1: no transaction is open";
    static constexpr const char* commitUnknownMessage =
       "the connection was lost during the commit, so whether it took effect is unknown: %1";
    static constexpr const char* serverRollbackMessage =
       "the server had already rolled the transaction back after a deadlock, so nothing written in it was kept "
       "and the statements after it were not run";
    static constexpr const char* transactionEndedByMessage =
       "the transaction ended during \"%1\", so the statements after it were not run; "
       "some rows written in it may have been kept";
    static constexpr const char* transactionEndedMessage =
       "the transaction had already ended, by an implicit commit or a rollback by the server, "
       "so some rows written in it may have been kept";

    bool transactionActive() const final
    {
       return inTransaction;
    }

    /*! \brief Begin a transaction with START TRANSACTION. See IUS_DB2. */
    bool                         beginTransaction( QString& error ) final;

    /*! \brief Commit the open transaction. See IUS_DB2. */
    bool                         commitTransaction( QString& error ) final;

    /*! \brief Roll back the open transaction. See IUS_DB2. */
    bool                         rollbackTransaction( QString& error ) final;

    /*! \brief Implements a simple query on the active database
        connection, cleaning up any unused results from a previous query.

        \param sqlQuery    A string containing the US3 query to execute.
    */
    void rawQuery( const QString& sqlQuery ) override;

    /*! \brief Implements a query on the active database connection,
        cleaning up any unused results from a previous query. StatusQuery()
        returns the integer status of the query from the US3 database,
        but no other result data. Useful for INSERT, UPDATE and DELETE
        style queries.

        \param sqlQuery    A string containing the US3 query to execute.
    */
    int statusQuery( const QString& sqlQuery ) override;

    /*! \brief An overloaded method that builds the statusQuery string from
        the passed arguments and the stored DB settings.

        \param arguments A list that contains the function name and any
                         additional arguments needed.
    */
    int statusQuery( const QStringList& arguments ) override;

    /*! \brief Like statusQuery(), but returns the columns of the first result
        row in \a firstRow, the status first.

        \param arguments A list that contains the function name and any
                         additional arguments needed.
        \param firstRow  Receives the columns of the first row.
    */
    int                          statusQueryRow( const QStringList& arguments, QStringList& firstRow ) override;

    /*! \brief Like statusQueryRow(), and when the status is zero also returns
        the rows of the next result set in \a rows.
    */
    int statusQueryRows( const QStringList& arguments, QStringList& firstRow, QList<QStringList>& rows ) override;

    //! \brief Runs the authenticated CALL and leaves the first result set unread.
    void                         resultQuery( const QStringList& arguments ) override;

    /*! \brief Implements a query on the active database connection,
        cleaning up any unused results from a previous query. FunctionQuery()
        returns the integer status of the query from the US3 database,
        but no other result data. Useful for COUNT style queries. Uses
        a SELECT command.

        \param arguments A list that contains the function name and any
                         additional arguments needed.
    */
    int functionQuery( const QStringList& arguments ) override;

    /*! \brief Implements a general-purpose query on the active database
        connection, cleaning up any unused results from a previous query.
        Query() can be used for INSERT, UPDATE, or DELETE style queries,
        but statusQuery() is easier to use in those cases. With SELECT
        queries, Query() retrieves the result set and prepares to return
        individual values using the next() and value() methods. Use the
        numRows() method to find out how many rows there are.

        \param sqlQuery  A string containing the US3 query to execute.
    */
    void query( const QString& sqlQuery ) override;

    //! \brief A \a method to generate and make a CALL to the database
    //!        and automatically add the user's guid and
    //!        password.\n\n
    //!  Queries are normally in the form of:\n
    //!  CALL function_name( guid, pw, [arg1,] ... )
    //!  \param arguments A list that contains the function name and any
    //!                   additional arguments needed.
    void query( const QStringList& arguments ) override;

    /*! \brief Fetches the next row in the result set, if one exists.
        Returns TRUE if the operation has been successful, or FALSE
        if there are no more rows. Use the value() function to
        retrieve the individual values in the row.
    */
    bool next() override;

    /*! \brief Returns the value of one column in the current row of
        the result set. This function can be called repeatedly to retrieve
        values for all columns in the row. If there are n columns in
        the row, the columns are numbered 0...n-1. Value() returns
        the QVariant() type in cases where the data type is unknown,
        or if the index is out of bounds. Use next() to advance the row pointer.

        \param index   The column number in the current row.
    */
    QVariant value( unsigned index ) override;

    //! \brief The column's bytes in the current row with their stored length, so binary
    //! data with NUL bytes is whole. Empty for NULL or an index out of bounds.
    QByteArray bytesValue( unsigned index ) override;

    /*! \brief Returns TRUE if the US3 system is connected to a database,
        or returns FALSE otherwise.
    */
    bool isConnected() override;

    //! \brief The server and database a connect call reached.
    QString                      instance() const override
    {
       return reached;
    }

    /*! \brief Returns the number of rows returned in the current result
        set.
    */
    int numRows() override;

    /*! \brief Returns a text string containing the most recent error encountered
        by the US3 database system. If a query did not result in an error,
        lastError() might return a text string describing the previous error,
        or it might return an empty string indicating that there was no error. If
        you wish to determine if there has been an error, call lastErrno() first
        and then call lastError() to find out what the error was.
    */
    QString lastError() override;

    /*! \brief Returns the integer status code of the most recent query performed
        by the US3 database system. If a query did not result in an error, then
        lastErrno() will return 0. If the status code is not 0, then you can use the
        status code itself to determine what went wrong, or you can call lastError()
        for a text string describing the error.
    */
    int lastErrno() override;
    Failure                      lastFailure() override;

    /*! \brief Returns the ID of the row resulting from the most recent INSERT or
        UPDATE statement.
    */
    int lastInsertID() override;

    int                          lastServerErrno() override;

    /*! \brief Returns the most recent debug statement. This is only used in the
               development of the MySQL stored routines. To use it, one would
               issue a statement like this inside a stored routine:

               SET \@DEBUG = 'A Debugging message';

               lastDebug() returns only the string that is currently assigned to
               \@DEBUG
    */
    QString lastDebug() override;

    /*! \brief Loads raw binary data from a file and writes it to the
               database. This makes writing a record with binary information
               in it a two-step process---first write the record with the
               rest of the information using statusQuery(), get the table ID
               for that record using lastInsertID(), and finally write the
               corresponding binary information into the same record
               using writeBlobToDB(). WriteBlobToDB() will return
               dbStatus.ERROR if the file cannot be opened, or pass through
               any error codes returned by the db.

        \param filename The complete and absolute pathname of the file with
               the binary data. WriteBlobToDB() will try to open the file
               and read the raw binary data.

        \param procedure The name of the MySQL stored procedure that will
               accept the data and write it to the database. The procedure
               must implement a parameter list as follows:<br><br>
               CALL procedure( yourGUID, yourPassword, tableID, blobData,
               checksum ); where checksum is an MD5 checksum<br><br>

        \param tableID The integer primary-key index of the record that the
               raw binary data should be written to.
    */
    int writeBlobToDB( const QString& filename, const QString& procedure, const int tableID ) override;

    /*! \brief Reads raw binary data from the database and writes it to the
               specified file. This makes reading a record with binary information
               in it a two-step process---first get the rest of the record
               with query(), and then use the table ID for that record
               to read the corresponding binary information to a file
               using readBlobFromDB(). ReadBlobFromDB() will return
               dbStatus.ERROR if the file cannot be opened or not every byte
               can be written to it (see writeBlobFile()), or pass through
               any error codes returned by the db.

        \param filename The complete and absolute pathname of the file to
               write the binary data to. ReadBlobFromDB() will try to open
               the file and write the raw binary data to it.

        \param procedure The name of the MySQL stored procedure that will
               read the data from the database. The procedure
               must implement a parameter list as follows:<br><br>
               CALL procedure( yourGUID, yourPassword, tableID); and should
               return two fields: the blob data and an MD5 checksum

        \param tableID The integer primary-key index of the record that
               contains the raw binary data.
    */
    int readBlobFromDB( const QString& filename, const QString& procedure, const int tableID ) override;

    /*! \brief Inserts escape codes into a string, preparing the string to be inserted
               into a mysql database

        \param to A reference to a data structure where the escaped string will go

        \param from A reference to the source string

        \param length The length of the source data
    */
    unsigned long mysqlEscapeString( QByteArray& to, QByteArray& from, unsigned long length ) override;

    /*! \brief Composes a stored-procedure invocation from its arguments

        The guid and password are passed as the first two procedure
        arguments.  Every argument, the credentials included, has its
        backslashes, single quotes and NULs escaped, so callers pass values
        raw.  No connection is involved.

        \param keyword    The leading SQL keyword, "CALL" or "SELECT"

        \param arguments  The procedure name followed by its arguments

        \param guid       The session guid, passed as the first argument

        \param password   The user password, passed as the second argument

        \return The composed query, or an empty string if arguments is empty
                or the procedure name is not a plain identifier
    */
    static QString               composeQuery( const QString&     keyword,
                                               const QStringList& arguments,
                                               const QString&     guid,
                                               const QString&     password );

    //! Error format when a procedure name is refused; %1 is the name.
    static constexpr const char* invalidProcedureMessage = "not a valid procedure name: '%1'";

    /*! \brief Writes downloaded blob data to a file, as readBlobFromDB() does.

        \param filename The file to write; it is created or truncated.
        \param data     The bytes to write.
        \param error    Set to a description when the write fails.

        \return OK when every byte was written and flushed.  DBERROR when the
                file cannot be opened, or when fewer bytes were written or the
                flush failed (e.g. a full disk); a partly written file is then
                removed.
    */
    static int                   writeBlobFile( const QString& filename, const QByteArray& data, QString& error );

    //! \brief One read the process made through query( QStringList ) or readBlobFromDB().
    struct ReadRecord
    {
       QString call;    //!< Procedure and its arguments, without the user's credentials
       int     status;  //!< The procedure's status
       int     rows;    //!< Rows in the data set, or bytes for a blob
       QString sha256;  //!< SHA-256 of the returned data
    };
    //! \brief Starts (or stops) recording every read in this process; starting clears the record.
    static void                  setReadLog( bool on );
    //! \brief The reads recorded since setReadLog( true ), in the order made.
    static QList<ReadRecord>     readLog();

    //! \brief Ends the process-wide worker connection (US3_DB_SHARED_SNAPSHOT) with a rollback. No US_DB2 object may be used afterwards.
    static void                  endSharedSnapshot();
    //! \brief Row inserts, updates and deletes the worker connection's session has made, or -1 with \a problem set.
    static int                   sharedSessionWrites( QString& problem );

 private:
    unsigned int connectionError = 0;
    bool         connected       = false;
    //! What instance() returns.
    QString      reached;
    //! \brief Starts the worker's one read snapshot on the open connection (US3_DB_SHARED_SNAPSHOT).
    bool         startSharedSnapshot( QString& err );
    bool       inTransaction        = false;
    //! A deadlock in the open transaction, after which the server rolled it back.
    bool       rolledBackByDeadlock = false;
    //! The open transaction ended before the caller committed it (an implicit
    //! commit, a procedure's own COMMIT or ROLLBACK, or a deadlock); later
    //! statements are refused until the caller commits or rolls back.
    bool       transactionLost      = false;
    //! Why transactionLost was set, naming the statement that ended it.
    QString    transactionLostText;
    //! Set by rawQuery(): the statement was refused, not run.
    bool       statementRefused          = false;
    //! Set by rawQuery(): this statement ended the open transaction.
    bool       statementEndedTransaction = false;
    //! The last statement whose results may still be unread. Reading them
    //! brings the transaction status up to date, so a procedure that commits
    //! after returning a result set is named when they are drained.
    QString    pendingStatement;
#ifndef NO_DB
    MYSQL*     db;
    MYSQL_RES* result;
    MYSQL_ROW  row = nullptr;
#endif
    QString    email;
    QString    userPW;
    QString    guid;

    QString    caFile;
    QString    error;
    int            db_errno = NOT_CONNECTED;
    //! What lastServerErrno() returns.
    int            server_errno = 0;

    //! \brief Consume and discard any result sets still pending on the
    //!        connection.
    //!
    //! Every query here leaves its results in place for value()/next() to
    //! read, and a CALL leaves an extra status set behind that as well.  The
    //! next query cleans up before it runs, so ordinary use never notices --
    //! but anything that talks to the connection without going through a
    //! query, transaction control included, has to clear it first or the
    //! server answers "Commands out of sync".
    void           drainResults();

    //! \brief True if the server no longer has a transaction open.
    bool           transactionEndedEarly();

    //! \brief Records a failed statement's error if it rolled the open
    //!        transaction back.  Call while the error is still current.
    void           noteStatementError();

    //! \brief Why the transaction ended before commit or rollback: the
    //!        deadlock if one was recorded, otherwise that rows may have been kept.
    QString        transactionEndedText() const;

    //! \brief Refuses a statement after the open transaction was lost, with
    //!        the reason in lastError(); sets statementRefused.
    bool           refuseAfterLostTransaction();

    //! \brief After a statement succeeds inside a transaction, records it if
    //!        the server no longer has the transaction open.
    void           noteTransactionEnd( const QString& sqlQuery );

    //! \brief Reads the result sets \p sqlQuery still has pending, leaving
    //!        `result` alone, then checks whether it ended the transaction.
    //!        Sets statementEndedTransaction if it did.
    //! \return False, with the reason in `error`, when a statement after the
    //!         results already read failed.
    bool           finishResults( const QString& sqlQuery );

    //! \brief Records a failure reading a statement's result sets, and returns
    //!        why: the server's error, or that it rolled the transaction back.
    QString        noteResultError();

    //! \brief After drainResults(): records whether the statement whose
    //!        results were drained ended the transaction, naming it.
    void           notePendingStatementEnd();

    //! \brief Escapes \p value for use inside a single-quoted SQL literal.
    static QString escapeLiteral( QString value );

    //! \brief True if \p name is a plain identifier that is safe to
    //!        interpolate as a procedure name.
    static bool    isProcedureName( const QString& name );

    //! \brief Fails a query whose procedure name isProcedureName refused,
    //!        without sending anything.  Returns DBERROR.
    int            refuseArguments( const QStringList& arguments );

    QString    buildQuery      ( const QStringList& );
    QString    buildQuerySelect( const QStringList& );
    bool       configure_ssl   ( QString& err );
};
#endif
