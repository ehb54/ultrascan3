//! \file us_gmp_autoflow_store.cpp
#include "us_gmp_autoflow_store.h"
#include "ius_db2.h"
#include "us_astfem_math.h"
#include "us_autoflow_records.h"
#include "us_convert.h"
#include "us_convertio.h"
#include "us_dataIO.h"
#include "us_db_unit_of_work.h"
#include "us_experiment.h"
#include "us_gmp_analysis_progress.h"
#include "us_gmp_edit_calc.h"
#include "us_gmp_fitmen_sql.h"
#include "us_gmp_import_calc.h"
#include "us_optima_artifact.h"
#include "us_project.h"
#include "us_protocol_util.h"
#include "us_report.h"
#include "us_rotor.h"
#include "us_run_import_save.h"
#include "us_settings.h"
#include "us_simparms.h"
#include "us_solution.h"
#include "us_time_state.h"
#include "us_util.h"

#include <cmath>

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using O = US_GmpFitmenOutcome;
using R = US_GmpFitmenResult;

const char* US_GmpAutoflowStore::importKind   = "gmp.import";
const char* US_GmpAutoflowStore::editKind     = "gmp.edit";
const char* US_GmpAutoflowStore::completeKind = "gmp.analysis-complete";
const char* US_GmpAutoflowStore::cancelKind   = "gmp.analysis-cancel";

namespace
{
QByteArray sha256( const QByteArray& data )
{
   return QCryptographicHash::hash( data, QCryptographicHash::Sha256 ).toHex();
}

QByteArray fileSha256( const QString& path )
{
   QFile              f( path );
   QCryptographicHash h( QCryptographicHash::Sha256 );
   if ( !f.open( QIODevice::ReadOnly ) || !h.addData( &f ) )
   {
      return QByteArray();
   }
   return h.result().toHex();
}

QString number( double v )
{
   return QString::number( v, 'g', 17 );
}

R failed( const QString& message )
{
   return R::make( O::Failed, "failed", message );
}

R refused( const QString& reason, const QString& message )
{
   return R::make( O::NotEligible, reason, message );
}

R fromUnit( const US_DbUnitOfWork& w )
{
   switch ( w.failure() )
   {
      case US_DbUnitOfWork::Failure::Busy:
         return R::make( O::Busy, "busy", "The run is busy; try again" );
      case US_DbUnitOfWork::Failure::Unknown:
         return R::make( O::OutcomeUnknown, "outcome_unknown", "Whether the save committed is unknown; retry to find out" );
      case US_DbUnitOfWork::Failure::NotPermitted:
         return R::make( O::NotEligible, "not_permitted", "Nothing was saved: " + w.error() );
      default:
         return failed( "Nothing was saved: " + w.error() );
   }
}

//! The stored outcome of an operation: true with \a result when it exists.
bool receipt( IUS_DB2& db, const QUuid& operationID, const QByteArray& sha, const char* kind, R& result )
{
   using namespace US_GmpFitmenSql;
   QList<QVariantList> found;
   QString             error;
   if ( !rows( db,
               QString( "SELECT requestSHA256, receipt, kind FROM operationRecord WHERE operationID = %1 "
                        "LOCK IN SHARE MODE" )
                  .arg( literal( db, operationID.toString( QUuid::WithoutBraces ) ) ),
               3,
               found,
               error ) )
   {
      result = busy( db ) ? R::make( O::Busy, "busy", error ) : failed( error );
      return true;
   }
   if ( found.isEmpty() )
   {
      return false;
   }
   if ( text( found[0][2] ) != kind || text( found[0][0] ).toLatin1() != sha )
   {
      result = R::make( O::Conflict, "request_mismatch", "This operation ID was used for a different request" );
      return true;
   }
   if ( !R::fromJson( text( found[0][1] ).toUtf8(), result ) )
   {
      result = failed( "The operation record's receipt cannot be read" );
   }
   return true;
}

//! The actor's people row, when the actor may work on the run.
bool readActor( IUS_DB2& db, const US_GmpAutoflowActor& actor, int autoflowID, US_GmpEditCalc::Person& person, QString& error )
{
   using namespace US_GmpFitmenSql;
   QList<QVariantList> r;
   if ( !rows( db,
               QString( "SELECT personGUID, activated, account_enabled, userlevel, fname, lname, email, "
                        "us3_run_authority( personID, %1 ) FROM people WHERE personID = %2" )
                  .arg( autoflowID )
                  .arg( actor.personID ),
               8,
               r,
               error ) )
   {
      return false;
   }
   if ( r.isEmpty() || text( r[0][0] ) != actor.personGUID || r[0][1].toInt() == 0 || r[0][2].toInt() == 0 ||
        text( r[0][7] ).isEmpty() )
   {
      error = "Only an active owner or operator of the run, or an administrator, may do this";
      return false;
   }
   person = US_GmpEditCalc::Person{ actor.personID, text( r[0][4] ), text( r[0][5] ), text( r[0][6] ), r[0][3].toInt() };
   return true;
}

//! The run kinds the helper supports; a reason when the run is another kind.
QString unsupported( const US_AutoflowRecords::Details& d )
{
   if ( d.value( "gmpRun" ) != "YES" )
   {
      return "The run is not a GMP run";
   }
   if ( d.value( "devRecord" ) != "NO" )
   {
      return "Protocol development runs are not supported";
   }
   if ( d.value( "expType" ) != "VELOCITY" )
   {
      return "Only velocity runs are supported";
   }
   if ( d.value( "dataSource" ) != "INSTRUMENT" )
   {
      return "Only instrument data is supported";
   }
   if ( !d.value( "opticsFailedType" ).isEmpty() )
   {
      return "Runs with failed optics are not supported";
   }
   return QString();
}

//! The report IDs of the profile's channels, as the importer reads them for one pass: in a combined run only the
//! channels of \p optics ("RI" or "IP"), otherwise all of them.
US_AutoflowRecords::Details channelReports( const QString& aprofileXml, const QString& optics, bool combined )
{
   US_AutoflowRecords::Details reports;
   QXmlStreamReader            xml( aprofileXml );
   while ( !xml.atEnd() )
   {
      const QString ename = xml.name().toString();
      if ( xml.isStartElement() && ename == "channel_parms" )
      {
         const QXmlStreamAttributes a = xml.attributes();
         if ( a.hasAttribute( "load_volume" ) && a.hasAttribute( "report_id" ) )
         {
            const QString opsys = a.value( "chandesc" ).toString().section( ":", 1, 1 );
            if ( !combined || ( optics == "RI" && opsys.contains( "UV/vis" ) ) || ( optics == "IP" && opsys.contains( "Interf" ) ) )
            {
               reports[a.value( "channel" ).toString()] = a.value( "report_id" ).toString();
            }
         }
      }
      const bool wasEnd = xml.isEndElement();
      xml.readNext();
      if ( wasEnd && ename == "p_2dsa" )
      {
         break;
      }
   }
   return reports;
}

QJsonArray stringArray( const QStringList& list )
{
   QJsonArray a;
   for ( const QString& s : list )
   {
      a.append( s );
   }
   return a;
}

//! Evenly spaced indexes 0 .. count - 1, at most \p max (at least 2), the first and last included.
QList<int> spaced( int count, int max )
{
   QList<int> ix;
   for ( int k = 0; k < qMin( count, max ); k++ )
   {
      const int i = count <= max ? k : qRound( double( k ) * ( count - 1 ) / ( max - 1 ) );
      if ( ix.isEmpty() || ix.last() != i )
      {
         ix << i;
      }
   }
   return ix;
}

//! A value for display, to 6 significant digits.
QJsonValue shown( double v )
{
   return std::isfinite( v ) ? QJsonValue( QString::number( v, 'g', 6 ).toDouble() ) : QJsonValue();
}

//! A triple's scans for review: the radii shown and, per scan shown, its index, time, membership and readings.
QJsonObject scanView( const US_DataIO::RawData& d, const QList<int>& excluded, const US_GmpScanView& view )
{
   const QList<int> points = spaced( d.xvalues.size(), view.maxPoints );
   QJsonArray       radius;
   for ( int p : points )
   {
      radius.append( shown( d.xvalues[p] ) );
   }
   QJsonArray scans;
   for ( int s : spaced( d.scanData.size(), view.maxScans ) )
   {
      const US_DataIO::Scan& scan = d.scanData[s];
      QJsonArray             values;
      for ( int p : points )
      {
         values.append( shown( scan.rvalues[p] ) );
      }
      scans.append( QJsonObject{
         { "index", s }, { "seconds", scan.seconds }, { "included", !excluded.contains( s ) }, { "values", values } } );
   }
   return QJsonObject{ { "radius", radius }, { "scans", scans } };
}

QJsonArray intArray( const QList<int>& list )
{
   QJsonArray a;
   for ( int v : list )
   {
      a.append( v );
   }
   return a;
}
} // namespace

// ---------------------------------------------------------------------------
// Import

//! What the import computes from the run, its artifact and its protocol.
struct US_GmpAutoflowStore::ImportWork
{
      US_AutoflowRecords::Details    details;
      QString                        dataDir;
      QStringList                    files;
      QVector<US_DataIO::RawData>    allData;
      QList<US_Convert::TripleInfo>  allTrip;
      QStringList                    triples;
      QString                        runType;
      QString                        runID;
      US_GmpImportCalc::ProtocolInfo protocol;
      QByteArray                     protocolSha;
      US_Experiment                  exp;
      QVector<SP_SPEEDPROFILE>       speedsteps;
      QString                        tmstInput;
      QString                        tmstComputed;
      QString                        tmstUsed; //!< the time state the speed steps came from
      QStringList                    scanDifferences;
      QVector<double>                profile;
      bool                           reference          = false;
      double                         referenceCenter    = US_GmpImportCalc::kReferenceCenter;
      bool                           automaticReference = true;
      QString                        intensityJson;
      QVector<US_DataIO::RawData*>   outData;
      QList<US_Convert::TripleInfo>  outTrip;
      QStringList                    dropped;
      QByteArray                     version;

      //! Reads and computes everything up to the save; a refusal or failure in \a result. \a onlyType is the optics
      //! of a combined run's pass, empty for a run of one; \a dataDir is the fetched artifact, fetched here when empty.
      bool                           build( IUS_DB2&                    db,
                                            int                         autoflowID,
                                            const US_GmpImportDecision& decision,
                                            const QString&              workDir,
                                            R&                          result,
                                            const QString&              onlyType,
                                            QString&                    dataDir,
                                            US_SimulationParameters&    simparams,
                                            const QString&              existingTmst );
      //! The time state stored with the experiment: the artifact's, or the one the speed steps came from.
      QString                        storedTmst() const
      {
         return tmstInput.isEmpty() ? tmstUsed : tmstInput;
      }
      QJsonObject preview( const US_GmpScanView& view = US_GmpScanView() ) const;
};

//! A run's import: one pass, or a combined run's interference pass and then its intensity pass.
struct US_GmpAutoflowStore::ImportRun
{
      QList<ImportWork> passes;
      QByteArray        version;

      bool        build( IUS_DB2& db, int autoflowID, const US_GmpImportDecision& decision, const QString& workDir, R& result );
      //! The run's filename: the pass run IDs in order.
      QString     filename() const;
      QJsonObject preview( const US_GmpScanView& view = US_GmpScanView() ) const;
};

bool US_GmpAutoflowStore::ImportRun::build( IUS_DB2&                    db,
                                            int                         autoflowID,
                                            const US_GmpImportDecision& decision,
                                            const QString&              workDir,
                                            R&                          result )
{
   // importAUC: a combined run is imported one optics type at a time, interference first
   US_AutoflowRecords::Details details;
   QString                     error;
   QStringList                 types{ QString() };
   if ( US_AutoflowRecords::readRecord( &db, autoflowID, US_AutoflowRecords::Gmp, details, error ) )
   {
      const QString cells = details.value( "CellChNumber" );
      if ( cells.contains( "IP" ) && cells.contains( "RI" ) && details.value( "opticsFailedType" ).isEmpty() )
      {
         types = QStringList{ "IP", "RI" };
      }
   }
   // The importer's simulation parameters and time state carry from one optics type to the next
   QString                 dataDir;
   US_SimulationParameters simparams;
   QString                 existing;
   for ( const QString& t : types )
   {
      ImportWork w;
      if ( !w.build( db, autoflowID, decision, workDir, result, t, dataDir, simparams, existing ) )
      {
         return false;
      }
      existing = w.storedTmst();
      passes << w;
   }
   // Every channel to drop is in some pass.
   for ( const QString& c : decision.dropChannels )
   {
      const QString type   = c.contains( ':' ) ? c.section( ':', 0, 0 ).trimmed() : QString();
      const QString celchn = c.section( ':', -1 ).simplified();
      bool          found  = false;
      for ( const ImportWork& w : passes )
      {
         found = found || ( ( type.isEmpty() || type == w.runType ) && w.dropped.contains( celchn ) );
      }
      if ( !found )
      {
         result = R::make( O::Invalid, "invalid", "There is no channel " + c, QJsonObject{ { "field", "drop_channels" } } );
         return false;
      }
   }
   if ( passes.size() == 1 )
   {
      version = passes[0].version;
   }
   else
   {
      QByteArray all;
      for ( const ImportWork& w : passes )
      {
         all += w.version + "\n";
      }
      version = sha256( all );
   }
   return true;
}

QString US_GmpAutoflowStore::ImportRun::filename() const
{
   QStringList ids;
   for ( const ImportWork& w : passes )
   {
      ids << w.runID;
   }
   return ids.join( "," );
}

QJsonObject US_GmpAutoflowStore::ImportRun::preview( const US_GmpScanView& view ) const
{
   if ( passes.size() == 1 )
   {
      QJsonObject o = passes[0].preview( view );
      o.insert( "filename", filename() );
      return o;
   }
   QJsonArray ps;
   for ( const ImportWork& w : passes )
   {
      QJsonObject o = w.preview( view );
      o.remove( "version" );
      ps.append( o );
   }
   return QJsonObject{ { "filename", filename() },
                       { "artifact", passes[0].details.value( "dataPath" ) },
                       { "passes", ps },
                       { "version", QString::fromLatin1( version ) } };
}

bool US_GmpAutoflowStore::ImportWork::build( IUS_DB2&                    db,
                                             int                         autoflowID,
                                             const US_GmpImportDecision& decision,
                                             const QString&              workDir,
                                             R&                          result,
                                             const QString&              onlyType,
                                             QString&                    fetchedDir,
                                             US_SimulationParameters&    simparams,
                                             const QString&              existingTmst )
{
   QString error;
   if ( !US_AutoflowRecords::readRecord( &db, autoflowID, US_AutoflowRecords::Gmp, details, error ) ||
        details.value( "status" ).isEmpty() )
   {
      result = refused( "no_run", "The run was not found" );
      return false;
   }
   if ( details.value( "status" ) != "EDITING" )
   {
      result = refused( "status", "The run is at " + details.value( "status" ) + ", not EDITING" );
      return false;
   }
   const QString kind = unsupported( details );
   if ( !kind.isEmpty() )
   {
      result = refused( "unsupported", kind );
      return false;
   }
   if ( details.value( "expAborted" ) == "YES" || details.value( "correctRadii" ) == "NO" )
   {
      result = refused( "needs_desktop", "An aborted run or one without radius correction is imported at the desktop" );
      return false;
   }

   // The artifact, verified against its manifest.
   const QString dataPath = details.value( "dataPath" );
   if ( !US_OptimaArtifact::isReference( dataPath ) )
   {
      result = refused( "no_artifact", "The run's data is not an Optima artifact" );
      return false;
   }
   if ( fetchedDir.isEmpty() )
   {
      US_OptimaArtifact::DbSource     source( &db );
      const US_OptimaArtifact::Result fetched =
         US_OptimaArtifact::fetch( dataPath, autoflowID, source, QDir( workDir ).filePath( "imports" ) );
      if ( !fetched.ok )
      {
         result = refused( "artifact", "The Optima artifact could not be verified: " + fetched.error );
         return false;
      }
      fetchedDir = fetched.directory;
      if ( !fetchedDir.endsWith( "/" ) )
      {
         fetchedDir += "/";
      }
   }
   dataDir = fetchedDir;

   // importAUC
   const QStringList aucs = QDir( dataDir ).entryList( QStringList( "*.auc" ), QDir::Files | QDir::Readable, QDir::Name );
   for ( const QString& f : aucs )
   {
      if ( onlyType.isEmpty() || f.section( ".", -5, -5 ) == onlyType )
      {
         files << f;
      }
   }
   if ( files.isEmpty() )
   {
      result = refused( "artifact", "The artifact holds no " + ( onlyType.isEmpty() ? QString() : onlyType + " " ) + ".auc data" );
      return false;
   }
   QStringList fileShas;
   for ( int trx = 0; trx < files.size(); trx++ )
   {
      US_DataIO::RawData rdata;
      if ( US_DataIO::readRawData( dataDir + files[trx], rdata ) != US_DataIO::OK || rdata.scanData.isEmpty() )
      {
         result = refused( "artifact", "The data file cannot be read: " + files[trx] );
         return false;
      }
      US_Util::uuid_parse( US_Util::new_guid(), (unsigned char*) &rdata.rawGUID );
      allData << rdata;
      fileShas << files[trx] + " " + fileSha256( dataDir + files[trx] );
   }
   // As the desktop: the run ID from the first file of all, with the pass's optics added in a combined run
   runType = onlyType.isEmpty() ? QString( aucs[0] ).section( ".", -5, -5 ) : onlyType;
   runID   = QString( aucs[0] ).section( ".", 0, -6 );
   if ( !onlyType.isEmpty() )
   {
      runID += "-" + onlyType;
   }
   if ( runType != "RI" && runType != "IP" )
   {
      result = refused( "unsupported", "Only intensity and interference data are supported, not " + runType );
      return false;
   }

   // init_output_data
   QStringList channels;
   for ( int trx = 0; trx < allData.size(); trx++ )
   {
      const QString triple = US_GmpImportCalc::tripleName( allData[trx] );
      const QString celchn = triple.section( " / ", 0, 1 );
      int           chanID = channels.indexOf( celchn ) + 1;
      if ( chanID < 1 )
      {
         channels << celchn;
         chanID = channels.size();
      }
      US_Convert::TripleInfo t;
      t.tripleID    = trx + 1;
      t.tripleDesc  = triple;
      t.description = allData[trx].description;
      t.channelID   = chanID;
      t.excluded    = false;
      allTrip << t;
      triples << triple;
   }
   // The desktop uses a reference per wavelength once wavelengths differ, and edits such data per channel
   if ( channels.size() != triples.size() )
   {
      result = refused( "unsupported", "Data with more than one wavelength per channel is imported at the desktop" );
      return false;
   }

   // prepareTimeState: the first optics type's importer has not yet found the input time state, so its speed steps
   // come from its scans; a combined run's next type starts from the time state the first one stored.
   tmstComputed = QDir( workDir ).filePath( "computed-" + runID + ".time_state.tmst" );
   US_TimeState timeState;
   US_GmpImportCalc::prepareTimeState( allData, simparams, speedsteps, existingTmst, 0, tmstComputed, tmstUsed );
   timeState.open_read_data( tmstUsed, true );
   if ( !US_AstfemMath::check_acceleration( speedsteps, allData[0].scanData, &timeState ).isEmpty() )
   {
      result = refused( "needs_desktop", "The acceleration profile needs a decision at the desktop" );
      return false;
   }
   timeState.close_read_data();
   const QStringList tmsfs = QDir( dataDir ).entryList( QStringList( "*.time_state.*" ), QDir::Files, QDir::Name );
   if ( tmsfs.count() == 2 && tmsfs[0].contains( ".tmst" ) && tmsfs[1].contains( ".xml" ) )
   {
      tmstInput = dataDir + tmsfs[0];
   }
   else if ( tmsfs.count() == 2 && tmsfs[0].contains( ".xml" ) && tmsfs[1].contains( ".tmst" ) )
   {
      tmstInput = dataDir + tmsfs[1];
   }

   // check_scans
   int nsmin = 99999;
   int nsmax = -99999;
   for ( const US_DataIO::RawData& d : allData )
   {
      nsmin = qMin( int( d.scanData.size() ), nsmin );
      nsmax = qMax( int( d.scanData.size() ), nsmax );
   }
   for ( US_DataIO::RawData& d : allData )
   {
      const int ns = d.scanCount();
      if ( ns > nsmin )
      {
         d.scanData.remove( nsmin, ns - nsmin );
      }
      else if ( ns != nsmax )
      {
         scanDifferences << QString( "%1 / %2 / %3 : expected %4; collected %5" )
                               .arg( d.cell )
                               .arg( d.channel )
                               .arg( d.scanData.first().wavelength )
                               .arg( nsmax )
                               .arg( ns );
      }
   }

   // getExpInfo_auto
   exp.expGUID = US_Util::new_guid();
   exp.runID   = runID;
   exp.invID   = details.value( "invID_passed" ).toInt();
   US_GmpImportCalc::runStatistics( allData, US_Settings::speedResolution(), exp.runTemp, exp.rpms );
   exp.opticalSystem = QByteArray( allData[0].type, 2 );

   // readProtocol_auto
   QString xml;
   US_ProtocolUtil::read_record_auto( details.value( "protocolName" ), exp.invID, &xml, nullptr, &db );
   if ( xml.isEmpty() )
   {
      result = failed( "The run's protocol could not be read" );
      return false;
   }
   protocolSha = sha256( xml.toUtf8() );
   US_GmpImportCalc::readProtocol( xml, protocol );

   // getLabInstrumentOperatorInfo_auto
   {
      QStringList q( "get_person_info" );
      q << QString::number( exp.invID );
      db.query( q );
      if ( db.next() )
      {
         exp.invGUID = db.value( 9 ).toString();
      }
   }
   QVector<US_Rotor::Lab> labs;
   if ( US_Rotor::readLabsDB( labs, &db ) != US_Rotor::ROTOR_OK )
   {
      result = failed( "The labs could not be read: " + db.lastError() );
      return false;
   }
   int currentLab = 0;
   for ( int ii = 0; ii < labs.size(); ii++ )
   {
      if ( labs[ii].ID == protocol.ProtRotor.labID )
      {
         currentLab = ii;
         exp.labID  = labs[ii].ID;
      }
   }
   US_Rotor::Rotor            rotor;
   US_Rotor::RotorCalibration calibration;
   rotor.readDB( protocol.ProtRotor.rotID, &db );
   calibration.readDB( protocol.ProtRotor.calID, &db );
   exp.rotorID       = rotor.ID;
   exp.rotorGUID     = rotor.GUID;
   exp.rotorSerial   = rotor.serialNumber;
   exp.rotorName     = rotor.name;
   exp.labID         = rotor.labID;
   exp.calibrationID = calibration.ID;
   exp.rotorCoeff1   = calibration.coeff1;
   exp.rotorCoeff2   = calibration.coeff2;
   exp.rotorUpdated  = calibration.lastUpdated;
   US_Rotor::Instrument instrument;
   if ( currentLab < labs.size() )
   {
      for ( const US_Rotor::Instrument& i : labs[currentLab].instruments )
      {
         if ( i.ID == protocol.ProtRotor.instID )
         {
            instrument           = i;
            exp.instrumentID     = i.ID;
            exp.instrumentSerial = i.serial;
         }
      }
   }
   for ( const US_Rotor::Operator& o : instrument.operators )
   {
      if ( o.ID == protocol.ProtRotor.operID )
      {
         exp.operatorID   = o.ID;
         exp.operatorGUID = o.GUID;
      }
   }
   US_Project project;
   project.readFromDB( protocol.projectID, &db );
   exp.project = project;
   exp.expType = protocol.ProtRotor.exptype;
   exp.label   = details.value( "label" );

   QList<QPair<int, QString>> centerpieces;
   db.query( QStringList( "get_abstractCenterpiece_names" ) );
   while ( db.next() )
   {
      centerpieces << qMakePair( db.value( 0 ).toInt(), db.value( 1 ).toString() );
   }
   const int holes = US_GmpImportCalc::holesPerCell( protocol, false );
   for ( int i = 0; i < allTrip.size(); i++ )
   {
      const US_GmpImportCalc::TripleProtocol tp = US_GmpImportCalc::tripleProtocol( protocol, triples, i, holes );
      US_Solution                            solution;
      if ( solution.readFromDB( tp.solutionID, &db ) != IUS_DB2::OK )
      {
         result = failed( QString( "The protocol solution %1 could not be read" ).arg( tp.solutionID ) );
         return false;
      }
      int cpID = 0;
      for ( const auto& c : centerpieces )
      {
         if ( c.second == tp.centerpieceName )
         {
            cpID = c.first;
         }
      }
      if ( cpID < 1 )
      {
         result = failed( QString( "The centerpiece of %1 is not in the database: %2" ).arg( triples[i], tp.centerpieceName ) );
         return false;
      }
      allTrip[i].solution        = solution;
      allTrip[i].centerpiece     = cpID;
      allTrip[i].centerpieceName = tp.centerpieceName;
      allData[i].description     = tp.comment;
   }
   exp.syncOK = true;

   // process_reference_auto, at the automatic centre unless the person moved it; interference data has no
   // reference, which the desktop records as a manual one
   automaticReference = ( runType == "RI" );
   if ( runType == "RI" )
   {
      reference          = true;
      automaticReference = !decision.hasReferenceCenter;
      referenceCenter    = decision.hasReferenceCenter ? decision.referenceCenter : US_GmpImportCalc::kReferenceCenter;
      const double                 half = US_GmpImportCalc::kReferenceHalfWidth;
      QVector<US_DataIO::RawData*> all;
      for ( US_DataIO::RawData& d : allData )
      {
         all << &d;
      }
      profile = US_GmpImportCalc::referenceProfile( allData[0], referenceCenter - half, referenceCenter + half, {} );
      US_GmpImportCalc::applyPseudoAbsorbance( all, profile );
      exp.RIProfile = profile;
      intensityJson = US_GmpImportCalc::intensityJson( profile );
   }

   // drop_cellchan, then build_output_data
   for ( const QString& c : decision.dropChannels )
   {
      // "2 / A" in every pass of a combined run, "RI:2 / A" in one
      const QString type   = c.contains( ':' ) ? c.section( ':', 0, 0 ).trimmed() : QString();
      const QString celchn = c.section( ':', -1 ).simplified();
      if ( !type.isEmpty() && type != runType )
      {
         continue;
      }
      if ( !channels.contains( celchn ) )
      {
         if ( !onlyType.isEmpty() )
         {
            continue;
         }
         result = R::make( O::Invalid, "invalid", "There is no channel " + c, QJsonObject{ { "field", "drop_channels" } } );
         return false;
      }
      dropped << celchn;
      for ( int trx = 0; trx < allTrip.size(); trx++ )
      {
         if ( triples[trx].section( " / ", 0, 1 ).simplified() == celchn )
         {
            allTrip[trx].excluded = true;
         }
      }
   }
   for ( int trx = 0; trx < allTrip.size(); trx++ )
   {
      if ( allTrip[trx].excluded )
      {
         continue;
      }
      outData << &allData[trx];
      outTrip << allTrip[trx];
   }
   if ( outTrip.isEmpty() )
   {
      result = R::make( O::Invalid, "invalid", "At least one triple must be kept", QJsonObject{ { "field", "drop_channels" } } );
      return false;
   }

   QJsonObject v{ { "autoflow_id", autoflowID },
                  { "status", details.value( "status" ) },
                  { "data_path", dataPath },
                  { "protocol", details.value( "protocolName" ) },
                  { "protocol_sha256", QString::fromLatin1( protocolSha ) },
                  { "investigator", exp.invID },
                  { "aprofile", details.value( "aprofileguid" ) },
                  { "label", exp.label },
                  { "files", stringArray( fileShas ) },
                  // The decisions reviewed with this proposal: a save must repeat them
                  { "reference_center",
                    decision.hasReferenceCenter ? QJsonValue( number( decision.referenceCenter ) ) : QJsonValue() },
                  { "drop_channels", stringArray( decision.dropChannels ) },
                  { "drop_comment", decision.dropComment } };
   version = sha256( QJsonDocument( v ).toJson( QJsonDocument::Compact ) );
   return true;
}

QJsonObject US_GmpAutoflowStore::ImportWork::preview( const US_GmpScanView& view ) const
{
   QJsonArray ts;
   for ( int trx = 0; trx < allTrip.size(); trx++ )
   {
      const US_DataIO::RawData& d = allData[trx];
      ts.append( QJsonObject{ { "triple", triples[trx] },
                              { "file", files[trx] },
                              { "scans", int( d.scanData.size() ) },
                              { "points", int( d.xvalues.size() ) },
                              { "radius_min", d.xvalues.first() },
                              { "radius_max", d.xvalues.last() },
                              { "solution", allTrip[trx].solution.solutionDesc },
                              { "solution_guid", allTrip[trx].solution.solutionGUID },
                              { "centerpiece", allTrip[trx].centerpieceName },
                              { "description", d.description },
                              { "kept", !allTrip[trx].excluded },
                              { "scan_view", scanView( d, {}, view ) } } );
   }
   QJsonArray rpms;
   for ( double r : exp.rpms )
   {
      rpms.append( r );
   }
   QJsonObject o{ { "run_id", runID },
                  { "data_type", runType },
                  { "artifact", details.value( "dataPath" ) },
                  { "triples", ts },
                  { "dropped_channels", stringArray( dropped ) },
                  { "scan_differences", stringArray( scanDifferences ) },
                  { "run_temperature", exp.runTemp },
                  { "rpms", rpms },
                  { "speed_steps", speedsteps.size() },
                  { "time_state", tmstInput.isEmpty() ? "computed" : "from_artifact" },
                  { "units",
                    QJsonObject{ { "radius", "cm" }, { "temperature", "C" }, { "reading", runType == "RI" ? "OD" : "fringes" } } },
                  { "version", QString::fromLatin1( version ) } };
   if ( reference )
   {
      double sum = 0.0;
      for ( double p : profile )
      {
         sum += p;
      }
      o.insert( "reference",
                QJsonObject{ { "automatic", automaticReference },
                             { "center", referenceCenter },
                             { "start", referenceCenter - US_GmpImportCalc::kReferenceHalfWidth },
                             { "end", referenceCenter + US_GmpImportCalc::kReferenceHalfWidth },
                             { "triple", triples.value( 0 ) },
                             { "scans", profile.size() },
                             { "mean_intensity", profile.isEmpty() ? 0.0 : sum / profile.size() } } );
   }
   return o;
}

US_GmpAutoflowStore::US_GmpAutoflowStore( Connect connect, const QString& client, const QString& workDir, int lockWaitSeconds ) :
    connect( std::move( connect ) ),
    client( client ),
    workDir( workDir ),
    lockWaitSeconds( lockWaitSeconds )
{
}

QByteArray US_GmpAutoflowStore::importSha256( int                         autoflowID,
                                              const US_GmpAutoflowActor&  actor,
                                              const QByteArray&           version,
                                              const US_GmpImportDecision& decision,
                                              const QString&              comment )
{
   QJsonObject o{ { "kind", importKind },
                  { "actor", actor.personID },
                  { "autoflow", autoflowID },
                  { "version", QString::fromLatin1( version ) },
                  { "reference_center",
                    decision.hasReferenceCenter ? QJsonValue( number( decision.referenceCenter ) ) : QJsonValue() },
                  { "drop_channels", stringArray( decision.dropChannels ) },
                  { "drop_comment", decision.dropComment },
                  { "comment", comment } };
   return sha256( QJsonDocument( o ).toJson( QJsonDocument::Compact ) );
}

US_GmpAutoflowResult US_GmpAutoflowStore::importPrepare( int                         autoflowID,
                                                         const US_GmpAutoflowActor&  actor,
                                                         const US_GmpImportDecision& decision,
                                                         const US_GmpScanView&       view )
{
   QString                        error;
   const std::unique_ptr<IUS_DB2> db = connect( error );
   if ( !db )
   {
      return failed( "Could not connect: " + error );
   }
   US_GmpEditCalc::Person person;
   if ( !readActor( *db, actor, autoflowID, person, error ) )
   {
      return refused( "unauthorized", error );
   }
   ImportRun work;
   R         result;
   if ( !work.build( *db, autoflowID, decision, QDir( workDir ).filePath( "prepare" ), result ) )
   {
      return result;
   }
   QJsonObject data = work.preview( view );
   data.insert( "autoflow_id", autoflowID );
   return R::make( O::Completed, "", "", data );
}

US_GmpAutoflowResult US_GmpAutoflowStore::analysisStatus( int autoflowID, const US_GmpAutoflowActor& actor )
{
   QString                        error;
   const std::unique_ptr<IUS_DB2> db = connect( error );
   if ( !db )
   {
      return failed( "Could not connect: " + error );
   }
   US_GmpEditCalc::Person person;
   if ( !readActor( *db, actor, autoflowID, person, error ) )
   {
      return refused( "unauthorized", error );
   }
   US_GmpAnalysisProgress::Snapshot snapshot;
   if ( !US_GmpAnalysisProgress::read( *db, autoflowID, snapshot, error ) )
   {
      return failed( error );
   }
   return R::make( O::Completed, "", "", US_GmpAnalysisProgress::evaluate( snapshot ) );
}

US_GmpAutoflowResult US_GmpAutoflowStore::analysisFit( const QUuid&               operationID,
                                                       int                        autoflowID,
                                                       const US_GmpAutoflowActor& actor,
                                                       int                        requestID )
{
   return US_GmpFitmenStore( connect, client, lockWaitSeconds ).applyAutomatic( operationID, autoflowID, requestID, actor );
}

QString US_GmpAutoflowStore::cancelAction( const QString& firstName, const QString& lastName, const QString& reason )
{
   const auto plain = []( QString text ) { return text.simplified().replace( ";", "," ); };
   return "CANCELED, by " + plain( firstName ) + ", " + plain( lastName ) + "; COMMENT, " + plain( reason );
}

QByteArray US_GmpAutoflowStore::cancelSha256( int                        autoflowID,
                                              const US_GmpAutoflowActor& actor,
                                              int                        requestID,
                                              const QString&             comment )
{
   const QJsonObject o{ { "kind", cancelKind },
                        { "actor", actor.personID },
                        { "autoflow", autoflowID },
                        { "request", requestID },
                        { "comment", comment } };
   return sha256( QJsonDocument( o ).toJson( QJsonDocument::Compact ) );
}

US_GmpAutoflowResult US_GmpAutoflowStore::analysisCancel( const QUuid&               operationID,
                                                          int                        autoflowID,
                                                          const US_GmpAutoflowActor& actor,
                                                          int                        requestID,
                                                          const QString&             comment )
{
   if ( operationID.isNull() || autoflowID <= 0 || requestID <= 0 || actor.personID <= 0 || actor.personGUID.isEmpty() ||
        comment.trimmed().isEmpty() )
   {
      return R::make( O::Invalid, "invalid", "operation_id, autoflow_id, actor, request_id and comment are required" );
   }
   const QByteArray sha = cancelSha256( autoflowID, actor, requestID, comment );
   return US_DbUnitOfWork::rerun( [&] { return cancelOnce( operationID, autoflowID, actor, requestID, comment, sha ); },
                                  []( const R& r ) { return r.outcome == O::Busy && r.reason == "busy"; } );
}

US_GmpAutoflowResult US_GmpAutoflowStore::cancelOnce( const QUuid&               operationID,
                                                      int                        autoflowID,
                                                      const US_GmpAutoflowActor& actor,
                                                      int                        requestID,
                                                      const QString&             comment,
                                                      const QByteArray&          sha )
{
   using namespace US_GmpFitmenSql;
   QString                        error;
   const std::unique_ptr<IUS_DB2> db = connect( error );
   if ( !db )
   {
      return failed( "Could not connect: " + error );
   }
   IUS_DB2& d = *db;
   if ( !run( d, QString( "SET SESSION innodb_lock_wait_timeout = %1" ).arg( lockWaitSeconds ), error ) )
   {
      return failed( error );
   }
   R stored;
   if ( receipt( d, operationID, sha, cancelKind, stored ) )
   {
      return stored;
   }

   US_DbUnitOfWork::Operation op;
   op.id              = operationID;
   op.kind            = cancelKind;
   op.roots           = QString( "[{\"aggregate\":\"gmpAnalysis\",\"id\":%1}]" ).arg( autoflowID );
   op.actingPersonID  = actor.personID;
   op.requestSha256   = sha;
   op.client          = client;
   op.lockWaitSeconds = lockWaitSeconds;
   op.procedures = QSet<QString>{ "update_autoflow_analysis_record_at_deletion", "update_autoflowStatusAnalysisCancel_record" };

   R outcome;
   {
      US_DbUnitOfWork w( d, op );
      if ( !w.begin() )
      {
         return fromUnit( w );
      }
      // The request is locked for the write at once, so the daemon's own write waits instead of deadlocking
      QList<QStringList> runRow;
      QList<QStringList> request;
      QList<QStringList> person;
      if ( !w.lock( US_DbUnitOfWork::Lock::Run,
                    QString( "SELECT statusID FROM autoflow WHERE ID = %1 FOR UPDATE" ).arg( autoflowID ),
                    1,
                    runRow ) ||
           !w.lock( US_DbUnitOfWork::Lock::Analysis,
                    QString( "SELECT status FROM autoflowAnalysis WHERE requestID = %1 FOR UPDATE" ).arg( requestID ),
                    1,
                    request ) ||
           !w.lock( US_DbUnitOfWork::Lock::Person,
                    QString( "SELECT personID FROM people WHERE personID = %1 LOCK IN SHARE MODE" ).arg( actor.personID ),
                    1,
                    person ) )
      {
         return fromUnit( w );
      }
      US_GmpEditCalc::Person actorRow;
      if ( !readActor( w.connection(), actor, autoflowID, actorRow, error ) )
      {
         return refused( "unauthorized", error );
      }
      US_GmpAnalysisProgress::Snapshot snapshot;
      if ( !US_GmpAnalysisProgress::readLocked( w.connection(), autoflowID, snapshot, error ) )
      {
         return busy( w.connection() ) ? R::make( O::Busy, "busy", error ) : failed( error );
      }
      const QJsonObject progress = US_GmpAnalysisProgress::evaluate( snapshot );
      QJsonObject       triple;
      for ( const QJsonValue& v : progress.value( "triples" ).toArray() )
      {
         if ( v.toObject().value( "request_id" ).toInt() == requestID )
         {
            triple = v.toObject();
         }
      }
      const QString name   = triple.value( "triple" ).toString();
      const QString status = triple.value( "status" ).toString().toLower();
      const QString state  = triple.value( "state" ).toString();
      if ( snapshot.status != "ANALYSIS" )
      {
         outcome = R::make( O::Conflict, "not_at_analysis", "The run is at " + snapshot.status + ", not ANALYSIS" );
      }
      else if ( !progress.value( "supported" ).toBool() )
      {
         outcome = refused( "unsupported", progress.value( "unsupported_reason" ).toString() );
      }
      else if ( triple.isEmpty() || state == "other_run" || state == "missing" )
      {
         outcome = refused( "other_run", "The analysis request is not one of this run's" );
      }
      else if ( triple.value( "location" ).toString() != "live" || status == "failed" || status == "error" || status == "canceled" )
      {
         outcome = R::make( O::Conflict, "ended", "The analysis of " + name + " has already ended" );
      }
      else if ( triple.value( "stages" ).toObject().value( "submitted" ).toString().isEmpty() )
      {
         outcome = R::make( O::Busy, "not_started", "The analysis of " + name + " is about to start; try again shortly" );
      }
      else if ( status == "complete" || status == "done" )
      {
         // The daemon is about to record the stage that just finished
         outcome = R::make( O::Busy, "stage_ending", "A stage of " + name + " has just finished; try again shortly" );
      }
      else if ( snapshot.fitmen.value( requestID ) == "STARTED" )
      {
         outcome = R::make( O::Busy, "claimed", "The fit meniscus of " + name + " is being processed in another session" );
      }
      else if ( runRow.isEmpty() || runRow[0][0].toInt() <= 0 )
      {
         return failed( "The run has no status record" );
      }
      else if ( !w.record() )
      {
         if ( w.failure() != US_DbUnitOfWork::Failure::Duplicate )
         {
            return fromUnit( w );
         }
         outcome = R::make( O::Busy, "busy", "The operation is being recorded" );
      }
      else
      {
         if ( !w.call( QStringList() << "update_autoflow_analysis_record_at_deletion"
                                     << "Job scheduled for deletion, analysis stage" << QString::number( requestID ) ) ||
              !w.call( QStringList() << "update_autoflowStatusAnalysisCancel_record" << runRow[0][0]
                                     << QString::number( autoflowID ) << name
                                     << cancelAction( actorRow.fname, actorRow.lname, comment ) ) )
         {
            return fromUnit( w );
         }
         QList<QStringList> back;
         if ( !w.read( QString( "SELECT status FROM autoflowAnalysis WHERE requestID = %1" ).arg( requestID ), 1, back ) ||
              back.isEmpty() || back[0][0] != "CANCELED" )
         {
            return failed( "The analysis request was not marked canceled" );
         }
         outcome = R::make( O::Completed,
                            "",
                            "The analysis of " + name + " was canceled",
                            QJsonObject{ { "autoflow_id", autoflowID },
                                         { "request_id", requestID },
                                         { "triple", name },
                                         { "stage", triple.value( "stages" ).toObject().value( "submitted" ) },
                                         { "status", "CANCELED" } } );
         if ( !w.setReceipt( outcome.toJson() ) || !w.commit() )
         {
            return fromUnit( w );
         }
         return outcome;
      }
   }
   if ( receipt( d, operationID, sha, cancelKind, stored ) )
   {
      return stored;
   }
   return outcome;
}

QByteArray US_GmpAutoflowStore::completeSha256( int                        autoflowID,
                                                const US_GmpAutoflowActor& actor,
                                                const QString&             analysisIDs,
                                                const QList<int>&          without,
                                                const QString&             comment )
{
   QJsonObject o{
      { "kind", completeKind }, { "actor", actor.personID }, { "autoflow", autoflowID }, { "analysis_ids", analysisIDs }
   };
   if ( !without.isEmpty() )
   {
      o.insert( "without", intArray( without ) );
      o.insert( "comment", comment );
   }
   return sha256( QJsonDocument( o ).toJson( QJsonDocument::Compact ) );
}

US_GmpAutoflowResult US_GmpAutoflowStore::analysisComplete( const QUuid&               operationID,
                                                            int                        autoflowID,
                                                            const US_GmpAutoflowActor& actor,
                                                            const QString&             analysisIDs,
                                                            const QList<int>&          without,
                                                            const QString&             comment )
{
   QList<int> ids;
   QString    error;
   if ( operationID.isNull() || autoflowID <= 0 || actor.personID <= 0 || actor.personGUID.isEmpty() ||
        !US_GmpAnalysisProgress::requestIDs( analysisIDs, ids, error ) )
   {
      return R::make( O::Invalid, "invalid", "operation_id, autoflow_id, actor and analysis_ids are required" );
   }
   if ( !without.isEmpty() && comment.trimmed().isEmpty() )
   {
      return R::make(
         O::Invalid, "invalid", "A reason is required to go on without a triple", QJsonObject{ { "field", "comment" } } );
   }
   const QByteArray sha = completeSha256( autoflowID, actor, analysisIDs, without, comment );
   return US_DbUnitOfWork::rerun( [&]
                                  { return completeOnce( operationID, autoflowID, actor, analysisIDs, without, comment, sha ); },
                                  []( const R& r ) { return r.outcome == O::Busy && r.reason == "busy"; } );
}

US_GmpAutoflowResult US_GmpAutoflowStore::completeOnce( const QUuid&               operationID,
                                                        int                        autoflowID,
                                                        const US_GmpAutoflowActor& actor,
                                                        const QString&             analysisIDs,
                                                        const QList<int>&          without,
                                                        const QString&             comment,
                                                        const QByteArray&          sha )
{
   using namespace US_GmpFitmenSql;
   QString                        error;
   const std::unique_ptr<IUS_DB2> db = connect( error );
   if ( !db )
   {
      return failed( "Could not connect: " + error );
   }
   IUS_DB2& d = *db;
   if ( !run( d, QString( "SET SESSION innodb_lock_wait_timeout = %1" ).arg( lockWaitSeconds ), error ) )
   {
      return failed( error );
   }
   R stored;
   if ( receipt( d, operationID, sha, completeKind, stored ) )
   {
      return stored;
   }

   US_DbUnitOfWork::Operation op;
   op.id              = operationID;
   op.kind            = completeKind;
   op.roots           = QString( "[{\"aggregate\":\"gmpRun\",\"id\":%1}]" ).arg( autoflowID );
   op.actingPersonID  = actor.personID;
   op.requestSha256   = sha;
   op.client          = client;
   op.lockWaitSeconds = lockWaitSeconds;
   op.procedures      = QSet<QString>{ "update_autoflow_at_analysis", "update_autoflowStatusAnalysisCancel_record" };

   R outcome;
   {
      US_DbUnitOfWork w( d, op );
      if ( !w.begin() )
      {
         return fromUnit( w );
      }
      QList<QStringList> stage;
      QList<QStringList> person;
      if ( !w.lock( US_DbUnitOfWork::Lock::RunLock,
                    QString( "SELECT reporting FROM autoflowStages WHERE autoflowID = %1 FOR UPDATE" ).arg( autoflowID ),
                    1,
                    stage ) ||
           !w.lock( US_DbUnitOfWork::Lock::Person,
                    QString( "SELECT personID FROM people WHERE personID = %1 LOCK IN SHARE MODE" ).arg( actor.personID ),
                    1,
                    person ) )
      {
         return fromUnit( w );
      }
      US_GmpEditCalc::Person actorRow;
      if ( !readActor( w.connection(), actor, autoflowID, actorRow, error ) )
      {
         return refused( "unauthorized", error );
      }
      US_GmpAnalysisProgress::Snapshot snapshot;
      if ( !US_GmpAnalysisProgress::readLocked( w.connection(), autoflowID, snapshot, error ) )
      {
         return busy( w.connection() ) ? R::make( O::Busy, "busy", error ) : failed( error );
      }
      const QJsonObject progress = US_GmpAnalysisProgress::evaluate( snapshot );
      QStringList       leftOut;
      const QJsonObject blocked = US_GmpAnalysisProgress::blockerWithout( progress, without, leftOut );
      if ( snapshot.status != "ANALYSIS" )
      {
         outcome = R::make( O::Conflict, "not_at_analysis", "The run is at " + snapshot.status + ", not ANALYSIS" );
      }
      else if ( snapshot.analysisIDs.trimmed() != analysisIDs.trimmed() )
      {
         outcome = R::make( O::Conflict, "changed", "The run's analysis requests changed; read its status again" );
      }
      else if ( !blocked.isEmpty() )
      {
         outcome = R::make( O::NotEligible,
                            blocked.value( "reason" ).toString( "in_progress" ),
                            blocked.value( "message" ).toString( "The analysis is not complete" ),
                            QJsonObject{ { "progress", progress } } );
      }
      else if ( !stage.isEmpty() && !stage[0][0].isEmpty() && stage[0][0] != "unknown" )
      {
         outcome = R::make( O::Busy, "in_use", "The run's report is being generated" );
      }
      else if ( !w.record() )
      {
         if ( w.failure() != US_DbUnitOfWork::Failure::Duplicate )
         {
            return fromUnit( w );
         }
         outcome = R::make( O::Busy, "busy", "The operation is being recorded" );
      }
      else
      {
         if ( !leftOut.isEmpty() )
         {
            QList<QStringList> statusRow;
            if ( !w.read( QString( "SELECT statusID FROM autoflow WHERE ID = %1" ).arg( autoflowID ), 1, statusRow ) ||
                 statusRow.isEmpty() || statusRow[0][0].toInt() <= 0 )
            {
               return failed( "The run has no status record" );
            }
            if ( !w.call( QStringList() << "update_autoflowStatusAnalysisCancel_record" << statusRow[0][0]
                                        << QString::number( autoflowID ) << leftOut.join( "," ) + " (run continued without)"
                                        << cancelAction( actorRow.fname, actorRow.lname, comment ) ) )
            {
               return fromUnit( w );
            }
         }
         if ( !w.call( QStringList() << "update_autoflow_at_analysis" << QString::number( autoflowID ) ) )
         {
            return fromUnit( w );
         }
         QList<QStringList> back;
         if ( !w.read( QString( "SELECT status, analysisIDs FROM autoflow WHERE ID = %1" ).arg( autoflowID ), 2, back ) ||
              back.isEmpty() || back[0][0] != "REPORT" || back[0][1] != snapshot.analysisIDs )
         {
            return failed( "The run did not move to REPORT" );
         }
         outcome = R::make( O::Completed,
                            "",
                            "The analysis is complete and the run moved to REPORT",
                            QJsonObject{ { "autoflow_id", autoflowID },
                                         { "analysis_ids", analysisIDs },
                                         { "status", "REPORT" },
                                         { "without", stringArray( leftOut ) },
                                         { "triples", progress.value( "triples" ) } } );
         if ( !w.setReceipt( outcome.toJson() ) || !w.commit() )
         {
            return fromUnit( w );
         }
         return outcome;
      }
   }
   if ( receipt( d, operationID, sha, completeKind, stored ) )
   {
      return stored;
   }
   return outcome;
}

US_GmpAutoflowResult US_GmpAutoflowStore::importSave( const QUuid&                operationID,
                                                      int                         autoflowID,
                                                      const US_GmpAutoflowActor&  actor,
                                                      const QByteArray&           version,
                                                      const US_GmpImportDecision& decision,
                                                      const QString&              comment )
{
   if ( operationID.isNull() || autoflowID <= 0 || actor.personID <= 0 || actor.personGUID.isEmpty() || version.isEmpty() )
   {
      return R::make( O::Invalid, "invalid", "operation_id, autoflow_id, actor and version are required" );
   }
   if ( comment.trimmed().isEmpty() )
   {
      return R::make( O::Invalid, "invalid", "A comment is required", QJsonObject{ { "field", "comment" } } );
   }
   if ( !decision.dropChannels.isEmpty() && decision.dropComment.trimmed().isEmpty() )
   {
      return R::make( O::Invalid, "invalid", "A reason is required to drop channels", QJsonObject{ { "field", "drop_comment" } } );
   }
   const QByteArray sha = importSha256( autoflowID, actor, version, decision, comment );
   return US_DbUnitOfWork::rerun( [&] { return importOnce( operationID, autoflowID, actor, version, decision, comment, sha ); },
                                  []( const R& r ) { return r.outcome == O::Busy && r.reason == "busy"; } );
}

US_GmpAutoflowResult US_GmpAutoflowStore::importOnce( const QUuid&                operationID,
                                                      int                         autoflowID,
                                                      const US_GmpAutoflowActor&  actor,
                                                      const QByteArray&           version,
                                                      const US_GmpImportDecision& decision,
                                                      const QString&              comment,
                                                      const QByteArray&           sha )
{
   using namespace US_GmpFitmenSql;
   QString                        error;
   const std::unique_ptr<IUS_DB2> db = connect( error );
   if ( !db )
   {
      return failed( "Could not connect: " + error );
   }
   IUS_DB2& d = *db;
   if ( !run( d, QString( "SET SESSION innodb_lock_wait_timeout = %1" ).arg( lockWaitSeconds ), error ) )
   {
      return failed( error );
   }

   // A retry of a committed save gets its receipt before any check.
   R stored;
   if ( receipt( d, operationID, sha, importKind, stored ) )
   {
      return stored;
   }

   const QString opDir = QDir( workDir ).filePath( "import-" + operationID.toString( QUuid::WithoutBraces ) );
   QDir().mkpath( opDir );
   ImportRun run;
   R         result;
   if ( !run.build( d, autoflowID, decision, opDir, result ) )
   {
      // A run saved by this operation has moved on: its receipt answers.
      if ( receipt( d, operationID, sha, importKind, stored ) )
      {
         return stored;
      }
      if ( result.reason == "status" )
      {
         return R::make( O::Conflict, "already_saved", "The run's import was already saved; review the run again" );
      }
      return result;
   }
   if ( run.version != version )
   {
      return R::make( O::Conflict, "changed", "The run or its data changed after it was reviewed; review it again" );
   }
   const ImportWork&          first = run.passes[0];

   US_DbUnitOfWork::Operation op;
   op.id              = operationID;
   op.kind            = importKind;
   op.roots           = QString( "[{\"aggregate\":\"gmpRun\",\"id\":%1}]" ).arg( autoflowID );
   op.actingPersonID  = actor.personID;
   op.requestSha256   = sha;
   op.client          = client;
   op.lockWaitSeconds = lockWaitSeconds;
   op.procedures      = QSet<QString>{ "update_autoflow_at_lims_import_from" };

   R outcome;
   {
      US_DbUnitOfWork w( d, op );
      if ( !w.begin() )
      {
         return fromUnit( w );
      }
      QList<QStringList> stage;
      QList<QStringList> runRow;
      QList<QStringList> person;
      if ( !w.lock( US_DbUnitOfWork::Lock::RunLock,
                    QString( "SELECT import FROM autoflowStages WHERE autoflowID = %1 FOR UPDATE" ).arg( autoflowID ),
                    1,
                    stage ) ||
           !w.lock( US_DbUnitOfWork::Lock::Run,
                    QString( "SELECT status, dataPath, protName, invID, aprofileGUID, label FROM autoflow WHERE ID = %1 "
                             "FOR UPDATE" )
                       .arg( autoflowID ),
                    6,
                    runRow ) ||
           !w.lock( US_DbUnitOfWork::Lock::Person,
                    QString( "SELECT personID FROM people WHERE personID = %1 LOCK IN SHARE MODE" ).arg( actor.personID ),
                    1,
                    person ) )
      {
         return fromUnit( w );
      }
      US_GmpEditCalc::Person actorRow;
      if ( !readActor( w.connection(), actor, autoflowID, actorRow, error ) )
      {
         return refused( "unauthorized", error );
      }
      if ( runRow.isEmpty() || runRow[0][0] != "EDITING" )
      {
         outcome = R::make( O::Conflict, "already_saved", "The run's import was already saved; review the run again" );
      }
      else if ( runRow[0][1] != first.details.value( "dataPath" ) || runRow[0][2] != first.details.value( "protocolName" ) ||
                runRow[0][3].toInt() != first.exp.invID || runRow[0][4] != first.details.value( "aprofileguid" ) ||
                runRow[0][5] != first.details.value( "label" ) )
      {
         return R::make( O::Conflict, "changed", "The run changed after it was reviewed; review it again" );
      }
      else if ( !stage.isEmpty() && stage[0][0] == "STARTED" )
      {
         outcome = R::make( O::Busy, "in_use", "The import is being saved in another session" );
      }
      else if ( !w.record() )
      {
         if ( w.failure() != US_DbUnitOfWork::Failure::Duplicate )
         {
            return fromUnit( w );
         }
         outcome = R::make( O::Busy, "busy", "The operation is being recorded" );
      }
      else
      {
         IUS_DB2& c = w.connection();

         // The stage claim the desktop takes and keeps, so a desktop session holding the run cannot save it again
         if ( !w.exec( QString( "UPDATE autoflowStages SET import = 'STARTED' WHERE autoflowID = %1" ).arg( autoflowID ) ) )
         {
            return fromUnit( w );
         }

         QString aprofileXml;
         {
            QStringList q( "get_aprofile_info" );
            q << first.details.value( "aprofileguid" );
            c.query( q );
            while ( c.next() )
            {
               aprofileXml = c.value( 2 ).toString();
            }
         }
         US_RunImportSave::Scope scope( &c );
         if ( !scope.begin( error ) )
         {
            return failed( error );
         }
         int        statusID    = c.functionQuery( QStringList() << "get_autoflowStatus_id" << QString::number( autoflowID ) );
         int        intensityID = 0;
         QJsonArray passOut;
         for ( ImportWork& pw : run.passes )
         {
            const QString resDir = QDir( opDir ).filePath( "results/" + pw.runID ) + "/";
            QDir().mkpath( resDir );

            // The dropped triples' report items (saveUS3).
            const US_AutoflowRecords::Details reports = channelReports( aprofileXml, pw.runType, run.passes.size() > 1 );
            for ( auto ch = reports.constBegin(); ch != reports.constEnd(); ++ch )
            {
               for ( const QString& rID : ch.value().split( "," ) )
               {
                  QString     wavelength;
                  QStringList q( "get_report_info_by_id" );
                  q << rID;
                  c.query( q );
                  while ( c.lastErrno() == IUS_DB2::OK && c.next() )
                  {
                     wavelength = c.value( 5 ).toString();
                  }
                  for ( const US_Convert::TripleInfo& t : pw.allTrip )
                  {
                     const QString desc = QString( t.tripleDesc ).replace( " / ", "" );
                     if ( t.excluded && desc.contains( ch.key() ) && desc.contains( wavelength ) && !wavelength.isEmpty() )
                     {
                        c.query( QStringList() << "update_autoflow_report_at_import" << rID << "YES" );
                        if ( c.lastErrno() != IUS_DB2::OK )
                        {
                           return failed( "The report of a dropped triple was not updated: " + c.lastError() );
                        }
                     }
                  }
               }
            }

            // saveUS3DB
            int status = US_ConvertIO::checkDiskData_auto( pw.exp, pw.outTrip, &c );
            if ( status != IUS_DB2::OK && status != IUS_DB2::NO_RAWDATA )
            {
               return failed( QString( "The run's investigator, operator, rotor or data is not consistent (%1): %2" )
                                 .arg( status )
                                 .arg( c.lastError() ) );
            }
            QVector<US_Convert::Excludes> excludes( pw.allData.size() );
            if ( US_Convert::saveToDisk( pw.outData, pw.outTrip, excludes, pw.runType, pw.runID, resDir, false ) !=
                    US_Convert::OK ||
                 pw.exp.saveToDisk( pw.outTrip, pw.runType, pw.runID, resDir, pw.speedsteps ) != US_Convert::OK ||
                 ( pw.reference && pw.exp.saveRIDisk( pw.runID, resDir ) != US_Convert::OK ) )
            {
               return failed( "The run's files could not be written" );
            }
            const QString tmst = resDir + pw.runID + ".time_state.tmst";
            const QString from = pw.storedTmst();
            QFile::copy( from, tmst );
            QFile::copy( QString( from ).section( ".", 0, -2 ) + ".xml", resDir + pw.runID + ".time_state.xml" );
            if ( pw.exp.checkRunID_auto( pw.exp.invID, &c ) == IUS_DB2::OK )
            {
               return R::make( O::Conflict, "already_saved", "The run ID " + pw.runID + " is already stored" );
            }
            status = pw.exp.saveToDB_auto( false, &c, pw.speedsteps, pw.exp.invID );
            if ( status != IUS_DB2::OK )
            {
               return failed( QString( "The experiment could not be saved (%1): %2" ).arg( status ).arg( c.lastError() ) );
            }
            const QString written = US_ConvertIO::writeRawDataToDB( pw.exp, pw.outTrip, resDir, &c );
            if ( !written.isEmpty() )
            {
               return failed( "The raw data could not be saved: " + written );
            }
            const int timestateID = US_TimeState::dbCreate( &c, pw.exp.expID, tmst );
            if ( timestateID <= 0 || US_TimeState::dbUpload( &c, timestateID, tmst ) != IUS_DB2::OK )
            {
               return failed( "The time state could not be saved: " + c.lastError() );
            }

            // record_import_status
            QMap<QString, QString>     dropOps;
            QMap<QString, QStringList> dropItems;
            if ( !pw.dropped.isEmpty() )
            {
               dropOps["Selected Channel"]   = decision.dropComment;
               dropItems["Selected Channel"] = pw.dropped;
            }
            const QString statusJson = US_GmpImportCalc::importStatusJson(
               actorRow, pw.automaticReference, comment, dropOps, dropItems, pw.scanDifferences );
            const QString runTypeKey = pw.runType == "IP" ? "IP" : "RI";
            if ( statusID <= 0 )
            {
               statusID = c.functionQuery( QStringList() << "new_autoflowStatus" + runTypeKey + "_record"
                                                         << QString::number( autoflowID ) << statusJson );
            }
            else
            {
               c.query( QStringList() << "update_autoflowStatus" + runTypeKey + "_record" << QString::number( statusID )
                                      << QString::number( autoflowID ) << statusJson );
            }
            if ( statusID <= 0 || c.lastErrno() != IUS_DB2::OK )
            {
               return failed( "The import status record could not be saved: " + c.lastError() );
            }

            // update_autoflow_record_atLimsImport: the intensity of the intensity pass
            if ( !pw.intensityJson.isEmpty() )
            {
               intensityID = c.functionQuery( QStringList() << "new_autoflow_intensity_record" << QString::number( autoflowID )
                                                            << pw.intensityJson );
               if ( intensityID < 1 )
               {
                  return failed( "The intensity record could not be saved: " + c.lastError() );
               }
            }

            QList<QStringList> back;
            if ( !w.read( QString( "SELECT COUNT(*) FROM rawData WHERE experimentID = %1" ).arg( pw.exp.expID ), 1, back ) ||
                 back.isEmpty() || back[0][0].toInt() != pw.outTrip.size() )
            {
               return failed( "The raw data did not read back as written" );
            }

            QJsonArray kept;
            for ( const US_Convert::TripleInfo& t : pw.outTrip )
            {
               kept.append( QJsonObject{ { "triple", t.tripleDesc },
                                         { "raw_data_guid", US_Util::uuid_unparse( (unsigned char*) t.tripleGUID ) } } );
            }
            QJsonObject po{ { "run_id", pw.runID },
                            { "data_type", pw.runType },
                            { "experiment_id", pw.exp.expID },
                            { "experiment_guid", pw.exp.expGUID },
                            { "triples", kept },
                            { "dropped_channels", stringArray( pw.dropped ) },
                            { "timestate_id", timestateID } };
            if ( pw.reference )
            {
               po.insert( "reference",
                          QJsonObject{ { "automatic", pw.automaticReference },
                                       { "center", pw.referenceCenter },
                                       { "intensity", pw.intensityJson } } );
            }
            passOut.append( po );
         }

         const QString filename = run.filename();
         if ( !w.call( QStringList() << "update_autoflow_at_lims_import_from" << filename << QString::number( intensityID )
                                     << QString::number( statusID ) << QString::number( autoflowID ) << "EDITING" ) )
         {
            return fromUnit( w );
         }
         QList<QStringList> back;
         if ( !w.read( QString( "SELECT status, filename FROM autoflow WHERE ID = %1" ).arg( autoflowID ), 2, back ) ||
              back.isEmpty() || back[0][0] != "EDIT_DATA" || back[0][1] != filename )
         {
            return failed( "The run did not move to EDIT_DATA" );
         }

         QJsonObject data{
            { "autoflow_id", autoflowID }, { "filename", filename },  { "intensity_id", intensityID },
            { "status_id", statusID },     { "status", "EDIT_DATA" }, { "version", QString::fromLatin1( version ) }
         };
         if ( passOut.size() == 1 )
         {
            // A run of one optics keeps its fields at the top level, as before
            const QJsonObject po = passOut[0].toObject();
            for ( auto it = po.constBegin(); it != po.constEnd(); ++it )
            {
               if ( it.key() != "data_type" )
               {
                  data.insert( it.key(), it.value() );
               }
            }
         }
         else
         {
            data.insert( "passes", passOut );
         }
         outcome = R::make( O::Completed, "", "The import was saved", data );
         if ( !scope.commit( error ) || !w.setReceipt( outcome.toJson() ) || !w.commit() )
         {
            return fromUnit( w );
         }
         return outcome;
      }
   }
   if ( receipt( d, operationID, sha, importKind, stored ) )
   {
      return stored;
   }
   return outcome;
}

// ---------------------------------------------------------------------------
// Edit

namespace
{
//! One optics type's stored data and its automatic edits.
//! The fields of \a c a person gave.
QStringList changedFields( const US_GmpEditCalc::Change& c )
{
   QStringList f;
   if ( c.hasMeniscus )
   {
      f << "meniscus";
   }
   if ( c.hasRangeLeft )
   {
      f << "data_left";
   }
   if ( c.hasRangeRight )
   {
      f << "data_right";
   }
   if ( c.hasExcludes )
   {
      f << "excluded_scans";
   }
   return f;
}

//! The decisions as a version and an operation record hash them: only what was given.
QJsonObject changesJson( const US_GmpEditDecision& decision )
{
   QJsonObject o;
   for ( auto it = decision.changes.constBegin(); it != decision.changes.constEnd(); ++it )
   {
      const US_GmpEditCalc::Change& c = it.value();
      QJsonObject                   t{ { "reason", decision.reasons.value( it.key() ) } };
      if ( c.hasMeniscus )
      {
         t.insert( "meniscus", number( c.meniscus ) );
      }
      if ( c.hasRangeLeft )
      {
         t.insert( "data_left", number( c.rangeLeft ) );
      }
      if ( c.hasRangeRight )
      {
         t.insert( "data_right", number( c.rangeRight ) );
      }
      if ( c.hasExcludes )
      {
         t.insert( "excluded_scans", intArray( c.excludes ) );
      }
      o.insert( it.key(), t );
   }
   return o;
}

struct EditPass
{
      QString                           runID;
      QString                           dataType;
      QStringList                       files;
      QStringList                       rawGuids;
      QList<int>                        rawIDs;
      QVector<US_DataIO::RawData>       data;
      QStringList                       triples; //!< "2 / A / 280"
      QStringList                       names;   //!< "2.A.280"
      QList<US_GmpEditCalc::TripleEdit> edits;
      QList<QList<int>>                 excludes;
      QList<double>                     bottoms;
      QMap<QString, bool>               automatic;
      QMap<QString, QString>            reasons;
      QMap<int, QStringList>            changed; //!< the fields a person changed, by triple
};

//! An analysis request and the run ID of the optics it names.
struct EditRequest
{
      US_GmpEditCalc::Request request;
      QString                 runID;
};
} // namespace

//! What the edit computes from the run's stored data and its analysis profile.
struct US_GmpAutoflowStore::EditWork
{
      US_AutoflowRecords::Details details;
      US_GmpEditCalc::Profile     profile;
      QByteArray                  profileSha;
      QString                     filename; //!< the run's filename: one run ID, or "base-IP,base-RI"
      QList<EditPass>             passes;
      QList<EditRequest>          requests;
      QByteArray                  version;

      bool        build( IUS_DB2& db, int autoflowID, const US_GmpEditDecision& decision, const QString& dir, R& result );
      //! Reads one run ID's stored data and computes its edits.
      bool        buildPass( IUS_DB2&                  db,
                             const QString&            runID,
                             const US_GmpEditDecision& decision,
                             const QString&            dir,
                             EditPass&                 p,
                             QStringList&              rawShas,
                             R&                        result );
      QJsonObject preview( const US_GmpScanView& view = US_GmpScanView() ) const;
};

bool US_GmpAutoflowStore::EditWork::build( IUS_DB2&                  db,
                                           int                       autoflowID,
                                           const US_GmpEditDecision& decision,
                                           const QString&            dir,
                                           R&                        result )
{
   QString error;
   if ( !US_AutoflowRecords::readRecord( &db, autoflowID, US_AutoflowRecords::Gmp, details, error ) ||
        details.value( "status" ).isEmpty() )
   {
      result = refused( "no_run", "The run was not found" );
      return false;
   }
   if ( details.value( "status" ) != "EDIT_DATA" )
   {
      result = refused( "status", "The run is at " + details.value( "status" ) + ", not EDIT_DATA" );
      return false;
   }
   const QString kind = unsupported( details );
   if ( !kind.isEmpty() )
   {
      result = refused( "unsupported", kind );
      return false;
   }

   // load_auto: a combined run is edited one optics type at a time, in the order of its run IDs
   filename = details.value( "filename" );
   QStringList runIDs;
   if ( filename.contains( "," ) && filename.contains( "IP" ) && filename.contains( "RI" ) )
   {
      QMap<QString, int> ordered;
      for ( const QString& r : filename.split( "," ) )
      {
         ordered.insert( r, 1 );
      }
      runIDs = ordered.keys();
   }
   else if ( !filename.isEmpty() && !filename.contains( "," ) )
   {
      runIDs << filename;
   }
   if ( runIDs.isEmpty() )
   {
      result = refused( "unsupported", "The run has no imported data set the helper edits" );
      return false;
   }

   // read_aprofile_data_from_aprofile
   QString xml;
   {
      QStringList q( "get_aprofile_info" );
      q << details.value( "aprofileguid" );
      db.query( q );
      while ( db.next() )
      {
         xml = db.value( 2 ).toString();
      }
   }
   if ( xml.isEmpty() )
   {
      result = failed( "The run's analysis profile could not be read" );
      return false;
   }
   profileSha = sha256( xml.toUtf8() );
   QXmlStreamReader xmli( xml );
   US_GmpEditCalc::readProfile( xmli, profile );

   QStringList rawShas;
   for ( const QString& runID : runIDs )
   {
      EditPass p;
      if ( !buildPass( db, runID, decision, QDir( dir ).filePath( runID ), p, rawShas, result ) )
      {
         return false;
      }
      passes << p;
   }

   // A person's change names a triple of one of the passes.
   for ( auto it = decision.changes.constBegin(); it != decision.changes.constEnd(); ++it )
   {
      bool known = false;
      for ( const EditPass& p : passes )
      {
         known = known || p.names.contains( it.key() );
      }
      if ( !known )
      {
         result = R::make( O::Invalid, "invalid", "There is no triple " + it.key(), QJsonObject{ { "field", "triples" } } );
         return false;
      }
   }

   // write_auto: the requests of every pass's triples, interference ones named "2.A.Interference"
   QStringList allNames;
   for ( const EditPass& p : passes )
   {
      for ( const QString& n : p.names )
      {
         allNames << ( p.dataType == "IP" ? n.section( ".", 0, 1 ) + ".Interference" : n );
      }
   }
   const QString base = runIDs.size() > 1 ? runIDs[0].left( runIDs[0].lastIndexOf( '-' ) ) : QString();
   for ( const US_GmpEditCalc::Request& r :
         US_GmpEditCalc::analysisRequests( allNames, QString(), profile, details.value( "dataSource" ) ) )
   {
      requests << EditRequest{ r, runIDs.size() > 1 ? base + ( r.triple.contains( "Interference" ) ? "-IP" : "-RI" ) : runIDs[0] };
   }

   QJsonObject v{ { "autoflow_id", autoflowID },
                  { "status", details.value( "status" ) },
                  { "filename", filename },
                  { "aprofile", details.value( "aprofileguid" ) },
                  { "aprofile_sha256", QString::fromLatin1( profileSha ) },
                  { "investigator", details.value( "invID_passed" ) },
                  { "raw", stringArray( rawShas ) } };
   // The decisions reviewed with this proposal: a save must repeat them
   v.insert( "triples", changesJson( decision ) );
   version = sha256( QJsonDocument( v ).toJson( QJsonDocument::Compact ) );
   return true;
}

bool US_GmpAutoflowStore::EditWork::buildPass( IUS_DB2&                  db,
                                               const QString&            runID,
                                               const US_GmpEditDecision& decision,
                                               const QString&            dir,
                                               EditPass&                 p,
                                               QStringList&              rawShas,
                                               R&                        result )
{
   p.runID = runID;

   // scan_db_auto and load_db_auto
   QList<QStringList> raws;
   {
      QStringList q( "get_raw_desc_by_runID" );
      q << details.value( "invID_passed" ) << runID;
      db.query( q );
      while ( db.next() )
      {
         raws << QStringList{ db.value( 0 ).toString(), db.value( 2 ).toString(), db.value( 7 ).toString() };
      }
   }
   std::sort( raws.begin(), raws.end(), []( const QStringList& a, const QStringList& b ) { return a[1] < b[1]; } );
   if ( raws.isEmpty() )
   {
      result = refused( "no_data", "The run's imported data was not found: " + runID );
      return false;
   }
   QDir().mkpath( dir );
   for ( const QStringList& r : raws )
   {
      const QString      path = QDir( dir ).filePath( r[1] );
      US_DataIO::RawData rdata;
      if ( db.readBlobFromDB( path, "download_aucData", r[0].toInt() ) != IUS_DB2::OK ||
           US_DataIO::readRawData( path, rdata ) != US_DataIO::OK || rdata.scanData.isEmpty() )
      {
         result = failed( "The stored data could not be read: " + r[1] );
         return false;
      }
      p.rawIDs << r[0].toInt();
      p.files << r[1];
      p.rawGuids << r[2];
      p.data << rdata;
      p.triples << QString( r[1] ).section( ".", -4, -2 ).replace( ".", " / " );
      p.names << QString( r[1] ).section( ".", -4, -2 );
      rawShas << r[0] + " " + r[2] + " " + fileSha256( path );
   }
   p.dataType = QString::fromLatin1( p.data[0].type, 2 );
   if ( p.dataType != "RI" && p.dataType != "RA" && p.dataType != "IP" )
   {
      result = refused( "unsupported", "Data of type " + p.dataType + " is edited at the desktop" );
      return false;
   }
   QStringList celchns;
   for ( const QString& t : p.triples )
   {
      celchns << t.section( " / ", 0, 1 );
   }
   celchns.removeDuplicates();
   if ( celchns.size() != p.triples.size() )
   {
      result = refused( "unsupported", "Data with more than one wavelength per channel is edited at the desktop" );
      return false;
   }
   const bool         ip = ( p.dataType == "IP" );

   // process_optics_auto: the profile's range end and exclusions, then the automatic edit
   QList<double>      dataEnds;
   QList<QStringList> exclusions;
   QList<double>      volumes;
   const QString      source = details.value( "dataSource" );
   for ( const QString& t : p.triples )
   {
      const QString     key   = US_GmpEditCalc::channelKey( t, source );
      const QStringList parms = US_GmpEditCalc::channelEntry( profile.channelParms, key );
      volumes << parms.value( 0 ).toDouble();
      dataEnds << parms.value( 1 ).toDouble();
      exclusions << US_GmpEditCalc::scanExclusion( profile, key );
   }
   double plateau = 0.0;
   if ( !ip )
   {
      p.edits = US_GmpEditCalc::automaticEdits( p.data, p.triples, dataEnds, exclusions, false, plateau );
   }
   else
   {
      // read_centerpiece_names_from_protocol and read_centerpiece_params
      QString protocolXml;
      US_ProtocolUtil::read_record_auto(
         details.value( "protocolName" ), details.value( "invID_passed" ).toInt(), &protocolXml, nullptr, &db );
      if ( protocolXml.isEmpty() )
      {
         result = failed( "The run's protocol could not be read" );
         return false;
      }
      const QStringList               names = US_GmpEditCalc::centerpieceNames( protocolXml, p.triples );
      QList<US_GmpEditCalc::Geometry> geometries;
      for ( int trx = 0; trx < p.triples.size(); trx++ )
      {
         QString id;
         db.query( QStringList( "get_abstractCenterpiece_names" ) );
         while ( db.next() )
         {
            if ( id.isEmpty() && db.value( 1 ).toString() == names[trx] )
            {
               id = db.value( 0 ).toString();
            }
         }
         US_GmpEditCalc::Geometry g;
         if ( !id.isEmpty() )
         {
            db.query( QStringList() << "get_abstractCenterpiece_info" << id );
            if ( db.next() )
            {
               g = US_GmpEditCalc::channelGeometry( db.value( 3 ).toString(),
                                                    db.value( 6 ).toDouble(),
                                                    db.value( 7 ).toDouble(),
                                                    db.value( 8 ).toDouble(),
                                                    db.value( 4 ).toString(),
                                                    p.triples[trx].section( '/', 1, 1 ).trimmed() );
            }
         }
         if ( !g.usable() )
         {
            result = failed( "The centerpiece of " + p.triples[trx] + " gives no loading volume: " + names[trx] );
            return false;
         }
         g.volume = volumes[trx];
         geometries << g;
      }
      p.edits = US_GmpEditCalc::automaticInterferenceEdits( p.data, p.triples, dataEnds, exclusions, geometries, plateau );
   }

   // A person's changes replace the proposed values.
   for ( auto it = decision.changes.constBegin(); it != decision.changes.constEnd(); ++it )
   {
      const int trx = p.names.indexOf( it.key() );
      if ( trx < 0 )
      {
         continue;
      }
      if ( decision.reasons.value( it.key() ).trimmed().isEmpty() )
      {
         result = R::make( O::Invalid,
                           "invalid",
                           "A reason is required to change the edit of " + it.key(),
                           QJsonObject{ { "field", "reason" }, { "triple", it.key() } } );
         return false;
      }
      QString       field;
      const QString why = US_GmpEditCalc::applyChange( p.data[trx], it.value(), p.edits[trx], field );
      if ( !why.isEmpty() )
      {
         result =
            R::make( O::Invalid, "invalid", it.key() + ": " + why, QJsonObject{ { "field", field }, { "triple", it.key() } } );
         return false;
      }
   }
   for ( int trx = 0; trx < p.edits.size(); trx++ )
   {
      const QString why = US_GmpEditCalc::checkEdit( p.edits[trx] );
      if ( !why.isEmpty() )
      {
         result = R::make(
            O::Invalid, "invalid", p.names[trx] + ": " + why, QJsonObject{ { "field", "meniscus" }, { "triple", p.names[trx] } } );
         return false;
      }
      const QStringList&           x      = p.edits[trx].scanExclusion;
      const US_GmpEditCalc::Change change = decision.changes.value( p.names[trx] );
      if ( change.hasExcludes )
      {
         QList<int> scans = QSet<int>( change.excludes.begin(), change.excludes.end() ).values();
         std::sort( scans.begin(), scans.end() );
         p.excludes << scans;
      }
      else
      {
         p.excludes << US_GmpEditCalc::excludedScans(
            p.data[trx].scanCount(), x.value( 0 ).toInt(), x.value( 1 ).toInt(), x.value( 2 ).toInt() );
      }
      p.automatic[p.triples[trx]] = p.edits[trx].automatic;
      if ( !p.edits[trx].automatic )
      {
         const QString what        = US_GmpEditCalc::describeChange( change, p.edits[trx] );
         const QString reason      = decision.reasons.value( p.names[trx] );
         p.reasons[p.triples[trx]] = what.isEmpty() ? reason : what + "; " + reason;
         p.changed[trx]            = changedFields( change );
      }

      // write_triple_auto: the bottom from the stored run
      US_SimulationParameters simparams;
      simparams.initFromData( &db, p.data[trx], details.value( "invID_passed" ).toInt(), false, runID, p.dataType );
      if ( !simparams.centerpieceFound )
      {
         result = failed( "The centerpiece of " + p.triples[trx] + " could not be read" );
         return false;
      }
      p.bottoms << simparams.bottom;
   }
   return true;
}

QJsonObject US_GmpAutoflowStore::EditWork::preview( const US_GmpScanView& view ) const
{
   QJsonArray ps;
   for ( const EditPass& p : passes )
   {
      QJsonArray ts;
      for ( int trx = 0; trx < p.edits.size(); trx++ )
      {
         const US_GmpEditCalc::TripleEdit& e = p.edits[trx];
         QList<int>                        included;
         for ( int ss = 0; ss < p.data[trx].scanData.size(); ss++ )
         {
            if ( !p.excludes[trx].contains( ss ) )
            {
               included << ss;
            }
         }
         QJsonObject t{ { "triple", p.names[trx] },
                        { "file", p.files[trx] },
                        { "raw_data_id", p.rawIDs[trx] },
                        { "scans", int( p.data[trx].scanData.size() ) },
                        { "excluded_scans", intArray( p.excludes[trx] ) },
                        { "included_scans", intArray( included ) },
                        { "scan_exclusion", stringArray( e.scanExclusion ) },
                        { "meniscus", e.meniscus },
                        { "automatic_meniscus", !p.changed.value( trx ).contains( "meniscus" ) },
                        { "changed", stringArray( p.changed.value( trx ) ) },
                        { "data_left", e.rangeLeft },
                        { "data_right", e.rangeRight },
                        { "plateau", e.plateau },
                        { "baseline", e.baseline },
                        { "baseline_od", e.baselineOd },
                        { "bottom", p.bottoms[trx] },
                        { "od_limit", US_GmpEditCalc::kOdLimit },
                        { "scan_view", scanView( p.data[trx], p.excludes[trx], view ) } };
         if ( e.interference )
         {
            t.insert( "air_gap",
                      QJsonObject{ { "left", e.airGapLeft },
                                   { "right", e.airGapRight },
                                   { "tolerance", US_GmpEditCalc::kFringeTolerance } } );
         }
         ts.append( t );
      }
      ps.append( QJsonObject{ { "run_id", p.runID },
                              { "data_type", p.dataType },
                              { "units", QJsonObject{ { "radius", "cm" }, { "reading", p.dataType == "IP" ? "fringes" : "OD" } } },
                              { "triples", ts } } );
   }
   QJsonArray rq;
   for ( const EditRequest& r : requests )
   {
      rq.append( QJsonObject{ { "triple", r.request.triple },
                              { "run_id", r.runID },
                              { "to_process", QJsonDocument::fromJson( r.request.json.toUtf8() ).object().value( "to_process" ) },
                              { "stages", r.request.stages } } );
   }
   QJsonObject o{ { "filename", filename },
                  { "aprofile", details.value( "aprofileguid" ) },
                  { "requests", rq },
                  { "version", QString::fromLatin1( version ) } };
   // A single run's fields are at the top level; a combined run's are in its passes
   if ( passes.size() == 1 )
   {
      const QJsonObject p = ps[0].toObject();
      for ( auto it = p.constBegin(); it != p.constEnd(); ++it )
      {
         o.insert( it.key(), it.value() );
      }
   }
   else
   {
      o.insert( "passes", ps );
   }
   return o;
}

QByteArray US_GmpAutoflowStore::editSha256( int                        autoflowID,
                                            const US_GmpAutoflowActor& actor,
                                            const QByteArray&          version,
                                            const US_GmpEditDecision&  decision,
                                            const QString&             comment )
{
   QJsonObject o{ { "kind", editKind },
                  { "actor", actor.personID },
                  { "autoflow", autoflowID },
                  { "version", QString::fromLatin1( version ) },
                  { "triples", changesJson( decision ) },
                  { "comment", comment } };
   return sha256( QJsonDocument( o ).toJson( QJsonDocument::Compact ) );
}

US_GmpAutoflowResult US_GmpAutoflowStore::editPrepare( int                        autoflowID,
                                                       const US_GmpAutoflowActor& actor,
                                                       const US_GmpEditDecision&  decision,
                                                       const US_GmpScanView&      view )
{
   QString                        error;
   const std::unique_ptr<IUS_DB2> db = connect( error );
   if ( !db )
   {
      return failed( "Could not connect: " + error );
   }
   US_GmpEditCalc::Person person;
   if ( !readActor( *db, actor, autoflowID, person, error ) )
   {
      return refused( "unauthorized", error );
   }
   EditWork work;
   R        result;
   if ( !work.build( *db, autoflowID, decision, QDir( workDir ).filePath( "prepare" ), result ) )
   {
      return result;
   }
   QJsonObject data = work.preview( view );
   data.insert( "autoflow_id", autoflowID );
   return R::make( O::Completed, "", "", data );
}

US_GmpAutoflowResult US_GmpAutoflowStore::editSave( const QUuid&               operationID,
                                                    int                        autoflowID,
                                                    const US_GmpAutoflowActor& actor,
                                                    const QByteArray&          version,
                                                    const US_GmpEditDecision&  decision,
                                                    const QString&             comment )
{
   if ( operationID.isNull() || autoflowID <= 0 || actor.personID <= 0 || actor.personGUID.isEmpty() || version.isEmpty() )
   {
      return R::make( O::Invalid, "invalid", "operation_id, autoflow_id, actor and version are required" );
   }
   if ( comment.trimmed().isEmpty() )
   {
      return R::make( O::Invalid, "invalid", "A comment is required", QJsonObject{ { "field", "comment" } } );
   }
   const QByteArray sha = editSha256( autoflowID, actor, version, decision, comment );
   return US_DbUnitOfWork::rerun( [&] { return editOnce( operationID, autoflowID, actor, version, decision, comment, sha ); },
                                  []( const R& r ) { return r.outcome == O::Busy && r.reason == "busy"; } );
}

US_GmpAutoflowResult US_GmpAutoflowStore::editOnce( const QUuid&               operationID,
                                                    int                        autoflowID,
                                                    const US_GmpAutoflowActor& actor,
                                                    const QByteArray&          version,
                                                    const US_GmpEditDecision&  decision,
                                                    const QString&             comment,
                                                    const QByteArray&          sha )
{
   using namespace US_GmpFitmenSql;
   QString                        error;
   const std::unique_ptr<IUS_DB2> db = connect( error );
   if ( !db )
   {
      return failed( "Could not connect: " + error );
   }
   IUS_DB2& d = *db;
   if ( !run( d, QString( "SET SESSION innodb_lock_wait_timeout = %1" ).arg( lockWaitSeconds ), error ) )
   {
      return failed( error );
   }

   R stored;
   if ( receipt( d, operationID, sha, editKind, stored ) )
   {
      return stored;
   }

   const QString opDir = QDir( workDir ).filePath( "edit-" + operationID.toString( QUuid::WithoutBraces ) );
   EditWork      work;
   R             result;
   if ( !work.build( d, autoflowID, decision, opDir, result ) )
   {
      if ( receipt( d, operationID, sha, editKind, stored ) )
      {
         return stored;
      }
      if ( result.reason == "status" )
      {
         return R::make( O::Conflict, "already_saved", "The run's edits were already saved; review the run again" );
      }
      return result;
   }
   if ( work.version != version )
   {
      return R::make( O::Conflict, "changed", "The run, its data or its profile changed after it was reviewed; review it again" );
   }
   if ( work.requests.isEmpty() )
   {
      return refused( "no_analysis", "No triple is set for analysis; the run is finished at the desktop" );
   }

   US_DbUnitOfWork::Operation op;
   op.id              = operationID;
   op.kind            = editKind;
   op.roots           = QString( "[{\"aggregate\":\"gmpRun\",\"id\":%1}]" ).arg( autoflowID );
   op.actingPersonID  = actor.personID;
   op.requestSha256   = sha;
   op.client          = client;
   op.lockWaitSeconds = lockWaitSeconds;
   op.procedures      = QSet<QString>{ "update_autoflow_at_edit_data_from" };

   R outcome;
   {
      US_DbUnitOfWork w( d, op );
      if ( !w.begin() )
      {
         return fromUnit( w );
      }
      QList<QStringList> stage;
      QList<QStringList> runRow;
      QList<QStringList> person;
      if ( !w.lock( US_DbUnitOfWork::Lock::RunLock,
                    QString( "SELECT editing FROM autoflowStages WHERE autoflowID = %1 FOR UPDATE" ).arg( autoflowID ),
                    1,
                    stage ) ||
           !w.lock( US_DbUnitOfWork::Lock::Run,
                    QString( "SELECT status, filename, aprofileGUID, invID, statusID FROM autoflow WHERE ID = %1 FOR UPDATE" )
                       .arg( autoflowID ),
                    5,
                    runRow ) ||
           !w.lock( US_DbUnitOfWork::Lock::Person,
                    QString( "SELECT personID FROM people WHERE personID = %1 LOCK IN SHARE MODE" ).arg( actor.personID ),
                    1,
                    person ) )
      {
         return fromUnit( w );
      }
      US_GmpEditCalc::Person actorRow;
      if ( !readActor( w.connection(), actor, autoflowID, actorRow, error ) )
      {
         return refused( "unauthorized", error );
      }
      if ( runRow.isEmpty() || runRow[0][0] != "EDIT_DATA" )
      {
         outcome = R::make( O::Conflict, "already_saved", "The run's edits were already saved; review the run again" );
      }
      else if ( runRow[0][1] != work.filename || runRow[0][2] != work.details.value( "aprofileguid" ) ||
                runRow[0][3] != work.details.value( "invID_passed" ) )
      {
         return R::make( O::Conflict, "changed", "The run changed after it was reviewed; review it again" );
      }
      else if ( !stage.isEmpty() && stage[0][0] == "STARTED" )
      {
         outcome = R::make( O::Busy, "in_use", "The edits are being saved in another session" );
      }
      else if ( !w.record() )
      {
         if ( w.failure() != US_DbUnitOfWork::Failure::Duplicate )
         {
            return fromUnit( w );
         }
         outcome = R::make( O::Busy, "busy", "The operation is being recorded" );
      }
      else
      {
         IUS_DB2&      c     = w.connection();
         const QString stamp = QDateTime::currentDateTimeUtc().toString( "yyMMddhhmm" );
         if ( !w.exec( QString( "UPDATE autoflowStages SET editing = 'STARTED' WHERE autoflowID = %1" ).arg( autoflowID ) ) )
         {
            return fromUnit( w );
         }
         int statusID = runRow[0][4].toInt();
         if ( statusID <= 0 )
         {
            statusID = c.functionQuery( QStringList() << "get_autoflowStatus_id" << QString::number( autoflowID ) );
         }
         if ( statusID <= 0 )
         {
            return failed( "The run has no status record" );
         }
         QJsonArray  edits;
         QStringList editIDs;
         for ( const EditPass& p : work.passes )
         {
            for ( int trx = 0; trx < p.edits.size(); trx++ )
            {
               const US_GmpEditCalc::TripleEdit& e = p.edits[trx];
               US_GmpEditCalc::EditFile          f;
               f.expType                 = "Velocity";
               f.runID                   = p.runID;
               f.editGUID                = US_Util::new_guid();
               f.rawGUID                 = p.rawGuids[trx];
               f.triple                  = p.triples[trx];
               f.excludes                = p.excludes[trx];
               f.meniscus                = e.meniscus;
               f.bottom                  = p.bottoms[trx];
               f.rangeLeft               = e.rangeLeft;
               f.rangeRight              = e.rangeRight;
               f.plateau                 = e.plateau;
               f.baseline                = e.baseline;
               f.removeSpikes            = e.spikes;
               f.interference            = e.interference;
               f.airGapLeft              = e.airGapLeft;
               f.airGapRight             = e.airGapRight;
               const QString    label    = US_GmpEditCalc::editLabel( stamp, trx );
               const QString    filename = US_GmpEditCalc::editFileName( p.files[trx], label );
               const QByteArray xml      = US_GmpEditCalc::editXml( f );
               const QString    path     = QDir( opDir ).filePath( filename );
               QDir().mkpath( opDir );
               QFile out( path );
               if ( !out.open( QIODevice::WriteOnly ) || out.write( xml ) != xml.size() )
               {
                  return failed( "The edit file could not be written: " + filename );
               }
               out.close();
               int                            rawDataID = -1;
               int                            editID    = 0;
               US_ConvertIO::EditedDataRecord record;
               if ( US_ConvertIO::findRawDataId( &c, f.rawGUID, rawDataID, error ) != IUS_DB2::OK )
               {
                  return failed( error );
               }
               record.rawDataID = rawDataID;
               record.editGUID  = f.editGUID;
               record.label     = p.runID;
               record.filename  = filename;
               if ( US_ConvertIO::createEditedData( &c, record, editID, error ) != IUS_DB2::OK ||
                    US_ConvertIO::uploadEditedDataBlob( &c, editID, path, error ) != IUS_DB2::OK )
               {
                  return failed( error );
               }
               editIDs << QString::number( editID );

               // The data set report, in the run's report (save_report_auto)
               US_GmpEditCalc::DatasetReport dr;
               dr.runID                 = p.runID;
               dr.triple                = f.triple;
               dr.editLabel             = label;
               dr.description           = p.data[trx].description;
               dr.dataDirectory         = QDir( opDir ).absolutePath() + "/";
               dr.edit                  = e;
               const QString reportDir  = QDir( opDir ).filePath( "reports/" + p.runID );
               const QString reportPath = QDir( reportDir ).filePath( US_GmpEditCalc::datasetInfoFileName( filename ) );
               QDir().mkpath( reportDir );
               QFile            report( reportPath );
               const QByteArray html = US_GmpEditCalc::datasetInfoHtml( dr, p.data[trx], p.data ).toUtf8();
               if ( !report.open( QIODevice::WriteOnly ) || report.write( html ) != html.size() )
               {
                  return failed( "The data set report could not be written: " + reportPath );
               }
               report.close();
               US_Report runReport;
               runReport.runID = p.runID;
               if ( runReport.saveFileDocuments_auto( work.details.value( "invID_passed" ).toInt(),
                                                      reportDir,
                                                      QStringList( reportPath ),
                                                      &c,
                                                      editID,
                                                      dr.description ) != US_Report::REPORT_OK )
               {
                  return failed( "The data set report could not be saved: " + c.lastError() );
               }
               edits.append( QJsonObject{ { "triple", p.names[trx] },
                                          { "run_id", p.runID },
                                          { "edit_id", editID },
                                          { "edit_guid", f.editGUID },
                                          { "filename", filename },
                                          { "sha256", QString::fromLatin1( sha256( xml ) ) } } );
            }

            // record_edit_status, once per optics type
            const QString statusJson = US_GmpEditCalc::editStatusJson( actorRow, comment, p.automatic, p.reasons );
            c.query(
               QStringList() << ( p.dataType == "IP" ? "update_autoflowStatusEditIP_record" : "update_autoflowStatusEditRI_record" )
                             << QString::number( statusID ) << QString::number( autoflowID ) << statusJson );
            if ( c.lastErrno() != IUS_DB2::OK )
            {
               return failed( "The edit status record could not be saved: " + c.lastError() );
            }
         }

         // The analysis requests, in the profile's method order.
         QJsonArray  requests;
         QStringList analysisIDs;
         for ( const EditRequest& er : work.requests )
         {
            const US_GmpEditCalc::Request& r  = er.request;
            const int                      id = c.functionQuery(
               QStringList() << "new_autoflow_analysis_record" << r.triple << er.runID << work.details.value( "aprofileguid" )
                             << work.details.value( "invID_passed" ) << r.json << QString::number( autoflowID ) );
            if ( id <= 0 )
            {
               return failed( "An analysis request could not be created: " + c.lastError() );
            }
            if ( r.stages )
            {
               c.query( QStringList() << "new_autoflow_analysis_stages_record" << QString::number( id ) );
               if ( c.lastErrno() != IUS_DB2::OK )
               {
                  return failed( "An analysis stage record could not be created: " + c.lastError() );
               }
            }
            analysisIDs << QString::number( id );
            requests.append(
               QJsonObject{ { "request_id", id },
                            { "triple", r.triple },
                            { "run_id", er.runID },
                            { "to_process", QJsonDocument::fromJson( r.json.toUtf8() ).object().value( "to_process" ) },
                            { "stages", r.stages } } );
         }
         if ( !w.call( QStringList() << "update_autoflow_at_edit_data_from" << analysisIDs.join( "," )
                                     << QString::number( autoflowID ) << "EDIT_DATA" ) )
         {
            return fromUnit( w );
         }

         // Read back what was written.
         QList<QStringList> back;
         if ( !w.read( QString( "SELECT editedDataID, SHA2( data, 256 ) FROM editedData WHERE editedDataID IN (%1) "
                                "ORDER BY editedDataID" )
                          .arg( editIDs.join( "," ) ),
                       2,
                       back ) ||
              back.size() != editIDs.size() )
         {
            return failed( "The edits did not read back as written" );
         }
         for ( const QJsonValue& e : edits )
         {
            bool ok = false;
            for ( const QStringList& b : back )
            {
               ok = ok || ( b[0].toInt() == e["edit_id"].toInt() && b[1] == e["sha256"].toString() );
            }
            if ( !ok )
            {
               return failed( "An edit did not read back as written: " + e["filename"].toString() );
            }
         }
         if ( !w.read( QString( "SELECT COUNT(*) FROM reportDocument WHERE editedDataID IN (%1) AND "
                                "filename LIKE 'dsinfo.%'" )
                          .arg( editIDs.join( "," ) ),
                       1,
                       back ) ||
              back.isEmpty() || back[0][0].toInt() != editIDs.size() )
         {
            return failed( "The data set reports did not read back as written" );
         }
         if ( !w.read( QString( "SELECT COUNT(*) FROM autoflowAnalysis WHERE requestID IN (%1) AND autoflowID = %2" )
                          .arg( analysisIDs.join( "," ) )
                          .arg( autoflowID ),
                       1,
                       back ) ||
              back.isEmpty() || back[0][0].toInt() != analysisIDs.size() )
         {
            return failed( "The analysis requests did not read back as written" );
         }
         if ( !w.read( QString( "SELECT status, analysisIDs FROM autoflow WHERE ID = %1" ).arg( autoflowID ), 2, back ) ||
              back.isEmpty() || back[0][0] != "ANALYSIS" || back[0][1] != analysisIDs.join( "," ) )
         {
            return failed( "The run did not move to ANALYSIS" );
         }

         outcome = R::make( O::Completed,
                            "",
                            "The edits were saved and the analyses requested",
                            QJsonObject{ { "autoflow_id", autoflowID },
                                         { "filename", work.filename },
                                         { "edits", edits },
                                         { "requests", requests },
                                         { "analysis_ids", analysisIDs.join( "," ) },
                                         { "status_id", statusID },
                                         { "status", "ANALYSIS" },
                                         { "version", QString::fromLatin1( version ) } } );
         if ( !w.setReceipt( outcome.toJson() ) || !w.commit() )
         {
            return fromUnit( w );
         }
         return outcome;
      }
   }
   if ( receipt( d, operationID, sha, editKind, stored ) )
   {
      return stored;
   }
   return outcome;
}
