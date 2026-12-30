//! \file us_token_file.h
#ifndef US_TOKEN_FILE_H
#define US_TOKEN_FILE_H

#include <QByteArray>

#include "ius_token_store.h"
#include "us_extern.h"

//! \brief The token store the desktop uses: one file only this user can read,
//! in US_PrivateDirectory::signInDirectory().
//!
//! On Unix, nothing is stored unless the directory is private and the file is
//! this user's, mode 0600, not a link and with one name. On Windows the
//! contents are encrypted for this user with DPAPI. A change writes a new file
//! and renames it into place while holding a lock on a separate lock file,
//! which is never deleted. If the lock cannot be taken, as on some network
//! file systems, nothing is stored and each program asks for itself.
class US_UTIL_EXTERN US_TokenFile : public IUS_TokenStore
{
   public:
      //! \param directory Where the files go; empty means signInDirectory()
      explicit US_TokenFile( const QString& directory = QString() );

      bool    load( const QString& owner, Entry& entry, QString& error ) override;
      bool    save( const QString& owner, const Entry& entry, QString& error ) override;
      bool    clear( const QString& owner, const QString& expected, QString& error ) override;
      bool    clearAll( QString& error ) override;

      //! \brief The file's path, or empty if there is no private directory.
      QString path() const;

   private:
      QString directory;

      class Lock;
      //! Reads every entry; false if the file is unsafe or unreadable.
      bool        readAll( QJsonObject& entries, QString& error ) const;
      //! Replaces the file with these entries, or removes it if there are none.
      bool        writeAll( const QJsonObject& entries, QString& error ) const;
      //! Removes the entries that have expired; true if any was.
      static bool dropExpired( QJsonObject& entries );
};

#endif
