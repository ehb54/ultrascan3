//! \file us_token_save_helper.cpp
#include "us_token_save_helper.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include "us_authentication_result.h"
#include "us_db2.h"
#include "us_util.h"

namespace
{
const int max_request_bytes = 262144;

// Statuses that mean the server refused the person, not that it was unreachable.
bool      refusal( int status )
{
   return status == IUS_DB2::BADPASS || status == IUS_DB2::NO_ACCT || status == IUS_DB2::INACTIVE ||
          status == IUS_DB2::NOTPERMITTED || status == IUS_DB2::BADGUID;
}

// Who the connection is signed in as, with the person's GUID.
US_AuthenticationResult identify( IUS_DB2& db, QString& guid )
{
   db.query( QStringList( "get_user_info" ) );
   int status = db.lastErrno();
   if ( status != IUS_DB2::OK || !db.next() )
   {
      return refusal( status ) ? US_AuthenticationResult::refused( db.lastError() )
                               : US_AuthenticationResult::unavailable( db.lastError() );
   }
   const int personID  = db.value( 0 ).toInt(); // get_user_info: ID, names, phone, email, level
   const int userLevel = db.value( 5 ).toInt();

   db.query( QStringList{ "get_person_info", QString::number( personID ) } );
   status = db.lastErrno();
   if ( status != IUS_DB2::OK || !db.next() )
   {
      return US_AuthenticationResult::unavailable( db.lastError() );
   }
   guid = db.value( 9 ).toString();
   return US_AuthenticationResult::authenticated( db.instance(), personID, userLevel );
}
} // namespace

bool US_TokenSaveHelper::parseRequest( const QByteArray& input, Request& request, QString& error )
{
   if ( input.size() > max_request_bytes )
   {
      error = QStringLiteral( "The request is too long." );
      return false;
   }
   QJsonParseError parse;
   const auto      doc = QJsonDocument::fromJson( input, &parse );
   if ( parse.error != QJsonParseError::NoError || !doc.isObject() )
   {
      error = QStringLiteral( "The request is not a JSON object." );
      return false;
   }
   const QJsonValue guid  = doc.object().value( "person_guid" );
   const QJsonValue token = doc.object().value( "token" );
   if ( !guid.isString() || !token.isString() )
   {
      error = QStringLiteral( "The request needs string fields person_guid and token." );
      return false;
   }
   if ( !US_Util::UUID_REGEX.match( guid.toString() ).hasMatch() )
   {
      error = QStringLiteral( "person_guid is not a GUID." );
      return false;
   }
   if ( token.toString().isEmpty() )
   {
      error = QStringLiteral( "token is empty." );
      return false;
   }
   request.personGuid = guid.toString();
   request.token      = token.toString();

   // The save fields are optional here so that the connection can be tested alone
   const QJsonValue key     = doc.object().value( "request_key" );
   const QJsonValue payload = doc.object().value( "payload" );
   const QJsonValue rev     = doc.object().value( "expected_revision" );
   if ( !key.isUndefined() || !payload.isUndefined() )
   {
      if ( !key.isString() || !US_Util::UUID_REGEX.match( key.toString() ).hasMatch() || !payload.isObject() )
      {
         error = QStringLiteral( "request_key must be a GUID and payload a JSON object." );
         return false;
      }
      if ( !rev.isUndefined() && !rev.isNull() &&
           !( rev.isString() && QRegularExpression( "^[0-9]{1,20}$" ).match( rev.toString() ).hasMatch() ) )
      {
         error = QStringLiteral( "expected_revision must be null or a decimal string." );
         return false;
      }
      request.requestKey       = key.toString();
      request.expectedRevision = rev.isString() ? rev.toString() : QString();
      request.payload          = QString::fromUtf8( QJsonDocument( payload.toObject() ).toJson( QJsonDocument::Compact ) );
   }
   return true;
}

bool US_TokenSaveHelper::loadConfig( const QString& path, Config& config, QString& error )
{
   QFile file( path );
   if ( path.isEmpty() || !file.open( QIODevice::ReadOnly ) )
   {
      error = QStringLiteral( "The configuration file cannot be read." );
      return false;
   }
   const auto doc = QJsonDocument::fromJson( file.readAll() );
   if ( !doc.isObject() )
   {
      error = QStringLiteral( "The configuration is not a JSON object." );
      return false;
   }
   const QJsonObject object = doc.object();
   QStringList       profile;
   for ( const QJsonValue& item : object.value( "profile" ).toArray() )
   {
      profile << item.toString();
   }
   if ( profile.size() < 10 || profile.at( 2 ).isEmpty() || profile.at( 3 ).isEmpty() )
   {
      error = QStringLiteral( "The configuration has no usable database profile." );
      return false;
   }

   const QString   password_path = object.value( "database_password_file" ).toString();
   const QFileInfo info( password_path );
   const auto      unsafe = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ReadOther | QFileDevice::WriteOther;
   QFile           secret( password_path );
   if ( password_path.isEmpty() || ( info.permissions() & unsafe ) || !secret.open( QIODevice::ReadOnly ) )
   {
      error = QStringLiteral( "The database password file is missing, unreadable or readable by others." );
      return false;
   }
   const QString password = QString::fromUtf8( secret.readLine() ).trimmed();
   if ( password.isEmpty() )
   {
      error = QStringLiteral( "The database password file is empty." );
      return false;
   }
   config.profile          = profile;
   config.databasePassword = password;
   config.instance         = object.value( "instance" ).toString();
   return true;
}

US_TokenSaveHelper::Connector US_TokenSaveHelper::usDb2Connector()
{
   return []( const QStringList& profile, const QString& databasePassword, const QString& token ) -> std::unique_ptr<IUS_DB2>
   {
      std::unique_ptr<US_DB2> db( new US_DB2 );
      QString                 error;
      db->connectProfile( profile, databasePassword, token, error );
      return std::unique_ptr<IUS_DB2>( db.release() );
   };
}

int US_TokenSaveHelper::saveSolution( IUS_DB2& db, const Request& request, QString& resultJson, QString& error )
{
   if ( request.payload.isEmpty() )
   {
      error = QStringLiteral( "The request has no save payload." );
      return IUS_DB2::DBERROR;
   }
   QStringList q;
   q << "save_solution" << "1" << request.requestKey
     << ( request.expectedRevision.isEmpty() ? IUS_DB2::nullArgument() : request.expectedRevision ) << request.payload;
   db.resultQuery( q );
   if ( db.lastErrno() != IUS_DB2::OK || !db.next() )
   {
      error = QStringLiteral( "The save returned no outcome." );
      return IUS_DB2::DBERROR;
   }
   const QString outcome = db.value( 0 ).toString();
   QJsonObject   o;
   o["outcome"]       = outcome;
   o["solution_id"]   = db.value( 1 ).toInt();
   o["solution_guid"] = db.value( 2 ).toString();
   o["revision"]      = db.value( 3 ).toString();
   resultJson         = QString::fromUtf8( QJsonDocument( o ).toJson( QJsonDocument::Compact ) );
   if ( outcome != QLatin1String( "SAVED" ) && outcome != QLatin1String( "REPLAYED" ) )
   {
      error = QStringLiteral( "The save was refused: " ) + outcome;
      return IUS_DB2::DBERROR;
   }
   return IUS_DB2::OK;
}

US_TokenSaveHelper::Outcome US_TokenSaveHelper::run( const Config&    config,
                                                     const Request&   request,
                                                     const Connector& connector,
                                                     const Save&      save )
{
   if ( config.profile.size() < 10 )
   {
      return { Usage, QStringLiteral( "No database profile is configured." ) };
   }
   // The person is the one in the request; the profile's own person fields are not used.
   QStringList profile = config.profile;
   profile.replace( 9, request.personGuid );
   profile.replace( 7, QString() ); // stored person password, never a fallback
   profile.replace( 8, QString() );

   std::unique_ptr<IUS_DB2> db = connector( profile, config.databasePassword, request.token );
   if ( !db )
   {
      return { DatabaseUnavailable, QStringLiteral( "No database connection was made." ) };
   }
   if ( !db->isConnected() )
   {
      if ( refusal( db->lastErrno() ) )
      {
         return { AuthenticationFailed, QStringLiteral( "Authentication failed: the session token was refused." ) };
      }
      return { DatabaseUnavailable, QStringLiteral( "The database is unavailable: " ) + db->lastError() };
   }

   QString                       guid;
   const US_AuthenticationResult actor = identify( *db, guid );
   if ( !actor.isAuthenticated() )
   {
      if ( actor.status() == US_AuthenticationResult::Status::Refused )
      {
         return { AuthenticationFailed, QStringLiteral( "Authentication failed: the person was refused." ) };
      }
      return { DatabaseUnavailable, QStringLiteral( "The person could not be identified: " ) + actor.message() };
   }
   if ( guid.compare( request.personGuid, Qt::CaseInsensitive ) != 0 )
   {
      return { IdentityMismatch, QStringLiteral( "The connection is signed in as a different person." ) };
   }
   const QString expected =
      config.instance.isEmpty() ? config.profile.at( 3 ) + QStringLiteral( "/" ) + config.profile.at( 2 ) : config.instance;
   if ( actor.instance() != expected )
   {
      return { IdentityMismatch, QStringLiteral( "The connection reached a different instance." ) };
   }

   QString   error;
   const int status = save( *db, error );
   if ( status != 0 )
   {
      return { SaveFailed, QStringLiteral( "The save failed: " ) + error };
   }
   return { Ok, QString() };
}
