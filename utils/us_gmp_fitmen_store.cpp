//! \file us_gmp_fitmen_store.cpp
#include "us_gmp_fitmen_store.h"
#include "ius_db2.h"
#include "us_db_unit_of_work.h"
#include "us_gmp_fitmen_sql.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>

using O = US_GmpFitmenOutcome;

const char* US_GmpFitmenStore::kind = "gmp.fitmen";

namespace
{
QJsonValue number( double v, bool present = true )
{
   return present ? QJsonValue( v ) : QJsonValue();
}

QJsonObject previewData( const US_GmpFitmenInputs&   in,
                         const US_GmpFitmenReview&   rv,
                         const QByteArray&           version,
                         const US_GmpFitmenSettings& settings )
{
   const bool  three = rv.mode == "meniscus_bottom";
   QJsonObject o;
   o.insert( "request_id", in.requestID );
   o.insert( "autoflow_id", in.autoflowID );
   o.insert( "run", in.filename );
   o.insert( "triple", in.triple );
   o.insert( "interference", in.interference );
   o.insert( "fit_mode", rv.mode );
   o.insert( "fit_file", in.fitFile );
   o.insert( "settings",
             QJsonObject{ { "order", settings.order },
                          { "order_min", US_GmpFitmenFit::minOrder },
                          { "order_max", US_GmpFitmenFit::maxOrder },
                          { "order_default", US_GmpFitmenFit::defaultOrder } } );
   o.insert( "precision", 5 );
   o.insert( "limits", QJsonObject{ { "meniscus_max", 7.0 }, { "bottom_min", 7.0 } } );
   QJsonArray requests;
   for ( const US_GmpFitmenRequest& q : in.releases )
   {
      requests.append( QJsonObject{ { "request_id", q.requestID }, { "triple", q.triple }, { "status", q.status } } );
   }
   o.insert( "requests", requests );
   QJsonArray edits;
   for ( const US_GmpFitmenEditRecord& e : in.edits )
   {
      edits.append( QJsonObject{ { "edit_id", e.editID },
                                 { "filename", e.filename },
                                 { "meniscus", e.info.meniscus },
                                 { "bottom", number( e.info.bottom, e.info.hasBottom ) },
                                 { "data_left", e.info.dataLeft } } );
   }
   o.insert( "edits", edits );
   QJsonArray candidates;
   for ( int ii = 0; ii < in.table.count(); ii++ )
   {
      QJsonObject c{ { "meniscus", in.table.meniscus[ii] }, { "rmsd", in.table.rmsd[ii] } };
      if ( three )
      {
         c.insert( "bottom", in.table.bottom[ii] );
      }
      candidates.append( c );
   }
   o.insert( "candidates", candidates );
   QJsonObject fit{
      { "recommended", QJsonObject{ { "meniscus", rv.recommendedMeniscus }, { "bottom", number( rv.recommendedBottom, three ) } } }
   };
   if ( three )
   {
      const US_GmpFitmenFit3D& f = rv.fit3d;
      fit.insert(
         "low",
         QJsonObject{ { "row", f.lowRow }, { "meniscus", f.lowMeniscus }, { "bottom", f.lowBottom }, { "rmsd", f.minRmsd } } );
      fit.insert( "mid", QJsonObject{ { "meniscus", f.midMeniscus }, { "bottom", f.midBottom } } );
      fit.insert( "max_rmsd", f.maxRmsd );
   }
   else
   {
      const US_GmpFitmenFit2D& f = rv.fit2d;
      fit.insert( "rms_error", f.rmsError );
      QJsonArray curve;
      for ( int ii = 0; ii < f.curveX.size(); ii++ )
      {
         curve.append( QJsonArray{ f.curveX[ii], f.curveY[ii] } );
      }
      fit.insert( "curve", curve );
      QJsonArray coefficients;
      for ( double c : f.coefficients )
      {
         coefficients.append( c );
      }
      fit.insert( "coefficients", coefficients );
      fit.insert(
         "plot",
         QJsonObject{ { "x_min", f.plotMinX }, { "x_max", f.plotMaxX }, { "y_min", f.plotMinY }, { "y_max", f.plotMaxY } } );
   }
   o.insert( "fit", fit );
   o.insert( "version", QString::fromLatin1( version ) );
   return o;
}

US_GmpFitmenResult fromUnit( const US_DbUnitOfWork& w )
{
   switch ( w.failure() )
   {
      case US_DbUnitOfWork::Failure::Busy:
         return US_GmpFitmenResult::make( O::Busy, "busy", "The run is busy; try again" );
      case US_DbUnitOfWork::Failure::Unknown:
         return US_GmpFitmenResult::make(
            O::OutcomeUnknown, "outcome_unknown", "Whether the decision was saved is unknown; retry to find out" );
      case US_DbUnitOfWork::Failure::NotPermitted:
         return US_GmpFitmenResult::make( O::NotEligible, "not_permitted", "Nothing was saved: " + w.error() );
      default:
         return US_GmpFitmenResult::make( O::Failed, "failed", "Nothing was saved: " + w.error() );
   }
}

//! Why the best fit of \a rv may not be applied unseen: no minimum, or one outside the radii tested.  Empty when it may.
QString unattendedProblem( const US_GmpFitmenInputs& in, const US_GmpFitmenReview& rv )
{
   if ( rv.mode != "meniscus" )
   {
      return QString();
   }
   const QVector<double>& c = rv.fit2d.coefficients;
   if ( c.size() != 3 || !( c[2] > 0.0 ) )
   {
      return "The fit has no minimum";
   }
   const auto range = std::minmax_element( in.table.meniscus.begin(), in.table.meniscus.end() );
   if ( rv.fit2d.minimum < *range.first || rv.fit2d.minimum > *range.second )
   {
      return QString( "The best fit ( %1 ) is outside the meniscus positions tested ( %2 to %3 )" )
         .arg( rv.recommendedMeniscus, 0, 'f', 5 )
         .arg( *range.first, 0, 'f', 5 )
         .arg( *range.second, 0, 'f', 5 );
   }
   return QString();
}

US_GmpFitmenResult reviewRefusal( const US_GmpFitmenReview& rv )
{
   return rv.reason == "order" ? US_GmpFitmenResult::make( O::Invalid, "invalid", rv.message, QJsonObject{ { "field", "order" } } )
                               : US_GmpFitmenResult::make( O::NotEligible, rv.reason, rv.message );
}
} // namespace

QStringList US_GmpFitmenStore::procedures()
{
   return QStringList() << "fitmen_update_editData" << "fitmen_delete_model" << "fitmen_complete_stage"
                        << "update_autoflowStatusAnalysisFitmen_record" << "update_autoflow_analysis_record_at_fitmen";
}

US_GmpFitmenStore::US_GmpFitmenStore( Connect connect, const QString& client, int lockWaitSeconds ) :
    connect( std::move( connect ) ),
    client( client ),
    lockWaitSeconds( lockWaitSeconds )
{
}

QByteArray US_GmpFitmenStore::requestSha256( int                         requestID,
                                             const US_GmpFitmenActor&    actor,
                                             const QByteArray&           version,
                                             const US_GmpFitmenSettings& settings,
                                             const US_GmpFitmenChoice&   choice )
{
   QJsonObject o{ { "actor", actor.personID },
                  { "request", requestID },
                  { "version", QString::fromLatin1( version ) },
                  { "order", settings.order },
                  { "meniscus", choice.hasMeniscus ? QJsonValue( QString::number( choice.meniscus, 'g', 17 ) ) : QJsonValue() },
                  { "bottom", choice.hasBottom ? QJsonValue( QString::number( choice.bottom, 'g', 17 ) ) : QJsonValue() } };
   return QCryptographicHash::hash( QJsonDocument( o ).toJson( QJsonDocument::Compact ), QCryptographicHash::Sha256 ).toHex();
}

US_GmpFitmenResult US_GmpFitmenStore::preview( int requestID, const US_GmpFitmenActor& actor, const US_GmpFitmenSettings& settings )
{
   QString                        error;
   const std::unique_ptr<IUS_DB2> db = connect( error );
   if ( !db )
   {
      return US_GmpFitmenResult::make( O::Failed, "failed", "Could not connect: " + error );
   }
   US_GmpFitmenInputs in;
   bool               busy = false;
   if ( !US_GmpFitmenInputsReader::read( *db, requestID, false, in, error, busy ) )
   {
      return US_GmpFitmenResult::make( busy ? O::Busy : O::Failed, busy ? "busy" : "failed", error );
   }
   if ( in.autoflowID == 0 )
   {
      return US_GmpFitmenResult::make( O::NotEligible, in.ineligible, in.message );
   }
   QString authority;
   if ( !US_GmpFitmenInputsReader::authority( *db, actor.personID, actor.personGUID, in.autoflowID, authority, error ) )
   {
      return US_GmpFitmenResult::make( O::Failed, "failed", error );
   }
   if ( authority.isEmpty() )
   {
      return US_GmpFitmenResult::make(
         O::NotEligible, "unauthorized", "Only the run's owner, its operator or an administrator may review this fit" );
   }
   if ( !in.eligible() )
   {
      return US_GmpFitmenResult::make( O::NotEligible, in.ineligible, in.message );
   }
   const US_GmpFitmenReview rv = US_GmpFitmenSelection::review( in, settings );
   if ( !rv.ok )
   {
      return reviewRefusal( rv );
   }
   return US_GmpFitmenResult::make(
      O::Completed, "", "", previewData( in, rv, US_GmpFitmenSelection::version( in, settings ), settings ) );
}

bool US_GmpFitmenStore::receipt( IUS_DB2& db, const QUuid& operationID, const QByteArray& sha, US_GmpFitmenResult& result )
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
      result = US_GmpFitmenResult::make( busy( db ) ? O::Busy : O::Failed, busy( db ) ? "busy" : "failed", error );
      return true;
   }
   if ( found.isEmpty() )
   {
      return false;
   }
   if ( text( found[0][2] ) != kind || text( found[0][0] ).toLatin1() != sha )
   {
      result = US_GmpFitmenResult::make( O::Conflict, "request_mismatch", "This operation ID was used for a different request" );
      return true;
   }
   if ( !US_GmpFitmenResult::fromJson( text( found[0][1] ).toUtf8(), result ) )
   {
      result = US_GmpFitmenResult::make( O::Failed, "failed", "The operation record's receipt cannot be read" );
   }
   return true;
}

US_GmpFitmenResult US_GmpFitmenStore::apply( const QUuid&                operationID,
                                             int                         requestID,
                                             const US_GmpFitmenActor&    actor,
                                             const QByteArray&           version,
                                             const US_GmpFitmenSettings& settings,
                                             const US_GmpFitmenChoice&   choice )
{
   if ( operationID.isNull() || requestID <= 0 || actor.personID <= 0 || actor.personGUID.isEmpty() || version.isEmpty() )
   {
      return US_GmpFitmenResult::make( O::Invalid, "invalid", "operation_id, request_id, actor and version are required" );
   }
   const QByteArray sha = requestSha256( requestID, actor, version, settings, choice );
   return US_DbUnitOfWork::rerun( [&] { return applyOnce( operationID, requestID, actor, version, settings, choice, sha ); },
                                  []( const US_GmpFitmenResult& r ) { return r.outcome == O::Busy; } );
}

QByteArray US_GmpFitmenStore::automaticSha256( int autoflowID, int requestID, const US_GmpFitmenActor& actor )
{
   const QJsonObject o{
      { "automatic", true }, { "actor", actor.personID }, { "autoflow", autoflowID }, { "request", requestID }
   };
   return QCryptographicHash::hash( QJsonDocument( o ).toJson( QJsonDocument::Compact ), QCryptographicHash::Sha256 ).toHex();
}

US_GmpFitmenResult US_GmpFitmenStore::applyAutomatic( const QUuid&             operationID,
                                                      int                      autoflowID,
                                                      int                      requestID,
                                                      const US_GmpFitmenActor& actor )
{
   if ( operationID.isNull() || autoflowID <= 0 || requestID <= 0 || actor.personID <= 0 || actor.personGUID.isEmpty() )
   {
      return US_GmpFitmenResult::make( O::Invalid, "invalid", "operation_id, autoflow_id, request_id and actor are required" );
   }
   const QByteArray sha = automaticSha256( autoflowID, requestID, actor );
   return US_DbUnitOfWork::rerun(
      [&]
      {
         return applyOnce(
            operationID, requestID, actor, QByteArray(), US_GmpFitmenSettings(), US_GmpFitmenChoice(), sha, autoflowID );
      },
      []( const US_GmpFitmenResult& r ) { return r.outcome == O::Busy; } );
}

US_GmpFitmenResult US_GmpFitmenStore::applyOnce( const QUuid&                operationID,
                                                 int                         requestID,
                                                 const US_GmpFitmenActor&    actor,
                                                 const QByteArray&           version,
                                                 const US_GmpFitmenSettings& settings,
                                                 const US_GmpFitmenChoice&   choice,
                                                 const QByteArray&           sha,
                                                 int                         automaticRun )
{
   using namespace US_GmpFitmenSql;
   QString                        error;
   const std::unique_ptr<IUS_DB2> db = connect( error );
   if ( !db )
   {
      return US_GmpFitmenResult::make( O::Failed, "failed", "Could not connect: " + error );
   }
   IUS_DB2& d = *db;
   if ( !run( d, QString( "SET SESSION innodb_lock_wait_timeout = %1" ).arg( lockWaitSeconds ), error ) )
   {
      return US_GmpFitmenResult::make( O::Failed, "failed", error );
   }

   // A retry of a committed decision gets its receipt before any check.
   US_GmpFitmenResult stored;
   if ( receipt( d, operationID, sha, stored ) )
   {
      return stored;
   }

   QList<QVariantList> r;
   if ( !rows( d, QString( "SELECT autoflowID FROM autoflowAnalysis WHERE requestID = %1" ).arg( requestID ), 1, r, error ) )
   {
      return US_GmpFitmenResult::make( busy( d ) ? O::Busy : O::Failed, busy( d ) ? "busy" : "failed", error );
   }
   const int                  runID     = r.isEmpty() ? 0 : r[0][0].toInt();
   const bool                 automatic = automaticRun > 0;
   if ( automatic && runID > 0 && runID != automaticRun )
   {
      return US_GmpFitmenResult::make( O::NotEligible, "other_run", "The analysis request belongs to another run" );
   }

   US_DbUnitOfWork::Operation op;
   op.id                   = operationID;
   op.kind                 = kind;
   op.roots                = QString( "[{\"aggregate\":\"gmpAnalysis\",\"id\":%1}]" ).arg( runID );
   op.actingPersonID       = actor.personID;
   op.requestSha256        = sha;
   op.client               = client;
   op.lockWaitSeconds      = lockWaitSeconds;
   const QStringList procs = procedures();
   op.procedures           = QSet<QString>( procs.begin(), procs.end() );

   US_GmpFitmenResult outcome;
   {
      US_DbUnitOfWork w( d, op );
      if ( !w.begin() )
      {
         return fromUnit( w );
      }

      // Experiment, Model, RunLock, Run and Analysis rows, in that order.
      US_GmpFitmenInputs in;
      bool               isBusy = false;
      if ( !US_GmpFitmenInputsReader::read( w.connection(), requestID, true, in, error, isBusy, automatic ) )
      {
         return US_GmpFitmenResult::make( isBusy ? O::Busy : O::Failed, isBusy ? "busy" : "failed", error );
      }
      if ( in.autoflowID == 0 || in.autoflowID != runID )
      {
         outcome = US_GmpFitmenResult::make( O::NotEligible, in.ineligible.isEmpty() ? "changed" : in.ineligible, in.message );
      }
      else
      {
         // Person.
         QList<QStringList> person;
         if ( !w.lock( US_DbUnitOfWork::Lock::Person,
                       QString( "SELECT personGUID, activated, account_enabled, userlevel, fname, lname, "
                                "us3_run_authority( personID, %1 ) FROM people WHERE personID = %2 LOCK IN SHARE MODE" )
                          .arg( in.autoflowID )
                          .arg( actor.personID ),
                       7,
                       person ) )
         {
            return fromUnit( w );
         }
         if ( person.isEmpty() || person[0][0] != actor.personGUID || person[0][1].toInt() == 0 || person[0][2].toInt() == 0 ||
              person[0][3].toInt() < 2 || person[0][6].isEmpty() )
         {
            return US_GmpFitmenResult::make(
               O::NotEligible,
               "unauthorized",
               "Only an active analyst who owns or operates the run, or an administrator, may complete this fit" );
         }
         if ( !in.eligible() )
         {
            outcome = US_GmpFitmenResult::make( O::NotEligible, in.ineligible, in.message );
         }
         else
         {
            if ( !w.record() )
            {
               if ( w.failure() != US_DbUnitOfWork::Failure::Duplicate )
               {
                  return fromUnit( w );
               }
               outcome = US_GmpFitmenResult::make( O::Busy, "busy", "The operation is being recorded" );
            }
            else if ( !automatic && US_GmpFitmenSelection::version( in, settings ) != version )
            {
               return US_GmpFitmenResult::make(
                  O::Conflict, "changed", "The fit or its run changed after it was reviewed; review it again" );
            }
            else
            {
               const US_GmpFitmenReview rv = US_GmpFitmenSelection::review( in, settings );
               if ( !rv.ok )
               {
                  return automatic ? US_GmpFitmenResult::make( O::NotEligible, "no_fit", rv.message ) : reviewRefusal( rv );
               }
               US_GmpFitmenChoice chosen = choice;
               if ( automatic )
               {
                  const QString problem = unattendedProblem( in, rv );
                  if ( !problem.isEmpty() )
                  {
                     return US_GmpFitmenResult::make( O::NotEligible, "fit_refused", problem );
                  }
                  chosen.hasMeniscus = true;
                  chosen.meniscus    = rv.recommendedMeniscus;
                  chosen.hasBottom   = rv.mode == "meniscus_bottom";
                  chosen.bottom      = rv.recommendedBottom;
               }
               US_GmpFitmenDecision dc = US_GmpFitmenSelection::decide( in, rv, chosen );
               if ( !dc.ok && automatic )
               {
                  return US_GmpFitmenResult::make( O::NotEligible, "fit_refused", dc.message );
               }
               if ( automatic )
               {
                  dc.action = "best fit applied automatically";
               }
               if ( !dc.ok )
               {
                  return US_GmpFitmenResult::make(
                     O::Invalid, "invalid", dc.message, QJsonObject{ { "field", dc.field }, { "limit", dc.limit } } );
               }

               // The writes.
               const QString req = QString::number( requestID );
               QJsonArray    edits;
               QStringList   editIDs;
               for ( int ii = 0; ii < in.edits.size(); ii++ )
               {
                  const QByteArray& data = dc.edits[ii];
                  const QString     md5  = QCryptographicHash::hash( data, QCryptographicHash::Md5 ).toHex();
                  if ( !w.call( QStringList() << "fitmen_update_editData" << req << QString::number( in.edits[ii].editID )
                                              << QString::fromUtf8( data ) << md5 ) )
                  {
                     return fromUnit( w );
                  }
                  editIDs << QString::number( in.edits[ii].editID );
                  edits.append( QJsonObject{
                     { "edit_id", in.edits[ii].editID },
                     { "filename", in.edits[ii].filename },
                     { "sha256", QString::fromLatin1( QCryptographicHash::hash( data, QCryptographicHash::Sha256 ).toHex() ) } } );
               }
               QJsonArray  removed;
               QStringList removedIDs;
               for ( int id : dc.removeModelIDs )
               {
                  if ( !w.call( QStringList() << "fitmen_delete_model" << req << QString::number( id ) ) )
                  {
                     return fromUnit( w );
                  }
                  removed.append( id );
                  removedIDs << QString::number( id );
               }
               const QString action = dc.action + ", by " + person[0][4] + ", " + person[0][5];
               if ( !w.call( QStringList() << "fitmen_complete_stage" << req ) ||
                    !w.call( QStringList() << "update_autoflowStatusAnalysisFitmen_record" << QString::number( in.statusID )
                                           << QString::number( in.autoflowID ) << US_GmpFitmenSelection::auditTriple( in.triple )
                                           << action ) )
               {
                  return fromUnit( w );
               }
               QJsonArray  requests;
               QStringList requestIDs;
               for ( const US_GmpFitmenRequest& q : in.releases )
               {
                  if ( !w.call( QStringList() << "update_autoflow_analysis_record_at_fitmen" << QString::number( q.requestID ) ) )
                  {
                     return fromUnit( w );
                  }
                  requests.append( q.requestID );
                  requestIDs << QString::number( q.requestID );
               }

               // Read back what was written.
               QList<QStringList> back;
               if ( !w.read( QString( "SELECT editedDataID, SHA2( data, 256 ) FROM editedData WHERE editedDataID IN (%1) "
                                      "ORDER BY editedDataID" )
                                .arg( editIDs.join( "," ) ),
                             2,
                             back ) )
               {
                  return fromUnit( w );
               }
               for ( const QJsonValue& e : edits )
               {
                  const QJsonObject eo = e.toObject();
                  bool              ok = false;
                  for ( const QStringList& b : back )
                  {
                     ok = ok || ( b[0].toInt() == eo.value( "edit_id" ).toInt() && b[1] == eo.value( "sha256" ).toString() );
                  }
                  if ( !ok )
                  {
                     return US_GmpFitmenResult::make(
                        O::Failed, "failed", "An edit profile did not read back as written: " + eo.value( "filename" ).toString() );
                  }
               }
               if ( !removedIDs.isEmpty() )
               {
                  if ( !w.read(
                          QString( "SELECT COUNT(*) FROM model WHERE modelID IN (%1)" ).arg( removedIDs.join( "," ) ), 1, back ) )
                  {
                     return fromUnit( w );
                  }
                  if ( back.isEmpty() || back[0][0].toInt() != 0 )
                  {
                     return US_GmpFitmenResult::make( O::Failed, "failed", "A model was not removed" );
                  }
               }
               if ( !w.read( QString( "SELECT COUNT(*) FROM autoflowAnalysis WHERE requestID IN (%1) "
                                      "AND nextWaitStatus = 'COMPLETE'" )
                                .arg( requestIDs.join( "," ) ),
                             1,
                             back ) )
               {
                  return fromUnit( w );
               }
               if ( back.isEmpty() || back[0][0].toInt() != requestIDs.size() )
               {
                  return US_GmpFitmenResult::make( O::Failed, "failed", "A request was not released" );
               }
               if ( !w.read( QString( "SELECT analysis FROM autoflowStatus WHERE ID = %1" ).arg( in.statusID ), 1, back ) )
               {
                  return fromUnit( w );
               }
               if ( back.isEmpty() || !back[0][0].contains( action ) )
               {
                  return US_GmpFitmenResult::make( O::Failed, "failed", "The audit entry was not recorded" );
               }

               QJsonObject committed{ { "meniscus", dc.meniscus } };
               if ( dc.setBottom )
               {
                  committed.insert( "bottom", dc.bottom );
               }
               outcome = US_GmpFitmenResult::make(
                  O::Completed,
                  "",
                  "The fit meniscus decision was saved",
                  QJsonObject{ { "request_id", requestID },
                               { "fit_mode", rv.mode },
                               { "committed", committed },
                               { "classification", dc.action },
                               { "audit", action },
                               { "requests", requests },
                               { "edits", edits },
                               { "retained_model_id", dc.retainedModelID > 0 ? QJsonValue( dc.retainedModelID ) : QJsonValue() },
                               { "models_removed", removed },
                               { "cleanup", dc.cleanup } } );
               if ( !w.setReceipt( outcome.toJson() ) || !w.commit() )
               {
                  return fromUnit( w );
               }
               return outcome;
            }
         }
      }
   }

   // Refused, or recorded by a concurrent attempt: a committed decision under
   // this ID wins.
   if ( receipt( d, operationID, sha, stored ) )
   {
      return stored;
   }
   return outcome;
}
