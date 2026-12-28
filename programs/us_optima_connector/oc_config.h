//! \file oc_config.h
//! The connector's configuration: per LIMS instance and instrument. Secrets live in files
//! of their own that only the service may read; the Optima password is in the instrument record.
#ifndef OC_CONFIG_H
#define OC_CONFIG_H

#include <functional>

#include <QList>
#include <QString>
#include <QStringList>

namespace US_OptimaConnector
{
   //! A database server and the account used on it
   struct DbEndpoint
   {
      QString host;
      int     port{ 0 };
      QString database;
      QString user;
      QString password;      //!< The LIMS login's from passwordFile; the Optima's from the instrument record
      QString passwordFile;
      //! Reads the password again (the instrument record); a null result keeps \c password
      std::function<QString()> passwordSource;

      //! The password for a new connection
      QString currentPassword() const;
   };

   //! The instrument's TLS status and command service
   struct TlsEndpoint
   {
      QString host;
      int     port{ 0 };
      QString caFile;        //!< Trust anchor for the instrument's certificate
      QString certFile;      //!< Client certificate
      QString keyFile;       //!< Client private key (secret)
      QString peerName;      //!< Expected name in the instrument's certificate
   };

   struct InstrumentConfig
   {
      int         id{ 0 };   //!< instrument.instrumentID in the instance
      QString     name;      //!< instrument.name, as autoflow.optimaName holds it (from the record)
      DbEndpoint  optima;    //!< Address, database and login from the record unless configured
      TlsEndpoint tls;       //!< Address from the record unless configured
      bool        optimaFromConfig{ false };
      bool        tlsFromConfig{ false };

      //! What is still missing once the instrument record filled the rest; empty when complete
      QString problemAfterRecord() const;
   };

   struct InstanceConfig
   {
      QString                 name;            //!< Instance database name
      DbEndpoint              lims;
      QString                 serviceGuid;     //!< The plugin's service person
      QString                 servicePassword; //!< Read from servicePasswordFile
      QString                 servicePasswordFile;
      QString                 feedDir;         //!< Where the live feed is written
      QString                 pluginStateRoot; //!< The plugin host's state root (enabled.json, license.key)
      QStringList             licenseKeys;     //!< Ed25519 public keys (base64url) that verify license keys
      QList<InstrumentConfig> instruments;
   };

   //! Intervals and limits; the command defaults follow the plugin's CommandConfig
   struct Timing
   {
      int tickMs{ 1000 };
      int leaseSeconds{ 30 };
      int freshSeconds{ 10 };
      int maxQueueSeconds{ 15 };
      int observeSeconds{ 60 };
      int heartbeatStaleSeconds{ 15 };
      int observationRecordSeconds{ 5 };
      int scanReadSeconds{ 10 };
      int recoverSeconds{ 30 };
      int queueSeconds{ 1 };
      int writeTimeoutMs{ 5000 };
      int connectTimeoutMs{ 3000 };
      int reconnectSeconds{ 10 };
   };

   //! One LIMS instance per configuration file and service
   struct Config
   {
      QString               path;
      QString               stateDir;   //!< Working state; $STATE_DIRECTORY under systemd
      QString               statusFile; //!< Worker progress and health, rewritten every few seconds
      Timing                timing;
      QList<InstanceConfig> instances;  //!< Exactly one
   };

   class ConfigLoader
   {
      public:
         //! Reads and checks \p path; false with every problem listed
         static bool    load( const QString& path, Config& config, QStringList& problems );
         //! Problems of a file that holds a secret: missing, unreadable, not a regular file, readable or
         //! writable by others. Empty when it may be used.
         static QString secretProblem( const QString& path );
         //! Reads a secret file's first line
         static bool    readSecret( const QString& path, QString& value, QString& problem );
         //! Reads the first \p count lines of a secret file
         static bool    readSecretLines( const QString& path, int count, QStringList& lines, QString& problem );
   };
}

#endif
