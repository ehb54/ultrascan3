//! \file us_gmp_signing_store.cpp
#include "us_gmp_signing_store.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>

QByteArray US_GmpReassignment::valuesSha256() const
{
   // QJsonObject keeps its keys sorted, so equal values hash equally.
   QJsonObject o;
   o.insert( "admin_person_id", admin.personID );
   o.insert( "admin_guid", admin.personGUID );
   o.insert( "autoflow_id", autoflowID );
   o.insert( "autoflow_name", autoflowName );
   o.insert( "expected_version", QString::fromLatin1( expectedVersion ) );
   o.insert( "operators", operatorsJson );
   o.insert( "reviewers", reviewersJson );
   o.insert( "approvers", approversJson );
   o.insert( "sme", smeJson );
   o.insert( "esign_status", eSignStatusJson );
   o.insert( "log", logJson );
   return QCryptographicHash::hash( QJsonDocument( o ).toJson( QJsonDocument::Compact ), QCryptographicHash::Sha256 ).toHex();
}
