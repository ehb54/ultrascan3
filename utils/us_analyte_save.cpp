//! \file us_analyte_save.cpp
#include "us_analyte_save.h"
#include "us_capability.h"
#include "us_settings.h"
#include "us_util.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <cmath>

namespace
{
// A FLOAT column stores single precision, so compare at that precision
bool sameFloat( double a, double b )
{
   return static_cast<float>( a ) == static_cast<float>( b );
}

// Non-ASCII as \u escapes, so the connection charset cannot change the text
QString asciiJson( const QByteArray& json )
{
   const QString text = QString::fromUtf8( json );
   QString       out;
   for ( const QChar c : text )
   {
      if ( c.unicode() < 0x80 )
      {
         out += c;
      }
      else
      {
         out += QString( "\\u%1" ).arg( static_cast<uint>( c.unicode() ), 4, 16, QLatin1Char( '0' ) );
      }
   }
   return out;
}

QString typeName( US_Analyte::analyte_t type )
{
   switch ( type )
   {
      case US_Analyte::PROTEIN:
         return "Protein";
      case US_Analyte::DNA:
         return "DNA";
      case US_Analyte::RNA:
         return "RNA";
      default:
         return "Other";
   }
}

bool isNucleotide( const US_Analyte& a )
{
   return a.type == US_Analyte::DNA || a.type == US_Analyte::RNA;
}

struct Field
{
      const char* name;
      double      value;
};

QList<Field> ions( const US_Analyte& a )
{
   return { { "sodium", a.sodium },
            { "potassium", a.potassium },
            { "lithium", a.lithium },
            { "magnesium", a.magnesium },
            { "calcium", a.calcium } };
}
} // namespace

QString US_AnalyteSave::formatDecimal( double value )
{
   if ( !std::isfinite( value ) )
   {
      return QString();
   }
   if ( value == 0 )
   {
      return "0";
   }

   QString text = QString::number( value, 'f', QLocale::FloatingPointShortest );
   if ( text.size() > 40 )
   {
      text = QString::number( value, 'e', QLocale::FloatingPointShortest );
   }
   return text;
}

QString US_AnalyteSave::formatExtinction( double value )
{
   return QLocale::c().toString( value, 'g', QLocale::FloatingPointShortest );
}

QString US_AnalyteSave::spectrumSummary( const US_Analyte& analyte )
{
   double lambda = 0.0;
   double coeff  = 0.0;
   if ( !analyte.extinction.isEmpty() )
   {
      lambda = analyte.extinction.firstKey();
      coeff  = analyte.extinction.first();
   }
   else if ( !analyte.refraction.isEmpty() )
   {
      lambda = analyte.refraction.firstKey();
      coeff  = analyte.refraction.first();
   }
   else if ( !analyte.fluorescence.isEmpty() )
   {
      lambda = analyte.fluorescence.firstKey();
      coeff  = analyte.fluorescence.first();
   }
   return coeff != 0.0 ? QString::number( lambda ) + "/" + QString::number( coeff ) : QString();
}

QString US_AnalyteSave::checkValues( const US_Analyte& analyte )
{
   if ( !std::isfinite( analyte.vbar20 ) || !std::isfinite( analyte.mw ) )
   {
      return QObject::tr( "The vbar and the molecular weight must be numbers." );
   }
   if ( analyte.type == US_Analyte::PROTEIN && ( analyte.vbar20 <= 0.0 || analyte.vbar20 > 2.0 ) )
   {
      return QObject::tr( "The vbar entry (%1) is not a reasonable value." ).arg( analyte.vbar20 );
   }
   if ( analyte.mw <= 0.0 )
   {
      return QObject::tr( "The Molecular Weight entry (%1) is not a reasonable value." ).arg( analyte.mw );
   }
   return QString();
}

QString US_AnalyteSave::buildPayload( const US_Analyte& analyte,
                                      int               ownerID,
                                      const US_Analyte* stored,
                                      bool&             changed,
                                      QString&          error )
{
   changed = true;
   error.clear();

   if ( !US_Util::UUID_REGEX.match( analyte.analyteGUID ).hasMatch() )
   {
      error = "the analyte has no GUID";
      return QString();
   }

   const bool  create = ( stored == nullptr );

   QJsonObject fields;
   const auto  addText = [&]( const char* name, const QString& value, const QString& old )
   {
      if ( create || value != old )
      {
         fields.insert( name, value );
      }
   };
   const auto addFloat = [&]( const char* name, double value, double old, bool single )
   {
      if ( !create && ( single ? sameFloat( value, old ) : value == old ) )
      {
         return true;
      }
      const QString text = formatDecimal( value );
      if ( text.isEmpty() )
      {
         error = QString( "%1 is not a number" ).arg( name );
         return false;
      }
      fields.insert( name, text );
      return true;
   };
   const auto addFlag = [&]( const char* name, bool value, bool old )
   {
      if ( create || value != old )
      {
         fields.insert( name, value ? 1 : 0 );
      }
   };

   const QString type = typeName( analyte.type );
   addText( "type", type, create ? QString() : typeName( stored->type ) );
   addText( "sequence", analyte.sequence, create ? QString() : stored->sequence );
   addText( "description", analyte.description, create ? QString() : stored->description );
   addText( "spectrum", spectrumSummary( analyte ), create ? QString() : spectrumSummary( *stored ) );
   if ( !addFloat( "vbar", analyte.vbar20, create ? 0.0 : stored->vbar20, true ) ||
        !addFloat( "molecular_weight", analyte.mw, create ? 0.0 : stored->mw, true ) )
   {
      return QString();
   }
   addFlag( "gradient_forming", analyte.grad_form, create ? false : stored->grad_form );

   if ( isNucleotide( analyte ) )
   {
      addFlag( "double_stranded", analyte.doubleStranded, create ? false : stored->doubleStranded );
      addFlag( "complement", analyte.complement, create ? false : stored->complement );
      addFlag( "three_prime", analyte._3prime, create ? false : stored->_3prime );
      addFlag( "five_prime", analyte._5prime, create ? false : stored->_5prime );
      const QList<Field> now = ions( analyte );
      const QList<Field> old = create ? now : ions( *stored );
      for ( int ii = 0; ii < now.size(); ii++ )
      {
         if ( !addFloat( now[ii].name, now[ii].value, old[ii].value, false ) )
         {
            return QString();
         }
      }
   }

   QJsonValue extinction = QJsonValue::Null;
   if ( !analyte.extinction.isEmpty() && ( create || analyte.extinction != stored->extinction ) )
   {
      QJsonArray pairs;
      for ( auto it = analyte.extinction.constBegin(); it != analyte.extinction.constEnd(); ++it )
      {
         if ( !std::isfinite( it.key() ) || !std::isfinite( it.value() ) )
         {
            error = "an extinction value is not a number";
            return QString();
         }
         QJsonObject pair;
         pair.insert( "wavelength", formatExtinction( it.key() ) );
         pair.insert( "value", formatExtinction( it.value() ) );
         pairs.append( pair );
      }
      extinction = pairs;
   }

   if ( !create && fields.isEmpty() && extinction.isNull() )
   {
      changed = false;
      return QString();
   }

   QJsonObject payload;
   payload.insert( "intent", create ? "create" : "edit" );
   payload.insert( "analyte_guid", analyte.analyteGUID );
   payload.insert( "owner_id", ownerID );
   payload.insert( "fields", fields );
   payload.insert( "extinction", extinction );

   return asciiJson( QJsonDocument( payload ).toJson( QJsonDocument::Compact ) );
}

US_AnalyteSave::SaveResult US_AnalyteSave::save( IUS_DB2*          db,
                                                 const US_Analyte& analyte,
                                                 int               ownerID,
                                                 const US_Analyte* stored,
                                                 qulonglong        expectedRevision,
                                                 const QString&    requestKey,
                                                 bool              inImport )
{
   SaveResult    result;

   bool          changed = true;
   QString       error;
   const QString payload = buildPayload( analyte, ownerID, stored, changed, error );
   if ( !error.isEmpty() )
   {
      result.outcome = "INVALID_PAYLOAD";
      result.detail  = error;
      return result;
   }
   if ( !changed )
   {
      result.outcome = "UNCHANGED";
      result.detail  = "the edit changes nothing";
      return result;
   }

   QStringList q;
   q << ( inImport ? "save_analyte_in_import" : "save_analyte" ) << "1"
     << ( requestKey.isEmpty() ? US_Util::new_guid() : requestKey )
     << ( stored == nullptr ? IUS_DB2::nullArgument() : QString::number( expectedRevision ) ) << payload;

   db->resultQuery( q );

   if ( db->lastErrno() != IUS_DB2::OK )
   {
      result.outcome = "DB_ERROR";
      result.detail  = db->lastError();
      return result;
   }
   if ( !db->next() )
   {
      result.outcome = "NO_RESULT";
      result.detail  = "the save returned no outcome";
      return result;
   }

   result.outcome     = db->value( 0 ).toString();
   result.analyteID   = db->value( 1 ).toInt();
   result.analyteGUID = db->value( 2 ).toString();
   result.revision    = db->value( 3 ).toULongLong();
   return result;
}

US_AnalyteSave::Mode US_AnalyteSave::modeFromCapabilities( bool                    queried,
                                                           const QString&          outcome,
                                                           const QList<Operation>& operations )
{
   return queried && US_Capability::offers( outcome, operations, { Operation( "save_analyte", contractVersion ) } ) ? Atomic
                                                                                                                    : Legacy;
}

US_AnalyteSave::Mode US_AnalyteSave::chooseMode( IUS_DB2* db )
{
   return US_Capability::query( db, "analyte_save_capabilities", { Operation( "save_analyte", contractVersion ) } ) ? Atomic
                                                                                                                    : Legacy;
}

US_AnalyteSave::Mode US_AnalyteSave::modeFromImportCapabilities( bool                    queried,
                                                                 const QString&          outcome,
                                                                 const QList<Operation>& operations )
{
   return queried && US_Capability::offers( outcome, operations, { Operation( "save_analyte_in_import", contractVersion ) } )
             ? Atomic
             : Legacy;
}

US_AnalyteSave::Mode US_AnalyteSave::chooseImportMode( IUS_DB2* db )
{
   return US_Capability::query( db, "analyte_save_capabilities", { Operation( "save_analyte_in_import", contractVersion ) } )
             ? Atomic
             : Legacy;
}

namespace
{
US_AnalyteSave::Base readStored( IUS_DB2* db, int analyteID )
{
   US_AnalyteSave::Base base;

   db->query( QStringList{ "get_analyte_info", QString::number( analyteID ) } );
   if ( db->lastErrno() != IUS_DB2::OK || !db->next() )
   {
      return base;
   }
   base.ownerID = db->value( 8 ).toInt();

   db->resultQuery( QStringList{ "get_analyte_revision", QString::number( analyteID ) } );
   if ( db->lastErrno() != IUS_DB2::OK || !db->next() || db->value( 0 ).toString() != "OK" )
   {
      return base;
   }
   base.revision = db->value( 1 ).toULongLong();
   base.valid    = base.ownerID > 0;
   return base;
}

US_AnalyteSave::Report failure( const QString& text )
{
   US_AnalyteSave::Report report;
   report.title = QObject::tr( "Analyte Save Error" );
   report.text  = text;
   return report;
}
} // namespace

US_AnalyteSave::Base US_AnalyteSave::readBase( IUS_DB2* db, int analyteID )
{
   return chooseMode( db ) == Atomic ? readStored( db, analyteID ) : Base();
}

US_AnalyteSave::Report US_AnalyteSave::reportForLegacyCode( int code, const QString& message, const QString& dbError )
{
   Report report;
   report.stored = code == IUS_DB2::OK;
   if ( !report.stored )
   {
      report.title = QObject::tr( "Analyte Save Error" );
      report.text  = QObject::tr( "The analyte save did not finish:\n" ) + QObject::tr( "(Return Code = %1 ) " ).arg( code ) +
                    message + "\n" + dbError;
   }
   return report;
}

US_AnalyteSave::Report US_AnalyteSave::reportForResult( const SaveResult& result )
{
   Report report;
   report.stored = result.stored() || result.outcome == "UNCHANGED";
   if ( report.stored )
   {
      return report;
   }

   report.title = QObject::tr( "Analyte Save Error" );
   if ( result.outcome == "STALE_REVISION" )
   {
      report.text = QObject::tr( "The analyte has changed since it was read, so nothing was saved.\n"
                                 "Cancel, select it again and repeat the change." );
   }
   else if ( result.outcome == "DUPLICATE_GUID" )
   {
      report.text = QObject::tr( "An analyte with this GUID already exists, so nothing was saved." );
   }
   else if ( result.outcome == "NOT_FOUND" )
   {
      report.text = QObject::tr( "The analyte no longer exists, so nothing was saved." );
   }
   else if ( result.outcome == "NOT_PERMITTED" )
   {
      report.text = QObject::tr( "Saving this analyte is not permitted for your account." );
   }
   else if ( result.outcome == "KEY_CONFLICT" )
   {
      report.text = QObject::tr( "This save was already used for another analyte or by another person.\n"
                                 "Cancel and enter the analyte again." );
   }
   else if ( result.outcome == "INCOMPATIBLE_CONTRACT" )
   {
      report.text = QObject::tr( "The database does not support this analyte save." );
   }
   else if ( result.outcome == "INVALID_PAYLOAD" )
   {
      report.text = QObject::tr( "The analyte cannot be saved:\n" ) + result.detail;
   }
   else
   {
      report.text = QObject::tr( "Error saving the analyte to the database:\n" ) + result.detail;
   }
   return report;
}

US_AnalyteSave::Report US_AnalyteSave::saveForDesktop( IUS_DB2*          db,
                                                       US_Analyte&       analyte,
                                                       const US_Analyte* original,
                                                       Base*             base,
                                                       const QString&    requestKey,
                                                       bool              inImport )
{
   if ( ( inImport ? chooseImportMode( db ) : chooseMode( db ) ) == Legacy )
   {
      const int code = analyte.write( true, "", db );
      return reportForLegacyCode( code, analyte.message, db->lastError() );
   }

   int        ownerID = US_Settings::us_inv_ID();
   Base       fresh;
   qulonglong revision = 0;
   if ( original != nullptr )
   {
      if ( base == nullptr || !base->valid )
      {
         fresh = readStored( db, original->analyteID.toInt() );
         if ( !fresh.valid )
         {
            return failure( QObject::tr( "The analyte could not be read to save the change:\n" ) + db->lastError() );
         }
         if ( base != nullptr )
         {
            *base = fresh;
         }
      }
      const Base& use = ( base != nullptr ) ? *base : fresh;
      ownerID         = use.ownerID;
      revision        = use.revision;
   }

   const SaveResult result = save( db, analyte, ownerID, original, revision, requestKey, inImport );
   const Report     report = reportForResult( result );
   if ( !report.stored )
   {
      return report;
   }
   if ( result.stored() )
   {
      analyte.analyteID = QString::number( result.analyteID );
      if ( base != nullptr )
      {
         base->revision = result.revision;
      }
      if ( !analyte.extinction.isEmpty() )
      {
         analyte.replace_spectrum        = false;
         analyte.new_or_changed_spectrum = false;
      }
   }

   if ( analyte.write_local_copy() != IUS_DB2::OK )
   {
      return failure( QObject::tr( "The analyte save did not finish:\n" ) + analyte.message );
   }
   return report;
}
