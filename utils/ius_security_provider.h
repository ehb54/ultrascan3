//! \file ius_security_provider.h
#ifndef IUS_SECURITY_PROVIDER_H
#define IUS_SECURITY_PROVIDER_H

#include <QString>
#include <QStringList>
#include <memory>

#include "ius_db2.h"
#include "us_authentication_result.h"
#include "us_signing_result.h"

//! \brief What a provider may use to interact with the person. The GUI passes
//! one that can do what its providers need; a provider that needs a particular
//! interaction declares a subclass for it.
class IUS_Prompt
{
   public:
      virtual ~IUS_Prompt() = default;
};

//! \brief The passwords of database profiles, for providers that use them.
class IUS_PasswordStore
{
   public:
      //! \brief The two passwords a database profile needs.
      enum class Secret
      {
         Database, //!< The database account's password
         Person    //!< The person's UltraScan password
      };

      virtual ~IUS_PasswordStore() = default;

      //! \brief Whether passwords are typed into UltraScan and kept in the
      //! profile. If not, they are managed elsewhere.
      virtual bool editable() const
      {
         return false;
      }

      //! \brief One of a profile's passwords.
      //! \return False with a reason, which never contains a secret.
      virtual bool read( Secret which, const QStringList& profile, QString& value, QString& error ) = 0;

      //! \brief Put both passwords into a profile. A store that is not
      //! editable leaves it as it is.
      virtual bool write( QStringList& profile, const QString& database, const QString& person, QString& error )
      {
         Q_UNUSED( profile )
         Q_UNUSED( database )
         Q_UNUSED( person )
         Q_UNUSED( error )
         return true;
      }
};

//! \brief One identity mechanism: how a person signs in, connects, is
//! identified and proves they are present when signing. US_Session selects
//! the provider for each database profile.
//!
//! What a person may do is not decided here (see IUS_AuthorizationProvider),
//! and the database server enforces both.
class IUS_SecurityProvider
{
   public:
      virtual ~IUS_SecurityProvider() = default;

      //! \brief Why it cannot be used on this install, or empty.
      virtual QString unavailableReason() const
      {
         return {};
      }

      // Signing in

      //! \brief Get whatever it needs from the person before connecting.
      //! \return False if they declined or it failed; signInProblem() says why.
      virtual bool signIn( IUS_Prompt& )
      {
         return true;
      }

      //! \brief Why the last sign-in failed, to show the person. Empty after
      //! a success, when they declined, or when the prompt already told them.
      virtual QString signInProblem()
      {
         return {};
      }

      //! \brief signIn() for a profile other than the saved one, as when a
      //! database is being set up.
      virtual bool signInTo( const QStringList&, IUS_Prompt& prompt )
      {
         return signIn( prompt );
      }

      //! \brief signInTo() for a profile Database Setup is about to test or save.
      virtual bool signInForSetup( const QStringList& profile, IUS_Prompt& prompt )
      {
         return signInTo( profile, prompt );
      }

      //! Validate a proposed profile and return its verified person GUID.
      //! Only editable password stores receive typed credentials. Other providers
      //! complete their own proof through signInTo before this call.
      virtual bool testProfile( const QStringList&, const QString&, const QString&, QString&, QString& error )
      {
         error = QStringLiteral( "This sign-in method does not support database setup." );
         return false;
      }

      //! \brief End what signing in left for the person's other programs, when
      //! the person is done with UltraScan.
      virtual bool signOut()
      {
         return true;
      }

      //! \brief Drop what this program holds for the sign-in, when another
      //! profile takes its place. What the person's other programs share stays.
      virtual bool release()
      {
         return signOut();
      }

      //! \brief A new connection for a database profile; never null. A failed
      //! one reports why through lastErrno() and lastError().
      virtual std::unique_ptr<IUS_DB2> connect( const QStringList& profile ) = 0;

      //! \brief Who a connection is signed in as. Asked anew for each action.
      virtual US_AuthenticationResult  identify( IUS_DB2& db ) = 0;

      // Signing off

      //! \brief The label of the secret the sign-off form asks for, or empty
      //! when reconfirm() collects its proof itself.
      virtual QString                  signingLabel() const = 0;

      //! \brief Why no sign-off can be attempted, or empty when one can.
      virtual QString                  signingUnavailableReason()
      {
         return {};
      }

      //! \brief Prove the person is present now. Being signed in is not enough.
      //! \param reason What is being signed, e.g. the form's title
      //! \param secret What the person typed, if signingLabel() asked; not kept
      //! \param prompt For a proof the provider collects itself
      virtual US_SigningResult   reconfirm( const QString& reason, const QString& secret, IUS_Prompt& prompt ) = 0;

      //! \brief Its database passwords, or null if it uses none.
      virtual IUS_PasswordStore* passwords()
      {
         return nullptr;
      }
};

#endif
