//! \file us_reporter_rerun.h
//! \brief Headless rerun of one completed VELOCITY run's GMP report.
#ifndef US_REPORTER_RERUN_H
#define US_REPORTER_RERUN_H

#include <QJsonObject>
#include <QString>
#include <QStringList>

//! \brief What a rerun was asked to do.
struct US_ReporterRerunOptions
{
      int     autoflow_id     = 0;     //!< ID of the run in autoflowHistory
      int     investigator_id = 0;     //!< Investigator whose rotor and centerpiece catalogues apply
      QString output_dir;              //!< Receives the report, results, plots and manifest
      bool    keep_work     = false;   //!< Keep the scratch directory under output_dir
};

//! \brief Runs the reporter's own report stage on one completed run and
//! collects what it used and produced.
class US_ReporterRerun
{
   public:
      //! \brief Parse the command line. Returns -1 to go on with \a options,
      //! otherwise the exit code, with the text to print in \a message.
      static int  parse( const QStringList& args, US_ReporterRerunOptions& options, QString& message );

      //! \brief Rerun the report. \a result gets the status, failures and output files.
      //! \return 0 if the outputs were produced with no failure, 1 otherwise
      static int  run( const US_ReporterRerunOptions& options, QJsonObject& result );

      //! \brief A failure of the kind "missing_input" for \a input.
      static QJsonObject missing_input( const QString& input, const QString& detail );
};

#endif
