//! \file us_buffer.cpp
#include "us_buffer.h"
#include "us_settings.h"
#include "us_constants.h"
#include "us_db2.h"
#include "us_datafiles.h"
#include "us_util.h"
#include "us_eprofile.h"

#include <QSet>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

bool US_BufferComponent::getAllFromDB( IUS_DB2& db, QMap<QString, US_BufferComponent>& componentList, QString* error )
{
   // The connection may be shared, so whatever its last statement returned
   // does not matter here; only whether it is open.
   if ( !db.isConnected() )
   {
      if ( error != nullptr )
      {
         *error = db.lastError();
      }
      return false;
   }

   QStringList q( "get_buffer_component_desc" );
   db.query( q );
   const int status = db.lastErrno();
   if ( status != IUS_DB2::OK && status != IUS_DB2::NOROWS )
   {
      if ( error != nullptr )
      {
         *error = db.lastError();
      }
      return false;
   }

   QStringList cids;

   while ( db.next() )
   {
      cids << db.value( 0 ).toString();
   }

   int read = 0;
   for ( int ii = 0; ii < cids.size(); ii++ )
   {
      US_BufferComponent c;
      c.componentID = cids.at( ii );
      if ( c.getInfoFromDB( &db ) )
      {
         componentList[c.componentID] = c;
         read++;
      }
   }
   if ( !cids.isEmpty() && read == 0 )
   {
      if ( error != nullptr )
      {
         *error = QObject::tr( "none of the %1 buffer components could be read" ).arg( cids.size() );
      }
      return false;
   }
   return true;
}

namespace
{
// Parse six finite whitespace-separated coefficients. Legacy buffer density
// strings may carry a range suffix after the sixth token.
bool parseCoefficients( const QStringList& tokens, double* coeff, bool allowTrailing = false )
{
   if ( allowTrailing ? ( tokens.size() < 6 ) : ( tokens.size() != 6 ) )
   {
      return false;
   }

   for ( int i = 0; i < 6; i++ )
   {
      bool         ok = false;
      const double v  = tokens[i].toDouble( &ok );
      if ( !ok || !std::isfinite( v ) )
      {
         return false;
      }
      coeff[i] = v;
   }
   return true;
}
}

bool US_BufferComponent::getInfoFromDB( IUS_DB2* db )
{
   QStringList q( "get_buffer_component_info" );
   q << componentID;

   db->query( q );
   if ( db->lastErrno() != IUS_DB2::OK || !db->next() )
   {
      return false;
   }

   const QString     rowUnit   = db->value( 0 ).toString();
   const QString     rowName   = db->value( 1 ).toString();
   const QStringList viscosity = db->value( 2 ).toString().split( ' ', Qt::SkipEmptyParts );
   const QStringList density   = db->value( 3 ).toString().split( ' ', Qt::SkipEmptyParts );
   const QString     rowRange  = db->value( 4 ).toString();
   const bool        rowGrad   = US_Util::bool_flag( db->value( 5 ).toString() );

   // Viscosity holds exactly six coefficients; density may carry a legacy range after its six.
   double            rowVisc[6];
   double            rowDens[6];
   if ( !parseCoefficients( viscosity, rowVisc ) || !parseCoefficients( density, rowDens, true ) )
   {
      return false;
   }

   unit      = rowUnit;
   name      = rowName;
   range     = rowRange.isEmpty() ? density.mid( 6 ).join( " " ) : rowRange;
   grad_form = rowGrad;
   for ( int i = 0; i < 6; i++ )
   {
      visc_coeff[i] = rowVisc[i];
      dens_coeff[i] = rowDens[i];
   }
   return true;
}

void US_BufferComponent::getAllFromHD( 
        QMap< QString, US_BufferComponent >& componentList ) 
{
   componentList.clear();

   QString fname  = US_Settings::appBaseDir() + "/etc/bufferComponents.xml";
   QFile   file( fname );

   if ( ! file.open( QIODevice::ReadOnly | QIODevice::Text) )
   {
      // Fail quietly
      qDebug() << "Cannot open file " << fname;
      return;
   }

   QXmlStreamReader xml( &file );
   
   while ( ! xml.atEnd() )
   {
      xml.readNext();

      if ( xml.isStartElement() )
      {
         if ( xml.name() == "component" )
            component( xml, componentList );
      }
   }

   file.close();
}

void US_BufferComponent::component( 
        QXmlStreamReader&                    xml, 
        QMap< QString, US_BufferComponent >& componentList ) 
{
   US_BufferComponent bc;

   QXmlStreamAttributes a = xml.attributes();
   bc.componentID = a.value( "id"    ).toString();
   bc.name        = a.value( "name"  ).toString();
   bc.unit        = a.value( "unit"  ).toString();
   bc.range       = a.value( "range" ).toString();
   bc.grad_form   = US_Util::bool_flag(
                    a.value( "gradient_forming" ).toString() );

   while ( ! xml.atEnd() )
   {

      if ( xml.isEndElement()  &&  xml.name() == "component" ) 
      {
         componentList[ bc.componentID ] = bc;
         return;
      }

      if ( xml.isStartElement()  &&  xml.name() == "densityCoefficients" )
      {
         QXmlStreamAttributes a = xml.attributes();
         bc.dens_coeff[ 0 ] = a.value( "c0" ).toString().toDouble();
         bc.dens_coeff[ 1 ] = a.value( "c1" ).toString().toDouble();
         bc.dens_coeff[ 2 ] = a.value( "c2" ).toString().toDouble();
         bc.dens_coeff[ 3 ] = a.value( "c3" ).toString().toDouble();
         bc.dens_coeff[ 4 ] = a.value( "c4" ).toString().toDouble();
         bc.dens_coeff[ 5 ] = a.value( "c5" ).toString().toDouble();
      }

      if ( xml.isStartElement()  &&  xml.name() == "viscosityCoefficients" )
      {
         QXmlStreamAttributes a = xml.attributes();
         bc.visc_coeff[ 0 ] = a.value( "c0" ).toString().toDouble();
         bc.visc_coeff[ 1 ] = a.value( "c1" ).toString().toDouble();
         bc.visc_coeff[ 2 ] = a.value( "c2" ).toString().toDouble();
         bc.visc_coeff[ 3 ] = a.value( "c3" ).toString().toDouble();
         bc.visc_coeff[ 4 ] = a.value( "c4" ).toString().toDouble();
         bc.visc_coeff[ 5 ] = a.value( "c5" ).toString().toDouble();
      }

      xml.readNext();
   }
}

void US_BufferComponent::putAllToHD( 
        const QMap< QString, US_BufferComponent >& componentList ) 
{
   QFile   file( US_Settings::appBaseDir() + "/etc/bufferComponents.xml" );
   
   if ( ! file.open( QIODevice::WriteOnly | QIODevice::Text) )
   {
       qDebug() << "Cannot open file " << US_Settings::appBaseDir() + "/etc/bufferComponents.xml";
       return;
   }

   QXmlStreamWriter xml( &file );
   xml.setAutoFormatting( true );

   xml.writeStartDocument();
   xml.writeDTD         ( "<!DOCTYPE US_BufferComponents>" );
   xml.writeStartElement( "BufferComponents" );
   xml.writeAttribute   ( "version", "1.0" );
   
   QStringList keys = componentList.keys();

   for ( int i = 0; i < keys.size(); i++ )
   {
      QString key = keys[ i ];
      xml.writeStartElement( "component" );
      xml.writeAttribute( "id"   , componentList[ key ].componentID );
      xml.writeAttribute( "name" , componentList[ key ].name );
      xml.writeAttribute( "unit" , componentList[ key ].unit );
      xml.writeAttribute( "range", componentList[ key ].range );
      xml.writeAttribute( "gradient_forming",
             US_Util::bool_string( componentList[ key ].grad_form ) );

      QString factor;
      QString value;

      xml.writeStartElement( "densityCoefficients" );
      for ( int j = 0; j < 6; j++ )
      {
          factor = QString::asprintf( "c%i", j );
          value = QString::number( componentList[ key ].dens_coeff[ j ], 'f', 5 );
          xml.writeAttribute( factor, value );
      }

      xml.writeEndElement(); // densityCoefficients

      xml.writeStartElement( "viscosityCoefficients" );
      for ( int j = 0; j < 6; j++ )
      {
          factor = QString::asprintf( "c%i", j );
          value = QString::number( componentList[ key ].visc_coeff[ j ], 'f', 5 );
          xml.writeAttribute( factor, value );
      }

      xml.writeEndElement(); // viscosityCoefficients
      xml.writeEndElement(); // component
   }

   xml.writeEndElement(); // US_BufferComponents
   xml.writeEndDocument();

   file.close();
}

int US_BufferComponent::saveToDB(IUS_DB2 * db) {
   QStringList q;
   // construct density and viscosity
   // Six space-separated coefficients per field, as getInfoFromDB reads them.
   QStringList density;
   QStringList viscosity;
   for ( int i = 0; i < 6; i++ )
   {
      density << QString::number( dens_coeff[i], 'f', 5 );
      viscosity << QString::number( visc_coeff[i], 'f', 5 );
   }

   // The procedure takes a component GUID before the name; the query layer adds the
   // person GUID and password in front of these arguments.
   q.clear();
   q << "create_buffer_component" << US_Util::new_guid() << name << unit << range << US_Util::bool_string( grad_form )
     << density.join( " " ) << viscosity.join( " " );

   db->statusQuery(q);

   if (db->lastErrno() != IUS_DB2::OK) {
      qDebug() << "create_buffer_component error=" << db->lastErrno();
      return -1;
   }

   int idBufferComponent = db->lastInsertID();

   qDebug() << "buffer_component_ID for new buffer component: " << idBufferComponent;
   componentID = QString::number(idBufferComponent);

   return idBufferComponent;
}

namespace
{
bool fuzzyEqualConc( double a, double b )
{
   return ( qFuzzyIsNull( a ) && qFuzzyIsNull( b ) ) || qFuzzyCompare( a, b );
}

QString cosedComponentLabel( const QString& name, const QString& componentID )
{
   if ( !name.isEmpty() )
   {
      return name;
   }
   if ( !componentID.isEmpty() )
   {
      return componentID;
   }
   return QStringLiteral( "<unnamed>" );
}

// A stored GUID must be empty or a bare UUID. The database ignores trailing
// spaces, so "x" and "x " would silently share one row.
bool validateCosedGuid( const US_CosedComponent& cc, QString* error = nullptr )
{
   // The length check refuses the final newline that the regex's "$" lets through.
   if ( cc.GUID.isEmpty() || ( cc.GUID.size() == 36 && US_Util::is_valid_uuid( cc.GUID ) ) )
   {
      return true;
   }
   if ( error != nullptr )
   {
      *error = QObject::tr( "Co-sedimenting component \"%1\" has invalid GUID \"%2\" (must be a 36-character UUID)." )
                  .arg( cosedComponentLabel( cc.name, cc.componentID ), cc.GUID );
   }
   return false;
}

// Every value must be finite, s and D also after scaling to the units they are
// stored in. Only conc and D are sign-restricted.
bool validateCosedValues( const US_CosedComponent& cc, QString* error = nullptr )
{
   const auto reject = [&]( const QString& field, double value, const QString& rule )
   {
      if ( error != nullptr )
      {
         *error = QObject::tr( "Co-sedimenting component \"%1\" has invalid %2 %3 (must be %4)." )
                     .arg( cosedComponentLabel( cc.name, cc.componentID ), field, QString::number( value, 'g', 12 ), rule );
      }
      return false;
   };

   if ( !std::isfinite( cc.conc ) || cc.conc < 0.0 )
   {
      return reject( QStringLiteral( "concentration" ), cc.conc, QStringLiteral( "finite and >= 0" ) );
   }
   if ( !std::isfinite( cc.d_coeff * 1E+6 ) || cc.d_coeff < 0.0 )
   {
      return reject( QStringLiteral( "diffusion coefficient" ), cc.d_coeff, QStringLiteral( "finite and >= 0" ) );
   }
   if ( !std::isfinite( cc.s_coeff * 1E+13 ) )
   {
      return reject( QStringLiteral( "sedimentation coefficient" ), cc.s_coeff, QStringLiteral( "finite" ) );
   }
   if ( !std::isfinite( cc.vbar ) )
   {
      return reject( QStringLiteral( "vbar" ), cc.vbar, QStringLiteral( "finite" ) );
   }
   for ( int i = 0; i < 6; i++ )
   {
      if ( !std::isfinite( cc.dens_coeff[i] ) )
      {
         return reject( QStringLiteral( "density coefficient c%1" ).arg( i ), cc.dens_coeff[i], QStringLiteral( "finite" ) );
      }
      if ( !std::isfinite( cc.visc_coeff[i] ) )
      {
         return reject( QStringLiteral( "viscosity coefficient c%1" ).arg( i ), cc.visc_coeff[i], QStringLiteral( "finite" ) );
      }
   }
   return true;
}

QString formatCoefficients( const double* coeff )
{
   QStringList values;
   values.reserve( 6 );
   for ( int i = 0; i < 6; i++ )
   {
      values << QString::number( coeff[i], 'g', 12 );
   }
   return values.join( ' ' );
}

bool parseOptionalFiniteAttr( const QXmlStreamAttributes& attrs, const QString& name, double& out )
{
   if ( !attrs.hasAttribute( name ) )
   {
      return true;
   }

   bool         ok  = false;
   const double val = attrs.value( name ).toString().trimmed().toDouble( &ok );
   if ( !ok || !std::isfinite( val ) )
   {
      return false;
   }
   out = val;
   return true;
}

bool readCoefficientsElement( QXmlStreamReader& xml,
                              double*           coeff,
                              const QString&    label,
                              const QString&    kind,
                              QString*          error = nullptr )
{
   const QXmlStreamAttributes a      = xml.attributes();
   const auto                 reject = [&]( const QString& attrName, const QString& rule )
   {
      const QString msg = QObject::tr( "Co-sedimenting component \"%1\" has invalid %2 coefficient \"%3\" \"%4\" (%5)." )
                             .arg( label, kind, attrName, a.value( attrName ).toString().trimmed(), rule );
      if ( error != nullptr )
      {
         *error = msg;
      }
      qDebug() << msg;
      return false;
   };

   for ( const QXmlStreamAttribute& attr : a )
   {
      const QString attrName = attr.name().toString();
      if ( attrName.startsWith( 'c' ) && attrName.size() > 1 )
      {
         bool      idxOk = false;
         const int idx   = attrName.mid( 1 ).toInt( &idxOk );
         if ( idxOk && ( idx < 0 || idx >= 6 ) )
         {
            return reject( attrName, QStringLiteral( "expected c0..c5" ) );
         }
      }
   }
   for ( int i = 0; i < 6; i++ )
   {
      const QString attrName = QStringLiteral( "c%1" ).arg( i );
      if ( !parseOptionalFiniteAttr( a, attrName, coeff[i] ) )
      {
         return reject( attrName, QStringLiteral( "must be a finite number" ) );
      }
   }
   return true;
}

bool readCosedComponentXml( QXmlStreamReader& xml, US_CosedComponent& bc, QString* error = nullptr )
{
   const QXmlStreamAttributes a = xml.attributes();
   bc.id                        = a.value( "id" ).toInt();
   bc.componentID               = a.value( "id" ).toString();
   bc.GUID                      = a.value( "GUID" ).toString();
   bc.name                      = a.value( "name" ).toString();
   bc.overlaying                = US_Util::bool_flag( a.value( "overlaying" ).toString() );
   bc.concentration_offset      = 0.0;

   QString    badAttr;
   QString    badVal;
   const auto parseAttr = [&]( const QString& attrName, double& out ) -> bool
   {
      if ( !parseOptionalFiniteAttr( a, attrName, out ) )
      {
         badAttr = attrName;
         badVal  = a.value( attrName ).toString().trimmed();
         return false;
      }
      return true;
   };

   double rawS = 0.0;
   double rawD = 0.0;
   if ( !parseAttr( QStringLiteral( "concentration" ), bc.conc ) ||
        !parseAttr( QStringLiteral( "sedimentationCoefficient" ), rawS ) ||
        !parseAttr( QStringLiteral( "diffusionCoefficient" ), rawD ) || !parseAttr( QStringLiteral( "vbar" ), bc.vbar ) )
   {
      const QString msg = QObject::tr( "Co-sedimenting component \"%1\" has invalid %2 \"%3\" (must be a finite number)." )
                             .arg( cosedComponentLabel( bc.name, bc.componentID ), badAttr, badVal );
      if ( error != nullptr )
      {
         *error = msg;
      }
      qDebug() << msg;
      return false;
   }
   bc.s_coeff = rawS * 1E-13;
   bc.d_coeff = rawD * 1E-6;
   QString validationError;
   if ( !validateCosedValues( bc, &validationError ) )
   {
      if ( error != nullptr )
      {
         *error = validationError;
      }
      qDebug() << validationError;
      return false;
   }

   while ( !xml.atEnd() )
   {
      if ( xml.isEndElement() && xml.name() == "cosed_component" )
      {
         return true;
      }

      if ( xml.isStartElement() && xml.name() == "densityCoefficients" )
      {
         if ( !readCoefficientsElement(
                 xml, bc.dens_coeff, cosedComponentLabel( bc.name, bc.componentID ), QStringLiteral( "density" ), error ) )
         {
            return false;
         }
      }
      else if ( xml.isStartElement() && xml.name() == "viscosityCoefficients" )
      {
         if ( !readCoefficientsElement(
                 xml, bc.visc_coeff, cosedComponentLabel( bc.name, bc.componentID ), QStringLiteral( "viscosity" ), error ) )
         {
            return false;
         }
      }

      xml.readNext();
   }

   const QString reason = xml.hasError() ? xml.errorString() : QObject::tr( "unexpected end of element" );
   const QString msg    = QObject::tr( "Co-sedimenting component \"%1\" could not be read: %2" )
                          .arg( cosedComponentLabel( bc.name, bc.componentID ), reason );
   if ( error != nullptr )
   {
      *error = msg;
   }
   qDebug() << msg;
   return false;
}

// Concentration-dependent density/viscosity terms live at indices 1..5; index 0 is the base value.
bool has_increment( const US_CosedComponent& comp )
{
   for ( int ii = 1; ii < 6; ii++ )
   {
      if ( comp.dens_coeff[ii] != 0.0 || comp.visc_coeff[ii] != 0.0 )
      {
         return true;
      }
   }
   return false;
}
} // namespace

bool US_CosedComponent::getInfoFromDB( IUS_DB2* db, QString* error )
{
   if ( error != nullptr )
   {
      error->clear();
   }
   if ( db == nullptr )
   {
      if ( error != nullptr )
      {
         *error = QObject::tr( "No database connection." );
      }
      return false;
   }

   QStringList q( "get_cosed_component_info" );
   q << componentID;

   db->query( q );
   if ( db->lastErrno() != IUS_DB2::OK || !db->next() )
   {
      return false;
   }

   const QString     rowName       = db->value( 0 ).toString();
   const QVariant    concVar       = db->value( 1 );
   bool              concOk        = false;
   const double      rowConc       = concVar.toDouble( &concOk );
   const QVariant    sVar          = db->value( 2 );
   bool              sOk           = false;
   const double      rowS          = sVar.toDouble( &sOk ) * 1E-13;
   const QVariant    dVar          = db->value( 3 );
   bool              dOk           = false;
   const double      rowD          = dVar.toDouble( &dOk ) * 1E-6;
   const QString     rawDensity    = db->value( 4 ).toString();
   const QStringList density       = rawDensity.split( ' ', Qt::SkipEmptyParts );
   const QString     rawViscosity  = db->value( 5 ).toString();
   const QStringList viscosity     = rawViscosity.split( ' ', Qt::SkipEmptyParts );
   const bool        rowOverlaying = US_Util::bool_flag( db->value( 6 ).toString() );
   const QString     rowGuid       = db->value( 7 ).toString();
   const QVariant    vbarVar       = db->value( 8 );
   bool              vbarOk        = false;
   const double      rowVbar       = vbarVar.toDouble( &vbarOk );

   const auto        reportInvalidField = [&]( const QString& field, const QString& rawValue )
   {
      const QString msg = QObject::tr( "Co-sedimenting component \"%1\" has invalid %2 \"%3\"." )
                             .arg( cosedComponentLabel( rowName, componentID ), field, rawValue );
      if ( error != nullptr )
      {
         *error = msg;
      }
      qDebug() << msg;
      return false;
   };

   double rowDens[6];
   double rowVisc[6];
   if ( !concOk || !std::isfinite( rowConc ) )
   {
      return reportInvalidField( QStringLiteral( "concentration" ), concVar.toString() );
   }
   if ( !sOk || !std::isfinite( rowS ) )
   {
      return reportInvalidField( QStringLiteral( "sedimentation coefficient" ), sVar.toString() );
   }
   if ( !dOk || !std::isfinite( rowD ) )
   {
      return reportInvalidField( QStringLiteral( "diffusion coefficient" ), dVar.toString() );
   }
   if ( !vbarOk || !std::isfinite( rowVbar ) )
   {
      return reportInvalidField( QStringLiteral( "vbar" ), vbarVar.toString() );
   }
   if ( !parseCoefficients( density, rowDens ) )
   {
      return reportInvalidField( QStringLiteral( "density coefficients" ), rawDensity );
   }
   if ( !parseCoefficients( viscosity, rowVisc ) )
   {
      return reportInvalidField( QStringLiteral( "viscosity coefficients" ), rawViscosity );
   }

   US_CosedComponent candidate;
   candidate.name        = rowName;
   candidate.componentID = componentID;
   candidate.conc        = rowConc;
   candidate.d_coeff     = rowD;
   QString validationError;
   if ( !validateCosedValues( candidate, &validationError ) )
   {
      if ( error != nullptr )
      {
         *error = validationError;
      }
      qDebug() << validationError;
      return false;
   }

   id                   = componentID.toInt();
   name                 = rowName;
   conc                 = rowConc;
   s_coeff              = rowS;
   d_coeff              = rowD;
   overlaying           = rowOverlaying;
   GUID                 = rowGuid;
   vbar                 = rowVbar;
   concentration_offset = 0.0;
   for ( int i = 0; i < 6; i++ )
   {
      dens_coeff[i] = rowDens[i];
      visc_coeff[i] = rowVisc[i];
   }
   return true;
}

void US_CosedComponent::component( QXmlStreamReader& xml, QList<US_CosedComponent>& componentList, QList<QString>& componentIDList )
{
   US_CosedComponent bc;
   if ( readCosedComponentXml( xml, bc ) )
   {
      componentList << bc;
      componentIDList << bc.componentID;
   }
}

int US_CosedComponent::saveToDB( IUS_DB2* db, const int buffer_ID, QString* error )
{
   if ( error != nullptr )
   {
      error->clear();
   }
   if ( db == nullptr )
   {
      if ( error != nullptr )
      {
         *error = QObject::tr( "No database connection." );
      }
      return -9;
   }
   if ( !validateCosedValues( *this, error ) || !validateCosedGuid( *this, error ) )
   {
      return -4;
   }

   QStringList q;
   q << "get_cosed_componentID" << GUID;
   db->query( q );

   const int status = db->lastErrno();
   if ( status != IUS_DB2::OK && status != IUS_DB2::NOROWS )
   {
      if ( error != nullptr )
      {
         *error = db->lastError();
      }
      qDebug() << "get_cosed_componentID error=" << status;
      return -9;
   }

   const QString density   = formatCoefficients( dens_coeff );
   const QString viscosity = formatCoefficients( visc_coeff );
   const QString concStr   = QString::number( conc, 'g', 12 );
   const QString sStr      = QString::number( s_coeff * 1e13, 'g', 12 );
   const QString dStr      = QString::number( d_coeff * 1e6, 'g', 12 );
   const QString vbarStr   = QString::number( vbar, 'g', 12 );

   if ( status == IUS_DB2::NOROWS )
   {
      q.clear();
      q << "add_cosed_component" << GUID << QString::number( buffer_ID ) << name << concStr << sStr << dStr
        << US_Util::bool_string( overlaying ) << density << viscosity << vbarStr;

      db->statusQuery( q );
      const int addStatus = db->lastErrno();
      if ( addStatus != IUS_DB2::OK )
      {
         if ( error != nullptr )
         {
            *error = db->lastError();
         }
         qDebug() << "add_cosed_component error=" << addStatus;
         return -1;
      }

      const int idCosedComponent = db->lastInsertID();
      qDebug() << "cosed_component_ID for new cosed component:" << idCosedComponent;
      componentID = QString::number( idCosedComponent );
      id          = idCosedComponent;
      return id;
   }

   if ( !db->next() )
   {
      qDebug() << "get_cosed_componentID returned no row for GUID=" << GUID;
      if ( error != nullptr )
      {
         *error = QObject::tr( "Cosedimenting component lookup returned no row for GUID %1." ).arg( GUID );
      }
      return -9;
   }

   const QString cosed_compID = db->value( 0 ).toString();
   const int     existingId   = cosed_compID.toInt();

   q.clear();
   q << "update_cosed_component" << QString::number( buffer_ID ) << cosed_compID << name << concStr << sStr << dStr
     << US_Util::bool_string( overlaying ) << density << viscosity << vbarStr;

   db->statusQuery( q );
   const int updateStatus = db->lastErrno();
   if ( updateStatus != IUS_DB2::OK )
   {
      if ( error != nullptr )
      {
         *error = db->lastError();
      }
      qDebug() << "update_cosed_component error=" << updateStatus;
      return -1;
   }

   id          = existingId;
   componentID = cosed_compID;
   return id;
}

US_CosedComponent US_CosedComponent::clone() const
{
   return *this;
}

bool US_CosedComponent::operator==( const US_CosedComponent& c ) const
{
   if ( name != c.name )
   {
      return false;
   }
   // Compare the coefficients, not the arrays' addresses
   if ( !std::equal( std::begin( dens_coeff ), std::end( dens_coeff ), std::begin( c.dens_coeff ) ) )
   {
      return false;
   }
   if ( !std::equal( std::begin( visc_coeff ), std::end( visc_coeff ), std::begin( c.visc_coeff ) ) )
   {
      return false;
   }
   if ( s_coeff != c.s_coeff )
   {
      return false;
   }
   if ( d_coeff != c.d_coeff )
   {
      return false;
   }
   if ( vbar != c.vbar )
   {
      return false;
   }
   if ( !fuzzyEqualConc( conc, c.conc ) )
   {
      return false;
   }
   if ( overlaying != c.overlaying )
   {
      return false;
   }
   if ( concentration_offset != c.concentration_offset )
   {
      return false;
   }
   return true;
}

//-------------  US_Buffer
US_Buffer::US_Buffer()
{
   compressibility = 0.0;
   pH              = WATER_PH;
   density         = DENS_20W;
   viscosity       = VISC_20W;
   manual          = false;
   replace_spectrum = false;
   new_or_changed_spectrum = false;
   person       .clear();
   bufferID     .clear();
   GUID         .clear();
   description  .clear();
   extinction   .clear();
   refraction   .clear();
   fluorescence .clear();
   component    .clear();
   cosed_component.clear();
   componentIDs .clear();
   cosed_componentIDs.clear();
   concentration.clear();
}

void US_Buffer::getSpectrum( IUS_DB2* db, const QString& type )
{
   QStringList q;
   q << "get_spectrum" << bufferID << "Buffer" << type;

   qDebug() << "GetSpectrum: " << q;
   
   db->query( q );

   while ( db->next() )
   {
     double lambda = db->value( 1 ).toDouble();
     double value  = db->value( 2 ).toDouble();
                  
      if ( type == "Extinction" ){
         extinction[ lambda ] = value;
         qDebug() << "Buffer->extinction details: " << lambda << " " << value;
      }
      else if ( type == "Refraction" )
         refraction[ lambda ] = value;
      else
         fluorescence[ lambda ] = value;
   }
}

void US_Buffer::putSpectrum( IUS_DB2* db, const QString& type ) const
{
   QStringList q;
   q << "new_spectrum" << bufferID << "Buffer" << type << "" << "";

   // We have to delete previous buffer->extinction from DB if spectrum updated from 'Edit Existing Buffer'

   qDebug() << "WritingSpectrum to DB: " << q;
   if ( type == "Extinction" )
   {
     
      QList< double > keys = extinction.keys();

      for ( int i = 0; i < keys.size(); i++ )
      {
         double wavelength = keys[ i ];
         q[ 4 ] = QString::number( wavelength, 'f', 1 );
         q[ 5 ] = QString::number( extinction[ wavelength ], 'e', 4 );
         qDebug() << "Buffer->extinction details: " << wavelength << " " << extinction[ wavelength ];
         db->statusQuery( q );
      }
   }

   else if ( type == "Refraction" )
   {
      QList< double > keys = refraction.keys();

      for ( int i = 0; i < keys.size(); i++ )
      {
         double wavelength = keys[ i ];
         q[ 4 ] = QString::number( wavelength, 'f', 1 );
         q[ 5 ] = QString::number( refraction[ wavelength ], 'e', 4 );
         db->statusQuery( q );
      }
   }

   else
   {
      QList< double > keys = fluorescence.keys();

      for ( int i = 0; i < keys.size(); i++ )
      {
         double wavelength = keys[ i ];
         q[ 4 ] = QString::number( wavelength, 'f', 1 );
         q[ 5 ] = QString::number( fluorescence[ wavelength ], 'e', 4 );
         db->statusQuery( q );
      }
   }
}

bool US_Buffer::writeToDisk( const QString& filename, QString* error ) const
{
   if ( error != nullptr )
   {
      error->clear();
   }

   for ( const US_CosedComponent& cc : std::as_const( cosed_component ) )
   {
      QString validationError;
      if ( !validateCosedValues( cc, &validationError ) )
      {
         if ( error != nullptr )
         {
            *error = validationError;
         }
         qDebug() << validationError;
         return false;
      }
   }

   QFile file( filename );
   if ( ! file.open( QIODevice::WriteOnly | QIODevice::Text) )
   {
      if ( error != nullptr )
      {
         *error = QObject::tr( "Cannot open file for writing: %1" ).arg( filename );
      }
       qDebug() << "Cannot open file for writing: " << filename;
       return false;
   }

   QXmlStreamWriter xml( &file );
   xml.setAutoFormatting( true );

   xml.writeStartDocument();
   xml.writeDTD         ( "<!DOCTYPE US_Buffer>" );
   xml.writeStartElement( "BufferData" );
   xml.writeAttribute   ( "version", "1.0" );
   
   xml.writeStartElement( "buffer" );
   xml.writeAttribute( "id"         , "0" ); // buffers written to disk get bufferID "0"
   xml.writeAttribute( "guid"       , GUID     );
   xml.writeAttribute( "description", description );
   xml.writeAttribute( "ph"         , QString::number( pH       , 'f', 5 ) );
   xml.writeAttribute( "density"    , QString::number( density  , 'f', 6 ) );
   xml.writeAttribute( "viscosity"  , QString::number( viscosity, 'f', 5 ) );
   xml.writeAttribute( "compressibility", 
                                QString::number( compressibility, 'e', 4 ) );
   xml.writeAttribute( "manual"     , US_Util::bool_string( manual ) );

   for ( int i = 0; i < component.size(); i++ )
   {
      xml.writeStartElement( "component" );
      xml.writeAttribute( "id"           , componentIDs[ i ] );
      xml.writeAttribute( "concentration", 
            QString::number( concentration[ i ], 'f', 5 ) );
      xml.writeEndElement(); // component
   }

   for ( int i = 0; i < cosed_component.size(); i++ )
   {
      const US_CosedComponent& bc = cosed_component[i];
      xml.writeStartElement( "cosed_component" );
      xml.writeAttribute( "id", bc.componentID.isEmpty() ? QString::number( i ) : bc.componentID );
      xml.writeAttribute( "name", bc.name );
      xml.writeAttribute( "GUID", bc.GUID );
      xml.writeAttribute( "concentration", QString::number( bc.conc, 'g', 12 ) );
      xml.writeAttribute( "sedimentationCoefficient", QString::number( bc.s_coeff * 1E+13, 'g', 12 ) );
      xml.writeAttribute( "diffusionCoefficient", QString::number( bc.d_coeff * 1E+6, 'g', 12 ) );
      xml.writeAttribute( "overlaying", US_Util::bool_string( bc.overlaying ) );
      xml.writeAttribute( "vbar", QString::number( bc.vbar, 'g', 12 ) );

      const auto writeCoefficients = [&xml]( const char* tag, const double* coeff )
      {
         xml.writeStartElement( tag );
         for ( int j = 0; j < 6; j++ )
         {
            const QString factor = QString::asprintf( "c%i", j );
            const QString value  = QString::number( coeff[j], 'g', 12 );
            xml.writeAttribute( factor, value );
         }
         xml.writeEndElement();
      };

      writeCoefficients( "densityCoefficients", bc.dens_coeff );
      writeCoefficients( "viscosityCoefficients", bc.visc_coeff );

      xml.writeEndElement(); // cosed_component
   }

   xml.writeStartElement( "spectrum" );

   // Each spectrum is written at its own wavelengths.
   const auto writeSpectrum = [&xml]( const char* name, const QMap<double, double>& values )
   {
      for ( auto it = values.constBegin(); it != values.constEnd(); ++it )
      {
         xml.writeStartElement( name );
         xml.writeAttribute( "wavelength", QString::number( it.key(), 'f', 1 ) );
         xml.writeAttribute( "value", QString::number( it.value(), 'e', 4 ) );
         xml.writeEndElement();
      }
   };
   writeSpectrum( "extinction", extinction );
   writeSpectrum( "refraction", refraction );
   writeSpectrum( "fluorescence", fluorescence );

   xml.writeEndElement(); // spectrum
   xml.writeEndElement(); // buffer
   xml.writeEndElement(); // US_Buffer
   xml.writeEndDocument();

   return !xml.hasError() && file.flush() && file.error() == QFileDevice::NoError;
}

bool US_Buffer::readFromDB( IUS_DB2* db, const QString& bufID, QString* error )
{
   if ( error != nullptr )
   {
      error->clear();
   }

   QStringList q( "get_buffer_info" );
   q << bufID;   // bufferID from list widget entry

   qDebug() << "Reading from DB, BufferID: " << q;

   db->query( q );
   if ( db->lastErrno() != IUS_DB2::OK || !db->next() )
   {
      return false;
   }

   // Load into a copy; this buffer changes only when every query succeeds.
   US_Buffer loaded       = *this;
   loaded.bufferID        = bufID;
   loaded.GUID            = db->value( 0 ).toString();
   loaded.description     = db->value( 1 ).toString();
   loaded.compressibility = db->value( 2 ).toString().toDouble();
   loaded.pH              = db->value( 3 ).toString().toDouble();
   loaded.viscosity       = db->value( 4 ).toString().toDouble();
   loaded.density         = db->value( 5 ).toString().toDouble();
   loaded.person          = db->value( 7 ).toString();
   int manx               = loaded.description.indexOf( "  [M]" );
   if ( manx > 0 )
   {
      loaded.manual      = true;
      loaded.description = loaded.description.left( manx ).simplified();
   }
   else
      loaded.manual = US_Util::bool_flag( db->value( 6 ).toString() );

   loaded.component.clear();
   loaded.cosed_component.clear();
   loaded.componentIDs.clear();
   loaded.cosed_componentIDs.clear();
   loaded.concentration.clear();
   q                   .clear();

   q << "get_buffer_components" << bufID;

   db->query( q );
   int status = db->lastErrno();
   if ( status != IUS_DB2::OK  &&  status != IUS_DB2::NOROWS )
   {
      qDebug() << "get_buffer_components error=" << status;
      return false;
   }

   while ( db->next() )
   {
      loaded.componentIDs << db->value( 0 ).toString();
      loaded.concentration << db->value( 4 ).toString().toDouble();
   }

   for ( int i = 0; i < loaded.componentIDs.size(); i++ )
   {
      US_BufferComponent bc;
      bc.componentID = loaded.componentIDs[i];
      if ( !bc.getInfoFromDB( db ) )
      {
         qDebug() << "get_buffer_component_info failed for component" << bc.componentID;
         return false;
      }
      loaded.component << bc;
   }

   q.clear();
   q << "get_cosed_components" << bufID;

   db->query( q );
   status = db->lastErrno();
   if ( status != IUS_DB2::OK && status != IUS_DB2::NOROWS )
   {
      const QString dbError = db->lastError();
      if ( error != nullptr )
      {
         *error = dbError;
      }
      qDebug() << "get_cosed_components error=" << status << dbError;
      return false;
   }

   while ( db->next() )
   {
      loaded.cosed_componentIDs << db->value( 0 ).toString();
   }

   for ( const auto& cosed_componentID : std::as_const( loaded.cosed_componentIDs ) )
   {
      US_CosedComponent bc;
      bc.componentID = cosed_componentID;
      if ( !bc.getInfoFromDB( db, error ) )
      {
         qDebug() << "get_cosed_component_info failed for component" << bc.componentID;
         return false;
      }
      loaded.cosed_component << bc;
   }

   // A buffer without a stored profile has no extinction values.
   QString compType("Buffer");
   QString valType("molarExtinction");
   loaded.extinction.clear();
   US_ExtProfile::fetch_eprofile( db, bufID.toInt(), compType, valType, loaded.extinction );

   *this = loaded;
   return true;
}

int US_Buffer::saveToDB( IUS_DB2* db, const QString private_buffer, QString* error )
{
   if ( error != nullptr )
   {
      error->clear();
   }

   QSet<QString> seenGuids;
   QSet<QString> seenUpperNames;
   QSet<QString> seenLowerNames;
   for ( const US_CosedComponent& cc : std::as_const( cosed_component ) )
   {
      if ( !validateCosedValues( cc, error ) || !validateCosedGuid( cc, error ) )
      {
         return -4;
      }
      const QString guidKey = cc.GUID.toCaseFolded();
      if ( seenGuids.contains( guidKey ) )
      {
         if ( error != nullptr )
         {
            *error = cc.GUID.isEmpty() ? QObject::tr( "Duplicate empty GUID among co-sedimenting components." )
                                       : QObject::tr( "Duplicate co-sedimenting component GUID \"%1\"." ).arg( cc.GUID );
         }
         return -4;
      }
      seenGuids.insert( guidKey );

      QSet<QString>& layerNames = cc.overlaying ? seenUpperNames : seenLowerNames;
      if ( layerNames.contains( cc.name ) )
      {
         if ( error != nullptr )
         {
            *error = QObject::tr( "Duplicate co-sedimenting component \"%1\" in the %2 layer." )
                        .arg( cc.name, cc.overlaying ? QObject::tr( "upper" ) : QObject::tr( "lower" ) );
         }
         return -4;
      }
      layerNames.insert( cc.name );
   }

   int idBuffer = 0;
   QStringList q;
   q << "get_bufferID" << GUID;
   db->query( q );

   int     ncomp    = component.size();
   int     status   = db->lastErrno();
   QString descrip  = description;
   int     manx     = descrip.indexOf( "  [M]" );

   if ( manx > 0 ) {
	  descrip       = descrip.left( manx ).simplified();
   }

   if ( status != IUS_DB2::OK  &&  status != IUS_DB2::NOROWS )
   {
      if ( error != nullptr )
      {
         *error = db->lastError();
      }
      qDebug() << "get_bufferID error=" << status;
      return -9;
   }

   // Transaction control drains query results: capture the existing ID first.
   if ( status == IUS_DB2::OK )
   {
      if ( !db->next() )
      {
         if ( error != nullptr )
         {
            *error = QObject::tr( "Buffer lookup returned no row." );
         }
         return -9;
      }
      idBuffer = db->value( 0 ).toInt();
   }

   US_DB2Transaction transaction( db );
   QString           transactionError;
   if ( !transaction.begin( transactionError ) )
   {
      if ( error != nullptr )
      {
         *error = transactionError;
      }
      qWarning() << "buffer transaction begin failed:" << transactionError;
      return -7;
   }
   const bool                 ownsTransaction  = transaction.owns();
   const QString              previousID       = bufferID;
   const QStringList          previousCosedIDs = cosed_componentIDs;
   QList<QPair<int, QString>> previousCosedComponentIDs;
   previousCosedComponentIDs.reserve( cosed_component.size() );
   for ( const US_CosedComponent& cc : std::as_const( cosed_component ) )
   {
      previousCosedComponentIDs.append( { cc.id, cc.componentID } );
   }
   const auto fail = [&]( int code )
   {
      bufferID           = previousID;
      cosed_componentIDs = previousCosedIDs;
      for ( int i = 0; i < cosed_component.size() && i < previousCosedComponentIDs.size(); ++i )
      {
         cosed_component[i].id          = previousCosedComponentIDs[i].first;
         cosed_component[i].componentID = previousCosedComponentIDs[i].second;
      }
      if ( error != nullptr && error->isEmpty() )
      {
         *error = db->lastError();
      }
      QString rollbackError;
      if ( !transaction.rollback( rollbackError ) )
      {
         if ( error != nullptr )
         {
            *error += QObject::tr( "\nRollback could not be confirmed: %1" ).arg( rollbackError );
         }
         qWarning() << "buffer rollback could not be confirmed:" << rollbackError;
         return -10;
      }
      return code;
   };

   if ( status == IUS_DB2::NOROWS )
   {  // There is no buffer with the given GUID, so create a new one
      q.clear();
      q << "new_buffer"
        << GUID
        << descrip
        << QString::number( compressibility, 'e', 4 )
        << QString::number( pH             , 'f', 4 )
        << QString::number( density        , 'f', 6 )
        << QString::number( viscosity      , 'f', 5 )
        << US_Util::bool_string( manual )
        << private_buffer                              // Private
        << QString::number( US_Settings::us_inv_ID() );

      db->statusQuery( q );

      if ( db->lastErrno() != IUS_DB2::OK )
      {
         qDebug() << "new_buffer error=" << db->lastErrno();
         return fail( -1 );
      }

      idBuffer    = db->lastInsertID();
	  bufferID = QString::number( idBuffer );
      qDebug() << "bufferID for new buffer: " << bufferID;
   }

   else
   {
      // The buffer exists, so update it
      bufferID        = QString::number( idBuffer ); // class variable string buffer id
	  
      qDebug() << "BufferID in saveToDB(): " << bufferID;
      q.clear();
      q << "update_buffer"
        << bufferID
        << descrip
        << QString::number( compressibility, 'e', 4 )
        << QString::number( pH             , 'f', 4 )
        << QString::number( density        , 'f', 6 )
        << QString::number( viscosity      , 'f', 5 )
        << US_Util::bool_string( manual )
        << private_buffer;                             // Private
      db->statusQuery( q );

      if ( db->lastErrno() != IUS_DB2::OK )
      {
         qDebug() << "update_buffer error=" << db->lastErrno();
         return fail( -2 );
      }

      // Delete any components, so any given are a new list
      q.clear();
      q << "delete_buffer_components" << bufferID;
      db->statusQuery( q );
      status    = db->lastErrno();
      if ( status != IUS_DB2::OK   &&  status != IUS_DB2::NOROWS )
      {
         qDebug() << "delete_buffer_components error=" << db->lastErrno();
         return fail( -3 );
      }

      // Cosedimenting links have their own procedure, so clients that only replace
      // components keep them. Called even when the list is empty, to clear removals.
      q.clear();
      q << "delete_buffer_cosed_components" << bufferID;
      db->statusQuery( q );
      status = db->lastErrno();
      if ( status != IUS_DB2::OK && status != IUS_DB2::NOROWS )
      {
         qDebug() << "delete_buffer_cosed_components error=" << status;
         return fail( -3 );
      }
   }

   qDebug() << "bufferID before adding components called: " << bufferID;

   for ( int i = 0; i < ncomp; i++ )
   {
      q.clear();
      q << "add_buffer_component"
        << bufferID
        << component[ i ].componentID
        << QString::number( concentration[ i ], 'f', 5 );
      db->statusQuery( q );

      if ( db->lastErrno() != IUS_DB2::OK )
      {
         qDebug() << "add_buffer_component i,error=" << i << db->lastErrno();
         return fail( -4 );
      }
   }

   qDebug() << "bufferID before adding cosed components called:" << bufferID;

   QStringList savedCosedIDs;
   savedCosedIDs.reserve( cosed_component.size() );
   for ( US_CosedComponent& cc : cosed_component )
   {
      QString   cosedError;
      const int IDcosed = cc.saveToDB( db, bufferID.toInt(), error != nullptr ? &cosedError : nullptr );

      if ( IDcosed < 0 || db->lastErrno() != IUS_DB2::OK )
      {
         if ( error != nullptr && !cosedError.isEmpty() )
         {
            *error = cosedError;
         }
         qDebug() << "add_cosed_component id,result=" << cc.componentID << IDcosed << cosedError;
         return fail( -4 );
      }
      savedCosedIDs << cc.componentID;
   }
   cosed_componentIDs = savedCosedIDs;

   qDebug() << "bufferID before putSpectrum() called: " << bufferID;

   QString compType("Buffer");
   QString valType("molarExtinction");
   qDebug() << "bufferID for extProfile: " << bufferID;

   if ( !extinction.isEmpty() && new_or_changed_spectrum )
   {
      // Create the profile, or replace a stored one (whose old values are discarded).
      QMap<double, double> stored;
      int profileID = replace_spectrum ? US_ExtProfile::fetch_eprofile( db, bufferID.toInt(), compType, valType, stored ) : -1;

      // A failed create returns -1; update reports success directly.
      if ( profileID == -1 ? US_ExtProfile::create_eprofile( db, bufferID.toInt(), compType, valType, extinction ) < 1
                           : !US_ExtProfile::update_eprofile( db, profileID, bufferID.toInt(), compType, valType, extinction ) )
      { // The spectrum is still new or changed; a later save retries it
         qDebug() << "extinction profile write failed for buffer" << bufferID;
         return fail( -5 );
      }
   }
   //putSpectrum( db, "Extinction" );
   //putSpectrum( db, "Refraction" );
   //putSpectrum( db, "Fluorescence" );

   // A run import owns the encompassing transaction. Its caller must roll back
   // on any error. The ID is provisional; keep spectrum flags pending and do
   // not publish a disk copy of data that the owner may still roll back.
   if ( !ownsTransaction )
   {
      return bufferID.toInt();
   }

   if ( !transaction.commit( transactionError ) )
   {
      if ( error != nullptr )
      {
         *error = transactionError;
      }
      qWarning() << "buffer commit failed:" << transactionError;
      return fail( -8 );
   }
   if ( !extinction.isEmpty() && new_or_changed_spectrum )
   {
      replace_spectrum        = false;
      new_or_changed_spectrum = false;
   }

   // The disk copy is made only after a confirmed DB commit.
   // Also write to to disk
   // A missing buffers directory is created; only a real write failure is reported.
   bool    newFile;
   QString path     = US_Settings::dataDir() + "/buffers";
   QDir().mkpath( path );
   QString filename = get_filename( path, GUID, newFile );
   if ( !writeToDisk( filename ) )
   {
      if ( error != nullptr )
      {
         *error = QObject::tr( "Could not write local buffer file: %1" ).arg( filename );
      }
      qDebug() << "buffer disk copy failed:" << filename;
      return -6;
   }

   qDebug() << "bufferID upon saveToDB() completion: " << bufferID;

   return bufferID.toInt();
}


bool US_Buffer::readFromDisk( const QString& filename, QString* error )
{
   if ( error != nullptr )
   {
      error->clear();
   }

   QFile file( filename );
   
   if ( ! file.open( QIODevice::ReadOnly | QIODevice::Text) )
   {
      if ( error != nullptr )
      {
         *error = QObject::tr( "Cannot open file for reading: %1" ).arg( filename );
      }
       qDebug() << "Cannot open file for reading: " << filename;
       return false;
   }

   QXmlStreamReader xml( &file );

   // Load into a copy; this buffer changes only when the file holds a complete,
   // well-formed buffer. The file's spectra replace the ones already held.
   US_Buffer        loaded = *this;
   loaded.extinction.clear();
   loaded.refraction.clear();
   loaded.fluorescence.clear();
   bool found = false;

   while ( ! xml.atEnd() )
   {
      xml.readNext();

      if ( xml.isStartElement() && xml.name() == "buffer" && !found )
      {
         if ( !loaded.readBuffer( xml, error ) )
         {
            file.close();
            qDebug() << "Cannot read buffer from file: " << filename << "invalid buffer record";
            return false;
         }
         found = true;
      }
   }

   file.close();

   if ( xml.hasError() || !found )
   {
      const QString reason = found ? xml.errorString() : QObject::tr( "no buffer element" );
      if ( error != nullptr )
      {
         *error = reason;
      }
      qDebug() << "Cannot read buffer from file: " << filename << reason;
      return false;
   }

   *this = loaded;
   return true;
}

QString US_Buffer::get_filename(
      const QString& path, const QString& guid, bool& newFile )
{
   return
      US_DataFiles::get_filename( path, guid, "B", "buffer", "guid", newFile );
}

bool US_Buffer::readBuffer( QXmlStreamReader& xml, QString* error )
{
   QXmlStreamAttributes a = xml.attributes();

   bufferID        = a.value( "id"          ).toString();
   GUID            = a.value( "guid"        ).toString();
   description     = a.value( "description" ).toString();
   compressibility = a.value( "compressibility" ).toString().toDouble();
   pH              = a.value( "ph"          ).toString().toDouble();
   density         = a.value( "density"     ).toString().toDouble();
   viscosity       = a.value( "viscosity"   ).toString().toDouble();
   manual          = US_Util::bool_flag( a.value( "manual" ).toString() );

   concentration.clear();
   componentIDs.clear();
   cosed_componentIDs.clear();
   component.clear();
   cosed_component.clear();

   while ( ! xml.atEnd() )
   {
      if ( xml.isEndElement()  &&  xml.name() == "buffer" ) break;

      if ( xml.isStartElement()  &&  xml.name() == "component" )
      {
         QXmlStreamAttributes a = xml.attributes();
         concentration << a.value( "concentration" ).toString().toDouble();
         componentIDs  << a.value( "id"            ).toString();
      }

      if ( xml.isStartElement() && xml.name() == "cosed_component" )
      {
         US_CosedComponent bc;
         if ( !readCosedComponentXml( xml, bc, error ) )
         {
            return false;
         }
         cosed_component << bc;
         cosed_componentIDs << bc.componentID;
      }

      if ( xml.isStartElement()  &&  xml.name() == "spectrum" )
         readSpectrum( xml );

      xml.readNext();
   }

   return true;
}

void US_Buffer::readSpectrum( QXmlStreamReader& xml )
{
   while ( ! xml.atEnd() )
   {
      if ( xml.isEndElement()  &&  xml.name() == "spectrum" ) break;

      if ( xml.isStartElement()  &&  xml.name() == "extinction" )
      {
         QXmlStreamAttributes a = xml.attributes();
         extinction[ a.value( "wavelength" ).toString().toDouble() ] =
            a.value( "value" ).toString().toDouble();
      }

      if ( xml.isStartElement()  &&  xml.name() == "refraction" )
      {
         QXmlStreamAttributes a = xml.attributes();
         refraction[ a.value( "wavelength" ).toString().toDouble() ] =
            a.value( "value" ).toString().toDouble();
      }

      if ( xml.isStartElement()  &&  xml.name() == "fluorescence" )
      {
         QXmlStreamAttributes a = xml.attributes();
         fluorescence[ a.value( "wavelength" ).toString().toDouble() ] =
            a.value( "value" ).toString().toDouble();
      }

      xml.readNext();
   }
}

void US_Buffer::compositeCoeffs( double* d_coeff, double* v_coeff )
{
   int    ncomp = component.size();    // Number of buffer components

   if ( ncomp == 0 )
      return;                          // If 0, nothing to do

   // Pre-remove water value from components beyond first
   d_coeff[ 0 ] = (double)( 1 - ncomp ) * DENS_20W;
   v_coeff[ 0 ] = (double)( 1 - ncomp ) * VISC_20W;

   for ( int ii = 1; ii < 6; ii++ )
   { // Initialize other coefficients to zero
      d_coeff[ ii ] = 0.0;
      v_coeff[ ii ] = 0.0;
   }
   
   double sumc1 = 0.0;
   double sumcr = 0.0;
   double sumc2 = 0.0;
   double sumc3 = 0.0;
   double sumc4 = 0.0;

   for ( int ii = 0; ii < ncomp; ii++ )
   { // Sum concentration and coefficient values
      double c1     = concentration[ ii ];  // c ^ 1
      double cr     = sqrt( c1 );           // c ^ 0.5
      double c2     = c1 * c1;              // c ^ 2
      double c3     = c2 * c1;              // c ^ 3
      double c4     = c3 * c1;              // c ^ 4
      sumc1        += c1;                   // Sum concentration terms
      sumcr        += cr;
      sumc2        += c2;
      sumc3        += c3;
      sumc4        += c4;

      // Accumulate weighted coefficient terms
      d_coeff[ 0 ] += component[ ii ].dens_coeff[ 0 ];
      d_coeff[ 1 ] += component[ ii ].dens_coeff[ 1 ] * cr;
      d_coeff[ 2 ] += component[ ii ].dens_coeff[ 2 ] * c1;
      d_coeff[ 3 ] += component[ ii ].dens_coeff[ 3 ] * c2;
      d_coeff[ 4 ] += component[ ii ].dens_coeff[ 4 ] * c3;
      d_coeff[ 5 ] += component[ ii ].dens_coeff[ 5 ] * c4;

      v_coeff[ 0 ] += component[ ii ].visc_coeff[ 0 ];
      v_coeff[ 1 ] += component[ ii ].visc_coeff[ 1 ] * cr;
      v_coeff[ 2 ] += component[ ii ].visc_coeff[ 2 ] * c1;
      v_coeff[ 3 ] += component[ ii ].visc_coeff[ 3 ] * c2;
      v_coeff[ 4 ] += component[ ii ].visc_coeff[ 4 ] * c3;
      v_coeff[ 5 ] += component[ ii ].visc_coeff[ 5 ] * c4;
   }

   // Normalize coefficients and multiply by standard powers
   v_coeff[ 1 ] *= ( 1.0e-3 / sumcr );
   v_coeff[ 2 ] *= ( 1.0e-2 / sumc1 );
   v_coeff[ 3 ] *= ( 1.0e-3 / sumc2 );
   v_coeff[ 4 ] *= ( 1.0e-4 / sumc3 );
   v_coeff[ 5 ] *= ( 1.0e-6 / sumc4 );

   d_coeff[ 1 ] *= ( 1.0e-3 / sumcr );
   d_coeff[ 2 ] *= ( 1.0e-2 / sumc1 );
   d_coeff[ 3 ] *= ( 1.0e-3 / sumc2 );
   d_coeff[ 4 ] *= ( 1.0e-4 / sumc3 );
   d_coeff[ 5 ] *= ( 1.0e-6 / sumc4 );
}

bool US_Buffer::split_cosed_layers( const QList<US_CosedComponent>&   comps,
                                    QMap<QString, US_CosedComponent>& upper_cosed,
                                    QMap<QString, US_CosedComponent>& lower_cosed,
                                    QMap<QString, US_CosedComponent>& equal_cosed,
                                    QString*                          error )
{
   upper_cosed.clear();
   lower_cosed.clear();
   equal_cosed.clear();
   if ( error != nullptr )
   {
      error->clear();
   }

   QMap<QString, US_CosedComponent> upper_in;
   QMap<QString, US_CosedComponent> lower_in;
   for ( const US_CosedComponent& cc : comps )
   {
      QMap<QString, US_CosedComponent>& layer = cc.overlaying ? upper_in : lower_in;
      if ( layer.contains( cc.name ) )
      {
         if ( error != nullptr )
         {
            *error = QObject::tr( "Duplicate co-sedimenting component \"%1\" in the %2 layer." )
                        .arg( cc.name, cc.overlaying ? QObject::tr( "upper" ) : QObject::tr( "lower" ) );
         }
         return false;
      }
      layer[cc.name] = cc;
   }

   for ( auto it = upper_in.constBegin(); it != upper_in.constEnd(); ++it )
   {
      if ( !lower_in.contains( it.key() ) )
      {
         US_CosedComponent cc    = it.value();
         cc.overlaying           = true;
         cc.concentration_offset = 0.0;
         upper_cosed[it.key()]   = cc;
      }
   }

   for ( auto it = lower_in.constBegin(); it != lower_in.constEnd(); ++it )
   {
      US_CosedComponent lo = it.value();
      if ( !upper_in.contains( it.key() ) )
      {
         lo.overlaying           = false;
         lo.concentration_offset = 0.0;
         lower_cosed[it.key()]   = lo;
         continue;
      }

      US_CosedComponent up = upper_in.value( it.key() );
      if ( fuzzyEqualConc( up.conc, lo.conc ) )
      {
         US_CosedComponent eq    = ( has_increment( up ) && !has_increment( lo ) ) ? up : lo;
         eq.overlaying           = false;
         eq.concentration_offset = 0.0;
         equal_cosed[it.key()]   = eq;
      }
      else if ( up.conc > lo.conc )
      {
         up.overlaying           = true;
         up.concentration_offset = lo.conc;
         up.conc                 = up.conc - lo.conc;
         upper_cosed[it.key()]   = up;
      }
      else
      {
         lo.overlaying           = false;
         lo.concentration_offset = up.conc;
         lo.conc                 = lo.conc - up.conc;
         lower_cosed[it.key()]   = lo;
      }
   }

   return true;
}

void US_Buffer::dumpBuffer( void ) const
{
   qDebug() << "person         " << person;
   qDebug() << "bufferID       " << bufferID;
   qDebug() << "GUID           " << GUID;
   qDebug() << "description    " << description;
   qDebug() << "compressibility" << compressibility;
   qDebug() << "pH             " << pH;
   qDebug() << "density        " << density;
   qDebug() << "viscosity      " << viscosity;
   qDebug() << "extinction     " << extinction;
   qDebug() << "refraction     " << refraction;
   qDebug() << "fluorescence   " << fluorescence;
   qDebug() << "manual         " << manual;
   qDebug() << "Components     " << component.size();
   for ( int i = 0; i < component.size(); i++ )
   {
      qDebug() << component[ i ].name << concentration[ i ] << componentIDs[ i ];
   }
   qDebug() << "Cosed Components" << cosed_component.size();
   for ( const US_CosedComponent& cc : cosed_component )
   {
      qDebug() << cc.name << cc.conc << cc.overlaying << cc.componentID;
   }
};
