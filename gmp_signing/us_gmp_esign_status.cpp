//! \file us_gmp_esign_status.cpp
#include "us_gmp_esign_status.h"

#include <QJsonDocument>
#include <QJsonObject>

QString us_gmp_decision_text( US_GmpDecision decision )
{
   return decision == US_GmpDecision::Approve ? QStringLiteral( "Approve" ) : QStringLiteral( "Reject" );
}

int US_GmpEsignStatus::personIdOf( const QString& label )
{
   bool      ok = false;
   const int id = label.section( ".", 0, 0 ).toInt( &ok );
   return ok && id > 0 ? id : 0;
}

QString US_GmpEsignStatus::timeDateText( const QDateTime& utc )
{
   return utc.toUTC().toString( "MM-dd-yyyy hh:mm:ss" ) + " (UTC)";
}

bool US_GmpEsignStatus::parse( const QString& json, US_GmpEsignStatus& status, QString& error )
{
   QJsonParseError     parse_error;
   const QJsonDocument doc = QJsonDocument::fromJson( json.toUtf8(), &parse_error );
   if ( !doc.isObject() )
   {
      error = parse_error.error != QJsonParseError::NoError ? "eSignStatusJson is not JSON: " + parse_error.errorString()
                                                            : QStringLiteral( "eSignStatusJson is not an object" );
      return false;
   }

   const QJsonObject   object   = doc.object();
   const QJsonValue    to_sign  = object.value( "to_sign" );
   const QJsonValue    signed_v = object.value( "signed" );
   US_GmpEsignStatus   parsed;

   if ( !to_sign.isUndefined() && !to_sign.isNull() )
   {
      if ( !to_sign.isArray() )
      {
         error = "eSignStatusJson \"to_sign\" is not an array";
         return false;
      }
      for ( const QJsonValue& v : to_sign.toArray() )
      {
         if ( !v.isString() )
         {
            error = "eSignStatusJson \"to_sign\" holds a value that is not a name";
            return false;
         }
         parsed.to_sign << v.toString();
      }
   }

   if ( !signed_v.isUndefined() && !signed_v.isNull() )
   {
      if ( !signed_v.isArray() )
      {
         error = "eSignStatusJson \"signed\" is not an array";
         return false;
      }
      for ( const QJsonValue& v : signed_v.toArray() )
      {
         if ( !v.isObject() || v.toObject().size() != 1 || !v.toObject().begin().value().isObject() )
         {
            error = "eSignStatusJson \"signed\" holds an entry that is not one signer";
            return false;
         }
      }
      parsed.signed_entries = signed_v.toArray();
   }

   status = parsed;
   return true;
}

QList< US_GmpSignature > US_GmpEsignStatus::signatures() const
{
   QList< US_GmpSignature > list;
   for ( const QJsonValue& v : signed_entries )
   {
      const QJsonObject entry = v.toObject();
      const QJsonObject data  = entry.begin().value().toObject();
      list << US_GmpSignature{ entry.begin().key(), data.value( "Decision" ).toString(), data.value( "Comment" ).toString(),
                               data.value( "timeDate" ).toString() };
   }
   return list;
}

US_GmpEligibility US_GmpEsignStatus::eligibility( int personID ) const
{
   for ( const US_GmpSignature& s : signatures() )
   {
      if ( personIdOf( s.label ) == personID )
      {
         return US_GmpEligibility::AlreadySigned;
      }
   }
   if ( to_sign.isEmpty() )
   {
      return US_GmpEligibility::AllSigned;
   }
   if ( personIdOf( to_sign.first() ) == personID )
   {
      return US_GmpEligibility::Eligible;
   }
   for ( const QString& label : to_sign )
   {
      if ( personIdOf( label ) == personID )
      {
         return US_GmpEligibility::WrongOrder;
      }
   }
   return US_GmpEligibility::NotListed;
}

QStringList US_GmpEsignStatus::waitingFor( int personID ) const
{
   QStringList before;
   for ( const QString& label : to_sign )
   {
      if ( personIdOf( label ) == personID )
      {
         break;
      }
      before << label;
   }
   return before;
}

US_GmpEsignStatus US_GmpEsignStatus::withSignature( int personID, US_GmpDecision decision, const QString& comment,
                                                    const QDateTime& signedAtUtc ) const
{
   US_GmpEsignStatus next;
   QString           label;
   for ( const QString& listed : to_sign )
   {
      if ( label.isEmpty() && personIdOf( listed ) == personID )
      {
         label = listed;
         continue;
      }
      next.to_sign << listed;
   }

   QJsonObject data;
   data[ "Comment" ]  = comment;
   data[ "Decision" ] = us_gmp_decision_text( decision );
   data[ "timeDate" ] = timeDateText( signedAtUtc );

   QJsonObject entry;
   entry[ label ] = data;

   next.signed_entries = signed_entries;
   next.signed_entries.append( entry );
   return next;
}

QString US_GmpEsignStatus::toJson() const
{
   QJsonArray names;
   for ( const QString& n : to_sign )
   {
      names.append( n );
   }
   QJsonObject object;
   object[ "to_sign" ] = names;
   object[ "signed" ]  = signed_entries;
   return QString::fromUtf8( QJsonDocument( object ).toJson( QJsonDocument::Compact ) );
}
