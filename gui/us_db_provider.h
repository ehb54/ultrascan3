//! \file us_db_provider.h
#ifndef US_DB_PROVIDER_H
#define US_DB_PROVIDER_H

#include <memory>

#include "ius_db2.h"
#include "us_directory_provider.h"
#include "us_extern.h"
#include "us_master_password_provider.h"

class QWidget;

//! \brief What the desktop can do when a security provider needs the person.
class US_GUI_EXTERN US_DialogPrompt : public US_MasterPasswordPrompt, public US_PasswordPrompt
{
   public:
      explicit US_DialogPrompt( QWidget* parent ) : parent( parent )
      {
      }
      bool masterPassword() override;
      bool password( const QString& database, const QString& user, const QString& problem, QString& value ) override;

   private:
      QWidget* parent;
};

//! \brief Opens a database connection for GUI code.
//! With the saved profile, first lets the security provider sign in; the
//! master password one does so as US_Passwd::getPasswd() does (cache,
//! command-line sources, or the dialog). An installed connection provider is
//! asked directly. The connection comes from US_Session::openDatabase().
class US_GUI_EXTERN US_DBProvider
{
   public:
      //! \brief Let the security provider ask for whatever it needs.
      //! \return False if the person declined or it failed.
      static bool                     signIn( QWidget* parent = nullptr );

      //! \brief A new connection; never null.
      //! Check lastErrno() as with a US_DB2 constructed with the master
      //! password: a failed unlock or connection is returned the same way.
      //! \param parent The window a master-password dialog belongs to.
      static std::unique_ptr<IUS_DB2> open( QWidget* parent = nullptr );
};

#endif
