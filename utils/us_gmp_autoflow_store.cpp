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
#include "us_gmp_edit_calc.h"
#include "us_gmp_fitmen_sql.h"
#include "us_gmp_import_calc.h"
#include "us_optima_artifact.h"
#include "us_project.h"
#include "us_protocol_util.h"
#include "us_rotor.h"
#include "us_run_import_save.h"
#include "us_settings.h"
#include "us_simparms.h"
#include "us_solution.h"
#include "us_time_state.h"
#include "us_util.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using O = US_GmpFitmenOutcome;
using R = US_GmpFitmenResult;

const char* US_GmpAutoflowStore::importKind = "gmp.import";
const char* US_GmpAutoflowStore::editKind   = "gmp.edit";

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
      return QByteArray();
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
      case US_DbUnitOfWork::Failure::Busy: return R::make( O::Busy, "busy", "The run is busy; try again" );
      case US_DbUnitOfWork::Failure::Unknown:
         return R::make( O::OutcomeUnknown, "outcome_unknown", "Whether the save committed is unknown; retry to find out" );
      case US_DbUnitOfWork::Failure::NotPermitted:
         return R::make( O::NotEligible, "not_permitted", "Nothing was saved: " + w.error() );
      default: return failed( "Nothing was saved: " + w.error() );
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
               3, found, error ) )
   {
      result = busy( db ) ? R::make( O::Busy, "busy", error ) : failed( error );
      return true;
   }
   if ( found.isEmpty() )
      return false;
   if ( text( found[ 0 ][ 2 ] ) != kind || text( found[ 0 ][ 0 ] ).toLatin1() != sha )
   {
      result = R::make( O::Conflict, "request_mismatch", "This operation ID was used for a different request" );
      return true;
   }
   if ( !R::fromJson( text( found[ 0 ][ 1 ] ).toUtf8(), result ) )
      result = failed( "The operation record's receipt cannot be read" );
   return true;
}

//! The actor's people row, when the actor may work on the run.
bool readActor( IUS_DB2& db, const US_GmpAutoflowActor& actor, int autoflowID, US_GmpEditCalc::Person& person,
                QString& error )
{
   using namespace US_GmpFitmenSql;
   QList<QVariantList> r;
   if ( !rows( db,
               QString( "SELECT personGUID, activated, account_enabled, userlevel, fname, lname, email, "
                        "us3_run_authority( personID, %1 ) FROM people WHERE personID = %2" )
                  .arg( autoflowID )
                  .arg( actor.personID ),
               8, r, error ) )
      return false;
   if ( r.isEmpty() || text( r[ 0 ][ 0 ] ) != actor.personGUID || r[ 0 ][ 1 ].toInt() == 0 || r[ 0 ][ 2 ].toInt() == 0 ||
        text( r[ 0 ][ 7 ] ).isEmpty() )
   {
      error = "Only an active owner or operator of the run, or an administrator, may do this";
      return false;
   }
   person = US_GmpEditCalc::Person{ actor.personID, text( r[ 0 ][ 4 ] ), text( r[ 0 ][ 5 ] ), text( r[ 0 ][ 6 ] ),
                                    r[ 0 ][ 3 ].toInt() };
   return true;
}

//! The run kinds the helper supports; a reason when the run is another kind.
QString unsupported( const US_AutoflowRecords::Details& d )
{
   if ( d.value( "gmpRun" ) != "YES" )
      return "The run is not a GMP run";
   if ( d.value( "devRecord" ) != "NO" )
      return "Protocol development runs are not supported";
   if ( d.value( "expType" ) != "VELOCITY" )
      return "Only velocity runs are supported";
   if ( d.value( "dataSource" ) != "INSTRUMENT" )
      return "Only instrument data is supported";
   const QString cells = d.value( "CellChNumber" );
   if ( cells.contains( "IP" ) && cells.contains( "RI" ) )
      return "Runs with both interference and absorbance data are not supported";
   if ( !d.value( "opticsFailedType" ).isEmpty() )
      return "Runs with failed optics are not supported";
   return QString();
}

QJsonArray stringArray( const QStringList& list )
{
   QJsonArray a;
   for ( const QString& s : list )
      a.append( s );
   return a;
}

QJsonArray intArray( const QList<int>& list )
{
   QJsonArray a;
   for ( int v : list )
      a.append( v );
   return a;
}
} // namespace

// ---------------------------------------------------------------------------
// Import

//! What the import computes from the run, its artifact and its protocol.
struct US_GmpAutoflowStore::ImportWork
{
   US_AutoflowRecords::Details      details;
   QString                          dataDir;
   QStringList                      files;
   QVector<US_DataIO::RawData>      allData;
   QList<US_Convert::TripleInfo>    allTrip;
   QStringList                      triples;
   QString                          runType;
   QString                          runID;
   US_GmpImportCalc::ProtocolInfo   protocol;
   QByteArray                       protocolSha;
   US_Experiment                    exp;
   QVector<SP_SPEEDPROFILE>         speedsteps;
   QString                          tmstInput;
   QString                          tmstComputed;
   QStringList                      scanDifferences;
   QVector<double>                  profile;
   bool                             reference = false;
   double                           referenceCenter = US_GmpImportCalc::kReferenceCenter;
   bool                             automaticReference = true;
   QString                          intensityJson;
   QVector<US_DataIO::RawData*>     outData;
   QList<US_Convert::TripleInfo>    outTrip;
   QStringList                      dropped;
   QByteArray                       version;

   //! Reads and computes everything up to the save; a refusal or failure in \a result.
   bool build( IUS_DB2& db, int autoflowID, const US_GmpImportDecision& decision, const QString& workDir, R& result );
   QJsonObject preview() const;
};

bool US_GmpAutoflowStore::ImportWork::build( IUS_DB2& db, int autoflowID, const US_GmpImportDecision& decision,
                                             const QString& workDir, R& result )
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
   US_OptimaArtifact::DbSource     source( &db );
   const US_OptimaArtifact::Result fetched =
      US_OptimaArtifact::fetch( dataPath, autoflowID, source, QDir( workDir ).filePath( "imports" ) );
   if ( !fetched.ok )
   {
      result = refused( "artifact", "The Optima artifact could not be verified: " + fetched.error );
      return false;
   }
   dataDir = fetched.directory;
   if ( !dataDir.endsWith( "/" ) )
      dataDir += "/";

   // importAUC
   files = QDir( dataDir ).entryList( QStringList( "*.auc" ), QDir::Files | QDir::Readable, QDir::Name );
   if ( files.isEmpty() )
   {
      result = refused( "artifact", "The artifact holds no .auc data" );
      return false;
   }
   QStringList fileShas;
   for ( int trx = 0; trx < files.size(); trx++ )
   {
      US_DataIO::RawData rdata;
      if ( US_DataIO::readRawData( dataDir + files[ trx ], rdata ) != US_DataIO::OK || rdata.scanData.isEmpty() )
      {
         result = refused( "artifact", "The data file cannot be read: " + files[ trx ] );
         return false;
      }
      US_Util::uuid_parse( US_Util::new_guid(), (unsigned char*)&rdata.rawGUID );
      allData << rdata;
      fileShas << files[ trx ] + " " + fileSha256( dataDir + files[ trx ] );
   }
   runType = QString( files[ 0 ] ).section( ".", -5, -5 );
   runID   = QString( files[ 0 ] ).section( ".", 0, -6 );
   if ( runType != "RI" && runType != "IP" )
   {
      result = refused( "unsupported", "Only intensity and interference data are supported, not " + runType );
      return false;
   }

   // init_output_data
   QStringList channels;
   for ( int trx = 0; trx < allData.size(); trx++ )
   {
      const QString triple = US_GmpImportCalc::tripleName( allData[ trx ] );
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
      t.description = allData[ trx ].description;
      t.channelID   = chanID;
      t.excluded    = false;
      allTrip << t;
      triples << triple;
   }
   if ( channels.size() != triples.size() && triples.size() / channels.size() >= 4 )
   {
      result = refused( "unsupported", "Multi-wavelength data is imported at the desktop" );
      return false;
   }

   // prepareTimeState: on a new import the importer has not yet found an input time state, so the speed steps
   // and a time state come from the scans; the input time state found afterwards is the one stored.
   tmstComputed = QDir( workDir ).filePath( "computed-" + runID + ".time_state.tmst" );
   US_SimulationParameters simparams;
   US_TimeState            timeState;
   US_GmpImportCalc::computedTimeState( allData, simparams, speedsteps, tmstComputed );
   timeState.open_read_data( tmstComputed, true );
   if ( !US_AstfemMath::check_acceleration( speedsteps, allData[ 0 ].scanData, &timeState ).isEmpty() )
   {
      result = refused( "needs_desktop", "The acceleration profile needs a decision at the desktop" );
      return false;
   }
   timeState.close_read_data();
   const QStringList tmsfs = QDir( dataDir ).entryList( QStringList( "*.time_state.*" ), QDir::Files, QDir::Name );
   if ( tmsfs.count() == 2 && tmsfs[ 0 ].contains( ".tmst" ) && tmsfs[ 1 ].contains( ".xml" ) )
      tmstInput = dataDir + tmsfs[ 0 ];
   else if ( tmsfs.count() == 2 && tmsfs[ 0 ].contains( ".xml" ) && tmsfs[ 1 ].contains( ".tmst" ) )
      tmstInput = dataDir + tmsfs[ 1 ];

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
         d.scanData.remove( nsmin, ns - nsmin );
      else if ( ns != nsmax )
         scanDifferences << QString( "%1 / %2 / %3 : expected %4; collected %5" )
                               .arg( d.cell )
                               .arg( d.channel )
                               .arg( d.scanData.first().wavelength )
                               .arg( nsmax )
                               .arg( ns );
   }

   // getExpInfo_auto
   exp.expGUID = US_Util::new_guid();
   exp.runID   = runID;
   exp.invID   = details.value( "invID_passed" ).toInt();
   US_GmpImportCalc::runStatistics( allData, US_Settings::speedResolution(), exp.runTemp, exp.rpms );
   exp.opticalSystem = QByteArray( allData[ 0 ].type, 2 );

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
         exp.invGUID = db.value( 9 ).toString();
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
      if ( labs[ ii ].ID == protocol.ProtRotor.labID )
      {
         currentLab = ii;
         exp.labID  = labs[ ii ].ID;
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
      for ( const US_Rotor::Instrument& i : labs[ currentLab ].instruments )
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
      centerpieces << qMakePair( db.value( 0 ).toInt(), db.value( 1 ).toString() );
   const int holes = US_GmpImportCalc::holesPerCell( protocol, false );
   int       cpID  = 1;
   QString   cpName;
   for ( int i = 0; i < allTrip.size(); i++ )
   {
      const US_GmpImportCalc::TripleProtocol tp = US_GmpImportCalc::tripleProtocol( protocol, triples, i, holes );
      US_Solution                            solution;
      if ( solution.readFromDB( tp.solutionID, &db ) != IUS_DB2::OK )
      {
         result = failed( QString( "The protocol solution %1 could not be read" ).arg( tp.solutionID ) );
         return false;
      }
      for ( const auto& c : centerpieces )
      {
         if ( c.second == tp.centerpieceName )
         {
            cpID   = c.first;
            cpName = c.second;
         }
      }
      allTrip[ i ].solution        = solution;
      allTrip[ i ].centerpiece     = cpID;
      allTrip[ i ].centerpieceName = cpName;
      allData[ i ].description     = tp.comment;
   }
   exp.syncOK = true;

   // process_reference_auto, at the automatic centre unless the person moved it
   if ( runType == "RI" )
   {
      reference          = true;
      automaticReference = !decision.hasReferenceCenter;
      referenceCenter    = decision.hasReferenceCenter ? decision.referenceCenter : US_GmpImportCalc::kReferenceCenter;
      const double half  = US_GmpImportCalc::kReferenceHalfWidth;
      QVector<US_DataIO::RawData*> all;
      for ( US_DataIO::RawData& d : allData )
         all << &d;
      profile = US_GmpImportCalc::referenceProfile( allData[ 0 ], referenceCenter - half, referenceCenter + half, {} );
      US_GmpImportCalc::applyPseudoAbsorbance( all, profile );
      exp.RIProfile = profile;
      intensityJson = US_GmpImportCalc::intensityJson( profile );
   }

   // drop_cellchan, then build_output_data
   for ( const QString& c : decision.dropChannels )
   {
      const QString celchn = c.simplified();
      if ( !channels.contains( celchn ) )
      {
         result = R::make( O::Invalid, "invalid", "There is no channel " + c, QJsonObject{ { "field", "drop_channels" } } );
         return false;
      }
      dropped << celchn;
      for ( int trx = 0; trx < allTrip.size(); trx++ )
      {
         if ( triples[ trx ].section( " / ", 0, 1 ).simplified() == celchn )
            allTrip[ trx ].excluded = true;
      }
   }
   for ( int trx = 0; trx < allTrip.size(); trx++ )
   {
      if ( allTrip[ trx ].excluded )
         continue;
      outData << &allData[ trx ];
      outTrip << allTrip[ trx ];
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
                  { "files", stringArray( fileShas ) } };
   version = sha256( QJsonDocument( v ).toJson( QJsonDocument::Compact ) );
   return true;
}

QJsonObject US_GmpAutoflowStore::ImportWork::preview() const
{
   QJsonArray ts;
   for ( int trx = 0; trx < allTrip.size(); trx++ )
   {
      const US_DataIO::RawData& d = allData[ trx ];
      ts.append( QJsonObject{ { "triple", triples[ trx ] },
                              { "file", files[ trx ] },
                              { "scans", int( d.scanData.size() ) },
                              { "points", int( d.xvalues.size() ) },
                              { "radius_min", d.xvalues.first() },
                              { "radius_max", d.xvalues.last() },
                              { "solution", allTrip[ trx ].solution.solutionDesc },
                              { "solution_guid", allTrip[ trx ].solution.solutionGUID },
                              { "centerpiece", allTrip[ trx ].centerpieceName },
                              { "description", d.description },
                              { "kept", !allTrip[ trx ].excluded } } );
   }
   QJsonArray rpms;
   for ( double r : exp.rpms )
      rpms.append( r );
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
                  { "units", QJsonObject{ { "radius", "cm" }, { "temperature", "C" }, { "reading", runType == "RI" ? "intensity" : "fringes" } } },
                  { "version", QString::fromLatin1( version ) } };
   if ( reference )
   {
      double sum = 0.0;
      for ( double p : profile )
         sum += p;
      o.insert( "reference", QJsonObject{ { "automatic", automaticReference },
                                          { "center", referenceCenter },
                                          { "start", referenceCenter - US_GmpImportCalc::kReferenceHalfWidth },
                                          { "end", referenceCenter + US_GmpImportCalc::kReferenceHalfWidth },
                                          { "triple", triples.value( 0 ) },
                                          { "scans", profile.size() },
                                          { "mean_intensity", profile.isEmpty() ? 0.0 : sum / profile.size() } } );
   }
   return o;
}

US_GmpAutoflowStore::US_GmpAutoflowStore( Connect connect, const QString& client, const QString& workDir, int lockWaitSeconds )
   : connect( std::move( connect ) ), client( client ), workDir( workDir ), lockWaitSeconds( lockWaitSeconds )
{
}

QByteArray US_GmpAutoflowStore::importSha256( int autoflowID, const US_GmpAutoflowActor& actor, const QByteArray& version,
                                              const US_GmpImportDecision& decision, const QString& comment )
{
   QJsonObject o{ { "kind", importKind },
                  { "actor", actor.personID },
                  { "autoflow", autoflowID },
                  { "version", QString::fromLatin1( version ) },
                  { "reference_center", decision.hasReferenceCenter ? QJsonValue( number( decision.referenceCenter ) ) : QJsonValue() },
                  { "drop_channels", stringArray( decision.dropChannels ) },
                  { "drop_comment", decision.dropComment },
                  { "comment", comment } };
   return sha256( QJsonDocument( o ).toJson( QJsonDocument::Compact ) );
}

US_GmpAutoflowResult US_GmpAutoflowStore::importPrepare( int autoflowID, const US_GmpAutoflowActor& actor,
                                                        const US_GmpImportDecision& decision )
{
   QString                        error;
   const std::unique_ptr<IUS_DB2> db = connect( error );
   if ( !db )
      return failed( "Could not connect: " + error );
   US_GmpEditCalc::Person person;
   if ( !readActor( *db, actor, autoflowID, person, error ) )
      return refused( "unauthorized", error );
   ImportWork work;
   R          result;
   if ( !work.build( *db, autoflowID, decision, QDir( workDir ).filePath( "prepare" ), result ) )
      return result;
   QJsonObject data = work.preview();
   data.insert( "autoflow_id", autoflowID );
   return R::make( O::Completed, "", "", data );
}

US_GmpAutoflowResult US_GmpAutoflowStore::importSave( const QUuid& operationID, int autoflowID,
                                                     const US_GmpAutoflowActor& actor, const QByteArray& version,
                                                     const US_GmpImportDecision& decision, const QString& comment )
{
   if ( operationID.isNull() || autoflowID <= 0 || actor.personID <= 0 || actor.personGUID.isEmpty() || version.isEmpty() )
      return R::make( O::Invalid, "invalid", "operation_id, autoflow_id, actor and version are required" );
   if ( comment.trimmed().isEmpty() )
      return R::make( O::Invalid, "invalid", "A comment is required", QJsonObject{ { "field", "comment" } } );
   if ( !decision.dropChannels.isEmpty() && decision.dropComment.trimmed().isEmpty() )
      return R::make( O::Invalid, "invalid", "A reason is required to drop channels", QJsonObject{ { "field", "drop_comment" } } );
   const QByteArray sha = importSha256( autoflowID, actor, version, decision, comment );
   return US_DbUnitOfWork::rerun( [ & ] { return importOnce( operationID, autoflowID, actor, version, decision, comment, sha ); },
                                  []( const R& r ) { return r.outcome == O::Busy && r.reason == "busy"; } );
}

US_GmpAutoflowResult US_GmpAutoflowStore::importOnce( const QUuid& operationID, int autoflowID,
                                                     const US_GmpAutoflowActor& actor, const QByteArray& version,
                                                     const US_GmpImportDecision& decision, const QString& comment,
                                                     const QByteArray& sha )
{
   using namespace US_GmpFitmenSql;
   QString                        error;
   const std::unique_ptr<IUS_DB2> db = connect( error );
   if ( !db )
      return failed( "Could not connect: " + error );
   IUS_DB2& d = *db;
   if ( !run( d, QString( "SET SESSION innodb_lock_wait_timeout = %1" ).arg( lockWaitSeconds ), error ) )
      return failed( error );

   // A retry of a committed save gets its receipt before any check.
   R stored;
   if ( receipt( d, operationID, sha, importKind, stored ) )
      return stored;

   const QString opDir = QDir( workDir ).filePath( "import-" + operationID.toString( QUuid::WithoutBraces ) );
   QDir().mkpath( opDir );
   ImportWork work;
   R          result;
   if ( !work.build( d, autoflowID, decision, opDir, result ) )
   {
      // A run saved by this operation has moved on: its receipt answers.
      if ( receipt( d, operationID, sha, importKind, stored ) )
         return stored;
      if ( result.reason == "status" )
         return R::make( O::Conflict, "already_saved", "The run's import was already saved; review the run again" );
      return result;
   }
   if ( work.version != version )
      return R::make( O::Conflict, "changed", "The run or its data changed after it was reviewed; review it again" );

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
         return fromUnit( w );
      QList<QStringList> stage;
      QList<QStringList> runRow;
      QList<QStringList> person;
      if ( !w.lock( US_DbUnitOfWork::Lock::RunLock,
                    QString( "SELECT import FROM autoflowStages WHERE autoflowID = %1 FOR UPDATE" ).arg( autoflowID ), 1,
                    stage ) ||
           !w.lock( US_DbUnitOfWork::Lock::Run,
                    QString( "SELECT status, dataPath, protName, invID, aprofileGUID, label FROM autoflow WHERE ID = %1 "
                             "FOR UPDATE" )
                       .arg( autoflowID ),
                    6, runRow ) ||
           !w.lock( US_DbUnitOfWork::Lock::Person,
                    QString( "SELECT personID FROM people WHERE personID = %1 LOCK IN SHARE MODE" ).arg( actor.personID ), 1,
                    person ) )
         return fromUnit( w );
      US_GmpEditCalc::Person actorRow;
      if ( !readActor( w.connection(), actor, autoflowID, actorRow, error ) )
         return refused( "unauthorized", error );
      if ( runRow.isEmpty() || runRow[ 0 ][ 0 ] != "EDITING" )
         outcome = R::make( O::Conflict, "already_saved", "The run's import was already saved; review the run again" );
      else if ( runRow[ 0 ][ 1 ] != work.details.value( "dataPath" ) || runRow[ 0 ][ 2 ] != work.details.value( "protocolName" ) ||
                runRow[ 0 ][ 3 ].toInt() != work.exp.invID || runRow[ 0 ][ 4 ] != work.details.value( "aprofileguid" ) ||
                runRow[ 0 ][ 5 ] != work.details.value( "label" ) )
         return R::make( O::Conflict, "changed", "The run changed after it was reviewed; review it again" );
      else if ( !stage.isEmpty() && stage[ 0 ][ 0 ] == "STARTED" )
         outcome = R::make( O::Busy, "in_use", "The import is being saved in another session" );
      else if ( !w.record() )
      {
         if ( w.failure() != US_DbUnitOfWork::Failure::Duplicate )
            return fromUnit( w );
         outcome = R::make( O::Busy, "busy", "The operation is being recorded" );
      }
      else
      {
         IUS_DB2&      c        = w.connection();
         const QString resDir   = QDir( opDir ).filePath( "results/" + work.runID ) + "/";
         QDir().mkpath( resDir );

         // The stage claim the desktop takes and keeps, so a desktop session holding the run cannot save it again
         if ( !w.exec( QString( "UPDATE autoflowStages SET import = 'STARTED' WHERE autoflowID = %1" ).arg( autoflowID ) ) )
            return fromUnit( w );

         // The dropped triples' report items (saveUS3).
         US_AutoflowRecords::Details channelReports;
         {
            QStringList q( "get_aprofile_info" );
            q << work.details.value( "aprofileguid" );
            c.query( q );
            QString aprofileXml;
            while ( c.next() )
               aprofileXml = c.value( 2 ).toString();
            QXmlStreamReader xmli( aprofileXml );
            US_AutoflowRecords::readAProfileReports( xmli, channelReports );
         }
         for ( auto ch = channelReports.constBegin(); ch != channelReports.constEnd(); ++ch )
         {
            for ( const QString& rID : ch.value().split( "," ) )
            {
               QString     wavelength;
               QStringList q( "get_report_info_by_id" );
               q << rID;
               c.query( q );
               while ( c.lastErrno() == IUS_DB2::OK && c.next() )
                  wavelength = c.value( 5 ).toString();
               for ( const US_Convert::TripleInfo& t : work.allTrip )
               {
                  const QString desc = QString( t.tripleDesc ).replace( " / ", "" );
                  if ( t.excluded && desc.contains( ch.key() ) && desc.contains( wavelength ) && !wavelength.isEmpty() )
                  {
                     c.query( QStringList() << "update_autoflow_report_at_import" << rID << "YES" );
                     if ( c.lastErrno() != IUS_DB2::OK )
                        return failed( "The report of a dropped triple was not updated: " + c.lastError() );
                  }
               }
            }
         }

         // saveUS3DB
         int status = US_ConvertIO::checkDiskData_auto( work.exp, work.outTrip, &c );
         if ( status != IUS_DB2::OK && status != IUS_DB2::NO_RAWDATA )
            return failed( QString( "The run's investigator, operator, rotor or data is not consistent (%1): %2" )
                              .arg( status )
                              .arg( c.lastError() ) );
         QVector<US_Convert::Excludes> excludes( work.allData.size() );
         if ( US_Convert::saveToDisk( work.outData, work.outTrip, excludes, work.runType, work.runID, resDir, false ) !=
                 US_Convert::OK ||
              work.exp.saveToDisk( work.outTrip, work.runType, work.runID, resDir, work.speedsteps ) != US_Convert::OK ||
              ( work.reference && work.exp.saveRIDisk( work.runID, resDir ) != US_Convert::OK ) )
            return failed( "The run's files could not be written" );
         const QString tmst = resDir + work.runID + ".time_state.tmst";
         if ( !work.tmstInput.isEmpty() )
         {
            QFile::copy( work.tmstInput, tmst );
            QFile::copy( QString( work.tmstInput ).section( ".", 0, -2 ) + ".xml", resDir + work.runID + ".time_state.xml" );
         }
         else
         {
            QFile::copy( work.tmstComputed, tmst );
            QFile::copy( QString( work.tmstComputed ).section( ".", 0, -2 ) + ".xml", resDir + work.runID + ".time_state.xml" );
         }
         if ( work.exp.checkRunID_auto( work.exp.invID, &c ) == IUS_DB2::OK )
            return R::make( O::Conflict, "already_saved", "The run ID " + work.runID + " is already stored" );
         US_RunImportSave::Scope scope( &c );
         if ( !scope.begin( error ) )
            return failed( error );
         status = work.exp.saveToDB_auto( false, &c, work.speedsteps, work.exp.invID );
         if ( status != IUS_DB2::OK )
            return failed( QString( "The experiment could not be saved (%1): %2" ).arg( status ).arg( c.lastError() ) );
         const QString written = US_ConvertIO::writeRawDataToDB( work.exp, work.outTrip, resDir, &c );
         if ( !written.isEmpty() )
            return failed( "The raw data could not be saved: " + written );
         const int timestateID = US_TimeState::dbCreate( &c, work.exp.expID, tmst );
         if ( timestateID <= 0 || US_TimeState::dbUpload( &c, timestateID, tmst ) != IUS_DB2::OK )
            return failed( "The time state could not be saved: " + c.lastError() );

         // record_import_status
         QMap<QString, QString>     dropOps;
         QMap<QString, QStringList> dropItems;
         if ( !work.dropped.isEmpty() )
         {
            dropOps[ "Selected Channel" ]   = decision.dropComment;
            dropItems[ "Selected Channel" ] = work.dropped;
         }
         const QString statusJson = US_GmpImportCalc::importStatusJson( actorRow, work.automaticReference, comment, dropOps,
                                                                        dropItems, work.scanDifferences );
         const QString runTypeKey = work.runType == "IP" ? "IP" : "RI";
         int           statusID   = c.functionQuery( QStringList() << "get_autoflowStatus_id" << QString::number( autoflowID ) );
         if ( statusID <= 0 )
            statusID = c.functionQuery( QStringList() << "new_autoflowStatus" + runTypeKey + "_record"
                                                      << QString::number( autoflowID ) << statusJson );
         else
            c.query( QStringList() << "update_autoflowStatus" + runTypeKey + "_record" << QString::number( statusID )
                                   << QString::number( autoflowID ) << statusJson );
         if ( statusID <= 0 || c.lastErrno() != IUS_DB2::OK )
            return failed( "The import status record could not be saved: " + c.lastError() );

         // update_autoflow_record_atLimsImport
         int intensityID = 0;
         if ( !work.intensityJson.isEmpty() )
         {
            intensityID = c.functionQuery( QStringList() << "new_autoflow_intensity_record" << QString::number( autoflowID )
                                                         << work.intensityJson );
            if ( intensityID < 1 )
               return failed( "The intensity record could not be saved: " + c.lastError() );
         }
         if ( !w.call( QStringList() << "update_autoflow_at_lims_import_from" << work.runID << QString::number( intensityID )
                                     << QString::number( statusID ) << QString::number( autoflowID ) << "EDITING" ) )
            return fromUnit( w );

         // Read back what was written.
         QList<QStringList> back;
         if ( !w.read( QString( "SELECT COUNT(*) FROM rawData WHERE experimentID = %1" ).arg( work.exp.expID ), 1, back ) ||
              back.isEmpty() || back[ 0 ][ 0 ].toInt() != work.outTrip.size() )
            return failed( "The raw data did not read back as written" );
         if ( !w.read( QString( "SELECT status, filename FROM autoflow WHERE ID = %1" ).arg( autoflowID ), 2, back ) ||
              back.isEmpty() || back[ 0 ][ 0 ] != "EDIT_DATA" || back[ 0 ][ 1 ] != work.runID )
            return failed( "The run did not move to EDIT_DATA" );

         QJsonArray kept;
         for ( const US_Convert::TripleInfo& t : work.outTrip )
            kept.append( QJsonObject{ { "triple", t.tripleDesc },
                                      { "raw_data_guid", US_Util::uuid_unparse( (unsigned char*)t.tripleGUID ) } } );
         QJsonObject data{ { "autoflow_id", autoflowID },
                           { "run_id", work.runID },
                           { "experiment_id", work.exp.expID },
                           { "experiment_guid", work.exp.expGUID },
                           { "triples", kept },
                           { "dropped_channels", stringArray( work.dropped ) },
                           { "intensity_id", intensityID },
                           { "status_id", statusID },
                           { "timestate_id", timestateID },
                           { "status", "EDIT_DATA" },
                           { "version", QString::fromLatin1( version ) } };
         if ( work.reference )
            data.insert( "reference", QJsonObject{ { "automatic", work.automaticReference },
                                                   { "center", work.referenceCenter },
                                                   { "intensity", work.intensityJson } } );
         outcome = R::make( O::Completed, "", "The import was saved", data );
         if ( !scope.commit( error ) || !w.setReceipt( outcome.toJson() ) || !w.commit() )
            return fromUnit( w );
         return outcome;
      }
   }
   if ( receipt( d, operationID, sha, importKind, stored ) )
      return stored;
   return outcome;
}

// ---------------------------------------------------------------------------
// Edit

//! What the edit computes from the run's stored data and its analysis profile.
struct US_GmpAutoflowStore::EditWork
{
   US_AutoflowRecords::Details        details;
   US_GmpEditCalc::Profile            profile;
   QByteArray                         profileSha;
   QString                            runID;
   QString                            dataType;
   QStringList                        files;
   QStringList                        rawGuids;
   QList<int>                         rawIDs;
   QVector<US_DataIO::RawData>        data;
   QStringList                        triples; //!< "2 / A / 280"
   QStringList                        names;   //!< "2.A.280"
   QList<US_GmpEditCalc::TripleEdit>  edits;
   QList<QList<int>>                  excludes;
   QList<double>                      bottoms;
   QMap<QString, bool>                automatic;
   QMap<QString, QString>             reasons;
   QList<US_GmpEditCalc::Request>     requests;
   QByteArray                         version;

   bool build( IUS_DB2& db, int autoflowID, const US_GmpEditDecision& decision, const QString& dir, R& result );
   QJsonObject preview() const;
};

bool US_GmpAutoflowStore::EditWork::build( IUS_DB2& db, int autoflowID, const US_GmpEditDecision& decision,
                                           const QString& dir, R& result )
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
   runID = details.value( "filename" );
   if ( runID.isEmpty() || runID.contains( "," ) )
   {
      result = refused( "unsupported", "The run has no single imported data set" );
      return false;
   }

   // read_aprofile_data_from_aprofile
   QString xml;
   {
      QStringList q( "get_aprofile_info" );
      q << details.value( "aprofileguid" );
      db.query( q );
      while ( db.next() )
         xml = db.value( 2 ).toString();
   }
   if ( xml.isEmpty() )
   {
      result = failed( "The run's analysis profile could not be read" );
      return false;
   }
   profileSha = sha256( xml.toUtf8() );
   QXmlStreamReader xmli( xml );
   US_GmpEditCalc::readProfile( xmli, profile );

   // scan_db_auto and load_db_auto
   QList<QStringList> raws;
   {
      QStringList q( "get_raw_desc_by_runID" );
      q << details.value( "invID_passed" ) << runID;
      db.query( q );
      while ( db.next() )
         raws << QStringList{ db.value( 0 ).toString(), db.value( 2 ).toString(), db.value( 7 ).toString() };
   }
   std::sort( raws.begin(), raws.end(), []( const QStringList& a, const QStringList& b ) { return a[ 1 ] < b[ 1 ]; } );
   if ( raws.isEmpty() )
   {
      result = refused( "no_data", "The run's imported data was not found" );
      return false;
   }
   QDir().mkpath( dir );
   QStringList rawShas;
   for ( const QStringList& r : raws )
   {
      const QString path = QDir( dir ).filePath( r[ 1 ] );
      US_DataIO::RawData rdata;
      if ( db.readBlobFromDB( path, "download_aucData", r[ 0 ].toInt() ) != IUS_DB2::OK ||
           US_DataIO::readRawData( path, rdata ) != US_DataIO::OK || rdata.scanData.isEmpty() )
      {
         result = failed( "The stored data could not be read: " + r[ 1 ] );
         return false;
      }
      rawIDs << r[ 0 ].toInt();
      files << r[ 1 ];
      rawGuids << r[ 2 ];
      data << rdata;
      triples << QString( r[ 1 ] ).section( ".", -4, -2 ).replace( ".", " / " );
      names << QString( r[ 1 ] ).section( ".", -4, -2 );
      rawShas << r[ 0 ] + " " + r[ 2 ] + " " + fileSha256( path );
   }
   char chtype[ 3 ] = { 'R', 'A', '\0' };
   strncpy( chtype, data[ 0 ].type, 2 );
   dataType = QString( chtype ).left( 2 );
   if ( dataType != "RI" && dataType != "RA" && dataType != "IP" )
   {
      result = refused( "unsupported", "Data of type " + dataType + " is edited at the desktop" );
      return false;
   }
   if ( dataType == "IP" )
   {
      result = refused( "unsupported", "Interference data is edited at the desktop" );
      return false;
   }

   // process_optics_auto: the profile's range end and exclusions, then the automatic edit
   QList<double>      dataEnds;
   QList<QStringList> exclusions;
   const QString      source = details.value( "dataSource" );
   for ( const QString& t : triples )
   {
      const QString key = US_GmpEditCalc::channelKey( t, source );
      dataEnds << US_GmpEditCalc::channelEntry( profile.channelParms, key ).value( 1 ).toDouble();
      exclusions << US_GmpEditCalc::scanExclusion( profile, key );
   }
   double plateau = 0.0;
   edits          = US_GmpEditCalc::automaticEdits( data, triples, dataEnds, exclusions, false, plateau );

   // A person's meniscus replaces the automatic one, and moves the left end of the range.
   for ( auto it = decision.meniscus.constBegin(); it != decision.meniscus.constEnd(); ++it )
   {
      const int trx = names.indexOf( it.key() );
      if ( trx < 0 )
      {
         result = R::make( O::Invalid, "invalid", "There is no triple " + it.key(), QJsonObject{ { "field", "triples" } } );
         return false;
      }
      if ( decision.reasons.value( it.key() ).trimmed().isEmpty() )
      {
         result = R::make( O::Invalid, "invalid", "A reason is required to change the meniscus of " + it.key(),
                           QJsonObject{ { "field", "reason" }, { "triple", it.key() } } );
         return false;
      }
      US_GmpEditCalc::TripleEdit& e   = edits[ trx ];
      e.meniscus                      = it.value();
      e.rangeLeft                     = e.meniscus + US_GmpEditCalc::kRangeLeftOffset;
      const US_GmpEditCalc::Finish f  = US_GmpEditCalc::finish( data[ trx ], e.rangeLeft, e.rangeRight, e.plateau, false );
      e.baseline                      = f.baseline;
      e.baselineOd                    = f.baselineOd;
      e.automatic                     = false;
      US_GmpEditCalc::asStored( e );
   }
   for ( int trx = 0; trx < edits.size(); trx++ )
   {
      const QString why = US_GmpEditCalc::checkEdit( edits[ trx ] );
      if ( !why.isEmpty() )
      {
         result = R::make( O::Invalid, "invalid", names[ trx ] + ": " + why,
                           QJsonObject{ { "field", "meniscus" }, { "triple", names[ trx ] } } );
         return false;
      }
      const QStringList& x = edits[ trx ].scanExclusion;
      excludes << US_GmpEditCalc::excludedScans( data[ trx ].scanCount(), x.value( 0 ).toInt(), x.value( 1 ).toInt(),
                                                 x.value( 2 ).toInt() );
      automatic[ triples[ trx ] ] = edits[ trx ].automatic;
      if ( !edits[ trx ].automatic )
         reasons[ triples[ trx ] ] = decision.reasons.value( names[ trx ] );

      // write_triple_auto: the bottom from the stored run
      US_SimulationParameters simparams;
      simparams.initFromData( &db, data[ trx ], details.value( "invID_passed" ).toInt(), false, runID, dataType );
      bottoms << simparams.bottom;
   }

   requests = US_GmpEditCalc::analysisRequests( names, dataType, profile, source );

   QJsonObject v{ { "autoflow_id", autoflowID },
                  { "status", details.value( "status" ) },
                  { "filename", runID },
                  { "aprofile", details.value( "aprofileguid" ) },
                  { "aprofile_sha256", QString::fromLatin1( profileSha ) },
                  { "investigator", details.value( "invID_passed" ) },
                  { "raw", stringArray( rawShas ) } };
   version = sha256( QJsonDocument( v ).toJson( QJsonDocument::Compact ) );
   return true;
}

QJsonObject US_GmpAutoflowStore::EditWork::preview() const
{
   QJsonArray ts;
   for ( int trx = 0; trx < edits.size(); trx++ )
   {
      const US_GmpEditCalc::TripleEdit& e = edits[ trx ];
      QList<int>                        included;
      for ( int ss = 0; ss < data[ trx ].scanData.size(); ss++ )
      {
         if ( !excludes[ trx ].contains( ss ) )
            included << ss;
      }
      ts.append( QJsonObject{ { "triple", names[ trx ] },
                              { "file", files[ trx ] },
                              { "raw_data_id", rawIDs[ trx ] },
                              { "scans", int( data[ trx ].scanData.size() ) },
                              { "excluded_scans", intArray( excludes[ trx ] ) },
                              { "included_scans", intArray( included ) },
                              { "scan_exclusion", stringArray( e.scanExclusion ) },
                              { "meniscus", e.meniscus },
                              { "automatic_meniscus", e.automatic },
                              { "data_left", e.rangeLeft },
                              { "data_right", e.rangeRight },
                              { "plateau", e.plateau },
                              { "baseline", e.baseline },
                              { "baseline_od", e.baselineOd },
                              { "bottom", bottoms[ trx ] },
                              { "od_limit", US_GmpEditCalc::kOdLimit } } );
   }
   QJsonArray rq;
   for ( const US_GmpEditCalc::Request& r : requests )
      rq.append( QJsonObject{ { "triple", r.triple },
                              { "to_process", QJsonDocument::fromJson( r.json.toUtf8() ).object().value( "to_process" ) },
                              { "stages", r.stages } } );
   return QJsonObject{ { "run_id", runID },
                       { "data_type", dataType },
                       { "aprofile", details.value( "aprofileguid" ) },
                       { "units", QJsonObject{ { "radius", "cm" }, { "reading", "OD" } } },
                       { "triples", ts },
                       { "requests", rq },
                       { "version", QString::fromLatin1( version ) } };
}

QByteArray US_GmpAutoflowStore::editSha256( int autoflowID, const US_GmpAutoflowActor& actor, const QByteArray& version,
                                            const US_GmpEditDecision& decision, const QString& comment )
{
   QJsonObject m;
   for ( auto it = decision.meniscus.constBegin(); it != decision.meniscus.constEnd(); ++it )
      m.insert( it.key(), QJsonObject{ { "meniscus", number( it.value() ) }, { "reason", decision.reasons.value( it.key() ) } } );
   QJsonObject o{ { "kind", editKind },
                  { "actor", actor.personID },
                  { "autoflow", autoflowID },
                  { "version", QString::fromLatin1( version ) },
                  { "triples", m },
                  { "comment", comment } };
   return sha256( QJsonDocument( o ).toJson( QJsonDocument::Compact ) );
}

US_GmpAutoflowResult US_GmpAutoflowStore::editPrepare( int autoflowID, const US_GmpAutoflowActor& actor,
                                                      const US_GmpEditDecision& decision )
{
   QString                        error;
   const std::unique_ptr<IUS_DB2> db = connect( error );
   if ( !db )
      return failed( "Could not connect: " + error );
   US_GmpEditCalc::Person person;
   if ( !readActor( *db, actor, autoflowID, person, error ) )
      return refused( "unauthorized", error );
   EditWork work;
   R        result;
   if ( !work.build( *db, autoflowID, decision, QDir( workDir ).filePath( "prepare" ), result ) )
      return result;
   QJsonObject data = work.preview();
   data.insert( "autoflow_id", autoflowID );
   return R::make( O::Completed, "", "", data );
}

US_GmpAutoflowResult US_GmpAutoflowStore::editSave( const QUuid& operationID, int autoflowID,
                                                   const US_GmpAutoflowActor& actor, const QByteArray& version,
                                                   const US_GmpEditDecision& decision, const QString& comment )
{
   if ( operationID.isNull() || autoflowID <= 0 || actor.personID <= 0 || actor.personGUID.isEmpty() || version.isEmpty() )
      return R::make( O::Invalid, "invalid", "operation_id, autoflow_id, actor and version are required" );
   if ( comment.trimmed().isEmpty() )
      return R::make( O::Invalid, "invalid", "A comment is required", QJsonObject{ { "field", "comment" } } );
   const QByteArray sha = editSha256( autoflowID, actor, version, decision, comment );
   return US_DbUnitOfWork::rerun( [ & ] { return editOnce( operationID, autoflowID, actor, version, decision, comment, sha ); },
                                  []( const R& r ) { return r.outcome == O::Busy && r.reason == "busy"; } );
}

US_GmpAutoflowResult US_GmpAutoflowStore::editOnce( const QUuid& operationID, int autoflowID,
                                                   const US_GmpAutoflowActor& actor, const QByteArray& version,
                                                   const US_GmpEditDecision& decision, const QString& comment,
                                                   const QByteArray& sha )
{
   using namespace US_GmpFitmenSql;
   QString                        error;
   const std::unique_ptr<IUS_DB2> db = connect( error );
   if ( !db )
      return failed( "Could not connect: " + error );
   IUS_DB2& d = *db;
   if ( !run( d, QString( "SET SESSION innodb_lock_wait_timeout = %1" ).arg( lockWaitSeconds ), error ) )
      return failed( error );

   R stored;
   if ( receipt( d, operationID, sha, editKind, stored ) )
      return stored;

   const QString opDir = QDir( workDir ).filePath( "edit-" + operationID.toString( QUuid::WithoutBraces ) );
   EditWork      work;
   R             result;
   if ( !work.build( d, autoflowID, decision, opDir, result ) )
   {
      if ( receipt( d, operationID, sha, editKind, stored ) )
         return stored;
      if ( result.reason == "status" )
         return R::make( O::Conflict, "already_saved", "The run's edits were already saved; review the run again" );
      return result;
   }
   if ( work.version != version )
      return R::make( O::Conflict, "changed", "The run, its data or its profile changed after it was reviewed; review it again" );
   if ( work.requests.isEmpty() )
      return refused( "no_analysis", "No triple is set for analysis; the run is finished at the desktop" );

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
         return fromUnit( w );
      QList<QStringList> stage;
      QList<QStringList> runRow;
      QList<QStringList> person;
      if ( !w.lock( US_DbUnitOfWork::Lock::RunLock,
                    QString( "SELECT editing FROM autoflowStages WHERE autoflowID = %1 FOR UPDATE" ).arg( autoflowID ), 1,
                    stage ) ||
           !w.lock( US_DbUnitOfWork::Lock::Run,
                    QString( "SELECT status, filename, aprofileGUID, invID, statusID FROM autoflow WHERE ID = %1 FOR UPDATE" )
                       .arg( autoflowID ),
                    5, runRow ) ||
           !w.lock( US_DbUnitOfWork::Lock::Person,
                    QString( "SELECT personID FROM people WHERE personID = %1 LOCK IN SHARE MODE" ).arg( actor.personID ), 1,
                    person ) )
         return fromUnit( w );
      US_GmpEditCalc::Person actorRow;
      if ( !readActor( w.connection(), actor, autoflowID, actorRow, error ) )
         return refused( "unauthorized", error );
      if ( runRow.isEmpty() || runRow[ 0 ][ 0 ] != "EDIT_DATA" )
         outcome = R::make( O::Conflict, "already_saved", "The run's edits were already saved; review the run again" );
      else if ( runRow[ 0 ][ 1 ] != work.runID || runRow[ 0 ][ 2 ] != work.details.value( "aprofileguid" ) ||
                runRow[ 0 ][ 3 ] != work.details.value( "invID_passed" ) )
         return R::make( O::Conflict, "changed", "The run changed after it was reviewed; review it again" );
      else if ( !stage.isEmpty() && stage[ 0 ][ 0 ] == "STARTED" )
         outcome = R::make( O::Busy, "in_use", "The edits are being saved in another session" );
      else if ( !w.record() )
      {
         if ( w.failure() != US_DbUnitOfWork::Failure::Duplicate )
            return fromUnit( w );
         outcome = R::make( O::Busy, "busy", "The operation is being recorded" );
      }
      else
      {
         IUS_DB2&      c     = w.connection();
         const QString stamp = QDateTime::currentDateTimeUtc().toString( "yyMMddhhmm" );
         if ( !w.exec( QString( "UPDATE autoflowStages SET editing = 'STARTED' WHERE autoflowID = %1" ).arg( autoflowID ) ) )
            return fromUnit( w );
         QJsonArray    edits;
         QStringList   editIDs;
         for ( int trx = 0; trx < work.edits.size(); trx++ )
         {
            const US_GmpEditCalc::TripleEdit& e = work.edits[ trx ];
            US_GmpEditCalc::EditFile          f;
            f.expType      = "Velocity";
            f.runID        = work.runID;
            f.editGUID     = US_Util::new_guid();
            f.rawGUID      = work.rawGuids[ trx ];
            f.triple       = work.triples[ trx ];
            f.excludes     = work.excludes[ trx ];
            f.meniscus     = e.meniscus;
            f.bottom       = work.bottoms[ trx ];
            f.rangeLeft    = e.rangeLeft;
            f.rangeRight   = e.rangeRight;
            f.plateau      = e.plateau;
            f.baseline     = e.baseline;
            f.removeSpikes = e.spikes;
            const QString    label    = US_GmpEditCalc::editLabel( stamp, trx );
            const QString    filename = US_GmpEditCalc::editFileName( work.files[ trx ], label );
            const QByteArray xml      = US_GmpEditCalc::editXml( f );
            const QString    path     = QDir( opDir ).filePath( filename );
            QFile            out( path );
            if ( !out.open( QIODevice::WriteOnly ) || out.write( xml ) != xml.size() )
               return failed( "The edit file could not be written: " + filename );
            out.close();
            int                            rawDataID = -1;
            int                            editID    = 0;
            US_ConvertIO::EditedDataRecord record;
            if ( US_ConvertIO::findRawDataId( &c, f.rawGUID, rawDataID, error ) != IUS_DB2::OK )
               return failed( error );
            record.rawDataID = rawDataID;
            record.editGUID  = f.editGUID;
            record.label     = work.runID;
            record.filename  = filename;
            if ( US_ConvertIO::createEditedData( &c, record, editID, error ) != IUS_DB2::OK ||
                 US_ConvertIO::uploadEditedDataBlob( &c, editID, path, error ) != IUS_DB2::OK )
               return failed( error );
            editIDs << QString::number( editID );
            edits.append( QJsonObject{ { "triple", work.names[ trx ] },
                                       { "edit_id", editID },
                                       { "edit_guid", f.editGUID },
                                       { "filename", filename },
                                       { "sha256", QString::fromLatin1( sha256( xml ) ) } } );
         }

         // record_edit_status
         const QString statusJson = US_GmpEditCalc::editStatusJson( actorRow, comment, work.automatic, work.reasons );
         int           statusID   = runRow[ 0 ][ 4 ].toInt();
         if ( statusID <= 0 )
            statusID = c.functionQuery( QStringList() << "get_autoflowStatus_id" << QString::number( autoflowID ) );
         if ( statusID <= 0 )
            return failed( "The run has no status record" );
         c.query( QStringList() << "update_autoflowStatusEditRI_record" << QString::number( statusID )
                                << QString::number( autoflowID ) << statusJson );
         if ( c.lastErrno() != IUS_DB2::OK )
            return failed( "The edit status record could not be saved: " + c.lastError() );

         // The analysis requests, in the profile's method order.
         QJsonArray  requests;
         QStringList analysisIDs;
         for ( const US_GmpEditCalc::Request& r : work.requests )
         {
            const int id = c.functionQuery( QStringList() << "new_autoflow_analysis_record" << r.triple << work.runID
                                                          << work.details.value( "aprofileguid" )
                                                          << work.details.value( "invID_passed" ) << r.json
                                                          << QString::number( autoflowID ) );
            if ( id <= 0 )
               return failed( "An analysis request could not be created: " + c.lastError() );
            if ( r.stages )
            {
               c.query( QStringList() << "new_autoflow_analysis_stages_record" << QString::number( id ) );
               if ( c.lastErrno() != IUS_DB2::OK )
                  return failed( "An analysis stage record could not be created: " + c.lastError() );
            }
            analysisIDs << QString::number( id );
            requests.append( QJsonObject{ { "request_id", id },
                                          { "triple", r.triple },
                                          { "to_process", QJsonDocument::fromJson( r.json.toUtf8() ).object().value( "to_process" ) },
                                          { "stages", r.stages } } );
         }
         if ( !w.call( QStringList() << "update_autoflow_at_edit_data_from" << analysisIDs.join( "," )
                                     << QString::number( autoflowID ) << "EDIT_DATA" ) )
            return fromUnit( w );

         // Read back what was written.
         QList<QStringList> back;
         if ( !w.read( QString( "SELECT editedDataID, SHA2( data, 256 ) FROM editedData WHERE editedDataID IN (%1) "
                                "ORDER BY editedDataID" )
                          .arg( editIDs.join( "," ) ),
                       2, back ) ||
              back.size() != editIDs.size() )
            return failed( "The edits did not read back as written" );
         for ( const QJsonValue& e : edits )
         {
            bool ok = false;
            for ( const QStringList& b : back )
               ok = ok || ( b[ 0 ].toInt() == e[ "edit_id" ].toInt() && b[ 1 ] == e[ "sha256" ].toString() );
            if ( !ok )
               return failed( "An edit did not read back as written: " + e[ "filename" ].toString() );
         }
         if ( !w.read( QString( "SELECT COUNT(*) FROM autoflowAnalysis WHERE requestID IN (%1) AND autoflowID = %2" )
                          .arg( analysisIDs.join( "," ) )
                          .arg( autoflowID ),
                       1, back ) ||
              back.isEmpty() || back[ 0 ][ 0 ].toInt() != analysisIDs.size() )
            return failed( "The analysis requests did not read back as written" );
         if ( !w.read( QString( "SELECT status, analysisIDs FROM autoflow WHERE ID = %1" ).arg( autoflowID ), 2, back ) ||
              back.isEmpty() || back[ 0 ][ 0 ] != "ANALYSIS" || back[ 0 ][ 1 ] != analysisIDs.join( "," ) )
            return failed( "The run did not move to ANALYSIS" );

         outcome = R::make( O::Completed, "", "The edits were saved and the analyses requested",
                            QJsonObject{ { "autoflow_id", autoflowID },
                                         { "run_id", work.runID },
                                         { "edits", edits },
                                         { "requests", requests },
                                         { "analysis_ids", analysisIDs.join( "," ) },
                                         { "status_id", statusID },
                                         { "status", "ANALYSIS" },
                                         { "version", QString::fromLatin1( version ) } } );
         if ( !w.setReceipt( outcome.toJson() ) || !w.commit() )
            return fromUnit( w );
         return outcome;
      }
   }
   if ( receipt( d, operationID, sha, editKind, stored ) )
      return stored;
   return outcome;
}
