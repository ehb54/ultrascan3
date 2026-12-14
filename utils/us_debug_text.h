//! \file us_debug_text.h
#ifndef US_DEBUG_TEXT_H
#define US_DEBUG_TEXT_H

#include "us_extern.h"

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

//! \brief Parsing, layering, and merging of UltraScan debug_text entries.
//!
//! Precedence (lowest to highest):
//!   1. Built-in code defaults (handled by each reader)
//!   2. Build-time defaults (US3_DEFAULT_DEBUG_TEXT)
//!   3. Site defaults file (<appBaseDir>/etc/us3_debug_defaults, or
//!      US3_DEBUG_DEFAULTS_FILE)
//!   4. Environment defaults (US3_DEBUG_DEFAULTS)
//!   5. User/job debug_text (job XML debug_text in us_mpi_analysis, or
//!      user QSettings in desktop applications)
//!
//! Entries in higher layers override lower layers with the same key
//! (case-insensitive, text before the first '=' or whitespace). An entry
//! prefixed with '-' (e.g. "-SimFloat" or "-2dsaTiming") removes any matching
//! key from lower layers without adding an entry to the effective list.
class US_UTIL_EXTERN US_DebugText
{
   public:
      //! \brief Origin of a debug_text entry
      enum class Source
      {
         Build,
         SiteFile,
         Environment,
         User
      };

      //! \brief One resolved entry with its origin
      struct Entry
      {
            QString text;
            Source  source = Source::User;
      };

      //! \brief A single layer of defaults or user entries
      struct Layer
      {
            Source      source = Source::User;
            QStringList entries;
      };

      //! \brief Outcome of resolving defaults and user entries
      struct Resolution
      {
            QVector<Entry> entries;  //!< Effective entries (highest-precedence layer first)
            QStringList    warnings; //!< Warnings from refused or unreadable default sources

            //! \brief The effective entry strings in resolution order
            QStringList    texts() const;

            //! \brief Look up the source of the first entry matching key (case-insensitive)
            bool           source_of( const QString& key, Source* source = nullptr ) const;
      };

      //! \brief Extract the key of an entry:  "key=value", "key = value",
      //!        "key value" or "key" (text before the first '=' if no space
      //!        precedes it, else before the first space).
      //!        If the entry starts with '-', sets removed=true and strips '-'.
      //!        If value is given, it is set to the trimmed text after the key
      //!        and its '=' (empty for a bare key).
      static QString     entry_key( const QString& entry, bool* removed = nullptr, QString* value = nullptr );

      //! \brief Parse a comma-separated debug_text string (e.g. build default,
      //!        env var, or job XML debug_text). Trims whitespace and skips empty entries.
      static QStringList parse_list( const QString& text );

      //! \brief Parse a site defaults file (lines separated by newlines; '#'
      //!        starts a comment; commas on a line also separate entries).
      static QStringList parse_file_content( const QByteArray& content );

      //! \brief Compiled-in default debug_text string (from US3_DEFAULT_DEBUG_TEXT)
      static QString     build_defaults_raw();

      //! \brief Parsed compiled-in build defaults
      static QStringList build_defaults();

      //! \brief True when US3_DEBUG_DEFAULTS_IGNORE_BUILD is set to a non-empty,
      //!        non-"0" value (used by test harnesses to ignore compiled-in defaults).
      static bool        ignore_build_defaults();

      //! \brief True when US3_DEBUG_DEFAULTS_IGNORE_SITE is set to a non-empty,
      //!        non-"0" value (used by test harnesses to ignore the implicit
      //!        <appBaseDir>/etc/us3_debug_defaults file unless
      //!        US3_DEBUG_DEFAULTS_FILE is explicitly set).
      static bool        ignore_site_defaults();

      //! \brief Path of the site defaults file: US3_DEBUG_DEFAULTS_FILE when set,
      //!        otherwise <appBaseDir>/etc/us3_debug_defaults (empty if no QCoreApplication).
      static QString     site_defaults_path( bool* env_override = nullptr );

      //! \brief Human-readable label for a Source
      static QString     source_name( Source source );

      //! \brief True for internal test-hook keys that are refused in default layers
      static bool        is_test_hook( const QString& key );

      //! \brief Merge two layers: higher overrides base (same key, case-insensitive).
      //!        Entries starting with '-' in higher drop matching keys from base.
      //!        Higher's active entries appear before base's remaining entries.
      static QStringList merge( const QStringList& base, const QStringList& higher );

      //! \brief Resolve an ordered list of layers from lowest to highest precedence.
      //!        Test-hook keys in non-User layers are dropped with a warning.
      static Resolution  resolve( const QVector<Layer>& layers );

      //! \brief Resolve installation defaults (Build, SiteFile, Environment) from
      //!        explicit inputs (for unit testing and custom callers).
      static Resolution  load_installation_defaults( const QString& build_raw,
                                                     const QString& site_path,
                                                     bool           site_path_required,
                                                     const QString& env_raw );

      //! \brief Resolve installation defaults from the current process's build define,
      //!        site defaults file, and US3_DEBUG_DEFAULTS environment variable.
      static Resolution  load_installation_defaults();
};

#endif
