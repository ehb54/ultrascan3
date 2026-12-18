//! \file us_gmp_fitmen_sql.h
//! Plain SQL helpers of the FITMEN library.
#ifndef US_GMP_FITMEN_SQL_H
#define US_GMP_FITMEN_SQL_H

#include "us_extern.h"
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>

class IUS_DB2;

namespace US_GmpFitmenSql
{
//! Server and client error codes (mysqld_error.h, errmsg.h).
const int              lockWaitTimeout = 1205;
const int              deadlock        = 1213;
const int              duplicateKey    = 1062;

//! True when the last statement failed on a lock wait or a deadlock.
US_UTIL_EXTERN bool    busy( IUS_DB2& db );

//! \a text as an escaped, quoted SQL string.
US_UTIL_EXTERN QString literal( IUS_DB2& db, const QString& text );

//! Runs \a sql, which returns no rows.
US_UTIL_EXTERN bool    run( IUS_DB2& db, const QString& sql, QString& error );

//! Runs \a sql and reads \a columns values of each row.
US_UTIL_EXTERN bool    rows( IUS_DB2& db, const QString& sql, int columns, QList<QVariantList>& out, QString& error );

//! A null-safe text value.
US_UTIL_EXTERN QString text( const QVariant& v );
} // namespace US_GmpFitmenSql

#endif
