//! \file oc_submit_adapter.cpp
//! Reads the plugin's reviewed input (contract 1): protocol_xml, rotor_holes, optical_profiles, us_mode,
//! abde and velocity_mwl make US_OptimaSubmit::Input; marker reconciles (SUBMISSION.md).
#include "oc_submit_adapter.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>

#ifdef US_OPTIMA_HAVE_SUBMIT
#include "us_optima_submit.h"
#include "us_run_protocol.h"

#include <QXmlStreamReader>
#endif

namespace US_OptimaConnector
{
   OptimaSubmitter::OptimaSubmitter( NativePg* native ) : native( native )
   {
   }

   bool OptimaSubmitter::available()
   {
#ifdef US_OPTIMA_HAVE_SUBMIT
      return true;
#else
      return false;
#endif
   }

#ifdef US_OPTIMA_HAVE_SUBMIT
   namespace
   {
      struct Parsed
      {
         US_RunProtocol         protocol;
         US_OptimaSubmit::Input input;
      };

      bool parseInput( const ReviewedInput& reviewed, Parsed& parsed, QString& error )
      {
         QJsonParseError   perr;
         const QJsonObject obj = QJsonDocument::fromJson( reviewed.input, &perr ).object();
         if ( perr.error != QJsonParseError::NoError || obj.isEmpty() )
         {
            error = "the reviewed input is not a JSON object";
            return false;
         }
         if ( obj.value( "contract" ).toInt( 0 ) != 1 )
         {
            error = "the reviewed input is not contract 1";
            return false;
         }
         const QString xmlText = obj.value( "protocol_xml" ).toString();
         if ( xmlText.isEmpty() )
         {
            error = "the reviewed input has no protocol_xml";
            return false;
         }
         QXmlStreamReader xml( xmlText );
         if ( !parsed.protocol.fromXml( xml ) || xml.hasError() )
         {
            error = "the protocol XML cannot be read: " + xml.errorString();
            return false;
         }
         US_OptimaSubmit::restoreScanIntervals( parsed.protocol );
         // The run name and label are not stored in the protocol; the desktop sets them from its form
         const QJsonObject run      = obj.value( "run" ).toObject();
         parsed.protocol.runname    = run.value( "name" ).toString();
         parsed.protocol.exp_label  = run.value( "label" ).toString();
         if ( parsed.protocol.runname.isEmpty() )
         {
            error = "the reviewed input names no run";
            return false;
         }

         parsed.input.protocol = &parsed.protocol;
         parsed.input.nholes   = obj.value( "rotor_holes" ).toInt( 0 );
         if ( parsed.input.nholes < 2 )
         {
            error = "the reviewed input names no rotor_holes";
            return false;
         }
         const QJsonArray profiles = obj.value( "optical_profiles" ).toArray();
         if ( profiles.isEmpty() )
            parsed.input.opticalProfiles = US_OptimaSubmit::opticalProfiles( parsed.protocol.rpOptic );
         else
         {
            for ( const QJsonValue& v : profiles )
               parsed.input.opticalProfiles << v.toString();
         }
         parsed.input.usmode     = obj.value( "us_mode" ).toBool( false );
         parsed.input.abdeMode   = obj.value( "abde" ).toBool( false );
         parsed.input.velmwlMode = obj.value( "velocity_mwl" ).toBool( false );
         return true;
      }
   }
#endif

   namespace
   {
      const char* kExpDef = "\"AUC_schema\".\"ExperimentDefinition\"";

      //! Locks the marker for the open transaction; other connectors wait
      bool lockMarker( QSqlDatabase& db, const QString& marker, QString& error )
      {
         QSqlQuery q( db );
         q.prepare( "SELECT pg_advisory_xact_lock(hashtext(?))" );
         q.addBindValue( marker );
         if ( !q.exec() )
         {
            error = "cannot lock the marker: " + q.lastError().text().trimmed();
            return false;
         }
         return true;
      }

      //! Experiments whose Comments end with the marker's suffix
      bool searchMarker( QSqlDatabase& db, const QString& marker, QList<int>& ids, QString& error )
      {
         const QString suffix = markerSuffix( marker );
         QSqlQuery     q( db );
         q.prepare( QString( "SELECT \"ExperimentId\" FROM %1 WHERE right(\"Comments\", ?) = ? "
                             "ORDER BY \"ExperimentId\"" ).arg( kExpDef ) );
         q.addBindValue( int( suffix.length() ) );
         q.addBindValue( suffix );
         if ( !q.exec() )
         {
            error = "cannot search for the marker: " + q.lastError().text().trimmed();
            return false;
         }
         ids.clear();
         while ( q.next() )
            ids << q.value( 0 ).toInt();
         return true;
      }

      SubmitOutcome fromSearch( const QList<int>& ids )
      {
         SubmitOutcome out;
         out.candidates = ids;
         if ( ids.isEmpty() )
            out.status = SubmitOutcome::NotFound;
         else if ( ids.size() == 1 )
         {
            out.status       = SubmitOutcome::Found;
            out.experimentId = ids.first();
         }
         else
         {
            out.status = SubmitOutcome::Ambiguous;
            out.error  = QString( "%1 experiments carry the marker" ).arg( ids.size() );
         }
         return out;
      }

#ifdef US_OPTIMA_HAVE_SUBMIT
      //! Appends the marker to the new experiment's Comments, shortening the desktop text if the
      //! column has a length limit, so the marker is always whole and last
      bool appendMarker( QSqlDatabase& db, int experimentId, const QString& marker, QString& error )
      {
         const QString suffix = markerSuffix( marker );
         int           keep   = 1 << 30;
         QSqlQuery     len( db );
         if ( len.exec( "SELECT character_maximum_length FROM information_schema.columns WHERE table_schema = "
                        "'AUC_schema' AND table_name = 'ExperimentDefinition' AND column_name = 'Comments'" )
              && len.next() && !len.value( 0 ).isNull() )
            keep = len.value( 0 ).toInt() - int( suffix.length() );
         if ( keep < 0 )
         {
            error = "the Comments column cannot hold the marker";
            return false;
         }
         QSqlQuery q( db );
         q.prepare( QString( "UPDATE %1 SET \"Comments\" = left(COALESCE(\"Comments\", ''), ?) || ? "
                             "WHERE \"ExperimentId\" = ?" ).arg( kExpDef ) );
         q.addBindValue( keep );
         q.addBindValue( suffix );
         q.addBindValue( experimentId );
         if ( !q.exec() || q.numRowsAffected() != 1 )
         {
            error = "cannot mark the experiment: " + q.lastError().text().trimmed();
            return false;
         }
         return true;
      }
#endif
   }

   bool OptimaSubmitter::ready( QString& error )
   {
      return native->ensureConnected( error );
   }

   SubmitOutcome OptimaSubmitter::submitMarked( const ReviewedInput& reviewed, const QString& marker )
   {
      SubmitOutcome out;
      out.status = SubmitOutcome::Rejected;
#ifdef US_OPTIMA_HAVE_SUBMIT
      Parsed parsed;
      if ( !validMarker( marker ) )
      {
         out.error = "the marker is not valid";
         return out;
      }
      if ( !parseInput( reviewed, parsed, out.error ) )
         return out;
      // Until the transaction begins nothing can be written
      if ( !native->ensureConnected( out.error ) )
         return out;
      QSqlDatabase db = native->database();
      if ( !db.transaction() )
      {
         out.error = "cannot begin a transaction: " + db.lastError().text().trimmed();
         return out;
      }

      QList<int> ids;
      if ( !lockMarker( db, marker, out.error ) || !searchMarker( db, marker, ids, out.error ) )
      {
         db.rollback();
         return out;
      }
      if ( !ids.isEmpty() )
      {
         db.rollback();
         return fromSearch( ids );
      }

      US_OptimaSubmit               submitter( db );
      const US_OptimaSubmit::Result r = submitter.submit( parsed.input );
      if ( !r.ok() )
      {
         // Nothing commits without COMMIT, so a failed insert leaves no rows
         db.rollback();
         out.error = r.kind == US_OptimaSubmit::ScanLimit
                        ? QString( "a stage needs %1 scans for %2; at most 1500 are allowed" ).arg( r.message, r.optics )
                        : QString( "%1: %2" ).arg( r.table, r.message );
         return out;
      }
      if ( !appendMarker( db, r.experimentId, marker, out.error ) )
      {
         db.rollback();
         return out;
      }
      if ( !db.commit() )
      {
         out.status = SubmitOutcome::Unknown;
         out.error  = "the commit's answer was lost: " + db.lastError().text().trimmed();
         db.close();
         return out;
      }
      out.status       = SubmitOutcome::Created;
      out.experimentId = r.experimentId;
      out.details      = r.details;
#else
      Q_UNUSED( reviewed );
      Q_UNUSED( marker );
      out.error = "this connector was built without US_OptimaSubmit";
#endif
      return out;
   }

   SubmitOutcome OptimaSubmitter::findMarked( const QString& marker )
   {
      SubmitOutcome out;
      out.status = SubmitOutcome::Unknown;
      if ( !validMarker( marker ) )
      {
         out.error = "the marker is not valid";
         return out;
      }
      if ( !native->ensureConnected( out.error ) )
         return out;
      QSqlDatabase db = native->database();
      if ( !db.transaction() )
      {
         out.error = "cannot begin a transaction: " + db.lastError().text().trimmed();
         return out;
      }
      QList<int> ids;
      const bool ok = lockMarker( db, marker, out.error ) && searchMarker( db, marker, ids, out.error );
      db.rollback();
      return ok ? fromSearch( ids ) : out;
   }

   bool OptimaSubmitter::describe( const ReviewedInput& reviewed, int experimentId, SubmitOutcome& out, QString& error )
   {
#ifdef US_OPTIMA_HAVE_SUBMIT
      Parsed parsed;
      if ( !parseInput( reviewed, parsed, error ) )
         return false;
      US_OptimaSubmitDryRun         dry;
      const US_OptimaSubmit::Result r = dry.submit( parsed.input );
      if ( !r.ok() )
      {
         error = r.message;
         return false;
      }
      out.experimentId            = experimentId;
      out.details                 = r.details;
      out.details["experimentId"] = QString::number( experimentId );
      return true;
#else
      Q_UNUSED( reviewed );
      Q_UNUSED( experimentId );
      Q_UNUSED( out );
      error = "this connector was built without US_OptimaSubmit";
      return false;
#endif
   }
}
