//! \file us_session.h
#ifndef US_SESSION_H
#define US_SESSION_H

#include <QList>
#include <QRecursiveMutex>
#include <QSharedPointer>
#include <QString>
#include <functional>
#include <memory>

#include "ius_authorization_provider.h"
#include "ius_db_provider.h"
#include "ius_security_provider.h"
#include "ius_token_store.h"
#include "us_credential_source.h"
#include "us_extern.h"

//! \brief The process's unlocked state for the master password, and where the
//! security mechanisms are chosen: one IUS_SecurityProvider for authentication
//! and one IUS_AuthorizationProvider. A configured name that is not known
//! fails; it is never replaced by another mechanism.
//!
//! Unlocking checks a candidate against the hash US_Settings stores and
//! caches the accepted password where every UltraScan process of this user
//! sees it, so one unlock covers the programs the launcher starts.
//! Candidates come from a US_CredentialSource: the GUI passes a dialog,
//! command-line tools the environment or the terminal.
//!
//! Every member may be called from any thread; one mutex serializes them,
//! and an unlock holds it while it asks, so other threads wait for the
//! answer. The process-wide settings (store, prompt sources, database and
//! authentication providers) are made at startup; tests replace the whole
//! session with US_SessionOverride.
class US_UTIL_EXTERN US_Session
{
   public:
      //! \brief The result of an unlock or a confirmation.
      enum class Result
      {
         Ok,            //!< Unlocked, or the candidate matched
         NotSet,        //!< No master password has been set
         Wrong,         //!< Every candidate was wrong
         Cancelled,     //!< The person declined to enter one
         Unavailable,   //!< No source could supply a candidate
         UnknownFormat, //!< The stored hash was saved by a newer version, in a format this one cannot check
         StorageFailed  //!< The shared cache could not be read or written; storageError() says why
      };

      //! \brief Where the accepted password is kept between processes.
      //! Both members return false, with a sentence in error, when the store
      //! cannot be used; a successful load of nothing gives an empty password.
      class Store
      {
         public:
            virtual ~Store()                                             = default;
            virtual bool load( QString& password, QString& error ) const = 0;
            virtual bool save( const QString& password, QString& error ) = 0;
      };

      //! \brief A store private to this process.
      class US_UTIL_EXTERN MemoryStore : public Store
      {
         public:
            bool load( QString& password, QString& ) const override
            {
               password = value;
               return true;
            }
            bool save( const QString& password, QString& ) override
            {
               value = password;
               return true;
            }

         private:
            QString value;
      };

      //! \brief The process-wide session, cached in the user's shared memory,
      //! or the one a US_SessionOverride has installed.
      static US_Session& instance();

      //! \brief A session over another store (tests use an in-memory one).
      explicit US_Session( QSharedPointer<Store> store );

      //! \brief Whether a master password has been set on this install.
      static bool              isPasswordSet();

      //! \brief Whether this version can check the stored hash's format.
      static bool              isHashFormatKnown();

      //! \brief Why a new master password cannot be stored, or empty when it can.
      //! The hash and the shared cache keep Latin-1 bytes, and the cache at
      //! most US_Global::PasswdBytes of them; a password that does not fit
      //! would not be the one the person typed.
      static QString           unstorableReason( const QString& password );

      //! \brief A sentence describing a result, for messages and logs.
      static QString           describe( Result result );

      //! \brief Why the shared cache last failed, empty if it has not.
      //! Names the failed step and the system's diagnostic, never a password.
      QString                  storageError() const;

      //! \brief Whether a master password has been accepted, here or by
      //! another process sharing the cache. False when the cache cannot be read.
      bool                     isUnlocked() const;

      //! \brief Use the cached password, else ask the source until one matches.
      //! The accepted password is cached. A source that gives up after
      //! maxAttempts() wrong candidates yields Wrong. When the cache cannot
      //! be read the source is not asked, and when the accepted password
      //! cannot be cached the session stays locked: both yield StorageFailed.
      [[nodiscard]] Result     unlock( US_CredentialSource& source );

      //! \brief As unlock( source ), asking the first available source.
      [[nodiscard]] Result     unlock( const QList<US_CredentialSource*>& sources );

      //! \brief Clear the cached password.
      //! This process forgets it either way; false when the shared cache
      //! could not be cleared, so other processes may still use it.
      [[nodiscard]] bool       lock();

      //! \brief The accepted password, or empty when locked or when the
      //! cache cannot be read (storageError() then says why).
      //! The cache decides: when another process locks or changes the
      //! password, that reaches this process too. While the cache still holds
      //! what this process accepted, the password is returned exactly as
      //! entered (the cache keeps only 64 Latin-1 bytes).
      //! Callers use it to decrypt the stored database credentials.
      QString                  masterKey() const;

      //! \brief Check a candidate for a signature or audited action.
      //! Never uses or changes the cache: the person enters it every time.
      //! \param reason What is being confirmed, e.g. the form's title
      //! \param candidate The password the person entered
      [[nodiscard]] Result     confirm( const QString& reason, const QString& candidate ) const;

      //! \brief Whether a candidate matches the stored master password.
      //! The hash covers Latin-1 bytes, with '?' for every other character, so
      //! a candidate with '?' or characters outside Latin-1 also needs every
      //! saved AES-GCM database password, if there are any, to decrypt with it.
      [[nodiscard]] bool       matches( const QString& candidate ) const;

      //! \brief Store a new master password and cache it.
      //! The caller has already checked the old one and re-encrypted what
      //! depends on it. The hash is stored either way; false when the
      //! password could not be cached, which leaves the session locked.
      [[nodiscard]] bool       storeMasterPassword( const QString& password );

      //! \brief Whether an unlock another process cached may be used. Ignore
      //! also keeps sign-in sessions in this process, away from the shared file.
      enum class DesktopUnlock
      {
         Allow,
         Ignore
      };

      //! \brief Keep later unlocks in this process only.
      //! Unless Ignore is selected, another process can supply the unlock. Nothing this
      //! process accepts is written to the shared cache. For headless runs,
      //! so a scripted password never lands in the desktop's cache.
      void                     keepUnlockInProcess( DesktopUnlock desktop = DesktopUnlock::Allow );

      //! \brief Where this session's providers keep sign-in sessions; null means the shared sign-in file.
      QSharedPointer<IUS_TokenStore> tokenStore() const;

      //! \brief Keep sign-in sessions there for providers made from now on. For tests.
      void                           setTokenStore( QSharedPointer<IUS_TokenStore> store );

      //! \brief Use these sources when unlock is needed but no dialog can be
      //! shown. Command-line tools set them at startup.
      void                     setPromptSources( const QList<QSharedPointer<US_CredentialSource>>& sources );

      //! \brief Whether prompt sources have been set.
      bool                     hasPromptSources() const;

      //! \brief unlock() with the prompt sources.
      //! The first result other than Ok is kept and returned again, so a
      //! wrong or cancelled password is not asked for on every database access.
      //! StorageFailed is not kept, so a later call can succeed.
      [[nodiscard]] Result     unlockWithPromptSources();

      //! \brief A database connection from the current provider; never null.
      //! Without an installed connection provider, the security provider
      //! connects to the saved profile.
      std::unique_ptr<IUS_DB2> openDatabase( IUS_Prompt* prompt = nullptr );

      //! \brief Install the provider openDatabase() uses, at startup; null
      //! restores the saved-profile provider.
      void                     setProvider( QSharedPointer<IUS_DBProvider> provider );

      //! \brief Whether a provider has been installed.
      bool                     hasProvider() const;

      //! Sign in to a profile being set up. Its provider is kept for the same
      //! server, database, login and method, and for explicit sign-out.
      bool signInForSetup( const QStringList& profile, IUS_Prompt& prompt, QSharedPointer<IUS_SecurityProvider>& security );

      //! End the selected sign-in. The launcher does when it closes, once the programs it started have closed.
      bool signOut();
      static QString                            providerPolicyError( const QString& required, const QString& selected );
      //! Resolve one profile without changing the active session.
      static QString                            securityProviderName( const QStringList& profile );
      //! Refuse to save a profile tested with a different provider.
      static QString                            profileConfigurationError( const QStringList& profile );
      //! \brief The identity mechanism for the saved database; never null.
      QSharedPointer<IUS_SecurityProvider>      securityProvider();
      //! \brief The mechanism for a database profile; never null. Unless one is
      //! installed, the name in US_SECURITY_PROVIDER, else the profile's own
      //! (its eleventh entry), else US_Settings::securityProvider(), else
      //! "master-password".
      QSharedPointer<IUS_SecurityProvider>      securityProvider( const QStringList& profile );
      //! \brief Install a provider; null returns to the configuration.
      void                                      setSecurityProvider( QSharedPointer<IUS_SecurityProvider> provider );

      //! \brief Who is signed in, for an action on this connection, as the
      //! security provider identifies it. Asks anew every time.
      US_AuthenticationResult                   resolveActor( IUS_DB2& db );

      //! \brief Who may do what; never null.
      QSharedPointer<IUS_AuthorizationProvider> authorization();
      //! \brief Install an authorization provider; null restores user levels.
      void                                      setAuthorization( QSharedPointer<IUS_AuthorizationProvider> provider );

      //! \brief The format of the stored password hash.
      //! 1 is an unsalted SHA-1 of the Latin-1 bytes, also assumed when no
      //! format has been recorded.
      static constexpr int     CurrentHashFormat = 1;

   private:
      mutable QRecursiveMutex                    mutex;
      QSharedPointer<Store>                      store;
      QSharedPointer<IUS_TokenStore>             token_store; //!< Null means the shared sign-in file
      QString                                    accepted; // as entered in this process
      QList<QSharedPointer<US_CredentialSource>> prompt_sources;
      QSharedPointer<IUS_DBProvider>             provider;
      QSharedPointer<IUS_SecurityProvider>       installed_security;
      QSharedPointer<IUS_SecurityProvider>       configured_security;
      QSharedPointer<IUS_SecurityProvider>       setup_security;
      QString                                    setup_name;
      QStringList                                setup_scope;
      QString                                    configured_name;
      QStringList                                configured_scope;
      QSharedPointer<IUS_SecurityProvider>       resolveProvider( const QStringList& profile, bool activate );
      QSharedPointer<IUS_AuthorizationProvider>  authorization_provider;
      Result                                     prompt_failure = Result::Ok; // Ok until a prompt-source unlock fails
      mutable QString                            storage_error;               // the last failure of the store

      bool                                       load( QString& cached ) const;
      QString                                    keyFrom( const QString& cached ) const;

      static QByteArray                          hashOf( const QString& password );

      friend class US_SessionOverride;
      static US_Session* override_session;
};

//! \brief Makes US_Session::instance() return a session over the given store
//! for this object's lifetime, so tests never touch the shared cache.
class US_UTIL_EXTERN US_SessionOverride
{
   public:
      explicit US_SessionOverride( QSharedPointer<US_Session::Store> store );
      ~US_SessionOverride();

      US_SessionOverride( const US_SessionOverride& )            = delete;
      US_SessionOverride& operator=( const US_SessionOverride& ) = delete;

      //! \brief The session instance() now returns.
      US_Session&         session()
      {
         return replacement;
      }

   private:
      US_Session  replacement;
      US_Session* previous;
};

#endif
