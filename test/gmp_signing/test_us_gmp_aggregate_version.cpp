//! \file test_us_gmp_aggregate_version.cpp
// The aggregate version against us3_sql's vectors (tests/aggregate_version_vectors.json),
// so the library, the PHP helper and the database tests agree on every byte.
#include <gtest/gtest.h>

#include "us_gmp_aggregate_version.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace
{
QJsonArray vectors()
{
   QFile f( QString( GMP_SIGNING_FIXTURE_DIR ) + "/aggregate_version_vectors.json" );
   EXPECT_TRUE( f.open( QIODevice::ReadOnly ) );
   const QJsonObject doc = QJsonDocument::fromJson( f.readAll() ).object();
   EXPECT_EQ( doc.value( "format" ).toString(), QString( "agg-v1" ) );
   return doc.value( "vectors" ).toArray();
}

QList<US_GmpAggregateTable> tablesOf( const QJsonArray& tables )
{
   QList<US_GmpAggregateTable> out;
   for ( const QJsonValue& t : tables )
   {
      US_GmpAggregateTable table{ t.toObject().value( "table" ).toString(), {} };
      for ( const QJsonValue& row : t.toObject().value( "rows" ).toArray() )
      {
         QStringList values;
         for ( const QJsonValue& v : row.toArray() )
         {
            values << ( v.isNull() ? QString() : QString::number( v.toVariant().toLongLong() ) );
         }
         table.rows << values;
      }
      out << table;
   }
   return out;
}

TEST( US_GmpAggregateVersion, MatchesEveryListedVector )
{
   int checked = 0;
   for ( const QJsonValue& value : vectors() )
   {
      const QJsonObject v = value.toObject();
      if ( !v.contains( "tables" ) )
      {
         continue;
      }
      SCOPED_TRACE( v.value( "name" ).toString().toStdString() );
      QByteArray bytes;
      QString    error;
      ASSERT_TRUE( US_GmpAggregateVersion::bytes(
         v.value( "aggregate" ).toString(), tablesOf( v.value( "tables" ).toArray() ), bytes, error ) )
         << error.toStdString();
      EXPECT_EQ( bytes, v.value( "bytes" ).toString().toUtf8() );
      EXPECT_EQ(
         US_GmpAggregateVersion::version( v.value( "aggregate" ).toString(), tablesOf( v.value( "tables" ).toArray() ), error ),
         v.value( "sha256" ).toString().toLatin1() );
      ++checked;
   }
   EXPECT_EQ( checked, 5 );
}

TEST( US_GmpAggregateVersion, MatchesTheGeneratedVector )
{
   US_GmpAggregateTable experiment{ "experiment", { { "1", "1" } } };
   US_GmpAggregateTable rawData{ "rawData", {} };
   for ( int k = 1; k <= 100000; ++k )
   {
      rawData.rows << QStringList{ QString::number( k ), QString::number( k ) };
   }
   QByteArray bytes;
   QString    error;
   ASSERT_TRUE( US_GmpAggregateVersion::bytes( "experiment", { experiment, rawData }, bytes, error ) );
   for ( const QJsonValue& value : vectors() )
   {
      const QJsonObject v = value.toObject();
      if ( v.contains( "generated" ) )
      {
         EXPECT_EQ( bytes.size(), v.value( "byteLength" ).toVariant().toLongLong() );
         EXPECT_EQ( US_GmpAggregateVersion::version( "experiment", { experiment, rawData }, error ),
                    v.value( "sha256" ).toString().toLatin1() );
         return;
      }
   }
   FAIL() << "no generated vector";
}

TEST( US_GmpAggregateVersion, RefusesValuesThatAreNotUnsignedIntegers )
{
   QByteArray bytes;
   QString    error;
   for ( const char* bad : { "-1", "01", "1.5", "", " 1" } )
   {
      error.clear();
      bytes = "previous";
      EXPECT_FALSE( US_GmpAggregateVersion::bytes( "x", { { "t", { { QString( bad ) } } } }, bytes, error ) ) << bad;
      EXPECT_EQ( error, QString( "t: not an unsigned integer: %1" ).arg( bad ) );
      EXPECT_EQ( bytes, QByteArray( "previous" ) );
   }
   EXPECT_TRUE( US_GmpAggregateVersion::bytes( "x", { { "t", { { QString(), "0" } } } }, bytes, error ) );
}

TEST( US_GmpAggregateVersion, GmpReportTablesAreTheManifestsInOrder )
{
   const auto t = US_GmpAggregateVersion::gmpReportTables();
   ASSERT_EQ( t.size(), 3 );
   EXPECT_STREQ( t[0].table, "autoflowGMPReport" );
   EXPECT_STREQ( t[0].runColumn, "autoflowHistoryID" );
   EXPECT_STREQ( t[1].table, "autoflowGMPReportEsign" );
   EXPECT_STREQ( t[2].table, "autoflowGMPReportEsignHistory" );
}
} // namespace
