//! \file us_optima_export.h
#ifndef US_OPTIMA_EXPORT_H
#define US_OPTIMA_EXPORT_H

#include "us_dataIO.h"
#include "us_extern.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

class US_XpnData;

//! \brief The conversion of one Optima run to .auc and time-state files, as the GMP live
//! update (us_xpn_viewer) does at the end of a run, without a window.
class US_UTIL_EXTERN US_OptimaExport
{
   public:
      //! The desktop runID: <ExperimentName>-run<RunId>, at most 60 characters of [A-Za-z0-9_-].
      static QString runIdFor( const QString& experimentName, const QString& runId );

      //! The scan mask of a run descriptor's four scan flags (absorbance 1, fluorescence 2,
      //! interference 4, wavelength 8).
      static int     scanMask( bool absorbance, bool fluorescence, bool interference, bool wavelength );

      //! The run type of an optical system name: RI, IP, FI or WI.
      static QString runType( const QString& optics );

      //! The scan mask that reimports one run type.
      static int     scanMaskFor( const QString& runType );

      //! Adds the optical systems of the imported scans to \p opsys as the live update does;
      //! \p ascnRows and \p iscnRows count the absorbance and interference scans.
      static void    selectOptics( int scanmask, int ascnRows, int iscnRows, QStringList& opsys );

      //! The chromatic aberration table "(lambda,correction) ..." of the instrument.
      static void    parseChromatic( const QString& chromoab, QVector<double>& lambda, QVector<double>& correction );

      //! The chromatic aberration table for a handoff: the request's chromatic_aberration (null when the
      //! instrument has none), else the instrument's chromatic_aberration in the connector file.
      static QString chromaticFor( const QJsonObject& request, const QJsonObject& instrument );

      //! Whether \p requestedId is the instance ID of the plugin host named by the connector file
      //! (<plugin_state_root>/<instance>/instance-id); \p problem says why not.
      static bool    sameInstance( const QJsonObject& config, const QString& requestedId, QString& problem );

      //! The Optima connection of a handoff: address, database and login from the connector file's
      //! instrument, the password from the request's optima_password (the instrument record's, sent by
      //! the handoff worker on stdin). \p problem never holds the password.
      struct Options;
      static bool    handoffOptions( const QJsonObject& request, const QJsonObject& instrument, Options& options,
                                     QString& problem );

      //! Applies the chromatic aberration correction to every triple from the uncorrected radii
      //! \p r_radii, with the live update's wavelength search.
      static void    applyCorrection( QVector<US_DataIO::RawData>& allData, const QVector<double>& r_radii,
                                      const QVector<double>& lambda, const QVector<double>& correction );

      //! Settings of a headless conversion.
      struct Options
      {
            QString host;
            int     port{ 5432 };
            QString dbname;
            QString user;
            QString password;
            int     runId{ 0 };       //!< The native ExperimentRun.RunId
            QString chromoab;         //!< The instrument's chromatic aberration table
            QString outputDir;        //!< The files are written flat into it
            QString correctRadii{ "YES" };
      };

      //! Result of a headless conversion.
      struct Result
      {
            bool        connected{ false };
            bool        found{ false };   //!< The run has a row with scans
            bool        readFailed{ false }; //!< The connection failed or was lost: worth a retry
            int         experimentId{ 0 }; //!< The run's native ExperimentId
            QString     experimentName;
            QString     runName;
            int         runStatus{ 0 };
            QStringList optics;           //!< Run types exported, e.g. RI
            QStringList files;            //!< File names written
            bool        tmstampOK{ true };
            QString     correctRadii;
            bool        noData{ false };
            QStringList errors;
      };

      //! Imports the run from the Optima database and writes its files.
      static Result  run( US_XpnData& xpn, const Options& options );
};

#endif
