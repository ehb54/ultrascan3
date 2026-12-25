//! \file us_gmp_aggregate_version.h
//! An aggregate's version ("agg-v1"), as us3_sql defines it
//! (tests/aggregate_version.php, checked against aggregate_version_vectors.json).
#ifndef US_GMP_AGGREGATE_VERSION_H
#define US_GMP_AGGREGATE_VERSION_H

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

//! One table's rows: each row is its key values followed by rowVersion, in
//! primary-key order.  A null value is an empty string with isNull() true.
struct US_GmpAggregateTable
{
   QString                name;
   QList< QStringList >   rows;
};

class US_GmpAggregateVersion
{
   public:
      //! The bytes that are hashed.  False, with \a error set, when a value is
      //! not null and not an unsigned integer.
      static bool bytes( const QString& aggregate, const QList< US_GmpAggregateTable >& tables, QByteArray& out,
                         QString& error );

      //! SHA-256 of bytes(), lowercase hex; empty with \a error set on failure.
      static QByteArray version( const QString& aggregate, const QList< US_GmpAggregateTable >& tables, QString& error );

      //! The GMP report aggregate's name and tables in manifest order, with
      //! each table's key and the column that ties it to the run.
      struct TableSpec
      {
         const char* table;
         const char* key;
         const char* runColumn;
      };
      static const char* const      gmpReport;
      static QList< TableSpec >     gmpReportTables();
};

#endif
