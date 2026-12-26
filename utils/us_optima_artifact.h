//! \file us_optima_artifact.h
#ifndef US_OPTIMA_ARTIFACT_H
#define US_OPTIMA_ARTIFACT_H

#include "ius_db2.h"
#include "us_extern.h"

#include <QByteArray>
#include <QList>
#include <QString>

//! \brief Fetches converted Optima data that the LIMS Optima plugin stored in the LIMS database.
//!
//! autoflow.dataPath then holds a reference of the form
//! optima-artifact://<instrumentID>/<nativeExperimentID>/<nativeRunID>/<manifestSHA256>/<runID>
//! and not a directory. The artifact's manifest is checked against the reference, then each file
//! it lists is read over the LIMS connection, checked against its size and SHA-256 and placed in
//! <importRoot>/<runID>, where the importer reads them as usual.
class US_UTIL_EXTERN US_OptimaArtifact
{
   public:
      //! The parts of a reference.
      struct Reference
      {
            int     instrumentID{ 0 };
            int     experimentID{ 0 };
            int     nativeRunID{ 0 };
            QString manifestSha256;
            QString runID;
      };

      //! The artifact record, as optima_artifact_get gives it.
      struct Record
      {
            QString    outcome;
            QString    error;
            int        autoflowID{ 0 };
            QByteArray manifest;
            QString    manifestSha256;
      };

      //! A file of the artifact.
      struct FileEntry
      {
            QString name;
            qint64  bytes{ -1 };
            QString sha256;
      };

      //! Where the file list and the files come from.
      class US_UTIL_EXTERN Source
      {
         public:
            virtual ~Source() = default;
            //! The artifact of an import identity; false with \p error when the call failed.
            virtual bool artifact( const QString& identity, Record& record, QString& error ) = 0;
            //! The stored files of run \p autoflowID and their manifest's digest; false with \p error when refused.
            virtual bool list( int autoflowID, QList<FileEntry>& files, QString& manifestSha256, QString& error ) = 0;
            //! One file's content; false with \p error when refused or failed.
            virtual bool content( int autoflowID, const QString& name, QByteArray& body, QString& error ) = 0;
      };

      //! The LIMS database procedures, called as the signed-in person.
      class US_UTIL_EXTERN DbSource : public Source
      {
         public:
            static const char* const kListProcedure; //!< optima_artifact_files( autoflowID )
            static const char* const kFileProcedure; //!< optima_artifact_file_read( autoflowID, name, seq )

            explicit DbSource( IUS_DB2* db );
            bool artifact( const QString& identity, Record& record, QString& error ) override;
            bool list( int autoflowID, QList<FileEntry>& files, QString& manifestSha256, QString& error ) override;
            //! Joins the file's chunks in order.
            bool content( int autoflowID, const QString& name, QByteArray& body, QString& error ) override;

         private:
            IUS_DB2* db;
      };

      //! Result of a fetch.
      struct Result
      {
            bool    ok{ false };
            QString directory; //!< <importRoot>/<runID>
            QString error;
      };

      //! Whether \p dataPath uses the artifact scheme.
      static bool   isReference( const QString& dataPath );

      //! Parses a reference; false when it does not follow the format.
      static bool   parse( const QString& dataPath, Reference& ref );

      //! The import identity optima:<instrumentID>:<nativeExperimentID>:<nativeRunID>.
      static QString identity( const Reference& ref );

      //! The manifest's files; false with \p error unless it is a version 1 manifest of the run
      //! with unique plain names, sizes and digests.
      static bool   manifestFiles( const QByteArray& manifest, const Reference& ref, QList<FileEntry>& files, QString& error );

      //! Checks the artifact of run \p autoflowID and writes its files into <importRoot>/<runID>;
      //! a directory already holding exactly those files is used as it is.
      static Result fetch( const QString& reference, int autoflowID, Source& source, const QString& importRoot );
};

#endif
