//! \file us_gmp_fitmen_inputs.cpp
#include "us_gmp_fitmen_inputs.h"
#include "ius_db2.h"
#include "us_gmp_fitmen_sql.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>

using namespace US_GmpFitmenSql;

namespace
{
const QRegularExpression& fmIter()
{
   static const QRegularExpression re( "i\\d*-([mb]\\d*)+" );
   return re;
}

bool wildcard( const QString& pattern, const QString& name )
{
   const QRegularExpression re( QRegularExpression::wildcardToRegularExpression( pattern ) );
   return re.match( name ).hasMatch();
}

int fitTypeOf( const QString& fitVals )
{
   if ( fitVals.length() > 6 )
   {
      return 3;
   }
   if ( fitVals.startsWith( "b" ) )
   {
      return 2;
   }
   if ( fitVals.startsWith( "m" ) )
   {
      return 1;
   }
   return 0;
}

//! The analysis time of a description as a number; the desktop's int overflows.
qint64 arTime( const QString& description )
{
   return description.section( '.', -2, -2 ).section( '_', -4, -4 ).mid( 1 ).toLongLong();
}
} // namespace

int US_GmpFitmenModel::iterationIndex() const
{
   return iterID.section( '-', 0, 0 ).mid( 1 ).toInt() - 1;
}

QString US_GmpFitmenInputsReader::cutTriple( const QString& triple )
{
   QString cut = triple.simplified();
   cut.replace( "/", "" );
   cut.replace( " ", "" );
   cut.replace( ".", "" );
   if ( cut.contains( "Interference" ) )
   {
      cut.replace( "Interference", "660" );
   }
   return cut;
}

QString US_GmpFitmenInputsReader::submittedStage( const QString& statusJson )
{
   const QJsonDocument doc = QJsonDocument::fromJson( statusJson.toUtf8() );
   return doc.isObject() ? doc.object().value( "submitted" ).toString() : QString();
}

bool US_GmpFitmenInputsReader::describe( const QString& description, US_GmpFitmenModel& m )
{
   const QString ansysID = description.section( '.', -2, -2 );
   const QString iterID  = ansysID.section( '_', -1, -1 );
   if ( !ansysID.contains( "2DSA-F" ) && !iterID.contains( fmIter() ) )
   {
      return false;
   }
   m.description = description;
   m.iterID      = iterID;
   m.fitType     = fitTypeOf( iterID.section( '-', 1, 1 ) );
   m.runID       = description.section( '.', 0, -4 );
   m.tripleID    = description.section( '.', -3, -3 );
   m.editLabel   = ansysID.section( '_', 0, -5 );
   m.anType      = ansysID.section( '_', 2, -3 );
   m.antime      = ansysID.section( '_', 1, 1 ).mid( 1 );
   m.fitFile     = m.anType + "." + m.editLabel + "." + m.tripleID + ( m.fitType != 2 ? ".fitmen.dat" : ".fitbot.dat" );
   return true;
}

QString US_GmpFitmenInputsReader::xmlDescription( const QString& xml )
{
   const int jdx = xml.indexOf( "description=" );
   return jdx < 1 ? QString() : xml.mid( jdx ).section( '"', 1, 1 );
}

double US_GmpFitmenInputsReader::bottomOf( const US_GmpFitmenModel& m, const QString& xml )
{
   double    bottom = 0.0;
   const int at     = xml.indexOf( "<model " );
   if ( at >= 0 )
   {
      const QString                 head = xml.mid( at, xml.indexOf( ">", at ) - at );
      const QRegularExpressionMatch b    = QRegularExpression( "\\sbottom=\"([^\"]*)\"" ).match( head );
      if ( b.hasMatch() )
      {
         bottom = b.captured( 1 ).toDouble();
      }
   }
   if ( bottom < 1.0 )
   {
      const QString fitVals = m.iterID.section( '-', 1, 1 );
      bottom                = ( fitTypeOf( fitVals ) == 2 ) ? ( fitVals.mid( 1, 5 ).toDouble() / 10000.0 )
                                                            : ( fitVals.mid( 6, 5 ).toDouble() / 10000.0 );
   }
   return bottom;
}

QList<QPair<QString, QList<US_GmpFitmenModel>>> US_GmpFitmenInputsReader::sets( QList<US_GmpFitmenModel> models )
{
   std::stable_sort( models.begin(),
                     models.end(),
                     []( const US_GmpFitmenModel& a, const US_GmpFitmenModel& b ) { return a.description < b.description; } );
   QStringList names;
   for ( const US_GmpFitmenModel& m : models )
   {
      names << m.fitFile;
   }
   QList<QPair<QString, QList<US_GmpFitmenModel>>> out;
   QStringList                                     seen;
   for ( const QString& name : names )
   {
      if ( seen.contains( name ) )
      {
         continue;
      }
      seen << name;
      if ( names.count( name ) == 1 )
      {
         continue;
      }
      // As scan_dbase_auto: every row between the first and last of the name
      // at the last one's analysis time.
      const int                jfirst = names.indexOf( name );
      const int                jlast  = names.lastIndexOf( name ) + 1;
      const QString            antiml = models[jlast - 1].antime;
      QList<US_GmpFitmenModel> rows;
      for ( int jj = jfirst; jj < jlast; jj++ )
      {
         if ( models[jj].antime == antiml )
         {
            rows << models[jj];
         }
      }
      out << qMakePair( name, rows );
   }
   return out;
}

QString US_GmpFitmenInputsReader::chooseFitFile( const QStringList& files, const QString& tripleCut )
{
   QStringList matches;
   for ( const QString& f : files )
   {
      if ( wildcard( "2DSA*FM*" + tripleCut + "*.fitmen.dat", f ) )
      {
         matches << f;
      }
   }
   std::sort( matches.begin(),
              matches.end(),
              []( const QString& a, const QString& b ) { return a.compare( b, Qt::CaseInsensitive ) < 0; } );
   return matches.isEmpty() ? QString() : matches.first();
}

bool US_GmpFitmenInputsReader::authority( IUS_DB2&       db,
                                          int            personID,
                                          const QString& personGUID,
                                          int            autoflowID,
                                          QString&       authority,
                                          QString&       error )
{
   authority.clear();
   QList<QVariantList> r;
   if ( !rows( db,
               QString( "SELECT personGUID, us3_run_authority( personID, %1 ) FROM people WHERE personID = %2" )
                  .arg( autoflowID )
                  .arg( personID ),
               2,
               r,
               error ) )
   {
      return false;
   }
   if ( !r.isEmpty() && text( r[0][0] ) == personGUID )
   {
      authority = text( r[0][1] );
   }
   return true;
}

bool US_GmpFitmenInputsReader::read( IUS_DB2&            db,
                                     int                 requestID,
                                     bool                lock,
                                     US_GmpFitmenInputs& in,
                                     QString&            error,
                                     bool&               busy,
                                     bool                automatic )
{
   in                         = US_GmpFitmenInputs();
   in.requestID               = requestID;
   busy                       = false;
   const QString       update = lock ? " FOR UPDATE" : "";
   const QString       share  = lock ? " LOCK IN SHARE MODE" : "";
   QList<QVariantList> r;
   const auto          failed = [&]()
   {
      busy = US_GmpFitmenSql::busy( db );
      return false;
   };
   const auto refuse = [&]( const QString& reason, const QString& message )
   {
      in.ineligible = reason;
      in.message    = message;
      return true;
   };

   // The request and run, unlocked, to find what to lock.
   if ( !rows( db,
               QString( "SELECT autoflowID, tripleName FROM autoflowAnalysis WHERE requestID = %1" ).arg( requestID ),
               2,
               r,
               error ) )
   {
      return failed();
   }
   if ( r.isEmpty() )
   {
      if ( !rows(
              db, QString( "SELECT autoflowID FROM autoflowAnalysisHistory WHERE requestID = %1" ).arg( requestID ), 1, r, error ) )
      {
         return failed();
      }
      if ( !r.isEmpty() )
      {
         in.autoflowID = r[0][0].toInt();
         return refuse( "completed", "The analysis of this triple is already complete" );
      }
      return refuse( "not_found", "There is no such analysis request" );
   }
   in.autoflowID   = r[0][0].toInt();
   in.triple       = text( r[0][1] );
   in.tripleCut    = cutTriple( in.triple );
   in.interference = in.triple.contains( "Interference" );
   if ( !rows( db, QString( "SELECT invID, filename FROM autoflow WHERE ID = %1" ).arg( in.autoflowID ), 2, r, error ) )
   {
      return failed();
   }
   if ( r.isEmpty() )
   {
      return refuse( "not_found", "The run of this request is not live" );
   }
   in.invID    = r[0][0].toInt();
   in.filename = text( r[0][1] );

   // Experiment: the run's edit profiles.
   QList<QVariantList> editRows;
   if ( !rows( db,
               QString( "SELECT editedDataID, filename, data, rowVersion FROM editedData WHERE label = %1 "
                        "ORDER BY editedDataID%2" )
                  .arg( literal( db, in.filename ), update ),
               4,
               editRows,
               error ) )
   {
      return failed();
   }
   QStringList editIDs;
   for ( const QVariantList& e : editRows )
   {
      editIDs << QString::number( e[0].toInt() );
   }

   // Model: the investigator's FM models of the run's edits.
   QList<US_GmpFitmenModel> models;
   if ( !editIDs.isEmpty() )
   {
      if ( !rows( db,
                  QString( "SELECT m.modelID, m.modelGUID, m.description, m.variance, m.meniscus, m.editedDataID, "
                           "m.rowVersion FROM model m JOIN modelPerson mp ON mp.modelID = m.modelID "
                           "WHERE m.editedDataID IN (%1) AND mp.personID = %2 AND m.description LIKE %3 "
                           "ORDER BY m.modelID DESC%4" )
                     .arg( editIDs.join( "," ) )
                     .arg( in.invID )
                     .arg( literal( db, in.filename + "%2DSA%FM%" ), update ),
                  7,
                  r,
                  error ) )
      {
         return failed();
      }
      for ( const QVariantList& row : r )
      {
         US_GmpFitmenModel m;
         m.modelID    = row[0].toInt();
         m.modelGUID  = text( row[1] );
         m.variance   = row[3].toString().toDouble();
         m.meniscus   = row[4].toString().toDouble();
         m.editID     = row[5].toInt();
         m.rowVersion = text( row[6] );
         in.modelKeys << QString( "%1:%2" ).arg( m.modelID ).arg( m.rowVersion );
         QString description = text( row[2] );
         QString xml;
         if ( description.length() == 80 )
         {
            QList<QVariantList> x;
            if ( !rows( db, QString( "SELECT xml FROM model WHERE modelID = %1" ).arg( m.modelID ), 1, x, error ) )
            {
               return failed();
            }
            xml         = x.isEmpty() ? QString() : text( x[0][0] );
            description = xmlDescription( xml );
            if ( description.isEmpty() )
            {
               continue;
            }
         }
         if ( !describe( description, m ) )
         {
            continue;
         }
         if ( m.needsBottom() )
         {
            if ( xml.isEmpty() )
            {
               QList<QVariantList> x;
               if ( !rows( db, QString( "SELECT xml FROM model WHERE modelID = %1" ).arg( m.modelID ), 1, x, error ) )
               {
                  return failed();
               }
               xml = x.isEmpty() ? QString() : text( x[0][0] );
            }
            m.bottom = bottomOf( m, xml );
         }
         models << m;
      }
   }
   if ( lock && !in.modelKeys.isEmpty() )
   {
      // The rows a model removal deletes with it.
      QStringList ids;
      for ( const QString& k : in.modelKeys )
      {
         ids << k.section( ':', 0, 0 );
      }
      if ( !rows( db,
                  QString( "SELECT modelID FROM modelPerson WHERE modelID IN (%1) FOR UPDATE" ).arg( ids.join( "," ) ),
                  1,
                  r,
                  error ) ||
           !rows(
              db, QString( "SELECT noiseID FROM noise WHERE modelID IN (%1) FOR UPDATE" ).arg( ids.join( "," ) ), 1, r, error ) )
      {
         return failed();
      }
   }

   // RunLock, Run. A completed edit keeps editing STARTED, so only reporting holds a run in analysis.
   if ( !rows( db,
               QString( "SELECT reporting FROM autoflowStages WHERE autoflowID = %1%2" ).arg( in.autoflowID ).arg( update ),
               1,
               r,
               error ) )
   {
      return failed();
   }
   if ( !r.isEmpty() )
   {
      const QString reporting = text( r[0][0] );
      if ( !reporting.isEmpty() && reporting != "unknown" )
      {
         in.runLock = QString( "reporting=%1" ).arg( reporting );
      }
   }
   if ( !rows( db,
               QString( "SELECT invID, filename, status, gmpRun, statusID, COALESCE( failedID, 0 ) FROM autoflow WHERE ID = %1%2" )
                  .arg( in.autoflowID )
                  .arg( share ),
               6,
               r,
               error ) )
   {
      return failed();
   }
   if ( r.isEmpty() || r[0][0].toInt() != in.invID || text( r[0][1] ) != in.filename )
   {
      return refuse( "changed", "The run changed while it was read" );
   }
   in.runStatus = text( r[0][2] );
   in.gmpRun    = text( r[0][3] );
   in.statusID  = r[0][4].toInt();
   in.runFailed = r[0][5].toInt() != 0;
   if ( lock && in.statusID > 0 &&
        !rows( db, QString( "SELECT ID FROM autoflowStatus WHERE ID = %1 FOR UPDATE" ).arg( in.statusID ), 1, r, error ) )
   {
      return failed();
   }

   // Analysis: the run's live requests, then the reference stage row.
   if ( !rows( db,
               QString( "SELECT requestID, tripleName, status, nextWaitStatus, statusJson, rowVersion "
                        "FROM autoflowAnalysis WHERE autoflowID = %1 ORDER BY requestID%2" )
                  .arg( in.autoflowID )
                  .arg( update ),
               6,
               r,
               error ) )
   {
      return failed();
   }
   const QString channel = in.triple.section( '.', 0, 1 ) + ".";
   bool          found   = false;
   for ( const QVariantList& row : r )
   {
      US_GmpFitmenRequest q;
      q.requestID      = row[0].toInt();
      q.triple         = text( row[1] );
      q.status         = text( row[2] );
      q.nextWaitStatus = text( row[3] );
      q.statusJson     = text( row[4] );
      q.rowVersion     = text( row[5] );
      if ( q.requestID == requestID )
      {
         in.request = q;
         found      = true;
      }
      const bool sibling = !in.interference && q.triple.startsWith( channel ) && !q.triple.contains( "Interference" );
      if ( q.requestID == requestID || sibling )
      {
         in.releases << q;
      }
   }
   if ( !found )
   {
      return refuse( "completed", "The analysis of this triple is already complete" );
   }
   in.submitted = submittedStage( in.request.statusJson );
   if ( !rows( db,
               QString( "SELECT analysisFitmen, rowVersion FROM autoflowAnalysisStages WHERE requestID = %1%2" )
                  .arg( requestID )
                  .arg( update ),
               2,
               r,
               error ) )
   {
      return failed();
   }
   in.hasStagesRow = !r.isEmpty();
   if ( in.hasStagesRow )
   {
      in.claim           = text( r[0][0] );
      in.claimRowVersion = text( r[0][1] );
   }

   // The fit set, edits and cleanup set, from the rows read.
   QStringList files;
   const auto  all = sets( models );
   for ( const auto& s : all )
   {
      files << s.first;
   }
   in.fitFile = chooseFitFile( files, in.tripleCut );
   for ( const auto& s : all )
   {
      if ( s.first == in.fitFile )
      {
         in.setModels = s.second;
      }
   }
   QVector<US_GmpFitmenRow> fitRows;
   for ( const US_GmpFitmenModel& m : in.setModels )
   {
      fitRows << US_GmpFitmenRow{ m.meniscus, m.bottom, m.variance };
   }
   in.tableLines = US_GmpFitmenFit::tableLines( fitRows, in.fitFile.contains( "FB" ) );
   in.table      = US_GmpFitmenFit::parse( in.tableLines );

   if ( !in.fitFile.isEmpty() )
   {
      const QString tripnode = in.fitFile.section( ".", -3, -3 );
      const QString edtLabel = in.fitFile.section( ".", -4, -4 ).mid( 1 );
      const QString tripl    = tripnode.left( 1 ) + "." + tripnode.mid( 1, 1 ) + "." + tripnode.mid( 2 );
      const QString refPat   = edtLabel.contains( "DSA-F" ) ? in.filename + ".*.*." + tripl + ".xml"
                                                            : in.filename + "." + edtLabel + ".*." + tripl + ".xml";
      QList<int>    refs;
      for ( int ii = 0; ii < editRows.size(); ii++ )
      {
         if ( wildcard( refPat, text( editRows[ii][1] ) ) )
         {
            refs << ii;
         }
      }
      if ( refs.size() > 1 )
      {
         return refuse( "edit_ambiguous", "More than one edit profile matches the fit-meniscus set" );
      }
      if ( refs.size() == 1 )
      {
         const QString refName = text( editRows[refs[0]][1] );
         const QString allPat  = refName.section( ".", 0, -3 ) + ".*.xml";
         QStringList   names;
         QList<int>    order;
         order << refs[0];
         for ( int ii = 0; ii < editRows.size(); ii++ )
         {
            const QString name = text( editRows[ii][1] );
            if ( !wildcard( allPat, name ) )
            {
               continue;
            }
            if ( names.contains( name ) )
            {
               return refuse( "edit_ambiguous", "More than one edit profile has the file name " + name );
            }
            names << name;
            if ( ii != refs[0] )
            {
               order << ii;
            }
         }
         for ( int ii : order )
         {
            US_GmpFitmenEditRecord e;
            e.editID     = editRows[ii][0].toInt();
            e.filename   = text( editRows[ii][1] );
            e.data       = editRows[ii][2].toByteArray();
            e.rowVersion = text( editRows[ii][3] );
            e.info       = US_GmpFitmenEdit::read( e.data );
            in.edits << e;
         }

         // remove_models: the FM models of the reference edit at the newest time.
         const QString srchEdit = "e" + refName.section( ".", -6, -6 );
         qint64        newest   = -1;
         for ( const US_GmpFitmenModel& m : models )
         {
            if ( m.editID != in.edits[0].editID || m.runID != in.filename || m.editLabel != srchEdit || m.tripleID != tripnode ||
                 ( !m.iterID.contains( "-m" ) && !m.iterID.contains( "-b" ) ) )
            {
               continue;
            }
            const qint64 t = arTime( m.description );
            if ( t > newest )
            {
               in.cleanupModels.clear();
               newest = t;
            }
            if ( t == newest )
            {
               in.cleanupModels << m;
            }
         }
         std::stable_sort( in.cleanupModels.begin(),
                           in.cleanupModels.end(),
                           []( const US_GmpFitmenModel& a, const US_GmpFitmenModel& b ) { return a.description < b.description; } );
         if ( !rows( db,
                     QString( "SELECT us3_experiment_bound( r.experimentID ) FROM editedData e "
                              "JOIN rawData r ON r.rawDataID = e.rawDataID WHERE e.editedDataID = %1" )
                        .arg( in.edits[0].editID ),
                     1,
                     r,
                     error ) )
         {
            return failed();
         }
         in.boundExperiment = !r.isEmpty() && r[0][0].toInt() != 0;
      }
   }

   // Eligibility, most fundamental first.
   if ( in.gmpRun != "YES" )
   {
      return refuse( "not_gmp", "This is not a GMP run" );
   }
   if ( in.runStatus != "ANALYSIS" )
   {
      return refuse( "stage", "The run is not in analysis" );
   }
   if ( automatic && in.runFailed )
   {
      return refuse( "failed", "The run is marked failed" );
   }
   if ( !automatic && in.submitted == "FITMEN_AUTO" )
   {
      return refuse( "automatic", "This triple's fit meniscus is automatic" );
   }
   if ( automatic && in.submitted == "FITMEN" )
   {
      return refuse( "manual", "This triple's fit meniscus is decided by a person" );
   }
   if ( in.submitted != ( automatic ? "FITMEN_AUTO" : "FITMEN" ) || in.request.status != "WAIT" || !in.request.nextWaitStatus.isEmpty() || !in.hasStagesRow )
   {
      return refuse( "stage", "This triple is not waiting for a fit meniscus review" );
   }
   if ( in.claim != "unknown" )
   {
      return refuse( "claimed", "The fit meniscus of this triple is already being processed or is processed" );
   }
   if ( !in.runLock.isEmpty() )
   {
      return refuse( "run_locked", "The run is held by another stage" );
   }
   if ( in.fitFile.isEmpty() )
   {
      return refuse( "no_fm_models", "No fit-meniscus models were found for this triple" );
   }
   if ( in.edits.isEmpty() )
   {
      return refuse( "no_edit", "No edit profile matches the fit-meniscus set" );
   }
   for ( const US_GmpFitmenEditRecord& e : in.edits )
   {
      if ( !e.info.ok )
      {
         return refuse( "edit_unreadable", e.filename + ": " + e.info.error );
      }
   }
   return true;
}
