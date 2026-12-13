//! \file us_optima_submit.h
#ifndef US_OPTIMA_SUBMIT_H
#define US_OPTIMA_SUBMIT_H

#include "us_extern.h"
#include "us_run_protocol.h"

#include <QMap>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

//! \brief The Optima method writes of a run protocol submission: scan parameters, cells, the
//! centrifuge profile and the experiment definition, one INSERT ... RETURNING at a time on an
//! open connection. The caller owns any transaction; the desktop keeps autocommit.
class US_UTIL_EXTERN US_OptimaSubmit
{
   public:
      //! What stopped a submission.
      enum ErrorKind
      {
         None,      //!< Every row was written.
         ScanLimit, //!< A stage needs more than 1500 scans.
         Insert     //!< An insert failed; earlier rows stay.
      };

      //! What the protocol does not hold.
      struct Input
      {
            const US_RunProtocol* protocol{ nullptr };
            int                   nholes{ 0 };      //!< Rotor holes, the last a counterbalance
            QStringList           opticalProfiles;  //!< As opticalProfiles() gives them
            bool                  usmode{ false };  //!< R&D program: not a GMP run
            bool                  abdeMode{ false };
            bool                  velmwlMode{ false };
      };

      struct Result
      {
            ErrorKind              kind{ None };
            QString                table;     //!< The quoted table an insert failed on
            QString                message;   //!< The database error, or the scan count
            QString                optics;    //!< For ScanLimit: "UV/vis." or "Interference"
            int                    scanCount{ 0 };
            int                    experimentId{ 0 };
            QMap<QString, QString> details;   //!< The protocol details the run continues with

            bool ok() const { return kind == None; }
      };

      //! Scan count and interval of one stage.
      struct ScanPlan
      {
            int  count{ 0 };
            int  interval{ 0 };
            bool adjusted{ false }; //!< The fastest interval or the 1500 limit set it
      };

      //! The UV/visible plan of a stage with \p totalWvl wavelengths over all cells.
      static ScanPlan    absorbancePlan( double duration, double interval, double intervalMin, int totalWvl );

      //! The interference plan of a stage with \p interferenceChannels Rayleigh channel entries.
      static ScanPlan    interferencePlan( double duration, double interval, int interferenceChannels );

      //! The optics panel's profile list: "<channel>:<system>[:<system>...]" per channel with optics.
      static QStringList opticalProfiles( const US_RunProtocol::RunProtoOptics& optics );

      //! Restores a protocol read from XML to the UV/visible intervals the Ranges panel planned
      //! with, which the XML keeps only to the second; the stored scan counts decide.
      static void        restoreScanIntervals( US_RunProtocol& protocol );

      //! The protocol details of a protocol development run made from the finished run \p passed.
      static QMap<QString, QString> protDevDetails( const QMap<QString, QString>& passed, const US_RunProtocol& protocol,
                                                    const QString& newDataPath );

      explicit US_OptimaSubmit( const QSqlDatabase& db = QSqlDatabase() );
      virtual ~US_OptimaSubmit() = default;

      //! Writes the method rows in the desktop's order, stopping at the first failure.
      Result submit( const Input& input );

   protected:
      //! Runs one INSERT ... RETURNING; false with \p error set when it fails.
      virtual bool insertReturning( const QString& sql, int& id, QString& error );

   private:
      QSqlDatabase db;
};

//! \brief Records the statements of a submission and answers each with the next ID.
class US_UTIL_EXTERN US_OptimaSubmitDryRun : public US_OptimaSubmit
{
   public:
      explicit US_OptimaSubmitDryRun( int firstId = 1 ) : nextId( firstId ) {}

      QStringList statements;

   protected:
      bool insertReturning( const QString& sql, int& id, QString& error ) override;

   private:
      int nextId;
};

#endif
