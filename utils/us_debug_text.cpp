//! \file us_debug_text.cpp
#include "us_debug_text.h"
#include "us_settings.h"

#include <QFile>
#include <QFileInfo>
#include <QSet>

#ifdef US3_HAS_DEBUG_TEXT_DEFAULTS_H
#include "us_debug_text_defaults.h"
#endif

#ifndef US3_COMPILED_DEFAULT_DEBUG_TEXT
#ifdef US3_DEFAULT_DEBUG_TEXT
#define US3_DBG_STRINGIFY_IMPL( ... ) #__VA_ARGS__
#define US3_DBG_STRINGIFY( ... ) US3_DBG_STRINGIFY_IMPL( __VA_ARGS__ )
#define US3_COMPILED_DEFAULT_DEBUG_TEXT US3_DBG_STRINGIFY( US3_DEFAULT_DEBUG_TEXT )
#else
#define US3_COMPILED_DEFAULT_DEBUG_TEXT ""
#endif
#endif

QStringList US_DebugText::Resolution::texts() const
{
   QStringList result;
   result.reserve( entries.size() );
   for ( const Entry& entry : entries )
   {
      result << entry.text;
   }
   return result;
}

bool US_DebugText::Resolution::source_of( const QString& key, Source* source ) const
{
   for ( const Entry& entry : entries )
   {
      if ( entry_key( entry.text ).compare( key, Qt::CaseInsensitive ) == 0 )
      {
         if ( source )
         {
            *source = entry.source;
         }
         return true;
      }
   }
   return false;
}

QString US_DebugText::entry_key( const QString& entry, bool* removed, QString* value )
{
   if ( removed )
   {
      *removed = false;
   }
   if ( value )
   {
      value->clear();
   }

   QString text = entry.simplified();
   if ( text.isEmpty() )
   {
      return QString();
   }

   if ( text.startsWith( QLatin1Char( '-' ) ) )
   {
      if ( removed )
      {
         *removed = true;
      }
      text = text.mid( 1 ).trimmed();
      if ( text.isEmpty() )
      {
         return QString();
      }
   }

   const int eq = text.indexOf( QLatin1Char( '=' ) );
   if ( eq >= 0 )
   {
      const QString before_eq = text.left( eq ).trimmed();
      if ( !before_eq.contains( QLatin1Char( ' ' ) ) )
      {
         if ( value )
         {
            *value = text.mid( eq + 1 ).trimmed();
         }
         return before_eq;
      }
   }

   const int sp = text.indexOf( QLatin1Char( ' ' ) );
   if ( sp < 0 )
   {
      return text;
   }
   if ( value )
   {
      *value = text.mid( sp + 1 ).trimmed();
   }
   return text.left( sp );
}

QStringList US_DebugText::parse_list( const QString& text )
{
   QStringList entries;
   for ( const QString& part : text.split( QLatin1Char( ',' ) ) )
   {
      const QString cleaned = part.simplified();
      if ( !cleaned.isEmpty() )
      {
         entries << cleaned;
      }
   }
   return entries;
}

QStringList US_DebugText::parse_file_content( const QByteArray& content )
{
   QStringList   entries;
   const QString text  = QString::fromUtf8( content );
   const auto    lines = text.split( QLatin1Char( '\n' ) );

   for ( QString line : lines )
   {
      if ( line.endsWith( QLatin1Char( '\r' ) ) )
      {
         line.chop( 1 );
      }
      const int hash = line.indexOf( QLatin1Char( '#' ) );
      if ( hash >= 0 )
      {
         line = line.left( hash );
      }
      entries << parse_list( line );
   }
   return entries;
}

QString US_DebugText::build_defaults_raw()
{
   QString raw = QString::fromUtf8( US3_COMPILED_DEFAULT_DEBUG_TEXT ).trimmed();
   if ( raw.size() >= 2 && raw.startsWith( QLatin1Char( '"' ) ) && raw.endsWith( QLatin1Char( '"' ) ) )
   {
      raw = raw.mid( 1, raw.size() - 2 ).trimmed();
   }
   return raw;
}

QStringList US_DebugText::build_defaults()
{
   return parse_list( build_defaults_raw() );
}

bool US_DebugText::ignore_build_defaults()
{
   const QString value = qEnvironmentVariable( "US3_DEBUG_DEFAULTS_IGNORE_BUILD" ).trimmed();
   return !value.isEmpty() && value != QLatin1String( "0" );
}

bool US_DebugText::ignore_site_defaults()
{
   const QString value = qEnvironmentVariable( "US3_DEBUG_DEFAULTS_IGNORE_SITE" ).trimmed();
   return !value.isEmpty() && value != QLatin1String( "0" );
}

QString US_DebugText::site_defaults_path( bool* env_override )
{
   const QString env_path = qEnvironmentVariable( "US3_DEBUG_DEFAULTS_FILE" ).trimmed();
   if ( !env_path.isEmpty() )
   {
      if ( env_override )
      {
         *env_override = true;
      }
      return env_path;
   }

   if ( env_override )
   {
      *env_override = false;
   }

   if ( ignore_site_defaults() )
   {
      return QString();
   }

   const QString base = US_Settings::appBaseDir();
   if ( base.isEmpty() )
   {
      return QString();
   }
   return base + QStringLiteral( "/etc/us3_debug_defaults" );
}

QString US_DebugText::source_name( Source source )
{
   switch ( source )
   {
      case Source::Build:
         return QStringLiteral( "build defaults" );
      case Source::SiteFile:
         return QStringLiteral( "site defaults" );
      case Source::Environment:
         return QStringLiteral( "US3_DEBUG_DEFAULTS" );
      case Source::User:
         return QStringLiteral( "user" );
   }
   return QStringLiteral( "user" );
}

bool US_DebugText::is_test_hook( const QString& key )
{
   static const QStringList hooks = {
      QStringLiteral( "fail_load_rank" ),
      QStringLiteral( "NodeSplit" ),
      QStringLiteral( "SimCacheStress" ),
      QStringLiteral( "SimCacheLimitMB" ),
   };
   return hooks.contains( key, Qt::CaseInsensitive );
}

QStringList US_DebugText::merge( const QStringList& base, const QStringList& higher )
{
   QVector<Layer> layers;
   layers.append( Layer{ Source::User, base } );
   layers.append( Layer{ Source::User, higher } );
   return resolve( layers ).texts();
}

US_DebugText::Resolution US_DebugText::resolve( const QVector<Layer>& layers )
{
   Resolution result;

   for ( const Layer& layer : layers )
   {
      QVector<Entry> layer_entries;
      QSet<QString>  overridden_keys;

      for ( const QString& raw : layer.entries )
      {
         const QString cleaned = raw.simplified();
         if ( cleaned.isEmpty() )
         {
            continue;
         }

         bool          removed = false;
         const QString key     = entry_key( cleaned, &removed );
         if ( key.isEmpty() )
         {
            continue;
         }

         if ( layer.source != Source::User && !removed && is_test_hook( key ) )
         {
            result.warnings
               << QStringLiteral( "debug_text %1 in %2 is a test hook and is ignored" ).arg( key, source_name( layer.source ) );
            continue;
         }

         const QString lkey = key.toLower();
         overridden_keys.insert( lkey );

         if ( removed )
         {
            // Drop any earlier entry for the same key within this layer as well
            for ( int ii = layer_entries.size() - 1; ii >= 0; --ii )
            {
               if ( entry_key( layer_entries[ii].text ).toLower() == lkey )
               {
                  layer_entries.removeAt( ii );
               }
            }
         }
         else
         {
            layer_entries.append( Entry{ cleaned, layer.source } );
         }
      }

      // Higher-precedence entries appear first, followed by lower-layer entries
      // whose keys were not overridden or removed.
      QVector<Entry> next_entries;
      next_entries.reserve( layer_entries.size() + result.entries.size() );
      for ( const Entry& entry : layer_entries )
      {
         next_entries.append( entry );
      }
      for ( const Entry& entry : result.entries )
      {
         const QString lkey = entry_key( entry.text ).toLower();
         if ( !overridden_keys.contains( lkey ) )
         {
            next_entries.append( entry );
         }
      }
      result.entries = next_entries;
   }

   return result;
}

US_DebugText::Resolution US_DebugText::load_installation_defaults( const QString& build_raw,
                                                                   const QString& site_path,
                                                                   bool           site_path_required,
                                                                   const QString& env_raw )
{
   QStringList site_entries;
   QStringList load_warnings;

   if ( !site_path.isEmpty() && ( site_path_required || QFileInfo::exists( site_path ) ) )
   {
      QFile file( site_path );
      if ( file.open( QIODevice::ReadOnly ) )
      {
         site_entries = parse_file_content( file.readAll() );
      }
      else
      {
         load_warnings << QStringLiteral( "Cannot open site debug defaults file \"%1\"" ).arg( site_path );
      }
   }

   QVector<Layer> layers;
   layers.append( Layer{ Source::Build, parse_list( build_raw ) } );
   layers.append( Layer{ Source::SiteFile, site_entries } );
   layers.append( Layer{ Source::Environment, parse_list( env_raw ) } );

   Resolution res = resolve( layers );
   res.warnings   = load_warnings + res.warnings;
   return res;
}

US_DebugText::Resolution US_DebugText::load_installation_defaults()
{
   bool          env_override = false;
   const QString site_path    = site_defaults_path( &env_override );
   const QString build_raw    = ignore_build_defaults() ? QString() : build_defaults_raw();
   return load_installation_defaults( build_raw, site_path, env_override, qEnvironmentVariable( "US3_DEBUG_DEFAULTS" ) );
}
