//! \file us_run_protocol_save.cpp
#include "us_run_protocol_save.h"
#include "us_ana_profile.h"
#include "us_capability.h"
#include "us_util.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QUuid>
#include <QXmlStreamReader>
#include <cmath>

US_RunProtocolSave::Mode US_RunProtocolSave::modeFromCapabilities( bool                    queried,
                                                                   const QString&          outcome,
                                                                   const QList<Operation>& operations )
{
   return queried && US_Capability::offers( outcome, operations, { Operation( "save_run_protocol", contractVersion ) } ) ? Atomic
                                                                                                                         : Legacy;
}

US_RunProtocolSave::Mode US_RunProtocolSave::chooseMode( IUS_DB2* db )
{
   return US_Capability::query( db, "protocol_write_capabilities", { Operation( "save_run_protocol", contractVersion ) } ) ? Atomic
                                                                                                                           : Legacy;
}

US_RunProtocolSave::ProtocolFields US_RunProtocolSave::fieldsFromXml( const QString& xml, bool* valid )
{
   ProtocolFields   f;
   bool             found    = false;
   int              nspeeds  = 0;
   int              nsolut   = 0;
   double           duration = 0.0;
   QStringList      lambdas;
   QString          investig;
   QString          speed1;
   QXmlStreamReader xmli( xml );

   while ( !xmli.atEnd() )
   {
      xmli.readNext();
      if ( !xmli.isStartElement() )
      {
         continue;
      }
      const QXmlStreamAttributes attr  = xmli.attributes();
      const QString              ename = xmli.name().toString();
      if ( ename == "protocol" )
      {
         found         = true;
         f.description = attr.value( "description" ).toString();
         f.guid        = attr.value( "guid" ).toString();
         f.optimaHost  = attr.value( "optima_host" ).toString();
         investig      = attr.value( "investigator" ).toString();
      }
      else if ( ename == "rotor" )
      {
         f.rotorID = attr.value( "rotid" ).toString().toInt();
      }
      else if ( ename == "speedstep" )
      {
         nspeeds++;
         double dura  = attr.value( "duration_minutes" ).toString().toDouble();
         double delay = attr.value( "delay_seconds" ).toString().toDouble();
         dura *= 60.0;
         duration += ( dura + delay );
         f.estScans += qRound( dura * 0.1 );
         if ( nspeeds == 1 )
         {
            speed1 = attr.value( "rotorspeed" ).toString();
         }
      }
      else if ( ename == "cell" )
      {
         f.usedCells++;
      }
      else if ( ename == "solution" )
      {
         nsolut++;
         if ( nsolut == 1 )
         {
            f.solution1 = attr.value( "name" ).toString();
         }
         else if ( nsolut == 2 )
         {
            f.solution2 = attr.value( "name" ).toString();
         }
      }
      else if ( ename == "point" )
      {
         const QString lambda = attr.value( "lambda" ).toString();
         if ( !lambdas.contains( lambda ) )
         {
            lambdas << lambda;
         }
      }
   }

   f.xml         = xml;
   f.ownerID     = investig.section( ":", 0, 0 ).simplified().toInt();
   f.wavelengths = lambdas.count();
   f.duration    = qRound( ( duration / 60.0 ) * 100.0 ) * 0.01;
   f.speed1      = qRound( speed1.toDouble() );
   if ( valid != nullptr )
   {
      *valid = found;
   }
   return f;
}

QString US_RunProtocolSave::reportGuid( const QString& protocolGuid, int index )
{
   return QUuid::createUuidV5( QUuid( protocolGuid ), QString( "report-%1" ).arg( index ) ).toString( QUuid::WithoutBraces );
}

QString US_RunProtocolSave::reportMaskJson( const US_ReportGMP& report )
{
   const QList<QPair<const char*, bool>> flags = {
      { "tot_conc", report.tot_conc_mask },
      { "rmsd_lim", report.rmsd_limit_mask },
      { "intensity", report.av_intensity_mask },
      { "exp_dur", report.experiment_duration_mask },
      { "integration", report.integration_results_mask },
      { "plots", report.plots_mask },
      { "pseudo3d_2dsait_s_ff0", report.pseudo3d_2dsait_s_ff0 },
      { "pseudo3d_2dsait_s_d", report.pseudo3d_2dsait_s_d },
      { "pseudo3d_2dsait_mw_ff0", report.pseudo3d_2dsait_mw_ff0 },
      { "pseudo3d_2dsait_mw_d", report.pseudo3d_2dsait_mw_d },
      { "pseudo3d_2dsamc_s_ff0", report.pseudo3d_2dsamc_s_ff0 },
      { "pseudo3d_2dsamc_s_d", report.pseudo3d_2dsamc_s_d },
      { "pseudo3d_2dsamc_mw_ff0", report.pseudo3d_2dsamc_mw_ff0 },
      { "pseudo3d_2dsamc_mw_d", report.pseudo3d_2dsamc_mw_d },
      { "pseudo3d_pcsa_s_ff0", report.pseudo3d_pcsa_s_ff0 },
      { "pseudo3d_pcsa_s_d", report.pseudo3d_pcsa_s_d },
      { "pseudo3d_pcsa_mw_ff0", report.pseudo3d_pcsa_mw_ff0 },
      { "pseudo3d_pcsa_mw_d", report.pseudo3d_pcsa_mw_d },
      { "pseudo3d_mask", report.pseudo3d_mask },
   };
   QStringList parts;
   for ( const auto& flag : flags )
   {
      parts << QString( "\"%1\":\"%2\"" ).arg( flag.first ).arg( flag.second ? 1 : 0 );
   }
   return "{" + parts.join( "," ) + "}";
}

namespace
{
const QStringList kItemTypes   = { "s", "D", "f", "f/f0", "MW", "Radius", "vbar", "Density" };
const QStringList kItemMethods = { "2DSA-IT", "PCSA-SL/DS/IS", "2DSA-MC", "raw" };

bool              isGuid( const QString& text )
{
   return US_Util::UUID_REGEX.match( text ).hasMatch();
}

// The text a FLOAT parameter was given before: QString::number's default form
QString decimal( double value )
{
   return QString::number( value );
}

QJsonValue textOrNull( const QString& text )
{
   return text.isNull() ? QJsonValue( QJsonValue::Null ) : QJsonValue( text );
}

QJsonObject itemJson( const US_ReportGMP::ReportItem& item )
{
   QJsonObject o;
   o.insert( "type", item.type );
   o.insert( "method", item.method );
   o.insert( "range_low", decimal( item.range_low ) );
   o.insert( "range_hi", decimal( item.range_high ) );
   o.insert( "integration", decimal( item.integration_val ) );
   o.insert( "tolerance", decimal( item.tolerance ) );
   o.insert( "total_percent", decimal( item.total_percent ) );
   o.insert( "combined_plot", item.combined_plot );
   o.insert( "ind_combined_plot", item.ind_combined_plot );
   return o;
}

QJsonObject reportJson( const US_RunProtocolSave::ReportEntry& entry )
{
   const US_ReportGMP& r = entry.report;
   QJsonObject         o;
   o.insert( "guid", entry.guid );
   o.insert( "channel_name", r.channel_name );
   o.insert( "total_conc", decimal( r.tot_conc ) );
   o.insert( "rmsd_limit", decimal( r.rmsd_limit ) );
   o.insert( "av_intensity", decimal( r.av_intensity ) );
   o.insert( "exp_duration", qRound( r.experiment_duration ) );
   o.insert( "wavelength", qRound( r.wavelength ) );
   o.insert( "total_conc_tol", decimal( r.tot_conc_tol ) );
   o.insert( "exp_duration_tol", decimal( r.experiment_duration_tol ) );
   o.insert( "mask_json", US_RunProtocolSave::reportMaskJson( r ) );
   QJsonArray items;
   for ( const auto& item : r.reportItems )
   {
      items.append( itemJson( item ) );
   }
   o.insert( "items", items );
   return o;
}

bool finiteAll( std::initializer_list<double> values )
{
   for ( double v : values )
   {
      if ( !std::isfinite( v ) )
      {
         return false;
      }
   }
   return true;
}
} // namespace

QString US_RunProtocolSave::validate( const Request& request )
{
   const ProtocolFields& p = request.protocol;
   const ProfileFields&  a = request.profile;
   if ( p.ownerID < 1 )
   {
      return QObject::tr( "The protocol names no investigator." );
   }
   if ( !isGuid( p.guid ) || !isGuid( a.guid ) )
   {
      return QObject::tr( "The protocol and its analysis profile need GUIDs." );
   }
   if ( p.description.trimmed().isEmpty() )
   {
      return QObject::tr( "The protocol needs a description." );
   }
   if ( a.xml.isEmpty() )
   {
      return QObject::tr( "The analysis profile is empty." );
   }
   if ( !request.requestKey.isEmpty() && !isGuid( request.requestKey ) )
   {
      return QObject::tr( "The request key is not a GUID." );
   }
   if ( !finiteAll( { p.duration } ) )
   {
      return QObject::tr( "The protocol duration is not a number." );
   }
   if ( request.reports.size() > 2000 )
   {
      return QObject::tr( "A profile holds at most 2000 reports." );
   }
   for ( const ReportEntry& entry : request.reports )
   {
      const US_ReportGMP& r = entry.report;
      if ( entry.guid.isEmpty() || r.reportItems.size() > 500 ||
           !finiteAll( { r.tot_conc,
                         r.rmsd_limit,
                         r.av_intensity,
                         r.experiment_duration,
                         r.wavelength,
                         r.tot_conc_tol,
                         r.experiment_duration_tol } ) )
      {
         return QObject::tr( "A report of the profile is not valid." );
      }
      for ( const auto& item : r.reportItems )
      {
         if ( !kItemTypes.contains( item.type, Qt::CaseInsensitive ) ||
              !kItemMethods.contains( item.method, Qt::CaseInsensitive ) ||
              !finiteAll( { item.range_low, item.range_high, item.integration_val, item.tolerance, item.total_percent } ) )
         {
            return QObject::tr( "A report item of the profile is not valid." );
         }
      }
   }
   return QString();
}

QString US_RunProtocolSave::buildPayload( const Request& request )
{
   const ProtocolFields& p = request.protocol;
   const ProfileFields&  a = request.profile;

   QJsonObject           protocol;
   protocol.insert( "guid", p.guid );
   protocol.insert( "owner_id", p.ownerID );
   protocol.insert( "description", p.description );
   protocol.insert( "xml", p.xml );
   protocol.insert( "optima_host", p.optimaHost );
   protocol.insert( "rotor_id", p.rotorID );
   protocol.insert( "speed1", p.speed1 );
   protocol.insert( "duration", decimal( p.duration ) );
   protocol.insert( "used_cells", p.usedCells );
   protocol.insert( "est_scans", p.estScans );
   protocol.insert( "solution1", p.solution1 );
   protocol.insert( "solution2", p.solution2 );
   protocol.insert( "wavelengths", p.wavelengths );

   QJsonObject profile;
   profile.insert( "guid", a.guid );
   profile.insert( "name", a.name );
   profile.insert( "xml", a.xml );
   profile.insert( "report_mask", textOrNull( a.reportMask ) );
   profile.insert( "combined_plots", textOrNull( a.combinedPlots ) );

   QJsonArray reports;
   for ( const ReportEntry& entry : request.reports )
   {
      reports.append( reportJson( entry ) );
   }

   QJsonObject payload;
   payload.insert( "protocol", protocol );
   payload.insert( "profile", profile );
   payload.insert( "reports", reports );
   return QString::fromUtf8( QJsonDocument( payload ).toJson( QJsonDocument::Compact ) );
}

US_RunProtocolSave::Status US_RunProtocolSave::statusFromOutcome( const QString& outcome )
{
   static const QMap<QString, Status> names = {
      { "SAVED", Saved },
      { "REPLAYED", Replayed },
      { "NOT_PERMITTED", NotPermitted },
      { "INVALID_PAYLOAD", InvalidRequest },
      { "NOT_FOUND", NotFound },
      { "DUPLICATE_GUID", DuplicateGuid },
      { "DUPLICATE_NAME", DuplicateName },
      { "KEY_CONFLICT", KeyConflict },
      { "INCOMPATIBLE_CONTRACT", Unsupported },
      { "TRANSACTION_LOST", TransactionLost },
   };
   return names.value( outcome, DbFailed );
}

US_RunProtocolSave::Result US_RunProtocolSave::save( IUS_DB2* db, const Request& request )
{
   Result        result;

   const QString refusal = validate( request );
   if ( !refusal.isEmpty() )
   {
      result.status  = InvalidRequest;
      result.outcome = "INVALID_PAYLOAD";
      result.error   = refusal;
      return result;
   }

   QStringList q;
   q << "save_run_protocol" << QString::number( contractVersion )
     << ( request.requestKey.isEmpty() ? US_Util::new_guid() : request.requestKey ) << buildPayload( request );

   db->resultQuery( q );

   if ( db->lastErrno() != IUS_DB2::OK )
   {
      result.status  = DbFailed;
      result.outcome = "DB_ERROR";
      result.error   = db->lastError();
      return result;
   }
   if ( !db->next() )
   {
      result.status  = DbFailed;
      result.outcome = "NO_RESULT";
      result.error   = QObject::tr( "The save returned no outcome." );
      return result;
   }

   result.outcome = db->value( 0 ).toString();
   result.status  = statusFromOutcome( result.outcome );
   if ( result.stored() )
   {
      result.protocolID       = db->value( 1 ).toInt();
      result.aprofileID       = db->value( 2 ).toInt();
      result.protocolRevision = db->value( 3 ).toULongLong();
      result.aprofileRevision = db->value( 4 ).toULongLong();
      const QJsonArray ids    = QJsonDocument::fromJson( db->value( 5 ).toString().toUtf8() ).array();
      for ( const QJsonValue& id : ids )
      {
         result.reportIDs << id.toInt();
      }
      if ( result.reportIDs.size() != request.reports.size() )
      {
         result.status = DbFailed;
         result.error  = QObject::tr( "The save returned a different number of reports than were sent." );
      }
   }
   else
   {
      result.error = QObject::tr( "The protocol was not saved." );
   }
   return result;
}

US_RunProtocolSave::Report US_RunProtocolSave::reportForResult( const Result& result )
{
   Report report;
   report.stored = result.stored();
   if ( report.stored )
   {
      return report;
   }

   report.title = QObject::tr( "*ERROR* in Protocol Write" );
   switch ( result.status )
   {
      case DuplicateName:
         report.text = QObject::tr( "A protocol with this name already exists, so nothing was saved.\n"
                                    "Save again under a new name." );
         break;
      case DuplicateGuid:
         report.text = QObject::tr( "A protocol or analysis profile with this GUID already exists, so nothing was saved." );
         break;
      case NotFound:
         report.text = QObject::tr( "The protocol saved earlier by this request no longer exists." );
         break;
      case NotPermitted:
         report.text = QObject::tr( "Saving this protocol is not permitted for your account." );
         break;
      case KeyConflict:
         report.text = QObject::tr( "This save was already used for another protocol or by another person.\n"
                                    "Save the protocol again." );
         break;
      case Unsupported:
         report.text = QObject::tr( "The database does not support this protocol save." );
         break;
      default:
         report.text = QObject::tr( "An error occurred in the attempt to save the protocol:\n" ) + result.error;
         break;
   }
   return report;
}

QString US_RunProtocolSave::KeyMemory::keyFor( const QString& payload )
{
   const QByteArray now = QCryptographicHash::hash( payload.toUtf8(), QCryptographicHash::Sha256 );
   if ( key.isEmpty() || now != digest )
   {
      key    = US_Util::new_guid();
      digest = now;
   }
   return key;
}

QList<US_RunProtocolSave::ReportEntry> US_RunProtocolSave::collectReports( US_AnaProfile& aprof, bool abde )
{
   QList<ReportEntry> reports;
   aprof.ch_report_guids.clear();
   aprof.ch_report_ids.clear();

   for ( auto ri = aprof.ch_reports.cbegin(); ri != aprof.ch_reports.cend(); ++ri )
   {
      QList<int>  ids;
      QStringList guids;
      for ( auto tri = ri.value().cbegin(); tri != ri.value().cend(); ++tri )
      {
         const QString guid = reportGuid( aprof.aprofGUID, reports.size() );
         guids << guid;
         ids << placeholderID( reports.size() );
         reports << ReportEntry{ guid, tri.value() };

         // ABDE keeps the first report of a channel
         if ( abde )
         {
            break;
         }
      }
      aprof.ch_report_guids[ri.key()] = guids;
      aprof.ch_report_ids[ri.key()]   = ids;
   }
   return reports;
}

void US_RunProtocolSave::applyReportIds( US_AnaProfile& aprof, const Result& result )
{
   aprof.aprofID = result.aprofileID;
   for ( auto it = aprof.ch_report_ids.begin(); it != aprof.ch_report_ids.end(); ++it )
   {
      for ( int& id : it.value() )
      {
         id = result.reportIDs.value( -id - 1 );
      }
   }
}
