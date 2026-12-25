//! \file us_private_directory.h
#ifndef US_PRIVATE_DIRECTORY_H
#define US_PRIVATE_DIRECTORY_H

#include <QString>

#include "us_extern.h"

//! \brief A directory only this user can enter, for files other accounts must
//! not read, replace or block.
class US_UTIL_EXTERN US_PrivateDirectory
{
   public:
      //! \brief True for a real directory, not a link or reparse point, that
      //! this user owns and that group and others cannot enter. On Windows,
      //! true for a real directory under this user's profile.
      static bool    isPrivate( const QString& path );

      //! \brief This user's directory for sign-in files, created if needed,
      //! or empty if none is private.
      //!
      //! Linux and other Unix: the login session's runtime directory, or else
      //! ~/.ultrascan/run/<host>, since a home directory may be shared by
      //! several hosts. macOS: the per-user temporary directory. Windows:
      //! %LOCALAPPDATA%\\UltraScan\\run.
      static QString signInDirectory();
};

#endif
