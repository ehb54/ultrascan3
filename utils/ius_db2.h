//! \file ius_db2.h
#ifndef IUS_DB2_H
#define IUS_DB2_H

#include <QtCore>

/**
 * @brief Interface for US_DB2 database operations
 * Based on actual usage in tests and US_Project class
 */
class IUS_DB2
{
public:
    // Default constructor
    IUS_DB2() = default;

    // Constructor with password parameter
    IUS_DB2(const QString& pw) { Q_UNUSED(pw); }

    virtual ~IUS_DB2() = default;

    // Database status codes (needed for return values)
    enum dbStatus
    {
       OK                 = 0,   //!< Query ok; no error
       DBERROR            = -1,  //!< Unspecified error
       NOT_CONNECTED      = 1,   //!< Database system is not connected
       DUP_EMAIL          = 101, //!< Duplicate email addresses exist
       NO_ACCT            = 102, //!< No account with that email address was found
       INACTIVE           = 103, //!< The account has not been activated
       BADPASS            = 104, //!< Incorrect password
       EMPTY              = 105, //!< A required parameter was empty
       BAD_CHECKSUM       = 106, //!< A transmission error; bad MD5 checksum
       NOTPERMITTED       = 201, //!< User does not have permission
       BADOPERATOR        = 202, //!< Operator does not have permission to use that instrument
       BADLABLOCATION     = 203, //!< Instrument does not belong in that lab
       BADGUID            = 204, //!< The specified GUID is not in the correct format
       NOROWS             = 301, //!< No rows returned
       INSERTNULL         = 401, //!< Attempt to insert NULL value in a NOT NULL field
       INSERTDUP          = 402, //!< Attempt to insert a duplicate value in a primary or unique key field
       DUPFIELD           = 403, //!< Attempt to insert duplicate value where one should not exist
       CONSTRAINT_FAILED  = 404, //!< A database constraint failed
       NO_BUFFER          = 501, //!< No buffer with that ID was found
       NO_COMPONENT       = 502, //!< No buffer component with that ID was found
       NO_ROTOR           = 503, //!< No rotor or abstract rotor with that ID exists
       NO_ANALYTE         = 504, //!< No analyte with the specified ID exists
       NO_LAB             = 505, //!< No lab with the specified ID exists
       NO_PERSON          = 506, //!< No person with the specified ID exists
       NO_MODEL           = 507, //!< No model with the specified ID exists
       NO_EXPERIMENT      = 508, //!< No experiment with the specified ID exists
       NO_RAWDATA         = 509, //!< No raw data with the specified ID exists
       NO_EDITDATA        = 510, //!< No edit profile with the specified ID exists
       NO_SOLUTION        = 511, //!< No solution with the specified ID exists
       CALIB_IN_USE       = 512, //!< The specified rotor calibration profile is in use
       ROTOR_IN_USE       = 513, //!< The specified rotor is in use, and cannot be deleted
       NO_NOISE           = 514, //!< No noise file with the specified ID exists
       NO_PROJECT         = 515, //!< No project with the specified ID exists
       BUFFR_IN_USE       = 516, //!< The buffer to be deleted is in use
       ANALY_IN_USE       = 517, //!< The analyte to be deleted is in use
       SOLUT_IN_USE       = 518, //!< The solution to be deleted is in use
       NO_CALIB           = 519, //!< The specified calibration profile cannot be found
       NO_REPORT          = 520, //!< No global report structure with that ID exists
       NO_REPORT_DETAIL   = 521, //!< No report detail with the specified ID exists
       NO_REPORT_DOCUMENT = 522, //!< No report document with the specified ID exists
       NO_PROTOCOL        = 526, //!< No run protocol with the specified ID exists
       INSTRUMENT_IN_USE  = 553,
       PROTOCOL_IN_USE    = 554,
       NO_AUTOFLOW_RECORD = 555,
       PROJECT_IN_USE     = 556, //!< The project to be deleted has experiments linked to it
       UNKNOWN_ERR        = 999  //!< Unknown error
    };

    // Methods actually used in your tests and US_Project

    // Connection methods (used in tests)
    virtual bool connect(const QString& masterPW, QString& err) = 0;
    virtual bool connect(const QString& host, const QString& dbname,
                         const QString& user, const QString& password,
                         QString& err) = 0;

    /*! \brief Whether this adapter owns an unfinished transaction.
        This reports client ownership, not server health. A failed commit still
        requires rollback. A participating writer must leave commit/rollback to
        the owner, which must roll back if any participating write fails.
    */
    virtual bool                 transactionActive() const = 0;

    /*! \brief Begin a transaction on the connection.

        Transactions do not nest: a second begin before the commit or rollback
        is refused.  Autocommit is suspended only until the commit or rollback,
        so the connection is never left with it off.

        The rollback undoes everything written since the begin only if:
        - every table written is transactional (InnoDB).  A MyISAM table keeps
          its rows through a rollback, and nothing reports it.
        - no statement in the transaction commits implicitly: a COMMIT inside a
          stored procedure, or any DDL.  The rows written before it are kept.

        The server can also end the transaction itself by rolling it back,
        after a deadlock, or after a lock wait timeout when
        innodb_rollback_on_timeout is set.  With that setting off, the default,
        a lock wait timeout undoes only the statement that timed out and the
        transaction stays open.  Statements run after the transaction has
        ended, however it ended, run outside it.

        \param error Set to the reason when the begin fails, cleared otherwise.
        \return true if the transaction is open.
    */
    virtual bool                 beginTransaction( QString& error ) = 0;

    /*! \brief Commit the open transaction.

        On false the transaction is still treated as open, so the caller rolls
        it back.  If the connection was lost during the commit, \p error says
        that whether the commit took effect is unknown.  If the transaction
        had already ended, the commit is refused, since a COMMIT then would
        succeed without committing anything.  \p error names a deadlock when
        the client saw one, and otherwise says only that some rows may have
        been kept: a procedure that caught the deadlock or rolled back itself
        looks the same as an implicit commit.

        \param error Set to the reason when the commit fails, cleared otherwise.
        \return true if the commit took effect; false if there was no open
                 transaction or the server did not confirm the commit.
    */
    virtual bool                 commitTransaction( QString& error ) = 0;

    /*! \brief Roll back the open transaction.

        The transaction is over afterwards whatever the result.

        \param error Set to the reason when the rollback fails, cleared otherwise.
        \return true if everything written since the begin was undone; false if
                 there was no open transaction, the rollback failed, or the
                 transaction had already ended.  \p error then names a
                 deadlock when the client saw one, and otherwise says only
                 that some rows may have been kept.
    */
    virtual bool                 rollbackTransaction( QString& error ) = 0;

    // Query methods (used in US_Project and tests)
    virtual void query(const QString& sqlQuery) = 0;
    virtual void query(const QStringList& arguments) = 0;
    virtual int statusQuery(const QString& sqlQuery) = 0;
    virtual int statusQuery(const QStringList& arguments) = 0;

    //! An argument that composes to SQL NULL; every other argument stays a quoted string.
    static QString               nullArgument()
    {
       return QString( QChar( 0xFFFF ) ) + QStringLiteral( "SQL NULL" );
    }

    //! True if \p argument is exactly the nullArgument() marker.
    static bool isNullArgument( const QString& argument )
    {
       return argument == nullArgument();
    }

    /*! \brief Runs the authenticated CALL and leaves its first result set for
        next() and value(), without reading a status row from it. For routines
        that return their outcome as a row. lastErrno() is OK once the call ran.
    */
    virtual void resultQuery( const QStringList& arguments )
    {
       query( arguments );
    }

    // Result methods (used in US_Project)
    virtual bool next() = 0;
    virtual QVariant value(unsigned index) = 0;
    //! \brief The column's bytes in the current row, binary data included.
    virtual QByteArray bytesValue( unsigned index ) { return value( index ).toByteArray(); }
    virtual bool isConnected() = 0;
    //! \brief The installation this connection reached, as "host[:port]/database",
    //! or empty when it has not connected or cannot say.
    virtual QString              instance() const
    {
       return {};
    }

    // Guard a possibly-null connection pointer, reporting a formatted error.
    // Static, so it is safe to call before db is known to be non-null, and
    // callable with any IUS_DB2* without duplicating the check per file.
    //! Error format shared with the tests: %1 the operation that was refused.
    static constexpr const char* notConnectedMessage = "%1: no database connection";

    static bool      requireConnected( IUS_DB2* db, const QString& what, QString& error )
    {
       if ( db != nullptr && db->isConnected() )
       {
          return true;
       }

       error = QObject::tr( notConnectedMessage ).arg( what );
       return false;
    }

    // Error methods (used in tests and error handling)
    virtual QString lastError() = 0;
    virtual int lastErrno() = 0;
    //! Everything known about the last failed call, in one value
    struct Failure
    {
          int     status     = 0; //!< lastErrno(): the procedure's status, or DBERROR when the server refused the statement
          int     serverCode = 0; //!< the server's own error number, such as 1305 for an unknown procedure; 0 when it ran
          QString text;           //!< lastError()
    };
    //! The default has no server code; a connection that knows it overrides this.
    virtual Failure lastFailure()
    {
       return Failure{ lastErrno(), 0, lastError() };
    }
    virtual int lastInsertID() = 0;

    /*! \brief The server's or client library's error code for the last
        statement sent, commit or rollback: 0 when it succeeded, -1 when it was
        refused without being sent.  A procedure's own status is lastErrno();
        this tells a lock wait timeout, a deadlock, a duplicate key and a lost
        connection apart for code that runs its own SQL.
    */
    virtual int           lastServerErrno() = 0;

    // Connection test methods (used in tests)
    virtual bool test_db_connection(const QString& host, const QString& dbname,
                                    const QString& user, const QString& password,
                                    QString& error) = 0;

    virtual bool test_secure_connection(const QString& host, const QString& dbname,
                                        const QString& user, const QString& password,
                                        const QString& email, const QString& pw,
                                        QString& err) = 0;

    // Blob operations (used in tests)
    virtual int           writeBlobToDB( const QString& filename, const QString& procedure, const int tableID )  = 0;
    virtual int           readBlobFromDB( const QString& filename, const QString& procedure, const int tableID ) = 0;

    // Utility methods (used in tests)
    virtual void rawQuery(const QString& sqlQuery) = 0;
    virtual int functionQuery(const QStringList& arguments) = 0;
    virtual int numRows() = 0;
    virtual QString lastDebug() = 0;
    virtual unsigned long mysqlEscapeString(QByteArray& to, QByteArray& from, unsigned long length) = 0;

    /*! \brief Like statusQuery(), but also returns the columns of the first
        row, the status first. For a procedure whose only result is one
        status row that carries further values. The default returns no row.
    */
    virtual int           statusQueryRow( const QStringList& arguments, QStringList& firstRow )
    {
       firstRow.clear();
       return statusQuery( arguments );
    }

    /*! \brief Like statusQueryRow(), and when the status is zero also returns
        the rows of the next result set. For a procedure that answers a status
        row followed by a list. The default returns no rows.
    */
    virtual int statusQueryRows( const QStringList& arguments, QStringList& firstRow, QList<QStringList>& rows )
    {
       rows.clear();
       return statusQueryRow( arguments, firstRow );
    }
};

/*! \brief One write's part in a transaction on an IUS_DB2 connection.

    begin() opens a transaction, or joins the one the caller already has open
    (IUS_DB2::transactionActive()).  In a joined transaction commit() and
    rollback() do nothing and return true: the caller that opened it commits
    it, and must roll it back when any write in it fails.

    An owned transaction that is neither committed nor rolled back is rolled
    back when this object is destroyed, so an early return cannot leave it
    open.  Call rollback() directly where its result is reported.
*/
class US_DB2Transaction
{
   public:
      explicit US_DB2Transaction( IUS_DB2* db ) : db( db )
      {
      }

      US_DB2Transaction( const US_DB2Transaction& )            = delete;
      US_DB2Transaction& operator=( const US_DB2Transaction& ) = delete;

      ~US_DB2Transaction()
      {
         if ( open )
         {
            QString error;
            if ( !db->rollbackTransaction( error ) )
            {
               qWarning() << "transaction rollback could not be confirmed:" << error;
            }
         }
      }

      //! Open a transaction, or join the caller's.  \return false if it could not be opened.
      bool begin( QString& error )
      {
         error.clear();
         owned = !db->transactionActive();
         if ( owned && !db->beginTransaction( error ) )
         {
            owned = false;
            return false;
         }
         open = owned;
         return true;
      }

      //! Whether this object opened the transaction, rather than joining one.
      bool owns() const
      {
         return owned;
      }

      //! Commit an owned transaction.  On false it is still open: roll it back.
      bool commit( QString& error )
      {
         error.clear();
         if ( !open )
         {
            return true;
         }
         if ( !db->commitTransaction( error ) )
         {
            return false;
         }
         open = false;
         return true;
      }

      //! Roll back an owned transaction.  \return false if the rollback was not confirmed.
      bool rollback( QString& error )
      {
         error.clear();
         if ( !open )
         {
            return true;
         }
         open = false;
         return db->rollbackTransaction( error );
      }

   private:
      IUS_DB2* db;
      bool     owned = false;
      bool     open  = false;
};

#endif // IUS_DB2_H
