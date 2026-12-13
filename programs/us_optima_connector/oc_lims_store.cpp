//! \file oc_lims_store.cpp
//! The instance's optima_* procedures over US_DB2, signed in as the plugin's service person.
#include "oc_adapters.h"

#include "us_db2.h"

#include <QJsonDocument>
#include <QTimeZone>

namespace US_OptimaConnector
{
   namespace
   {
      QString arg( int value )
      {
         return QString::number( value );
      }

      QString nullOr( const QString& value )
      {
         return value.isEmpty() ? IUS_DB2::nullArgument() : value;
      }

      QString json( const QJsonObject& obj )
      {
         return obj.isEmpty() ? IUS_DB2::nullArgument()
                              : QString::fromUtf8( QJsonDocument( obj ).toJson( QJsonDocument::Compact ) );
      }

      QDateTime utc( const QString& text )
      {
         if ( text.isEmpty() )
            return QDateTime();
         QDateTime t = QDateTime::fromString( text, "yyyy-MM-dd HH:mm:ss" );
         t.setTimeZone( QTimeZone::UTC );
         return t;
      }

      int toInt( const QString& text, int nullValue )
      {
         bool      ok = false;
         const int v  = text.toInt( &ok );
         return ok ? v : nullValue;
      }
   }

   LimsStore::LimsStore( const InstanceConfig& instance ) : instance( instance )
   {
   }

   LimsStore::~LimsStore() = default;

   QStringList LimsStore::row( US_DB2* db, int columns )
   {
      QStringList cols;
      for ( int ii = 0; ii < columns; ii++ )
      {
         const QVariant v = db->value( ii );
         cols << ( v.isNull() ? QString() : v.toString() );
      }
      return cols;
   }

   bool LimsStore::ensureConnected( QString& error )
   {
      if ( db && !broken && db->isConnected() )
         return true;
      db.reset( new US_DB2() );
      const QString host = QString( "%1:%2" ).arg( instance.lims.host ).arg( instance.lims.port );
      if ( !db->connectAuthenticated( host, instance.lims.database, instance.lims.user, instance.lims.password,
                                      instance.serviceGuid, instance.servicePassword, error ) )
      {
         // Never echo credentials: US_DB2's error names the server's refusal only
         broken = true;
         return false;
      }
      broken = false;
      return true;
   }

   StoreResult LimsStore::call( const QStringList& args, int columns, QStringList& first )
   {
      StoreResult r;
      QString     err;
      if ( !ensureConnected( err ) )
      {
         r.error = err;
         return r;
      }
      db->resultQuery( args );
      if ( db->lastErrno() != IUS_DB2::OK )
      {
         r.error = db->lastError();
         broken  = true;
         return r;
      }
      if ( !db->next() )
      {
         r.error = "no result row from " + args.value( 0 );
         return r;
      }
      first   = row( db.get(), columns );
      r.outcome = first.value( 0 );
      r.error   = first.value( 1 );
      if ( r.outcome.isEmpty() )
         r.error = "an empty outcome from " + args.value( 0 );
      return r;
   }

   StoreResult LimsStore::operationResult( const QStringList& args )
   {
      QStringList cols;
      StoreResult r = call( args, 8, cols );
      if ( r.callFailed() )
         return r;
      r.state        = cols.value( 4 );
      r.generation   = toInt( cols.value( 6 ), -1 );
      r.leaseExpires = utc( cols.value( 7 ) );
      return r;
   }

   bool LimsStore::queue( int instrumentId, QStringList& ids, QString& error )
   {
      ids.clear();
      QStringList       cols;
      const StoreResult r = call( { "optima_operation_queue", arg( instrumentId ) }, 3, cols );
      if ( r.callFailed() || r.outcome != "OK" )
      {
         error = r.callFailed() ? r.error : r.outcome + " " + r.error;
         return false;
      }
      do
      {
         const QStringList c = row( db.get(), 3 );
         if ( c.value( 0 ) == "OK" && !c.value( 2 ).isEmpty() )
            ids << c.value( 2 );
      } while ( db->next() );
      return true;
   }

   StoreResult LimsStore::recover()
   {
      QStringList cols;
      StoreResult r = call( { "optima_operation_recover" }, 3, cols );
      r.error       = r.callFailed() ? r.error : QString();
      r.count1      = toInt( cols.value( 1 ), 0 );
      r.count2      = toInt( cols.value( 2 ), 0 );
      return r;
   }

   StoreResult LimsStore::claim( const QString& worker, const QString& operationId, int leaseSeconds )
   {
      return operationResult( { "optima_operation_claim", worker, operationId, arg( leaseSeconds ) } );
   }

   StoreResult LimsStore::renew( const Lease& lease, int leaseSeconds )
   {
      return operationResult( { "optima_operation_lease", "renew", lease.worker, lease.operationId, arg( lease.generation ),
                                arg( leaseSeconds ) } );
   }

   StoreResult LimsStore::release( const Lease& lease )
   {
      return operationResult( { "optima_operation_lease", "release", lease.worker, lease.operationId,
                                arg( lease.generation ), IUS_DB2::nullArgument() } );
   }

   bool LimsStore::operationRow( const QStringList& c, Operation& op ) const
   {
      if ( c.value( 2 ).isEmpty() )
         return false;
      op               = Operation();
      op.id            = c.value( 2 );
      op.kind          = kindFromString( c.value( 3 ) );
      op.instrumentId  = toInt( c.value( 4 ), 0 );
      op.autoflowId    = toInt( c.value( 5 ), 0 );
      op.expectedRunId = toInt( c.value( 6 ), 0 );
      op.expectedStage = toInt( c.value( 7 ), -1 );
      op.actorId       = toInt( c.value( 8 ), 0 );
      op.reason        = c.value( 9 );
      op.state         = c.value( 11 );
      op.outcome       = c.value( 12 );
      op.evidence      = QJsonDocument::fromJson( c.value( 13 ).toUtf8() ).object();
      op.attempts      = toInt( c.value( 16 ), 0 );
      op.createdAt     = utc( c.value( 17 ) );
      op.dispatchedAt  = utc( c.value( 18 ) );
      op.transport     = c.value( 22 );
      op.observed      = c.value( 25 );
      op.uncertain     = c.value( 28 ) == "1";
      op.inFlight      = c.value( 29 ) == "1";
      return true;
   }

   bool LimsStore::operation( const QString& operationId, Operation& op, QString& error )
   {
      QStringList       cols;
      const StoreResult r = call( { "optima_operation_get", operationId }, 30, cols );
      if ( r.callFailed() || r.outcome != "OK" )
      {
         error = r.callFailed() ? r.error : r.outcome + " " + r.error;
         return false;
      }
      if ( !operationRow( cols, op ) )
      {
         error = "no operation row";
         return false;
      }
      return true;
   }

   bool LimsStore::commandCurrent( int instrumentId, Operation& op, bool& found, QString& error )
   {
      found = false;
      QStringList       cols;
      const StoreResult r = call( { "optima_command_current", arg( instrumentId ), IUS_DB2::nullArgument() }, 30, cols );
      if ( r.callFailed() || r.outcome != "OK" )
      {
         error = r.callFailed() ? r.error : r.outcome + " " + r.error;
         return false;
      }
      found = operationRow( cols, op );
      return true;
   }

   StoreResult LimsStore::dispatch( const Lease& lease, int observedRun, int observedStage )
   {
      return operationResult( { "optima_operation_dispatch", lease.worker, lease.operationId, arg( lease.generation ),
                                observedRun > 0 ? arg( observedRun ) : IUS_DB2::nullArgument(),
                                observedStage >= 0 ? arg( observedStage ) : IUS_DB2::nullArgument() } );
   }

   StoreResult LimsStore::commandOutcome( const Lease& lease, const QString& transport, const QString& note,
                                          const QString& observed, const QJsonObject& evidence )
   {
      return operationResult( { "optima_command_outcome", lease.worker,
                                lease.operationId,
                                lease.generation >= 0 ? arg( lease.generation ) : IUS_DB2::nullArgument(),
                                nullOr( transport ), nullOr( note.left( 500 ) ), nullOr( observed ), json( evidence ) } );
   }

   StoreResult LimsStore::finish( const Lease& lease, const QString& state, const QJsonObject& evidence )
   {
      return operationResult( { "optima_operation_finish", lease.worker, lease.operationId, arg( lease.generation ), state,
                                json( evidence ) } );
   }

   StoreResult LimsStore::audit( const QString& operationId )
   {
      QStringList cols;
      StoreResult r = call( { "optima_command_audit", operationId }, 4, cols );
      r.auditStatusId = toInt( cols.value( 3 ), 0 );
      return r;
   }

   StoreResult LimsStore::bind( int actorId, const QString& operationId, int autoflowId, int experimentId, int runId,
                                bool select )
   {
      StoreResult r;
      QString     err;
      if ( !ensureConnected( err ) )
      {
         r.error = err;
         return r;
      }
      // For the service account the procedure checks the submission's stored operator
      Q_UNUSED( actorId );
      QStringList cols;
      r = call( { "optima_run_bind", operationId, arg( autoflowId ), arg( experimentId ),
                  runId > 0 ? arg( runId ) : IUS_DB2::nullArgument(), select ? "1" : "0" },
                4, cols );
      return r;
   }

   bool LimsStore::reviewedInput( const QString& operationId, ReviewedInput& input, QString& error )
   {
      QStringList       cols;
      const StoreResult r = call( { "optima_reviewed_input_get", operationId }, 8, cols );
      if ( r.callFailed() || r.outcome != "OK" )
      {
         error = r.callFailed() ? r.error : r.outcome + " " + r.error;
         return false;
      }
      input                  = ReviewedInput();
      input.inputId          = toInt( cols.value( 2 ), 0 );
      input.protocolId       = toInt( cols.value( 3 ), 0 );
      input.protocolGuid     = cols.value( 4 );
      input.protocolRevision = cols.value( 5 ).toULongLong();
      input.inputSha256      = cols.value( 6 );
      input.input            = cols.value( 7 ).toUtf8();
      return true;
   }

   bool LimsStore::bindings( int instrumentId, QList<Binding>& list, QString& error )
   {
      list.clear();
      QStringList       cols;
      const StoreResult r = call( { "optima_run_bindings", arg( instrumentId ) }, 18, cols );
      if ( r.callFailed() || r.outcome != "OK" )
      {
         error = r.callFailed() ? r.error : r.outcome + " " + r.error;
         return false;
      }
      do
      {
         const QStringList c = row( db.get(), 18 );
         if ( c.value( 0 ) != "OK" || c.value( 2 ).isEmpty() )
            continue;
         Binding b;
         b.bindingId            = toInt( c.value( 2 ), 0 );
         b.autoflowId           = toInt( c.value( 3 ), 0 );
         b.operationId          = c.value( 4 );
         b.instrumentId         = toInt( c.value( 5 ), 0 );
         b.experimentId         = toInt( c.value( 6 ), 0 );
         b.runId                = toInt( c.value( 7 ), 0 );
         b.selected             = c.value( 8 ) == "1";
         b.actorId              = toInt( c.value( 9 ), 0 );
         b.autoflowStatus       = c.value( 10 );
         b.runName              = c.value( 11 );
         b.protocolName         = c.value( 12 );
         b.durationS            = toInt( c.value( 13 ), 0 );
         b.runStarted           = utc( c.value( 14 ) );
         b.gmp                  = c.value( 15 ) != "NO";
         b.expectedCellChannels = c.value( 16 );
         b.expectedTriples      = c.value( 17 );
         list << b;
      } while ( db->next() );
      return true;
   }

   StoreResult LimsStore::observation( int instrumentId, int runId, const QString& channel, bool ok,
                                       const QString& reason, const QJsonObject& snapshot )
   {
      QStringList cols;
      return call( { "optima_observation_record", arg( instrumentId ), runId > 0 ? arg( runId ) : IUS_DB2::nullArgument(),
                     channel, ok ? "1" : "0", ok ? IUS_DB2::nullArgument() : nullOr( reason.left( 500 ) ),
                     ok ? json( snapshot ) : IUS_DB2::nullArgument() },
                   5, cols );
   }

   bool LimsStore::createRun( const Operation& op, const ReviewedInput& input, const SubmitOutcome& submitted,
                              int& autoflowId, QString& error )
   {
      Q_UNUSED( input );
      if ( !ensureConnected( error ) )
         return false;
      QJsonObject details;
      for ( auto it = submitted.details.cbegin(); it != submitted.details.cend(); ++it )
         details[it.key()] = it.value();
      // Runs as the operation's stored operator; returns outcome, error, autoflow_id, gmp_review_id, status_id
      QStringList       cols;
      const StoreResult r = call( { "optima_run_create", op.id, arg( submitted.experimentId ), json( details ) }, 5, cols );
      if ( !r.accepted() )
      {
         error = r.callFailed() ? r.error : r.outcome + " " + r.error;
         return false;
      }
      autoflowId = toInt( cols.value( 2 ), 0 );
      if ( autoflowId < 1 )
      {
         error = "optima_run_create returned no run";
         return false;
      }
      return true;
   }

   bool LimsStore::instrumentRecord( InstrumentConfig& ic, QString& error )
   {
      // outcome, error, instrument_id, name, optima_host, optima_port, optima_database, optima_user, optima_password,
      // optima_port_msg; the password decoded as get_instrument_info_new returns it to the desktop
      QStringList       r;
      const StoreResult res = call( { "optima_instrument_record", arg( ic.id ) }, 10, r );
      if ( res.outcome == "NOT_FOUND" )
      {
         error = QString( "instrument %1 does not exist in %2" ).arg( ic.id ).arg( instance.name );
         return false;
      }
      if ( res.outcome != "OK" )
      {
         error = "optima_instrument_record: " + ( res.error.isEmpty() ? res.outcome : res.error );
         return false;
      }
      const QStringList c = r.mid( 3, 5 ) << r.value( 9 );
      if ( ic.name.isEmpty() )
         ic.name = c.value( 0 );
      ic.optima.password = r.value( 8 );
      // Read again for each new Optima connection, so a password changed in the instrument record is used
      const int id = ic.id;
      ic.optima.passwordSource = [this, id]() -> QString {
         QStringList       again;
         const StoreResult rr = call( { "optima_instrument_record", arg( id ) }, 10, again );
         return rr.outcome == "OK" ? again.value( 8 ) : QString();
      };
      if ( !ic.optimaFromConfig )
      {
         ic.optima.host = c.value( 1 );
         ic.optima.port = toInt( c.value( 2 ), 5432 );
         if ( ic.optima.database.isEmpty() )
            ic.optima.database = c.value( 3 );
         if ( ic.optima.user.isEmpty() )
            ic.optima.user = c.value( 4 );
      }
      if ( ic.optima.port < 1 )
         ic.optima.port = 5432;
      if ( !ic.tlsFromConfig )
      {
         ic.tls.host = c.value( 1 );
         if ( ic.tls.port < 1 )
            ic.tls.port = toInt( c.value( 5 ), 0 );
      }
      if ( ic.tls.peerName.isEmpty() )
         ic.tls.peerName = ic.tls.host;
      return true;
   }
}
