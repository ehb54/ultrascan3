//! \file us_model_inspect.cpp
#include "us_model_inspect.h"

#include "us_calc_range.h"
#include "us_calc_units.h"

#include <QRegularExpression>
#include <QtMath>

namespace US_ModelInspect
{
namespace
{
bool plainGuid( const QString& guid )
{
   static const QRegularExpression pattern( "^[0-9A-Fa-f-]{1,36}$" );
   return pattern.match( guid ).hasMatch();
}

bool usable( IUS_DB2* db )
{
   return db != nullptr && db->isConnected();
}

// Runs a read-only statement; false with the server's text when it fails.
bool run( IUS_DB2* db, const QString& sql, QString& error )
{
   db->rawQuery( sql );
   if ( db->numRows() < 0 ) // rawQuery leaves no result set when the statement failed
   {
      error = db->lastError();
      return false;
   }
   return true;
}

Error notConnected( QString& detail )
{
   detail = QStringLiteral( "no database connection" );
   return Error::NotConnected;
}
} // namespace

bool model_access_allowed( const ActorFacts& actor, const ModelFacts& model )
{
   if ( !actor.found || !actor.activated || !actor.enabled || actor.user_level < 2 )
   {
      return false;
   }
   if ( !model.exists )
   {
      return false;
   }
   return actor.user_level >= admin_level || model.owned_by_actor;
}

bool read_actor_facts( IUS_DB2* db, const Actor& actor, ActorFacts& facts, QString& error )
{
   facts = ActorFacts();
   if ( !plainGuid( actor.person_guid ) )
   {
      return true; // not a person: found stays false
   }
   const QString sql = QStringLiteral( "SELECT personID, userlevel, COALESCE( activated, 0 ), "
                                       "COALESCE( account_enabled, 1 ) FROM people WHERE personGUID = '%1'" )
                          .arg( actor.person_guid );
   if ( !run( db, sql, error ) )
   {
      return false;
   }
   if ( db->next() )
   {
      facts.found     = true;
      facts.person_id = db->value( 0 ).toInt();
      facts.user_level = db->value( 1 ).toInt();
      facts.activated = db->value( 2 ).toInt() != 0;
      facts.enabled   = db->value( 3 ).toInt() != 0;
   }
   return true;
}

Error check_model_access( IUS_DB2* db, const Actor& actor, int model_id, QString& error )
{
   error.clear();
   if ( !usable( db ) )
   {
      return notConnected( error );
   }
   if ( model_id <= 0 )
   {
      return Error::NotAvailable;
   }

   ActorFacts actor_facts;
   if ( !read_actor_facts( db, actor, actor_facts, error ) )
   {
      return Error::Database;
   }

   ModelFacts model_facts;
   if ( actor_facts.found )
   {
      const QString sql = QStringLiteral( "SELECT COUNT(*), COALESCE( SUM( personID = %2 ), 0 ) FROM model m "
                                          "LEFT JOIN modelPerson mp ON mp.modelID = m.modelID WHERE m.modelID = %1" )
                             .arg( model_id )
                             .arg( actor_facts.person_id );
      if ( !run( db, sql, error ) )
      {
         return Error::Database;
      }
      if ( db->next() )
      {
         model_facts.exists         = db->value( 0 ).toInt() > 0;
         model_facts.owned_by_actor = db->value( 1 ).toInt() > 0;
      }
   }

   return model_access_allowed( actor_facts, model_facts ) ? Error::None : Error::NotAvailable;
}

ModelList list_models( IUS_DB2* db, const Actor& actor, int owner_id )
{
   ModelList list;
   if ( !usable( db ) )
   {
      list.error = notConnected( list.error_detail );
      return list;
   }
   if ( owner_id < 0 )
   {
      list.error = Error::InvalidInput;
      list.error_detail = QStringLiteral( "the owner ID is negative" );
      return list;
   }

   ActorFacts facts;
   if ( !read_actor_facts( db, actor, facts, list.error_detail ) )
   {
      list.error = Error::Database;
      return list;
   }
   const bool allowed = facts.found && facts.activated && facts.enabled && facts.user_level >= 2;
   const bool admin   = allowed && facts.user_level >= admin_level;
   if ( !allowed || ( !admin && owner_id != 0 && owner_id != facts.person_id ) )
   {
      list.error = Error::NotAvailable;
      return list;
   }

   // Anyone but an administrator is listed their own models only.
   const int owner = ( !admin && owner_id == 0 ) ? facts.person_id : owner_id;

   QStringList q;
   q << "get_model_desc" << QString::number( owner );
   db->query( q );
   const int status = db->lastErrno();
   if ( status == IUS_DB2::NOROWS )
   {
      return list; // nothing stored is not a failure
   }
   if ( status != IUS_DB2::OK )
   {
      list.error        = status == IUS_DB2::NOTPERMITTED ? Error::NotAvailable : Error::Database;
      list.error_detail = db->lastError();
      return list;
   }
   while ( db->next() )
   {
      ModelListEntry e;
      e.model_id         = db->value( 0 ).toInt();
      e.model_guid       = db->value( 1 ).toString();
      e.description      = db->value( 2 ).toString();
      e.variance         = db->value( 3 ).toDouble();
      e.meniscus         = db->value( 4 ).toDouble();
      e.edit_guid        = db->value( 5 ).toString();
      e.edited_data_id   = db->value( 6 ).toInt();
      e.last_updated_utc = db->value( 7 ).toString();
      e.checksum         = db->value( 8 ).toString();
      e.size             = db->value( 9 ).toLongLong();
      list.models << e;
   }
   return list;
}

QString bounds_unit( US_Calc::Quantity quantity )
{
   switch ( quantity )
   {
      case US_Calc::Quantity::Sedimentation:
         return QStringLiteral( "S" );
      case US_Calc::Quantity::Diffusion:
         return QStringLiteral( "1e-7 cm^2/s" );
      case US_Calc::Quantity::MolecularWeight:
         return QStringLiteral( "kDa" );
      case US_Calc::Quantity::FrictionalRatio:
         return QString();
      case US_Calc::Quantity::PartialSpecificVolume:
         return QStringLiteral( "mL/g" );
   }
   return QString();
}

QString model_unit( US_Calc::Quantity quantity )
{
   switch ( quantity )
   {
      case US_Calc::Quantity::Sedimentation:
         return QStringLiteral( "s" );
      case US_Calc::Quantity::Diffusion:
         return QStringLiteral( "cm^2/s" );
      case US_Calc::Quantity::MolecularWeight:
         return QStringLiteral( "Da" );
      case US_Calc::Quantity::FrictionalRatio:
         return QString();
      case US_Calc::Quantity::PartialSpecificVolume:
         return QStringLiteral( "mL/g" );
   }
   return QString();
}

namespace
{
ModelSummary identity( const US_Model& model )
{
   ModelSummary s;
   s.model_guid       = model.modelGUID;
   s.edit_guid        = model.editGUID;
   s.description      = model.description;
   s.data_description = model.dataDescrip;
   s.variance         = model.variance;
   s.meniscus         = model.meniscus;
   s.time_created     = model.timeCreated;
   s.component_count  = static_cast<int>( model.components.size() );
   s.monte_carlo      = model.monteCarlo;
   s.iteration_count  = model.monteCarlo ? model.nmcixs : 0;
   return s;
}

ModelInspection failed( Error error, const QString& detail )
{
   ModelInspection r;
   r.error        = error;
   r.error_detail = detail;
   return r;
}

// Checks access, then loads the model by ID; the model stays unset on error.
Error loadChecked( IUS_DB2* db, const Actor& actor, int model_id, US_Model& model, QString& detail )
{
   const Error access = check_model_access( db, actor, model_id, detail );
   if ( access != Error::None )
   {
      return access;
   }
   const int status = model.load( QString::number( model_id ), db );
   if ( status != IUS_DB2::OK )
   {
      detail = QStringLiteral( "the model could not be loaded (status %1)" ).arg( status );
      return Error::LoadFailed;
   }
   return Error::None;
}
} // namespace

ModelInspection summarize_model( const US_Model& model )
{
   ModelInspection r;
   r.model = identity( model );

   const US_Calc::ModelMeans m = US_Calc::model_means( model.calc_model() );
   r.means.total_signal        = m.total_concentration;
   r.means.defined             = m.total_concentration != 0.0 && qIsFinite( m.s ) && qIsFinite( m.D ) &&
                     qIsFinite( m.mw ) && qIsFinite( m.f_f0 ) && qIsFinite( m.vbar20 );
   r.means.s      = m.s;
   r.means.D      = m.D;
   r.means.mw     = m.mw;
   r.means.f_f0   = m.f_f0;
   r.means.vbar20 = m.vbar20;
   r.diagnostics  = m.diagnostics;
   r.algorithm    = m.algorithm;
   if ( model.components.isEmpty() )
   {
      r.diagnostics.push_back( { US_Calc::Issue::EmptyModel, US_Calc::Severity::Error, "the model has no components" } );
   }
   return r;
}

ModelInspection inspect_model( IUS_DB2* db, const Actor& actor, int model_id )
{
   US_Model      model;
   QString       detail;
   const Error   error = loadChecked( db, actor, model_id, model, detail );
   if ( error != Error::None )
   {
      return failed( error, detail );
   }
   ModelInspection r = summarize_model( model );
   r.model.model_id  = model_id;
   return r;
}

RangeInspection summarize_range( const US_Model& model, const US_Calc::Range& range )
{
   RangeInspection r;
   r.model       = identity( model );
   r.quantity    = US_Calc::quantity_name( range.quantity );
   r.low         = range.low;
   r.high        = range.high;
   r.bounds_unit = bounds_unit( range.quantity );
   r.mean_unit   = model_unit( range.quantity );

   const US_Calc::RangeResult s = US_Calc::range_summary( model.calc_model(), range );
   r.diagnostics                = s.diagnostics;
   r.algorithm                  = s.algorithm;
   if ( model.components.isEmpty() )
   {
      bool listed = false;
      for ( const US_Calc::Diagnostic& d : s.diagnostics )
      {
         listed = listed || d.issue == US_Calc::Issue::EmptyModel;
      }
      if ( !listed )
      {
         r.diagnostics.push_back( { US_Calc::Issue::EmptyModel, US_Calc::Severity::Error, "the model has no components" } );
      }
   }

   if ( US_Calc::has_error( s.diagnostics ) )
   {
      for ( const US_Calc::Diagnostic& d : s.diagnostics )
      {
         if ( d.issue == US_Calc::Issue::UnsupportedQuantity )
         {
            return r; // no numbers for a quantity the range function does not support
         }
      }
   }

   r.selected_count            = s.selected_count;
   r.total_signal              = s.total_concentration;
   r.range_signal              = s.range_concentration;
   r.signal_fraction_percent   = s.fraction_percent;
   r.signal_fraction_defined   = qIsFinite( s.fraction_percent );
   r.within_range_mean         = s.within_range_mean;
   r.within_range_mean_defined = qIsFinite( s.within_range_mean );
   return r;
}

RangeInspection inspect_range( IUS_DB2* db, const Actor& actor, int model_id, const US_Calc::Range& range )
{
   US_Model    model;
   QString     detail;
   const Error error = loadChecked( db, actor, model_id, model, detail );
   if ( error != Error::None )
   {
      RangeInspection r;
      r.error        = error;
      r.error_detail = detail;
      return r;
   }
   RangeInspection r = summarize_range( model, range );
   r.model.model_id  = model_id;
   return r;
}
} // namespace US_ModelInspect
