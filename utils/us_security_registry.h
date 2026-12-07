//! \file us_security_registry.h
#ifndef US_SECURITY_REGISTRY_H
#define US_SECURITY_REGISTRY_H

#include <QSharedPointer>
#include <QString>
#include <QStringList>

#include "ius_security_provider.h"
#include "us_extern.h"

class US_Session;

//! \brief The security providers by the names a site configures. A new
//! mechanism is a class and a line in us_security_registry.cpp.
namespace US_SecurityRegistry
{
//! \brief The names that can be configured.
US_UTIL_EXTERN QStringList names();

//! \brief The named provider; never null. An unknown name gives one that
//! refuses everything and says so, never another mechanism.
//! \param session The session it belongs to
US_UTIL_EXTERN QSharedPointer<IUS_SecurityProvider> create( const QString& name, const US_Session* session );
} // namespace US_SecurityRegistry

#endif
