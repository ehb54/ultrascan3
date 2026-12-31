//! \file us_chromatic_aberration.h
#ifndef US_CHROMATIC_ABERRATION_H
#define US_CHROMATIC_ABERRATION_H

#include "us_dataIO.h"
#include <QRegularExpression>
#include <cmath>
#include <utility>

//! One Optima profile, indexed by whole wavelength in nm. Offsets and radii are in cm.
class US_ChromaticAberration
{
   public:
      static constexpr int first = 190;
      static constexpr int last  = 800;

      bool                 isEmpty() const
      {
         return offsets.isEmpty();
      }

      //! Referenced offsets in cm, beginning at 190 nm, for read-only inspection.
      const QVector<double>& corrections() const
      {
         return offsets;
      }

      //! Replace the profile only after the entire file or database record validates.
      bool loadFile( const QString& text, QString& error )
      {
         return parse( text, false, error );
      }

      bool loadStored( const QString& text, QString& error )
      {
         return parse( text, true, error );
      }

      //! Rebase from the loaded values, including when a save is retried.
      bool normalized( double reference, QString& stored, QString& error ) const
      {
         if ( !validWavelength( reference ) )
         {
            error = "Select a whole reference wavelength from 190 to 800 nm.";
            return false;
         }
         QString result;
         for ( int i = 0; i < offsets.size(); ++i )
         {
            const double  delta   = offsets[i] - offsets[int( reference ) - first];
            const QString value   = QString::number( delta );
            bool          ok      = false;
            const float   rounded = value.toFloat( &ok );
            if ( !ok || !std::isfinite( rounded ) )
            {
               error = QString( "Invalid referenced correction at %1 nm." ).arg( first + i );
               return false;
            }
            result += " (" + QString::number( first + i ) + "," + value + ") ";
         }
         stored = result;
         return true;
      }

      //! Operate on an export copy. Validate the entire set before changing any triple.
      bool apply( QVector<US_DataIO::RawData>& data, QString& error ) const
      {
         if ( isEmpty() )
         {
            return true;
         }
         for ( const auto& triple : std::as_const( data ) )
         {
            if ( skipCorrection( triple ) )
            {
               continue;
            }
            if ( triple.scanData.isEmpty() || !validWavelength( triple.scanData.first().wavelength ) )
            {
               error = "No matching chromatic correction. Expected a scan at a whole wavelength from 190 to 800 nm.";
               return false;
            }
         }
         constexpr double increment = 1e-5; // AUC radial precision
         for ( auto& triple : data )
         {
            if ( skipCorrection( triple ) )
            {
               continue;
            }
            const double offset = offsets[int( triple.scanData.first().wavelength ) - first];
            if ( offset == 0.0 )
            {
               continue;
            }
            for ( double& radius : triple.xvalues )
            {
               radius = std::round( ( radius - offset ) / increment ) * increment;
            }
         }
         return true;
      }

   private:
      QVector<double> offsets;

      static bool     skipCorrection( const US_DataIO::RawData& triple )
      {
         // WI stores wavelengths on the x axis and a scan position in the wavelength field.
         return ( triple.type[0] == 'I' && triple.type[1] == 'P' ) || ( triple.type[0] == 'W' && triple.type[1] == 'I' );
      }

      static bool validWavelength( double nm )
      {
         return nm >= first && nm <= last && nm == int( nm );
      }

      bool parse( const QString& text, bool stored, QString& error )
      {
         QVector<double> values;
         error.clear();
         const QStringList rows = stored ? text.simplified().split( ' ' ) : text.split( QRegularExpression( "[\\r\\n]" ) );
         for ( QString row : rows )
         {
            row = row.trimmed();
            if ( row.isEmpty() || ( !stored && row.startsWith( '#' ) ) )
            {
               continue;
            }

            const int expected = first + int( values.size() );
            if ( expected > last )
            {
               error = "Unexpected data after 800 nm.";
               return false;
            }

            QStringList fields;
            if ( stored )
            {
               if ( row.startsWith( '(' ) && row.endsWith( ')' ) )
               {
                  fields = row.mid( 1, row.size() - 2 ).split( ',' );
               }
            }
            else
            {
               fields = row.replace( '"', ' ' ).replace( ',', ' ' ).simplified().split( ' ' );
            }

            bool         wavelengthOK = false;
            bool         valueOK      = false;
            const double wavelength   = fields.value( 0 ).toDouble( &wavelengthOK );
            const float  value        = fields.value( 1 ).toFloat( &valueOK );
            if ( fields.size() != 2 || !wavelengthOK || wavelength != expected || !valueOK || !std::isfinite( value ) )
            {
               error = QString( "Chromatic profile row %1 requires %2 nm and one finite correction." )
                          .arg( values.size() + 1 )
                          .arg( expected );
               return false;
            }
            values << double( value );
         }
         if ( values.size() != last - first + 1 && !( stored && values.isEmpty() ) )
         {
            error = QString( "Incomplete chromatic profile. Expected %1 nm next." ).arg( first + values.size() );
            return false;
         }
         offsets.swap( values );
         return true;
      }
};
#endif
