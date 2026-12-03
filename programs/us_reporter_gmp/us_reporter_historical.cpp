//! \file us_reporter_historical.cpp
#include "us_reporter_historical.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QWidget>

#include <csignal>
#include <cstring>
#include <unistd.h>

#include "us_db2.h"
#include "us_defines.h"
#include "us_report_results.h"
#include "us_reporter_gmp.h"
#include "us_settings.h"

namespace
{
// The stage for the crash handler: plain bytes, no Qt, safe to read in a signal handler
char crash_stage[ 160 ] = "start";
int  result_fd          = STDOUT_FILENO; // where the JSON result line goes

void crash_handler( int signal_number )
{
   char number[ 12 ];
   int  digits = 0;
   int  value  = signal_number;
   do
   {
      number[ digits++ ] = (char) ( '0' + value % 10 );
      value /= 10;
   } while ( value > 0 && digits < 11 );

   const char head[] = "{\"failures\":[{\"kind\":\"crash\",\"signal\":";
   const char mid[]  = ",\"stage\":\"";
   const char tail[] = "\"}],\"status\":\"failed\"}\n";
   ssize_t    ignored;
   ignored = write( result_fd, head, sizeof( head ) - 1 );
   for ( int ii = digits - 1; ii >= 0; ii-- )
   {
      ignored = write( result_fd, &number[ ii ], 1 );
   }
   ignored = write( result_fd, mid, sizeof( mid ) - 1 );
   ignored = write( result_fd, crash_stage, strlen( crash_stage ) );
   ignored = write( result_fd, tail, sizeof( tail ) - 1 );
   (void) ignored;

   signal( signal_number, SIG_DFL );
   raise( signal_number );
}

QString sha256_of_file( const QString& path )
{
   QFile file( path );
   return file.open( QIODevice::ReadOnly ) ? US_ReportResults::sha256( file.readAll() ) : QString();
}

QString usage()
{
   return "Usage: us_reporter_historical --autoflow-id ID --investigator-id ID --output-dir DIR [--keep-work]\n"
          "Generates the historical report of one completed VELOCITY run from its autoflowHistory ID.\n"
          "The database password comes from US_MASTER_PASSWORD. The program never writes report or workflow state to the database.\n"
          "Prints one JSON object on standard output; the exit status is 0 only if the outputs were produced with no failure.";
}
} // namespace

void US_ReporterHistorical::note_stage( const QString& stage )
{
   const QByteArray bytes = stage.toLatin1();
   int              used  = 0;
   for ( char ch : bytes )
   {
      if ( used + 1 >= (int) sizeof( crash_stage ) )
      {
         break;
      }
      // Printable ASCII without quotes or backslashes keeps the JSON line valid
      crash_stage[ used++ ] = ( ch >= 32 && ch < 127 && ch != '"' && ch != '\\' ) ? ch : ' ';
   }
   crash_stage[ used ] = '\0';
}

void US_ReporterHistorical::set_result_fd( int fd )
{
   result_fd = fd;
}

void US_ReporterHistorical::install_crash_report()
{
   for ( int signal_number : { SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL } )
   {
      signal( signal_number, crash_handler );
   }
}

int US_ReporterHistorical::parse( const QStringList& args, US_ReporterHistoricalOptions& options, QString& message )
{
   for ( int ii = 1; ii < args.size(); ii++ )
   {
      const QString& arg = args[ii];
      if ( arg == "--help" || arg == "-h" )
      {
         message = usage();
         return 0;
      }
      if ( arg == "--keep-work" )
      {
         options.keep_work = true;
      }
      else if ( ( arg == "--autoflow-id" || arg == "--investigator-id" || arg == "--output-dir" ) && ii + 1 < args.size() )
      {
         const QString value = args[++ii];
         if ( arg == "--output-dir" )
         {
            options.output_dir = value;
            continue;
         }
         bool      ok = false;
         const int id = value.toInt( &ok );
         if ( !ok || id <= 0 )
         {
            message = arg + " needs a positive integer\n" + usage();
            return 2;
         }
         ( arg == "--autoflow-id" ? options.autoflow_id : options.investigator_id ) = id;
      }
      else
      {
         message = "Unknown or incomplete option " + arg + "\n" + usage();
         return 2;
      }
   }

   if ( options.autoflow_id == 0 || options.investigator_id == 0 || options.output_dir.isEmpty() )
   {
      message = "--autoflow-id, --investigator-id and --output-dir are required\n" + usage();
      return 2;
   }
   return -1;
}

QJsonObject US_ReporterHistorical::missing_input( const QString& input, const QString& detail )
{
   return QJsonObject{ { "kind", "missing_input" }, { "input", input }, { "detail", detail } };
}

// Every read the run made, with the data's digest, merged where a call repeated with the same data
QJsonArray US_ReporterHistorical::db_reads()
{
   QMap<QString, QJsonObject> merged;
   for ( const US_DB2::ReadRecord& read : US_DB2::readLog() )
   {
      const QString key = read.call + "|" + QString::number( read.status ) + "|" + read.sha256;
      if ( merged.contains( key ) )
      {
         merged[ key ][ "count" ] = merged[ key ].value( "count" ).toInt() + 1;
      }
      else
      {
         merged[ key ] = QJsonObject{ { "call", read.call }, { "status", read.status }, { "rows", read.rows },
                                      { "sha256", read.sha256 }, { "count", 1 } };
      }
   }
   QJsonArray out;
   for ( const QJsonObject& item : merged )
   {
      out.append( item );
   }
   return out;
}

int US_ReporterHistorical::run( const US_ReporterHistoricalOptions& options, QJsonObject& result )
{
   QJsonArray  failures;
   QJsonObject manifest;
   QJsonObject files;
   const QDir  out( QDir::cleanPath( QDir::current().absoluteFilePath( options.output_dir ) ) );
   const QString work = out.absoluteFilePath( "work" );

   // A directory that already holds files may hold another run's report; nothing is adopted or removed
   if ( out.exists() && !out.entryList( QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden ).isEmpty() )
   {
      failures.append( QJsonObject{ { "kind", "output_dir_not_empty" }, { "file", out.absolutePath() } } );
      result = QJsonObject{ { "status", "failed" }, { "autoflow_id", options.autoflow_id }, { "failures", failures } };
      return 1;
   }

   // Everything the reporter writes goes under this run's own directory
   bool made = out.mkpath( "." );
   for ( const char* dir : { "reports", "results", "tmp", "data", "etc" } )
   {
      made = QDir( work ).mkpath( dir ) && made;
   }
   if ( !made )
   {
      failures.append( QJsonObject{ { "kind", "write" }, { "file", out.absolutePath() } } );
      result = QJsonObject{ { "status", "failed" }, { "autoflow_id", options.autoflow_id }, { "failures", failures } };
      return 1;
   }

   US_Settings::set_workBaseDir_override( work );
   US_Settings::set_us_inv_ID_override( options.investigator_id );
   US_Settings::set_default_data_location_override( 1 ); // database
   US_DB2::setReadLog( true );

   {
      QWidget host;
      auto*   reporter = new US_ReporterGMP( QString( "AUTO" ) );
      reporter->setParent( &host, Qt::Widget );
      reporter->enable_historical();

      QMap<QString, QString> details = reporter->read_autoflow_record( options.autoflow_id );
      if ( !reporter->historical_failed() )
      {
         if ( details.value( "protocolName" ).isEmpty() )
         {
            failures.append( missing_input( "autoflow_history_record", QString::number( options.autoflow_id ) ) );
         }
         else if ( details.value( "experimentName" ).contains( '/' ) || details.value( "experimentName" ).contains( '\\' )
                   || details.value( "experimentName" ).contains( ".." ) || details.value( "experimentName" ).isEmpty() )
         {
            // The report directory is named from the run name
            failures.append( QJsonObject{ { "kind", "unsafe_run_name" }, { "run_name", details.value( "experimentName" ) } } );
         }
         else if ( details.value( "invID_passed" ).toInt() != options.investigator_id )
         {
            // The catalogues and models are looked up by investigator; a different one would change the report silently
            failures.append( QJsonObject{ { "kind", "investigator_mismatch" },
                                          { "requested_id", options.investigator_id },
                                          { "run_record_id", details.value( "invID_passed" ).toInt() } } );
         }
         else if ( !QStringList{ "VELOCITY", "VELOCITY-MWL", "ABDE" }.contains( details.value( "expType" ) ) )
         {
            failures.append( QJsonObject{ { "kind", "unsupported" }, { "experiment_type", details.value( "expType" ) } } );
         }
      }

      if ( failures.isEmpty() && !reporter->historical_failed() )
      {
         // The logins so far must not have written; procedures that still record them stop the report before any calculation
         QString login_problem;
         const int login_writes = US_DB2::sharedSessionWrites( login_problem );
         if ( login_writes < 0 )
         {
            failures.append( QJsonObject{ { "kind", "snapshot_unverified" }, { "detail", login_problem } } );
         }
         else if ( login_writes > 0 )
         {
            failures.append( QJsonObject{ { "kind", "worker_wrote" }, { "rows_updated_or_deleted", login_writes },
                                          { "detail", "the database's login procedures do not honor @US3_NO_LOGIN_UPDATE" } } );
         }
      }

      if ( failures.isEmpty() && !reporter->historical_failed() )
      {
         details["autoflowID"] = QString::number( options.autoflow_id );
         reporter->loadRun_auto( details );
      }
      for ( const QJsonValue& failure : reporter->historical_failures )
      {
         failures.append( failure );
      }

      const QString run_dir = US_Settings::reportDir() + "/" + reporter->runName + "-run" + reporter->runID;
      const QString pdf     = reporter->filePath;
      const QString results = run_dir + "/results.json";
      if ( failures.isEmpty() )
      {
         if ( pdf.isEmpty() || !QFileInfo::exists( pdf ) )
         {
            failures.append( QJsonObject{ { "kind", "no_output" }, { "file", "report.pdf" } } );
         }
         if ( !QFileInfo::exists( results ) )
         {
            failures.append( QJsonObject{ { "kind", "no_output" }, { "file", "results.json" } } );
         }
      }

      if ( failures.isEmpty() )
      {
         out.mkpath( "plots" );
         QFile::remove( out.absoluteFilePath( "report.pdf" ) );
         QFile::remove( out.absoluteFilePath( "results.json" ) );
         bool copied = QFile::copy( pdf, out.absoluteFilePath( "report.pdf" ) );
         copied      = QFile::copy( results, out.absoluteFilePath( "results.json" ) ) && copied;
         QFile report_html( out.absoluteFilePath( "report.html" ) );
         // A copy of the assembled text for comparison with the desktop report; its images are the files in plots/
         QString html_text = reporter->html_assembled;
         html_text.replace( QRegularExpression( "src=\"[^\"]*/([^/\"]+\\.png)\"" ), "src=\"plots/\\1\"" );
         if ( !report_html.open( QIODevice::WriteOnly ) || report_html.write( html_text.toUtf8() ) != html_text.toUtf8().size() )
         {
            failures.append( QJsonObject{ { "kind", "write" }, { "file", report_html.fileName() } } );
         }
         files["report_pdf"]   = "report.pdf";
         files["results_json"] = "results.json";
         QJsonArray plots;
         for ( const QFileInfo& png : QDir( run_dir ).entryInfoList( QStringList( "*.png" ), QDir::Files, QDir::Name ) )
         {
            const QString target = out.absoluteFilePath( "plots/" + png.fileName() );
            QFile::remove( target );
            copied = QFile::copy( png.absoluteFilePath(), target ) && copied;
            plots.append( "plots/" + png.fileName() );
         }
         files["plots"] = plots;
         if ( !copied )
         {
            failures.append( QJsonObject{ { "kind", "write" }, { "file", out.absolutePath() } } );
         }
      }

      manifest = QJsonObject{
         { "autoflow_history_id", options.autoflow_id },
         { "generator", QJsonObject{ { "program", "us_reporter_historical" }, { "version", QString( US_Version ) } } },
         { "run",
           QJsonObject{ { "run_id", reporter->runID },
                        { "run_name", reporter->runName },
                        { "file_name", reporter->FileName },
                        { "experiment_type", reporter->expType },
                        { "protocol_name", reporter->ProtocolName_auto },
                        { "analysis_profile_guid", reporter->AProfileGUID },
                        { "analysis_ids", reporter->analysisIDs },
                        { "data_source", reporter->dataSource } } },
         { "investigator",
           QJsonObject{ { "explicit_id", options.investigator_id }, { "autoflow_record_id", details.value( "invID_passed" ).toInt() } } },
         { "protocol", reporter->historical_manifest.value( "protocol" ) },
         { "analysis_profile", reporter->historical_manifest.value( "analysis_profile" ) },
         { "triples", reporter->historical_triples },
         { "db_reads", db_reads() },
         { "settings",
           QJsonObject{ { "threads", US_Settings::threads() },
                        { "us_debug", US_Settings::us_debug() },
                        { "noise_dialog", US_Settings::noise_dialog() },
                        { "data_location", "database" } } } };
   }

   // Proof from the worker's own session that it wrote nothing; an older procedure set that still
   // records logins, or any other write, fails the report. The shared connection ends here.
   QString session_problem;
   const int session_writes = US_DB2::sharedSessionWrites( session_problem );
   if ( failures.isEmpty() )
   {
      if ( session_writes < 0 )
      {
         failures.append( QJsonObject{ { "kind", "snapshot_unverified" }, { "detail", session_problem } } );
      }
      else if ( session_writes > 0 )
      {
         failures.append( QJsonObject{ { "kind", "worker_wrote" }, { "rows_updated_or_deleted", session_writes } } );
      }
   }
   manifest["worker_session_writes"] = session_writes;
   US_DB2::endSharedSnapshot();

   if ( failures.isEmpty() )
   {
      files["results_sha256"] = sha256_of_file( out.absoluteFilePath( "results.json" ) );
      manifest["results_sha256"] = files["results_sha256"];
   }
   QJsonObject hashes;
   for ( const QString& name : { "report.pdf", "results.json" } )
   {
      if ( QFileInfo::exists( out.absoluteFilePath( name ) ) )
      {
         hashes[name] = sha256_of_file( out.absoluteFilePath( name ) );
      }
   }
   manifest["output_sha256"] = hashes;
   manifest["failures"]      = failures;

   QFile manifest_file( out.absoluteFilePath( "manifest.json" ) );
   const QByteArray manifest_bytes = QJsonDocument( manifest ).toJson();
   if ( manifest_file.open( QIODevice::WriteOnly ) && manifest_file.write( manifest_bytes ) == manifest_bytes.size() && manifest_file.flush() )
   {
      manifest_file.close();
      files["manifest"] = "manifest.json";
   }
   else
   {
      failures.append( QJsonObject{ { "kind", "write" }, { "file", manifest_file.fileName() } } );
   }

   if ( !options.keep_work )
   {
      QDir( work ).removeRecursively();
   }

   result = QJsonObject{ { "status", failures.isEmpty() ? "ok" : "failed" },
                         { "autoflow_id", options.autoflow_id },
                         { "output_dir", out.absolutePath() },
                         { "files", files },
                         { "failures", failures } };
   return failures.isEmpty() ? 0 : 1;
}
