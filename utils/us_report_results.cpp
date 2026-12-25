//! \file us_report_results.cpp
#include "us_report_results.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QObject>
#include <cmath>

const QString US_ReportResults::checksum_placeholder = QStringLiteral( "@@US_REPORT_RESULTS_SHA256@@" );

QString       US_ReportResults::checksum_line( const QString& value )
{
   return QObject::tr( "Results checksum (SHA-256): %1<br>" ).arg( value );
}

void US_ReportResults::clear()
{
   run_ = QJsonObject();
   sections_.clear();
}

void US_ReportResults::set_run( const QString& key, const QJsonValue& value )
{
   run_.insert( key, value );
}

void US_ReportResults::add( const QString& section, const QJsonObject& entry )
{
   sections_[section].append( entry );
}

QJsonArray US_ReportResults::entries( const QString& section ) const
{
   return sections_.value( section );
}

QByteArray US_ReportResults::to_json() const
{
   QJsonObject root;
   root.insert( "version", version );
   root.insert( "run", run_ );
   for ( auto it = sections_.constBegin(); it != sections_.constEnd(); ++it )
   {
      if ( !it.value().isEmpty() )
      {
         root.insert( it.key(), it.value() );
      }
   }
   return QJsonDocument( root ).toJson( QJsonDocument::Compact );
}

QString US_ReportResults::sha256( const QByteArray& data )
{
   return QString::fromLatin1( QCryptographicHash::hash( data, QCryptographicHash::Sha256 ).toHex() );
}

QJsonValue US_ReportResults::number( double value )
{
   if ( !std::isfinite( value ) )
   {
      return QJsonValue( QJsonValue::Null );
   }
   return QJsonValue( value );
}

QJsonObject US_ReportResults::check( const QString& name, const QString& unit, const US_Calc::Gmp::RunCheckResult& result )
{
   QJsonObject entry;
   entry.insert( "check", name );
   entry.insert( "unit", unit );
   entry.insert( "measured", number( result.value ) );
   entry.insert( "target", number( result.check.target ) );
   entry.insert( "rule", rule_name( result.check.rule ) );
   const bool has_tolerance =
      result.check.rule != US_Calc::ToleranceRule::UpperLimit && result.check.rule != US_Calc::ToleranceRule::ExclusiveMinimum;
   entry.insert( "tolerance", has_tolerance ? number( result.check.tolerance ) : QJsonValue( QJsonValue::Null ) );
   entry.insert( "passed", result.passed );
   return entry;
}

QString US_ReportResults::rule_name( US_Calc::ToleranceRule rule )
{
   switch ( rule )
   {
      case US_Calc::ToleranceRule::RelativePercentOfTarget:
         return "relative_percent";
      case US_Calc::ToleranceRule::AbsolutePercentagePoints:
         return "absolute_percentage_points";
      case US_Calc::ToleranceRule::AbsoluteUnits:
         return "absolute_units";
      case US_Calc::ToleranceRule::UpperLimit:
         return "upper_limit";
      case US_Calc::ToleranceRule::ExclusiveMinimum:
         return "exclusive_minimum";
   }
   return QString();
}

QJsonObject US_ReportResults::triple( const QString& triple )
{
   QString text = triple;
   text.remove( '.' );
   QJsonObject entry;
   entry.insert( "cell", text.mid( 0, 1 ) );
   entry.insert( "channel", text.mid( 1, 1 ) );
   entry.insert( "wavelength", text.mid( 2 ) );
   return entry;
}
