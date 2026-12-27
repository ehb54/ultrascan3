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
//! \brief A way of signing in that a person picks for a database
struct Choice
{
      QString name;  //!< What a profile records; empty for the default
      QString label; //!< What the person sees
};

//! \brief The ways to offer, the default first. The others in names() need
//! setting up outside UltraScan, so they are not offered.
US_UTIL_EXTERN QList<Choice> choices();

//! \brief The names that can be configured.
US_UTIL_EXTERN QStringList   names();

//! Refuse a configuration before prompting or connecting.
US_UTIL_EXTERN QSharedPointer<IUS_SecurityProvider> unavailable( const QString& reason );

//! \brief The named provider; never null. An unknown name gives one that
//! refuses everything and says so, never another mechanism.
//! \param session The session it belongs to
US_UTIL_EXTERN QSharedPointer<IUS_SecurityProvider> create( const QString& name, const US_Session* session );
} // namespace US_SecurityRegistry

#endif
