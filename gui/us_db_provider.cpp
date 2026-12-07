//! \file us_db_provider.cpp
#include "us_db_provider.h"

#include <QInputDialog>

#include "us_passwd.h"
#include "us_session.h"

bool US_DialogPrompt::masterPassword()
{
   return !US_Passwd( parent ).getPasswd().isEmpty();
}

bool US_DialogPrompt::password( const QString& database, const QString& user, const QString& problem, QString& value )
{
   QString text = QObject::tr( "Username: %1\nPassword:" ).arg( user );
   if ( !problem.isEmpty() )
   {
      text = problem + "\n\n" + text;
   }
   bool accepted = false;
   value         = QInputDialog::getText(
      parent, QObject::tr( "Sign in to %1" ).arg( database ), text, QLineEdit::Password, QString(), &accepted );
   return accepted;
}

bool US_DBProvider::signIn( QWidget* parent )
{
   US_DialogPrompt prompt( parent );
   return US_Session::instance().securityProvider()->signIn( prompt );
}

std::unique_ptr<IUS_DB2> US_DBProvider::open( QWidget* parent )
{
   US_Session& session = US_Session::instance();

   // An installed provider authenticates on its own. Otherwise the security
   // provider signs in; if that fails, the connection fails at once without
   // contacting the server.
   if ( !session.hasProvider() )
   {
      signIn( parent );
   }
   return session.openDatabase();
}
