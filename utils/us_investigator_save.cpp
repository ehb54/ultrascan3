//! \file us_investigator_save.cpp
#include "us_investigator_save.h"
#include "us_db2.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

namespace
{
const QStringList kFields = { "fname", "lname", "address", "city", "state", "zip", "phone", "email", "organization" };
const int         kWidth[] = { 30, 30, 255, 30, 20, 10, 24, 63, 45 };
const int         kAdminLevel = 3;
} // namespace

int US_InvestigatorSave::maxLength( const QString& field )
{
   const int at = kFields.indexOf( field );
   return at < 0 ? 0 : kWidth[ at ];
}

QString US_InvestigatorSave::checkAuthority( int actorID, int actorLevel, int targetID )
{
   if ( actorID <= 0 )
   {
      return QObject::tr( "No signed-in person." );
   }
   if ( actorID != targetID && actorLevel < kAdminLevel )
   {
      return QObject::tr( "Only the person or an administrator may change this investigator." );
   }
   return QString();
}

QString US_InvestigatorSave::validate( const Fields& fields )
{
   if ( fields.isEmpty() )
   {
      return QObject::tr( "Nothing to change." );
   }
   for ( auto it = fields.constBegin(); it != fields.constEnd(); ++it )
   {
      if ( !kFields.contains( it.key() ) )
      {
         return QObject::tr( "%1 is not an investigator field that can be saved." ).arg( it.key() );
      }
      if ( it.value().trimmed().isEmpty() )
      {
         return QObject::tr( "%1 must not be blank." ).arg( it.key() );
      }
      if ( it.value().size() > maxLength( it.key() ) )
      {
         return QObject::tr( "%1 is longer than %2 characters." ).arg( it.key() ).arg( maxLength( it.key() ) );
      }
   }
   return QString();
}

QString US_InvestigatorSave::payload( const QString& personGuid, const Fields& fields )
{
   QJsonObject values;
   for ( auto it = fields.constBegin(); it != fields.constEnd(); ++it )
   {
      values.insert( it.key(), it.value() );
   }
   QJsonObject root;
   root.insert( "person_guid", personGuid );
   root.insert( "fields", values );
   return QString::fromUtf8( QJsonDocument( root ).toJson( QJsonDocument::Compact ) );
}

US_InvestigatorSave::Status US_InvestigatorSave::statusFromOutcome( const QString& outcome )
{
   static const QMap<QString, Status> names = {
      { "SAVED", Saved },
      { "REPLAYED", Replayed },
      { "NOT_PERMITTED", NotPermitted },
      { "INVALID_PAYLOAD", InvalidRequest },
      { "NOT_FOUND", NotFound },
      { "STALE_REVISION", StaleRevision },
      { "DUPLICATE_EMAIL", DuplicateEmail },
      { "KEY_CONFLICT", KeyConflict },
      { "INCOMPATIBLE_CONTRACT", Unsupported },
      { "TRANSACTION_ACTIVE", TransactionOpen },
   };
   return names.value( outcome, DbFailed );
}

US_InvestigatorSave::Result US_InvestigatorSave::save( IUS_DB2* db, const QString& guid, const QString& credential,
                                                       const Request& request )
{
   Result result;

   const QString refusal = checkAuthority( request.actorID, request.actorLevel, request.targetID );
   if ( !refusal.isEmpty() )
   {
      result.status = NotPermitted;
      result.error  = refusal;
      return result;
   }

   const QString invalid = validate( request.fields );
   if ( !invalid.isEmpty() || QUuid( request.personGuid ).isNull() || request.personGuid.size() != 36 ||
        QUuid( request.requestKey ).isNull() || request.requestKey.size() != 36 )
   {
      result.status = InvalidRequest;
      result.error  = invalid.isEmpty() ? QObject::tr( "The investigator or request GUID is not valid." ) : invalid;
      return result;
   }

   const QStringList args = { "save_investigator",
                              QString::number( contractVersion ),
                              request.requestKey,
                              QString::number( request.expectedRevision ),
                              payload( request.personGuid, request.fields ) };
   db->rawQuery( US_DB2::composeQuery( "CALL", args, guid, credential ) );
   if ( !db->next() )
   {
      result.status = DbFailed;
      result.error  = QObject::tr( "The investigator could not be saved." );
      return result;
   }

   result.status = statusFromOutcome( db->value( 0 ).toString() );
   if ( result.status == Saved || result.status == Replayed )
   {
      result.revision = db->value( 3 ).toULongLong();
   }
   else
   {
      result.error = QObject::tr( "The investigator was not saved." );
   }
   return result;
}

US_InvestigatorSave::Status US_InvestigatorSave::read( IUS_DB2* db, const QString& guid, const QString& credential,
                                                       const QString& personGuid, Person& person, QString* error )
{
   const QStringList args = { "get_investigator", personGuid };
   db->rawQuery( US_DB2::composeQuery( "CALL", args, guid, credential ) );
   if ( !db->next() )
   {
      if ( error != nullptr )
      {
         *error = QObject::tr( "The investigator could not be read." );
      }
      return DbFailed;
   }

   const QString outcome = db->value( 0 ).toString();
   if ( outcome != "OK" )
   {
      if ( error != nullptr )
      {
         *error = QObject::tr( "The investigator was not read." );
      }
      return outcome == "NOT_FOUND" ? NotFound : ( outcome == "NOT_PERMITTED" ? NotPermitted : DbFailed );
   }

   person            = Person();
   person.personID   = db->value( 1 ).toInt();
   person.fields[ "fname" ]        = db->value( 3 ).toString();
   person.fields[ "lname" ]        = db->value( 4 ).toString();
   person.fields[ "address" ]      = db->value( 5 ).toString();
   person.fields[ "city" ]         = db->value( 6 ).toString();
   person.fields[ "state" ]        = db->value( 7 ).toString();
   person.fields[ "zip" ]          = db->value( 8 ).toString();
   person.fields[ "phone" ]        = db->value( 9 ).toString();
   person.fields[ "email" ]        = db->value( 10 ).toString();
   person.fields[ "organization" ] = db->value( 11 ).toString();
   person.revision = db->value( 12 ).toULongLong();
   person.editable = db->value( 13 ).toInt() == 1;
   return Saved;
}
