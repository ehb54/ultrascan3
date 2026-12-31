//! \file us_reporter_historical.h
//! \brief Headless historical report of one completed VELOCITY run's GMP report.
#ifndef US_REPORTER_HISTORICAL_H
#define US_REPORTER_HISTORICAL_H

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

//! \brief What a historical report was asked to do.
struct US_ReporterHistoricalOptions
{
      int     autoflow_id     = 0;     //!< ID of the run in autoflowHistory
      int     investigator_id = 0;     //!< Investigator whose rotor and centerpiece catalogues apply
      QString output_dir;              //!< Receives the report, results, plots and manifest
      bool    keep_work     = false;   //!< Keep the scratch directory under output_dir
      bool    capture       = false;   //!< Capture a live run's custom report input instead
      bool    publish       = false;   //!< Publish a live standard run's report for its owner instead
      QString target;                  //!< With publish, the database the caller means: NAME@HOSTNAME:PORT as the server reports them
};

//! \brief Runs the reporter's own report stage on one completed run and
//! collects what it used and produced.
class US_ReporterHistorical
{
   public:
      //! \brief Parse the command line. Returns -1 to go on with \a options,
      //! otherwise the exit code, with the text to print in \a message.
      static int  parse( const QStringList& args, US_ReporterHistoricalOptions& options, QString& message );

      //! \brief Generate the historical report. \a result gets the status, failures and output files.
      //! \return 0 if the outputs were produced with no failure, 1 otherwise
      static int  run( const US_ReporterHistoricalOptions& options, QJsonObject& result );

      //! \brief Capture the report input of a live run awaiting custom input: bundle/, bundle.tar and
      //! results.json under the output directory. Stores nothing and changes no run state.
      //! \return 0 if the input was captured with no failure, 1 otherwise
      static int  capture( const US_ReporterHistoricalOptions& options, QJsonObject& result );

      //! \brief What --version prints: program, version, api and the run types each mode supports.
      static QJsonObject version();

      //! Version of the command line and result line
      static constexpr int api = 2;

      //! \brief A failure of the kind "missing_input" for \a input.
      static QJsonArray  db_reads();

      static QJsonObject missing_input( const QString& input, const QString& detail );

      //! \brief Where the JSON result line is written (the crash handler uses it too).
      static void set_result_fd( int fd );

      //! \brief Remembers the report stage in progress for a crash report.
      static void note_stage( const QString& stage );

      //! \brief On SIGSEGV, SIGABRT, SIGBUS, SIGFPE or SIGILL, prints one JSON line with
      //! kind "crash", the signal and the last stage, then ends with the signal's usual status.
      static void install_crash_report();

   private:
      static void capture_outputs( class US_ReporterGMP* reporter, const QString& work, const class QDir& out,
                                   QJsonArray& failures, QJsonObject& files, QJsonObject& captured );
};

#endif
