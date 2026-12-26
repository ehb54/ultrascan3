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
#include "us_db_provider.h"
#include "us_gmp_report_document.h"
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
          "       us_reporter_historical --capture --autoflow-id ID [--investigator-id ID] --output-dir DIR [--keep-work]\n"
          "       us_reporter_historical --publish --autoflow-id ID --target NAME@HOSTNAME:PORT --output-dir DIR [--keep-work]\n"
          "       us_reporter_historical --version\n"
          "Generates the historical report of one completed run from its autoflowHistory ID, or with --capture\n"
          "captures the report input (bundle/, bundle.tar, results.json) of a live run at its report stage that\n"
          "awaits custom report input, or with --publish generates and publishes the standard report of a live\n"
          "VELOCITY run at its report stage for the run's owner. --target is DATABASE(), @@hostname and @@port of\n"
          "the database that holds the run; the program stops when its own settings select another.\n"
          "The database password comes from US_MASTER_PASSWORD. Only --publish writes to the database, once.\n"
          "Prints one JSON object on standard output; the exit status is 0 only if the outputs were produced with no failure.";
}

// Run types the reporter's report stage handles headless
const QStringList report_run_types{ "VELOCITY", "VELOCITY-MWL", "ABDE" };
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
      if ( arg == "--version" )
      {
         message = QString::fromUtf8( QJsonDocument( version() ).toJson( QJsonDocument::Compact ) );
         return 0;
      }
      if ( arg == "--keep-work" )
      {
         options.keep_work = true;
      }
      else if ( arg == "--capture" )
      {
         options.capture = true;
      }
      else if ( arg == "--publish" )
      {
         options.publish = true;
      }
      else if ( ( arg == "--autoflow-id" || arg == "--investigator-id" || arg == "--output-dir" || arg == "--target" ) && ii + 1 < args.size() )
      {
         const QString value = args[++ii];
         if ( arg == "--output-dir" )
         {
            options.output_dir = value;
            continue;
         }
         if ( arg == "--target" )
         {
            options.target = value;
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

   if ( options.capture && options.publish )
   {
      message = "--capture and --publish are separate modes\n" + usage();
      return 2;
   }
   if ( ( options.capture || options.publish ) && ( options.autoflow_id == 0 || options.output_dir.isEmpty() ) )
   {
      message = QString( options.capture ? "--capture" : "--publish" ) + " needs --autoflow-id and --output-dir\n" + usage();
      return 2;
   }
   if ( options.publish == options.target.isEmpty() )
   {
      message = "--publish needs --target, and no other mode takes it\n" + usage();
      return 2;
   }
   if ( options.publish && options.investigator_id > 0 )
   {
      message = "--publish uses the run's own investigator\n" + usage();
      return 2;
   }
   if ( !options.capture && !options.publish && ( options.autoflow_id == 0 || options.investigator_id == 0 || options.output_dir.isEmpty() ) )
   {
      message = "--autoflow-id, --investigator-id and --output-dir are required\n" + usage();
      return 2;
   }
   return -1;
}

QJsonObject US_ReporterHistorical::version()
{
   return QJsonObject{ { "program", "us_reporter_historical" },
                       { "version", QString( US_Version ) },
                       { "api", api },
                       { "historical_run_types", QJsonArray::fromStringList( report_run_types ) },
                       { "capture_run_types", QJsonArray::fromStringList( report_run_types ) },
                       { "publish_run_types", QJsonArray{ "VELOCITY" } },
                       { "bundle_format", US_GmpReportBundle::formatVersion } };
}

int US_ReporterHistorical::capture( const US_ReporterHistoricalOptions& options, QJsonObject& result )
{
   US_ReporterHistoricalOptions capture_options = options;
   capture_options.capture                      = true;
   return run( capture_options, result );
}

// The captured bundle, its tar archive and the results, moved from the work directory to the output directory
void US_ReporterHistorical::capture_outputs( US_ReporterGMP* reporter, const QString& work, const QDir& out, QJsonArray& failures,
                                             QJsonObject& files, QJsonObject& captured )
{
   const QString bundle_work = QDir( work ).absoluteFilePath( "bundle" );
   if ( reporter->custom_template_version <= 0 || !QFileInfo::exists( bundle_work + "/bundle.json" ) )
   {
      failures.append( QJsonObject{ { "kind", "no_output" }, { "file", "bundle/bundle.json" } } );
      return;
   }
   if ( reporter->report_results_json.isEmpty() )
   {
      failures.append( QJsonObject{ { "kind", "no_output" }, { "file", "results.json" } } );
      return;
   }
   QString    error;
   QByteArray archive;
   if ( !QDir().rename( bundle_work, out.absoluteFilePath( "bundle" ) ) )
   {
      failures.append( QJsonObject{ { "kind", "write" }, { "file", out.absoluteFilePath( "bundle" ) } } );
      return;
   }
   const QString bundle_dir = out.absoluteFilePath( "bundle" );
   const QByteArray digest  = US_GmpReportBundle::digest( bundle_dir, error );
   if ( digest.isEmpty() || !US_GmpReportBundle::pack( bundle_dir, archive, error ) )
   {
      failures.append( QJsonObject{ { "kind", "bundle" }, { "detail", error } } );
      return;
   }
   for ( const auto& item : { qMakePair( QString( "bundle.tar" ), archive ), qMakePair( QString( "results.json" ), reporter->report_results_json ) } )
   {
      QFile file( out.absoluteFilePath( item.first ) );
      if ( !file.open( QIODevice::WriteOnly ) || file.write( item.second ) != item.second.size() || !file.flush() )
      {
         failures.append( QJsonObject{ { "kind", "write" }, { "file", file.fileName() } } );
         return;
      }
   }
   files["bundle_dir"]   = "bundle";
   files["bundle_tar"]   = "bundle.tar";
   files["results_json"] = "results.json";
   captured = QJsonObject{ { "bundle_sha256", US_ReportResults::sha256( archive ) },
                           { "bundle_digest", QString::fromLatin1( digest ) },
                           { "results_sha256", US_ReportResults::sha256( reporter->report_results_json ) },
                           { "bundle_bytes", archive.size() },
                           { "template_version_id", reporter->custom_template_version },
                           { "expected_input_id", reporter->custom_input_id },
                           { "state", reporter->custom_state },
                           { "run_name", reporter->FullRunName_auto },
                           { "protocol_name", reporter->ProtocolName_auto },
                           { "experiment_type", reporter->expType },
                           { "capture_version", QString( "us_reporter_historical %1" ).arg( US_Version ) } };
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
   const QString mode = options.capture ? "capture" : options.publish ? "publish" : "historical";
   const bool    live = options.capture || options.publish;
   bool          session_checked = false;
   QJsonObject   published;
   QJsonObject   captured;

   // A directory that already holds files may hold another run's report; nothing is adopted or removed
   if ( out.exists() && !out.entryList( QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden ).isEmpty() )
   {
      failures.append( QJsonObject{ { "kind", "output_dir_not_empty" }, { "file", out.absolutePath() } } );
      result = QJsonObject{ { "status", "failed" }, { "mode", mode }, { "autoflow_id", options.autoflow_id }, { "failures", failures } };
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
      result = QJsonObject{ { "status", "failed" }, { "mode", mode }, { "autoflow_id", options.autoflow_id }, { "failures", failures } };
      return 1;
   }

   US_Settings::set_workBaseDir_override( work );
   if ( options.investigator_id > 0 )
   {
      US_Settings::set_us_inv_ID_override( options.investigator_id );
   }
   US_Settings::set_default_data_location_override( 1 ); // database
   US_DB2::setReadLog( true );

   {
      QWidget host;
      auto*   reporter = new US_ReporterGMP( QString( "AUTO" ) );
      reporter->setParent( &host, Qt::Widget );
      if ( options.capture )
      {
         reporter->enable_capture();
      }
      else if ( options.publish )
      {
         reporter->enable_publish( 0 );
      }
      else
      {
         reporter->enable_historical();
      }

      // The same run ID can exist in another instance's database, so the caller's is checked before the run is read.
      // The reporter exists by now, so a dialog of the connection is recorded and closed.
      if ( options.publish )
      {
         const auto db = US_DBProvider::open();
         QString    selected;
         if ( db->lastErrno() == US_DB2::OK )
         {
            db->rawQuery( "SELECT CONCAT( DATABASE(), '@', @@hostname, ':', @@port )" );
            selected = db->next() ? db->value( 0 ).toString() : QString();
         }
         if ( selected.isEmpty() )
         {
            failures.append( QJsonObject{ { "kind", "database" }, { "detail", db->lastError() } } );
         }
         else if ( selected != options.target )
         {
            failures.append( QJsonObject{ { "kind", "wrong_database" }, { "expected", options.target }, { "selected", selected } } );
         }
      }

      QMap<QString, QString> details;
      if ( failures.isEmpty() )
      {
         details = reporter->read_autoflow_record( options.autoflow_id );
      }
      if ( failures.isEmpty() && !reporter->historical_failed() )
      {
         if ( details.value( "protocolName" ).isEmpty() )
         {
            failures.append( missing_input( live ? "autoflow_record" : "autoflow_history_record",
                                            QString::number( options.autoflow_id ) ) );
         }
         else if ( details.value( "experimentName" ).contains( '/' ) || details.value( "experimentName" ).contains( '\\' )
                   || details.value( "experimentName" ).contains( ".." ) || details.value( "experimentName" ).isEmpty() )
         {
            // The report directory is named from the run name
            failures.append( QJsonObject{ { "kind", "unsafe_run_name" }, { "run_name", details.value( "experimentName" ) } } );
         }
         else if ( options.investigator_id > 0 && details.value( "invID_passed" ).toInt() != options.investigator_id )
         {
            // The catalogues and models are looked up by investigator; a different one would change the report silently
            failures.append( QJsonObject{ { "kind", "investigator_mismatch" },
                                          { "requested_id", options.investigator_id },
                                          { "run_record_id", details.value( "invID_passed" ).toInt() } } );
         }
         else if ( !report_run_types.contains( details.value( "expType" ) ) )
         {
            failures.append( QJsonObject{ { "kind", "unsupported" }, { "experiment_type", details.value( "expType" ) } } );
         }
         else if ( live && details.value( "status" ) != "REPORT" )
         {
            failures.append( QJsonObject{ { "kind", "not_at_report_stage" }, { "stage", details.value( "status" ) } } );
         }
         else if ( options.publish && details.value( "expType" ) != "VELOCITY" )
         {
            failures.append( QJsonObject{ { "kind", "unsupported" }, { "experiment_type", details.value( "expType" ) } } );
         }
      }

      // A capture is only for a run whose pinned custom layout awaits its input
      if ( options.capture && failures.isEmpty() && !reporter->historical_failed() )
      {
         US_Settings::set_us_inv_ID_override( details.value( "invID_passed" ).toInt() );
         reporter->AutoflowID_auto = QString::number( options.autoflow_id );
         reporter->read_custom_report_state();
         if ( reporter->custom_template_version <= 0 )
         {
            failures.append( QJsonObject{ { "kind", "not_awaiting_custom_input" },
                                          { "state", reporter->custom_state.isEmpty() ? QString( "unreadable" )
                                                                                      : reporter->custom_state } } );
         }
         reporter->report_bundle_dir = QDir( work ).absoluteFilePath( "bundle" );
      }

      // A publication is only for a standard run, and is made for the run's owner
      if ( options.publish && failures.isEmpty() && !reporter->historical_failed() )
      {
         const int owner = details.value( "invID_passed" ).toInt();
         US_Settings::set_us_inv_ID_override( owner );
         reporter->publish_owner   = owner;
         reporter->AutoflowID_auto = QString::number( options.autoflow_id );
         reporter->read_custom_report_state();
         if ( reporter->custom_template_version > 0 ||
              ( !reporter->custom_state.isEmpty() && reporter->custom_state != "STANDARD" ) )
         {
            failures.append( QJsonObject{ { "kind", "custom_run" }, { "state", reporter->custom_state } } );
         }
         else if ( owner <= 0 )
         {
            failures.append( missing_input( "owner", "the run names no investigator" ) );
         }
      }

      if ( failures.isEmpty() && !reporter->historical_failed() )
      {
         // Nothing so far may have written; a login or read procedure that writes stops the report before any calculation
         QString login_problem;
         const int login_writes = US_DB2::sharedSessionWrites( login_problem );
         if ( login_writes < 0 )
         {
            failures.append( QJsonObject{ { "kind", "snapshot_unverified" }, { "detail", login_problem } } );
         }
         else if ( login_writes > 0 )
         {
            failures.append( QJsonObject{ { "kind", "worker_wrote" }, { "rows_written", login_writes },
                                          { "detail", "the session wrote before the calculation: login procedures that do not honor @US3_NO_LOGIN_UPDATE, or a read procedure that writes" } } );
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
      session_checked = reporter->publish_session_checked;
      published       = reporter->publish_receipt;
      if ( options.publish && failures.isEmpty() && !reporter->report_published )
      {
         failures.append( QJsonObject{ { "kind", "not_published" } } );
      }

      const QString run_dir = US_Settings::reportDir() + "/" + reporter->runName + "-run" + reporter->runID;
      const QString pdf     = reporter->filePath;
      const QString results = run_dir + "/results.json";
      if ( options.capture )
      {
         if ( failures.isEmpty() )
         {
            capture_outputs( reporter, work, out, failures, files, captured );
         }
      }
      else if ( failures.isEmpty() )
      {
         if ( pdf.isEmpty() || !QFileInfo::exists( pdf ) )
         {
            failures.append( QJsonObject{ { "kind", "no_output" }, { "file", "report.pdf" } } );
         }
         if ( !QFileInfo::exists( results ) && ( !options.publish || reporter->results_storable ) )
         {
            failures.append( QJsonObject{ { "kind", "no_output" }, { "file", "results.json" } } );
         }
      }

      if ( failures.isEmpty() && !options.capture )
      {
         out.mkpath( "plots" );
         QFile::remove( out.absoluteFilePath( "report.pdf" ) );
         QFile::remove( out.absoluteFilePath( "results.json" ) );
         bool copied = QFile::copy( pdf, out.absoluteFilePath( "report.pdf" ) );
         if ( QFileInfo::exists( results ) )
         {
            copied = QFile::copy( results, out.absoluteFilePath( "results.json" ) ) && copied;
            files["results_json"] = "results.json";
         }
         QFile report_html( out.absoluteFilePath( "report.html" ) );
         // A copy of the assembled text for comparison with the desktop report; its images are the files in plots/
         QString html_text = reporter->html_assembled;
         html_text.replace( QRegularExpression( "src=\"[^\"]*/([^/\"]+\\.png)\"" ), "src=\"plots/\\1\"" );
         if ( !report_html.open( QIODevice::WriteOnly ) || report_html.write( html_text.toUtf8() ) != html_text.toUtf8().size() )
         {
            failures.append( QJsonObject{ { "kind", "write" }, { "file", report_html.fileName() } } );
         }
         files["report_pdf"] = "report.pdf";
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
         { live ? "autoflow_id" : "autoflow_history_id", options.autoflow_id },
         { "mode", mode },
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
   // A publication checked and ended the session before it wrote
   QString session_problem;
   const int session_writes = session_checked ? 0 : US_DB2::sharedSessionWrites( session_problem );
   if ( failures.isEmpty() )
   {
      if ( session_writes < 0 )
      {
         failures.append( QJsonObject{ { "kind", "snapshot_unverified" }, { "detail", session_problem } } );
      }
      else if ( session_writes > 0 )
      {
         failures.append( QJsonObject{ { "kind", "worker_wrote" }, { "rows_written", session_writes } } );
      }
   }
   manifest["worker_session_writes"] = session_writes;
   US_DB2::endSharedSnapshot();

   if ( failures.isEmpty() )
   {
      files["results_sha256"] = sha256_of_file( out.absoluteFilePath( "results.json" ) );
      manifest["results_sha256"] = files["results_sha256"];
   }
   if ( !captured.isEmpty() )
   {
      manifest["capture"] = captured;
   }
   QJsonObject hashes;
   for ( const QString& name : { "report.pdf", "results.json", "bundle.tar" } )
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
                         { "mode", mode },
                         { "autoflow_id", options.autoflow_id },
                         { "output_dir", out.absolutePath() },
                         { "files", files },
                         { "failures", failures } };
   if ( options.capture && failures.isEmpty() )
   {
      result["capture"] = captured;
   }
   if ( options.publish && !published.isEmpty() )
   {
      result["publication"] = published;
   }
   return failures.isEmpty() ? 0 : 1;
}
