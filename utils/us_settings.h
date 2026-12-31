//! \file us_settings.h
#ifndef US_SETTINGS_H
#define US_SETTINGS_H

#include "us_extern.h"

#include <QSettings>

//! \brief UltraScan settings with an optional directory override.
//!
//! Use instead of QSettings( US3, "UltraScan" ). US3_SETTINGS_ROOT selects
//! an INI store in that directory; otherwise, use the native user store.
//! INI format allows isolation on macOS and Windows, where setPath cannot
//! relocate native stores. Set the override before first use; it is cached
//! for the process lifetime.
class US_UTIL_EXTERN US_SettingsStore : public QSettings
{
  public:
    US_SettingsStore( void );

    //! \brief The format this process resolved to, native unless overridden.
    static QSettings::Format format( void );
};

//! \brief Fetch and set values via QSettings.  All functions are static.
class US_UTIL_EXTERN US_Settings
{
  public:
    //! \brief Null constructor
    US_Settings () {};
    //! \brief Null destructor
    ~US_Settings() {};

    // Programs
    
    //! \brief Get the browser program
    static QString     browser( void );
    //! \brief Set the browser program.  The path is only necessary if it  
    //! is not found via the PATH envrionment variable.
    static void        set_browser( const QString& );

    // Directories

    //! \brief Get the directory for raw data
    static QString     importDir( void );
    //! \brief Set the directory for raw data
    static void        set_importDir( const QString& );

    //! \brief Get the directory where temporary files can be stored
    static QString     tmpDir( void );
    //! \brief Set the directory where temporary files can be stored
    static void        set_tmpDir( const QString& );

    //! \brief Get the directory for data (analytes, models, ...)
    static QString     dataDir( void );

    //! \brief Get the directory where data and reports are archived locally
    static QString     archiveDir( void );

    //! \brief Get the directory for results data
    static QString     resultDir( void );

    //! \brief Get the directory for reports from the supercomputer
    static QString     reportDir( void );

    //! \brief Get the directory where working ./etc files reside
    static QString     etcDir();

    //! \brief Get the base directory in which ./bin apps reside
    static QString     appBaseDir();

    //! \brief Locate the Qt Assistant executable used for help.
    //!
    //! Uses Assistant bundled in appBaseDir()/bin when present; otherwise
    //! the Qt installation this program is linked against.
    //! \param error If non-null, receives the reason when no path is returned.
    //! \param searched If non-null, receives every location examined.
    //! \return The executable path, or an empty string on failure.
    static QString            assistantPath( QString* error = nullptr, QStringList* searched = nullptr );

    //! \brief Resolve Qt Assistant from explicit directories.
    //!
    //! Bundled directories are examined first. A bundled candidate that
    //! exists but is not an executable file is an error; the Qt directories
    //! are then not searched.
    static QString            resolveAssistant( const QStringList& bundledDirs,
                                                const QStringList& qtDirs,
                                                QString*           error    = nullptr,
                                                QStringList*       searched = nullptr );

    //! \brief Assistant executable paths relative to a directory, in
    //! preference order, for this platform.
    static QStringList        assistantNames();

    //! \brief Existing directories of the linked Qt installation searched
    //! for Assistant.
    static QStringList        assistantQtDirs();

    //! \brief Get work base directory for archive,results,reports.etc
    static QString     workBaseDir();
    //! \brief Set the work base directory for archive,results,reports.etc
    static void        set_workBaseDir( const QString& );
    //! \brief Override the work base directory for this process only; an empty string clears it.
    static void        set_workBaseDir_override( const QString& );

    // License
    
    //! \brief Get the current license
    static QStringList license( void );
    //! \brief Set the current license
    static void        set_license( const QStringList& );

    // Master Password
    
    //! \brief Get the cryptographic hash of the master password
    static QByteArray  UltraScanPW( void );
    //! \brief Set the cryptographic hash of the master password
    static void        set_UltraScanPW( const QByteArray& );
    //! \brief Get the format of the master password hash (1 when unrecorded)
    static int                UltraScanPWFormat( void );
    //! \brief Set the format of the master password hash
    static void               set_UltraScanPWFormat( int );

    //! \brief The security provider every profile must use, set by the
    //! administrator system-wide. Empty means none is required.
    static QString            requiredSecurityProvider();

    //! \brief The database account every desktop at this site connects
    //! through once signed in with a server account (PAM), with its session
    //! token. The installer sets desktopAccountUser and
    //! desktopAccountPassword in the system-wide settings; on a server cut
    //! over to procedure-only access it reaches nothing without a token.
    //! \return False if it is not set
    static bool               desktopAccount( QString& user, QString& password );

    //! \brief The security provider's name (see US_SecurityRegistry). Empty
    //! means the master password.
    static QString            securityProvider();
    static void               set_securityProvider( const QString& );

    //! \brief The program and arguments the "keychain" provider runs.
    static QStringList        securitySecretCommand();
    static void               set_securitySecretCommand( const QStringList& );


    // Misc
    
    //! \brief Get the temperature tolerance for runs
    static double      tempTolerance( void );
    //! \brief Set the temperature tolerance for runs
    static void        set_tempTolerance( double );

    //! \brief Get the set-speed rounding resolution in RPM
    static double      speedResolution( void );

    //! \brief Get the Beckman Bug flag
    static bool        beckmanBug( void );
    //! \brief Set the Beckman Bug flag
    static void        set_beckmanBug( bool );
    
    //! \brief Get the default data location
    static int         default_data_location( void );
    //! \brief Set the default data  setting
    static void        set_default_data_location( int );

    //! \brief Override the default data location for this process only,
    //! without persisting it. Takes precedence over the stored setting;
    //! lets concurrent headless runs use --no-db without racing on or
    //! permanently changing the user's stored setting.
    static void               set_default_data_location_override( int );
    //! \brief Clear the process-only default data location override.
    static void               clear_default_data_location_override( void );

    //! Return the process-only override, or -1 when no override is active.
    static int                default_data_location_override( void );

    //! \brief Get the US_Debug setting
    static int         us_debug( void );
    //! \brief Set the US_Debug setting
    static void        set_us_debug( int );

    //! \brief Get the last set investigator name
    static QString     us_inv_name( void );
    //! \brief Set the last set investigator name
    static void        set_us_inv_name( const QString& );

    //! \brief Get the last set investigator user level
    static int          us_inv_level( void );
    //! \brief Set the last set investigator user level
    static void        set_us_inv_level( int );

    //! \brief Get the last set investigator ID
    static int         us_inv_ID( void );
    //! \brief Set the last set investigator ID
    static void        set_us_inv_ID( int );
    //! \brief Override the investigator ID for this process only; -1 clears it.
    static void        set_us_inv_ID_override( int );

    //! \brief Get the effective Debug text setting as a string list
    //!        (user entries merged over installation defaults in desktop builds;
    //!        process-local effective list in NO_DB builds)
    static QStringList debug_text(     void );
    //! \brief Get the raw user Debug text entries without installation defaults
    static QStringList        debug_text_user();
    //! \brief Get the resolved installation default Debug text entries
    static QStringList        debug_text_defaults();
    //! \brief Clear the cached installation default Debug text entries so they
    //!        are reloaded on next access
    static void               reload_debug_defaults();
    //! \brief Get a flag if given string matches any in debug text
    static bool        debug_match(    QString );
    //! \brief Get the string value for a match in debug_text
    static QString     debug_value(    QString );
    //! \brief Set the Debug text setting as a string list
    static void        set_debug_text( QStringList );
    //! \brief Use a fixed, already resolved Debug text list for the rest of
    //!        this process (e.g. a us_mpi_analysis job's list):  debug_text()
    //!        returns it as is, without merging installation defaults, and
    //!        nothing is saved to the user's settings
    static void               set_debug_text_session( const QStringList& resolved );
    //! \brief Return to the saved (and default) Debug text lists
    static void               clear_debug_text_session();

    //! \brief Get the advanced level setting
    static int         advanced_level( void );
    //! \brief Set the advanced level setting
    static void        set_advanced_level( int );

    //! \brief Get the number of threads to use for internal procesing
    static int         threads( void );
    //! \brief Set the number of threads to use for internal procesing.
    //!        This is normally the number of processors or cores in 
    //!        the local computer.
    static void        set_threads( int );

    //! \brief Get the noise dialog flag (0==Auto [def], 1==Dialog)
    static int         noise_dialog( void );
    //! \brief Set the noise dialog flag
    static void        set_noise_dialog( int );

    // Database info

    //! \brief Get a list of stored database connection descriptions
    static QList<QStringList> databases( void );
    //! \brief Set a list of stored database connection descriptions
    static void        set_databases( const QList<QStringList>& );

    //! \brief Get the current stored database connection description
    static QStringList defaultDB( void );
    //! \brief Set the current stored database connection description
    static void        set_defaultDB( const QStringList& );

    //! \brief Get a list of stored database connection descriptions
    static QList<QStringList> xpn_db_hosts( void );
    //! \brief Set a list of stored database connection descriptions
    static void        set_xpn_db_hosts( const QList<QStringList>& );

    //! \brief Get the current stored database connection description
    static QStringList defaultXpnHost( void );
    //! \brief Set the current stored database connection description
    static void        set_def_xpn_host( const QStringList& );

    // DA status: accept only COM:0/1 or ACAD:0/1; ignore malformed updates.
    static void set_DA_status( const QString& );
    static bool get_DA_status( const QString& );

    //! \brief get the status of QSettings
    //! \return empty QString if ok. otherwise an error message QString
    static QString status();
};
#endif
